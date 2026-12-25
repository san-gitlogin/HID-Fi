"""D-57, the whole way but for the last step: the real dashboard page, the real stream server (the serve example: the same
server.rs and insert.rs the app runs), and what it would put into the window in front - written to a file here, never typed."""
import json
import shutil
import subprocess

import pytest

from support import companion_sim as cs, paths
from support.board_sim import BoardSim
from support.ui import Dashboard

pytestmark = pytest.mark.ui
ROOT = paths.REPO / "companion"


@pytest.fixture(scope="module")
def serve():
    if not shutil.which("cargo"):
        pytest.skip("needs cargo: the Companion's server is built here")
    r = subprocess.run(["cargo", "build", "-q", "-p", "hidfi-stream", "--example", "serve", "--message-format=json"], cwd=ROOT,
                       capture_output=True, text=True, timeout=1500)
    assert r.returncode == 0, r.stderr[-2000:]
    exe = [json.loads(x).get("executable") for x in r.stdout.splitlines() if x.startswith("{")]
    return next(e for e in exe if e)


@pytest.fixture
def computer(serve, tmp_path, monkeypatch):
    import os
    p = subprocess.Popen([serve, "320", "180", "5"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                         text=True, cwd=ROOT, env={**os.environ, "HIDFI_RECIPES": str(tmp_path)})
    yield json.loads(p.stdout.readline()), tmp_path
    p.kill()
    p.wait()


@pytest.fixture
def own_browser(browser):
    """Chromium lets no page of a made-up address (hidfi.test) reach 127.0.0.1; a real dashboard comes from the home network."""
    b = browser.browser_type.launch(args=["--disable-features=LocalNetworkAccessChecks,BlockInsecurePrivateNetworkRequests,PrivateNetworkAccessSendPreflights"])
    yield b
    b.close()


def _open(browser, info):
    """A signed-in dashboard whose board hands out tickets for that server."""
    sim = BoardSim(pin="4826")
    app = cs.FakeApp(sim.comp, name="Work", ip="127.0.0.1")
    with sim.lock:
        app.hello()
        sim.comp.command("companion_pair", {"id": app.id}, "serial")
        app.advance()
        sim.comp.command("companion_pair", {"id": app.id, "code": app.code}, "serial")
        app.beat()
    tickets, real = list(info["tickets"]), sim.comp.command

    def command(c, b, transport):
        if c != "screen_ticket":
            return real(c, b, transport)
        t = tickets.pop(0)
        return {"status": "ok", "reply": "screen_ticket", "id": app.id, "name": "Work", "ip": "127.0.0.1", "port": info["port"], "fp": app.fp,
                "tn": info["tn"], "vn": t["vn"], "ticket": t["ticket"], "for": "screen"}
    sim.comp.command = command
    ui = Dashboard(browser, sim, device="phone", init=["sessionStorage.setItem('pin','4826')"])
    ui.open()
    ui.idle(500)
    ui.tab("Keyboard")
    return ui, sim


def _until(ui, f, what):
    for _ in range(80):
        if f():
            return
        ui.idle(100)
    raise AssertionError((what() if callable(what) else what) + f" | said: {ui.toasts_ever()} | board: {ui.sim.received()[-6:]}")


def test_what_is_sent_on_the_phone_arrives_letter_for_letter(own_browser, computer):
    info, d = computer
    ui, sim = _open(own_browser, info)
    try:
        want = ""
        for text, button in (("தமிழ் ஸ்ரீ, नमस्ते ក្រុម", "#btnType"), ("你好，世界 👨‍👩‍👧", "#btnTypeEnter"), ("مرحبا بالعالم", "#btnType")):
            ui.page.fill("#typeText", text)
            ui.page.click(button)
            want += text + ("\n" if button == "#btnTypeEnter" else "")
            _until(ui, lambda: (d / "typed").exists() and (d / "typed").read_text(encoding="utf8") == want, f"arrived: {(d / 'typed').read_text(encoding='utf8') if (d / 'typed').exists() else None!r}")
            _until(ui, lambda: ui.page.evaluate("INS===null"), "the page still thinks it types")
        assert not any(t for t in ui.toasts_ever() if "typed" in t.lower()), ui.toasts_ever()
        assert not ui.errors
    finally:
        ui.close()


def test_stop_and_not_allowed_reach_the_phone_in_words(own_browser, computer):
    info, d = computer
    ui, _ = _open(own_browser, info)
    try:
        ui.page.fill("#typeText", "ひらがな " * 600)
        ui.page.click("#btnType")
        ui.page.locator("#btnInsStop").click(timeout=5000)
        _until(ui, lambda: any("Stopped." in t for t in ui.toasts_ever()), f"{ui.toasts_ever()}")
        n = len((d / "typed").read_text(encoding="utf8"))
        assert 0 < n < 3000
        (d / "refuse").write_text("", encoding="utf-8")
        ui.page.fill("#typeText", "שלום")
        ui.page.click("#btnType")
        ui.page.wait_for_selector("#sheet.on")
        assert ui.sheet_title() == "Allow it on the computer" and ui.page.input_value("#typeText") == "שלום"
    finally:
        ui.close()
