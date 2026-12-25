//! Windows: the layout of the window the person is typing into - Windows keeps one per window. Reading needs no permission;
//! a window run as administrator tells its layout too.

use crate::{short, Cell, Layout, Reading, ALTGR, CHARS, SHIFT, USAGES};
use windows::core::{w, PCWSTR};
use windows::Win32::Foundation::{HWND, LPARAM, WPARAM};
use windows::Win32::System::Registry::{
    RegCloseKey, RegEnumKeyExW, RegGetValueW, RegOpenKeyExW, HKEY, HKEY_LOCAL_MACHINE, KEY_READ,
    RRF_RT_REG_SZ,
};
use windows::Win32::UI::Input::Ime::ImmGetDefaultIMEWnd;
use windows::Win32::UI::Input::KeyboardAndMouse::{
    GetKeyboardLayout, MapVirtualKeyExW, ToUnicodeEx, HKL, MAPVK_VSC_TO_VK_EX,
};
use windows::Win32::UI::WindowsAndMessaging::{
    GetForegroundWindow, GetGUIThreadInfo, GetWindowThreadProcessId, SendMessageTimeoutW,
    GUITHREADINFO, SMTO_ABORTIFHUNG, WM_IME_CONTROL,
};

/// PC scan code of a USB usage.
fn scan(u: u8) -> u32 {
    const S: [(u8, u32); 50] = [
        (0x35, 0x29),
        (0x1e, 2),
        (0x1f, 3),
        (0x20, 4),
        (0x21, 5),
        (0x22, 6),
        (0x23, 7),
        (0x24, 8),
        (0x25, 9),
        (0x26, 10),
        (0x27, 11),
        (0x2d, 12),
        (0x2e, 13),
        (0x14, 0x10),
        (0x1a, 0x11),
        (0x08, 0x12),
        (0x15, 0x13),
        (0x17, 0x14),
        (0x1c, 0x15),
        (0x18, 0x16),
        (0x0c, 0x17),
        (0x12, 0x18),
        (0x13, 0x19),
        (0x2f, 0x1a),
        (0x30, 0x1b),
        (0x31, 0x2b),
        (0x04, 0x1e),
        (0x16, 0x1f),
        (0x07, 0x20),
        (0x09, 0x21),
        (0x0a, 0x22),
        (0x0b, 0x23),
        (0x0d, 0x24),
        (0x0e, 0x25),
        (0x0f, 0x26),
        (0x33, 0x27),
        (0x34, 0x28),
        (0x1d, 0x2c),
        (0x1b, 0x2d),
        (0x06, 0x2e),
        (0x19, 0x2f),
        (0x05, 0x30),
        (0x11, 0x31),
        (0x10, 0x32),
        (0x36, 0x33),
        (0x37, 0x34),
        (0x38, 0x35),
        (0x64, 0x56),
        (0x87, 0x73),
        (0x89, 0x7d),
    ];
    S.iter().find(|(x, _)| *x == u).map_or(0, |(_, s)| *s)
}

/// The window with the caret, and its thread's layout. A console's window answers through its typing helper's window.
fn now() -> Option<(HWND, HKL)> {
    // SAFETY: plain questions about windows; a window that is gone answers with nothing.
    unsafe {
        let mut g = GUITHREADINFO {
            cbSize: size_of::<GUITHREADINFO>() as u32,
            ..Default::default()
        };
        let focus = if GetGUIThreadInfo(0, &mut g).is_ok() && !g.hwndFocus.is_invalid() {
            g.hwndFocus
        } else {
            GetForegroundWindow()
        };
        if focus.is_invalid() {
            return None;
        }
        for w in [focus, ImmGetDefaultIMEWnd(focus)] {
            if w.is_invalid() {
                continue;
            }
            let h = GetKeyboardLayout(GetWindowThreadProcessId(w, None));
            if !h.is_invalid() {
                return Some((focus, h));
            }
        }
        None
    }
}

/// Chinese, Japanese and Korean: is the helper turning keys into their letters now?
fn helper_on(w: HWND, h: HKL) -> bool {
    if !matches!(h.0 as usize & 0x3ff, 0x04 | 0x11 | 0x12) {
        return false;
    }
    let ask = |what: usize| unsafe {
        let ime = ImmGetDefaultIMEWnd(w);
        let mut r = 0usize;
        if ime.is_invalid()
            || SendMessageTimeoutW(
                ime,
                WM_IME_CONTROL,
                WPARAM(what),
                LPARAM(0),
                SMTO_ABORTIFHUNG,
                50,
                Some(&mut r),
            )
            .0 == 0
        {
            return 0;
        }
        r
    };
    ask(5) != 0 && ask(1) & 1 != 0 // IMC_GETOPENSTATUS, IMC_GETCONVERSIONMODE: native letters
}

pub fn stamp() -> Option<u64> {
    let (w, h) = now()?;
    Some((h.0 as u64) << 1 | u64::from(helper_on(w, h)))
}

pub fn read() -> Option<Layout> {
    let (w, h) = now()?;
    Some(Layout {
        name: short(&name(h)),
        table: reading(h, helper_on(w, h)).table(),
    })
}

fn key(vk: u32, sc: u32, h: HKL, shift: bool, altgr: bool, caps: bool) -> Cell {
    let mut st = [0u8; 256];
    if shift {
        (st[0x10], st[0xa0]) = (0x80, 0x80);
    }
    if altgr {
        (st[0x11], st[0x12], st[0xa2], st[0xa5]) = (0x80, 0x80, 0x80, 0x80);
    }
    if caps {
        st[0x14] = 1;
    }
    let ask = |vk: u32, sc: u32, st: &[u8; 256]| {
        let mut out = [0u16; 8];
        // SAFETY: our own buffers.
        let n = unsafe { ToUnicodeEx(vk, sc, st, &mut out, 0, Some(h)) };
        let one = match char::decode_utf16(out[..n.clamp(0, 8) as usize].iter().copied())
            .collect::<Vec<_>>()[..]
        {
            [Ok(c)] => Some(c),
            _ => None,
        };
        (n, one)
    };
    match ask(vk, sc, &st) {
        (n, _) if n < 0 => {
            let got = ask(0x20, 0x39, &[0; 256]).1;
            for _ in 0..2 {
                ask(0x20, 0x39, &[0; 256]); // nothing may be left waiting for the person's next key
            }
            got.map_or(Cell::Nothing, Cell::Accent)
        }
        (_, Some(c)) if !c.is_control() => Cell::Char(c),
        _ => Cell::Nothing,
    }
}

/// Windows shortcuts go by key number ("virtual key"), not by letter: the same number wherever it sits.
const CUTS: [(char, char, u32); 21] = [
    ('`', '~', 0xc0),
    ('-', '_', 0xbd),
    ('=', '+', 0xbb),
    ('[', '{', 0xdb),
    ('\\', '|', 0xdc),
    (']', '}', 0xdd),
    (';', ':', 0xba),
    ('\'', '"', 0xde),
    (',', '<', 0xbc),
    ('.', '>', 0xbe),
    ('/', '?', 0xbf),
    ('1', '!', 0x31),
    ('2', '@', 0x32),
    ('3', '#', 0x33),
    ('4', '$', 0x34),
    ('5', '%', 0x35),
    ('6', '^', 0x36),
    ('7', '&', 0x37),
    ('8', '*', 0x38),
    ('9', '(', 0x39),
    ('0', ')', 0x30),
];

pub(crate) fn reading(h: HKL, helper: bool) -> Reading {
    let mut r = Reading {
        helper,
        ..Default::default()
    };
    let mut by_vk = std::collections::HashMap::new();
    for u in USAGES {
        let sc = scan(u);
        // SAFETY: a table lookup.
        let vk = unsafe { MapVirtualKeyExW(sc, MAPVK_VSC_TO_VK_EX, Some(h)) } & 0xff;
        if vk == 0 {
            continue;
        }
        by_vk.entry(vk).or_insert(u);
        let (plain, up) = (
            key(vk, sc, h, false, false, false),
            key(vk, sc, h, true, false, false),
        );
        for (m, c) in [
            (0, plain),
            (SHIFT, up),
            (ALTGR, key(vk, sc, h, false, true, false)),
            (SHIFT | ALTGR, key(vk, sc, h, true, true, false)),
        ] {
            r.cells.push(((u, m), c));
        }
        if plain != up && key(vk, sc, h, false, false, true) == up {
            r.caps.insert(u);
        }
    }
    for c in 'a'..='z' {
        if let Some(u) = by_vk.get(&(c.to_ascii_uppercase() as u32)) {
            r.cuts.insert(c, (*u, 0));
            r.cuts.insert(c.to_ascii_uppercase(), (*u, 0));
        }
    }
    for (low, up, vk) in CUTS {
        if let Some(u) = by_vk.get(&vk) {
            r.cuts.insert(low, (*u, 0));
            r.cuts.insert(up, (*u, SHIFT));
        }
    }
    debug_assert!(r.cuts.keys().all(|c| CHARS.contains(c)));
    r
}

const LAYOUTS: PCWSTR = w!(r"SYSTEM\CurrentControlSet\Control\Keyboard Layouts");

fn value(key: HKEY, sub: PCWSTR, name: PCWSTR) -> Option<String> {
    let (mut buf, mut len) = ([0u16; 128], 256u32);
    // SAFETY: the length is the buffer's, in bytes.
    unsafe {
        RegGetValueW(
            key,
            sub,
            name,
            RRF_RT_REG_SZ,
            None,
            Some(buf.as_mut_ptr().cast()),
            Some(&mut len),
        )
    }
    .ok()
    .ok()?;
    Some(String::from_utf16_lossy(
        &buf[..(len as usize / 2).saturating_sub(1)],
    ))
}

/// The layout's name in Windows' own list. The upper half of the handle is the layout: its number, or 0xFnnn for "Layout Id".
fn name(h: HKL) -> String {
    let hi = (h.0 as usize >> 16) & 0xffff;
    // SAFETY: read-only registry calls; the key is closed.
    unsafe {
        let mut root = HKEY::default();
        if RegOpenKeyExW(HKEY_LOCAL_MACHINE, LAYOUTS, None, KEY_READ, &mut root).is_err() {
            return "Windows".into();
        }
        let mut found = None;
        if hi & 0xf000 != 0xf000 {
            let id: Vec<u16> = format!("{hi:08x}\0").encode_utf16().collect();
            found = value(root, PCWSTR(id.as_ptr()), w!("Layout Text"));
        }
        let mut i = 0;
        while found.is_none() && hi & 0xf000 == 0xf000 {
            let (mut n, mut len) = ([0u16; 16], 16u32);
            if RegEnumKeyExW(
                root,
                i,
                Some(windows::core::PWSTR(n.as_mut_ptr())),
                &mut len,
                None,
                None,
                None,
                None,
            )
            .is_err()
            {
                break;
            }
            i += 1;
            let sub = PCWSTR(n.as_ptr());
            if value(root, sub, w!("Layout Id")).and_then(|v| usize::from_str_radix(&v, 16).ok())
                == Some(hi & 0xfff)
            {
                found = value(root, sub, w!("Layout Text"));
            }
        }
        let _ = RegCloseKey(root);
        found.unwrap_or_else(|| "Windows".into())
    }
}

/// Every layout Windows has, by its id: for tests. Loads each one for a moment.
pub fn all() -> Vec<(String, String)> {
    use windows::Win32::UI::Input::KeyboardAndMouse::{
        LoadKeyboardLayoutW, UnloadKeyboardLayout, KLF_NOTELLSHELL,
    };
    let mut out = Vec::new();
    // SAFETY: as in name(); a layout is unloaded after its table is made.
    unsafe {
        let mut root = HKEY::default();
        if RegOpenKeyExW(HKEY_LOCAL_MACHINE, LAYOUTS, None, KEY_READ, &mut root).is_err() {
            return out;
        }
        for i in 0.. {
            let (mut n, mut len) = ([0u16; 16], 16u32);
            if RegEnumKeyExW(
                root,
                i,
                Some(windows::core::PWSTR(n.as_mut_ptr())),
                &mut len,
                None,
                None,
                None,
                None,
            )
            .is_err()
            {
                break;
            }
            if let Ok(h) = LoadKeyboardLayoutW(PCWSTR(n.as_ptr()), KLF_NOTELLSHELL) {
                out.push((
                    String::from_utf16_lossy(&n[..len as usize]),
                    reading(h, false).table(),
                ));
                let _ = UnloadKeyboardLayout(h);
            }
        }
        let _ = RegCloseKey(root);
    }
    out
}
