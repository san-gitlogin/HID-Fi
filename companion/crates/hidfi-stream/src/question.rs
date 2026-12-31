//! A question of macOS itself on the screen: "... would like to access files in your Documents folder", "... wants to control ...", a
//! password. It holds the command that caused it for up to two minutes, and nobody who is not at the computer knows of it. Here it is
//! only noticed that there is one: whose window, never what is in it, and nothing is ever clicked.

/// The programs of macOS that show such questions, by where they are: names are translated.
#[cfg(target_os = "macos")]
const ASKERS: [&str; 3] = [
    "/UserNotificationCenter.app/Contents/MacOS/UserNotificationCenter",
    "/SecurityAgent.bundle/Contents/MacOS/SecurityAgent",
    "/coreautha.bundle/Contents/MacOS/coreautha",
];

type Ask = Box<dyn Fn(&str) -> Vec<u32> + Send + Sync>;
static INSTEAD: std::sync::OnceLock<Ask> = std::sync::OnceLock::new();

/// Another answer than the real one, by the command that runs (tests).
pub fn from(ask: Ask) {
    let _ = INSTEAD.set(ask);
}

/// The windows of such questions that are open now, by number.
pub fn open(command: &str) -> Vec<u32> {
    match INSTEAD.get() {
        Some(ask) => ask(command),
        None => real(),
    }
}

/// Other systems do not hold a command this way: none.
#[cfg(target_os = "macos")]
fn real() -> Vec<u32> {
    use core_foundation::array::{CFArray, CFArrayRef};
    use core_foundation::base::{CFType, TCFType};
    use core_foundation::dictionary::CFDictionary;
    use core_foundation::number::CFNumber;
    use core_foundation::string::CFString;
    #[link(name = "CoreGraphics", kind = "framework")]
    extern "C" {
        fn CGWindowListCopyWindowInfo(option: u32, relative_to: u32) -> CFArrayRef;
    }
    const ON_SCREEN_ONLY: u32 = 1;
    // SAFETY: the list is ours to release (the Copy rule), which the wrapper does; its values are looked at only as what they are.
    let all: CFArray<CFDictionary<CFString, CFType>> = unsafe {
        let raw = CGWindowListCopyWindowInfo(ON_SCREEN_ONLY, 0);
        if raw.is_null() {
            return vec![];
        }
        CFArray::wrap_under_create_rule(raw)
    };
    let number = |d: &CFDictionary<CFString, CFType>, k: &str| {
        let v = d.find(CFString::new(k))?;
        v.downcast::<CFNumber>()?.to_i64()
    };
    let mut known = std::collections::HashMap::new();
    all.iter()
        .filter_map(|d| {
            let pid = i32::try_from(number(&d, "kCGWindowOwnerPID")?).ok()?;
            let asks = *known.entry(pid).or_insert_with(|| is_asker(&program(pid)));
            asks.then(|| u32::try_from(number(&d, "kCGWindowNumber")?).ok())?
        })
        .collect()
}
#[cfg(not(target_os = "macos"))]
fn real() -> Vec<u32> {
    vec![]
}

#[cfg(target_os = "macos")]
fn is_asker(path: &str) -> bool {
    path.starts_with("/System/Library/") && ASKERS.iter().any(|a| path.ends_with(a))
}
#[cfg(target_os = "macos")]
fn program(pid: i32) -> String {
    let mut b = [0u8; 4096];
    // SAFETY: the buffer is as long as is said.
    let n = unsafe { libc::proc_pidpath(pid, b.as_mut_ptr().cast(), b.len() as u32) };
    String::from_utf8_lossy(&b[..usize::try_from(n).unwrap_or(0)]).into_owned()
}

#[cfg(all(test, target_os = "macos"))]
mod tests {
    use super::*;

    #[test]
    fn only_macos_itself_asks() {
        assert!(is_asker("/System/Library/CoreServices/UserNotificationCenter.app/Contents/MacOS/UserNotificationCenter"));
        assert!(is_asker("/System/Library/Frameworks/Security.framework/Versions/A/MachServices/SecurityAgent.bundle/Contents/MacOS/SecurityAgent"));
        for no in [
            "",
            "/Applications/UserNotificationCenter.app/Contents/MacOS/UserNotificationCenter",
            "/System/Library/CoreServices/NotificationCenter.app/Contents/MacOS/NotificationCenter",
        ] {
            assert!(!is_asker(no), "{no}");
        }
        assert!(program(std::process::id() as i32).contains("hidfi"));
    }

    /// A real one, of our own, open for three seconds: `cargo test -p hidfi-stream -- --ignored a_real_question`.
    #[test]
    #[ignore = "shows a window for three seconds"]
    fn a_real_question_is_seen_and_seen_to_go() {
        use core_foundation::base::TCFType;
        use core_foundation::string::{CFString, CFStringRef};
        use std::time::{Duration, Instant};
        #[link(name = "CoreFoundation", kind = "framework")]
        extern "C" {
            fn CFUserNotificationDisplayNotice(
                timeout: f64,
                flags: usize,
                icon: *const libc::c_void,
                sound: *const libc::c_void,
                local: *const libc::c_void,
                header: CFStringRef,
                message: CFStringRef,
                button: CFStringRef,
            ) -> i32;
        }
        let before = real();
        let (h, m) = (
            CFString::new("HID-Fi test"),
            CFString::new("This closes by itself in three seconds."),
        );
        let no = std::ptr::null();
        // SAFETY: the strings live to the end of the test, the rest may be null.
        let r = unsafe {
            CFUserNotificationDisplayNotice(
                3.0,
                0,
                no,
                no,
                no,
                h.as_concrete_TypeRef(),
                m.as_concrete_TypeRef(),
                std::ptr::null(),
            )
        };
        assert_eq!(r, 0);
        let new = || real().iter().any(|w| !before.contains(w));
        let t = Instant::now();
        while !new() {
            assert!(t.elapsed() < Duration::from_secs(3), "never seen");
            std::thread::sleep(Duration::from_millis(20));
        }
        eprintln!("seen after {:?}", t.elapsed());
        while new() {
            assert!(t.elapsed() < Duration::from_secs(10), "never seen to go");
            std::thread::sleep(Duration::from_millis(50));
        }
        let t = Instant::now();
        (0..100).for_each(|_| drop(real()));
        eprintln!("one look takes {:?}", t.elapsed() / 100);
    }
}
