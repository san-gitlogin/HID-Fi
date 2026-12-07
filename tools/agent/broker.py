"""Hold a board's serial port open for many short-lived clients.

On macOS every open of the board's COM port restarts the board (AGENTS.md, "Talking
to the board over serial"), so an agent that opens it per command reboots the board
per command. The broker opens it once and serves JSON-line commands on a Unix socket
that only this user can reach (mode 0600: a socket anyone could reach would let any
local program type into this computer through real hardware).

    python3 tools/agent/broker.py /dev/cu.usbmodemXXXX &      # until killed, or --hours
    python3 tools/agent/broker.py --send '{"cmd":"status"}'

Every reply carries the broker's monotonic clock (`t_sent`, `t_reply`, seconds, the
same clock as time.monotonic() in any process on this Mac: mach_absolute_time), and
unsolicited board events are kept with their arrival time, so experiments can line
board actions up with what the OS reported.
"""
import argparse
import collections
import json
import os
import queue
import socket
import sys
import threading
import time

SOCK = os.path.expanduser("~/.hidfi-agent/broker.sock")
EVENT_KEEP = 2000


class Broker:
    def __init__(self, port, settle=4.0, signer=None):
        import serial
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = port, 115200, 0.2
        # The COM bridge: DTR/RTS drive the board's reset, so they stay low. The agent link is
        # TinyUSB's own serial: it sends nothing until the host raises DTR, and its firmware has
        # reboot-on-DTR switched off (agent_link.h), so raising it is safe there.
        s.dtr = bool(signer)
        s.rts = False
        s.open()
        self.ser = s
        # The agent link (D-20) is the board's own USB serial: opening it restarts nothing, and
        # every command is signed with this computer's Companion pairing (agent_link.py).
        self.signer = signer
        if signer:
            settle = 0.3
        self.replies = queue.Queue()
        self.events = collections.deque(maxlen=EVENT_KEEP)
        self.lock = threading.Lock()
        self.alive = True
        # Owner presence. macOS's HID idle time counts every keyboard and mouse - the board
        # included - so an agent that types makes the owner look busy. The broker sees every
        # input it sends, so HID activity outside the agent's own input windows is a person.
        self.agent_busy_until = 0.0
        self.last_human = time.monotonic()      # unknown at start: assume present
        threading.Thread(target=self._reader, daemon=True).start()
        threading.Thread(target=self._presence, daemon=True).start()
        time.sleep(settle)                 # the COM open restarted the board: let it boot
        self._drain()
        if self.signer:
            self._hello()

    def _hello(self):
        self.ser.write((self.signer.hello() + "\n").encode())
        end = time.monotonic() + 3
        while time.monotonic() < end:
            try:
                _t, d = self.replies.get(timeout=0.1)
            except queue.Empty:
                continue
            if d.get("reply") == "agent_hello":
                self.signer.start(d["nonce"])
                return
        raise RuntimeError("the board's agent link did not answer hello (is agent_link on?)")

    @staticmethod
    def human_seen(last_hid, agent_busy_until, last_human):
        """HID activity counts as a person when it is newer than the last one seen and falls
        outside the agent's own input windows (macOS counts the board's input too)."""
        return last_hid > agent_busy_until and last_hid > last_human

    INPUT_CMDS = {"type", "press", "do", "open", "steps", "key_down", "key_up", "mouse_move", "mouse_abs",
                  "mouse_click", "click", "scroll", "macro_run", "vault_type"}

    def _presence(self):
        try:
            import Quartz
        except ImportError:
            return
        while self.alive:
            idle = Quartz.CGEventSourceSecondsSinceLastEventType(
                Quartz.kCGEventSourceStateHIDSystemState, Quartz.kCGAnyInputEventType)
            last_hid = time.monotonic() - idle
            if self.human_seen(last_hid, self.agent_busy_until, self.last_human):
                self.last_human = last_hid
            time.sleep(0.25)

    def _drain(self):
        while not self.replies.empty():
            self.replies.get_nowait()

    def _reader(self):
        while self.alive:
            try:
                raw = self.ser.readline()
            except Exception:              # the port went away (unplugged)
                self.alive = False
                return
            if not raw:
                continue
            t = time.monotonic()
            line = raw.decode("utf-8", "replace").strip()
            if not line.startswith("{"):
                continue                   # log lines can hold a person's data: never kept
            try:
                d = json.loads(line)
            except ValueError:
                continue
            if "event" in d:
                d["t"] = t
                self.events.append(d)
                if d.get("event") == "type_done":
                    self.agent_busy_until = max(self.agent_busy_until, t + 0.4)
            else:
                self.replies.put((t, d))

    def cmd(self, body, timeout=10.0):
        with self.lock:
            self._drain()
            t0 = time.monotonic()
            if body.get("cmd") in self.INPUT_CMDS:
                # typing goes on after the reply; type_done (below) extends this again
                n = len(body.get("text", "")) if body.get("cmd") == "type" else 0
                self.agent_busy_until = max(self.agent_busy_until, t0 + 0.6 + n / 40)
            clean = {k: v for k, v in body.items() if k != "_retried"}
            line = self.signer.wrap(clean) if self.signer else json.dumps(clean, ensure_ascii=False)
            self.ser.write((line + "\n").encode())
            self.ser.flush()
            end = t0 + timeout
            while time.monotonic() < end:
                try:
                    t, d = self.replies.get(timeout=0.1)
                except queue.Empty:
                    continue
                if "status" in d:
                    if self.signer and d.get("reply") == "no_session" and not body.get("_retried"):
                        # the link's session ended (10 min idle): open a new one and send it again
                        self._hello()
                        self.lock.release()
                        try:
                            return self.cmd(dict(body, _retried=True), timeout)
                        finally:
                            self.lock.acquire()
                    d["t_sent"], d["t_reply"] = t0, t
                    return d
            if self.signer:                   # a session that ended (idle) answers no_session: start again
                self._hello()
            return {"status": "error", "message": "broker: no reply", "t_sent": t0}

    def handle(self, msg):
        if "broker" not in msg:
            return self.cmd(msg, timeout=float(msg.pop("_timeout", 10.0)) if "_timeout" in msg else 10.0)
        op = msg["broker"]
        if op == "events":
            since = float(msg.get("since", 0))
            return {"status": "ok", "events": [e for e in list(self.events) if e["t"] > since]}
        if op == "wait_event":
            name, since = msg["name"], float(msg.get("since", 0))
            end = time.monotonic() + float(msg.get("timeout", 10))
            while time.monotonic() < end:
                for e in list(self.events):
                    if e["t"] > since and e.get("event") == name:
                        return {"status": "ok", "event": e}
                time.sleep(0.005)
            return {"status": "error", "message": f"no {name} event"}
        if op == "now":
            return {"status": "ok", "t": time.monotonic()}
        if op == "owner_idle":
            return {"status": "ok", "seconds": round(time.monotonic() - self.last_human, 1)}
        return {"status": "error", "message": f"unknown broker op {op}"}


def serve(port, hours, link_mac=None):
    os.makedirs(os.path.dirname(SOCK), mode=0o700, exist_ok=True)
    if os.path.exists(SOCK):
        os.unlink(SOCK)
    signer = None
    if link_mac:
        import agent_link
        port = port or agent_link.native_port(link_mac)
        if not port:
            raise SystemExit(f"no agent link for {link_mac}: is agent_link on and the board on this computer's USB?")
        signer = agent_link.Signer(*agent_link.identity(link_mac))
    b = Broker(port, signer=signer)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    old = os.umask(0o177)
    srv.bind(SOCK)
    os.umask(old)
    os.chmod(SOCK, 0o600)
    srv.listen(4)
    srv.settimeout(1.0)
    deadline = time.monotonic() + hours * 3600
    print(f"broker on {SOCK} for {port}", flush=True)
    while b.alive and time.monotonic() < deadline:
        try:
            conn, _ = srv.accept()
        except socket.timeout:
            continue
        threading.Thread(target=_client, args=(b, conn), daemon=True).start()
    os.unlink(SOCK)
    print("broker stopped:", "port gone" if not b.alive else "time up", flush=True)


def _client(b, conn):
    f = conn.makefile("rwb")
    try:
        for raw in f:
            try:
                msg = json.loads(raw)
                out = b.handle(msg)
            except Exception as e:         # one bad request never ends the broker
                out = {"status": "error", "message": f"broker: {type(e).__name__}: {e}"}
            f.write((json.dumps(out) + "\n").encode())
            f.flush()
    finally:
        conn.close()


class Client:
    """What tools use: one connection, one JSON line per request."""

    def __init__(self, path=SOCK):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.connect(path)
        self.f = self.s.makefile("rwb")

    def __call__(self, body):
        self.f.write((json.dumps(body) + "\n").encode())
        self.f.flush()
        return json.loads(self.f.readline())

    def close(self):
        self.s.close()


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("port", nargs="?")
    ap.add_argument("--hours", type=float, default=24)   # 12 ran out in the middle of an experiment
    ap.add_argument("--send")
    ap.add_argument("--link", metavar="MAC", help="use the board's native-USB agent link (D-20), signed")
    a = ap.parse_args()
    if a.send:
        print(json.dumps(Client()(json.loads(a.send))))
    elif a.port or a.link:
        serve(a.port, a.hours, a.link)
    else:
        ap.error("give a port to serve, or --send JSON")
