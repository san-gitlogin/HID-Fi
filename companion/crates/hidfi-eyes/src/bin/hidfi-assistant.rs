//! HID-Fi Assistant for Windows: a self-test that reports to the Mac by itself (docs/WINDOWS_ASSISTANT.md).
//!
//! The owner plugs the board in and runs this file; every step is shown on screen in plain words and sent to
//! the Mac it was downloaded from (address and one-time token appended to the file by
//! tools/agent/windows_setup.py). Nothing is ever asked of the owner beyond that.

use serde_json::{json, Value};

/// The setup the Mac appended to the downloaded file: `HIDFI-CFG{...json...}` at the very end.
pub fn config_from(bytes: &[u8]) -> Option<Value> {
    const MARK: &[u8] = b"HIDFI-CFG";
    let at = bytes.windows(MARK.len()).rposition(|w| w == MARK)?;
    serde_json::from_slice(&bytes[at + MARK.len()..]).ok()
}

/// The board to use: the first USB serial port whose serial number (the board's MAC) has a pairing key here.
pub fn pick_board(
    ports: &[(String, Option<String>)],
    paired: &[String],
) -> Option<(String, String)> {
    ports.iter().find_map(|(port, serial)| {
        let mac = serial.as_deref()?.replace(':', "").to_uppercase();
        (mac.len() == 12 && paired.iter().any(|p| p.eq_ignore_ascii_case(&mac)))
            .then(|| (port.clone(), mac))
    })
}

/// One step's report, as sent to the Mac and shown on screen.
pub fn step(name: &str, ok: bool, detail: &str, fix: &str) -> Value {
    json!({"step": name, "ok": ok, "detail": detail, "fix": if ok { "" } else { fix }})
}

/// POST one JSON report to the Mac (plain HTTP on the home network; the token proves it is this setup).
fn send(cfg: &Value, report: &Value) {
    use std::io::Write;
    let (Some(host), Some(port), Some(token)) = (
        cfg["host"].as_str(),
        cfg["port"].as_u64(),
        cfg["token"].as_str(),
    ) else {
        return;
    };
    let body = report.to_string();
    if let Ok(mut s) = std::net::TcpStream::connect((host, port as u16)) {
        let _ = s.set_write_timeout(Some(std::time::Duration::from_secs(5)));
        let _ = write!(
            s,
            "POST /report?token={token} HTTP/1.1\r\nHost: {host}\r\nContent-Type: application/json\r\n\
             Content-Length: {}\r\nConnection: close\r\n\r\n{body}",
            body.len()
        );
    }
}

fn show(r: &Value) {
    let mark = if r["ok"].as_bool() == Some(true) {
        "OK "
    } else {
        "-- "
    };
    println!(
        "{mark}{}: {}",
        r["step"].as_str().unwrap_or(""),
        r["detail"].as_str().unwrap_or("")
    );
    if let Some(fix) = r["fix"].as_str().filter(|f| !f.is_empty()) {
        println!("    -> {fix}");
    }
}

#[cfg(windows)]
fn self_test(cfg: &Value) -> bool {
    use hidfi_eyes::{link, win};
    let mut all = true;
    let mut report = |r: Value| {
        show(&r);
        send(cfg, &r);
        all &= r["ok"].as_bool() == Some(true);
        r["ok"].as_bool() == Some(true)
    };
    // 1. the board on this PC's USB, and paired with it
    let ports: Vec<(String, Option<String>)> = serialport::available_ports()
        .unwrap_or_default()
        .into_iter()
        .map(|p| match p.port_type {
            serialport::SerialPortType::UsbPort(u) => (p.port_name, u.serial_number),
            _ => (p.port_name, None),
        })
        .collect();
    let paired: Vec<String> = std::fs::read_dir(link::companion_dir())
        .map(|d| {
            d.flatten()
                .filter_map(|e| {
                    let n = e.file_name().to_string_lossy().to_string();
                    n.strip_prefix("pairing-")
                        .and_then(|r| r.strip_suffix(".key"))
                        .map(String::from)
                })
                .collect()
        })
        .unwrap_or_default();
    let usb_seen = ports
        .iter()
        .any(|(_, s)| s.as_deref().is_some_and(|s| s.len() >= 12));
    if !report(step(
        "board on USB",
        usb_seen,
        &format!("{} serial port(s)", ports.len()),
        "Plug the HID-Fi board into this PC (the USB port marked USB, not COM).",
    )) {
        return false;
    }
    let Some((_port, mac)) = pick_board(&ports, &paired) else {
        report(step(
            "paired with this PC",
            false,
            &format!("{} pairing(s) here", paired.len()),
            "Install HID-Fi Companion on this PC and open its Screen tab once.",
        ));
        return false;
    };
    report(step(
        "paired with this PC",
        true,
        &format!("board {}", &mac[6..]),
        "",
    ));
    // 2. the agent link answers a signed hello
    let mut l = match link::Link::open(&mac) {
        Ok(l) => {
            report(step("agent link", true, "signed hello answered", ""));
            l
        }
        Err(e) => {
            report(step(
                "agent link",
                false,
                &e,
                "Switch on the agent link in the HID-Fi dashboard (Settings).",
            ));
            return false;
        }
    };
    // 3. this PC's screen as text
    let front = win::front();
    let uia = win::Uia::new();
    report(step(
        "screen as text",
        front.is_some() && uia.is_ok(),
        &front
            .as_ref()
            .map(|f| format!("front window \"{}\"", f.2))
            .unwrap_or_default(),
        "Unlock this PC.",
    ));
    // 4. keys from the board land in this very window: the board types a line, this program reads it from its
    // own input - exactly what arrived, no screen reading (v1 read the window through UI Automation and saw
    // nothing in Windows Terminal, 2026-12-08)
    let _ = (front, uia);
    let r = keys_check(
        &mut l,
        &format!("hfcheck{} ~/@#=", std::process::id() % 10000),
    );
    report(r);
    all
}

/// Board status fields that explain typing: which computer the board thinks it is on.
#[cfg(windows)]
fn board_os(l: &mut hidfi_eyes::link::Link) -> String {
    let st = l.call(&json!({"cmd": "status"})).unwrap_or(json!({}));
    format!(
        "board thinks this is {} ({})",
        st["host_os"].as_str().unwrap_or("?"),
        st["host_os_source"].as_str().unwrap_or("?")
    )
}

/// The board types `word` + Enter into this console; what this program reads back is what really arrived.
#[cfg(windows)]
fn keys_check(l: &mut hidfi_eyes::link::Link, word: &str) -> Value {
    use std::time::{Duration, Instant};
    println!("\n(the board now types a test line here - please do not touch the keyboard)");
    let (tx, rx) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        let mut line = String::new();
        let _ = std::io::stdin().read_line(&mut line);
        let _ = tx.send(line);
    });
    std::thread::sleep(Duration::from_millis(300));
    let t0 = Instant::now();
    let _ = l.call(&json!({"cmd": "type", "text": word, "enter": true}));
    let _ = l.wait_event("type_done", t0, Duration::from_secs(10));
    let got = rx.recv_timeout(Duration::from_secs(4)).unwrap_or_default();
    let got = got.trim_end_matches(['\r', '\n']).to_string();
    let os = board_os(l);
    let (ok, detail, fix) = classify(word, &got);
    step(
        "keys land and read back",
        ok,
        &format!("{detail}; {os}"),
        fix,
    )
}

/// What arrived, in words, and the one thing to do about it.
pub fn classify(sent: &str, got: &str) -> (bool, String, &'static str) {
    if got == sent {
        return (true, "typed and read back exactly".into(), "");
    }
    if got.is_empty() {
        return (
            false,
            "nothing arrived in this window".into(),
            "Keep this window in front (click it once) and the PC unlocked.",
        );
    }
    let letters = |t: &str| {
        t.chars()
            .filter(|c| c.is_ascii_alphanumeric())
            .collect::<String>()
    };
    if letters(got) == letters(sent) {
        return (
            false,
            format!("letters right, symbols wrong: sent {sent:?}, got {got:?}"),
            "The board is typing with another computer's key positions (the Mac will fix this).",
        );
    }
    (
        false,
        format!("sent {sent:?}, got {got:?}"),
        "The Mac will look into this.",
    )
}

/// After the self-test: take commands from the Mac (a short list, all safe) until the window is closed.
#[cfg(windows)]
fn serve(cfg: &Value) {
    use hidfi_eyes::link;
    loop {
        std::thread::sleep(std::time::Duration::from_secs(2));
        let Some(cmd) = fetch(cfg) else { continue };
        let id = cmd["id"].as_u64().unwrap_or(0);
        let mac = cmd["mac"].as_str().unwrap_or("").to_string();
        let mut l = match link::Link::open(&mac) {
            Ok(l) => l,
            Err(e) => {
                send(cfg, &step(&format!("cmd {id}"), false, &e, ""));
                continue;
            }
        };
        let r = match cmd["do"].as_str().unwrap_or("") {
            "status" => step(&format!("cmd {id} status"), true, &board_os(&mut l), ""),
            "keys" => {
                let w = cmd["text"]
                    .as_str()
                    .unwrap_or("hfcheck")
                    .chars()
                    .filter(|c| !c.is_control())
                    .take(64)
                    .collect::<String>();
                let mut r = keys_check(&mut l, &w);
                r["step"] = json!(format!("cmd {id} keys"));
                r
            }
            "set_os" => {
                let os = cmd["os"].as_str().unwrap_or("auto");
                if !["windows", "mac", "linux", "auto"].contains(&os) {
                    continue;
                }
                let r = l
                    .call(&json!({"cmd": "set_host_os", "os": os}))
                    .unwrap_or(json!({}));
                step(
                    &format!("cmd {id} set_os {os}"),
                    r["status"] == "ok",
                    &board_os(&mut l),
                    "",
                )
            }
            _ => continue,
        };
        show(&r);
        send(cfg, &r);
    }
}

/// The next command from the Mac, if any (GET /cmd?token=...).
fn fetch(cfg: &Value) -> Option<Value> {
    use std::io::{Read, Write};
    let (host, port, token) = (
        cfg["host"].as_str()?,
        cfg["port"].as_u64()?,
        cfg["token"].as_str()?,
    );
    let mut s = std::net::TcpStream::connect((host, port as u16)).ok()?;
    let _ = s.set_read_timeout(Some(std::time::Duration::from_secs(5)));
    write!(
        s,
        "GET /cmd?token={token} HTTP/1.1\r\nHost: {host}\r\nConnection: close\r\n\r\n"
    )
    .ok()?;
    let mut buf = String::new();
    s.read_to_string(&mut buf).ok()?;
    let body = buf.split("\r\n\r\n").nth(1)?;
    serde_json::from_str::<Value>(body)
        .ok()
        .filter(|v| v.get("do").is_some())
}

fn main() {
    let me = std::env::current_exe()
        .ok()
        .and_then(|p| std::fs::read(p).ok())
        .unwrap_or_default();
    let cfg = config_from(&me).unwrap_or(json!({}));
    println!("HID-Fi Assistant - checking this PC. Nothing to type; results go to the Mac by themselves.\n");
    #[cfg(windows)]
    {
        let ok = self_test(&cfg);
        let done = step(
            "ready",
            ok,
            if ok {
                "this PC is ready for HID-Fi"
            } else {
                "see the step above"
            },
            "",
        );
        show(&done);
        send(&cfg, &done);
        println!(
            "\nDone. You can leave this window open (the Mac can re-check from here) or close it."
        );
        serve(&cfg);
    }
    #[cfg(not(windows))]
    {
        let _ = (
            &cfg,
            send as fn(&Value, &Value),
            show as fn(&Value),
            fetch as fn(&Value) -> Option<Value>,
        );
        println!("This assistant runs on Windows.");
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_macs_address_and_token_are_read_from_the_end_of_the_file() {
        let mut exe = b"MZ...program bytes... HIDFI-CFG in the middle is not it".to_vec();
        exe.extend_from_slice(br#"HIDFI-CFG{"host":"192.168.1.20","port":8765,"token":"ab12"}"#);
        let c = config_from(&exe).unwrap();
        assert_eq!(
            (c["host"].as_str(), c["port"].as_u64(), c["token"].as_str()),
            (Some("192.168.1.20"), Some(8765), Some("ab12"))
        );
        assert!(config_from(b"MZ no config").is_none());
    }

    #[test]
    fn the_board_is_the_usb_port_with_a_pairing_here() {
        let ports = vec![
            ("COM3".to_string(), None),
            ("COM7".to_string(), Some("dc:b4:d9:09:f7:c8".to_string())),
            ("COM9".to_string(), Some("AABBCCDDEEFF".to_string())),
        ];
        assert_eq!(
            pick_board(&ports, &["DCB4D909F7C8".into()]),
            Some(("COM7".into(), "DCB4D909F7C8".into()))
        );
        assert_eq!(pick_board(&ports, &["112233445566".into()]), None);
    }

    #[test]
    fn a_failed_step_carries_the_one_thing_to_do() {
        assert_eq!(step("x", false, "d", "Plug it in.")["fix"], "Plug it in.");
        assert_eq!(step("x", true, "d", "Plug it in.")["fix"], "");
    }

    #[test]
    fn what_arrived_is_told_in_words() {
        assert!(classify("hf ~/@#", "hf ~/@#").0);
        assert!(classify("hf ~/@#", "").1.contains("nothing arrived"));
        let (ok, d, fix) = classify("hfcheck1 ~/@#=", "hfcheck1 `?\"#+");
        assert!(!ok && d.contains("symbols wrong") && fix.contains("key positions"));
    }
}
