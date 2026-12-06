//! The agent link, host side (D-20, hid_fi/agent_link.h): signed commands to the board over the
//! keyboard's own USB serial. Port of tools/agent/agent_link.py; same proof, same identity files.

use hmac::{Hmac, Mac};
use serde_json::{json, Value};
use sha2::Sha256;
use std::io::{BufRead, BufReader, Write};
use std::path::PathBuf;
use std::time::{Duration, Instant};

/// HMAC-SHA256(key, "agent|nonce|seq|cmd") as hex - exactly what the board checks.
pub fn proof(key: &[u8], nonce_hex: &str, seq: u64, cmd: &str) -> String {
    let mut m = Hmac::<Sha256>::new_from_slice(key).expect("any key length");
    m.update(format!("agent|{nonce_hex}|{seq}|{cmd}").as_bytes());
    hex::encode(m.finalize().into_bytes())
}

/// The Companion's folder on this OS.
pub fn companion_dir() -> PathBuf {
    let home = PathBuf::from(std::env::var("HOME").unwrap_or_default());
    if cfg!(target_os = "macos") {
        home.join("Library/Application Support/HID-Fi Companion")
    } else if cfg!(windows) {
        PathBuf::from(std::env::var("APPDATA").unwrap_or_default()).join("HID-Fi Companion")
    } else {
        home.join(".config/hidfi-companion")
    }
}

/// (Companion id hex, pairing key) for the board with this MAC.
pub fn identity(mac: &str) -> Result<(String, Vec<u8>), String> {
    let dir = companion_dir();
    let mac = mac.replace(':', "").to_uppercase();
    let state: Value = serde_json::from_str(
        &std::fs::read_to_string(dir.join("state.json")).map_err(|e| format!("state.json: {e}"))?,
    )
    .map_err(|e| e.to_string())?;
    let id = state["id"]
        .as_str()
        .ok_or("no id in state.json")?
        .to_string();
    let key = hex::decode(
        std::fs::read_to_string(dir.join(format!("pairing-{mac}.key")))
            .map_err(|e| format!("not paired with {mac}: {e}"))?
            .trim(),
    )
    .map_err(|e| e.to_string())?;
    Ok((id, key))
}

/// The board's own serial port, by its USB serial number (= its MAC).
pub fn native_port(mac: &str) -> Option<String> {
    let want = mac.replace(':', "").to_uppercase();
    serialport::available_ports()
        .ok()?
        .into_iter()
        .find_map(|p| match p.port_type {
            serialport::SerialPortType::UsbPort(u)
                if u.serial_number
                    .as_deref()
                    .map(|s| s.replace(':', "").to_uppercase())
                    == Some(want.clone()) =>
            {
                Some(p.port_name)
            }
            _ => None,
        })
}

pub struct Link {
    w: Box<dyn serialport::SerialPort>,
    r: BufReader<Box<dyn serialport::SerialPort>>,
    id: String,
    key: Vec<u8>,
    nonce: String,
    seq: u64,
    /// Events seen while waiting for replies: (when, event)
    pub events: Vec<(Instant, Value)>,
}

impl Link {
    pub fn open(mac: &str) -> Result<Link, String> {
        let (id, key) = identity(mac)?;
        let port = native_port(mac).ok_or(format!(
            "no agent link for {mac}: is agent_link on and the board on this USB?"
        ))?;
        let mut w = serialport::new(&port, 115200)
            .timeout(Duration::from_millis(200))
            .open()
            .map_err(|e| e.to_string())?;
        // TinyUSB's serial sends nothing until DTR; the link's reboot-on-DTR is off (agent_link.h)
        w.write_data_terminal_ready(true)
            .map_err(|e| e.to_string())?;
        let r = BufReader::new(w.try_clone().map_err(|e| e.to_string())?); // not a socket
        let mut l = Link {
            w,
            r,
            id,
            key,
            nonce: String::new(),
            seq: 0,
            events: vec![],
        };
        l.hello()?;
        Ok(l)
    }

    fn line(&mut self, deadline: Instant) -> Option<Value> {
        let mut s = String::new();
        while Instant::now() < deadline {
            s.clear();
            match self.r.read_line(&mut s) {
                Ok(n) if n > 0 => {
                    let t = s.trim();
                    if let Ok(v) = serde_json::from_str::<Value>(t) {
                        if v.get("event").is_some() {
                            self.events.push((Instant::now(), v));
                            continue;
                        }
                        return Some(v);
                    }
                }
                _ => {}
            }
        }
        None
    }

    fn hello(&mut self) -> Result<(), String> {
        writeln!(self.w, "{}", json!({"op": "hello"})).map_err(|e| e.to_string())?;
        let end = Instant::now() + Duration::from_secs(3);
        while let Some(v) = self.line(end) {
            if v["reply"] == "agent_hello" {
                self.nonce = v["nonce"].as_str().unwrap_or_default().to_string();
                self.seq = 0;
                return Ok(());
            }
        }
        Err("the board's agent link did not answer hello".into())
    }

    /// One signed command; its reply (events are kept aside). A session that ended is restarted once.
    pub fn call(&mut self, body: &Value) -> Result<Value, String> {
        for attempt in 0..2 {
            self.seq += 1;
            let cmd = body.to_string();
            let msg = json!({"id": self.id, "seq": self.seq, "cmd": cmd, "mac": proof(&self.key, &self.nonce, self.seq, &cmd)});
            writeln!(self.w, "{msg}").map_err(|e| e.to_string())?;
            let r = self
                .line(Instant::now() + Duration::from_secs(10))
                .ok_or("no reply on the agent link")?;
            if r["reply"] == "no_session" && attempt == 0 {
                self.hello()?;
                continue;
            }
            return Ok(r);
        }
        Err("the agent link refused the session".into())
    }

    /// Wait for an event by name that arrived after `since`.
    pub fn wait_event(&mut self, name: &str, since: Instant, timeout: Duration) -> Option<Value> {
        let end = Instant::now() + timeout;
        loop {
            if let Some((_, v)) = self
                .events
                .iter()
                .find(|(t, v)| *t >= since && v["event"] == name)
            {
                return Some(v.clone());
            }
            if Instant::now() >= end {
                return None;
            }
            let mut s = String::new();
            if let Ok(n) = self.r.read_line(&mut s) {
                if n > 0 {
                    if let Ok(v) = serde_json::from_str::<Value>(s.trim()) {
                        if v.get("event").is_some() {
                            self.events.push((Instant::now(), v));
                        }
                    }
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_proof_is_the_boards_and_the_prototypes() {
        // the same vector as tests/unit/test_agent_link.py
        let key: Vec<u8> = (0u8..32).collect();
        let p = proof(&key, &"00".repeat(16), 7, r#"{"cmd":"status"}"#);
        let mut m = Hmac::<Sha256>::new_from_slice(&key).unwrap();
        m.update(format!("agent|{}|7|{}", "00".repeat(16), r#"{"cmd":"status"}"#).as_bytes());
        assert_eq!(p, hex::encode(m.finalize().into_bytes()));
        assert_eq!(p.len(), 64);
        // and the very value the Python prototype computes for the same inputs
        assert_eq!(
            p,
            "2d695c6c285e7f7e1d114982c5120fe21ba967dafeceb1ba6cc87e0302cadabf"
        );
    }
}
