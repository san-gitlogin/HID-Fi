//! Voice from the dashboard (D-36): a phone records, this computer turns it into text.
//!
//! A browser gives a page the microphone only when the page is secure (HTTPS); the board's dashboard
//! is plain HTTP on the home network, so it cannot record (measured 2026-12-16: no getUserMedia).
//! The screen port answers HTTPS as well: a connection that starts with a TLS handshake (0x16) is
//! served here instead of the WebSocket. The page records while a finger is down, sends a 16 kHz
//! WAV, gets the text back and hands it to the dashboard tab that opened it (postMessage). The
//! certificate is this computer's own, made once and kept: the person accepts it once per phone.
//!
//! Who may: the dashboard opens the page with a board-signed ticket (the same ticket as the screen,
//! checked by the same gate); it buys a voice session of 15 minutes. Audio only ever reaches the
//! speech engine with a live session; nothing is stored. At most 2 MB (about 60 s) per recording.

use crate::server::{Admit, Gate};
use std::collections::HashMap;
use std::io::{Read, Write};
use std::net::{SocketAddr, TcpStream};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

/// Text from a WAV recording, or why not.
pub type Recognise = Arc<dyn Fn(&[u8]) -> Result<String, String> + Send + Sync>;

/// What the server needs for voice: its TLS identity and the speech engine.
#[derive(Clone)]
pub struct Voice {
    pub tls: Arc<rustls::ServerConfig>,
    pub recognise: Recognise,
    /// This computer's name, shown on the page ("Voice on SANTHOSH's MacBook Pro").
    pub name: String,
}

const SESSION: Duration = Duration::from_secs(15 * 60);
const MAX_BODY: usize = 2 * 1024 * 1024;
const MAX_HEAD: usize = 8 * 1024;
const PAGE: &str = include_str!("voice.html");

#[derive(Default)]
pub struct Sessions(Mutex<HashMap<String, Instant>>);

impl Sessions {
    fn open(&self) -> String {
        let mut b = [0u8; 16];
        getrandom_fill(&mut b);
        let s = hex::encode(b);
        let mut m = self.0.lock().unwrap_or_else(|e| e.into_inner());
        m.retain(|_, at| at.elapsed() < SESSION);
        if m.len() >= 32 {
            // a flood of tickets is not a person: forget the oldest
            if let Some(k) = m.iter().min_by_key(|(_, at)| **at).map(|(k, _)| k.clone()) {
                m.remove(&k);
            }
        }
        m.insert(s.clone(), Instant::now());
        s
    }
    fn live(&self, s: &str) -> bool {
        let m = self.0.lock().unwrap_or_else(|e| e.into_inner());
        m.get(s).is_some_and(|at| at.elapsed() < SESSION)
    }
}

fn getrandom_fill(b: &mut [u8]) {
    // the operating system's random source, through rustls's provider (every platform)
    rustls::crypto::aws_lc_rs::default_provider()
        .secure_random
        .fill(b)
        .expect("the OS random source");
}

/// A request, read strictly: one line, headers up to 8 KB, a body up to 2 MB by Content-Length.
#[derive(Debug, PartialEq)]
pub struct Req {
    pub method: String,
    pub path: String,
    pub body: Vec<u8>,
    /// The browser, for the log (which phone and version a problem came from); at most 200 characters.
    pub ua: String,
}

pub fn read_request<R: Read>(r: &mut R) -> Result<Req, String> {
    let mut head = Vec::new();
    let mut byte = [0u8; 1];
    while !head.ends_with(b"\r\n\r\n") {
        if head.len() >= MAX_HEAD {
            return Err("headers too long".into());
        }
        if r.read(&mut byte).map_err(|e| e.to_string())? == 0 {
            return Err("closed".into());
        }
        head.push(byte[0]);
    }
    let text = String::from_utf8_lossy(&head);
    let mut lines = text.split("\r\n");
    let first: Vec<&str> = lines.next().unwrap_or("").split(' ').collect();
    if first.len() != 3 || !first[2].starts_with("HTTP/1.") {
        return Err("not HTTP".into());
    }
    let mut len = 0usize;
    let mut ua = String::new();
    for l in lines {
        if let Some((k, v)) = l.split_once(':') {
            if k.trim().eq_ignore_ascii_case("content-length") {
                len = v.trim().parse().map_err(|_| "bad length".to_string())?;
            } else if k.trim().eq_ignore_ascii_case("user-agent") {
                ua = v
                    .trim()
                    .chars()
                    .filter(|c| !c.is_control())
                    .take(200)
                    .collect();
            }
        }
    }
    if len > MAX_BODY {
        return Err("too large".into());
    }
    let mut body = vec![0u8; len];
    r.read_exact(&mut body).map_err(|e| e.to_string())?;
    Ok(Req {
        method: first[0].to_string(),
        path: first[1].to_string(),
        body,
        ua,
    })
}

fn respond<W: Write>(w: &mut W, code: u16, ctype: &str, body: &[u8]) -> std::io::Result<()> {
    let reason = match code {
        200 => "OK",
        400 => "Bad Request",
        403 => "Forbidden",
        404 => "Not Found",
        413 => "Payload Too Large",
        _ => "Error",
    };
    write!(
        w,
        "HTTP/1.1 {code} {reason}\r\nContent-Type: {ctype}\r\nContent-Length: {}\r\nCache-Control: no-store\r\n\
         X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n",
        body.len()
    )?;
    w.write_all(body)?;
    w.flush()
}

/// The answer to one request (pure: tested without a socket).
pub fn route(
    req: &Req,
    gate: &dyn Gate,
    sessions: &Sessions,
    recognise: &Recognise,
    name: &str,
) -> (u16, &'static str, Vec<u8>) {
    let json = |v: serde_json::Value| (200, "application/json", v.to_string().into_bytes());
    let deny = |why: &str| {
        (
            403,
            "application/json",
            serde_json::json!({"error": why}).to_string().into_bytes(),
        )
    };
    match (
        req.method.as_str(),
        req.path.split('?').next().unwrap_or(""),
    ) {
        ("GET", "/voice") => (200, "text/html; charset=utf-8", PAGE.as_bytes().to_vec()),
        ("POST", "/voice/session") => {
            let v: serde_json::Value = serde_json::from_slice(&req.body).unwrap_or_default();
            let (tn, vn) = (
                v["tn"].as_str().unwrap_or(""),
                v["vn"].as_str().unwrap_or(""),
            );
            let ticket = hex::decode(v["ticket"].as_str().unwrap_or("")).unwrap_or_default();
            let why = gate.why_not(true, tn, vn, &ticket);
            let admit = gate.admit_voice(tn, vn, &ticket);
            if !matches!(admit, Admit::Yes(_)) {
                log::info!("voice: a ticket was refused - {why} ({})", req.ua);
            } else {
                log::info!("voice: a session opened ({})", req.ua);
            }
            match admit {
                Admit::Yes(_) => {
                    json(serde_json::json!({"session": sessions.open(), "name": name}))
                }
                Admit::Closed => deny("not_here"),
                Admit::No => deny("ticket"),
            }
        }
        ("POST", "/voice/stt") => {
            let s = req.path.split_once("?s=").map(|(_, s)| s).unwrap_or("");
            if !sessions.live(s) {
                return deny("session");
            }
            match recognise(&req.body) {
                Ok(text) => json(serde_json::json!({"text": text})),
                Err(e) => json(serde_json::json!({"error": e})),
            }
        }
        _ => (404, "text/plain", b"not here".to_vec()),
    }
}

/// One HTTPS connection: TLS, one request, one answer.
pub fn serve(
    stream: TcpStream,
    peer: SocketAddr,
    voice: &Voice,
    gate: &dyn Gate,
    sessions: &Sessions,
) -> Result<(), String> {
    stream
        .set_read_timeout(Some(Duration::from_secs(20)))
        .map_err(|e| e.to_string())?;
    stream
        .set_write_timeout(Some(Duration::from_secs(20)))
        .map_err(|e| e.to_string())?;
    let conn = rustls::ServerConnection::new(voice.tls.clone()).map_err(|e| e.to_string())?;
    let mut tls = rustls::StreamOwned::new(conn, stream);
    let req = read_request(&mut tls)?;
    let (code, ctype, body) = route(&req, gate, sessions, &voice.recognise, &voice.name);
    if req.path.starts_with("/voice/stt") {
        log::info!(
            "voice from {}: {} bytes -> {}",
            peer.ip(),
            req.body.len(),
            code
        );
    }
    respond(&mut tls, code, ctype, &body).map_err(|e| e.to_string())?;
    tls.conn.send_close_notify();
    let _ = tls.flush();
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    struct G(Admit);
    impl Gate for G {
        fn admit_voice(&self, a: &str, b: &str, c: &[u8]) -> Admit {
            self.admit(a, b, c)
        }
        fn admit(&self, _: &str, _: &str, _: &[u8]) -> Admit {
            match self.0 {
                Admit::Yes(t) => Admit::Yes(t),
                Admit::Closed => Admit::Closed,
                Admit::No => Admit::No,
            }
        }
        fn still_open(&self, _: u64) -> bool {
            true
        }
    }

    fn rec() -> Recognise {
        Arc::new(|wav: &[u8]| Ok(format!("{} bytes heard", wav.len())))
    }

    fn req(m: &str, p: &str, b: &[u8]) -> Req {
        Req {
            method: m.into(),
            path: p.into(),
            body: b.to_vec(),
            ua: String::new(),
        }
    }

    #[test]
    fn a_request_is_read_strictly() {
        let r = read_request(
            &mut &b"POST /voice/stt?s=ab HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\n\r\nabc"[..],
        )
        .unwrap();
        assert_eq!(r, req("POST", "/voice/stt?s=ab", b"abc"));
        let r = read_request(
            &mut &b"GET /voice HTTP/1.1\r\nUser-Agent: Mozilla/5.0 (iPhone; CPU iPhone OS 15_8 like Mac OS X)\x07\r\n\r\n"[..],
        )
        .unwrap();
        assert_eq!(
            r.ua, "Mozilla/5.0 (iPhone; CPU iPhone OS 15_8 like Mac OS X)",
            "kept for the log, no control bytes"
        );
        assert!(read_request(&mut &b"GARBAGE\r\n\r\n"[..]).is_err());
        let big = format!(
            "POST /voice/stt HTTP/1.1\r\nContent-Length: {}\r\n\r\n",
            MAX_BODY + 1
        );
        assert_eq!(read_request(&mut big.as_bytes()).unwrap_err(), "too large");
    }

    #[test]
    fn audio_reaches_the_engine_only_with_a_session_bought_by_a_board_ticket() {
        let s = Sessions::default();
        let r = rec();
        // no session: refused, the engine never runs
        let (code, _, _) = route(
            &req("POST", "/voice/stt?s=nope", b"RIFF"),
            &G(Admit::No),
            &s,
            &r,
            "Studio",
        );
        assert_eq!(code, 403);
        // a bad ticket buys nothing; a computer not plugged in says so
        assert_eq!(
            route(
                &req(
                    "POST",
                    "/voice/session",
                    br#"{"tn":"a","vn":"b","ticket":"00"}"#
                ),
                &G(Admit::No),
                &s,
                &r,
                "Studio"
            )
            .0,
            403
        );
        assert_eq!(
            route(
                &req("POST", "/voice/session", b"{}"),
                &G(Admit::Closed),
                &s,
                &r,
                "Studio"
            )
            .0,
            403
        );
        // a good ticket: a session, then text
        let (code, _, body) = route(
            &req("POST", "/voice/session", b"{}"),
            &G(Admit::Yes(1)),
            &s,
            &r,
            "Studio",
        );
        assert_eq!(code, 200);
        let sess = serde_json::from_slice::<serde_json::Value>(&body).unwrap()["session"]
            .as_str()
            .unwrap()
            .to_string();
        let (code, _, body) = route(
            &req("POST", &format!("/voice/stt?s={sess}"), b"RIFFxx"),
            &G(Admit::No),
            &s,
            &r,
            "Studio",
        );
        assert_eq!(code, 200);
        assert_eq!(
            serde_json::from_slice::<serde_json::Value>(&body).unwrap()["text"],
            "6 bytes heard"
        );
    }

    #[test]
    fn the_page_is_served_and_nothing_else() {
        let (s, r) = (Sessions::default(), rec());
        let (code, ctype, body) =
            route(&req("GET", "/voice", b""), &G(Admit::No), &s, &r, "Studio");
        assert_eq!((code, ctype), (200, "text/html; charset=utf-8"));
        let page = String::from_utf8(body).unwrap();
        assert!(
            page.contains("getUserMedia") && page.contains("Dashboard"),
            "the page and its way back"
        );
        assert_eq!(
            route(
                &req("GET", "/etc/passwd", b""),
                &G(Admit::No),
                &s,
                &r,
                "Studio"
            )
            .0,
            404
        );
    }
}
