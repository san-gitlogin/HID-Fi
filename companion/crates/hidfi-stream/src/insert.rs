//! Letters put straight into the window in front, for what no key of this computer's keyboard makes: Tamil on a French PC,
//! an emoji, Chinese the phone's own keyboard already wrote (D-57). The board cannot do this - a USB keyboard only sends
//! places - so the phone hands the text to the Companion.
//!
//! What was measured (docs/KEYBOARD_LANGUAGES_RESEARCH.md): macOS wants whole words - letter by letter, joined scripts came
//! out in the wrong order in a password box; Windows wants one letter at a time - a word at once, or faster than one in
//! 15 ms, lost letters in Notepad. A Chinese, Japanese or Korean typing helper swallows inserted letters on Windows, so it is
//! closed for the length of the text and put back.
//!
//! On Linux (X11) unused keys are lent to the letters; Wayland lets no program type for another.
//!
//! The text goes to one window: when another comes to the front, it stops there and says how much went out.

use crate::front;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, OnceLock};
use unicode_segmentation::UnicodeSegmentation;

/// Bytes at once: some ten thousand letters; at 15 ms each longer would take minutes.
pub const MAX: usize = 16 * 1024;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Why {
    /// macOS has not allowed the Companion to type (Privacy & Security, Accessibility).
    Permission,
    /// Another window came to the front, or none is there.
    Front,
    /// The window belongs to a program run as administrator: Windows drops what we send, without a word.
    Admin,
    /// The system took no more.
    Refused,
    Stopped,
    TooLong,
    /// Another text is still going in.
    Busy,
}

impl Why {
    pub fn word(self) -> &'static str {
        match self {
            Why::Permission => "permission",
            Why::Front => "front",
            Why::Admin => "admin",
            Why::Refused => "refused",
            Why::Stopped => "stopped",
            Why::TooLong => "too_long",
            Why::Busy => "busy",
        }
    }

    /// For the AI, and through it for the person.
    pub fn said(self) -> &'static str {
        match self {
            Why::Permission => "macOS does not let HID-Fi Companion type yet. The person switches it on at the computer: System Settings, Privacy & Security, Accessibility",
            Why::Front => "another window came to the front",
            Why::Admin => "the window belongs to a program run as administrator, which takes no text from other programs",
            Why::Refused => "this computer took no more of it",
            Why::Stopped => "it was stopped",
            Why::TooLong => "it is too long for one time: give it in parts of up to 16 KB",
            Why::Busy => "another text is still going in",
        }
    }
}

/// How many letters, as a person counts them, went out, and why not all.
#[derive(Debug, PartialEq, Eq)]
pub struct Done {
    pub typed: usize,
    pub of: usize,
    pub why: Option<Why>,
}

type Into = Box<dyn Fn(&str) -> Result<(), Why> + Send + Sync>;
static INSTEAD: OnceLock<Into> = OnceLock::new();
/// Somewhere else than the real window (tests, the serve example).
pub fn into(f: Into) {
    let _ = INSTEAD.set(f);
}

/// Can this computer do it at all? Not: is it allowed to - that is asked when somebody uses it.
pub fn able() -> bool {
    #[cfg(target_os = "linux")]
    let here = !crate::x11::on_wayland(); // no program may type for another there
    #[cfg(not(target_os = "linux"))]
    let here = cfg!(any(windows, target_os = "macos"));
    INSTEAD.get().is_some() || here
}

/// Marks that join the letter after them to the one before: never the end of a piece.
fn joins_on(c: char) -> bool {
    matches!(
        c,
        '\u{94d}'
            | '\u{9cd}'
            | '\u{a4d}'
            | '\u{acd}'
            | '\u{b4d}'
            | '\u{bcd}'
            | '\u{c4d}'
            | '\u{ccd}'
            | '\u{d4d}'
            | '\u{dca}'
            | '\u{f84}'
            | '\u{1039}'
            | '\u{103a}'
            | '\u{17d2}'
            | '\u{1a60}'
            | '\u{1b44}'
            | '\u{a9c0}'
            | '\u{200d}'
    )
}

/// The text cut into what goes out at once: at most `most` UTF-16 units, at a space if there is one, never inside a letter.
/// With no space (Khmer, Chinese), not behind a stacked letter if there is another place: Chromium's password box puts the
/// cursor into that letter, and the next piece lands inside it (2026-12-26). Line ends and tabs stand alone: they are keys.
/// `most` 0: letter by letter.
pub fn pieces(text: &str, most: usize) -> Vec<String> {
    let units = |s: &str| s.encode_utf16().count();
    let text = text.replace("\r\n", "\n");
    // Whole letters: marks that join on keep the letter after them.
    let mut letters: Vec<String> = Vec::new();
    for g in text.graphemes(true) {
        match letters.last_mut() {
            Some(l) if l.ends_with(joins_on) && !matches!(g, "\n" | "\t" | "\r") => l.push_str(g),
            _ => letters.push(g.into()),
        }
    }
    let mut out: Vec<String> = Vec::new();
    let mut now: Vec<String> = Vec::new();
    for g in letters {
        if g == "\n" || g == "\t" || g == "\r" {
            out.extend((!now.is_empty()).then(|| std::mem::take(&mut now).concat()));
            out.push(if g == "\t" { "\t" } else { "\n" }.into());
            continue;
        }
        if !now.is_empty() && now.iter().map(|x| units(x)).sum::<usize>() + units(&g) > most {
            let after = |ok: &dyn Fn(&String) -> bool| now.iter().rposition(ok).map(|i| i + 1);
            let cut = after(&|x| x == " ")
                .filter(|i| *i < now.len() && g != " ")
                .or_else(|| after(&|x| !x.contains(joins_on)))
                .filter(|_| most > 0)
                .unwrap_or(now.len());
            let rest = now.split_off(cut);
            out.push(std::mem::replace(&mut now, rest).concat());
            // What was kept back and this letter can be too long together, if it is a very long one.
            if !now.is_empty() && now.iter().map(|x| units(x)).sum::<usize>() + units(&g) > most {
                out.push(std::mem::take(&mut now).concat());
            }
        }
        now.push(g);
    }
    out.extend((!now.is_empty()).then(|| now.concat()));
    out
}

/// Put `text` into the window in front. Blocks until it is in, it cannot go on, or `stop` is set.
pub fn insert(text: &str, stop: &AtomicBool, mut progress: impl FnMut(usize)) -> Done {
    static ONE: Mutex<()> = Mutex::new(());
    let of = text.graphemes(true).count();
    let no = |why| Done {
        typed: 0,
        of,
        why: Some(why),
    };
    if text.len() > MAX {
        return no(Why::TooLong);
    }
    let Ok(_one) = ONE.try_lock() else {
        return no(Why::Busy);
    };
    let instead = INSTEAD.get();
    let window = front::front().map(|f| f.pid);
    if instead.is_none() {
        if let Err(why) = real::ready() {
            return no(why);
        }
        if window.is_none() {
            return no(Why::Front);
        }
    }
    let _helper = instead.is_none().then(real::Quiet::new);
    let mut typed = 0;
    #[cfg(target_os = "linux")]
    let mut at = 0;
    for p in pieces(text, real::PIECE) {
        let why = if stop.load(Ordering::Relaxed) {
            Some(Why::Stopped)
        } else if front::front().map(|f| f.pid) != window {
            Some(Why::Front)
        } else {
            match instead {
                Some(f) => f(&p).err(),
                #[cfg(not(target_os = "linux"))]
                None => real::put(&p).err(),
                #[cfg(target_os = "linux")]
                None => {
                    at += p.len();
                    let rest = text.get(at..).unwrap_or("");
                    real::put_with(&p, &real::ahead(rest)).err()
                }
            }
        };
        if why.is_some() {
            return Done { typed, of, why };
        }
        typed += p.graphemes(true).count();
        progress(typed);
    }
    Done {
        typed,
        of,
        why: None,
    }
}

#[cfg(target_os = "macos")]
mod real {
    use super::Why;
    use std::ffi::c_void;
    use std::time::Duration;

    pub const PIECE: usize = 20; // UTF-16 units: more in one event were cut on older systems
    #[link(name = "CoreGraphics", kind = "framework")]
    extern "C" {
        fn CGPreflightPostEventAccess() -> bool;
        fn CGRequestPostEventAccess() -> bool;
        fn CGEventCreateKeyboardEvent(source: *const c_void, key: u16, down: bool) -> *mut c_void;
        fn CGEventKeyboardSetUnicodeString(e: *mut c_void, len: usize, s: *const u16);
        fn CGEventSetFlags(e: *mut c_void, flags: u64);
        fn CGEventPost(tap: u32, e: *mut c_void);
    }
    #[link(name = "CoreFoundation", kind = "framework")]
    extern "C" {
        fn CFRelease(o: *const c_void);
    }

    pub fn ready() -> Result<(), Why> {
        // SAFETY: plain questions. The request shows macOS' own question once and puts the app on its list.
        unsafe {
            if CGPreflightPostEventAccess() || CGRequestPostEventAccess() {
                return Ok(());
            }
        }
        Err(Why::Permission)
    }

    /// Nothing to quiet: inserted text passes a typing helper by here.
    pub struct Quiet;
    impl Quiet {
        pub fn new() -> Quiet {
            Quiet
        }
    }

    pub fn put(piece: &str) -> Result<(), Why> {
        let (key, units): (u16, Vec<u16>) = match piece {
            "\n" => (36, vec![]),
            "\t" => (48, vec![]),
            p => (0, p.encode_utf16().collect()),
        };
        for down in [true, false] {
            // SAFETY: the event is ours until released; the buffer outlives the call.
            unsafe {
                let e = CGEventCreateKeyboardEvent(std::ptr::null(), key, down);
                if e.is_null() {
                    return Err(Why::Refused);
                }
                if !units.is_empty() {
                    CGEventKeyboardSetUnicodeString(e, units.len(), units.as_ptr());
                }
                CGEventSetFlags(e, 0); // a modifier held on the phone must not turn it into a shortcut
                CGEventPost(0, e);
                CFRelease(e);
            }
        }
        std::thread::sleep(Duration::from_millis(12));
        Ok(())
    }
}

#[cfg(windows)]
mod real {
    use super::Why;
    use std::time::Duration;
    use windows::Win32::Foundation::{CloseHandle, HANDLE, HWND, LPARAM, WPARAM};
    use windows::Win32::Security::{
        GetTokenInformation, TokenElevation, TOKEN_ELEVATION, TOKEN_QUERY,
    };
    use windows::Win32::System::Threading::{
        GetCurrentProcess, OpenProcess, OpenProcessToken, PROCESS_QUERY_LIMITED_INFORMATION,
    };
    use windows::Win32::UI::Input::Ime::ImmGetDefaultIMEWnd;
    use windows::Win32::UI::Input::KeyboardAndMouse::{
        SendInput, INPUT, INPUT_0, INPUT_KEYBOARD, KEYBDINPUT, KEYBD_EVENT_FLAGS, KEYEVENTF_KEYUP,
        KEYEVENTF_UNICODE, VIRTUAL_KEY,
    };
    use windows::Win32::UI::WindowsAndMessaging::{
        GetClassNameW, GetForegroundWindow, GetGUIThreadInfo, GetWindowThreadProcessId,
        SendMessageTimeoutW, GUITHREADINFO, SMTO_ABORTIFHUNG, WM_GETTEXTLENGTH, WM_IME_CONTROL,
    };

    pub const PIECE: usize = 0; // letter by letter
    /// For any window: Notepad lost letters when they came faster.
    const PACE: Duration = Duration::from_millis(15);
    /// For windows of a browser's engine, which keep every letter (every language, companion/tests/languages_real.py): Chrome,
    /// Edge and the many apps built on them, and Firefox.
    const QUICK: Duration = Duration::from_millis(3);
    const ENGINES: [&str; 2] = ["Chrome_WidgetWin_1", "MozillaWindowClass"];

    /// The box with the cursor, if it is one of Windows' own edit controls (Notepad, dialogs, many programs): those say how long
    /// their text is, so each letter is seen to be in before the next one goes. By the clock alone, Windows 11's Notepad let
    /// letters overtake each other on a busy computer: 391 of 893 languages came out wrong (2026-12-26). The same with
    /// WM_CHAR instead of key presses; EM_REPLACESEL does not reach its box from another program.
    fn edit_box() -> Option<HWND> {
        // SAFETY: plain questions, our own buffers.
        unsafe {
            let thread = GetWindowThreadProcessId(GetForegroundWindow(), None);
            let mut g = GUITHREADINFO {
                cbSize: size_of::<GUITHREADINFO>() as u32,
                ..Default::default()
            };
            GetGUIThreadInfo(thread, &mut g).ok()?;
            if g.hwndFocus.is_invalid() {
                return None;
            }
            let mut name = [0u16; 64];
            let n = GetClassNameW(g.hwndFocus, &mut name).clamp(0, 64) as usize;
            let name = String::from_utf16_lossy(&name[..n]).to_lowercase();
            (name == "edit" || name.starts_with("richedit")).then_some(g.hwndFocus)
        }
    }

    /// How long its text is, and where its cursor and marking are: what every letter that arrives changes, also one over marked
    /// text or in a box that completes words by itself. None: it does not answer.
    fn state(w: HWND) -> Option<(usize, usize)> {
        const EM_GETSEL: u32 = 0xb0;
        let ask = |m: u32| {
            let mut n = 0usize;
            // SAFETY: a question without pointers, with a time limit.
            let ok = unsafe {
                SendMessageTimeoutW(
                    w,
                    m,
                    WPARAM(0),
                    LPARAM(0),
                    SMTO_ABORTIFHUNG,
                    1000,
                    Some(&mut n),
                )
            };
            (ok.0 != 0).then_some(n)
        };
        Some((ask(WM_GETTEXTLENGTH)?, ask(EM_GETSEL)?))
    }

    /// Until a letter of `units` (UTF-16) is in, at most `within`: the text exactly that much longer. Any change is not enough: on a
    /// busy computer it can be the letter before (its cursor comes after its text), each next one is then taken for in too early, and
    /// the end of the text is still on its way when we say it is done (2026-12-26). Where the length cannot tell, over marked text or
    /// in a box that corrects words, changed and then at rest is enough.
    fn arrived(w: HWND, before: (usize, usize), units: usize, within: Duration) -> bool {
        let now = std::time::Instant::now;
        let end = now() + within;
        let marked = (before.1 & 0xffff) != (before.1 >> 16 & 0xffff);
        // The same length and only the cursor elsewhere is mostly the letter before, and part of the length half of this one: both
        // have to stay so for long before they count (one text in 893 slipped through at 60 ms, and took two more with it).
        let rest = |len: usize| {
            let short = !marked && (before.0..before.0 + units).contains(&len);
            Duration::from_millis(if short { 600 } else { 60 })
        };
        let (mut last, mut since) = (before, now());
        while now() < end {
            if let Some(n) = state(w) {
                if !marked && n.0 == before.0 + units {
                    return true;
                }
                if n != last {
                    (last, since) = (n, now());
                } else if n != before && since.elapsed() >= rest(n.0) {
                    return true;
                }
            }
            std::thread::sleep(Duration::from_millis(1));
        }
        last != before
    }

    fn pace() -> Duration {
        let mut name = [0u16; 64];
        // SAFETY: a plain question, our own buffer.
        let n = unsafe { GetClassNameW(GetForegroundWindow(), &mut name) }.clamp(0, 64) as usize;
        let name = String::from_utf16_lossy(&name[..n]);
        if ENGINES.contains(&name.as_str()) {
            QUICK
        } else {
            PACE
        }
    }
    const SET_MODE: usize = 2; // IMC_SETCONVERSIONMODE, IMC_SETOPENSTATUS
    const SET_OPEN: usize = 6;

    /// Is that program run as administrator? None: Windows does not even let us ask, which only happens for one that is.
    fn elevated(process: HANDLE) -> Option<bool> {
        // SAFETY: our buffer, its size; the token is closed.
        unsafe {
            let mut token = HANDLE::default();
            OpenProcessToken(process, TOKEN_QUERY, &mut token).ok()?;
            let (mut e, mut n) = (TOKEN_ELEVATION::default(), 0u32);
            let got = GetTokenInformation(
                token,
                TokenElevation,
                Some((&raw mut e).cast()),
                size_of::<TOKEN_ELEVATION>() as u32,
                &mut n,
            );
            let _ = CloseHandle(token);
            got.ok()?;
            Some(e.TokenIsElevated != 0)
        }
    }

    pub fn ready() -> Result<(), Why> {
        // SAFETY: a window that is gone gives no process, and nothing is sent.
        unsafe {
            let mut pid = 0u32;
            GetWindowThreadProcessId(GetForegroundWindow(), Some(&mut pid));
            if pid == 0 {
                return Err(Why::Front);
            }
            if elevated(GetCurrentProcess()) == Some(true) {
                return Ok(());
            }
            let theirs = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, false, pid)
                .ok()
                .and_then(|p| {
                    let e = elevated(p);
                    let _ = CloseHandle(p);
                    e
                });
            if theirs == Some(false) {
                Ok(())
            } else {
                Err(Why::Admin)
            }
        }
    }

    fn helper(w: HWND, what: usize, value: isize) -> usize {
        let mut r = 0usize;
        // SAFETY: a question with a time limit to the window's typing helper.
        unsafe {
            let ime = ImmGetDefaultIMEWnd(w);
            if !ime.is_invalid() {
                SendMessageTimeoutW(
                    ime,
                    WM_IME_CONTROL,
                    WPARAM(what),
                    LPARAM(value),
                    SMTO_ABORTIFHUNG,
                    100,
                    Some(&mut r),
                );
            }
        }
        r
    }

    /// The typing helper of the window, closed while this lives; put back when it goes, also after a panic.
    /// Kept: its window, and its mode - Chinese comes back in English mode otherwise (seen 2026-12-26).
    pub struct Quiet(Option<(HWND, usize)>);
    impl Quiet {
        pub fn new() -> Quiet {
            const GET_OPEN: usize = 5;
            const GET_MODE: usize = 1;
            // SAFETY: a plain question.
            let w = unsafe { GetForegroundWindow() };
            if w.is_invalid() || helper(w, GET_OPEN, 0) == 0 {
                return Quiet(None);
            }
            let mode = helper(w, GET_MODE, 0);
            helper(w, SET_OPEN, 0);
            Quiet(Some((w, mode)))
        }
    }
    impl Drop for Quiet {
        fn drop(&mut self) {
            if let Some((w, mode)) = self.0 {
                std::thread::sleep(Duration::from_millis(150)); // what was sent last is still on its way
                helper(w, SET_OPEN, 1);
                helper(w, SET_MODE, mode as isize);
            }
        }
    }

    pub fn put(piece: &str) -> Result<(), Why> {
        let ev = |vk: u16, unit: u16, flags: KEYBD_EVENT_FLAGS| INPUT {
            r#type: INPUT_KEYBOARD,
            Anonymous: INPUT_0 {
                ki: KEYBDINPUT {
                    wVk: VIRTUAL_KEY(vk),
                    wScan: unit,
                    dwFlags: flags,
                    time: 0,
                    dwExtraInfo: 0,
                },
            },
        };
        let key = match piece {
            "\n" => Some(0x0d),
            "\t" => Some(0x09),
            _ => None,
        };
        let sees = edit_box();
        let pace = pace();
        // One code point at a time: a letter of several (an emoji family) is put together by the program, as from any keyboard.
        for c in piece.chars() {
            let mut both = [0u16; 2];
            let mut list = Vec::with_capacity(4);
            match key {
                Some(vk) => {
                    list.extend([ev(vk, 0, KEYBD_EVENT_FLAGS(0)), ev(vk, 0, KEYEVENTF_KEYUP)])
                }
                None => {
                    let units = c.encode_utf16(&mut both);
                    list.extend(units.iter().map(|u| ev(0, *u, KEYEVENTF_UNICODE)));
                    list.extend(
                        units
                            .iter()
                            .map(|u| ev(0, *u, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP)),
                    );
                }
            }
            let send = || {
                // SAFETY: the list and its size.
                let n = unsafe { SendInput(&list, size_of::<INPUT>() as i32) } as usize;
                if n == list.len() {
                    Ok(())
                } else {
                    Err(Why::Refused)
                }
            };
            // A box that can be watched: a letter it dropped, as Notepad does while it is busy, is sent again. One that takes none
            // (read-only, full) is said, instead of typing on into nothing.
            if let Some((w, before)) = sees.and_then(|w| Some((w, state(w)?))) {
                if key.is_some() {
                    // Enter and Tab may close the box, or leave it: waited for, so that the next letter is not taken for in when
                    // they arrive, but never sent twice and never an error.
                    send()?;
                    arrived(w, before, 1, Duration::from_millis(500));
                    continue;
                }
                let mut there = false;
                for _ in 0..3 {
                    send()?;
                    there = arrived(w, before, c.len_utf16(), Duration::from_secs(2));
                    if there {
                        break;
                    }
                }
                if !there {
                    return Err(Why::Refused);
                }
            } else {
                send()?;
                std::thread::sleep(pace);
            }
        }
        Ok(())
    }
}

/// X11: no way to hand a program finished text, so keys nobody uses are lent to the letters needed, pressed by the server's own
/// test keyboard, and given back. Programs read the keys' meaning when they are told it changed, a moment later: a key is lent
/// again only when all are taken, the longest unused first, after what it typed has long arrived.
#[cfg(target_os = "linux")]
mod real {
    use super::Why;
    use std::sync::Mutex;
    use std::time::Duration;
    use x11rb::connection::Connection;
    use x11rb::protocol::xkb::{self, ConnectionExt as _};
    use x11rb::protocol::xproto::{
        ConnectionExt as _, ModMask, KEY_PRESS_EVENT, KEY_RELEASE_EVENT,
    };
    use x11rb::protocol::xtest::ConnectionExt as _;
    use x11rb::rust_connection::RustConnection;

    pub const PIECE: usize = 0; // letter by letter
    const PACE: Duration = Duration::from_millis(4);
    /// Until programs have read what the keys mean now, and before a key's meaning may change again.
    const TOLD: Duration = Duration::from_millis(60);
    const KEYBOARD: u16 = 0x100;

    struct Lent {
        c: RustConnection,
        root: u32,
        /// Symbols a key holds in the server's table.
        wide: u8,
        /// Keys nobody uses, and the letter each was lent to; the longest unused first.
        keys: Vec<(u8, Option<char>)>,
        caps: bool,
    }
    static NOW: Mutex<Option<Lent>> = Mutex::new(None);

    fn lent() -> std::sync::MutexGuard<'static, Option<Lent>> {
        NOW.lock().unwrap_or_else(|e| e.into_inner())
    }

    fn open() -> Option<Lent> {
        let (c, screen) = x11rb::connect(None).ok()?;
        let s = c.setup();
        let (root, lo, hi) = (s.roots.get(screen)?.root, s.min_keycode, s.max_keycode);
        c.xtest_get_version(2, 2).ok()?.reply().ok()?;
        c.xkb_use_extension(1, 0).ok()?.reply().ok()?;
        let m = c.get_keyboard_mapping(lo, hi - lo + 1).ok()?.reply().ok()?;
        let wide = m.keysyms_per_keycode;
        let keys: Vec<_> = (lo..=hi)
            .zip(m.keysyms.chunks(wide.max(1) as usize))
            .filter(|(_, syms)| syms.iter().all(|s| *s == 0))
            .map(|(k, _)| (k, None))
            .collect();
        let state = c.xkb_get_state(KEYBOARD).ok()?.reply().ok()?;
        let caps = state.locked_mods.contains(ModMask::LOCK);
        (keys.len() >= 4).then_some(Lent {
            c,
            root,
            wide,
            keys,
            caps,
        })
    }

    impl Lent {
        fn caps_lock(&self, on: bool) -> Option<()> {
            let set = if on {
                ModMask::LOCK
            } else {
                ModMask::from(0u16)
            };
            self.c
                .xkb_latch_lock_state(
                    KEYBOARD,
                    ModMask::LOCK,
                    set,
                    false,
                    xkb::Group::M1,
                    ModMask::from(0u16),
                    false,
                    0,
                )
                .ok()?;
            self.c.sync()
        }
        fn mean(&self, key: u8, sym: u32) -> Option<()> {
            let syms = vec![sym; self.wide as usize];
            self.c
                .change_keyboard_mapping(1, key, self.wide, &syms)
                .ok()?;
            Some(())
        }
        fn press(&self, key: u8) -> Option<()> {
            for kind in [KEY_PRESS_EVENT, KEY_RELEASE_EVENT] {
                self.c
                    .xtest_fake_input(kind, key, 0, self.root, 0, 0, 0)
                    .ok()?;
            }
            self.c.sync()
        }
        /// The key that types `ch`, lent to it now if none is; `next` are the letters after it, lent in the same go.
        fn key(&mut self, ch: char, next: &[char]) -> Option<u8> {
            if !self.keys.iter().any(|(_, c)| *c == Some(ch)) {
                std::thread::sleep(TOLD); // what a key typed until now is still being read
                let mut want: Vec<char> = Vec::new();
                for c in std::iter::once(&ch).chain(next) {
                    if !want.contains(c) && want.len() < self.keys.len() {
                        want.push(*c);
                    }
                }
                let missing: Vec<char> = want
                    .iter()
                    .copied()
                    .filter(|w| !self.keys.iter().any(|(_, c)| *c == Some(*w)))
                    .collect();
                let mut free = (0..self.keys.len())
                    .filter(|i| !self.keys[*i].1.is_some_and(|c| want.contains(&c)))
                    .collect::<Vec<_>>()
                    .into_iter();
                for c in missing {
                    let i = free.next()?;
                    let u = c as u32;
                    let sym = if matches!(u, 0x20..=0x7e | 0xa0..=0xff) {
                        u
                    } else {
                        0x0100_0000 | u
                    };
                    self.mean(self.keys[i].0, sym)?;
                    self.keys[i].1 = Some(c);
                }
                self.c.sync()?;
                std::thread::sleep(TOLD);
            }
            let i = self.keys.iter().position(|(_, c)| *c == Some(ch))?;
            let k = self.keys.remove(i);
            self.keys.push(k);
            Some(k.0)
        }
    }

    trait Sync {
        fn sync(&self) -> Option<()>;
    }
    impl Sync for RustConnection {
        /// Everything sent has been done by the server.
        fn sync(&self) -> Option<()> {
            self.get_input_focus().ok()?.reply().ok().map(|_| ())
        }
    }

    pub fn ready() -> Result<(), Why> {
        if crate::x11::on_wayland() {
            return Err(Why::Refused);
        }
        let l = open().ok_or(Why::Refused)?;
        if l.caps {
            l.caps_lock(false); // it would make capitals of letters that have them
        }
        *lent() = Some(l);
        Ok(())
    }

    /// Gives the lent keys back, also after a panic.
    pub struct Quiet;
    impl Quiet {
        pub fn new() -> Quiet {
            Quiet
        }
    }
    impl Drop for Quiet {
        fn drop(&mut self) {
            let Some(l) = lent().take() else { return };
            std::thread::sleep(TOLD * 4); // what was typed last is still being read
            for (k, _) in l.keys.iter().filter(|(_, c)| c.is_some()) {
                l.mean(*k, 0);
            }
            if l.caps {
                l.caps_lock(true);
            }
            let _ = l.c.sync();
        }
    }

    /// The letters after this one, so that keys are lent for many at a time.
    pub fn ahead(text: &str) -> Vec<char> {
        text.chars()
            .filter(|c| !matches!(c, '\n' | '\t'))
            .take(400)
            .collect()
    }

    pub fn put_with(piece: &str, next: &[char]) -> Result<(), Why> {
        let mut now = lent();
        let l = now.as_mut().ok_or(Why::Refused)?;
        for ch in piece.chars() {
            let key = match ch {
                '\n' => 36,
                '\t' => 23,
                _ => l.key(ch, next).ok_or(Why::Refused)?,
            };
            l.press(key).ok_or(Why::Refused)?;
            std::thread::sleep(PACE);
        }
        Ok(())
    }
}

#[cfg(not(any(windows, target_os = "macos", target_os = "linux")))]
mod real {
    use super::Why;
    pub const PIECE: usize = 20;
    pub struct Quiet;
    impl Quiet {
        pub fn new() -> Quiet {
            Quiet
        }
    }
    pub fn ready() -> Result<(), Why> {
        Err(Why::Refused)
    }
    pub fn put(_: &str) -> Result<(), Why> {
        Err(Why::Refused)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const MANY: [&str; 9] = [
        "Hello, World",
        "தமிழ் ஸ்ரீ நிகழ்ச்சிநிரல்கள்",
        "ខ្មែរ មន្ត្រីស្រុកខេត្តសៀមរាប",
        "नमस्ते क्षत्रिय स्वास्थ्यवर्धक",
        "🙂👨‍👩‍👧‍👦🇮🇳👍🏽",
        "你好世界，这是一个没有空格的很长的句子，它必须被切开",
        "العربية ١٢٣ עברית",
        "မြန်မာစကားပြောသူများ",
        "e\u{301}\u{323}\u{302}x",
    ];

    #[test]
    fn nothing_is_lost_whatever_the_size() {
        for t in MANY {
            for most in [0, 1, 8, 20] {
                assert_eq!(pieces(t, most).concat(), t, "{most}");
            }
        }
    }

    #[test]
    fn a_piece_is_short_and_never_cuts_a_letter() {
        for t in MANY {
            let whole: Vec<&str> = t.graphemes(true).collect();
            for p in pieces(t, 20) {
                let n = p.encode_utf16().count();
                assert!(
                    n <= 20 || pieces(&p, 0).len() == 1,
                    "{n} units, and macOS drops what is over 20: {p}"
                );
                assert!(
                    !p.chars().last().is_some_and(joins_on) || t.ends_with(&p),
                    "ends inside a joined letter: {p}"
                );
                assert!(
                    p.graphemes(true).all(|g| whole.contains(&g)),
                    "a letter was cut: {p}"
                );
            }
        }
    }

    #[test]
    fn words_stay_whole_when_they_fit() {
        assert_eq!(
            pieces("one two three four five", 20),
            ["one two three four ", "five"]
        );
        assert_eq!(
            pieces("ខ្មែរ", 20),
            ["ខ្មែរ"],
            "letter by letter this came out in the wrong order"
        );
    }

    #[test]
    fn no_piece_ends_behind_a_stacked_letter_if_it_can_end_elsewhere() {
        let t = "ក្នុងផ្នែកសេចក្ដីថ្លៃ9$";
        let p = pieces(t, 20);
        assert_eq!(p.concat(), t);
        assert_eq!(p[0], "ក្នុងផ្នែកសេច", "{p:?}");
        // Nothing but stacked letters: whole letters all the same.
        let t = "ក្ដី".repeat(12);
        assert!(pieces(&t, 20)
            .iter()
            .all(|p| p.starts_with('ក') && p.ends_with('ី')));
    }

    /// Every language's own text and letters, in every size a system asks for.
    #[test]
    fn no_language_loses_or_splits_a_letter() {
        let all: serde_json::Map<String, serde_json::Value> =
            serde_json::from_str(include_str!("../../../../tests/vectors/languages.json")).unwrap();
        for (k, v) in &all {
            for t in [&v["t"], &v["a"]].into_iter().filter_map(|t| t.as_str()) {
                for most in [0, 20] {
                    let p = pieces(t, most);
                    assert_eq!(p.concat(), t, "{k}");
                    for x in &p {
                        assert!(!x.is_empty());
                        let n = x.encode_utf16().count();
                        assert!(
                            most == 0 || n <= 20 || pieces(x, 0).len() == 1,
                            "{k}: {n} units: {x}"
                        );
                    }
                    assert!(
                        p[..p.len() - 1].iter().all(|x| !x.ends_with(joins_on)),
                        "{k}"
                    );
                }
            }
        }
    }

    #[test]
    fn line_ends_and_tabs_are_keys_of_their_own() {
        assert_eq!(pieces("a\r\nb\tc\n", 20), ["a", "\n", "b", "\t", "c", "\n"]);
    }

    #[test]
    fn too_long_is_refused_whole() {
        let d = insert(&"x".repeat(MAX + 1), &AtomicBool::new(false), |_| {});
        assert_eq!((d.typed, d.why), (0, Some(Why::TooLong)));
    }
}
