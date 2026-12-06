//! HID-Fi agent MCP server (macOS): eyes from hidfi-eyes, hands from the board through the
//! broker's private socket (tools/agent/broker.py) until the USB channel exists (F8).
//!
//!     claude mcp add hidfi-agent-rs -- /path/to/hidfi-agent-mcp
//!
//! The board types only while the agent's terminal (iTerm2, one window) is in front; a watcher
//! stops typing (`type_stop`) the moment anything else comes forward.
#[cfg(target_os = "macos")]
mod imp {
    use hidfi_eyes::lessons::Lessons;
    use hidfi_eyes::{agent, mac, ocr, shell};
    use serde_json::{json, Value};
    use std::io::{BufRead, BufReader, Write};
    use std::os::unix::net::UnixStream;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::Arc;
    use std::time::{Duration, Instant};

    fn sock() -> String {
        format!(
            "{}/.hidfi-agent/broker.sock",
            std::env::var("HOME").unwrap_or_default()
        )
    }

    /// One connection to the broker; one JSON line out, one back. No socket clone: reads and
    /// writes go through references to the same stream (the broker answers one line per request).
    struct Board {
        s: UnixStream,
    }
    impl Board {
        fn open() -> Result<Board, String> {
            let s = UnixStream::connect(sock())
                .map_err(|e| format!("board broker not running: {e}"))?;
            Ok(Board { s })
        }
        fn call(&mut self, v: Value) -> Result<Value, String> {
            let mut w = &self.s;
            writeln!(w, "{v}").map_err(|e| e.to_string())?;
            let mut line = String::new();
            BufReader::new(&self.s)
                .read_line(&mut line)
                .map_err(|e| e.to_string())?;
            serde_json::from_str(&line).map_err(|e| e.to_string())
        }
    }

    struct Mac {
        board: Option<Board>,
        listed: Vec<mac::Element>,
        map: Option<(f64, f64, f64, f64)>,
        lessons: Lessons,
        last_failed: bool,
    }

    impl Mac {
        fn board(&mut self) -> Result<&mut Board, String> {
            if self.board.is_none() {
                self.board = Some(Board::open()?);
            }
            Ok(self.board.as_mut().unwrap())
        }
        fn terminal(&self) -> Result<(i32, mac::Element), String> {
            let w = mac::windows_on_screen()
                .into_iter()
                .find(|w| w.owner == "iTerm2")
                .ok_or("the agent's terminal (iTerm2) is not open")?;
            let app = mac::Element::app(w.pid);
            let wins = app.windows();
            if wins.len() != 1 {
                return Err(format!(
                    "iTerm2 has {} windows; the agent's terminal must be the only one",
                    wins.len()
                ));
            }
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
                if r["seconds"].as_f64().unwrap_or(1e9) >= 2.0 {
                    return Ok(());
                }
                if Instant::now() >= end {
                    return Err("the person is using the computer right now; nothing was typed. Try again shortly.".into());
                }
                std::thread::sleep(Duration::from_millis(300));
            }
        }
    }

    /// The agent's terminal window is the frontmost window - by its window-server number.
    fn in_front(number: u32) -> bool {
        mac::front_window_number() == Some(number)
    }

    impl Mac {
        /// Board units -> screen points, measured from two read-back positions (never assumed).
        fn calibrate(&mut self) -> Result<(f64, f64, f64, f64), String> {
            let mut pts = vec![];
            for b in [4096.0, 28672.0] {
                self.board()?
                    .call(json!({"cmd": "mouse_abs", "x": b as i64, "y": b as i64}))?;
                std::thread::sleep(Duration::from_millis(80));
                pts.push((b, mac::cursor()));
            }
            let ((b0, c0), (b1, c1)) = (pts[0], pts[1]);
            let ax = (c1.x - c0.x) / (b1 - b0);
            let ay = (c1.y - c0.y) / (b1 - b0);
            if ax.abs() < 1e-9 || ay.abs() < 1e-9 {
                return Err("the cursor did not follow the board's absolute pointer".into());
            }
            let m = (ax, c0.x - ax * b0, ay, c0.y - ay * b0);
            self.map = Some(m);
            Ok(m)
        }

        /// Move, read back, correct; Ok(point reached) within 2 points of the target.
        fn aim(&mut self, x: f64, y: f64) -> Result<mac::Point, String> {
            let mut got = mac::cursor();
            for _ in 0..3 {
                let (ax, bx, ay, by) = match self.map {
                    Some(m) => m,
                    None => self.calibrate()?,
                };
                let tx = (((x - bx) / ax).round()).clamp(0.0, 32767.0) as i64;
                let ty = (((y - by) / ay).round()).clamp(0.0, 32767.0) as i64;
                self.board()?
                    .call(json!({"cmd": "mouse_abs", "x": tx, "y": ty}))?;
                std::thread::sleep(Duration::from_millis(50));
                got = mac::cursor();
                if (got.x - x).abs() <= 2.0 && (got.y - y).abs() <= 2.0 {
                    return Ok(got);
                }
                self.map = None; // a display changed? measure again
            }
            Err(format!(
                "cursor reached ({:.0},{:.0}), not ({x:.0},{y:.0})",
                got.x, got.y
            ))
        }

        fn titles(&self) -> Vec<String> {
            let mut t: Vec<String> = mac::windows_on_screen()
                .into_iter()
                .map(|w| w.title)
                .collect();
            if let Some(pid) = mac::front_pid() {
                t.extend(
                    mac::Element::app(pid)
                        .windows()
                        .iter()
                        .map(|w| w.string("AXTitle").unwrap_or_default()),
                );
            }
            t
        }
    }

    impl agent::Backend for Mac {
        fn see(&mut self, what: &str) -> Result<String, String> {
            let pid = mac::front_pid().ok_or("no window in front")?;
            let app = mac::Element::app(pid);
            match what {
                "front" => {
                    let owner = mac::windows_on_screen()
                        .into_iter()
                        .find(|w| w.pid == pid)
                        .map(|w| w.owner)
                        .unwrap_or_default();
                    let title = app
                        .focused_window()
                        .and_then(|w| w.string("AXTitle"))
                        .unwrap_or_default();
                    Ok(format!("app: {owner} | window: \"{title}\""))
                }
                "windows" => Ok(mac::windows_on_screen()
                    .into_iter()
                    .filter(|w| w.layer == 0)
                    .take(20)
                    .map(|w| format!("{} · \"{}\"", w.owner, w.title))
                    .collect::<Vec<_>>()
                    .join("\n")),
                "elements" => {
                    let win = app.focused_window().ok_or("no focused window")?;
                    let c = mac::control_elements(&win, 80);
                    let text = c
                        .iter()
                        .enumerate()
                        .map(|(i, (r, l, _))| {
                            if l.is_empty() {
                                format!("#{} {r}", i + 1)
                            } else {
                                format!("#{} {r} \"{l}\"", i + 1)
                            }
                        })
                        .collect::<Vec<_>>()
                        .join("\n");
                    self.listed = c.into_iter().map(|(_, _, e)| e).collect();
                    Ok(text)
                }
                "text" => {
                    let l = ocr::lines(0.4);
                    if l.is_empty() {
                        Ok("no text found in the front window".into())
                    } else {
                        Ok(l.iter()
                            .take(120)
                            .map(|x| x.text.clone())
                            .collect::<Vec<_>>()
                            .join(" | "))
                    }
                }
                _ => Err("what: front | windows | elements | text".into()),
            }
        }

        fn sh(&mut self, cmd: &str, timeout_s: f64) -> Result<String, String> {
            let shown = self.lessons.recall(&format!("zsh mac {cmd}"));
            let r = self.sh_raw(cmd, timeout_s);
            let ok = matches!(&r, Ok(t) if t.starts_with("exit 0"));
            self.lessons
                .outcome(&shown.iter().map(|l| l.id).collect::<Vec<_>>(), ok);
            if let Ok(t) = &r {
                // A command that is not installed is a fact the computer states exactly: no model needed.
                for part in t.split("command not found: ").skip(1) {
                    let name: String = part
                        .chars()
                        .take_while(|c| c.is_ascii_alphanumeric() || "_.+-".contains(*c))
                        .collect();
                    if !name.is_empty() {
                        self.lessons.learn(
                            &format!("zsh mac {name}"),
                            &format!("`{name}` is not installed on this computer"),
                        );
                    }
                }
            }
            let mut hint = String::new();
            if !ok {
                self.last_failed = true;
            } else if self.last_failed {
                hint = "\n(you fixed an earlier failure: if it will happen again, save the fix with learn)".into();
                self.last_failed = false;
            }
            let notes = Lessons::render(&shown);
            r.map(|t| {
                if notes.is_empty() {
                    t + &hint
                } else {
                    format!("{notes}\n{t}{hint}")
                }
            })
        }

        fn learn(&mut self, when: &str, lesson: &str) -> Result<String, String> {
            Ok(self.lessons.learn(when, lesson))
        }

        fn instructions(&mut self) -> String {
            Lessons::render(&self.lessons.top(8))
                .chars()
                .take(900)
                .collect()
        }
        fn click(
            &mut self,
            id: Option<usize>,
            text: Option<&str>,
            xy: Option<(f64, f64)>,
        ) -> Result<String, String> {
            self.owner_quiet()?;
            let (x, y) = if let Some(t) = text {
                let found = ocr::lines(0.4);
                ocr::find(t, &found)
                    .map(|l| l.centre)
                    .ok_or(format!("no visible text matches \"{t}\" (see text)"))?
            } else {
                match (id, xy) {
                    (Some(i), _) => self
                        .listed
                        .get(i.wrapping_sub(1))
                        .and_then(|e| e.visible_centre())
                        .ok_or(format!(
                            "no element #{i} on screen now (see elements again)"
                        ))?,
                    (None, Some(p)) => p,
                    _ => return Err("give id, text, or x and y".into()),
                }
            };
            let before = mac::snapshot();
            let at = self.aim(x, y)?;
            let r = self
                .board()?
                .call(json!({"cmd": "mouse_click", "button": "left", "count": 1}))?;
            if r["status"] != "ok" {
                return Err(format!("refused: {}", r["message"]));
            }
            let changed = mac::diff(&before, &mac::settle(&before));
            Ok(format!("clicked at {:.0},{:.0} · {changed}", at.x, at.y))
        }

        fn wait(&mut self, until: &str, timeout_s: f64) -> Result<String, String> {
            let (kind, arg) = until
                .split_once(':')
                .map(|(k, a)| (k, a.trim().to_lowercase()))
                .unwrap_or(("", String::new()));
            if arg.is_empty() || !["window", "gone", "file", "text"].contains(&kind) {
                return Err(
                    "until must be window:<words>, gone:<words>, text:<words> or file:<path>"
                        .into(),
                );
            }
            let home = std::env::var("HOME").unwrap_or_default();
            let path = if let Some(rest) = until
                .split_once(':')
                .map(|(_, a)| a.trim())
                .and_then(|a| a.strip_prefix("~/"))
            {
                format!("{home}/{rest}")
            } else {
                until
                    .split_once(':')
                    .map(|(_, a)| a.trim().to_string())
                    .unwrap_or_default()
            };
            let t0 = Instant::now();
            let limit = Duration::from_secs_f64(timeout_s.clamp(1.0, 300.0));
            loop {
                let hit = match kind {
                    "text" => ocr::find(&arg, &ocr::lines(0.4)).is_some(),
                    "window" => self
                        .titles()
                        .iter()
                        .any(|t| t.to_lowercase().contains(&arg)),
                    "gone" => !self
                        .titles()
                        .iter()
                        .any(|t| t.to_lowercase().contains(&arg)),
                    _ => std::path::Path::new(&path).exists(),
                };
                if hit {
                    return Ok(format!(
                        "true after {:.1}s: {until}",
                        t0.elapsed().as_secs_f64()
                    ));
                }
                if t0.elapsed() >= limit {
                    return Ok(format!(
                        "not yet after {:.0}s: {until}",
                        limit.as_secs_f64()
                    ));
                }
                // a text look costs ~0.5 s of recognition: check it less often
                std::thread::sleep(Duration::from_millis(if kind == "text" {
                    1000
                } else {
                    250
                }));
            }
        }

        fn key(&mut self, keys: &str) -> Result<String, String> {
            self.owner_quiet()?;
            let before = mac::snapshot();
            let r = self.board()?.call(json!({"cmd": "press", "keys": keys}))?;
            if r["status"] != "ok" {
                return Err(format!("refused: {}", r["message"]));
            }
            let changed = mac::diff(&before, &mac::settle(&before));
            Ok(format!("ok {keys} · {changed}"))
        }
    }

    impl Mac {
        fn sh_raw(&mut self, cmd: &str, timeout_s: f64) -> Result<String, String> {
            self.owner_quiet()?;
            let (pid, win) = self.terminal()?;
            let number = mac::windows_on_screen()
                .into_iter()
                .find(|w| w.pid == pid && w.layer == 0)
                .map(|w| w.number)
                .ok_or("the agent's terminal window is not on screen")?;
            if !in_front(number) {
                return Err("bring the agent's terminal (iTerm2) to the front first".into());
            }
            let area = win
                .find_all("AXTextArea", 12)
                .into_iter()
                .next()
                .ok_or("no text area in the terminal")?;
            let tok = shell::token();
            let line = shell::wrap(cmd, &tok, shell::Flavour::Posix);
            let t0 = self.board()?.call(json!({"broker": "now"}))?["t"]
                .as_f64()
                .unwrap_or(0.0);
            let r = self
                .board()?
                .call(json!({"cmd": "type", "text": line, "enter": true}))?;
            if r["status"] != "ok" {
                return Err(format!("board refused to type: {}", r["message"]));
            }
            // watcher: stop the typing if anything else comes to the front
            let lost = Arc::new(AtomicBool::new(false));
            let done = Arc::new(AtomicBool::new(false));
            let (l2, d2) = (lost.clone(), done.clone());
            let watcher = std::thread::spawn(move || {
                let mut b = Board::open().ok();
                while !d2.load(Ordering::Relaxed) {
                    if !in_front(number) {
                        if let Some(b) = b.as_mut() {
                            let _ = b.call(json!({"cmd": "type_stop"}));
                        }
                        l2.store(true, Ordering::Relaxed);
                        return;
                    }
                    std::thread::sleep(Duration::from_millis(15));
                }
            });
            let ev = self.board()?.call(
                json!({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 60}),
            )?;
            done.store(true, Ordering::Relaxed);
            let _ = watcher.join();
            if lost.load(Ordering::Relaxed) {
                return Err(
                    "something else came to the front while typing; typing was stopped".into(),
                );
            }
            if ev["status"] != "ok" {
                return Err("the board never said it finished typing".into());
            }
            let end = Instant::now() + Duration::from_secs_f64(timeout_s.clamp(1.0, 300.0));
            loop {
                match shell::parse(&shell::clean(&area.text()), &tok) {
                    shell::Parsed::Done(out, code) => {
                        return Ok(format!("exit {code}\n{}", shell::strip_markers(&out))
                            .trim_end()
                            .to_string())
                    }
                    _ if Instant::now() >= end => break,
                    _ => std::thread::sleep(Duration::from_millis(10)),
                }
            }
            // Over the time limit: stop it as a person would, so the terminal is free for the next
            // command (a run without this took 31 turns improvising its own timeout). Ctrl+C also
            // cancels the rest of the typed line, end marker included, so the board types the end
            // marker itself with status 130.
            if !in_front(number) {
                return Ok(format!("still running after {timeout_s}s (the terminal is not in front, so it was not stopped)"));
            }
            self.board()?
                .call(json!({"cmd": "press", "keys": "CTRL+C"}))?;
            std::thread::sleep(Duration::from_millis(300));
            if in_front(number) {
                let t1 = self.board()?.call(json!({"broker": "now"}))?["t"]
                    .as_f64()
                    .unwrap_or(0.0);
                self.board()?.call(json!({"cmd": "type", "text": format!("printf '@@HF%s %d\\n' {tok} 130"), "enter": true}))?;
                self.board()?.call(json!({"broker": "wait_event", "name": "type_done", "since": t1, "timeout": 20}))?;
            }
            let end2 = Instant::now() + Duration::from_secs(3);
            while Instant::now() < end2 {
                if let shell::Parsed::Done(out, code) =
                    shell::parse(&shell::clean(&area.text()), &tok)
                {
                    return Ok(format!(
                        "stopped after {timeout_s}s (Ctrl+C), exit {code}\n{}",
                        shell::strip_markers(&out)
                    )
                    .trim_end()
                    .to_string());
                }
                std::thread::sleep(Duration::from_millis(10));
            }
            Ok(format!("stopped after {timeout_s}s (Ctrl+C)"))
        }
    }

    pub fn main() {
        let path = std::env::var("HIDFI_LESSONS")
            .map(std::path::PathBuf::from)
            .unwrap_or_else(|_| Lessons::default_path());
        let mut backend = Mac {
            board: None,
            listed: vec![],
            map: None,
            lessons: Lessons::load(path),
            last_failed: false,
        };
        let stdin = std::io::stdin();
        let mut out = std::io::stdout();
        for line in stdin.lock().lines().map_while(Result::ok) {
            if line.trim().is_empty() {
                continue;
            }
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
