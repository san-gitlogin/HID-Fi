"""R14: a census of reactive text fields - does the probe-first detector predict real corruption?

R12 found fields that act on text while it arrives (the Save panel's name field given a path), so fast HID typing
lands wrong there; the product's answer probes one key first (typing_check.probe_verdict) and slows down when the
field reacted. Here each field gets both measurements, independently:

  probe  - one key typed into the cleared field, read back from the OS: "calm" or "reactive"
  blind  - the whole text typed at full speed into the cleared field, read back: intact (a selected inline
           suggestion after it counts), carried whole into another field, or wrong

over fields in apps this script opens itself (and quits again if it opened them): a Script Editor document (calm
control), its Save panel's name field given a path (the R12 positive control), the panel's Go-to field, System
Settings search, Finder search and Spotlight. Enter is never pressed; nothing is saved; never the owner's browser
or notes. Needs the broker on a board (tools/agent/broker.py <COM port>), the owner idle >= 120 s and memory
headroom; prints one line per field and writes tests/.reports/field_census.json (field names and counts only).

    python3 tools/ai_research/field_census.py [trials]
"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "agent"))
import ApplicationServices as AX  # noqa: E402
import headroom  # noqa: E402
import mac_ax  # noqa: E402
import typing_check  # noqa: E402
from broker import Client  # noqa: E402

TEXT = "~/Desktop/census note 42"
TRIALS = int(sys.argv[1]) if len(sys.argv) > 1 else 8
b = Client()


def owner_away():
    return b({"broker": "owner_idle"}).get("seconds", 0) >= 120


def press(keys, pause=0.4):
    b({"cmd": "press", "keys": keys})
    time.sleep(pause)


def type_blind(text):
    t0 = b({"broker": "now"})["t"]
    b({"cmd": "type", "text": text, "enter": False})
    b({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 30})


def focus():
    """The front app's focused element, its text and its selection - read as the product reads it (mcp_server
    field_state); a password field's value is never read."""
    pid = mac_ax.front_pid()
    e = mac_ax.attr(mac_ax.app_element(pid), "AXFocusedUIElement") if pid else None
    if e is None or mac_ax.attr(e, "AXValue") is None:
        # Spotlight is its own process, never the front app: ask the system which element has the keys
        e = mac_ax.attr(AX.AXUIElementCreateSystemWide(), "AXFocusedUIElement") or e
    if e is None:
        return None, None, None
    role = mac_ax.attr(e, "AXRole")
    v = mac_ax.attr(e, "AXValue") if role != "AXSecureTextField" else None
    sel, rng = None, mac_ax.attr(e, "AXSelectedTextRange")
    if rng is not None:
        ok, r = AX.AXValueGetValue(rng, AX.kAXValueCFRangeType, None)
        if ok:
            sel = (r[0], r[1]) if isinstance(r, tuple) else (r.location, r.length)
    return e, (v if isinstance(v, str) else None), sel


def clear():
    press("GUI+A", 0.15)
    press("DELETE", 0.35)


def running(app):
    return subprocess.run(["pgrep", "-x", app], capture_output=True).returncode == 0


def activate(app):
    subprocess.run(["open", "-a", app], check=False)
    time.sleep(2.0)


def sse_clean():
    """Every sheet cancelled (or an empty document deleted) and every window closed - the app's own buttons,
    not keystrokes into whatever is in front (the pilot left five documents and a Save sheet behind)."""
    for _ in range(12):
        n = subprocess.run(["osascript", "-e", '''tell application "System Events" to tell process "Script Editor"
  repeat with w in windows
    if exists sheet 1 of w then
      if exists button "Cancel" of sheet 1 of w then
        click button "Cancel" of sheet 1 of w
      else if exists button "Delete" of sheet 1 of w then
        click button "Delete" of sheet 1 of w
      end if
    end if
  end repeat
  delay 0.4
  if (count windows) > 0 then
    set w to window 1
    if not (exists sheet 1 of w) then click (first button of w whose subrole is "AXCloseButton")
  end if
  delay 0.4
  return count windows
end tell'''], capture_output=True, text=True).stdout.strip()
        if n in ("0", ""):
            return


def quit_app(app):
    if app == "Script Editor":
        sse_clean()
    subprocess.run(["osascript", "-e", f'tell application "{app}" to quit saving no'], capture_output=True)
    time.sleep(1.0)
    if app == "Script Editor" and running(app):
        # an iCloud "keep this document?" prompt can refuse the quit; this script launched it and its
        # documents are empty, so nothing is lost
        subprocess.run(["pkill", "-x", app], capture_output=True)
        time.sleep(1.0)


# ---- the fields: each opens its field focused and empty, and a closer that leaves nothing behind ----------------
def sse_doc():
    activate("Script Editor")
    press("GUI+N", 1.2)


def sse_save_name():
    sse_doc()
    press("GUI+S", 1.2)                 # the Save panel, its name field focused


def sse_goto():
    sse_save_name()
    press("GUI+SHIFT+G", 1.0)           # the panel's Go-to field


def settings_search():
    subprocess.run(["open", "x-apple.systempreferences:"], check=False)
    time.sleep(2.5)
    press("GUI+F", 0.8)


def finder_search():
    activate("Finder")
    press("GUI+N", 1.0)
    press("GUI+F", 1.0)


def finder_close():
    subprocess.run(["osascript", "-e", 'tell application "Finder" to close front Finder window'], capture_output=True)
    time.sleep(0.5)


def finder_goto():
    activate("Finder")
    press("GUI+N", 1.0)
    press("GUI+SHIFT+G", 1.0)          # Go to Folder


def finder_goto_close():
    press("ESCAPE", 0.5)
    finder_close()


def spotlight():
    press("GUI+SPACE", 0.8)


FIELDS = [  # name, opener, the app it lives in (quit after if this script opened it), closing keys
    ("script_editor_document", sse_doc, "Script Editor", [sse_clean]),
    ("save_panel_name_with_a_path", sse_save_name, "Script Editor", [sse_clean]),
    ("save_panel_goto_field", sse_goto, "Script Editor", [sse_clean]),
    ("system_settings_search", settings_search, "System Settings", []),
    ("finder_search", finder_search, "Finder", ["ESCAPE", finder_close]),
    ("spotlight", spotlight, None, ["ESCAPE"]),
    ("finder_go_to_folder", finder_goto, "Finder", [finder_goto_close]),
]
ONLY = [x for x in os.environ.get("CENSUS_ONLY", "").split(",") if x]


def close(closers):
    for c in closers:
        c() if callable(c) else press(c)


def intact(got, sel):
    """The text arrived as typed - also when the field shows it with a selected inline suggestion after it
    (Spotlight), which is the field being helpful, not corrupting."""
    if got == TEXT:
        return True
    return bool(got and got.startswith(TEXT) and sel and sel[0] == len(TEXT) and sum(sel) == len(got))


def measure(opener, closer_keys):
    """One trial: the probe on a cleared field, then blind full-speed typing on the cleared field."""
    opener()
    clear()
    e0, before, sel = focus()
    if e0 is None:
        close(closer_keys)
        return None, None
    type_blind(TEXT[0])
    time.sleep(0.3)
    e1, after, after_sel = focus()
    moved = e1 is None or (not mac_ax.same(e1, e0))
    probe = typing_check.probe_verdict(before or "", sel, TEXT[0], after, after_sel, moved)
    # the probe may have changed the field (a "~" opens the Save panel's Go-to sheet): the blind half starts
    # from the field freshly opened, not from wherever the probe left the keys
    clear()
    close(closer_keys)
    opener()
    clear()
    e2, _, _ = focus()
    type_blind(TEXT)
    time.sleep(0.5)
    e3, got, gsel = focus()
    same = e2 is not None and e3 is not None and mac_ax.same(e2, e3)
    # intact in the same field / carried whole into another field (the Save panel's Go-to sheet) / wrong
    verdict = ("intact" if intact(got, gsel) else "wrong") if same else ("moved_whole" if got == TEXT else "moved_wrong")
    clear()
    close(closer_keys)
    return probe, verdict


def main():
    out = {}
    for name, opener, app, closer in FIELDS:
        if ONLY and name not in ONLY:
            continue
        if not owner_away():
            print("the owner is at the computer - stopped", flush=True)
            break
        problem = headroom.check()
        if problem:
            print(f"no headroom ({problem}) - stopped", flush=True)
            break
        opened = app is not None and not running(app)
        probes, outcomes = [], []
        for _ in range(TRIALS):
            p, v = measure(opener, closer)
            if p is None:
                continue
            probes.append(p)
            outcomes.append(v)
        if opened:
            quit_app(app)
        counts = {k: outcomes.count(k) for k in ("intact", "moved_whole", "moved_wrong", "wrong")}
        out[name] = {"trials": len(probes), "probe_reactive": probes.count("reactive"), **counts}
        print(f"{name:30s} probe reactive {probes.count('reactive')}/{len(probes)}  blind: " +
              ", ".join(f"{k} {v}" for k, v in counts.items() if v), flush=True)
    os.makedirs(os.path.join(HERE, "..", "..", "tests", ".reports"), exist_ok=True)
    with open(os.path.join(HERE, "..", "..", "tests", ".reports",
                           "field_census" + ("-" + "-".join(ONLY) if ONLY else "") + ".json"), "w", encoding="utf-8") as f:
        json.dump({"text_len": len(TEXT), "fields": out}, f, indent=1)
    b({"cmd": "key_release_all"})


if __name__ == "__main__":
    main()
