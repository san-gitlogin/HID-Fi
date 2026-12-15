//! The outside world, behind traits, so the agent's logic runs in tests against
//! fakes - every network failure can be staged - and against the real thing in
//! the app. Real implementations live in `real.rs`.

use hidfi_core::discovery::{Mac, UsbDevice};
use std::time::Instant;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum NetError {
    /// Nothing answered: no route, refused, DNS failed, timed out.
    Unreachable(String),
    /// Something answered with a body too large to be a board.
    TooLarge,
}

impl std::fmt::Display for NetError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            NetError::Unreachable(why) => write!(f, "unreachable ({why})"),
            NetError::TooLarge => f.write_str("reply too large"),
        }
    }
}

/// Plain HTTP to the board. Every call is bounded in time and in size; a reply
/// with any HTTP status is a reply (the board refuses with 4xx and a JSON body).
pub trait Http: Send + Sync {
    fn get(&self, url: &str) -> Result<(u16, String), NetError>;
    fn post_json(&self, url: &str, body: &str) -> Result<(u16, String), NetError>;
}

pub trait UsbList: Send + Sync {
    /// Devices on this computer's USB. An OS error is an empty list: the agent
    /// then reports "no board plugged in", which is what the user can act on.
    fn list(&self) -> Vec<UsbDevice>;
    /// Boards in recovery mode (docs/RECOVERY_MODE.md), as seen by the last
    /// `list()`: an Espressif device whose serial is a MAC, with a CDC interface
    /// beside HID. Read from that same listing - nothing is opened, nothing extra
    /// enumerated. Fakes have none.
    fn recovery_macs(&self) -> Vec<Mac> {
        Vec::new()
    }
}

pub trait Browse: Send + Sync {
    /// Base URLs (`http://a.b.c.d`) of HID-Fi boards seen by mDNS recently.
    fn boards(&self) -> Vec<String>;
    /// D-14: addresses for these boards (on this computer's USB, not found by any
    /// other way) from this computer's own network without mDNS - the ARP table, after
    /// a nudge of its subnets (neighbours.rs). Rate-limited by the implementation.
    /// Fakes find none unless a test stages them.
    fn neighbours(&self, _macs: &[Mac]) -> Vec<String> {
        Vec::new()
    }
    /// D-14: addresses answering on port 80 in these subnets (the board's saved
    /// networks, from its heartbeat), for a board that moved to another of them.
    /// Rate-limited by the implementation. Fakes find none unless staged.
    fn sweep(&self, _subnets: &[String]) -> Vec<String> {
        Vec::new()
    }
    /// D-34: the /24s next to this computer's own (neighbours::sibling_subnets), where a home's
    /// extender with a subnet of its own usually is - for a board on this USB that a new
    /// Companion, with no saved subnets yet, finds nowhere else. Fakes have none.
    fn siblings(&self) -> Vec<String> {
        Vec::new()
    }
}

pub trait Clock: Send + Sync {
    fn now(&self) -> Instant;
}

pub struct SystemClock;
impl Clock for SystemClock {
    fn now(&self) -> Instant {
        Instant::now()
    }
}
