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
        if matches!(w, "~" | "$HOME" | "${HOME}") {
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
        ] {
            assert!(!super::home_walk(c), "{c}");
        }
    }
}
