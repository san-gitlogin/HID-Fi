"""What HID-Fi types for somebody is exact, and as fast, while others use it, pages are opened, and it looks for updates over a secure connection
(D-88). A password, a command or a message does not wait for a quiet moment. Typed into the guarded test page only."""
import json
import os
import struct
import threading
import time

import pytest

from support.board import lan_url
from support.latency_probe import Ws, pct

pytestmark = [pytest.mark.e2e, pytest.mark.board, pytest.mark.slow]
TEXT = ("sudo ls -la /var/log | grep \"error\" && echo 'Pa$$w0rd!' ; " * 7)[:400]


def rate(ev):
    ts = [e["ts"] for e in ev if e.get("k") == "input"]
    return (len(ts) - 1) / ((ts[-1] - ts[0]) / 1000)


def test_typing_is_exact_while_everything_else_goes_on(board, sink, perf, request):
    pin, url = os.environ.get("HIDFI_PIN", ""), lan_url(request.config.getoption("--board-url"), board)
    if not url or not pin:
        pytest.skip("needs HIDFI_PIN and --board-url ws://<board-ip>:81")
    ip = url.split("//")[1].split(":")[0]
    sink.set_mode("text")

    def typed():
        sink.clear()
        sink.assert_focused()
        board.cmd({"cmd": "type", "text": TEXT}, "typed", timeout=180)
        got, ev = sink.settle()
        assert got == TEXT, f"{sum(a != b for a, b in zip(got, TEXT))} wrong, {len(got)} of {len(TEXT)}"
        return rate(ev)

    quiet = [typed() for _ in range(2)]
    over, pages, wrong, lat = threading.Event(), [], [], []

    def visitors():
        import urllib.request
        while not over.is_set():
            try:
                with urllib.request.urlopen(urllib.request.Request(f"http://{ip}/", headers={"Accept-Encoding": "gzip"}), timeout=20) as f:
                    pages.append(len(f.read()))
            except OSError as e:
                wrong.append(str(e)[:80])
            over.wait(1)

    def hand():
        ws, i = Ws(f"ws://{ip}:81", pin), 0
        try:
            while not over.is_set():
                ws.c.send_binary(struct.pack("<Bhhbb", 1, 1 if i % 2 == 0 else -1, 0, 0, 0))
                if i % 3 == 0:
                    lat.append(ws.ping())
                i += 1
                time.sleep(1 / 60)
        except Exception as e:      # noqa: BLE001
            wrong.append(f"{type(e).__name__}: {e}")
        finally:
            ws.close()

    others = [threading.Thread(target=f, daemon=True) for f in (visitors, hand, hand)]
    for t in others:
        t.start()
    busy, looks = [], 0
    try:
        for _ in range(4):
            if board.status()["ota_step"] == "idle":
                looks += board.cmd({"cmd": "ota_check"}, "ota_check")["status"] == "ok"
            busy.append(typed())
    finally:
        over.set()
        for t in others:
            t.join(25)
    st = board.status()
    detail = {"quiet": quiet, "busy": busy, "looks": looks, "pages": len(pages), "ping_p50": pct(lat, 50), "ping_p95": pct(lat, 95), "floor": st["heap_floor"]}
    print("\n  " + json.dumps(detail))
    assert looks and pages and len(set(pages)) == 1 and not wrong, (looks, set(pages), wrong[:3])
    assert st["heap_floor"] >= 40000, detail
    perf.check("typing_kept_under_load", 100 * min(busy) / max(quiet), "%", 75, lower_is_better=False, detail=detail, baseline=False)
