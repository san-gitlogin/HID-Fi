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
    fn AXUIElementCopyAttributeValue(e: AXUIElementRef, attr: CFStringRef, out: *mut CFTypeRef) -> i32;
    fn AXUIElementSetMessagingTimeout(e: AXUIElementRef, seconds: f32) -> i32;
}

#[link(name = "CoreGraphics", kind = "framework")]
extern "C" {
    fn CGWindowListCopyWindowInfo(option: u32, relative_to: u32) -> CFArrayRef;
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
    pub pid: i32,
    pub owner: String,
    pub title: String,
    pub layer: i64,
    pub alpha: f64,
}

fn dict_str(d: &CFDictionary<CFString, CFType>, k: &str) -> Option<String> {
    d.find(CFString::new(k)).and_then(|v| v.downcast::<CFString>()).map(|s| s.to_string())
}

fn dict_num(d: &CFDictionary<CFString, CFType>, k: &str) -> Option<f64> {
    d.find(CFString::new(k)).and_then(|v| v.downcast::<CFNumber>()).and_then(|n| n.to_f64())
}

/// On-screen windows, front to back.
pub fn windows_on_screen() -> Vec<WindowInfo> {
    let raw = unsafe { CGWindowListCopyWindowInfo(ON_SCREEN_ONLY | EXCLUDE_DESKTOP, 0) };
    if raw.is_null() {
        return vec![];
    }
    let arr: CFArray<CFDictionary<CFString, CFType>> = unsafe { CFArray::wrap_under_create_rule(raw) };
    arr.iter()
        .map(|d| WindowInfo {
            pid: dict_num(&d, "kCGWindowOwnerPID").unwrap_or(0.0) as i32,
            owner: dict_str(&d, "kCGWindowOwnerName").unwrap_or_default(),
            title: dict_str(&d, "kCGWindowName").unwrap_or_default(),
            layer: dict_num(&d, "kCGWindowLayer").unwrap_or(0.0) as i64,
            alpha: dict_num(&d, "kCGWindowAlpha").unwrap_or(1.0),
        })
        .collect()
}

/// The app that owns the frontmost window, asked of the window server every time - never a
/// cached value (NSWorkspace's goes stale off the main run loop; measured 2026-12-05).
pub fn front_pid() -> Option<i32> {
    windows_on_screen().into_iter().find(|w| w.layer == 0 && w.alpha > 0.0).map(|w| w.pid)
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

    pub fn attr(&self, name: &str) -> Option<CFType> {
        let mut out: CFTypeRef = std::ptr::null();
        let err = unsafe { AXUIElementCopyAttributeValue(self.raw(), CFString::new(name).as_concrete_TypeRef(), &mut out) };
        if err != 0 || out.is_null() {
            return None;
        }
        Some(unsafe { CFType::wrap_under_create_rule(out) })
    }

    pub fn string(&self, name: &str) -> Option<String> {
        self.attr(name).and_then(|v| v.downcast::<CFString>()).map(|s| s.to_string())
    }

    pub fn number(&self, name: &str) -> Option<f64> {
        self.attr(name).and_then(|v| v.downcast::<CFNumber>()).and_then(|n| n.to_f64())
    }

    pub fn flag(&self, name: &str) -> Option<bool> {
        self.attr(name).and_then(|v| v.downcast::<CFBoolean>()).map(bool::from)
    }

    pub fn element(&self, name: &str) -> Option<Element> {
        self.attr(name).map(Element)
    }

    pub fn children(&self, name: &str) -> Vec<Element> {
        let Some(v) = self.attr(name) else { return vec![] };
        if v.type_of() != unsafe { core_foundation_sys::array::CFArrayGetTypeID() } {
            return vec![];
        }
        // A CFArray of AX elements: borrowed from `v`, which keeps it alive while it is read.
        let arr: CFArray<CFType> = unsafe { CFArray::wrap_under_get_rule(v.as_CFTypeRef() as CFArrayRef) };
        arr.iter().map(|c| Element(c.clone())).collect()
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

    /// A text area's whole text (a terminal's buffer reads in milliseconds - measured).
    pub fn text(&self) -> String {
        self.string("AXValue").unwrap_or_default()
    }
}

const INTERACTIVE: &[&str] = &[
    "AXButton", "AXTextField", "AXTextArea", "AXCheckBox", "AXRadioButton", "AXPopUpButton", "AXMenuButton",
    "AXLink", "AXComboBox", "AXSlider", "AXIncrementor", "AXDisclosureTriangle", "AXSearchField",
    "AXSegmentedControl", "AXTab", "AXSwitch", "AXColorWell", "AXDateField", "AXCell", "AXMenuItem", "AXToggle",
];

/// The controls of a window, in tree order: (role without "AX", lower case; label).
pub fn controls(window: &Element, limit: usize) -> Vec<(String, String)> {
    let mut out = vec![];
    fn rec(e: &Element, d: usize, limit: usize, out: &mut Vec<(String, String)>) {
        if out.len() >= limit || d > 40 {
            return;
        }
        let role = e.role();
        if INTERACTIVE.contains(&role.as_str()) {
            out.push((role.trim_start_matches("AX").to_lowercase(), e.label()));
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
        assert!(trusted(), "grant Accessibility to the terminal running the test");
        let pid = front_pid().expect("a window in front");
        let app = Element::app(pid);
        let win = app.focused_window().expect("a focused window");
        assert!(!win.role().is_empty());
    }
}
