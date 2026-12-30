//! The AI tab's channel, whole: a phone's socket, the server, the live session, the `--hands` process and a stand-in
//! Claude (examples/fake_ai.rs) - the same programs the app starts, on macOS, Windows and Linux, with no AI.
use serde_json::{json, Value};
use std::io::{BufRead, BufReader};
use std::net::TcpStream;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::time::{Duration, Instant};
use tungstenite::{Message, WebSocket};

struct App {
    child: Child,
    port: u16,
    tn: String,
    tickets: Vec<Value>,
    used: std::cell::Cell<usize>,
    dir: PathBuf,
}

struct Phone {
    ws: WebSocket<TcpStream>,
    events: Vec<Value>,
    at: (u64, u64),
    /// Messages that are not the conversation: `press_go`, `recipes`.
    others: Vec<Value>,
}

fn example(name: &str) -> PathBuf {
    let me = std::env::current_exe().unwrap();
    let file = format!("examples/{name}{}", std::env::consts::EXE_SUFFIX);
    // Beside this test's folder; from cargo 1.101 on, some folders further up.
    me.ancestors()
        .map(|d| d.join(&file))
        .find(|p| p.is_file())
        .unwrap_or_else(|| {
            panic!(
                "{file} is not built above {}: run `cargo test` without --test, or `cargo build --examples` first",
                me.display()
            )
        })
}

fn app(recipe: Option<Value>, front: &str) -> App {
    app_with(recipe, front, &[])
}

/// `tried`: what the stand-in says to each rehearsal of its recipe, in turn.
fn app_with(recipe: Option<Value>, front: &str, tried: &[String]) -> App {
    static N: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
    let n = N.fetch_add(1, std::sync::atomic::Ordering::SeqCst);
    let dir = std::env::temp_dir().join(format!("hidfi-talk-{}-{n}", std::process::id()));
    std::fs::create_dir_all(dir.join("bin")).unwrap();
    std::fs::create_dir_all(dir.join("book")).unwrap();
    let ai = dir
        .join("bin")
        .join(format!("claude{}", std::env::consts::EXE_SUFFIX));
    std::fs::copy(example("fake_ai"), ai).unwrap();
    let path = std::env::var_os("PATH").unwrap_or_default();
    let path = std::env::join_paths(
        [dir.join("bin")]
            .into_iter()
            .chain(std::env::split_paths(&path)),
    )
    .unwrap();
    let mut c = Command::new(example("serve"));
    c.args(["320", "180", "5"])
        .env("PATH", path)
        .env("HIDFI_RECIPES", dir.join("book"))
        .env("HIDFI_FRONT", front)
        .env("FAKE_TRIED", json!(tried).to_string())
        .env("FAKE_TOLD", dir.join("told"))
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::null());
    if let Some(r) = recipe {
        c.env("FAKE_RECIPE", r.to_string());
    }
    let mut child = c.spawn().unwrap();
    let mut l = String::new();
    BufReader::new(child.stdout.take().unwrap())
        .read_line(&mut l)
        .unwrap();
    let v: Value = serde_json::from_str(&l).expect("serve says where it is");
    App {
        child,
        port: v["port"].as_u64().unwrap() as u16,
        tn: v["tn"].as_str().unwrap().into(),
        tickets: v["tickets"].as_array().unwrap().clone(),
        used: 0.into(),
        dir,
    }
}

impl Drop for App {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
        let _ = std::fs::remove_dir_all(&self.dir);
    }
}

impl App {
    fn phone(&self, first: Value) -> Phone {
        let t = &self.tickets[self.used.replace(self.used.get() + 1)];
        let s = TcpStream::connect(("127.0.0.1", self.port)).unwrap();
        s.set_read_timeout(Some(Duration::from_secs(40))).unwrap();
        let (ws, _) =
            tungstenite::client::client(format!("ws://127.0.0.1:{}/", self.port), s).unwrap();
        let mut p = Phone {
            ws,
            events: vec![],
            at: (0, 0),
            others: vec![],
        };
        p.say(json!({"t": "hello", "tn": self.tn, "vn": t["vn"], "ticket": t["ticket"]}));
        let got = p.read();
        assert_eq!(got["t"], "ready", "{got}");
        p.say(first);
        p
    }
    fn task(&self, request: &str) -> Phone {
        self.phone(json!({"t": "task", "request": request}))
    }
    fn file(&self, name: &str) -> String {
        self.dir.join(name).to_string_lossy().replace('\\', "/")
    }
}

impl Phone {
    fn say(&mut self, m: Value) {
        self.ws.send(Message::text(m.to_string())).unwrap();
    }
    fn read(&mut self) -> Value {
        loop {
            if let Message::Text(t) = self.ws.read().expect("the line is up") {
                return serde_json::from_str(&t).unwrap();
            }
        }
    }
    /// Until one of these happens; it.
    fn until(&mut self, kinds: &[&str]) -> Value {
        let end = Instant::now() + Duration::from_secs(60);
        loop {
            assert!(
                Instant::now() < end,
                "none of {kinds:?} in {:#?}",
                self.events
            );
            let m = self.read();
            if m["t"] != "task" {
                self.others.push(m);
                continue;
            }
            if m["none"] == true {
                return m;
            }
            self.at = (m["conv"].as_u64().unwrap(), m["upto"].as_u64().unwrap());
            let new = m["events"].as_array().unwrap().clone();
            self.events.extend(new.iter().cloned());
            if let Some(e) = new
                .into_iter()
                .find(|e| kinds.contains(&e["t"].as_str().unwrap_or("")))
            {
                return e;
            }
        }
    }
    fn said(&mut self) -> String {
        let e = self.until(&["said", "ended", "need_allow", "need_answer"]);
        assert_eq!(e["t"], "said", "{e}");
        e["text"].as_str().unwrap().into()
    }
    /// The next message that is not the conversation.
    fn other(&mut self, t: &str) -> Value {
        loop {
            if let Some(i) = self.others.iter().position(|m| m["t"] == t) {
                return self.others.remove(i);
            }
            let m = self.read();
            assert_ne!(m["t"], "error", "{m}");
            if m["t"] == "task" {
                self.events
                    .extend(m["events"].as_array().cloned().unwrap_or_default());
            } else {
                self.others.push(m);
            }
        }
    }
    fn allow(&mut self, yes: bool) -> Value {
        let e = self.until(&["need_allow", "said", "ended"]);
        assert_eq!(e["t"], "need_allow", "{e}");
        self.say(json!({"t": "allow", "id": e["id"], "yes": yes}));
        e
    }
}

/// Counts, with one blank; the same words in every shell.
fn greet() -> Value {
    let v = if cfg!(windows) { "$env:WHO" } else { "$WHO" };
    json!({"name": "Greet somebody", "says": ["say hello to World"],
        "params": [{"name": "WHO", "ask": "Who?", "default": "World"}],
        "steps": [{"why": "greet", "run": format!("echo \"hello {v}\"")}]})
}

#[test]
fn a_request_its_steps_its_answer_and_more_of_the_same_conversation() {
    let a = app(None, "Notes");
    let mut p = a.task("run echo one");
    assert!(p.said().contains("one"));
    let kinds: Vec<&str> = p.events.iter().filter_map(|e| e["t"].as_str()).collect();
    assert_eq!(kinds, ["asked_for", "step", "step_done", "said"]);
    p.say(json!({"t": "more", "text": "run echo two"}));
    assert!(p.said().contains("two"));
    assert_eq!(p.events.iter().filter(|e| e["t"] == "asked_for").count(), 2);
}

#[test]
fn every_hand_is_offered_and_an_unknown_method_is_an_error_as_mcp_says() {
    let a = app(None, "Notes");
    let mut p = a.task("tools\nmethod nonsense/call\nmethod ping\nnothing x");
    let s = p.said();
    for t in ["run", "ask", "press", "see"] {
        assert!(s.contains(&format!("\"name\":\"{t}\"")), "{t} in {s}");
    }
    assert!(!s.contains("\"recall\""), "nothing is remembered yet");
    assert!(s.contains("-32601"), "{s}");
    assert!(s.contains("no such tool"), "{s}");
}

#[test]
fn a_change_needs_one_yes_a_delete_each_time_and_no_means_no() {
    let a = app(None, "Notes");
    let (d, e) = (a.file("made"), a.file("also"));
    let mut p = a.task(&format!(
        "run mkdir {d}\nrun mkdir {e}\nrun rmdir {d}\nrun rmdir {e}"
    ));
    let q = p.allow(true);
    assert_eq!(
        (q["once"].as_bool(), q["what"].as_str()),
        (Some(false), Some("run"))
    );
    let q = p.allow(true);
    assert!(
        q["once"] == true && q["command"].as_str().unwrap().contains("rmdir"),
        "{q}"
    );
    assert!(
        Path::new(&d).exists() && Path::new(&e).exists(),
        "the second mkdir was covered, nothing deleted before the yes"
    );
    p.allow(false);
    assert!(p.said().contains("said no"));
    assert!(!Path::new(&d).exists() && Path::new(&e).exists());
}

#[test]
fn what_is_never_done_is_refused_without_asking() {
    let a = app(None, "Notes");
    let c = if cfg!(windows) {
        "Format-Volume -DriveLetter Q"
    } else {
        "mkfs /dev/nothing"
    };
    assert!(a
        .task(&format!("run {c}"))
        .said()
        .contains("HID-Fi never does this"));
}

#[test]
fn a_question_reaches_the_phone_and_the_answer_the_ai() {
    let a = app(None, "Notes");
    let mut p = a.task("ask Which one?");
    let q = p.until(&["need_answer"]);
    assert_eq!(
        (&q["question"], &q["choices"]),
        (&json!("Which one?"), &json!(["a", "b"]))
    );
    p.say(json!({"t": "answer", "id": 9999, "text": "to nothing"})); // an old card on another phone
    p.say(json!({"t": "answer", "id": q["id"], "text": "the blue one"}));
    assert!(p.said().contains("the blue one"));
}

#[test]
fn a_phone_that_comes_back_gets_all_of_it_or_only_what_it_missed() {
    let a = app(None, "Notes");
    let mut p = a.task("run echo one\nask Go on?");
    let q = p.until(&["need_answer"]);
    let (conv, upto) = p.at;
    drop(p);
    let mut b = a.phone(json!({"t": "task_since", "conv": 0, "from": 0}));
    b.until(&["need_answer"]);
    assert_eq!(b.events[0]["t"], "asked_for");
    assert_eq!(b.events.len() as u64, upto);
    b.say(json!({"t": "answer", "id": q["id"], "text": "yes"}));
    b.said();
    let mut c = a.phone(json!({"t": "task_since", "conv": conv, "from": upto}));
    c.until(&["said"]);
    assert!(
        c.events.iter().all(|e| e["t"] != "asked_for"),
        "only what was missed: {:?}",
        c.events
    );
}

#[test]
fn two_phones_see_the_same_and_either_can_answer() {
    let a = app(None, "Notes");
    let mut p = a.task("ask Go on?");
    let q = p.until(&["need_answer"]);
    let mut b = a.phone(json!({"t": "task_since"}));
    b.until(&["need_answer"]);
    b.say(json!({"t": "answer", "id": q["id"], "text": "from b"}));
    assert!(p.said().contains("from b"));
    assert!(b.said().contains("from b"));
}

#[test]
fn nothing_to_come_back_to_is_said() {
    let a = app(None, "Notes");
    let mut p = a.phone(json!({"t": "task_since", "conv": 3, "from": 8}));
    assert_eq!(p.until(&[])["none"], true);
}

#[test]
fn stop_ends_the_running_command_at_once() {
    let a = app(None, "Notes");
    let c = if cfg!(windows) {
        "Start-Sleep 60"
    } else {
        "sleep 60"
    };
    let mut p = a.task(&format!("run {c}\nrun mkdir {}", a.file("late")));
    p.until(&["step"]);
    let t = Instant::now();
    p.say(json!({"t": "stop"}));
    let e = p.until(&["ended"]);
    assert_eq!(e["reason"], "stopped");
    assert!(t.elapsed() < Duration::from_secs(8), "{:?}", t.elapsed());
    std::thread::sleep(Duration::from_millis(500));
    assert!(!Path::new(&a.file("late")).exists());
}

#[test]
fn a_new_request_ends_the_one_before() {
    let a = app(None, "Notes");
    let mut p = a.task("ask Still there?");
    p.until(&["need_answer"]);
    let first = p.at.0;
    let mut b = a.task("run echo new");
    assert!(b.said().contains("new"));
    assert_ne!(b.at.0, first);
}

#[test]
fn an_ai_that_is_not_signed_in_is_said_as_that() {
    let a = app(None, "Notes");
    let e = a.task("die").until(&["ended", "said"]);
    assert_eq!(e["reason"], "not_signed_in", "{e}");
}

#[test]
fn a_task_is_remembered_kept_changed_run_meant_and_forgotten() {
    let a = app(Some(greet()), "Notes");
    let mut p = a.task("run echo x");
    p.said();
    p.say(json!({"t": "remember"}));
    let r = p.until(&["recipe"])["recipe"].clone();
    assert_eq!(r["params"][0]["default"], "World", "{r}");
    p.say(json!({"t": "recipe_save", "recipe": r}));
    let kept = p.other("recipes");
    let id = kept["saved"].as_str().expect("kept").to_string();
    // Said in the conversation too: a page loaded again, or a second phone, does not offer to keep it once more.
    let told = p.events.iter().find(|e| e["t"] == "kept").cloned();
    let k = told.unwrap_or_else(|| p.until(&["kept"]));
    assert_eq!(
        (&k["id"], &k["updated"]),
        (&json!(id), &json!(false)),
        "{k}"
    );
    let mut other = a.phone(json!({"t": "task_since", "conv": 0, "from": 0}));
    assert_eq!(other.until(&["kept"])["id"], json!(id));

    // Each hangs up when it is done: the app has room for six at a time, and a slow machine needs a moment to notice that one has gone. With five
    // still on the line, two short questions behind each other were one too many, now and then ("busy", on GitHub's machines, 2026-12-30).
    drop((p, other));

    // On its own socket, as the list in the tab is read.
    let list = a.phone(json!({"t": "recipes"})).other("recipes");
    assert_eq!(
        (
            list["list"][0]["name"].as_str(),
            list["list"][0]["asks"].as_bool()
        ),
        (Some("Greet somebody"), Some(false))
    );

    let mut q = a.phone(
        json!({"t": "recipe_run", "id": id, "values": {"WHO": "Mars; echo no", "PATH": "/x"}}),
    );
    assert_eq!(
        q.said().trim(),
        "hello Mars; echo no",
        "a value is a value, the result the answer"
    );
    assert!(
        q.events[0]["mine"] == true && q.events[0]["text"] == "Greet somebody: Mars; echo no",
        "{}",
        q.events[0]
    );

    drop(q);

    // Words: which one is meant (nothing runs), and asked as a request (it runs).
    let m = a
        .phone(json!({"t": "recipe_meant", "text": "please say hello to Venus"}))
        .other("recipes");
    assert_eq!(m["meant"], json!({"id": id, "values": {"WHO": "Venus"}}));
    let m = a
        .phone(json!({"t": "recipe_meant", "text": "never say hello to Venus"}))
        .other("recipes");
    assert!(m["meant"].is_null(), "{m}");
    let mut q = a.task("say hello to Venus");
    assert_eq!(q.said().trim(), "hello Venus");
    drop(q);
    let mut q = a.phone(json!({"t": "task", "request": "say hello to Venus", "fresh": true}));
    assert!(
        q.said().contains("no such tool"),
        "the AI had it, not the remembered task"
    );
    drop(q);

    // Changed: the same one, under a new name; and it is there after a restart of the app (the file).
    let mut n = list["list"][0].clone();
    n["name"] = json!("Say hi");
    let c = a
        .phone(json!({"t": "recipe_save", "recipe": n}))
        .other("recipes");
    assert_eq!(
        (c["list"].as_array().unwrap().len(), &c["list"][0]["name"]),
        (1, &json!("Say hi"))
    );
    assert!(
        std::fs::read_to_string(a.dir.join("book").join("recipes.json"))
            .unwrap()
            .contains("Say hi")
    );

    let f = a
        .phone(json!({"t": "recipe_forget", "id": id}))
        .other("recipes");
    assert_eq!(f["list"], json!([]));
    let gone = a
        .phone(json!({"t": "recipe_run", "id": id, "values": {}}))
        .other("recipes");
    assert_eq!(gone["list"], json!([]), "running what is gone runs nothing");
}

#[test]
fn a_recipe_with_what_hid_fi_never_does_is_not_kept() {
    let a = app(None, "Notes");
    let mut r = greet();
    r["steps"][0]["run"] = json!(if cfg!(windows) {
        "Format-Volume -DriveLetter Q"
    } else {
        "mkfs /dev/nothing"
    });
    let m = a
        .phone(json!({"t": "recipe_save", "recipe": r}))
        .other("recipes");
    assert!(
        m["saved"].is_null() && m["error"].as_str().is_some_and(|e| !e.is_empty()),
        "{m}"
    );
    assert_eq!(m["list"], json!([]));
}

#[test]
fn what_cannot_be_repeated_says_why() {
    let a = app(None, "Notes");
    let mut p = a.task("run echo x");
    p.said();
    p.say(json!({"t": "remember"}));
    let e = p.until(&["recipe"]);
    assert!(
        e["recipe"].is_null() && e["problem"] == "nothing to repeat",
        "{e}"
    );
}

#[test]
fn claude_uses_a_remembered_task_through_the_hands() {
    let a = app(None, "Notes");
    let m = a
        .phone(json!({"t": "recipe_save", "recipe": greet()}))
        .other("recipes");
    let mut p = a.task(&format!(
        "tools\nrecall {{\"id\":\"{}\",\"values\":{{\"WHO\":\"Pluto\"}}}}",
        m["saved"].as_str().unwrap()
    ));
    let s = p.said();
    assert!(s.contains("\"recall\"") && s.contains("hello Pluto"), "{s}");
}

#[test]
fn keys_go_to_the_first_phone_that_takes_them_and_to_no_other() {
    let a = app(None, "Spotify");
    let mut p =
        a.task(r#"press {"do":[{"text":"lofi"},{"keys":"ENTER"}],"app":"Spotify","why":"search"}"#);
    let q = p.allow(true);
    assert_eq!(
        (q["what"].as_str(), q["once"].as_bool()),
        (Some("press"), Some(true))
    );
    assert_eq!(q["command"], "type \"lofi\"\npress ENTER\nin Spotify");
    let id = p.until(&["press"])["id"].clone();
    let mut b = a.phone(json!({"t": "task_since"}));
    b.until(&["press"]); // told all of it, the pressing too
    p.say(json!({"t": "press_take", "id": id}));
    assert_eq!(
        p.other("press_go")["do"],
        json!([{"text": "lofi"}, {"keys": "ENTER"}])
    );
    b.say(json!({"t": "press_take", "id": id}));
    p.say(json!({"t": "pressed", "id": id, "ok": true}));
    assert!(p.said().contains("Pressed in Spotify"));
    b.until(&["said"]);
    assert!(
        b.others.is_empty(),
        "the second phone got nothing: {:?}",
        b.others
    );
}

#[test]
fn keys_for_an_app_that_is_not_in_front_are_not_even_asked_about() {
    let a = app(None, "Terminal");
    let mut p = a.task(r#"press {"do":[{"text":"lofi"}],"app":"Spotify","why":"search"}"#);
    assert!(p.said().contains("Terminal is in front, not Spotify"));
}

#[test]
fn the_screen_is_a_picture_after_a_yes_and_words_after_a_no() {
    let a = app(None, "Notes");
    let mut p = a.task("see {\"why\":\"look\"}");
    assert_eq!(p.allow(false)["what"], "see");
    assert!(p.said().contains("the person said no"));
    p.say(json!({"t": "more", "text": "see {\"why\":\"look\"}"}));
    p.allow(true);
    let s = p.said();
    assert!(s.contains("IMAGE /9j/") && s.contains("1366x768"), "{s}");
}

#[test]
fn nonsense_from_a_phone_changes_nothing() {
    let a = app(None, "Notes");
    let mut p = a.task("ask Go on?");
    let q = p.until(&["need_answer"]);
    for m in [
        json!({"t": "allow"}),
        json!({"t": "pressed", "id": -1}),
        json!({"t": "zzz"}),
        json!([1]),
        json!({"t": "press_take", "id": 77}),
        json!({"t": "allow", "id": q["id"], "yes": "maybe"}),
        json!({"t": "recipe_save", "recipe": {"name": 5}}),
    ] {
        p.say(m);
    }
    p.ws.send(Message::text("not json at all")).unwrap();
    p.say(json!({"t": "answer", "id": q["id"], "text": "still here"}));
    assert!(p.said().contains("still here"));
}

#[test]
fn a_stranger_without_a_ticket_gets_nothing() {
    let a = app(None, "Notes");
    for hello in [
        json!({"t": "hello", "tn": a.tn, "vn": "00", "ticket": "00"}),
        json!({"t": "task", "request": "run echo x"}),
    ] {
        let s = TcpStream::connect(("127.0.0.1", a.port)).unwrap();
        s.set_read_timeout(Some(Duration::from_secs(20))).unwrap();
        let (mut ws, _) =
            tungstenite::client::client(format!("ws://127.0.0.1:{}/", a.port), s).unwrap();
        ws.send(Message::text(hello.to_string())).unwrap();
        let _ = ws.send(Message::text(
            json!({"t": "task", "request": "run echo x"}).to_string(),
        ));
        while let Ok(m) = ws.read() {
            if let Message::Text(t) = m {
                let v: Value = serde_json::from_str(&t).unwrap();
                assert!(v["t"] != "ready" && v["t"] != "task", "{v}");
            }
        }
    }
}

#[test]
fn a_remembered_task_is_extended_and_the_ai_knows_all_its_steps() {
    let a = app(Some(greet()), "Notes");
    let m = a
        .phone(json!({"t": "recipe_save", "recipe": greet()}))
        .other("recipes");
    let id = m["saved"].as_str().unwrap();
    let mut p = a.phone(json!({"t": "recipe_change", "id": id, "text": "run echo 'and more'"}));
    assert!(p.said().contains("and more"));
    let first = &p.events[0];
    assert_eq!(
        (
            &first["from"]["id"],
            &first["from"]["name"],
            &first["change"]
        ),
        (&json!(id), &json!("Greet somebody"), &json!(true))
    );
    assert_eq!(
        first["text"], "run echo 'and more'",
        "the person's words only"
    );

    // After a run, "more" reaches an AI that is told the steps; `echo_request` shows what it was given.
    let mut p = a.phone(json!({"t": "recipe_run", "id": id, "values": {"WHO": "Mars"}}));
    p.said();
    assert_eq!(p.events[0]["from"]["id"], json!(id));
    p.say(json!({"t": "more", "text": "echo_request"}));
    let s = p.said();
    assert!(
        s.contains("greet") && s.contains("hello") && s.contains("Mars"),
        "{s}"
    );

    for bad in [
        json!({"t": "recipe_change", "id": "nope", "text": "x"}),
        json!({"t": "recipe_change", "id": id, "text": " "}),
    ] {
        assert_eq!(
            a.phone(bad).other("recipes")["list"]
                .as_array()
                .unwrap()
                .len(),
            1,
            "nothing starts"
        );
    }
}

#[test]
fn a_request_that_is_too_long_says_so() {
    let a = app(None, "Notes");
    let e = a
        .task(&format!("run echo {}", "x".repeat(5000)))
        .until(&["ended", "said"]);
    assert_eq!(e["reason"], "too_long", "{e}");
}

/// Asks, remembers; the `recipe` event.
fn learned(a: &App) -> Value {
    let mut p = a.task("run echo x");
    p.said();
    p.say(json!({"t": "remember"}));
    p.until(&["recipe"])
}

#[test]
fn a_task_is_rehearsed_without_the_ai_before_the_person_sees_it() {
    let a = app(Some(greet()), "Notes");
    assert_eq!(learned(&a)["recipe"]["name"], "Greet somebody");
    let told = std::fs::read_to_string(a.dir.join("told")).expect("it was rehearsed");
    assert!(
        told.contains("greet: worked, printed: hello World"),
        "{told}"
    );
}

#[test]
fn a_rehearsal_that_finds_something_else_is_corrected_first() {
    let mut better = greet();
    better["name"] = json!("Greet the right one");
    let a = app_with(Some(greet()), "Notes", &[better.to_string()]);
    assert_eq!(learned(&a)["recipe"]["name"], "Greet the right one");
}

#[test]
fn what_never_comes_out_the_same_is_not_offered() {
    let again = vec![greet().to_string(); 9];
    let e = learned(&app_with(Some(greet()), "Notes", &again));
    assert!(
        e["recipe"].is_null()
            && e["problem"]
                .as_str()
                .unwrap()
                .contains("did not come out the same"),
        "{e}"
    );
    let e = learned(&app_with(
        Some(greet()),
        "Notes",
        &[r#"{"no":"the order changes each time"}"#.into()],
    ));
    assert_eq!(e["problem"], "the order changes each time");
}

#[test]
fn a_rehearsal_only_looks_and_says_when_a_check_fails() {
    let probe = std::env::temp_dir().join(format!("hidfi-rehearsal-{}", std::process::id()));
    let f = probe.to_string_lossy().replace('\\', "/");
    let _ = std::fs::remove_dir(&probe);
    let mut r = greet();
    r["steps"]
        .as_array_mut()
        .unwrap()
        .push(json!({"why": "make it", "run": format!("mkdir {f}")}));
    let a = app(Some(r), "Notes");
    learned(&a);
    let told = std::fs::read_to_string(a.dir.join("told")).unwrap();
    assert!(
        told.contains("make it: not tried") && !probe.exists(),
        "{told}"
    );

    let mut r = greet();
    r["steps"][0]["check"] = json!(if cfg!(windows) { "exit 1" } else { "false" });
    let a = app(Some(r), "Notes");
    learned(&a);
    assert!(std::fs::read_to_string(a.dir.join("told"))
        .unwrap()
        .contains("greet: FAILED its check"));
}

#[test]
fn a_task_that_only_changes_is_offered_without_a_rehearsal() {
    let mut r = greet();
    r["steps"][0]["run"] = json!("mkdir never-made-here");
    let a = app(Some(r), "Notes");
    assert_eq!(learned(&a)["recipe"]["name"], "Greet somebody");
    assert!(!a.dir.join("told").exists());
}

#[test]
fn a_slip_in_what_the_ai_wrote_goes_back_to_the_ai_not_to_the_person() {
    let mut slip = greet();
    slip["steps"][0]["check"] = json!("mkdir x"); // a check may only look
    let a = app_with(Some(slip.clone()), "Notes", &[greet().to_string()]);
    assert_eq!(learned(&a)["recipe"]["name"], "Greet somebody");
    let again = vec![slip.to_string(); 9];
    let e = learned(&app_with(Some(slip), "Notes", &again));
    assert!(
        e["problem"]
            .as_str()
            .unwrap()
            .contains("a check may only look"),
        "{e}"
    );
}

/// A lookup that finds another thing each time it is made.
fn shuffled() -> Value {
    let (look, say) = if cfg!(windows) {
        ("Get-Random", "echo \"got $env:ID for $env:WHO\"")
    } else {
        ("echo $RANDOM$RANDOM$RANDOM", "echo \"got $ID for $WHO\"")
    };
    json!({"name": "Find it", "says": [], "params": [{"name": "WHO", "ask": "Who?", "default": "World"}],
        "steps": [{"why": "who it is", "run": look, "save": "ID", "same": true}, {"why": "say it", "run": say}]})
}

#[test]
fn what_never_changes_is_looked_up_once_and_only_for_the_same_blanks() {
    let a = app(Some(shuffled()), "Notes");
    let r = learned(&a)["recipe"].clone();
    let id = r["steps"][0]["found"]
        .as_str()
        .expect("kept from the rehearsal")
        .to_string();
    assert_eq!(r["steps"][0]["found_for"], json!({"WHO": "World"}));
    let m = a
        .phone(json!({"t": "recipe_save", "recipe": r}))
        .other("recipes");
    let run = |who: &str| {
        a.phone(json!({"t": "recipe_run", "id": m["saved"], "values": {"WHO": who}}))
            .said()
    };
    assert_eq!(run("World").trim(), format!("got {id} for World"));
    assert_eq!(run("World").trim(), format!("got {id} for World"));
    assert!(!run("Mars").contains(&id), "another blank is looked up");

    // Changed usual values: what was found for the old ones does not count.
    let mut n = m["list"][0].clone();
    n["params"][0]["default"] = json!("Venus");
    a.phone(json!({"t": "recipe_save", "recipe": n}))
        .other("recipes");
    assert!(!a
        .phone(json!({"t": "recipe_run", "id": m["saved"], "values": {}}))
        .said()
        .contains(&id));
}

#[test]
fn what_comes_out_differently_on_a_second_try_is_told_to_the_ai() {
    let a = app(Some(shuffled()), "Notes");
    learned(&a);
    let told = std::fs::read_to_string(a.dir.join("told")).unwrap();
    assert!(
        told.contains("On a second try step 1 printed something else"),
        "{told}"
    );
    let a = app(Some(greet()), "Notes");
    learned(&a);
    assert!(!std::fs::read_to_string(a.dir.join("told"))
        .unwrap()
        .contains("On a second try"));
}

#[test]
fn the_ai_cannot_claim_what_was_found() {
    let mut r = shuffled();
    r["steps"][0]["same"] = json!(false);
    r["steps"][0]["found"] = json!("a lie");
    r["steps"][0]["found_for"] = json!({"WHO": "World"});
    let r = learned(&app(Some(r), "Notes"))["recipe"].clone();
    assert!(r["steps"][0]["found"].is_null(), "{r}");
}

// ---- the door for other AI apps (src/door.rs) ------------------------------------------------------------------------

/// Another AI app: starts `--mcp` as Cursor or Claude Desktop does, and speaks MCP with it.
struct Guest {
    child: Child,
    lines: std::sync::mpsc::Receiver<Value>,
    n: u64,
    /// What its person says to an elicitation; None: it has said that it cannot ask.
    says: Option<Value>,
    asked: Vec<String>,
    /// The ids of what it was asked: MCP wants a new one each time.
    ids: Vec<Value>,
}

impl App {
    fn door(&self, open: bool) {
        let (f, there) = (
            self.dir.join("book").join("door"),
            self.dir.join("book").join("door.json"),
        );
        if open {
            std::fs::write(&f, "").unwrap();
        } else {
            let _ = std::fs::remove_file(&f);
        }
        let end = Instant::now() + Duration::from_secs(10);
        while there.exists() != open {
            assert!(Instant::now() < end, "the door does not move");
            std::thread::sleep(Duration::from_millis(20));
        }
    }
    fn guest(&self, name: &str, says: Option<Value>) -> Guest {
        let mut child = Command::new(example("serve"))
            .arg("--mcp")
            .arg(self.dir.join("book"))
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .spawn()
            .unwrap();
        let out = child.stdout.take().unwrap();
        let (tx, lines) = std::sync::mpsc::channel();
        std::thread::spawn(move || {
            for l in BufReader::new(out).lines().map_while(Result::ok) {
                let _ = tx.send(serde_json::from_str(&l).expect("only JSON on stdout"));
            }
        });
        let mut g = Guest {
            child,
            lines,
            n: 0,
            says,
            asked: vec![],
            ids: vec![],
        };
        let can = if g.says.is_some() {
            json!({"elicitation": {}})
        } else {
            json!({})
        };
        let i = g.ask("initialize", json!({"protocolVersion": "2025-06-18", "capabilities": can, "clientInfo": {"name": name, "version": "1"}}));
        assert_eq!(i["result"]["protocolVersion"], "2025-06-18");
        g.send(json!({"jsonrpc": "2.0", "method": "notifications/initialized"}));
        g
    }
}

impl Guest {
    fn send(&mut self, v: Value) {
        use std::io::Write;
        writeln!(self.child.stdin.as_mut().unwrap(), "{v}").unwrap();
    }
    fn start(&mut self, method: &str, params: Value) -> u64 {
        self.n += 1;
        self.send(json!({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params}));
        self.n
    }
    fn answer(&mut self, id: u64) -> Value {
        loop {
            let v = self
                .lines
                .recv_timeout(Duration::from_secs(60))
                .expect("an answer");
            if v["method"] == "elicitation/create" {
                self.asked
                    .push(v["params"]["message"].as_str().unwrap().into());
                assert!(!self.ids.contains(&v["id"]), "{v}");
                self.ids.push(v["id"].clone());
                let r = self.says.clone().expect("it said that it cannot ask");
                // An answer to something else first: nobody's yes to this.
                self.send(json!({"jsonrpc": "2.0", "id": "hidfi-0", "result": yes()}));
                self.send(json!({"jsonrpc": "2.0", "id": v["id"], "result": r}));
                continue;
            }
            assert_eq!(v["id"], id, "{v}");
            return v;
        }
    }
    fn ask(&mut self, method: &str, params: Value) -> Value {
        let id = self.start(method, params);
        self.answer(id)
    }
    fn begin(&mut self, name: &str, args: Value) -> u64 {
        self.start("tools/call", json!({"name": name, "arguments": args}))
    }
    fn text(v: &Value) -> String {
        v["result"]["content"][0]["text"]
            .as_str()
            .unwrap_or_default()
            .into()
    }
    fn run(&mut self, command: &str) -> String {
        let id = self.begin("run", json!({"command": command, "why": "to see"}));
        Guest::text(&self.answer(id))
    }
}

impl Drop for Guest {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

fn yes() -> Option<Value> {
    Some(json!({"action": "accept", "content": {"allow": true}}))
}

#[test]
fn another_ai_app_gets_nothing_until_the_door_is_open_and_nothing_after_it_is_shut() {
    let a = app(None, "Notes");
    let mut g = a.guest("Cursor", None);
    let id = g.begin("run", json!({"command": "echo hi", "why": "x"}));
    let v = g.answer(id);
    assert!(
        v["result"]["isError"] == true && Guest::text(&v).contains("switch on"),
        "{v}"
    );
    a.door(true);
    assert!(
        g.run("echo hi").contains("hi"),
        "the same app, no restart needed"
    );
    a.door(false);
    assert!(g.run("echo hi").contains("switch on"));
    a.door(true);
    assert!(g.run("echo again").contains("again"));
}

#[test]
fn its_tools_are_hid_fis_without_asking_and_with_what_is_remembered() {
    let a = app(None, "Notes");
    let names = |g: &mut Guest| -> Vec<String> {
        let t = g.ask("tools/list", json!({}));
        t["result"]["tools"]
            .as_array()
            .unwrap()
            .iter()
            .map(|x| x["name"].as_str().unwrap().to_string())
            .collect()
    };
    let mut g = a.guest("Cursor", None);
    assert_eq!(names(&mut g), ["run", "press", "see"]);
    assert_eq!(g.ask("ping", json!({}))["result"], json!({}));
    assert_eq!(g.ask("resources/list", json!({}))["error"]["code"], -32601);
    assert_eq!(
        g.ask("ping", json!({}))["result"],
        json!({}),
        "and goes on after it"
    );
    let m = a
        .phone(json!({"t": "recipe_save", "recipe": greet()}))
        .other("recipes");
    a.door(true);
    let mut g = a.guest("Cursor", None);
    let t = g.ask("tools/list", json!({}));
    for x in t["result"]["tools"].as_array().unwrap() {
        assert_eq!(
            x["description"]
                .as_str()
                .unwrap()
                .contains("Greet somebody"),
            x["name"] == "recall",
            "{x}"
        );
    }
    let id = g.begin(
        "recall",
        json!({"id": m["saved"], "values": {"WHO": "Pluto"}}),
    );
    assert!(Guest::text(&g.answer(id)).contains("hello Pluto"));
}

#[test]
fn it_is_shown_by_its_name_and_the_dashboard_that_looks_is_asked() {
    let a = app(None, "Notes");
    a.door(true);
    let mut g = a.guest("Cursor", yes());
    g.run("echo first");
    let mut p = a.phone(json!({"t": "task_since"}));
    p.until(&["step_done"]);
    assert_eq!(
        (p.events[0]["by"].as_str(), p.events[0]["text"].as_str()),
        (Some("Cursor"), Some("Cursor is using this computer"))
    );
    let d = a.file("made");
    let id = g.begin("run", json!({"command": format!("mkdir {d}"), "why": "x"}));
    p.allow(false);
    assert!(Guest::text(&g.answer(id)).contains("said no") && !Path::new(&d).exists());
    let id = g.begin("run", json!({"command": format!("mkdir {d}"), "why": "x"}));
    p.allow(true);
    g.answer(id);
    assert!(Path::new(&d).exists());
    assert!(g.asked.is_empty(), "not asked twice: {:?}", g.asked);
    drop(g);
    assert_eq!(p.until(&["ended"])["reason"], "left");
}

#[test]
fn with_no_dashboard_the_person_is_asked_in_the_ai_app_itself() {
    let a = app(None, "Notes");
    a.door(true);
    let (d, e) = (a.file("one"), a.file("two"));
    let mut g = a.guest("Cursor", yes());
    g.run(&format!("mkdir {d}"));
    g.run(&format!("mkdir {e}"));
    assert!(Path::new(&d).exists() && Path::new(&e).exists());
    assert_eq!(
        g.asked.len(),
        1,
        "one yes for ordinary changes: {:?}",
        g.asked
    );
    assert!(
        g.asked[0].contains("may it change things until it is done"),
        "{:?}",
        g.asked
    );
    g.run(&format!("rmdir {d}"));
    assert!(
        !Path::new(&d).exists() && g.asked.len() == 2 && g.asked[1].contains("rmdir"),
        "{:?}",
        g.asked
    );
    assert!(g.asked[1].contains("Run it once?"), "{:?}", g.asked);
    g.says = Some(json!({"action": "decline"}));
    let id = g.begin("press", json!({"do": [{"text": "x"}], "why": "x"}));
    assert!(Guest::text(&g.answer(id)).contains("said no"));
    assert!(g.asked[2].contains("press these keys?"), "{:?}", g.asked);
    // (what the AI app answers, is it the person's no)
    for (no, said) in [
        (json!({"action": "decline"}), true),
        (
            json!({"action": "accept", "content": {"allow": false}}),
            true,
        ),
        (
            json!({"action": "decline", "content": {"allow": true}}),
            true,
        ),
        (json!({"action": "cancel"}), false),
        (json!({"action": "accept"}), false),
        (
            json!({"action": "accept", "content": {"allow": "true"}}),
            false,
        ),
        (json!({}), false),
    ] {
        g.says = Some(no.clone());
        let t = g.run(&format!("rmdir {e}"));
        assert!(t.contains("Not run") && Path::new(&e).exists(), "{no}: {t}");
        assert_eq!(t.contains("the person said no"), said, "{no}: {t}");
    }
}

#[test]
fn with_nobody_to_ask_it_may_still_look_but_change_nothing() {
    let a = app(None, "Notes");
    a.door(true);
    let mut g = a.guest("Old AI app", None);
    let d = a.file("never");
    let t = Instant::now();
    let s = g.run(&format!("mkdir {d}"));
    assert!(
        s.contains("Not run") && s.contains("dashboard") && !Path::new(&d).exists(),
        "{s}"
    );
    assert!(t.elapsed() < Duration::from_secs(10), "said at once");
    assert!(g.run("echo fine").contains("fine"));
    let c = if cfg!(windows) {
        "Format-Volume -DriveLetter Q"
    } else {
        "mkfs /dev/nothing"
    };
    assert!(g.run(c).contains("never does this"));
}

#[test]
fn the_persons_stop_ends_its_command_and_keeps_it_away() {
    let a = app(None, "Notes");
    a.door(true);
    let mut g = a.guest("Cursor", yes());
    g.run("echo first");
    let mut p = a.phone(json!({"t": "task_since"}));
    let c = if cfg!(windows) {
        "Start-Sleep 50"
    } else {
        "sleep 50"
    };
    let id = g.begin("run", json!({"command": c, "why": "wait"}));
    // It may come in one message with the step before it.
    let runs = |p: &Phone| {
        p.events
            .iter()
            .any(|e| e["command"].as_str().is_some_and(|c| c.contains("50")))
    };
    while !runs(&p) {
        p.until(&["step"]);
    }
    let t = Instant::now();
    p.say(json!({"t": "stop"}));
    g.answer(id);
    assert!(t.elapsed() < Duration::from_secs(8));
    for _ in 0..2 {
        assert!(g.run("echo more").contains("The person stopped Cursor"));
    }
    // The person themselves goes on as they like.
    assert!(a.task("run echo mine").said().contains("mine"));
}

#[test]
fn it_never_ends_what_the_person_is_doing() {
    let a = app(None, "Notes");
    a.door(true);
    let mut p = a.task("ask Which one?");
    let q = p.until(&["need_answer"]);
    let mut g = a.guest("Cursor", yes());
    assert!(g.run("echo hi").contains("Not now"));
    p.say(json!({"t": "answer", "id": q["id"], "text": "b"}));
    assert!(p.said().contains("answered: b"));
    assert!(g.run("echo hi").contains("hi"), "and then it may");
}

#[test]
fn its_command_ends_when_it_goes_or_the_door_shuts() {
    let probe = |a: &App| a.file("late");
    for shut in [true, false] {
        let a = app(None, "Notes");
        a.door(true);
        let f = probe(&a);
        let mut g = a.guest("Cursor", yes());
        let c = if cfg!(windows) {
            format!("Start-Sleep 4; mkdir {f}")
        } else {
            format!("sleep 4; mkdir {f}")
        };
        g.begin("run", json!({"command": c, "why": "wait"}));
        std::thread::sleep(Duration::from_millis(1500));
        if let Ok(v) = g.lines.try_recv() {
            g.send(json!({"jsonrpc": "2.0", "id": v["id"], "result": yes()})); // the mkdir's question
        }
        std::thread::sleep(Duration::from_millis(700));
        if shut {
            a.door(false);
        } else {
            drop(g);
        }
        std::thread::sleep(Duration::from_secs(5));
        assert!(!Path::new(&f).exists(), "it went on ({shut})");
    }
}

#[test]
fn a_program_without_the_token_gets_nothing_and_the_file_is_for_this_user_only() {
    use std::io::{Read, Write};
    let a = app(None, "Notes");
    a.door(true);
    let f = a.dir.join("book").join("door.json");
    let v: Value = serde_json::from_str(&std::fs::read_to_string(&f).unwrap()).unwrap();
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        assert_eq!(
            std::fs::metadata(&f).unwrap().permissions().mode() & 0o777,
            0o600
        );
    }
    for t in ["", "wrong", "GET / HTTP/1.1"] {
        let mut s = TcpStream::connect(("127.0.0.1", v["port"].as_u64().unwrap() as u16)).unwrap();
        s.set_read_timeout(Some(Duration::from_secs(10))).unwrap();
        let _ = writeln!(s, "{t}\n{{\"client\":\"x\"}}\n{{\"id\":1,\"name\":\"run\",\"args\":{{\"command\":\"echo in\",\"why\":\"x\"}}}}");
        let mut got = String::new();
        let _ = s.read_to_string(&mut got);
        assert_eq!(got, "", "{t:?}");
    }
    let old = v["token"].clone();
    a.door(false);
    a.door(true);
    let v: Value = serde_json::from_str(&std::fs::read_to_string(&f).unwrap()).unwrap();
    assert_ne!(v["token"], old, "a new one each time");
}

/// Harmless, but not to be read for certain: it goes back to the AI before a person has to puzzle it out.
fn puzzle(n: u32) -> String {
    if cfg!(windows) {
        format!("class A{n} {{ }}; echo ok{n}")
    } else {
        format!("echo $(case a in a) echo ok{n};; esac)")
    }
}

#[test]
fn what_cannot_be_read_goes_back_to_the_ai_first_and_then_to_the_person() {
    let a = app(None, "Notes");
    let plain = format!("run {}\nrun echo plain", puzzle(1));
    let mut p = a.task(&plain);
    let s = p.said();
    assert!(s.contains("Write it plainer") && s.contains("plain"), "{s}");
    assert!(
        p.events.iter().all(|e| e["t"] != "need_allow"),
        "nobody was asked"
    );
    assert!(
        !p.events
            .iter()
            .any(|e| e["command"].as_str().is_some_and(|c| c.contains("ok1"))),
        "it never ran"
    );

    // It insists: the person decides. And a new request begins anew.
    p.say(json!({"t": "more", "text": format!("run {}\nrun {}", puzzle(2), puzzle(2))}));
    assert_eq!(p.allow(true)["once"], true, "the same text again");
    assert!(p.said().contains("ok2"));
    p.say(json!({"t": "more", "text": format!("run {}\nrun {}\nrun {}", puzzle(3), puzzle(4), puzzle(5))}));
    assert!(
        p.allow(false)["command"].as_str().unwrap().contains("ok5"),
        "twice, not for ever"
    );
    assert!(p.said().contains("said no"));
}

/// D-55: macOS would hold it for two minutes with a question at the computer. The scripts here only have the word in them.
#[cfg(target_os = "macos")]
#[test]
fn a_script_that_talks_to_another_app_goes_back_first_and_the_phone_says_what_may_happen() {
    let a = app(None, "Notes");
    let script = |n: u8| format!("osascript -e 'return \"no application {n}\"'");
    let ran = |p: &Phone, n: u8| {
        p.events.iter().any(|e| {
            e["command"]
                .as_str()
                .is_some_and(|c| c.contains(&format!("application {n}")))
        })
    };
    let mut p = a.task(&format!("run {}\nrun echo another way", script(1)));
    let s = p.said();
    assert!(s.contains("pmset -g assertions"), "{s}");
    assert!(s.contains("another way"), "{s}");
    assert!(!ran(&p, 1), "it never ran");

    // It is the only way: it runs, nobody is asked, and the phone says why it may take long.
    p.say(json!({"t": "more", "text": format!("run {}\nrun {}", script(2), script(2))}));
    assert!(p.said().contains("no application 2"));
    assert!(ran(&p, 2));
    let step = p
        .events
        .iter()
        .rfind(|e| {
            e["command"]
                .as_str()
                .is_some_and(|c| c.contains("application 2"))
        })
        .unwrap();
    assert!(step["why"].as_str().unwrap().contains("may ask"), "{step}");
    assert!(p.events.iter().all(|e| e["t"] != "need_allow"));
}

/// The same for a task to be remembered: it goes back once, and is kept as it is when there is no other way.
#[cfg(target_os = "macos")]
#[test]
fn a_remembered_step_that_talks_to_another_app_goes_back_once() {
    let mut r = greet();
    r["steps"]
        .as_array_mut()
        .unwrap()
        .push(json!({"why": "ask it", "run": "osascript -e 'return \"no application 3\"'"}));
    let a = app_with(Some(r.clone()), "Notes", &[r.to_string()]);
    let e = learned(&a);
    let told = std::fs::read_to_string(a.dir.join("told")).unwrap();
    assert_eq!(told.matches("talks to another app").count(), 1, "{told}");
    assert_eq!(
        e["recipe"]["steps"].as_array().map(Vec::len),
        r["steps"].as_array().map(Vec::len),
        "{e}"
    );
}

/// The usual way to use what was found. Real runs asked the person for it, 2026-12-24.
#[test]
fn a_filled_in_value_that_may_be_an_option_is_written_unmistakably_before_anybody_is_asked() {
    let a = app(None, "Notes");
    let (open, clear) = if cfg!(windows) {
        (
            "$u = $(echo 9); sort.exe $u",
            "$u = $(echo 9); sort.exe \".\\none$u\"; echo fine",
        )
    } else {
        (
            "U=$(echo 9); echo b | sort $U",
            "U=$(echo 9); echo fine | sort -k \"1,$U\"",
        )
    };
    let mut p = a.task(&format!("run {open}\nrun {clear}"));
    let s = p.said();
    assert!(
        s.contains("Put something fixed in front") && s.contains("fine"),
        "{s}"
    );
    assert!(
        p.events.iter().all(|e| e["t"] != "need_allow"),
        "nobody was asked"
    );
    p.say(json!({"t": "more", "text": format!("run {open}\nrun {open}")}));
    let q = p.allow(false);
    assert!(
        q["reason"]
            .as_str()
            .unwrap()
            .starts_with("what is filled in may be an option"),
        "it insists: the person decides, and reads why: {q}"
    );
    assert!(p.said().contains("said no"));
}

#[test]
fn a_task_with_a_step_that_cannot_be_read_is_written_plainer_before_it_is_kept() {
    let mut r = greet();
    r["steps"]
        .as_array_mut()
        .unwrap()
        .push(json!({"why": "puzzle", "run": puzzle(1)}));
    let a = app_with(Some(r.clone()), "Notes", &[greet().to_string()]);
    assert_eq!(
        learned(&a)["recipe"]["steps"].as_array().unwrap().len(),
        greet()["steps"].as_array().unwrap().len()
    );
    // An AI that cannot do better: kept all the same, and asked about at each run.
    let a = app_with(
        Some(r.clone()),
        "Notes",
        &[r.to_string(), r.to_string(), r.to_string(), "SAME".into()],
    );
    let e = learned(&a);
    assert!(
        e["recipe"]["steps"].is_array() || e["problem"].is_string(),
        "{e}"
    );
}

#[test]
fn a_task_that_really_deletes_is_kept_when_the_ai_leaves_it_so() {
    let mut r = greet();
    r["steps"]
        .as_array_mut()
        .unwrap()
        .push(json!({"why": "clear it", "run": "rmdir never-made-here"}));
    let a = app_with(Some(r.clone()), "Notes", &[r.to_string()]);
    let e = learned(&a);
    assert_eq!(
        e["recipe"]["steps"].as_array().map(Vec::len),
        r["steps"].as_array().map(Vec::len),
        "{e}"
    );
}

#[test]
fn a_guest_that_left_makes_room_for_the_next() {
    let a = app(None, "Notes");
    a.door(true);
    for n in 0..12 {
        let mut g = a.guest("Cursor", None);
        assert!(g.run("echo hi").contains("hi"), "guest {n}");
    }
}

/// Two AI apps at once: the second is told to wait and goes. The first is still inside, so shutting the door ends its command.
#[test]
fn shutting_the_door_ends_a_guests_command_also_after_another_guest_left() {
    let a = app(None, "Notes");
    a.door(true);
    let f = a.file("late");
    let mut g = a.guest("Cursor", yes());
    let c = if cfg!(windows) {
        format!("Start-Sleep 6; mkdir {f}")
    } else {
        format!("sleep 6; mkdir {f}")
    };
    g.begin("run", json!({"command": c, "why": "wait"}));
    let q = g.lines.recv_timeout(Duration::from_secs(20)).unwrap();
    assert_eq!(q["method"], "elicitation/create", "{q}");
    g.send(json!({"jsonrpc": "2.0", "id": q["id"], "result": yes()}));
    let began = Instant::now();
    let mut other = a.guest("Claude Desktop", None);
    assert!(other.run("echo hi").contains("Not now"));
    drop(other);
    std::thread::sleep(Duration::from_secs(1)); // its leaving is noticed
    a.door(false);
    assert!(began.elapsed() < Duration::from_secs(5), "too slow to tell");
    std::thread::sleep(Duration::from_secs(7));
    assert!(!Path::new(&f).exists(), "it went on");
}

#[test]
fn a_guest_going_round_in_circles_is_told_to_stop() {
    let a = app(None, "Notes");
    a.door(true);
    let mut g = a.guest("  ", None);
    for n in 0..40 {
        assert!(g.run("echo hi").contains("hi"), "{n}");
    }
    for _ in 0..2 {
        assert!(g.run("echo hi").contains("too many steps"));
    }
    let mut p = a.phone(json!({"t": "task_since"}));
    p.until(&["step_done"]);
    assert_eq!(p.events[0]["by"], "Another AI app", "one without a name");
}

#[test]
fn a_request_of_the_persons_own_is_not_their_stop_to_the_guest() {
    let a = app(None, "Notes");
    a.door(true);
    let mut g = a.guest("Cursor", yes());
    g.run("echo first");
    assert!(a.task("run echo mine").said().contains("mine"));
    let t = g.run("echo second");
    assert!(t.contains("second"), "{t}");
}

// ---- D-57: letters no key makes, from the phone into the window in front ----

impl App {
    fn typed(&self) -> String {
        std::fs::read_to_string(self.dir.join("book").join("typed")).unwrap_or_default()
    }
    fn mark(&self, name: &str) {
        std::fs::write(self.dir.join("book").join(name), "").unwrap();
    }
}

fn inserted(p: &mut Phone) -> Value {
    loop {
        let m = p.read();
        if m["t"] == "inserted" {
            return m;
        }
        assert_eq!(m["t"], "inserting", "{m}");
    }
}

#[test]
fn any_language_goes_in_whole_and_in_order() {
    let a = app(None, "Notes");
    let text = "தமிழ் ஸ்ரீ | नमस्ते क्षत्रिय | ខ្មែរ | 你好，世界 | עברית العربية | 🙂👨‍👩‍👧🇮🇳 | ẹ́\nnew line";
    let mut p = a.phone(json!({"t": "insert", "text": text}));
    let m = inserted(&mut p);
    assert_eq!(m["typed"], m["of"]);
    assert!(m["error"].is_null(), "{m}");
    assert_eq!(a.typed(), text);
}

#[test]
fn stop_ends_it_between_two_letters_and_says_how_far_it_got() {
    let a = app(None, "Notes");
    let text = "வணக்கம் உலகம் ".repeat(40);
    let mut p = a.phone(json!({"t": "insert", "text": text}));
    std::thread::sleep(Duration::from_millis(300));
    p.say(json!({"t": "stop"}));
    let m = inserted(&mut p);
    assert_eq!(m["error"], "stopped");
    let (n, of) = (m["typed"].as_u64().unwrap(), m["of"].as_u64().unwrap());
    assert!(0 < n && n < of, "{m}");
    assert!(text.starts_with(&a.typed()) && !a.typed().is_empty());
}

#[test]
fn another_window_in_front_gets_nothing_of_it() {
    let a = app(None, "Notes");
    let text = "ひらがな カタカナ ".repeat(40);
    let mut p = a.phone(json!({"t": "insert", "text": text}));
    std::thread::sleep(Duration::from_millis(300));
    a.mark("window");
    let m = inserted(&mut p);
    assert_eq!(m["error"], "front");
    let there = a.typed();
    std::thread::sleep(Duration::from_millis(200));
    assert_eq!(a.typed(), there, "it goes on after saying it stopped");
}

#[test]
fn a_phone_that_goes_away_ends_it() {
    let a = app(None, "Notes");
    let text = "ไทย น้ำ ".repeat(200);
    let mut p = a.phone(json!({"t": "insert", "text": text}));
    let m = p.read();
    assert_eq!(m["t"], "inserting", "it says how far it is: {m}");
    drop(p);
    std::thread::sleep(Duration::from_millis(500));
    let there = a.typed();
    std::thread::sleep(Duration::from_millis(400));
    assert_eq!(a.typed(), there);
    assert!(there.len() < text.len());
}

#[test]
fn not_allowed_says_so_and_types_nothing() {
    let a = app(None, "Notes");
    a.mark("refuse");
    let mut p = a.phone(json!({"t": "insert", "text": "வணக்கம்"}));
    let m = inserted(&mut p);
    assert_eq!(
        (m["error"].as_str(), m["typed"].as_u64()),
        (Some("permission"), Some(0))
    );
    assert_eq!(a.typed(), "");
}

#[test]
fn two_texts_never_mix() {
    let a = app(None, "Notes");
    let mut one = a.phone(json!({"t": "insert", "text": "அ ".repeat(200)}));
    assert_eq!(one.read()["t"], "inserting");
    let mut two = a.phone(json!({"t": "insert", "text": "XYZ"}));
    assert_eq!(inserted(&mut two)["error"], "busy");
    one.say(json!({"t": "stop"}));
    inserted(&mut one);
    assert!(!a.typed().contains('X'));
}

// ---- the AI types any language (D-58) ----------------------------------------------------------------------------------

/// A phone that took the pressing `todo`, and the pressing's id.
fn taken(a: &App, todo: Value) -> (Phone, u64) {
    let mut p = a.task(&format!(
        "press {}",
        json!({"do": todo, "app": "Notes", "why": "write"})
    ));
    p.allow(true);
    let id = p.until(&["press"])["id"].clone();
    p.say(json!({"t": "press_take", "id": id}));
    assert_eq!(p.other("press_go")["do"], todo);
    (p, id.as_u64().unwrap())
}

#[test]
fn a_text_no_key_makes_is_put_in_by_the_computer_once_and_the_rest_stays_with_the_board() {
    let a = app(None, "Notes");
    let tamil = "வணக்கம் 🙂";
    let (mut p, id) = taken(
        &a,
        json!([{"keys": "CTRL+L"}, {"text": tamil}, {"keys": "ENTER"}]),
    );
    p.say(json!({"t": "press_insert", "id": id, "n": 1}));
    let m = p.other("press_inserted");
    assert!(m["ok"] == true && m["n"] == 1, "{m}");
    assert_eq!(a.typed(), tamil);
    // Not twice, not a key, not one that is not there, not of another pressing: the phone names it, it never sends it.
    for (id, n) in [(id, 1), (id, 0), (id, 9), (id + 7, 1)] {
        p.others.clear();
        p.say(json!({"t": "press_insert", "id": id, "n": n, "text": "from the phone"}));
        assert_eq!(p.other("press_inserted")["ok"], false);
    }
    p.say(json!({"t": "pressed", "id": id, "ok": true}));
    assert!(p.said().contains("Pressed in Notes"));
    p.others.clear();
    p.say(json!({"t": "press_insert", "id": id, "n": 1}));
    assert_eq!(p.other("press_inserted")["ok"], false, "after it was over");
    assert_eq!(a.typed(), tamil);
}

#[test]
fn another_window_a_pause_and_a_stop_end_the_ais_text_where_it_is() {
    for how in ["window", "press_hold", "stop"] {
        let a = app(None, "Notes");
        let text = "привет мир ".repeat(300);
        let (mut p, id) = taken(&a, json!([{"text": text}]));
        p.say(json!({"t": "press_insert", "id": id, "n": 0}));
        std::thread::sleep(Duration::from_millis(400));
        match how {
            "window" => a.mark("window"),
            t => p.say(json!({"t": t})),
        }
        if how == "stop" {
            assert_eq!(p.until(&["ended"])["reason"], "stopped");
        } else {
            let m = p.other("press_inserted");
            assert!(
                m["ok"] == false && m["text"].as_str().unwrap().contains("letters typed"),
                "{how}: {m}"
            );
        }
        std::thread::sleep(Duration::from_millis(200));
        let there = a.typed();
        assert!(!there.is_empty() && there.len() < text.len(), "{how}");
        std::thread::sleep(Duration::from_millis(300));
        assert_eq!(a.typed(), there, "{how}: it went on");
    }
}

#[test]
fn with_no_dashboard_an_ai_app_types_any_language_after_its_persons_yes() {
    let a = app(None, "Notes");
    a.door(true);
    let mut g = a.guest("Claude", yes());
    let t0 = std::time::Instant::now();
    let id = g.begin(
        "press",
        json!({"do": [{"text": "你好"}, {"keys": "enter"}, {"text": "abc"}], "app": "Notes", "why": "write"}),
    );
    let said = Guest::text(&g.answer(id));
    assert!(said.contains("Pressed in Notes"), "{said}");
    assert!(
        t0.elapsed() < Duration::from_secs(5),
        "it waited for a dashboard nobody has open"
    );
    assert_eq!(a.typed(), "你好\nabc");
    assert_eq!(g.asked.len(), 1, "typing is asked about");
    g.says = Some(json!({"action": "decline"}));
    let id = g.begin(
        "press",
        json!({"do": [{"text": "你"}], "app": "Notes", "why": "x"}),
    );
    assert!(Guest::text(&g.answer(id)).contains("said no"));
    assert_eq!(a.typed(), "你好\nabc", "a no types nothing");
}

#[test]
fn what_macos_does_not_allow_is_said_with_where_to_switch_it_on() {
    let a = app(None, "Notes");
    a.mark("refuse");
    a.door(true);
    let mut g = a.guest("Claude", yes());
    let id = g.begin(
        "press",
        json!({"do": [{"text": "你"}], "app": "Notes", "why": "x"}),
    );
    let said = Guest::text(&g.answer(id));
    assert!(
        said.contains("0 of 1 letters") && said.contains("Accessibility"),
        "{said}"
    );
}

/// Each language there is, by the AI: letter for letter through the real MCP server and the app's own code.
#[test]
fn the_ai_types_every_language() {
    let all: serde_json::Map<String, Value> =
        serde_json::from_str(include_str!("../../../../tests/vectors/languages.json")).unwrap();
    assert!(all.len() > 850);
    let a = app(None, "Notes");
    a.mark("fast");
    a.door(true);
    let texts: Vec<(&String, &str)> = all
        .iter()
        .map(|(k, v)| (k, v["t"].as_str().or(v["a"].as_str()).unwrap()))
        .map(|(k, t)| (k, t.char_indices().nth(1000).map_or(t, |(i, _)| &t[..i])))
        .collect();
    let mut want = String::new();
    for calls in texts.chunks(12 * 30) {
        let mut g = a.guest("Claude", yes()); // 40 steps are the most in one conversation
        for few in calls.chunks(12) {
            let todo: Vec<Value> = few.iter().map(|(_, t)| json!({"text": t})).collect();
            let id = g.begin("press", json!({"do": todo, "app": "Notes", "why": "write"}));
            let said = Guest::text(&g.answer(id));
            let names: Vec<_> = few.iter().map(|(k, _)| k).collect();
            assert!(said.contains("Pressed in Notes"), "{names:?}: {said}");
            few.iter().for_each(|(_, t)| want += t);
            assert!(a.typed() == want, "one of {names:?} came out differently");
        }
    }
}
