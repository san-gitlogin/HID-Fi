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
    use std::time::{Duration, Instant};

    fn sock() -> String {
        format!(
            "{}/.hidfi-agent/broker.sock",
            std::env::var("HOME").unwrap_or_default()
        )
    }

    /// One connection to the broker; one JSON line out, one back. No socket clone: reads and
    /// writes go through references to the same stream (the broker answers one line per request).
    /// The board, through the broker's socket, or straight down the agent link (D-20) - then the
    /// broker's own operations (now, wait_event, owner_idle) are answered here.
    enum Board {
        Broker(UnixStream),
        Link {
            link: Box<hidfi_eyes::link::Link>,
            epoch: Instant,
            busy_until: Instant,
            last_human: Instant,
        },
    }
    const INPUT_CMDS: &[&str] = &[
        "type",
        "press",
        "do",
        "open",
        "steps",
        "mouse_move",
        "mouse_abs",
        "mouse_click",
        "mouse_press",
        "mouse_release",
        "mouse_scroll",
        "key_down",
        "key_up",
    ];
    impl Board {
        fn open() -> Result<Board, String> {
            if let Ok(mac) = std::env::var("HIDFI_LINK") {
                let link = hidfi_eyes::link::Link::open(&mac)?;
                let now = Instant::now();
                // the agent has not typed yet: every HID input so far was a person's
                let last_human = now
                    .checked_sub(Duration::from_secs_f64(mac::hid_idle_seconds()))
                    .unwrap_or(now);
                return Ok(Board::Link {
                    link: Box::new(link),
                    epoch: now,
                    busy_until: now,
                    last_human,
                });
            }
            let s = UnixStream::connect(sock())
                .map_err(|e| format!("board broker not running: {e}"))?;
            Ok(Board::Broker(s))
        }
        fn call(&mut self, v: Value) -> Result<Value, String> {
            match self {
                Board::Broker(s) => {
                    let mut w = &*s;
                    writeln!(w, "{v}").map_err(|e| e.to_string())?;
                    let mut line = String::new();
                    BufReader::new(&*s)
                        .read_line(&mut line)
                        .map_err(|e| e.to_string())?;
                    serde_json::from_str(&line).map_err(|e| e.to_string())
                }
                Board::Link {
                    link,
                    epoch,
                    busy_until,
                    last_human,
                } => match v["broker"].as_str() {
                    Some("now") => Ok(json!({"status": "ok", "t": epoch.elapsed().as_secs_f64()})),
                    Some("wait_event") => {
                        let since =
                            *epoch + Duration::from_secs_f64(v["since"].as_f64().unwrap_or(0.0));
                        let timeout =
                            Duration::from_secs_f64(v["timeout"].as_f64().unwrap_or(10.0));
                        match link.wait_event(v["name"].as_str().unwrap_or(""), since, timeout) {
                            Some(e) => {
                                *busy_until =
                                    (*busy_until).max(Instant::now() + Duration::from_millis(400));
                                Ok(json!({"status": "ok", "event": e}))
                            }
                            None => Ok(json!({"status": "error", "message": "no event"})),
                        }
                    }
                    Some("owner_idle") => {
                        // a person = HID activity outside the agent's own input windows
                        let idle = mac::hid_idle_seconds();
                        let last_hid = Instant::now()
                            .checked_sub(Duration::from_secs_f64(idle))
                            .unwrap_or(*epoch);
                        if last_hid > *busy_until && last_hid > *last_human {
                            *last_human = last_hid;
                        }
                        Ok(json!({"status": "ok", "seconds": last_human.elapsed().as_secs_f64()}))
                    }
                    Some(other) => Err(format!("unknown broker op {other}")),
                    None => {
                        if INPUT_CMDS.contains(&v["cmd"].as_str().unwrap_or("")) {
                            let n = v["text"].as_str().map(|t| t.len()).unwrap_or(0) as f64;
                            *busy_until = (*busy_until)
                                .max(Instant::now() + Duration::from_secs_f64(0.6 + n / 40.0));
                        }
                        link.call(&v)
                    }
                },
            }
        }
    }

    struct Mac {
        board: Option<Board>,
        listed: Vec<mac::Element>,
        map: Option<(f64, f64, f64, f64)>,
        lessons: Lessons,
        last_failed: bool,
        // what appeared after this moment is the agent's own (shell::undo_guard)
        started: f64,
    }

    impl Mac {
        fn board(&mut self) -> Result<&mut Board, String> {
            if self.board.is_none() {
                self.board = Some(Board::open()?);
            }
            Ok(self.board.as_mut().unwrap())
        }
        /// Type through the board and wait for it; stop if another app takes the front (the report is
        /// returned as Some). Inside the app no watch helps - a Save panel loses keys after the last one
        /// was sent (R12) - so the caller reads the field back instead.
        fn type_wait(
            &mut self,
            text: &str,
            enter: bool,
            pid: i32,
        ) -> Result<Option<String>, String> {
            let t0 = self.board()?.call(json!({"broker": "now"}))?["t"]
                .as_f64()
                .unwrap_or(0.0);
            let r = self
                .board()?
                .call(json!({"cmd": "type", "text": text, "enter": enter, "whole": true}))?;
            if r["status"] != "ok" {
                return Err(format!("refused: {}", r["message"]));
            }
            let started = Instant::now();
            while started.elapsed() < Duration::from_secs(60) {
                if mac::front_pid() != Some(pid) {
                    let d = self.board()?.call(json!({"cmd": "type_stop"}))?;
                    let dropped = d["dropped"].as_u64().unwrap_or(0) as usize;
                    let n = text.chars().count().saturating_sub(dropped);
                    return Ok(Some(agent::moved_report(text, n, "another app")));
                }
                let e = self.board()?.call(
                    json!({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 0.05}),
                )?;
                if e["status"] == "ok" {
                    break;
                }
            }
            Ok(None)
        }

        /// shell::quit_guard for the front app: quitting only what this session started.
        fn quit_check(&self, keys_or_menu: &str) -> Option<String> {
            let pid = mac::front_pid()?;
            let name = mac::windows_on_screen()
                .into_iter()
                .find(|w| w.pid == pid)
                .map(|w| w.owner)
                .unwrap_or_else(|| "the front app".into());
            shell::quit_guard(
                keys_or_menu,
                &name,
                shell::process_start(pid as u32),
                self.started,
            )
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
        fn see(&mut self, what: &str, q: &str) -> Result<String, String> {
            let pid = mac::front_pid().ok_or("no window in front")?;
            let app = mac::Element::app(pid);
            match what {
                "front" => {
                    let owner = mac::windows_on_screen()
                        .into_iter()
                        .find(|w| w.pid == pid)
                        .map(|w| w.owner)
                        .unwrap_or_default();
                    let win = app.focused_window();
                    let title = win
                        .as_ref()
                        .and_then(|w| w.string("AXTitle"))
                        .unwrap_or_default();
                    let hint = if win.and_then(|w| w.string("AXIdentifier")).as_deref()
                        == Some("open-panel")
                    {
                        agent::OPEN_PANEL_HINT
                    } else {
                        ""
                    };
                    Ok(format!("app: {owner} | window: \"{title}\"{hint}"))
                }
                "menu" => {
                    let cat: Vec<(String, String)> = mac::menu_catalogue(pid)
                        .into_iter()
                        .map(|(p, k, _)| (p, k))
                        .collect();
                    Ok(agent::menu_search(&cat, &mac::menu_bar_titles(pid), q, 8))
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
            if let Some(why) =
                shell::undo_guard(cmd, self.started, &shell::file_birth, &shell::process_start)
            {
                return Ok(why);
            }
            if shell::home_walk(cmd) {
                return Ok("refused: that walks the whole home folder or disk, which opens macOS privacy prompts only the \
                           owner may answer. Find files by name with mdfind -name NAME (Spotlight, no prompts), or \
                           search a named folder."
                    .into());
            }
            let shown = self.lessons.recall(&format!("zsh mac {cmd}"));
            let r = self.sh_raw(cmd, timeout_s);
            // a system dialog (a permission prompt) holds the focus: nothing can type until the owner answers
            let dialog = mac::snapshot()
                .dialogs
                .first()
                .map(|d| {
                    format!(
                        "\nA macOS dialog opened: \"{d}\". Only the owner may answer it, and keys cannot reach \
                         this computer until it closes: stop and tell the user."
                    )
                })
                .unwrap_or_default();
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
                    t + &hint + &dialog
                } else {
                    format!("{notes}\n{t}{hint}{dialog}")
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

        fn menu(&mut self, path: &str) -> Result<String, String> {
            self.owner_quiet()?;
            let pid = mac::front_pid().ok_or("no app in front")?;
            let want: Vec<String> = path.split('>').map(|w| w.trim().to_lowercase()).collect();
            let hit = mac::menu_catalogue(pid).into_iter().find(|(p, _, _)| {
                let parts: Vec<String> = p.split('>').map(|w| w.trim().to_lowercase()).collect();
                parts.len() >= want.len() && parts[parts.len() - want.len()..] == want[..]
            });
            let Some((p, k, item)) = hit else {
                return Ok(format!(
                    "no menu command \"{path}\" in this app (see menu with q = words)"
                ));
            };
            if let Some(why) = self.quit_check(&p) {
                return Ok(why);
            }
            if !k.is_empty() {
                let r = self.key(&agent::board_combo(&k))?;
                return Ok(r.replacen("ok ", &format!("ok {p} via "), 1));
            }
            let before = mac::snapshot();
            if !item.press() {
                return Ok(format!("could not press \"{p}\""));
            }
            let changed = mac::diff(&before, &mac::settle(&before));
            Ok(format!(
                "ok {p} (pressed through accessibility) · {changed}"
            ))
        }

        fn type_text(&mut self, text: &str, enter: bool) -> Result<String, String> {
            self.owner_quiet()?;
            let before = mac::snapshot();
            let pid = mac::front_pid().ok_or("no app in front")?;
            let focus = || mac::Element::app(pid).element("AXFocusedUIElement");
            let field = |e: &mac::Element| {
                let role = e.role();
                let value = if role == "AXSecureTextField" {
                    None
                } else {
                    e.string("AXValue")
                };
                (role, value, e.selected_range())
            };
            let start = focus();
            let start_state = start.as_ref().map(field);
            let app = mac::windows_on_screen()
                .into_iter()
                .find(|w| w.pid == pid)
                .map(|w| w.owner)
                .unwrap_or_default();
            let key = start.as_ref().map(|e| {
                agent::field_key(
                    &app,
                    e.string("AXIdentifier").as_deref(),
                    &e.role(),
                    e.string("AXDescription").as_deref(),
                )
            });
            let store = agent::reactive_path();
            let calm = agent::calm_path();
            // a field known to act on text as it arrives: one key at a time (R12b: 10/10, fast 2/10)
            let mut paced = !enter
                && key
                    .as_ref()
                    .is_some_and(|k| agent::load_reactive(&store).contains(k));
            let mut first_done = false;
            // a field not met before: one key first, read back (R12d) - safe on the first encounter too
            if let (false, false, Some(k), Some(s0), Some((_, Some(v0), sel)), Some(c0)) = (
                enter,
                paced,
                &key,
                start.as_ref(),
                &start_state,
                text.chars().next(),
            ) {
                if text.chars().count() > 1 && !agent::load_reactive(&calm).contains(k) {
                    if let Some(stop) = self.type_wait(&c0.to_string(), false, pid)? {
                        return Ok(stop);
                    }
                    std::thread::sleep(Duration::from_millis(300));
                    let f = focus();
                    let moved = f.as_ref().is_none_or(|f| !f.same(s0));
                    let (after, after_sel) = f
                        .as_ref()
                        .map(|f| (f.string("AXValue"), f.selected_range()))
                        .unwrap_or((None, None));
                    if agent::probe_reacted(v0, *sel, c0, after.as_deref(), after_sel, moved) {
                        agent::remember_reactive(&store, k);
                        paced = true;
                    } else {
                        agent::remember_reactive(&calm, k);
                    }
                    first_done = true;
                }
            }
            let rest: String = if first_done {
                text.chars().skip(1).collect()
            } else {
                text.to_string()
            };
            if paced {
                for ch in rest.chars() {
                    if let Some(stop) = self.type_wait(&ch.to_string(), false, pid)? {
                        return Ok(stop);
                    }
                    std::thread::sleep(Duration::from_millis(150));
                }
            } else if !rest.is_empty() {
                if let Some(stop) = self.type_wait(&rest, enter, pid)? {
                    return Ok(stop);
                }
            }
            let mut check = String::new();
            // R12: read the field back from the OS; retype a single-line field the app lost keys from.
            if let (false, Some(s0), Some((_, Some(v0), sel))) =
                (enter, start.as_ref(), start_state)
            {
                let expected = agent::expected_after(&v0, text, sel);
                for attempt in 0..=2 {
                    std::thread::sleep(Duration::from_millis(350));
                    let Some(f) = (mac::front_pid() == Some(pid)).then(focus).flatten() else {
                        check = "not checked (the focus left the field)".into();
                        break;
                    };
                    let (role, value, _) = field(&f);
                    let same = f.same(s0);
                    if !same && !(paced && value.as_deref() == Some(text)) {
                        // the app moved our text into another field while it arrived: remembered, typed
                        // slowly from now on; what it did with the part it got is the AI's to check
                        if let Some(k) = &key {
                            agent::remember_reactive(&store, k);
                        }
                        let shown: String = value.unwrap_or_default().chars().take(120).collect();
                        check = format!(
                            "the app reacted while the text arrived and moved it to another field (now {shown:?}); it may \
                             have acted on part of it - check the result, and if it is wrong, cancel and do it again (this \
                             field is typed slowly from now on)"
                        );
                        break;
                    }
                    let want = if same {
                        expected.clone()
                    } else {
                        Some(text.to_string())
                    };
                    if value.is_some() && value == want {
                        let moved = if same {
                            ""
                        } else {
                            " (the app moved it to another field)"
                        };
                        check = if attempt == 0 {
                            format!("checked: the field holds it{moved}")
                        } else {
                            format!("repaired: the app lost characters; retyped {attempt}x, the field now holds it{moved}")
                        };
                        break;
                    }
                    if attempt == 2 || !agent::may_repair(&role) || want.is_none() {
                        let shown: String = value.unwrap_or_default().chars().take(120).collect();
                        check = format!("check failed: the field holds {shown:?}");
                        break;
                    }
                    self.board()?
                        .call(json!({"cmd": "press", "keys": "GUI+A"}))?;
                    if let Some(stop) = self.type_wait(&want.unwrap(), false, pid)? {
                        return Ok(stop);
                    }
                }
            } else if !enter {
                check = "not checked (this field does not show its text)".into();
            }
            let changed = mac::diff(&before, &mac::settle(&before));
            let check = if check.is_empty() {
                String::new()
            } else {
                format!(" · {check}")
            };
            let how = if paced {
                " slowly (this field acts on text as it arrives)"
            } else {
                ""
            };
            Ok(format!(
                "typed {} characters{how}{check} · {changed}",
                text.chars().count()
            ))
        }

        fn key(&mut self, keys: &str) -> Result<String, String> {
            if let Some(why) = self.quit_check(keys) {
                return Ok(why);
            }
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
            // Wait for type_done in short slices, checking between them that the agent's terminal is
            // still in front; if not, stop the typing (no second connection: the link is one port).
            let started = Instant::now();
            let ev = loop {
                if !in_front(number) {
                    let _ = self.board()?.call(json!({"cmd": "type_stop"}));
                    return Err(
                        "something else came to the front while typing; typing was stopped".into(),
                    );
                }
                let e = self.board()?.call(json!({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 0.05}))?;
                if e["status"] == "ok" || started.elapsed() > Duration::from_secs(60) {
                    break e;
                }
            };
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
            started: std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .map(|d| d.as_secs_f64())
                .unwrap_or(0.0),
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
