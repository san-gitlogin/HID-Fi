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

from support import paths, spoken

APP = paths.REPO / "companion" / "target" / "debug" / "examples" / "hw_app"
MODEL = Path.home() / "Library/Application Support/HID-Fi Companion/models/ggml-base.en.bin"
RATE, PIECE = 16000, 320                  # 20 ms
WAKE = "Hi, E S P."
TEST_NAME = "HID-Fi hardware test"         # how the app calls itself (examples/hw_app)
LIGHT, BEDROOM_LIGHT, FAN, DOOR, PUMP, SIGN, MIC = 0, 1, 2, 5, 6, 8, 9      # the things of the Mini's test build (mini_things.h)
NOTHING, WORKING, DONE, NOT_POSSIBLE, ASKS = range(5)                      # its light's language (sign.h)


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
        spoken.say("-v", voice, "--file-format=WAVE", "--data-format=LEI16@16000", "-o", f, text)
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
        """Twice does no harm: a test that broke off after closing it is cleaned up like any other."""
        if self.open:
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

    def shows(self):
        """What its light says now: "done" and "working" end by themselves, the order for them stays what it was."""
        return self.do("home", "is")["shows"]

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


def alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


class App:
    def __init__(self, board_mac, cables=True, ai=True, program=APP, home=None):
        self.program = program
        self.folder = Path(tempfile.mkdtemp(prefix="hidfi-hw-"))
        (self.folder / "models").mkdir()
        (self.folder / "models" / MODEL.name).symlink_to(MODEL)
        if home:                      # a home that is there already
            home(self.folder / "home.key")
            shutil.copy(self.folder / "home.key", self.folder / "home.before.key")
        self.ai_log, self.id, self.view, self.process = self.folder / "ai.log", None, {}, None
        self.env = {**os.environ, "HIDFI_ONLY_BOARD": board_mac, "HIDFI_HW_MINIS": "1", "RUST_LOG": "info"}
        if not cables:
            self.env["HIDFI_HW_NO_CABLES"] = "1"
        if ai:      # a stand-in for Claude Code: notes that it was started and what it was told, and goes on until it is ended
            (self.folder / "bin").mkdir()
            f = self.folder / "bin" / "claude"
            if ai is True:
                f.write_text(f"#!/bin/sh\necho start $$ >> {self.ai_log}\nexec cat >> {self.ai_log}\n", encoding="utf-8")
            else:   # or one that does what this plan says for a request, with the real hands (scripted_ai.py)
                shutil.copy(paths.TESTS / "support" / "scripted_ai.py", f)
                f.with_suffix(".json").write_text(json.dumps(ai), encoding="utf-8")
            f.chmod(0o755)
            self.env["PATH"] = f"{f.parent}:{os.environ['PATH']}"
        self.start()

    def start(self):
        self.view = {}
        self.log = open(self.folder.with_suffix(".log"), "a", encoding="utf-8")       # beside its folder: the test looks into both
        p = self.process = subprocess.Popen([str(self.program), str(self.folder)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log,
                                            text=True, env=self.env)

        def read():
            for line in p.stdout:
                self.view = json.loads(line)
        threading.Thread(target=read, daemon=True).start()

    def kill(self):
        self.process.kill()
        try:
            self.process.wait(30)
        except subprocess.TimeoutExpired:       # 20 minutes of a run, 2027-01-01
            raise AssertionError("the killed app does not end: macOS still waits for a chip on a cable to take what was sent to it. "
                                 "Take the Mini that answers nothing off its cable") from None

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

    def told(self):
        """What the AI of a plan was told, a line for each request."""
        f = self.folder / "bin" / "claude.told"
        return f.read_text(encoding="utf-8").splitlines() if f.exists() else []

    def pair(self, board):
        until("the app asks to pair", lambda: "WaitingForApproval" in self.view.get("session", ""), 40)
        self.id = json.loads((self.folder / "state.json").read_text(encoding="utf-8"))["id"]
        r = board.cmd({"cmd": "companion_pair", "id": self.id}, "companion_pair")
        assert r.get("state") == "confirm", r
        s = until("the app shows its code", lambda: "ShowCode" in self.view.get("session", "") and self.view["session"], 20)
        r = board.cmd({"cmd": "companion_pair", "id": self.id, "code": s.split('"')[1].replace(" ", "")}, "companion_pair")
        assert r.get("state") == "paired", r


class Home:
    """The HID-Fi, a Mini and a computer, all of one home."""

    def __init__(self, board, port):
        import serial.tools.list_ports as lp
        self.board, self.port, self.apps, self.cable = board, port, [], None
        self.mac = next(p.serial_number.replace(":", "").upper() for p in lp.comports() if p.device == port)
        self.board_mac = board.status()["mac"].replace(":", "").upper()

    def core(self, **o):
        cmd = {"cmd": "mini_status", **o}
        return self.board.cmd(cmd, cmd["cmd"])

    def listed(self):
        return self.core(cmd="mini_list")["nodes"]

    def computer(self, **k):
        a = App(self.board_mac, **k)
        self.apps.append(a)
        a.pair(self.board)
        return a

    def begin(self, app=None, ai=True):
        program = app or build_app()
        for c in self.board.cmd({"cmd": "companion_list"}, "companion_list").get("paired", []):       # of a run that was cut off
            if c["name"] == TEST_NAME and not c.get("online"):
                self.board.cmd({"cmd": "companion_unpair", "id": c["id"]}, "companion_unpair")
        self.app = self.computer(program=program, ai=ai)
        self.join()
        self.add(self.mac, "Hall Mini", "Hall")
        self.node = self.listed()[0]["node"]
        self.cable = MiniCable(self.port)
        self.cable.do("keen 0.42")
        return self

    def join(self):
        until("the HID-Fi is offered for the Minis", lambda: any(b["mac"] == self.board_mac for b in self.app.minis["boards"]), 30)
        self.app.click("join", mac=self.board_mac, yes=False)
        until("the HID-Fi is in the home, over WiFi", lambda: self.board_mac in self.app.cores, 25)

    def add(self, mac, name, room):
        n = self.core()["there"]
        until("the Mini is seen on its cable", lambda: self.app.cable(mac).get("is") not in (None, "Asking"), 15)
        if self.app.cable(mac)["is"] == "Others":
            self.app.click("setup", mac=mac, name=name, room=room, yes=False)
            until("without a yes it is not taken from another home", lambda: "another home" in str(self.app.cable(mac)["note"]), 15)
        self.app.click("setup", mac=mac, name=name, room=room, yes=True)
        until("the Mini is in the home", lambda: self.app.cable(mac)["is"].startswith("Ours") and not self.app.cable(mac)["busy"], 20)
        until("the HID-Fi hears it over the air", lambda: self.core()["there"] == n + 1, 30)
        until("and has written it down", lambda: not self.core()["unsaved"], 15)

    def end(self):
        if self.cable:
            self.cable.close()
        ids = [a.id for a in self.apps if a.id]
        for a in self.apps:
            a.throw_away()
        left = self.board.cmd({"cmd": "mini_leave"}, "mini_leave")
        for i in ids:
            self.board.cmd({"cmd": "companion_unpair", "id": i}, "companion_unpair")
        assert left["home"] is False

    def says(self, text, voice="Samantha", after=1.0):
        """Somebody says it to the Mini. -> its things afterwards"""
        n = self.core()["errands"]
        self.cable.hears(.4, speech(WAKE, voice), .15, speech(text, voice), after)
        until(f"something became of {text!r}", lambda: self.core()["errands"] > n, 9)
        time.sleep(.5)
        return self.cable.things()

    def sign(self, want, seconds):
        until(f"the Mini's light says {want}", lambda: self.cable.things()[SIGN] == want, seconds, .2)


def build_app(carries=None):
    """The app for these tests; `carries`: a packed program of the Mini (mini/mini.py pack) that it brings along. -> the program"""
    env = {k: v for k, v in os.environ.items() if k != "HIDFI_MINI_DIR"}
    if carries:
        env["HIDFI_MINI_DIR"] = str(carries)
    subprocess.run(["cargo", "build", "-q", "-p", "hidfi-companion", "--example", "hw_app"], cwd=paths.REPO / "companion", check=True, env=env)
    if not carries:
        return APP
    kept = paths.CACHE / "mini" / f"hw_app-{Path(carries).name}"
    shutil.copy(APP, kept)
    return kept


def full_house(file):
    """A home with 47 Minis and 188 things, made by the same rules (full_house.cpp). Nobody has these keys."""
    sys.path.insert(0, str(paths.REPO / "mini" / "sim"))
    import simulate as sim
    inc, lib = sim.openssl()
    made = paths.CACHE / "full_house"
    made.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([sim.compiler(), "-std=c++17", "-O1", "-Wno-deprecated-declarations", *inc, f"-I{sim.RULES}",
                    str(paths.TESTS / "support" / "full_house.cpp"), *lib, "-o", str(made)], check=True)
    subprocess.run([str(made), str(file)], check=True, stdout=subprocess.DEVNULL)
    file.chmod(0o600)


def why_not(port):
    """What is missing for these tests on this computer, or None."""
    if sys.platform != "darwin":
        return "the voice of these tests is macOS's"
    if not port:
        return "needs a Mini with the test build on this computer: --mini-port (python3 mini/mini.py build --bench, then flash)"
    if not MODEL.is_file():
        return "HID-Fi Companion's speech model is not on this computer yet: start the app once"
    return None
