//! Conversations on a time line: what is said from when to when; the engine writes down exactly what lies in the sound it is given.
use super::*;

/// Each word of the script is a tone of its own: the engine reads them back from the samples, however loud, wherever they were cut.
struct Script(Vec<(f32, f32, &'static str)>);
impl Script {
    fn at(&self, k: usize) -> i16 {
        let t = k as f32 / RATE as f32;
        self.0
            .iter()
            .position(|w| t >= w.0 && t < w.1)
            .map_or(0, |i| {
                if (k / (i + 4)).is_multiple_of(2) {
                    3000
                } else {
                    -3000
                }
            })
    }
}
#[derive(Default)]
struct Ear {
    words: Vec<&'static str>,
    writes: Vec<String>,
    searches: usize,
}
impl Ear {
    /// From, to, which word.
    fn runs(&self, x: &[f32]) -> Vec<(usize, usize, usize)> {
        let mut out: Vec<(usize, usize, usize)> = vec![];
        let (mut i, mut since) = (0, 0);
        while i < x.len() {
            if x[i].abs() < 0.3 {
                i += 1;
                since = i;
                continue;
            }
            let up = x[i] > 0.0;
            let from = i;
            while i < x.len() && x[i].abs() >= 0.3 && (x[i] > 0.0) == up {
                i += 1;
            }
            let half = i - from;
            // The first and the last half wave of a word may be cut: they belong to their neighbour
            match out.last_mut() {
                Some(l)
                    if l.1 == from
                        && (l.2 == half || half < 4 || i >= x.len() || x[i].abs() < 0.3) =>
                {
                    l.1 = i
                }
                _ if half >= 4 && since != from => out.push((from, i, half)),
                _ => {}
            }
        }
        out.retain(|r| r.1 - r.0 > 200);
        out.iter().map(|r| (r.0, r.1, r.2 - 4)).collect()
    }
}
impl Engine for Ear {
    fn spoken(&mut self, x: &[f32]) -> Vec<(f32, f32)> {
        self.searches += 1;
        let mut out: Vec<(f32, f32)> = vec![];
        for (a, b, _) in self.runs(x) {
            let (a, b) = (a as f32 / RATE as f32, b as f32 / RATE as f32);
            match out.last_mut() {
                Some(l) if a - l.1 < 0.1 => l.1 = b,
                _ => out.push((a, b)),
            }
        }
        out
    }
    fn write(&mut self, x: &[f32], names: &[String]) -> Vec<Word> {
        self.writes.push(names.join(", "));
        let word = |r: (usize, usize, usize)| Word {
            text: self.words[r.2].into(),
            from: r.0 as f32 / RATE as f32,
            to: r.1 as f32 / RATE as f32,
        };
        self.runs(x).into_iter().map(word).collect()
    }
}
#[derive(Default)]
struct Home {
    asks: bool,
}
impl Sense for Home {
    fn names(&mut self) -> Vec<String> {
        vec!["desk lamp".into(), "hall".into()]
    }
    fn ready(&mut self, t: &str) -> f32 {
        over(t, plain(t).contains(&"light".to_string()))
    }
    fn asks(&mut self, _: &str) -> Option<String> {
        self.asks.then(|| "Really?".to_string())
    }
}
/// The call is noticed at 1 s of the sound. -> what came out, when, how often something was written down
fn talk(
    script: Vec<(f32, f32, &'static str)>,
    asks: bool,
    cut: f32,
    again: &[(f32, u16)],
) -> (Vec<(f32, Out)>, Vec<String>) {
    let words = script.iter().map(|w| w.2).collect();
    let s = Script(script);
    let (mut ear, mut home, mut j, mut out) = (
        Ear {
            words,
            ..Default::default()
        },
        Home { asks },
        Judge::new(50),
        vec![],
    );
    for p in 0..1500u16 {
        let t = p as f32 * PLACE;
        if t < cut {
            let pcm: Vec<i16> = (0..320).map(|i| s.at(p as usize * 320 + i)).collect();
            j.sound(p, Some(&pcm));
        }
        let ag = again
            .iter()
            .filter(|a| a.0 <= t)
            .map(|a| a.1)
            .max()
            .unwrap_or(0);
        if t < 1.0 {
            continue; // the Mini sends what was before the word in one go
        }
        match j.step(t - 1.0, t >= cut, ag, &mut ear, &mut home) {
            Some(Out::Ask(q)) => {
                out.push((t, Out::Ask(q)));
                j.asked(t - 1.0);
            }
            Some(o) => {
                assert!(
                    ear.searches as f32 <= t / 0.06 + 3.0,
                    "{} searches in {t} s: each takes all of the sound, so only for something new",
                    ear.searches
                );
                out.push((t, o));
                return (out, ear.writes);
            }
            None => {}
        }
    }
    panic!("it never ends: {out:?}");
}
fn done(o: &Out) -> (&str, Option<bool>) {
    match o {
        Out::Done { text, yes, .. } => (text, *yes),
        _ => panic!("{o:?}"),
    }
}
const FOREVER: f32 = 99.0;

#[test]
fn the_same_sentences_as_in_the_bench() {
    for (t, want) in [
        ("Hi ESP, turn on the light.", Some("turn on the light.")),
        ("Hi, E.S.P. Stop", Some("Stop")),
        ("ESP close it", Some("close it")),
        ("Hi ESP", Some("")),
        ("High season.", None),
        ("especially now", None),
        ("Hi Esperanza, come", None),
        ("Lie, ESP, stop", Some("stop")),
        ("5 ESP go", Some("go")),
        ("I see ESP, go", Some("go")),
        ("I-E-S-T, go", Some("go")),
        ("I have a new ESP board", None),
        ("The estate", None),
        ("He is easy", None),
        ("He expects so", None),
        ("Yes, please", None),
        ("", None),
        ("DSP turn on the fan", Some("turn on the fan")),
        ("DESP close it", Some("close it")),
        ("AESP go", Some("go")),
        (
            "IESP closed the bedroom curtains.",
            Some("closed the bedroom curtains."),
        ),
        (
            "ISP turn on the kitchen light.",
            Some("turn on the kitchen light."),
        ),
        ("I ESP go", Some("go")),
        ("HESP go", Some("go")),
        ("I speak to an amp.", None),
        ("Crisp bread is nice", None),
        ("The ISP called me", None),
        ("Hey ESP go", Some("go")),
        ("Day ESP, go", Some("go")),
        ("ASAP please", None),
        ("As people say", None),
        ("Desperate", None),
        ("The dispute", None),
        ("SP go", None),
    ] {
        assert_eq!(called(t).as_deref(), want, "{t}");
    }
    for (t, want) in [
        ("Yes.", true),
        ("Yes, please!", true),
        ("Yes, I'm sure.", true),
        ("Yes, but not now", false),
        ("", false),
        ("Yesterday", false),
        ("No.", false),
        ("Is it sure?", false),
    ] {
        assert_eq!(yes(t), want, "{t}");
    }
    for (t, whole, want) in [
        ("turn on the light", true, QUIET),
        ("turn on the", true, OPEN),
        ("turn on", true, OPEN),
        ("open the safe", false, OPEN),
        ("set it to twenty", true, 1.4),
        ("set it to 21.", true, 1.4),
        ("set the light to 50", true, 1.4),
        ("set the light to 50%.", true, QUIET),
        ("", true, OPEN),
    ] {
        assert_eq!(over(t, whole), want, "{t}");
    }
}

#[test]
fn a_request_said_straight_on() {
    let (o, w) = talk(
        vec![(0.4, 1.0, "Hi ESP"), (1.2, 2.6, "turn on the light")],
        false,
        FOREVER,
        &[],
    );
    assert_eq!((o.len(), done(&o[0].1)), (1, ("turn on the light", None)));
    assert!(
        (3.36..3.6).contains(&o[0].0),
        "0.8 s after the last word, not {}",
        o[0].0 - 2.6
    );
    assert_eq!(
        w.last().unwrap(),
        "Hi ESP, Hey ESP, ESP, desk lamp, hall",
        "written down with the names of this home"
    );
}

#[test]
fn somebody_who_thinks_after_the_call_and_in_the_middle() {
    let (o, _) = talk(
        vec![
            (0.4, 1.0, "Hi ESP"),
            (4.5, 5.2, "turn on"),
            (7.0, 7.6, "the light"),
        ],
        false,
        FOREVER,
        &[],
    );
    assert_eq!((o.len(), done(&o[0].1).0), (1, "turn on the light"));
    // The longest pause inside was 1.8 s: 2 s of silence now, not 0.8
    assert!((9.5..9.8).contains(&o[0].0), "{}", o[0].0);
}

#[test]
fn only_the_call_and_nothing_more() {
    let (o, _) = talk(vec![(0.4, 1.0, "Hi ESP")], false, FOREVER, &[]);
    assert_eq!(done(&o[0].1).0, "");
    assert!((6.5..7.6).contains(&o[0].0), "{}", o[0].0);
}

#[test]
fn no_call_is_thrown_away_after_a_second_and_a_half() {
    let (o, w) = talk(
        vec![(0.4, 1.0, "High season"), (1.1, 6.0, "is over now")],
        false,
        FOREVER,
        &[],
    );
    assert_eq!(o[0].1, Out::NoCall { place: 50 });
    assert!(
        (2.4..2.6).contains(&o[0].0) && w.len() == 2,
        "{} {w:?}",
        o[0].0
    );
}

#[test]
fn the_real_call_while_a_false_one_is_open() {
    let (o, _) = talk(
        vec![
            (0.4, 1.0, "High season"),
            (1.9, 2.4, "Hi ESP"),
            (2.6, 3.4, "light on"),
        ],
        false,
        FOREVER,
        &[(2.4, 120)],
    );
    assert_eq!(o.len(), 1);
    assert!(matches!(&o[0].1, Out::Done { place: 120, .. }), "{o:?}");
}

#[test]
fn silence_is_not_a_call() {
    let (o, w) = talk(vec![], false, FOREVER, &[]);
    assert_eq!(o[0].1, Out::NoCall { place: 50 });
    assert_eq!(
        w, ["Hi ESP, Hey ESP, ESP"; 2],
        "looked at twice, listening for the call"
    );
}

#[test]
fn a_question_is_asked_and_only_a_clear_yes_counts() {
    for (said, want) in [("yes please", true), ("yes but later", false)] {
        let (o, w) = talk(
            vec![(0.4, 1.0, "Hi ESP"), (1.2, 2.6, "light"), (4.4, 5.0, said)],
            true,
            FOREVER,
            &[],
        );
        assert_eq!(o[0].1, Out::Ask("Really?".into()));
        assert_eq!(done(&o[1].1), ("light", Some(want)), "{said}");
        assert_eq!(
            w.last().unwrap(),
            "",
            "an answer is heard without any names"
        );
    }
    let (o, _) = talk(
        vec![(0.4, 1.0, "Hi ESP"), (1.2, 2.6, "light")],
        true,
        FOREVER,
        &[],
    );
    assert_eq!(done(&o[1].1), ("light", Some(false)), "silence is a no");
    assert!((9.0..10.0).contains(&o[1].0), "{}", o[1].0);
}

#[test]
fn a_mini_that_goes_away_in_the_middle_ends_it() {
    let (o, _) = talk(
        vec![(0.4, 1.0, "Hi ESP"), (1.2, 2.6, "turn on the light")],
        false,
        2.8,
        &[],
    );
    assert!(o[0].0 < 3.0);
    assert_eq!(done(&o[0].1).0, "turn on the light");
    let (o, _) = talk(vec![(0.4, 1.0, "High season")], false, 1.2, &[]);
    assert!(matches!(o[0].1, Out::NoCall { .. }));
}

#[test]
fn talking_without_end_is_ended() {
    let (o, _) = talk(
        vec![(0.4, 1.0, "Hi ESP"), (1.2, 40.0, "turn on the light and")],
        false,
        FOREVER,
        &[],
    );
    assert!((13.9..14.3).contains(&o[0].0), "{}", o[0].0);
}

/// The call was sure at the first look; at the next one it is written in another way, or not at all. The request is the same.
#[test]
fn a_request_is_not_lost_when_the_call_is_written_otherwise() {
    let w = |l: &[(&str, f32, f32)]| -> Vec<Word> {
        l.iter()
            .map(|w| Word {
                text: w.0.into(),
                from: w.1,
                to: w.2,
            })
            .collect()
    };
    let rest = [("open", 1.3, 1.5), ("the", 1.5, 1.6), ("door.", 1.6, 2.0)];
    for call in [
        &[("Hi", 0.3, 0.5), ("ESP,", 0.5, 1.1)][..],
        &[("EST,", 0.4, 1.1)],
        &[("Hi,", 0.2, 0.4), ("Les", 0.4, 0.7), ("P.", 0.7, 1.15)],
        &[],
    ] {
        let all = w(&[call, &rest].concat());
        assert_eq!(request(&all, 1.0), "open the door.", "{call:?}");
        assert_eq!(request(&w(call), 1.0), "", "{call:?}");
    }
}
