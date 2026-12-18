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


# Each popup as people open it - the same functions the buttons call, with content a week of use gives.
POPUPS = [
    ("pin", "askPin()"),
    ("forgot-pin", "forgotPin(true)"),
    ("security-info", "secInfo()"),
    ("help", "go('pad');showHelp()"),
    ("you-said", "go('ai');voiceHeard('what is my ip address')"),
    ("task", "go('ai');taskSheet({t:'My IP address',d:\"This computer's address on your network\",line:'ipconfig getifaddr en0'})"),
    ("task-danger", "go('ai');taskSheet({t:'Restart the computer',d:'Closes everything and starts again',danger:1,line:'sudo shutdown -r now'})"),
    ("macro-edit", "go('keys');macroEditor(2)"),
    ("macro-new", "go('keys');macroEditor()"),
    ("text-shortcut-new", "go('short');quickEditor(-1,'text')"),
    ("vault-new", "go('short');vaultEditor()"),
    ("vault-pin", "go('short');vaultPinEditor()"),
    ("knob-edit", "go('media');knobEditor(0)"),
    ("quick-action-new", "go('media');quickEditor(-1)"),
    ("pc-edit", "go('power');pcEditor(PCS[1])"),
    ("pc-new", "go('power');pcEditor()"),
    ("join-wifi", "go('setup');joinWifi('HomeNet')"),
    ("update", "go('setup');otaSheetShow({version:'v4.9.0',size:1843200,security:true,"
               "risk:'Fixes a PIN check that could be skipped on the board\\'s own WiFi.',"
               "changelog:[{version:'v4.9.0',text:'- Board names you choose, shown everywhere\\n- HID-Fi Pocket: your boards on your phone\\n- A calmer dashboard'},"
               "{version:'v4.8.2',text:'- Voice: clearer messages when the microphone does not start'}]})"),
    ("factory-reset", "go('setup');frSheet(false)"),
    ("lost", "lostHelp()"),
]


@then(parsers.parse('I take the popup tour on an "{device}"'))
def popup_tour(ctx, device):
    ui = ctx["ui"]
    d = DEVICES[device]
    ui.page.set_viewport_size({"width": d["width"], "height": d["height"]})
    out = OUT / (device.replace(" ", "-") + "-popups")
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("*.png"):
        old.unlink()
    failed = []
    for name, js in POPUPS:
        try:
            ui.page.evaluate(f"(() => {{ {js}; }})()")
        except Exception as e:                     # say which, keep touring
            failed.append(f"{name}: {str(e)[:120]}")
            continue
        ui.idle(500)
        ui.page.screenshot(path=str(out / f"{name}.png"))
        # the rest of a tall popup, scrolled
        more = ui.page.evaluate("(() => {const s = document.querySelector('#sheet.on .sheetin') || document.querySelector('#sheet.on');"
                                " if (!s || s.scrollHeight <= s.clientHeight + 24) return false; s.scrollTop = s.scrollHeight; return true})()")
        if more:
            ui.idle(250)
            ui.page.screenshot(path=str(out / f"{name}-end.png"))
        ui.page.evaluate("typeof closeSheet === 'function' ? closeSheet() : document.getElementById('sheet').classList.remove('on')")
        ui.idle(300)
    assert not failed, "popups that would not open: " + "; ".join(failed)
