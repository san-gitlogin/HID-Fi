"""Closed-loop pointing: move with the board's absolute pointer, read where the cursor really
went, correct, then press. The AI names an element (#7) or a point; it never guesses pixels.

Calibration is measured, never assumed: the board's 0..32767 is mapped to screen points by
sending known positions and reading the cursor back (macOS maps one display exactly; several
displays, scaling or another OS may not, which is why every click checks again).
"""
import time

import Quartz

from broker import Client

FULL = 32767


def cursor():
    p = Quartz.CGEventGetLocation(Quartz.CGEventCreate(None))
    return p.x, p.y


class Aim:
    def __init__(self, board=None):
        self.board = board or Client()
        self.map = None            # (ax, bx, ay, by): point = a * board + b, per axis

    def calibrate(self):
        """Two known positions per axis, read back; a straight line through them."""
        pts = []
        for bx, by in ((4096, 4096), (28672, 28672)):
            self.board({"cmd": "mouse_abs", "x": bx, "y": by})
            time.sleep(0.08)
            pts.append(((bx, by), cursor()))
        (b0, c0), (b1, c1) = pts
        ax = (c1[0] - c0[0]) / (b1[0] - b0[0])
        ay = (c1[1] - c0[1]) / (b1[1] - b0[1])
        self.map = (ax, c0[0] - ax * b0[0], ay, c0[1] - ay * b0[1])
        return self.map

    def to_board(self, x, y):
        ax, bx, ay, by = self.map or self.calibrate()
        return (max(0, min(FULL, round((x - bx) / ax))), max(0, min(FULL, round((y - by) / ay))))

    def move(self, x, y, tolerance=2.0, tries=3):
        """Absolute move to a screen point, verified; returns (landed_x, landed_y, tries_used)."""
        for i in range(1, tries + 1):
            bx, by = self.to_board(x, y)
            self.board({"cmd": "mouse_abs", "x": bx, "y": by})
            time.sleep(0.05)
            cx, cy = cursor()
            if abs(cx - x) <= tolerance and abs(cy - y) <= tolerance:
                return cx, cy, i
            self.map = None           # the map was wrong (a display changed?): measure again
        return cx, cy, tries

    def click(self, x, y, button="left", count=1, tolerance=2.0):
        cx, cy, tries = self.move(x, y, tolerance)
        if abs(cx - x) > tolerance or abs(cy - y) > tolerance:
            return {"ok": False, "why": f"cursor reached ({cx:.0f},{cy:.0f}), not ({x:.0f},{y:.0f})"}
        r = self.board({"cmd": "mouse_click", "button": button, "count": count})
        return {"ok": r.get("status") == "ok", "at": (round(cx), round(cy)), "tries": tries}
