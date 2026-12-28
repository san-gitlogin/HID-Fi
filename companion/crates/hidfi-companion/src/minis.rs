//! The Minis of this home, on this computer: which ones are on its cables, setting them up, their names. All serial work and
//! the home's book live on one thread of their own; the service and the window hold a [`Worker`] and read [`MinisView`].
//!
//! A cable is asked once who is on it, with a line that any other program ignores; what does not answer is somebody else's
//! board and is left alone until it is plugged in again. Opening a port never restarts a Mini (RTS is let go before DTR).
//! Several at once are done one after the other, each named by its own address, never by its place in a list.
use crate::store::Store;
use hidfi_flash::port::Port;
use hidfi_mini::home::{Adopt, Become, House, State, Status};
use serde_json::Value;
use std::collections::BTreeMap;
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// So long a board has to say who it is; a Mini needs a few milliseconds, one that has just been plugged in about a second.
const LOOK: Duration = Duration::from_millis(3500);
/// How often the cables are looked at.
const TURN: Duration = Duration::from_millis(700);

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
}
#[derive(Clone, Debug, Default, PartialEq)]
pub struct MinisView {
    /// There is a home on this computer.
    pub home: bool,
    /// Its file is damaged: nothing is done before a person decides.
    pub damaged: bool,
    /// `hidfi_mini::home::House::list`: nodes and cores.
    pub list: Value,
    pub cables: Vec<Cable>,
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
}
type Done = Box<dyn FnOnce(Result<(), String>) + Send>;
enum Msg {
    Do(Do, Done),
    Quit,
}

/// A chip's own USB port on this computer: its address and its path.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Chip {
    pub mac: String,
    pub path: String,
}
pub trait Cables: Send {
    fn list(&self) -> Vec<Chip>;
    fn open(&self, path: &str) -> Result<Box<dyn Port + Send>, String>;
}
pub struct RealCables;
impl Cables for RealCables {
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
            Ok(p) => Ok(Box::new(p)),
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
}
impl Worker {
    pub fn start(
        store: Store,
        cables: Box<dyn Cables>,
        view: Arc<Mutex<MinisView>>,
        changed: impl Fn() + Send + 'static,
    ) -> Worker {
        let (tx, rx) = channel();
        std::thread::Builder::new()
            .name("minis".into())
            .spawn(move || {
                Run {
                    store,
                    cables,
                    view,
                    changed: Box::new(changed),
                    house: None,
                    damaged: false,
                    seen: BTreeMap::new(),
                    t0: Instant::now(),
                }
                .run(rx)
            })
            .expect("the thread of the Minis");
        Worker { tx }
    }
    /// `done` is told what became of it, from the worker's thread.
    pub fn act(&self, d: Do, done: impl FnOnce(Result<(), String>) + Send + 'static) {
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
    cables: Box<dyn Cables>,
    view: Arc<Mutex<MinisView>>,
    changed: Box<dyn Fn() + Send>,
    house: Option<House>,
    damaged: bool,
    seen: BTreeMap<String, Cable>,
    t0: Instant,
}
impl Run {
    fn run(mut self, rx: Receiver<Msg>) {
        match self.store.home(|b| House::read(b).is_some()) {
            Ok(b) => self.house = b.and_then(|b| House::read(&b)),
            Err(()) => self.damaged = true,
        }
        self.show();
        loop {
            self.look();
            match rx.recv_timeout(TURN) {
                Ok(Msg::Do(d, done)) => {
                    let r = self.act(d);
                    self.show();
                    done(r);
                }
                Ok(Msg::Quit) | Err(RecvTimeoutError::Disconnected) => return,
                Err(RecvTimeoutError::Timeout) => {}
            }
        }
    }
    fn show(&mut self) {
        let v = MinisView {
            home: self.house.is_some(),
            damaged: self.damaged,
            list: self.house.as_mut().map(|h| h.list()).unwrap_or_default(),
            cables: self
                .seen
                .values()
                .filter(|c| c.is != OnCable::Else)
                .cloned()
                .collect(),
        };
        let mut now = self.view.lock().unwrap_or_else(|e| e.into_inner());
        if *now != v {
            *now = v;
            drop(now);
            (self.changed)();
        }
    }
    fn save(&mut self, twice: bool) -> Result<(), String> {
        let Some(h) = self.house.as_mut() else {
            return Ok(());
        };
        let p = h.plain();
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
    /// What came and what went. New ones are asked who they are.
    fn look(&mut self) {
        let chips = self.cables.list();
        self.seen.retain(|m, _| chips.iter().any(|c| c.mac == *m));
        for c in chips {
            if self.seen.contains_key(&c.mac) {
                continue;
            }
            let mut e = Cable {
                mac: c.mac.clone(),
                is: OnCable::Asking,
                busy: false,
                note: None,
                ask: false,
            };
            self.seen.insert(c.mac.clone(), e.clone());
            // Not shown while it is asked: most boards on a desk are not Minis.
            e.is = match self.talk(&c, Become::Look, false, LOOK) {
                Ok(s) if s.state == State::Good && s.place >= 48 && s.belongs => OnCable::Else,
                Ok(s) if s.state == State::Good && !s.belongs => OnCable::New,
                Ok(s) if s.state == State::Good && s.mine => OnCable::Ours(s.node),
                Ok(s) if s.state == State::Good => OnCable::Others,
                Ok(_) => OnCable::Else,
                Err(why) => OnCable::Unusable(why),
            };
            self.seen.insert(c.mac.clone(), e);
            self.show();
        }
        self.show();
    }
    /// One talk over one cable, to its end.
    fn talk(&mut self, c: &Chip, to: Become, yes: bool, most: Duration) -> Result<Status, String> {
        let mut port = self.cables.open(&c.path)?;
        let start = Instant::now();
        // Looking needs a home for nothing but the comparison: without one, an empty one that is thrown away.
        let mut none = None;
        let (t0, store) = (self.t0, &self.store);
        let house = match self.house.as_mut() {
            Some(h) => h,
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
            if start.elapsed() > most {
                return Ok(Status {
                    state: State::Bad,
                    ..s
                });
            }
            let now = t0.elapsed().as_millis() as u32;
            let gone = |_| "The Mini was unplugged.".to_string();
            if let Some(l) = a.out(now) {
                port.write_all(b"\n").map_err(gone)?;
                port.write_all(&l).map_err(gone)?;
            }
            let n = port.read(&mut buf, 20).map_err(gone)?;
            a.input(&buf[..n], now);
        }
    }
    fn act(&mut self, d: Do) -> Result<(), String> {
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
            Do::Rename { node, name, room } => h.rename(node, name.trim(), room.trim()),
            Do::Shortcut {
                node,
                button,
                core,
                keys,
            } => h.shortcut(node, button, core, keys.trim()),
            Do::Remove { node } => h.remove(node),
            Do::SetUp { .. } => unreachable!(),
        }?;
        for c in self.seen.values_mut() {
            if removed.is_some_and(|n| c.is == OnCable::Ours(n)) {
                (c.is, c.note) = (OnCable::Others, None); // it still has the key we have just thrown away
            }
        }
        self.save(removed.is_some())
    }
    fn set_up(&mut self, mac: &str, name: &str, room: &str, yes: bool) -> Result<(), String> {
        let chip = self
            .cables
            .list()
            .into_iter()
            .find(|c| c.mac == mac)
            .ok_or("This Mini is not on a cable any more.")?;
        let Some(c) = self
            .seen
            .get_mut(mac)
            .filter(|c| matches!(c.is, OnCable::New | OnCable::Ours(_) | OnCable::Others))
        else {
            return Err("This is no Mini that can be set up now.".into());
        };
        (c.busy, c.note, c.ask) = (true, None, false);
        self.show();
        let r = self.talk(
            &chip,
            Become::Mini { name, room },
            yes,
            Duration::from_secs(15),
        );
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
                let mut why = s.why;
                if let Some(f) = why.get(..1) {
                    why = f.to_uppercase() + &why[1..] + ".";
                }
                c.note = Some((false, why.clone()));
                Err(why)
            }
            Err(why) => {
                c.note = Some((false, why.clone()));
                Err(why)
            }
        }
    }
}
#[cfg(test)]
#[path = "minis/tests.rs"]
mod tests;
