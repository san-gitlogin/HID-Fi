//! macOS eyes: read the computer through accessibility and the window server, read-only.
//! Needs the Accessibility permission for the app that runs it (the Companion).
//! Port of tools/agent/mac_ax.py; same rules - see its notes for why each one exists.

use core_foundation::array::{CFArray, CFArrayRef};
use core_foundation::base::{CFType, CFTypeRef, TCFType};
use core_foundation::boolean::CFBoolean;
use core_foundation::dictionary::CFDictionary;
use core_foundation::number::CFNumber;
use core_foundation::string::{CFString, CFStringRef};
use std::ffi::c_void;

type AXUIElementRef = *const c_void;

#[link(name = "ApplicationServices", kind = "framework")]
extern "C" {
    fn AXIsProcessTrusted() -> bool;
    fn AXUIElementCreateApplication(pid: i32) -> AXUIElementRef;
    fn AXUIElementCopyAttributeValue(
        e: AXUIElementRef,
        attr: CFStringRef,
        out: *mut CFTypeRef,
    ) -> i32;
    fn AXUIElementSetMessagingTimeout(e: AXUIElementRef, seconds: f32) -> i32;
    fn AXUIElementPerformAction(e: AXUIElementRef, action: CFStringRef) -> i32;
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct Point {
    pub x: f64,
    pub y: f64,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
struct Size {
    w: f64,
    h: f64,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
struct Rect {
    origin: Point,
    size: Size,
}

#[link(name = "CoreGraphics", kind = "framework")]
extern "C" {
    fn CGWindowListCopyWindowInfo(option: u32, relative_to: u32) -> CFArrayRef;
    fn CGEventCreate(source: *const c_void) -> *const c_void;
    fn CGEventGetLocation(event: *const c_void) -> Point;
    fn CGMainDisplayID() -> u32;
    fn CGDisplayBounds(display: u32) -> Rect;
}

#[link(name = "ApplicationServices", kind = "framework")]
extern "C" {
    fn AXValueGetValue(value: CFTypeRef, kind: u32, out: *mut c_void) -> bool;
}

/// Seconds since any keyboard or mouse input (every HID device, the board included).
pub fn hid_idle_seconds() -> f64 {
    #[link(name = "CoreGraphics", kind = "framework")]
    extern "C" {
        fn CGEventSourceSecondsSinceLastEventType(state: i32, kind: u32) -> f64;
    }
    unsafe { CGEventSourceSecondsSinceLastEventType(1, u32::MAX) } // HID system state, any input
}

/// Where the cursor really is (screen points).
pub fn cursor() -> Point {
    unsafe {
        let ev = CGEventCreate(std::ptr::null());
        let p = CGEventGetLocation(ev);
        core_foundation_sys::base::CFRelease(ev as CFTypeRef);
        p
    }
}

/// The main display's bounds: (x0, y0, x1, y1).
pub fn main_display() -> (f64, f64, f64, f64) {
    let r = unsafe { CGDisplayBounds(CGMainDisplayID()) };
    (
        r.origin.x,
        r.origin.y,
        r.origin.x + r.size.w,
        r.origin.y + r.size.h,
    )
}

const ON_SCREEN_ONLY: u32 = 1 << 0;
const EXCLUDE_DESKTOP: u32 = 1 << 4;

/// Whether this process may read other apps through accessibility.
pub fn trusted() -> bool {
    unsafe { AXIsProcessTrusted() }
}

/// A window the window server lists: owner, title (needs Screen Recording), layer, bounds.
#[derive(Debug, Clone)]
pub struct WindowInfo {
    pub number: u32,
    /// (x, y, width, height) in screen points
    pub bounds: (f64, f64, f64, f64),
    pub pid: i32,
    pub owner: String,
    pub title: String,
    pub layer: i64,
    pub alpha: f64,
}

fn dict_str(d: &CFDictionary<CFString, CFType>, k: &str) -> Option<String> {
    d.find(CFString::new(k))
        .and_then(|v| v.downcast::<CFString>())
        .map(|s| s.to_string())
}

fn dict_num(d: &CFDictionary<CFString, CFType>, k: &str) -> Option<f64> {
    d.find(CFString::new(k))
        .and_then(|v| v.downcast::<CFNumber>())
        .and_then(|n| n.to_f64())
}

/// On-screen windows, front to back.
pub fn windows_on_screen() -> Vec<WindowInfo> {
    let raw = unsafe { CGWindowListCopyWindowInfo(ON_SCREEN_ONLY | EXCLUDE_DESKTOP, 0) };
    if raw.is_null() {
        return vec![];
    }
    let arr: CFArray<CFDictionary<CFString, CFType>> =
        unsafe { CFArray::wrap_under_create_rule(raw) };
    arr.iter()
        .map(|d| WindowInfo {
            number: dict_num(&d, "kCGWindowNumber").unwrap_or(0.0) as u32,
            bounds: d
                .find(CFString::new("kCGWindowBounds"))
                .and_then(|v| v.downcast::<CFDictionary>())
                .map(|b| {
                    let b: CFDictionary<CFString, CFType> =
                        unsafe { CFDictionary::wrap_under_get_rule(b.as_concrete_TypeRef()) };
                    let n = |k: &str| dict_num(&b, k).unwrap_or(0.0);
                    (n("X"), n("Y"), n("Width"), n("Height"))
                })
                .unwrap_or_default(),
            pid: dict_num(&d, "kCGWindowOwnerPID").unwrap_or(0.0) as i32,
            owner: dict_str(&d, "kCGWindowOwnerName").unwrap_or_default(),
            title: dict_str(&d, "kCGWindowName").unwrap_or_default(),
            layer: dict_num(&d, "kCGWindowLayer").unwrap_or(0.0) as i64,
            alpha: dict_num(&d, "kCGWindowAlpha").unwrap_or(1.0),
        })
        .collect()
}

#[repr(C)]
#[derive(Default)]
struct ProcessSerialNumber {
    high: u32,
    low: u32,
}

#[link(name = "ApplicationServices", kind = "framework")]
extern "C" {
    fn GetFrontProcess(psn: *mut ProcessSerialNumber) -> i32;
    fn GetProcessPID(psn: *const ProcessSerialNumber, pid: *mut i32) -> i32;
}

/// The app the keyboard goes to, asked of LaunchServices every time (live from any thread, ~2 us).
/// Not NSWorkspace's cached answer (stale off the main run loop; measured 2026-12-05), and not the
/// owner of the top window: an app can be active with no window, and then the terminal is still
/// on top while every key goes to the other app (a TextEdit copy from `open -n`, 2026-12-06).
pub fn active_pid() -> Option<i32> {
    let mut psn = ProcessSerialNumber::default();
    let mut pid = 0;
    // SAFETY: both pointers are valid for the call; the functions only write through them.
    let ok = unsafe { GetFrontProcess(&mut psn) == 0 && GetProcessPID(&psn, &mut pid) == 0 };
    (ok && pid > 0).then_some(pid)
}

/// The active app; the owner of the top window only where LaunchServices does not answer.
pub fn front_pid() -> Option<i32> {
    active_pid().or_else(|| {
        windows_on_screen()
            .into_iter()
            .find(|w| w.layer == 0 && w.alpha > 0.0)
            .map(|w| w.pid)
    })
}

/// Every menu command of an app: (path, shortcut, item), e.g. ("File > Save As…", "⇧⌘S"). The same walk
/// as tools/agent/mac_ax.py menu_catalogue.
pub fn menu_catalogue(pid: i32) -> Vec<(String, String, Element)> {
    fn mods(m: i64) -> &'static str {
        match m {
            0 => "⌘",
            1 => "⇧⌘",
            2 => "⌥⌘",
            3 => "⌥⇧⌘",
            4 => "⌃⌘",
            5 => "⌃⇧⌘",
            6 => "⌃⌥⌘",
            8 => "",
            9 => "⇧",
            12 => "⌃",
            24 => "⌥",
            _ => "?",
        }
    }
    fn rec(x: Element, path: &[String], d: usize, out: &mut Vec<(String, String, Element)>) {
        if d > 8 {
            return;
        }
        let role = x.role();
        let title = x.string("AXTitle").unwrap_or_default();
        let mut here = path.to_vec();
        let is_item = role == "AXMenuItem";
        if (role == "AXMenuBarItem" || is_item) && !title.is_empty() {
            here.push(title);
        }
        let kids = x.children("AXChildren");
        if is_item && here.len() > path.len() {
            let ch = x.string("AXMenuItemCmdChar").unwrap_or_default();
            let key = if ch.is_empty() {
                String::new()
            } else {
                format!(
                    "{}{ch}",
                    mods(x.number("AXMenuItemCmdModifiers").unwrap_or(0.0) as i64)
                )
            };
            let shown = if here.first().map(String::as_str) == Some("Apple") {
                &here[1..]
            } else {
                &here[..]
            };
            out.push((shown.join(" > "), key, x));
        }
        for k in kids {
            rec(k, &here, d + 1, out);
        }
    }
    let mut out = vec![];
    if let Some(bar) = Element::app(pid).element("AXMenuBar") {
        rec(bar, &[], 0, &mut out);
    }
    out
}

/// The app's own menus, as the menu bar shows them (the Apple menu left out).
pub fn menu_bar_titles(pid: i32) -> Vec<String> {
    Element::app(pid)
        .element("AXMenuBar")
        .map(|bar| {
            bar.children("AXChildren")
                .into_iter()
                .filter_map(|k| k.string("AXTitle"))
                .filter(|t| !t.is_empty() && t != "Apple")
                .collect()
        })
        .unwrap_or_default()
}

/// The window-server number of the active app's frontmost normal window: stable for the window's
/// life, unlike its title (a terminal renames itself to the running command when Enter is pressed).
/// None when the active app has no window - keys typed then reach no window anyone can see.
pub fn front_window_number() -> Option<u32> {
    let pid = front_pid()?;
    windows_on_screen()
        .into_iter()
        .find(|w| w.layer == 0 && w.alpha > 0.0 && w.pid == pid)
        .map(|w| w.number)
}

/// One accessibility element (an app, a window, a control).
pub struct Element(CFType);

impl Element {
    pub fn app(pid: i32) -> Element {
        let e = unsafe { AXUIElementCreateApplication(pid) };
        unsafe { AXUIElementSetMessagingTimeout(e, 1.0) };
        Element(unsafe { CFType::wrap_under_create_rule(e as CFTypeRef) })
    }

    fn raw(&self) -> AXUIElementRef {
        self.0.as_CFTypeRef() as AXUIElementRef
    }

    /// Press it through accessibility (a menu item with no key combo, a button).
    pub fn press(&self) -> bool {
        // SAFETY: a live element and a CFString that outlives the call.
        unsafe {
            AXUIElementPerformAction(self.raw(), CFString::new("AXPress").as_concrete_TypeRef())
                == 0
        }
    }

    pub fn attr(&self, name: &str) -> Option<CFType> {
        let mut out: CFTypeRef = std::ptr::null();
        let err = unsafe {
            AXUIElementCopyAttributeValue(
                self.raw(),
                CFString::new(name).as_concrete_TypeRef(),
                &mut out,
            )
        };
        if err != 0 || out.is_null() {
            return None;
        }
        Some(unsafe { CFType::wrap_under_create_rule(out) })
    }

    pub fn string(&self, name: &str) -> Option<String> {
        self.attr(name)
            .and_then(|v| v.downcast::<CFString>())
            .map(|s| s.to_string())
    }

    pub fn number(&self, name: &str) -> Option<f64> {
        self.attr(name)
            .and_then(|v| v.downcast::<CFNumber>())
            .and_then(|n| n.to_f64())
    }

    pub fn flag(&self, name: &str) -> Option<bool> {
        self.attr(name)
            .and_then(|v| v.downcast::<CFBoolean>())
            .map(bool::from)
    }

    pub fn element(&self, name: &str) -> Option<Element> {
        self.attr(name).map(Element)
    }

    pub fn children(&self, name: &str) -> Vec<Element> {
        let Some(v) = self.attr(name) else {
            return vec![];
        };
        if v.type_of() != unsafe { core_foundation_sys::array::CFArrayGetTypeID() } {
            return vec![];
        }
        // A CFArray of AX elements: borrowed from `v`, which keeps it alive while it is read.
        let arr: CFArray<CFType> =
            unsafe { CFArray::wrap_under_get_rule(v.as_CFTypeRef() as CFArrayRef) };
        arr.iter().map(|c| Element(c.clone())).collect()
    }

    /// The same accessibility element (CFEqual), or one with the same role, identifier and place: some
    /// apps make a new object for the same field.
    pub fn same(&self, other: &Element) -> bool {
        self.0 == other.0
            || (self.role() == other.role()
                && self.string("AXIdentifier") == other.string("AXIdentifier")
                && self.frame() == other.frame())
    }

    pub fn role(&self) -> String {
        self.string("AXRole").unwrap_or_default()
    }

    /// What a person would call it: title, description, placeholder, help - the first that is set.
    pub fn label(&self) -> String {
        ["AXTitle", "AXDescription", "AXPlaceholderValue", "AXHelp"]
            .iter()
            .find_map(|a| self.string(a).filter(|s| !s.is_empty()))
            .unwrap_or_default()
    }

    pub fn windows(&self) -> Vec<Element> {
        self.children("AXWindows")
    }

    pub fn focused_window(&self) -> Option<Element> {
        self.element("AXFocusedWindow")
    }

    /// Every descendant with this role, to a depth.
    pub fn find_all(&self, role: &str, depth: usize) -> Vec<Element> {
        let mut out = vec![];
        fn rec(e: &Element, role: &str, d: usize, max: usize, out: &mut Vec<Element>) {
            if d > max {
                return;
            }
            if e.role() == role {
                out.push(Element(e.0.clone()));
            }
            for k in e.children("AXChildren") {
                rec(&k, role, d + 1, max, out);
            }
        }
        rec(self, role, 0, depth, &mut out);
        out
    }

    fn point_attr(&self, name: &str, kind: u32) -> Option<(f64, f64)> {
        let v = self.attr(name)?;
        let mut buf = [0f64; 2];
        let ok =
            unsafe { AXValueGetValue(v.as_CFTypeRef(), kind, buf.as_mut_ptr() as *mut c_void) };
        ok.then_some((buf[0], buf[1]))
    }

    /// The selected text range (start, length), in UTF-16 units as accessibility counts them.
    pub fn selected_range(&self) -> Option<(usize, usize)> {
        let v = self.attr("AXSelectedTextRange")?;
        let mut buf = [0isize; 2];
        // SAFETY: kAXValueCFRangeType (4) is a CFRange: two CFIndex values, the buffer holds both.
        let ok = unsafe { AXValueGetValue(v.as_CFTypeRef(), 4, buf.as_mut_ptr() as *mut c_void) };
        (ok && buf[0] >= 0 && buf[1] >= 0).then_some((buf[0] as usize, buf[1] as usize))
    }

    /// (x, y, width, height) in screen points.
    pub fn frame(&self) -> Option<(f64, f64, f64, f64)> {
        let (x, y) = self.point_attr("AXPosition", 1)?; // kAXValueCGPointType
        let (w, h) = self.point_attr("AXSize", 2)?; // kAXValueCGSizeType
        Some((x, y, w, h))
    }

    /// Centre of the part that can be seen: clipped to its window and the display (a scroll
    /// view's content - a terminal's whole scrollback - reaches far off screen; measured).
    pub fn visible_centre(&self) -> Option<(f64, f64)> {
        let (x, y, w, h) = self.frame()?;
        let (mut x0, mut y0, mut x1, mut y1) = (x, y, x + w, y + h);
        let mut clips = vec![main_display()];
        if let Some((wx, wy, ww, wh)) = self.element("AXWindow").and_then(|win| win.frame()) {
            clips.push((wx, wy, wx + ww, wy + wh));
        }
        for (cx0, cy0, cx1, cy1) in clips {
            x0 = x0.max(cx0);
            y0 = y0.max(cy0);
            x1 = x1.min(cx1);
            y1 = y1.min(cy1);
        }
        (x1 > x0 && y1 > y0).then_some(((x0 + x1) / 2.0, (y0 + y1) / 2.0))
    }

    /// A text area's whole text (a terminal's buffer reads in milliseconds - measured).
    pub fn text(&self) -> String {
        self.string("AXValue").unwrap_or_default()
    }
}

const INTERACTIVE: &[&str] = &[
    "AXButton",
    "AXTextField",
    "AXTextArea",
    "AXCheckBox",
    "AXRadioButton",
    "AXPopUpButton",
    "AXMenuButton",
    "AXLink",
    "AXComboBox",
    "AXSlider",
    "AXIncrementor",
    "AXDisclosureTriangle",
    "AXSearchField",
    "AXSegmentedControl",
    "AXTab",
    "AXSwitch",
    "AXColorWell",
    "AXDateField",
    "AXCell",
    "AXMenuItem",
    "AXToggle",
];

/// The controls of a window, in tree order: (role without "AX", lower case; label).
pub fn controls(window: &Element, limit: usize) -> Vec<(String, String)> {
    control_elements(window, limit)
        .into_iter()
        .map(|(r, l, _)| (r, l))
        .collect()
}

/// The same, with each control kept so it can be clicked.
pub fn control_elements(window: &Element, limit: usize) -> Vec<(String, String, Element)> {
    let mut out = vec![];
    fn rec(e: &Element, d: usize, limit: usize, out: &mut Vec<(String, String, Element)>) {
        if out.len() >= limit || d > 40 {
            return;
        }
        let role = e.role();
        if INTERACTIVE.contains(&role.as_str()) {
            out.push((
                role.trim_start_matches("AX").to_lowercase(),
                e.label(),
                Element(e.0.clone()),
            ));
        }
        for k in e.children("AXChildren") {
            rec(&k, d + 1, limit, out);
        }
    }
    rec(window, 0, limit, &mut out);
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Live: needs a logged-in session with windows and the Accessibility permission.
    /// `cargo test -p hidfi-eyes -- --ignored` on the owner's Mac.
    #[test]
    #[ignore]
    fn the_front_app_and_its_window_are_readable() {
        assert!(
            trusted(),
            "grant Accessibility to the terminal running the test"
        );
        let pid = front_pid().expect("a window in front");
        let app = Element::app(pid);
        let win = app.focused_window().expect("a focused window");
        assert!(!win.role().is_empty());
    }
}

/// What an action changed, in one line (port of tools/agent/effects.py). The front app's
/// windows come from accessibility, which includes panels and dialogs - the window server's
/// normal layer leaves floating panels out, and an agent that cannot see the panel its key
/// opened toggles it shut again (measured: a 57-turn spiral).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Snapshot {
    pub app: String,
    pub title: String,
    pub windows: Vec<(String, String)>, // (kind, title), sorted
    pub dialogs: Vec<String>,
}

const SYSTEM_DIALOG_APPS: &[&str] = &[
    "UserNotificationCenter",
    "SecurityAgent",
    "CoreServicesUIAgent",
];

pub fn snapshot() -> Snapshot {
    let pid = front_pid().unwrap_or(0);
    let shown = windows_on_screen();
    let app_name = shown
        .iter()
        .find(|w| w.pid == pid)
        .map(|w| w.owner.clone())
        .unwrap_or_default();
    let app = Element::app(pid);
    let mut windows: Vec<(String, String)> = app
        .windows()
        .iter()
        .map(|w| {
            let sub = w.string("AXSubrole").unwrap_or_default();
            let kind = if sub.contains("Floating") {
                "panel"
            } else if sub.contains("Dialog") {
                "dialog"
            } else {
                "window"
            };
            (kind.to_string(), w.string("AXTitle").unwrap_or_default())
        })
        .collect();
    windows.sort();
    let mut dialogs = vec![];
    for w in &shown {
        if SYSTEM_DIALOG_APPS.contains(&w.owner.as_str()) {
            let first = Element::app(w.pid)
                .windows()
                .into_iter()
                .next()
                .and_then(|d| {
                    d.find_all("AXStaticText", 3)
                        .into_iter()
                        .find_map(|t| t.string("AXValue").filter(|s| !s.trim().is_empty()))
                });
            dialogs.push(
                first
                    .unwrap_or_else(|| w.owner.clone())
                    .chars()
                    .take(120)
                    .collect(),
            );
        }
    }
    dialogs.sort();
    dialogs.dedup();
    let title = app
        .focused_window()
        .and_then(|w| w.string("AXTitle"))
        .unwrap_or_default();
    Snapshot {
        app: app_name,
        title,
        windows,
        dialogs,
    }
}

/// Snapshots until nothing changed for 150 ms (at most 1.5 s).
pub fn settle(before: &Snapshot) -> Snapshot {
    use std::time::{Duration, Instant};
    let end = Instant::now() + Duration::from_millis(1500);
    let (mut last, mut still) = (snapshot(), Instant::now());
    while Instant::now() < end {
        std::thread::sleep(Duration::from_millis(50));
        let cur = snapshot();
        if cur != last {
            last = cur;
            still = Instant::now();
        } else if (still.elapsed() >= Duration::from_millis(150) && &cur != before)
            || still.elapsed() >= Duration::from_millis(450)
        {
            break;
        }
    }
    last
}

pub fn diff(a: &Snapshot, b: &Snapshot) -> String {
    let mut out = vec![];
    if a.app != b.app {
        out.push(format!("front: {} -> {}", a.app, b.app));
    }
    for w in b.windows.iter().filter(|w| !a.windows.contains(w)) {
        out.push(format!("+ {} \"{}\"", w.0, w.1));
    }
    if a.app == b.app {
        for w in a.windows.iter().filter(|w| !b.windows.contains(w)) {
            out.push(format!("- {} \"{}\"", w.0, w.1));
        }
        if a.title != b.title {
            out.push(format!("title: \"{}\" -> \"{}\"", a.title, b.title));
        }
    }
    for d in b.dialogs.iter().filter(|d| !a.dialogs.contains(d)) {
        out.push(format!(
            "! system dialog: \"{d}\" (the person must answer it; never click Allow for them)"
        ));
    }
    if out.is_empty() {
        "no visible change".into()
    } else {
        out.join("; ")
    }
}

#[cfg(test)]
mod diff_tests {
    use super::*;

    fn s(app: &str, title: &str, wins: &[(&str, &str)], dialogs: &[&str]) -> Snapshot {
        Snapshot {
            app: app.into(),
            title: title.into(),
            windows: wins
                .iter()
                .map(|(k, t)| (k.to_string(), t.to_string()))
                .collect(),
            dialogs: dialogs.iter().map(|d| d.to_string()).collect(),
        }
    }

    #[test]
    fn a_panel_that_opened_is_said() {
        let a = s("TextEdit", "doc", &[("window", "doc")], &[]);
        let b = s(
            "TextEdit",
            "doc",
            &[("panel", "Fonts"), ("window", "doc")],
            &[],
        );
        assert_eq!(diff(&a, &b), "+ panel \"Fonts\"");
        assert_eq!(diff(&b, &a), "- panel \"Fonts\"");
        assert_eq!(diff(&a, &a), "no visible change");
    }

    #[test]
    fn a_system_dialog_is_flagged_for_the_person() {
        let a = s("iTerm2", "zsh", &[], &[]);
        let b = s(
            "iTerm2",
            "zsh",
            &[],
            &["iTerm wants access to control System Events"],
        );
        assert!(diff(&a, &b).contains("never click Allow"));
    }

    /// The active app as LaunchServices names it, the same as `lsappinfo front` (2026-12-06: the
    /// owner of the top window was the terminal while a windowless TextEdit took the keys).
    #[test]
    fn the_active_app_matches_launchservices() {
        let asn = std::process::Command::new("lsappinfo")
            .arg("front")
            .output()
            .unwrap();
        let asn = String::from_utf8_lossy(&asn.stdout).trim().to_string();
        if asn.is_empty() {
            return; // no session (CI runner without a login window)
        }
        let info = std::process::Command::new("lsappinfo")
            .args(["info", "-only", "pid", &asn])
            .output()
            .unwrap();
        let info = String::from_utf8_lossy(&info.stdout).to_string();
        let Some(pid) = info
            .rsplit('=')
            .next()
            .and_then(|p| p.trim().parse::<i32>().ok())
        else {
            return;
        };
        assert_eq!(active_pid(), Some(pid));
    }
}
