//! The real I/O behind the update traits: HTTPS downloads, the signed link to a
//! board, the relay a board without internet downloads from, and the cable.

use std::io::{BufRead, BufReader, Write};
use std::net::{IpAddr, TcpListener, TcpStream, UdpSocket};
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use hidfi_core::pairing::{self, PairKey};
use hidfi_core::proto::{RawReply, Request};
use hidfi_flash::flasher::Flasher;
use hidfi_flash::serial::{self, Kind, Serial};
use hidfi_flash::update::{self as flash, Connect, Progress, Step};
use serde_json::Value;

use super::{BoardLink, CablePlan, Fetch, Job, RelayStarter, Seen, Shared};

pub struct UreqFetch {
    agent: ureq::Agent,
}

impl UreqFetch {
    pub fn new() -> UreqFetch {
        let agent = ureq::Agent::config_builder()
            .tls_config(tls())
            .timeout_connect(Some(Duration::from_secs(15)))
            .timeout_per_read(Some(Duration::from_secs(60)))
            .user_agent(concat!("HID-Fi-Companion/", env!("CARGO_PKG_VERSION")))
            .build()
            .into();
        UreqFetch { agent }
    }
}

/// The system's TLS and trust store on macOS and Windows; rustls on aws-lc-rs with
/// the Mozilla roots on Linux (Cargo.toml says why).
#[cfg(any(target_os = "macos", windows))]
fn tls() -> ureq::tls::TlsConfig {
    ureq::tls::TlsConfig::builder()
        .provider(ureq::tls::TlsProvider::NativeTls)
        .root_certs(ureq::tls::RootCerts::PlatformVerifier)
        .build()
}

#[cfg(target_os = "linux")]
fn tls() -> ureq::tls::TlsConfig {
    ureq::tls::TlsConfig::builder()
        .provider(ureq::tls::TlsProvider::Rustls)
        .unversioned_rustls_crypto_provider(Arc::new(rustls::crypto::aws_lc_rs::default_provider()))
        .root_certs(ureq::tls::RootCerts::WebPki)
        .build()
}

impl Default for UreqFetch {
    fn default() -> Self {
        Self::new()
    }
}

impl Fetch for UreqFetch {
    fn get(&self, url: &str, cap: usize) -> Result<Vec<u8>, String> {
        let once = |req: ureq::RequestBuilder<ureq::typestate::WithoutBody>| {
            let mut r = req.call()?;
            r.body_mut().with_config().limit(cap as u64).read_to_vec()
        };
        match once(self.agent.get(url)) {
            // The connection kept from the file before was being closed by the server just as this one was asked for on
            // it (every time against a busy test server, 2026-12-23) - or the network blinked. A read changes nothing:
            // once more, on a connection of its own.
            Err(ureq::Error::Io(_)) => once(self.agent.get(url).header("Connection", "close")),
            r => r,
        }
        .map_err(|e| match e {
            ureq::Error::Io(_) => "the connection to the update server was lost".into(),
            ureq::Error::HostNotFound => "the update server could not be found".into(),
            e => e.to_string(),
        })
    }
}

#[cfg(test)]
mod fetch_tests {
    use super::*;
    use std::io::{Read, Write};

    /// Answers one request on a connection as if it could be used again, then drops it when the next one comes.
    fn hangs_up_on_the_second() -> String {
        let l = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
        let url = format!("http://{}/", l.local_addr().unwrap());
        std::thread::spawn(move || {
            for c in l.incoming() {
                let mut c = c.unwrap();
                std::thread::spawn(move || {
                    let mut b = [0u8; 2048];
                    let _ = c.read(&mut b);
                    let _ = c.write_all(b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
                    let _ = c.read(&mut b); // the second request on this connection: no answer, gone
                });
            }
        });
        url
    }

    #[test]
    fn a_connection_that_closes_under_the_second_file_is_not_a_failed_check() {
        let url = hangs_up_on_the_second();
        let f = UreqFetch::new();
        for name in ["hidfi-ota.json", "hidfi-ota.sig", "x.bin"] {
            assert_eq!(
                f.get(&format!("{url}{name}"), 100).unwrap(),
                b"ok",
                "{name}"
            );
        }
    }

    #[test]
    fn a_server_that_is_not_there_is_said_in_words() {
        let port = std::net::TcpListener::bind("127.0.0.1:0")
            .unwrap()
            .local_addr()
            .unwrap()
            .port();
        let e = UreqFetch::new()
            .get(&format!("http://127.0.0.1:{port}/x"), 100)
            .unwrap_err();
        assert!(e.contains("update server"), "{e}");
    }
}

/// Status and signed update requests to one paired board.
pub struct HttpBoardLink {
    pub id: String,
    pub key: PairKey,
    agent: ureq::Agent,
}

impl HttpBoardLink {
    pub fn new(id: String, key: PairKey) -> HttpBoardLink {
        let agent = ureq::Agent::config_builder()
            .timeout_global(Some(Duration::from_secs(8)))
            .http_status_as_error(false)
            .build()
            .into();
        HttpBoardLink { id, key, agent }
    }

    fn post(&self, base: &str, req: &Request) -> Result<RawReply, String> {
        let mut r = self
            .agent
            .post(&format!("{base}/api/companion"))
            .header("Content-Type", "application/json")
            .send(req.to_body())
            .map_err(|e| e.to_string())?;
        let code = r.status().as_u16();
        let body = r.body_mut().read_to_string().map_err(|e| e.to_string())?;
        RawReply::parse_http(code, &body).map_err(|e| e.to_string())
    }
}

impl BoardLink for HttpBoardLink {
    fn status(&self, base: &str) -> Result<Value, String> {
        let mut r = self
            .agent
            .get(&format!("{base}/api/status"))
            .call()
            .map_err(|e| e.to_string())?;
        let body = r.body_mut().read_to_string().map_err(|e| e.to_string())?;
        serde_json::from_str(&body).map_err(|e| e.to_string())
    }

    fn ota(&self, base: &str, act: &str, url: &str) -> Result<Option<String>, String> {
        // Once more on a stale challenge: the board acted on nothing, and this
        // computer's heartbeat may have asked for challenges at the same moment.
        let stale = hidfi_core::proto::Refusal::StaleChallenge.to_string();
        let mut last = String::new();
        for _ in 0..2 {
            let chal = self
                .post(
                    base,
                    &Request::Chal {
                        id: self.id.clone(),
                    },
                )?
                .chal
                .ok_or("no challenge")?;
            let mac = hex::encode(pairing::ota_mac(&self.key, &self.id, act, url, &chal));
            match self.post(
                base,
                &Request::Ota {
                    id: self.id.clone(),
                    act: act.into(),
                    url: url.into(),
                    chal,
                    mac,
                },
            ) {
                Ok(r) => return Ok(r.done),
                Err(e) if e == stale => last = e,
                Err(e) => return Err(e),
            }
        }
        Err(last)
    }
}

// ---- the relay ------------------------------------------------------------------------

/// Serves exactly the release's files to exactly one board, until dropped.
pub struct Relay;

struct RelayGuard(Arc<AtomicBool>);
impl Drop for RelayGuard {
    fn drop(&mut self) {
        self.0.store(true, Ordering::SeqCst);
    }
}

/// This computer's address on the way to `host` (no packet is sent).
fn local_ip_towards(host: &str) -> Option<IpAddr> {
    let s = UdpSocket::bind("0.0.0.0:0").ok()?;
    s.connect((host, 80)).ok()?;
    Some(s.local_addr().ok()?.ip())
}

fn host_of(base: &str) -> &str {
    let h = base
        .trim_start_matches("http://")
        .trim_start_matches("https://");
    h.split(['/', ':']).next().unwrap_or(h)
}

impl RelayStarter for Relay {
    fn start(
        &self,
        files: Vec<(String, Vec<u8>)>,
        board_base: &str,
    ) -> Result<(String, Box<dyn Send>), String> {
        let board_host = host_of(board_base).to_string();
        let board_ip: IpAddr = board_host
            .parse()
            .map_err(|_| "the board's address is not an IP".to_string())?;
        let me = local_ip_towards(&board_host).ok_or("no route to the board")?;
        let l = TcpListener::bind((me, 0)).map_err(|e| e.to_string())?;
        let port = l.local_addr().map_err(|e| e.to_string())?.port();
        l.set_nonblocking(true).map_err(|e| e.to_string())?;
        let stop = Arc::new(AtomicBool::new(false));
        let s2 = stop.clone();
        let files = Arc::new(files);
        std::thread::Builder::new()
            .name("relay".into())
            .spawn(move || {
                // At most 30 minutes, whatever happens.
                let end = Instant::now() + Duration::from_secs(30 * 60);
                while !s2.load(Ordering::SeqCst) && Instant::now() < end {
                    match l.accept() {
                        Ok((c, peer)) if peer.ip() == board_ip => {
                            let f = files.clone();
                            let _ = std::thread::Builder::new()
                                .name("relay-conn".into())
                                .spawn(move || serve(c, &f));
                        }
                        Ok(_) => {} // anyone else: closed unanswered
                        Err(_) => std::thread::sleep(Duration::from_millis(100)),
                    }
                }
            })
            .map_err(|e| e.to_string())?;
        Ok((format!("http://{me}:{port}/"), Box::new(RelayGuard(stop))))
    }
}

/// One request: GET /<name>, with "Range: bytes=N-" (the board resumes with it).
fn serve(c: TcpStream, files: &[(String, Vec<u8>)]) {
    let _ = c.set_nonblocking(false);
    let _ = c.set_read_timeout(Some(Duration::from_secs(20)));
    let _ = c.set_write_timeout(Some(Duration::from_secs(60)));
    let mut rd = BufReader::new(match c.try_clone() {
        Ok(x) => {
            hidfi_stream::keep_to_this_process(&x); // Windows makes a clone inheritable
            x
        }
        Err(_) => return,
    });
    let mut line = String::new();
    if rd.read_line(&mut line).is_err() || line.len() > 512 {
        return;
    }
    let path = line
        .split_whitespace()
        .nth(1)
        .unwrap_or("")
        .trim_start_matches('/')
        .to_string();
    let mut from = 0usize;
    for _ in 0..64 {
        let mut h = String::new();
        if rd.read_line(&mut h).is_err() || h.trim().is_empty() {
            break;
        }
        let lower = h.to_ascii_lowercase();
        if let Some(r) = lower.strip_prefix("range:") {
            from = r
                .trim()
                .trim_start_matches("bytes=")
                .trim_end_matches('-')
                .parse()
                .unwrap_or(0);
        }
    }
    let mut w = c;
    let Some((_, body)) = files.iter().find(|(n, _)| *n == path) else {
        let _ = w
            .write_all(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        return;
    };
    let from = from.min(body.len());
    let head = if from > 0 {
        format!("HTTP/1.1 206 Partial Content\r\nContent-Length: {}\r\nContent-Range: bytes {}-{}/{}\r\nConnection: close\r\n\r\n",
                body.len() - from, from, body.len().saturating_sub(1), body.len())
    } else {
        format!(
            "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
            body.len()
        )
    };
    let _ = w.write_all(head.as_bytes());
    let _ = w.write_all(&body[from..]);
    let _ = w.flush();
    // "Connection: close" said, now done: the board's client reads to the end.
    let _ = w.shutdown(std::net::Shutdown::Write);
}

// ---- the cable ------------------------------------------------------------------------

fn mac_bytes(mac: &str) -> Option<[u8; 6]> {
    let h: String = mac.chars().filter(|c| c.is_ascii_hexdigit()).collect();
    let mut m = [0u8; 6];
    hex::decode_to_slice(&h, &mut m).ok()?;
    Some(m)
}

fn same_mac(a: &str, b: &str) -> bool {
    mac_bytes(a).is_some() && mac_bytes(a) == mac_bytes(b)
}

pub fn com_ports() -> Vec<super::ComPort> {
    serial::candidates()
        .into_iter()
        .filter(|c| c.kind == Kind::Com)
        .map(|c| super::ComPort {
            path: c.path,
            serial: c.usb_serial,
        })
        .collect()
}

/// A cable update, checkpointed in `journal` (resumed if one is there for this
/// board and release). `link`/`base`: the board over the network, when it answers.
#[allow(clippy::too_many_arguments)]
pub fn cable_job(
    plan: CablePlan,
    mac: &str,
    link: Option<(&dyn BoardLink, &str)>,
    image: &[u8],
    table: &[u8],
    journal: &Path,
    version: &str,
    sh: &Shared,
) {
    let fail = |why: String| sh.set(Job::Failed { why });
    let Some(m) = mac_bytes(mac) else {
        return fail("not a board MAC".into());
    };
    let (path, connect) = match &plan {
        CablePlan::Com(p) => (p.clone(), Connect::Reset),
        CablePlan::Native { rescue } => {
            let Some((l, base)) = link else {
                return fail("the board is not reachable to ask".into());
            };
            sh.set(Job::Cable {
                step: "restarting into update mode".into(),
                bytes: 0,
                total: 0,
            });
            if let Err(e) = l.ota(base, "download_mode", "") {
                return fail(format!("the board refused update mode: {e}"));
            }
            let found = find_loader(mac, Duration::from_secs(20));
            match (found, rescue) {
                (Some(p), _) => (p, Connect::InLoader),
                // Behind some hubs and extenders the ROM's USB never shows up, and
                // the board waits in its loader. Its COM port's reset (EN) ends
                // that and enters the loader there - so the update goes on over COM,
                // the MAC checked first as always.
                (None, Some(com)) => {
                    sh.set(Job::Cable { step: "update mode did not appear on USB - going on over the COM port".into(),
                                        bytes: 0, total: 0 });
                    (com.clone(), Connect::Reset)
                }
                (None, None) => return fail(
                    "update mode did not appear on the board's USB port (a hub or extender can block it). Nothing \
                     was written. Unplug HID-Fi from power for a second and plug it back in - it starts as before"
                        .into(),
                ),
            }
        }
    };
    let mut on = |step: Step, n: usize, total: usize| {
        sh.set(Job::Cable {
            step: step_words(step).into(),
            bytes: n as u64,
            total: total as u64,
        });
    };
    let cancel = || sh.cancel.load(Ordering::SeqCst);
    let rel = flash::Release { image, table };
    // A reply lost on the cable (a hub, the chip's own USB re-enumerating) stopped the
    // whole update about 1 in 5 over 09F7C8's native USB, and left the board waiting
    // in update mode (2026-11-24). Each run resumes from the journal - the running
    // firmware is untouched until the switch - so a lost reply is tried again where
    // it stopped, the same board found again by its MAC.
    let (mut path, mut connect, mut tries) = (path, connect, 0usize);
    let (result, mut f) = loop {
        let port = match Serial::open(&path, 115_200) {
            Ok(p) => p,
            Err(e) => return fail(format!("could not open {path}: {e}")),
        };
        let mut f = Flasher::new(port);
        let r = flash::run(
            &mut f,
            &m,
            connect,
            &rel,
            journal,
            Progress {
                cancel: &cancel,
                on: &mut on,
            },
        );
        tries += 1;
        let again = matches!(&r, Err(e) if retry_after(e, tries));
        if !again {
            break (r, f);
        }
        log::warn!(
            "cable update: {} - going on where it stopped (try {tries})",
            r.as_ref().err().unwrap()
        );
        sh.set(Job::Cable {
            step: "a reply was lost on the cable - going on where it stopped".into(),
            bytes: 0,
            total: 0,
        });
        drop(f);
        std::thread::sleep(Duration::from_millis(500));
        if connect == Connect::InLoader {
            match (find_loader(mac, Duration::from_secs(10)), &plan) {
                (Some(p), _) => path = p,
                (None, CablePlan::Native { rescue: Some(com) }) => {
                    (path, connect) = (com.clone(), Connect::Reset);
                }
                (None, _) => {}
            }
        }
    };
    // Failed in update mode: never leave the board waiting there - it starts its
    // firmware again (the one it ran, unless the switch was already made).
    if result.is_err() && connect == Connect::InLoader {
        let _ = f.leave_forced_download();
    }
    // Past the preflight, the MAC read on this COM port was this board's: remember
    // the port, so the next cable update takes it first.
    if connect == Connect::Reset && matches!(result, Ok(_) | Err(flash::UpdateError::Cancelled)) {
        if let (Some(dir), Some(sn)) = (
            journal.parent(),
            serial::candidates()
                .into_iter()
                .find(|c| c.path == path)
                .and_then(|c| c.usb_serial),
        ) {
            if let Err(e) = super::com_remember(dir, &sn, mac) {
                log::warn!("could not remember the COM port: {e}");
            }
        }
    }
    match result {
        Ok(j) => {
            sh.set(Job::Verifying);
            let to = j.to.clone();
            // The COM port stays open (a new open resets the board, and a reset
            // before the self-test rolls it back): read the firmware's status on it.
            let verdict = match connect {
                Connect::Reset => watch_on_port(f.port, &to),
                Connect::InLoader => {
                    drop(f);
                    link.and_then(|(l, base)| watch_on_network(l, base, &to))
                }
            };
            match verdict {
                Some(true) => sh.set(Job::Done { to: version.into() }),
                Some(false) => sh.set(Job::RolledBack),
                None => fail("written; the board did not report back - check its dashboard".into()),
            }
        }
        Err(flash::UpdateError::Cancelled) => sh.set(Job::Stopped),
        Err(e) => fail(e.to_string()),
    }
}

/// Cable updates: a run that failed on a lost reply or a port that went away is tried
/// again (resumed from the journal), up to CABLE_TRIES runs in all; nothing else is.
const CABLE_TRIES: usize = 3;

fn retry_after(e: &flash::UpdateError, tries: usize) -> bool {
    use hidfi_flash::flasher::FlashError;
    tries < CABLE_TRIES
        && matches!(
            e,
            flash::UpdateError::Flash(FlashError::Timeout(_) | FlashError::Port(_))
        )
}

/// The board, waiting in update mode on this computer's USB, found by its MAC.
fn find_loader(mac: &str, within: Duration) -> Option<String> {
    let end = Instant::now() + within;
    loop {
        if let Some(c) = serial::candidates()
            .into_iter()
            .find(|c| matches!(&c.kind, Kind::Loader { mac: x } if same_mac(x, mac)))
        {
            return Some(c.path);
        }
        if Instant::now() > end {
            return None;
        }
        std::thread::sleep(Duration::from_millis(250));
    }
}

fn step_words(s: Step) -> &'static str {
    match s {
        Step::Planned | Step::Preflighted => "reading the board",
        Step::ImageWritten => "writing the firmware",
        Step::Switched => "choosing the new firmware",
        Step::TableWritten => "switching to the two-slot layout",
        _ => "finishing",
    }
}

/// Some(true): the new firmware was kept; Some(false): the board went back.
fn watch_on_port(mut port: Serial, to: &str) -> Option<bool> {
    use hidfi_flash::port::Port;
    let end = Instant::now() + Duration::from_secs(180);
    let (mut line, mut asked) = (Vec::new(), Instant::now() - Duration::from_secs(10));
    while Instant::now() < end {
        if asked.elapsed() > Duration::from_secs(3) {
            let _ = port.write_all(b"{\"cmd\":\"ota_status\"}\n");
            asked = Instant::now();
        }
        let mut b = [0u8; 256];
        let n = port.read(&mut b, 100).unwrap_or(0);
        for &c in &b[..n] {
            if c != b'\n' {
                line.push(c);
                continue;
            }
            let v: Value = serde_json::from_slice(&line).unwrap_or_default();
            line.clear();
            if let Some(k) = kept(&v, to) {
                return Some(k);
            }
        }
    }
    None
}

fn watch_on_network(link: &dyn BoardLink, base: &str, to: &str) -> Option<bool> {
    let end = Instant::now() + Duration::from_secs(180);
    while Instant::now() < end {
        if let Ok(v) = link.status(base) {
            if let Some(k) = kept(&v, to) {
                return Some(k);
            }
        }
        std::thread::sleep(Duration::from_secs(2));
    }
    None
}

fn kept(v: &Value, to: &str) -> Option<bool> {
    let s = Seen::from_status(v);
    if s.state.as_deref() != Some("valid") {
        return None;
    }
    let fw = s
        .firmware
        .as_deref()
        .and_then(hidfi_core::ota::parse_version);
    Some(fw.is_some() && fw == hidfi_core::ota::parse_version(to))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Read;

    #[test]
    fn a_lost_reply_on_the_cable_is_tried_again_and_nothing_else_is() {
        use hidfi_flash::flasher::FlashError;
        let lost = flash::UpdateError::Flash(FlashError::Timeout("frame"));
        let gone = flash::UpdateError::Flash(FlashError::Port("unplugged".into()));
        assert!(retry_after(&lost, 1) && retry_after(&lost, 2) && retry_after(&gone, 1));
        assert!(
            !retry_after(&lost, CABLE_TRIES),
            "bounded: three runs in all"
        );
        for e in [
            flash::UpdateError::WrongBoard("x".into()),
            flash::UpdateError::Cancelled,
            flash::UpdateError::BadRelease,
            flash::UpdateError::Flash(FlashError::Refused("write", 1, 2)),
        ] {
            assert!(!retry_after(&e, 1), "{e} is never tried again");
        }
    }

    #[test]
    fn the_relay_serves_its_files_with_range_and_nothing_else() {
        let files = vec![
            ("hidfi-ota.json".to_string(), b"{\"m\":1}".to_vec()),
            ("img.bin".to_string(), (0..=255u8).collect()),
        ];
        // The "board" is this computer itself.
        let (url, guard) = Relay.start(files, "http://127.0.0.1").unwrap();
        let get = |path: &str, range: Option<usize>| -> (u16, Vec<u8>) {
            let mut c = TcpStream::connect(url.trim_start_matches("http://").trim_end_matches('/'))
                .unwrap();
            let r = range
                .map(|n| format!("Range: bytes={n}-\r\n"))
                .unwrap_or_default();
            write!(c, "GET /{path} HTTP/1.1\r\nHost: x\r\n{r}\r\n").unwrap();
            let mut all = Vec::new();
            c.read_to_end(&mut all).unwrap();
            let at = all.windows(4).position(|w| w == b"\r\n\r\n").unwrap();
            let code = String::from_utf8_lossy(&all[9..12]).parse().unwrap();
            (code, all[at + 4..].to_vec())
        };
        assert_eq!(get("hidfi-ota.json", None), (200, b"{\"m\":1}".to_vec()));
        assert_eq!(
            get("img.bin", Some(250)),
            (206, vec![250, 251, 252, 253, 254, 255])
        );
        assert_eq!(get("../etc/passwd", None).0, 404);
        assert_eq!(get("nothing", None).0, 404);
        drop(guard);
    }

    /// Reaches GitHub over this system's TLS (cargo test -- --ignored): the
    /// published v4.0.4 zip downloads through the release redirect, and a file
    /// the release does not have is an error, not an empty success.
    #[test]
    #[ignore = "uses the internet"]
    fn https_to_github_releases_works() {
        let f = UreqFetch::new();
        let base = "https://github.com/san-gitlogin/HID-Fi/releases/download/v4.0.4/";
        let zip = f
            .get(&format!("{base}HID-Fi-v4.0.4-firmware.zip"), 8 << 20)
            .expect("the v4.0.4 zip");
        assert!(zip.starts_with(b"PK"), "a zip");
        assert!(f.get(&format!("{base}no-such-file.json"), 1024).is_err());
        assert!(
            f.get(&format!("{base}HID-Fi-v4.0.4-firmware.zip"), 1024)
                .is_err(),
            "over the cap is refused"
        );
    }

    #[test]
    fn macs_compare_in_any_spelling() {
        assert!(same_mac("B8:1F:3F:DA:1A:2C", "b81f3fda1a2c"));
        assert!(!same_mac("B8:1F:3F:DA:1A:2C", "B8:1F:3F:DA:1A:2D"));
        assert!(!same_mac("", ""), "nothing is never a match");
    }

    #[test]
    fn kept_only_when_valid_and_the_new_version() {
        let v = |fw: &str, st: &str| serde_json::json!({"firmware": fw, "ota_state": st, "ota_layout": "two_slot"});
        assert_eq!(
            kept(&v("hid_fi_v4.1.0", "valid"), "hid_fi_v4.1.0"),
            Some(true)
        );
        assert_eq!(
            kept(&v("hid_fi_v4.0.4", "valid"), "hid_fi_v4.1.0"),
            Some(false)
        );
        assert_eq!(
            kept(&v("hid_fi_v4.1.0", "pending_verify"), "hid_fi_v4.1.0"),
            None
        );
    }
}
