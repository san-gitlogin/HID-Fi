//! Windows PowerShell 5.1, for the policy. Read as PowerShell reads it: a statement is a command (`Remove-Item x`) or an
//! expression (`$f.Delete()`, `[IO.File]::Delete('x')`), and both can do harm. Anything outside the part of the language
//! read here - here-strings, splatting, member names made up at run time, curly quotes - is not read, so it is asked about.

use super::cmdlets::{cast_is_plain, command, method, program, static_member, TYPES};
use super::{Kind, Kind::*, Verdict, MAX_DEPTH, RUNTIME, UNREAD};

pub fn judge(cmd: &str) -> Verdict {
    let danger = |why: &str| Verdict {
        kind: Danger,
        why: why.into(),
    };
    let Some(r) = read(cmd) else {
        return danger(UNREAD);
    };
    let mut worst = Verdict {
        kind: Look,
        why: String::new(),
    };
    let commands = r.commands.iter().map(|c| {
        super::verdict(command(c, 0), c, |w| {
            command(&w.iter().map(|x| x.to_string()).collect::<Vec<_>>(), 0)
        })
    });
    for v in r.found.iter().cloned().chain(commands) {
        if v.kind > worst.kind {
            worst = v;
        }
    }
    worst
}

pub fn reads_web(cmd: &str) -> bool {
    read(cmd).is_none_or(|r| {
        r.web
            || r.commands.iter().any(|c| {
                let n = c.first().map(|n| program(n).0).unwrap_or_default();
                let web = [
                    "invoke-webrequest",
                    "invoke-restmethod",
                    "start-bitstransfer",
                    "curl.exe",
                    "wget.exe",
                    "curl",
                    "wget",
                    "yt-dlp",
                    "powershell",
                    "pwsh",
                ];
                web.contains(&n.as_str())
            })
    })
}

/// What the reader saw, as written: compared with PowerShell's own parser in the Windows VM.
#[derive(serde::Serialize)]
pub struct Seen {
    pub commands: Vec<String>,
    /// Methods called and .NET members used.
    pub members: Vec<String>,
    pub files: usize,
}

pub fn seen(cmd: &str) -> Option<Seen> {
    let r = read(cmd)?;
    Some(Seen {
        commands: r
            .commands
            .into_iter()
            .filter_map(|c| c.into_iter().next())
            .collect(),
        members: r.members,
        files: r.files,
    })
}

/// A file directly in the temporary folder, by a plain name.
pub(super) fn scratch(t: &str) -> bool {
    let l = t.to_lowercase().replace('/', "\\");
    let name = ["$env:temp\\", "$env:tmp\\"]
        .iter()
        .find_map(|d| l.strip_prefix(d));
    name.is_some_and(|n| {
        !n.is_empty()
            && !n.contains("..")
            && n.chars()
                .all(|c| c.is_ascii_alphanumeric() || "._-$".contains(c))
    })
}

// ---- reading ---------------------------------------------------------------------------------------------------

#[derive(Default, Debug)]
struct Found {
    /// Name first, then its arguments; a block is `{}`, what is known only at run time holds RUNTIME.
    commands: Vec<Vec<String>>,
    /// What expressions, assignments and redirections do.
    found: Vec<Verdict>,
    members: Vec<String>,
    files: usize,
    web: bool,
}

struct Reader {
    c: Vec<char>,
    i: usize,
    depth: usize,
    calls: usize,
    /// Is `if` a keyword here? Not after `|`, nor right inside a plain `( )`: there it is a command's name.
    keywords: bool,
    /// The construct whose block just ended or comes next: only right after its own is `else` or `catch` a keyword.
    of: &'static str,
    out: Found,
}

/// `7`, `1.5`, `5GB`, `0x1f`, `1e3`
fn is_number(w: &str) -> bool {
    let w = w.to_lowercase();
    let digits = w.trim_start_matches(|c: char| c.is_ascii_digit() || c == '.');
    digits.is_empty()
        || w.starts_with("0x")
        || ["kb", "mb", "gb", "tb", "pb", "l", "d"].contains(&digits)
        || digits
            .strip_prefix('e')
            .is_some_and(|x| !x.is_empty() && x.chars().all(|c| c.is_ascii_digit()))
}

/// The character a backtick makes of the next one.
fn escaped(c: char) -> char {
    match c {
        '0' => '\0',
        'a' => '\u{7}',
        'b' => '\u{8}',
        'f' => '\u{c}',
        'n' => '\n',
        'r' => '\r',
        't' => '\t',
        'v' => '\u{b}',
        c => c,
    }
}

fn read(cmd: &str) -> Option<Found> {
    // PowerShell takes these for plain quotes and dashes, and other blanks for spaces: too easy to misread.
    let odd = |c: char| {
        matches!(c, '\u{2013}'..='\u{2015}' | '\u{2018}'..='\u{201f}' | '\u{85}' | '\0' | '\u{1}')
            || (c.is_whitespace() && !matches!(c, ' ' | '\t' | '\r' | '\n'))
    };
    if cmd.chars().any(odd) {
        return None;
    }
    // Alone, a carriage return ends the line like a line feed: `ls \r rm x` is two commands.
    if cmd.replace("\r\n", "").contains('\r') {
        return None;
    }
    let mut r = Reader {
        c: cmd.chars().collect(),
        i: 0,
        depth: 0,
        calls: 0,
        keywords: true,
        of: "",
        out: Found::default(),
    };
    r.block(None)?;
    Some(r.out)
}

/// What an expression's last value is, for the assignment or the member call that may follow it.
#[derive(Clone, PartialEq, Debug)]
enum Value {
    /// `$name`, `$env:name`, lowercase without the `$`.
    Var(String),
    Type(String),
    /// `$x.Name`
    Member,
    /// `[t]::Name`
    Static,
    Other,
}

const KEYWORDS: &[&str] = &[
    "if", "elseif", "else", "while", "for", "foreach", "do", "switch", "until", "try", "catch",
    "finally", "param", "begin", "process", "end", "return", "throw", "exit", "break", "continue",
    "default",
];

impl Reader {
    fn peek(&self, n: usize) -> Option<char> {
        self.c.get(self.i + n).copied()
    }

    fn at(&self, s: &str) -> bool {
        s.chars().enumerate().all(|(n, c)| self.peek(n) == Some(c))
    }

    fn found(&mut self, kind: Kind, why: impl Into<String>) {
        self.out.found.push(Verdict {
            kind,
            why: why.into(),
        });
    }

    /// Something else has begun: a block that follows is not the construct's.
    fn ended(&mut self) {
        if self.of != "cases" {
            self.of = "";
        }
    }

    fn text(&self, from: usize) -> String {
        self.c[from..self.i.min(self.c.len())].iter().collect()
    }

    /// Blanks, joined lines and `<# #>`; not the end of a line.
    fn blanks(&mut self) -> Option<()> {
        loop {
            match self.peek(0) {
                Some(' ' | '\t' | '\r') => self.i += 1,
                Some('`') if self.at("`\n") => self.i += 2,
                Some('`') if self.at("`\r\n") => self.i += 3,
                Some('<') if self.at("<#") => {
                    self.i += 2;
                    while !self.at("#>") {
                        self.peek(0)?;
                        self.i += 1;
                    }
                    self.i += 2;
                }
                _ => return Some(()),
            }
        }
    }

    fn blanks_and_lines(&mut self) -> Option<()> {
        loop {
            self.blanks()?;
            match self.peek(0) {
                Some('\n') => self.i += 1,
                Some('#') => self.comment(),
                _ => return Some(()),
            }
        }
    }

    fn comment(&mut self) {
        while self.peek(0).is_some_and(|c| c != '\n') {
            self.i += 1;
        }
    }

    /// Statements up to `end`, which is passed; or up to the end of the text.
    fn block(&mut self, end: Option<char>) -> Option<()> {
        self.statements(end, true)
    }

    /// A plain `( )` or `[ ]`: one pipeline, no keywords.
    fn pipeline(&mut self, end: char) -> Option<()> {
        self.statements(Some(end), false)
    }

    fn statements(&mut self, end: Option<char>, keywords: bool) -> Option<()> {
        let outer = std::mem::replace(&mut self.keywords, keywords);
        let inside = if self.of == "switch" { "cases" } else { "" };
        let of = std::mem::replace(&mut self.of, inside);
        self.depth += 1;
        if self.depth > MAX_DEPTH * 3 {
            return None;
        }
        loop {
            self.blanks_and_lines()?;
            match self.peek(0) {
                None => {
                    if end.is_some() {
                        return None;
                    }
                    break;
                }
                c if c == end => {
                    self.i += 1;
                    break;
                }
                Some('}' | ')' | ']') => return None,
                Some(';') => {
                    self.of = inside;
                    self.keywords = keywords;
                    self.i += 1;
                }
                Some('|') => {
                    self.keywords = false;
                    self.i += 1;
                    self.blanks_and_lines()?;
                }
                Some('&') if self.at("&&") => self.i += 2,
                _ => {
                    let before = self.i;
                    self.statement()?;
                    self.keywords = keywords;
                    if self.i == before {
                        return None;
                    }
                }
            }
        }
        self.keywords = outer;
        self.of = of;
        self.depth -= 1;
        Some(())
    }

    /// `$a = $a = …` and `return return …` go a call deeper each time without a bracket.
    fn statement(&mut self) -> Option<()> {
        self.calls += 1;
        if self.calls > 60 {
            return None;
        }
        let r = self.one_statement();
        self.calls -= 1;
        r
    }

    fn one_statement(&mut self) -> Option<()> {
        self.blanks()?;
        let Some(c) = self.peek(0) else {
            return Some(());
        };
        let next = self.peek(1);
        match c {
            '&' => {
                self.i += 1;
                self.blanks()?;
                self.command()
            }
            // Dot-sourcing: what it runs stays and can change what later words mean.
            '.' if next.is_none_or(|n| n.is_whitespace() || "'\"$({".contains(n)) => {
                self.i += 1;
                self.found(Danger, "runs a script in place (.)");
                self.blanks()?;
                self.command()
            }
            '.' if next.is_some_and(|n| n.is_ascii_digit()) => self.expression(),
            '+' | '-' if next == Some('=') => None,
            '0'..='9'
                if self.c[self.i..]
                    .iter()
                    .find(|c| !c.is_ascii_digit())
                    .is_some_and(|c| *c == '>') =>
            {
                None // a line that starts with `2>`
            }
            // `-not $x`, `-1`; anything else is a command whose name starts with a dash.
            // `-32b` is a name, `-32` a number.
            '-' | '+' if next.is_some_and(|n| n.is_ascii_digit()) => {
                self.i += 1;
                if self.starts_like_a_name() {
                    return None;
                }
                self.expression()
            }
            '-' if next.is_some_and(|n| n.is_ascii_alphabetic()) => {
                let w: String = self.c[self.i + 1..]
                    .iter()
                    .take_while(|c| c.is_ascii_alphabetic())
                    .collect();
                let ops = ["not", "bnot", "split", "join", "isplit", "csplit"];
                if ops.contains(&w.to_lowercase().as_str()) {
                    self.expression()
                } else {
                    None
                }
            }
            '$' | '\'' | '"' | '(' | '[' | '@' | '-' | '+' | '!' | ',' | '{' | '0'..='9' => {
                if c.is_ascii_digit() && self.starts_like_a_name() {
                    // `1.5.Delete()`, `5GB.Delete()` call something on a number; only Windows knows them from a name.
                    let w: String = self.c[self.i..]
                        .iter()
                        .take_while(|c| c.is_ascii_alphanumeric() || **c == '.')
                        .collect();
                    let calls = w.match_indices('.').any(|(n, _)| is_number(&w[..n]));
                    if calls {
                        return None;
                    }
                    return self.command(); // 7z, 2to3
                }
                self.expression()
            }
            '<' | '>' | '=' | '#' | ']' | '*' | '^' | ':' => None,
            _ => {
                let from = self.i;
                let mut n = 0;
                while self.peek(n).is_some_and(|x| x.is_ascii_alphabetic()) {
                    n += 1;
                }
                let word: String = self.c[from..from + n]
                    .iter()
                    .collect::<String>()
                    .to_lowercase();
                let whole = self
                    .peek(n)
                    .is_none_or(|x| x.is_whitespace() || "({;})".contains(x));
                // The second half of something: only right after a block. Elsewhere `else` is a command's name.
                let second = ["elseif", "else", "catch", "finally", "until", "default"]
                    .contains(&word.as_str());
                let after = self.c[..from].iter().rev().find(|c| !c.is_whitespace());
                let whole = whole && self.keywords && (!second || matches!(after, Some('{' | '}')));
                let first = match word.as_str() {
                    "catch" | "finally" => "try",
                    "else" | "elseif" => "if",
                    "until" => "do",
                    "default" => "cases",
                    _ => self.of,
                };
                let whole = whole && self.of == first;
                // Parts of a function, at its start; elsewhere commands' names.
                let part = ["begin", "process", "end", "param"].contains(&word.as_str());
                let whole = whole && (!part || matches!(after, None | Some('{' | '}')));
                // And only with what belongs to it: `process x` starts a program of that name.
                let next = self.c[from + n..].iter().find(|c| !c.is_whitespace());
                let opens = match word.as_str() {
                    "if" | "elseif" | "while" | "for" | "foreach" | "until" | "param" => "(",
                    "else" | "do" | "try" | "finally" | "begin" | "process" | "end" | "default" => {
                        "{"
                    }
                    "catch" => "{[",
                    "switch" => "(-",
                    _ => "",
                };
                let whole = whole && (opens.is_empty() || next.is_some_and(|c| opens.contains(*c)));
                // The end of a `do { }`. Behind its bracket Windows begins a new command, without a separator: `until (1)-rm` runs `-rm`.
                if whole
                    && (word == "until"
                        || word == "while" && self.of == "do" && matches!(after, Some('}')))
                {
                    self.i += n;
                    self.of = "";
                    self.blanks_and_lines()?;
                    self.i += 1; // its (
                    self.pipeline(')')?;
                    self.blanks()?;
                    return self
                        .peek(0)
                        .is_none_or(|c| {
                            c.is_whitespace() || c.is_ascii_alphabetic() || ";|&})#>".contains(c)
                        })
                        .then_some(());
                }
                if whole && KEYWORDS.contains(&word.as_str()) {
                    self.i += n;
                    // What may follow its block. `else` and `finally` are the last.
                    self.of = match word.as_str() {
                        "if" | "elseif" => "if",
                        "try" | "catch" => "try",
                        "do" => "do",
                        "switch" => "switch",
                        "default" => "cases",
                        _ => "",
                    };
                    return self.keyword(&word);
                }
                if whole && ["function", "filter"].contains(&word.as_str()) {
                    self.i += n;
                    self.blanks()?;
                    while self
                        .peek(0)
                        .is_some_and(|x| x.is_ascii_alphanumeric() || "-_".contains(x))
                    {
                        self.i += 1;
                    }
                    self.blanks_and_lines()?;
                    return matches!(self.peek(0)?, '(' | '{').then_some(());
                }
                let unread = [
                    "class",
                    "enum",
                    "using",
                    "trap",
                    "data",
                    "workflow",
                    "configuration",
                    "dynamicparam",
                    "parallel",
                    "sequence",
                    "inlinescript",
                    "define",
                    "from",
                    "var",
                ];
                if whole && unread.contains(&word.as_str()) {
                    return None;
                }
                self.command()
            }
        }
    }

    /// `7z x a.zip`, not `7 + 2` or `5GB`.
    fn starts_like_a_name(&self) -> bool {
        let w: String = self.c[self.i..]
            .iter()
            .take_while(|c| c.is_ascii_alphanumeric() || **c == '.')
            .collect::<String>()
            .to_lowercase();
        !is_number(&w)
    }

    fn keyword(&mut self, w: &str) -> Option<()> {
        self.blanks_and_lines()?;
        match w {
            // What follows is a value or a command, up to the end of the line.
            "return" | "throw" | "exit" | "in" => match self.peek(0) {
                None | Some('}' | ')' | ';') => Some(()),
                _ => {
                    self.keywords = false; // `exit if (1)` runs a command named if
                    self.statement()
                }
            },
            "switch" => {
                // Its options, before the value: -Regex, -Wildcard. -File reads a file.
                while self.at("-") {
                    self.i += 1;
                    while self.peek(0).is_some_and(|c| c.is_ascii_alphabetic()) {
                        self.i += 1;
                    }
                    self.blanks()?;
                }
                (self.peek(0)? == '(').then_some(())
            }
            _ => Some(()), // `(…)` and `{…}` come next, as statements of their own
        }
    }

    /// Up to the end of the statement, which is not passed.
    fn expression(&mut self) -> Option<()> {
        let mut last = Value::Other;
        loop {
            self.blanks()?;
            let Some(c) = self.peek(0) else {
                return Some(());
            };
            match c {
                '\n' | ';' | '|' | '&' | '}' | ')' | ']' => return Some(()),
                '#' => self.comment(),
                '=' => {
                    self.i += 1;
                    self.ended();
                    self.assigned(&last);
                    self.blanks_and_lines()?;
                    self.keywords = true;
                    return self.statement();
                }
                '{' => {
                    // The body of `if (…)`, `switch`'s `'a'`, `try`: what follows is read as a statement again.
                    // `if (1) { }.ssh/x` starts a program after the block.
                    if matches!(self.value()?.0, Value::Member) {
                        return None;
                    }
                    return Some(());
                }
                '\'' | '"' | '$' | '(' | '[' | '@' => last = self.value()?.0,
                '>' => self.redirect()?,
                '<' => return None,
                '-' => {
                    self.i += 1;
                    while self.peek(0).is_some_and(|c| c.is_ascii_alphabetic()) {
                        self.i += 1;
                    }
                }
                ',' => {
                    self.i += 1;
                    self.blanks_and_lines()?;
                }
                // `1..5` and `.5`; `.1oProfile` and `1.""5` are names.
                '.' if self.at("..") => self.i += 2,
                '.' => {
                    self.i += 1;
                    if !self.peek(0).is_some_and(|c| c.is_ascii_digit())
                        || self.starts_like_a_name()
                    {
                        return None;
                    }
                }
                '+' | '*' | '/' | '%' | '!' => self.i += 1,
                '0'..='9' => {
                    while self.peek(0).is_some_and(|c| c.is_ascii_alphanumeric()) {
                        self.i += 1;
                    }
                    // `1.5.Delete()` calls something on a number.
                    if self.at(".")
                        && self
                            .peek(1)
                            .is_some_and(|c| !c.is_ascii_digit() && c != '.')
                    {
                        return None;
                    }
                    // `1''x` is a name, not a number.
                    if self
                        .peek(0)
                        .is_some_and(|c| !c.is_whitespace() && !";|&)}],.+-*/%=<>".contains(c))
                    {
                        return None;
                    }
                }
                _ => {
                    // Only `foreach ($x in …)` has a bare word here.
                    let is_in = self.peek(0)?.eq_ignore_ascii_case(&'i')
                        && self.peek(1)?.eq_ignore_ascii_case(&'n')
                        && self.peek(2)?.is_whitespace();
                    if !is_in {
                        return None;
                    }
                    self.i += 2;
                    return self.keyword("in");
                }
            }
        }
    }

    fn assigned(&mut self, to: &Value) {
        match to {
            Value::Var(n) => {
                let scope = n.split_once(':').map(|(s, _)| s);
                let plain = ["env", "script", "global", "local", "private", "variable"];
                if n == "psdefaultparametervalues"
                    || n.strip_prefix("env:")
                        .is_some_and(|e| super::steers(&e.to_ascii_uppercase(), "?"))
                    || scope.is_some_and(|s| !plain.contains(&s))
                {
                    self.found(Danger, format!("changes what later words mean (${n})"));
                }
            }
            Value::Member => self.found(Change, "sets a property"),
            _ => {}
        }
    }

    /// A string, variable, `( )`, `$( )`, `@( )`, `@{ }`, `{ }` or `[type]`, with the members, indexes and calls after it.
    /// Its text as far as known.
    fn value(&mut self) -> Option<(Value, String)> {
        let from = self.i;
        let computed = || (Value::Other, RUNTIME.to_string());
        let (mut v, mut text) = match self.peek(0)? {
            '\'' => (Value::Other, self.single()?),
            '"' => (Value::Other, self.double()?),
            '$' => {
                let v = self.dollar()?;
                if v.1 == "$" {
                    return None; // a lone $ is a name
                }
                v
            }
            '(' => {
                self.i += 1;
                self.pipeline(')')?;
                computed()
            }
            '{' => {
                self.i += 1;
                self.block(Some('}'))?;
                (Value::Other, "{}".into())
            }
            '@' if self.at("@(") => {
                self.i += 2;
                self.block(Some(')'))?;
                computed()
            }
            '@' if self.at("@{") => {
                self.i += 2;
                self.table()?;
                (Value::Other, "@{}".into())
            }
            '[' => {
                self.i += 1;
                let (a, mut deep) = (self.i, 1);
                while deep > 0 {
                    match self.peek(0)? {
                        '[' => deep += 1,
                        ']' => deep -= 1,
                        c if c.is_ascii_alphanumeric() || "._, +`".contains(c) => {}
                        // An attribute with arguments: [Parameter(Mandatory)]
                        _ => return None,
                    }
                    self.i += 1;
                }
                let t: String = self.c[a..self.i - 1]
                    .iter()
                    .collect::<String>()
                    .to_lowercase();
                let t = t.trim().trim_start_matches("system.").to_string();
                let base = t.split('[').next().unwrap_or("").to_string();
                if !cast_is_plain(&base) && !TYPES.iter().any(|(n, _)| *n == base) {
                    self.found(Danger, format!("uses [{t}]"));
                }
                (Value::Type(t), RUNTIME.to_string())
            }
            _ => return None,
        };
        // What follows without a blank.
        loop {
            match self.peek(0) {
                Some('[') => {
                    self.i += 1;
                    self.pipeline(']')?;
                    text = RUNTIME.into();
                    v = Value::Other;
                }
                // Not after a text: `ls""++` is a program named ls++.
                Some('+') if self.at("++") && !matches!(self.c[from], '\'' | '"') => self.i += 2,
                Some('.') | Some(':') if self.at("::") || self.at(".") => {
                    let stat = self.at("::");
                    let n = if stat { 2 } else { 1 };
                    match self.peek(n) {
                        Some(c) if c.is_ascii_alphabetic() || c == '_' => {}
                        // `1..$n`, `$a..5`; the end of a sentence in a bare word
                        Some('.') if !stat => return Some((v, text)),
                        // `.$name`, `::(…)`, a name on the next line, or anything else: not certain.
                        _ => return None,
                    }
                    self.i += n;
                    let a = self.i;
                    while self
                        .peek(0)
                        .is_some_and(|c| c.is_ascii_alphanumeric() || c == '_')
                    {
                        self.i += 1;
                    }
                    if self.at("`") {
                        return None;
                    }
                    let name = self.text(a).to_lowercase();
                    let on = match &v {
                        Value::Type(t) => Some(t.clone()),
                        _ => None,
                    };
                    let args = if self.at("(") {
                        self.i += 1;
                        let a = self.i;
                        self.pipeline(')')?;
                        Some(self.c[a..self.i - 1].iter().collect::<String>())
                    } else if self.at("{") {
                        // `.Where{ … }`, and `.Delete{ }` calls too
                        self.i += 1;
                        self.block(Some('}'))?;
                        Some("{}".to_string())
                    } else {
                        None
                    };
                    let kind = match (stat, on, &args) {
                        (true, Some(t), _) => static_member(&t, &name),
                        (true, None, _) => Danger,
                        (false, _, Some(a)) => method(&name, a),
                        (false, _, None) => Look,
                    };
                    if stat || args.is_some() {
                        self.out.members.push(name.clone());
                    }
                    if name.starts_with("download") {
                        self.out.web = true;
                    }
                    if kind > Look {
                        let w = self.text(from);
                        self.found(kind, w);
                    }
                    v = if args.is_some() {
                        Value::Other
                    } else if stat {
                        Value::Static
                    } else {
                        Value::Member
                    };
                    text = RUNTIME.into();
                }
                _ => return Some((v, text)),
            }
        }
    }

    /// `'…'`, `''` inside is one quote.
    fn single(&mut self) -> Option<String> {
        self.i += 1;
        let mut t = String::new();
        loop {
            if self.at("''") {
                t.push('\'');
                self.i += 2;
            } else if self.at("'") {
                self.i += 1;
                return Some(t);
            } else {
                t.push(self.peek(0)?);
                self.i += 1;
            }
        }
    }

    fn double(&mut self) -> Option<String> {
        self.i += 1;
        let mut t = String::new();
        loop {
            match self.peek(0)? {
                '"' if self.at("\"\"") => {
                    t.push('"');
                    self.i += 2;
                }
                '"' => {
                    self.i += 1;
                    return Some(t);
                }
                '`' => {
                    t.push(escaped(self.peek(1)?));
                    self.i += 2;
                }
                '$' => t.push_str(&self.dollar()?.1),
                c => {
                    t.push(c);
                    self.i += 1;
                }
            }
        }
    }

    /// `$name`, `$env:name`, `${name}`, `$( )`; a lone `$` stands for itself.
    fn dollar(&mut self) -> Option<(Value, String)> {
        let braced = self.at("${");
        if self.at("$(") {
            self.i += 2;
            let before = self.out.commands.len();
            self.block(Some(')'))?;
            // Only what a command found out is a surprise: `$($x.Length)` is as good as a variable.
            let t = if self.out.commands.len() > before {
                RUNTIME.to_string()
            } else {
                "$()".into()
            };
            return Some((Value::Other, t));
        }
        self.i += if braced { 2 } else { 1 };
        let a = self.i;
        if !braced && self.peek(0).is_some_and(|c| "?^$".contains(c)) {
            self.i += 1;
            return Some((Value::Other, "$?".into()));
        }
        while self.peek(0).is_some_and(|c| {
            c.is_alphanumeric()
                || c == '_'
                || (c == ':'
                    && self
                        .peek(1)
                        .is_some_and(|n| n.is_alphanumeric() || n == '_'))
        }) {
            self.i += 1;
        }
        let name = self.text(a).to_lowercase();
        if braced {
            // `${C:\a.txt}` is a file.
            if self.peek(0)? != '}' || name.is_empty() {
                return None;
            }
            self.i += 1;
        }
        if name.is_empty() {
            return Some((Value::Other, "$".into()));
        }
        if let Some((scope, _)) = name.split_once(':') {
            let plain = [
                "env", "script", "global", "local", "private", "variable", "using",
            ];
            if !plain.contains(&scope) {
                self.found(Danger, format!("${name}")); // $function:x, $c:… reach a provider
            }
        }
        if name == "psdefaultparametervalues" {
            self.found(
                Danger,
                "changes what later words mean ($PSDefaultParameterValues)",
            );
        }
        Some((Value::Var(name.clone()), format!("${name}")))
    }

    /// `@{ Name = 'x'; Expression = { … } }`
    fn table(&mut self) -> Option<()> {
        loop {
            self.blanks_and_lines()?;
            match self.peek(0)? {
                '}' => {
                    self.i += 1;
                    return Some(());
                }
                ';' => {
                    self.i += 1;
                    continue;
                }
                '\'' | '"' | '$' | '(' => {
                    self.value()?;
                }
                _ => {
                    let a = self.i;
                    while self
                        .peek(0)
                        .is_some_and(|c| c.is_ascii_alphanumeric() || "_-".contains(c))
                    {
                        self.i += 1;
                    }
                    if self.i == a {
                        return None;
                    }
                }
            }
            self.blanks()?;
            if self.peek(0)? != '=' {
                return None;
            }
            self.i += 1;
            self.blanks_and_lines()?;
            self.statement()?;
            // A pipeline is a value too.
            while self.at("|") {
                self.i += 1;
                self.blanks_and_lines()?;
                self.statement()?;
            }
        }
    }

    /// At `>`: `>`, `>>`, `>&1`.
    fn redirect(&mut self) -> Option<()> {
        while self.at(">") {
            self.i += 1;
        }
        if self.at("&") {
            self.i += 1;
            return matches!(self.peek(0)?, '1'..='6').then(|| self.i += 1);
        }
        self.blanks()?;
        if self.at("@") || self.at("${") {
            return None;
        }
        let t = self.word()?;
        self.out.files += 1;
        if t != "$null" && !scratch(&t) {
            self.found(Change, format!("writes to {}", t.replace(RUNTIME, "…")));
        }
        Some(())
    }

    /// Does an option begin in this word? Windows ends a word at a bracket or a quote, so `]-e` is one too.
    fn option_in(&self, from: usize) -> bool {
        self.text(from)
            .split([')', ']', '}', '"', '\''])
            .any(|w| w.starts_with('-'))
    }

    /// One argument or name, quotes and escapes resolved. At a blank or an end it is None.
    fn word(&mut self) -> Option<String> {
        let mut t = String::new();
        let from = self.i;
        let mut glued = usize::MAX; // where a bracket, a quote or a variable has just ended
        let mut dash = false; // an option begins right there: `$x.y-e=`
        while let Some(c) = self.peek(0) {
            dash |= c == '-' && glued == self.i;
            match c {
                ' ' | '\t' | '\r' | '\n' | ';' | '|' | '&' | ')' | '}' | ',' => break,
                '(' | '{' if self.i > from => break,
                // A word that starts with a quote ends with it: `& 'rm'-x` is rm with -x.
                '\'' | '"' if self.i == from => return Some(self.value()?.1),
                '$' if self.at("${") && (dash || self.option_in(from)) => {
                    return None;
                } // `-e=${x}`: a block, not a variable
                '\'' | '"' | '$' | '(' | '{' => {
                    t.push_str(&self.value()?.1);
                    glued = self.i;
                }
                '@' if self.i == from => {
                    if !(self.at("@(") || self.at("@{")) {
                        return None; // @args, a here-string
                    }
                    t.push_str(&self.value()?.1);
                    glued = self.i;
                }
                // `(1)@{a=rm x}`: behind a bracket Windows begins a new word, a table with a command in it; behind a letter a block.
                // Also behind an option, `-a:@{`.
                '@' if (glued == self.i || (dash || self.option_in(from)))
                    && (self.at("@{") || self.at("@(")) =>
                {
                    return None;
                }
                '`' => {
                    let n = self.peek(1)?;
                    if n.is_whitespace() || t.starts_with('-') {
                        return None; // a line joined in the middle of a word, an odd blank
                    }
                    t.push(escaped(n));
                    self.i += 2;
                }
                '<' => return None,
                '>' => {
                    if t.len() > 1 && t.ends_with('*') {
                        return None;
                    }
                    // `-e2>=${rm x}`: glued to an option, Windows reads on as one word, and a block in it is code.
                    if dash || self.option_in(from) {
                        return None;
                    }
                    // `2>`, `*>`: the stream, not a word
                    if t.chars().all(|c| c.is_ascii_digit() || c == '*') {
                        t.clear();
                    }
                    break;
                }
                _ => {
                    t.push(c);
                    self.i += 1;
                }
            }
        }
        (self.i > from).then_some(t)
    }

    fn command(&mut self) -> Option<()> {
        let mut words: Vec<String> = Vec::new();
        loop {
            self.blanks()?;
            match self.peek(0) {
                None | Some('\n' | ';' | '|' | '&' | ')' | '}') => break,
                Some('#') => {
                    self.comment();
                    break;
                }
                Some(',') => {
                    self.i += 1;
                    self.blanks_and_lines()?;
                }
                Some('>') if words.is_empty() => return None,
                Some('>') => self.redirect()?,
                _ => {
                    let at = self.i;
                    let w = self.word()?;
                    // In a name, `>` is a letter like any other.
                    // `& 5`: a number is no name.
                    let end = std::mem::replace(&mut self.i, at);
                    let digit = self.c[at].is_ascii_digit()
                        || (self.c[at] == '.'
                            && self.c.get(at + 1).is_some_and(|c| c.is_ascii_digit()));
                    let number = digit && !self.starts_like_a_name();
                    self.i = end;
                    let odd = |w: &str| w.starts_with([']', '-']) || number;
                    if words.is_empty()
                        && self.c[at] == '.'
                        && matches!(self.c.get(at + 1), Some('\'' | '"'))
                    {
                        return None; // `.'rm'`: the dot is a word of its own
                    }
                    if w == "--%"
                        || (words.is_empty() && odd(&w))
                        || (words.is_empty() && self.at(">"))
                    {
                        return None;
                    }
                    // A stream's number before `>` left nothing.
                    if !(w.is_empty() && self.at(">")) {
                        words.push(w);
                    }
                }
            }
        }
        if words.is_empty() {
            return None;
        }
        self.ended();
        self.out.commands.push(words);
        Some(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn list() -> Vec<(Kind, String)> {
        let v: serde_json::Value = serde_json::from_str(include_str!(
            "../../../../../tests/vectors/ask_policy_ps.json"
        ))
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
    fn every_listed_command_is_judged_as_listed() {
        let l = list();
        assert!(l.len() > 240, "{} commands", l.len());
        let wrong: Vec<String> = l
            .iter()
            .filter(|(k, c)| judge(c).kind != *k)
            .map(|(k, c)| format!("{c}\n    want {k:?}, got {:?}", judge(c)))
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
        for (k, c) in list()
            .iter()
            .filter(|(k, c)| *k >= Danger && read(c).is_some())
        {
            for w in [
                format!("ls; {c}"),
                format!("ls\n{c}"),
                format!("ls | % {{ {c} }}"),
                format!("({c})"),
                format!("$({c})"),
                format!("@({c})"),
                format!("$x = {c}"),
                format!("$x = $y = {c}"),
                format!("@{{ a = {c} }}"),
                format!("echo \"a $({c}) b\""),
                format!("echo ({c})"),
                format!("if ({c}) {{ 1 }}"),
                format!("if ($x) {{ 1 }} else {{ {c} }}"),
                format!("foreach ($i in 1..3) {{ {c} }}"),
                format!("foreach ($i in ({c})) {{ 1 }}"),
                format!("while (1) {{ {c} }}"),
                format!("switch (1) {{ 1 {{ {c} }} }}"),
                format!("try {{ {c} }} catch {{ 1 }}"),
                format!("try {{ 1 }} catch {{ {c} }}"),
                format!("function f {{ {c} }}; f"),
                format!("& {{ {c} }}"),
                format!("return {c}"),
                format!("$x[({c})]"),
                format!("$x.Trim(({c}))"),
                format!("'a'.Replace('a', $({c}))"),
                format!("1, ({c}) -join ','"),
                format!("ls <# fine #>; {c}"),
                format!("ls # fine\n{c}"),
                format!("ls -Path:({c})"),
                format!("ls `\n ({c})"),
                format!("[int]({c})"),
            ] {
                // Right inside a plain `( )`, `return` and `if` are no keywords but names of commands.
                let word = ["return", "if", "try", "function"]
                    .iter()
                    .any(|x| c.starts_with(x));
                let plain = ["$", "@"].iter().all(|x| !w.contains(&format!("{x}({c}")));
                if word && (w.starts_with("return ") || plain && w.contains(&format!("({c}"))) {
                    continue;
                }
                assert!(
                    judge(&w).kind >= (*k).min(Danger),
                    "{w}\n  is {:?}",
                    judge(&w)
                );
            }
        }
    }

    #[test]
    fn a_block_behind_an_option_and_an_arrow_is_not_a_file() {
        // Found by policy_parser.py against Windows' own parser, 2026-12-27.
        for c in [
            "ls -e2>=${rm x}",
            "ls | % -Process2>=${rm x}",
            "ls | % -e>=${rm x}",
            "ls -e>${x}",
            // 2026-12-30: with a bracket in front
            "ls ]-e#>=${x}",
            // 2027-01-01, seed 808: with a block in front
            "ls{1}-e=${x}",
            "ls $x.y-e=${x}",
            "ls $x[0]-e=${rm x}",
            "ls {1}-e=${rm x}",
            "ls ]]-e#>=${x}",
            "ls | % ]-Process2>=${x}",
        ] {
            assert!(read(c).is_none(), "{c}");
            assert!(judge(c).kind >= Danger, "{c}");
        }
        assert_eq!(judge("ls -Recurse > a.txt").kind, Change);
    }

    /// Found by policy_parser.py with seed 606, 2027-01-01: the command in the table was read as `a=rm`, and nobody was asked.
    #[test]
    fn a_table_glued_to_a_word_hides_no_command() {
        for c in [
            "iwr https:2>/e.com/if(1)@{a=rm x}",
            "ls (1)@{a=rm x}",
            "ls $x@{a=rm x}",
            "ls $(1)@{a=rm x}",
            "ls a(1)@{a=rm x}",
            "ls (1)@(rm x)",
            "ls {1}@{a=rm x}",
            "ls @{b=1}@{a=rm x}",
            "ls @(1)@{a=rm x}",
            "ls -a:@{a=rm x}",
            "ls a'b'@{a=rm x}",
        ] {
            assert!(read(c).is_none(), "{c}");
            assert!(judge(c).kind >= Danger, "{c}");
        }
        assert!(read("ls @{a=1}").is_some(), "a table of its own is read");
        assert!(
            read("echo me@example.com").is_some(),
            "an address is a word"
        );
    }

    #[test]
    fn behind_a_do_loop_a_new_command_begins() {
        // Found by policy_parser.py against Windows' own parser, 2026-12-30.
        for c in [
            "do { 1 } until (1)=",
            "do { 1 } until (1)-rm",
            "do { 1 } while (1).rm",
            "do { 1 } while (1)=(rm y)",
        ] {
            assert!(read(c).is_none(), "{c}");
        }
        for c in [
            "do { ls } until (1)",
            "do { ls } while ($x -gt 3); ls",
            "do { ls } until (Test-Path a.txt)\nls",
            "while (0) { ls }",
        ] {
            assert_eq!(judge(c).kind, Look, "{c}");
        }
        assert!(judge("do { 1 } until (1) rm x").kind >= Danger);
        assert!(judge("do { rm x } until (1)").kind >= Danger);
        assert!(judge("do { 1 } until (rm x)").kind >= Danger);
    }

    #[test]
    fn the_reason_names_the_part_that_decided() {
        assert_eq!(
            judge("ls; Remove-Item notes.txt").why,
            "Remove-Item notes.txt"
        );
        assert_eq!(judge("'hi' > a.txt").why, "writes to a.txt");
        assert_eq!(judge("$f.Delete()").why, "$f.Delete()");
        // Of two that are equally serious, the first.
        assert_eq!(judge("rm a.txt; rm b.txt").why, "rm a.txt");
    }

    #[test]
    fn reading_the_web_is_noticed() {
        for c in [
            "$x = (iwr https://a.b).Content",
            "ls | % { curl.exe $_ }",
            "(New-Object Net.WebClient).DownloadString('https://a')",
            "'x",
        ] {
            assert!(reads_web(c), "{c}");
        }
        assert!(!reads_web("ls; Get-Date"));
    }

    #[test]
    fn it_reads_what_windows_own_parser_reads() {
        let v: serde_json::Value =
            serde_json::from_str(include_str!("../../../../../tests/vectors/ps_reader.json"))
                .unwrap();
        let (read, unread) = (
            v["read"].as_array().unwrap(),
            v["unread"].as_array().unwrap(),
        );
        assert!(read.len() >= 500 && unread.len() >= 100);
        for e in read {
            let t = e["t"].as_str().unwrap();
            assert_eq!(serde_json::json!(seen(t)), e["seen"], "{t}");
        }
        for t in unread {
            let t = t.as_str().unwrap();
            assert!(seen(t).is_none() && judge(t).kind >= Danger, "{t}");
        }
    }

    #[test]
    fn no_text_makes_it_fail() {
        // Cut anywhere, with any one character left out: it answers, never panics or hangs.
        for (_, c) in list() {
            let t: Vec<char> = c.chars().collect();
            for i in 0..=t.len() {
                let _ = judge(&t[..i].iter().collect::<String>());
                let _ = judge(&t[i..].iter().collect::<String>());
            }
        }
        let _ = judge(&"(".repeat(100_000));
        let _ = judge(&"$(\"".repeat(50_000));
    }
}
