//! The line to each HID-Fi of the home (peers.h LINE, TCP 8786): the book goes there after every change, and names given on
//! a dashboard come back. The messages are sealed by the rules themselves; here they only travel, each with its length first.
use hidfi_mini::home::{Home, House};
use std::collections::BTreeMap;
use std::io::{self, Read, Write};
use std::net::{TcpStream, ToSocketAddrs};
use std::time::{Duration, Instant};

const PORT: u16 = 8786;
/// This computer's number among those of a home. A second computer will get 9.
const ME: i32 = 8;
const AGAIN: Duration = Duration::from_secs(5);
/// A change needs a moment to get there and be written down; only after that it is worth a word.
const PATIENCE: Duration = Duration::from_secs(12);

pub trait Wire: Send {
    fn send(&mut self, m: &[u8]) -> io::Result<()>;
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
        self.out.extend((m.len() as u16).to_le_bytes());
        self.out.extend(m);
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
    wire: Box<dyn Wire>,
}
#[derive(Default)]
pub struct Lines {
    on: BTreeMap<String, One>,
    tried: BTreeMap<String, Instant>,
    behind: Option<Instant>,
}
impl Lines {
    pub fn any(&self) -> bool {
        !self.on.is_empty()
    }
    /// The book was changed here.
    pub fn touched(&mut self, home: &mut Home, now: u32) {
        home.touched(now);
    }
    /// The home is another one, or gone.
    pub fn forget(&mut self, home: &mut Home) {
        for o in std::mem::take(&mut self.on).into_values() {
            home.close(o.line);
        }
        self.tried.clear();
    }
    /// `cores`: address and web address of the home's HID-Fis that can be reached now. -> something new came: save the house.
    pub fn tick(
        &mut self,
        home: &mut Home,
        cores: &[(String, String)],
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
            if self.on.contains_key(mac) || self.tried.get(mac).is_some_and(|t| t.elapsed() < AGAIN)
            {
                continue;
            }
            self.tried.insert(mac.clone(), Instant::now());
            match connect(base) {
                Ok(wire) => {
                    let line = home.open(ME, false, now);
                    self.on.insert(mac.clone(), One { line, wire });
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
            }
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
        }
        self.tried.insert(mac.into(), Instant::now());
    }
    /// No HID-Fi has the latest changes on its flash, for longer than that takes.
    pub fn waiting(&self) -> bool {
        self.behind.is_some_and(|t| t.elapsed() > PATIENCE)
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
    if home.state(o.line, now).dead {
        return Err(io::ErrorKind::TimedOut.into());
    }
    Ok(())
}
/// The home as it stands in the file.
pub fn home(b: &[u8]) -> Option<Home> {
    House::read(b).map(Home::new)
}
