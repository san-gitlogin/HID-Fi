"""The comparison: a typical screenshot-driven computer-use agent, as an MCP server.

Same hands (the board, the same closed-loop pointing), but the eyes are what screenshot
agents use: a picture of the whole screen at its logical size (1512x982 on the owner's
MacBook = 1,944 image tokens), clicks by x,y in that picture, typed text and key combos.
Used only to benchmark tools/agent/mcp_server.py against (docs/AI_CONTROL_RESEARCH.md).

Safety: it refuses to type into the Terminal app (which runs the AI session itself) and
waits while a person is using the computer, like the real agent.
"""
import base64
import json
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mcp_server import PROTOCOL, schema  # noqa: E402

TOOLS = [
    {"name": "screenshot", "description": "A picture of the whole screen (1512x982 points; x,y in it are "
                                          "screen points).", "inputSchema": schema()},
    {"name": "click", "description": "Click at screen point x,y.",
     "inputSchema": schema(x={"type": "number"}, y={"type": "number"},
                           count={"type": "integer", "_optional": True})},
    {"name": "type", "description": "Type text where the keyboard focus is (enter=true presses Return after).",
     "inputSchema": schema(text={"type": "string"}, enter={"type": "boolean", "_optional": True})},
    {"name": "key", "description": "Press a key combo, e.g. GUI+SPACE, ENTER, GUI+T.",
     "inputSchema": schema(keys={"type": "string"})},
]


class Baseline:
    def __init__(self):
        from broker import Client
        self.board = Client()
        self._aim = None

    def _safe(self):
        import mac_ax
        front = [a.localizedName() for a in mac_ax.ws().runningApplications()
                 if a.processIdentifier() == mac_ax.front_pid()]
        if front and front[0] == "Terminal":
            return "refused: Terminal is in front (it runs the AI session itself)"
        r = self.board({"broker": "owner_idle"})
        if r.get("status") == "ok" and r["seconds"] < 2:
            return "the person is using the computer; try again"
        return None

    def screenshot(self):
        d = tempfile.mkdtemp()
        raw, small = os.path.join(d, "s.png"), os.path.join(d, "t.png")
        subprocess.run(["screencapture", "-x", "-t", "png", raw], check=True)
        subprocess.run(["sips", "-z", "982", "1512", raw, "--out", small], capture_output=True, check=True)
        data = base64.b64encode(open(small, "rb").read()).decode()
        for f in (raw, small):
            os.unlink(f)
        os.rmdir(d)
        return {"type": "image", "data": data, "mimeType": "image/png"}

    def click(self, x, y, count=1):
        why = self._safe()
        if why:
            return why
        if self._aim is None:
            from aim import Aim
            self._aim = Aim(self.board)
        r = self._aim.click(float(x), float(y), "left", int(count))
        return "clicked" if r["ok"] else f"not clicked: {r['why']}"

    def type(self, text, enter=False):
        why = self._safe()
        if why:
            return why
        t0 = self.board({"broker": "now"})["t"]
        self.board({"cmd": "type", "text": text, "enter": bool(enter)})
        self.board({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": 60})
        return "typed"

    def key(self, keys):
        why = self._safe()
        if why:
            return why
        r = self.board({"cmd": "press", "keys": keys})
        return "ok" if r.get("status") == "ok" else f"refused: {r.get('message')}"


def serve():
    agent = Baseline()

    def send(msg):
        sys.stdout.write(json.dumps(msg, separators=(",", ":")) + "\n")
        sys.stdout.flush()

    for line in sys.stdin:
        if not line.strip():
            continue
        m = json.loads(line)
        mid, method = m.get("id"), m.get("method")
        if mid is None:
            continue
        if method == "initialize":
            res = {"protocolVersion": m.get("params", {}).get("protocolVersion", PROTOCOL),
                   "capabilities": {"tools": {}}, "serverInfo": {"name": "screen-agent", "version": "0.1"}}
        elif method == "tools/list":
            res = {"tools": TOOLS}
        elif method == "tools/call":
            p = m.get("params", {})
            try:
                out = getattr(agent, p["name"])(**(p.get("arguments") or {}))
                content = [out] if isinstance(out, dict) else [{"type": "text", "text": out}]
                res = {"content": content, "isError": False}
            except Exception as e:
                res = {"content": [{"type": "text", "text": f"{type(e).__name__}: {e}"}], "isError": True}
        elif method == "ping":
            res = {}
        else:
            send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": method}})
            continue
        send({"jsonrpc": "2.0", "id": mid, "result": res})


if __name__ == "__main__":
    serve()
