"""R5: what a HID-Fi board can tell about its host from USB alone, across a power cycle.

Polls the board's status through the broker and logs every change of the USB
control-plane fields (mounted, suspended, SET_IDLE count, control requests, lock-LED
reports, string reads and their order, detection phase). Run it while the host goes
through firmware, OS boot, sleep, shutdown; mark moments with `--mark TEXT` from
another shell. Counts and states only.
"""
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "agent"))
from broker import Client  # noqa: E402

FIELDS = ["usb_mounted", "usb_suspended", "usb_set_idle", "usb_ctrl_reqs", "usb_led_reports", "usb_str_reqs",
          "usb_str_rereads", "detect_phase", "host_os_detected", "usb_protocol", "usb_idle_rate", "usb_proto_log"]
MARKS = os.path.expanduser("~/.hidfi-agent/usb_phases.marks")

if sys.argv[1:2] == ["--mark"]:
    with open(MARKS, "a") as f:
        f.write(json.dumps({"t": time.monotonic(), "mark": " ".join(sys.argv[2:])}) + "\n")
    sys.exit(0)

out = sys.argv[1] if len(sys.argv) > 1 else "usb_phases.jsonl"
seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 900
b = Client()
last, t_end = {}, time.monotonic() + seconds
seen_marks = 0
with open(out, "w") as f:
    while time.monotonic() < t_end:
        st = b({"cmd": "status"})
        if st.get("status") != "ok":
            time.sleep(0.2)
            continue
        cur = {k: st.get(k) for k in FIELDS}
        diff = {k: v for k, v in cur.items() if last.get(k) != v}
        if diff:
            row = {"t": round(st["t_reply"], 3), **diff}
            f.write(json.dumps(row) + "\n"); f.flush()
            print(json.dumps(row), flush=True)
            last = cur
        if os.path.exists(MARKS):
            lines = open(MARKS).read().splitlines()
            for l in lines[seen_marks:]:
                f.write(l + "\n"); f.flush(); print(l, flush=True)
            seen_marks = len(lines)
        time.sleep(0.05)
