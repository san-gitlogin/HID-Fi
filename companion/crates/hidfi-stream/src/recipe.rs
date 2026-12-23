//! Tasks this computer remembers (docs/AI_NEXT.md, AUPT). A task that worked is written down once by the AI as a recipe -
//! blanks that can change, steps, a check after each - and from then on HID-Fi runs it alone: no AI, no tokens, in the
//! time the commands take. A recipe looks things up again each time ("the latest stream" is today's).
//!
//! What a person fills in reaches the commands as environment variables only, so it can never become a command; and
//! every step is judged again by `hidfi_core::policy` each time it runs.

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
    pub run: String,
    /// The variable that receives what it printed.
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub save: String,
    /// Exit 0 only if the step truly worked.
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub check: String,
}

pub const MAX_VALUE: usize = 300;

/// The words the AI gets, once, after the task worked: it still has the whole conversation in mind.
pub const LEARN: &str = r#"The person wants this computer to remember the task you just did, to repeat it WITHOUT any AI on another day, when the content has changed. Do not run anything now. Reply with ONLY JSON, no code fences:
{"name":"2-5 words","says":["3 short ways a person would ask for it"],"params":[{"name":"UPPER_CASE","ask":"short question","default":"the value from this time"}],"steps":[{"why":"3-8 words","run":"one shell line","save":"UPPER_CASE variable that receives its trimmed output, or leave out","check":"a shell test, exit 0 only if this step truly worked"}]}
Rules: only commands you saw working here. What changes (names, the latest item, dates) is looked up again each time, never copied from the results. Parameters and saved values are environment variables: "$NAME", always in double quotes; URL-encode with jq -rn --arg q "$NAME" '$q|@uri'. A step that finds nothing must fail its check. A check only reads. As few steps as possible. The last step does what the person wanted to see or have. If this task cannot be repeated like that, reply {"no":"why, in one plain sentence"}."#;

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
    ];
    let family = [
        "LD_", "DYLD_", "LC_", "GIT_", "SSH_", "PYTHON", "PERL", "NODE_",
    ];
    shape && !taken.contains(&n) && !family.iter().any(|f| n.starts_with(f))
}

fn judge(c: &str) -> policy::Verdict {
    if cfg!(windows) {
        return policy::Verdict {
            kind: Kind::Danger,
            why: c.into(),
        };
    }
    policy::shell(c)
}

impl Step {
    pub fn kind(&self) -> Kind {
        judge(&self.run).kind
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
        let r: Recipe = serde_json::from_value(v)
            .map_err(|_| "the AI did not write it down properly".to_string())?;
        r.sound()?;
        Ok(r)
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
            if s.run.trim().is_empty() || s.run.len() > 4000 || s.check.len() > 1000 {
                return no("a step is empty or too long");
            }
            if s.kind() == Kind::Never {
                return no("it holds something HID-Fi never does");
            }
            if !s.check.is_empty() && judge(&s.check).kind != Kind::Look && !cfg!(windows) {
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
}
