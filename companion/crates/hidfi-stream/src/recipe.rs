//! Tasks this computer remembers (docs/AI_NEXT.md, AUPT). A task that worked is written down once by the AI as a recipe -
//! blanks that can change, steps, a check after each - and from then on HID-Fi runs it alone: no AI, no tokens, in the
//! time the commands take. A recipe looks things up again each time ("the latest stream" is today's).
//!
//! What a person fills in reaches the commands as environment variables only, so it can never become a command; and
//! every step is judged again by `hidfi_core::policy` each time it runs.

use hidfi_core::policy::keys::{self, Press};
use hidfi_core::policy::{self, Kind};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::sync::Mutex;

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Recipe {
    #[serde(default)]
    pub id: String,
    pub name: String,
    /// Ways a person would ask for it.
    #[serde(default)]
    pub says: Vec<String>,
    #[serde(default)]
    pub params: Vec<Param>,
    pub steps: Vec<Step>,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Param {
    pub name: String,
    pub ask: String,
    #[serde(default)]
    pub default: String,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Step {
    pub why: String,
    /// One line for this computer's shell; or `press`.
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub run: String,
    /// Real keys instead, pressed by the board, for `app` - which has to be in front.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub press: Vec<Press>,
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub app: String,
    /// The variable that receives what it printed.
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub save: String,
    /// What it finds for the same blanks never changes (a channel's address): looked up once, then known.
    #[serde(default, skip_serializing_if = "std::ops::Not::not")]
    pub same: bool,
    /// Found in the rehearsal the AI confirmed, and for which blanks. Set by HID-Fi, never by the AI.
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub found: String,
    #[serde(default, skip_serializing_if = "BTreeMap::is_empty")]
    pub found_for: BTreeMap<String, String>,
    /// Exit 0 only if the step truly worked.
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub check: String,
}

pub const MAX_VALUE: usize = 300;

/// The words the AI gets, once, after the task worked: it still has the whole conversation in mind.
pub fn learn() -> String {
    let (line, test, vars) = if cfg!(windows) {
        (
            "one line of Windows PowerShell 5.1",
            "one PowerShell line that ends with exit 1 unless this step truly worked, like: if (-not $env:ID) { exit 1 }",
            r#"$env:NAME; in a web address "...$([uri]::EscapeDataString($env:NAME))..." in double quotes"#,
        )
    } else {
        (
            "one shell line",
            "a shell test, exit 0 only if this step truly worked",
            r#""$NAME", always in double quotes; URL-encode with jq -rn --arg q "$NAME" '$q|@uri'"#,
        )
    };
    format!(
        r#"The person wants this computer to remember the task you just did, to repeat it WITHOUT any AI on another day, when the content has changed. If it began from a task this computer already remembers, write down the whole task as it is now, the unchanged steps too. Do not run anything now. Reply with ONLY JSON, no code fences:
{{"name":"2-5 words","says":["3 short ways a person would ask for it"],"params":[{{"name":"UPPER_CASE","ask":"short question","default":"the value from this time"}}],"steps":[{{"why":"3-8 words","run":"{line}","save":"UPPER_CASE variable that receives its trimmed output, or leave out","same":true only if what it finds for the same blanks never changes (a channel's address, a place's id) - else leave out,"check":"{test}"}}]}}
A step that pressed keys has, instead of run and save: "press":[{{"keys":"F"}},{{"text":"$NAME"}},{{"media":"mute"}}],"app":"the app in front, as the press tool named it". HID-Fi waits until that app is in front and presses nothing otherwise, so such a step needs no check; when a command of yours opened the app, that is the step before, with a sleep if the app needs time. What the person says worked did work.
Rules: only commands and keys you saw working here; a task that needs you to look at the screen and decide is a no. What changes (names, the latest item, dates) is looked up again each time, never copied from the results. A param for each thing the person named and could want another of next time (a file, a channel, a song, a place). Parameters and saved values are environment variables: {vars}. Search results come in another order each time: whatever is found by its name must BE that name (compare the whole name with the blank, ignoring case), never simply the first result, and nothing when none is. Finding who or where it is, and finding the newest or current thing there, are two steps. A step that finds nothing must fail its check. A check only reads. As few steps as possible. The last step does what the person wanted to see or have; if that is a fact, it prints one short plain sentence, which HID-Fi shows them (never a dialog or notification: nobody may be there to click). If this task cannot be repeated like that, reply {{"no":"why, in one plain sentence"}}."#
    )
}

fn variable(n: &str) -> bool {
    let shape = n.len() <= 40
        && n.starts_with(|c: char| c.is_ascii_uppercase())
        && n.chars()
            .all(|c| c.is_ascii_uppercase() || c.is_ascii_digit() || c == '_');
    // Names the shell or the system gives a meaning of their own.
    let taken = [
        "PATH",
        "HOME",
        "IFS",
        "SHELL",
        "USER",
        "LOGNAME",
        "PWD",
        "OLDPWD",
        "TMPDIR",
        "ENV",
        "BASH_ENV",
        "ZDOTDIR",
        "LANG",
        "TERM",
        "EDITOR",
        "PAGER",
        "PS4",
        "PROMPT_COMMAND",
        "HISTFILE",
        "FPATH",
        "CDPATH",
        "OPTIND",
        "RANDOM",
        "SECONDS",
        "UID",
        "EUID",
        "TEMP",
        "TMP",
        "USERPROFILE",
        "USERNAME",
        "USERDOMAIN",
        "APPDATA",
        "LOCALAPPDATA",
        "PROGRAMDATA",
        "PROGRAMFILES",
        "COMSPEC",
        "PATHEXT",
        "PSMODULEPATH",
        "SYSTEMROOT",
        "SYSTEMDRIVE",
        "WINDIR",
        "HOMEPATH",
        "HOMEDRIVE",
        "PUBLIC",
        "OS",
    ];
    let family = [
        "LD_", "DYLD_", "LC_", "GIT_", "SSH_", "PYTHON", "PERL", "NODE_",
    ];
    shape && !taken.contains(&n) && !family.iter().any(|f| n.starts_with(f))
}

impl Step {
    pub fn kind(&self) -> Kind {
        if self.press.is_empty() {
            return policy::here(&self.run).kind;
        }
        keys::judge_all(&self.press).map_or(Kind::Never, |v| v.kind)
    }

    /// What to press, `$NAME` in a text filled in. A value stays one line: a line's end would be an Enter.
    pub fn presses(&self, vars: &BTreeMap<String, String>) -> Vec<Press> {
        let fill = |t: &str| {
            let mut out = String::new();
            let mut rest = t;
            while let Some(i) = rest.find('$') {
                out.push_str(&rest[..i]);
                let n = rest[i + 1..]
                    .find(|c: char| !(c.is_ascii_uppercase() || c.is_ascii_digit() || c == '_'))
                    .unwrap_or(rest.len() - i - 1);
                let name = &rest[i + 1..i + 1 + n];
                match vars.get(name) {
                    Some(v) => out.extend(v.chars().map(|c| if c.is_control() { ' ' } else { c })),
                    None => out.push_str(&rest[i..i + 1 + n]),
                }
                rest = &rest[i + 1 + n..];
            }
            out + rest
        };
        self.press
            .iter()
            .map(|p| match p {
                Press::Text(t) => Press::Text(fill(t)),
                p => p.clone(),
            })
            .collect()
    }

    /// What it is known to find, if these are the blanks it was found for.
    pub fn known(&self, params: &[Param], vars: &BTreeMap<String, String>) -> Option<&str> {
        let same = params
            .iter()
            .all(|p| self.found_for.get(&p.name) == vars.get(&p.name));
        (self.same && !self.found.is_empty() && same).then_some(self.found.as_str())
    }

    /// For the person, and for the AI when it did not work.
    pub fn shown(&self) -> String {
        if self.press.is_empty() {
            return self.run.clone();
        }
        let all: Vec<String> = self.press.iter().map(Press::shown).collect();
        format!("{} in {}", all.join(", "), self.app)
    }
}

impl Recipe {
    /// From the AI's words. Err: why it cannot be remembered, for the person.
    pub fn read(text: &str) -> Result<Recipe, String> {
        let (Some(a), Some(b)) = (text.find('{'), text.rfind('}')) else {
            return Err("the AI did not write it down properly".into());
        };
        let v: serde_json::Value = serde_json::from_str(text.get(a..=b).unwrap_or(""))
            .map_err(|_| "the AI did not write it down properly".to_string())?;
        if let Some(no) = v["no"].as_str() {
            return Err(no.chars().take(300).collect());
        }
        let mut r: Recipe = serde_json::from_value(v)
            .map_err(|_| "the AI did not write it down properly".to_string())?;
        for s in &mut r.steps {
            s.found.clear();
            s.found_for.clear();
        }
        r.sound()?;
        Ok(r)
    }

    /// Did the AI say that it cannot be repeated?
    pub fn declined(text: &str) -> bool {
        let part = text
            .find('{')
            .zip(text.rfind('}'))
            .and_then(|(a, b)| text.get(a..=b));
        part.and_then(|t| serde_json::from_str::<serde_json::Value>(t).ok())
            .is_some_and(|v| v["no"].is_string())
    }

    /// May it be kept and run? Also asked of what a dashboard sends back after editing.
    pub fn sound(&self) -> Result<(), String> {
        let no = |s: &str| Err(s.to_string());
        if self.name.trim().is_empty() || self.name.chars().count() > 60 {
            return no("it needs a name of up to 60 letters");
        }
        if self.steps.is_empty() || self.steps.len() > 20 {
            return no("it needs 1 to 20 steps");
        }
        if self.params.len() > 8 || self.says.len() > 8 {
            return no("too many blanks");
        }
        for n in self
            .params
            .iter()
            .map(|p| &p.name)
            .chain(self.steps.iter().map(|s| &s.save).filter(|s| !s.is_empty()))
        {
            if !variable(n) {
                return Err(format!("\"{n}\" cannot be the name of a blank"));
            }
        }
        for s in &self.steps {
            if s.run.trim().is_empty() == s.press.is_empty()
                || s.run.len() > 4000
                || s.check.len() > 1000
                || s.press.len() > 12
                || s.app.len() > 80
            {
                return no("a step is empty or too long");
            }
            if s.same && (s.save.is_empty() || s.kind() != Kind::Look) {
                return no("only a step that looks and saves can stay the same");
            }
            if s.found.len() > 8000 {
                return no("a step is empty or too long");
            }
            if !s.press.is_empty() {
                if let Err(k) = keys::judge_all(&s.press) {
                    return Err(format!("the board does not know {k}"));
                }
                if s.app.trim().is_empty() && !keys::anywhere(&s.press) {
                    return no("it does not say which app its keys are for");
                }
                if !s.save.is_empty() {
                    return no("keys print nothing to keep");
                }
            }
            if s.kind() == Kind::Never {
                return no("it holds something HID-Fi never does");
            }
            if !s.check.is_empty() && policy::here(&s.check).kind != Kind::Look {
                return no("a check may only look");
            }
        }
        Ok(())
    }

    /// The values for a run: what the person gave, else what it was learned with.
    pub fn values(&self, given: &BTreeMap<String, String>) -> BTreeMap<String, String> {
        self.params
            .iter()
            .map(|p| {
                let v = given
                    .get(&p.name)
                    .filter(|v| !v.trim().is_empty())
                    .unwrap_or(&p.default);
                (p.name.clone(), v.trim().chars().take(MAX_VALUE).collect())
            })
            .collect()
    }
}

// ---- "play nbx": which remembered task is meant, without any AI -------------------------------------------------------

/// Words that carry nothing in a request. Not here on purpose: "not", "don't", "stop", "without" - they turn it around.
const FILLER: &[&str] = &[
    "a",
    "an",
    "the",
    "my",
    "me",
    "i",
    "to",
    "of",
    "on",
    "in",
    "for",
    "from",
    "by",
    "at",
    "and",
    "please",
    "can",
    "could",
    "you",
    "want",
    "would",
    "like",
    "just",
    "now",
    "it",
    "is",
    "hey",
    "ok",
    "okay",
    "hidfi",
    "computer",
    "mac",
    "pc",
    "up",
    "some",
    "something",
    "s",
    "again",
    "with",
    "this",
    "that",
];

/// (the word to compare, where it stands in the text)
fn words(t: &str) -> Vec<(String, std::ops::Range<usize>)> {
    let mut out = Vec::new();
    let mut from = None;
    for (i, c) in t.char_indices().chain([(t.len(), ' ')]) {
        // "don't" stays one word; "NASA's" gives "nasa" and a filler "s".
        let quote = matches!(c, '\'' | '\u{2019}');
        let inside = c.is_alphanumeric() || (quote && t[i + c.len_utf8()..].starts_with("t"));
        match (from, inside) {
            (None, true) => from = Some(i),
            (Some(a), false) => {
                out.push((t[a..i].to_lowercase().replace('\u{2019}', "'"), a..i));
                from = None;
            }
            _ => {}
        }
    }
    out
}

fn telling(t: &str) -> Vec<(String, std::ops::Range<usize>)> {
    words(t)
        .into_iter()
        .filter(|(w, _)| !FILLER.contains(&w.as_str()))
        .collect()
}

impl Recipe {
    /// The blanks for `text`, if it can only mean this task - every telling word of it must be explained by the task's own
    /// words. None: not this one, or not certain; then the AI decides, never a guess.
    fn meant(&self, text: &str) -> Option<BTreeMap<String, String>> {
        let said = telling(text);
        if said.is_empty() || said.len() > 20 {
            return None;
        }
        let only = |t: &str| -> Vec<String> { telling(t).into_iter().map(|w| w.0).collect() };
        // Its own name, or a way of asking as it was learned.
        let asked: Vec<&String> = said.iter().map(|w| &w.0).collect();
        if said.len() >= 2
            && self
                .says
                .iter()
                .chain([&self.name])
                .any(|way| only(way).iter().eq(asked.iter().copied()))
        {
            return Some(BTreeMap::new());
        }
        // Every word it knows but its blank's: "count lines in a file" does not ask about a file called "file".
        let known: Vec<String> = self
            .params
            .iter()
            .map(|p| &p.ask)
            .chain([&self.name])
            .chain(&self.says)
            .flat_map(|t| only(t))
            .collect();
        // One of its ways of asking, with something else in its one blank: "play the newest stream of [NASA]".
        if let [p] = self.params.as_slice() {
            for way in self.says.iter().chain([&self.name]) {
                let (lw, ld) = (way.to_lowercase(), p.default.to_lowercase());
                let Some(at) = lw
                    .find(&ld)
                    .filter(|_| !ld.trim().is_empty() && lw.len() == way.len())
                else {
                    continue;
                };
                let (a, b) = (telling(&way[..at]), telling(&way[at + ld.len()..]));
                let mid = said.len().saturating_sub(a.len() + b.len());
                let same = |x: &[(String, std::ops::Range<usize>)],
                            y: &[(String, std::ops::Range<usize>)]| {
                    x.iter().map(|w| &w.0).eq(y.iter().map(|w| &w.0))
                };
                if a.len() + b.len() >= 2
                    && (1..=6).contains(&mid)
                    && same(&a, &said[..a.len()])
                    && same(&b, &said[a.len() + mid..])
                {
                    let v = &text[said[a.len()].1.start..said[a.len() + mid - 1].1.end];
                    if only(v).iter().any(|w| known.contains(w)) && only(v) != only(&p.default) {
                        return None;
                    }
                    return Some([(p.name.clone(), v.trim().to_string())].into());
                }
            }
        }
        // As it was learned: nothing said that the task does not know, and enough of it to be sure.
        let own: Vec<String> = self
            .says
            .iter()
            .chain([&self.name])
            .chain(self.params.iter().map(|p| &p.default))
            .flat_map(|t| telling(t))
            .map(|w| w.0)
            .collect();
        let value: Vec<String> = self
            .params
            .iter()
            .flat_map(|p| telling(&p.default))
            .map(|w| w.0)
            .collect();
        let all = said.iter().all(|(w, _)| own.contains(w));
        let named = said.iter().any(|(w, _)| value.contains(w));
        (all && said.len() >= 2 && (named || said.len() >= 3 || self.params.is_empty()))
            .then(BTreeMap::new)
    }
}

/// `recipes.json` in the app's own folder: on this computer only.
pub struct Book {
    file: PathBuf,
    all: Mutex<Vec<Recipe>>,
}

const MOST: usize = 100;

impl Book {
    pub fn open(dir: &Path) -> Book {
        let file = dir.join("recipes.json");
        let all = std::fs::read(&file)
            .ok()
            .and_then(|b| match serde_json::from_slice::<Vec<Recipe>>(&b) {
                Ok(v) => Some(v),
                Err(e) => {
                    // Never written over: a person's tasks may still be saved by hand.
                    log::warn!("recipes.json could not be read ({e}); kept as recipes.broken.json");
                    let _ = std::fs::rename(&file, dir.join("recipes.broken.json"));
                    None
                }
            })
            .unwrap_or_default();
        Book {
            file,
            all: Mutex::new(all.into_iter().filter(|r| r.sound().is_ok()).collect()),
        }
    }

    fn lock(&self) -> std::sync::MutexGuard<'_, Vec<Recipe>> {
        self.all.lock().unwrap_or_else(|e| e.into_inner())
    }

    pub fn list(&self) -> Vec<Recipe> {
        self.lock().clone()
    }

    /// The one task `text` can only mean, with its blanks. Two that could be meant: none.
    pub fn meant(&self, text: &str) -> Option<(Recipe, BTreeMap<String, String>)> {
        let all = self.lock();
        let mut hits = all.iter().filter_map(|r| Some((r.clone(), r.meant(text)?)));
        let one = hits.next()?;
        hits.next().is_none().then_some(one)
    }

    pub fn get(&self, id: &str) -> Option<Recipe> {
        self.lock().iter().find(|r| r.id == id).cloned()
    }

    fn write(&self, all: &[Recipe]) -> Result<(), String> {
        let tmp = self.file.with_extension("tmp");
        std::fs::write(&tmp, serde_json::to_vec_pretty(all).unwrap_or_default())
            .and_then(|()| std::fs::rename(&tmp, &self.file))
            .map_err(|e| format!("could not be saved: {e}"))
    }

    /// New (no id), or in place of the one with its id. Its id.
    pub fn save(&self, mut r: Recipe) -> Result<String, String> {
        r.name = r.name.trim().to_string();
        r.sound()?;
        let mut all = self.lock();
        let mut next = all.clone();
        match next.iter_mut().find(|x| x.id == r.id && !r.id.is_empty()) {
            Some(x) => *x = r.clone(),
            None => {
                if next.len() >= MOST {
                    return Err(format!("{MOST} tasks are kept - remove one first"));
                }
                let mut b = [0u8; 6];
                getrandom::fill(&mut b).map_err(|e| e.to_string())?;
                r.id = hex::encode(b);
                next.push(r.clone());
            }
        }
        self.write(&next)?;
        *all = next;
        Ok(r.id)
    }

    pub fn remove(&self, id: &str) -> Result<(), String> {
        let mut all = self.lock();
        let next: Vec<Recipe> = all.iter().filter(|r| r.id != id).cloned().collect();
        self.write(&next)?;
        *all = next;
        Ok(())
    }
}

static BOOK: std::sync::OnceLock<Book> = std::sync::OnceLock::new();

/// Where this computer keeps them: the app's own folder, told once at its start.
pub fn keep_in(dir: &Path) {
    let _ = BOOK.set(Book::open(dir));
}

pub fn book() -> Option<&'static Book> {
    BOOK.get()
}

#[cfg(all(test, unix))]
mod tests {
    use super::*;

    fn stream() -> Recipe {
        Recipe::read(
            r#"Here it is: {"name":"Latest stream","says":["play it"],"params":[{"name":"CHANNEL","ask":"Which channel?","default":"THE NBX"}],
            "steps":[{"why":"find","run":"echo \"id-$CHANNEL\"","save":"ID","check":"[[ \"$ID\" == id-* ]]"},{"why":"open","run":"open \"https://a.b/$ID\""}]}"#,
        )
        .unwrap()
    }

    #[test]
    fn what_the_ai_wrote_is_read_and_checked() {
        let r = stream();
        assert_eq!(
            (r.steps.len(), r.params[0].default.as_str()),
            (2, "THE NBX")
        );
        assert_eq!(
            Recipe::read(r#"{"no":"it needs you to choose"}"#),
            Err("it needs you to choose".into())
        );
        for bad in ["", "sorry", "{", "} {", r#"{"name":"x"}"#] {
            assert!(Recipe::read(bad).is_err(), "{bad}");
        }
    }

    #[test]
    fn a_recipe_cannot_carry_what_hid_fi_never_does_nor_take_over_the_shell() {
        let with = |f: &dyn Fn(&mut Recipe)| {
            let mut r = stream();
            f(&mut r);
            r.sound()
        };
        assert!(with(&|_| {}).is_ok());
        assert!(with(&|r| r.steps[0].run = "rm -rf ~".into()).is_err());
        // Keys: for an app, known to the board, and instead of a command.
        let keys = |r: &mut Recipe, k: &str, app: &str| {
            let s = &mut r.steps[0];
            (s.run, s.save, s.app) = (String::new(), String::new(), app.into());
            s.press = vec![Press::Keys(k.into())];
        };
        assert!(with(&|r| keys(r, "F", "Chrome")).is_ok());
        assert!(with(&|r| keys(r, "F", "")).is_err());
        assert!(with(&|r| keys(r, "FOO", "Chrome")).is_err());
        assert!(with(&|r| r.steps[0].press = vec![Press::Keys("F".into())]).is_err());
        assert!(with(&|r| r.steps[0].run = String::new()).is_err());
        assert!(with(&|r| r.steps[0].check = "touch /etc/x".into()).is_err());
        for n in [
            "PATH",
            "IFS",
            "BASH_ENV",
            "DYLD_INSERT_LIBRARIES",
            "a",
            "A B",
            "A;B",
            "",
            "X=1",
        ] {
            assert!(with(&|r| r.params[0].name = n.into()).is_err(), "{n}");
            assert!(
                n.is_empty() || with(&|r| r.steps[0].save = n.into()).is_err(),
                "{n}"
            );
        }
        assert!(with(&|r| r.steps.clear()).is_err());
    }

    #[test]
    fn values_are_the_persons_else_the_learned_ones_and_nothing_extra() {
        let r = stream();
        let v = |k: &str, x: &str| r.values(&[(k.to_string(), x.to_string())].into());
        assert_eq!(v("CHANNEL", " NASA ")["CHANNEL"], "NASA");
        assert_eq!(v("CHANNEL", "  ")["CHANNEL"], "THE NBX");
        let extra = v("PATH", "/tmp");
        assert!(!extra.contains_key("PATH") && extra.len() == 1);
        assert_eq!(v("CHANNEL", &"x".repeat(9999))["CHANNEL"].len(), MAX_VALUE);
    }

    fn nbx() -> Recipe {
        let mut r = stream();
        r.name = "Watch latest live stream".into();
        r.says = vec![
            "Open THE NBX's latest live stream".into(),
            "Play the latest live from THE NBX".into(),
        ];
        r
    }

    #[test]
    fn a_request_that_can_only_mean_it_is_known_with_its_blank() {
        let r = nbx();
        let v = |t: &str| {
            r.meant(t)
                .map(|m| m.get("CHANNEL").cloned().unwrap_or("(as learned)".into()))
        };
        for t in [
            "play nbx",
            "Play the NBX",
            "open the latest live stream of the nbx please",
            "watch NBX live",
            "nbx stream",
        ] {
            assert_eq!(v(t).as_deref(), Some("(as learned)"), "{t}");
        }
        for (t, want) in [
            ("Play the latest live from NASA", "NASA"),
            (
                "play the latest live from Marques Brownlee",
                "Marques Brownlee",
            ),
            ("please open NASA\u{2019}s latest live stream", "NASA"),
            (
                "Open Bank of England's latest live stream",
                "Bank of England",
            ),
        ] {
            assert_eq!(v(t).as_deref(), Some(want), "{t}");
        }
    }

    #[test]
    fn anything_it_does_not_know_is_left_to_the_ai() {
        let r = nbx();
        for t in [
            "don't play nbx",
            "do not play nbx",
            "stop nbx",
            "play nbx music",
            "delete the nbx stream",
            "play nasa",
            "nbx",
            "play",
            "",
            "play the latest",
            "play nbx and turn the volume down",
            "how many subscribers has the nbx",
            "never open THE NBX's latest live stream",
            "record the latest live from THE NBX",
        ] {
            assert_eq!(r.meant(t), None, "{t}");
        }
    }

    #[test]
    fn its_own_words_are_never_taken_for_a_value() {
        let mut r = nbx();
        r.name = "Count lines in a file".into();
        r.says = vec![
            "count the lines in /etc/hosts".into(),
            "line count of a file".into(),
        ];
        r.params[0].default = "/etc/hosts".into();
        r.params[0].ask = "Which file should I count?".into();
        let v = |t: &str| r.meant(t).map(|m| m.get("CHANNEL").cloned());
        assert_eq!(
            v("Count lines in a file"),
            Some(None),
            "its name: as learned"
        );
        assert_eq!(v("count the lines in /etc/hosts"), Some(None));
        assert_eq!(v("count the lines in the file"), Some(None));
        assert_eq!(v("count the lines in which file"), None);
        assert_eq!(
            v("count the lines in notes.txt"),
            Some(Some("notes.txt".into()))
        );
    }

    #[test]
    fn two_that_could_be_meant_are_none() {
        let d = std::env::temp_dir().join(format!("hidfi-meant-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let b = Book::open(&d);
        b.save(nbx()).unwrap();
        assert!(b.meant("play nbx").is_some());
        let mut other = nbx();
        other.name = "Play NBX podcast".into();
        b.save(other).unwrap();
        assert!(b.meant("play nbx").is_none());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn the_book_keeps_changes_and_forgets_and_a_broken_file_is_not_lost() {
        let d = std::env::temp_dir().join(format!("hidfi-book-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        let b = Book::open(&d);
        let id = b.save(stream()).unwrap();
        let mut r = b.get(&id).unwrap();
        r.name = " Mine ".into();
        assert_eq!(b.save(r).unwrap(), id, "changed in place");
        assert_eq!(Book::open(&d).list().len(), 1);
        assert_eq!(Book::open(&d).get(&id).unwrap().name, "Mine");
        b.remove(&id).unwrap();
        assert!(Book::open(&d).list().is_empty());
        std::fs::write(d.join("recipes.json"), "{broken").unwrap();
        assert!(Book::open(&d).list().is_empty());
        assert_eq!(
            std::fs::read_to_string(d.join("recipes.broken.json")).unwrap(),
            "{broken"
        );
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn every_limit_holds_exactly_where_it_is_said() {
        let with = |f: &dyn Fn(&mut Recipe)| {
            let mut r = stream();
            f(&mut r);
            r.sound().is_ok()
        };
        let blank = |i: usize| Param {
            name: format!("P_{i}"),
            ask: "?".into(),
            default: String::new(),
        };
        let keys = |r: &mut Recipe, n: usize, app: usize| {
            let s = &mut r.steps[0];
            (s.run, s.save, s.check) = Default::default();
            s.press = vec![Press::Keys("F".into()); n];
            s.app = "a".repeat(app);
        };
        type Set<'a> = &'a dyn Fn(&mut Recipe, usize);
        let limits: [(&str, usize, Set); 10] = [
            ("name", 60, &|r, n| r.name = "\u{0c95}".repeat(n)),
            ("steps", 20, &|r, n| r.steps = vec![r.steps[0].clone(); n]),
            ("blanks", 8, &|r, n| r.params = (0..n).map(blank).collect()),
            ("ways", 8, &|r, n| r.says = vec!["x".into(); n]),
            ("run", 4000, &|r, n| {
                r.steps[0].run = format!("echo {}", "a".repeat(n - 5))
            }),
            ("check", 1000, &|r, n| {
                r.steps[0].check = format!("[[ -n {} ]]", "a".repeat(n - 9))
            }),
            ("found", 8000, &|r, n| r.steps[0].found = "a".repeat(n)),
            ("keys", 12, &|r, n| keys(r, n, 3)),
            ("app", 80, &|r, n| keys(r, 1, n)),
            ("variable", 40, &|r, n| r.steps[0].save = "A".repeat(n)),
        ];
        for (what, most, set) in limits {
            assert!(with(&|r| set(r, most)), "{what}: {most} are fine");
            assert!(!with(&|r| set(r, most + 1)), "{what}: one more is not");
            assert!(
                !with(&|r| set(r, most * 2 + 1)),
                "{what}: nor twice as many"
            );
        }
        assert!(!with(&|r| r.name = "  ".into()));
        assert!(with(&|r| r.steps[0].same = true));
        assert!(!with(&|r| {
            r.steps[0].same = true;
            r.steps[0].save.clear();
        }));
        assert!(!with(&|r| {
            r.steps[0].same = true;
            r.steps[0].run = "touch x".into();
        }));
        assert!(!with(&|r| {
            keys(r, 1, 3);
            r.steps[0].save = "ID".into();
        }));
    }

    #[test]
    fn a_step_is_shown_as_what_it_does() {
        let mut s = stream().steps[0].clone();
        assert_eq!(s.shown(), "echo \"id-$CHANNEL\"");
        s.press = vec![Press::Keys("ctrl+l".into()), Press::Text("$MY_2".into())];
        s.app = "Chrome".into();
        assert_eq!(s.shown(), "press CTRL+L, type \"$MY_2\" in Chrome");
        let v = [
            ("MY_2".to_string(), "two".to_string()),
            ("MY".into(), "one".into()),
        ]
        .into();
        assert_eq!(s.presses(&v)[1], Press::Text("two".into()));
    }

    #[test]
    fn a_very_long_request_is_the_ais_and_no_blank_is_guessed_without_a_usual_value() {
        let mut r = nbx();
        let nbx = |n: usize| ["nbx"; 20].iter().take(n).copied().collect::<Vec<_>>();
        assert!(r.meant(&nbx(20).join(" ")).is_some());
        assert_eq!(r.meant(&format!("{} live", nbx(20).join(" "))), None);
        r.params[0].default = String::new();
        assert_eq!(r.meant("NASA play latest live from THE NBX"), None);
        // Its lower case is longer than it is: places in one are not places in the other.
        r.params[0].default = "nasa".into();
        r.says = vec!["\u{130}\u{130}\u{130} play stream nasa".into()];
        assert_eq!(r.meant("\u{130}\u{130}\u{130} play stream esa"), None);
    }

    #[test]
    fn three_words_it_knows_are_enough_two_without_the_blank_are_not() {
        let mut r = nbx();
        r.name = "Count lines in a file".into();
        r.says = vec!["line count of a file".into()];
        assert!(r.meant("count file line").is_some());
        assert_eq!(r.meant("count line"), None);
    }

    #[test]
    fn changing_one_task_leaves_the_others_alone() {
        let d = std::env::temp_dir().join(format!("hidfi-others-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let b = Book::open(&d);
        let ids: Vec<String> = ["One", "Two", "Three"]
            .map(|n| {
                let mut r = stream();
                r.name = n.into();
                b.save(r).unwrap()
            })
            .into();
        let mut two = b.get(&ids[1]).unwrap();
        two.name = "Second".into();
        assert_eq!(b.save(two).unwrap(), ids[1]);
        let names: Vec<String> = Book::open(&d).list().into_iter().map(|r| r.name).collect();
        assert_eq!(names, ["One", "Second", "Three"]);
        std::fs::remove_dir_all(&d).unwrap();
    }
}
