//! Where viewers knock: a WebSocket that takes a board-signed ticket, then an
//! SDP offer, answers it, and keeps the session's control channel.
//!
//! Wire format (JSON text frames):
//!   viewer → {"t":"hello","tn","vn","ticket"}      within 5 s of connecting
//!   app    → {"t":"ready",...,"talks":true: it keeps conversations (src/task.rs)} | {"t":"error","reason"}
//!   viewer → {"t":"offer","sdp"}                    within 10 s
//!   app    → {"t":"answer","sdp"}
//!   app    → {"t":"stats","fps"}                    every second while live
//!   app    → {"t":"audio","system","mic","why"}     sound shared or not (docs/AUDIO.md):
//!            "on" | "off" | "unavailable"; with "ready" and whenever it changes
//!   viewer → {"t":"key"}                            ask for a keyframe
//!   viewer → {"t":"bye"}
//!   viewer → {"t":"ask","prompt"}                   instead of an offer (D-27): Claude Code on this computer
//!   app    → {"t":"asked","text","code"} | {"t":"asked","error":"no_claude"|"busy"|"too_long"|"timeout"}
//!   viewer → {"t":"task","request"}               instead of an offer: a conversation (src/task.rs); then
//!            {"t":"allow","id","yes"} {"t":"answer","id","text"} {"t":"more","text"} {"t":"stop"}
//!   viewer → {"t":"task_since","conv","from"}     the conversation going on, for a phone that comes back
//!   app    → {"t":"task","conv","upto","events":[...]} | {"t":"task","none":true}
//!   viewer → {"t":"remember"} in a conversation     -> an event "recipe" to look at, then "recipe_save"
//!   viewer → {"t":"recipes"} | {"t":"recipe_save","recipe"} | {"t":"recipe_forget","id"} | {"t":"recipe_run","id","values"}
//!   app    → {"t":"recipes","list","saved"?,"error"?}  (src/recipe.rs); a run is a conversation
//!   viewer → {"t":"insert","text"}                instead of an offer (D-57): letters into the window in front; {"t":"stop"}
//!   app    → {"t":"inserting","typed","of"}...  {"t":"inserted","typed","of","error"?} (src/insert.rs)
//!   viewer → {"t":"run","command"}                  instead of an offer (D-28): one allowed command, hidden
//!   app    → {"t":"ran","text","code"} | {"t":"ran","error":"busy"|"too_long"|"timeout"}
//!   app    → {"t":"end","reason"}                   then closes
//!
//! Defences (A10): private-network peers only; at most 2 viewers and 6
//! connections; 5 s to present a ticket; 64 KB messages; an address that
//! presents 5 bad tickets in 10 minutes is refused for 10 minutes. Nothing but
//! a JSON parse and one HMAC happens before a ticket is accepted.

use crate::display::{self, Display};
use crate::pipeline::MAIN;
use crate::pipeline::{Pipeline, ToViewer};
use crate::rtc::{self, DtlsCert, End, ToSession};
use hidfi_agent::session::TicketNonces;
use hidfi_core::pairing::{self, PairKey};
use serde::Deserialize;
use std::collections::{HashMap, VecDeque};
use std::io::ErrorKind;
use std::net::{IpAddr, SocketAddr, TcpListener, TcpStream};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicUsize, Ordering};
use std::sync::mpsc::sync_channel;
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};
use tungstenite::protocol::WebSocketConfig;
use tungstenite::{Message, WebSocket};

/// One encoder feeds every viewer, so more viewers cost the computer upload,
/// not CPU; the stream follows the slowest of them.
/// Six: a wall of four monitors plus a phone or two that control. Capture and
/// encoding are shared per monitor, so a viewer more costs only its sending.
pub const MAX_VIEWERS: usize = 6;
pub const MAX_CONNS: usize = 10;
pub const HELLO_DEADLINE: Duration = Duration::from_secs(5);
pub const OFFER_DEADLINE: Duration = Duration::from_secs(10);
pub const MAX_MESSAGE: usize = 64 * 1024;
const BAD_LIMIT: usize = 5;
const BAD_WINDOW: Duration = Duration::from_secs(600);
/// The ports tried in order; the first free one is used and told to the board.
pub const PORTS: std::ops::RangeInclusive<u16> = 47800..=47819;

/// Decides whether a ticket lets a viewer in.
/// What the gate says to a viewer's ticket.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Admit {
    /// In, on behalf of the board with this tag.
    Yes(u64),
    /// A good ticket, from a board that is not plugged into this computer now.
    Closed,
    /// Really signed by a paired board, only too old: the board hands out tickets for the app that ran before a restart until
    /// the new one has announced itself. Refused, but nobody's attack: five of them shut a phone out for ten minutes (2026-12-24).
    Old,
    No,
}

pub trait Gate: Send + Sync {
    /// A screen ticket ("tkt|"): watch the screen.
    fn admit(&self, tn: &str, vn: &str, ticket: &[u8]) -> Admit;
    /// D-36: a voice ticket ("vtk|"): a voice session, never the screen. A gate that does not know voice
    /// refuses it.
    fn admit_voice(&self, _tn: &str, _vn: &str, _ticket: &[u8]) -> Admit {
        Admit::No
    }
    /// Whether viewers admitted for this board may go on watching: false once
    /// it has left this computer's USB.
    fn still_open(&self, _tag: u64) -> bool {
        true
    }
    /// Why `admit` would refuse, in words for the log - never the ticket itself.
    fn why_not(&self, _voice: bool, _tn: &str, _vn: &str, _ticket: &[u8]) -> &'static str {
        "refused"
    }
}

/// The real gate: the pairing key, the nonces this app announced, and every
/// `vn` already used (a ticket works once).
/// A board this computer is paired with, as the gate sees it.
#[derive(Clone)]
pub struct GateKey {
    /// Which board (its MAC as a number): viewers are tied to it.
    pub tag: u64,
    pub key: PairKey,
    /// Plugged into this computer now. A board that leaves loses its viewers
    /// at once: watching computer A while typing into computer B is the one
    /// mistake this app must never make.
    pub here: bool,
}

pub struct TicketGate {
    /// One per board this computer is paired with: a computer can have two
    /// boards plugged in, and either's dashboard may watch.
    pub keys: Arc<RwLock<Vec<GateKey>>>,
    pub nonces: TicketNonces,
    used: Mutex<VecDeque<(String, Instant)>>,
}

impl TicketGate {
    pub fn new(keys: Arc<RwLock<Vec<GateKey>>>, nonces: TicketNonces) -> Self {
        TicketGate {
            keys,
            nonces,
            used: Mutex::default(),
        }
    }
}

impl TicketGate {
    fn signed(voice: bool, k: &PairKey, tn: &str, vn: &str, ticket: &[u8]) -> bool {
        if voice {
            pairing::voice_ticket_ok(k, tn, vn, ticket)
        } else {
            pairing::ticket_ok(k, tn, vn, ticket)
        }
    }

    fn admit_as(&self, voice: bool, tn: &str, vn: &str, ticket: &[u8]) -> Admit {
        let now = Instant::now();
        let (tag, here) = {
            let keys = self.keys.read().unwrap_or_else(|e| e.into_inner());
            match keys
                .iter()
                .find(|k| Self::signed(voice, &k.key, tn, vn, ticket))
            {
                Some(k) => (k.tag, k.here),
                None => return Admit::No,
            }
        };
        if !self.nonces.is_live(tn, now) {
            return Admit::Old;
        }
        if !here {
            return Admit::Closed;
        }
        let mut used = self.used.lock().unwrap_or_else(|e| e.into_inner());
        used.retain(|(_, at)| now.duration_since(*at) < Duration::from_secs(300));
        if used.iter().any(|(v, _)| v == vn) {
            return Admit::No;
        }
        used.push_back((vn.to_string(), now));
        Admit::Yes(tag)
    }
}

impl Gate for TicketGate {
    fn admit(&self, tn: &str, vn: &str, ticket: &[u8]) -> Admit {
        self.admit_as(false, tn, vn, ticket)
    }

    fn admit_voice(&self, tn: &str, vn: &str, ticket: &[u8]) -> Admit {
        self.admit_as(true, tn, vn, ticket)
    }

    fn why_not(&self, voice: bool, tn: &str, vn: &str, ticket: &[u8]) -> &'static str {
        if !self.nonces.is_live(tn, Instant::now()) {
            return "its nonce is not one this app announced in the last 90 s (old, or from before a restart)";
        }
        let keys = self.keys.read().unwrap_or_else(|e| e.into_inner());
        match keys
            .iter()
            .find(|k| Self::signed(voice, &k.key, tn, vn, ticket))
        {
            None if keys
                .iter()
                .any(|k| Self::signed(!voice, &k.key, tn, vn, ticket)) =>
            {
                "it is a ticket for something else (a screen ticket for voice, or the other way round)"
            }
            None => "no paired board signed it",
            Some(k) if !k.here => "its board is not on this computer's USB",
            Some(_) => {
                let used = self.used.lock().unwrap_or_else(|e| e.into_inner());
                if used.iter().any(|(v, _)| v == vn) {
                    "it was used already"
                } else {
                    "admissible"
                }
            }
        }
    }

    fn still_open(&self, tag: u64) -> bool {
        self.keys
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .iter()
            .any(|k| k.tag == tag && k.here)
    }
}

/// Addresses a viewer may come from: the private ranges a home network uses,
/// link-local, and loopback (tests). Never the public internet.
pub fn private_peer(ip: IpAddr) -> bool {
    match ip {
        IpAddr::V4(v) => v.is_private() || v.is_loopback() || v.is_link_local(),
        IpAddr::V6(v) => {
            if let Some(m) = v.to_ipv4_mapped() {
                return private_peer(IpAddr::V4(m));
            }
            v.is_loopback()
                || (v.segments()[0] & 0xfe00) == 0xfc00
                || (v.segments()[0] & 0xffc0) == 0xfe80
        }
    }
}

#[derive(Deserialize)]
#[serde(tag = "t", rename_all = "snake_case")]
enum FromViewer {
    Hello {
        tn: String,
        vn: String,
        ticket: String,
    },
    Offer {
        sdp: String,
    },
    /// Watch another display (an id from the list in `ready`).
    Display {
        id: u32,
    },
    Key,
    Bye,
    /// D-57: text for the window in front, instead of a screen session.
    Insert {
        text: String,
    },
    /// D-27: a question for Claude Code on this computer, instead of a screen session.
    Ask {
        prompt: String,
        /// D-37: which AI on this computer ("claude", "antigravity"); none: the first one installed.
        #[serde(default)]
        ai: Option<String>,
    },
    /// docs/AI_NEXT.md: a request to do on this computer, as a conversation (src/task.rs).
    Task {
        request: String,
        /// Not a remembered task, even if it sounds like one.
        #[serde(default)]
        fresh: bool,
    },
    /// The conversation this board has, from entry `from` on: a phone that comes back.
    TaskSince {
        #[serde(default)]
        conv: u32,
        #[serde(default)]
        from: usize,
    },
    Allow {
        id: u32,
        yes: bool,
    },
    Answer {
        id: u32,
        text: String,
    },
    More {
        text: String,
    },
    /// A dashboard offers to pass a pressing on to the board: the first one gets it (`press_go`), once.
    PressTake {
        id: u32,
    },
    Pressed {
        id: u32,
        ok: bool,
        #[serde(default)]
        text: String,
    },
    /// The board has no key for text `n` of that pressing: put it in from here (D-58). -> `press_inserted`
    PressInsert {
        id: u32,
        n: usize,
    },
    /// The person paused the AI on the board.
    PressHold,
    Stop,
    /// Write down what was just done (src/recipe.rs).
    Remember,
    /// The remembered tasks; keep one (new, or changed); forget one; run one with its blanks filled in.
    Recipes,
    /// Which one do these words mean, if any (nothing runs).
    RecipeMeant {
        text: String,
    },
    RecipeSave {
        recipe: crate::recipe::Recipe,
    },
    RecipeForget {
        id: String,
    },
    RecipeRun {
        id: String,
        #[serde(default)]
        values: std::collections::BTreeMap<String, String>,
    },
    /// What should be different about a remembered task: the AI does it once that way (task.rs `change`).
    RecipeChange {
        id: String,
        text: String,
    },
    /// D-28: run one command the person allowed, hidden, and send back its output.
    Run {
        command: String,
    },
}

/// What the server tells whoever runs it (the tray, the window): who is
/// watching, in all and through which board (its tag: the MAC as a number).
#[derive(Clone, Default)]
pub struct Watchers {
    total: Arc<AtomicUsize>,
    by_board: Arc<Mutex<HashMap<u64, usize>>>,
}
impl Watchers {
    pub fn count(&self) -> usize {
        self.total.load(Ordering::Relaxed)
    }
    /// Viewers admitted through this board's tickets.
    pub fn of_board(&self, tag: u64) -> usize {
        self.by_board
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .get(&tag)
            .copied()
            .unwrap_or(0)
    }
    /// Claims a viewer slot for `tag`; None when every slot is taken. The slot
    /// is given back when the returned guard drops, on every way out.
    fn claim(&self, tag: u64, max: usize) -> Option<ViewerSlot<'_>> {
        if self.total.fetch_add(1, Ordering::SeqCst) >= max {
            self.total.fetch_sub(1, Ordering::SeqCst);
            return None;
        }
        *self
            .by_board
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .entry(tag)
            .or_default() += 1;
        Some(ViewerSlot { w: self, tag })
    }
}

struct ViewerSlot<'a> {
    w: &'a Watchers,
    tag: u64,
}
impl Drop for ViewerSlot<'_> {
    fn drop(&mut self) {
        let mut by = self.w.by_board.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(n) = by.get_mut(&self.tag) {
            *n -= 1;
            if *n == 0 {
                by.remove(&self.tag);
            }
        }
        drop(by);
        self.w.total.fetch_sub(1, Ordering::SeqCst);
    }
}

pub struct Server {
    pub port: u16,
    pub watchers: Watchers,
    stop: Arc<AtomicBool>,
    open: Arc<AtomicBool>,
    thread: Option<std::thread::JoinHandle<()>>,
    voice: Arc<std::sync::RwLock<Option<crate::voice::Voice>>>,
}

impl Server {
    /// D-36: answer HTTPS on this port with the voice page and speech to text.
    pub fn set_voice(&self, v: crate::voice::Voice) {
        *self.voice.write().unwrap_or_else(|e| e.into_inner()) = Some(v);
    }

    /// Closed: new viewers are refused (`"closed"`) and current ones are ended.
    /// Used when the board is no longer plugged into this computer, so nobody
    /// watches one computer while typing into another.
    pub fn set_open(&self, open: bool) {
        self.open.store(open, Ordering::Relaxed);
    }
    pub fn is_open(&self) -> bool {
        self.open.load(Ordering::Relaxed)
    }
}

impl Drop for Server {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
        // Wake the accept loop.
        let _ = TcpStream::connect_timeout(
            &SocketAddr::from(([127, 0, 0, 1], self.port)),
            Duration::from_millis(200),
        );
        if let Some(t) = self.thread.take() {
            let _ = t.join();
        }
    }
}

struct Ctx {
    gate: Arc<dyn Gate>,
    pipeline: Arc<Pipeline>,
    /// The computer's sound, when this build has a way to capture it.
    audio: Option<Arc<crate::audio::AudioHub>>,
    cert: DtlsCert,
    conns: AtomicUsize,
    viewers: Watchers,
    bad: Mutex<HashMap<IpAddr, VecDeque<Instant>>>,
    displays: Displays,
    stop: Arc<AtomicBool>,
    open: Arc<AtomicBool>,
    /// D-36: voice over HTTPS on this same port, once the app has set it up.
    voice: Arc<std::sync::RwLock<Option<crate::voice::Voice>>>,
    voice_sessions: crate::voice::Sessions,
}

impl Ctx {
    fn blocked(&self, ip: IpAddr) -> bool {
        let mut b = self.bad.lock().unwrap_or_else(|e| e.into_inner());
        let now = Instant::now();
        let q = b.entry(ip).or_default();
        q.retain(|t| now.duration_since(*t) < BAD_WINDOW);
        let blocked = q.len() >= BAD_LIMIT;
        if q.is_empty() {
            b.remove(&ip);
        }
        // A flood of addresses cannot grow this without bound.
        if b.len() > 256 {
            b.retain(|_, q| q.len() >= BAD_LIMIT);
        }
        blocked
    }
    fn strike(&self, ip: IpAddr) {
        self.bad
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .entry(ip)
            .or_default()
            .push_back(Instant::now());
    }
}

/// A viewer on this computer itself: the dashboard open in a browser here. Its connection comes from the
/// very address it reached (a browser on another device comes from its own), or from loopback.
pub fn on_this_computer(peer: IpAddr, local: IpAddr) -> bool {
    peer.is_loopback() || peer == local
}

/// The sound state as the viewer reads it. `here`: the viewer is on this computer itself (D-38) - its
/// dashboard starts the sound muted, because playing it there feeds it back into the capture (an echo with
/// no end); the person can still unmute.
fn audio_json(s: &crate::audio::State, here: bool) -> serde_json::Value {
    use crate::audio::Share;
    let word = |x: &Share| match x {
        Share::On => "on",
        Share::Off => "off",
        Share::Unavailable(_) => "unavailable",
    };
    let why = |x: &Share| match x {
        Share::Unavailable(w) => serde_json::Value::String(w.chars().take(120).collect()),
        _ => serde_json::Value::Null,
    };
    serde_json::json!({"t":"audio","system":word(&s.system),"mic":word(&s.mic),
                       "why":{"system":why(&s.system),"mic":why(&s.mic)},"here":here})
}

/// The displays viewers may choose from, asked when one connects and every
/// few seconds while it watches (monitors come and go).
pub type Displays = Box<dyn Fn() -> Vec<Display> + Send + Sync>;

/// How often a watching viewer's display list is checked for changes.
const DISPLAYS_EVERY: Duration = Duration::from_secs(3);

/// Binds the first free port in [`PORTS`] (or exactly `port` if given).
pub fn start(
    port: Option<u16>,
    gate: Arc<dyn Gate>,
    pipeline: Arc<Pipeline>,
    audio: Option<Arc<crate::audio::AudioHub>>,
    cert: DtlsCert,
    displays: Displays,
) -> std::io::Result<Server> {
    let listener = match port {
        Some(p) => TcpListener::bind(("0.0.0.0", p))?,
        None => PORTS
            .clone()
            .find_map(|p| TcpListener::bind(("0.0.0.0", p)).ok())
            .ok_or_else(|| {
                std::io::Error::new(ErrorKind::AddrInUse, "no free port in 47800-47819")
            })?,
    };
    let port = listener.local_addr()?.port();
    let stop = Arc::new(AtomicBool::new(false));
    let open = Arc::new(AtomicBool::new(true));
    let voice: Arc<std::sync::RwLock<Option<crate::voice::Voice>>> = Arc::default();
    let watchers = Watchers::default();
    let ctx = Arc::new(Ctx {
        gate,
        pipeline,
        audio,
        cert,
        conns: AtomicUsize::new(0),
        viewers: watchers.clone(),
        bad: Mutex::default(),
        displays,
        stop: stop.clone(),
        open: open.clone(),
        voice: voice.clone(),
        voice_sessions: crate::voice::Sessions::default(),
    });
    let thread = std::thread::Builder::new()
        .name("signal".into())
        .spawn(move || {
            for conn in listener.incoming() {
                if ctx.stop.load(Ordering::Relaxed) {
                    break;
                }
                let Ok(stream) = conn else { continue };
                let Ok(peer) = stream.peer_addr() else {
                    continue;
                };
                if !private_peer(peer.ip()) || ctx.blocked(peer.ip()) {
                    continue; // dropped: closes the connection
                }
                if ctx.conns.fetch_add(1, Ordering::SeqCst) >= MAX_CONNS {
                    ctx.conns.fetch_sub(1, Ordering::SeqCst);
                    continue;
                }
                let c = ctx.clone();
                let spawned = std::thread::Builder::new()
                    .name("viewer".into())
                    .spawn(move || {
                        if let Err(e) = serve(&c, stream, peer) {
                            log::debug!("viewer {peer}: {e}");
                        }
                        c.conns.fetch_sub(1, Ordering::SeqCst);
                    });
                if spawned.is_err() {
                    ctx.conns.fetch_sub(1, Ordering::SeqCst);
                }
            }
        })?;
    Ok(Server {
        port,
        watchers,
        stop,
        open,
        voice,
        thread: Some(thread),
    })
}

fn send(ws: &mut WebSocket<TcpStream>, v: serde_json::Value) -> tungstenite::Result<()> {
    ws.send(Message::text(v.to_string()))
}

fn run_recipe(tag: u64, id: &str, values: &std::collections::BTreeMap<String, String>) -> bool {
    let Some(r) = crate::recipe::book().and_then(|b| b.get(id)) else {
        return false;
    };
    crate::task::live().replay(tag, crate::task::Start::here(), r, values, None);
    true
}

fn change_recipe(tag: u64, id: &str, text: &str) -> bool {
    let Some(r) = crate::recipe::book().and_then(|b| b.get(id)) else {
        return false;
    };
    if text.trim().is_empty() {
        return false;
    }
    crate::task::live().change(tag, crate::task::Start::here(), &r, text);
    true
}

/// app -> {"t":"recipes","list":[...],"saved":id?,"error":why?}: always the whole list, as it is now. Each step says its
/// kind, so a dashboard can show what will ask.
fn recipes(tag: u64, m: FromViewer) -> serde_json::Value {
    let Some(b) = crate::recipe::book() else {
        return serde_json::json!({"t":"recipes","list":[],"error":"this computer keeps no tasks"});
    };
    let mut meant = None;
    let done = match m {
        FromViewer::RecipeMeant { text } => {
            meant = b
                .meant(&text)
                .map(|(r, v)| serde_json::json!({"id": r.id, "values": v}));
            Ok(None)
        }
        FromViewer::RecipeSave { recipe } => b.save(recipe.clone()).map(|id| {
            crate::task::live().kept(tag, &recipe, &id);
            Some(id)
        }),
        FromViewer::RecipeForget { id } => b.remove(&id).map(|()| None),
        _ => Ok(None),
    };
    let list: Vec<serde_json::Value> = b
        .list()
        .iter()
        .map(|r| {
            let mut v = serde_json::json!(r);
            v["asks"] = r
                .steps
                .iter()
                .any(|s| s.kind() == hidfi_core::policy::Kind::Danger)
                .into();
            v
        })
        .collect();
    let mut v = serde_json::json!({"t":"recipes","list":list});
    if let Some(m) = meant {
        v["meant"] = m;
    }
    match done {
        Ok(Some(id)) => v["saved"] = id.into(),
        Ok(None) => {}
        Err(e) => v["error"] = e.into(),
    }
    v
}

/// The conversation of the board `tag`, until the viewer leaves. The conversation itself stays (task::Live).
/// app -> {"t":"task","conv","upto","events":[...]} as things happen; {"t":"task","none":true}: there is none.
fn talk(ws: &mut WebSocket<TcpStream>, tag: u64, mut at: (u32, usize)) -> Result<(), String> {
    use crate::task::{live, Start, Tell};
    live().tidy();
    let mut told = Instant::now();
    let (put, puts) = std::sync::mpsc::channel::<serde_json::Value>();
    loop {
        while let Ok(m) = puts.try_recv() {
            send(ws, m).map_err(|e| e.to_string())?;
        }
        let Some((events, next)) = live().since(tag, at) else {
            let _ = send(ws, serde_json::json!({"t":"task","none":true}));
            let _ = ws.close(None);
            return Ok(());
        };
        // Something now and then even when nothing happens: a phone that is gone is noticed, and one that waits
        // knows the line is good.
        if !events.is_empty() || told.elapsed() > Duration::from_secs(10) {
            let m = serde_json::json!({"t":"task","conv":next.0,"upto":next.1,"events":events});
            send(ws, m).map_err(|e| e.to_string())?;
            told = Instant::now();
        }
        at = next;
        let Got::Msg(Some(m)) = read(ws, Instant::now() + Duration::from_millis(60))? else {
            continue;
        };
        let t = match m {
            FromViewer::Allow { id, yes } => Tell::Allow { id, yes },
            FromViewer::Answer { id, text } => Tell::Answer { id, text },
            FromViewer::More { text } => Tell::More { text },
            FromViewer::Stop => Tell::Stop,
            FromViewer::Remember => Tell::Remember,
            m @ (FromViewer::Recipes
            | FromViewer::RecipeMeant { .. }
            | FromViewer::RecipeSave { .. }
            | FromViewer::RecipeForget { .. }) => {
                send(ws, recipes(tag, m)).map_err(|e| e.to_string())?;
                continue;
            }
            FromViewer::RecipeRun { id, values } => {
                run_recipe(tag, &id, &values);
                continue;
            }
            FromViewer::RecipeChange { id, text } => {
                change_recipe(tag, &id, &text);
                continue;
            }
            FromViewer::Task { request, fresh } => {
                live().begin(tag, Start::here(), &request, fresh);
                continue;
            }
            FromViewer::PressTake { id } => {
                if let Some(todo) = live().take(tag, id) {
                    let go = serde_json::json!({"t": "press_go", "id": id, "do": todo});
                    send(ws, go).map_err(|e| e.to_string())?;
                }
                continue;
            }
            FromViewer::Pressed { id, ok, text } => Tell::Pressed { id, ok, text },
            FromViewer::PressInsert { id, n } => {
                // On its own thread: a Stop, or a pause, is read here meanwhile.
                let put = put.clone();
                std::thread::spawn(move || {
                    let r = live().insert(tag, id, n);
                    let _ = put.send(serde_json::json!({"t": "press_inserted", "id": id, "n": n,
                        "ok": r.is_ok(), "text": r.err().unwrap_or_default()}));
                });
                continue;
            }
            FromViewer::PressHold => {
                live().hold(tag);
                continue;
            }
            FromViewer::Bye => return Ok(()),
            _ => continue,
        };
        live().tell(tag, t);
    }
}

enum Got {
    /// A message; `None` if it was not one we understand (ignored).
    Msg(Option<FromViewer>),
    /// Nothing arrived before the deadline.
    Quiet,
}

/// Reads one viewer message, waiting at most until `deadline`. `Err` means the
/// socket is gone (closed, reset, protocol error).
fn read(ws: &mut WebSocket<TcpStream>, deadline: Instant) -> Result<Got, String> {
    loop {
        let left = deadline.saturating_duration_since(Instant::now());
        if left.is_zero() {
            return Ok(Got::Quiet);
        }
        let _ = ws
            .get_ref()
            .set_read_timeout(Some(left.min(Duration::from_millis(500))));
        match ws.read() {
            Ok(Message::Text(t)) => return Ok(Got::Msg(serde_json::from_str(&t).ok())),
            Ok(Message::Close(_)) => return Err("closed".into()),
            Ok(_) => continue,
            Err(tungstenite::Error::Io(e))
                if matches!(e.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut) =>
            {
                continue
            }
            Err(e) => return Err(e.to_string()),
        }
    }
}

/// D-57: the text goes in on its own thread, so a Stop - or the phone going away - ends it between two letters.
fn insert(ws: &mut WebSocket<TcpStream>, text: String) {
    let stop = Arc::new(AtomicBool::new(false));
    let (tx, rx) = std::sync::mpsc::channel();
    let s = stop.clone();
    let worker = std::thread::spawn(move || {
        let of = unicode_segmentation::UnicodeSegmentation::graphemes(text.as_str(), true).count();
        let mut said = Instant::now();
        let d = crate::insert::insert(&text, &s, |n| {
            if said.elapsed() >= Duration::from_millis(400) {
                said = Instant::now();
                let _ = tx.send(serde_json::json!({"t":"inserting","typed":n,"of":of}));
            }
        });
        let mut m = serde_json::json!({"t":"inserted","typed":d.typed,"of":d.of});
        if let Some(why) = d.why {
            m["error"] = why.word().into();
        }
        let _ = tx.send(m);
    });
    loop {
        while let Ok(m) = rx.try_recv() {
            let last = m["t"] == "inserted";
            if send(ws, m).is_err() {
                stop.store(true, Ordering::Relaxed);
            }
            if last {
                let _ = worker.join();
                return;
            }
        }
        match read(ws, Instant::now() + Duration::from_millis(20)) {
            Ok(Got::Quiet) => {}
            Ok(Got::Msg(Some(FromViewer::Stop | FromViewer::Bye))) | Err(_) => {
                stop.store(true, Ordering::Relaxed);
                if worker.is_finished() {
                    return;
                }
                std::thread::sleep(Duration::from_millis(5));
            }
            Ok(Got::Msg(_)) => {}
        }
    }
}

/// The first message, which must arrive in time and be of the right kind.
fn expect(ws: &mut WebSocket<TcpStream>, within: Duration) -> Option<FromViewer> {
    match read(ws, Instant::now() + within) {
        Ok(Got::Msg(m)) => m,
        _ => None,
    }
}

fn serve(c: &Ctx, stream: TcpStream, peer: SocketAddr) -> Result<(), String> {
    // D-36: a TLS handshake (0x16) is the voice page over HTTPS; anything else is a viewer's WebSocket.
    let _ = stream.set_read_timeout(Some(HELLO_DEADLINE));
    let mut first = [0u8; 1];
    if matches!(stream.peek(&mut first), Ok(1)) && first[0] == 0x16 {
        let v = c.voice.read().unwrap_or_else(|e| e.into_inner()).clone();
        return match v {
            Some(v) => crate::voice::serve(stream, peer, &v, c.gate.as_ref(), &c.voice_sessions),
            None => Err("voice is not set up".into()),
        };
    }
    let local_ip = stream.local_addr().map_err(|e| e.to_string())?.ip();
    let here = on_this_computer(peer.ip(), local_ip);
    stream
        .set_read_timeout(Some(HELLO_DEADLINE))
        .map_err(|e| e.to_string())?;
    stream
        .set_write_timeout(Some(Duration::from_secs(5)))
        .map_err(|e| e.to_string())?;
    let _ = stream.set_nodelay(true);
    let cfg = WebSocketConfig::default()
        .max_message_size(Some(MAX_MESSAGE))
        .max_frame_size(Some(MAX_MESSAGE));
    let mut ws = tungstenite::accept_with_config(stream, Some(cfg)).map_err(|e| e.to_string())?;

    let Some(FromViewer::Hello { tn, vn, ticket }) = expect(&mut ws, HELLO_DEADLINE) else {
        c.strike(peer.ip());
        let _ = send(&mut ws, serde_json::json!({"t":"error","reason":"hello"}));
        return Err("no hello".into());
    };
    if !c.open.load(Ordering::Relaxed) {
        let _ = send(&mut ws, serde_json::json!({"t":"error","reason":"closed"}));
        return Err("closed".into());
    }
    let ticket = hex::decode(&ticket).unwrap_or_default();
    let tag = match c.gate.admit(&tn, &vn, &ticket) {
        Admit::Yes(tag) => tag,
        Admit::Closed => {
            // A good ticket from a board that has left this computer: the
            // dashboard says the computer is not reachable, not "bad ticket".
            let _ = send(&mut ws, serde_json::json!({"t":"error","reason":"closed"}));
            let _ = ws.close(None);
            return Err("its board is not plugged in here".into());
        }
        refused @ (Admit::Old | Admit::No) => {
            if refused == Admit::No {
                c.strike(peer.ip());
            }
            let _ = send(&mut ws, serde_json::json!({"t":"error","reason":"ticket"}));
            let _ = ws.close(None);
            return Err("bad ticket".into());
        }
    };
    // Claim a viewer slot; give it back on every way out.
    let Some(_slot) = c.viewers.claim(tag, MAX_VIEWERS) else {
        let _ = send(&mut ws, serde_json::json!({"t":"error","reason":"busy"}));
        return Err("busy".into());
    };

    let mut shown = (c.displays)();
    send(&mut ws, {
        let mut r =
            serde_json::json!({"t":"ready","displays":shown,"display":display::main_id(&shown),"talks":true,"inserts":crate::insert::able(),"puts":crate::insert::able()});
        if let Some(h) = &c.audio {
            r["audio"] = audio_json(&h.state(), here);
        }
        r
    })
    .map_err(|e| e.to_string())?;
    // The offer, within the deadline. A viewer may ask for its monitor first
    // (it knows the list from "ready"): keep that for when it is set up - seen
    // live, insisting on the offer first failed every remembered monitor and
    // every wall tile ("no offer").
    let until = Instant::now() + OFFER_DEADLINE;
    let mut early_display: Option<u32> = None;
    let sdp = loop {
        match read(&mut ws, until) {
            Ok(Got::Msg(Some(FromViewer::Offer { sdp }))) => break sdp,
            // D-27: the viewer came to ask Claude, not to watch - answer, then close.
            Ok(Got::Msg(Some(FromViewer::Ask { prompt, ai }))) => {
                let _ = ws
                    .get_mut()
                    .set_read_timeout(Some(Duration::from_secs(200)));
                let _ = send(
                    &mut ws,
                    crate::ask::reply(&crate::ask::ask_with(&prompt, ai.as_deref())),
                );
                let _ = ws.close(None);
                return Ok(());
            }
            Ok(Got::Msg(Some(FromViewer::Task { request, fresh }))) => {
                crate::task::live().begin(tag, crate::task::Start::here(), &request, fresh);
                return talk(&mut ws, tag, (0, 0));
            }
            Ok(Got::Msg(Some(
                m @ (FromViewer::Recipes
                | FromViewer::RecipeMeant { .. }
                | FromViewer::RecipeSave { .. }
                | FromViewer::RecipeForget { .. }),
            ))) => {
                let _ = send(&mut ws, recipes(tag, m));
                let _ = ws.close(None);
                return Ok(());
            }
            Ok(Got::Msg(Some(FromViewer::RecipeRun { id, values }))) => {
                if !run_recipe(tag, &id, &values) {
                    let _ = send(&mut ws, recipes(tag, FromViewer::Recipes));
                    let _ = ws.close(None);
                    return Ok(());
                }
                return talk(&mut ws, tag, (0, 0));
            }
            Ok(Got::Msg(Some(FromViewer::RecipeChange { id, text }))) => {
                if !change_recipe(tag, &id, &text) {
                    let _ = send(&mut ws, recipes(tag, FromViewer::Recipes));
                    let _ = ws.close(None);
                    return Ok(());
                }
                return talk(&mut ws, tag, (0, 0));
            }
            Ok(Got::Msg(Some(FromViewer::Insert { text }))) => {
                insert(&mut ws, text);
                let _ = ws.close(None);
                return Ok(());
            }
            Ok(Got::Msg(Some(FromViewer::TaskSince { conv, from }))) => {
                return talk(&mut ws, tag, (conv, from));
            }
            Ok(Got::Msg(Some(FromViewer::Run { command }))) => {
                let _ = ws
                    .get_mut()
                    .set_read_timeout(Some(Duration::from_secs(200)));
                let _ = send(
                    &mut ws,
                    crate::ask::ran_reply(&crate::ask::run_command(&command)),
                );
                let _ = ws.close(None);
                return Ok(());
            }
            Ok(Got::Msg(Some(FromViewer::Display { id }))) => early_display = Some(id),
            Ok(Got::Msg(_)) => {}
            Ok(Got::Quiet) | Err(_) => return Err("no offer".into()),
        }
    };
    let prepared = match rtc::prepare(&sdp, local_ip, c.cert.clone()) {
        Ok(p) => p,
        Err(e) => {
            let _ = send(
                &mut ws,
                serde_json::json!({"t":"error","reason":"offer","detail":e.to_string()}),
            );
            return Err(e.to_string());
        }
    };
    send(
        &mut ws,
        serde_json::json!({"t":"answer","sdp":prepared.answer}),
    )
    .map_err(|e| e.to_string())?;

    // The session: frames and datagrams on one bounded channel.
    let (tx, rx) = sync_channel::<ToSession>(256);
    let (vtx, vrx) = sync_channel::<ToViewer>(8);
    let stop = Arc::new(AtomicBool::new(false));
    let fps = Arc::new(AtomicU32::new(0));
    let ended: Arc<Mutex<Option<End>>> = Arc::default();
    let id = c.pipeline.subscribe(vtx);
    let control = c.pipeline.control(id);
    if let Some(d) = early_display {
        if display::main_id(&shown) == Some(d) {
            control.set_display(MAIN);
        } else if shown.iter().any(|x| x.id == d) {
            control.set_display(d);
        }
    }
    // Sound, when this viewer asked for it (an offer with an audio section) and
    // this computer can share it: its own forwarder, so it never waits behind
    // frames. A packet the session cannot take at once is dropped (Opus and RED
    // cover a gap); queued sound would be lag that never recovers.
    let audio_sub = match (&c.audio, sdp.contains("m=audio")) {
        (Some(h), true) => {
            let (atx, arx) = sync_channel::<Arc<crate::audio::Packet>>(50);
            let id = h.subscribe(atx);
            let (ftx, fstop) = (tx.clone(), stop.clone());
            let t = std::thread::Builder::new()
                .name("rtc-audio".into())
                .spawn(move || {
                    while !fstop.load(Ordering::Relaxed) {
                        match arx.recv_timeout(Duration::from_millis(500)) {
                            Ok(p) => {
                                let _ = ftx.try_send(ToSession::Audio(p));
                            }
                            Err(std::sync::mpsc::RecvTimeoutError::Timeout) => {}
                            Err(_) => break,
                        }
                    }
                })
                .ok();
            Some((h.clone(), id, t))
        }
        _ => None,
    };
    let mut told_audio = c.audio.as_ref().map(|h| h.state());
    // Frames hop from the pipeline's channel into the session's.
    let fwd_tx = tx.clone();
    let fwd_stop = stop.clone();
    let fwd_ctl = control.clone();
    let fwd_ended = ended.clone();
    let forwarder = std::thread::Builder::new()
        .name("rtc-fwd".into())
        .spawn(move || {
            while !fwd_stop.load(Ordering::Relaxed) {
                match vrx.recv_timeout(Duration::from_millis(500)) {
                    Ok(m) => {
                        if fwd_tx.try_send(m.into()).is_err() {
                            // The session is behind: drop it, and this viewer
                            // skips to the next keyframe.
                            fwd_ctl.request_keyframe();
                        }
                    }
                    Err(std::sync::mpsc::RecvTimeoutError::Timeout) => {}
                    Err(_) => {
                        // The pipeline let this viewer go (capture failed): end
                        // the session and say so, not stream nothing at 0 fps.
                        fwd_ended
                            .lock()
                            .unwrap_or_else(|e| e.into_inner())
                            .get_or_insert(End::PipelineGone);
                        fwd_stop.store(true, Ordering::Relaxed);
                        break;
                    }
                }
            }
        });
    let (s2, f2, e2, ctl2) = (stop.clone(), fps.clone(), ended.clone(), control.clone());
    let session = std::thread::Builder::new()
        .name("rtc".into())
        .spawn(move || {
            let end = rtc::run(prepared, rx, tx, ctl2, s2.clone(), |n| {
                f2.store(n, Ordering::Relaxed)
            });
            // The first reason stands (the forwarder may have set why already).
            e2.lock()
                .unwrap_or_else(|e| e.into_inner())
                .get_or_insert(end);
            s2.store(true, Ordering::Relaxed);
        });

    // The control channel, until either side ends it.
    let mut last_stats = Instant::now();
    let mut last_displays = Instant::now();
    // The display this viewer was last told it watches (MAIN resolved to an id).
    let current = |list: &[Display], d: u32| {
        if d == MAIN {
            display::main_id(list)
        } else {
            Some(d)
        }
    };
    let mut told = current(&shown, MAIN);
    // What the viewer last asked to watch: if it gets something else, it was moved.
    let mut asked: Option<u32> = None;
    while !stop.load(Ordering::Relaxed)
        && !c.stop.load(Ordering::Relaxed)
        && c.open.load(Ordering::Relaxed)
        && c.gate.still_open(tag)
    {
        match read(&mut ws, Instant::now() + Duration::from_millis(1000)) {
            Ok(Got::Msg(Some(FromViewer::Key))) => control.browser_wants_keyframe(),
            Ok(Got::Msg(Some(FromViewer::Display { id }))) => {
                asked = Some(id);
                // Only a display this computer has; the main one by its id
                // follows the main display (MAIN), so it is never a dead end.
                if display::main_id(&shown) == Some(id) {
                    control.set_display(MAIN);
                } else if shown.iter().any(|d| d.id == id) {
                    control.set_display(id);
                }
            }
            Ok(Got::Msg(Some(FromViewer::Bye))) | Err(_) => break,
            Ok(_) => {}
        }
        if last_displays.elapsed() >= DISPLAYS_EVERY {
            last_displays = Instant::now();
            let now = (c.displays)();
            if now != shown {
                // A display that went away hands this viewer the main one.
                if control.display() != MAIN && !now.iter().any(|d| d.id == control.display()) {
                    control.set_display(MAIN);
                }
                shown = now;
                let id = current(&shown, control.display());
                if send(
                    &mut ws,
                    serde_json::json!({"t":"displays","displays":shown,"display":id}),
                )
                .is_err()
                {
                    break;
                }
                told = id;
            }
        }
        // Say which display this viewer watches whenever it changes: its own
        // choice, or the main one after its display could not be captured.
        let id = current(&shown, control.display());
        if id != told {
            let moved = asked.is_some_and(|a| Some(a) != id);
            if moved {
                asked = None;
            }
            if send(
                &mut ws,
                serde_json::json!({"t":"display","id":id,"fallback":moved}),
            )
            .is_err()
            {
                break;
            }
            told = id;
        }
        // The Companion's sound switches changed, or a device came or went: say so.
        if let Some(h) = &c.audio {
            let now = h.state();
            if told_audio.as_ref() != Some(&now) {
                if send(&mut ws, audio_json(&now, here)).is_err() {
                    break;
                }
                told_audio = Some(now);
            }
        }
        if last_stats.elapsed() >= Duration::from_secs(1) {
            last_stats = Instant::now();
            if send(
                &mut ws,
                serde_json::json!({"t":"stats","fps":fps.load(Ordering::Relaxed)}),
            )
            .is_err()
            {
                break;
            }
        }
    }
    stop.store(true, Ordering::Relaxed);
    c.pipeline.unsubscribe(id);
    if let Some((h, aid, t)) = audio_sub {
        h.unsubscribe(aid);
        if let Some(t) = t {
            let _ = t.join();
        }
    }
    if let Ok(t) = session {
        let _ = t.join();
    }
    if let Ok(t) = forwarder {
        let _ = t.join();
    }
    // "closed": the board was unplugged from this computer - the viewer can say
    // exactly that at once, instead of "reconnecting" and finding out later.
    let end = ended
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .take()
        .unwrap_or(End::Stopped);
    let reason = if !c.open.load(Ordering::Relaxed) || !c.gate.still_open(tag) {
        "closed".to_string()
    } else if end == End::PipelineGone {
        // Capture failed: "permission" lets the dashboard say exactly what to
        // switch on, instead of reconnecting forever.
        match c.pipeline.last_error() {
            Some(e) if e.contains("Screen Recording") => "permission".to_string(),
            Some(_) => "capture".to_string(),
            None => format!("{end:?}"),
        }
    } else {
        format!("{end:?}")
    };
    let _ = send(&mut ws, serde_json::json!({"t":"end","reason":reason}));
    let _ = ws.close(None);
    Ok(())
}

#[cfg(test)]
mod here_tests {
    use super::*;
    use crate::audio::{Share, State};

    #[test]
    fn a_dashboard_on_this_computer_is_told_so_and_still_gets_the_sound() {
        let (mac, phone): (IpAddr, IpAddr) = (
            "192.168.0.100".parse().unwrap(),
            "192.168.0.23".parse().unwrap(),
        );
        assert!(on_this_computer(mac, mac), "the Mac's own browser");
        assert!(on_this_computer("127.0.0.1".parse().unwrap(), mac));
        assert!(!on_this_computer(phone, mac), "a phone");
        let on = State {
            system: Share::On,
            mic: Share::Off,
        };
        let j = audio_json(&on, true);
        assert_eq!(
            (j["system"].as_str(), j["here"].as_bool()),
            (Some("on"), Some(true)),
            "shared, and said to be here"
        );
        assert_eq!(audio_json(&on, false)["here"], false);
    }
}

#[cfg(test)]
mod gate_tests {
    use super::*;
    use hidfi_core::pairing::{ticket, PairKey};

    #[test]
    fn viewers_are_counted_by_the_board_that_let_them_in() {
        let w = Watchers::default();
        let a1 = w.claim(0xA, 3).unwrap();
        let a2 = w.claim(0xA, 3).unwrap();
        let b1 = w.claim(0xB, 3).unwrap();
        assert_eq!((w.count(), w.of_board(0xA), w.of_board(0xB)), (3, 2, 1));
        assert!(
            w.claim(0xB, 3).is_none(),
            "every slot taken: refused, nothing counted"
        );
        assert_eq!((w.count(), w.of_board(0xB)), (3, 1));
        drop(a1);
        drop(b1);
        assert_eq!((w.count(), w.of_board(0xA), w.of_board(0xB)), (1, 1, 0));
        drop(a2);
        assert_eq!((w.count(), w.of_board(0xA)), (0, 0));
        assert!(
            w.by_board.lock().unwrap().is_empty(),
            "no entry left behind"
        );
    }

    #[test]
    fn a_voice_ticket_never_opens_the_screen_and_a_screen_ticket_never_buys_voice() {
        // D-36 (the voice flow map, T5): someone in the middle who sees a voice ticket must not be able to
        // watch the screen with it.
        let k = PairKey::from_bytes([7; 32]);
        let nonces = TicketNonces::default();
        nonces.announce("tn".into(), Instant::now());
        let keys = Arc::new(RwLock::new(vec![GateKey {
            tag: 1,
            key: k.clone(),
            here: true,
        }]));
        let gate = TicketGate::new(keys, nonces);
        let voice = hidfi_core::pairing::voice_ticket(&k, "tn", "v1");
        assert!(
            matches!(gate.admit("tn", "v1", &voice), Admit::No),
            "a voice ticket opens no screen"
        );
        assert!(gate
            .why_not(false, "tn", "v1", &voice)
            .contains("for something else"));
        assert!(matches!(
            gate.admit_voice("tn", "v1", &voice),
            Admit::Yes(1)
        ));
        let screen = ticket(&k, "tn", "v2");
        assert!(
            matches!(gate.admit_voice("tn", "v2", &screen), Admit::No),
            "a screen ticket buys no voice"
        );
        assert!(matches!(gate.admit("tn", "v2", &screen), Admit::Yes(1)));
    }

    /// The board hands out tickets for the app that ran before a restart until the new one has announced itself.
    #[test]
    fn old_tickets_of_the_own_board_never_lock_a_phone_out_and_forged_ones_do() {
        let (k, stranger) = (PairKey::from_bytes([7; 32]), PairKey::from_bytes([8; 32]));
        let nonces = TicketNonces::default();
        nonces.announce("now".into(), Instant::now());
        let keys = Arc::new(RwLock::new(vec![GateKey {
            tag: 1,
            key: k.clone(),
            here: true,
        }]));
        let gate = Arc::new(TicketGate::new(keys, nonces));
        assert_eq!(
            gate.admit("before", "v", &ticket(&k, "before", "v")),
            Admit::Old
        );
        assert_eq!(
            gate.admit("before", "v", &ticket(&stranger, "before", "v")),
            Admit::No,
            "age never excuses a forged one"
        );

        let pipeline = Arc::new(Pipeline::start(
            5,
            100_000,
            |_| Err("no picture here".into()),
            |_, _, _, _| Err("no picture here".into()),
        ));
        let srv = start(
            Some(0),
            gate,
            pipeline,
            None,
            crate::rtc::new_cert().unwrap(),
            Box::new(Vec::new),
        )
        .unwrap();
        let hello = |tn: &str, vn: &str, by: &PairKey| -> Option<String> {
            let (mut ws, _) = tungstenite::connect(format!("ws://127.0.0.1:{}/", srv.port)).ok()?;
            let t = hex::encode(ticket(by, tn, vn));
            ws.send(Message::Text(
                serde_json::json!({"t":"hello","tn":tn,"vn":vn,"ticket":t})
                    .to_string()
                    .into(),
            ))
            .ok()?;
            Some(ws.read().ok()?.to_text().ok()?.to_string())
        };
        for i in 0..12 {
            assert!(hello("before", &format!("o{i}"), &k)
                .unwrap()
                .contains("ticket"));
        }
        assert!(
            hello("now", "good", &k).unwrap().contains("ready"),
            "still welcome"
        );
        for i in 0..BAD_LIMIT {
            assert!(hello("now", &format!("f{i}"), &stranger)
                .unwrap()
                .contains("ticket"));
        }
        assert_eq!(
            hello("now", "late", &k),
            None,
            "a stranger's guesses shut the door"
        );
    }

    #[test]
    fn a_ticket_from_any_board_plugged_in_gets_in_and_no_other() {
        // Two boards plugged into this computer, paired with both: a viewer
        // from either board's dashboard is welcome; a board it is not paired
        // with is not; a paired board that left this computer is "closed".
        let (a, b, stranger) = (
            PairKey::from_bytes([1; 32]),
            PairKey::from_bytes([2; 32]),
            PairKey::from_bytes([3; 32]),
        );
        let nonces = TicketNonces::default();
        nonces.announce("tn-a".into(), Instant::now());
        nonces.announce("tn-b".into(), Instant::now());
        let gk = |tag, key: &PairKey, here| GateKey {
            tag,
            key: key.clone(),
            here,
        };
        let keys = Arc::new(RwLock::new(vec![gk(1, &a, true), gk(2, &b, true)]));
        let gate = TicketGate::new(keys.clone(), nonces);
        assert_eq!(
            gate.admit("tn-a", "v1", &ticket(&a, "tn-a", "v1")),
            Admit::Yes(1)
        );
        assert_eq!(
            gate.admit("tn-b", "v2", &ticket(&b, "tn-b", "v2")),
            Admit::Yes(2)
        );
        assert_eq!(
            gate.admit("tn-a", "v3", &ticket(&stranger, "tn-a", "v3")),
            Admit::No
        );
        assert_eq!(
            gate.admit("tn-a", "v1", &ticket(&a, "tn-a", "v1")),
            Admit::No,
            "each ticket once"
        );
        // Board 2 leaves this computer's USB.
        keys.write().unwrap()[1].here = false;
        assert!(
            gate.still_open(1) && !gate.still_open(2),
            "its viewers end; the other's go on"
        );
        assert_eq!(
            gate.admit("tn-b", "v5", &ticket(&b, "tn-b", "v5")),
            Admit::Closed
        );
        let none = TicketGate::new(Arc::new(RwLock::new(vec![])), TicketNonces::default());
        assert_eq!(
            none.admit("tn-a", "v4", &ticket(&a, "tn-a", "v4")),
            Admit::No,
            "unpaired: nobody"
        );
    }
}
