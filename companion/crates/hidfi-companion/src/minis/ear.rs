//! What is said at a Mini, from sound to orders. A thread of its own: writing down takes up to a second, and the lines to the
//! HID-Fis must go on meanwhile. It has a copy of the home for the names. Nothing heard is kept, and no word goes to the log.
use hidfi_mini::home::House;
use hidfi_mini::judge::{over, plain, Engine, Judge, Out, Sense, QUIET};
use std::collections::BTreeMap;
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::time::{Duration, Instant};
use zeroize::Zeroizing;

/// `None`: the speech model is not there yet.
pub type Engines = Box<dyn Fn() -> Option<Box<dyn Engine>> + Send>;
/// Which call: the line it came over, the Mini, its number.
pub type At = (usize, i32, u32);

pub enum In {
    /// The home as it is now.
    Home(Zeroizing<Vec<u8>>),
    Open {
        at: At,
        word: u16,
    },
    Sound {
        at: At,
        place: u16,
        pcm: Option<Vec<i16>>,
    },
    Again {
        at: At,
        place: u16,
    },
    Cut {
        at: At,
    },
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Order {
    pub node: i32,
    pub thing: i32,
    pub value: i32,
    /// The person was asked back, and said yes.
    pub yes: bool,
}
#[derive(Debug, PartialEq, Eq)]
pub enum Heard {
    /// Nobody had called.
    Nothing(At),
    /// All that was asked for; empty: it was not understood, or may not be done by voice alone.
    Orders(At, Vec<Order>),
    /// Nothing for the home: the words, for the computer itself. They are never logged.
    Task(At, String),
    /// "Stop", and nothing else.
    Stop(At),
    /// It listens for a yes now: the Mini's light asks. The call goes on.
    Asks(At),
    /// That was no yes.
    Refused(At),
}
pub struct Ear {
    pub tx: Sender<In>,
    pub rx: Receiver<Heard>,
}
impl Ear {
    pub fn start(engines: Engines) -> Ear {
        let ((tx, inn), (out, rx)) = (channel(), channel());
        std::thread::Builder::new()
            .name("minis' ear".into())
            .spawn(move || run(engines, inn, out))
            .expect("the ear's thread");
        Ear { tx, rx }
    }
}

struct Call {
    judge: Judge,
    since: Instant,
    cut: bool,
    again: u16,
}
struct Names<'a> {
    house: Option<&'a mut House>,
    room: String,
}
impl Names<'_> {
    fn acts(&mut self, t: &str) -> Vec<serde_json::Value> {
        let one_line = t.split_whitespace().collect::<Vec<_>>().join(" ");
        let v = self
            .house
            .as_mut()
            .map(|h| h.acts(&self.room, &one_line))
            .unwrap_or_default();
        v.as_array().cloned().unwrap_or_default()
    }
}
impl Sense for Names<'_> {
    fn names(&mut self) -> String {
        self.house.as_mut().map(|h| h.names()).unwrap_or_default()
    }
    fn ready(&mut self, t: &str) -> f32 {
        let a = self.acts(t);
        patience(t, &a)
    }
    /// Something that wants a yes first (things.h danger 2), and nothing else in the sentence that cannot be done anyway.
    fn asks(&mut self, t: &str) -> Option<String> {
        let a = self.acts(t);
        let may = a.iter().all(|x| x["is"] == "set" || x["is"] == "confirm");
        (may && a.iter().any(|x| x["is"] == "confirm")).then(|| "?".to_string())
    }
}
/// The orders of a sentence. One part that is not a plain order, and none of it is done: half a request is another one.
pub fn orders(acts: &[serde_json::Value], yes: bool) -> Vec<Order> {
    let all: Option<Vec<Order>> = acts
        .iter()
        .map(|x| {
            let n = |k: &str| x[k].as_i64().and_then(|v| i32::try_from(v).ok());
            let asked = x["is"] == "confirm" && yes;
            (x["is"] == "set" || asked).then_some(())?;
            Some(Order {
                node: n("node")?,
                thing: n("thing")?,
                value: n("value")?,
                yes: asked,
            })
        })
        .collect();
    all.unwrap_or_default()
}

/// After how much silence this is all: "stop" at once; what the home understands as judge.rs says; a half order to the home
/// ("set the bedroom ...") 3 s; anything else is for the computer, and people think while they say it: 1.5 s.
pub fn patience(text: &str, acts: &[serde_json::Value]) -> f32 {
    if is_stop(text) {
        return QUIET;
    }
    let whole = !acts.is_empty() && acts.iter().all(|x| x["is"] != "unknown");
    let w = plain(text);
    let home = ["turn", "switch", "set", "dim", "close"]
        .iter()
        .any(|v| w.iter().any(|x| x == v));
    if whole || home || w.len() < 2 {
        over(text, whole)
    } else {
        over(text, true).max(1.5)
    }
}
fn is_stop(text: &str) -> bool {
    matches!(
        plain(text).join(" ").as_str(),
        "stop" | "stop it" | "stop that" | "cancel" | "cancel that" | "never mind" | "please stop"
    )
}
/// What a whole sentence is for. Only what the home understands nothing of is for the computer: a lamp that is asked about, a
/// door that may not be opened by voice or an order with an "if" is the home's, and stays undone.
pub fn meant(at: At, text: &str, acts: &[serde_json::Value], yes: Option<bool>) -> Heard {
    if yes == Some(false) {
        return Heard::Refused(at);
    }
    if is_stop(text) {
        return Heard::Stop(at);
    }
    if plain(text).len() >= 2 && acts.iter().all(|a| a["is"] == "unknown") {
        return Heard::Task(at, text.to_string());
    }
    Heard::Orders(at, orders(acts, yes == Some(true)))
}

fn run(engines: Engines, rx: Receiver<In>, tx: Sender<Heard>) {
    let mut engine: Option<Box<dyn Engine>> = None;
    let mut house: Option<House> = None;
    let mut calls: BTreeMap<At, Call> = BTreeMap::new();
    loop {
        // With nobody speaking it sleeps until somebody does.
        let wait = if calls.is_empty() {
            Duration::from_secs(3600)
        } else {
            Duration::from_millis(10)
        };
        let mut next = match rx.recv_timeout(wait) {
            Ok(m) => Some(m),
            Err(RecvTimeoutError::Timeout) => None,
            Err(RecvTimeoutError::Disconnected) => return,
        };
        while let Some(m) = next {
            match m {
                In::Home(b) => house = House::read(&b),
                In::Open { at, word } => {
                    // The same Mini called again: what it said before is over
                    calls.retain(|k, _| (k.0, k.1) != (at.0, at.1));
                    calls.insert(
                        at,
                        Call {
                            judge: Judge::new(word),
                            since: Instant::now(),
                            cut: false,
                            again: 0,
                        },
                    );
                }
                In::Sound { at, place, pcm } => {
                    if let Some(c) = calls.get_mut(&at) {
                        c.judge.sound(place, pcm.as_deref());
                    }
                }
                In::Again { at, place } => {
                    if let Some(c) = calls.get_mut(&at) {
                        c.again = c.again.max(place);
                    }
                }
                In::Cut { at } => {
                    if let Some(c) = calls.get_mut(&at) {
                        c.cut = true;
                    }
                }
            }
            next = rx.try_recv().ok();
        }
        if calls.is_empty() {
            continue;
        }
        if engine.is_none() {
            engine = engines();
        }
        let Some(e) = engine.as_mut() else {
            for (at, _) in std::mem::take(&mut calls) {
                let _ = tx.send(Heard::Nothing(at));
            }
            continue;
        };
        for at in calls.keys().copied().collect::<Vec<_>>() {
            let c = calls.get_mut(&at).expect("just listed");
            let room = house
                .as_mut()
                .and_then(|h| room_of(h, at.1))
                .unwrap_or_default();
            let mut names = Names {
                house: house.as_mut(),
                room,
            };
            let Some(out) = c.judge.step(
                c.since.elapsed().as_secs_f32(),
                c.cut,
                c.again,
                &mut **e,
                &mut names,
            ) else {
                continue;
            };
            let heard = match out {
                Out::NoCall { .. } => Heard::Nothing(at),
                Out::Ask(_) => {
                    c.judge.asked(c.since.elapsed().as_secs_f32());
                    let _ = tx.send(Heard::Asks(at));
                    continue;
                }
                Out::Done { text, yes, .. } => {
                    let acts = names.acts(&text);
                    meant(at, &text, &acts, yes)
                }
            };
            calls.remove(&at);
            if tx.send(heard).is_err() {
                return;
            }
        }
    }
}
fn room_of(h: &mut House, node: i32) -> Option<String> {
    let l = h.list();
    let n = l["nodes"].as_array()?.iter().find(|n| n["node"] == node)?;
    n["room"].as_str().map(str::to_string)
}
