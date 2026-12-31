//! The line to each HID-Fi of the home (peers.h LINE, TCP 8786): the book goes there after every change, and names given on
//! a dashboard come back. The messages are sealed by the rules themselves; here they only travel, each with its length first.
use super::ear::{At, Ear, Heard, In};
use super::{Program, Update};
use hidfi_mini::home::{Home, House, Seen};
use hidfi_stream::task::How;
use std::collections::BTreeMap;
use std::io::{self, Read, Write};
use std::net::{TcpStream, ToSocketAddrs};
use std::sync::Arc;
use std::time::{Duration, Instant};

const PORT: u16 = 8786;
/// A computer's number among those of a home: 8 for the one that began it, another one for each that joined (8 to 15).
pub fn another(than: i32) -> i32 {
    let mut b = [0u8; 1];
    getrandom::fill(&mut b).expect("the system gives random bytes");
    let n = 9 + (b[0] % 7) as i32;
    if n == than {
        if n == 15 {
            9
        } else {
            n + 1
        }
    } else {
        n
    }
}
const AGAIN: Duration = Duration::from_secs(5);
/// A change needs a moment to get there and be written down; only after that it is worth a word.
const PATIENCE: Duration = Duration::from_secs(12);

pub trait Wire: Send {
    fn send(&mut self, m: &[u8]) -> io::Result<()>;
    /// All that was sent since the last time goes out now, together.
    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
    /// The next whole message, if there is one. Never waits.
    fn recv(&mut self) -> io::Result<Option<Vec<u8>>>;
}
pub struct Tcp {
    s: TcpStream,
    out: Vec<u8>,
    have: Vec<u8>,
}
impl Tcp {
    /// `base`: the HID-Fi's web address.
    pub fn to(base: &str) -> io::Result<Tcp> {
        let host = base.trim_start_matches("http://").trim_end_matches('/');
        let host = host.rsplit_once(':').map_or(host, |(h, _)| h);
        let at = (host, PORT)
            .to_socket_addrs()?
            .next()
            .ok_or(io::ErrorKind::NotFound)?;
        let s = TcpStream::connect_timeout(&at, Duration::from_millis(1500))?;
        s.set_nonblocking(true)?;
        s.set_nodelay(true)?;
        Ok(Tcp {
            s,
            out: vec![],
            have: vec![],
        })
    }
    fn push(&mut self) -> io::Result<()> {
        while !self.out.is_empty() {
            match self.s.write(&self.out) {
                Ok(0) => return Err(io::ErrorKind::WriteZero.into()),
                Ok(n) => drop(self.out.drain(..n)),
                Err(e) if e.kind() == io::ErrorKind::WouldBlock => break,
                Err(e) if e.kind() == io::ErrorKind::Interrupted => {}
                Err(e) => return Err(e),
            }
        }
        if self.out.len() > 256 * 1024 {
            return Err(io::ErrorKind::TimedOut.into()); // it takes nothing any more
        }
        Ok(())
    }
}
impl Wire for Tcp {
    fn send(&mut self, m: &[u8]) -> io::Result<()> {
        // Only kept until flush(): the HID-Fi's WiFi has 32 places for what comes in, whatever its size. More small packets than that on their
        // way, one of them lost, and it takes nothing any more until it gives up waiting (D-65).
        self.out.extend((m.len() as u16).to_le_bytes());
        self.out.extend(m);
        Ok(())
    }
    fn flush(&mut self) -> io::Result<()> {
        self.push()
    }
    fn recv(&mut self) -> io::Result<Option<Vec<u8>>> {
        self.push()?;
        let mut b = [0u8; 4096];
        loop {
            if let Some(m) = whole(&mut self.have)? {
                return Ok(Some(m));
            }
            match self.s.read(&mut b) {
                Ok(0) => return Err(io::ErrorKind::UnexpectedEof.into()),
                Ok(n) => self.have.extend(&b[..n]),
                Err(e) if e.kind() == io::ErrorKind::WouldBlock => return Ok(None),
                Err(e) if e.kind() == io::ErrorKind::Interrupted => {}
                Err(e) => return Err(e),
            }
        }
    }
}
/// Takes one message out of what has come. No message is longer than 2 KB: whoever says so is no HID-Fi.
fn whole(have: &mut Vec<u8>) -> io::Result<Option<Vec<u8>>> {
    let Some(n) = have
        .get(..2)
        .map(|h| u16::from_le_bytes([h[0], h[1]]) as usize)
    else {
        return Ok(None);
    };
    if n == 0 || n > 2048 {
        return Err(io::ErrorKind::InvalidData.into());
    }
    if have.len() < 2 + n {
        return Ok(None);
    }
    let m = have[2..2 + n].to_vec();
    have.drain(..2 + n);
    Ok(Some(m))
}

struct One {
    line: usize,
    /// Where the HID-Fi was when it was opened.
    base: String,
    wire: Box<dyn Wire>,
}
#[derive(Default)]
pub struct Lines {
    on: BTreeMap<String, One>,
    tried: BTreeMap<String, Instant>,
    /// The HID-Fis on this computer's own USB: a task for the computer is done where its keyboard is.
    pub here: std::collections::BTreeSet<String>,
    behind: Option<Instant>,
    ear: Option<Ear>,
    /// The calls being worked on, and when the Mini was last told so.
    busy: BTreeMap<At, Instant>,
    open: BTreeMap<(usize, i32), u32>,
    /// What this computer itself can be asked for. `tasks` only while a person has allowed it; stopping is always allowed.
    pub tasks: Option<Arc<dyn Tasks>>,
    pub stops: Option<Arc<dyn Tasks>>,
    /// By Mini: what became of its last request, and when (seconds since 1970).
    pub last: BTreeMap<i32, (Last, u64)>,
    /// The ear was told that something is asked.
    waits: bool,
    /// The tasks asked for at a Mini: its light says how they stand (sign.h).
    asked: Vec<Asked>,
    /// Another computer has this one's number.
    pub double: bool,
    /// The new program that is being brought to the Minis, and what is known of it: to the HID-Fi in percent, who has it, who gave up.
    program: Option<Program>,
    given: Vec<usize>,
    /// The lines that were offered the speech model.
    modelled: Vec<usize>,
    percent: u8,
    gave_up: Vec<i32>,
}
/// One Mini, as the window shows it.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Known {
    pub seen: Seen,
    pub mic: Option<bool>,
    /// How long it has been quiet.
    pub minutes: u16,
    pub version: Option<u32>,
    /// The HID-Fi that hears it best: its address as a number.
    pub via: Option<u64>,
}
/// What became of the last thing somebody asked for at a Mini. Never what was said.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Last {
    Done,
    /// Heard, but it was no request that is known.
    NotUnderstood,
    NotPossible,
    /// It wanted a yes and got none.
    NoYes,
    /// Something for this computer, which a person has not allowed yet.
    NeedsOk,
    /// Something for this computer: it has it.
    Begun,
    /// It asks something: the answer may be said at a Mini, a yes is given on a dashboard.
    Asks,
    /// The computer itself asks something on its screen: macOS wants a permission.
    OnScreen,
    /// The computer could not do it.
    Failed,
    /// By a word at a Mini or a tap, or another request has its place.
    Stopped,
    /// Something for this computer, which could not take it now.
    Busy,
    /// Something for this computer, and no AI is on it.
    NoAi,
    /// Another Mini heard the same, and did it.
    Twin,
    /// Something for a computer, and the HID-Fi's USB is not in this one.
    Elsewhere,
}
fn clock() -> u64 {
    let t = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH);
    t.map_or(0, |d| d.as_secs())
}
struct Asked {
    line: usize,
    node: i32,
    board: String,
    task: u32,
    how: How,
    said: Instant,
}
/// A Mini forgets "working" after 65 s, should this computer be gone.
const RENEW: Duration = Duration::from_secs(25);
/// sign.h `Says`.
fn says(h: How) -> i32 {
    match h {
        How::Over => 0,
        How::Working => 1,
        How::Done => 2,
        How::Failed => 3,
        How::Asks | How::OnScreen => 4,
    }
}
/// The computer's own tasks (hidfi_stream::task), each with its questions on the dashboards of the HID-Fi `board`.
pub trait Tasks: Send + Sync {
    /// -> its number, for `how`. `None`: not now.
    fn begin(&self, board: &str, text: &str) -> Option<u32>;
    fn how(&self, board: &str, task: u32) -> How;
    fn stop(&self, board: &str) -> bool;
    /// It waits for an answer that may be said at a Mini: then one word is enough.
    fn asks(&self, _board: &str) -> bool {
        false
    }
    /// There is an AI on this computer.
    fn able(&self) -> bool {
        true
    }
}
/// How often a Mini hears that somebody is still at it: after 1.5 s without a word its HID-Fi asks another computer (ladder.h).
const ALIVE: Duration = Duration::from_millis(400);
impl Lines {
    /// Somebody speaks, or a program goes out.
    pub fn busy(&self) -> bool {
        !self.busy.is_empty() || self.program.is_some_and(|_| self.percent < 100)
    }
    pub fn any(&self) -> bool {
        !self.on.is_empty()
    }
    /// From now on this computer listens too; the lines are opened anew, saying so.
    pub fn listen(&mut self, home: &mut Home, ear: Ear) {
        self.ear = Some(ear);
        self.forget(home);
        self.told(home);
    }
    pub fn listens(&self) -> bool {
        self.ear.is_some()
    }
    fn told(&mut self, home: &mut Home) {
        if let Some(e) = &self.ear {
            let _ = e.tx.send(In::Home(home.house().plain()));
        }
    }
    /// The book was changed here.
    pub fn touched(&mut self, home: &mut Home, now: u32) {
        self.told(home);
        home.touched(now);
    }
    /// The home is another one, or gone.
    pub fn forget(&mut self, home: &mut Home) {
        for o in std::mem::take(&mut self.on).into_values() {
            home.close(o.line);
        }
        self.tried.clear();
        self.busy.clear();
        self.open.clear();
        self.asked.clear();
        self.given.clear();
        self.modelled.clear();
    }
    /// `cores`: address and web address of the home's HID-Fis that can be reached now. -> something new came: save the house.
    pub fn tick(
        &mut self,
        home: &mut Home,
        cores: &[(String, String)],
        me: i32,
        now: u32,
        connect: impl Fn(&str) -> io::Result<Box<dyn Wire>>,
    ) -> bool {
        let gone: Vec<String> = self
            .on
            .keys()
            .filter(|m| !cores.iter().any(|c| c.0 == **m))
            .cloned()
            .collect();
        for m in gone {
            self.end(home, &m);
        }
        for (mac, base) in cores {
            // Another network, another address: the old line would only be given up after 20 s of silence
            if self.on.get(mac).is_some_and(|o| o.base != *base) {
                self.end(home, mac);
                self.tried.remove(mac);
            }
            if self.on.contains_key(mac) || self.tried.get(mac).is_some_and(|t| t.elapsed() < AGAIN)
            {
                continue;
            }
            self.tried.insert(mac.clone(), Instant::now());
            match connect(base) {
                Ok(wire) => {
                    let line = home.open(me, self.ear.is_some(), now);
                    self.on.insert(
                        mac.clone(),
                        One {
                            line,
                            wire,
                            base: base.clone(),
                        },
                    );
                }
                Err(e) => log::debug!("no line to the HID-Fi {mac}: {e}"),
            }
        }
        let (mut news, mut bad) = (false, vec![]);
        for (mac, o) in &mut self.on {
            if let Err(e) = turn(o, home, now) {
                log::info!("the line to the HID-Fi {mac} ended: {e}");
                bad.push(mac.clone());
            }
            while let Some(e) = home.event(o.line) {
                news |= e["book"] == true;
                self.double |= e["double"] == true;
                hear(&self.ear, &mut self.open, &mut self.busy, o.line, &e);
            }
            while let Some(p) = home.sound(o.line) {
                if let Some(ear) = &self.ear {
                    let pcm = (!p.missing).then(|| p.pcm.to_vec());
                    let _ = ear.tx.send(In::Sound {
                        at: (o.line, p.node, p.call),
                        place: p.place,
                        pcm,
                    });
                }
            }
        }
        self.answers(home, now);
        self.alive(home, now);
        if news {
            self.told(home);
        }
        for m in bad {
            self.end(home, &m);
        }
        let known = !self.on.is_empty() && self.on.values().any(|o| home.state(o.line, now).kept);
        self.behind = if known {
            None
        } else {
            self.behind.or(Some(Instant::now()))
        };
        news
    }
    fn end(&mut self, home: &mut Home, mac: &str) {
        if let Some(o) = self.on.remove(mac) {
            home.close(o.line);
            self.busy.retain(|at, _| at.0 != o.line);
            self.open.retain(|k, _| k.0 != o.line);
            for a in self.asked.extract_if(.., |a| a.line == o.line) {
                // Nobody hears any more when its question is settled
                if let Some(l) = self.last.get_mut(&a.node) {
                    if matches!(l.0, Last::Asks | Last::OnScreen) {
                        l.0 = Last::Begun;
                    }
                }
            }
            self.given.retain(|l| *l != o.line);
            self.modelled.retain(|l| *l != o.line);
        }
        self.tried.insert(mac.into(), Instant::now());
    }
    /// What the ear has made of it: orders out, and the Mini is told that it is over.
    fn answers(&mut self, home: &mut Home, now: u32) {
        while let Some(h) = self.ear.as_ref().and_then(|e| e.rx.try_recv().ok()) {
            let (Heard::Nothing(at)
            | Heard::Orders(at, _)
            | Heard::Task(at, _)
            | Heard::Stop(at)
            | Heard::Asks(at)
            | Heard::Twin(at)
            | Heard::Refused(at)) = h;
            if let Heard::Asks(_) = h {
                if self.busy.contains_key(&at) {
                    sign(home, at.0, at.1, How::Asks, now);
                }
                continue; // the call goes on
            }
            if self.busy.remove(&at).is_none() {
                continue; // its line has ended: somebody else has it now
            }
            let (line, node, _) = at;
            home.enough(line, node, now);
            let board = self
                .on
                .iter()
                .find(|o| o.1.line == line)
                .map(|o| o.0.as_str())
                .unwrap_or("");
            let orders = match h {
                Heard::Orders(_, o) => o,
                Heard::Asks(_) => continue,
                Heard::Refused(_) => {
                    log::info!("Mini {node}: no yes, nothing done");
                    self.last.insert(node, (Last::NoYes, clock()));
                    home.finish(line, node, 1, now);
                    sign(home, line, node, How::Failed, now);
                    continue;
                }
                Heard::Twin(_) => {
                    log::info!("Mini {node}: the same voice as at another Mini, which does it");
                    self.last.insert(node, (Last::Twin, clock()));
                    home.finish(line, node, 2, now); // its light goes out, and that is all
                    continue;
                }
                Heard::Nothing(_) => {
                    log::info!("Mini {node}: heard, not understood");
                    self.last.insert(node, (Last::NotUnderstood, clock()));
                    home.finish(line, node, 2, now);
                    continue;
                }
                Heard::Task(_, text) => {
                    let board = board.to_string();
                    let mine = self.tasks.is_some() && self.here.contains(&board);
                    let asks = self.tasks.as_ref().is_some_and(|t| t.asks(&board));
                    if super::ear::short(&text) && !(mine && asks) {
                        log::info!("Mini {node}: heard, not understood");
                        self.last.insert(node, (Last::NotUnderstood, clock()));
                        home.finish(line, node, 1, now);
                        continue;
                    }
                    let task = self
                        .tasks
                        .as_ref()
                        .filter(|_| mine)
                        .and_then(|t| t.begin(&board, &text));
                    log::info!(
                        "Mini {node}: something for this computer, {}",
                        if task.is_some() { "begun" } else { "not now" }
                    );
                    let became = if task.is_some() {
                        Last::Begun
                    } else if !self.here.contains(&board) {
                        Last::Elsewhere
                    } else if self.tasks.is_none() {
                        Last::NeedsOk
                    } else if self.tasks.as_ref().is_some_and(|t| !t.able()) {
                        Last::NoAi
                    } else {
                        Last::Busy
                    };
                    if became == Last::NoAi {
                        sign(home, line, node, How::Failed, now);
                    }
                    self.last.insert(node, (became, clock()));
                    // Not allowed here, or not this computer's HID-Fi: another computer may
                    home.finish(line, node, taken(task.is_some(), mine), now);
                    if let Some(task) = task {
                        #[cfg(test)]
                        BEGAN.with(|b| b.borrow_mut().push(node));
                        self.asked.retain(|a| (a.line, a.node) != (line, node));
                        sign(home, line, node, How::Working, now);
                        self.asked.push(Asked {
                            line,
                            node,
                            board,
                            task,
                            how: How::Working,
                            said: Instant::now(),
                        });
                    }
                    continue;
                }
                Heard::Stop(_) => {
                    let done = self.stops.as_ref().is_some_and(|t| t.stop(board));
                    log::info!(
                        "Mini {node}: stop, {}",
                        if done {
                            "stopped"
                        } else {
                            "nothing was going on"
                        }
                    );
                    home.finish(line, node, if done { 0 } else { 3 }, now); // another computer may be at it
                    continue;
                }
            };
            let mut all = !orders.is_empty();
            for (k, o) in orders.iter().enumerate() {
                let spoken = Some((node, k as i32, orders.len() as i32));
                all &= home
                    .order(line, o.node, o.thing, o.value, u8::from(o.yes), spoken, now)
                    .is_some();
            }
            log::info!(
                "Mini {node}: {} orders, {}",
                orders.len(),
                if all { "given" } else { "not possible" }
            );
            let became = if all { Last::Done } else { Last::NotPossible };
            self.last.insert(node, (became, clock()));
            if orders.iter().any(|o| o.yes) {
                sign(
                    home,
                    line,
                    node,
                    if all { How::Done } else { How::Failed },
                    now,
                ); // the light stops asking
            }
            home.finish(line, node, u8::from(!all), now);
        }
        let Some(t) = self.stops.clone() else { return };
        let asks = self.asked.iter().any(|a| a.how == How::Asks);
        if asks != self.waits {
            self.waits = asks;
            if let Some(e) = &self.ear {
                let _ = e.tx.send(In::Asks(asks));
            }
        }
        self.asked.retain_mut(|a| {
            let how = t.how(&a.board, a.task);
            if how != a.how || a.said.elapsed() >= RENEW {
                if how != a.how {
                    let became = Some(match how {
                        How::Done => Last::Done,
                        How::Failed if !t.able() => Last::NoAi, // more was wanted after a remembered task
                        How::Failed => Last::Failed,
                        How::Asks => Last::Asks,
                        How::OnScreen => Last::OnScreen,
                        How::Working => Last::Begun, // its question is settled
                        How::Over => Last::Stopped,
                    });
                    if let Some(l) = became {
                        log::info!("Mini {}: its task, {l:?}", a.node);
                        self.last.insert(a.node, (l, clock()));
                    }
                }
                (a.how, a.said) = (how, Instant::now());
                sign(home, a.line, a.node, how, now);
            }
            // Done is not the end of a conversation, but of what this Mini was asked
            matches!(how, How::Working | How::Asks | How::OnScreen)
        });
    }
    /// As long as somebody works on what was said, its Mini hears so.
    fn alive(&mut self, home: &mut Home, now: u32) {
        for (at, told) in &mut self.busy {
            if told.elapsed() >= ALIVE {
                *told = Instant::now();
                home.alive(at.0, at.1, now);
            }
        }
    }
    /// What is known of the Minis: the best that any HID-Fi of the home hears. Minutes, not seconds: the window is drawn on a change.
    pub fn there(&self, home: &mut Home, nodes: &[i32], now: u32) -> BTreeMap<i32, Known> {
        let rank = |s: Seen| match s {
            Seen::There => 3,
            Seen::Silent => 2,
            Seen::Away => 1,
            Seen::Unknown => 0,
        };
        let mut out = BTreeMap::new();
        for n in nodes {
            let all = self
                .on
                .iter()
                .map(|(mac, o)| (mac, home.there(o.line, *n, now)));
            if let Some((mac, t)) = all
                .max_by_key(|(_, t)| (rank(t.seen), t.mic.is_some()))
                .filter(|(_, t)| t.seen != Seen::Unknown)
            {
                let quiet = if t.seen == Seen::There {
                    0
                } else {
                    t.ago.map_or(0, |a| a / 60)
                };
                out.insert(
                    *n,
                    Known {
                        seen: t.seen,
                        mic: t.mic,
                        minutes: quiet,
                        version: t.version,
                        via: (t.seen == Seen::There)
                            .then(|| u64::from_str_radix(mac, 16).ok())
                            .flatten(),
                    },
                );
            }
        }
        out
    }
    /// Brings this program to the home's HID-Fis; `None`: enough of it.
    pub fn give(&mut self, home: &mut Home, p: Option<Program>) {
        for l in std::mem::take(&mut self.given) {
            home.give_no_more(l);
        }
        (self.program, self.percent, self.gave_up) = (p, 0, vec![]);
    }
    /// Every HID-Fi of the home without a speech model of its own gets it, without being asked: it understands the simple
    /// sentences when no computer is there.
    pub fn bring_model(&mut self, home: &mut Home, model: Option<(&'static [u8], &'static [u8])>) {
        let Some((sheet, model)) = model else { return };
        for o in self.on.values() {
            if !self.modelled.contains(&o.line) && home.give_model(o.line, sheet, model) {
                self.modelled.push(o.line);
            }
        }
    }
    /// Also to one whose line was opened only now. True: something new is known.
    pub fn giving_moved(&mut self, home: &mut Home) -> bool {
        let Some((p, sheet)) = self.program.and_then(|p| Some((p, p.sheet?))) else {
            return false;
        };
        let (mut percent, mut gave_up) = (0, vec![]);
        for o in self.on.values() {
            if !self.given.contains(&o.line) {
                if home.give(o.line, sheet, p.parts.app) {
                    self.given.push(o.line);
                }
                continue;
            }
            let g = home.giving(o.line);
            let here = if g.there {
                100
            } else {
                (g.got as u64 * 99 / g.all.max(1) as u64) as u8
            };
            percent = percent.max(here);
            gave_up
                .extend((1..48).filter(|n| home.given_to(o.line, *n).is_some_and(|t| t.gave_up)));
        }
        gave_up.sort_unstable();
        gave_up.dedup();
        let moved = (percent, &gave_up) != (self.percent, &self.gave_up);
        (self.percent, self.gave_up) = (percent, gave_up);
        moved
    }
    pub fn update(&self, there: &BTreeMap<i32, Known>) -> Option<Update> {
        let new = self.program?.number();
        let all = || there.values().filter(|k| k.seen == Seen::There);
        let done = all()
            .filter(|k| k.version.is_some_and(|v| v >= new))
            .count();
        Some(Update {
            percent: self.percent,
            done,
            of: all().count(),
            gave_up: self.gave_up.clone(),
        })
    }
    /// By hand, from the window. False: no line to any HID-Fi, or there is no such thing.
    pub fn hand(&mut self, home: &mut Home, node: i32, thing: i32, value: i32, now: u32) -> bool {
        const HAND: u8 = 2;
        let best = self
            .on
            .values()
            .map(|o| o.line)
            .max_by_key(|l| home.there(*l, node, now).seen == Seen::There);
        best.is_some_and(|l| home.order(l, node, thing, value, HAND, None, now).is_some())
    }
    /// "Which one is this?": the light of a Mini of the home says "it needs an answer" (sign.h ASKS), quick and easy to see, or
    /// nothing any more. false: no HID-Fi is there to tell it, or it has no such light.
    pub fn find(&mut self, home: &mut Home, node: i32, on: bool, now: u32) -> bool {
        let best = self
            .on
            .values()
            .map(|o| o.line)
            .max_by_key(|l| home.there(*l, node, now).seen == Seen::There);
        best.is_some_and(|l| sign(home, l, node, if on { How::Asks } else { How::Over }, now))
    }
    /// No HID-Fi has the latest changes on its flash, for longer than that takes.
    pub fn waiting(&self) -> bool {
        self.behind.is_some_and(|t| t.elapsed() > PATIENCE)
    }
}
#[cfg(test)]
thread_local! {
    /// What the Minis' lights were told, for tests: Mini, what.
    pub static LIGHTS: std::cell::RefCell<Vec<(i32, How)>> = const { std::cell::RefCell::new(vec![]) };
    /// The Minis whose request, answer or "and ..." went to this computer's AI.
    static BEGAN: std::cell::RefCell<Vec<i32>> = const { std::cell::RefCell::new(vec![]) };
}
/// Lines without a HID-Fi at the other end: what was heard goes in, and what becomes of it can be looked at (minis/talks.rs).
#[cfg(test)]
impl Lines {
    pub fn bench(home: &mut Home, ear: Ear, board: &str, tasks: Arc<dyn Tasks>) -> Lines {
        struct Nobody;
        impl Wire for Nobody {
            fn send(&mut self, _: &[u8]) -> io::Result<()> {
                Ok(())
            }
            fn recv(&mut self) -> io::Result<Option<Vec<u8>>> {
                Ok(None)
            }
        }
        let line = home.open(9, true, 0);
        let mut l = Lines {
            ear: Some(ear),
            tasks: Some(tasks.clone()),
            stops: Some(tasks),
            ..Default::default()
        };
        l.here.insert(board.into());
        let one = One {
            line,
            base: String::new(),
            wire: Box::new(Nobody),
        };
        l.on.insert(board.into(), one);
        l.told(home);
        l
    }
    /// A Mini opens a call and sends six seconds of sound; -> what became of it.
    pub fn call(&mut self, home: &mut Home, node: i32, call: u32, t0: Instant) -> Option<Last> {
        let at = (0, node, call);
        self.busy.insert(at, Instant::now());
        self.last.remove(&node);
        let tx = self.ear.as_ref().expect("an ear").tx.clone();
        let _ = tx.send(In::Open { at, word: 50 });
        for place in 0..300 {
            let pcm = Some(vec![100; 320]);
            let _ = tx.send(In::Sound { at, place, pcm });
        }
        let end = Instant::now() + Duration::from_secs(60);
        while self.busy.contains_key(&at) && Instant::now() < end {
            self.pump(home, t0);
        }
        // A quick AI is done, or asks, before this looks (a busy computer, 2027-01-01): it had begun all the same
        if BEGAN.with(|b| b.borrow_mut().drain(..).any(|n| n == node)) {
            return Some(Last::Begun);
        }
        self.last.get(&node).map(|l| l.0)
    }
    pub fn pump(&mut self, home: &mut Home, t0: Instant) {
        self.answers(home, t0.elapsed().as_millis() as u32);
        std::thread::sleep(Duration::from_millis(4));
    }
}
/// To the Mini's light. One without a sign is told nothing.
fn sign(home: &mut Home, line: usize, node: i32, how: How, now: u32) -> bool {
    #[cfg(test)]
    LIGHTS.with(|l| l.borrow_mut().push((node, how)));
    let l = home.house().list();
    let no = l["nodes"]
        .as_array()
        .into_iter()
        .flatten()
        .find(|n| n["node"] == node)
        .and_then(|n| {
            n["things"]
                .as_array()?
                .iter()
                .find(|t| t["kind"] == "sign")?["no"]
                .as_i64()
        });
    no.is_some_and(|no| {
        home.order(line, node, no as i32, says(how), 0, None, now)
            .is_some()
    })
}
/// What the line says of somebody speaking.
fn hear(
    ear: &Option<Ear>,
    open: &mut BTreeMap<(usize, i32), u32>,
    busy: &mut BTreeMap<At, Instant>,
    line: usize,
    e: &serde_json::Value,
) {
    let Some(ear) = ear else { return };
    let n = |k: &str| e[k].as_u64();
    let Some(node) = e["node"].as_i64().map(|v| v as i32) else {
        return;
    };
    if let (Some(call), Some(pre)) = (n("opened"), n("pre")) {
        let at = (line, node, call as u32);
        busy.retain(|k, _| (k.0, k.1) != (line, node));
        busy.insert(at, Instant::now());
        // The same call goes on after a gap: it is not begun again
        if open.insert((line, node), call as u32) != Some(call as u32) {
            let _ = ear.tx.send(In::Open {
                at,
                word: pre as u16,
            });
        }
    } else if let (Some(place), Some(call)) = (n("again"), n("call")) {
        let _ = ear.tx.send(In::Again {
            at: (line, node, call as u32),
            place: place as u16,
        });
    } else if let Some(call) = n("cut") {
        let _ = ear.tx.send(In::Cut {
            at: (line, node, call as u32),
        });
    } else if n("over").is_some() {
        // Somebody else has done it, or the HID-Fi has given it up
        busy.retain(|k, _| (k.0, k.1) != (line, node));
    }
}
fn turn(o: &mut One, home: &mut Home, now: u32) -> io::Result<()> {
    for _ in 0..200 {
        match o.wire.recv()? {
            Some(m) => home.input(o.line, &m, now),
            None => break,
        }
    }
    for _ in 0..64 {
        match home.out(o.line, now) {
            Some(m) => o.wire.send(&m)?,
            None => break,
        }
    }
    o.wire.flush()?;
    if home.state(o.line, now).dead {
        return Err(io::ErrorKind::TimedOut.into());
    }
    Ok(())
}
/// What the HID-Fi hears of a request for a computer (ladder.h): 0 begun here; 1 this computer is busy with another one;
/// 3 it is not for this one (not allowed, or the HID-Fi is not on its USB), so the next computer is asked.
pub fn taken(begun: bool, mine: bool) -> u8 {
    match (begun, mine) {
        (true, _) => 0,
        (false, true) => 1,
        (false, false) => 3,
    }
}
/// The home as it stands in the file.
pub fn home(b: &[u8]) -> Option<Home> {
    House::read(b).map(Home::new)
}
