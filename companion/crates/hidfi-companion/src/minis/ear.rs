//! What is said at a Mini, from sound to orders. A thread of its own: writing down takes up to a second, and the lines to the
//! HID-Fis must go on meanwhile. It has a copy of the home for the names. Nothing heard is kept, and no word goes to the log.
use hidfi_mini::home::House;
use hidfi_mini::judge::{over, Engine, Judge, Out, Sense};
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
}
#[derive(Debug, PartialEq, Eq)]
pub enum Heard {
    /// Nobody had called.
    Nothing(At),
    /// All that was asked for; empty: it was not understood, or may not be done by voice alone.
    Orders(At, Vec<Order>),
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
        over(t, !a.is_empty() && a.iter().all(|x| x["is"] != "unknown"))
    }
    /// A Mini has no voice yet to ask with: what needs a yes is not done.
    fn asks(&mut self, _: &str) -> Option<String> {
        None
    }
}
/// The orders of a sentence. One part that is not a plain order, and none of it is done: half a request is another one.
pub fn orders(acts: &[serde_json::Value]) -> Vec<Order> {
    let all: Option<Vec<Order>> = acts
        .iter()
        .map(|x| {
            let n = |k: &str| x[k].as_i64().and_then(|v| i32::try_from(v).ok());
            (x["is"] == "set").then_some(())?;
            Some(Order {
                node: n("node")?,
                thing: n("thing")?,
                value: n("value")?,
            })
        })
        .collect();
    all.unwrap_or_default()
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
                Out::NoCall { .. } | Out::Ask(_) => Heard::Nothing(at),
                Out::Done { text, .. } => Heard::Orders(at, orders(&names.acts(&text))),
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
