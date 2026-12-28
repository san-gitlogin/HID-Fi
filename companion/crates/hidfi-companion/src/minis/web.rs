//! A HID-Fi this computer is paired with, reached over the network as if it were on a cable: what [`super::Run::talk`] writes
//! goes out sealed for one challenge (hidfi_mini::home::Tunnel, companion.h compHome), what it reads was opened the same way.
use super::{Board, Boards};
use hidfi_core::pairing::PairKey;
use hidfi_core::proto::Request;
use hidfi_flash::port::Port;
use hidfi_mini::home::Tunnel;
use std::io;
use std::time::{Duration, Instant};

/// How long after a message, or an empty answer, the board is asked again: it takes 25 requests in 5 s from one computer, and
/// the heartbeat needs some of them.
const AGAIN: Duration = Duration::from_millis(250);
const FIRST: Duration = Duration::from_millis(60);

pub struct WebPort<'a> {
    boards: &'a dyn Boards,
    board: Board,
    id: String,
    key: PairKey,
    chal: Option<[u8; 16]>,
    line: Vec<u8>,
    got: Vec<u8>,
    ask_at: Instant,
    waiting: bool,
}
fn no(t: &str) -> io::Error {
    io::Error::other(t.to_string())
}
impl<'a> WebPort<'a> {
    pub fn new(boards: &'a dyn Boards, board: Board, id: String, key: PairKey) -> Self {
        WebPort {
            boards,
            board,
            id,
            key,
            chal: None,
            line: vec![],
            got: vec![],
            ask_at: Instant::now(),
            waiting: false,
        }
    }
    fn post(&self, r: &Request) -> io::Result<serde_json::Value> {
        // The board's words for a program -> a person's.
        self.boards
            .post(&self.board.base, r)
            .map_err(|e| match e.as_str() {
                "stale_chal" | "rate_limited" => io::Error::new(io::ErrorKind::WouldBlock, e),
                "bad_request" | "unsupported" => {
                    no("This HID-Fi needs an update before it can work with Minis.")
                }
                "unknown_pc" | "bad_mac" => no(
                    "This HID-Fi is not paired with this computer any more. Pair it again first.",
                ),
                "pin_required" => no("Set an access PIN on this HID-Fi first."),
                "no_minis" => no("This board cannot work with Minis."),
                _ => no(
                    "This HID-Fi does not answer. Is it on, and on the same WiFi as this computer?",
                ),
            })
    }
    fn say(&mut self, line: &[u8]) -> io::Result<()> {
        for _ in 0..4 {
            let r = self.once(line);
            match r {
                Err(e) if e.kind() == io::ErrorKind::WouldBlock => {
                    // Too many questions, or a challenge that ran out: a new one, a little later.
                    self.chal = None;
                    self.boards
                        .wait(Duration::from_millis(if e.to_string() == "rate_limited" {
                            1500
                        } else {
                            50
                        }));
                }
                r => return r,
            }
        }
        Err(no("This HID-Fi is busy. Try again in a moment."))
    }
    fn once(&mut self, line: &[u8]) -> io::Result<()> {
        let chal = |v: &serde_json::Value| -> io::Result<[u8; 16]> {
            let mut c = [0u8; 16];
            hex::decode_to_slice(v["chal"].as_str().unwrap_or(""), &mut c)
                .map_err(|_| no("This HID-Fi gave an answer that makes no sense."))?;
            Ok(c)
        };
        let c = match self.chal.take() {
            Some(c) => c,
            None => chal(&self.post(&Request::Chal {
                id: self.id.clone(),
            })?)?,
        };
        let (t, sealed) = Tunnel::to_board(self.key.as_bytes(), c, line)
            .ok_or_else(|| no("The message could not be made."))?;
        let r = self.post(&Request::Home {
            id: self.id.clone(),
            chal: hex::encode(c),
            sealed: hex::encode(sealed),
        })?;
        let answer = hex::decode(r["box"].as_str().unwrap_or(""))
            .ok()
            .and_then(|b| t.answer(&b));
        // Not from the board we are paired with: nothing of it is believed, not even the next challenge.
        let answer = answer
            .ok_or_else(|| no("The answer did not come from your HID-Fi. Nothing was changed."))?;
        self.chal = Some(chal(&r)?);
        self.waiting = answer.is_empty();
        self.got.extend(answer);
        Ok(())
    }
}
impl Port for WebPort<'_> {
    fn write_all(&mut self, d: &[u8]) -> io::Result<()> {
        for b in d {
            self.line.push(*b);
            if *b == b'\n' {
                let l = std::mem::take(&mut self.line);
                if l.len() > 2 {
                    self.got.clear();
                    self.say(&l)?;
                    self.ask_at = Instant::now() + FIRST;
                }
            }
        }
        Ok(())
    }
    fn read(&mut self, buf: &mut [u8], ms: u32) -> io::Result<usize> {
        if self.got.is_empty() {
            let left = self.ask_at.saturating_duration_since(Instant::now());
            self.boards.wait(left.min(Duration::from_millis(ms as u64)));
            if self.waiting && Instant::now() >= self.ask_at {
                self.say(b"")?;
                self.ask_at = Instant::now() + AGAIN;
            }
        }
        let n = self.got.len().min(buf.len());
        buf[..n].copy_from_slice(&self.got[..n]);
        self.got.drain(..n);
        Ok(n)
    }
    fn set_dtr(&mut self, _: bool) -> io::Result<()> {
        Ok(())
    }
    fn set_rts(&mut self, _: bool) -> io::Result<()> {
        Ok(())
    }
    fn set_baud(&mut self, _: u32) -> io::Result<()> {
        Ok(())
    }
    fn sleep_ms(&mut self, ms: u32) {
        self.boards.wait(Duration::from_millis(ms as u64));
    }
}
