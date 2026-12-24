//! What a shell text sets, and its commands with that filled in: `x=-delete; find . $x` deletes, `for PATH in /tmp/x` makes
//! `ls` another program (2026-12-24: both ran without a question). Only ever makes a verdict stricter: a command is judged as
//! it is written too.

use super::{steers, Read, KEYWORDS, RUNTIME};
use std::collections::BTreeMap;

/// Every value a name gets anywhere in the text; RUNTIME stands for what is only known when it runs.
pub(super) type Vars = BTreeMap<String, Vec<String>>;

/// More than so many ways to fill a command in: its variables count as unknown.
const WAYS: usize = 64;

fn is_name(n: &str) -> bool {
    !n.is_empty()
        && n.chars().all(|c| c.is_ascii_alphanumeric() || c == '_')
        && !n.starts_with(|c: char| c.is_ascii_digit())
}

/// `a=b`, `a+=b`: the name, what it gets, whether that is put behind what it had.
pub(super) fn assignment(w: &str) -> Option<(&str, &str, bool)> {
    let (n, v) = w.split_once('=')?;
    let (n, more) = n.strip_suffix('+').map_or((n, false), |n| (n, true));
    is_name(n).then_some((n, v, more))
}

fn set(vars: &mut Vars, n: &str, v: &str, more: bool) {
    let all = vars.entry(n.to_string()).or_default();
    let mut new = vec![v.to_string()];
    if more {
        new.extend(all.iter().map(|old| format!("{old}{v}")));
    }
    for v in new {
        if all.len() <= WAYS && !all.contains(&v) {
            all.push(v);
        }
    }
}

/// None: something is set that decides which program another word starts.
pub(super) fn vars(read: &Read, outer: &Vars) -> Option<Vars> {
    let mut all = outer.clone();
    let unknown = RUNTIME.to_string();
    for c in &read.commands {
        let mut w: Vec<&str> = c.words.iter().map(String::as_str).collect();
        while let Some(f) = w.first().copied() {
            if let Some((n, v, more)) = assignment(f) {
                // `IFS=, read a b` says how this one line is split, and nothing after it.
                if !(n == "IFS" && w.get(1) == Some(&"read")) {
                    if steers(n, v) {
                        return None;
                    }
                    set(&mut all, n, v, more);
                }
            } else if !KEYWORDS.contains(&f) {
                break;
            }
            w.remove(0);
        }
        for x in c.words.iter().chain(&c.reads).chain(&c.writes) {
            // `${x:=a}` and `${x=a}` set it as well.
            for t in x.split("${").skip(1) {
                let n: String = t
                    .chars()
                    .take_while(|c| c.is_ascii_alphanumeric() || *c == '_')
                    .collect();
                let rest = &t[n.len()..];
                if is_name(&n) && (rest.starts_with(":=") || rest.starts_with('=')) {
                    if steers(&n, "?") {
                        return None;
                    }
                    set(&mut all, &n, &unknown, false);
                }
            }
        }
        let Some((p, a)) = w.split_first() else {
            continue;
        };
        match *p {
            "for" | "select" => {
                let Some(n) = a.first().filter(|n| is_name(n)) else {
                    continue;
                };
                if steers(n, "?") {
                    return None;
                }
                match a.get(1) {
                    Some(&"in") => a[2..].iter().for_each(|v| set(&mut all, n, v, false)),
                    _ => set(&mut all, n, &unknown, false),
                }
            }
            "export" | "local" | "typeset" | "declare" | "readonly" | "integer" | "float"
            | "nameref" | "let" => {
                // Another name for a variable: what is set through it is not seen.
                let other = a
                    .iter()
                    .any(|x| x.starts_with('-') && !x.starts_with("--") && x.contains('n'));
                if *p == "nameref" || (other && *p != "export") {
                    return None;
                }
                for (n, v, more) in a.iter().filter_map(|x| assignment(x)) {
                    if steers(n, v) {
                        return None;
                    }
                    set(&mut all, n, v, more);
                }
            }
            "read" | "mapfile" | "readarray" | "vared" | "sysread" | "getopts" | "zparseopts"
            | "unset" | "printf" | "print" | "set" => {
                // The last two print, but for `-v name`; `set` fills a list with -A.
                let names: Vec<&str> = match *p {
                    "printf" | "print" => a
                        .iter()
                        .position(|x| x.starts_with("-v"))
                        .map(|i| a[i].trim_start_matches("-v"))
                        .into_iter()
                        .chain(a.iter().skip_while(|x| **x != "-v").nth(1).copied())
                        .collect(),
                    "set" if !a.first().is_some_and(|x| x.contains('A')) => Vec::new(),
                    _ => a.to_vec(),
                };
                for n in names {
                    // `-raPATH`: the name can stand right behind the option.
                    let glued = n.starts_with('-')
                        && (1..n.len()).any(|i| n.is_char_boundary(i) && steers(&n[i..], "?"));
                    let n = n.rsplit('=').next().unwrap_or(n);
                    if glued || steers(n, "?") {
                        return None;
                    }
                    if is_name(n) && *p != "unset" {
                        set(&mut all, n, &unknown, false);
                    }
                }
            }
            _ => {}
        }
    }
    // Values made of others.
    for _ in 0..3 {
        let now = all.clone();
        for v in all.values_mut() {
            *v = v.iter().flat_map(|x| ways(x, &now)).collect();
            v.sort();
            v.dedup();
        }
    }
    for v in all.values_mut() {
        if v.len() > WAYS {
            *v = vec![unknown.clone()];
        }
    }
    Some(all)
}

/// A word in parts: plain text, or a variable with what stands behind its name in `${ }`.
enum Part {
    Text(String),
    Var(String, String),
}

fn parts(w: &str) -> Vec<Part> {
    let c: Vec<char> = w.chars().collect();
    let (mut out, mut i) = (Vec::new(), 0);
    let name = |mut i: usize| {
        let from = i;
        while c
            .get(i)
            .is_some_and(|c| c.is_ascii_alphanumeric() || *c == '_')
        {
            i += 1;
        }
        c[from..i].iter().collect::<String>()
    };
    while i < c.len() {
        if c[i] == '$' && c.get(i + 1) == Some(&'{') {
            let (mut deep, mut end) = (1, i + 2);
            while end < c.len() {
                match c[end] {
                    '{' => deep += 1,
                    '}' => deep -= 1,
                    _ => {}
                }
                if deep == 0 {
                    break;
                }
                end += 1;
            }
            let n = name(i + 2);
            let from = (i + 2 + n.len()).min(end);
            out.push(Part::Var(n, c[from..end].iter().collect()));
            i = end + 1;
        } else if c[i] == '$' && is_name(&name(i + 1)) {
            let n = name(i + 1);
            i += 1 + n.len();
            out.push(Part::Var(n, String::new()));
        } else {
            match out.last_mut() {
                Some(Part::Text(t)) => t.push(c[i]),
                _ => out.push(Part::Text(c[i].to_string())),
            }
            i += 1;
        }
    }
    out
}

/// Every text this word can become. What is not set here comes from outside and stays as it is written.
fn ways(w: &str, vars: &Vars) -> Vec<String> {
    let mut out = vec![String::new()];
    for p in parts(w) {
        let can: Vec<String> = match p {
            Part::Text(t) => vec![t],
            Part::Var(n, op) => {
                // `${x:-a}`, `${x:+a}`: the text in it, or what x has.
                let or = [":-", ":+", "-", "+"]
                    .iter()
                    .find_map(|o| op.strip_prefix(o))
                    .map(str::to_string);
                match (vars.get(&n), or) {
                    (Some(v), None) if op.is_empty() => v.clone(),
                    (v, Some(or)) => {
                        let mut all = v.cloned().unwrap_or_default();
                        all.push(or);
                        all
                    }
                    (None, None) if op.is_empty() => vec![format!("${n}")],
                    // `${x%.*}` of something from outside, `${#x}`: no new beginning. `${!x}`, `${=x}`: any.
                    (None, None) if !n.is_empty() || op.starts_with('#') => {
                        vec![format!("${{{n}{op}}}")]
                    }
                    _ => vec![RUNTIME.to_string()],
                }
            }
        };
        if out.len() * can.len() > WAYS {
            return vec![RUNTIME.to_string()];
        }
        out = out
            .iter()
            .flat_map(|o| can.iter().map(move |c| format!("{o}{c}")))
            .collect();
    }
    out
}

/// The command in every way it can come out, each also with its values split at blanks; nothing if nothing in it is known.
pub(super) fn filled(words: &[String], vars: &Vars) -> Vec<Vec<String>> {
    if !words.iter().any(|w| w.contains("${") || w.contains('$')) {
        return Vec::new();
    }
    let mut all: Vec<Vec<String>> = vec![Vec::new()];
    for w in words {
        let mut can = ways(w, vars);
        if all.len() * can.len() > WAYS {
            can = vec![RUNTIME.to_string()];
        }
        all = all
            .iter()
            .flat_map(|a| {
                can.iter().map(move |c| {
                    let mut a = a.clone();
                    a.push(c.clone());
                    a
                })
            })
            .collect();
    }
    let split: Vec<Vec<String>> = all
        .iter()
        .map(|v| {
            v.iter()
                .zip(words)
                .flat_map(|(v, w)| {
                    if v == w {
                        vec![v.clone()]
                    } else {
                        v.split_whitespace().map(str::to_string).collect()
                    }
                })
                .collect()
        })
        .collect();
    all.extend(split);
    all.retain(|v: &Vec<String>| v != words);
    all.sort();
    all.dedup();
    all
}
