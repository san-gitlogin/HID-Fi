"""What `see` answers: the computer as short text, read from the OS. macOS prototype.

Every answer is a few lines. Element ids are stable within this process, so a model can
refer back to #7 without the list being sent again (the context-mirror idea, at its
simplest).
"""
import os

import Quartz

import mac_ax

_ids = {}           # element key -> id, stable for the session
_els = {}           # id -> the element, for click


def _eid(el):
    key = (mac_ax.attr(el, "AXRole"), str(mac_ax.attr(el, "AXTitle") or mac_ax.attr(el, "AXDescription") or ""),
           hash(el))
    if key not in _ids:
        _ids[key] = len(_ids) + 1
    _els[_ids[key]] = el
    return _ids[key]


def centre(eid):
    """Screen point at the middle of element #eid, or None if it is gone."""
    import ApplicationServices as AX
    el = _els.get(eid)
    if el is None:
        return None
    pos, size = mac_ax.attr(el, "AXPosition"), mac_ax.attr(el, "AXSize")
    if pos is None or size is None:
        return None
    _, p = AX.AXValueGetValue(pos, AX.kAXValueCGPointType, None)
    _, s = AX.AXValueGetValue(size, AX.kAXValueCGSizeType, None)
    x0, y0, x1, y1 = p.x, p.y, p.x + s.width, p.y + s.height
    # Only the part that can be seen: a scroll view's content (a terminal's whole scrollback)
    # reaches far outside its window. Clip to the window, then to the screen.
    win = mac_ax.attr(el, "AXWindow")
    clips = []
    if win is not None:
        wp, ws = mac_ax.attr(win, "AXPosition"), mac_ax.attr(win, "AXSize")
        if wp is not None and ws is not None:
            _, q = AX.AXValueGetValue(wp, AX.kAXValueCGPointType, None)
            _, z = AX.AXValueGetValue(ws, AX.kAXValueCGSizeType, None)
            clips.append((q.x, q.y, q.x + z.width, q.y + z.height))
    import Quartz
    b = Quartz.CGDisplayBounds(Quartz.CGMainDisplayID())
    clips.append((b.origin.x, b.origin.y, b.origin.x + b.size.width, b.origin.y + b.size.height))
    for cx0, cy0, cx1, cy1 in clips:
        x0, y0, x1, y1 = max(x0, cx0), max(y0, cy0), min(x1, cx1), min(y1, cy1)
    if x1 <= x0 or y1 <= y0:
        return None                          # scrolled out of sight
    return (x0 + x1) / 2, (y0 + y1) / 2


def front():
    pid = mac_ax.front_pid()
    # the name from the live window list: NSWorkspace's app list is cached, and a second instance of
    # an app (open -n) showed as "?"
    name = next((str(w.get("kCGWindowOwnerName")) for w in Quartz.CGWindowListCopyWindowInfo(
        Quartz.kCGWindowListOptionOnScreenOnly | Quartz.kCGWindowListExcludeDesktopElements, Quartz.kCGNullWindowID)
        if w.get("kCGWindowOwnerPID") == pid), "?")
    win = mac_ax.focused_window(pid) if pid else None
    title = mac_ax.attr(win, "AXTitle") if win is not None else None
    focus = mac_ax.attr(mac_ax.app_element(pid), "AXFocusedUIElement") if pid else None
    fdesc = ""
    if focus is not None:
        fdesc = f"{(mac_ax.attr(focus, 'AXRole') or '')[2:].lower()} " \
                f"\"{mac_ax.attr(focus, 'AXTitle') or mac_ax.attr(focus, 'AXDescription') or ''}\""
    return f"app: {name} | window: \"{title or ''}\"{panel_hint(win)} | focus: {fdesc.strip() or 'none'}"


# A document app synced with iCloud (TextEdit, Preview, Pages...) opens with its Open panel, not a
# document. In nine benchmark runs the agent pressed Escape there 13 times, was left with no window, and
# spent 37% of its calls just getting a blank document (2026-12-07). Named by the panel's identifier,
# not its title, so it holds in every language.
OPEN_PANEL_HINT = (" (an Open panel: the \"New Document\" button or GUI+N makes a blank document; Escape or "
                   "Cancel leaves the app with no window)")


def panel_hint(win):
    if os.environ.get("HIDFI_PANEL_HINT") == "0":          # the benchmark's control arm only
        return ""
    return OPEN_PANEL_HINT if win is not None and mac_ax.attr(win, "AXIdentifier") == "open-panel" else ""


def window_list(limit=20):
    rows = []
    # The front app's own windows from accessibility first: it includes panels, sheets and
    # dialogs, which the window server's normal layer below leaves out (the Fonts panel).
    pid = mac_ax.front_pid()
    if pid:
        app = mac_ax.app_name(pid)
        for w in mac_ax.windows(pid):
            sub = (mac_ax.attr(w, "AXSubrole") or "")[2:]
            kind = " (panel)" if "Floating" in sub else " (dialog)" if "Dialog" in sub else ""
            rows.append(f"{app}{kind} · \"{mac_ax.attr(w, 'AXTitle') or ''}\" (front app){panel_hint(w)}")
    for w in Quartz.CGWindowListCopyWindowInfo(
            Quartz.kCGWindowListOptionOnScreenOnly | Quartz.kCGWindowListExcludeDesktopElements, Quartz.kCGNullWindowID):
        if w.get("kCGWindowLayer") != 0:
            continue
        b = w["kCGWindowBounds"]
        if b["Width"] < 120 or b["Height"] < 80:
            continue
        rows.append(f"{w.get('kCGWindowOwnerName', '?')} · \"{w.get('kCGWindowName', '') or ''}\" "
                    f"{int(b['Width'])}x{int(b['Height'])}")
        if len(rows) >= limit:
            break
    return "\n".join(rows) or "no windows"


def elements_text(limit=80):
    pid = mac_ax.front_pid()
    win = mac_ax.focused_window(pid) if pid else None
    if win is None:
        return "no front window"
    els = mac_ax.elements(win, limit=limit)
    lines = [f"#{_eid(el)} {role} \"{label}\"" if label else f"#{_eid(el)} {role}" for role, label, el in els]
    unlabeled = sum(1 for _, label, _ in els if not label)
    tail = f"\n({unlabeled} of {len(els)} have no label: use menu or keys for those)" if unlabeled > len(els) / 3 else ""
    return "\n".join(lines) + tail if lines else "no controls exposed (try menu, or keys)"


_MODS = {"⌃": "CTRL", "⌥": "ALT", "⇧": "SHIFT", "⌘": "GUI"}


def board_combo(shortcut):
    """'⇧⌘S' -> 'SHIFT+GUI+S': the menu's own shortcut, as the board presses it."""
    if not shortcut:
        return ""
    mods = [_MODS[c] for c in shortcut if c in _MODS]
    key = "".join(c for c in shortcut if c not in _MODS)
    order = ["CTRL", "ALT", "SHIFT", "GUI"]
    return "+".join(sorted(mods, key=order.index) + [key.upper()])


def menu_search(q, limit=8):
    pid = mac_ax.front_pid()
    cat = mac_ax.menu_catalogue(pid) if pid else []
    if not (q or "").strip():                      # no words: the menus, and how to search them
        tops = []
        for p, _k in cat:
            t = p.split(" > ")[0]
            if t not in tops:
                tops.append(t)
        return f"menus: {', '.join(tops[:15])} ({len(cat)} commands). Give q = words to search, e.g. q=\"font\"."
    words = [w.lower() for w in q.split()] if q else []
    hits = [(p, k) for p, k in cat if all(w in p.lower() for w in words)]
    if not hits:
        return f"no menu command matches \"{q}\" ({len(cat)} commands in this app)"
    return "\n".join(f"{p}" + (f"  [key {board_combo(k)}]" if k else "") for p, k in hits[:limit]) + \
        (f"\n(+{len(hits) - limit} more)" if len(hits) > limit else "")


_texts = {}         # "t<n>" -> screen point, for click text


def text_lines(limit=120):
    """Rung 3: the front window's visible text, numbered, with no picture (Apple Vision)."""
    import ocr
    found = ocr.lines()
    _texts.clear()
    rows = []
    for i, (t, c, *_rest) in enumerate(found[:limit], 1):
        _texts[t.strip().lower()] = c
        rows.append(f"{t}")
    more = f"\n(+{len(found) - limit} more lines)" if len(found) > limit else ""
    return " | ".join(rows) + more if rows else "no text found in the front window"


def text_point(text):
    import ocr
    m = ocr.find(text)
    return m[1] if m else None
