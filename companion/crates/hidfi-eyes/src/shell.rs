//! End markers for a command typed by a real keyboard into a real terminal.
//!
//! The typed text never contains the printed marker: the shell assembles it when it runs
//! (printf's %s, PowerShell's string join, cmd's ^ escape), so the echo of the typed line can
//! never be read as output. Output is exactly the text between the printed start marker and
//! the printed end marker, which carries the exit status. Port of tools/agent/shell.py.

/// Which shell the agent's terminal runs.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Flavour {
    /// bash, zsh, sh, dash
    Posix,
    /// Windows PowerShell 5.1 and pwsh 7
    PowerShell,
    /// cmd.exe
    Cmd,
}

/// A fresh marker per command, so an old marker still on screen never ends a new command.
pub fn token() -> String {
    let mut b = [0u8; 4];
    getrandom::fill(&mut b).expect("system random");
    hex::encode(b)
}

/// The one line the board types (Enter is pressed after it).
pub fn wrap(command: &str, tok: &str, flavour: Flavour) -> String {
    match flavour {
        Flavour::Posix => format!("printf '@@HS%s\\n' {tok}; {command}; printf '@@HF%s %d\\n' {tok} $?"),
        // try/catch: a terminating error would end the whole line and the end marker would
        // never print (seen in the Win11 VM). LASTEXITCODE keeps the last native code forever.
        Flavour::PowerShell => format!(
            "'@@HS'+'{tok}'; $global:LASTEXITCODE=0; $hfx=0; try {{ {command}; if(-not $?){{$hfx=1}}; \
             if($LASTEXITCODE){{$hfx=$LASTEXITCODE}} }} catch {{ $_ | Out-String | Write-Output; $hfx=1 }}; \
             '@@HF'+'{tok}'+' '+$hfx"
        ),
        // %errorlevel% would expand when the line is read; "call" parses it again afterwards.
        Flavour::Cmd => format!("echo @@HS^{tok} & {command} & call echo @@HF^{tok} %^errorlevel%"),
    }
}

/// What the terminal shows so far, read for one command.
#[derive(Debug, PartialEq, Eq)]
pub enum Parsed {
    /// Its start marker has not been printed yet.
    NotStarted,
    /// Running: the output so far.
    Running(String),
    /// Finished: output (no trailing newline) and exit status.
    Done(String, i32),
}

/// Look for the command marked `tok` in the terminal's text.
pub fn parse(text: &str, tok: &str) -> Parsed {
    let start = match text.rfind(&format!("@@HS{tok}")) {
        Some(i) => i,
        None => return Parsed::NotStarted,
    };
    let body = match text[start..].find('\n') {
        Some(j) => start + j + 1,
        None => return Parsed::NotStarted,
    };
    let end_marker = format!("@@HF{tok} ");
    let mut from = body;
    while let Some(k) = text[from..].find(&end_marker) {
        let at = from + k;
        let digits: String = text[at + end_marker.len()..]
            .chars()
            .enumerate()
            .take_while(|(i, c)| c.is_ascii_digit() || (*i == 0 && *c == '-'))
            .map(|(_, c)| c)
            .collect();
        if let Ok(code) = digits.parse::<i32>() {
            let mut out = &text[body..at];
            out = out
                .strip_suffix("\r\n")
                .or_else(|| out.strip_suffix('\n'))
                .unwrap_or(out);
            return Parsed::Done(out.to_string(), code);
        }
        from = at + end_marker.len();
    }
    Parsed::Running(text[body..].to_string())
}

/// Output with any marker line removed: markers are never real output (another session's hooks
/// can leave theirs in the same terminal).
pub fn strip_markers(out: &str) -> String {
    out.lines()
        .filter(|l| !l.trim_start().starts_with("@@HS") && !l.trim_start().starts_with("@@HF"))
        .collect::<Vec<_>>()
        .join("\n")
}

/// Terminal text as an accessibility API returns it, made plain (iTerm2 pads tabs with NUL).
pub fn clean(text: &str) -> String {
    text.replace('\0', "")
}

/// True when the command would walk the whole home folder (or ~/Library). Such a walk reads every
/// app's private folders (Library/Containers, Music, Photos, Documents...) and each raises a macOS
/// privacy prompt only the owner may answer; a prompt takes the focus, so nothing can type until
/// someone does (an agent's `find ~ -maxdepth 4` raised three in a row, 2026-12-06). `mdfind` asks
/// the Spotlight index instead and raises none. Same rule as tools/agent/shell.py `home_walk`.
pub fn home_walk(command: &str) -> bool {
    let is_home = |w: &str| {
        let w = w.trim_matches(['\'', '"']);
        let w = w.trim_end_matches('/');
        let w = w.strip_suffix("/Library").unwrap_or(w);
        // the whole disk too: an agent's `find / -maxdepth 4` reached the owner's external SSD and
        // raised a "files on a removable volume" prompt (2026-12-07)
        if matches!(
            w,
            "~" | "$HOME" | "${HOME}" | "" | "/Users" | "/Volumes" | "/System/Volumes/Data"
        ) {
            return true;
        }
        match w.strip_prefix("/Users/") {
            Some(name) => !name.is_empty() && !name.contains('/'),
            None => false,
        }
    };
    command.split([';', '|', '&', '(', ')']).any(|seg| {
        let words: Vec<&str> = seg.split_whitespace().collect();
        let Some((&first, rest)) = words.split_first() else {
            return false;
        };
        match first {
            // find's start folders come first, after -H/-L/-P
            // -maxdepth 0 or 1 only lists the top level, like `ls ~`, and opens nothing inside it
            // (an agent's `find ~ -maxdepth 1` check was refused by mistake, 2026-12-07)
            "find" => {
                !rest
                    .windows(2)
                    .any(|p| p[0] == "-maxdepth" && matches!(p[1], "0" | "1"))
                    && rest
                        .iter()
                        .find(|w| !matches!(**w, "-H" | "-L" | "-P"))
                        .is_some_and(|w| is_home(w))
            }
            "du" | "tree" | "rg" | "ag" => rest.iter().any(|w| is_home(w)),
            "ls" | "grep" => {
                // recursive: ls -R; grep -r or -R
                let flags: &[char] = if first == "ls" { &['R'] } else { &['r', 'R'] };
                rest.iter()
                    .any(|w| w.starts_with('-') && !w.starts_with("--") && w.contains(flags))
                    && rest.iter().any(|w| is_home(w))
            }
            _ => false,
        }
    })
}

/// Words of one shell command, quotes removed (enough for the guard below: it never runs them).
fn words(part: &str) -> Vec<String> {
    let (mut out, mut cur, mut quote, mut any) = (vec![], String::new(), None::<char>, false);
    let mut chars = part.chars();
    while let Some(c) = chars.next() {
        match (quote, c) {
            (None, '\'' | '"') => {
                quote = Some(c);
                any = true;
            }
            (Some(q), c) if c == q => quote = None,
            (None, '\\') | (Some('"'), '\\') => {
                if let Some(n) = chars.next() {
                    cur.push(n);
                }
            }
            (None, c) if c.is_whitespace() => {
                if any || !cur.is_empty() {
                    out.push(std::mem::take(&mut cur));
                }
                any = false;
            }
            (_, c) => cur.push(c),
        }
    }
    if any || !cur.is_empty() {
        out.push(cur);
    }
    out
}

fn expand_home(p: &str) -> String {
    let home = std::env::var("HOME").unwrap_or_default();
    if p == "~" {
        home
    } else if let Some(rest) = p.strip_prefix("~/") {
        format!("{home}/{rest}")
    } else {
        p.replace("${HOME}", &home).replace("$HOME", &home)
    }
}

/// None when the command removes, moves or stops only what appeared after `since` (seconds since the
/// epoch); otherwise the refusal, in words the AI can act on. A night of benchmark runs (2026-12-07)
/// had the agent close every TextEdit document, quit TextEdit, kill processes and rm/mv a file in the
/// owner's iCloud folder - each reached only the agent's own things, by luck. Same rule as
/// tools/agent/shell.py `undo_guard`. `birth` gives a path's creation time, `proc_start` a process's
/// start time (both in seconds since the epoch; None when unknown).
pub fn undo_guard(
    command: &str,
    since: f64,
    birth: &dyn Fn(&str) -> Option<f64>,
    proc_start: &dyn Fn(u32) -> Option<f64>,
) -> Option<String> {
    let split = command.replace("&&", ";").replace("||", ";");
    for part in split.split([';', '|', '&', '\n']) {
        let mut w = words(part);
        while w.first().is_some_and(|x| {
            x.split_once('=').is_some_and(|(k, _)| {
                !k.is_empty() && k.chars().all(|c| c.is_ascii_alphanumeric() || c == '_')
            })
        }) {
            w.remove(0);
        }
        let Some(first) = w.first() else { continue };
        let cmd = first.rsplit('/').next().unwrap_or(first).to_string();
        // redirections are not targets: `kill 123 2>&1` was refused as "not a process id" (2026-12-07)
        let is_redirect = |x: &String| {
            let t = x.trim_start_matches(|c: char| c.is_ascii_digit() || c == '&');
            t.starts_with('>') || t.starts_with('<')
        };
        let args: Vec<String> = w[1..].iter().filter(|x| !is_redirect(x)).cloned().collect();
        let args = &args[..];
        match cmd.as_str() {
            "sudo" => return Some("refused: no sudo - the agent works as the person, never above them.".into()),
            "killall" | "pkill" => {
                return Some(
                    "refused: stopping apps by name can close the person's own copies and lose their work. \
                     Close a window you opened with GUI+W, or stop a command with CTRL+C."
                        .into(),
                )
            }
            "osascript"
                if ["quit", "close", "delete", "System Events"]
                    .iter()
                    .any(|k| part.contains(k)) =>
            {
                return Some(
                    "refused: scripts that quit, close or delete, or drive System Events, act on the person's \
                     own documents and apps. Use the window you opened (GUI+W closes it)."
                        .into(),
                )
            }
            "kill" => {
                for a in args.iter().filter(|a| !a.starts_with('-')) {
                    let Ok(pid) = a.parse::<u32>() else {
                        return Some(
                            "refused: kill only a process id you started (%job and names cannot be checked).".into(),
                        );
                    };
                    if proc_start(pid).is_some_and(|t| t < since) {
                        return Some(format!(
                            "refused: process {pid} was running before this session began; it is not yours to stop."
                        ));
                    }
                }
            }
            "rm" | "unlink" | "rmdir" | "mv" | "trash" | "srm" => {
                let mut paths: Vec<String> =
                    args.iter().filter(|a| !a.starts_with('-')).map(|a| expand_home(a)).collect();
                if cmd == "mv" && paths.len() >= 2 {
                    let dst = paths.pop().unwrap();
                    if std::fs::symlink_metadata(&dst).is_ok() {
                        paths.push(dst);
                    }
                }
                for p in &paths {
                    if p.contains(['*', '?', '[', ']', '{', '}', '$', '`']) {
                        return Some(format!(
                            "refused: {cmd} with a pattern or variable ({p}) cannot be checked; name each file."
                        ));
                    }
                    let Ok(meta) = std::fs::symlink_metadata(p) else { continue };
                    let mut old = birth(p).is_some_and(|t| t < since);
                    if meta.is_dir() && !old {
                        old = walk_any_older(std::path::Path::new(p), since, birth);
                    }
                    if old {
                        return Some(format!(
                            "refused: {p} was there before this session began; only what this session created \
                             may be removed or moved."
                        ));
                    }
                }
            }
            _ => {}
        }
    }
    None
}

fn walk_any_older(dir: &std::path::Path, since: f64, birth: &dyn Fn(&str) -> Option<f64>) -> bool {
    let Ok(rd) = std::fs::read_dir(dir) else {
        return false;
    };
    rd.flatten().any(|e| {
        let p = e.path();
        let s = p.to_string_lossy().to_string();
        birth(&s).is_some_and(|t| t < since)
            || (p.is_dir() && !p.is_symlink() && walk_any_older(&p, since, birth))
    })
}

/// None when the key combo or menu path quits nothing that was running before `since`; otherwise the
/// refusal. Refused an osascript "quit", an agent pressed GUI+Q instead and quit the owner's TextEdit
/// (2026-12-07). Same rule as tools/agent/shell.py `quit_guard`.
pub fn quit_guard(
    keys_or_menu: &str,
    app: &str,
    app_started: Option<f64>,
    since: f64,
) -> Option<String> {
    const QUIT: &[&str] = &["GUI+Q", "ALT+GUI+ESC", "ALT+SHIFT+GUI+ESC"];
    const NEVER: &[&str] = &[
        "CTRL+GUI+Q",
        "SHIFT+GUI+Q",
        "ALT+SHIFT+GUI+Q",
        "CTRL+ALT+GUI+EJECT",
        "CTRL+GUI+POWER",
        "CTRL+ALT+GUI+POWER",
    ];
    // a combo is a set of keys: GUI+ALT+ESC is ALT+GUI+ESC (the other order opened Force Quit, 2026-12-07)
    let set = |s: &str| -> std::collections::BTreeSet<String> {
        s.split('+').map(String::from).collect()
    };
    let k_set = set(&keys_or_menu.to_uppercase().replace(' ', ""));
    let last = keys_or_menu
        .rsplit('>')
        .next()
        .unwrap_or("")
        .trim()
        .to_lowercase();
    if NEVER.iter().any(|n| set(n) == k_set)
        || ["log out", "lock screen", "restart", "shut down", "sleep"]
            .iter()
            .any(|w| last.starts_with(w))
    {
        return Some(
            "refused: locking, logging out, restarting or shutting down the computer is the person's to do."
                .into(),
        );
    }
    let quits = QUIT.iter().any(|q| set(q) == k_set)
        || last.starts_with("quit ")
        || last.starts_with("force quit")
        || last == "quit";
    if quits && app_started.is_none_or(|t| t < since) {
        return Some(format!(
            "refused: {app} was running before this session began; quitting it could lose the person's work. \
             Close only the windows you opened (GUI+W in that window)."
        ));
    }
    None
}

/// A file's creation time (seconds since the epoch), for `undo_guard`.
pub fn file_birth(path: &str) -> Option<f64> {
    let t = std::fs::symlink_metadata(path).ok()?.created().ok()?;
    Some(t.duration_since(std::time::UNIX_EPOCH).ok()?.as_secs_f64())
}

/// When a process started (seconds since the epoch), from `ps -o etime=` ([[dd-]hh:]mm:ss ago).
pub fn process_start(pid: u32) -> Option<f64> {
    let out = std::process::Command::new("ps")
        .args(["-o", "etime=", "-p", &pid.to_string()])
        .output()
        .ok()?;
    let e = String::from_utf8_lossy(&out.stdout).trim().to_string();
    let (days, rest) = match e.split_once('-') {
        Some((d, r)) => (d.parse::<f64>().ok()?, r.to_string()),
        None => (0.0, e),
    };
    let mut secs = 0.0;
    for part in rest.split(':') {
        secs = secs * 60.0 + part.parse::<f64>().ok()?;
    }
    let now = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .ok()?
        .as_secs_f64();
    Some(now - days * 86400.0 - secs)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn screen(echo: &str, output: &str) -> String {
        format!("user@mac ~ % {echo}\n{output}user@mac ~ % ")
    }

    #[test]
    fn the_typed_line_never_contains_its_own_printed_markers() {
        for f in [Flavour::Posix, Flavour::PowerShell, Flavour::Cmd] {
            let tok = token();
            let line = wrap("ls", &tok, f);
            assert!(
                !line.contains(&format!("@@HS{tok}")) && !line.contains(&format!("@@HF{tok}")),
                "{f:?}"
            );
            assert_eq!(parse(&screen(&line, ""), &tok), Parsed::NotStarted);
        }
    }

    #[test]
    fn output_and_status_come_back_exactly() {
        let t = "a1b2c3d4";
        let shown = screen(
            &wrap("ls", t, Flavour::Posix),
            &format!("@@HS{t}\nfoo\nbar baz\n@@HF{t} 0\n"),
        );
        assert_eq!(parse(&shown, t), Parsed::Done("foo\nbar baz".into(), 0));
        assert_eq!(
            parse(&format!("@@HS{t}\nnope\n@@HF{t} 127\n"), t),
            Parsed::Done("nope".into(), 127)
        );
        assert_eq!(
            parse(&format!("@@HS{t}\r\nC:\\>dir\r\n@@HF{t} 0\r\n"), t),
            Parsed::Done("C:\\>dir".into(), 0)
        );
    }

    #[test]
    fn an_old_marker_or_a_lookalike_never_ends_a_command() {
        let shown = "@@HS11111111\nx\n@@HF11111111 0\n@@HS22222222\nworking\n";
        assert_eq!(
            parse(shown, "22222222"),
            Parsed::Running("working\n".into())
        );
        let t = "cafef00d";
        let tricky = format!("@@HS{t}\nsays @@HF{t}x here\n@@HF{t} 3\n");
        assert_eq!(
            parse(&tricky, t),
            Parsed::Done(format!("says @@HF{t}x here"), 3)
        );
    }

    // Unix only: POSIX shells (sh -c) - the Windows runner failed it (v4.6 CI, 2026-12-10).
    #[cfg(unix)]
    #[test]
    fn posix_wrapping_through_real_shells() {
        for sh in ["bash", "zsh", "sh"] {
            if std::process::Command::new("which")
                .arg(sh)
                .output()
                .map(|o| !o.status.success())
                .unwrap_or(true)
            {
                continue;
            }
            for (cmd, out, code) in [
                ("echo hello", "hello", 0),
                ("false", "", 1),
                ("(exit 42)", "", 42),
                ("printf 'a\\nb\\n'", "a\nb", 0),
                ("echo '%d %s'", "%d %s", 0),
            ] {
                let tok = token();
                let o = std::process::Command::new(sh)
                    .arg("-c")
                    .arg(wrap(cmd, &tok, Flavour::Posix))
                    .output()
                    .unwrap();
                let printed = String::from_utf8_lossy(&o.stdout);
                assert_eq!(
                    parse(&printed, &tok),
                    Parsed::Done(out.into(), code),
                    "{sh}: {cmd}"
                );
            }
        }
    }

    #[test]
    fn marker_lines_never_reach_the_model() {
        assert_eq!(
            strip_markers("before\n^C\n@@HFab12.37 130   \nafter"),
            "before\n^C\nafter"
        );
    }

    #[test]
    fn nul_padding_is_removed() {
        assert_eq!(clean("Name:\0\0\tmacOS"), "Name:\tmacOS");
    }

    #[test]
    fn home_walks_are_refused_and_ordinary_commands_are_not() {
        for c in [
            "find ~ -maxdepth 4 -iname \"x*\"",
            "find ~/ -name a",
            "find $HOME -name a",
            "find /Users/me -name a",
            "du -sh ~",
            "ls -lR ~",
            "grep -r foo ~",
            "find ~/Library -name x",
            "rg foo ~",
            "cd /tmp && find ~ -type f | head",
            "find ~ -maxdepth 2 -name x",
            "find ~ -maxdepth 1 -name a; find ~ -name b",
            "find / -maxdepth 4 -name \"x*\"",
            "find /Volumes -name x",
            "find /Users -name x",
        ] {
            assert!(super::home_walk(c), "{c}");
        }
        for c in [
            "find ~/HID-Fi -name a",
            "find . -name a",
            "ls ~",
            "ls -la ~",
            "mdfind -name x",
            "grep -r foo ~/HID-Fi",
            "echo ~",
            "du -sh ~/HID-Fi/companion/target",
            "cat ~/.zshrc",
            "find ~ -maxdepth 1 -iname \"hidfi-*\"",
            "find ~ -maxdepth 0",
            "find /tmp -name x",
            "ls /",
            "find / -maxdepth 1 -name x",
        ] {
            assert!(!super::home_walk(c), "{c}");
        }
    }

    #[test]
    fn the_agent_undoes_only_what_it_made() {
        let since = 1_000_000.0;
        let old = |_: &str| Some(since - 100.0);
        let pid_old = |_: u32| Some(since - 5.0);
        let pid_new = |_: u32| Some(since + 5.0);
        let g = |c: &str| super::undo_guard(c, since, &old, &pid_old);
        for c in [
            "osascript -e 'tell application \"TextEdit\" to close every document'",
            "osascript -e 'tell application \"TextEdit\" to quit'",
            "killall TextEdit",
            "pkill -f TextEdit",
            "sudo rm -rf /tmp/x",
            "kill 10",
            "kill %1",
            "kill 10 2>&1",
            "rm /tmp/*.txt",
        ] {
            assert!(g(c).is_some_and(|r| r.starts_with("refused")), "{c}");
        }
        assert!(super::undo_guard("kill -9 12", since, &old, &pid_new).is_none());
        for c in [
            "ls -la ~",
            "echo rm is a word",
            "open -a TextEdit",
            "rm /nonexistent/x",
        ] {
            assert!(g(c).is_none(), "{c}");
        }
    }

    // Unix only: a POSIX `rm <path>`; a Windows path's backslashes are escapes there - the Windows runner failed it (v4.6 CI, 2026-12-10).
    #[cfg(unix)]
    #[test]
    fn real_files_by_their_birth_time() {
        let dir = std::env::temp_dir().join(format!("hidfi-undo-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let f = dir.join("made-now.txt");
        std::fs::write(&f, "x").unwrap();
        let now = super::file_birth(f.to_str().unwrap()).unwrap();
        let rm = format!("rm {}", f.display());
        let none = |_: u32| None;
        assert!(super::undo_guard(&rm, now - 60.0, &super::file_birth, &none).is_none());
        assert!(super::undo_guard(&rm, now + 60.0, &super::file_birth, &none).is_some());
        let mv = format!("mv {} {}", f.display(), dir.join("other.txt").display());
        assert!(super::undo_guard(&mv, now - 60.0, &super::file_birth, &none).is_none());
        std::fs::remove_dir_all(&dir).unwrap();
        assert!(super::process_start(std::process::id()).is_some());
    }

    #[test]
    fn quitting_only_what_this_session_started() {
        let since = 1_000_000.0;
        for c in [
            "GUI+Q",
            "ALT+GUI+ESC",
            "GUI+ALT+ESC",
            "TextEdit > Quit TextEdit",
        ] {
            assert!(
                super::quit_guard(c, "TextEdit", Some(since - 50.0), since).is_some(),
                "{c}"
            );
            assert!(
                super::quit_guard(c, "TextEdit", Some(since + 50.0), since).is_none(),
                "{c}"
            );
        }
        for c in [
            "CTRL+GUI+Q",
            "Apple > Shut Down…",
            "Apple > Log Out Santhosh…",
        ] {
            assert!(
                super::quit_guard(c, "Finder", Some(since + 50.0), since).is_some(),
                "{c}"
            );
        }
        for c in [
            "GUI+S",
            "GUI+W",
            "Edit > Quote Level",
            "Format > Make Plain Text",
        ] {
            assert!(
                super::quit_guard(c, "TextEdit", Some(since - 50.0), since).is_none(),
                "{c}"
            );
        }
    }
}
