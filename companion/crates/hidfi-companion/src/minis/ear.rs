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
    /// The computer waits for an answer, or no longer: then one word is a whole sentence.
    Asks(bool),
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
/// The correlation; less than a second says nothing.
fn together(x: &[(f32, f32)]) -> f32 {
    if x.len() < 50 {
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
/// One voice comes to both at the same moment: their words were 46 to 197 ms apart in a room with two Minis (D-80). Within this it is one
/// voice if anything else speaks for it, too; the rhythm of one voice was 0.42 to 0.94 alike, that of others 0.2, one in twenty over 0.40.
const SAME_MOMENT: Duration = Duration::from_millis(400);
const MAYBE: f32 = 0.40;
/// Not at the same moment (one of the two noticed only the second call): the rhythm alone has to be beyond doubt.
const NEARBY: Duration = Duration::from_millis(1500);
const SURE: f32 = 0.65;
/// So long a request for the computer waits for the other Mini's, that may be understood better.
const TWIN: Duration = Duration::from_millis(2500);
/// A request, for comparing: its Mini, its sound, its words. The words are forgotten with it, after seconds.
#[derive(Clone)]
struct Said {
    at: At,
    rhythm: Rhythm,
    words: Vec<String>,
}
impl Said {
    fn new(at: At, rhythm: Rhythm, h: &Heard, text: &str) -> Said {
        let words = if matches!(h, Heard::Nothing(_)) {
            vec![]
        } else {
            plain(text)
        };
        Said { at, rhythm, words }
    }
    fn apart(&self, o: &Rhythm) -> Duration {
        let (a, b) = (self.rhythm.since, o.since);
        a.saturating_duration_since(b)
            .max(b.saturating_duration_since(a))
    }
    /// The same person said this to both Minis.
    fn twin(&self, o: &Said) -> bool {
        if self.at.1 == o.at.1 || self.apart(&o.rhythm) > NEARBY {
            return false;
        }
        let alike = self.rhythm.alike(&o.rhythm);
        if self.apart(&o.rhythm) > SAME_MOMENT {
            return alike >= SURE;
        }
        alike >= MAYBE || shared(&self.words, &o.words) >= 0.5
    }
}
/// How much of the shorter sentence is in the other one, too, 0 to 1.
fn shared(a: &[String], b: &[String]) -> f32 {
    let (a, b) = if a.len() <= b.len() { (a, b) } else { (b, a) };
    if a.is_empty() {
        return 0.0;
    }
    a.iter().filter(|w| b.contains(w)).count() as f32 / a.len() as f32
}
struct Over {
    said: Said,
    done: bool,
    when: Instant,
}
struct Held {
    heard: Heard,
    said: Said,
    until: Instant,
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
    /// Something was asked: a short answer is whole.
    asks: bool,
    room: String,
}
/// The words that make the home say "later", which it cannot (meaning.h).
const WHEN: [&str; 27] = [
    "if", "when", "until", "till", "after", "before", "later", "while", "once", "every", "minute",
    "minutes", "second", "seconds", "hour", "hours", "tomorrow", "tonight", "morning", "evening",
    "oclock", "am", "pm", "soon", "for", "in", "at",
];
impl Names<'_> {
    /// What a sentence means here. One with a time in it is the home's only if the rest of it is: "turn on the lamp in ten minutes" is, and
    /// stays undone; "what is the weather tomorrow" is the computer's. Before, each word like that made it the home's.
    fn acts(&mut self, t: &str) -> Vec<serde_json::Value> {
        let a = self.means(t);
        if !a.iter().any(|x| x["is"] == "later") {
            return a;
        }
        let rest: Vec<String> = plain(t)
            .into_iter()
            .filter(|w| !WHEN.contains(&w.as_str()))
            .collect();
        let b = self.means(&rest.join(" "));
        if b.iter().all(|x| x["is"] == "unknown") {
            b
        } else {
            a
        }
    }
    fn means(&mut self, t: &str) -> Vec<serde_json::Value> {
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
    fn names(&mut self) -> Vec<String> {
        // Of a big home, what is in this room first: that is what people talk about here
        let mut l = self.house.as_mut().map(|h| h.names()).unwrap_or_default();
        let room = self.room.to_lowercase();
        l.sort_by_key(|n| room.is_empty() || !n.contains(&room));
        l.truncate(OF_HOME);
        l.extend_from_slice(common_words());
        l
    }
    fn ready(&mut self, t: &str) -> f32 {
        if self.asks && !plain(t).is_empty() && plain(t).len() <= 3 {
            return QUIET;
        }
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
/// So many names of a home; the engine takes 64 in all.
const OF_HOME: usize = 30;
/// What people ask a computer and a home for, and the names of the programs here: without them "open Chrome" was written "open front".
fn common_words() -> &'static [String] {
    static W: std::sync::OnceLock<Vec<String>> = std::sync::OnceLock::new();
    W.get_or_init(|| {
        let say = [
            "turn on",
            "turn off",
            "turn everything off",
            "set the",
            "set a timer",
            "open the",
            "close the",
            "downloads folder",
        ];
        let mut w: Vec<String> = say
            .into_iter()
            .chain([
                "Chrome",
                "Safari",
                "Firefox",
                "Mail",
                "Spotify",
                "WhatsApp",
                "YouTube",
                "calculator",
                "screenshot",
            ])
            .map(String::from)
            .collect();
        for n in programs(std::path::Path::new("/Applications")) {
            if !w.iter().any(|a| n.contains(a.as_str())) {
                w.push(n);
            }
        }
        w
    })
}
/// The programs in a folder, by names that can be said: letters, at most three words. None where there is no such folder.
pub(super) fn programs(dir: &std::path::Path) -> Vec<String> {
    let mut l: Vec<String> = std::fs::read_dir(dir)
        .into_iter()
        .flatten()
        .flatten()
        .filter_map(|e| Some(e.file_name().to_str()?.strip_suffix(".app")?.to_string()))
        .filter(|n| {
            n.len() > 2
                && n.split(' ').count() <= 3
                && n.chars().all(|c| c.is_ascii_alphabetic() || c == ' ')
        })
        .collect();
    l.sort();
    l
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
    const WHAT: [&str; 25] = [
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
        "everything",
    ];
    const ELSE: [&str; 12] = [
        "app", "tab", "window", "page", "file", "folder", "photo", "video", "document", "website",
        "song", "email",
    ];
    let w = plain(text);
    let has = |l: &[&str]| w.iter().any(|x| l.contains(&x.as_str()));
    w.iter().take(3).any(|x| DO.contains(&x.as_str())) && has(&WHAT) && !has(&ELSE)
}
/// One word is no request, but it may be an answer.
pub fn short(text: &str) -> bool {
    plain(text).len() < 2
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
    if !plain(text).is_empty() && acts.iter().all(|a| a["is"] == "unknown") && !for_a_home(text) {
        return Heard::Task(at, text.to_string());
    }
    Heard::Orders(at, orders(acts, yes == Some(true)))
}

fn run(engines: Engines, rx: Receiver<In>, tx: Sender<Heard>) {
    let mut engine: Option<Box<dyn Engine>> = None;
    let mut house: Option<House> = None;
    let mut asks = false;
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
                In::Asks(a) => asks = a,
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
        let open = |calls: &BTreeMap<At, Call>, s: &Said| {
            calls
                .iter()
                .any(|(at, c)| at.1 != s.at.1 && s.apart(&c.rhythm) <= SAME_MOMENT)
        };
        for h in std::mem::take(&mut held) {
            if open(&calls, &h.said) && Instant::now() < h.until {
                held.push(h);
                continue;
            }
            let twin = overs.iter().any(|o| o.done && o.said.twin(&h.said));
            let heard = if twin {
                Heard::Twin(h.said.at)
            } else {
                h.heard
            };
            overs.push(Over {
                said: h.said,
                done: !twin,
                when: Instant::now(),
            });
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
                asks,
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
            let mut words = String::new();
            let heard = match out {
                Out::NoCall { .. } => Heard::Nothing(at),
                Out::Ask(_) => {
                    c.judge.asked(c.since.elapsed().as_secs_f32());
                    let _ = tx.send(Heard::Asks(at));
                    continue;
                }
                Out::Done { text, yes, .. } => {
                    let acts = names.acts(&text);
                    let h = meant(at, &text, &acts, yes);
                    words = text;
                    h
                }
            };
            let Some(c) = calls.remove(&at) else { continue };
            c.rhythm.tell(at, &heard);
            let done = match &heard {
                Heard::Orders(_, o) => !o.is_empty(),
                Heard::Task(..) | Heard::Stop(_) => true,
                _ => false,
            };
            let said = Said::new(at, c.rhythm, &heard, &words);
            let twin = done && overs.iter().any(|o| o.done && o.said.twin(&said));
            if !twin && matches!(heard, Heard::Task(..)) && open(&calls, &said) {
                held.push(Held {
                    heard,
                    said,
                    until: Instant::now() + TWIN,
                });
                continue;
            }
            overs.push(Over {
                said,
                done: done && !twin,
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
