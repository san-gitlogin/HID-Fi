//! Letters put straight into the window in front, for what no key of this computer's keyboard makes: Tamil on a French PC,
//! an emoji, Chinese the phone's own keyboard already wrote (D-57). The board cannot do this - a USB keyboard only sends
//! places - so the phone hands the text to the Companion.
//!
//! What was measured (docs/KEYBOARD_LANGUAGES_RESEARCH.md): macOS wants whole words - letter by letter, joined scripts came
//! out in the wrong order in a password box; Windows wants one letter at a time - a word at once, or faster than one in
//! 15 ms, lost letters in Notepad. A Chinese, Japanese or Korean typing helper swallows inserted letters on Windows, so it is
//! closed for the length of the text and put back.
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
    INSTEAD.get().is_some() || cfg!(any(windows, target_os = "macos"))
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
/// Line ends and tabs stand alone: they are keys. `most` 0: letter by letter.
pub fn pieces(text: &str, most: usize) -> Vec<String> {
    let units = |s: &str| s.encode_utf16().count();
    let mut out: Vec<String> = Vec::new();
    let mut now = String::new();
    let text = text.replace("\r\n", "\n");
    for g in text.graphemes(true) {
        if g == "\n" || g == "\t" || g == "\r" {
            out.extend((!now.is_empty()).then(|| std::mem::take(&mut now)));
            out.push(if g == "\t" { "\t" } else { "\n" }.into());
            continue;
        }
        let joined = now.chars().last().is_some_and(joins_on);
        if !now.is_empty() && !joined && (most == 0 || units(&now) + units(g) > most) {
            // back to the last space, if this piece has one
            let cut = now
                .rfind(' ')
                .map(|i| i + 1)
                .filter(|i| most > 0 && *i < now.len() && g != " ");
            let rest = cut.map(|i| now.split_off(i)).unwrap_or_default();
            out.push(std::mem::replace(&mut now, rest));
        }
        now.push_str(g);
    }
    out.extend((!now.is_empty()).then_some(now));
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
    for p in pieces(text, real::PIECE) {
        let why = if stop.load(Ordering::Relaxed) {
            Some(Why::Stopped)
        } else if front::front().map(|f| f.pid) != window {
            Some(Why::Front)
        } else {
            match instead {
                Some(f) => f(&p).err(),
                None => real::put(&p).err(),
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
        GetForegroundWindow, GetWindowThreadProcessId, SendMessageTimeoutW, SMTO_ABORTIFHUNG,
        WM_IME_CONTROL,
    };

    pub const PIECE: usize = 0; // letter by letter
    const PACE: Duration = Duration::from_millis(15);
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
            // SAFETY: the list and its size.
            if unsafe { SendInput(&list, size_of::<INPUT>() as i32) } as usize != list.len() {
                return Err(Why::Refused);
            }
            std::thread::sleep(PACE);
        }
        Ok(())
    }
}

#[cfg(not(any(windows, target_os = "macos")))]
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
                    n <= 20 || p.graphemes(true).count() == 1 || p.chars().any(joins_on),
                    "{n} units: {p}"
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
    fn line_ends_and_tabs_are_keys_of_their_own() {
        assert_eq!(pieces("a\r\nb\tc\n", 20), ["a", "\n", "b", "\t", "c", "\n"]);
    }

    #[test]
    fn too_long_is_refused_whole() {
        let d = insert(&"x".repeat(MAX + 1), &AtomicBool::new(false), |_| {});
        assert_eq!((d.typed, d.why), (0, Some(Why::TooLong)));
    }
}
