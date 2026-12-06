"""The board's keyboard aimed at one window, and only that window.

    w = Guarded(pid, window)
    w.type("hello", enter=False)
    w.press("GUI+SHIFT+/")

Every send first proves the window is in front (window server + accessibility, both live);
typing is watched every 15 ms and stopped (`type_stop`) the moment anything else comes
forward. Same rule as term.py, for any app.
"""
import threading
import time

import mac_ax
from broker import Client


class FocusLost(Exception):
    pass


class Guarded:
    def __init__(self, pid, window, board=None):
        self.pid, self.window = pid, window
        self.board = board or Client()

    def in_front(self):
        return mac_ax.front_pid() == self.pid and mac_ax.same(mac_ax.focused_window(self.pid), self.window)

    def ensure_front(self):
        if not self.in_front() and not mac_ax.activate(self.pid, self.window):
            raise FocusLost("could not bring the target window to the front")

    def ensure_app_front(self):
        """For the app's own popups (Help search, an open menu): the app must be in front,
        but its focused window is the popup, so raising our window would close it."""
        if mac_ax.front_pid() != self.pid:
            raise FocusLost("the target app is no longer in front")

    def press(self, keys, popup=False):
        self.ensure_app_front() if popup else self.ensure_front()
        r = self.board({"cmd": "press", "keys": keys})
        if r.get("status") != "ok":
            raise RuntimeError(f"board refused {keys}: {r.get('message')}")
        return r

    def type(self, text, enter=False, timeout=60, popup=False):
        self.ensure_app_front() if popup else self.ensure_front()
        t0 = self.board({"broker": "now"})["t"]
        r = self.board({"cmd": "type", "text": text, "enter": enter})
        if r.get("status") != "ok":
            raise RuntimeError(f"board refused to type: {r.get('message') or r.get('error')}")
        lost, done = threading.Event(), threading.Event()
        wb = Client()

        def watch():
            # the app's own popups (Help search, a menu) belong to the same pid: allowed
            while not done.is_set():
                if mac_ax.front_pid() not in (self.pid, None):
                    wb({"cmd": "type_stop"})
                    lost.set()
                    return
                time.sleep(0.015)
        th = threading.Thread(target=watch, daemon=True)
        th.start()
        ev = self.board({"broker": "wait_event", "name": "type_done", "since": t0, "timeout": timeout})
        done.set()
        th.join(1)
        wb.close()
        if lost.is_set():
            raise FocusLost("another app came to the front while typing; typing was stopped")
        return ev
