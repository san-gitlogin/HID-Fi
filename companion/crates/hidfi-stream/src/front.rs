//! Which app the keys would go to right now (D-45). Asked of the system each time, never remembered: an app can come to
//! the front between the person's yes and the first key.

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Front {
    /// As the person knows it: "Google Chrome"; on Windows and Linux the program's own name.
    pub app: String,
    pub pid: u32,
}

type Ask = Box<dyn Fn() -> Option<Front> + Send + Sync>;
static INSTEAD: std::sync::OnceLock<Ask> = std::sync::OnceLock::new();

/// Another answer than the real one (tests, the serve example).
pub fn from(ask: Ask) {
    let _ = INSTEAD.set(ask);
}

/// None: this system does not tell (Wayland), or nothing is in front.
pub fn front() -> Option<Front> {
    match INSTEAD.get() {
        Some(ask) => ask(),
        None => real(),
    }
}

/// Is `f` the app somebody means by `name`? "Chrome" is "Google Chrome"; "Code" is not "Xcode".
pub fn is(f: &Front, name: &str) -> bool {
    let words = |s: &str| -> Vec<String> {
        s.to_lowercase()
            .trim_end_matches(".exe")
            .split(|c: char| !c.is_alphanumeric())
            .filter(|w| !w.is_empty())
            .map(str::to_string)
            .collect()
    };
    let (have, want) = (words(&f.app), words(name));
    !want.is_empty()
        && have
            .windows(want.len().min(have.len()).max(1))
            .any(|w| w == want)
}

/// GetFrontProcess and not NSWorkspace: its answer is stale away from the main thread (measured 2026-12-05).
#[cfg(target_os = "macos")]
fn real() -> Option<Front> {
    use core_foundation::base::TCFType;
    use core_foundation::string::{CFString, CFStringRef};
    #[repr(C)]
    #[derive(Default)]
    struct Psn {
        high: u32,
        low: u32,
    }
    #[link(name = "ApplicationServices", kind = "framework")]
    extern "C" {
        fn GetFrontProcess(psn: *mut Psn) -> i16;
        fn GetProcessPID(psn: *const Psn, pid: *mut i32) -> i32;
        fn CopyProcessName(psn: *const Psn, name: *mut CFStringRef) -> i32;
    }
    let (mut psn, mut pid, mut name) = (Psn::default(), 0i32, std::ptr::null());
    // SAFETY: every pointer is valid for its call; the name is ours to release (the Copy rule), which the wrapper does.
    unsafe {
        if GetFrontProcess(&mut psn) != 0
            || GetProcessPID(&psn, &mut pid) != 0
            || CopyProcessName(&psn, &mut name) != 0
            || name.is_null()
        {
            return None;
        }
        Some(Front {
            app: CFString::wrap_under_create_rule(name).to_string(),
            pid: u32::try_from(pid).ok()?,
        })
    }
}

#[cfg(windows)]
fn real() -> Option<Front> {
    use windows::core::PWSTR;
    use windows::Win32::Foundation::CloseHandle;
    use windows::Win32::System::Threading::{
        OpenProcess, QueryFullProcessImageNameW, PROCESS_NAME_WIN32,
        PROCESS_QUERY_LIMITED_INFORMATION,
    };
    use windows::Win32::UI::WindowsAndMessaging::{GetForegroundWindow, GetWindowThreadProcessId};
    // SAFETY: the buffers outlive their calls and the handle is closed on every way out.
    unsafe {
        let h = GetForegroundWindow();
        if h.0.is_null() {
            return None;
        }
        let mut pid = 0u32;
        GetWindowThreadProcessId(h, Some(&mut pid));
        let p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, false, pid).ok()?;
        let mut b = [0u16; 1024];
        let mut n = b.len() as u32;
        let got = QueryFullProcessImageNameW(p, PROCESS_NAME_WIN32, PWSTR(b.as_mut_ptr()), &mut n);
        let _ = CloseHandle(p);
        got.ok()?;
        let path = String::from_utf16_lossy(&b[..n as usize]);
        let app = path.rsplit('\\').next()?.trim_end_matches(".exe");
        Some(Front {
            app: app.to_string(),
            pid,
        })
    }
}

#[cfg(target_os = "linux")]
fn real() -> Option<Front> {
    use x11rb::connection::Connection;
    use x11rb::protocol::xproto::{AtomEnum, ConnectionExt};
    if crate::x11::on_wayland() {
        return None;
    }
    let (c, screen) = x11rb::connect(None).ok()?;
    let root = c.setup().roots.get(screen)?.root;
    let atom = |n: &str| Some(c.intern_atom(true, n.as_bytes()).ok()?.reply().ok()?.atom);
    let get = |w, a: u32| {
        c.get_property(false, w, a, AtomEnum::ANY, 0, 256)
            .ok()?
            .reply()
            .ok()
    };
    let win = get(root, atom("_NET_ACTIVE_WINDOW")?)?.value32()?.next()?;
    let class = get(win, AtomEnum::WM_CLASS.into())?.value;
    let pid = get(win, atom("_NET_WM_PID")?).and_then(|p| p.value32()?.next());
    // WM_CLASS: "instance\0Class\0"
    let app = class
        .split(|b| *b == 0)
        .filter(|s| !s.is_empty())
        .next_back()?;
    Some(Front {
        app: String::from_utf8_lossy(app).into_owned(),
        pid: pid.unwrap_or(win),
    })
}

#[cfg(not(any(target_os = "macos", windows, target_os = "linux")))]
fn real() -> Option<Front> {
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_app_is_known_by_its_name_and_not_by_a_piece_of_a_word() {
        let f = |a: &str| Front {
            app: a.into(),
            pid: 1,
        };
        for (have, want) in [
            ("Google Chrome", "Chrome"),
            ("Google Chrome", "google chrome"),
            ("chrome", "chrome.exe"),
            ("Spotify", "Spotify"),
            ("Microsoft\u{a0}Word", "Word"),
        ] {
            assert!(is(&f(have), want), "{have} / {want}");
        }
        for (have, want) in [
            ("Xcode", "Code"),
            ("Terminal", "Spotify"),
            ("Google Chrome", ""),
            ("chrome", "Google Chrome"),
            ("", "Chrome"),
        ] {
            assert!(!is(&f(have), want), "{have} / {want}");
        }
    }
}
