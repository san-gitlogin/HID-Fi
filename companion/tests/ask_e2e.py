"""D-27 option B end to end, no board: the real stream server (the serve example - companion/crates/hidfi-stream,
the same server.rs and ask.rs the app runs) asked through its ticket-gated socket, as a phone would after the
board's screen_ticket. Real Claude Code answers with the person's own subscription (spends a little of the plan).

  1. a request -> {"t":"asked","text":<Claude's JSON with one command>,"code":0}
  2. a command run hidden (D-28): its output and exit code come back
  3. a second socket with the same ticket is refused (a ticket works once)
  4. with Claude Code nowhere to be found (PATH and HOME emptied) -> {"t":"asked","error":"no_claude"}

Run: cargo build --release -p hidfi-stream --example serve && python3 companion/tests/ask_e2e.py
"""
import json
import os
import pathlib
import subprocess
import sys
import tempfile

import websocket  # websocket-client

ROOT = pathlib.Path(__file__).resolve().parent.parent
SERVE = ROOT / "target/release/examples" / ("serve.exe" if os.name == "nt" else "serve")
ok = True


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print(("ok  " if cond else "FAIL"), name, detail, flush=True)


def start(env=None):
    p = subprocess.Popen([str(SERVE), "320", "180", "5"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, text=True, cwd=ROOT, env=env)
    return p, json.loads(p.stdout.readline())


def run(info, ticket, command, timeout=60):
    ws = websocket.create_connection(f"ws://127.0.0.1:{info['port']}/", timeout=timeout)
    try:
        ws.send(json.dumps({"t": "hello", "tn": info["tn"], "vn": ticket["vn"], "ticket": ticket["ticket"]}))
        if json.loads(ws.recv()).get("t") != "ready":
            return {}
        ws.send(json.dumps({"t": "run", "command": command}))
        while True:
            m = json.loads(ws.recv())
            if m.get("t") in ("ran", "error", "end"):
                return m
    finally:
        ws.close()


def ask(info, ticket, prompt, timeout=200):
    ws = websocket.create_connection(f"ws://127.0.0.1:{info['port']}/", timeout=timeout)
    try:
        ws.send(json.dumps({"t": "hello", "tn": info["tn"], "vn": ticket["vn"], "ticket": ticket["ticket"]}))
        first = json.loads(ws.recv())
        if first.get("t") != "ready":
            return first
        ws.send(json.dumps({"t": "ask", "prompt": prompt}))
        while True:
            m = json.loads(ws.recv())
            if m.get("t") in ("asked", "error", "end"):
                return m
    finally:
        ws.close()


PROMPT = ('Reply with ONLY JSON, no code fences, no other words: {"command":"ONE line, never interactive, for zsh on '
          'macOS, BSD flags","explain":"one plain sentence","danger":false} Request: how much space is left on my disk')

srv, info = start()
try:
    t0 = info["tickets"][0]
    a = ask(info, t0, PROMPT)
    text = a.get("text", "")
    cmd = None
    try:
        cmd = json.loads(text[text.index("{"):text.rindex("}") + 1]).get("command")
    except ValueError:
        pass
    check("Claude answers through the Companion with one command", a.get("t") == "asked" and a.get("code") == 0 and cmd,
          f"{cmd!r}" if cmd else json.dumps(a)[:200])
    r = run(info, info["tickets"][1], "echo hidden-run; exit 3")
    check("a command runs hidden through the Companion: output and code back (D-28)",
          r.get("t") == "ran" and r.get("code") == 3 and "hidden-run" in r.get("text", ""), json.dumps(r)[:120])
    again = ask(info, t0, PROMPT, timeout=20)
    check("a ticket works once", again.get("t") == "error", json.dumps(again)[:120])
finally:
    srv.terminate()

empty = tempfile.mkdtemp()
srv, info = start(env={"PATH": "/usr/bin:/bin", "HOME": empty, "TMPDIR": empty})
try:
    a = ask(info, info["tickets"][0], PROMPT, timeout=30)
    if any(pathlib.Path(p, "claude").exists() for p in ("/opt/homebrew/bin", "/usr/local/bin")):
        print("skip no_claude: Claude Code is installed system-wide here (/opt/homebrew or /usr/local)")
    else:
        check("no Claude Code on the computer says so", a.get("error") == "no_claude", json.dumps(a)[:120])
finally:
    srv.terminate()

sys.exit(0 if ok else 1)
