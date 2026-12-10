//! "Ask in your own words" through the Companion (D-27, option B): a viewer with a board-signed ticket sends a
//! prompt; this runs Claude Code (`claude -p`) on this computer - the person's own subscription - and returns what
//! it printed. No terminal window, no typing. Claude gets no tools (`--tools=`): it answers, it never acts; the
//! command it proposes is shown on the phone and, if the person says so, typed by the board as before.
//!
//! The app is started by the system, not from a shell, so `claude` may not be on its PATH: the usual install
//! places are tried too. One ask at a time; 150 s; the prompt and the answer are capped.

use std::io::{Read, Write};
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant};

pub const MAX_PROMPT: usize = 4000;
const MAX_ANSWER: usize = 16_000;
const DEADLINE: Duration = Duration::from_secs(150);
static BUSY: AtomicBool = AtomicBool::new(false);

#[derive(Debug, PartialEq)]
pub enum Asked {
    /// What Claude Code printed (stdout then stderr) and its exit code.
    Text {
        text: String,
        code: i32,
    },
    NoClaude,
    Busy,
    TooLong,
    TimedOut,
}

/// Where Claude Code is: on PATH, or in the places its installers use.
pub fn find_claude(path_var: Option<std::ffi::OsString>, home: Option<PathBuf>) -> Option<PathBuf> {
    let names: &[&str] = if cfg!(windows) {
        &["claude.exe", "claude.cmd"]
    } else {
        &["claude"]
    };
    let mut dirs: Vec<PathBuf> = path_var
        .map(|p| std::env::split_paths(&p).collect())
        .unwrap_or_default();
    if let Some(h) = home {
        dirs.push(h.join(".local").join("bin"));
        dirs.push(h.join(".claude").join("local"));
        dirs.push(h.join(".npm-global").join("bin"));
        if cfg!(windows) {
            dirs.push(h.join("AppData").join("Roaming").join("npm"));
        }
    }
    if !cfg!(windows) {
        dirs.push("/opt/homebrew/bin".into());
        dirs.push("/usr/local/bin".into());
    }
    dirs.into_iter()
        .flat_map(|d| names.iter().map(move |n| d.join(n)))
        .find(|p| p.is_file())
}

pub fn ask(prompt: &str) -> Asked {
    if prompt.len() > MAX_PROMPT {
        return Asked::TooLong;
    }
    let Some(bin) = find_claude(std::env::var_os("PATH"), home()) else {
        return Asked::NoClaude;
    };
    if BUSY.swap(true, Ordering::SeqCst) {
        return Asked::Busy;
    }
    let r = run(&bin, prompt);
    BUSY.store(false, Ordering::SeqCst);
    r
}

fn home() -> Option<PathBuf> {
    std::env::var_os(if cfg!(windows) { "USERPROFILE" } else { "HOME" }).map(PathBuf::from)
}

fn run(bin: &PathBuf, prompt: &str) -> Asked {
    // From the temp folder: inside a project, Claude Code would pick up that project's settings and hooks.
    let mut child = match Command::new(bin)
        .args(["-p", "--model", "sonnet", "--tools="])
        .current_dir(std::env::temp_dir())
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
    {
        Ok(c) => c,
        Err(_) => return Asked::NoClaude,
    };
    if let Some(mut i) = child.stdin.take() {
        let _ = i.write_all(prompt.as_bytes());
    }
    let mut out = child.stdout.take();
    let mut err = child.stderr.take();
    let reader = std::thread::spawn(move || {
        let mut s = String::new();
        if let Some(o) = out.as_mut() {
            let _ = o.take(MAX_ANSWER as u64).read_to_string(&mut s);
        }
        let mut e = String::new();
        if let Some(x) = err.as_mut() {
            let _ = x.take(4000).read_to_string(&mut e);
        }
        if !e.is_empty() {
            s.push('\n');
            s.push_str(&e);
        }
        s
    });
    let until = Instant::now() + DEADLINE;
    loop {
        match child.try_wait() {
            Ok(Some(st)) => {
                let text = reader.join().unwrap_or_default();
                return Asked::Text {
                    text,
                    code: st.code().unwrap_or(-1),
                };
            }
            Ok(None) if Instant::now() < until => std::thread::sleep(Duration::from_millis(100)),
            _ => {
                let _ = child.kill();
                let _ = child.wait();
                return Asked::TimedOut;
            }
        }
    }
}

/// The reply to the viewer.
pub fn reply(a: &Asked) -> serde_json::Value {
    match a {
        Asked::Text { text, code } => serde_json::json!({"t":"asked","text":text,"code":code}),
        Asked::NoClaude => serde_json::json!({"t":"asked","error":"no_claude"}),
        Asked::Busy => serde_json::json!({"t":"asked","error":"busy"}),
        Asked::TooLong => serde_json::json!({"t":"asked","error":"too_long"}),
        Asked::TimedOut => serde_json::json!({"t":"asked","error":"timeout"}),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn claude_is_found_in_its_installers_places_when_not_on_path() {
        let d = std::env::temp_dir().join(format!("hidfi-ask-{}", std::process::id()));
        let bin = d.join(".local").join("bin");
        std::fs::create_dir_all(&bin).unwrap();
        let name = if cfg!(windows) {
            "claude.exe"
        } else {
            "claude"
        };
        std::fs::write(bin.join(name), "").unwrap();
        assert_eq!(find_claude(None, Some(d.clone())), Some(bin.join(name)));
        let empty = std::env::temp_dir().join(format!("hidfi-ask-none-{}", std::process::id()));
        std::fs::create_dir_all(&empty).unwrap();
        if !std::path::Path::new("/opt/homebrew/bin/claude").exists()
            && !std::path::Path::new("/usr/local/bin/claude").exists()
        {
            assert_eq!(find_claude(Some("".into()), Some(empty)), None);
        }
        let _ = std::fs::remove_dir_all(d);
    }

    #[cfg(unix)]
    #[test]
    fn claude_runs_with_no_tools_reads_the_prompt_and_its_answer_and_code_come_back() {
        use std::os::unix::fs::PermissionsExt;
        let d = std::env::temp_dir().join(format!("hidfi-ask-run-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let bin = d.join("claude");
        // a stand-in Claude Code: echoes its arguments and the prompt it read, exits 3
        std::fs::write(
            &bin,
            "#!/bin/sh\necho \"args:$*\"\nprintf 'prompt:'; cat\necho\necho oops >&2\nexit 3\n",
        )
        .unwrap();
        std::fs::set_permissions(&bin, std::fs::Permissions::from_mode(0o755)).unwrap();
        match run(&bin, "Request: free space") {
            Asked::Text { text, code } => {
                assert_eq!(code, 3);
                assert!(text.contains("args:-p --model sonnet --tools="), "{text}");
                assert!(text.contains("prompt:Request: free space"), "{text}");
                assert!(text.contains("oops"), "stderr is kept: {text}");
            }
            other => panic!("{other:?}"),
        }
        let _ = std::fs::remove_dir_all(d);
    }

    #[test]
    fn a_prompt_too_long_is_refused_before_anything_runs() {
        assert_eq!(ask(&"x".repeat(MAX_PROMPT + 1)), Asked::TooLong);
    }

    #[test]
    fn every_outcome_has_a_reply_the_phone_reads() {
        assert_eq!(reply(&Asked::NoClaude)["error"], "no_claude");
        assert_eq!(
            reply(&Asked::Text {
                text: "{}".into(),
                code: 0
            })["code"],
            0
        );
        assert_eq!(reply(&Asked::TimedOut)["error"], "timeout");
    }
}
