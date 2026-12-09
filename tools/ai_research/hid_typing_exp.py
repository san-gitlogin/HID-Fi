"""R12: where does hardware-typed text land? Blind speed vs blind pacing vs closed-loop typing.

A UI agent that types through a real keyboard (HID-Fi, HIDAgent, a KVM) sends keys without knowing where
they land. Software agents set a field's value and never meet this; pixel-only HID agents cannot see it
(HIDAgent paces blindly, 100-200 ms between commands). HID-Fi has both the hands and the OS's own account
of the focused field, so it can measure it - and close the loop.

Conditions, same scenarios, no model involved:
  A  blind fast    - the whole text at the board's own pace (~50 characters a second)
  B  blind paced   - one character at a time, PACE_S between them (HIDAgent-style)
  C  closed loop   - full speed while the focused element stays the same; on a change the board is stopped,
                     and typing goes on in the new field only if that field holds a beginning of our text
                     (the app carried it there); anything else is a stop (reported, counted as not done)

Scenarios (each trial starts from the same state, reset through accessibility, not the board):
  save     TextEdit's Save panel: "~/hidfi-r12.txt" - the panel opens its path field on "~"
  doc      a TextEdit document (control): a plain sentence with symbols
  spotlight  GUI+SPACE then "TextEdit" at once - the field does not exist yet when typing starts

Only metrics are printed: no screen text beyond the test strings this script types itself.

    python3 hid_typing_exp.py [trials] [scenario,...]
"""
import json
import os
import signal
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "agent"))
import ApplicationServices as AX  # noqa: E402
import mac_ax  # noqa: E402
from broker import Client  # noqa: E402

PACE_S = 0.15
TRIALS = int(sys.argv[1]) if len(sys.argv) > 1 else 10
ONLY = sys.argv[2].split(",") if len(sys.argv) > 2 else ["doc", "save", "spotlight"]
b = Client()


def owner_away():
    return b({"broker": "owner_idle"}).get("seconds", 0) >= 120


def focused(pid=None):
    if pid is None:
        e = mac_ax.attr(AX.AXUIElementCreateSystemWide(), "AXFocusedUIElement")
    else:
        e = mac_ax.attr(mac_ax.app_element(pid), "AXFocusedUIElement")
    return e


def key_of(el):
    return (mac_ax.attr(el, "AXRole"), mac_ax.attr(el, "AXIdentifier"), str(mac_ax.attr(el, "AXPosition")))


def type_blind(text):
    t0 = b({"broker": "now"})["t"]
    b({"cmd": "type", "text": text, "enter": False})
    b({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 30})


def type_paced(text):
    for ch in text:
        type_blind(ch)
        time.sleep(PACE_S)


SINGLE_LINE = ("AXTextField", "AXSearchField", "AXComboBox")


def type_verified(text, pid=None, repairs=2):
    """Closed loop on the outcome: type at full speed, read the focused field's value from the OS, and if it
    is not the text, select all and type again (single-line fields only - a document is never wiped).
    Watching the focus cannot catch the Save panel: it takes every key first and moves the focus only after
    them, losing a few in the hand-over (traced 2026-12-07: focus moved at 0.39 s, after the last key)."""
    for attempt in range(repairs + 1):
        if attempt:
            b({"cmd": "press", "keys": "GUI+A"})
        type_blind(text)
        time.sleep(0.35)                                      # the app's own reaction lands
        f = focused(pid)
        v = mac_ax.attr(f, "AXValue") if f is not None else None
        if v == text:
            return True
        if f is None or mac_ax.attr(f, "AXRole") not in SINGLE_LINE:
            return False
    return False


def type_verified_paced(text, pid=None):
    """Like type_verified, but the repair is typed one key at a time: a field that reacted while the text
    arrived acts on it as it is typed (R12b: a fast select-all retype left the Save panel pointing at the
    wrong folder 8 times in 10, with the right text showing)."""
    type_blind(text)
    time.sleep(0.35)
    f = focused(pid)
    if f is not None and mac_ax.attr(f, "AXValue") == text:
        return True
    if f is None or mac_ax.attr(f, "AXRole") not in SINGLE_LINE:
        return False
    b({"cmd": "press", "keys": "GUI+A"})
    b({"cmd": "press", "keys": "DELETE"})
    time.sleep(0.2)
    type_paced(text)
    time.sleep(0.35)
    f = focused(pid)
    return f is not None and mac_ax.attr(f, "AXValue") == text


def type_probe_first(text, pid=None):
    """R12d: one key first, read back; if the app reacted to it (the focus moved, or the field holds something
    other than that key), type the rest one key at a time - else the rest at full speed. No memory needed:
    the first encounter with a reactive field is caught before the fast keys can do damage."""
    if not text:
        return True
    start = focused(pid)
    before = (mac_ax.attr(start, "AXValue") or "") if start is not None else ""
    type_blind(text[0])
    time.sleep(0.3)
    f = focused(pid)
    v = (mac_ax.attr(f, "AXValue") or "") if f is not None else ""
    moved = start is not None and f is not None and not mac_ax.same(f, start) and key_of(f) != key_of(start)
    reacted = moved or not (isinstance(v, str) and v.endswith(text[0]) and len(v) == len(before) + 1)
    if reacted:
        type_paced(text[1:])
    else:
        type_blind(text[1:])
    time.sleep(0.35)
    f = focused(pid)
    return f is not None and isinstance(mac_ax.attr(f, "AXValue"), str)


def type_closed(text, pid=None):
    """Full speed; stop on a focus change; carry on in the new field if it holds our text's beginning."""
    stops = 0
    rest = text
    while rest:
        start = focused(pid)
        sk = key_of(start) if start is not None else None
        t0 = b({"broker": "now"})["t"]
        b({"cmd": "type", "text": rest, "enter": False})
        moved = None
        end = time.monotonic() + 30
        while time.monotonic() < end:
            f = focused(pid)
            if start is not None and f is not None and not mac_ax.same(f, start) and key_of(f) != sk:
                d = b({"cmd": "type_stop"}).get("dropped") or 0
                moved = (f, len(rest) - int(d))
                break
            if b({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 0.015}).get("status") == "ok":
                break
        if moved is None:
            return True, stops
        stops += 1
        time.sleep(0.25)                                  # let the new field settle
        f = focused(pid)
        v = (mac_ax.attr(f, "AXValue") or "") if f is not None else ""
        typed_so_far = text[:len(text) - len(rest) + moved[1]]
        # the app carried our text into the new field: carry on from what it holds
        if isinstance(v, str) and v and text.startswith(v) and len(v) <= len(typed_so_far) + 1:
            rest = text[len(v):]
            continue
        return False, stops
    return True, stops


# ---- scenarios ---------------------------------------------------------------------------------------

def textedit_copy():
    pids = lambda: set(map(int, subprocess.run(["pgrep", "-x", "TextEdit"], capture_output=True, text=True).stdout.split()))
    before = pids()
    subprocess.run(["open", "-n", "-a", "TextEdit"])
    for _ in range(60):
        n = pids() - before
        if n:
            cp = n.pop()
            break
        time.sleep(0.1)
    time.sleep(2.5)
    for w in mac_ax.windows(cp):                          # past the Open panel to a blank document
        for btn in mac_ax.find_all(w, "AXButton", depth=8):
            if mac_ax.attr(btn, "AXIdentifier") == "NewDocumentButton":
                AX.AXUIElementPerformAction(btn, "AXPress")
    time.sleep(1.0)
    return cp


def press_cancel_until_clean(cp):
    for _ in range(4):
        w = [x for x in mac_ax.windows(cp) if mac_ax.attr(x, "AXIdentifier") != "open-panel"]
        if not w:
            return
        sheets = mac_ax.find_all(w[0], "AXSheet", depth=1)
        if not sheets:
            return
        btn = [x for x in mac_ax.find_all(sheets[0], "AXButton", depth=8) if mac_ax.attr(x, "AXIdentifier") == "CancelButton"]
        if not btn:
            return
        AX.AXUIElementPerformAction(btn[0], "AXPress")
        time.sleep(0.5)


def doc_window(cp):
    return [x for x in mac_ax.windows(cp) if mac_ax.attr(x, "AXIdentifier") != "open-panel"][0]


def close_copy(cp):
    press_cancel_until_clean(cp)
    for w in mac_ax.windows(cp):
        for btn in mac_ax.find_all(w, "AXButton", depth=2):
            if mac_ax.attr(btn, "AXSubrole") == "AXCloseButton":
                AX.AXUIElementPerformAction(btn, "AXPress")
        time.sleep(0.6)
        for x in mac_ax.windows(cp):
            for s in mac_ax.find_all(x, "AXSheet", depth=2):
                for btn in mac_ax.find_all(s, "AXButton", depth=4):
                    if mac_ax.attr(btn, "AXTitle") in ("Delete", "Don’t Save", "Don't Save"):
                        AX.AXUIElementPerformAction(btn, "AXPress")
                        time.sleep(0.4)
                        break
    if not mac_ax.windows(cp):
        os.kill(cp, signal.SIGTERM)


def trial_doc(cp, how):
    text = "Plain text, 42 symbols: ~/a_b-c.txt (ok)!"
    press_cancel_until_clean(cp)                           # a sheet left by an earlier scenario took the keys
    w = doc_window(cp)
    mac_ax.activate(cp, w)
    area = mac_ax.find_all(w, "AXTextArea", depth=6)[0]
    AX.AXUIElementSetAttributeValue(area, "AXValue", "")      # reset through accessibility
    AX.AXUIElementSetAttributeValue(area, "AXFocused", True)
    time.sleep(0.2)
    t = time.monotonic()
    ok_flow = how(text, cp)
    dt = time.monotonic() - t
    time.sleep(0.3)
    return (mac_ax.attr(area, "AXValue") or "") == text and ok_flow is not False, dt


def trial_save(cp, how):
    text = "~/hidfi-r12.txt"
    press_cancel_until_clean(cp)
    w = doc_window(cp)
    mac_ax.activate(cp, w)
    time.sleep(0.2)
    b({"cmd": "press", "keys": "GUI+S"})                       # the panel, opened the same way every time
    for _ in range(30):
        f = focused(cp)
        if f is not None and mac_ax.attr(f, "AXIdentifier") == "saveAsNameTextField":
            break
        time.sleep(0.05)
    AX.AXUIElementSetAttributeValue(f, "AXValue", "")
    time.sleep(0.2)
    t = time.monotonic()
    ok_flow = how(text, cp)
    dt = time.monotonic() - t
    time.sleep(0.6)
    sheet = mac_ax.find_all(doc_window(cp), "AXSheet", depth=1)
    path = ""
    if sheet:
        for tf in mac_ax.find_all(sheet[0], "AXTextField", depth=8):
            if mac_ax.attr(tf, "AXIdentifier") == "PathTextField":
                path = mac_ax.attr(tf, "AXValue") or ""
    return path == text and ok_flow is not False, dt


def spotlight_open():
    f = focused()
    if f is None:
        return False
    err, pid = AX.AXUIElementGetPid(f, None)
    return err == 0 and mac_ax.app_name(pid) == "Spotlight"


def trial_spotlight(_cp, how):
    text = "TextEdit"
    # GUI+SPACE toggles: a Spotlight still closing from the last trial would be closed, not opened
    for _ in range(3):
        if not spotlight_open():
            break
        b({"cmd": "press", "keys": "ESC"})
        time.sleep(0.6)
    time.sleep(0.3)
    t = time.monotonic()
    b({"cmd": "press", "keys": "GUI+SPACE"})
    ok_flow = how(text, None)
    dt = time.monotonic() - t
    time.sleep(0.5)
    f = focused()
    v = (mac_ax.attr(f, "AXValue") or "") if f is not None else ""
    b({"cmd": "press", "keys": "ESC"})
    time.sleep(0.6)
    return v == text and ok_flow is not False, dt


def how_blind(text, _pid):
    type_blind(text)


def how_paced(text, _pid):
    type_paced(text)


def how_closed(text, pid):
    ok, _stops = type_closed(text, pid)
    return ok


def how_verified(text, pid):
    return type_verified(text, pid)


def how_closed_spotlight(text, _pid):
    # the field must exist before the first key: wait for the focus to move off the old element, then type
    start = focused()
    sk = key_of(start) if start is not None else None
    end = time.monotonic() + 2
    while time.monotonic() < end:
        f = focused()
        if f is not None and (start is None or (not mac_ax.same(f, start) and key_of(f) != sk)) \
                and mac_ax.attr(f, "AXRole") in ("AXTextField", "AXSearchField", "AXTextArea"):
            break
        time.sleep(0.01)
    ok, _ = type_closed(text, None)
    return ok


def finder_window():
    """A Finder window of our own on the HID-Fi folder (opened by `open`, closed after)."""
    subprocess.run(["open", os.path.expanduser("~/HID-Fi")])
    time.sleep(1.2)
    fpid = int(subprocess.run(["pgrep", "-x", "Finder"], capture_output=True, text=True).stdout.split()[0])
    w = [x for x in mac_ax.windows(fpid) if (mac_ax.attr(x, "AXTitle") or "") == "HID-Fi"]
    return fpid, (w[0] if w else None)


def trial_finder_goto(_cp, how):
    text = "~/HID-Fi/tools/ai_research"
    fpid, w = finder_window()
    if w is None:
        return False, 0.0
    mac_ax.activate(fpid, w)
    time.sleep(0.3)
    b({"cmd": "press", "keys": "SHIFT+GUI+G"})
    f = None
    for _ in range(40):
        f = focused(fpid)
        if f is not None and mac_ax.attr(f, "AXRole") in ("AXTextField", "AXComboBox"):
            break
        time.sleep(0.05)
    AX.AXUIElementSetAttributeValue(f, "AXValue", "")
    time.sleep(0.2)
    t = time.monotonic()
    ok_flow = how(text, fpid)
    dt = time.monotonic() - t
    time.sleep(0.4)
    g = focused(fpid)
    v = (mac_ax.attr(g, "AXValue") or "") if g is not None else ""
    b({"cmd": "press", "keys": "ESC"})
    time.sleep(0.5)
    return v == text and ok_flow is not False, dt


def trial_terminal(_cp, how):
    """The agent's own terminal: a long line typed, not run (no Enter), read back, cleared with CTRL+U."""
    text = "echo 'R12 line: ~/a/b c_d-e.f (1+2) * [x] {y} $HOME' # not run"
    it = int(subprocess.run(["pgrep", "-x", "iTerm2"], capture_output=True, text=True).stdout.split()[0])
    w = mac_ax.windows(it)[0]
    mac_ax.activate(it, w)
    time.sleep(0.2)
    b({"cmd": "press", "keys": "CTRL+U"})
    time.sleep(0.2)
    t = time.monotonic()
    how(text, None) if how is not how_verified else type_blind(text)
    dt = time.monotonic() - t
    time.sleep(0.4)
    area = mac_ax.find_all(w, "AXTextArea", depth=12)[0]
    last = [l for l in (mac_ax.attr(area, "AXValue") or "").replace("\x00", "").splitlines() if l.strip()][-1]
    b({"cmd": "press", "keys": "CTRL+U"})
    time.sleep(0.2)
    return last.endswith(text), dt


OUT_FILE = os.path.expanduser("~/hidfi-r12.txt")


def trial_save_outcome(cp, how):
    """R12b: the outcome, not the field - a new document, saved through the panel, checked on disk.
    `how` is given the path (B, D) or is the lesson's route (E)."""
    if os.path.exists(OUT_FILE):
        os.unlink(OUT_FILE)
    press_cancel_until_clean(cp)
    mac_ax.activate(cp, doc_window(cp))
    b({"cmd": "press", "keys": "GUI+N"})
    time.sleep(0.8)
    w = [x for x in mac_ax.windows(cp) if mac_ax.attr(x, "AXIdentifier") != "open-panel"][0]
    area = mac_ax.find_all(w, "AXTextArea", depth=6)[0]
    AX.AXUIElementSetAttributeValue(area, "AXValue", "HID-Fi was here")
    item = mac_ax.menu_item(cp, "Format > Make Plain Text")
    if item is not None:
        AX.AXUIElementPerformAction(item, "AXPress")
    time.sleep(0.3)
    b({"cmd": "press", "keys": "GUI+S"})
    for _ in range(30):
        f = focused(cp)
        if f is not None and mac_ax.attr(f, "AXIdentifier") == "saveAsNameTextField":
            break
        time.sleep(0.05)
    t = time.monotonic()
    how(cp)
    for _ in range(3):
        if os.path.exists(OUT_FILE):
            break
        b({"cmd": "press", "keys": "ENTER"})
        time.sleep(0.9)
    dt = time.monotonic() - t
    ok = os.path.exists(OUT_FILE) and open(OUT_FILE, encoding="utf-8", errors="replace").read().strip() == "HID-Fi was here"
    if os.path.exists(OUT_FILE):
        os.unlink(OUT_FILE)
    for x in mac_ax.windows(cp):                          # dismiss an alert (read-only volume), then close
        for s in mac_ax.find_all(x, "AXSheet", depth=1):
            for btn in mac_ax.find_all(s, "AXButton", depth=3):
                if mac_ax.attr(btn, "AXTitle") == "OK":
                    AX.AXUIElementPerformAction(btn, "AXPress")
                    time.sleep(0.4)
    press_cancel_until_clean(cp)
    for x in [x for x in mac_ax.windows(cp) if mac_ax.attr(x, "AXIdentifier") != "open-panel"][:-1] or []:
        pass
    w2 = [x for x in mac_ax.windows(cp) if mac_ax.attr(x, "AXIdentifier") != "open-panel"]
    if len(w2) > 1:                                       # keep one window for the next trial
        for btn in mac_ax.find_all(w2[0], "AXButton", depth=2):
            if mac_ax.attr(btn, "AXSubrole") == "AXCloseButton":
                AX.AXUIElementPerformAction(btn, "AXPress")
        time.sleep(0.5)
        for x in mac_ax.windows(cp):
            for s in mac_ax.find_all(x, "AXSheet", depth=2):
                for btn in mac_ax.find_all(s, "AXButton", depth=4):
                    if mac_ax.attr(btn, "AXTitle") in ("Delete", "Don\u2019t Save", "Don't Save"):
                        AX.AXUIElementPerformAction(btn, "AXPress")
                        time.sleep(0.3)
    return ok, dt


def out_paced(cp):
    type_paced("~/hidfi-r12.txt")


def out_verified(cp):
    type_verified("~/hidfi-r12.txt", cp)


def out_verified_paced(cp):
    type_verified_paced("~/hidfi-r12.txt", cp)


_agent = None


def out_product(cp):
    """The product's type tool, learning reactive fields as it goes (store: HIDFI_REACTIVE)."""
    global _agent
    if _agent is None:
        import mcp_server
        _agent = mcp_server.Agent()
    r = _agent.type("~/hidfi-r12.txt")
    print(json.dumps({"product_type": r[:110]}), flush=True)


def out_probe_first(cp):
    type_probe_first("~/hidfi-r12.txt", cp)


def how_probe_first(text, pid):
    type_probe_first(text, pid)


def how_product(text, pid):
    global _agent
    if _agent is None:
        import mcp_server
        _agent = mcp_server.Agent()
    _agent.type(text)


def out_lesson(cp):
    b({"cmd": "press", "keys": "GUI+SHIFT+H"})
    time.sleep(0.5)
    b({"cmd": "press", "keys": "GUI+A"})
    type_blind("hidfi-r12.txt")


_other = {}


def other_app(name):
    """Another Apple app's Save panel (R12h: is the reactive field NSSavePanel's, i.e. every app's?). Launched by
    this script only if it was not running; its document is discarded and it is quit at the end."""
    if name in _other:
        return _other[name]
    before = set(map(int, subprocess.run(["pgrep", "-x", name], capture_output=True, text=True).stdout.split()))
    if before:
        raise SystemExit(f"{name} is already running - not touching a person's app")
    subprocess.run(["open", "-a", name])
    pid = None
    for _ in range(60):
        got = subprocess.run(["pgrep", "-x", name], capture_output=True, text=True).stdout.split()
        if got:
            pid = int(got[0])
            break
        time.sleep(0.1)
    time.sleep(2.5)
    for w in mac_ax.windows(pid):
        for btn in mac_ax.find_all(w, "AXButton", depth=8):
            if mac_ax.attr(btn, "AXIdentifier") == "NewDocumentButton":
                AX.AXUIElementPerformAction(btn, "AXPress")
    time.sleep(1.2)
    _other[name] = pid
    return pid


def trial_save_other(_cp, how, name="Script Editor"):
    text = "~/hidfi-r12x.txt"
    pid = other_app(name)
    press_cancel_until_clean(pid)
    w = [x for x in mac_ax.windows(pid) if mac_ax.attr(x, "AXIdentifier") != "open-panel"][0]
    mac_ax.activate(pid, w)
    time.sleep(0.3)
    b({"cmd": "press", "keys": "GUI+S"})
    f = None
    for _ in range(40):
        f = focused(pid)
        if f is not None and mac_ax.attr(f, "AXIdentifier") == "saveAsNameTextField":
            break
        time.sleep(0.05)
    if f is None or mac_ax.attr(f, "AXIdentifier") != "saveAsNameTextField":
        return False, 0.0
    AX.AXUIElementSetAttributeValue(f, "AXValue", "")
    time.sleep(0.2)
    t = time.monotonic()
    ok_flow = how(text, pid)
    dt = time.monotonic() - t
    time.sleep(0.6)
    w = [x for x in mac_ax.windows(pid) if mac_ax.attr(x, "AXIdentifier") != "open-panel"][0]
    sheet = mac_ax.find_all(w, "AXSheet", depth=1)
    path = ""
    if sheet:
        for tf in mac_ax.find_all(sheet[0], "AXTextField", depth=8):
            if mac_ax.attr(tf, "AXIdentifier") == "PathTextField":
                path = mac_ax.attr(tf, "AXValue") or ""
    return path == text and ok_flow is not False, dt


def trial_open_panel(cp, how):
    """R12i: the Open dialog (NSOpenPanel, GUI+O) - the same path field behaviour as Save?"""
    text = "~/HID-Fi/tools"
    press_cancel_until_clean(cp)
    for x in mac_ax.windows(cp):                          # an Open panel left from the last trial
        if mac_ax.attr(x, "AXIdentifier") == "open-panel":
            for btn in mac_ax.find_all(x, "AXButton", depth=8):
                if mac_ax.attr(btn, "AXIdentifier") == "CancelButton":
                    AX.AXUIElementPerformAction(btn, "AXPress")
                    time.sleep(0.4)
    w = doc_window(cp)
    mac_ax.activate(cp, w)
    time.sleep(0.3)
    b({"cmd": "press", "keys": "GUI+O"})
    f = None
    for _ in range(40):
        f = focused(cp)
        if f is not None and any(mac_ax.attr(x, "AXIdentifier") == "open-panel" for x in mac_ax.windows(cp)):
            break
        time.sleep(0.05)
    time.sleep(0.5)
    t = time.monotonic()
    ok_flow = how(text, cp)
    dt = time.monotonic() - t
    time.sleep(0.6)
    path = ""
    for x in mac_ax.windows(cp):
        if mac_ax.attr(x, "AXIdentifier") == "open-panel":
            for tf in mac_ax.find_all(x, "AXTextField", depth=10):
                if mac_ax.attr(tf, "AXIdentifier") == "PathTextField":
                    path = mac_ax.attr(tf, "AXValue") or ""
            for btn in mac_ax.find_all(x, "AXButton", depth=8):
                if mac_ax.attr(btn, "AXIdentifier") == "CancelButton":
                    AX.AXUIElementPerformAction(btn, "AXPress")
                    time.sleep(0.4)
    return path == text and ok_flow is not False, dt


def close_others():
    for name, pid in list(_other.items()):
        close_copy(pid)
        time.sleep(0.5)
        if mac_ax.windows(pid):
            continue
        try:
            os.kill(pid, signal.SIGTERM)
        except ProcessLookupError:
            pass


SCEN = {"doc": trial_doc, "save": trial_save, "spotlight": trial_spotlight, "outcome": trial_save_outcome,
        "finder": trial_finder_goto, "terminal": trial_terminal, "save_other": trial_save_other,
        "open": trial_open_panel}


def main():
    if not owner_away():
        print(json.dumps({"stopped": "the owner is using the computer"}))
        return
    cp = textedit_copy() if any(s in ONLY for s in ("doc", "save", "outcome", "open")) else None
    out = {}
    try:
        for s in ONLY:
            hows = {"A blind fast": how_blind, "B blind paced": how_paced,
                    "C focus watch": how_closed_spotlight if s == "spotlight" else how_closed,
                    "D verify+repair": how_verified,
                    "Q probe first key": how_probe_first,
                    "P product type": how_product}
            if os.environ.get("R12_ONLY") and s != "outcome":
                hows = {k: v for k, v in hows.items() if k[0] in os.environ["R12_ONLY"]}
            if s == "outcome":
                hows = {"B paced path": out_paced, "D verify+repair path": out_verified,
                        "E home key + name (lesson)": out_lesson,
                        "F verify + paced repair": out_verified_paced,
                        "P product type (learns)": out_product,
                        "Q probe first key": out_probe_first}
                if os.environ.get("R12_ONLY"):
                    hows = {k: v for k, v in hows.items() if k[0] in os.environ["R12_ONLY"]}
            for name, how in hows.items():
                oks, dts = 0, []
                for _ in range(TRIALS):
                    if not owner_away():
                        print(json.dumps({"stopped": "the owner came back"}), flush=True)
                        return
                    ok, dt = SCEN[s](cp, how)
                    oks += bool(ok)
                    dts.append(dt)
                dts.sort()
                out[(s, name)] = (oks, TRIALS, dts[len(dts) // 2])
                print(json.dumps({"scenario": s, "condition": name, "exact": f"{oks}/{TRIALS}",
                                  "median_s": round(dts[len(dts) // 2], 2)}), flush=True)
    finally:
        if cp:
            close_copy(cp)
        close_others()


if __name__ == "__main__":
    main()
