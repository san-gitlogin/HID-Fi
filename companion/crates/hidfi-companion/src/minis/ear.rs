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
    /// Another Mini heard the same voice say the same, and that one's request is done.
    Twin(At),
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

/// One voice in the ears of two Minis is one request. HID-Fi settles most of it while the person still speaks (nearby.h: the nearer
/// one goes on), but "in doubt both go on". Here the whole sentence is there to compare: how loud each 20 ms are.
#[derive(Clone)]
struct Rhythm {
    /// When the place `word` was heard.
    since: Instant,
    word: u16,
    loud: Vec<f32>,
}
impl Rhythm {
    /// Bench only (HIDFI_RHYTHM=1): how loud each 20 ms were, to measure how much alike one voice is at two Minis. No sound, no words.
    fn tell(&self, at: At, h: &Heard) {
        static T0: std::sync::OnceLock<Instant> = std::sync::OnceLock::new();
        if std::env::var_os("HIDFI_RHYTHM").is_none() {
            return;
        }
        let ms = self
            .since
            .saturating_duration_since(*T0.get_or_init(Instant::now))
            .as_millis();
        let what = match h {
            Heard::Nothing(_) => "nothing",
            Heard::Orders(_, o) if o.is_empty() => "no-order",
            Heard::Orders(..) => "order",
            Heard::Task(..) => "task",
            Heard::Stop(_) => "stop",
            _ => "other",
        };
        let l: String = self
            .loud
            .iter()
            .map(|v| format!("{:02x}", (v * 3.0).clamp(0.0, 255.0) as u8))
            .collect();
        log::info!("rhythm {} {ms} {} {what} {l}", at.1, self.word);
    }
    fn piece(&mut self, place: u16, pcm: Option<&[i16]>) {
        let i = place as usize;
        if i > 1000 {
            return;
        }
        if self.loud.len() <= i {
            let last = self.loud.last().copied().unwrap_or(0.0);
            self.loud.resize(i + 1, last);
        }
        if let Some(p) = pcm {
            let mean = p.iter().map(|v| *v as f32).sum::<f32>() / p.len().max(1) as f32;
            let s = p.iter().map(|v| (*v as f32 - mean).powi(2)).sum::<f32>();
            self.loud[i] = 10.0 * (s / p.len().max(1) as f32 + 1.0).log10();
        }
    }
    /// -1 to 1: how much the two get louder and softer together, at the best of the places that the clocks leave open.
    fn alike(&self, o: &Rhythm) -> f32 {
        let when = |r: &Rhythm, o: &Rhythm| r.since.saturating_duration_since(o.since).as_millis();
        let apart = (when(o, self) as i32 - when(self, o) as i32) / 20;
        let from = self.word as i32 + apart - o.word as i32; // o's place i was heard at our place i + from
        let (x, y) = (fine(&self.loud), fine(&o.loud));
        (from - 25..=from + 25)
            .map(|d| {
                let both: Vec<(f32, f32)> = y
                    .iter()
                    .enumerate()
                    .filter_map(|(i, y)| {
                        let k = usize::try_from(i as i32 + d).ok()?;
                        Some((*x.get(k)?, *y))
                    })
                    .collect();
                together(&both)
            })
            .fold(-1.0, f32::max)
    }
}
/// Only the quick ups and downs, syllable by syllable. That somebody speaks at all, and stops, is much alike for any two people.
fn fine(x: &[f32]) -> Vec<f32> {
    let mut by = x.to_vec();
    by.sort_by(f32::total_cmp);
    let floor = by.get(by.len() * 95 / 100).copied().unwrap_or(0.0) - 15.0;
    let x: Vec<f32> = x.iter().map(|v| v.max(floor)).collect();
    (0..x.len())
        .map(|i| {
            let near = &x[i.saturating_sub(8)..(i + 9).min(x.len())];
            x[i] - near.iter().sum::<f32>() / near.len() as f32
        })
        .collect()
}
/// The correlation; less than a second and a half says nothing.
fn together(x: &[(f32, f32)]) -> f32 {
    if x.len() < 75 {
        return -1.0;
    }
    let n = x.len() as f32;
    let (a, b) = x
        .iter()
        .fold((0.0, 0.0), |s, v| (s.0 + v.0 / n, s.1 + v.1 / n));
    let (mut ab, mut aa, mut bb) = (0.0f32, 1e-6f32, 1e-6f32);
    for (p, q) in x {
        ab += (p - a) * (q - b);
        aa += (p - a).powi(2);
        bb += (q - b).powi(2);
    }
    ab / (aa * bb).sqrt()
}
/// From here on it is one voice. Measured in a room with two Minis (D-80).
const ONE_VOICE: f32 = 0.75;
/// So long a request for the computer waits for the other Mini's, that may be understood better.
const TWIN: Duration = Duration::from_millis(2500);
struct Over {
    at: At,
    rhythm: Rhythm,
    done: bool,
    when: Instant,
}
struct Held {
    heard: Heard,
    at: At,
    rhythm: Rhythm,
    until: Instant,
}
fn twins(a: At, x: &Rhythm, b: At, y: &Rhythm) -> bool {
    if a.1 == b.1 {
        return false;
    }
    let r = x.alike(y);
    log::info!("Minis {} and {}: {:.2} alike", a.1, b.1, r);
    r >= ONE_VOICE
}

struct Call {
    rhythm: Rhythm,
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
/// "Turn on the kitchen light", and this home has none: that is no work for the computer. (The AI opened Apple's Home app for it.)
fn for_a_home(text: &str) -> bool {
    const DO: [&str; 8] = [
        "turn", "switch", "dim", "set", "close", "open", "raise", "lower",
    ];
    const WHAT: [&str; 24] = [
        "light",
        "lights",
        "lamp",
        "lamps",
        "bulb",
        "bulbs",
        "fan",
        "fans",
        "curtain",
        "curtains",
        "blind",
        "blinds",
        "shutter",
        "shutters",
        "heater",
        "heating",
        "thermostat",
        "socket",
        "plug",
        "pump",
        "sprinkler",
        "chandelier",
        "lantern",
        "awning",
    ];
    const ELSE: [&str; 12] = [
        "app", "tab", "window", "page", "file", "folder", "photo", "video", "document", "website",
        "song", "email",
    ];
    let w = plain(text);
    let has = |l: &[&str]| w.iter().any(|x| l.contains(&x.as_str()));
    w.iter().take(3).any(|x| DO.contains(&x.as_str())) && has(&WHAT) && !has(&ELSE)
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
    if plain(text).len() >= 2 && acts.iter().all(|a| a["is"] == "unknown") && !for_a_home(text) {
        return Heard::Task(at, text.to_string());
    }
    Heard::Orders(at, orders(acts, yes == Some(true)))
}

fn run(engines: Engines, rx: Receiver<In>, tx: Sender<Heard>) {
    let mut engine: Option<Box<dyn Engine>> = None;
    let mut house: Option<House> = None;
    let mut calls: BTreeMap<At, Call> = BTreeMap::new();
    let (mut overs, mut held): (Vec<Over>, Vec<Held>) = (vec![], vec![]);
    loop {
        // With nobody speaking it sleeps until somebody does.
        let wait = if calls.is_empty() && held.is_empty() {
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
                            rhythm: Rhythm {
                                since: Instant::now(),
                                word,
                                loud: vec![],
                            },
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
                        c.rhythm.piece(place, pcm.as_deref());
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
        overs.retain(|o| o.when.elapsed() < Duration::from_secs(8));
        // A request for the computer that waited for its twin: done there, or it is this one's turn now
        for h in std::mem::take(&mut held) {
            let done = overs
                .iter()
                .any(|o| o.done && twins(h.at, &h.rhythm, o.at, &o.rhythm));
            let open = calls
                .iter()
                .any(|(at, c)| twins(h.at, &h.rhythm, *at, &c.rhythm));
            let heard = if done {
                Heard::Twin(h.at)
            } else if open && Instant::now() < h.until {
                held.push(h);
                continue;
            } else {
                overs.push(Over {
                    at: h.at,
                    rhythm: h.rhythm,
                    done: true,
                    when: Instant::now(),
                });
                h.heard
            };
            if tx.send(heard).is_err() {
                return;
            }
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
            let Some(c) = calls.remove(&at) else { continue };
            c.rhythm.tell(at, &heard);
            let done = match &heard {
                Heard::Orders(_, o) => !o.is_empty(),
                Heard::Task(..) | Heard::Stop(_) => true,
                _ => false,
            };
            let twin = done
                && overs
                    .iter()
                    .any(|o| o.done && twins(at, &c.rhythm, o.at, &o.rhythm));
            if !twin
                && matches!(heard, Heard::Task(..))
                && calls
                    .iter()
                    .any(|(b, d)| twins(at, &c.rhythm, *b, &d.rhythm))
            {
                held.push(Held {
                    heard,
                    at,
                    rhythm: c.rhythm,
                    until: Instant::now() + TWIN,
                });
                continue;
            }
            overs.push(Over {
                at,
                rhythm: c.rhythm,
                done,
                when: Instant::now(),
            });
            if tx.send(if twin { Heard::Twin(at) } else { heard }).is_err() {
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
