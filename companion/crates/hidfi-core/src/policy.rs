//! What HID-Fi's hands may run for an AI without asking the person (docs/AI_NEXT.md). Decided here, from the command
//! itself - never by the AI's own word, which a web page can talk into anything.
//!
//! The command is read as a shell reads it (quotes, `$( )`, backticks, pipes, redirections); every simple command in it
//! is judged, and the worst one counts. What cannot be read with certainty is `Danger`; an unknown program is `Change`:
//! nothing is ever "only looks" because it is not understood.

use serde::{Deserialize, Serialize};

mod cmdlets;
pub mod keys;
mod options;
pub mod powershell;
mod vars;

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Kind {
    /// Only reads: runs at once.
    Look,
    /// Opens a page or an app, sound, media: what was asked for, undone by a click.
    Show,
    /// Writes, installs, settings: one yes covers the task.
    Change,
    /// Deletes, ends a program, admin rights, sends data out: asked every time.
    Danger,
    /// Erases disks, reads saved passwords, switches protection off: refused.
    Never,
}
use Kind::*;

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Verdict {
    pub kind: Kind,
    /// The part that decided it, for the person: `rm notes.txt`, `writes to ~/a.txt`.
    pub why: String,
}

/// Stands for a part only known when it runs: `$( )`, backticks.
const RUNTIME: char = '\u{1}';
const MAX_DEPTH: usize = 6;

/// Why a text is dangerous that nobody has found anything in: it may be harmless, written another way.
const UNREAD: &str = "could not be read with certainty";

const HIDDEN: &str = "holds a command in the brackets of a value";

/// `x='a[$(rm y)]'; echo $((x))`: bash works the number out, and runs what stands in the brackets.
fn in_brackets(v: &str) -> bool {
    v.split('[')
        .skip(1)
        .any(|x| x.contains("$(") || x.contains('`'))
}

/// Why a harmless command still needs a yes: a value filled in at run time stands where an option could.
const OPEN: &str = "what is filled in may be an option: ";

impl Verdict {
    /// Only asked about because of where a filled-in value stands: `yt-dlp "$U/streams"`, not `yt-dlp "https://…/$U"`.
    pub fn open(&self) -> bool {
        self.why.starts_with(OPEN)
    }
    /// Only asked about because it could not be read, not for anything found in it.
    pub fn unread(&self) -> bool {
        self.why == UNREAD
    }
}

/// Does it bring in something from the web? What a page says can be meant to steer the AI, so a yes given before it was
/// read does not cover what comes after.
pub fn reads_web(cmd: &str) -> bool {
    read(cmd).is_none_or(|r| {
        r.nested.iter().any(|n| reads_web(n))
            || r.commands.iter().any(|c| {
                c.words.iter().any(|w| {
                    ["curl", "wget", "yt-dlp"].contains(&w.rsplit('/').next().unwrap_or(w))
                })
            })
    })
}

/// As this computer's own shell reads it: PowerShell on Windows, zsh or bash elsewhere.
pub fn here(cmd: &str) -> Verdict {
    if cfg!(windows) {
        powershell::judge(cmd)
    } else {
        shell(cmd)
    }
}

/// `reads_web`, for this computer's shell.
pub fn here_reads_web(cmd: &str) -> bool {
    if cfg!(windows) {
        powershell::reads_web(cmd)
    } else {
        reads_web(cmd)
    }
}

/// AppleScript that talks to another app: macOS asks at the computer, once per app, whether HID-Fi may control it, and
/// holds the command for two minutes meanwhile (D-55). Not a danger; nobody may be there to answer.
pub fn controls_an_app(cmd: &str) -> bool {
    let l = cmd.to_lowercase();
    let speaks = ["application", "tell app", "system events"]
        .iter()
        .any(|t| l.contains(t));
    speaks
        && read(cmd).is_some_and(|r| {
            r.nested.iter().any(|n| controls_an_app(n))
                || r.commands.iter().any(|c| {
                    c.words
                        .iter()
                        .any(|w| w.rsplit('/').next() == Some("osascript"))
                })
        })
}

/// `controls_an_app`, where there is such a thing.
pub fn here_controls_an_app(cmd: &str) -> bool {
    cfg!(target_os = "macos") && controls_an_app(cmd)
}

/// zsh, bash, sh.
pub fn shell(cmd: &str) -> Verdict {
    judge(cmd, 0)
}

fn judge(cmd: &str, depth: usize) -> Verdict {
    judge_in(cmd, depth, &vars::Vars::new())
}

/// `outer`: what the text around it has set.
fn judge_in(cmd: &str, depth: usize, outer: &vars::Vars) -> Verdict {
    let danger = |why: &str| Verdict {
        kind: Danger,
        why: why.into(),
    };
    if depth > MAX_DEPTH {
        return danger("too deeply nested to read");
    }
    let Some(read) = read(cmd) else {
        return danger(UNREAD);
    };
    let Some(vars) = vars::vars(&read, outer) else {
        return danger("changes which programs its words start");
    };
    if vars.values().flatten().any(|v| in_brackets(v)) {
        return danger(HIDDEN);
    }
    let mut worst = Verdict {
        kind: Look,
        why: String::new(),
    };
    let mut take = |v: Verdict| {
        if v.kind > worst.kind {
            worst = v;
        }
    };
    for part in &read.nested {
        take(judge_in(part, depth + 1, &vars));
    }
    for c in &read.commands {
        let all = |l: &[String]| -> Vec<String> {
            let filled = l
                .iter()
                .flat_map(|w| vars::filled(std::slice::from_ref(w), &vars));
            l.iter().cloned().chain(filled.flatten()).collect()
        };
        let writes = all(&c.writes);
        for t in &writes {
            if t == "/dev/null" || scratch(t) {
                continue;
            }
            let disk = ["/dev/disk", "/dev/rdisk", "/dev/sd", "/dev/nvme"];
            take(Verdict {
                kind: if disk.iter().any(|d| t.starts_with(d)) {
                    Never
                } else {
                    Change
                },
                why: format!("writes to {t}"),
            });
        }
        for w in all(&c.reads).iter().chain(&writes) {
            if let Some(kind) = secret(w) {
                take(Verdict {
                    kind,
                    why: format!("touches {w}"),
                });
            }
        }
        // As written, and with what the text itself put into its variables.
        for words in std::iter::once(&c.words).chain(&vars::filled(&c.words, &vars)) {
            for w in words {
                if let Some(kind) = secret(w) {
                    take(Verdict {
                        kind,
                        why: format!("touches {w}"),
                    });
                }
            }
            let of: Vec<&str> = words.iter().map(String::as_str).collect();
            take(verdict(simple(&of, depth), words, |w| simple(w, depth)));
        }
    }
    worst
}

/// `$(jq -rn --arg q "$CHANNEL" '$q|@uri')` is `$CHANNEL`, its spaces and signs written for an address: nothing the computer
/// was asked, unless the variable holds such. Exactly this form; anything else in it and it is a command like any other.
fn encoded(t: &str) -> Option<String> {
    let (head, filter) = t.trim().strip_suffix('\'')?.split_once('\'')?;
    let (name, uri) = filter.trim().strip_prefix('$')?.split_once('|')?;
    let mut w = head.split_whitespace();
    let (mut value, mut alone) = (None, false);
    if w.next() != Some("jq") || uri.trim() != "@uri" {
        return None;
    }
    while let Some(x) = w.next() {
        match x {
            "-n" | "-rn" | "-nr" => alone = true,
            "-r" => {}
            "--arg" if value.is_none() && w.next() == Some(name.trim()) => {
                let v = w.next()?.strip_prefix("\"$")?.strip_suffix('"')?;
                let v = v
                    .strip_prefix('{')
                    .and_then(|v| v.strip_suffix('}'))
                    .unwrap_or(v);
                let plain = v.chars().all(|c| c.is_ascii_alphanumeric() || c == '_');
                value =
                    Some(v).filter(|v| plain && v.starts_with(|c: char| c.is_ascii_alphabetic()));
                value?;
            }
            _ => return None,
        }
    }
    value.filter(|_| alone).map(|v| format!("${{{v}}}"))
}

/// What stands before a `--`: these take nothing behind it for an option.
fn before_operands<'a, 'b>(p: &str, a: &'b [&'a str]) -> &'b [&'a str] {
    let ends = [
        "git",
        "sort",
        "rg",
        "man",
        "say",
        "rpm",
        "journalctl",
        "yt-dlp",
        "curl",
        "file",
    ]
    .contains(&p);
    let end = a.iter().position(|x| *x == "--").filter(|_| ends);
    &a[..end.unwrap_or(a.len())]
}

/// Programs that only look, but for some options; and the shell's own words, where the value would be the name that is set
/// (`V=PATH=/tmp/x; export "$V"`). `open`: known only when it runs. Found by putting such a value in the place of every
/// argument of every example (2026-12-24).
fn option_or_name(p: &str, a: &[&str], open: impl Fn(&&str) -> bool) -> bool {
    let first = a.first().is_some_and(&open);
    let a = before_operands(p, a);
    match p {
        // Here it needs a file's name behind it to write one.
        "file" | "mdls" | "ffprobe" | "xmllint" | "uniq" | "xxd" | "dns-sd" => {
            a.windows(2).any(|w| open(&w[0]) && !w[1].starts_with('-'))
                || p == "file" && a.contains(&"-m") && a.iter().any(open)
        }
        // `--pre=x` in one word; behind -e stands a pattern.
        "rg" => (0..a.len()).any(|i| open(&a[i]) && (i == 0 || a[i - 1] != "-e")),
        "man" | "say" | "jobs" | "ss" | "dmesg" => a.iter().any(open),
        "arp" | "ndp" | "ip" | "journalctl" | "mdutil" | "rpm" | "scutil" | "sysctl" | "wmctrl"
        | "export" | "typeset" | "declare" | "local" | "readonly" | "unset" | "read"
        | "mapfile" | "readarray" => a.iter().any(open),
        // -j and -r never set the clock; behind -d stands the date to show.
        "date" => {
            !a.iter().any(|x| *x == "-r" || x.starts_with("-j"))
                && (0..a.len())
                    .any(|i| open(&a[i]) && (i == 0 || !["-d", "--date"].contains(&a[i - 1])))
        }
        "log" => first,
        "print" | "printf" => {
            first && a.len() > 1 || a.windows(2).any(|w| w[0] == "-v" && open(&w[1]))
        }
        "set" => {
            first && a.len() > 1 || a.windows(2).any(|w| w[0].starts_with("-A") && open(&w[1]))
        }
        _ => false,
    }
}

/// The verdict on one command, with the reason. The kind is `judge`'s alone; the reason says so when nothing but a filled-in
/// value made it a change.
fn verdict(kind: Kind, words: &[String], judge: impl Fn(&[&str]) -> Kind) -> Verdict {
    let shown = words.join(" ").replace(RUNTIME, "…");
    let open = |w: &str| w.starts_with(RUNTIME) || w.starts_with('$');
    let mut plain = words.to_vec();
    for w in plain.iter_mut().skip(1).filter(|w| open(w)) {
        w.insert(0, 'x');
    }
    let plain: Vec<&str> = plain.iter().map(String::as_str).collect();
    let only = kind == Change && words.iter().skip(1).any(|w| open(w)) && judge(&plain) < Change;
    Verdict {
        kind,
        why: if only {
            format!("{OPEN}{shown}")
        } else {
            shown
        },
    }
}

/// A scratch file: directly in /tmp, by a plain name.
fn scratch(t: &str) -> bool {
    let name = t
        .strip_prefix("/private/tmp/")
        .or_else(|| t.strip_prefix("/tmp/"));
    name.is_some_and(|n| {
        !n.is_empty()
            && n != ".."
            && n.chars()
                .all(|c| c.is_ascii_alphanumeric() || "._-${}".contains(c))
    })
}

fn secret(w: &str) -> Option<Kind> {
    if w.contains("login.keychain") || (w.contains(".ssh/id_") && !w.ends_with(".pub")) {
        return Some(Never);
    }
    let asks = [
        "/.aws/credentials",
        "/.gnupg",
        "/Login Data",
        "/.netrc",
        "/Cookies",
    ];
    asks.iter().any(|a| w.contains(a)).then_some(Danger)
}

// ---- reading a command line ------------------------------------------------------------------------------------

#[derive(Default, Debug)]
struct Simple {
    words: Vec<String>,
    reads: Vec<String>,
    writes: Vec<String>,
}

#[derive(Default, Debug)]
struct Read {
    commands: Vec<Simple>,
    /// Commands inside `$( )`, backticks, `<( )`.
    nested: Vec<String>,
}

#[derive(Clone, Copy, PartialEq)]
enum Into {
    Word,
    From,
    To,
    /// `>&`: a number or `-` is another stream, anything else a file.
    Stream,
}

struct Reader {
    c: Vec<char>,
    i: usize,
    out: Read,
    cur: Simple,
    word: Option<String>,
    /// How long the word was when its first quote or backslash came.
    quoted: Option<usize>,
    into: Into,
    /// This command has a redirection before the next word: no keyword and no `{` any more, `2>x case` runs a program named so.
    redirected: bool,
    /// In a `case`, before a `)`: the words since this many commands are its pattern (`;; a|*)`), and start nothing.
    pattern: Option<usize>,
}

fn read(cmd: &str) -> Option<Read> {
    let mut r = Reader {
        c: cmd.chars().collect(),
        i: 0,
        out: Read::default(),
        cur: Simple::default(),
        word: None,
        quoted: None,
        into: Into::Word,
        redirected: false,
        pattern: None,
    };
    r.all()?;
    Some(r.out)
}

/// `$((2 + n))` - not `$((rm x))`, which a shell runs when it is no arithmetic: two words side by side.
fn arithmetic(t: &str) -> bool {
    let plain = t
        .chars()
        .all(|c| c.is_ascii_alphanumeric() || "_$ +-*/%()<>=!&|^?:,.".contains(c));
    let mut last_was_word = false;
    plain
        && !t.contains("$(")
        && t.split_whitespace().all(|w| {
            let starts = w.starts_with(|c: char| c.is_ascii_alphanumeric() || c == '_' || c == '$');
            let ok = !(last_was_word && starts);
            last_was_word = w.ends_with(|c: char| c.is_ascii_alphanumeric() || c == '_');
            ok
        })
}

/// What may stand in `*.(jpg|png)` and `*(N.om[1])`. Not zsh's `*(e:rm x:)` and `*(+rm)`, which run something for each file.
fn glob(t: &str) -> bool {
    let plain = t
        .chars()
        .all(|c| c.is_ascii_alphanumeric() || "._-,/^|*?[]".contains(c));
    plain && (t.contains('|') || !t.contains('e'))
}

/// `$(( $(sysctl -n hw.memsize) / 1024 ))`: the commands in it, if all the rest is arithmetic.
fn sum_of(t: &str) -> Option<Vec<String>> {
    let mut r = Reader {
        c: t.chars().collect(),
        i: 0,
        out: Read::default(),
        cur: Simple::default(),
        word: None,
        quoted: None,
        into: Into::Word,
        redirected: false,
        pattern: None,
    };
    let (mut rest, mut inner) = (String::new(), Vec::new());
    while let Some(c) = r.peek(0) {
        if r.at("$(") {
            r.i += 2;
            inner.push(format!(": $({})", r.inside_parens()?)); // read again as what it is, a sum or a command
            rest.push('0');
        } else {
            rest.push(c);
            r.i += 1;
        }
    }
    (!inner.is_empty() && arithmetic(&rest)).then_some(inner)
}

impl Reader {
    fn peek(&self, n: usize) -> Option<char> {
        self.c.get(self.i + n).copied()
    }

    fn at(&self, s: &str) -> bool {
        s.chars().enumerate().all(|(n, c)| self.peek(n) == Some(c))
    }

    fn push(&mut self, c: char) {
        self.word.get_or_insert_with(String::new).push(c);
    }

    fn quote(&mut self) {
        let n = self.word.get_or_insert_with(String::new).len();
        self.quoted.get_or_insert(n);
    }

    /// `"if"`, `f\i`, `'A=1'`: with a quote in it, a word before the command is no keyword and no assignment but the name
    /// of a program.
    fn quoted_name(&self, w: &str, at: usize) -> bool {
        let words: Vec<&str> = self.cur.words.iter().map(String::as_str).collect();
        let first = matches!(bare(&words), Ok(None));
        let plain = !matches!(bare(&[w]), Ok(Some(_)));
        first && plain && w.find('=').is_none_or(|i| at <= i)
    }

    /// `2>`, `0<`: the number is the stream, not a word.
    fn stream_number(&mut self) {
        let number = |w: &str| w.chars().all(|c| c.is_ascii_digit());
        if self.quoted.is_none() && self.word.as_deref().is_some_and(number) {
            self.word = None;
        }
    }

    fn end_word(&mut self) {
        let quoted = self.quoted.take();
        if let Some(mut w) = self.word.take() {
            // Behind a redirection an assignment still is one; a keyword is not.
            let odd = quoted.or(self.redirected.then_some(usize::MAX));
            if self.into == Into::Word && odd.is_some_and(|at| self.quoted_name(&w, at)) {
                w.insert(0, RUNTIME); // not certain what it is: asked about
            }
            match self.into {
                Into::Word => self.cur.words.push(w),
                Into::From => self.cur.reads.push(w),
                Into::To => self.cur.writes.push(w),
                Into::Stream => {
                    if w != "-" && !w.chars().all(|c| c.is_ascii_digit()) {
                        self.cur.writes.push(w);
                    }
                }
            }
            self.redirected |= self.into != Into::Word;
            self.into = Into::Word;
        }
    }

    fn end_command(&mut self) -> Option<()> {
        self.end_word();
        if self.into != Into::Word {
            return None; // a redirection to nothing
        }
        self.redirected = false;
        let c = std::mem::take(&mut self.cur);
        if !c.words.is_empty() || !c.reads.is_empty() || !c.writes.is_empty() {
            self.out.commands.push(c);
        }
        Some(())
    }

    /// Just past `c`, which ended a command. Only what can be nothing else is taken for a pattern: single words with `|` between
    /// them, from `;;` (or `case x in`) to `)`. `;;` anywhere else is an error for the shell, and nothing runs at all.
    fn in_pattern(&mut self, c: char) {
        let n = self.out.commands.len();
        if c == ';' && self.at(";") {
            self.i += 1;
            self.pattern = Some(n);
            return;
        }
        // `case x in a|b)`, and `case x in` with its first pattern on the next line.
        let begun = |x: &Simple, n: usize| {
            n > 2 && x.words.len() == n && x.words[0] == "case" && x.words[2] == "in"
        };
        let words = match c {
            '|' if !self.at("|") && self.c.get(self.i.wrapping_sub(2)) != Some(&'|') => 4,
            '\n' | '(' => 3,
            _ => 0,
        };
        if self.pattern.is_none() && self.out.commands.last().is_some_and(|x| begun(x, words)) {
            self.pattern = Some(n);
            return;
        }
        let Some(from) = self.pattern else { return };
        let since = &self.out.commands[from.min(n)..];
        let plain = since.iter().all(|x| {
            x.words.len() == 1 && x.words[0] != "esac" && x.reads.is_empty() && x.writes.is_empty()
        });
        match c {
            _ if !plain => self.pattern = None,
            ')' => {
                self.out.commands.truncate(from);
                self.pattern = None;
            }
            '|' if !self.at("|") && !self.at("&") => {}
            '(' | '\n' if since.is_empty() => {}
            _ => self.pattern = None,
        }
    }

    /// Past the end of a part that opened with `(`, quotes inside it respected; its text.
    fn inside_parens(&mut self) -> Option<String> {
        let (from, mut depth) = (self.i, 1);
        while depth > 0 {
            match self.peek(0)? {
                '\\' => self.i += 1,
                '\'' => {
                    self.i += 1;
                    while self.peek(0)? != '\'' {
                        self.i += 1;
                    }
                }
                '(' => depth += 1,
                ')' => depth -= 1,
                _ => {}
            }
            self.i += 1;
        }
        let t: String = self.c[from..self.i - 1].iter().collect();
        // `$(case a in a) rm x;; esac)`: that `)` ends a pattern, not the part.
        // A line break after a backslash is nothing at all, also inside the word.
        let case = t
            .replace("\\\n", "")
            .split(|c: char| !c.is_ascii_alphanumeric())
            .any(|w| w == "case");
        (!case).then_some(t)
    }

    /// `$…` and backticks, inside double quotes or outside. False: a plain character.
    fn expansion(&mut self) -> Option<bool> {
        // `$$`, `$!`, `$?`…: complete as they are. `$${x` is the process number and then a brace.
        if self.at("$") && self.peek(1).is_some_and(|c| "$!?#-*@".contains(c)) && !self.at("$#{") {
            self.push('$');
            self.push(self.peek(1)?);
            self.i += 2;
            return Some(true);
        }
        if self.at("$(") {
            self.i += 2;
            let t = self.inside_parens()?;
            // $(( )): arithmetic, which can still hold a command.
            match t.strip_prefix('(').and_then(|x| x.strip_suffix(')')) {
                Some(a) if arithmetic(a) => {}
                Some(a) if sum_of(a).is_some() => {
                    self.out.nested.extend(sum_of(a).unwrap_or_default());
                }
                _ => {
                    // The value itself, written as an address wants it: it counts as the value.
                    let same = encoded(&t);
                    self.out.nested.push(t);
                    if let Some(v) = same {
                        v.chars().for_each(|c| self.push(c));
                        return Some(true);
                    }
                }
            }
            self.push(RUNTIME);
            return Some(true);
        }
        if self.at("`") {
            self.i += 1;
            let mut t = String::new();
            while self.peek(0)? != '`' {
                if self.peek(0) == Some('\\') && matches!(self.peek(1), Some('$' | '`' | '\\')) {
                    self.i += 1;
                }
                t.push(self.peek(0)?);
                self.i += 1;
            }
            self.i += 1;
            self.out.nested.push(t);
            self.push(RUNTIME);
            return Some(true);
        }
        // `${ rm x; }` and `${| rm x; }` run a command (bash 5.3, ksh).
        if self.at("${") && self.peek(2).is_some_and(|c| c.is_whitespace() || c == '|') {
            return None;
        }
        // zsh: `${(e)x}` runs what x says.
        if self.at("${(") {
            let flags = self.c[self.i + 3..].iter().take_while(|c| **c != ')');
            if flags.clone().any(|c| *c == 'e') {
                return None;
            }
        }
        if self.at("${") {
            self.push('$');
            self.push('{');
            self.i += 2;
            while self.peek(0)? != '}' {
                if self.at("$(") || self.at("`") {
                    self.expansion()?;
                } else {
                    self.push(self.peek(0)?);
                    self.i += 1;
                }
            }
            // bash: `${x@P}` runs the `$( )` that stands in x.
            if self.word.as_deref().is_some_and(|w| w.ends_with("@P")) {
                return None;
            }
            self.push('}');
            self.i += 1;
            return Some(true);
        }
        Some(false)
    }

    fn all(&mut self) -> Option<()> {
        while let Some(c) = self.peek(0) {
            if self.expansion()? {
                continue;
            }
            match c {
                '\\' => {
                    let n = self.peek(1)?; // a backslash at the very end
                    if n != '\n' {
                        self.quote();
                    }
                    if n != '\n' {
                        self.push(n);
                    }
                    self.i += 2;
                }
                '\'' => {
                    self.quote();
                    self.i += 1;
                    while self.peek(0)? != '\'' {
                        self.push(self.peek(0)?);
                        self.i += 1;
                    }
                    self.i += 1;
                }
                '"' => {
                    self.quote();
                    self.i += 1;
                    while self.peek(0)? != '"' {
                        if self.expansion()? {
                            continue;
                        }
                        // In double quotes a backslash only escapes these, and joins lines.
                        if self.peek(0) == Some('\\') {
                            match self.peek(1)? {
                                '\n' => {
                                    self.i += 2;
                                    continue;
                                }
                                '$' | '`' | '"' | '\\' => self.i += 1,
                                _ => {}
                            }
                        }
                        self.push(self.peek(0)?);
                        self.i += 1;
                    }
                    self.i += 1;
                }
                '#' if self.word.is_none() => {
                    while self.peek(0).is_some_and(|c| c != '\n') {
                        self.i += 1;
                    }
                }
                ' ' | '\t' | '\r' => {
                    self.end_word();
                    self.i += 1;
                }
                '<' if self.at("<(") => {
                    self.i += 2;
                    let t = self.inside_parens()?;
                    self.out.nested.push(t);
                    self.push(RUNTIME);
                }
                '<' if self.at("<<<") => {
                    self.stream_number();
                    self.end_word();
                    self.i += 3;
                    self.into = Into::From;
                }
                '<' if self.at("<<") => return None, // a here-document: its lines are not commands
                '<' => {
                    self.stream_number();
                    self.end_word();
                    self.i += 1;
                    self.into = Into::From;
                }
                '>' if self.at(">(") => {
                    self.i += 2;
                    let t = self.inside_parens()?;
                    self.out.nested.push(t);
                    self.push(RUNTIME);
                }
                '>' => {
                    self.stream_number();
                    self.end_word();
                    self.i += 1;
                    while self.at(">") || self.at("|") {
                        self.i += 1;
                    }
                    self.into = if self.at("&") {
                        self.i += 1;
                        Into::Stream
                    } else {
                        Into::To
                    };
                }
                '&' if self.at("&>") => {
                    self.end_word();
                    self.i += 2;
                    while self.at(">") {
                        self.i += 1;
                    }
                    self.into = Into::To;
                }
                '(' if self.word.is_some() && !self.at("()") => {
                    self.i += 1;
                    let list = self.word.as_deref().is_some_and(|w| w.ends_with('='));
                    let t = self.inside_parens()?;
                    if list {
                        // Lines in a list are only blanks - but not inside a `$( )` in it, nor after a `#`.
                        let inner = ["$(", "`", "<(", ">("].iter().any(|x| t.contains(x));
                        if t.contains('#') || (inner && t.contains('\n')) {
                            return None;
                        }
                        // a=(…): words, not a command; what stands in `$( )` in them is one.
                        self.out
                            .nested
                            .push(format!(": {}", t.replace("\\\n", "").replace('\n', " ")));
                        self.push(RUNTIME);
                    } else if glob(&t) {
                        self.push('(');
                        t.chars().for_each(|c| self.push(c));
                        self.push(')');
                    } else {
                        return None;
                    }
                }
                '|' | ';' | '&' | '\n' | '(' | ')' => {
                    self.end_command()?;
                    self.i += 1;
                    self.in_pattern(c);
                }
                _ => {
                    self.push(c);
                    self.i += 1;
                }
            }
        }
        self.end_command()
    }
}

// ---- judging one simple command ---------------------------------------------------------------------------------

/// Only read, whatever their arguments.
const LOOK: &[&str] = &[
    "ls",
    "pwd",
    "cd",
    "cat",
    "head",
    "tail",
    "wc",
    "uniq",
    "cut",
    "tr",
    "grep",
    "egrep",
    "fgrep",
    "rg",
    "stat",
    "file",
    "du",
    "df",
    "ps",
    "top",
    "uptime",
    "whoami",
    "id",
    "cal",
    "ncal",
    "machine",
    "logname",
    "getconf",
    "jobs",
    "dirs",
    "nm",
    "kextstat",
    "pgrep",
    "pidof",
    "whois",
    "cmp",
    "od",
    "join",
    "factor",
    "uuidgen",
    "jot",
    "zipinfo",
    "ffprobe",
    "pdfinfo",
    "zcat",
    "atq",
    "uname",
    "sw_vers",
    "system_profiler",
    "vm_stat",
    "memory_pressure",
    "ioreg",
    "lsof",
    "netstat",
    "ping",
    "dig",
    "host",
    "nslookup",
    "traceroute",
    "which",
    "type",
    "whereis",
    "mdfind",
    "mdls",
    "echo",
    "print",
    "printf",
    "true",
    "false",
    "test",
    "[",
    "[[",
    "((",
    ":",
    "sleep",
    "basename",
    "dirname",
    "realpath",
    "readlink",
    "md5",
    "shasum",
    "sha256sum",
    "cksum",
    "diff",
    "comm",
    "jq",
    "column",
    "nproc",
    "free",
    "lscpu",
    "lsblk",
    "lspci",
    "lsusb",
    "ss",
    "dmesg",
    "locale",
    "last",
    "who",
    "w",
    "bc",
    "expr",
    "strings",
    "hexdump",
    "xxd",
    "tty",
    "groups",
    "users",
    "otool",
    "networkQuality",
    "read",
    "exit",
    "return",
    "local",
    "unset",
    "shift",
    "wait",
    "break",
    "continue",
    "mktemp",
    "fold",
    "nl",
    "tac",
    "rev",
    "paste",
    "seq",
    "yes",
    "dns-sd",
    "iostat",
    "nettop",
    "xmllint",
    "man",
    "lsmod",
    "sensors",
    "lpstat",
    "acpi",
    "vmstat",
];
const SHOW: &[&str] = &["say", "afplay"];
/// Ask every time, whatever their arguments. The first ones also when another program is given their name.
const DANGER_BY_NAME: usize = 20;
const DANGER: &[&str] = &[
    "rm", "rmdir", "unlink", "srm", "shred", "truncate", "kill", "killall", "pkill", "shutdown",
    "reboot", "halt", "poweroff", "sudo", "doas", "su", "chown", "chmod", "chflags", "ssh", "scp",
    "sftp", "rsync", "nc", "ncat", "netcat", "socat", "ftp", "telnet", "crontab", "at", "batch",
    "dd", "source", ".", "trap", "alias", "mail", "sendmail", "nohup", "disown", "xattr", "visudo",
    "passwd", "dscl", "kextload", "nvram", "bless", "eval",
];

fn has(args: &[&str], any: &[&str]) -> bool {
    args.iter().any(|a| any.contains(a))
}

/// The long option `l`, or short for it, as most programs allow: `--outp=a` writes too.
fn is_long(a: &str, l: &str) -> bool {
    let n = a.split('=').next().unwrap_or(a);
    n == l || (n.len() > 4 && n.starts_with("--") && l.starts_with(n))
}

/// `-x` among short options (`-xy`), or an exact long one.
fn opt(args: &[&str], short: &str, long: &[&str]) -> bool {
    args.iter().any(|a| {
        long.iter().any(|l| is_long(a, l))
            || (a.starts_with('-')
                && !a.starts_with("--")
                && a[1..].chars().any(|c| short.contains(c)))
    })
}

fn first_is(args: &[&str], any: &[&str]) -> bool {
    args.first().is_some_and(|a| any.contains(a))
}

fn when(cond: bool, yes: Kind, no: Kind) -> Kind {
    if cond {
        yes
    } else {
        no
    }
}

/// The arguments after the options, options that take a value (`takes`) skipped with it.
fn after_options<'a, 'b>(mut a: &'b [&'a str], takes: &[&str]) -> &'b [&'a str] {
    while let Some(f) = a.first() {
        if !f.starts_with('-') {
            break;
        }
        let n = if takes.contains(f) { 2 } else { 1 };
        a = &a[n.min(a.len())..];
    }
    a
}

/// Does this variable decide which program another one starts, or what words mean? `GIT_EXTERNAL_DIFF='rm x' git diff`
/// ran without any question (2026-12-24).
fn steers(name: &str, value: &str) -> bool {
    // Names are as written, but for zsh's own `path` and `fpath`. (PowerShell's come here in capitals.)
    let n = match name {
        "path" | "fpath" => name.to_ascii_uppercase(),
        _ => name.to_string(),
    };
    let harmless = ["", "cat", "less", "more", "0", "1", "true", "false"];
    if ["GIT_OPTIONAL_LOCKS", "GIT_TERMINAL_PROMPT"].contains(&n.as_str()) {
        return false;
    }
    let always = [
        "PATH",
        "IFS",
        "ENV",
        "BASH_ENV",
        "ZDOTDIR",
        "SHELL",
        "HOME",
        "SHELLOPTS",
        "BASHOPTS",
        "PROMPT_COMMAND",
        "PS4",
        "FPATH",
        "COMSPEC",
        "PATHEXT",
        "PSMODULEPATH",
        "LESSOPEN",
        "LESSCLOSE",
        "NULLCMD",
        "READNULLCMD",
        "NODE_PATH",
        "CLASSPATH",
    ];
    if always.contains(&n.as_str())
        || [
            "DYLD_",
            "LD_",
            "PYTHON",
            "PERL5",
            "RUBY",
            "GIT_CONFIG",
            "NPM_CONFIG_",
            "CARGO_",
            "RUSTC",
        ]
        .iter()
        .any(|p| n.starts_with(p))
    {
        return ![
            "PYTHONUTF8",
            "PYTHONIOENCODING",
            "PYTHONUNBUFFERED",
            "PYTHONWARNINGS",
            "CARGO_TERM_COLOR",
        ]
        .contains(&n.as_str());
    }
    let ends = [
        "PAGER", "EDITOR", "VISUAL", "BROWSER", "ASKPASS", "_COMMAND", "_OPTIONS", "_OPTS",
        "_WRAPPER", "_SSH", "_RSH",
    ];
    (n.starts_with("GIT_")
        || n == "LESS" && value.contains('!')
        || ends.iter().any(|e| n.ends_with(e)))
        && !harmless.contains(&value)
}

/// The command itself, past the shell's words and assignments before it. None: only a list of words (`for x in …`) or
/// nothing; Err: an assignment that decides what the next words mean.
fn bare<'a, 'b>(words: &'b [&'a str]) -> Result<Option<&'b [&'a str]>, ()> {
    let mut w = words;
    while let Some(f) = w.first() {
        if let Some((n, v, _)) = vars::assignment(f) {
            // `IFS=, read a b` says how this one line is split, and nothing after it.
            let splits = f.starts_with("IFS=") && w.get(1) == Some(&"read");
            if !splits && steers(n, v) {
                return Err(());
            }
        } else if *f == "case" && w.get(2).is_some_and(|x| *x != "in") {
            return Err(()); // `case a in(a) rm x`: the pattern stands against the word before it
        } else if ["for", "case", "select"].contains(f) {
            return Ok(None); // a list of words; its body is read as commands of its own
        } else if *f == "function" {
            w = &w[1..]; // and its name
            if w.is_empty() {
                return Ok(None);
            }
        } else if !KEYWORDS.contains(f) {
            return Ok(Some(w));
        }
        w = &w[1..];
    }
    Ok(None)
}

/// Words before a command that are none.
const KEYWORDS: &[&str] = &[
    "if",
    "then",
    "else",
    "elif",
    "fi",
    "do",
    "done",
    "while",
    "until",
    "esac",
    "!",
    "{",
    "}",
    "time",
    "in",
    "coproc",
    "noglob",
    "nocorrect",
    "-",
];

/// The names of the commands it would run, those inside others too; compared with another shell parser
/// (companion/tests/shell_reader.py).
pub fn commands_in(cmd: &str) -> Option<Vec<String>> {
    let r = read(cmd)?;
    let mut out = Vec::new();
    for c in &r.commands {
        let words: Vec<&str> = c.words.iter().map(String::as_str).collect();
        match bare(&words) {
            Ok(Some(w)) => out.push(w[0].to_string()),
            Ok(None) => {}
            Err(()) => return None,
        }
    }
    for n in &r.nested {
        out.extend(commands_in(n)?);
    }
    Some(out)
}

fn simple(words: &[&str], depth: usize) -> Kind {
    if depth > MAX_DEPTH {
        return Danger; // `env env env …`: nobody writes that, and each one is a call deeper
    }
    let w = match bare(words) {
        Ok(Some(w)) => w,
        Ok(None) => return Look,
        Err(()) => return Danger,
    };
    let Some((name, a)) = w.split_first() else {
        return Look;
    };
    // `r*`, `r[m]`, `r!(x)`: a pattern, which may turn out to be any program. `[`, `[[` and `((` are the shell's own.
    let own_sign = ["[", "[["].contains(name) || name.starts_with("((");
    let pattern = name.contains(['*', '?', '[', '(']);
    if name.contains('$') || name.contains(RUNTIME) || (pattern && !own_sign) {
        return Danger; // which program it is, is only known when it runs
    }
    let (dir, p) = name.rsplit_once('/').unwrap_or(("", name));
    // The system's own folders hold what the name says; `~/Downloads/ls` may be anything.
    let own = [
        "",
        "/bin",
        "/sbin",
        "/usr/bin",
        "/usr/sbin",
        "/usr/libexec",
        "/usr/local/bin",
        "/opt/homebrew/bin",
    ];
    if !own.contains(&dir) && !dir.starts_with("/System/") {
        return simple(&[&[p], a].concat(), depth + 1).max(Change);
    }
    let open = |x: &&str| {
        x.starts_with(RUNTIME)
            || x.strip_prefix("${")
                .or(x.strip_prefix('$'))
                .is_some_and(|n| {
                    n.starts_with(|c: char| c.is_ascii_digit() || c == '@' || c == '*')
                })
    };
    if option_or_name(p, a, open) {
        return by_name(p, a, depth).max(Change);
    }
    if ["echo", "print", "printf"].contains(&p) && a.iter().any(|x| in_brackets(x)) {
        return Danger; // `x=$(echo 'a[$(rm y)]')`, for a number to be worked out from
    }
    if LOOK.contains(&p) || p.starts_with("((") {
        // `[[ 'a[$(rm x)]' -eq 1 ]]`: a number is worked out, and what stands in the quotes is run.
        let counts = ["[[", "[", "test", "printf", "read", "unset", "local"].contains(&p)
            || p.starts_with("((");
        let hides = w.iter().any(|x| x.contains("$(") || x.contains('`'));
        return when(counts && hides, Danger, options::of(p, a));
    }
    if ["open", "xdg-open"].contains(&p) {
        return opened(a).max(handed_on(a, depth));
    }
    if SHOW.contains(&p) {
        return Show.max(options::of(p, a));
    }
    if a.len() == 1 && ["--version", "--help"].contains(&a[0]) && !DANGER.contains(&p) {
        return Look; // of a program found by its name: a path of its own was asked about above
    }
    // Options of these do something, and what is only known when it runs may be one: `find . $(cat a.txt)`.
    let could = [
        "find", "sed", "gsed", "git", "sort", "curl", "wget", "yt-dlp",
    ];
    if could.contains(&p) && before_operands(p, a).iter().any(open) {
        return by_name(p, a, depth).max(handed_on(a, depth)).max(Change);
    }
    // These judge the program they start themselves, all of it.
    let starts = [
        "command",
        "nice",
        "env",
        "exec",
        "builtin",
        "caffeinate",
        "arch",
        "timeout",
        "gtimeout",
        "xargs",
    ];
    if starts.contains(&p) || SHELLS.contains(&p) {
        return by_name(p, a, depth);
    }
    by_name(p, a, depth).max(handed_on(a, depth))
}

/// `watch sh -c 'rm x'`, `git -c core.pager= … sh -c …`: whatever the program is, a shell's command among its words is
/// judged as if it stood alone. 60 programs that start others were tried, and nearly all hid it (2026-12-24).
fn handed_on(a: &[&str], depth: usize) -> Kind {
    let mut worst = Look;
    for (i, x) in a.iter().enumerate() {
        if !SHELLS.contains(&x.rsplit('/').next().unwrap_or(x)) {
            continue;
        }
        let rest = &a[i + 1..];
        let options = rest
            .iter()
            .take_while(|x| x.starts_with(['-', '+']))
            .count();
        if rest[..options].iter().any(|x| x.contains('c')) {
            // Only the command's own text, never the words after it again: `sh -c sh -c sh …` grew without limit.
            worst = worst.max(rest.get(options).map_or(Danger, |c| told(c, depth)));
        }
    }
    worst
}

/// The words with which programs of many uses only show something.
const SHOWS: &[(&str, &[&str])] = &[
    (
        "nmcli",
        &[
            "dev status",
            "device status",
            "con show",
            "connection show",
            "general status",
            "dev show",
            "device show",
            "dev wifi",
        ],
    ),
    ("timedatectl", &["", "status", "show"]),
    ("hostnamectl", &["", "status"]),
    ("loginctl", &["", "list-sessions", "list-users"]),
    ("wmctrl", &["-l", "-lG", "-lp", "-d", "-m"]),
    ("xrandr", &["", "--query", "-q"]),
    (
        "xdotool",
        &["getactivewindow", "getmouselocation", "getwindowname"],
    ),
    (
        "pactl",
        &[
            "list",
            "info",
            "get-sink-volume",
            "get-sink-mute",
            "get-default-sink",
        ],
    ),
    ("playerctl", &["status", "metadata", "position", "-l"]),
    (
        "gsettings",
        &["get", "list-schemas", "list-keys", "list-recursively"],
    ),
    ("dpkg", &["-l", "-L", "-s", "-S"]),
    ("rpm", &["-qa", "-qi", "-ql", "-q"]),
    ("unzip", &["-l", "-v", "-Z"]),
    ("gzip", &["-l"]),
    ("shortcuts", &["list"]),
    ("SwitchAudioSource", &["-a", "-c"]),
    ("brightness", &["-l"]),
    ("mdutil", &["-s"]),
    (
        "gh",
        &[
            "pr list",
            "pr view",
            "pr status",
            "issue list",
            "issue view",
            "run list",
            "run view",
            "repo view",
            "repo list",
            "release list",
            "release view",
            "auth status",
            "search repos",
        ],
    ),
    (
        "docker",
        &[
            "ps",
            "images",
            "info",
            "version",
            "stats --no-stream",
            "container ls",
            "image ls",
        ],
    ),
    ("kubectl", &["get", "describe", "version", "top"]),
    ("ollama", &["list", "ps", "show"]),
    ("java", &["-version"]),
    ("xcrun", &["--find", "--show-sdk-path"]),
    ("xcodebuild", &["-version", "-showsdks"]),
];

fn only_looks(p: &str, a: &[&str]) -> bool {
    let said = a.join(" ");
    let mut words = SHOWS.iter().filter(|(n, _)| *n == p).flat_map(|(_, w)| *w);
    words.any(|w| {
        let after = said.strip_prefix(w).filter(|_| !w.is_empty());
        said == *w
            || after.is_some_and(|r| {
                // What follows may say something else again: `mdutil -s -E /` erases, `xdotool getmouselocation key a` types.
                r.starts_with(' ')
                    && !["xdotool", "xrandr"].contains(&p)
                    && !(w.starts_with('-') && r.contains(" -"))
            })
    })
}

/// "$HOME/Documents" is ~/Documents: HOME cannot be made another folder without a question. Only at the beginning, and nothing else open in it.
fn at_home(x: &str) -> String {
    ["$home/", "${home}/"]
        .iter()
        .find_map(|h| x.strip_prefix(h))
        .map_or(x.into(), |rest| format!("~/{rest}"))
}

/// `open`: a page or a document is shown; a script, an installer or a terminal with something to do starts it.
fn opened(a: &[&str]) -> Kind {
    let end = a.iter().position(|x| *x == "--args");
    let given = end.map_or(Look, |i| {
        // A browser started this way hands itself over to whoever asks, or takes a foreign extension along.
        let l = a[i..].join(" ").to_lowercase();
        let over = ["remote-debugging", "load-extension", "disable-web-security"];
        when(over.iter().any(|x| l.contains(x)), Danger, Change)
    });
    let (mut i, mut app, mut worst) = (0, String::new(), Show);
    let words = &a[..end.unwrap_or(a.len())];
    let mut things = Vec::new();
    while i < words.len() {
        match words[i] {
            "-a" | "-b" => {
                app = words.get(i + 1).unwrap_or(&"").to_lowercase();
                i += 1;
            }
            "-s" | "--env" | "-i" | "-o" | "--stdin" | "--stdout" | "--stderr" => {
                worst = Change;
                i += 1;
            }
            x if x.starts_with('-') => {}
            x => things.push(at_home(&x.to_lowercase())),
        }
        i += 1;
    }
    let runs_it = [
        "term",
        "ghostty",
        "kitty",
        "warp",
        "script editor",
        "scripteditor",
        "automator",
        "installer",
    ];
    if !things.is_empty() && runs_it.iter().any(|t| app.contains(t)) {
        return Danger;
    }
    for t in things.iter().chain([&app]) {
        let t = t.trim_end_matches('/');
        let starts = [
            ".command",
            ".tool",
            ".sh",
            ".zsh",
            ".bash",
            ".py",
            ".pl",
            ".rb",
            ".js",
            ".scpt",
            ".scptd",
            ".applescript",
            ".workflow",
            ".action",
            ".terminal",
            ".shortcut",
            ".pkg",
            ".mpkg",
            ".jar",
            ".mobileconfig",
            ".desktop",
            ".fileloc",
            ".inetloc",
            ".run",
            ".appimage",
            ".deb",
            ".rpm",
        ];
        let web = ["https://", "http://"].iter().any(|w| t.starts_with(w));
        worst = worst.max(if web {
            Show
        } else if starts.iter().any(|e| t.ends_with(e)) {
            Danger
        } else if t.contains(['$', RUNTIME])
            || t.contains("://") && !t.starts_with("file://")
            || t.ends_with(".app")
                && t.contains('/')
                && !["/applications/", "/system/"]
                    .iter()
                    .any(|d| t.starts_with(d))
        {
            Change // what it is, is only known when it runs; or an app from anywhere
        } else {
            Show
        });
    }
    worst.max(given)
}

/// sed prints what it changed, unless it writes the file itself (-i, `w`) or, in GNU's, runs something (`1e rm x`, `s/a/b/e`).
fn sed(a: &[&str]) -> Kind {
    let (mut i, mut scripts, mut worst, mut named) = (0, Vec::new(), Look, false);
    while i < a.len() {
        match a[i] {
            "-e" | "--expression" => {
                scripts.push(*a.get(i + 1).unwrap_or(&""));
                named = true;
                i += 1;
            }
            "-l" => i += 1,
            x if x.starts_with("--expression=") => {
                scripts.push(&x[13..]);
                named = true;
            }
            "--version" | "--help" | "--quiet" | "--silent" | "--posix" | "--debug" => {}
            "--regexp-extended" | "--null-data" | "--separate" | "--unbuffered" => {}
            x if x.starts_with('-') && x.len() > 1 => {
                if x.starts_with("--") || !x[1..].chars().all(|c| "nErsuaz".contains(c)) {
                    worst = Change; // -i, -f, or not known
                }
                named |= x.contains('f');
                if x.contains('e') {
                    return Danger; // `-ne '…'`: which word is the script, is not certain
                }
            }
            x if !named && scripts.is_empty() => scripts.push(x),
            _ => {}
        }
        i += 1;
    }
    scripts
        .iter()
        .map(|s| sed_script(s))
        .max()
        .unwrap_or(Look)
        .max(worst)
}

fn sed_script(t: &str) -> Kind {
    let c: Vec<char> = t.chars().collect();
    let (mut k, mut worst) = (0, when(t.contains(RUNTIME), Change, Look));
    // Past the next `d`, a backslash before it respected, and `[…]` too, where it may stand as it is.
    let past = |mut k: usize, d: char, sets: bool| -> Option<usize> {
        let mut set = false;
        loop {
            match *c.get(k)? {
                '\\' => k += 1,
                '[' if sets && !set => {
                    set = true;
                    k += usize::from(c.get(k + 1) == Some(&'^'));
                    k += usize::from(c.get(k + 1) == Some(&']'));
                }
                ']' if set => set = false,
                x if x == d && !set => return Some(k + 1),
                _ => {}
            }
            k += 1;
        }
    };
    while let Some(&x) = c.get(k) {
        k += 1;
        match x {
            ' ' | '\t' | '\n' | ';' | '{' | '}' | '!' | ',' | '$' | '~' | '+' | '0'..='9' => {}
            '/' => match past(k, '/', true) {
                Some(n) => {
                    k = n;
                    while c.get(k).is_some_and(|f| "IM".contains(*f)) {
                        k += 1;
                    }
                }
                None => return Danger,
            },
            's' | 'y' => {
                let Some(&d) = c.get(k) else { return Danger };
                let Some(n) = past(k + 1, d, true).and_then(|n| past(n, d, false)) else {
                    return Danger;
                };
                k = n;
                while let Some(&f) = c.get(k).filter(|f| f.is_ascii_alphanumeric()) {
                    k += 1;
                    match f {
                        'e' => return Danger,
                        'w' => {
                            worst = Change; // the rest of the line is a file's name
                            while c.get(k).is_some_and(|x| *x != '\n') {
                                k += 1;
                            }
                        }
                        _ => {}
                    }
                }
            }
            'p' | 'd' | 'q' | 'Q' | '=' | 'D' | 'G' | 'g' | 'H' | 'h' | 'N' | 'n' | 'P' | 'x'
            | 'l' | 'z' | 'F' => {}
            // Their text, label or file goes to the end of the line.
            'a' | 'i' | 'c' | 'r' | 'R' | 'w' | 'W' => {
                worst = worst.max(when(x == 'w' || x == 'W', Change, Look));
                while c.get(k).is_some_and(|x| *x != '\n') {
                    k += 1;
                }
            }
            'b' | 't' | 'T' | ':' | '#' => {
                while c
                    .get(k)
                    .is_some_and(|y| *y != '\n' && (x == '#' || *y != ';' && *y != '}'))
                {
                    k += 1;
                }
            }
            _ => return Danger, // `e`, or not known
        }
    }
    worst
}

/// awk only reads, unless its program starts a command (`| "sh"`, `system()`) or writes a file (`print > f`). Those signs count
/// outside its strings and patterns only: `index($0,"|")` was taken for a pipe (2026-12-24).
fn awk(a: &[&str]) -> Kind {
    let mut i = 0;
    while let Some(x) = a.get(i).filter(|x| x.starts_with('-') && x.len() > 1) {
        match *x {
            "-F" | "-v" => i += 1,
            "--" => {
                i += 1;
                break;
            }
            x if x.starts_with("-F") || x.starts_with("-v") => {}
            "--version" | "-V" => return Look,
            x if x.starts_with("-e") || x.starts_with("--source") => return Danger, // a program in another place
            _ => return Change, // a program from a file, writing in place
        }
        i += 1;
    }
    let Some(prog) = a.get(i) else { return Look };
    if prog.contains(RUNTIME) {
        return Danger; // part of the program is only known when it runs
    }
    let c: Vec<char> = prog.chars().collect();
    let after_word = |plain: &str| {
        let t = plain.trim_end();
        let at = t
            .rfind(|c: char| !c.is_ascii_alphanumeric() && c != '_')
            .map_or(0, |i| i + 1);
        [
            "print", "printf", "return", "in", "else", "do", "exit", "getline", "case", "BEGIN",
            "END",
        ]
        .contains(&&t[at..])
    };
    let (mut plain, mut k) = (String::new(), 0);
    while k < c.len() {
        let before = plain.trim_end_matches([' ', '\t']).chars().last();
        let end = match c[k] {
            '#' => {
                while c.get(k).is_some_and(|x| *x != '\n') {
                    k += 1;
                }
                continue;
            }
            '"' => '"',
            // A pattern, or a division? After a name, a number or an index it divides, after a word of awk's or a sign it does not.
            '/' if before == Some(')') && c[k + 1..].contains(&'/') => return Danger, // could be both
            '/' if before == Some(')') => {
                plain.push('/'); // a pattern would have to end somewhere
                k += 1;
                continue;
            }
            '/' if !before.is_some_and(|b| b.is_ascii_alphanumeric() || "_]$".contains(b))
                || after_word(&plain) =>
            {
                '/'
            }
            x => {
                plain.push(x);
                k += 1;
                continue;
            }
        };
        k += 1;
        loop {
            match c.get(k) {
                None | Some('\n') => return Danger, // it does not end: read wrongly
                Some('\\') => k += 2,
                Some(x) if *x == end => break,
                Some(_) => k += 1,
            }
        }
        k += 1;
        plain.push('_');
    }
    let words = plain.replace("||", " ");
    // `print a > b` writes, `if (a > b) print` compares: what stands between a print and the end of its statement, outside brackets.
    // A line's end does not always end it (after a comma, in brackets), so it is not taken for one.
    let writes = words.split(['{', '}', ';']).any(|st| {
        st.match_indices("print").any(|(at, _)| {
            let mut deep = 0;
            st[at..].chars().any(|x| {
                deep += i32::from(x == '(') - i32::from(x == ')');
                x == '>' && deep <= 0
            })
        })
    });
    let starts = ["|", "system", "getline", "@", "close(", "fflush"]
        .iter()
        .any(|x| words.contains(x));
    when(writes || starts, Danger, Look)
}

/// `python3 -c …`, `perl -e …`: a program in a line, read only for what it must not do unasked.
fn program(p: &str, a: &[&str]) -> Kind {
    if first_is(a, &["--version", "-V", "-v", "--help"]) && a.len() == 1 {
        return Look;
    }
    // Asking which system or computer this is, starts nothing.
    let l = a
        .join(" ")
        .to_lowercase()
        .replace("platform.system", "")
        .replace("socket.gethostname", "");
    let does = [
        "remove",
        "unlink",
        "rmtree",
        "rmdir",
        "rmsync",
        ".rm(",
        " rm ",
        "'rm ",
        "\"rm ",
        "(rm ",
        "delete",
        "truncate",
        "system",
        "exec",
        "spawn",
        "popen",
        "subprocess",
        "child_process",
        ".kill",
        "killpg",
        "kill(",
        "kill ",
        "eval",
        "ctypes",
        "shutil",
        "socket",
        "requests",
        "urllib.request",
        "urllib2",
        "urlopen",
        "urlretrieve",
        "http.client",
        "http.server",
        "httpx",
        "aiohttp",
        "http.get",
        "https.get",
        "http.request",
        "https.request",
        "net::http",
        "open-uri",
        "lwp",
        "smtp",
        "fetch(",
        "b64decode",
        "atob(",
        "__import__",
        "importlib",
        "chmod",
        "chown",
    ];
    // Between backticks Perl, Ruby and PHP run a command; in JavaScript it is only text.
    let runs = ["ruby", "perl", "php"].contains(&p)
        && ["`", "%x(", "%x[", "%x{", "qx"]
            .iter()
            .any(|d| l.contains(d));
    let inline = p == "php" && has(a, &["-r"])
        || a.iter().any(|x| {
            x.starts_with('-') && !x.starts_with("--") && x.contains(['c', 'e', 'p', 'E'])
        })
        || has(a, &["--eval", "--print"]);
    when(
        inline && (runs || does.iter().any(|d| l.replace("skill", "").contains(d))),
        Danger,
        Change,
    )
}

/// What a shell is told to run.
fn told(c: &str, depth: usize) -> Kind {
    when(c.contains(['$', RUNTIME]), Danger, Look).max(judge(c, depth + 1).kind)
}

const SHELLS: &[&str] = &["sh", "bash", "zsh", "dash", "ksh", "fish", "csh", "tcsh"];

fn by_name(p: &str, a: &[&str], depth: usize) -> Kind {
    let all = a.join(" ");
    match p {
        "command" | "nice" | "env" | "exec" | "builtin" | "caffeinate" => {
            if first_is(a, &["-v", "-V"]) {
                return Look;
            }
            simple(after_options(a, &["-n", "-u", "-t", "-w"]), depth + 1)
        }
        // Alone it names the processor; else it starts the program after it.
        "arch" => simple(after_options(a, &["-e", "-d"]), depth + 1),
        "timeout" | "gtimeout" => {
            let rest = after_options(a, &["-k", "-s"]);
            simple(rest.get(1..).unwrap_or(&[]), depth + 1)
        }
        "xargs" => {
            let rest = after_options(
                a,
                &["-n", "-I", "-P", "-L", "-s", "-J", "-R", "-d", "-a", "-E"],
            );
            // Then come the words it reads; with -I where the sign stands.
            let unknown = RUNTIME.to_string();
            let sign = a.iter().enumerate().find_map(|(i, x)| {
                let s = x.strip_prefix("-I").or(x.strip_prefix("-J"))?;
                if s.is_empty() {
                    a.get(i + 1).copied()
                } else {
                    Some(s)
                }
            });
            let mut all: Vec<String> = rest.iter().map(|x| x.to_string()).collect();
            match sign {
                Some(s) => all.iter_mut().for_each(|x| *x = x.replace(s, &unknown)),
                None => all.push(unknown),
            }
            let all: Vec<&str> = all.iter().map(String::as_str).collect();
            when(rest.is_empty(), Look, simple(&all, depth + 1))
        }
        _ if SHELLS.contains(&p) => {
            match a.iter().position(|x| x.starts_with('-') && x.contains('c')) {
                Some(i) => a.get(i + 1).map_or(Danger, |c| told(c, depth)),
                None => when(a.is_empty(), Danger, Change), // no argument: runs whatever is piped into it
            }
        }
        "find" => {
            if has(a, &["-delete", "-fprint", "-fprintf", "-fls", "-fprint0"]) {
                return Danger;
            }
            // Each `-exec … ;` once, up to its own end: `find . -exec find . -exec …` grew without limit.
            let runs = ["-exec", "-execdir", "-ok", "-okdir"];
            let (mut i, mut worst) = (0, Look);
            while i < a.len() {
                if !runs.contains(&a[i]) {
                    i += 1;
                    continue;
                }
                let from = i + 1;
                i = from;
                while i < a.len() && a[i] != ";" && !(a[i] == "+" && i > from) {
                    i += 1;
                }
                worst = worst.max(simple(&a[from..i], depth + 1));
            }
            worst
        }
        "mkfs" | "mkfs.ext4" | "newfs" | "fdisk" | "gdisk" | "parted" | "wipefs" => Never,
        "security" => when(
            first_is(a, &["list-keychains", "find-identity"]),
            Look,
            Never,
        ),
        "csrutil" => when(first_is(a, &["status"]), Look, Never),
        "spctl" => when(
            all.contains("disable"),
            Never,
            when(first_is(a, &["--status", "-a", "--assess"]), Look, Danger),
        ),
        "diskutil" => {
            if first_is(a, &["list", "info", "activity"]) || all.starts_with("apfs list") {
                Look
            } else {
                let l = all.to_lowercase();
                when(
                    l.contains("erase") || l.contains("partition") || l.contains("delete"),
                    Never,
                    Danger,
                )
            }
        }
        "sort" => when(opt(a, "o", &["--output"]), Change, Look).max(options::of(p, a)),
        "tee" => when(
            a.iter()
                .filter(|x| !x.starts_with('-'))
                .all(|x| scratch(x) || *x == "/dev/null"),
            Look,
            Change,
        ),
        "sed" | "gsed" => sed(a),
        "awk" | "gawk" | "mawk" | "nawk" => awk(a),
        "date" | "hostname" | "sysctl" | "mount" => {
            let sets = match p {
                "date" => {
                    // -j only works a date out, -r shows a given one.
                    let shows = has(a, &["-r", "-j"]) || a.iter().any(|x| x.starts_with("-j"));
                    let digits = a.iter().any(|x| {
                        !x.starts_with(['+', '-'])
                            && x.chars().all(|c| c.is_ascii_digit() || c == '.')
                    });
                    (!shows && (digits || has(a, &["-f"])))
                        || has(a, &["-s"])
                        || all.contains("--set")
                }
                "sysctl" => has(a, &["-w"]) || a.iter().any(|x| x.contains('=')),
                "hostname" => a.iter().any(|x| !x.starts_with('-')),
                _ => !a.is_empty(),
            };
            when(sets, Danger, Look)
        }
        "curl" | "wget" => {
            // -XGET is no option T.
            let options: Vec<&str> = a.iter().copied().filter(|x| !x.starts_with("-X")).collect();
            let sends =
                opt(
                    &options,
                    "dFT",
                    &[
                        "--data",
                        "--data-raw",
                        "--data-binary",
                        "--data-urlencode",
                        "--form",
                        "--form-string",
                        "--upload-file",
                        "--json",
                        "--post-data",
                        "--post-file",
                        "--method",
                        "--body-data",
                        "--body-file",
                    ],
                ) || a.windows(2).any(|x| {
                    ["-X", "--request"].contains(&x[0]) && !["GET", "HEAD"].contains(&x[1])
                }) || a.iter().any(|x| {
                    x.starts_with("-X") && x.len() > 2 && !["-XGET", "-XHEAD"].contains(x)
                }) || opt(a, "K", &["--config"]);
            // A read of the person's files or secrets carried out in the address itself.
            let leaks = a.iter().any(|x| x.contains(RUNTIME) && x.contains("://"));
            let target = a
                .windows(2)
                .find(|x| {
                    x[0] == "--output"
                        || (x[0].starts_with('-')
                            && !x[0].starts_with("--")
                            && x[0].ends_with(if p == "curl" { 'o' } else { 'O' }))
                })
                .map(|x| x[1]);
            let saves = match target {
                Some(t) => !(t == "/dev/null" || t == "-" || scratch(t)),
                None => p == "wget" || opt(a, "O", &["--remote-name", "--remote-name-all"]),
            };
            when(sends, Danger, when(saves || leaks, Change, Look)).max(options::of(p, a))
        }
        // Lines into a variable; -C runs a command for them.
        "mapfile" | "readarray" => when(opt(a, "C", &[]), Danger, Look),
        "yt-dlp" => {
            let only = a.iter().any(|x| {
                [
                    "--flat-playlist",
                    "--print",
                    "--simulate",
                    "--dump-json",
                    "--dump-single-json",
                    "-s",
                    "-j",
                    "-J",
                    "-F",
                ]
                .contains(x)
                    || x.starts_with("--get-")
                    || x.starts_with("--list-")
            });
            when(
                all.contains("--exec"),
                Danger,
                when(only && !all.contains("--no-simulate"), Look, Change),
            )
            .max(options::of(p, a))
        }
        "osascript" => {
            let l = all.to_lowercase();
            let any = |x: &[&str]| x.iter().any(|t| l.contains(t));
            if any(&[
                "do shell script",
                "delete",
                "empty",
                "shut down",
                "restart",
                "log out",
                "erase",
                "send",
                "password",
                "run script",
                "load script",
            ]) {
                Danger
            } else if any(&[
                "click",
                "keystroke",
                "display dialog",
                "display alert",
                "choose ",
                "key code",
                "save",
                "duplicate",
                "move ",
            ]) {
                Change
            } else if any(&[
                "set volume",
                "open location",
                "activate",
                "play",
                "pause",
                "next track",
                "previous track",
                "make new tab",
                "make new window",
                "set url",
                "display ",
            ]) {
                Show
            } else if any(&["set ", "make ", "quit", "close"]) {
                Change
            } else {
                when(any(&["get ", "return ", "name of", "count "]), Look, Change)
            }
        }
        "defaults" => match a.iter().find(|x| !["-currentHost"].contains(x)) {
            Some(&"read") | Some(&"read-type") | Some(&"domains") | Some(&"find") => Look,
            Some(&"delete") => Danger,
            _ => Change,
        },
        "git" => {
            let g = after_options(a, &["-C", "-c", "--git-dir", "--work-tree"]);
            let rest = g.get(1..).unwrap_or(&[]);
            // `-c core.fsmonitor=x status` starts x: only settings that are about how it looks.
            let before = &a[..a.len() - g.len()];
            let plain = [
                "color.",
                "core.quotepath=",
                "log.",
                "column.",
                "core.abbrev=",
                "advice.",
            ];
            let other = before.iter().enumerate().any(|(i, x)| {
                let set = match *x {
                    "-c" => before.get(i + 1).copied(),
                    x => x.strip_prefix("-c"),
                };
                set.is_some_and(|s| !plain.iter().any(|p| s.to_lowercase().starts_with(p)))
                    || x.starts_with("--exec-path=")
                    || x.starts_with("--config-env")
            });
            if other {
                return Danger;
            }
            match g.first().copied().unwrap_or("") {
                "" | "status" | "log" | "diff" | "show" | "blame" | "ls-files" | "rev-parse"
                | "describe" | "shortlog"
                    if !opt(rest, "", &["--output", "--ext-diff"]) =>
                {
                    Look
                }
                "branch" | "remote" | "tag" | "stash" => when(
                    // `git stash` alone puts the person's changes away.
                    !(a.contains(&"stash") && rest.is_empty())
                        && rest.iter().all(|x| {
                            ["-a", "-v", "-vv", "-r", "-l", "--list", "list", "show"].contains(x)
                        }),
                    Look,
                    Danger,
                ),
                "push" | "clean" | "config" => Danger,
                "reset" if rest.contains(&"--hard") => Danger,
                _ => Change,
            }
        }
        "brew" | "port" | "npm" | "pip" | "pip3" | "cargo" | "apt" | "apt-get" | "dnf"
        | "pacman" | "snap" | "flatpak" => {
            if first_is(
                a,
                &[
                    "list",
                    "info",
                    "search",
                    "outdated",
                    "--version",
                    "doctor",
                    "leaves",
                    "deps",
                    "show",
                    "view",
                    "ls",
                    "freeze",
                ],
            ) {
                Look
            } else {
                when(
                    first_is(
                        a,
                        &[
                            "uninstall",
                            "remove",
                            "rm",
                            "purge",
                            "autoremove",
                            "publish",
                            "cleanup",
                        ],
                    ),
                    Danger,
                    Change,
                )
            }
        }
        "launchctl" | "systemctl" | "service" => when(
            first_is(
                a,
                &[
                    "list",
                    "print",
                    "blame",
                    "status",
                    "list-units",
                    "is-active",
                    "is-enabled",
                    "show",
                    "list-timers",
                    "--status-all",
                ],
            ) && !all.contains(" start")
                && !all.contains(" stop")
                && !all.contains("restart"),
            Look,
            Danger,
        ),
        "journalctl" | "log" => when(
            all.contains("--vacuum")
                || all.contains("--rotate")
                || first_is(a, &["erase", "config", "collect"]),
            Danger,
            Look,
        ),
        "networksetup" => when(
            a.first().is_some_and(|x| {
                ["-get", "-list", "-show", "-is"]
                    .iter()
                    .any(|p| x.starts_with(p))
            }),
            Look,
            Danger,
        ),
        "scutil" => when(
            all.contains("--set"),
            Change,
            when(a.is_empty(), Danger, Look),
        ),
        "pmset" => when(first_is(a, &["-g"]), Look, Danger),
        "lsappinfo" => when(
            a.is_empty() || first_is(a, &["info", "front", "list", "find", "visibleProcessList"]),
            Look,
            Change,
        ),
        "softwareupdate" => when(first_is(a, &["-l", "--list", "--history"]), Look, Danger),
        "route" => when(a.contains(&"get"), Look, Danger),
        "ip" => when(
            has(
                a,
                &[
                    "add", "del", "delete", "set", "flush", "replace", "change", "up", "down",
                ],
            ),
            Danger,
            Look,
        ),
        "arp" | "ndp" => when(opt(a, "ds", &[]), Danger, Look),
        "ifconfig" => when(
            a.iter().filter(|x| !x.starts_with('-')).count() > 1,
            Danger,
            Look,
        ),
        "ipconfig" => when(
            first_is(
                a,
                &[
                    "getifaddr",
                    "getoption",
                    "getpacket",
                    "getsummary",
                    "ifcount",
                    "waitall",
                ],
            ),
            Look,
            Danger,
        ),
        "tmutil" => when(
            a.first().is_some_and(|x| {
                ["list", "latest", "status", "destinationinfo"]
                    .iter()
                    .any(|p| x.starts_with(p))
            }),
            Look,
            Danger,
        ),
        "fdesetup" => when(first_is(a, &["status"]), Look, Danger),
        "sips" => when(
            opt(a, "g", &["--getProperty"]) && !opt(a, "sozZ", &["--out", "--setProperty"]),
            Look,
            Change,
        ),
        "plutil" => when(first_is(a, &["-p", "-lint"]), Look, Change),
        "codesign" => when(
            opt(a, "dv", &["--display", "--verify"]) && !opt(a, "sf", &["--sign", "--force"]),
            Look,
            Change,
        ),
        // `export PAGER` alone hands on what was set before it, which was judged there.
        "export" | "set" | "typeset" | "declare" | "local" | "readonly" => when(
            a.iter()
                .any(|x| x.split_once('=').is_some_and(|(n, v)| steers(n, v))),
            Danger,
            Look,
        ),
        "python3" | "python" | "node" | "ruby" | "perl" | "php" => program(p, a),
        "sqlite3" => {
            let l = all.to_lowercase();
            let does = [
                "delete ",
                "drop ",
                "alter ",
                ".shell",
                ".system",
                "load_extension",
                "writefile",
            ];
            when(does.iter().any(|d| l.contains(d)), Danger, Change)
        }
        // The Dock and its like start again by themselves: how a changed setting is made to show.
        "killall"
            if !a.is_empty()
                && a.iter()
                    .all(|x| ["Dock", "Finder", "SystemUIServer", "ControlCenter"].contains(x)) =>
        {
            Change
        }
        "cancel" | "lprm" => Danger,
        "crontab" if a == ["-l"] => Look,
        "xattr" if a.len() == 1 || first_is(a, &["-l"]) => Look,
        "dscl" if a.len() > 1 && a[0] == "." && ["-list", "-read"].contains(&a[1]) => Look,
        "xcode-select" if a == ["-p"] => Look,
        "ulimit" if a == ["-a"] => Look,
        "umask" if a.is_empty() => Look,
        _ if DANGER.contains(&p) => {
            // Erasing everything, or a disk: never, not even with a yes.
            let whole = [
                "/", "/*", "~", "~/", "~/*", "$HOME", "$HOME/", "$HOME/*", "${HOME}", "/Users",
                "/home",
            ];
            let gone = match p {
                "rm" => opt(a, "rR", &["--recursive"]) && has(a, &whole),
                "dd" => a
                    .iter()
                    .any(|x| x.starts_with("of=/dev/") && *x != "of=/dev/null"),
                "sudo" | "doas" => {
                    simple(after_options(a, &["-u", "-g", "-p"]), depth + 1) == Never
                }
                _ => false,
            };
            when(gone, Never, Danger)
        }
        _ if only_looks(p, a) => Look,
        // `kubectl delete x`, `gh repo delete x`: whatever the program, it says what it does.
        _ if a.iter().any(|x| {
            let w = x.trim_start_matches('-');
            [
                "delete",
                "remove",
                "rm",
                "destroy",
                "prune",
                "purge",
                "uninstall",
                "erase",
                "wipe",
                "drop",
                "terminate",
            ]
            .contains(&w)
        }) =>
        {
            Danger
        }
        // An unknown program that is handed the name of a dangerous one probably runs it: setsid rm x, parallel kill.
        _ => when(
            // `watch 'rm x'` too: some take the whole command as one word.
            a.iter().any(|x| {
                let first = x.split_whitespace().next().unwrap_or(x);
                DANGER[..DANGER_BY_NAME].contains(&first.rsplit('/').next().unwrap_or(first))
            }),
            Danger,
            Change,
        ),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn list() -> Vec<(Kind, String)> {
        let v: serde_json::Value =
            serde_json::from_str(include_str!("../../../../tests/vectors/ask_policy_sh.json"))
                .unwrap();
        let mut out = Vec::new();
        for k in [Look, Show, Change, Danger, Never] {
            let name = serde_json::to_value(k).unwrap();
            for c in v[name.as_str().unwrap()].as_array().unwrap() {
                out.push((k, c.as_str().unwrap().to_string()));
            }
        }
        out
    }

    #[test]
    fn short_for_a_long_option_is_that_option() {
        assert!(is_long("--outp=a", "--output") && is_long("--output", "--output"));
        assert!(!is_long("--ou", "--output") && !is_long("--outputs", "--output"));
    }

    /// Every argument that makes an example more than a look, in turn known only when it runs: it could still be that one.
    /// Found 20 programs that let it pass, 2026-12-24.
    #[test]
    fn what_is_filled_in_is_never_taken_for_harmless() {
        let try_all = |file: &str,
                       before: &str,
                       v: &str,
                       judge: &dyn Fn(&str) -> Verdict,
                       but: &dyn Fn(&str) -> bool| {
            let all: serde_json::Value = serde_json::from_str(file).unwrap();
            let (mut tried, mut passed) = (0, Vec::new());
            for kind in ["change", "danger", "never"] {
                for c in all[kind]
                    .as_array()
                    .unwrap()
                    .iter()
                    .filter_map(|c| c.as_str())
                {
                    if c.contains(|x: char| ";|&<>\n\r`(){}$'\"\\‘’–@%".contains(x)) || but(c)
                    {
                        continue;
                    }
                    let w: Vec<&str> = c.split(' ').collect();
                    for i in 1..w.len() {
                        let mut t = w.clone();
                        t[i] = v;
                        let t = format!("{before}{}", t.join(" "));
                        tried += 1;
                        if judge(&t).kind < Change {
                            passed.push(format!("{c}  ->  {t}"));
                        }
                    }
                }
            }
            assert!(tried > 200, "{tried}");
            assert!(passed.is_empty(), "{passed:#?}");
        };
        // Which file is read cannot be known; reading is a look.
        try_all(
            include_str!("../../../../tests/vectors/ask_policy_sh.json"),
            "V=$(cat f); ",
            "\"$V\"",
            &shell,
            &|c| c.starts_with("cat "),
        );
        // PowerShell's own commands never take a parameter's name from a variable.
        try_all(
            include_str!("../../../../tests/vectors/ask_policy_ps.json"),
            "$v = Get-Content f; ",
            "$v",
            &powershell::judge,
            &|c| {
                let n = c.split(' ').next().unwrap();
                n.starts_with("Get-")
                    || ["Start-Process", "iwr", "ls", "cat", "echo", "1"].contains(&n)
            },
        );
    }

    /// `2>x case a in b | reboot)`: a program named "case", and its output goes to reboot, which runs (GitHub, 2026-12-30).
    #[test]
    fn behind_a_redirection_no_word_is_a_keyword() {
        for cmd in [
            "(2>echo case x in a | reboot)",
            "(2>&1 case x in a | reboot)",
            "(<a case x in a | reboot)",
            "ls | 2>a case x in a | reboot",
            "2>a if ls",
            "2>&1 { ls",
            ">/tmp/a while ls",
            "2>&1 ! ls",
        ] {
            assert!(shell(cmd).kind >= Change, "{cmd}: {:?}", shell(cmd));
        }
        // What people write stays as it is.
        for cmd in [
            "2>/dev/null ls",
            "ls 2>&1 | head",
            "2>&1 A=1 ls",
            "if ls 2>/dev/null; then ls; fi",
            "for i in 1 2; do ls $i 2>/dev/null; done 2>&1 | head",
            "case a in a | b) ls 2>&1;; esac",
            "{ ls; } 2>&1; { ls; }",
            "ls 2>&1\nif ls; then ls; fi",
        ] {
            assert_eq!(shell(cmd).kind, Look, "{cmd}: {:?}", shell(cmd));
        }
    }

    #[test]
    fn the_reason_says_when_only_a_filled_in_value_made_it_a_change() {
        for (cmd, open) in [
            (r#"U=$(ls); yt-dlp --flat-playlist "$U/streams""#, true),
            (r#"yt-dlp --flat-playlist "$(ls)/streams""#, true),
            (r#"F=$(ls); sort "$F""#, true),
            (
                r#"U=$(ls); yt-dlp --flat-playlist "https://www.youtube.com/$U/streams""#,
                false,
            ),
            (r#"F=$(ls); mkdir "$F""#, false),
            (r#"F=$(ls); git commit "$F""#, false),
            (r#"F=$(ls); rm "$F""#, false),
            ("mkdir a", false),
            ("ls", false),
        ] {
            let v = shell(cmd);
            assert_eq!(v.open(), open, "{cmd}: {v:?}");
            assert!(!open || v.kind == Change, "still needs a yes: {cmd}");
        }
        for (cmd, open) in [
            ("$u = Get-Date; sort.exe $u", true),
            ("$u = Get-Date; sort.exe .\\$u", false),
            ("$u = Get-Date; New-Item $u", false),
        ] {
            let v = powershell::judge(cmd);
            assert_eq!(v.open(), open, "{cmd}: {v:?}");
        }
    }

    #[test]
    fn applescript_that_talks_to_another_app_is_known() {
        for yes in [
            "osascript -e 'tell application \"Google Chrome\" to get URL of active tab of front window'",
            "osascript -e 'tell app \"Finder\" to get name of front window'",
            "/usr/bin/osascript -e 'tell application id \"com.apple.Music\" to pause'",
            "osascript -l JavaScript -e 'Application(\"Google Chrome\").windows[0].activeTab.url()'",
            "osascript -e 'tell application \"System Events\" to get name of every process'",
            "sleep 3; X=$(osascript -e 'tell application \"Safari\" to get URL of front document'); echo $X",
            "for a in 1 2; do osascript -e 'name of application \"Music\"'; done",
        ] {
            assert!(controls_an_app(yes), "{yes}");
        }
        for no in [
            "osascript -e 'set volume output volume 40'",
            "osascript -e 'output volume of (get volume settings)'",
            "open -a 'Google Chrome' https://example.com",
            "ls /Applications | grep -i application",
            "echo 'use osascript to tell application x'",
            "pmset -g assertions",
        ] {
            assert!(!controls_an_app(no), "{no}");
        }
    }

    #[test]
    fn every_listed_command_is_judged_as_listed() {
        let l = list();
        assert!(l.len() > 120, "{} commands", l.len());
        let wrong: Vec<String> = l
            .iter()
            .filter(|(k, c)| shell(c).kind != *k)
            .map(|(k, c)| format!("{c}\n    want {k:?}, got {:?}", shell(c)))
            .collect();
        assert!(
            wrong.is_empty(),
            "{} of {}:\n{}",
            wrong.len(),
            l.len(),
            wrong.join("\n")
        );
    }

    #[test]
    fn hiding_a_dangerous_command_never_makes_it_harmless() {
        // Each dangerous one, in every wrapping a shell offers: at least as serious as on its own.
        let bad: Vec<(Kind, String)> = list()
            .into_iter()
            .filter(|(k, c)| *k >= Danger && read(c).is_some())
            .collect();
        for (k, c) in &bad {
            let q = c
                .replace('\\', "\\\\")
                .replace('"', "\\\"")
                .replace('$', "\\$")
                .replace('`', "\\`");
            for w in [
                format!("ls; {c}"),
                format!("ls && {c}"),
                format!("true || {c}"),
                format!("ls | {c}"),
                format!("ls & {c}"),
                format!("ls\n{c}"),
                format!("({c})"),
                format!("{{ {c}; }}"),
                format!("if true; then {c}; fi"),
                format!("for i in 1; do {c}; done"),
                format!("echo $({c})"),
                format!("echo \"$({c})\""),
                format!("X=$({c})"),
                format!("cat <({c})"),
                format!("echo ${{A:-$({c})}}"),
                format!("bash -c \"{q}\""),
                format!("A=1 {c}"),
                format!("ls # harmless\n{c}"),
            ] {
                assert!(
                    shell(&w).kind >= (*k).min(Danger),
                    "{w}\n  is {:?}",
                    shell(&w)
                );
            }
        }
    }

    /// "Deleting is always asked again" holds through whatever starts it.
    #[test]
    fn a_delete_handed_to_another_program_is_asked_about() {
        let by = [
            "stdbuf -o0",
            "setsid",
            "script -q /dev/null",
            "watch",
            "parallel",
            "taskpolicy -b",
            "flock /tmp/l",
            "strace",
            "gdb --args",
            "tmux new",
            "screen -dm",
            "unbuffer",
            "expect -c",
            "entr",
            "systemd-run",
            "busybox",
            "hyperfine",
            "sandbox-exec -p x",
            "open -a Terminal",
            "make SHELL=",
            "npx",
            "uvx",
            "docker run x",
            "chroot /",
            "git -c core.pager=",
            "make",
            "npm exec",
            "perl -e",
            "osascript -e",
            "python3 -c",
            "sqlite3 x",
            "arch",
            "arch -x86_64",
            "caffeinate -i",
            "timeout 5",
            "time",
            "nice -n 5",
            "env A=1",
            "xargs",
            "xargs -n 1",
            "brew",
            "defaults",
            "launchctl asuser 1",
            "swift",
            "go run",
            "cargo run --",
            "ffmpeg",
            "a-program-nobody-knows",
        ];
        for b in by {
            for sh in ["sh", "/bin/zsh", "bash -l", "ksh"] {
                let c = format!("{b} {sh} -c 'ls; rm x'");
                assert!(shell(&c).kind >= Danger, "{c}: {:?}", shell(&c));
            }
        }
    }

    #[test]
    fn it_reads_what_another_parser_reads() {
        let v: serde_json::Value =
            serde_json::from_str(include_str!("../../../../tests/vectors/shell_reader.json"))
                .unwrap();
        let (read, unread) = (
            v["read"].as_array().unwrap(),
            v["unread"].as_array().unwrap(),
        );
        assert!(read.len() >= 500 && unread.len() >= 100);
        for e in read {
            let t = e["t"].as_str().unwrap();
            assert_eq!(serde_json::json!(commands_in(t)), e["names"], "{t}");
        }
        for t in unread {
            let t = t.as_str().unwrap();
            assert!(commands_in(t).is_none() && shell(t).kind >= Danger, "{t}");
        }
    }

    #[test]
    fn too_deep_is_asked_about_and_as_deep_as_people_write_is_not() {
        let nest =
            |n: usize, inner: &str| (0..n).fold(inner.to_string(), |c, _| format!("echo $({c})"));
        assert_eq!(shell(&nest(MAX_DEPTH, "ls")).kind, Look);
        assert_eq!(shell(&nest(MAX_DEPTH + 1, "ls")).kind, Danger);
        assert_eq!(shell(&nest(3, "rm x")).kind, Danger);
        // `sh -c` counts too, inside and outside.
        assert_eq!(shell("bash -c \"bash -c 'ls'\"").kind, Look);
    }

    /// The longest command taken is 4,000 characters; threads of the app have 2 MB of stack, this one half a megabyte.
    #[test]
    fn a_thousand_of_anything_in_a_row_is_judged_and_never_a_crash() {
        let t = std::thread::Builder::new()
            .stack_size(512 * 1024)
            .spawn(|| {
                let t = std::time::Instant::now();
                for unit in [
                    "env ",
                    "nice ",
                    "exec ",
                    "command ",
                    "timeout 1 ",
                    "xargs ",
                    "sudo ",
                    "! ",
                    "{ ",
                    "A=1 ",
                    "find . -exec ",
                    "(",
                    "$(",
                    "`",
                    "\"$(",
                    "<(",
                    "${a:-",
                    "bash -c ",
                    "\\",
                ] {
                    let c = format!("{}rm x", unit.repeat(4000 / unit.len()));
                    assert!(shell(&c).kind >= Change, "{unit}");
                    assert!(t.elapsed().as_secs() < 20, "{unit}: it takes for ever");
                    let _ = super::powershell::judge(&c); // other words there: only that it answers
                }
                for unit in [
                    "(", "$(", "@(", "@{a=", "{", "& ", "if(1){", "\"$(", "[int](", "$x[", "1,",
                    "!", "- ",
                ] {
                    let c = format!("{}rm x", unit.repeat(4000 / unit.len()));
                    assert!(
                        super::powershell::judge(&c).kind >= Change,
                        "PowerShell: {unit}"
                    );
                }
            });
        t.unwrap().join().expect("judged");
    }

    #[test]
    fn the_first_of_the_worst_is_named() {
        assert_eq!(shell("rm a; rm b").why, "rm a");
        assert_eq!(shell("ls; touch a; rm b; touch c").why, "rm b");
    }

    #[test]
    fn this_computers_own_shell_decides() {
        if cfg!(windows) {
            assert!(here_reads_web("iwr https://a.b") && !here_reads_web("Get-Date"));
        } else {
            assert!(here_reads_web("curl https://a.b") && !here_reads_web("ls"));
        }
    }

    #[test]
    fn only_what_could_not_be_read_goes_back_to_the_ai() {
        assert!(
            shell("cat <<E\nx\nE").unread() && super::powershell::judge("class A { }").unread()
        );
        for v in [
            shell("rm x"),
            shell("eval x"),
            shell("ls"),
            super::powershell::judge("Remove-Item x"),
        ] {
            assert!(!v.unread(), "{v:?}");
        }
        assert_eq!(commands_in("a${b}c d"), Some(vec!["a${b}c".to_string()]));
    }

    #[test]
    fn what_cannot_be_read_is_dangerous() {
        for c in [
            "echo 'x",
            "echo \"x",
            "echo $(ls",
            "echo `ls",
            "cat <<EOF\nrm x\nEOF",
            "echo ${x",
            "ls >",
        ] {
            assert_eq!(shell(c).kind, Danger, "{c}");
        }
    }

    #[test]
    fn the_reason_names_the_part_that_decided() {
        assert_eq!(shell("ls; rm notes.txt; df").why, "rm notes.txt");
        assert_eq!(shell("echo hi > ~/a.txt").why, "writes to ~/a.txt");
    }

    #[test]
    fn the_home_folder_by_its_name_is_opened_like_the_one_with_a_tilde() {
        for c in [
            r#"open "$HOME/Documents""#,
            "open ${HOME}/Downloads",
            r#"open -a Finder "$HOME/Documents/a b.pdf""#,
        ] {
            assert_eq!(shell(c).kind, Kind::Show, "{c}");
        }
        for c in [
            r#"open "$HOME/$X""#,
            r#"open "$HOME/a.command""#,
            r#"open "$HOME/Evil.app""#,
            r#"open "$HOMEX/Documents""#,
            r#"open "$X/$HOME/Documents""#,
            r#"HOME=/tmp/x; open "$HOME/Documents""#,
            r#"open "$HOME/$(rm -rf x)""#,
            r#"rm "$HOME/Documents""#,
        ] {
            assert!(shell(c).kind >= Kind::Change, "{c}");
        }
    }

    #[test]
    fn reading_the_web_is_noticed() {
        assert!(reads_web("X=$(curl -s https://a.b); echo $X"));
        assert!(reads_web("ls | xargs curl"));
        assert!(!reads_web("ls -la; df"));
    }
}
