"""The design tour (features/design_tour.feature): screenshots of every tab, scrolled top to bottom, and the sheets
people open most, with realistic content - for a design review, not a pass/fail on fit. Output: tests/.reports/tour/."""
import pytest
from pytest_bdd import parsers, scenarios, then, when

from support import paths
from support.ui import DEVICES

pytestmark = pytest.mark.ui
scenarios("features/design_tour.feature")
OUT = paths.TESTS / ".reports" / "tour"
VIEWS = ["pad", "screen", "keys", "short", "ai", "media", "power", "setup"]
# The element that scrolls the view (the page itself or a view container), whichever is taller than it shows.
SCROLLER = """() => {
  const c = [document.scrollingElement, ...document.querySelectorAll('main, .view.on, .view.active, section.view')]
    .filter(e => e && e.scrollHeight > e.clientHeight + 24 && getComputedStyle(e).overflowY !== 'hidden');
  c.sort((a, b) => b.scrollHeight - a.scrollHeight);
  const e = c[0] || document.scrollingElement;
  e.setAttribute('data-tour', '1');
  return [e.scrollHeight, e.clientHeight];
}"""


@when("the board is filled with a week of use")
def filled(ctx):
    sim = ctx["sim"]
    with sim.lock:
        sim.macros.update({
            0: {"name": "Open Photos", "steps": ["press:GUI+SPACE", "type:Photos", "press:ENTER"]},
            1: {"name": "Lock & sleep", "steps": ["press:CTRL+GUI+Q"]},
            2: {"name": "Morning standup notes", "steps": ["type:Yesterday:", "press:ENTER", "type:Today:"]},
            3: {"name": "Zoom: mute / unmute", "steps": ["press:GUI+SHIFT+A"]},
        })
        sim.pcs.update({0: {"name": "Studio Mac", "os": "macos", "password": "x"},
                        1: {"name": "Office PC (Windows 11)", "os": "windows", "password": "y"}})
    ui = ctx["ui"]
    ui.page.evaluate("syncAll && syncAll()")
    ui.idle(800)


def _tour(ui, device):
    d = DEVICES[device]
    ui.page.set_viewport_size({"width": d["width"], "height": d["height"]})
    out = OUT / device.replace(" ", "-")
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("*.png"):
        old.unlink()
    for v in VIEWS:
        ui.page.evaluate(f"go('{v}')")
        ui.idle(500)
        full, shown = ui.page.evaluate(SCROLLER)
        steps = max(1, min(8, -(-full // int(shown * 0.85))))
        for i in range(steps):
            ui.page.evaluate(f"(() => {{const e = document.querySelector('[data-tour]'); e.scrollTop = {i} * e.clientHeight * 0.85}})()")
            ui.idle(250)
            ui.page.screenshot(path=str(out / f"{v}-{i + 1}.png"))
        ui.page.evaluate("(() => {const e = document.querySelector('[data-tour]'); e.scrollTop = 0; e.removeAttribute('data-tour')})()")


@then(parsers.parse('I take the design tour on an "{a}" and a "{b}"'))
def tour(ctx, a, b):
    for device in (a, b):
        _tour(ctx["ui"], device)
