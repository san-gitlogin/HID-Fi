"""A HID-Fi's hardest day, all of it at the same time: three people on its pointer and keys, three screens watched, dashboards opened again and
again, people speaking to two Minis, and a look for updates over a secure connection. Until 2027-01-01 each of these had a test of its own, and
none had them together: 22 KB of the inner memory were left, and nobody knew (D-88).

What it sends does nothing to this computer: pointer frames that cancel out, and Shift. The home, the pairing and the sentences are the test's own.

  HIDFI_PIN=... python3 tests/run.py --tier board --board --port ... --mini-port ... --second-mini-port ... -k everything_at_once
"""
import json
import os
import statistics
import struct
import threading
import time
import urllib.request

import pytest

from support import mini_bench as mb
from support import paths
from support.latency_probe import Ws, pct
from support.mini_bench import until

pytestmark = [pytest.mark.board, pytest.mark.slow]
SECONDS = float(os.environ.get("HIDFI_EACH", "45"))           # each step of it
OUT = paths.REPORTS / "everything_at_once.json"
WATCH = """(()=>{window.__t=[];const v=document.getElementById('scrVideo');const f=n=>{__t.push(n);v.requestVideoFrameCallback(f)};v.requestVideoFrameCallback(f)})()"""
SEEN = """(()=>{const t=__t;__t=[];if(t.length<2)return [0,1e9];let g=0;for(let i=1;i<t.length;i++)g=Math.max(g,t[i]-t[i-1]);return [(t.length-1)/((t[t.length-1]-t[0])/1000),g]})()"""


class Hand(threading.Thread):
    """Somebody at the trackpad and the keys: 60 frames a second, Shift five times a second, and how long HID-Fi takes to answer meanwhile."""

    def __init__(self, ip, pin):
        super().__init__(daemon=True)
        self.ws, self.lat, self.frames, self.wrong, self.over = Ws(f"ws://{ip}:81", pin), [], 0, None, threading.Event()

    def run(self):
        i = 0
        try:
            while not self.over.is_set():
                t = time.perf_counter()
                self.ws.c.send_binary(struct.pack("<Bhhbb", 1, 2 if i % 2 == 0 else -2, 0, 0, 0))
                if i % 12 == 0:
                    self.ws.c.send_binary(bytes([7, 1]) + b"shift")
                    self.ws.c.send_binary(bytes([7, 0]) + b"shift")
                if i % 3 == 0:
                    self.lat.append((time.time(), self.ws.ping()))
                self.frames, i = self.frames + 1, i + 1
                time.sleep(max(0, 1 / 60 - (time.perf_counter() - t)))
        except Exception as e:      # noqa: BLE001 - whatever it was, this person was thrown out
            self.wrong = f"{type(e).__name__}: {e}"
        finally:
            try:
                self.ws.c.send_binary(bytes([7, 0]) + b"shift")
                self.ws.close()
            except Exception:       # noqa: BLE001
                pass


class Visitors(threading.Thread):
    """People who open the dashboard anew: the whole page, never from their own memory, and the state of things beside it."""

    def __init__(self, ip):
        super().__init__(daemon=True)
        self.ip, self.took, self.bad, self.over = ip, [], [], threading.Event()

    def get(self, path):
        r = urllib.request.Request(f"http://{self.ip}{path}", headers={"Accept-Encoding": "gzip"})
        with urllib.request.urlopen(r, timeout=20) as f:
            return f.read()

    def run(self):
        whole = None
        while not self.over.is_set():
            t = time.time()
            try:
                n = len(self.get("/"))
                whole = whole or n
                if n != whole:
                    self.bad.append(f"{n} of {whole} bytes")
                self.took.append(time.time() - t)
                self.get("/api/status")
            except OSError as e:
                self.bad.append(str(e)[:80])
            self.over.wait(1)


@pytest.fixture(scope="module")
def pin():
    p = os.environ.get("HIDFI_PIN", "")
    if not p:
        pytest.skip("the board has an access PIN: give it in HIDFI_PIN")
    return p


@pytest.fixture(scope="module")
def home(_board_holder, request, pin):
    a, b = request.config.getoption("--mini-port"), request.config.getoption("--second-mini-port")
    why = mb.why_not(a) or (None if b else "needs a second Mini: --second-mini-port")
    if why:
        pytest.skip(why)
    h = mb.Home(_board_holder.get(), a)
    try:
        h.begin()
        two = mb.Home.__new__(mb.Home)
        two.mac = next(p.serial_number.replace(":", "").upper() for p in __import__("serial.tools.list_ports", fromlist=["x"]).comports() if p.device == b)
        h.add(two.mac, "Second Mini", "Attic")
        until("the ear has learnt what is said here", lambda: h.core().get("phrases", 0) > 10, 90)
        # From a start with the home, as every day: when a HID-Fi gets its first home it loads the ear beside WiFi, once (D-88).
        _board_holder.release()
        h.board = _board_holder.get()
        until("the HID-Fi started again", lambda: h.board.status().get("wifi_connected") and h.board.status()["uptime_sec"] < 60, 60)
        until("the home is whole again", lambda: h.core()["there"] == 2 and h.core()["lines"] == 1 and h.core().get("phrases", 0) > 10, 90)
        yield h
    finally:
        h.end()


def viewer(browser, ip, pin, pc, size, errors):
    c = browser.new_context(viewport={"width": size[0], "height": size[1]})
    c.add_init_script(f"try{{sessionStorage.setItem('pin',{json.dumps(pin)});localStorage.setItem('scrpc',{json.dumps(pc)})}}catch(e){{}}")
    p = c.new_page()
    p.on("pageerror", lambda e: errors.append(str(e)[:200]))
    p.goto(f"http://{ip}/#watch")
    p.wait_for_function("typeof SCR!=='undefined'&&SCR.state==='live'&&scrVideo.videoWidth>0", timeout=60000)
    p.evaluate(WATCH)
    return p


def test_everything_at_once(home, pin):
    from playwright.sync_api import sync_playwright
    board, ip = home.board, home.board.status()["wifi_ip"]
    report, errors, began = [], [], board.status()["uptime_sec"]
    page = Visitors(ip)

    def state():
        """As a dashboard asks. Not over the COM cable: 2.5 KB at its speed hold everything up for 0.2 s, and it was that which was measured."""
        return json.loads(page.get("/api/status"))

    light, said = [0], [0, 0]

    def speak():
        """Somebody says it to the first Mini, and the lamp must do it."""
        want = 0 if light[0] else 100
        t = time.time()
        try:
            got = home.says("Turn on the kitchen light." if want else "Turn off the kitchen light.", after=1.0)[mb.LIGHT]
        except AssertionError:
            got = None
        light[0] = want if got == want else light[0]
        said[0] += got == want
        said[1] += 1
        return time.time() - t

    def step(name, hands, pages, visitors, speaking, updates):
        for p in pages:
            p.evaluate(SEEN)
        people, guests = [Hand(ip, pin) for _ in range(hands)], Visitors(ip) if visitors else None
        for x in people + ([guests] if guests else []):
            x.start()
        free, asked, answered, s0, end = [], 0, 0, list(said), time.time() + SECONDS
        try:
            while time.time() < end:
                st = state()
                free.append(st["free_heap"])
                if updates and st["ota_step"] == "idle":
                    answered += asked > answered
                    asked += board.cmd({"cmd": "ota_check"}, "ota_check")["status"] == "ok"
                if speaking:
                    speak()
                else:
                    time.sleep(1)
        finally:
            for x in people + ([guests] if guests else []):
                x.over.set()
            for x in people + ([guests] if guests else []):
                x.join(25)
        st, lat = state(), [v for x in people for _, v in x.lat]
        seen = [p.evaluate(SEEN) for p in pages]
        r = {"step": name, "ping": {k: round(pct(lat, n), 1) for k, n in (("p50", 50), ("p95", 95), ("p99", 99), ("max", 100))}, "pings": len(lat),
             "frames_a_second": round(min(x.frames for x in people) / SECONDS, 1), "lowest_free": min(free), "floor": st["heap_floor"],
             "fps": [round(f, 1) for f, _ in seen], "freeze_ms": [round(g) for _, g in seen], "looks_for_updates": asked,
             "pages": len(guests.took) if guests else 0, "page_s": round(statistics.median(guests.took), 2) if guests and guests.took else None,
             "said": [said[0] - s0[0], said[1] - s0[1]], "thrown_out": [x.wrong for x in people if x.wrong], "bad_pages": guests.bad if guests else [],
             "up": st["uptime_sec"]}
        report.append(r)
        print("\n  " + json.dumps(r), flush=True)

    with sync_playwright() as pw:
        b = pw.chromium.launch(args=["--autoplay-policy=no-user-gesture-required"])
        try:
            step("one person", 1, [], False, False, False)
            step("three people", 3, [], False, False, False)
            pages = [viewer(b, ip, pin, home.app.id, s, errors) for s in ((390, 844), (1280, 800), (1920, 1080))]
            step("and three screens", 3, pages, False, False, False)
            step("and new visitors", 3, pages, True, False, False)
            step("and the Minis", 3, pages, True, True, False)
            step("and a look for updates", 3, pages, True, True, True)
            for p in pages:
                p.context.close()
            step("one person again", 1, [], False, False, False)
        finally:
            b.close()
            OUT.parent.mkdir(parents=True, exist_ok=True)
            OUT.write_text(json.dumps({"firmware": board.status()["firmware"], "steps": report, "errors": errors}, indent=1), encoding="utf-8")
    alone, worst = report[0], report[-2]
    problems = []
    for r in report:
        ping = r["ping"]
        if ping["p50"] > 40 or ping["p95"] > 120:
            problems.append(f"{r['step']}: answers in {ping}")
        if r["thrown_out"] or r["bad_pages"]:
            problems.append(f"{r['step']}: {r['thrown_out']} {r['bad_pages'][:3]}")
        if r["frames_a_second"] < 30:
            problems.append(f"{r['step']}: {r['frames_a_second']} pointer frames a second")
        if r["fps"] and (min(r["fps"]) < 8 or max(r["freeze_ms"]) > 2000):
            problems.append(f"{r['step']}: pictures {r['fps']}, stood still {r['freeze_ms']} ms")
        if r["floor"] < 40000:
            problems.append(f"{r['step']}: {r['floor']} bytes of memory left")
    if any(b["up"] <= a["up"] for a, b in zip(report, report[1:])) or report[0]["up"] < began:
        problems.append("it restarted")
    if worst["looks_for_updates"] < 1:
        problems.append("no look for updates ran: the hardest step was not one")
    if said[0] < 0.8 * said[1]:
        problems.append(f"the Minis did {said[0]} of {said[1]} things")
    if report[-1]["ping"]["p50"] > alone["ping"]["p50"] * 1.5 + 3:
        problems.append(f"afterwards slower than before: {alone['ping']} -> {report[-1]['ping']}")
    if errors:
        problems.append(f"page errors: {errors[:3]}")
    assert not problems, "\n".join(problems)
