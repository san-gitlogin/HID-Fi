"""macOS accessibility: what an agent can read from the OS instead of a screenshot.

Needs the Accessibility permission for the process that runs it. Read-only: nothing
here sends input (input goes through the board). Prototype for the Companion's eyes
(docs/AI_CONTROL_RESEARCH.md); the product version is Rust in companion/.
"""
import ctypes
import os
import subprocess
import time

import AppKit
import ApplicationServices as AX

# The agent's own process never becomes the front app. A Python process that loads AppKit can be made
# active when it first talks to the window server, and the keys meant for the person's app then go to
# a process with no window (a type call reported "front: TextEdit -> Python" and its 18 characters were
# lost, 2026-12-07). Prohibited: no Dock icon, no menu bar, never activated.
AppKit.NSApplication.sharedApplication().setActivationPolicy_(AppKit.NSApplicationActivationPolicyProhibited)

INTERACTIVE = {"AXButton", "AXTextField", "AXTextArea", "AXCheckBox", "AXRadioButton", "AXPopUpButton",
               "AXMenuButton", "AXLink", "AXComboBox", "AXSlider", "AXIncrementor", "AXDisclosureTriangle",
               "AXSearchField", "AXSegmentedControl", "AXTab", "AXSwitch", "AXColorWell", "AXDateField",
               "AXCell", "AXMenuItem", "AXToggle"}


def attr(e, name):
    err, v = AX.AXUIElementCopyAttributeValue(e, name, None)
    return v if err == 0 else None


def ws():
    return AppKit.NSWorkspace.sharedWorkspace()


def front_pid():
    """The app the keyboard goes to, asked live every time.

    Not NSWorkspace.frontmostApplication: that is a cached value refreshed only when the calling
    thread's run loop turns, so a guard on a worker thread kept reading the app that was in front
    minutes ago (measured 2026-12-05). Not the owner of the top window either: an app can be active
    with no window at all, and then the window list still shows the terminal on top while every key
    goes to the other app - a TextEdit copy started by `open -n` took the keys and the agent's typing
    went nowhere (2026-12-06). LaunchServices' GetFrontProcess is live from any thread (2 us); the
    window list is the fallback where it is missing.
    """
    pid = _front_process()
    if pid:
        return pid
    import Quartz
    for w in Quartz.CGWindowListCopyWindowInfo(
            Quartz.kCGWindowListOptionOnScreenOnly | Quartz.kCGWindowListExcludeDesktopElements, Quartz.kCGNullWindowID):
        if w.get("kCGWindowLayer") == 0 and w.get("kCGWindowAlpha", 1) > 0:
            return w["kCGWindowOwnerPID"]
    return None


_ls = None


class _PSN(ctypes.Structure):
    _fields_ = [("hi", ctypes.c_uint32), ("lo", ctypes.c_uint32)]


def _front_process():
    global _ls
    try:
        if _ls is None:
            _ls = ctypes.cdll.LoadLibrary("/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices")
        psn, pid = _PSN(), ctypes.c_int()
        if _ls.GetFrontProcess(ctypes.byref(psn)) != 0 or _ls.GetProcessPID(ctypes.byref(psn), ctypes.byref(pid)) != 0:
            return None
        return pid.value or None
    except (OSError, AttributeError):
        return None


def app_named(*names):
    """A running app by name, asked live: NSWorkspace's runningApplications is cached in a process with no
    run loop and never shows an app started after it - a long-running agent server missed TextEdit copies
    and could miss a permission dialog that appears later (2026-12-07). The process list is live, and so
    is the lookup by pid."""
    out = subprocess.run(["ps", "-axo", "pid=,comm="], capture_output=True, text=True).stdout
    for line in out.splitlines():
        pid, _, comm = line.strip().partition(" ")
        if os.path.basename(comm.strip()) in names:
            a = app_by_pid(int(pid))
            if a is not None:
                return a
    return None


def app_by_pid(pid):
    return AppKit.NSRunningApplication.runningApplicationWithProcessIdentifier_(pid) if pid else None


def app_name(pid, default="?"):
    a = app_by_pid(pid)
    return str(a.localizedName()) if a is not None and a.localizedName() else default


def app_element(pid):
    e = AX.AXUIElementCreateApplication(pid)
    AX.AXUIElementSetMessagingTimeout(e, 1.0)
    return e


def windows(pid):
    return attr(app_element(pid), "AXWindows") or []


def focused_window(pid):
    return attr(app_element(pid), "AXFocusedWindow")


def same(a, b):
    return a is not None and b is not None and AX.CFEqual(a, b)


def find_all(e, role, depth=12):
    out = []

    def rec(x, d):
        if d > depth:
            return
        if attr(x, "AXRole") == role:
            out.append(x)
        for k in attr(x, "AXChildren") or []:
            rec(k, d + 1)
    rec(e, 0)
    return out


def text_length(area):
    n = attr(area, "AXNumberOfCharacters")
    return int(n) if n is not None else len(attr(area, "AXValue") or "")


def text_value(area):
    return attr(area, "AXValue") or ""


def activate(pid, window=None):
    """Bring an app (and one of its windows) to the front, without Apple Events
    (those need an Automation permission prompt)."""
    app = AppKit.NSRunningApplication.runningApplicationWithProcessIdentifier_(pid)
    if window is not None:
        AX.AXUIElementPerformAction(window, "AXRaise")
        AX.AXUIElementSetAttributeValue(window, "AXMain", True)
    # macOS 14+ lets the frontmost app refuse activateWithOptions from a background
    # process; setting AXFrontmost through accessibility is honoured.
    AX.AXUIElementSetAttributeValue(app_element(pid), "AXFrontmost", True)
    app.activateWithOptions_(AppKit.NSApplicationActivateIgnoringOtherApps)
    end = time.monotonic() + 3
    while time.monotonic() < end:
        if front_pid() == pid and (window is None or same(focused_window(pid), window)):
            return True
        time.sleep(0.02)
    return False


def elements(window, limit=400):
    """The window's clickable things as (role, label, frame), in tree order."""
    out = []

    def rec(x, d):
        if len(out) >= limit or d > 40:
            return
        role = attr(x, "AXRole") or ""
        if role in INTERACTIVE:
            label = (attr(x, "AXTitle") or attr(x, "AXDescription") or attr(x, "AXPlaceholderValue")
                     or attr(x, "AXHelp") or "")
            out.append((role[2:].lower(), str(label)[:60], x))
        for k in attr(x, "AXChildren") or []:
            rec(k, d + 1)
    rec(window, 0)
    return out


def menu_catalogue(pid):
    """Every menu command of an app: [(path, shortcut)], e.g. ("File > Save As…", "⇧⌘S")."""
    bar = attr(app_element(pid), "AXMenuBar")
    out = []
    mods = {0: "⌘", 1: "⇧⌘", 2: "⌥⌘", 3: "⌥⇧⌘", 4: "⌃⌘", 5: "⌃⇧⌘", 6: "⌃⌥⌘", 8: "", 9: "⇧", 12: "⌃", 24: "⌥"}

    def rec(x, path, d):
        if d > 8:
            return
        role, title = attr(x, "AXRole"), attr(x, "AXTitle") or ""
        here = path
        if role in ("AXMenuBarItem", "AXMenuItem") and title:
            here = path + [title]
            if role == "AXMenuItem":
                ch = attr(x, "AXMenuItemCmdChar") or ""
                m = attr(x, "AXMenuItemCmdModifiers")
                key = (mods.get(int(m), "?") + ch) if ch else ""
                out.append((" > ".join(here[1:] if here[0] == "Apple" else here), key))
        for k in attr(x, "AXChildren") or []:
            rec(k, here, d + 1)
    if bar is not None:
        rec(bar, [], 0)
    return out


def menu_bar_titles(pid):
    """The app's own menus, as the menu bar shows them (the Apple menu left out)."""
    bar = attr(app_element(pid), "AXMenuBar")
    return [t for t in (attr(k, "AXTitle") for k in (attr(bar, "AXChildren") or [])) if t and t != "Apple"] \
        if bar is not None else []


def menu_item(pid, path):
    """The AXMenuItem for a catalogue path ("Format > Make Plain Text"), or None."""
    bar = attr(app_element(pid), "AXMenuBar")
    parts = [x.strip() for x in path.split(">")]

    def rec(x, i):
        if i == len(parts):
            return x
        for k in attr(x, "AXChildren") or []:
            role, title = attr(k, "AXRole"), attr(k, "AXTitle") or ""
            if role in ("AXMenuBarItem", "AXMenuItem") and title == parts[i]:
                found = rec(k, i + 1)
                if found is not None:
                    return found
            elif role == "AXMenu":
                found = rec(k, i)
                if found is not None:
                    return found
        return None
    return rec(bar, 0) if bar is not None else None
