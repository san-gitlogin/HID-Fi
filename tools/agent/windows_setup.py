"""The Mac side of the Windows assistant (docs/WINDOWS_ASSISTANT.md): serve the download, read the reports.

The owner opens http://<this Mac>:8765/ on the Windows PC and runs the file it downloads. That file carries
this Mac's address and a one-time token (appended as HIDFI-CFG{...}); every self-test step it runs is posted
back here and printed, so the owner never pastes output or describes a screen.

    python3 tools/agent/windows_setup.py [--exe PATH] [--hours 2]

Only the home network can reach it (bound to this Mac's LAN address); a report without the token is dropped.
"""
import argparse
import http.server
import json
import os
import secrets
import socket
import subprocess
import sys
import time
from urllib.parse import parse_qs, urlparse

DEFAULT_EXE = "/Volumes/HIDFi-WinBuild/target/x86_64-pc-windows-msvc/release/hidfi-assistant.exe"
PORT = 8765


def lan_address():
    for iface in ("en0", "en1"):
        ip = subprocess.run(["ipconfig", "getifaddr", iface], capture_output=True, text=True).stdout.strip()
        if ip:
            return ip
    return socket.gethostbyname(socket.gethostname())


def bundle(exe_bytes, host, port, token):
    """The download: the assistant with this setup appended (the assistant reads it from its own file)."""
    return exe_bytes + b"HIDFI-CFG" + json.dumps({"host": host, "port": port, "token": token}).encode()


PAGE = """<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>HID-Fi Assistant</title>
<body style="font:18px system-ui;max-width:34em;margin:3em auto;padding:0 1em">
<h1>HID-Fi Assistant</h1>
<p>1. Make sure the HID-Fi board is plugged into this PC.</p>
<p>2. <a href="/hidfi-assistant.exe" style="font-weight:600">Download the assistant</a> and run it.
If Windows says it protected your PC, choose <b>More info</b>, then <b>Run anyway</b>.</p>
<p>That is all. It checks this PC by itself and tells the Mac what it found; nothing to type or copy.</p>
</body>"""


CMD_QUEUE = os.path.expanduser("~/.hidfi-agent/windows_cmds.jsonl")
served = set()


def next_command(path, done):
    """The first queued command not handed out yet, as JSON ("{}" when none). The queue holds lines like
    {"id": 1, "do": "status"|"keys"|"set_os", "mac": "...", ...}; the assistant runs only those three."""
    try:
        lines = open(path, encoding="utf-8").read().splitlines()
    except OSError:
        return "{}"
    for line in lines:
        try:
            c = json.loads(line)
        except ValueError:
            continue
        if c.get("id") not in done and c.get("do") in ("status", "keys", "set_os"):
            done.add(c.get("id"))
            return json.dumps(c)
    return "{}"


def make_handler(exe_bytes, host, port, token, log):
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            if urlparse(self.path).path == "/cmd":
                # the next command for the assistant, from the queue file this Mac writes (one line each)
                if parse_qs(urlparse(self.path).query).get("token", [""])[0] != token:
                    self.send_error(403)
                    return
                body = next_command(CMD_QUEUE, served).encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            if self.path in ("/", "/index.html"):
                body, kind = PAGE.encode(), "text/html; charset=utf-8"
            elif self.path == "/hidfi-assistant.exe":
                body, kind = bundle(exe_bytes, host, port, token), "application/octet-stream"
                print(f"[{time.strftime('%H:%M:%S')}] the assistant was downloaded by {self.client_address[0]}",
                      flush=True)
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_POST(self):
            q = parse_qs(urlparse(self.path).query)
            n = int(self.headers.get("Content-Length") or 0)
            raw = self.rfile.read(min(n, 65536))
            if urlparse(self.path).path != "/report" or q.get("token", [""])[0] != token:
                self.send_error(403)
                return
            try:
                r = json.loads(raw)
            except ValueError:
                self.send_error(400)
                return
            mark = "OK " if r.get("ok") else "-- "
            line = f"[{time.strftime('%H:%M:%S')}] {mark}{r.get('step')}: {r.get('detail')}" + \
                (f"  -> {r['fix']}" if r.get("fix") else "")
            print(line, flush=True)
            with open(log, "a", encoding="utf-8") as f:
                f.write(json.dumps({"t": time.time(), **r}) + "\n")
            self.send_response(204)
            self.end_headers()
    return H


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=DEFAULT_EXE)
    ap.add_argument("--hours", type=float, default=2)
    ap.add_argument("--log", default=os.path.expanduser("~/.hidfi-agent/windows_setup.jsonl"))
    a = ap.parse_args()
    if not os.path.exists(a.exe):
        sys.exit(f"no assistant at {a.exe}: build it first (docs/WINDOWS_ASSISTANT.md)")
    host, token = lan_address(), secrets.token_hex(8)
    os.makedirs(os.path.dirname(a.log), exist_ok=True)
    srv = http.server.ThreadingHTTPServer((host, PORT), make_handler(open(a.exe, "rb").read(), host, PORT, token, a.log))
    srv.timeout = 1.0
    print(f"On the Windows PC, open:  http://{host}:{PORT}/", flush=True)
    end = time.monotonic() + a.hours * 3600
    while time.monotonic() < end:
        srv.handle_request()


if __name__ == "__main__":
    main()
