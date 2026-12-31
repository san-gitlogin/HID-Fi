//! The app's work, on one background thread: find every HID-Fi plugged into
//! this computer, pair with each, keep each told where we listen, and serve
//! viewers from any of their dashboards.
//!
//! A computer can have two boards plugged in, and a board moves between
//! computers: each board has its own session and its own pairing (kept when it
//! leaves, so plugging it back needs no new pairing). A board that leaves this
//! computer's USB stops its session at once - watching computer A while typing
//! into computer B is the one mistake this app must never make.
//!
//! The tray never touches the network. It reads a snapshot (`View`) and sends
//! commands (`Cmd`); the service wakes for a command at once, otherwise sleeps
//! for exactly as long as the session asked.

use crate::store::{State, Store};
use hidfi_agent::env::{Browse, Http, SystemClock, UsbList};
use hidfi_agent::locate;
use hidfi_agent::session::{Identity, Listener, Session, Status, TicketNonces};
use hidfi_core::discovery::Mac;
use hidfi_core::pairing::PairKey;
use hidfi_stream::pipeline::{Pipeline, Source};
use hidfi_stream::server::{self, GateKey, Server, TicketGate, Watchers};
use std::collections::{BTreeMap, HashMap};
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};

/// Where finding the board stands.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum BoardState {
    Looking,
    /// No HID-Fi on this computer's USB. `elsewhere` were seen on the network.
    NotPluggedIn {
        elsewhere: usize,
    },
    /// Plugged in, but not reachable: it has not joined this network.
    NotOnNetwork,
    Found {
        url: String,
        firmware: String,
    },
}

/// One board plugged into this computer.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct BoardView {
    /// 12 hex digits; the last 6 are what its WiFi and dashboard are named by.
    pub mac: String,
    pub board: BoardState,
    pub session: Status,
    /// How quickly it answers - measured only while a window is open.
    pub link: crate::health::Link,
    /// Dashboards watching this screen through this board.
    pub viewers: usize,
    /// D-14: the board's network and this computer's, as the board names them.
    pub net: Option<hidfi_core::proto::NetFacts>,
    /// D-14: what the last "Bring the board here" did.
    pub bring: Option<hidfi_agent::session::Bring>,
    /// D-14: the network a board this computer cannot reach was last on.
    pub last_net: Option<String>,
    /// The last rename of it from this computer, for 30 s: Ok(the name) or Err(why not).
    pub renamed: Option<Result<String, String>>,
    /// Its WiFi as it says itself (GET /api/status, refreshed every 20 s): the network, the signal,
    /// its own WiFi when it is on no network. None: not asked yet, or no answer (shown as unknown).
    pub wifi: Option<BoardWifi>,
}

/// A board's WiFi, from its own status.
#[derive(Clone, Debug, PartialEq, Eq, Default)]
pub struct BoardWifi {
    /// On a home network now.
    pub joined: bool,
    /// That network's name ("" when not joined).
    pub ssid: String,
    /// Signal in dBm (0 when not joined).
    pub rssi: i32,
    /// The board's own WiFi (its access point), "" when it is off.
    pub own: String,
    /// Its address on the home network ("" when not joined).
    pub ip: String,
    /// The name people gave it ("" until named) - from the same status reply.
    pub name: String,
    /// It belongs to a home of Minis, so many of them.
    pub minis: Option<u32>,
}

impl BoardWifi {
    /// The signal in words, as a person reads it (thresholds as phones use them).
    pub fn signal(&self) -> &'static str {
        match self.rssi {
            r if r >= -55 => "strong signal",
            r if r >= -67 => "good signal",
            r if r >= -75 => "fair signal",
            _ => "weak signal",
        }
    }
}

/// A board's WiFi from its /api/status reply - only when it is the board asked about (`mac`, 12 hex):
/// an old address can belong to something else now (D-33).
pub fn wifi_of(body: &str, mac: &str) -> Option<BoardWifi> {
    let v: serde_json::Value = serde_json::from_str(body).ok()?;
    let said = hidfi_core::discovery::Mac::parse(v.get("mac")?.as_str()?)?;
    if !said.hex().eq_ignore_ascii_case(mac) {
        return None;
    }
    let s = |k: &str| {
        v.get(k)
            .and_then(|x| x.as_str())
            .unwrap_or("")
            .chars()
            .filter(|c| !c.is_control())
            .take(64)
            .collect::<String>()
    };
    let joined = v
        .get("wifi_connected")
        .and_then(|x| x.as_bool())
        .unwrap_or(false);
    Some(BoardWifi {
        minis: v
            .get("minis")
            .and_then(|x| x.as_u64())
            .map(|n| n.min(99) as u32),
        joined,
        ssid: if joined {
            s("wifi_ssid")
        } else {
            String::new()
        },
        rssi: if joined {
            v.get("wifi_rssi")
                .and_then(|x| x.as_i64())
                .unwrap_or(0)
                .clamp(-127, 0) as i32
        } else {
            0
        },
        own: if v
            .get("ap_running")
            .and_then(|x| x.as_bool())
            .unwrap_or(true)
        {
            s("ap_ssid")
        } else {
            String::new()
        },
        ip: if joined { s("wifi_ip") } else { String::new() },
        name: s("name").chars().take(32).collect(),
    })
}

/// What was asked of each board's WiFi, and its last answer.
#[derive(Default)]
pub struct WifiSeen {
    asked: Option<Instant>,
    got: Option<(Instant, BoardWifi)>,
}
type BoardWifiMap = Arc<std::sync::Mutex<HashMap<String, WifiSeen>>>;

/// Asks a board for its WiFi in the background, at most every WIFI_EVERY - never on the service's own thread.
fn poll_wifi(map: &BoardWifiMap, http: Option<&Arc<dyn Http>>, mac: &str, url: &str) {
    let Some(http) = http else { return };
    {
        let mut m = map.lock().unwrap_or_else(|e| e.into_inner());
        let e = m.entry(mac.to_string()).or_default();
        if e.asked.is_some_and(|t| t.elapsed() < WIFI_EVERY) {
            return;
        }
        e.asked = Some(Instant::now());
    }
    let (map, http, mac, base) = (
        map.clone(),
        http.clone(),
        mac.to_string(),
        url.trim_end_matches('/').to_string(),
    );
    let _ = std::thread::Builder::new()
        .name("board-wifi".into())
        .spawn(move || {
            let got = http
                .get(&format!("{base}/api/status"))
                .ok()
                .and_then(|(code, body)| (code == 200).then(|| wifi_of(&body, &mac)).flatten());
            if let Some(w) = got {
                map.lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .entry(mac)
                    .or_default()
                    .got = Some((Instant::now(), w));
            }
        });
}

/// How often a board on this computer is asked for its WiFi, and how long an answer is shown.
const WIFI_EVERY: Duration = Duration::from_secs(20);
const WIFI_SHOWN: Duration = Duration::from_secs(70);

impl BoardView {
    pub fn new(mac: &str, board: BoardState, session: Status) -> BoardView {
        BoardView {
            mac: mac.into(),
            board,
            session,
            link: Default::default(),
            viewers: 0,
            net: None,
            bring: None,
            last_net: None,
            wifi: None,
            renamed: None,
        }
    }
}

/// A board this computer is paired with that is not plugged in here.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Remembered {
    pub mac: String,
    /// Where it last answered.
    pub url: Option<String>,
    /// What the board says of its own USB, asked over the network (usb_mounted):
    /// `Some(false)` no computer gets data from its cable (a charge-only cable, a hub port
    /// without data), `Some(true)` it is on another computer's USB, `None` not asked or no
    /// answer.
    pub usb: Option<bool>,
}

/// usb_mounted from a board's /api/status reply; None when it is not there to read.
/// D-33: what a board at some address says of its own USB, only when it is the board asked
/// about (`mac`, 12 hex): an old address can belong to something else now.
pub fn usb_of(body: &str, mac: &str) -> Option<Option<bool>> {
    let v: serde_json::Value = serde_json::from_str(body).ok()?;
    let said = hidfi_core::discovery::Mac::parse(v.get("mac")?.as_str()?)?;
    said.hex()
        .eq_ignore_ascii_case(mac)
        .then(|| v.get("usb_mounted").and_then(serde_json::Value::as_bool))
}

pub fn usb_from_status(body: &str) -> Option<bool> {
    serde_json::from_str::<serde_json::Value>(body)
        .ok()?
        .get("usb_mounted")?
        .as_bool()
}

/// What paired boards not on this USB said of their USB, by MAC, and when asked.
type UsbProbes = Arc<std::sync::Mutex<HashMap<String, (Instant, Option<bool>)>>>;

/// How often a paired board not on this computer's USB is asked about its USB.
const USB_PROBE_EVERY: Duration = Duration::from_secs(30);

/// D-33: how often a paired board that answers nowhere has its saved subnets swept. A board
/// that is simply off would otherwise cost hundreds of connects every 30 s, for nothing.
const SWEEP_EVERY: Duration = Duration::from_secs(300);
/// Each search that found nothing doubles the time to the next, up to this: a HID-Fi that lies in a drawer must not cost the
/// home's network 253 connections every five minutes for ever.
const SWEEP_SELDOM: Duration = Duration::from_secs(3600);
/// The light blinks for 10 s (hid_fi.ino updateFind).
const BLINK_SHOWN: u64 = 10;

/// Everything the tray shows.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct View {
    /// With one board (the usual case): that board. With several: the first;
    /// `boards` has them all.
    pub board: BoardState,
    pub session: Status,
    /// Every HID-Fi plugged into this computer, by MAC.
    pub boards: Vec<BoardView>,
    pub watching: usize,
    pub capture_allowed: bool,
    /// A viewer asked for this screen and could not have it: Screen Recording
    /// is not allowed. The window comes forward with its Allow button.
    pub capture_refused: bool,
    pub port: Option<u16>,
    pub name: String,
    pub problem: Option<String>,
    /// Sound: what is shared and whether it can be (docs/AUDIO.md).
    pub sound: SoundView,
    /// The door for other AI apps is open (hidfi_stream::door): the program they start. None: shut.
    pub other_ai: Option<String>,
    /// Updates: each board's version, what it is offered, what is running.
    pub updates: crate::updates::center::UpdView,
    /// Paired with this computer, not plugged in here (shown as offline).
    pub remembered: Vec<Remembered>,
    /// Boards in recovery mode on this computer's USB (docs/RECOVERY_MODE.md).
    /// Never a secret: a revealed password goes only to the window that asked.
    pub recovery: Vec<crate::recovery::RecView>,
    /// Factory resets this computer is running or has just finished
    /// (docs/FACTORY_RESET.md). Never a secret.
    pub factory: Vec<crate::factory::ResetView>,
    /// D-33: COM ports (CH343) on this USB beyond the boards whose own USB port is here -
    /// a board plugged in by its COM cable only: powered, never this computer's keyboard.
    pub com_only: usize,
    /// D-36: whether voice can turn speech into text on this computer now.
    pub voice: VoiceState,
    /// HID-Fi Pocket: the code a phone scans (crate::pocket). None: not asked for.
    pub pocket: Option<PocketView>,
    /// The Minis of this home, and those on this computer's cables (crate::minis). Never a key.
    /// Shared, not copied: the view is looked at on every click and every change, and a home may be large.
    pub minis: Arc<crate::minis::MinisView>,
    /// HID-Fis whose light a person asked to blink, by address.
    pub blinks: BTreeMap<String, Blinking>,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Blinking {
    Asked,
    On,
    /// Why not, for a person.
    No(String),
}

/// What the window shows for "Add to your phone".
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum PocketView {
    /// Making the Shortcut (macOS signs it: 5-8 s measured).
    Preparing,
    Ready {
        /// What the code says: this computer's address as the phone reaches it, with the one-time code.
        url: String,
        until: Instant,
        boards: usize,
        /// Whether the phone gets the Shortcut (Err: why not - the icon still comes).
        shortcut: Result<(), String>,
        ai: Option<String>,
    },
    Failed(String),
}

/// D-36: the voice feature on this computer, as the window says it.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub enum VoiceState {
    /// The speech model is here and checked.
    Ready,
    /// The model is being fetched (once, 148 MB).
    #[default]
    Preparing,
    /// Voice cannot work here, and why.
    Unavailable(String),
}

pub enum Cmd {
    /// D-56: the computer's keyboard layout changed (name, table).
    Layout(String, String),
    /// For this board (MAC), or every board plugged in.
    PairAgain(Option<String>),
    /// Forget the pairing on this computer (the dashboard can remove it too).
    Forget(Option<String>),
    /// Share this computer's sound / its microphone (None: leave as is).
    Sound {
        system: Option<bool>,
        mic: Option<bool>,
    },
    /// Open or shut the door for other AI apps.
    OtherAi(bool),
    /// An update action (the person's consent is the click that sends it).
    Update(crate::updates::center::UpdCmd),
    /// "Which one is this?": the light of this HID-Fi (MAC) blinks, or no longer.
    Blink {
        mac: String,
        on: bool,
    },
    /// Factory reset this board (MAC): the window's countdown ran out.
    FactoryReset(String),
    /// Close a finished factory reset's result.
    FactoryClear(String),
    /// D-14: move this board (MAC) to this computer's network; force past someone using it.
    BringHere {
        mac: String,
        force: bool,
    },
    /// Name this board (MAC) - as a paired computer; "" clears the name.
    Rename {
        mac: String,
        name: String,
    },
    /// HID-Fi Pocket: show a code for a phone (true), or take it away (false).
    Pocket(bool),
    Quit,
}

pub struct Handle {
    pub view: Arc<Mutex<View>>,
    pub tx: Sender<Cmd>,
    pub watchers: Option<Watchers>,
    /// Latency: the window turns it on while it is open.
    pub health: crate::health::Health,
    notify: Notify,
    /// Recovery mode's worker (None when the app was started without ports).
    pub recovery: Option<crate::recovery::Worker>,
    /// The Minis' worker (None when the app was started without cables).
    pub minis: Option<crate::minis::Worker>,
}

/// Called whenever the view changes, so a window can sleep until then instead
/// of waking on a timer to look.
type Notify = Arc<Mutex<Option<Box<dyn Fn() + Send>>>>;

impl Handle {
    /// `f` runs (on the service thread) after every change to `view`.
    pub fn on_change(&self, f: impl Fn() + Send + 'static) {
        *self.notify.lock().unwrap_or_else(|e| e.into_inner()) = Some(Box::new(f));
    }
}

/// What makes a screen source for a display. Real capture in the app; a
/// test pattern in tests, which also keeps tests from ever triggering the
/// macOS Screen Recording prompt.
pub type SourceFactory = Arc<dyn Fn(Option<u32>) -> Result<Box<dyn Source>, String> + Send + Sync>;

pub struct Env {
    pub usb: Box<dyn UsbList>,
    pub http: Box<dyn Http>,
    pub browse: Box<dyn Browse>,
    pub source: SourceFactory,
    /// The displays viewers may choose from.
    pub displays: Arc<dyn Fn() -> Vec<hidfi_stream::display::Display> + Send + Sync>,
    /// Whether capture is permitted (macOS Screen Recording); shown in the tray.
    pub capture_allowed: Arc<dyn Fn() -> bool + Send + Sync>,
    /// Updates for the boards and this app; None leaves them out (tests of other things).
    pub updates: Option<crate::updates::center::UpdatesSetup>,
    /// How this computer's sound is captured; None: no sound offered at all.
    pub sound: Option<hidfi_stream::audio::Opener>,
    /// Asks each board `/api/ping` while a window is open; None: no latency.
    pub probe: Option<crate::health::Probe>,
    /// For a paired board not on this computer's USB: ask it (its status, over the network)
    /// whether its USB carries data - "Not plugged in" while its cable is in was a charge-only
    /// cable (DA1A2C, 2026-11-24). Its own client: it runs on a thread of its own, never the
    /// service loop. None: not asked (tests that do not model it).
    pub usb_probe: Option<Arc<dyn Http>>,
    /// Recovery mode's ports (the real ones in the app); None: no recovery worker.
    pub recovery: Option<Box<dyn crate::recovery::Ports>>,
    /// Factory reset's network and ports (the real ones in the app); None: none.
    pub factory: Option<(
        Box<dyn crate::factory::Net>,
        Box<dyn crate::recovery::Ports>,
    )>,
    /// The cables Minis are set up over (the real ones in the app); None: no Minis.
    pub minis: Option<Box<dyn crate::minis::Cables>>,
}

/// What the tray and window show about sound.
#[derive(Clone, Debug, PartialEq, Eq, Default)]
pub struct SoundView {
    /// The switches.
    pub system: bool,
    pub mic: bool,
    /// Where each stands (None: this build cannot capture sound at all).
    pub state: Option<hidfi_stream::audio::State>,
}

const FIND_SOON: Duration = Duration::from_secs(3);
const FIND_LATER: Duration = Duration::from_secs(10);
/// How often the board is checked to still be on this computer's USB, even
/// while everything else is quiet. A USB listing costs well under a millisecond.
const USB_CHECK: Duration = Duration::from_secs(3);
/// How long a board on USB may stay unanswered before the tray says it is not
/// on this network.
const NOT_ON_NETWORK_AFTER: Duration = Duration::from_secs(20);
/// D-14: how long a Bring outcome stays on the card while nothing else changed.
const BRING_SHOWN: Duration = Duration::from_secs(120);

pub fn capture_allowed() -> bool {
    #[cfg(target_os = "macos")]
    {
        hidfi_stream::sck::allowed()
    }
    #[cfg(not(target_os = "macos"))]
    {
        true
    }
}

pub fn real_source(display: Option<u32>) -> Result<Box<dyn Source>, String> {
    hidfi_stream::screen(display, 30)
}

/// The door for other AI apps; the board on this computer's USB is the one whose dashboards are asked.
fn open_door(store: &Store, keys: &Arc<RwLock<Vec<GateKey>>>) -> Option<hidfi_stream::door::Door> {
    let keys = keys.clone();
    let board = move || {
        let k = keys.read().unwrap_or_else(|e| e.into_inner());
        k.iter().find(|k| k.here).map(|k| k.tag)
    };
    hidfi_stream::door::Door::open(store.dir(), Arc::new(board))
        .map_err(|e| log::warn!("the door for other AI apps cannot be opened: {e}"))
        .ok()
}

pub fn start(store: Store, env: Env) -> Handle {
    hidfi_stream::recipe::keep_in(store.dir()); // the tasks this computer remembers
    let mut state = store.state();
    if let Err(e) = store.migrate(&mut state) {
        log::warn!("could not move the pairing to its board's file: {e}");
    }
    // Until the service has looked at the USB, no board counts as plugged in.
    let keys: Arc<RwLock<Vec<GateKey>>> = Arc::new(RwLock::new(Vec::new()));
    let nonces = TicketNonces::default();
    let view = Arc::new(Mutex::new(View {
        board: BoardState::Looking,
        session: Status::Connecting,
        boards: Vec::new(),
        watching: 0,
        capture_allowed: (env.capture_allowed)(),
        capture_refused: false,
        port: None,
        name: state.name.clone(),
        problem: None,
        sound: SoundView {
            system: state.share_sound,
            mic: state.share_mic,
            state: None,
        },
        other_ai: None,
        updates: Default::default(),
        com_only: 0,
        voice: VoiceState::default(),
        pocket: None,
        remembered: Vec::new(),
        recovery: Vec::new(),
        factory: Vec::new(),
        minis: Default::default(),
        blinks: Default::default(),
    }));
    // Sound: one capture for every viewer, only while someone listens.
    let sound_settings = hidfi_stream::audio::Settings::new(state.share_sound, state.share_mic);
    let hub = env.sound.clone().map(|opener| {
        Arc::new(hidfi_stream::audio::AudioHub::start(
            opener,
            sound_settings.clone(),
        ))
    });
    let (tx, rx) = channel();

    // Listening for viewers starts at once, and stays: the port and the
    // certificate's fingerprint are what the board tells dashboards.
    let source = env.source.clone();
    let pipeline = Arc::new(Pipeline::start(
        30,
        4_000_000,
        move |display| source(display),
        hidfi_stream::encoder,
    ));
    let gate = Arc::new(TicketGate::new(keys.clone(), nonces.clone()));
    let listener: Option<(Server, Listener)> = match store.cert() {
        Some(cert) => {
            let fp = hidfi_stream::rtc::cert_fp(&cert);
            let displays = env.displays.clone();
            match server::start(
                None,
                gate,
                pipeline.clone(),
                hub.clone(),
                cert,
                Box::new(move || displays()),
            ) {
                Ok(s) => {
                    let mut l = Listener {
                        port: s.port,
                        fp,
                        voice: false,
                    };
                    // D-36: the same port answers HTTPS for the voice page; the speech model is fetched
                    // once in the background (checked against its SHA-256) the first time.
                    match crate::voice::setup(store.dir(), &state.name) {
                        Ok(v) => {
                            s.set_voice(v);
                            l.voice = true;
                        }
                        Err(e) => {
                            log::warn!("voice is not available: {e}");
                            view.lock().unwrap_or_else(|e| e.into_inner()).voice =
                                VoiceState::Unavailable(format!(
                                    "its secure page could not start ({e})"
                                ));
                        }
                    }
                    if crate::voice::model_there(&crate::voice::model_path(store.dir())) {
                        let mut vw = view.lock().unwrap_or_else(|e| e.into_inner());
                        if vw.voice == VoiceState::Preparing {
                            vw.voice = VoiceState::Ready;
                        }
                    }
                    // Checked in full, and fetched if it is not the published one, while the app already works.
                    let (dir, vs) = (store.dir().to_path_buf(), view.clone());
                    let _ = std::thread::Builder::new().name("voice-model".into()).spawn(move || {
                        let was = crate::voice::model_there(&crate::voice::model_path(&dir));
                        let r = crate::voice::fetch_model(&dir, &crate::updates::real::UreqFetch::new());
                        if was && r.is_ok() {
                            return;
                        }
                        vs.lock().unwrap_or_else(|e| e.into_inner()).voice = match &r {
                            Ok(p) => {
                                log::info!("voice: speech model ready at {}", p.display());
                                VoiceState::Ready
                            }
                            Err(e) => {
                                log::warn!("voice: speech model not fetched: {e}");
                                VoiceState::Unavailable(format!("the speech model could not be downloaded ({e}) - it is tried again when HID-Fi Companion starts"))
                            }
                        };
                    });
                    Some((s, l))
                }
                Err(e) => {
                    view.lock().unwrap_or_else(|e| e.into_inner()).problem =
                        Some(format!("Cannot accept viewers: {e}"));
                    None
                }
            }
        }
        None => {
            view.lock().unwrap_or_else(|e| e.into_inner()).problem =
                Some("Cannot make a certificate".into());
            None
        }
    };
    let watchers = listener.as_ref().map(|(s, _)| s.watchers.clone());
    let notify: Notify = Arc::default();
    // Updates run on their own thread; the service tells it which boards are here.
    let upd_boards: Arc<Mutex<Vec<crate::updates::center::BoardHere>>> = Arc::default();
    let mut env = env;
    let upd_tx = env.updates.take().map(|setup| {
        let dir = store.dir().to_path_buf();
        let id = state.id.clone();
        let keys = Store::open(dir.clone()).expect("the folder the store already opened");
        let link_for: Arc<crate::updates::center::LinkFor> = Arc::new(move |mac: &str| {
            let key = Mac::parse(mac).and_then(|m| keys.key_for(&m));
            let paired = key.is_some();
            let key = key.unwrap_or_else(|| hidfi_core::pairing::PairKey::from_bytes([0; 32]));
            (
                Arc::new(crate::updates::real::HttpBoardLink::new(id.clone(), key))
                    as Arc<dyn crate::updates::BoardLink>,
                paired,
            )
        });
        let (v2, n2) = (view.clone(), notify.clone());
        crate::updates::center::start(
            setup.into_env(dir, link_for),
            upd_boards.clone(),
            Box::new(move |u| {
                v2.lock().unwrap_or_else(|e| e.into_inner()).updates = u;
                if let Some(f) = n2.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                    f();
                }
            }),
        )
    });
    // Latency, while a window is open: each answering board's /api/ping.
    let health = crate::health::Health::default();
    if let Some(probe) = env.probe.clone() {
        let (v2, n2, h2) = (view.clone(), notify.clone(), health.clone());
        health.start(
            probe,
            {
                let v = view.clone();
                move || {
                    v.lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .boards
                        .iter()
                        .filter_map(|b| match &b.board {
                            BoardState::Found { url, .. } => Some((b.mac.clone(), url.clone())),
                            _ => None,
                        })
                        .collect()
                }
            },
            move || {
                let mut v = v2.lock().unwrap_or_else(|e| e.into_inner());
                let mut changed = false;
                for b in v.boards.iter_mut() {
                    let l = h2.link(&b.mac);
                    if b.link != l {
                        b.link = l;
                        changed = true;
                    }
                }
                drop(v);
                if changed {
                    if let Some(f) = n2.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                        f();
                    }
                }
            },
        );
    }
    // Recovery mode: its own thread does every serial read and write, so the
    // service (and screen sharing) never waits on a port.
    let recovery = env.recovery.take().map(|ports| {
        let state: Arc<Mutex<Vec<crate::recovery::RecView>>> = Arc::default();
        let (v2, n2, s2) = (view.clone(), notify.clone(), state.clone());
        crate::recovery::Worker::start(ports, state, move || {
            let now = s2.lock().unwrap_or_else(|e| e.into_inner()).clone();
            let mut v = v2.lock().unwrap_or_else(|e| e.into_inner());
            if v.recovery != now {
                v.recovery = now;
                drop(v);
                if let Some(f) = n2.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                    f();
                }
            }
        })
    });
    // Factory reset: its own thread too; it learns which links are on USB from the
    // listing the service makes anyway.
    let links: Arc<Mutex<Vec<Mac>>> = Arc::default();
    let factory = env.factory.take().map(|(net, ports)| {
        let state: Arc<Mutex<Vec<crate::factory::ResetView>>> = Arc::default();
        let (v2, n2, s2) = (view.clone(), notify.clone(), state.clone());
        let l2 = links.clone();
        crate::factory::Worker::start(
            net,
            ports,
            Arc::new(move || l2.lock().unwrap_or_else(|e| e.into_inner()).clone()),
            state,
            move || {
                let now = s2.lock().unwrap_or_else(|e| e.into_inner()).clone();
                let mut v = v2.lock().unwrap_or_else(|e| e.into_inner());
                if v.factory != now {
                    v.factory = now;
                    drop(v);
                    if let Some(f) = n2.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                        f();
                    }
                }
            },
            crate::factory::Timing::default(),
        )
    });
    // Minis: a thread of their own for the same reason, with the home's file.
    let minis = env.minis.take().and_then(|cables| {
        let own = Store::open(store.dir().to_path_buf())
            .map_err(|e| log::error!("no Minis: {e}"))
            .ok()?;
        let state: Arc<Mutex<Arc<crate::minis::MinisView>>> = Arc::default();
        let (v2, n2, s2) = (view.clone(), notify.clone(), state.clone());
        let boards = Box::new(HomeBoards(view.clone(), Default::default()));
        Some(crate::minis::Worker::start(
            own,
            cables,
            boards,
            Some(crate::voice::for_minis(store.dir())),
            state,
            move || {
                let now = s2.lock().unwrap_or_else(|e| e.into_inner()).clone();
                v2.lock().unwrap_or_else(|e| e.into_inner()).minis = now;
                if let Some(f) = n2.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                    f();
                }
            },
        ))
    });
    let rec = recovery.clone();
    let v = view.clone();
    let n = notify.clone();
    let h = health.clone();
    std::thread::Builder::new()
        .name("service".into())
        .spawn(move || {
            run(
                store,
                state,
                env,
                keys,
                nonces,
                listener,
                pipeline,
                v,
                n,
                rx,
                upd_boards,
                upd_tx,
                (sound_settings, hub),
                h,
                rec,
                (factory, links),
            )
        })
        .expect("spawning the service thread");
    Handle {
        view,
        tx,
        watchers,
        health,
        notify,
        recovery,
        minis,
    }
}

/// The HID-Fis the service has found, for the Minis' worker.
struct HomeBoards(Arc<Mutex<View>>, crate::factory::RealNet);
impl crate::minis::Boards for HomeBoards {
    fn list(&self) -> Vec<crate::minis::Board> {
        let v = self.0.lock().unwrap_or_else(|e| e.into_inner());
        // Those on this computer's USB, and the paired ones in other rooms that answer
        let far = v.remembered.iter().filter(|r| r.usb.is_some());
        let far = far.filter_map(|r| {
            Some(crate::minis::Board {
                mac: r.mac.clone(),
                base: r.url.clone()?.trim_end_matches('/').to_string(),
                here: false,
                homeless: false,
            })
        });
        v.boards
            .iter()
            .filter_map(|b| match &b.board {
                BoardState::Found { url, .. } => Some(crate::minis::Board {
                    mac: b.mac.clone(),
                    base: url.clone(),
                    here: true,
                    homeless: b.wifi.as_ref().is_some_and(|w| w.minis.is_none()),
                }),
                _ => None,
            })
            .chain(far)
            .collect()
    }
    fn post(
        &self,
        base: &str,
        r: &hidfi_core::proto::Request,
    ) -> Result<serde_json::Value, String> {
        self.1.post(base, r)
    }
}

/// A board plugged into this computer and answering, and our conversation
/// with it.
struct Here {
    url: String,
    firmware: String,
    session: Session,
}

#[allow(clippy::too_many_arguments)]
fn run(
    store: Store,
    mut state: State,
    env: Env,
    keys: Arc<RwLock<Vec<GateKey>>>,
    nonces: TicketNonces,
    listener: Option<(Server, Listener)>,
    pipeline: Arc<Pipeline>,
    view: Arc<Mutex<View>>,
    notify: Notify,
    rx: Receiver<Cmd>,
    upd_boards: Arc<Mutex<Vec<crate::updates::center::BoardHere>>>,
    upd_tx: Option<Sender<crate::updates::center::UpdCmd>>,
    (sound_settings, hub): (
        Arc<hidfi_stream::audio::Settings>,
        Option<Arc<hidfi_stream::audio::AudioHub>>,
    ),
    health: crate::health::Health,
    recovery: Option<crate::recovery::Worker>,
    (factory, links): (Option<crate::factory::Worker>, Arc<Mutex<Vec<Mac>>>),
) {
    let mut id = [0u8; 16];
    let _ = hex::decode_to_slice(&state.id, &mut id);
    let name = state.name.clone();
    let identity = |mac: &Mac| Identity {
        id,
        name: name.clone(),
        key: store.key_for(mac),
    };
    let mut here: BTreeMap<Mac, Here> = BTreeMap::new();
    let mut offline_since: HashMap<Mac, Instant> = HashMap::new();
    // What paired boards not on this USB said of their own USB (usb_mounted), and when asked.
    let usb_probes: UsbProbes = Arc::default();
    let board_wifi: BoardWifiMap = Arc::default();
    let mut renamed: HashMap<Mac, (Result<String, String>, Instant)> = HashMap::new();
    // D-33: a paired board not on this USB found at a new address (it moved networks), for
    // the loop to remember: (MAC hex, URL).
    let moved: Arc<std::sync::Mutex<Vec<(String, String)>>> = Arc::default();
    let swept: Arc<std::sync::Mutex<HashMap<String, (Instant, Duration)>>> = Arc::default();
    // D-14: what the last "Bring the board here" did, per board, for its card: with when,
    // and the network the board was on then. Shown only while that still holds and for
    // BRING_SHOWN at most - a move that did not happen gives the button back.
    let mut brought: HashMap<Mac, (hidfi_agent::session::Bring, Instant, String)> = HashMap::new();
    let mut elsewhere = 0usize;
    let mut next_find = Instant::now();
    let started = Instant::now();
    let pocket_offer: crate::pocket::Shared = Arc::new(Mutex::new(None));
    let mut last_miss_log: Option<Instant> = None;
    let set = |f: &dyn Fn(&mut View)| {
        let mut v = view.lock().unwrap_or_else(|e| e.into_inner());
        let before = v.clone();
        f(&mut v);
        let changed = *v != before;
        // Changes only, so a quiet day writes nothing. Never the pairing code.
        if v.boards != before.boards || v.board != before.board {
            for b in &v.boards {
                let was = before.boards.iter().find(|o| o.mac == b.mac);
                if was.map(|o| &o.board) != Some(&b.board) {
                    log::info!("board {}: {:?}", short_mac(&b.mac), b.board);
                }
                if was.map(|o| &o.session) != Some(&b.session) {
                    match &b.session {
                        Status::ShowCode(_) => {
                            log::info!(
                                "board {}: session: showing the pairing code",
                                short_mac(&b.mac)
                            )
                        }
                        other => log::info!("board {}: session: {other:?}", short_mac(&b.mac)),
                    }
                }
            }
            if v.boards.is_empty() && v.board != before.board {
                log::info!("board: {:?}", v.board);
            }
        }
        drop(v);
        if changed {
            if let Some(f) = notify.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                f();
            }
        }
    };
    // Every board this computer is paired with, kept in memory; the gate gets
    // them with "plugged in here now" on each turn.
    let mut paired: Vec<(Mac, PairKey)> = store.keys();

    let mut layout: Option<(String, String)> = None;
    let mut waiting: Option<Cmd> = None; // read from the queue while looking for the newest layout
    let mut door = state.other_ai.then(|| open_door(&store, &keys)).flatten();
    loop {
        // What is on this computer's USB now. A board that left stops at once;
        // its pairing stays on disk for when it comes back.
        let usb_now = env.usb.list();
        let known: Vec<Mac> = paired
            .iter()
            .map(|p| p.0)
            .chain(here.keys().copied())
            .collect();
        let on_usb = hidfi_core::discovery::usb_macs_knowing(&usb_now, &known);
        let com_only = hidfi_core::discovery::usb_com_ports(&usb_now).saturating_sub(on_usb.len());
        let rec_links = env.usb.recovery_macs(); // from that same listing
        *links.lock().unwrap_or_else(|e| e.into_inner()) = rec_links.clone();
        if let Some(w) = &recovery {
            // A board a factory reset is talking to is not recovery mode's to open.
            let claimed = factory.as_ref().map(|f| f.claimed()).unwrap_or_default();
            w.present(
                rec_links
                    .into_iter()
                    .filter(|m| !claimed.contains(&m.hex()))
                    .collect(),
            ); // repeats are ignored
        }
        let gone: Vec<Mac> = here
            .keys()
            .filter(|m| !on_usb.contains(m))
            .copied()
            .collect();
        for m in gone {
            log::info!("board {} left this computer's USB", short_mac(&m.hex()));
            here.remove(&m);
        }
        offline_since.retain(|m, _| on_usb.contains(m));
        // Tickets only from boards plugged in now; a board that left loses its
        // viewers (the server checks each viewer's board on every turn).
        *keys.write().unwrap_or_else(|e| e.into_inner()) = paired
            .iter()
            .map(|(m, k)| GateKey {
                tag: mac_tag(m),
                key: k.clone(),
                here: on_usb.contains(m),
            })
            .collect();

        // Find boards: when one on USB has no session, a session lost its
        // board, or now and then for boards that are not answering yet.
        let missing = on_usb.iter().any(|m| !here.contains_key(m));
        let lost = here.values().any(|h| h.session.lost());
        if (missing || lost) && Instant::now() >= next_find || on_usb.is_empty() && !here.is_empty()
        {
            let found = locate::find_all_in(
                env.usb.as_ref(),
                env.http.as_ref(),
                env.browse.as_ref(),
                &Store::remembered(&state),
                &Store::subnets(&state),
            );
            elsewhere = found.elsewhere;
            for b in found.here {
                offline_since.remove(&b.mac);
                if let Err(e) = store.remember(&mut state, &b.mac, &b.url) {
                    log::warn!("could not save state: {e}");
                }
                match here.get_mut(&b.mac) {
                    Some(h) => {
                        h.session.set_base(b.url.clone());
                        h.session.found_again();
                        (h.url, h.firmware) = (b.url, b.firmware);
                    }
                    None => {
                        let mut s = Session::new(identity(&b.mac), b.url.clone());
                        s.nonces = nonces.clone();
                        if let Some((_, l)) = &listener {
                            s.set_listener(l.clone());
                        }
                        here.insert(
                            b.mac,
                            Here {
                                url: b.url,
                                firmware: b.firmware,
                                session: s,
                            },
                        );
                    }
                }
            }
            for m in found.offline {
                offline_since.entry(m).or_insert_with(Instant::now);
            }
            if !found.misses.is_empty()
                && offline_since
                    .values()
                    .any(|s| s.elapsed() >= NOT_ON_NETWORK_AFTER)
                && last_miss_log.is_none_or(|t: Instant| t.elapsed() > Duration::from_secs(60))
            {
                // Why, once a minute at most: the log is how a "not on this
                // network" that is not true gets explained.
                last_miss_log = Some(Instant::now());
                for (url, why) in &found.misses {
                    log::warn!("board on USB, but {url} did not answer: {why}");
                }
            }
            next_find = Instant::now()
                + if started.elapsed() < Duration::from_secs(60) {
                    FIND_SOON
                } else {
                    FIND_LATER
                };
        }

        // Viewers are welcome only while a board we serve is plugged in here.
        if let Some((srv, _)) = &listener {
            srv.set_open(!here.is_empty());
        }

        // One step of each conversation.
        let mut wait = if started.elapsed() < Duration::from_secs(60) {
            FIND_SOON
        } else {
            FIND_LATER
        };
        let mut keys_changed = false;
        for (mac, h) in here.iter_mut() {
            if !h.session.lost() {
                wait = wait.min(h.session.step(env.http.as_ref(), &SystemClock));
            }
            // Only to boards on this computer's USB: `here` is that list, made anew on every turn.
            if let Some((name, table)) = &layout {
                if h.session.is_paired()
                    && !h.session.lost()
                    && !h.session.send_keys(env.http.as_ref(), name, table)
                {
                    wait = wait.min(Duration::from_secs(1));
                }
            }
            if let Some(n) = h.session.net() {
                if let Err(e) = store.remember_net(&mut state, mac, n) {
                    log::warn!("could not save state: {e}");
                }
            }
            if h.session.key_changed {
                h.session.key_changed = false;
                keys_changed = true;
                if let Err(e) = store.save_key_for(mac, h.session.identity.key.as_ref()) {
                    log::error!("could not save the pairing key: {e}");
                    set(&|v| v.problem = Some("Could not save the pairing".into()));
                }
            }
        }
        if keys_changed {
            paired = store.keys();
            *keys.write().unwrap_or_else(|e| e.into_inner()) = paired
                .iter()
                .map(|(m, k)| GateKey {
                    tag: mac_tag(m),
                    key: k.clone(),
                    here: on_usb.contains(m),
                })
                .collect();
        }

        // The view: every board on USB, answering or not.
        let boards: Vec<BoardView> = on_usb
            .iter()
            .map(|m| match here.get(m) {
                // A board whose session lost it and that no finder reaches for as long
                // as a board never found is given: the same "not on this network", with
                // the network it was last on - not "Connecting to <its old address>"
                // for ever (seen 2026-11-23: moved to the extender's own subnet, which
                // this computer on the main router cannot reach).
                Some(h)
                    if h.session.lost()
                        && offline_since
                            .get(m)
                            .is_some_and(|s| s.elapsed() >= NOT_ON_NETWORK_AFTER) =>
                {
                    BoardView {
                        mac: m.hex(),
                        link: Default::default(),
                        viewers: 0,
                        // what it said before it went: which network it was on, and
                        // which one this computer's address belongs to
                        net: h.session.net().cloned(),
                        bring: None,
                        wifi: None,
                        renamed: None,
                        last_net: h
                            .session
                            .net()
                            .map(|n| n.board.clone())
                            .filter(|b| !b.is_empty())
                            .or_else(|| Store::last_net(&state, m)),
                        board: BoardState::NotOnNetwork,
                        session: h.session.status().clone(),
                    }
                }
                Some(h) => {
                    poll_wifi(&board_wifi, env.usb_probe.as_ref(), &m.hex(), &h.url);
                    BoardView {
                        mac: m.hex(),
                        board: BoardState::Found {
                            url: h.url.clone(),
                            firmware: h.firmware.clone(),
                        },
                        session: h.session.status().clone(),
                        link: health.link(&m.hex()),
                        viewers: listener
                            .as_ref()
                            .map_or(0, |(s, _)| s.watchers.of_board(mac_tag(m))),
                        net: h.session.net().cloned(),
                        bring: brought
                            .get(m)
                            .filter(|(_, at, was)| {
                                at.elapsed() < BRING_SHOWN
                                    && h.session.net().is_some_and(|n| n.board == *was)
                            })
                            .map(|(b, _, _)| b.clone()),
                        last_net: None,
                        renamed: renamed
                            .get(m)
                            .filter(|(_, at)| at.elapsed() < Duration::from_secs(30))
                            .map(|(r, _)| r.clone()),
                        wifi: board_wifi
                            .lock()
                            .unwrap_or_else(|e| e.into_inner())
                            .get(&m.hex())
                            .and_then(|w| w.got.clone())
                            .filter(|(at, _)| at.elapsed() < WIFI_SHOWN)
                            .map(|(_, w)| w),
                    }
                }
                None => BoardView {
                    mac: m.hex(),
                    link: Default::default(),
                    viewers: 0,
                    net: None,
                    bring: None,
                    wifi: None,
                    renamed: None,
                    last_net: Store::last_net(&state, m),
                    // A fresh install has no address to try, mDNS answers within
                    // a few seconds and a lookup by name can take five on macOS:
                    // look quietly first, then say it is not on this network.
                    board: if offline_since
                        .get(m)
                        .is_some_and(|s| s.elapsed() >= NOT_ON_NETWORK_AFTER)
                    {
                        BoardState::NotOnNetwork
                    } else {
                        BoardState::Looking
                    },
                    session: Status::Connecting,
                },
            })
            .collect();
        let watching = listener.as_ref().map_or(0, |(s, _)| s.watchers.count());
        let allowed = (env.capture_allowed)();
        let refused = !allowed
            && pipeline
                .last_error()
                .is_some_and(|e| e.contains("Screen Recording"));
        // Paired, not plugged in here: shown as offline, with where it last was - and, asked
        // in the background, what it says of its own USB.
        for (mac, url) in std::mem::take(&mut *moved.lock().unwrap_or_else(|e| e.into_inner())) {
            if let Some(m) = Mac::parse(&mac) {
                log::info!("board {}: found again at {url}", short_mac(&mac));
                if let Err(e) = store.remember(&mut state, &m, &url) {
                    log::warn!("could not save state: {e}");
                }
            }
        }
        let all_subnets = Store::subnets(&state);
        let remembered: Vec<Remembered> = paired
            .iter()
            .filter(|(m, _)| !on_usb.contains(m))
            .map(|(m, _)| {
                let url = state
                    .boards
                    .iter()
                    .find(|k| k.mac.eq_ignore_ascii_case(&m.hex()))
                    .map(|k| k.url.clone());
                let mut probes = usb_probes.lock().unwrap_or_else(|e| e.into_inner());
                let due = probes
                    .get(&m.hex())
                    .is_none_or(|(at, _)| at.elapsed() >= USB_PROBE_EVERY);
                if let (true, Some(http), Some(u)) = (due, env.usb_probe.as_ref(), url.as_ref()) {
                    let prev = probes.get(&m.hex()).and_then(|(_, v)| *v);
                    probes.insert(m.hex(), (Instant::now(), prev));
                    let (http, u, key, store, found, swept) = (
                        http.clone(),
                        u.trim_end_matches('/').to_string(),
                        m.hex(),
                        usb_probes.clone(),
                        moved.clone(),
                        swept.clone(),
                    );
                    let nets: Vec<_> = all_subnets
                        .iter()
                        .filter(|(mm, _)| mm == m)
                        .flat_map(|(_, s)| {
                            s.iter()
                                .filter_map(|x| hidfi_agent::neighbours::parse_subnet(x))
                        })
                        .collect();
                    std::thread::spawn(move || {
                        let ask = |base: &str| {
                            http.get(&format!("{base}/api/status"))
                                .ok()
                                .and_then(|(code, body)| {
                                    (code == 200).then(|| usb_of(&body, &key)).flatten()
                                })
                        };
                        // Where it was; else (D-33) it may have moved to another of its saved
                        // networks: look there, and every answer must be this board.
                        let mut v = ask(&u);
                        let sweep_due = {
                            let mut s = swept.lock().unwrap_or_else(|e| e.into_inner());
                            if v.is_some() {
                                s.remove(&key); // it is there: should it go again, the search begins anew
                            }
                            let was = s.get(&key).copied();
                            let due = was.is_none_or(|(t, every)| t.elapsed() >= every);
                            if v.is_none() && due {
                                let next =
                                    was.map_or(SWEEP_EVERY, |(_, e)| (e * 2).min(SWEEP_SELDOM));
                                s.insert(key.clone(), (Instant::now(), next));
                            }
                            due
                        };
                        if v.is_none() && sweep_due && !nets.is_empty() {
                            // Asked PROBE_AT_ONCE at a time: a busy network asked one by one,
                            // 3 s each, outlasted SWEEP_EVERY and the next sweep began over it.
                            let urls: Vec<String> = hidfi_agent::neighbours::tcp_sweep(
                                &nets,
                                Duration::from_millis(300),
                            )
                            .into_iter()
                            .map(|ip| format!("http://{ip}"))
                            .filter(|x| *x != u)
                            .collect();
                            'chunks: for chunk in urls.chunks(hidfi_agent::locate::PROBE_AT_ONCE) {
                                let got: Vec<(String, Option<Option<bool>>)> =
                                    std::thread::scope(|s| {
                                        let hs: Vec<_> = chunk
                                            .iter()
                                            .map(|url| s.spawn(|| (url.clone(), ask(url))))
                                            .collect();
                                        hs.into_iter().filter_map(|h| h.join().ok()).collect()
                                    });
                                for (url, x) in got {
                                    if let Some(x) = x {
                                        v = Some(x);
                                        found
                                            .lock()
                                            .unwrap_or_else(|e| e.into_inner())
                                            .push((key.clone(), url));
                                        break 'chunks;
                                    }
                                }
                            }
                        }
                        store
                            .lock()
                            .unwrap_or_else(|e| e.into_inner())
                            .insert(key, (Instant::now(), v.flatten()));
                    });
                }
                Remembered {
                    mac: m.hex(),
                    url,
                    usb: probes.get(&m.hex()).and_then(|(_, v)| *v),
                }
            })
            .collect();
        set(&|v| {
            match boards.first() {
                Some(b) => {
                    v.board = b.board.clone();
                    v.session = b.session.clone();
                }
                None => {
                    v.board = BoardState::NotPluggedIn { elsewhere };
                    v.session = Status::Connecting;
                }
            }
            v.boards = boards.clone();
            v.remembered = remembered.clone();
            v.com_only = com_only;
            v.watching = watching;
            v.capture_allowed = allowed;
            v.capture_refused = refused;
            v.port = listener.as_ref().map(|(s, _)| s.port);
        });

        // Sound: the switches and where each stands, for the tray and window.
        let sv = SoundView {
            system: state.share_sound,
            mic: state.share_mic,
            state: hub.as_ref().map(|h| h.state()),
        };
        set(&|v: &mut View| {
            v.sound = sv.clone();
            v.other_ai = door.as_ref().map(|_| crate::window::this_program());
        });
        // The update thread's list of boards here: every board on USB, with its
        // address once it answers.
        *upd_boards.lock().unwrap_or_else(|e| e.into_inner()) = on_usb
            .iter()
            .map(|m| crate::updates::center::BoardHere {
                mac: m.hex(),
                url: here.get(m).map(|h| h.url.clone()),
            })
            .collect();

        // While someone watches, keep the tray's count current.
        if watching > 0 {
            wait = wait.min(Duration::from_secs(2));
        }
        wait = wait.min(USB_CHECK);
        let pick = |mac: &Option<String>, m: &Mac| mac.as_deref().is_none_or(|x| x == m.hex());
        let next = waiting.take().map_or_else(|| rx.recv_timeout(wait), Ok);
        match next {
            Ok(Cmd::Quit) | Err(RecvTimeoutError::Disconnected) => break,
            Ok(Cmd::Layout(name, table)) => {
                let (l, other) = newest_layout((name, table), &rx);
                waiting = other;
                // At once, before this turn's looking around: somebody may type a second after switching. To boards on this
                // computer's USB as it is now.
                let now = hidfi_core::discovery::usb_macs_knowing(&env.usb.list(), &known);
                for (_, h) in here.iter_mut().filter(|(m, _)| now.contains(m)) {
                    if h.session.is_paired() && !h.session.lost() {
                        h.session.send_keys(env.http.as_ref(), &l.0, &l.1);
                    }
                }
                layout = Some(l);
            }
            Ok(Cmd::PairAgain(mac)) => {
                for (m, h) in here.iter_mut() {
                    if pick(&mac, m) {
                        h.session.request_pairing();
                    }
                }
            }
            Ok(Cmd::Sound { system, mic }) => {
                if let Some(on) = system {
                    sound_settings
                        .system
                        .store(on, std::sync::atomic::Ordering::Relaxed);
                    state.share_sound = on;
                }
                if let Some(on) = mic {
                    sound_settings
                        .mic
                        .store(on, std::sync::atomic::Ordering::Relaxed);
                    state.share_mic = on;
                }
                if let Err(e) = store.save_state(&state) {
                    log::warn!("could not save state: {e}");
                }
                log::info!(
                    "sound: computer {}, microphone {}",
                    state.share_sound,
                    state.share_mic
                );
            }
            Ok(Cmd::OtherAi(on)) => {
                state.other_ai = on;
                if let Err(e) = store.save_state(&state) {
                    log::warn!("could not save state: {e}");
                }
                door = on.then(|| open_door(&store, &keys)).flatten();
                log::info!(
                    "other AI apps: {}",
                    if door.is_some() {
                        "allowed"
                    } else {
                        "not allowed"
                    }
                );
            }
            Ok(Cmd::Update(c)) => {
                if let Some(tx) = &upd_tx {
                    let _ = tx.send(c);
                }
            }
            Ok(Cmd::Blink { mac, on }) => {
                // Beside the service: a slow answer holds up no heartbeat
                if let Some(m) = Mac::parse(&mac) {
                    let url = here.get(&m).map(|h| h.url.clone()).or_else(|| {
                        let k = state
                            .boards
                            .iter()
                            .find(|k| k.mac.eq_ignore_ascii_case(&mac));
                        k.map(|k| k.url.clone())
                    });
                    let (v2, n2) = (view.clone(), notify.clone());
                    let put = move |b: Option<Blinking>| {
                        let mut v = v2.lock().unwrap_or_else(|e| e.into_inner());
                        match b {
                            Some(b) => v.blinks.insert(mac.clone(), b),
                            None => v.blinks.remove(&mac),
                        };
                        drop(v);
                        if let Some(f) = n2.lock().unwrap_or_else(|e| e.into_inner()).as_ref() {
                            f();
                        }
                    };
                    match (url, store.key_for(&m), env.usb_probe.clone()) {
                        (Some(url), Some(key), Some(http)) => {
                            let id = state.id.clone();
                            put(Some(Blinking::Asked));
                            let _ = std::thread::Builder::new().name("which one".into()).spawn(
                                move || {
                                    let r =
                                        hidfi_agent::session::blink(&*http, &url, &id, &key, on);
                                    let wait = if r.is_ok() && !on { 0 } else { BLINK_SHOWN };
                                    put(Some(r.map_or_else(Blinking::No, |()| Blinking::On)));
                                    std::thread::sleep(Duration::from_secs(wait));
                                    put(None);
                                },
                            );
                        }
                        (_, None, _) => put(Some(Blinking::No(
                            "Pair this HID-Fi with this computer first.".into(),
                        ))),
                        _ => put(Some(Blinking::No("It cannot be reached now.".into()))),
                    }
                }
            }
            Ok(Cmd::FactoryReset(mac)) => {
                if let (Some(f), Some(m)) = (&factory, Mac::parse(&mac)) {
                    let in_recovery = view
                        .lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .recovery
                        .iter()
                        .any(|r| r.mac == m.hex() && r.info.is_some());
                    let base = here
                        .get(&m)
                        .map(|h| h.url.clone())
                        .filter(|u| !u.is_empty());
                    let key = store.key_for(&m);
                    let path = crate::factory::choose(in_recovery, base.is_some(), key.is_some());
                    let hex = m.hex();
                    f.run(crate::factory::Job {
                        mac: m,
                        path,
                        base,
                        id: state.id.clone(),
                        key,
                        name: state.name.clone(),
                        ssid: format!("ESP32-HID-{}", &hex[6..]),
                    });
                }
            }
            Ok(Cmd::BringHere { mac, force }) => {
                if let Some(m) = Mac::parse(&mac) {
                    if let Some(h) = here.get_mut(&m) {
                        let was = h.session.net().map(|n| n.board.clone()).unwrap_or_default();
                        let r = h.session.bring(env.http.as_ref(), force);
                        log::info!(
                            "bring board {} to this computer's network: {r:?}",
                            short_mac(&m.hex())
                        );
                        brought.insert(m, (r, Instant::now(), was));
                    }
                }
            }
            Ok(Cmd::Rename { mac, name }) => {
                if let Some(m) = Mac::parse(&mac) {
                    let r = match here.get_mut(&m) {
                        Some(h) => h.session.rename(env.http.as_ref(), &name),
                        None => Err("the board is not on this computer's USB now".into()),
                    };
                    log::info!(
                        "rename board {}: {}",
                        short_mac(&m.hex()),
                        if r.is_ok() { "done" } else { "refused" }
                    );
                    if let Ok(n) = &r {
                        // Shown at once; the next status read confirms it from the board itself.
                        if let Some(w) = board_wifi
                            .lock()
                            .unwrap_or_else(|e| e.into_inner())
                            .get_mut(&m.hex())
                        {
                            if let Some((_, b)) = w.got.as_mut() {
                                b.name = n.clone();
                            }
                        }
                    }
                    renamed.insert(m, (r, Instant::now()));
                }
            }
            Ok(Cmd::Pocket(on)) => {
                *pocket_offer.lock().unwrap_or_else(|e| e.into_inner()) = None;
                let busy = matches!(
                    view.lock().unwrap_or_else(|e| e.into_inner()).pocket,
                    Some(PocketView::Preparing)
                );
                if !on {
                    set(&|v| v.pocket = None);
                } else if !busy {
                    let snapshot = view.lock().unwrap_or_else(|e| e.into_inner()).clone();
                    set(&|v| v.pocket = Some(PocketView::Preparing));
                    let (vw, shared) = (view.clone(), pocket_offer.clone());
                    std::thread::Builder::new()
                        .name("pocket-setup".into())
                        .spawn(move || {
                            let r = pocket_prepare(&snapshot, shared);
                            if let Err(e) = &r {
                                log::warn!("pocket: {e}");
                            }
                            vw.lock().unwrap_or_else(|e| e.into_inner()).pocket =
                                Some(r.unwrap_or_else(PocketView::Failed));
                        })
                        .ok();
                }
            }
            Ok(Cmd::FactoryClear(mac)) => {
                if let Some(f) = &factory {
                    f.clear(&mac);
                }
            }
            Ok(Cmd::Forget(mac)) => {
                for (m, h) in here.iter_mut() {
                    if pick(&mac, m) {
                        h.session.reset_pairing();
                        h.session.key_changed = true;
                    }
                }
                // A board that is not plugged in: its key goes from this computer
                // (its dashboard can remove this computer too).
                if let Some(m) = mac.as_deref().and_then(Mac::parse) {
                    if !here.contains_key(&m) && paired.iter().any(|(p, _)| *p == m) {
                        if let Err(e) = store.save_key_for(&m, None) {
                            log::error!("could not forget the pairing: {e}");
                        }
                        paired = store.keys();
                        log::info!(
                            "board {}: pairing forgotten (not plugged in)",
                            short_mac(&m.hex())
                        );
                    }
                }
            }
            Err(RecvTimeoutError::Timeout) => {}
        }
    }
    drop(listener);
}

/// A board's MAC as the number its viewers are tagged with.
fn mac_tag(m: &Mac) -> u64 {
    u64::from_str_radix(&m.hex(), 16).unwrap_or(0)
}

/// The last six hex digits: what the board's WiFi and dashboard are named by
/// (ESP32-HID-09F7C8, esp-hid-09f7c8.local).
/// Builds what a phone is given and starts serving it (crate::pocket). Err: why not, in the person's words.
pub fn pocket_prepare(v: &View, shared: crate::pocket::Shared) -> Result<PocketView, String> {
    use crate::pocket::*;
    let boards = boards_of(v);
    if boards.is_empty() {
        return Err("Plug a HID-Fi board into this computer first - the phone learns the boards plugged in here.".into());
    }
    // The phone reaches this computer the way the boards do: this computer's address toward a board it found.
    let ip = v
        .boards
        .iter()
        .find_map(|b| match &b.board {
            BoardState::Found { url, .. } => {
                Some(hidfi_agent::session::local_addr_toward(url)).filter(|a| !a.is_empty())
            }
            _ => None,
        })
        .ok_or("No board here is on a WiFi network yet, so a phone could not reach it. Let a board join your \
                WiFi (its dashboard, Setup), then try again.")?;
    let home = dirs::home_dir();
    let ai = [
        hidfi_stream::ask::Ai::Claude,
        hidfi_stream::ask::Ai::Antigravity,
    ]
    .into_iter()
    .find(|a| hidfi_stream::ask::find_ai(*a, std::env::var_os("PATH"), home.clone()).is_some())
    .map(|a| match a {
        hidfi_stream::ask::Ai::Claude => "Claude".to_string(),
        hidfi_stream::ask::Ai::Antigravity => "Antigravity".to_string(),
    });
    let setup = Setup {
        boards,
        computer: v.name.clone(),
        ai: ai.clone(),
    };
    let shortcut = sign(&shortcut_xml(&setup));
    let token = new_token();
    let until = Instant::now() + LIFETIME;
    let n = setup.boards.len();
    let ok = shortcut.as_ref().map(|_| ()).map_err(|e| e.clone());
    *shared.lock().unwrap_or_else(|e| e.into_inner()) = Some(Offer {
        token: token.clone(),
        until,
        setup,
        shortcut,
    });
    let port = serve(shared)
        .map_err(|e| format!("Could not open the setup page on this computer: {e}"))?;
    let url = format!("http://{ip}:{port}/p/{token}/");
    qr_path(&url).ok_or("Could not draw the code")?;
    log::info!(
        "pocket: a code for {n} board(s) at {ip}:{port}, shortcut {}",
        if ok.is_ok() {
            "signed"
        } else {
            "not available"
        }
    );
    Ok(PocketView::Ready {
        url,
        until,
        boards: n,
        shortcut: ok,
        ai,
    })
}

/// What a person calls the board: the name it was given (status "name"), else "HID-Fi 4C39EC".
pub fn board_label(b: &BoardView) -> String {
    b.wifi
        .as_ref()
        .map(|w| w.name.trim())
        .filter(|n| !n.is_empty())
        .map(str::to_string)
        .unwrap_or_else(|| format!("HID-Fi {}", short_mac(&b.mac)))
}

pub fn short_mac(mac: &str) -> String {
    mac.get(mac.len().saturating_sub(6)..)
        .unwrap_or(mac)
        .to_uppercase()
}

/// The last of the layouts already waiting, and what came after them. A busy computer worked them off one by one, and the board
/// typed by the one before the one before (found 2026-12-26 with 242 layouts in a row).
fn newest_layout(
    mut l: (String, String),
    rx: &std::sync::mpsc::Receiver<Cmd>,
) -> ((String, String), Option<Cmd>) {
    loop {
        match rx.try_recv() {
            Ok(Cmd::Layout(name, table)) => l = (name, table),
            other => return (l, other.ok()),
        }
    }
}

#[cfg(test)]
mod layout_tests {
    use super::*;

    #[test]
    fn only_the_newest_layout_is_sent_and_nothing_else_is_lost() {
        let (tx, rx) = std::sync::mpsc::channel();
        for n in ["French", "Lao", "Latvian"] {
            tx.send(Cmd::Layout(n.into(), n.into())).unwrap();
        }
        tx.send(Cmd::OtherAi(true)).unwrap();
        tx.send(Cmd::Layout("Thai".into(), "Thai".into())).unwrap();
        let first = || ("German".to_string(), String::new());
        let (l, other) = newest_layout(first(), &rx);
        assert_eq!(l.0, "Latvian");
        assert!(matches!(other, Some(Cmd::OtherAi(true))));
        let (l, other) = newest_layout(first(), &rx);
        assert!(l.0 == "Thai" && other.is_none());
        assert!(newest_layout(first(), &rx).0 .0 == "German");
    }
}

#[cfg(test)]
mod wifi_tests {
    use super::*;

    fn pocket_view(boards: Vec<(&str, BoardState)>) -> View {
        let mut v = crate::window::samples::all().into_iter().next().unwrap().1;
        v.name = "Test Mac".into();
        v.boards = boards
            .into_iter()
            .map(|(mac, board)| {
                let mut b = crate::window::samples::all()
                    .into_iter()
                    .find(|(n, _)| *n == "one-online")
                    .unwrap()
                    .1
                    .boards
                    .remove(0);
                b.mac = mac.into();
                b.board = board;
                b
            })
            .collect();
        v
    }

    #[test]
    fn the_phone_setup_is_prepared_served_and_says_why_when_it_cannot_be() {
        use std::io::{Read, Write};
        // No board: nothing to tell a phone.
        let shared: crate::pocket::Shared = Arc::new(Mutex::new(None));
        let e = pocket_prepare(&pocket_view(vec![]), shared.clone()).unwrap_err();
        assert!(e.contains("Plug a HID-Fi board"), "{e}");
        // A board on no network: a phone there could not reach it either.
        let e = pocket_prepare(
            &pocket_view(vec![(MAC, BoardState::NotOnNetwork)]),
            shared.clone(),
        )
        .unwrap_err();
        assert!(e.contains("join your") && e.contains("WiFi"), "{e}");
        // A board found: served at this computer's address toward it, with the code.
        let v = pocket_view(vec![(
            MAC,
            BoardState::Found {
                url: "http://127.0.0.1".into(),
                firmware: "hid_fi_v4.8.1".into(),
            },
        )]);
        let PocketView::Ready {
            url,
            shortcut,
            boards,
            ..
        } = pocket_prepare(&v, shared.clone()).unwrap()
        else {
            panic!("not ready")
        };
        assert!(
            url.starts_with("http://127.0.0.1:") && url.contains("/p/"),
            "{url}"
        );
        assert_eq!(boards, 1);
        // A Mac signs when it is signed in to iCloud; one that is not (a CI runner) says so.
        #[cfg(target_os = "macos")]
        assert!(
            shortcut.as_ref().map_or_else(
                |e| e.contains("iCloud") || e.contains("macOS did not"),
                |_| true
            ),
            "{shortcut:?}"
        );
        #[cfg(not(target_os = "macos"))]
        assert!(shortcut.unwrap_err().contains("Only a Mac"));
        let get = |path: &str| {
            let hp = url
                .trim_start_matches("http://")
                .split('/')
                .next()
                .unwrap()
                .to_string();
            let mut c = std::net::TcpStream::connect(&hp).unwrap();
            c.write_all(
                format!("GET {path} HTTP/1.1\r\nHost: x\r\nUser-Agent: iPhone OS 18_7 \r\n\r\n")
                    .as_bytes(),
            )
            .unwrap();
            let mut b = Vec::new();
            let _ = c.read_to_end(&mut b);
            b
        };
        let path = url.splitn(4, '/').nth(3).map(|p| format!("/{p}")).unwrap();
        let page = String::from_utf8_lossy(&get(&path)).to_string();
        assert!(
            page.starts_with("HTTP/1.1 200") && page.contains("From <b>Test Mac</b>"),
            "{}",
            &page[..200.min(page.len())]
        );
        let sc = get(&format!("{path}HID-Fi.shortcut"));
        let body = &sc[sc.windows(4).position(|w| w == b"\r\n\r\n").unwrap() + 4..];
        #[cfg(target_os = "macos")]
        if shortcut.is_ok() {
            assert!(body.starts_with(b"AEA1"), "a signed Shortcut");
        }
        let _ = body;
        // Taking the code away: the next request is told it is gone.
        *shared.lock().unwrap() = None;
        let gone = String::from_utf8_lossy(&get(&path)).to_string();
        assert!(
            gone.starts_with("HTTP/1.1 410") || gone.is_empty(),
            "{}",
            &gone[..60.min(gone.len())]
        );
    }

    const MAC: &str = "68EE8F4C39EC";

    #[test]
    fn a_boards_wifi_is_read_from_its_own_status_and_never_from_another_board() {
        let ok = r#"{"mac":"68:EE:8F:4C:39:EC","wifi_connected":true,"wifi_ssid":"Home\u0007 Net","wifi_rssi":-48,"wifi_ip":"192.168.0.114","ap_ssid":"ESP32-HID-4C39EC","ap_running":true}"#;
        let w = wifi_of(ok, MAC).unwrap();
        assert_eq!(
            (w.joined, w.ssid.as_str(), w.rssi, w.ip.as_str()),
            (true, "Home Net", -48, "192.168.0.114"),
            "control bytes dropped"
        );
        assert_eq!(w.signal(), "strong signal");
        let other = ok.replace("68:EE:8F:4C:39:EC", "B8:1F:3F:DA:1A:2C");
        assert!(
            wifi_of(&other, MAC).is_none(),
            "an address now held by another board says nothing about this one"
        );
        let off = r#"{"mac":"68EE8F4C39EC","wifi_connected":false,"wifi_ssid":"","wifi_rssi":0,"ap_ssid":"ESP32-HID-4C39EC","ap_running":true}"#;
        let w = wifi_of(off, MAC).unwrap();
        assert_eq!(
            (w.joined, w.ssid.as_str(), w.own.as_str()),
            (false, "", "ESP32-HID-4C39EC")
        );
        let ap_off = off.replace("\"ap_running\":true", "\"ap_running\":false");
        assert_eq!(
            wifi_of(&ap_off, MAC).unwrap().own,
            "",
            "its own WiFi switched off is not offered"
        );
        let long = ok.replace("Home\\u0007 Net", &"x".repeat(300));
        assert_eq!(
            wifi_of(&long, MAC).unwrap().ssid.len(),
            64,
            "a name is capped"
        );
        let silly = ok.replace("-48", "40");
        assert_eq!(
            wifi_of(&silly, MAC).unwrap().rssi,
            0,
            "an impossible signal is clamped"
        );
        assert!(wifi_of("not json", MAC).is_none());
    }

    #[test]
    fn signal_words_follow_the_thresholds_phones_use() {
        let w = |r| {
            BoardWifi {
                joined: true,
                rssi: r,
                ..Default::default()
            }
            .signal()
        };
        assert_eq!(
            [
                w(-40),
                w(-55),
                w(-56),
                w(-67),
                w(-68),
                w(-75),
                w(-76),
                w(-95)
            ],
            [
                "strong signal",
                "strong signal",
                "good signal",
                "good signal",
                "fair signal",
                "fair signal",
                "weak signal",
                "weak signal"
            ]
        );
    }
}

#[cfg(test)]
mod usb_probe_tests {
    use super::usb_from_status;

    #[test]
    fn a_boards_own_word_on_its_usb_is_read_and_nothing_else() {
        assert_eq!(
            usb_from_status(r#"{"status":"ok","usb_mounted":false,"mac":"x"}"#),
            Some(false)
        );
        assert_eq!(usb_from_status(r#"{"usb_mounted":true}"#), Some(true));
        assert_eq!(
            usb_from_status(r#"{"status":"ok"}"#),
            None,
            "an older board that does not say"
        );
        assert_eq!(
            usb_from_status(r#"{"usb_mounted":"yes"}"#),
            None,
            "never guessed from a wrong type"
        );
        assert_eq!(usb_from_status("<html>login</html>"), None);
    }
}

#[cfg(test)]
mod usb_of_tests {
    use super::usb_of;

    #[test]
    fn only_the_board_asked_about_answers_for_its_usb() {
        let da = r#"{"mac":"B8:1F:3F:DA:1A:2C","usb_mounted":false}"#;
        assert_eq!(usb_of(da, "B81F3FDA1A2C"), Some(Some(false)));
        // D-33: the old address now holds another board: never its answer
        assert_eq!(usb_of(da, "DCB4D909F7C8"), None);
        assert_eq!(
            usb_of(r#"{"usb_mounted":true}"#, "B81F3FDA1A2C"),
            None,
            "no MAC, not trusted"
        );
        assert_eq!(
            usb_of(r#"{"mac":"B8:1F:3F:DA:1A:2C"}"#, "b81f3fda1a2c"),
            Some(None),
            "an older board"
        );
    }

    /// A home's HID-Fi may be in any room: it needs the network, not this computer's USB.
    #[test]
    fn the_minis_hidfis_are_those_on_usb_and_the_paired_ones_that_answer() {
        use super::{HomeBoards, Remembered};
        use crate::minis::Boards as _;
        use std::sync::{Arc, Mutex};
        let far = |mac: &str, usb| Remembered {
            mac: mac.into(),
            url: Some(format!("http://{mac}/")),
            usb,
        };
        let mut v = crate::window::samples::view(vec![]);
        v.remembered = vec![
            far("a", Some(true)),
            far("b", None),
            far("c", Some(false)),
            Remembered {
                url: None,
                ..far("d", Some(true))
            },
        ];
        let l = HomeBoards(Arc::new(Mutex::new(v)), Default::default()).list();
        let l: Vec<_> = l.iter().map(|b| b.base.as_str()).collect();
        assert_eq!(
            l,
            ["http://a", "http://c"],
            "one that is off is not tried for ever"
        );
    }
}
