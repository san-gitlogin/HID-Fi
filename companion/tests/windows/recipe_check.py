"""Remembered tasks on real Windows, no AI (runs in the VM: vm.sh ssh, after vm.sh sync): PowerShell steps, blanks as
environment variables, checks, a step that does not work, accents, a slow download's progress kept out of the text.

  & C:/Python312x64/python.exe C:/hidfi/companion/tests/windows/recipe_check.py
"""
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import time

import websocket

ROOT = pathlib.Path(__file__).resolve().parents[2]
tmp = pathlib.Path(tempfile.mkdtemp())
srv = subprocess.Popen([str(ROOT / "target/release/examples/serve.exe"), "320", "180", "5"], stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, env=dict(os.environ, HIDFI_RECIPES=str(tmp)))
info = json.loads(srv.stdout.readline())
tickets = iter(info["tickets"])
ok = True


def check(name, cond, detail=""):
    global ok
    ok &= bool(cond)
    print("ok  " if cond else "FAIL", name, ascii(detail)[:300], flush=True)


def phone(first, kinds, reply=None):
    t = next(tickets)
    ws = websocket.create_connection(f"ws://127.0.0.1:{info['port']}/", timeout=60)
    ws.send(json.dumps({"t": "hello", "tn": info["tn"], "vn": t["vn"], "ticket": t["ticket"]}))
    assert json.loads(ws.recv())["t"] == "ready"
    ws.send(json.dumps(first))
    seen = []
    while True:
        m = json.loads(ws.recv())
        if m["t"] in kinds:
            return m, seen
        for e in m.get("events", []):
            seen.append(e)
            if e["t"] == "need_allow" and reply is not None:
                ws.send(json.dumps({"t": "allow", "id": e["id"], "yes": reply}))
            elif e["t"] in kinds:
                ws.close()
                return e, seen


def save(name, steps, params=()):
    m, _ = phone({"t": "recipe_save", "recipe": {"id": "", "name": name, "says": [], "params": list(params), "steps": steps}}, ("recipes", "error"))
    return m


def run(m, values=None, reply=None):
    t0 = time.time()
    end, seen = phone({"t": "recipe_run", "id": m.get("saved"), "values": values or {}}, ("said", "need_answer", "ended"), reply)
    return end, [e for e in seen if e["t"] == "step_done"], seen, time.time() - t0


try:
    (tmp / "caf\u00e9.txt").write_text("one\ntwo\nthree\n", encoding="utf-8")
    who = [{"name": "FILE", "ask": "Which file?", "default": str(tmp / "caf\u00e9.txt")}]
    m = save("Count lines", [
        {"why": "count", "run": "(Get-Content $env:FILE | Measure-Object -Line).Lines", "save": "N", "check": "if (-not $env:N) { exit 1 }"},
        {"why": "say it", "run": "\"$env:N lines in $(Split-Path $env:FILE -Leaf)\""}], who)
    check("a PowerShell task is kept, nothing in it needs asking", m.get("saved") and m["list"][-1]["asks"] is False, m)
    end, done, _, took = run(m)
    check("it runs, a value goes from step to step, accents survive", end["t"] == "said" and "3 lines in caf\u00e9.txt" in done[-1]["text"], (done, f"{took:.1f} s"))
    end, done, _, _ = run(m, {"FILE": str(tmp / "none.txt")})
    check("a step that finds nothing stops it and asks", end["t"] == "need_answer" and len(done) == 1 and done[0]["code"] != 0, (end, done))
    end, done, _, _ = run(m, {"FILE": "x'; Set-Content '" + str(tmp / "broken.txt") + "' y; '"})
    check("a value never becomes a command", not (tmp / "broken.txt").exists(), done)

    (tmp / "keep.txt").write_text("x")
    m = save("Delete it", [{"why": "delete", "run": f"Remove-Item '{tmp / 'keep.txt'}'"}])
    check("a deleting task says that it asks", m["list"][-1]["asks"] is True, m["list"][-1])
    end, _, seen, _ = run(m, reply=False)
    check("a delete asks, no keeps the file", any(e["t"] == "need_allow" for e in seen) and (tmp / "keep.txt").exists(), end)
    end, _, seen, _ = run(m, reply=True)
    check("yes deletes it", not (tmp / "keep.txt").exists(), end)

    m = save("Never", [{"why": "erase", "run": "Format-Volume -DriveLetter D"}])
    check("what is never done cannot be kept", m["t"] == "error" or not m.get("saved"), m)
    m = save("Web", [{"why": "fetch", "run": "(Invoke-WebRequest -UseBasicParsing https://example.com).Content.Length", "save": "L", "check": "if ([int]$env:L -lt 100) { exit 1 }"}])
    end, done, _, took = run(m)
    check("a page is read, no progress noise in the text", end["t"] == "said" and done[0]["text"].strip().isdigit(), (done, f"{took:.1f} s"))
finally:
    srv.terminate()
sys.exit(0 if ok else 1)
