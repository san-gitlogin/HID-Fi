"""D-27 option B end to end, no board: the real stream server (the serve example - companion/crates/hidfi-stream,
the same server.rs and ask.rs the app runs) asked through its ticket-gated socket, as a phone would after the
board's screen_ticket. Real Claude Code answers with the person's own subscription (spends a little of the plan).

  1. a request -> {"t":"asked","text":<Claude's JSON with one command>,"code":0}
  2. a command run hidden (D-28): its output and exit code come back
  3. a second socket with the same ticket is refused (a ticket works once)
  4. a request as a conversation (docs/AI_NEXT.md): steps and the answer arrive; the phone drops off while it works,
     comes back with another ticket and gets all of it; a follow-up is understood; a delete asks; Stop ends it
  5. a task is remembered, run on another file with no AI, asked for by name with no AI, and used by Claude (recall)
  6. with Claude Code nowhere to be found (PATH and HOME emptied) -> {"t":"asked","error":"no_claude"}

Run: cargo build --release -p hidfi-stream --example serve && python3 companion/tests/ask_e2e.py
"""
import json
import os
import pathlib
import re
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

srv, info = start(dict(os.environ, HIDFI_RECIPES=tempfile.mkdtemp()))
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
    # ---- the conversation
    class Phone:
        def __init__(self, ticket, first):
            self.ws = websocket.create_connection(f"ws://127.0.0.1:{info['port']}/", timeout=100)
            self.say({"t": "hello", "tn": info["tn"], "vn": ticket["vn"], "ticket": ticket["ticket"]})
            assert json.loads(self.ws.recv()).get("t") == "ready"
            self.say(first)
            self.events, self.at = [], (0, 0)

        def say(self, m):
            self.ws.send(json.dumps(m))

        def until(self, *kinds):
            while True:
                m = json.loads(self.ws.recv())
                if m.get("none"):
                    return {"t": "none"}
                self.at = (m["conv"], m["upto"])
                self.events += m["events"]
                got = [e for e in m["events"] if e["t"] in kinds]
                if got:
                    return got[-1]

    a = Phone(info["tickets"][2], {"t": "task", "request": "how much free disk space do I have? one number is enough"})
    a.until("step")
    known = a.at
    a.ws.close()                                         # the phone locks while it works
    b = Phone(info["tickets"][3], {"t": "task_since", "conv": 0, "from": 0})
    said = b.until("said")
    check("a phone that dropped off comes back to the whole conversation", b.events[0]["t"] == "asked_for" and
          any(e["t"] == "step_done" for e in b.events) and re.search(r"\d.*Gi?B", said["text"]), said["text"][:120])
    b.say({"t": "more", "text": "and is that less than half of the disk? yes or no first"})
    said = b.until("said")
    check("a follow-up is understood", "yes" in said["text"].lower()[:20], said["text"][:120])
    gone = pathlib.Path(tempfile.mkdtemp()) / "keep-me.txt"
    gone.write_text("x")
    b.say({"t": "more", "text": f"delete the file {gone}"})
    need = b.until("need_allow", "said")
    check("a delete asks first, each time, and nothing is gone yet", need["t"] == "need_allow" and need["once"] and gone.exists(),
          json.dumps(need)[:160])
    b.say({"t": "stop"})
    end = b.until("ended")
    check("Stop ends it, and the file is still there", end["reason"] == "stopped" and gone.exists())
    b.ws.close()

    # ---- do it, remember it, run it without any AI
    a = Phone(info["tickets"][4], {"t": "task", "request": "how many lines does the file /etc/hosts have? also open to other files later"})
    a.until("said")
    a.say({"t": "remember"})
    got = a.until("recipe")
    rec = got.get("recipe")
    check("what worked is written down as a recipe with a blank", rec and rec["params"] and rec["steps"], json.dumps(got)[:1500])
    if rec:
        a.say({"t": "recipe_save", "recipe": rec})
        while True:
            m = json.loads(a.ws.recv())
            if m["t"] == "recipes":
                break
        check("it is kept", m.get("saved") and len(m["list"]) == 1, json.dumps(m)[:80])
        f = pathlib.Path(tempfile.mkdtemp()) / "seven.txt"
        f.write_text("x\n" * 7)
        import time
        t = time.time()
        c = Phone(info["tickets"][5], {"t": "recipe_run", "id": m["saved"], "values": {rec["params"][0]["name"]: str(f)}})
        said = c.until("said", "need_answer")
        printed = " ".join(e.get("text", "") for e in c.events if e["t"] == "step_done")
        check("run again on another file, with no AI", said["t"] == "said" and "7" in printed and time.time() - t < 20, f"{time.time() - t:.1f} s: {printed!r}")
        check("and the answer is the result, not only \"Done.\"", "7" in said.get("text", ""), repr(said.get("text", ""))[:120])
        c.ws.close()

        # ---- the same task asked for in words: certain -> no AI; otherwise Claude is told of it and uses it in one call
        t = time.time()
        d = Phone(info["tickets"][6], {"t": "task", "request": rec["name"]})
        said = d.until("said", "need_answer")
        check("its own name runs it, with no AI", d.events[0].get("asked") is True and said["t"] == "said",
              f"{time.time() - t:.1f} s" + ("" if said["t"] == "said" else f" {json.dumps(rec)} {json.dumps(d.events)}"))
        d.ws.close()
        t = time.time()
        e = Phone(info["tickets"][7], {"t": "task", "request": f"I wonder how long {f} is these days, in lines"})
        said = e.until("said", "need_answer")
        ran = [x["command"] for x in e.events if x["t"] == "step"]
        used = ran == [x.get("run") for x in rec["steps"]]         # recall, or a command of its own: its choice
        check("other words: right, in one step", (used or len(ran) == 1) and "7" in said.get("text", ""),
              f"{'recall' if used else 'its own command'}, {time.time() - t:.1f} s, steps {ran}, says {said.get('text', '')[:120]!r}")
        e.ws.close()
    a.ws.close()

    # Tickets do not live long: a fresh server, fresh ones.
    srv.terminate()
    srv, info = start(dict(os.environ, HIDFI_RECIPES=tempfile.mkdtemp()))

    # ---- real keys through a dashboard, and a look at the screen (here the test picture: serve never sees the real one)
    k = Phone(info["tickets"][8], {"t": "task", "request": "The video in front is playing. It is in Google Chrome. Make it full screen with its own shortcut key f."})
    got = k.until("press", "need_allow", "said")
    if got["t"] == "need_allow":                           # a letter needs the task's yes
        k.say({"t": "allow", "id": got["id"], "yes": True})
        got = k.until("press", "said")
    check("Claude presses a key where no command helps", got["t"] == "press", json.dumps(k.events)[-200:])
    if got["t"] == "press":
        k.say({"t": "press_take", "id": got["id"]})
        k.say({"t": "press_take", "id": got["id"]})
        go = json.loads(k.ws.recv())
        check("this phone gets what to press, once", go.get("t") == "press_go" and go["do"][0].get("keys", "").upper() == "F", json.dumps(go))
        k.say({"t": "pressed", "id": got["id"], "ok": True})
        got = k.until("need_allow", "said")
        if got["t"] == "need_allow":
            k.say({"t": "allow", "id": got["id"], "yes": False})   # it may want to check by looking: not this time
            got = k.until("said")
        check("and it says what it did", got["t"] == "said", got.get("text", "")[:120])
        # ---- the same, remembered: keys for one app, pressed with no AI
        k.say({"t": "more", "text": "Yes, it is full screen now. Thanks!"})
        k.until("said")
        k.say({"t": "remember"})
        got = k.until("recipe")
        rec = got.get("recipe")
        key = next((s for s in (rec or {}).get("steps", []) if s.get("press")), {})
        check("a task with a key is written down, for its app", key.get("press") == [{"keys": key.get("press", [{}])[0].get("keys")}]
              and "chrome" in key.get("app", "").lower(), json.dumps(got)[:700])
        if key:
            rec["steps"] = [key]                          # without what opens or waits: this computer is not to be touched
            k.say({"t": "recipe_save", "recipe": rec})
            while True:
                m = json.loads(k.ws.recv())
                if m["t"] == "recipes":
                    break
            q = Phone(info["tickets"][10], {"t": "recipe_run", "id": m["saved"], "values": {}})
            p = q.until("press", "said", "need_answer")
            q.say({"t": "press_take", "id": p.get("id")})
            go = json.loads(q.ws.recv())
            check("run again, the key is handed out with no AI", go.get("t") == "press_go", json.dumps(go))
            q.say({"t": "pressed", "id": p.get("id"), "ok": True})
            q.ws.close()
    k.ws.close()
    k = Phone(info["tickets"][9], {"t": "task", "request": "Look at my screen and tell me in one sentence what is on it."})
    got = k.until("need_allow", "said")
    check("the screen is asked for first", got["t"] == "need_allow" and got.get("what") == "see", json.dumps(got)[:120])
    k.say({"t": "allow", "id": got["id"], "yes": True})
    got = k.until("said", "need_allow")
    check("Claude saw the picture", got["t"] == "said" and not re.search(r"(can't|cannot|unable|couldn't|no picture)", got["text"], re.I), got.get("text", "")[:300])
    k.ws.close()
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
