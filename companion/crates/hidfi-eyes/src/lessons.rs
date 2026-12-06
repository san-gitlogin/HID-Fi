//! Learn from surprises (idea 10): one-line lessons the model wrote after a fix, keyed by the
//! words that say when they apply; they return where those words match, earn weight when the
//! step then succeeds, lose it when it fails, and go once wrong more often than right.
//! Same file and format as tools/agent/lessons.py (~/.hidfi-agent/lessons.jsonl, mode 0600),
//! so lessons carry over between the prototype and the Companion. Measured: 9 -> 4 turns.

use serde::{Deserialize, Serialize};
use std::collections::HashSet;
use std::path::PathBuf;

pub const MAX_LEN: usize = 200;
const RECALL: usize = 3;
const DROP_BELOW: i64 = -2;

#[derive(Serialize, Deserialize, Clone, Debug, PartialEq)]
pub struct Lesson {
    pub id: u64,
    pub when: String,
    pub lesson: String,
    pub weight: i64,
    #[serde(default)]
    pub shown: u64,
    #[serde(default)]
    pub helped: u64,
    #[serde(default)]
    pub failed: u64,
    #[serde(default)]
    pub t: u64,
}

pub fn words(text: &str) -> HashSet<String> {
    text.to_lowercase()
        .split(|c: char| !(c.is_ascii_alphanumeric() || "_.+-".contains(c)))
        .filter(|w| !w.is_empty())
        .map(str::to_string)
        .collect()
}

pub struct Lessons {
    path: PathBuf,
    pub items: Vec<Lesson>,
}

impl Lessons {
    pub fn default_path() -> PathBuf {
        PathBuf::from(std::env::var("HOME").unwrap_or_default()).join(".hidfi-agent/lessons.jsonl")
    }

    pub fn load(path: PathBuf) -> Lessons {
        let items = std::fs::read_to_string(&path)
            .map(|s| {
                s.lines()
                    .filter_map(|l| serde_json::from_str(l).ok())
                    .collect()
            })
            .unwrap_or_default();
        Lessons { path, items }
    }

    fn save(&self) {
        if let Some(dir) = self.path.parent() {
            let _ = std::fs::create_dir_all(dir);
        }
        let tmp = self.path.with_extension("jsonl.tmp");
        let body: String = self
            .items
            .iter()
            .map(|it| serde_json::to_string(it).unwrap() + "\n")
            .collect();
        if std::fs::write(&tmp, body).is_ok() {
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                let _ = std::fs::set_permissions(&tmp, std::fs::Permissions::from_mode(0o600));
            }
            let _ = std::fs::rename(&tmp, &self.path);
        }
    }

    pub fn learn(&mut self, when: &str, lesson: &str) -> String {
        let when: String = when
            .split_whitespace()
            .collect::<Vec<_>>()
            .join(" ")
            .chars()
            .take(80)
            .collect();
        let lesson: String = lesson
            .split_whitespace()
            .collect::<Vec<_>>()
            .join(" ")
            .chars()
            .take(MAX_LEN)
            .collect();
        if when.is_empty() || lesson.is_empty() {
            return "a lesson needs both: when it applies, and what to do".into();
        }
        if let Some(it) = self.items.iter_mut().find(|it| {
            it.when.eq_ignore_ascii_case(&when) && it.lesson.eq_ignore_ascii_case(&lesson)
        }) {
            it.weight += 1;
            let msg = format!("already known (#{}), weight {}", it.id, it.weight);
            self.save();
            return msg;
        }
        let id = self.items.iter().map(|it| it.id).max().unwrap_or(0) + 1;
        let t = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0);
        self.items.push(Lesson {
            id,
            when,
            lesson,
            weight: 1,
            shown: 0,
            helped: 0,
            failed: 0,
            t,
        });
        self.save();
        format!("learned #{id}")
    }

    /// Lessons whose when-words all appear in the context, strongest first.
    pub fn recall(&self, context: &str) -> Vec<Lesson> {
        let cw = words(context);
        let mut hits: Vec<Lesson> = self
            .items
            .iter()
            .filter(|it| {
                let w = words(&it.when);
                !w.is_empty() && w.is_subset(&cw)
            })
            .cloned()
            .collect();
        hits.sort_by(|a, b| b.weight.cmp(&a.weight).then(b.t.cmp(&a.t)));
        hits.truncate(RECALL);
        hits
    }

    pub fn outcome(&mut self, shown: &[u64], ok: bool) {
        if shown.is_empty() {
            return;
        }
        for it in self.items.iter_mut().filter(|it| shown.contains(&it.id)) {
            it.shown += 1;
            if ok {
                it.helped += 1;
                it.weight += 1;
            } else {
                it.failed += 1;
                it.weight -= 1;
            }
        }
        self.items.retain(|it| it.weight > DROP_BELOW);
        self.save();
    }

    pub fn render(hits: &[Lesson]) -> String {
        hits.iter()
            .map(|it| format!("lesson #{} ({}): {}", it.id, it.when, it.lesson))
            .collect::<Vec<_>>()
            .join("\n")
    }

    /// The strongest few, for the session's opening instructions.
    pub fn top(&self, n: usize) -> Vec<Lesson> {
        let mut all = self.items.clone();
        all.sort_by_key(|l| std::cmp::Reverse(l.weight));
        all.truncate(n);
        all
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(name: &str) -> PathBuf {
        let p =
            std::env::temp_dir().join(format!("hidfi-lessons-{}-{name}.jsonl", std::process::id()));
        let _ = std::fs::remove_file(&p);
        p
    }

    #[test]
    fn a_lesson_comes_back_only_where_its_words_match() {
        let mut l = Lessons::load(tmp("match"));
        l.learn("zsh sed -i", "macOS sed needs an argument after -i");
        assert_eq!(l.recall("zsh mac sed -i 's/x/y/' f").len(), 1);
        assert!(l.recall("zsh mac grep foo").is_empty());
    }

    #[test]
    fn repeats_strengthen_and_failures_drop() {
        let p = tmp("weights");
        let mut l = Lessons::load(p.clone());
        l.learn("zsh ls", "use ls -la");
        assert!(l
            .learn("zsh  LS", "use ls -la")
            .starts_with("already known"));
        assert_eq!(l.items[0].weight, 2);
        for _ in 0..4 {
            l.outcome(&[1], false);
        }
        assert!(l.items.is_empty());
        assert!(
            Lessons::load(p).items.is_empty(),
            "and it stays gone on disk"
        );
    }

    #[test]
    fn the_python_prototypes_file_reads_back() {
        let p = tmp("compat");
        std::fs::write(&p, r#"{"id": 3, "when": "zsh mac timeout", "lesson": "`timeout` is not installed on this computer", "weight": 1, "shown": 0, "helped": 0, "failed": 0, "t": 1765000000}
"#).unwrap();
        let l = Lessons::load(p);
        assert_eq!(l.recall("zsh mac timeout 3 sleep 9")[0].id, 3);
    }
}
