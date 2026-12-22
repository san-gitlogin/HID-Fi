"""The Companion's window, asked for in every state a person can leave it in -
on this OS, through the app's own code (docs/COMPANION_WINDOW.md).

Runs the built app with `--window-life`: it opens the window, then for each way
(never opened, minimized, hidden, behind another window, the whole app hidden on
macOS, closed, minimized again) puts it there for real and asks for it the way
"Open HID-Fi Companion..." does. This judges the OS's answer: the window is on
screen, not minimized, and in front, within a few seconds.

v4.1 and v4.2 failed "minimized": Open did nothing until the app was quit.

Run: python3 companion/tests/window_life.py [path/to/hidfi-companion]
"""
import json
import os
import pathlib
import signal
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "target" / "release" / (
    "hidfi-companion.exe" if os.name == "nt" else "hidfi-companion"))
ok = True


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print(("ok  " if cond else "FAIL"), name, detail, flush=True)


def how_it_ended(code, since):
    """Why the app stopped without a report: its exit code, the signal that killed it,
    and on macOS the stack from the crash report the OS wrote. CI's macOS runner once
    lost the app at step 4 (AppHidden) with none of this, so it could not be judged."""
    why = f"exit code {code}"
    if code is not None and code < 0:
        try:
            why += f" ({signal.Signals(-code).name})"
        except ValueError:
            pass
    if sys.platform == "darwin":
        logs = pathlib.Path.home() / "Library" / "Logs" / "DiagnosticReports"
        crashes = sorted((c for c in logs.glob("hidfi-companion*") if c.stat().st_mtime >= since),
                         key=lambda c: c.stat().st_mtime) if logs.is_dir() else []
        if crashes:
            why += f"\ncrash report {crashes[-1].name}:\n" + crashes[-1].read_text(errors="replace")[:6000]
        else:
            why += "\nno crash report from the OS"
            # CI's macOS runner: SIGTRAP at step 4 three times, never a report, never on a Mac here (45 runs). The
            # system's own log of the app's last moments may name the check that trapped.
            try:
                log = subprocess.run(["/usr/bin/log", "show", "--style", "compact", "--last", "1m", "--predicate",
                                      'process == "hidfi-companion" OR (process == "kernel" AND eventMessage '
                                      'CONTAINS "hidfi-companion")'], capture_output=True, text=True, timeout=60)
                why += "\nthe system's log of its last minute:\n" + log.stdout[-6000:]
            except (OSError, subprocess.TimeoutExpired) as e:
                why += f"\n(the system's log could not be read: {e})"
    return why


out = pathlib.Path(tempfile.mkdtemp(prefix="hidfi-window-life-")) / "life.json"
since = time.time()
env = dict(os.environ, HIDFI_HOME=str(out.parent / "home"), HIDFI_NO_AUTOSTART="1")
p = subprocess.Popen([exe, "--window-life", str(out)], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                     text=True)
try:
    _, err = p.communicate(timeout=120)
except subprocess.TimeoutExpired:
    p.kill()
    _, err = p.communicate()
    # Each step is on stderr: the last one is where it stopped.
    lines = err.splitlines()
    beat = [ln for ln in lines if "watchdog" in ln]
    trace = [ln for ln in lines if "watchdog" not in ln]
    check("the window's life ran to its end within 120 s", False,
          "\n" + "\n".join(trace[-40:] + beat[-1:]))
    sys.exit(1)
ran = p.returncode == 0 and out.exists()
if not ran:
    time.sleep(3)   # the OS writes its crash report a moment after the process ends
check("the app ran the window's life and reported", ran,
      "" if ran else err[-400:] + "\n" + how_it_ended(p.returncode, since))
if not out.exists():
    sys.exit(1)
rep = json.loads(out.read_text(encoding="utf-8"))
want = ["NotOpen", "Minimized", "Hidden", "Behind"] + (["AppHidden"] if sys.platform == "darwin" else []) + [
    "Closed", "Minimized"]
dock = [x for x in rep if x["way"] == "Dock"]
rep = [x for x in rep if x["way"] != "Dock"]
check("every way was tried", [x["way"] for x in rep] == want, [x["way"] for x in rep])
# The app's own icon while its window is open: the Dock on macOS (it was a menu-bar
# app all the time, so an open window had no Dock icon), the title bar and taskbar
# on Windows (a blank, generic icon looked untrustworthy). Gone from the Dock again
# once the window closes: the menu bar is home.
check("the Dock/icon check ran (window open, then closed)", [d.get("window") for d in dock] == ["open", "closed"], dock)
if len(dock) == 2:
    if sys.platform == "darwin":
        check("macOS: the open window puts the app in the Dock", dock[0]["app_type"] == "Foreground", dock[0])
        check("macOS: closed, the app is back to the menu bar only", dock[1]["app_type"] == "UIElement", dock[1])
    if os.name == "nt":
        check("Windows: the window has HID-Fi's title-bar and taskbar icons", dock[0]["icon_small"] and dock[0]["icon_big"],
              dock[0])
for x in rep:
    if "error" in x:
        check(f"{x['way']}: set up", False, x["error"])
        continue
    # "front": in front and taking input, as the OS says (Windows: the foreground window).
    good = x["open"] and x["visible"] and not x["minimized"] and x["front"]
    check(f"{x['way']}: Open brings the window to the front", good,
          {k: x.get(k) for k in ("visible", "minimized", "front", "focused", "ms")})
sys.exit(0 if ok else 1)
