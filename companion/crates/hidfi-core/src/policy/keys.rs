//! Real keys, pressed by the board, for the policy. Keys reach everything the person can reach, so the rules are about
//! what a key can set off: Enter runs whatever stands in a terminal, typed text can be a command. Both are asked about
//! every time, with the text shown.

use super::{Kind, Kind::*, Verdict};
use serde::{Deserialize, Serialize};

/// One thing the board does, as the dashboard sends it on.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Press {
    /// `CTRL+L`, `ESC`: the names of docs/COMMANDS.md.
    Keys(String),
    Text(String),
    /// `volume_up`, `play_pause`
    Media(String),
}

/// Letters in one text: a page, which a person can still read before the yes - and in any script no more than goes in at
/// once (hidfi-stream insert::MAX, 4 bytes a letter).
const TEXT: usize = 4000;

const MEDIA: &[&str] = &[
    "volume_up",
    "volume_down",
    "mute",
    "play_pause",
    "next",
    "previous",
    "stop",
    "brightness_up",
    "brightness_down",
];

/// The one name for each modifier.
fn modifier(k: &str) -> Option<&'static str> {
    Some(match k {
        "CTRL" | "CONTROL" | "RCTRL" => "CTRL",
        "ALT" | "OPTION" | "RALT" | "ALTGR" => "ALT",
        "SHIFT" | "RSHIFT" => "SHIFT",
        "GUI" | "WIN" | "WINDOWS" | "CMD" | "COMMAND" | "SUPER" | "META" | "RGUI" => "GUI",
        _ => return None,
    })
}

/// Err: the name the board does not know. Checked here, or the rest of the combination would go out without it.
pub fn judge(p: &Press) -> Result<Verdict, String> {
    let v = |kind: Kind| {
        Ok(Verdict {
            kind,
            why: p.shown(),
        })
    };
    let combo = match p {
        Press::Media(m) if MEDIA.contains(&m.as_str()) => return v(Show),
        Press::Media(m) => return Err(m.clone()),
        Press::Text(t) if t.is_empty() || t.chars().count() > TEXT => {
            return Err(format!(
                "an empty text, or one of more than {TEXT} letters: give it in parts"
            ))
        }
        Press::Text(_) => return v(Danger),
        Press::Keys(k) => k.to_uppercase(),
    };
    let (mut mods, mut key) = (Vec::new(), None);
    for k in combo.split('+').map(str::trim) {
        if let Some(m) = modifier(k) {
            mods.push(m);
        } else if key.replace(k.to_string()).is_some() {
            return Err(format!("{combo} (one key with its modifiers at a time)"));
        }
    }
    mods.sort_unstable();
    mods.dedup();
    let Some(key) = key else {
        return Err(format!("{combo} (modifiers alone)"));
    };
    let one = key.chars().count() == 1 && key.is_ascii() && !key.trim().is_empty();
    let f = key
        .strip_prefix('F')
        .and_then(|n| n.parse::<u8>().ok())
        .is_some_and(|n| (1..=12).contains(&n));
    let moves = [
        "UP", "DOWN", "LEFT", "RIGHT", "HOME", "END", "PAGEUP", "PAGEDOWN", "ESC", "TAB",
    ];
    let others = [
        "ENTER",
        "SPACE",
        "BACKSPACE",
        "DELETE",
        "INSERT",
        "CAPSLOCK",
        "PRINTSCREEN",
        "MENU",
        "PLUS",
        "MINUS",
        "EQUALS",
    ];
    let key = key.as_str();
    if !(one || f || moves.contains(&key) || others.contains(&key)) {
        return Err(key.to_string());
    }
    v(match mods.as_slice() {
        [] | ["SHIFT"] if moves.contains(&key) => Show,
        [] if ["F5", "F11"].contains(&key) => Show,
        // A letter means something to the app in front (f: full screen); Space presses the button that has the focus.
        [] if one || ["SPACE", "PLUS", "MINUS", "EQUALS"].contains(&key) => Change,
        // The browser's and most apps' own: a tab, the address bar, find, reload, zoom, going back.
        ["CTRL"] | ["GUI"]
            if [
                "T", "L", "F", "R", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "PLUS",
                "MINUS", "TAB", "[", "]",
            ]
            .contains(&key)
                && !(mods == ["GUI"] && key == "R" && cfg!(windows)) =>
        {
            Change
        }
        ["ALT"] if ["TAB", "LEFT", "RIGHT"].contains(&key) => Change,
        _ => Danger,
    })
}

/// The most serious of them.
pub fn judge_all(all: &[Press]) -> Result<Verdict, String> {
    let mut worst: Option<Verdict> = None;
    for p in all {
        let v = judge(p)?;
        if worst.as_ref().is_none_or(|w| v.kind > w.kind) {
            worst = Some(v);
        }
    }
    worst.ok_or_else(|| "nothing".into())
}

/// Sound and brightness keys mean the same whatever is in front.
pub fn anywhere(all: &[Press]) -> bool {
    all.iter().all(|p| matches!(p, Press::Media(_)))
}

impl Press {
    /// For the person: what is pressed or typed.
    pub fn shown(&self) -> String {
        match self {
            Press::Keys(k) => format!("press {}", k.to_uppercase()),
            Press::Text(t) => format!("type \"{t}\""),
            Press::Media(m) => format!("press {}", m.replace('_', " ")),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn k(s: &str) -> Result<Kind, String> {
        judge(&Press::Keys(s.into())).map(|v| v.kind)
    }

    #[test]
    fn moving_about_and_sound_run_at_once() {
        for s in ["ESC", "tab", "SHIFT+TAB", "PAGEDOWN", "f11", "LEFT"] {
            assert_eq!(k(s), Ok(Show), "{s}");
        }
        assert_eq!(judge(&Press::Media("mute".into())).unwrap().kind, Show);
    }

    #[test]
    fn what_can_run_a_command_or_send_is_asked_every_time() {
        for s in [
            "ENTER",
            "CMD+SPACE",
            "ALT+F4",
            "CMD+Q",
            "CTRL+ALT+DELETE",
            "CTRL+C",
            "CTRL+V",
            "CMD+V",
            "CTRL+ENTER",
            "DELETE",
            "CMD+BACKSPACE",
            "CTRL+W",
            "CTRL+SHIFT+T",
            "SHIFT+ENTER",
            "SUPER+X",
            "ALT+ENTER",
            "CTRL+D",
        ] {
            assert_eq!(k(s), Ok(Danger), "{s}");
        }
        for t in ["rm -rf x", "hello", "a\n"] {
            assert_eq!(judge(&Press::Text(t.into())).unwrap().kind, Danger, "{t}");
        }
    }

    #[test]
    fn what_an_app_makes_of_a_key_needs_the_tasks_yes() {
        for s in ["SPACE", "f", "CTRL+T", "CMD+L", "ALT+TAB", "CTRL+PLUS"] {
            assert_eq!(k(s), Ok(Change), "{s}");
        }
    }

    #[test]
    fn several_are_as_serious_as_the_worst_and_shown_as_they_go_out() {
        let (esc, f, up) = (
            Press::Keys("esc".into()),
            Press::Keys("F".into()),
            Press::Media("volume_up".into()),
        );
        let text = Press::Text("a b".into());
        let of = |v: &[&Press]| {
            let v: Vec<Press> = v.iter().map(|p| (*p).clone()).collect();
            (judge_all(&v).map(|v| v.kind), anywhere(&v))
        };
        assert_eq!(of(&[&esc, &f]), (Ok(Change), false));
        assert_eq!(of(&[&text, &f, &esc]), (Ok(Danger), false));
        assert_eq!(of(&[&f, &text]), (Ok(Danger), false));
        assert_eq!(of(&[&up, &esc]), (Ok(Show), false));
        assert_eq!(of(&[&up, &up]), (Ok(Show), true));
        assert!(judge_all(&[]).is_err());
        assert!(judge_all(&[esc.clone(), Press::Keys("FOO".into())]).is_err());
        assert_eq!(
            judge_all(&[esc.clone(), text.clone(), Press::Keys("ENTER".into())])
                .unwrap()
                .why,
            "type \"a b\""
        );
        assert_eq!(
            [esc.shown(), text.shown(), up.shown()],
            ["press ESC", "type \"a b\"", "press volume up"]
        );
    }

    #[test]
    fn a_text_has_a_length_and_every_modifier_counts() {
        let t = |n: usize| judge(&Press::Text("x".repeat(n)));
        assert!(t(1).is_ok() && t(TEXT).is_ok() && t(TEXT + 1).is_err());
        for (s, want) in [
            ("GUI+T", Change),
            ("CTRL+R", Change),
            // Reload on a Mac; on Windows the box that runs whatever is typed next.
            ("GUI+R", if cfg!(windows) { Danger } else { Change }),
            ("GUI+SHIFT+T", Danger),
            ("CTRL+ALT+T", Danger),
            ("ALT+TAB", Change),
            ("CTRL+TAB", Change),
            ("ALT+F", Danger),
            ("CTRL+X", Danger),
            ("RCTRL+L", Change),
            ("SHIFT+a", Danger),
            ("SHIFT+UP", Show),
            ("CTRL+UP", Danger),
            ("F5", Show),
            ("F4", Danger),
            ("PRINTSCREEN", Danger),
        ] {
            assert_eq!(k(s), Ok(want), "{s}");
        }
    }

    #[test]
    fn a_name_the_board_does_not_know_is_not_sent_at_all() {
        for s in ["CTRL+FOO", "", "CTRL", "A+B", "F13", "\u{e9}", "+"] {
            assert!(k(s).is_err(), "{s}");
        }
        assert!(judge(&Press::Media("eject".into())).is_err());
        assert!(judge(&Press::Text(String::new())).is_err());
    }
}
