#!/usr/bin/env python3
"""README screenshots, drawn by the real pages: the Companion's window from the app's own model states
(tests/golden/companion_window_states.tsv) and the dashboard from the board model holding a week of real use
(macros, a saved password, two saved PCs, a name). Phone-sized at 2x, like the others in docs/assets/screens.

    python3 tools/readme_shots.py        # writes docs/assets/screens/01..08, 14..19-*.png

The phone's own screens (the Shortcut, the widget, the Android app) are captured from the device or emulator
and kept as files (20..23); this tool does not redraw them.
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tests" / "ui" / "companion"), str(ROOT / "tests")]   # its conftest first
from conftest import INIT, PAGE, URL, load_states  # noqa: E402  (the window tests' own loader)
from playwright.sync_api import sync_playwright  # noqa: E402

OUT = ROOT / "docs" / "assets" / "screens"
VERSION = next(l.split('"')[1] for l in (ROOT / "companion" / "Cargo.toml").read_text(encoding="utf-8").splitlines()
               if l.startswith("version ="))
W, H = 400, 760


def window(browser, state, then=None, name=""):
    ctx = browser.new_context(viewport={"width": W, "height": H}, device_scale_factor=2, reduced_motion="reduce")
    pg = ctx.new_page()
    html = PAGE.read_text(encoding="utf-8")
    pg.route(URL, lambda r: r.fulfill(status=200, content_type="text/html; charset=utf-8", body=html))
    pg.add_init_script(INIT)
    pg.goto(URL)
    m = load_states()[state]
    m["computer"]["version"] = VERSION                       # the golden file says TEST
    pg.evaluate("m => window.render(m)", m)
    pg.wait_for_timeout(300)
    if then:
        then(pg)
        pg.wait_for_timeout(300)
    pg.screenshot(path=str(OUT / name))
    ctx.close()


def open_factory(pg, tick):
    card = pg.locator(".card", has_text="HID-Fi 09F7C8")
    card.locator("[data-role=more]").click()
    card.get_by_role("button", name="Factory reset…").click()
    if tick:
        pg.locator("#frscrim").get_by_label("I understand everything on this board will be erased").check()


def dashboard(browser):
    from support.board_sim import BoardSim
    from support.ui import Dashboard
    sim = BoardSim(pin="4826")
    ui = Dashboard(browser, sim, device="phone 2x")                    # 2x, like the other screenshots
    ui.page.goto(sim.URL)
    ui.page.wait_for_selector("#sheet.on .pinbox", timeout=8000)
    ui.page.locator("#sheet.on .pinbox").first.click()
    for d in "4826":
        ui.page.keyboard.type(d)
        ui.page.wait_for_timeout(40)
    ui.page.wait_for_function("() => !document.getElementById('sheet').classList.contains('on')", timeout=8000)
    ui.page.evaluate("go('setup');frSheet(null)")
    ui.page.get_by_label("I understand everything on this board will be erased").check()
    ui.page.wait_for_timeout(2800)                                   # the sign-in toast fades first
    ui.page.screenshot(path=str(OUT / "17-factory-reset-dashboard.png"))
    ui.ctx.close()


def tabs(browser):
    """01..08: every tab as a person sees it on a phone after a week of use."""
    from support.board_sim import BoardSim
    from support.ui import Dashboard
    sim = BoardSim()
    sim.board_name = "Desk"
    sim.macros.update({0: {"name": "Open Photos", "steps": []}, 1: {"name": "Lock & sleep", "steps": []},
                       2: {"name": "Morning standup notes", "steps": []}, 3: {"name": "Zoom: mute / unmute", "steps": []}})
    sim.pcs.update({0: {"name": "Studio Mac", "os": "macos", "password": "x"},
                    1: {"name": "Office PC (Windows 11)", "os": "windows", "password": "y"}})
    sim.vault[0] = {"label": "Work laptop", "type": "password", "secret": "z"}
    ui = Dashboard(browser, sim, device="phone 2x").open()
    ui.page.wait_for_timeout(2600)                                   # the welcome notice fades first
    # 08-screen needs a paired computer sending its picture: kept from a real capture, not redrawn here.
    for name, js in (("01-trackpad", "go('pad')"), ("02-keyboard", "go('keys')"), ("03-shortcuts", "go('short')"),
                     ("04-media", "go('media')"), ("06-session", "go('power')"), ("07-settings", "go('setup')")):
        ui.page.evaluate(js)
        ui.page.wait_for_timeout(500)
        ui.page.screenshot(path=str(OUT / f"{name}.png"))
    ui.ctx.close()
    # The controller is off until someone switches it on (that restarts the board): a board that has it on.
    sim.gamepad = True
    ui = Dashboard(browser, sim, device="phone 2x").open()
    ui.page.wait_for_timeout(2600)
    ui.page.evaluate("go('game')")
    ui.page.wait_for_timeout(600)
    ui.page.screenshot(path=str(OUT / "05-gamepad.png"))
    ui.ctx.close()


def open_details(pg, name):
    pg.locator(".card", has_text=name).locator("[aria-expanded]").first.click()


with sync_playwright() as p:
    b = p.chromium.launch()
    tabs(b)
    window(b, "board-names", lambda pg: open_details(pg, "Studio"), "18-companion-board-names.png")
    window(b, "pocket-ready", name="19-companion-add-to-phone.png")
    window(b, "recovery-two-boards", name="14-companion-recovery.png")
    window(b, "factory-paired", lambda pg: open_factory(pg, True), "15-companion-factory-reset.png")
    window(b, "factory-waiting", lambda pg: open_factory(pg, False), "16-companion-factory-waiting.png")
    dashboard(b)
    b.close()
for n in ("01-trackpad.png", "18-companion-board-names.png", "19-companion-add-to-phone.png", "14-companion-recovery.png", "15-companion-factory-reset.png", "16-companion-factory-waiting.png",
          "17-factory-reset-dashboard.png"):
    print(OUT / n)
