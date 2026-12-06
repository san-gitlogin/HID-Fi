"""What `see` answers: the computer as short text, read from the OS. macOS prototype.

Every answer is a few lines. Element ids are stable within this process, so a model can
refer back to #7 without the list being sent again (the context-mirror idea, at its
simplest).
"""
import Quartz

import mac_ax

_ids = {}           # element key -> id, stable for the session


def _eid(el):
    key = (mac_ax.attr(el, "AXRole"), str(mac_ax.attr(el, "AXTitle") or mac_ax.attr(el, "AXDescription") or ""),
           hash(el))
    if key not in _ids:
        _ids[key] = len(_ids) + 1
    return _ids[key]


def front():
    pid = mac_ax.front_pid()
    app = next((a for a in mac_ax.ws().runningApplications() if a.processIdentifier() == pid), None)
    name = app.localizedName() if app else "?"
    win = mac_ax.focused_window(pid) if pid else None
    title = mac_ax.attr(win, "AXTitle") if win is not None else None
    focus = mac_ax.attr(mac_ax.app_element(pid), "AXFocusedUIElement") if pid else None
    fdesc = ""
    if focus is not None:
        fdesc = f"{(mac_ax.attr(focus, 'AXRole') or '')[2:].lower()} " \
                f"\"{mac_ax.attr(focus, 'AXTitle') or mac_ax.attr(focus, 'AXDescription') or ''}\""
    return f"{name} · \"{title or ''}\" · focus: {fdesc.strip() or 'none'}"


def window_list(limit=20):
    rows = []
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
    words = [w.lower() for w in q.split()] if q else []
    hits = [(p, k) for p, k in cat if all(w in p.lower() for w in words)]
    if not hits:
        return f"no menu command matches \"{q}\" ({len(cat)} commands in this app)"
    return "\n".join(f"{p}" + (f"  [key {board_combo(k)}]" if k else "") for p, k in hits[:limit]) + \
        (f"\n(+{len(hits) - limit} more)" if len(hits) > limit else "")
