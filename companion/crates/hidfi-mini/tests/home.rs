//! The computer's side through Rust: the rules themselves are tested with planted faults in the Mini project (house_sim.cpp);
//! here, that nothing is lost between C++ and Rust: names, refusals, saving first, no key in any answer, no line without its house.
use hidfi_mini::home::*;

fn run(a: &mut Adopt, m: &mut TestMini, mut save: impl FnMut()) -> Status {
    let mut now = 5;
    loop {
        let s = a.status();
        if s.must_save {
            assert!(a.out(now).is_none(), "handed over before it was saved");
            save();
            a.saved();
        }
        if s.state != State::Working {
            return s;
        }
        if let Some(l) = a.out(now) {
            if let Some(r) = m.line(&l) {
                a.input(b"boot text\r\n{\"other\":1}\n", now);
                a.input(&r, now);
            }
        }
        now += 10;
        assert!(now < 60_000, "it never ends");
    }
}
fn with_core() -> House {
    let mut h = House::fresh();
    let mut core = TestMini::new(77);
    let s = run(
        &mut Adopt::new(&mut h, Become::Core { number: 3 }, false, 0),
        &mut core,
        || (),
    );
    assert_eq!(s.state, State::Good, "{}", s.why);
    h
}

#[test]
fn a_new_mini_becomes_part_of_the_home() {
    let mut h = with_core();
    let mut m = TestMini::new(1);
    let s = run(
        &mut Adopt::new(&mut h, Become::Look, false, 0),
        &mut m,
        || (),
    );
    assert_eq!((s.state, s.belongs, s.mine), (State::Good, false, false));
    let mut saves = 0;
    let s = run(
        &mut Adopt::new(
            &mut h,
            Become::Mini {
                name: "Flur \u{e4}\u{f6} \"1\"",
                room: "Flur",
            },
            false,
            0,
        ),
        &mut m,
        || saves += 1,
    );
    assert_eq!((s.state, s.node, saves), (State::Good, 1, 2), "{}", s.why);
    let l = h.list();
    assert_eq!(l["nodes"][0]["name"], "Flur \u{e4}\u{f6} \"1\"");
    assert_eq!(l["nodes"][0]["things"].as_array().unwrap().len(), 3);
    assert_eq!(l["cores"][0]["core"], 3);
    // The same one again: it is known, nothing is asked, it keeps its number
    let s = run(
        &mut Adopt::new(&mut h, Become::Look, false, 0),
        &mut m,
        || (),
    );
    assert!(s.mine && s.node == 1);
}

#[test]
fn another_homes_mini_only_with_a_yes() {
    let (mut a, mut b) = (with_core(), with_core());
    let mut m = TestMini::new(1);
    let to = || Become::Mini {
        name: "Mini",
        room: "",
    };
    assert_eq!(
        run(&mut Adopt::new(&mut a, to(), false, 0), &mut m, || ()).state,
        State::Good
    );
    let s = run(&mut Adopt::new(&mut b, to(), false, 0), &mut m, || ());
    assert!(s.state == State::Bad && s.ask, "{}", s.why);
    assert_eq!(b.list()["nodes"].as_array().unwrap().len(), 0);
    assert_eq!(
        run(&mut Adopt::new(&mut b, to(), true, 0), &mut m, || ()).state,
        State::Good
    );
}

#[test]
fn nothing_on_the_cable_ends_in_words_and_in_time() {
    let mut h = with_core();
    let mut a = Adopt::new(&mut h, Become::Look, false, u32::MAX - 500);
    let mut now = u32::MAX - 500;
    for _ in 0..3000 {
        a.out(now);
        a.input(b"HFM 00\nHFM zz\n\xff\xfe garbage", now);
        now = now.wrapping_add(10);
    }
    let s = a.status();
    assert_eq!(
        (s.state, s.why.as_str()),
        (State::Bad, "nothing answers on this cable")
    );
}

#[test]
fn a_person_changes_things_and_is_told_what_is_wrong() {
    let mut h = with_core();
    run(
        &mut Adopt::new(
            &mut h,
            Become::Mini {
                name: "Mini",
                room: "Hall",
            },
            false,
            0,
        ),
        &mut TestMini::new(1),
        || (),
    );
    assert_eq!(h.rename(1, "Tor", "Garten"), Ok(()));
    assert_eq!(h.rename(9, "Tor", ""), Err("no such Mini".into()));
    for bad in ["", "a\0b", "vierundzwanzig Buchstaben"] {
        assert!(h.rename(1, bad, "").is_err(), "{bad:?}");
    }
    assert_eq!(h.thing(1, 1, "Lamp", "Hall"), Ok(()));
    assert_eq!(h.shortcut(1, 2, 3, "CTRL+M"), Ok(()));
    assert_eq!(
        h.shortcut(1, 1, 3, "CTRL+M"),
        Err("that is no button".into())
    );
    assert_eq!(h.names(), ["lamp", "hall lamp", "hall"]);
    assert_eq!(h.acts("Hall", "Turn on the lamp.")[0]["value"], 100);
    assert_eq!(
        h.acts("Hall", "Do not turn on the lamp.")
            .as_array()
            .unwrap()
            .iter()
            .filter(|a| a["is"] == "set")
            .count(),
        0
    );
    assert_eq!(h.remove(1), Ok(()));
    assert_eq!(h.list()["nodes"].as_array().unwrap().len(), 0);
}

#[test]
fn saved_and_read_again_it_is_the_same_home_and_damage_is_seen() {
    let mut h = with_core();
    run(
        &mut Adopt::new(
            &mut h,
            Become::Mini {
                name: "Mini",
                room: "Hall",
            },
            false,
            0,
        ),
        &mut TestMini::new(1),
        || (),
    );
    let (was, p) = (h.list(), h.plain());
    assert_eq!(House::read(&p).expect("readable").list(), was);
    for n in (0..p.len()).step_by(11) {
        assert!(House::read(&p[..n]).is_none(), "cut to {n}");
    }
    assert!(House::read(b"").is_none() && House::read(&[0xff; 5000]).is_none());
}

#[test]
fn two_computers_of_one_home_find_the_same_book() {
    // Two lines against each other stand for the way there and back: both speak the same words.
    let mut one = with_core();
    run(
        &mut Adopt::new(
            &mut one,
            Become::Mini {
                name: "Mini",
                room: "Hall",
            },
            false,
            0,
        ),
        &mut TestMini::new(1),
        || (),
    );
    let p = one.plain();
    let (mut a, mut b) = (Home::new(one), Home::new(House::read(&p).unwrap()));
    a.house().rename(1, "New name", "Hall").unwrap();
    let (la, lb) = (a.open(15, false, 0), b.open(14, false, 0));
    let mut changed = false;
    for now in 0..20_000u32 {
        while let Some(m) = a.out(la, now) {
            b.input(lb, &m, now);
        }
        while let Some(m) = b.out(lb, now) {
            a.input(la, &m, now);
        }
        changed |= b.state(lb, now).changed;
        if a.state(la, now).same && b.state(lb, now).same && changed {
            break;
        }
    }
    assert!(changed && a.state(la, 20_000).friends);
    assert_eq!(b.house().list()["nodes"][0]["name"], "New name");
    a.close(la);
    assert!(
        a.out(la, 1).is_none() && a.state(la, 1).dead,
        "a closed line is quiet"
    );
    assert_eq!(a.open(15, false, 0), la, "and its place is used again");
}

#[test]
fn no_key_in_any_answer() {
    let mut h = with_core();
    run(
        &mut Adopt::new(
            &mut h,
            Become::Mini {
                name: "Mini",
                room: "Hall",
            },
            false,
            0,
        ),
        &mut TestMini::new(1),
        || (),
    );
    let p = h.plain();
    let home_key = &p[8..40];
    let mut all = h.list().to_string()
        + &h.names().concat()
        + &h.acts("Hall", "turn on the light").to_string();
    all.make_ascii_lowercase();
    assert!(
        !all.contains(&hex::encode(&home_key[..6])),
        "the home's key"
    );
    let words: Vec<&str> = all
        .split(|c: char| !c.is_ascii_hexdigit())
        .filter(|w| w.len() >= 16)
        .collect();
    assert!(
        words.is_empty(),
        "something that looks like a key: {words:?}"
    );
}
