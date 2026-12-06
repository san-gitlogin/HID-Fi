//! HID-Fi agent MCP server (macOS): eyes from hidfi-eyes, hands from the board through the
//! broker's private socket (tools/agent/broker.py) until the USB channel exists (F8).
//!
//!     claude mcp add hidfi-agent-rs -- /path/to/hidfi-agent-mcp
//!
//! The board types only while the agent's terminal (iTerm2, one window) is in front; a watcher
//! stops typing (`type_stop`) the moment anything else comes forward.
#[cfg(target_os = "macos")]
mod imp {
    use hidfi_eyes::{agent, mac, shell};
    use serde_json::{json, Value};
    use std::io::{BufRead, BufReader, Write};
    use std::os::unix::net::UnixStream;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::Arc;
    use std::time::{Duration, Instant};

    fn sock() -> String {
        format!("{}/.hidfi-agent/broker.sock", std::env::var("HOME").unwrap_or_default())
    }

    struct Board { r: BufReader<UnixStream>, w: UnixStream }
    impl Board {
        fn open() -> Result<Board, String> {
            let s = UnixStream::connect(sock()).map_err(|e| format!("board broker not running: {e}"))?;
            Ok(Board { r: BufReader::new(s.try_clone().map_err(|e| e.to_string())?), w: s })
        }
        fn call(&mut self, v: Value) -> Result<Value, String> {
            writeln!(self.w, "{v}").map_err(|e| e.to_string())?;
            let mut line = String::new();
            self.r.read_line(&mut line).map_err(|e| e.to_string())?;
            serde_json::from_str(&line).map_err(|e| e.to_string())
        }
    }

    struct Mac { board: Option<Board> }

    impl Mac {
        fn board(&mut self) -> Result<&mut Board, String> {
            if self.board.is_none() { self.board = Some(Board::open()?); }
            Ok(self.board.as_mut().unwrap())
        }
        fn terminal(&self) -> Result<(i32, mac::Element), String> {
            let w = mac::windows_on_screen().into_iter().find(|w| w.owner == "iTerm2").ok_or("the agent's terminal (iTerm2) is not open")?;
            let app = mac::Element::app(w.pid);
            let wins = app.windows();
            if wins.len() != 1 { return Err(format!("iTerm2 has {} windows; the agent's terminal must be the only one", wins.len())); }
            Ok((w.pid, wins.into_iter().next().unwrap()))
        }
    }

    impl Mac {
        /// Input waits while a person is using the computer (their keyboard or mouse in the last
        /// 2 s; the board's own input is not counted - the broker knows what it sent).
        fn owner_quiet(&mut self) -> Result<(), String> {
            let end = Instant::now() + Duration::from_secs(6);
            loop {
                let r = self.board()?.call(json!({"broker": "owner_idle"}))?;
                if r["seconds"].as_f64().unwrap_or(1e9) >= 2.0 { return Ok(()); }
                if Instant::now() >= end {
                    return Err("the person is using the computer right now; nothing was typed. Try again shortly.".into());
                }
                std::thread::sleep(Duration::from_millis(300));
            }
        }
    }

    fn in_front(pid: i32, title: &str) -> bool {
        mac::front_pid() == Some(pid)
            && mac::Element::app(pid).focused_window().map(|w| w.string("AXTitle").unwrap_or_default() == title).unwrap_or(false)
    }

    impl agent::Backend for Mac {
        fn see(&mut self, what: &str) -> Result<String, String> {
            let pid = mac::front_pid().ok_or("no window in front")?;
            let app = mac::Element::app(pid);
            match what {
                "front" => {
                    let owner = mac::windows_on_screen().into_iter().find(|w| w.pid == pid).map(|w| w.owner).unwrap_or_default();
                    let title = app.focused_window().and_then(|w| w.string("AXTitle")).unwrap_or_default();
                    Ok(format!("{owner} · \"{title}\""))
                }
                "windows" => Ok(mac::windows_on_screen().into_iter().filter(|w| w.layer == 0).take(20)
                    .map(|w| format!("{} · \"{}\"", w.owner, w.title)).collect::<Vec<_>>().join("\n")),
                "elements" => {
                    let win = app.focused_window().ok_or("no focused window")?;
                    let c = mac::controls(&win, 80);
                    Ok(c.iter().enumerate().map(|(i, (r, l))| if l.is_empty() { format!("#{} {r}", i + 1) } else { format!("#{} {r} \"{l}\"", i + 1) })
                        .collect::<Vec<_>>().join("\n"))
                }
                _ => Err("what: front | windows | elements".into()),
            }
        }

        fn sh(&mut self, cmd: &str, timeout_s: f64) -> Result<String, String> {
            self.owner_quiet()?;
            let (pid, win) = self.terminal()?;
            let title = win.string("AXTitle").unwrap_or_default();
            if !in_front(pid, &title) {
                return Err("bring the agent's terminal (iTerm2) to the front first".into());
            }
            let area = win.find_all("AXTextArea", 12).into_iter().next().ok_or("no text area in the terminal")?;
            let tok = shell::token();
            let line = shell::wrap(cmd, &tok, shell::Flavour::Posix);
            let t0 = self.board()?.call(json!({"broker": "now"}))?["t"].as_f64().unwrap_or(0.0);
            let r = self.board()?.call(json!({"cmd": "type", "text": line, "enter": true}))?;
            if r["status"] != "ok" { return Err(format!("board refused to type: {}", r["message"])); }
            // watcher: stop the typing if anything else comes to the front
            let lost = Arc::new(AtomicBool::new(false));
            let done = Arc::new(AtomicBool::new(false));
            let (l2, d2, t2) = (lost.clone(), done.clone(), title.clone());
            let watcher = std::thread::spawn(move || {
                let mut b = Board::open().ok();
                while !d2.load(Ordering::Relaxed) {
                    if !in_front(pid, &t2) {
                        if let Some(b) = b.as_mut() { let _ = b.call(json!({"cmd": "type_stop"})); }
                        l2.store(true, Ordering::Relaxed);
                        return;
                    }
                    std::thread::sleep(Duration::from_millis(15));
                }
            });
            let ev = self.board()?.call(json!({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 60}))?;
            done.store(true, Ordering::Relaxed);
            let _ = watcher.join();
            if lost.load(Ordering::Relaxed) { return Err("something else came to the front while typing; typing was stopped".into()); }
            if ev["status"] != "ok" { return Err("the board never said it finished typing".into()); }
            let end = Instant::now() + Duration::from_secs_f64(timeout_s.clamp(1.0, 300.0));
            loop {
                match shell::parse(&shell::clean(&area.text()), &tok) {
                    shell::Parsed::Done(out, code) => return Ok(format!("exit {code}\n{out}").trim_end().to_string()),
                    _ if Instant::now() >= end => return Ok(format!("still running after {timeout_s}s")),
                    _ => std::thread::sleep(Duration::from_millis(10)),
                }
            }
        }

        fn key(&mut self, keys: &str) -> Result<String, String> {
            self.owner_quiet()?;
            let before = mac::snapshot();
            let r = self.board()?.call(json!({"cmd": "press", "keys": keys}))?;
            if r["status"] != "ok" { return Err(format!("refused: {}", r["message"])); }
            let changed = mac::diff(&before, &mac::settle(&before));
            Ok(format!("ok {keys} · {changed}"))
        }
    }

    pub fn main() {
        let mut backend = Mac { board: None };
        let stdin = std::io::stdin();
        let mut out = std::io::stdout();
        for line in stdin.lock().lines().map_while(Result::ok) {
            if line.trim().is_empty() { continue; }
            if let Some(resp) = agent::handle(&mut backend, &line) {
                let _ = writeln!(out, "{resp}");
                let _ = out.flush();
            }
        }
    }
}

fn main() {
    #[cfg(target_os = "macos")]
    imp::main();
    #[cfg(not(target_os = "macos"))]
    eprintln!("hidfi-agent-mcp: macOS only for now");
}
