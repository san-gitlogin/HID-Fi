"""A terminal of the AI's own, driven by the board's real keyboard, read back as text.

    t = Term.attach("iTerm2")          # the window this agent opened
    r = t.run("sw_vers")               # {"done", "out", "exit", "ms", ...}

Safety: the board types only while the guard sees that exact window in front. A
watcher checks every 15 ms while the board types and stops the typing (`type_stop`)
the moment anything else takes the front, then reports it - so keys never land in
another app, or in another window of the same app.
"""
import threading
import time

import mac_ax
import shell
from broker import Client


class FocusLost(Exception):
    pass


class Term:
    # Commands are always typed, never pasted (2026-12-06): a paste checks the focus once and then
    # one keystroke delivers the whole text to whatever is in front a moment later, and the old
    # clipboard came back before a slow app read it - text meant for this terminal ended up as a
    # Google search in the owner's browser. Typing is watched every 15 ms and stopped on any change.
    PASTE_OVER = 10**9

    def __init__(self, pid, window, flavour="posix", board=None):
        self.pid, self.window, self.flavour = pid, window, flavour
        self.session, self.n = None, 0
        self.board = board or Client()
        areas = mac_ax.find_all(window, "AXTextArea")
        if not areas:
            raise RuntimeError("that window has no text area to read")
        self.area = areas[0]

    @classmethod
    def attach(cls, app_name, **kw):
        app = mac_ax.app_named(app_name)
        if app is None:
            raise RuntimeError(f"{app_name} is not running")
        pid = app.processIdentifier()
        wins = mac_ax.windows(pid)
        if len(wins) != 1:
            raise RuntimeError(f"{app_name} has {len(wins)} windows; the agent's terminal must be the only one")
        return cls(pid, wins[0], **kw)

    # ---- the guard ----------------------------------------------------------
    def in_front(self):
        return mac_ax.front_pid() == self.pid and mac_ax.same(mac_ax.focused_window(self.pid), self.window)

    def ensure_front(self, settle=0.3):
        """The agent's terminal in front, and staying there for `settle` seconds: an app opened by the
        last command can take the front a moment later, after a one-off check said all was well."""
        for _ in range(3):
            if not self.in_front() and not mac_ax.activate(self.pid, self.window):
                continue
            end = time.monotonic() + settle
            while time.monotonic() < end and self.in_front():
                time.sleep(0.03)
            if self.in_front():
                return
        raise FocusLost("could not keep the agent's terminal in front (another app keeps taking it)")

    def _type_guarded(self, text, enter=True, timeout=120):
        self.ensure_front()
        t0 = self.board({"broker": "now"})["t"]
        r = self.board({"cmd": "type", "text": text, "enter": enter})
        if r.get("status") != "ok":
            raise RuntimeError(f"board refused to type: {r.get('message') or r.get('error')}")
        lost = threading.Event()
        done = threading.Event()
        watcher_board = Client()                 # its own connection: the main one waits on events

        def watch():
            while not done.is_set():
                if not self.in_front():
                    watcher_board({"cmd": "type_stop"})
                    lost.set()
                    return
                time.sleep(0.015)
        w = threading.Thread(target=watch, daemon=True)
        w.start()
        ev = self.board({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": timeout})
        done.set()
        w.join(1)
        watcher_board.close()
        if lost.is_set():
            raise FocusLost("something else came to the front while typing; typing was stopped")
        if ev.get("status") != "ok":
            raise RuntimeError("the board never said it finished typing")
        return ev["event"], r

    # ---- pasting: the clipboard carries the text, the board presses paste ----
    def _paste_guarded(self, text, enter=True):
        import AppKit
        pb = AppKit.NSPasteboard.generalPasteboard()
        saved = pb.stringForType_(AppKit.NSPasteboardTypeString)
        pb.clearContents()
        pb.setString_forType_(text, AppKit.NSPasteboardTypeString)
        try:
            self.ensure_front()
            r = self.board({"cmd": "do", "a": "paste"})
            if r.get("status") != "ok":
                raise RuntimeError(f"board refused paste: {r.get('message')}")
            time.sleep(0.15)                       # let the app take the clipboard before it changes back
            if not self.in_front():
                raise FocusLost("something else came to the front while pasting")
            if enter:
                self.board({"cmd": "press", "keys": "ENTER"})
        finally:
            pb.clearContents()
            if saved is not None:
                pb.setString_forType_(saved, AppKit.NSPasteboardTypeString)
        return {"skipped": 0}, {"cps": "paste"}

    def _send(self, line):
        if len(line) > self.PASTE_OVER and "\n" not in line:
            return self._paste_guarded(line)
        return self._type_guarded(line)

    # ---- running a command --------------------------------------------------
    def start_session(self):
        """Type the zsh hooks once and prove them with a test command; if they did not take (garbled,
        another shell), stay in wrapped mode, which needs nothing installed."""
        session = shell.token()
        self._send(shell.hooks(session))
        time.sleep(0.3)
        self.session, self.n = session, 0
        r = self._run_hooked("echo hfready", timeout=5, poll=0.01)
        if not (r["done"] and r["out"].strip().endswith("hfready")):
            self.session = None
            self.board({"cmd": "press", "keys": "CTRL+C"})

    def run(self, command, timeout=30.0, poll=0.01):
        if self.session:
            return self._run_hooked(command, timeout, poll)
        return self._run_wrapped(command, timeout, poll)

    def _run_hooked(self, command, timeout, poll):
        t_start = time.monotonic()
        ev, r = self._send(command)
        t_typed = time.monotonic()
        end = t_typed + timeout
        done, out, code, n = False, "", None, None
        while time.monotonic() < end:
            done, out, code, n = shell.parse_hooked(shell.clean(mac_ax.text_value(self.area)), self.session, self.n)
            if done:
                break
            time.sleep(poll)
        stopped = False
        if not done and n:
            # Over the time limit: stop it as a person would (Ctrl+C), so the terminal is free
            # for the next command, and report what it printed. zsh's precmd then prints the
            # end marker with status 130.
            self.ensure_front()
            self.board({"cmd": "press", "keys": "CTRL+C"})
            stopped = True
            end2 = time.monotonic() + 3
            while time.monotonic() < end2:
                done, out, code, n = shell.parse_hooked(shell.clean(mac_ax.text_value(self.area)), self.session, self.n)
                if done:
                    break
                time.sleep(poll)
        if n:
            self.n = n
        t_end = time.monotonic()
        return {"done": done, "out": out, "exit": code, "stopped": stopped, "typed": len(command), "skipped": ev.get("skipped", 0),
                "type_ms": round((t_typed - t_start) * 1000), "run_ms": round((t_end - t_typed) * 1000),
                "cps": r.get("cps")}

    def _run_wrapped(self, command, timeout=30.0, poll=0.01):
        tok = shell.token()
        line = shell.wrap(command, tok, self.flavour)
        t_start = time.monotonic()
        ev, r = self._send(line)
        t_typed = time.monotonic()
        end = t_typed + timeout
        done, out, code = False, "", None
        while time.monotonic() < end:
            done, out, code = shell.parse(shell.clean(mac_ax.text_value(self.area)), tok)
            if done:
                break
            time.sleep(poll)
        t_end = time.monotonic()
        return {"done": done, "out": out, "exit": code, "typed": len(line), "skipped": ev.get("skipped", 0),
                "type_ms": round((t_typed - t_start) * 1000), "run_ms": round((t_end - t_typed) * 1000),
                "cps": r.get("cps")}
