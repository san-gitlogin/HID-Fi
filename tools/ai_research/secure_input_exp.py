"""R13: synthetic key events vs HID-Fi hardware keys into a terminal, with macOS Secure Event Input proven on or off
(ioreg kCGSSessionSecureInputPID == the terminal's pid) for every trial. The agent's own iTerm; harmless commands."""
import os, re, sys, time, subprocess
sys.path.insert(0, os.path.expanduser("~/HID-Fi/tools/agent"))
import Quartz, mac_ax, ApplicationServices as AX
from broker import Client
b = Client()
S = os.environ.get("TMPDIR", "/tmp").rstrip("/")
N = int(sys.argv[1]) if len(sys.argv) > 1 else 5
it = mac_ax.app_named("iTerm2").processIdentifier()
w = mac_ax.windows(it)[0]

def secure_owner():
    o = subprocess.run(["ioreg", "-l", "-w0"], capture_output=True, text=True).stdout
    m = re.findall(r'"kCGSSessionSecureInputPID"=(\d+)', o)
    return int(m[0]) if m else None

def front():
    mac_ax.activate(it, w); time.sleep(0.5)
    return mac_ax.front_pid() == it

def secure_now():
    return front() and secure_owner() == it

def set_secure(on):
    for _ in range(2):
        if secure_now() == on:
            return True
        AX.AXUIElementPerformAction(mac_ax.menu_item(it, "iTerm2 > Secure Keyboard Entry"), "AXPress")
        time.sleep(0.8)
    return secure_now() == on

def synth_type(text):
    src = Quartz.CGEventSourceCreate(Quartz.kCGEventSourceStateHIDSystemState)
    for ch in text:
        for down in (True, False):
            e = Quartz.CGEventCreateKeyboardEvent(src, 0, down)
            Quartz.CGEventKeyboardSetUnicodeString(e, 1, ch)
            Quartz.CGEventPost(Quartz.kCGHIDEventTap, e)
            time.sleep(0.008)
    for down in (True, False):
        Quartz.CGEventPost(Quartz.kCGHIDEventTap, Quartz.CGEventCreateKeyboardEvent(src, 36, down))
        time.sleep(0.008)

def hid_type(text):
    t0 = b({"broker": "now"})["t"]
    b({"cmd": "type", "text": text, "enter": True})
    b({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 20})

if b({"broker": "owner_idle"}).get("seconds", 0) < 120:
    sys.exit("the owner is using the computer: input tests wait for 120 s of idle")
start = secure_now()
res = {}
try:
    for state in (False, True):
        ok = set_secure(state)
        for how, fn in (("synthetic", synth_type), ("hid", hid_type)):
            got = 0
            for i in range(N):
                f = f"{S}/r13_{how}_{int(state)}_{i}.txt"
                if os.path.exists(f): os.unlink(f)
                if not front(): continue
                proven = (secure_owner() == it) == state
                fn(f"echo ok > {f}")
                time.sleep(0.8)
                if os.path.exists(f) and proven:
                    got += 1
                if os.path.exists(f): os.unlink(f)
                b({"cmd": "press", "keys": "CTRL+U"})       # clear a half line a lost key left behind
            res[(state, how)] = (got, N, ok)
finally:
    set_secure(start)
print("secure input proven back to", start, ":", secure_now() == start)
for (state, how), (got, n, ok) in res.items():
    print(f"{'secure input ON ' if state else 'normal          '} {how:9s} arrived {got}/{n}   (state proven: {ok})")
