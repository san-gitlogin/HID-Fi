"""What an action changed, said in a line: the cheapest observation there is (idea 1).

Found by the benchmark (2026-12-06): the agent pressed Cmd+T, the Fonts panel opened, and
nothing told it - `see windows` read the window server's normal layer, which leaves out
floating panels - so it toggled the panel open and shut for 57 turns. Every input now
returns the difference between before and after: windows of the front app (accessibility,
which includes panels, sheets and dialogs), the front app and its window title, the focus,
and any system dialog (a permission prompt is something the person must see).
"""
import time

import mac_ax

SYSTEM_DIALOG_APPS = ("UserNotificationCenter", "SecurityAgent", "CoreServicesUIAgent")


def _label(e):
    return str(mac_ax.attr(e, "AXTitle") or mac_ax.attr(e, "AXDescription") or "")


def _dialog_text(win):
    texts = [mac_ax.attr(t, "AXValue") for t in mac_ax.find_all(win, "AXStaticText", depth=3)]
    return next((t for t in texts if isinstance(t, str) and t.strip()), "")[:120]


def snapshot():
    pid = mac_ax.front_pid()
    app = next((a for a in mac_ax.ws().runningApplications() if a.processIdentifier() == pid), None)
    wins = set()
    for w in mac_ax.windows(pid) if pid else []:
        sub = (mac_ax.attr(w, "AXSubrole") or "")[2:]
        kind = {"FloatingWindow": "panel", "SystemFloatingWindow": "panel", "Dialog": "dialog",
                "SystemDialog": "dialog"}.get(sub, "window")
        wins.add((kind, _label(w)))
    focus = mac_ax.attr(mac_ax.app_element(pid), "AXFocusedUIElement") if pid else None
    fw = mac_ax.focused_window(pid) if pid else None
    dialogs = set()
    for name in SYSTEM_DIALOG_APPS:
        a = mac_ax.app_named(name)
        if a:
            for w in mac_ax.windows(a.processIdentifier()):
                dialogs.add(_dialog_text(w) or name)
    return {"app": app.localizedName() if app else "?", "title": _label(fw) if fw is not None else "",
            "windows": wins, "dialogs": dialogs,
            "focus": f"{(mac_ax.attr(focus, 'AXRole') or '')[2:].lower()} \"{_label(focus)}\"" if focus is not None else ""}


def system_dialogs():
    """Texts of the system's own dialogs on screen (permission prompts and the like). They take the
    focus, and only the owner may answer them."""
    out = []
    for name in SYSTEM_DIALOG_APPS:
        a = mac_ax.app_named(name)
        if a:
            out += [_dialog_text(w) or name for w in mac_ax.windows(a.processIdentifier())]
    return out


def settle(before, quiet=0.15, limit=1.5):
    """Snapshots until nothing changed for `quiet` seconds (or `limit` passed)."""
    end, last, still_since = time.monotonic() + limit, snapshot(), time.monotonic()
    while time.monotonic() < end:
        time.sleep(0.05)
        cur = snapshot()
        if cur != last:
            last, still_since = cur, time.monotonic()
        elif time.monotonic() - still_since >= quiet and cur != before:
            break
        elif time.monotonic() - still_since >= quiet * 3:
            break
    return last


def diff(a, b):
    out = []
    if a["app"] != b["app"]:
        out.append(f"front: {a['app']} -> {b['app']}")
    for kind, t in sorted(b["windows"] - a["windows"]):
        out.append(f"+ {kind} \"{t}\"")
    for kind, t in sorted(a["windows"] - b["windows"]):
        if a["app"] == b["app"]:
            out.append(f"- {kind} \"{t}\"")
    if a["app"] == b["app"] and a["title"] != b["title"]:
        out.append(f"title: \"{a['title']}\" -> \"{b['title']}\"")
    if a["focus"] != b["focus"]:
        out.append(f"focus: {b['focus'] or 'none'}")
    for d in sorted(b["dialogs"] - a["dialogs"]):
        out.append(f"! system dialog: \"{d}\" (the person must answer it; never click Allow for them)")
    return "; ".join(out) if out else "no visible change"


def around(action):
    """Run action(); return (its result, what changed)."""
    before = snapshot()
    r = action()
    return r, diff(before, settle(before))
