//! A stand-in for Claude Code in tests/talk.rs: started as `claude` by the app, it starts the app's own hands from the
//! MCP file it is given and uses them as Claude does, one call per line of the request (`run echo hi`, `press {...}`).
//! No AI, no network, no tokens.
use serde_json::{json, Value};
use std::io::{BufRead, BufReader, Write};
use std::process::{Command, Stdio};

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let after = |f: &str| {
        let i = a.iter().position(|x| x == f).expect(f);
        a[i + 1].clone()
    };
    assert!(a.iter().any(|x| x == "--tools=") && a.iter().any(|x| x == "--strict-mcp-config"));
    assert!(std::fs::read_to_string(after("--system-prompt-file")).is_ok());
    let conf: Value =
        serde_json::from_str(&std::fs::read_to_string(after("--mcp-config")).expect("config"))
            .expect("json");
    let h = &conf["mcpServers"]["hidfi"];
    let args: Vec<&str> = h["args"]
        .as_array()
        .unwrap()
        .iter()
        .filter_map(Value::as_str)
        .collect();
    let env = h["env"].as_object().unwrap().iter();
    let mut hands = Command::new(h["command"].as_str().unwrap())
        .args(args)
        .envs(env.map(|(k, v)| (k, v.as_str().unwrap_or_default())))
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()
        .expect("the hands");
    let mut to = hands.stdin.take().unwrap();
    let mut from = BufReader::new(hands.stdout.take().unwrap());
    let mut id = 0;
    let mut call = |method: &str, params: Value| -> Value {
        id += 1;
        writeln!(
            to,
            "{}",
            json!({"jsonrpc": "2.0", "id": id, "method": method, "params": params})
        )
        .expect("write");
        let mut l = String::new();
        from.read_line(&mut l).expect("read");
        let v: Value = serde_json::from_str(&l).unwrap_or_default();
        assert_eq!(v["id"], id, "{l}");
        v
    };
    let init = call(
        "initialize",
        json!({"protocolVersion": "2025-06-18", "capabilities": {}}),
    );
    assert_eq!(init["result"]["protocolVersion"], "2025-06-18");
    let say = |t: &str| {
        println!(
            "{}",
            json!({"type": "result", "is_error": false, "result": t})
        );
        let _ = std::io::stdout().flush();
    };
    let mut tried = 0;
    for line in std::io::stdin().lock().lines().map_while(Result::ok) {
        let m: Value = serde_json::from_str(&line).expect("a message");
        let text = m["message"]["content"].as_str().unwrap_or("").to_string();
        if text.starts_with("The person wants this computer to remember") {
            say(&std::env::var("FAKE_RECIPE").unwrap_or(r#"{"no":"nothing to repeat"}"#.into()));
            continue;
        }
        if text.starts_with("HID-Fi tried") || text.starts_with("HID-Fi cannot keep") {
            // FAKE_TRIED: what it says to each rehearsal, in turn ("SAME" when that runs out); `@`: what it was told.
            let all: Vec<String> = std::env::var("FAKE_TRIED")
                .ok()
                .and_then(|v| serde_json::from_str(&v).ok())
                .unwrap_or_default();
            let a = all.get(tried).cloned().unwrap_or("SAME".into());
            tried += 1;
            if let Ok(f) = std::env::var("FAKE_TOLD") {
                let before = std::fs::read_to_string(&f).unwrap_or_default();
                let _ = std::fs::write(f, before + &text + "\n");
            }
            say(&a);
            continue;
        }
        let mut said = Vec::new();
        for l in text.lines() {
            let (name, x) = l.split_once(' ').unwrap_or((l, ""));
            match name {
                "die" => {
                    eprintln!("Invalid API key - Please run /login");
                    std::process::exit(1);
                }
                "echo_request" => said.push(text.clone()),
                "tools" => {
                    let t = call("tools/list", json!({}));
                    said.push(t["result"]["tools"].to_string());
                }
                "method" => said.push(call(x, json!({})).to_string()),
                _ => {
                    let args = serde_json::from_str::<Value>(x)
                        .ok()
                        .filter(Value::is_object)
                        .unwrap_or(json!({"command": x, "why": "as asked", "question": x, "choices": ["a", "b"]}));
                    let v = call("tools/call", json!({"name": name, "arguments": args}));
                    let c = v["result"]["content"]
                        .as_array()
                        .cloned()
                        .unwrap_or_default();
                    for p in c {
                        said.push(match p["type"].as_str() {
                            Some("image") => {
                                format!("IMAGE {}", &p["data"].as_str().unwrap_or("")[..4])
                            }
                            _ => p["text"].as_str().unwrap_or("").to_string(),
                        });
                    }
                }
            }
        }
        say(&said.join("\n---\n"));
    }
    drop(to);
    let _ = hands.wait();
}
