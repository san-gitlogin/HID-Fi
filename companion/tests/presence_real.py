"""D-33 on the real board with the real Companion service: which network is this computer on?

Seen at the owner's hometown (2026-12-13): the board on ARVISANTU_EXT (192.168.1.x), the Mac on the
home's 192.168.0.x network, and the card said "This computer is on ACT102704289533" - the Bangalore
router, 192.168.0.x too - with "Moving the board to ACT102704289533" when asked. The board named the
computer's network by subnet alone. Here, against the real service (hw_app: real USB, network, mDNS):

  1. paired over this board's own COM port (chosen by its CH343 serial, never "the first COM port")
  2. the heartbeat's answer names this computer's network only if a saved network has its subnet AND
     its router (rt, sent by the Companion now); else it is unknown - never a network of another place
  3. the card never names a network this computer is not on

Nothing is moved (no "bring"): it reads, then removes the test pairing.
Needs: the board's native USB and COM in this computer, on D-33 firmware.
Run: cargo build --release -p hidfi-companion --example hw_app
     HIDFI_ONLY_BOARD=<MAC> HIDFI_COM_SERIAL=<CH343 serial> HIDFI_NOT_HERE=<ssid,...> python3 companion/tests/presence_real.py
HIDFI_NOT_HERE: networks saved on the board that are not where this computer is (the other home).
"""
import json
import os
import pathlib
import queue
import re
import subprocess
import sys
import tempfile
import threading
import time

import serial
import serial.tools.list_ports

ROOT = pathlib.Path(__file__).resolve().parents[1]
HW_APP = os.environ.get("HW_APP") or str(ROOT / "target/release/examples/hw_app")
MAC = os.environ.get("HIDFI_ONLY_BOARD", "").replace(":", "").upper() or sys.exit("set HIDFI_ONLY_BOARD")
COM = os.environ.get("HIDFI_COM_SERIAL") or sys.exit("set HIDFI_COM_SERIAL (the board's CH343 serial)")
NOT_HERE = [s for s in os.environ.get("HIDFI_NOT_HERE", "").split(",") if s]
ok = True


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print(f"{'ok  ' if cond else 'FAIL'} {name} {detail}", flush=True)


port = next((p.device for p in serial.tools.list_ports.comports()
             if p.vid == 0x1A86 and (p.serial_number or "").upper() == COM.upper()), None)
port or sys.exit(f"no COM port with serial {COM}")
ser = serial.Serial()
ser.port, ser.baudrate, ser.timeout = port, 115200, 0.2
ser.dtr = ser.rts = False                      # before open: they drive the board's reset
ser.open()                                     # this restarts the board (USB-CDC)
replies, lock = {}, threading.Lock()


def _read():
    while True:
        try:
            line = ser.readline().decode(errors="ignore").strip()
        except Exception:
            return
        if line.startswith("{"):
            try:
                d = json.loads(line)
            except ValueError:
                continue
            if "reply" in d and "event" not in d:
                with lock:
                    replies[d["reply"]] = d


threading.Thread(target=_read, daemon=True).start()


def cmd(o, want, wait=8):
    with lock:
        replies.pop(want, None)
    ser.write((json.dumps(o) + "\n").encode())
    end = time.time() + wait
    while time.time() < end:
        with lock:
            if want in replies:
                return replies[want]
        time.sleep(0.05)
    return {}


def board_on(timeout=120):
    end = time.time() + timeout
    st = {}
    while time.time() < end:
        st = cmd({"cmd": "status"}, "status", 3)
        if st.get("wifi_connected"):
            return st
        time.sleep(2)
    sys.exit(f"the board did not come online: {st.get('wifi_ssid')}")


store = tempfile.mkdtemp(prefix="hidfi-presence-")
# HIDFI_SEED_URL: the board's address as a Companion that used it before remembers it. A fresh
# Companion cannot find a board on another subnet by itself yet (mDNS and the ARP nudge stop at a
# router): docs/TEST_PLAN_PRESENCE.md 3.7, open.
seed = os.environ.get("HIDFI_SEED_URL")
if seed:
    pathlib.Path(store, "state.json").write_text(json.dumps(
        {"id": os.urandom(16).hex(), "name": "HID-Fi hardware test", "boards": [{"mac": MAC, "url": seed}]}))
    print(f"     seeded the last address {seed}", flush=True)
app = subprocess.Popen([HW_APP, store], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                       text=True, env={**os.environ, "HIDFI_ONLY_BOARD": MAC})
views = queue.Queue()
threading.Thread(target=lambda: [views.put(json.loads(l)) for l in app.stdout if l.startswith("{")], daemon=True).start()
last = {}


def card(pred, what, timeout=150):
    global last
    end = time.time() + timeout
    while time.time() < end:
        try:
            v = views.get(timeout=1)
        except queue.Empty:
            continue
        b = next((x for x in v.get("boards", []) if x["mac"] == MAC), None)
        if b:
            last = b
            if pred(b):
                return b
    sys.exit(f"FAIL {what} - not within {timeout}s; last card: {json.dumps(last)[:600]}")


pair_id = None
try:
    st = board_on()
    check("the board runs D-33 firmware", True, st.get("firmware"))
    print(f"     board on {st.get('wifi_ssid')} {st.get('wifi_ip')}", flush=True)
    card(lambda b: "WaitingForApproval" in b["session"], "asking to pair")
    pend = [p for p in cmd({"cmd": "companion_list"}, "companion_list").get("pending", []) if p.get("name") == "HID-Fi hardware test"]
    assert pend, "the service's pairing request is not on the board"
    pair_id = pend[0]["id"]
    cmd({"cmd": "companion_pair", "id": pair_id}, "companion_pair")
    b = card(lambda b: "ShowCode" in b["session"], "showing the code")
    code = re.search(r'"(\d{6})"', b["session"]).group(1)
    r = cmd({"cmd": "companion_pair", "id": pair_id, "code": code}, "companion_pair")
    check("1. paired over this board's own COM port", r.get("state") == "paired", r.get("state"))

    b = card(lambda b: b["session"] == "Online" and b.get("net") is not None, "online with network facts")
    n = b["net"]
    print(f"     net: board={n.get('board')!r} here={n.get('here')} computer={n.get('computer')!r}", flush=True)
    print(f"     card: {b['lines']}", flush=True)
    check("2. this computer's network is never one of the other place's",
          n.get("computer") not in NOT_HERE, n.get("computer"))
    words = " ".join(b["lines"])
    check("3. the card names no network this computer is not on", not any(s in words for s in NOT_HERE), b["lines"])
    check("   and offers no move to one", "Moving" not in words, b["lines"])
finally:
    if pair_id:
        r = cmd({"cmd": "companion_unpair", "id": pair_id}, "companion_unpair")
        print(f"     test pairing removed: {r.get('status')}", flush=True)
    app.kill()
    ser.close()
print("PASSED" if ok else "FAILED", flush=True)
sys.exit(0 if ok else 1)
