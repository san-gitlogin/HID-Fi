"""D-33 on the real network: a paired board that moved is found again, and only by its own MAC.

Seen 2026-12-13: DA1A2C showed "Not plugged in · 192.168.0.102" while it was online at 192.168.1.101 -
it had moved to another of its networks, and the Companion asked only its last address (and would have
believed whatever answered there). Here the real service (hw_app) starts with the board remembered at
a stale address and its saved subnet; it must find the board where it is now, read what the board
says of its USB, and remember the new address. Nothing on the board changes: status reads only.

The pairing key file is a random stand-in (status needs no key): the owner's key is never copied.
Run: cargo build --release -p hidfi-companion --example hw_app
     HIDFI_REMEMBERED=<MAC> HIDFI_STALE_URL=http://<old> HIDFI_SUBNET=<a.b.c.0/255.255.255.0> \\
       HIDFI_WANT_URL=http://<now> python3 companion/tests/remembered_real.py
"""
import json
import os
import pathlib
import queue
import subprocess
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
HW_APP = os.environ.get("HW_APP") or str(ROOT / "target/release/examples/hw_app")
MAC = os.environ["HIDFI_REMEMBERED"].replace(":", "").upper()
STALE, SUBNET, WANT = os.environ["HIDFI_STALE_URL"], os.environ["HIDFI_SUBNET"], os.environ["HIDFI_WANT_URL"]
ok = True


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print(f"{'ok  ' if cond else 'FAIL'} {name} {detail}", flush=True)


store = pathlib.Path(tempfile.mkdtemp(prefix="hidfi-remembered-"))
(store / "state.json").write_text(json.dumps({"id": os.urandom(16).hex(), "name": "HID-Fi hardware test",
                                              "boards": [{"mac": MAC, "url": STALE, "subnets": [SUBNET]}]}))
(store / f"pairing-{MAC}.key").write_text(os.urandom(32).hex())
os.chmod(store / f"pairing-{MAC}.key", 0o600)
env = {**os.environ, "HIDFI_ONLY_BOARD": "000000000000"}     # no board on this USB: only the remembered one
app = subprocess.Popen([HW_APP, str(store)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                       stderr=subprocess.DEVNULL, text=True, env=env)
views = queue.Queue()
threading.Thread(target=lambda: [views.put(json.loads(l)) for l in app.stdout if l.startswith("{")], daemon=True).start()
last = None
try:
    end = time.time() + 150
    while time.time() < end:
        try:
            v = views.get(timeout=1)
        except queue.Empty:
            continue
        last = next((r for r in v.get("remembered", []) if r["mac"] == MAC), last)
        if last and last.get("usb") is not None:
            break
    print(f"     remembered: {last}", flush=True)
    check("the board is asked about, though not on this USB", last is not None)
    check("found and its answer read (by its own MAC)", last and last.get("usb") is not None, last)
    # the new address is remembered by the next pass of the loop
    end, saved = time.time() + 60, []
    while time.time() < end:
        st = json.loads((store / "state.json").read_text())
        saved = [b.get("url") for b in st.get("boards", []) if b.get("mac", "").upper() == MAC]
        if saved and saved[0] == WANT:
            break
        time.sleep(2)
    check("its new address is remembered", saved and saved[0] == WANT, f"{STALE} -> {saved}")
finally:
    app.kill()
print("PASSED" if ok else "FAILED", flush=True)
sys.exit(0 if ok else 1)
