//! The worker against Minis as they are on a chip (hidfi-mini TestMini), cables that are plugged, pulled, busy, or belong to
//! somebody else's board.
use super::*;
use hidfi_mini::home::TestMini;
use std::io;
use std::sync::atomic::{AtomicUsize, Ordering};

type Board = Arc<Mutex<Option<TestMini>>>; // None: a board that is no Mini
#[derive(Default)]
struct Desk {
    on: Vec<(Chip, Board)>,
    busy: Vec<String>,
    /// Bytes ever written to a board, and how often its port was opened.
    written: BTreeMap<String, usize>,
    opened: BTreeMap<String, usize>,
    /// The cable is pulled after so many answers.
    pull_after: Option<usize>,
}
#[derive(Clone, Default)]
struct Fake(Arc<Mutex<Desk>>);
struct FakePort {
    desk: Fake,
    mac: String,
    board: Board,
    out: Vec<u8>,
    line: Vec<u8>,
}
impl Port for FakePort {
    fn write_all(&mut self, d: &[u8]) -> io::Result<()> {
        let mut k = self.desk.0.lock().unwrap();
        *k.written.entry(self.mac.clone()).or_default() += d.len();
        if !k.on.iter().any(|c| c.0.mac == self.mac) {
            return Err(io::Error::other("gone"));
        }
        for b in d {
            self.line.push(*b);
            if *b == b'\n' {
                if let Some(m) = self.board.lock().unwrap().as_mut() {
                    if let Some(a) = m.line(&self.line) {
                        self.out.extend(b"{\"hello\":1}\r\n");
                        self.out.extend(a);
                        if let Some(n) = k.pull_after.as_mut() {
                            *n = n.saturating_sub(1);
                            if *n == 0 {
                                k.on.retain(|c| c.0.mac != self.mac);
                                k.pull_after = None;
                            }
                        }
                    }
                }
                self.line.clear();
            }
        }
        Ok(())
    }
    fn read(&mut self, buf: &mut [u8], ms: u32) -> io::Result<usize> {
        if !self
            .desk
            .0
            .lock()
            .unwrap()
            .on
            .iter()
            .any(|c| c.0.mac == self.mac)
        {
            return Err(io::Error::other("gone"));
        }
        if self.out.is_empty() {
            std::thread::sleep(Duration::from_millis(ms.min(5) as u64));
            return Ok(0);
        }
        let n = self.out.len().min(buf.len()).min(37); // in pieces, as from a cable
        buf[..n].copy_from_slice(&self.out[..n]);
        self.out.drain(..n);
        Ok(n)
    }
    fn set_dtr(&mut self, _: bool) -> io::Result<()> {
        Ok(())
    }
    fn set_rts(&mut self, _: bool) -> io::Result<()> {
        Ok(())
    }
    fn set_baud(&mut self, _: u32) -> io::Result<()> {
        Ok(())
    }
    fn sleep_ms(&mut self, _: u32) {}
}
impl Cables for Fake {
    fn list(&self) -> Vec<Chip> {
        self.0
            .lock()
            .unwrap()
            .on
            .iter()
            .map(|c| c.0.clone())
            .collect()
    }
    fn open(&self, path: &str) -> Result<Box<dyn Port + Send>, String> {
        let mut k = self.0.lock().unwrap();
        let (c, b) =
            k.on.iter()
                .find(|c| c.0.path == path)
                .cloned()
                .ok_or("gone")?;
        if k.busy.contains(&c.mac) {
            return Err("Another program is using this Mini's cable.".into());
        }
        *k.opened.entry(c.mac.clone()).or_default() += 1;
        Ok(Box::new(FakePort {
            desk: self.clone(),
            mac: c.mac,
            board: b,
            out: vec![],
            line: vec![],
        }))
    }
}
fn mini(no: u8) -> Board {
    Arc::new(Mutex::new(Some(TestMini::new(no))))
}
/// TestMini's own address: no, no+1, ...
fn mac(no: u8) -> String {
    (0..6).map(|i| format!("{:02X}", no + i)).collect()
}
impl Fake {
    fn plug(&self, no: u8, b: &Board) {
        self.0.lock().unwrap().on.push((
            Chip {
                mac: mac(no),
                path: format!("/dev/x{no}"),
            },
            b.clone(),
        ));
    }
    fn pull(&self, no: u8) {
        self.0.lock().unwrap().on.retain(|c| c.0.mac != mac(no));
    }
}
struct App {
    w: Worker,
    v: Arc<Mutex<MinisView>>,
    changes: Arc<AtomicUsize>,
}
impl App {
    fn on(dir: &std::path::Path, f: &Fake) -> App {
        let v = Arc::new(Mutex::new(MinisView::default()));
        let changes = Arc::new(AtomicUsize::new(0));
        let c = changes.clone();
        let store = Store::open(dir.to_path_buf()).unwrap();
        let w = Worker::start(store, Box::new(f.clone()), v.clone(), move || {
            c.fetch_add(1, Ordering::Relaxed);
        });
        App { w, v, changes }
    }
    fn view(&self) -> MinisView {
        self.v.lock().unwrap().clone()
    }
    fn until(&self, what: &str, f: impl Fn(&MinisView) -> bool) -> MinisView {
        let end = Instant::now() + Duration::from_secs(12);
        while Instant::now() < end {
            let v = self.view();
            if f(&v) {
                return v;
            }
            std::thread::sleep(Duration::from_millis(5));
        }
        panic!("never: {what}: {:?}", self.view());
    }
    fn act(&self, d: Do) -> Result<(), String> {
        let (tx, rx) = channel();
        self.w.act(d, move |r| tx.send(r).unwrap());
        rx.recv_timeout(Duration::from_secs(25)).expect("an answer")
    }
    fn set_up(&self, no: u8, name: &str, yes: bool) -> Result<(), String> {
        self.act(Do::SetUp {
            mac: mac(no),
            name: name.into(),
            room: "Hall".into(),
            yes,
        })
    }
}
fn is(v: &MinisView, no: u8) -> Option<OnCable> {
    v.cables
        .iter()
        .find(|c| c.mac == mac(no))
        .map(|c| c.is.clone())
}
/// A folder of its own, gone with the test.
struct Folder(std::path::PathBuf);
impl Folder {
    fn path(&self) -> &std::path::Path {
        &self.0
    }
}
impl Drop for Folder {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}
fn dir() -> Folder {
    static N: AtomicUsize = AtomicUsize::new(0);
    let n = N.fetch_add(1, Ordering::Relaxed);
    let p = std::env::temp_dir().join(format!("hidfi-minis-{}-{n}", std::process::id()));
    std::fs::create_dir_all(&p).unwrap();
    Folder(p)
}
/// A home with a HID-Fi in it, as if it had been made part of it before.
fn with_home(d: &std::path::Path) {
    let mut h = House::fresh();
    let mut core = TestMini::new(200);
    let mut a = Adopt::new(&mut h, Become::Core { number: 3 }, false, 0);
    let mut now = 0;
    while a.status().state == State::Working {
        if let Some(l) = a.out(now) {
            if let Some(r) = core.line(&l) {
                a.input(&r, now)
            }
        }
        now += 10;
    }
    assert_eq!(a.status().state, State::Good);
    drop(a);
    Store::open(d.to_path_buf())
        .unwrap()
        .save_home(&h.plain())
        .unwrap();
}

#[test]
fn a_mini_is_noticed_set_up_and_known_again() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    let m = mini(1);
    f.plug(1, &m);
    app.until("noticed as new", |v| is(v, 1) == Some(OnCable::New));
    assert_eq!(app.set_up(1, "  Hall Mini ", false), Ok(()));
    let v = app.view();
    assert_eq!(is(&v, 1), Some(OnCable::Ours(1)));
    assert_eq!(v.list["nodes"][0]["name"], "Hall Mini");
    f.pull(1);
    app.until("gone from the cable, still in the home", |v| {
        v.cables.is_empty() && v.list["nodes"].as_array().unwrap().len() == 1
    });
    f.plug(1, &m);
    app.until("known again", |v| is(v, 1) == Some(OnCable::Ours(1)));
    app.w.quit();
    // The app started again: the same home
    let again = App::on(d.path(), &f);
    again.until("the home is there again", |v| {
        v.home && is(v, 1) == Some(OnCable::Ours(1))
    });
}

#[test]
fn five_at_once_are_never_mixed_up() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    let ms: Vec<Board> = (0..5).map(|i| mini(10 + i * 10)).collect();
    for (i, m) in ms.iter().enumerate() {
        f.plug(10 + i as u8 * 10, m);
    }
    app.until("all five new", |v| {
        v.cables.iter().filter(|c| c.is == OnCable::New).count() == 5
    });
    for i in (0..5u8).rev() {
        assert_eq!(app.set_up(10 + i * 10, &format!("Mini {i}"), false), Ok(()));
    }
    let v = app.view();
    for i in 0..5u8 {
        let Some(OnCable::Ours(n)) = is(&v, 10 + i * 10) else {
            panic!("{i} is not ours")
        };
        let node = v.list["nodes"]
            .as_array()
            .unwrap()
            .iter()
            .find(|x| x["node"] == n)
            .unwrap();
        assert_eq!(node["name"], format!("Mini {i}"));
        assert_eq!(node["mac"], mac(10 + i * 10).to_lowercase());
    }
}

#[test]
fn somebody_elses_board_is_asked_once_and_left_alone() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.plug(7, &Arc::new(Mutex::new(None)));
    let app = App::on(d.path(), &f);
    std::thread::sleep(LOOK + TURN * 4);
    let k = f.0.lock().unwrap();
    assert_eq!(k.opened[&mac(7)], 1, "opened once");
    assert!(k.written[&mac(7)] < 1500, "only the question");
    drop(k);
    assert!(app.view().cables.is_empty(), "and not shown");
}

#[test]
fn another_homes_mini_asks_and_only_a_yes_takes_it() {
    let (a, b, f) = (dir(), dir(), Fake::default());
    with_home(a.path());
    with_home(b.path());
    let m = mini(1);
    f.plug(1, &m);
    let first = App::on(a.path(), &f);
    first.until("new", |v| is(v, 1) == Some(OnCable::New));
    first.set_up(1, "Mini", false).unwrap();
    first.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    let app = App::on(b.path(), &f);
    app.until("another home's", |v| is(v, 1) == Some(OnCable::Others));
    assert_eq!(
        app.set_up(1, "Mini", false),
        Err("It belongs to another home.".into())
    );
    assert!(app.view().cables[0].ask && app.view().list["nodes"].as_array().unwrap().is_empty());
    assert_eq!(app.set_up(1, "Mini", true), Ok(()));
    assert!(!app.view().cables[0].ask);
}

#[test]
fn pulled_out_in_the_middle_it_is_said_and_works_the_next_time() {
    for after in 1..7 {
        let (d, f) = (dir(), Fake::default());
        with_home(d.path());
        let app = App::on(d.path(), &f);
        let m = mini(1);
        f.plug(1, &m);
        app.until("new", |v| is(v, 1) == Some(OnCable::New));
        f.0.lock().unwrap().pull_after = Some(after);
        let r = app.set_up(1, "Mini", false);
        if r.is_err() {
            assert_eq!(r, Err("The Mini was unplugged.".into()), "after {after}");
        }
        app.until("gone", |v| v.cables.is_empty());
        f.plug(1, &m);
        app.until("there again", |v| is(v, 1).is_some());
        assert_eq!(
            app.set_up(1, "Mini", false),
            Ok(()),
            "after {after}: the next time, without a yes: it is ours"
        );
        assert_eq!(
            app.view().list["nodes"].as_array().unwrap().len(),
            1,
            "one Mini, not two"
        );
    }
}

#[test]
fn a_cable_in_use_by_another_program_is_said() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.0.lock().unwrap().busy.push(mac(1));
    f.plug(1, &mini(1));
    let app = App::on(d.path(), &f);
    let v = app.until("said", |v| !v.cables.is_empty());
    assert!(matches!(&v.cables[0].is, OnCable::Unusable(w) if w.contains("Another program")));
    assert!(app.set_up(1, "Mini", false).is_err());
}

#[test]
fn names_shortcuts_removal_and_what_is_wrong() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Mini", false).unwrap();
    app.act(Do::Rename {
        node: 1,
        name: "Tor".into(),
        room: "Garten".into(),
    })
    .unwrap();
    app.act(Do::Shortcut {
        node: 1,
        button: 2,
        core: 3,
        keys: "CTRL+M".into(),
    })
    .unwrap();
    assert!(app
        .act(Do::Rename {
            node: 1,
            name: " ".into(),
            room: String::new()
        })
        .is_err());
    assert!(app
        .act(Do::Shortcut {
            node: 1,
            button: 1,
            core: 3,
            keys: "CTRL+M".into()
        })
        .is_err());
    assert_eq!(
        app.act(Do::Rename {
            node: 9,
            name: "x".into(),
            room: String::new()
        }),
        Err("no such Mini".into())
    );
    let v = app.view();
    assert_eq!(
        (
            &v.list["nodes"][0]["name"],
            &v.list["nodes"][0]["things"][2]["keys"]
        ),
        (&"Tor".into(), &"CTRL+M".into())
    );
    app.act(Do::Remove { node: 1 }).unwrap();
    assert!(app.view().list["nodes"].as_array().unwrap().is_empty());
    assert_eq!(
        is(&app.view(), 1),
        Some(OnCable::Others),
        "it still has the old key: not ours any more"
    );
    // Neither the file nor the copy from before the change holds it any more
    for n in ["home.key", "home.before.key"] {
        let h = House::read(&std::fs::read(d.path().join(n)).unwrap())
            .unwrap()
            .list();
        assert!(h["nodes"].as_array().unwrap().is_empty(), "{n}");
    }
}

#[test]
fn a_damaged_file_takes_the_copy_and_two_damaged_ones_begin_nothing_new() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    f.plug(1, &mini(1));
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    app.set_up(1, "Mini", false).unwrap();
    app.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    let file = d.path().join("home.key");
    std::fs::write(&file, b"half a fi").unwrap();
    let app = App::on(d.path(), &f);
    app.until("the copy from before is taken", |v| v.home && !v.damaged);
    app.w.quit();
    std::thread::sleep(Duration::from_millis(50));
    std::fs::write(&file, b"x").unwrap();
    std::fs::write(d.path().join("home.before.key"), b"y").unwrap();
    let app = App::on(d.path(), &f);
    app.until("said to be damaged", |v| v.damaged && !v.home);
    assert!(app.act(Do::Remove { node: 1 }).is_err());
    assert_eq!(
        std::fs::read(&file).unwrap(),
        b"x",
        "nothing was written over it"
    );
}

#[test]
fn nothing_happens_nothing_is_drawn() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    f.plug(1, &mini(1));
    let app = App::on(d.path(), &f);
    app.until("new", |v| is(v, 1) == Some(OnCable::New));
    std::thread::sleep(TURN);
    let n = app.changes.load(Ordering::Relaxed);
    std::thread::sleep(TURN * 4);
    assert_eq!(app.changes.load(Ordering::Relaxed), n);
    assert_eq!(
        f.0.lock().unwrap().opened[&mac(1)],
        1,
        "and the port is left alone"
    );
}

#[test]
fn only_well_formed_messages_from_the_page_count() {
    let ok = r#"mini:{"op":"setup","mac":"0a0b0c000001","name":"Hall","room":"","yes":false}"#;
    assert_eq!(
        parse_msg(ok),
        Some(Do::SetUp {
            mac: "0A0B0C000001".into(),
            name: "Hall".into(),
            room: "".into(),
            yes: false
        })
    );
    assert_eq!(
        parse_msg(r#"mini:{"op":"remove","node":3}"#),
        Some(Do::Remove { node: 3 })
    );
    let long = format!(
        r#"mini:{{"op":"rename","node":1,"name":"{}","room":""}}"#,
        "x".repeat(200)
    );
    for bad in [
        "mini:",
        "mini:{}",
        "mini:[1]",
        r#"{"op":"remove","node":3}"#,
        r#"mini:{"op":"remove","node":"3"}"#,
        r#"mini:{"op":"remove","node":99999999999}"#,
        r#"mini:{"op":"setup","mac":"../../etc/pas","name":"a","room":""}"#,
        r#"mini:{"op":"rename","node":1,"name":"a\nb","room":""}"#,
        long.as_str(),
    ] {
        assert_eq!(parse_msg(bad), None, "{bad}");
    }
}

#[test]
fn what_became_of_it_is_told_once_with_a_number() {
    let (d, f) = (dir(), Fake::default());
    with_home(d.path());
    let app = App::on(d.path(), &f);
    assert!(app.act(Do::Remove { node: 9 }).is_err());
    let s = app.view().said;
    assert_eq!((s.no, s.good, s.text.as_str()), (1, false, "No such Mini."));
    assert!(app
        .act(Do::Rename {
            node: 9,
            name: "x".into(),
            room: "".into()
        })
        .is_err());
    assert_eq!(app.view().said.no, 2);
}
