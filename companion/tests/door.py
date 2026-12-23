"""Another AI app and the real programs: HID-Fi's service (examples/system_app: pretend USB) with the switch on, and the
app itself started as `hidfi-companion --mcp`, as Cursor starts it. No AI, no board, no window.

  cargo build --release -p hidfi-companion --bins --example system_app && python3 companion/tests/door.py
"""
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
EXE = ".exe" if os.name == "nt" else ""
APP = ROOT / "target/release" / f"hidfi-companion{EXE}"
SERVICE = ROOT / "target/release/examples" / f"system_app{EXE}"
store = pathlib.Path(tempfile.mkdtemp(prefix="hidfi-door-"))
door = store / "door.json"
ok = True


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print("ok  " if cond else "FAIL", name, str(detail)[:200], flush=True)


def until(pred, seconds=20):
    end = time.time() + seconds
    while time.time() < end:
        if pred():
            return True
        time.sleep(.05)
    return False


def service():
    return subprocess.Popen([str(SERVICE), str(store), "http://127.0.0.1:9", "02005E10000A"], stdin=subprocess.PIPE,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, text=True)


class Mcp:
    def __init__(self):
        self.p = subprocess.Popen([str(APP), "--mcp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8",
                                  env={**os.environ, "HIDFI_HOME": str(store)})
        self.n = 0
        r = self.ask("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "door.py", "version": "1"}})
        check("the app answers as an MCP server", r["result"]["serverInfo"]["name"] == "hidfi", r)

    def ask(self, method, params):
        self.n += 1
        self.p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params}) + "\n")
        self.p.stdin.flush()
        r = json.loads(self.p.stdout.readline())
        assert r["id"] == self.n
        return r

    def run(self, command):
        return self.ask("tools/call", {"name": "run", "arguments": {"command": command, "why": "to see"}})["result"]


s = service()
m = None
try:
    time.sleep(1.5)
    check("shut until somebody opens it", not door.exists())
    m = Mcp()
    r = m.run("echo hi")
    check("shut: it says how to open it", r.get("isError") and "Let other AI apps use HID-Fi" in r["content"][0]["text"], r)
    s.stdin.write("other-ai on\n")
    s.stdin.flush()
    check("the switch opens it", until(door.exists))
    r = m.run("echo 'hi there'")
    check("then a command runs", "hi there" in r["content"][0]["text"], r)
    r = m.run(f"mkdir {(store / 'no').as_posix()}")
    check("a change is refused with nobody to ask", "Not run" in r["content"][0]["text"] and not (store / "no").exists(), r)

    s.kill()                                                 # the app dies, and is started again
    s.wait()
    s = service()
    old = door.read_text(encoding="utf-8")
    check("open again after a restart, with a new token", until(lambda: door.exists() and door.read_text(encoding="utf-8") not in ("", old)))
    r = m.run("echo back")
    check("and the AI app goes on without a restart of its own", "back" in r["content"][0]["text"], r)

    s.stdin.write("other-ai off\n")
    s.stdin.flush()
    check("the switch shuts it", until(lambda: not door.exists()))
    check("shut again", m.run("echo hi").get("isError"))
    check("off is remembered", json.loads((store / "state.json").read_text(encoding="utf-8"))["other_ai"] is False)
finally:
    if m:
        m.p.stdin.close()
        try:
            m.p.wait(5)
            check("it ends when the AI app closes it", True)
        except subprocess.TimeoutExpired:
            m.p.kill()
            check("it ends when the AI app closes it", False)
    s.kill()
sys.exit(0 if ok else 1)
