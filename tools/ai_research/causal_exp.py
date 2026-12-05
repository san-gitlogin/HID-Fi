"""R2: can the agent tell the changes it caused from everything else changing on screen?

The board types one character at a random moment into a TextEdit document this script
opened (guarded: only while that window is in front). Meanwhile iTerm2 prints a line
every 250 ms (noise this script starts) and every other app does what it does. Every
accessibility notification from every app is recorded with its arrival time.

Ground truth: notifications from the agent's TextEdit document are caused; all others
are not. The attribution (tools/agent/causal.py) sees only times and element keys.

Prints metrics only (times, counts, scores); the raw timeline saved next to the
scratch document holds times, process ids, element hashes and notification names -
never text from the screen.
"""
import json
import os
import random
import sys
import threading
import time

import AppKit
import ApplicationServices as AX
import objc
from Foundation import NSDate, NSRunLoop

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "agent"))
import causal  # noqa: E402
import mac_ax  # noqa: E402
from broker import Client  # noqa: E402
from term import Term  # noqa: E402

NOTES = ["AXValueChanged", "AXSelectedTextChanged", "AXFocusedUIElementChanged", "AXLayoutChanged",
         "AXTitleChanged", "AXCreated", "AXWindowCreated", "AXUIElementDestroyed", "AXSelectedChildrenChanged",
         "AXMoved", "AXResized", "AXFocusedWindowChanged", "AXMainWindowChanged"]
events = []


@objc.callbackFor(AX.AXObserverCreate)
def on_note(observer, element, note, refcon):
    pid = AX.AXUIElementGetPid(element, None)[1]
    events.append({"t": time.monotonic(), "pid": pid, "key": f"{pid}:{AX.CFHash(element)}", "note": note})


def observe_all():
    keep = []
    for app in AppKit.NSWorkspace.sharedWorkspace().runningApplications():
        if app.activationPolicy() != AppKit.NSApplicationActivationPolicyRegular:
            continue
        pid = app.processIdentifier()
        err, obs = AX.AXObserverCreate(pid, on_note, None)
        if err:
            continue
        el = AX.AXUIElementCreateApplication(pid)
        for n in NOTES:
            AX.AXObserverAddNotification(obs, el, n, None)
        AppKit.CFRunLoopAddSource(AppKit.CFRunLoopGetCurrent(), AX.AXObserverGetRunLoopSource(obs),
                                  AppKit.kCFRunLoopDefaultMode)
        keep.append(obs)
    return keep


def spin(seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        NSRunLoop.currentRunLoop().runUntilDate_(NSDate.dateWithTimeIntervalSinceNow_(0.02))


def main(n_inputs=60, baseline_s=20, scratch=None):
    scratch = scratch or os.environ.get("HIDFI_SCRATCH", "/tmp")
    doc = os.path.join(scratch, "causal_exp.txt")
    open(doc, "w").close()
    board = Client()

    # noise: iTerm2 prints a line every 250 ms
    term = Term.attach("iTerm2")
    term._send("while :; do date; sleep 0.25; done")

    # the agent's target: a TextEdit window of our own
    os.system(f"open -a TextEdit '{doc}'")
    te = None
    for _ in range(50):
        te = mac_ax.app_named("TextEdit")
        if te and any((mac_ax.attr(w, "AXTitle") or "").startswith("causal_exp") for w in mac_ax.windows(te.processIdentifier())):
            break
        time.sleep(0.1)
    te_pid = te.processIdentifier()
    win = [w for w in mac_ax.windows(te_pid) if (mac_ax.attr(w, "AXTitle") or "").startswith("causal_exp")][0]
    mac_ax.activate(te_pid, win)

    def in_front():
        return mac_ax.front_pid() == te_pid and mac_ax.same(mac_ax.focused_window(te_pid), win)

    keep = observe_all()
    spin(1.0)
    events.clear()
    t_base0 = time.monotonic()
    spin(baseline_s)                                   # nobody acts
    t_base1 = time.monotonic()

    inputs, refused = [], 0
    state = {"done": False}

    def drive():
        nonlocal refused
        for _ in range(n_inputs):
            time.sleep(random.uniform(0.6, 2.0))
            if not in_front():
                refused += 1
                mac_ax.activate(te_pid, win)
                continue
            r = board({"cmd": "type", "text": "x"})
            ev = board({"broker": "wait_event", "name": "type_done", "since": r["t_sent"], "timeout": 5})
            if ev.get("status") == "ok":
                inputs.append({"t0": r["t_sent"], "t1": ev["event"]["t"]})
        state["done"] = True

    th = threading.Thread(target=drive, daemon=True)
    th.start()
    while not state["done"]:
        spin(0.1)
    spin(1.0)
    t_end = time.monotonic()

    del keep

    baseline = [e for e in events if t_base0 <= e["t"] < t_base1]
    run = [e for e in events if t_base1 <= e["t"] <= t_end]
    truth = [e["pid"] == te_pid for e in run]
    live = causal.live_keys(baseline)

    # latency: first TextEdit notification after each input
    lat_sent, lat_done = [], []
    te_events = [e for e in run if e["pid"] == te_pid]
    for i in inputs:
        after = [e["t"] for e in te_events if e["t"] >= i["t0"]]
        if after:
            lat_sent.append((after[0] - i["t0"]) * 1000)
            lat_done.append((after[0] - i["t1"]) * 1000)

    out = {"inputs": len(inputs), "refused_not_in_front": refused,
           "baseline_events": len(baseline), "baseline_live_elements": len(live),
           "run_events": len(run), "run_caused_truth": sum(truth),
           "board_type_ms": causal.percentiles([(i["t1"] - i["t0"]) * 1000 for i in inputs]),
           "first_effect_after_sent_ms": causal.percentiles(lat_sent),
           "first_effect_after_board_done_ms": causal.percentiles(lat_done),
           "by_window": {}}
    for w in (0.025, 0.05, 0.1, 0.2, 0.4):
        out["by_window"][f"{int(w * 1000)}ms"] = {
            "time_only": causal.score(causal.attribute(inputs, run, w), truth),
            "time+live": causal.score(causal.attribute(inputs, run, w, live), truth)}
    json.dump({"inputs": inputs, "events": events, "te_pid": te_pid, "base": [t_base0, t_base1], "end": t_end},
              open(os.path.join(scratch, "causal_exp_timeline.json"), "w"))
    print(json.dumps(out, indent=1))

    cleanup(term, board, win)


def cleanup(term, board, win):
    """Stop the noise (a guarded Ctrl+C into the agent's own terminal) and close our document."""
    try:
        term.ensure_front()
        board({"cmd": "press", "keys": "CTRL+C"})
    finally:
        for b in mac_ax.find_all(win, "AXButton", depth=2):
            if mac_ax.attr(b, "AXSubrole") == "AXCloseButton":
                AX.AXUIElementPerformAction(b, "AXPress")


if __name__ == "__main__":
    main(int(sys.argv[1]) if len(sys.argv) > 1 else 60)
