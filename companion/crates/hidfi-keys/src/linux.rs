//! The layout on an X11 desktop, from the X server's own table (XKB): every key, group and level as programs see it. On
//! Wayland no program is told, so nothing is read there and the person picks the layout (docs/DECISIONS.md, D-56).

use crate::{short, Cell, Layout, Reading, ALTGR, CHARS, SHIFT, USAGES};
use std::cell::RefCell;
use std::collections::hash_map::DefaultHasher;
use std::hash::{Hash, Hasher};
use x11rb::protocol::xkb::{self, ConnectionExt as _, GetMapReply, MapPart};
use x11rb::protocol::xproto::ConnectionExt as _;
use x11rb::rust_connection::RustConnection;

/// The core keyboard, whichever it is.
const KEYBOARD: u16 = 0x100;
const M_SHIFT: u16 = 1;
const M_LOCK: u16 = 2;
/// AltGr's modifier wherever xkeyboard-config made the map.
const M_LEVEL3: u16 = 0x80;
const RIGHT_ALT: u8 = 108;
const LEVEL3_SHIFT: u32 = 0xfe03;

/// The X keycode of a USB usage: Linux' own number and 8 (evdev; what every desktop of this century uses).
fn code(usage: u8) -> u8 {
    const LETTERS: [u8; 26] = [
        30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17,
        45, 21, 44,
    ];
    8 + match usage {
        0x04..=0x1d => LETTERS[usage as usize - 4],
        0x1e..=0x27 => usage - 0x1e + 2,
        0x2d => 12,
        0x2e => 13,
        0x2f => 26,
        0x30 => 27,
        0x31 => 43,
        0x33 => 39,
        0x34 => 40,
        0x35 => 41,
        0x36 => 51,
        0x37 => 52,
        0x38 => 53,
        0x64 => 86,
        0x87 => 89,
        0x89 => 124,
        _ => return 0,
    }
}

/// What a key symbol gives, if that is one of the characters the table holds; the accents with Space after them, as the
/// systems' own compose rules have it.
fn cell(sym: u32) -> Cell {
    match sym {
        0x21..=0x7e | 0xa1..=0xff => char::from_u32(sym).map_or(Cell::Nothing, Cell::Char),
        0x0100_0100..=0x0110_ffff => {
            char::from_u32(sym - 0x0100_0000).map_or(Cell::Nothing, Cell::Char)
        }
        0xfe50 => Cell::Accent('`'),
        0xfe51 => Cell::Accent('\''),
        0xfe52 => Cell::Accent('^'),
        0xfe53 => Cell::Accent('~'),
        0xfe57 => Cell::Accent('"'),
        _ => Cell::Nothing,
    }
}

struct Keys<'a> {
    syms: &'a [xkb::KeySymMap],
    types: &'a [xkb::KeyType],
    first: u8,
}

impl Keys<'_> {
    /// The symbol of key `code` in `group` with these modifiers held, and whether Caps Lock is a matter of the key itself.
    fn sym(&self, code: u8, group: usize, mods: u16) -> (u32, bool) {
        let Some(k) = code
            .checked_sub(self.first)
            .and_then(|i| self.syms.get(i as usize))
        else {
            return (0, false);
        };
        let groups = (k.group_info & 0x0f) as usize;
        if groups == 0 {
            return (0, false);
        }
        let g = group % groups;
        let t = &self.types[k.kt_index[g] as usize];
        let of = u16::from(t.mods_mask);
        let held = mods & of;
        let level = t
            .map
            .iter()
            .find(|e| e.active && u16::from(e.mods_mask) == held)
            .map_or(0, |e| e.level as usize);
        let sym = k.syms.get(g * k.width as usize + level).copied();
        (sym.unwrap_or(0), of & M_LOCK != 0)
    }
}

fn reading(map: &GetMapReply, group: usize) -> Option<Reading> {
    let keys = Keys {
        syms: map.map.syms_rtrn.as_deref()?,
        types: map.map.types_rtrn.as_deref()?,
        first: map.first_key_sym,
    };
    let altgr = keys.sym(RIGHT_ALT, group, 0).0 == LEVEL3_SHIFT;
    let mut r = Reading::default();
    for u in USAGES {
        let c = code(u);
        let at = |mods: u16| cell(keys.sym(c, group, mods).0);
        let (plain, up) = (at(0), at(M_SHIFT));
        r.cells.push(((u, 0), plain));
        r.cells.push(((u, SHIFT), up));
        if altgr {
            r.cells.push(((u, ALTGR), at(M_LEVEL3)));
            r.cells.push(((u, SHIFT | ALTGR), at(M_LEVEL3 | M_SHIFT)));
        }
        let (locked, own) = keys.sym(c, group, M_LOCK);
        let locked = match cell(locked) {
            Cell::Char(c) if !own => Cell::Char(c.to_uppercase().next().unwrap_or(c)),
            c => c,
        };
        if plain != up && locked == up {
            r.caps.insert(u);
        }
    }
    // Shortcuts go by the letter. Without Latin letters in the group in use, programs look in the person's other groups.
    for g in std::iter::once(group).chain((0..4).filter(|g| *g != group)) {
        for u in USAGES {
            let at = |mods: u16| match cell(keys.sym(code(u), g, mods).0) {
                Cell::Char(c) if CHARS.contains(&c) => Some(c),
                _ => None,
            };
            if let Some(c) = at(0).filter(|c| c.is_ascii_lowercase()) {
                r.cuts.entry(c).or_insert((u, 0));
                r.cuts.entry(c.to_ascii_uppercase()).or_insert((u, 0));
            }
        }
        for (mods, flag) in [(0, 0), (M_SHIFT, SHIFT)] {
            for u in USAGES {
                if let Cell::Char(c) = cell(keys.sym(code(u), g, mods).0) {
                    if CHARS.contains(&c) && !c.is_ascii_alphabetic() {
                        let f = if c.is_ascii_digit() { 0 } else { flag };
                        r.cuts.entry(c).or_insert((u, f));
                    }
                }
            }
        }
    }
    Some(r)
}

fn ask(c: &RustConnection) -> Option<(GetMapReply, usize)> {
    let none = xkb::VMod::from(0u16);
    let map = c
        .xkb_get_map(
            KEYBOARD,
            MapPart::KEY_TYPES | MapPart::KEY_SYMS,
            MapPart::from(0u16),
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            none,
            0,
            0,
            0,
            0,
            0,
            0,
        )
        .ok()?
        .reply()
        .ok()?;
    let group = c.xkb_get_state(KEYBOARD).ok()?.reply().ok()?.group;
    Some((map, u8::from(group) as usize))
}

fn name(c: &RustConnection, group: usize) -> Option<String> {
    let n = c
        .xkb_get_names(KEYBOARD, xkb::NameDetail::GROUP_NAMES)
        .ok()?
        .reply()
        .ok()?;
    let atom = *n.value_list.groups.as_ref()?.get(group)?;
    let n = c.get_atom_name(atom).ok()?.reply().ok()?.name;
    Some(short(&String::from_utf8_lossy(&n)))
}

fn wayland() -> bool {
    std::env::var_os("WAYLAND_DISPLAY").is_some_and(|v| !v.is_empty())
        || std::env::var("XDG_SESSION_TYPE").is_ok_and(|t| t == "wayland")
}

/// The connection, kept: asked twice a second. A desktop that went away gives None, and the next question tries anew.
fn with<T>(f: impl FnOnce(&RustConnection) -> Option<T>) -> Option<T> {
    thread_local!(static C: RefCell<Option<RustConnection>> = const { RefCell::new(None) });
    if wayland() {
        return None;
    }
    C.with_borrow_mut(|c| {
        if c.is_none() {
            let (new, _) = x11rb::connect(None).ok()?;
            let there = new.xkb_use_extension(1, 0).ok()?.reply().ok()?.supported;
            if !there {
                return None;
            }
            *c = Some(new);
        }
        let got = f(c.as_ref()?);
        if got.is_none() {
            *c = None;
        }
        got
    })
}

pub fn stamp() -> Option<u64> {
    with(|c| {
        let (map, group) = ask(c)?;
        let mut h = DefaultHasher::new();
        group.hash(&mut h);
        for k in map.map.syms_rtrn.as_deref()? {
            (k.kt_index, k.group_info, &k.syms).hash(&mut h);
        }
        Some(h.finish())
    })
}

pub fn read() -> Option<Layout> {
    with(|c| {
        let (map, group) = ask(c)?;
        Some(Layout {
            name: name(c, group)
                .filter(|n| !n.is_empty())
                .unwrap_or("Linux".into()),
            table: reading(&map, group)?.table(),
        })
    })
}
