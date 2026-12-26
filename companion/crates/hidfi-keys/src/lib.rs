//! Which key makes which character on this computer (D-56, docs/KEYBOARD_LANGUAGES.md).
//!
//! A USB keyboard sends key positions and the computer's layout makes the letters, so the board has to know that layout to
//! press the right key. [`watch`] reads it - the layout only, never what is typed - and says when it changed.
//!
//! The table goes to the board as hex: for each of the 94 characters '!'..'~' the USB usage and flags that type it, then the
//! key a shortcut with it presses. hid_fi/keymap.h reads exactly this; tests/vectors/keymap_v1.json holds both to it.

use std::collections::{HashMap, HashSet};
use std::fmt::Write as _;

#[cfg(target_os = "linux")]
mod linux;
#[cfg(target_os = "macos")]
mod mac;
#[cfg(windows)]
mod win;

pub const SHIFT: u8 = 1;
pub const ALTGR: u8 = 2;
/// An accent key: the character comes when Space follows.
pub const SPACE: u8 = 4;
/// Caps Lock works on this key like Shift.
pub const CAPS: u8 = 8;
pub const CHARS: std::ops::RangeInclusive<char> = '!'..='~';

/// The layout in use now.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Layout {
    /// As the person knows it: "French", "German". At most 40 bytes.
    pub name: String,
    /// What the board takes.
    pub table: String,
}

/// What one key gives with these modifiers.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Cell {
    Nothing,
    Char(char),
    /// An accent key, and what it gives when Space follows.
    Accent(char),
}

/// A layout as read from the system, key by key.
#[derive(Default, Debug)]
pub struct Reading {
    /// (usage, SHIFT | ALTGR) in the order keys are preferred.
    pub cells: Vec<((u8, u8), Cell)>,
    /// Usages Caps Lock shifts.
    pub caps: HashSet<u8>,
    /// Shortcuts: character -> usage and whether Shift is needed.
    pub cuts: HashMap<char, (u8, u8)>,
    /// A typing helper (Pinyin, Kana, Hangul) turns keys into something else now: no text by keys, shortcuts still work.
    pub helper: bool,
}

impl Reading {
    /// A plain key before an accent key, fewer modifiers first, the keys in the order they were read.
    pub fn table(&self) -> String {
        let mut text: HashMap<char, (u8, u8)> = HashMap::new();
        if !self.helper {
            for accents in [false, true] {
                for mods in 0..4u8 {
                    for ((u, m), cell) in &self.cells {
                        let (c, f) = match cell {
                            Cell::Char(c) if !accents => (*c, 0),
                            Cell::Accent(c) if accents => (*c, SPACE),
                            _ => continue,
                        };
                        if *m == mods && CHARS.contains(&c) {
                            let caps = if self.caps.contains(u) { CAPS } else { 0 };
                            text.entry(c).or_insert((*u, mods | f | caps));
                        }
                    }
                }
            }
        }
        let mut out = String::with_capacity(564);
        for map in [&text, &self.cuts] {
            for c in CHARS {
                let (u, f) = map.get(&c).copied().unwrap_or((0, 0));
                let _ = write!(out, "{u:02x}{f:x}");
            }
        }
        out
    }
}

/// USB usages of the keys that carry characters, main block first; the extra European, Brazilian and Japanese keys last, so
/// a character found twice is pressed on the key every keyboard has.
pub const USAGES: [u8; 50] = [
    0x35, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2d, 0x2e, 0x14, 0x1a, 0x08,
    0x15, 0x17, 0x1c, 0x18, 0x0c, 0x12, 0x13, 0x2f, 0x30, 0x31, 0x04, 0x16, 0x07, 0x09, 0x0a, 0x0b,
    0x0d, 0x0e, 0x0f, 0x33, 0x34, 0x1d, 0x1b, 0x06, 0x19, 0x05, 0x11, 0x10, 0x36, 0x37, 0x38, 0x64,
    0x87, 0x89,
];

/// At most 40 bytes, cut between letters: what the board stores.
#[cfg_attr(
    not(any(windows, target_os = "macos", target_os = "linux")),
    allow(dead_code)
)]
fn short(name: &str) -> String {
    let mut out = String::new();
    for c in name.chars().filter(|c| !c.is_control()) {
        if out.len() + c.len_utf8() > 40 {
            break;
        }
        out.push(c);
    }
    out.trim().to_string()
}

/// The layout now. None: this system does not tell. On macOS only the main thread may ask.
pub fn read() -> Option<Layout> {
    #[cfg(target_os = "macos")]
    return mac::read();
    #[cfg(windows)]
    return win::read();
    #[cfg(target_os = "linux")]
    return linux::read();
    #[cfg(not(any(windows, target_os = "macos", target_os = "linux")))]
    None
}

/// Every layout this system has: (id, table). For tests: the board's typing is held against each one.
#[doc(hidden)]
pub fn all() -> Vec<(String, String)> {
    #[cfg(target_os = "macos")]
    return mac::all();
    #[cfg(windows)]
    return win::all();
    #[cfg(not(any(windows, target_os = "macos")))]
    Vec::new()
}

/// Cheap: the same number means the same layout, so the table is made only when it changes.
fn stamp() -> Option<u64> {
    #[cfg(target_os = "macos")]
    return mac::stamp();
    #[cfg(windows)]
    return win::stamp();
    #[cfg(target_os = "linux")]
    return linux::stamp();
    #[cfg(not(any(windows, target_os = "macos", target_os = "linux")))]
    None
}

/// Looks twice a second and calls `changed` with each new layout, the first one included. Never ends; one per program.
/// On macOS the asking happens on the main thread, which must run its event loop.
pub fn watch(changed: impl Fn(Layout) + Send + 'static) {
    if cfg!(not(any(windows, target_os = "macos", target_os = "linux"))) {
        return;
    }
    let ask = move || {
        thread_local! {
            static LAST: std::cell::RefCell<(Option<u64>, Option<Layout>)> = const { std::cell::RefCell::new((None, None)) };
        }
        let now = stamp();
        LAST.with_borrow_mut(|(at, last)| {
            if now.is_none() || *at == now {
                return;
            }
            *at = now;
            let l = read();
            if l.is_some() && l != *last {
                last.clone_from(&l);
                if let Some(l) = l {
                    changed(l);
                }
            }
        });
    };
    #[cfg(target_os = "macos")]
    mac::on_main_every_half_second(ask);
    #[cfg(not(target_os = "macos"))]
    std::thread::Builder::new()
        .name("layout".into())
        .spawn(move || loop {
            ask();
            std::thread::sleep(std::time::Duration::from_millis(500));
        })
        .map(|_| ())
        .unwrap_or(());
}

#[cfg(test)]
mod tests {
    use super::*;

    fn cell(t: &str, c: char) -> (u8, u8) {
        let i = (c as usize - '!' as usize) * 3;
        (
            u8::from_str_radix(&t[i..i + 2], 16).unwrap(),
            u8::from_str_radix(&t[i + 2..i + 3], 16).unwrap(),
        )
    }

    fn german() -> Reading {
        let mut r = Reading {
            cells: vec![
                ((0x35, 0), Cell::Accent('^')),
                ((0x64, ALTGR), Cell::Char('|')),
                ((0x14, 0), Cell::Char('q')),
                ((0x14, SHIFT), Cell::Char('Q')),
                ((0x14, ALTGR), Cell::Char('@')),
                ((0x1f, ALTGR), Cell::Char('²')),
                ((0x2e, SHIFT), Cell::Accent('`')),
                ((0x31, SHIFT), Cell::Char('\'')),
                ((0x2e, 0), Cell::Accent('\'')),
            ],
            caps: HashSet::from([0x14]),
            ..Default::default()
        };
        r.cuts.insert('q', (0x14, 0));
        r
    }

    #[test]
    fn a_table_is_94_characters_twice() {
        let t = german().table();
        assert_eq!(t.len(), 564);
        assert!(t
            .bytes()
            .all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase()));
        assert_eq!(cell(&t, 'q'), (0x14, CAPS));
        assert_eq!(cell(&t, '@'), (0x14, ALTGR | CAPS));
        assert_eq!(cell(&t, '^'), (0x35, SPACE));
        assert_eq!(cell(&t, 'x'), (0, 0), "no key makes it");
        assert_eq!(cell(&t[282..], 'q'), (0x14, 0));
    }

    #[test]
    fn a_plain_key_is_taken_before_an_accent() {
        assert_eq!(cell(&german().table(), '\''), (0x31, SHIFT));
    }

    #[test]
    fn with_a_typing_helper_on_only_shortcuts_are_left() {
        let t = Reading {
            helper: true,
            ..german()
        }
        .table();
        assert_eq!(&t[..282], "0".repeat(282));
        assert_eq!(cell(&t[282..], 'q'), (0x14, 0));
    }

    #[test]
    fn names_fit_the_board() {
        assert_eq!(short("  French\n "), "French");
        assert!(short(&"é".repeat(60)).len() <= 40);
    }

    /// On the computer running the tests, whatever it is set to: read twice the same, and a whole table.
    #[test]
    #[cfg(windows)]
    fn this_computers_layout_reads() {
        if let Some(l) = read() {
            assert_eq!(l.table.len(), 564);
            assert_eq!(Some(l), read());
        }
    }
}
