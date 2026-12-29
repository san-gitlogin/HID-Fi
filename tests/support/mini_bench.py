"""A real Mini and the real Companion, for the tests on real boards (tests/board/test_minis_*.py).

    MiniCable   the Mini's cable: sound goes in as if somebody spoke (nothing sounds in the room), and it says what its things are.
                Only the test build of the Mini obeys (python3 mini/mini.py build --bench).
    App         HID-Fi Companion's own service without its window (examples/hw_app), in a folder of its own: a computer.
                What a person clicks is sent as the window sends it; what the window would show is `view`.
    speech      the voice of this computer (macOS `say`), as sound, never through the speaker.

Nothing here touches the person's own Companion, its pairings or its files."""
import fcntl
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

from support import paths

APP = paths.REPO / "companion" / "target" / "debug" / "examples" / "hw_app"
MODEL = Path.home() / "Library/Application Support/HID-Fi Companion/models/ggml-base.en.bin"
RATE, PIECE = 16000, 320                  # 20 ms
WAKE = "Hi, E S P."


def until(what, ask, seconds, every=0.05):
    """Waits for `ask` to be true, and gives what it gave. Says what was waited for, and how long."""
    end, got = time.time() + seconds, None
    while time.time() < end:
        got = ask()
        if got:
            return got
        time.sleep(every)
    raise AssertionError(f"{what}: not within {seconds} s (last: {str(got)[:200]})")


def speech(text, voice):
    import numpy as np
    with tempfile.TemporaryDirectory() as d:
        f = Path(d, "a.wav")
        subprocess.run(["say", "-v", voice, "--file-format=WAVE", "--data-format=LEI16@16000", "-o", str(f), text], check=True)
        b = f.read_bytes()
    at = b.index(b"data") + 8
    x = np.frombuffer(b[at:at + (len(b) - at) // 2 * 2], np.int16).astype(np.float32)
    loud = np.nonzero(np.abs(x) > .02 * np.abs(x).max())[0]
    return x[loud[0]:loud[-1] + 1] * 9000 / np.abs(x).max()


class MiniCable:
    """One thread reads: a JSON line is an answer, a dot is 20 ms of sound taken."""

    def __init__(self, port):
        import termios
        import tty
        self.port, self.said, self.dots = port, [], 0
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        for line in (termios.TIOCM_RTS, termios.TIOCM_DTR):        # RTS first: the other way round restarts the chip
            fcntl.ioctl(self.fd, termios.TIOCMBIC, struct.pack("i", line))
        tty.setraw(self.fd, termios.TCSANOW)
        a = termios.tcgetattr(self.fd)
        a[2] = a[2] & ~termios.HUPCL | termios.CLOCAL | termios.CREAD
        termios.tcsetattr(self.fd, termios.TCSANOW, a)
        self.lock, self.open = threading.Lock(), True
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def close(self):
        self.open = False
        self.reader.join(2)
        os.close(self.fd)

    def _read(self):
        b = b""
        while self.open:
            try:
                b += os.read(self.fd, 65536)
            except BlockingIOError:
                time.sleep(.001)
                continue
            except OSError:
                return
            while b:
                if b[:1] == b".":
                    self.dots += 1
                    b = b[1:]
                elif b[:1] == b"{":
                    if b"\n" not in b:
                        break
                    line, b = b.split(b"\n", 1)
                    try:
                        self.said.append(json.loads(line))
                    except ValueError:
                        pass
                else:
                    b = b[1:]

    def _write(self, data):
        m = memoryview(data)
        with self.lock:
            while m:
                try:
                    m = m[os.write(self.fd, m):]
                except BlockingIOError:
                    time.sleep(.0005)

    def do(self, order, answer=None, seconds=8):
        n, key = len(self.said), answer or order.split()[0]
        self._write(f"\n{order}\n".encode())
        got = until(f"the Mini answers {order!r}", lambda: next((j for j in self.said[n:] if key in j or "error" in j), None), seconds, .002)
        assert "error" not in got, f"the Mini does not know {order!r}: is it the test build?"
        return got

    def things(self):
        """What each of its things is now, asked of the thing itself."""
        return self.do("home", "is")["is"]

    def hears(self, *parts):
        """These sounds, one after the other in real time: seconds of quiet, or speech(). Returns when all of it was taken."""
        import numpy as np
        x = np.concatenate([np.zeros(int(RATE * p)) if isinstance(p, (int, float)) else p for p in parts])
        x = np.pad(x, (0, -len(x) % PIECE))
        x = np.clip(x + np.random.default_rng(1).normal(0, 25, len(x)), -32768, 32767).astype("<i2")       # the hum of a quiet room
        n, b, first = len(x) // PIECE, x.tobytes(), self.dots
        self._write(f"\nsay {n}\n".encode())
        sent, end = 0, time.time() + n * .02 + 12
        while sent < n:
            assert time.time() < end, f"the Mini took only {self.dots - first} of {n} pieces of sound"
            if sent - (self.dots - first) < 7:
                self._write(b[sent * 2 * PIECE:(sent + 1) * 2 * PIECE])
                sent += 1
            else:
                time.sleep(.001)
        until("the last piece of sound", lambda: self.dots - first >= n, 5, .005)


class App:
    def __init__(self, board_mac, cables=True, ai=True):
        self.folder = Path(tempfile.mkdtemp(prefix="hidfi-hw-"))
        (self.folder / "models").mkdir()
        (self.folder / "models" / MODEL.name).symlink_to(MODEL)
        self.ai_log, self.id, self.view, self.process = self.folder / "ai.log", None, {}, None
        self.env = {**os.environ, "HIDFI_ONLY_BOARD": board_mac, "HIDFI_HW_MINIS": "1", "RUST_LOG": "info"}
        if not cables:
            self.env["HIDFI_HW_NO_CABLES"] = "1"
        if ai:      # a stand-in for Claude Code: notes that it was started and what it was told, and goes on until it is ended
            (self.folder / "bin").mkdir()
            f = self.folder / "bin" / "claude"
            f.write_text(f"#!/bin/sh\necho start $$ >> {self.ai_log}\nexec cat >> {self.ai_log}\n", encoding="utf-8")
            f.chmod(0o755)
            self.env["PATH"] = f"{f.parent}:{os.environ['PATH']}"
        self.start()

    def start(self):
        self.view = {}
        self.log = open(self.folder.with_suffix(".log"), "a", encoding="utf-8")       # beside its folder: the test looks into both
        p = self.process = subprocess.Popen([str(APP), str(self.folder)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log,
                                            text=True, env=self.env)

        def read():
            for line in p.stdout:
                self.view = json.loads(line)
        threading.Thread(target=read, daemon=True).start()

    def kill(self):
        self.process.kill()
        self.process.wait()

    def quit(self):
        try:
            self.process.stdin.write("quit\n")
            self.process.stdin.flush()
            self.process.wait(5)
        except (OSError, subprocess.TimeoutExpired):
            self.kill()

    def throw_away(self):
        self.quit()
        self.log.close()
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.with_suffix(".log").unlink(missing_ok=True)

    def click(self, op, **what):
        """As the window's page says it."""
        self.process.stdin.write("mini:" + json.dumps({"op": op, **what}, separators=(",", ":")) + "\n")
        self.process.stdin.flush()

    @property
    def minis(self):
        return self.view.get("minis") or {}

    @property
    def nodes(self):
        return (self.minis.get("list") or {}).get("nodes") or []

    @property
    def cores(self):
        return [c["mac"].upper() for c in (self.minis.get("list") or {}).get("cores") or []]

    def there(self, node):
        return next((x for x in self.minis.get("there") or [] if x["node"] == node), {})

    def cable(self, mac):
        return next((c for c in self.minis.get("cables") or [] if c["mac"] == mac), {})

    def ais(self):
        """The process ids of the stand-in AIs that were started."""
        t = self.ai_log.read_text(encoding="utf-8") if self.ai_log.exists() else ""
        return [int(line.split()[1]) for line in t.splitlines() if line.startswith("start ")]

    def pair(self, board):
        until("the app asks to pair", lambda: "WaitingForApproval" in self.view.get("session", ""), 40)
        self.id = json.loads((self.folder / "state.json").read_text(encoding="utf-8"))["id"]
        r = board.cmd({"cmd": "companion_pair", "id": self.id}, "companion_pair")
        assert r.get("state") == "confirm", r
        s = until("the app shows its code", lambda: "ShowCode" in self.view.get("session", "") and self.view["session"], 20)
        r = board.cmd({"cmd": "companion_pair", "id": self.id, "code": s.split('"')[1].replace(" ", "")}, "companion_pair")
        assert r.get("state") == "paired", r


def build_app():
    subprocess.run(["cargo", "build", "-q", "-p", "hidfi-companion", "--example", "hw_app"], cwd=paths.REPO / "companion", check=True)


def why_not(port):
    """What is missing for these tests on this computer, or None."""
    if sys.platform != "darwin":
        return "the voice of these tests is macOS's"
    if not port:
        return "needs a Mini with the test build on this computer: --mini-port (python3 mini/mini.py build --bench, then flash)"
    if not MODEL.is_file():
        return "HID-Fi Companion's speech model is not on this computer yet: start the app once"
    return None
