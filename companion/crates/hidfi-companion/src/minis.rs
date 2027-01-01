//! The Minis of this home, on this computer: which ones are on its cables, setting them up, their names. All serial work and
//! the home's book live on one thread of their own; the service and the window hold a [`Worker`] and read [`MinisView`].
//!
//! A cable is asked once who is on it, with a line that any other program ignores; what does not answer is somebody else's
//! board and is left alone until it is plugged in again. Opening a port never restarts a Mini (RTS is let go before DTR).
//! Several at once are done one after the other, each named by its own address, never by its place in a list.
use crate::store::Store;
use base64::Engine as _;
use hidfi_flash::port::Port;
use hidfi_mini::home::{Adopt, Become, Home, House, State, Status};
use serde_json::Value;
use std::collections::BTreeMap;
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// build.rs puts it there: the files of HIDFI_MINI_DIR, or nothing.
mod built_in {
    include!(concat!(env!("OUT_DIR"), "/mini_program.rs"));
}
pub mod ear;
pub mod line;
mod web;

/// So long a board has to say who it is; a Mini needs a few milliseconds, one that has just been plugged in about a second.
const LOOK: Duration = Duration::from_millis(3500);
const STOPPED: &str = "Cancelled. You can start again at any time.";
/// A light that blinks to be found does so for this long.
const FOUND: Duration = Duration::from_secs(10);
/// A chip that is off the bus for less than this has only started again.
const AWAY: Duration = Duration::from_millis(1500);
fn enough(s: &Stop) -> bool {
    matches!(
        *s.lock().unwrap_or_else(|e| e.into_inner()),
        Some((_, true))
    )
}
const UNPLUGGED: &str = "The Mini was unplugged.";
const EMPTY: &str = "There is no program on it.";
/// An empty chip says so itself, hundreds of times a second. It is listened to first and then asked nothing: it takes nothing, and macOS
/// does not close a cable while something is still on its way (2027-01-01: a new chip was never shown, the app could not be ended).
fn is_empty(port: &mut dyn Port) -> bool {
    let (begin, mut heard, mut b) = (Instant::now(), Vec::<u8>::new(), [0u8; 512]);
    while begin.elapsed() < Duration::from_millis(150) && heard.len() < 8192 {
        match port.read(&mut b, 20) {
            Ok(n) => heard.extend(&b[..n]),
            Err(_) => return false,
        }
        if heard.windows(18).any(|w| w == b"invalid header: 0x") {
            return true;
        }
    }
    false
}
/// A chip without a program is away from the bus for less than this.
const BLINK: Duration = Duration::from_millis(400);
/// An empty chip starts again and again; it is asked no more often than this.
const RETRY: Duration = Duration::from_secs(20);
/// How often the cables are looked at.
const TURN: Duration = Duration::from_millis(700);
/// So long a HID-Fi of this home has to say that it has none: longer than its last answer from before it joined is kept (service.rs).
const FORGOT: Duration = Duration::from_millis(if cfg!(test) { 150 } else { 30_000 });
/// How often the lines to the HID-Fis are looked at, while there is one.
const STEP: Duration = Duration::from_millis(20);
/// The same while nobody speaks: the first words wait in the HID-Fi so long, and nobody notices.
const QUIET: Duration = Duration::from_millis(80);

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum OnCable {
    /// Being asked who it is.
    Asking,
    /// A Mini that belongs nowhere yet.
    New,
    /// A Mini of this home, its number.
    Ours(i32),
    /// A Mini of another home.
    Others,
    /// Not a Mini: some other board. Not shown, and not asked again.
    Else,
    /// The port could not be used; why, for a person.
    Unusable(String),
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Cable {
    /// The chip's address, twelve hex digits: how everything here is named.
    pub mac: String,
    pub is: OnCable,
    /// It is being set up.
    pub busy: bool,
    /// The last thing to say about it: (good, text).
    pub note: Option<(bool, String)>,
    /// It asks for a yes: it belongs to another home.
    pub ask: bool,
    /// Its program's version, as it says itself.
    pub version: Option<String>,
    /// The program is being written, so many percent.
    pub making: Option<u8>,
    /// Its light blinks: somebody wants to know which one it is.
    pub blinking: bool,
}
/// What became of the last thing a person asked for (the page shows each number once).
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Said {
    pub no: u32,
    pub good: bool,
    pub text: String,
}
/// A HID-Fi that could join the home.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct OnNet {
    pub mac: String,
    pub busy: bool,
    pub note: Option<(bool, String)>,
    /// It asks for a yes: it belongs to another home.
    pub ask: bool,
    /// It is a HID-Fi of this home and has forgotten it: reset, or a new chip's memory.
    pub forgot: bool,
}
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct MinisView {
    /// There is a home on this computer.
    pub home: bool,
    /// Its file is damaged: nothing is done before a person decides.
    pub damaged: bool,
    /// `hidfi_mini::home::House::list`: nodes and cores.
    pub list: Value,
    pub cables: Vec<Cable>,
    /// Minis whose light blinks now, told over the air.
    pub blinking: Vec<i32>,
    /// Boards a person said "not this one" about, that are on a cable now.
    pub hidden: usize,
    /// HID-Fis this computer is paired with and reaches now, that are not in the home yet.
    pub boards: Vec<OnNet>,
    /// No HID-Fi has the latest changes yet, and it has had the time.
    pub waiting: bool,
    /// Tasks for this computer may be said at a Mini. `None`: it does not listen (no speech model yet, or no home).
    pub tasks: Option<bool>,
    /// The Mini's program that comes with this app.
    pub program: Option<&'static str>,
    /// What is new in that one.
    pub news: &'static str,
    /// Minis that are there and have an older one, and it can go over the air.
    pub old: usize,
    pub update: Option<Update>,
    /// Where the home was saved, and the code for it: shown, never logged, gone when the window is told to hide it.
    pub saved: Option<(String, String)>,
    /// Why the home of another computer was not taken, or that this one would be replaced.
    pub not_opened: Option<String>,
    /// What a HID-Fi of the home hears from them now, by number; a Mini that is missing here is not known.
    pub there: BTreeMap<i32, line::Known>,
    /// What became of the last request at each, and when.
    pub last: BTreeMap<i32, (line::Last, u64)>,
    pub said: Said,
}
impl MinisView {
    /// Something asked for at a Mini is held by a question that this computer itself shows on its screen.
    pub fn on_screen(&self) -> bool {
        self.last.values().any(|l| l.0 == line::Last::OnScreen)
    }
    /// The Mini whose request for this computer waits for a person to allow such requests: its name.
    pub fn needs_ok(&self) -> Option<&str> {
        let (node, _) = self
            .last
            .iter()
            .filter(|(_, l)| l.0 == line::Last::NeedsOk)
            .max_by_key(|(_, l)| l.1)?;
        let nodes = self.list["nodes"].as_array()?;
        nodes.iter().find(|n| n["node"] == *node)?["name"].as_str()
    }
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Do {
    /// Make the Mini with this address part of the home.
    SetUp {
        mac: String,
        name: String,
        room: String,
        yes: bool,
    },
    /// Make the HID-Fi with this address, paired with this computer, part of the home; the first one begins the home.
    Join {
        mac: String,
        yes: bool,
    },
    Rename {
        node: i32,
        name: String,
        room: String,
    },
    Shortcut {
        node: i32,
        button: i32,
        core: i32,
        keys: String,
    },
    Remove {
        node: i32,
    },
    /// Put the Mini's program on this board. `keep`: a newer one, its home stays.
    Make {
        mac: String,
        keep: bool,
    },
    /// The new program to every Mini, over the air: one tries it, the others follow. Again: enough of it.
    UpdateAll {
        on: bool,
    },
    /// The home into a file for another computer, or for the day this one is gone; its code is shown until [`Do::HideCode`].
    SaveHome,
    /// A HID-Fi was lost or stolen: new keys for the home, the same names.
    RenewHome,
    HideCode,
    /// The home of another computer, from its file and code. `replace`: this computer has one already, and a person said yes.
    OpenHome {
        file: Vec<u8>,
        code: String,
        replace: bool,
    },
    /// This board is something else: do not offer it again.
    NotThis {
        mac: String,
    },
    /// Offer them again after all.
    ShowHidden,
    /// "Which one is this?": its light blinks for a few seconds. By its address, on a cable or in the home.
    Blink {
        mac: String,
        on: bool,
    },
    /// Enough of what is being done with this one ([`Worker::act`] tells it at once: the worker itself is busy with it).
    Stop {
        mac: String,
    },
    /// Its microphone: off, or on again.
    Mic {
        node: i32,
        on: bool,
    },
    /// May tasks for this computer be said at a Mini?
    Tasks {
        on: bool,
    },
}
const OPEN_HOME: &str = "mini:{\"op\":\"open_home\"";
/// "mini:{...}" from the window's page. Only the shape is checked here; whether it can be done now, the worker knows.
pub fn parse_msg(msg: &str) -> Option<Do> {
    // Only a home that is brought along may be long: its file, as base64
    let most = if msg.starts_with(OPEN_HOME) {
        300_000
    } else {
        1000
    };
    let js = msg.strip_prefix("mini:").filter(|j| j.len() <= most)?;
    let v: Value = serde_json::from_str(js).ok()?;
    let text = |k: &str| {
        v[k].as_str()
            .filter(|t| t.len() <= 128 && !t.chars().any(char::is_control))
            .map(str::to_string)
    };
    let node = || v["node"].as_i64().and_then(|n| i32::try_from(n).ok());
    let mac = || {
        text("mac")
            .filter(|m| m.len() == 12 && m.bytes().all(|b| b.is_ascii_hexdigit()))
            .map(|m| m.to_ascii_uppercase())
    };
    match v["op"].as_str()? {
        "setup" => Some(Do::SetUp {
            mac: mac()?,
            name: text("name")?,
            room: text("room")?,
            yes: v["yes"] == true,
        }),
        "join" => Some(Do::Join {
            mac: mac()?,
            yes: v["yes"] == true,
        }),
        "rename" => Some(Do::Rename {
            node: node()?,
            name: text("name")?,
            room: text("room")?,
        }),
        "remove" => Some(Do::Remove { node: node()? }),
        "make" => Some(Do::Make {
            mac: mac()?,
            keep: v["keep"].as_bool()?,
        }),
        "update_all" => Some(Do::UpdateAll {
            on: v["on"].as_bool()?,
        }),
        "save_home" => Some(Do::SaveHome),
        "hide_code" => Some(Do::HideCode),
        // Only after the window has asked
        "renew_home" if v["yes"] == true => Some(Do::RenewHome),
        "open_home" => Some(Do::OpenHome {
            file: base64::engine::general_purpose::STANDARD
                .decode(v["file"].as_str()?)
                .ok()?,
            code: text("code")?,
            replace: v["replace"] == true,
        }),
        "not_this" => Some(Do::NotThis { mac: mac()? }),
        "show_hidden" => Some(Do::ShowHidden),
        "blink" => Some(Do::Blink {
            mac: mac()?,
            on: v["on"].as_bool()?,
        }),
        "stop" => Some(Do::Stop { mac: mac()? }),
        "mic" => Some(Do::Mic {
            node: node()?,
            on: v["on"].as_bool()?,
        }),
        "tasks" => Some(Do::Tasks {
            on: v["on"].as_bool()?,
        }),
        _ => None,
    }
}
/// Asked before this computer's own home makes way for another one.
pub const REPLACES: &str =
    "This computer has a home already. Opened here, the other one takes its place.";
/// The rules' words as a sentence for a person.
fn sentence(t: &str) -> String {
    let mut c = t.chars();
    let s: String = c
        .next()
        .map(|f| f.to_uppercase().collect::<String>() + c.as_str())
        .unwrap_or_default();
    if s.is_empty() || s.ends_with(['.', '!', '?']) {
        s
    } else {
        s + "."
    }
}
type Done = Box<dyn FnOnce(Result<(), String>) + Send>;
enum Msg {
    Do(Do, Done),
    Quit,
}

/// The Mini's program, as it came with this app.
#[derive(Clone, Copy)]
pub struct Program {
    pub version: &'static str,
    pub parts: hidfi_flash::mini::Parts<'static>,
    /// What it is, signed by the maker (link/update.h): without it, it only goes over the cable.
    pub sheet: Option<&'static [u8]>,
    /// What is new in it, for a person. May be empty.
    pub news: &'static str,
    /// The speech model for a HID-Fi's own ear and its signed sheet (stock.h): sheet, model.
    pub model: Option<(&'static [u8], &'static [u8])>,
}
impl Program {
    /// 8 bits each, as the Minis say theirs: 0x000102 is 0.1.2.
    pub fn number(&self) -> u32 {
        let mut p = self
            .version
            .split('.')
            .map(|p| p.parse::<u8>().unwrap_or(0) as u32);
        let mut n = || p.next().unwrap_or(0);
        n() << 16 | n() << 8 | n()
    }
}
/// The new program on its way to all Minis.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Update {
    /// To the HID-Fi, in percent; after 100 the Minis get it from there.
    pub percent: u8,
    /// So many have it, of those that are there.
    pub done: usize,
    pub of: usize,
    /// The names' numbers of those that tried it and went back.
    pub gave_up: Vec<i32>,
}
enum Making {
    At(u8),
    Over(Result<(), String>),
}
fn why_not_made(e: &hidfi_flash::flasher::FlashError) -> String {
    use hidfi_flash::flasher::FlashError as F;
    match e {
        F::WrongChip(9) => {
            "This is an ESP32-S3, a HID-Fi's chip. A Mini needs an ESP32-C3. Nothing was changed."
                .into()
        }
        F::WrongChip(_) => {
            "This is not an ESP32-C3, and a Mini needs one. Nothing was changed.".into()
        }
        F::Port(_) => {
            "The cable was pulled out, or the board went away. Plug it in and try again.".into()
        }
        F::Timeout(_) => {
            "The board does not answer. Hold its BOOT button while you plug it in, then try again."
                .into()
        }
        F::Cancelled => "Stopped.".into(),
        F::Check(_) | F::Refused(..) => {
            "It could not be written correctly. Try again, with another cable if it happens twice."
                .into()
        }
    }
}
/// Is `new` newer than what the Mini says it has? Numbers with dots; anything else is not compared.
pub fn newer(new: &str, has: &str) -> bool {
    let n = |v: &str| {
        v.split('.')
            .map(|p| p.parse::<u32>().ok())
            .collect::<Option<Vec<_>>>()
    };
    matches!((n(new), n(has)), (Some(a), Some(b)) if a > b)
}

/// A chip's own USB port on this computer: its address and its path.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Chip {
    pub mac: String,
    pub path: String,
}
pub trait Cables: Send + Sync {
    fn list(&self) -> Vec<Chip>;
    fn open(&self, path: &str) -> Result<Box<dyn Port + Send>, String>;
    /// Where a saved home goes.
    fn downloads(&self) -> Option<std::path::PathBuf> {
        dirs::download_dir()
    }
    /// What a new Mini gets. `None`: this app was built without it.
    fn program(&self) -> Option<Program> {
        None
    }
}
/// How this computer writes down what is said.
pub struct Engines {
    pub ready: Box<dyn Fn() -> bool + Send>,
    pub make: ear::Engines,
    pub tasks: Arc<dyn line::Tasks>,
}
/// A HID-Fi that answers on the network: its address and where.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Board {
    pub mac: String,
    pub base: String,
    /// On this computer's USB.
    pub here: bool,
    /// It says itself that it belongs to no home.
    pub homeless: bool,
}
pub trait Boards: Send {
    /// Those this computer reaches now.
    fn list(&self) -> Vec<Board>;
    /// One request to /api/companion. `Err`: the board's word for what is wrong, or that it was not reached.
    fn post(&self, base: &str, r: &hidfi_core::proto::Request) -> Result<Value, String>;
    /// The line for the home's book (line.rs).
    fn line(&self, base: &str) -> std::io::Result<Box<dyn line::Wire>> {
        Ok(Box::new(line::Tcp::to(base)?))
    }
    fn wait(&self, d: Duration) {
        std::thread::sleep(d);
    }
}
pub struct NoBoards;
impl Boards for NoBoards {
    fn list(&self) -> Vec<Board> {
        Vec::new()
    }
    fn post(&self, _: &str, _: &hidfi_core::proto::Request) -> Result<Value, String> {
        Err("none".into())
    }
}
pub struct RealCables;
impl Cables for RealCables {
    fn program(&self) -> Option<Program> {
        built_in::PROGRAM
    }
    fn list(&self) -> Vec<Chip> {
        let Ok(ports) = serialport::available_ports() else {
            return Vec::new();
        };
        ports
            .into_iter()
            .filter(|p| !p.port_name.contains("/tty."))
            .filter_map(|p| match p.port_type {
                serialport::SerialPortType::UsbPort(u)
                    if u.vid == hidfi_core::discovery::ESPRESSIF_VID
                        && u.product
                            .as_deref()
                            .is_some_and(|n| n.to_lowercase().contains("jtag")) =>
                {
                    let mac = hidfi_core::discovery::Mac::parse(u.serial_number.as_deref()?)?;
                    Some(Chip {
                        mac: mac.hex(),
                        path: p.port_name,
                    })
                }
                _ => None,
            })
            .collect()
    }
    fn open(&self, path: &str) -> Result<Box<dyn Port + Send>, String> {
        match hidfi_flash::serial::Serial::open(path, 115_200) {
            Ok(p) => Ok(Box::new(p.impatient())),
            Err(e) if cfg!(target_os = "linux") && e.to_string().to_lowercase().contains("permission") => Err(
                "This computer does not let the Companion use USB serial ports. Add yourself to the 'dialout' group \
                 (sudo usermod -aG dialout $USER), log out and in, then plug the Mini in again."
                    .into(),
            ),
            Err(_) => Err("Another program is using this Mini's cable. Close it, then plug the Mini in again.".into()),
        }
    }
}

#[derive(Clone)]
pub struct Worker {
    tx: Sender<Msg>,
    /// What is being set up now, and whether somebody has had enough of it.
    stop: Stop,
}
/// What a board has said it is, and its program's version. `None`: it is gone.
type Answer = Option<(OnCable, Option<String>)>;
type Blinks = (
    Arc<std::sync::atomic::AtomicBool>,
    Receiver<Result<(), String>>,
);
type Stop = Arc<Mutex<Option<(String, bool)>>>;
impl Worker {
    pub fn start(
        store: Store,
        cables: Box<dyn Cables>,
        boards: Box<dyn Boards>,
        engines: Option<Engines>,
        view: Arc<Mutex<Arc<MinisView>>>,
        changed: impl Fn() + Send + 'static,
    ) -> Worker {
        let (tx, rx) = channel();
        let stop: Stop = Arc::default();
        let stop2 = stop.clone();
        std::thread::Builder::new()
            .name("minis".into())
            .spawn(move || {
                Run {
                    store,
                    cables: cables.into(),
                    boards,
                    engines,
                    stop: stop2,
                    asking: BTreeMap::new(),
                    away: BTreeMap::new(),
                    blinks: BTreeMap::new(),
                    found: BTreeMap::new(),
                    near: BTreeMap::new(),
                    homeless: BTreeMap::new(),
                    view,
                    changed: Box::new(changed),
                    house: None,
                    lines: Default::default(),
                    looked: None,
                    asked: BTreeMap::new(),
                    saved: None,
                    not_opened: None,
                    ours: vec![],
                    nodes: vec![],
                    making: BTreeMap::new(),
                    there: BTreeMap::new(),
                    damaged: false,
                    seen: BTreeMap::new(),
                    said: Said::default(),
                    t0: Instant::now(),
                }
                .run(rx)
            })
            .expect("the thread of the Minis");
        Worker { tx, stop }
    }
    /// `done` is told what became of it, from the worker's thread.
    pub fn act(&self, d: Do, done: impl FnOnce(Result<(), String>) + Send + 'static) {
        if let Do::Stop { mac } = &d {
            let mut now = self.stop.lock().unwrap_or_else(|e| e.into_inner());
            if let Some((m, enough)) = now.as_mut() {
                *enough |= m == mac;
            }
        }
        if let Err(e) = self.tx.send(Msg::Do(d, Box::new(done))) {
            if let Msg::Do(_, done) = e.0 {
                done(Err("The Companion is closing.".into()))
            }
        }
    }
    pub fn quit(&self) {
        let _ = self.tx.send(Msg::Quit);
    }
}

struct Run {
    store: Store,
    cables: Arc<dyn Cables>,
    boards: Box<dyn Boards>,
    stop: Stop,
    /// Those that are being asked who they are, each in a thread of its own: ten on a hub take no longer than one.
    asking: BTreeMap<String, Receiver<Answer>>,
    /// Since when a chip is off the bus. One that restarts is back within a second, and its card stays.
    away: BTreeMap<String, Instant>,
    /// Lights that blink through the cable: enough of it, and what became of it.
    blinks: BTreeMap<String, Blinks>,
    /// Those that blink over the air, until when.
    found: BTreeMap<i32, Instant>,
    /// For what is said at a Mini; `ready` once the speech model is there. Taken when the listening begins.
    engines: Option<Engines>,
    near: BTreeMap<String, OnNet>,
    /// The home's own HID-Fis that say they belong to none, and since when.
    homeless: BTreeMap<String, Instant>,
    view: Arc<Mutex<Arc<MinisView>>>,
    changed: Box<dyn Fn() + Send>,
    house: Option<Home>,
    lines: line::Lines,
    looked: Option<Instant>,
    /// When each cable was asked last who is there.
    asked: BTreeMap<String, Instant>,
    /// The addresses of the home's HID-Fis, as of the last look: the lines ask twenty times a second.
    saved: Option<(String, String)>,
    not_opened: Option<String>,
    ours: Vec<String>,
    nodes: Vec<i32>,
    making: BTreeMap<String, Receiver<Making>>,
    there: BTreeMap<i32, line::Known>,
    damaged: bool,
    seen: BTreeMap<String, Cable>,
    said: Said,
    t0: Instant,
}
impl Run {
    fn run(mut self, rx: Receiver<Msg>) {
        match self.store.home(|b| House::read(b).is_some()) {
            Ok(b) => self.house = b.and_then(|b| line::home(&b)),
            Err(()) => self.damaged = true,
        }
        self.show();
        loop {
            if self.looked.is_none_or(|t| t.elapsed() >= TURN) {
                self.look();
                self.looked = Some(Instant::now());
            }
            self.answered();
            self.blinked();
            self.talk_lines();
            match rx.recv_timeout(self.rest()) {
                Ok(Msg::Do(d, done)) => {
                    let said = match &d {
                        Do::SetUp { .. }
                        | Do::Join { .. }
                        | Do::Make { .. }
                        | Do::NotThis { .. }
                        | Do::UpdateAll { .. }
                        | Do::SaveHome
                        | Do::HideCode
                        | Do::Blink { .. }
                        | Do::ShowHidden
                        | Do::Stop { .. } => None, // told on its own card
                        Do::RenewHome => Some("Your home has new keys. Choose your HID-Fi again, then plug in each Mini once."),
                        Do::Tasks { on } => Some(if *on {
                            "Your Minis can ask this computer now."
                        } else {
                            "Your Minis only work with the home now."
                        }),
                        Do::OpenHome { .. } => Some("This computer belongs to the home now."),
                        Do::Mic { .. } => Some("Asked. The Mini shows here what it did."),
                        Do::Rename { .. } => Some("Saved."),
                        Do::Shortcut { .. } => Some("Saved."),
                        Do::Remove { .. } => {
                            Some("Removed. This Mini no longer belongs to your home.")
                        }
                    };
                    let r = self.act(d);
                    let now = self.t0.elapsed().as_millis() as u32;
                    if let Some(h) = self.house.as_mut() {
                        self.lines.touched(h, now);
                    }
                    if let Some(good) = said {
                        let text = r.as_ref().err().map_or(good.to_string(), |e| sentence(e));
                        self.said = Said {
                            no: self.said.no + 1,
                            good: r.is_ok(),
                            text,
                        };
                    }
                    self.show();
                    done(r);
                }
                Ok(Msg::Quit) | Err(RecvTimeoutError::Disconnected) => return,
                Err(RecvTimeoutError::Timeout) => {}
            }
        }
    }
    /// Until the next look: quick while somebody speaks or a program goes out, seldom while nothing happens.
    fn rest(&self) -> Duration {
        if self.lines.busy() {
            STEP
        } else if !self.asking.is_empty() || !self.blinks.is_empty() {
            STEP * 2
        } else if self.lines.any() {
            QUIET
        } else if self.making.is_empty() {
            TURN
        } else {
            TURN / 3
        }
    }
    fn show(&mut self) {
        let v = MinisView {
            home: self.house.is_some(),
            damaged: self.damaged,
            list: self
                .house
                .as_mut()
                .map(|h| h.house().list())
                .unwrap_or_default(),
            cables: self
                .seen
                .values()
                // Nothing is said of one before it has said itself what it is
                .filter(|c| c.is != OnCable::Asking)
                .filter(|c| {
                    c.is != OnCable::Else
                        || c.making.is_some()
                        || c.note.is_some()
                        || self.bare(&c.mac)
                })
                .cloned()
                .collect(),
            blinking: self.found.keys().copied().collect(),
            hidden: self
                .store
                .no_minis()
                .iter()
                .filter(|m| self.seen.get(*m).is_some_and(|c| c.is == OnCable::Else))
                .count(),
            boards: self.near.values().cloned().collect(),
            program: self.cables.program().map(|p| p.version),
            news: self.cables.program().map_or("", |p| p.news),
            saved: self.saved.clone(),
            not_opened: self.not_opened.clone(),
            old: self.old(),
            update: self.lines.update(&self.there),
            there: self.there.clone(),
            last: self.lines.last.clone(),
            tasks: self
                .lines
                .stops
                .as_ref()
                .map(|_| self.lines.tasks.is_some()),
            waiting: self.house.is_some() && self.lines.waiting(),
            said: self.said.clone(),
        };
        let mut now = self.view.lock().unwrap_or_else(|e| e.into_inner());
        if **now != v {
            *now = Arc::new(v);
            drop(now);
            (self.changed)();
        }
    }
    fn save(&mut self, twice: bool) -> Result<(), String> {
        let Some(h) = self.house.as_mut() else {
            return Ok(());
        };
        let p = h.house().plain();
        if p.is_empty() {
            return Err("The home's book is full.".into());
        }
        let r = if twice {
            self.store.save_home_twice(&p)
        } else {
            self.store.save_home(&p)
        };
        r.map_err(|e| {
            log::error!("the home's book could not be saved: {e}");
            "The home's book could not be saved on this computer: nothing was done.".into()
        })
    }
    /// Asks one who it is, beside everything else.
    fn ask(&mut self, c: &Chip) {
        let (tx, rx) = channel();
        self.asking.insert(c.mac.clone(), rx);
        self.asked.insert(c.mac.clone(), Instant::now());
        let mac = c.mac.clone();
        let (cables, c, t0) = (self.cables.clone(), c.clone(), self.t0);
        let plain = self.house.as_mut().map(|h| h.house().plain());
        let dir = self.store.dir().to_path_buf();
        let asked = std::thread::Builder::new()
            .name("who is it".into())
            .spawn(move || {
                let mut house = plain.and_then(|p| House::read(&p)).map(Home::new);
                let _ = tx.send(Self::who(&*cables, &c, &mut house, &dir, t0));
            });
        if asked.is_err() {
            self.asking.remove(&mac);
        }
    }
    /// `None`: it is gone.
    fn who(
        cables: &dyn Cables,
        c: &Chip,
        house: &mut Option<Home>,
        dir: &std::path::Path,
        t0: Instant,
    ) -> Answer {
        let store = Store::open(dir.to_path_buf()).ok()?;
        let said = cables.open(&c.path).and_then(|mut port| {
            let gone = |_| UNPLUGGED.to_string();
            if is_empty(&mut *port) {
                return Err(EMPTY.into());
            }
            Self::through(
                &mut *port,
                house,
                &store,
                t0,
                (Become::Look, false, LOOK),
                gone,
                &|| false,
            )
        });
        let is = match said {
            Ok(s) if s.state == State::Good && s.place >= 48 && s.belongs => OnCable::Else,
            Ok(s) if s.state == State::Good && !s.belongs => OnCable::New,
            Ok(s) if s.state == State::Good && s.mine => OnCable::Ours(s.node),
            Ok(s) if s.state == State::Good => OnCable::Others,
            Ok(_) => OnCable::Else,
            Err(why) if why == EMPTY => OnCable::Else,
            // An empty chip, as it comes from the shop, starts again and again: its cable comes and goes and takes nothing. It is
            // there all the same, and can become a Mini
            Err(why) if why == UNPLUGGED => {
                std::thread::sleep(BLINK);
                if !cables.list().iter().any(|x| x.mac == c.mac) {
                    return None; // really gone
                }
                OnCable::Else
            }
            Err(why) => OnCable::Unusable(why),
        };
        let version = (!matches!(is, OnCable::Else | OnCable::Unusable(_)))
            .then(|| Self::version(cables, c))
            .flatten();
        Some((is, version))
    }
    /// Its cable is needed: whoever is asking over it just now finishes first.
    fn hear_out(&mut self, mac: &str) {
        let Some(rx) = self.asking.remove(mac) else {
            return;
        };
        if let Ok(a) = rx.recv_timeout(LOOK + Duration::from_secs(2)) {
            self.know(mac, a);
        }
    }
    fn know(&mut self, mac: &str, a: Answer) {
        match a {
            None => drop(self.seen.remove(mac)),
            Some((is, version)) => {
                if let Some(c) = self.seen.get_mut(mac).filter(|c| c.making.is_none()) {
                    (c.is, c.version) = (is, version);
                }
            }
        }
    }
    /// What those that were asked have said.
    fn answered(&mut self) {
        use std::sync::mpsc::TryRecvError;
        let mut said = vec![];
        for (mac, rx) in &self.asking {
            match rx.try_recv() {
                Ok(a) => said.push((mac.clone(), a)),
                Err(TryRecvError::Disconnected) => said.push((mac.clone(), None)),
                Err(TryRecvError::Empty) => {}
            }
        }
        if said.is_empty() {
            return;
        }
        for (mac, a) in said {
            self.asking.remove(&mac);
            self.know(&mac, a);
        }
        self.show();
    }
    /// "Which one is this?" One of the home that is in reach is told over the air; any other on a cable by its chip's own loader.
    fn blink(&mut self, mac: &str, on: bool) -> Result<(), String> {
        let now = self.t0.elapsed().as_millis() as u32;
        if let Some((enough, _)) = self.blinks.get(mac) {
            if !on {
                enough.store(true, std::sync::atomic::Ordering::Relaxed);
            }
            return Ok(());
        }
        let node = self.house.as_mut().and_then(|h| {
            let l = h.house().list();
            let l = l["nodes"].as_array()?;
            let n = l.iter().find(|n| {
                n["mac"]
                    .as_str()
                    .is_some_and(|m| m.eq_ignore_ascii_case(mac))
            })?;
            i32::try_from(n["node"].as_i64()?).ok()
        });
        if let (Some(n), Some(h)) = (node, self.house.as_mut()) {
            let there = self
                .there
                .get(&n)
                .is_some_and(|k| k.seen == hidfi_mini::home::Seen::There);
            if (there || !on) && self.lines.find(h, n, on, now) {
                if on {
                    self.found.insert(n, Instant::now() + FOUND);
                } else {
                    self.found.remove(&n);
                }
                return Ok(());
            }
        }
        if !on {
            return Ok(());
        }
        self.hear_out(mac);
        let away = "It cannot be reached now. Plug it into this computer, or give it power near your HID-Fi.";
        let chip = self
            .cables
            .list()
            .into_iter()
            .find(|c| c.mac == mac)
            .ok_or(away)?;
        let c = self.seen.get_mut(mac).ok_or(away)?;
        if c.busy || c.is == OnCable::Asking {
            return Err("It is busy. Try again in a moment.".into());
        }
        let at = hidfi_core::discovery::Mac::parse(mac).ok_or("This board has no address.")?;
        let port = self.cables.open(&chip.path)?;
        (c.busy, c.blinking, c.note) = (true, true, None);
        let (tx, rx) = channel();
        let enough = Arc::new(std::sync::atomic::AtomicBool::new(false));
        self.blinks.insert(mac.to_string(), (enough.clone(), rx));
        std::thread::Builder::new()
            .name("which one".into())
            .spawn(move || {
                use hidfi_flash::flasher::FlashError as F;
                let mut f = hidfi_flash::flasher::Flasher::new(crate::recovery::DynPort(port));
                let r = hidfi_flash::mini::blink(&mut f, at.0, &mut || {
                    !enough.load(std::sync::atomic::Ordering::Relaxed)
                });
                let _ = tx.send(r.map_err(|e| match e {
                    F::WrongChip(9) => "This is an ESP32-S3, a HID-Fi's chip. Its light cannot be switched from here.".into(),
                    F::WrongChip(_) => "This is not an ESP32-C3. Its light cannot be switched from here.".into(),
                    F::Timeout(_) => "It does not answer. Unplug it, plug it in again, then try once more.".to_string(),
                    e => why_not_made(&e),
                }));
            })
            .map_err(|_| "This could not be begun.")?;
        Ok(())
    }
    fn blinked(&mut self) {
        let now = self.t0.elapsed().as_millis() as u32;
        let over: Vec<i32> = self
            .found
            .iter()
            .filter(|(_, t)| Instant::now() >= **t)
            .map(|(n, _)| *n)
            .collect();
        let done: Vec<(String, Result<(), String>)> = self
            .blinks
            .iter()
            .filter_map(|(m, (_, rx))| match rx.try_recv() {
                Ok(r) => Some((m.clone(), r)),
                Err(std::sync::mpsc::TryRecvError::Disconnected) => Some((m.clone(), Ok(()))),
                Err(std::sync::mpsc::TryRecvError::Empty) => None,
            })
            .collect();
        if over.is_empty() && done.is_empty() {
            return;
        }
        for n in over {
            self.found.remove(&n);
            if let Some(h) = self.house.as_mut() {
                self.lines.find(h, n, false, now);
            }
        }
        for (m, r) in done {
            self.blinks.remove(&m);
            // It has just been started again, and may be off the bus for a moment
            self.away.insert(m.clone(), Instant::now());
            if let Some(c) = self.seen.get_mut(&m) {
                (c.busy, c.blinking) = (false, false);
                c.note = r.err().map(|e| (false, e));
            }
        }
        self.show();
    }
    /// What came and what went. New ones are asked who they are.
    fn look(&mut self) {
        let ours = self.cores();
        self.ours = ours.iter().map(|c| c.1.clone()).collect();
        let l = self
            .house
            .as_mut()
            .map(|h| h.house().list())
            .unwrap_or_default();
        self.nodes = l["nodes"]
            .as_array()
            .into_iter()
            .flatten()
            .filter_map(|n| Some(n["node"].as_i64()? as i32))
            .collect();
        let boards = self.boards.list();
        // A HID-Fi that is being written shows itself as a bare chip for that time. It is no Mini and is not asked, nor offered to become one.
        let hidfi = |mac: &str| {
            ours.iter().any(|c| c.1 == mac)
                || boards.iter().any(|b| b.mac.eq_ignore_ascii_case(mac))
                || hidfi_core::discovery::Mac::parse(mac)
                    .is_some_and(|m| self.store.key_for(&m).is_some())
        };
        let mut chips = self.cables.list();
        chips.retain(|c| !hidfi(&c.mac));
        let lost: Vec<&String> = boards
            .iter()
            .filter(|b| b.homeless)
            .map(|b| &b.mac)
            .collect();
        self.homeless.retain(|m, _| lost.contains(&m));
        for m in lost.into_iter().filter(|m| self.ours.contains(m)) {
            self.homeless.entry(m.clone()).or_insert_with(Instant::now);
        }
        let homeless = &self.homeless;
        let forgot = |m: &String| homeless.get(m).is_some_and(|t| t.elapsed() >= FORGOT);
        let near: Vec<String> = boards
            .into_iter()
            .filter(|b| {
                hidfi_core::discovery::Mac::parse(&b.mac)
                    .is_some_and(|m| self.store.key_for(&m).is_some())
            })
            .map(|b| b.mac)
            .filter(|m| !ours.iter().any(|c| c.1 == *m) || forgot(m))
            .collect();
        self.near.retain(|m, _| near.contains(m));
        for mac in near {
            let forgot = forgot(&mac);
            let n = self.near.entry(mac.clone()).or_insert(OnNet {
                mac,
                ..Default::default()
            });
            n.forgot = forgot;
        }
        self.made();
        // One that is being written, or has just been started again, goes away for a moment
        let mut back = vec![];
        for m in self.seen.keys() {
            let here = chips.iter().any(|c| c.mac == *m);
            match (here, self.away.contains_key(m)) {
                (false, false) => drop(self.away.insert(m.clone(), Instant::now())),
                (true, true) => {
                    self.away.remove(m);
                    back.push(m.clone());
                }
                _ => {}
            }
        }
        let gone = |m: &String, away: &BTreeMap<String, Instant>| {
            away.get(m).is_some_and(|t| t.elapsed() >= AWAY)
        };
        let (making, blinks, away) = (&self.making, &self.blinks, &self.away);
        self.seen
            .retain(|m, _| making.contains_key(m) || blinks.contains_key(m) || !gone(m, away));
        let seen = &self.seen;
        self.away.retain(|m, _| seen.contains_key(m));
        self.asking.retain(|m, _| seen.contains_key(m));
        for c in chips {
            let idle = !self.making.contains_key(&c.mac)
                && !self.blinks.contains_key(&c.mac)
                && !self.asking.contains_key(&c.mac);
            match self.seen.get(&c.mac) {
                // Plugged in again: it is asked anew, and its card stays meanwhile. Not the empty ones, that come and go all the time
                // so often: those only after a while. (A board that got its program from elsewhere stayed "without a program" for ever.)
                Some(e)
                    if back.contains(&c.mac)
                        && idle
                        && (e.is != OnCable::Else
                            || self.asked.get(&c.mac).is_none_or(|t| t.elapsed() >= RETRY)) =>
                {
                    self.ask(&c)
                }
                Some(_) => {}
                None => {
                    // Not shown while it is asked: most boards on a desk are not Minis.
                    let e = Cable {
                        mac: c.mac.clone(),
                        is: OnCable::Asking,
                        busy: false,
                        note: None,
                        ask: false,
                        version: None,
                        making: None,
                        blinking: false,
                    };
                    self.seen.insert(c.mac.clone(), e);
                    self.ask(&c);
                }
            }
        }
        self.show();
    }
    /// How many Minis could get a newer program over the air.
    fn old(&self) -> usize {
        let Some(p) = self.cables.program().filter(|p| p.sheet.is_some()) else {
            return 0;
        };
        self.there
            .values()
            .filter(|k| {
                k.seen == hidfi_mini::home::Seen::There && k.version.is_some_and(|v| v < p.number())
            })
            .count()
    }
    /// A chip without a Mini's program, that could get one: this app has it, and nobody has said "not this one".
    fn bare(&self, mac: &str) -> bool {
        self.cables.program().is_some() && !self.store.no_minis().iter().any(|m| m == mac)
    }
    /// "?": what it is. Anything but a Mini's answer is no version.
    fn version(cables: &dyn Cables, c: &Chip) -> Option<String> {
        let mut port = cables.open(&c.path).ok()?;
        let (begin, mut asked, mut got, mut b) = (Instant::now(), 0, Vec::new(), [0u8; 512]);
        while begin.elapsed() < Duration::from_millis(1500) && got.len() < 8192 {
            // One that has just started may miss the first question
            if begin.elapsed() >= Duration::from_millis(300) * asked {
                port.write_all(b"\n?\n").ok()?;
                asked += 1;
            }
            let n = port.read(&mut b, 50).ok()?;
            got.extend(&b[..n]);
            let text = String::from_utf8_lossy(&got).into_owned();
            let said = text.split('\n').rev().skip(1).find_map(|l| {
                serde_json::from_str::<Value>(l.trim()).ok()?["hidfi_mini"]
                    .as_str()
                    .map(str::to_string)
            });
            if said.is_some() {
                return said.filter(|v| v.len() <= 16 && v.chars().all(|c| c.is_ascii_graphic()));
            }
        }
        None
    }
    /// The Mini's program onto a chip, in a thread of its own: it takes a while, and voices and other Minis do not wait for it.
    fn make(&mut self, mac: &str, keep: bool) -> Result<(), String> {
        self.hear_out(mac);
        let program = self
            .cables
            .program()
            .ok_or("This app does not have the Mini's program with it.")?;
        let chip = self
            .cables
            .list()
            .into_iter()
            .find(|c| c.mac == mac)
            .ok_or("This board is not on a cable any more.")?;
        let c = self
            .seen
            .get_mut(mac)
            .ok_or("This board is not on a cable any more.")?;
        let may = match c.is {
            OnCable::Else | OnCable::New => true,
            // What belongs somewhere only gets a newer program, and stays where it belongs
            OnCable::Ours(_) | OnCable::Others => keep,
            OnCable::Asking | OnCable::Unusable(_) => false,
        };
        if !may || c.busy {
            return Err("This cannot be done with this board now.".into());
        }
        let at = hidfi_core::discovery::Mac::parse(mac).ok_or("This board has no address.")?;
        let port = self.cables.open(&chip.path)?;
        let (tx, rx) = channel();
        (c.busy, c.note, c.making) = (true, None, Some(0));
        self.making.insert(mac.to_string(), rx);
        std::thread::Builder::new()
            .name("a new Mini".into())
            .spawn(move || {
                let mut f = hidfi_flash::flasher::Flasher::new(crate::recovery::DynPort(port));
                let r =
                    hidfi_flash::mini::write(&mut f, at.0, program.parts, keep, &mut |n, all| {
                        tx.send(Making::At((n * 100 / all.max(1)) as u8)).is_ok()
                    });
                let _ = tx.send(Making::Over(r.map_err(|e| why_not_made(&e))));
            })
            .map_err(|_| "This could not be begun.")?;
        Ok(())
    }
    /// How far the new ones are.
    fn made(&mut self) {
        let mut over = vec![];
        for (mac, rx) in &self.making {
            loop {
                match rx.try_recv() {
                    Ok(Making::At(p)) => {
                        if let Some(c) = self.seen.get_mut(mac) {
                            c.making = Some(p);
                        }
                    }
                    Ok(Making::Over(r)) => over.push((mac.clone(), r)),
                    Err(std::sync::mpsc::TryRecvError::Empty) => break,
                    Err(std::sync::mpsc::TryRecvError::Disconnected) => {
                        if !over.iter().any(|o| o.0 == *mac) {
                            over.push((mac.clone(), Err("It broke off. Try again.".into())));
                        }
                        break;
                    }
                }
            }
        }
        for (mac, r) in over {
            self.making.remove(&mac);
            match r {
                // It is asked again who it is, as if it had just been plugged in
                Ok(()) => drop(self.seen.remove(&mac)),
                Err(why) => {
                    if let Some(c) = self.seen.get_mut(&mac) {
                        (c.busy, c.making, c.note) = (false, None, Some((false, why)));
                    }
                }
            }
        }
    }
    /// One talk over one cable, to its end.
    fn talk(&mut self, c: &Chip, to: Become, yes: bool, most: Duration) -> Result<Status, String> {
        let mut port = self.cables.open(&c.path)?;
        let gone = |_| UNPLUGGED.to_string();
        let stop = self.stop.clone();
        Self::through(
            &mut *port,
            &mut self.house,
            &self.store,
            self.t0,
            (to, yes, most),
            gone,
            &|| enough(&stop),
        )
    }
    fn through(
        port: &mut dyn Port,
        house: &mut Option<Home>,
        store: &Store,
        t0: Instant,
        (to, yes, most): (Become, bool, Duration),
        gone: impl Fn(std::io::Error) -> String,
        enough: &dyn Fn() -> bool,
    ) -> Result<Status, String> {
        let start = Instant::now();
        // Looking needs a home for nothing but the comparison: without one, an empty one that is thrown away.
        let mut none = None;
        let house = match house.as_mut() {
            Some(h) => h.house(),
            None => none.insert(House::fresh()),
        };
        let mut a = Adopt::new(house, to, yes, t0.elapsed().as_millis() as u32);
        let mut buf = [0u8; 512];
        loop {
            let s = a.status();
            if s.must_save {
                let p = a.plain();
                if p.is_empty() || store.save_home(&p).is_err() {
                    return Err(
                        "The home's book could not be saved on this computer: nothing was done."
                            .into(),
                    );
                }
                a.saved();
            }
            if s.state != State::Working {
                return Ok(a.status());
            }
            if enough() {
                return Err(STOPPED.into());
            }
            if start.elapsed() > most {
                return Ok(Status {
                    state: State::Bad,
                    ..s
                });
            }
            let now = t0.elapsed().as_millis() as u32;
            if let Some(l) = a.out(now) {
                port.write_all(b"\n").map_err(&gone)?;
                port.write_all(&l).map_err(&gone)?;
            }
            let n = port.read(&mut buf, 20).map_err(&gone)?;
            a.input(&buf[..n], now);
        }
    }
    /// The lines to the HID-Fis: each gets what changed here, and what was changed there is written down here.
    fn talk_lines(&mut self) {
        let Some(home) = self.house.as_mut().filter(|_| !self.ours.is_empty()) else {
            return;
        };
        if self.engines.as_ref().is_some_and(|e| (e.ready)()) {
            let e = self.engines.take().expect("just seen");
            self.lines.listen(home, ear::Ear::start(e.make));
            self.lines.tasks = self.store.mini_tasks().then(|| e.tasks.clone());
            self.lines.stops = Some(e.tasks);
            self.looked = None; // the window shows the switch now
        }
        let near: Vec<Board> = self.boards.list();
        let near: Vec<Board> = near
            .into_iter()
            .filter(|b| self.ours.contains(&b.mac))
            .collect();
        self.lines.here = near
            .iter()
            .filter(|b| b.here)
            .map(|b| b.mac.clone())
            .collect();
        let near: Vec<(String, String)> = near.into_iter().map(|b| (b.mac, b.base)).collect();
        let was = self.lines.waiting();
        let now = self.t0.elapsed().as_millis() as u32;
        let news = self
            .lines
            .tick(home, &near, self.store.mini_me(), now, |b| {
                self.boards.line(b)
            });
        if std::mem::take(&mut self.lines.double) {
            // Both took the same number: this one takes another, and begins again with it
            self.store.set_mini_me(line::another(self.store.mini_me()));
            self.lines.forget(home);
        }
        let there = self.lines.there(home, &self.nodes, now);
        self.lines
            .bring_model(home, self.cables.program().and_then(|p| p.model));
        let moved = self.lines.giving_moved(home) | (there != self.there);
        self.there = there;
        if news {
            let _ = self.save(false); // it is in the log; the HID-Fi still has it, and gives it again after the next start
        }
        let heard = {
            let v = self.view.lock().unwrap_or_else(|e| e.into_inner());
            v.last != self.lines.last
        };
        if news || moved || heard || was != self.lines.waiting() {
            self.show();
        }
    }
    /// The HID-Fis of the home: number and address.
    fn cores(&mut self) -> Vec<(i32, String)> {
        let l = self
            .house
            .as_mut()
            .map(|h| h.house().list())
            .unwrap_or_default();
        l["cores"]
            .as_array()
            .into_iter()
            .flatten()
            .filter_map(|c| {
                Some((
                    c["core"].as_i64()? as i32,
                    c["mac"].as_str()?.to_uppercase(),
                ))
            })
            .collect()
    }
    /// From here on a person may have enough of it.
    fn begin(&self, mac: &str) {
        *self.stop.lock().unwrap_or_else(|e| e.into_inner()) = Some((mac.into(), false));
    }
    fn over(&self) {
        *self.stop.lock().unwrap_or_else(|e| e.into_inner()) = None;
    }
    fn join(&mut self, mac: &str, yes: bool) -> Result<(), String> {
        let Some(n) = self.near.get_mut(mac) else {
            return Err("This HID-Fi cannot be reached now.".into());
        };
        (n.busy, n.note, n.ask) = (true, None, false);
        self.show();
        self.begin(mac);
        let r = self.join_now(mac, yes);
        self.over();
        let n = self.near.get_mut(mac).expect("only this thread takes out");
        n.busy = false;
        match r {
            Ok(s) if s.state == State::Good => {
                self.near.remove(mac);
                self.homeless.remove(mac);
                Ok(())
            }
            r => {
                let (why, ask) = match r {
                    Ok(s) => (sentence(&s.why), s.ask),
                    Err(e) => (e, false),
                };
                (n.note, n.ask) = (Some((why == STOPPED, why.clone())), ask);
                Err(why)
            }
        }
    }
    fn join_now(&mut self, mac: &str, yes: bool) -> Result<Status, String> {
        let gone = "This HID-Fi cannot be reached now.";
        let board = self
            .boards
            .list()
            .into_iter()
            .find(|b| b.mac == mac)
            .ok_or(gone)?;
        let key = hidfi_core::discovery::Mac::parse(mac)
            .and_then(|m| self.store.key_for(&m))
            .ok_or("This HID-Fi is not paired with this computer.")?;
        let used = self.cores();
        // One that has forgotten this home gets its old number: its Minis know it by that, and its buttons' shortcuts are written under it.
        let number = used
            .iter()
            .find(|c| c.1 == mac)
            .map(|c| c.0)
            .or_else(|| (0..8).find(|n| !used.iter().any(|c| c.0 == *n)))
            .ok_or("This home is full: 8 HID-Fis.")?;
        if self.house.is_none() {
            // The first one begins the home. It stands on the disk before the board gets its key: a home that only the board knows is lost.
            self.house = Some(Home::new(House::fresh()));
            if let Err(e) = self.save(false) {
                self.house = None;
                return Err(e);
            }
        }
        let mut port = web::WebPort::new(&*self.boards, board, self.store.state().id, key);
        let (t0, most) = (self.t0, Duration::from_secs(20));
        let stop = self.stop.clone();
        // Has it a number of this home already (a book from before it joined)? It keeps that one.
        let s = Self::through(
            &mut port,
            &mut self.house,
            &self.store,
            t0,
            (Become::Look, false, most),
            |e| e.to_string(),
            &|| enough(&stop),
        )?;
        let number = match s.place {
            p @ 48..=55 if s.state == State::Good && s.mine => p as i32 - 48,
            _ => number,
        };
        Self::through(
            &mut port,
            &mut self.house,
            &self.store,
            t0,
            (Become::Core { number }, yes, most),
            |e| e.to_string(),
            &|| enough(&stop),
        )
    }
    fn save_home_file(&mut self) -> Result<(), String> {
        let h = self
            .house
            .as_mut()
            .ok_or("There is no home on this computer yet.")?;
        let (file, code) = hidfi_mini::carry::seal(&h.house().plain());
        let p = self
            .cables
            .downloads()
            .ok_or("There is no Downloads folder on this computer.")?;
        // Never over an older one: its code is the only one that opens it
        let p = (1..100)
            .map(|n| {
                p.join(if n == 1 {
                    "HID-Fi home.hidfi-home".into()
                } else {
                    format!("HID-Fi home {n}.hidfi-home")
                })
            })
            .find(|p| !p.exists());
        let p = p.ok_or("There are too many saved homes in the Downloads folder.")?;
        std::fs::write(&p, file)
            .map_err(|_| "The file could not be written to the Downloads folder.")?;
        self.saved = Some((p.display().to_string(), code));
        Ok(())
    }
    fn renew_home(&mut self) -> Result<(), String> {
        let h = self
            .house
            .as_mut()
            .ok_or("There is no home on this computer yet.")?;
        // On a copy: what cannot be saved has not happened
        let mut new = House::read(&h.house().plain()).ok_or("The home cannot be read.")?;
        new.renew();
        self.store
            .save_home_twice(&new.plain())
            .map_err(|_| "The home could not be saved on this computer.")?;
        if let Some(h) = self.house.as_mut() {
            self.lines.forget(h);
        }
        self.house = Some(Home::new(new));
        self.looked = None;
        self.seen.clear();
        Ok(())
    }
    fn open_home_file(&mut self, file: &[u8], code: &str, replace: bool) -> Result<(), String> {
        use hidfi_mini::carry::Wrong;
        let plain = hidfi_mini::carry::open(file, code).map_err(|e| match e {
            Wrong::File => "This is not a saved HID-Fi home.",
            Wrong::Code => "The code has 20 letters and digits, like ABCD-EFGH-JKMN-PQRS-TVWX.",
            Wrong::NoMatch => "This code does not belong to this file. Look at both again.",
        })?;
        let new = House::read(&plain)
            .ok_or("This home was saved by a newer version. Update this app first.")?;
        if (self.house.is_some() || self.damaged) && !replace {
            return Err(REPLACES.into());
        }
        if let Some(h) = self.house.as_mut() {
            self.lines.forget(h);
        }
        self.store
            .save_home_twice(&plain)
            .map_err(|_| "The home could not be saved on this computer.")?;
        // Two computers in one home are told apart by their numbers
        self.store.set_mini_me(line::another(self.store.mini_me()));
        self.house = Some(Home::new(new));
        (self.damaged, self.looked) = (false, None);
        self.seen.clear();
        Ok(())
    }
    fn act(&mut self, d: Do) -> Result<(), String> {
        match d {
            Do::SaveHome => return self.save_home_file(),
            Do::RenewHome => return self.renew_home(),
            Do::HideCode => {
                (self.saved, self.not_opened) = (None, None);
                return Ok(());
            }
            Do::OpenHome {
                file,
                code,
                replace,
            } => {
                let r = self.open_home_file(&file, &code, replace);
                self.not_opened = r.as_ref().err().cloned();
                return r;
            }
            Do::Blink { mac, on } => {
                let r = self.blink(&mac, on);
                if let (Err(why), Some(c)) = (&r, self.seen.get_mut(&mac)) {
                    c.note = Some((false, why.clone()));
                } else if let Err(why) = &r {
                    self.said = Said {
                        no: self.said.no + 1,
                        good: false,
                        text: why.clone(),
                    };
                }
                return r;
            }
            Do::Stop { mac } => {
                // A new chip whose program is being written: it was empty before, and is again
                let new = |c: &Cable| c.is == OnCable::Else;
                if let Some(c) = self
                    .seen
                    .get_mut(&mac)
                    .filter(|c| c.making.is_some() && new(c))
                {
                    self.making.remove(&mac);
                    (c.busy, c.making) = (false, None);
                    c.note = Some((true, STOPPED.into()));
                }
                return Ok(());
            }
            Do::ShowHidden => {
                return self
                    .store
                    .all_may_be_minis()
                    .map_err(|_| "This could not be saved.".into())
            }
            _ => {}
        }
        if self.damaged {
            return Err("The file of this home is damaged: nothing was done.".into());
        }
        if let Do::SetUp {
            mac,
            name,
            room,
            yes,
        } = d
        {
            return self.set_up(&mac, name.trim(), room.trim(), yes);
        }
        if let Do::Join { mac, yes } = d {
            return self.join(&mac, yes);
        }
        if let Do::Make { mac, keep } = &d {
            let r = self.make(mac, *keep);
            if let (Err(why), Some(c)) = (&r, self.seen.get_mut(mac)) {
                c.note = Some((false, why.clone()));
            }
            return r;
        }
        if let Do::UpdateAll { on } = d {
            let p = self.cables.program().filter(|p| p.sheet.is_some());
            let p = p.ok_or("This app has no program for the Minis that can go over the air.")?;
            let h = self
                .house
                .as_mut()
                .ok_or("There is no home on this computer yet.")?;
            if on && !self.lines.any() {
                return Err(
                    "No HID-Fi of your home can be reached now. Nothing was changed.".into(),
                );
            }
            self.lines.give(h, on.then_some(p));
            return Ok(());
        }
        if let Do::NotThis { mac } = &d {
            if let Some(c) = self.seen.get_mut(mac) {
                c.note = None;
            }
            return self
                .store
                .not_a_mini(mac)
                .map_err(|_| "This could not be saved.".into());
        }
        if let Do::Mic { node, on } = d {
            let now = self.t0.elapsed().as_millis() as u32;
            let h = self
                .house
                .as_mut()
                .ok_or("There is no home on this computer yet.")?;
            let l = h.house().list();
            let nodes = l["nodes"].as_array().into_iter().flatten();
            let mic = nodes
                .filter(|n| n["node"] == node)
                .filter_map(|n| {
                    n["things"]
                        .as_array()?
                        .iter()
                        .find(|t| t["kind"] == "mic" && t["set"] == true)?["no"]
                        .as_i64()
                })
                .next();
            let mic = mic.ok_or("This Mini has no microphone that can be switched from here.")?;
            let ok = self.lines.hand(h, node, mic as i32, i32::from(on), now);
            return if ok {
                Ok(())
            } else {
                Err("No HID-Fi of your home can be reached now. Nothing was changed.".into())
            };
        }
        if let Do::Tasks { on } = d {
            let t = self
                .lines
                .stops
                .clone()
                .ok_or("This computer does not listen to your Minis yet.")?;
            self.store
                .set_mini_tasks(on)
                .map_err(|_| "This could not be saved: nothing was changed.")?;
            self.lines.tasks = on.then_some(t);
            // Answered, either way
            self.lines.last.retain(|_, l| l.0 != line::Last::NeedsOk);
            return Ok(());
        }
        let h = self
            .house
            .as_mut()
            .ok_or("There is no home on this computer yet.")?;
        let removed = if let Do::Remove { node } = d {
            Some(node)
        } else {
            None
        };
        match d {
            Do::Rename { node, name, room } => {
                // What was said about it has its old name
                for c in self
                    .seen
                    .values_mut()
                    .filter(|c| c.is == OnCable::Ours(node))
                {
                    c.note = None;
                }
                h.house().rename(node, name.trim(), room.trim())
            }
            Do::Shortcut {
                node,
                button,
                core,
                keys,
            } => h.house().shortcut(node, button, core, keys.trim()),
            Do::Remove { node } => h.house().remove(node),
            Do::SetUp { .. }
            | Do::Join { .. }
            | Do::Tasks { .. }
            | Do::Mic { .. }
            | Do::Make { .. }
            | Do::NotThis { .. }
            | Do::ShowHidden
            | Do::Blink { .. }
            | Do::Stop { .. }
            | Do::UpdateAll { .. }
            | Do::SaveHome
            | Do::RenewHome
            | Do::HideCode
            | Do::OpenHome { .. } => {
                unreachable!()
            }
        }?;
        for c in self.seen.values_mut() {
            if removed.is_some_and(|n| c.is == OnCable::Ours(n)) {
                (c.is, c.note) = (OnCable::Others, None); // it still has the key we have just thrown away
            }
        }
        self.save(removed.is_some())
    }
    fn set_up(&mut self, mac: &str, name: &str, room: &str, yes: bool) -> Result<(), String> {
        self.hear_out(mac);
        let chip = self
            .cables
            .list()
            .into_iter()
            .find(|c| c.mac == mac)
            .ok_or("This Mini is not on a cable any more.")?;
        let Some(c) = self.seen.get_mut(mac).filter(|c| {
            !c.busy && matches!(c.is, OnCable::New | OnCable::Ours(_) | OnCable::Others)
        }) else {
            return Err("This is no Mini that can be set up now.".into());
        };
        (c.busy, c.note, c.ask) = (true, None, false);
        self.show();
        self.begin(mac);
        let r = self.talk(
            &chip,
            Become::Mini { name, room },
            yes,
            Duration::from_secs(15),
        );
        self.over();
        if r.as_ref().is_err_and(|e| e == STOPPED) {
            self.ask(&chip); // how far it had come, it says itself
        }
        let c = self
            .seen
            .get_mut(mac)
            .expect("still in the list: only this thread takes out");
        c.busy = false;
        match r {
            Ok(s) if s.state == State::Good => {
                c.is = OnCable::Ours(s.node);
                c.note = Some((
                    true,
                    format!("{name} belongs to your home now. You can unplug it."),
                ));
                Ok(())
            }
            Ok(s) => {
                c.ask = s.ask;
                let why = sentence(&s.why);
                c.note = Some((false, why.clone()));
                Err(why)
            }
            Err(why) => {
                c.note = Some((why == STOPPED, why.clone()));
                Err(why)
            }
        }
    }
}
#[cfg(test)]
#[path = "minis/tests.rs"]
mod tests;
