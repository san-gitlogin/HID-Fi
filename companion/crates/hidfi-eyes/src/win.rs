#![allow(non_upper_case_globals)] // the windows crate names UIA constants as the SDK does
//! Windows eyes: the front window, the cursor, a window's controls and a terminal's text through
//! UI Automation. Read-only, like mac.rs. Measured with PowerShell first (R1: inbox apps 100%
//! labelled, 95-204 ms); this is the Companion's own version.

use windows::core::Interface;
use windows::Win32::Foundation::{HWND, POINT};
use windows::Win32::System::Com::{
    CoCreateInstance, CoInitializeEx, CLSCTX_INPROC_SERVER, COINIT_MULTITHREADED,
};
use windows::Win32::UI::Accessibility::*;
use windows::Win32::UI::WindowsAndMessaging::{
    GetCursorPos, GetForegroundWindow, GetWindowTextW, GetWindowThreadProcessId,
};

pub struct Uia {
    a: IUIAutomation,
}

/// The front window: (handle, process id, title).
pub fn front() -> Option<(isize, u32, String)> {
    unsafe {
        let h = GetForegroundWindow();
        if h.0.is_null() {
            return None;
        }
        let mut pid = 0u32;
        GetWindowThreadProcessId(h, Some(&mut pid));
        let mut buf = [0u16; 512];
        let n = GetWindowTextW(h, &mut buf);
        Some((
            h.0 as isize,
            pid,
            String::from_utf16_lossy(&buf[..n as usize]),
        ))
    }
}

/// Where the cursor really is (screen pixels).
pub fn cursor() -> (i32, i32) {
    let mut p = POINT::default();
    unsafe {
        let _ = GetCursorPos(&mut p);
    }
    (p.x, p.y)
}

fn role(t: UIA_CONTROLTYPE_ID) -> Option<&'static str> {
    Some(match t {
        UIA_ButtonControlTypeId => "button",
        UIA_CheckBoxControlTypeId => "checkbox",
        UIA_ComboBoxControlTypeId => "combobox",
        UIA_EditControlTypeId => "edit",
        UIA_HyperlinkControlTypeId => "link",
        UIA_ListItemControlTypeId => "listitem",
        UIA_MenuItemControlTypeId => "menuitem",
        UIA_RadioButtonControlTypeId => "radio",
        UIA_SliderControlTypeId => "slider",
        UIA_TabItemControlTypeId => "tab",
        UIA_TreeItemControlTypeId => "treeitem",
        UIA_SplitButtonControlTypeId => "splitbutton",
        UIA_DocumentControlTypeId => "document",
        _ => return None,
    })
}

/// A control: role, name, and its centre in screen pixels.
#[derive(Debug, Clone)]
pub struct Control {
    pub role: &'static str,
    pub name: String,
    pub centre: (i32, i32),
}

impl Uia {
    pub fn new() -> windows::core::Result<Uia> {
        unsafe {
            let _ = CoInitializeEx(None, COINIT_MULTITHREADED);
            Ok(Uia {
                a: CoCreateInstance(&CUIAutomation, None, CLSCTX_INPROC_SERVER)?,
            })
        }
    }

    fn window(&self, hwnd: isize) -> windows::core::Result<IUIAutomationElement> {
        unsafe { self.a.ElementFromHandle(HWND(hwnd as *mut _)) }
    }

    /// The window's interactive controls, in tree order (control view).
    pub fn controls(&self, hwnd: isize, limit: usize) -> windows::core::Result<Vec<Control>> {
        let root = self.window(hwnd)?;
        let walker = unsafe { self.a.ControlViewWalker()? };
        let mut out = vec![];
        let mut stack = vec![(root, 0usize)];
        let mut nodes = 0usize;
        while let Some((e, d)) = stack.pop() {
            nodes += 1;
            if out.len() >= limit || nodes > 20000 {
                break;
            }
            unsafe {
                if let Ok(t) = e.CurrentControlType() {
                    if let Some(r) = role(t) {
                        let name = e.CurrentName().map(|b| b.to_string()).unwrap_or_default();
                        let rc = e.CurrentBoundingRectangle().unwrap_or_default();
                        out.push(Control {
                            role: r,
                            name,
                            centre: ((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2),
                        });
                    }
                }
                if d < 40 {
                    let mut kids = vec![];
                    let mut c = walker.GetFirstChildElement(&e).ok();
                    while let Some(k) = c {
                        c = walker.GetNextSiblingElement(&k).ok();
                        kids.push(k);
                    }
                    for k in kids.into_iter().rev() {
                        stack.push((k, d + 1));
                    }
                }
            }
        }
        Ok(out)
    }

    /// The whole text of the first element in the window with a text pattern (a terminal's buffer).
    pub fn text(&self, hwnd: isize) -> windows::core::Result<String> {
        let root = self.window(hwnd)?;
        let cond = unsafe {
            self.a
                .CreatePropertyCondition(UIA_IsTextPatternAvailablePropertyId, &true.into())?
        };
        let el = unsafe { root.FindFirst(TreeScope_Subtree, &cond)? };
        let tp: IUIAutomationTextPattern = unsafe { el.GetCurrentPatternAs(UIA_TextPatternId)? };
        let range = unsafe { tp.DocumentRange()? };
        Ok(unsafe { range.GetText(-1)? }.to_string())
    }
}

#[allow(dead_code)]
fn _assert_interface(i: &IUIAutomationElement) -> windows::core::Result<IUIAutomationElement> {
    i.cast()
}
