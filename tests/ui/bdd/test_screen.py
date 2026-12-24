import json
import os

import pytest
from pytest_bdd import given, parsers, scenarios, then, when

from support import companion_sim as cs
from support.fake_pc import FakePc
from support.ui import Dashboard

pytestmark = pytest.mark.ui
scenarios("features/screen.feature")


def _wait(ui, pred, what, tries=80):
    for _ in range(tries):
        if pred():
            return
        ui.idle(100)
    raise AssertionError(what)


def _apps(ctx):
    return ctx["notes"].setdefault("apps", {})


def _pcs(ctx):
    return ctx["notes"].setdefault("pcs", {})


@pytest.fixture(autouse=True)
def _close_fake_pcs(ctx):
    yield
    for pc in ctx["notes"].get("pcs", {}).values():
        try:
            pc.close()
        except Exception:
            pass


def _new_app(ctx, name):
    ip = "192.168.1.%d" % (20 + len(_apps(ctx)))
    app = cs.FakeApp(ctx["sim"].comp, name=name, ip=ip)
    _apps(ctx)[name] = app
    return app


def _pair(ctx, app):
    sim = ctx["sim"]
    with sim.lock:
        app.hello()
        sim.comp.command("companion_pair", {"id": app.id}, "serial")
        app.advance()
        sim.comp.command("companion_pair", {"id": app.id, "code": app.code}, "serial")


# ---- Given ---------------------------------------------------------------------------------
@given(parsers.parse('a computer "{name}" is asking to pair'))
def asking(ctx, name):
    with ctx["sim"].lock:
        _new_app(ctx, name).hello()


@when(parsers.parse('a computer "{name}" asks to pair now'))
def asks_now(ctx, name):
    with ctx["sim"].lock:
        _new_app(ctx, name).hello()       # the board pushes companion_pending to open dashboards


@given(parsers.parse('a computer "{name}" is paired and running'))
def paired_running(ctx, browser, name):
    app = _new_app(ctx, name)
    pc = FakePc(browser, app, "live")     # sets app.fp to the stand-in's real certificate
    _pcs(ctx)[name] = pc
    _pair(ctx, app)
    with ctx["sim"].lock:
        app.beat()
    pc.serve(ctx["ui"].page)


@given(parsers.parse('a computer "{name}" with {n:d} displays is paired and running'))
def paired_running_displays(ctx, browser, name, n):
    app = _new_app(ctx, name)
    pc = FakePc(browser, app, "live", displays=n)
    _pcs(ctx)[name] = pc
    _pair(ctx, app)
    with ctx["sim"].lock:
        app.beat()
    pc.serve(ctx["ui"].page)


@given(parsers.parse('a computer "{name}" is paired and running, its screen {w:d} by {h:d}'))
def paired_running_sized(ctx, browser, name, w, h):
    app = _new_app(ctx, name)
    pc = FakePc(browser, app, "live", size=(w, h))
    _pcs(ctx)[name] = pc
    _pair(ctx, app)
    with ctx["sim"].lock:
        app.beat()
    pc.serve(ctx["ui"].page)


@when(parsers.parse("the window is {w:d} by {h:d}"))
def window_size(ctx, w, h):
    # A phone turned on its side, a tablet, a desktop window, a split screen.
    ctx["ui"].page.set_viewport_size({"width": w, "height": h})
    ctx["ui"].idle(400)


# Where the picture, its title bar and its toolbar are, and what is on top at
# each point of the picture. Seen live: the name badge and the buttons sat over
# the picture and hid what was under them.
FRAME_JS = r"""() => {
  const r = id => document.getElementById(id).getBoundingClientRect();
  const st = r('scrStage'), head = r('scrBadge'), tools = r('scrTools'), fr = r('scrFrame');
  const tb = document.getElementById('tabbar'), tbr = tb.getBoundingClientRect();
  const bottom = getComputedStyle(tb).display !== 'none' && tbr.height ? tbr.top : innerHeight;
  const cover = [];
  for (let i = 1; i < 10; i++) for (let j = 1; j < 10; j++) {
    const x = st.left + st.width * i / 10, y = st.top + st.height * j / 10;
    if (x < 0 || y < 0 || x >= innerWidth || y >= bottom) continue;
    const top = document.elementFromPoint(x, y);
    if (top && !document.getElementById('scrStage').contains(top)) cover.push((top.id || top.className || top.tagName) + '');
  }
  const btns = [...document.querySelectorAll('#scrTools .iconbtn')].filter(b => b.offsetParent)
    .map(b => { const q = b.getBoundingClientRect(); return {id: b.id, l: q.left, r: q.right, t: q.top, b: q.bottom}; });
  return {st: [st.left, st.top, st.width, st.height], head: [head.left, head.top, head.width, head.height],
          tools: [tools.left, tools.top, tools.width, tools.height], fr: [fr.left, fr.top, fr.right, fr.bottom],
          vw: innerWidth, bottom, cover: [...new Set(cover)], btns};
}"""


@then("nothing covers the picture")
def nothing_covers(ctx):
    ui = ctx["ui"]
    ui.page.evaluate("scrollTo(0, 0)")
    ui.idle(200)
    g = ui.page.evaluate(FRAME_JS)
    sl, stp, sw, sh = g["st"]
    hl, ht, hw, hh = g["head"]
    tl, tt, tw, th = g["tools"]
    assert not g["cover"], f"over the picture: {g['cover']} ({g})"
    assert ht + hh <= stp + 0.5, f"the title bar overlaps the picture: {g}"
    # Below the picture, or (a phone on its side) beside the name in the title bar.
    assert tt >= stp + sh - 0.5 or tt + th <= stp + 0.5, f"the toolbar overlaps the picture: {g}"
    # Slim, like a browser tab and a status bar: the picture gets the room.
    assert 24 <= hh <= 36 and th <= 44, f"title bar {hh}px, toolbar {th}px: {g}"
    assert g["fr"][0] >= -0.5 and g["fr"][2] <= g["vw"] + 0.5, f"the frame is wider than the screen: {g}"
    assert g["fr"][3] <= g["bottom"] + 0.5, f"the frame runs under the tab bar or off the screen: {g}"
    for b in g["btns"]:
        assert tl - 0.5 <= b["l"] and b["r"] <= tl + tw + 0.5 and tt - 0.5 <= b["t"] and b["b"] <= tt + th + 0.5, \
            f"{b['id']} is outside the toolbar: {g}"
    assert sw >= 120 and sh >= 90, f"the picture is too small to use: {g}"
    if os.environ.get("HIDFI_SHOTS"):
        ui.page.screenshot(path=os.path.join(os.environ["HIDFI_SHOTS"], "screen-%dx%d.png" % (g["vw"], ui.page.viewport_size["height"])))


@then("the name and frame rate are in the title bar above the picture")
def name_fps_in_title(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: "fps" in ui.page.inner_text("#scrBadge"), f'#scrBadge reads {ui.page.inner_text("#scrBadge")!r}')


@then("the picture is far taller than a 16:10 box would let it be")
def picture_tall(ctx):
    # The frame takes the monitor's shape, up to the room the trackpad leaves:
    # in a fixed 16:10 box a portrait monitor's picture was a sliver.
    ui = ctx["ui"]
    js = """(() => { const r = document.getElementById('scrStage').getBoundingClientRect(), v = document.getElementById('scrVideo');
      const k = Math.min(r.width / v.videoWidth, r.height / v.videoHeight);
      const bh = r.width * 10 / 16, kb = Math.min(r.width / v.videoWidth, bh / v.videoHeight);
      return {shown: v.videoHeight * k, boxed: v.videoHeight * kb, w: r.width, h: r.height}; })()"""
    _wait(ui, lambda: (lambda g: g["shown"] >= 1.4 * g["boxed"])(ui.page.evaluate(js)),
          f"a portrait monitor still gets a 16:10 box: {ui.page.evaluate(js)}")


@given("the board's USB port is not plugged into any computer")
def usb_unplugged(ctx):
    ctx["sim"].usb_mounted = False


@when("the board's USB port is plugged into a computer")
def usb_plugged(ctx):
    ctx["sim"].usb_mounted = True
    ctx["ui"].page.evaluate("send({cmd:'status'})")     # what the 8 s status poll does
    ctx["ui"].idle(400)


@then("the board does not say its USB port is out")
def usb_note_gone(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: not ui.page.locator("#scrUsbOff").count(), "the USB note stays after plugging in")


@when("I note where the picture is")
def note_picture(ctx):
    ctx["notes"]["picture"] = ctx["ui"].page.evaluate("JSON.stringify(SCR.z)")


@then("the picture has moved")
def picture_moved(ctx):
    now = ctx["ui"].page.evaluate("JSON.stringify(SCR.z)")
    assert now != ctx["notes"]["picture"], f"the pan did not reach the picture: {now}"


@then("the watch view is still shown")
def watch_still(ctx):
    ui = ctx["ui"]
    assert ui.page.evaluate("WATCH.on && document.documentElement.classList.contains('watch')"), "left the watch view"


@then("the wall is still shown")
def wall_still(ctx):
    assert ctx["ui"].page.evaluate("WALL.on"), "left the wall"


@when("the phone sleeps, and the board forgets its sign-in")
def phone_sleeps(ctx):
    # Asleep: the board cannot be reached, the video session to the computer
    # dies, and the sign-in is gone (the PIN is asked again on waking).
    sim, ui = ctx["sim"], ctx["ui"]
    sim.refusing = True
    sim.drop_all()
    ui.page.evaluate("sessionStorage.removeItem('pin')")
    for pc in _pcs(ctx).values():
        pc.end("Disconnected")
    ui.idle(2500)          # the Screen tab tries again while the board is away


@when("the phone wakes up")
def phone_wakes(ctx):
    ctx["sim"].refusing = False
    ctx["ui"].page.wait_for_selector("#sheet.on .pinbox", timeout=10000)


@given("the board will not answer the next screen ticket")
def swallow_ticket(ctx):
    ctx["sim"].swallow.add("screen_ticket")


@given("the board is on the home WiFi")
def board_home_wifi(ctx):
    ctx["sim"].sta.update(phase="online", ssid="home", ip="192.168.1.50")


@when(parsers.parse('I choose "{name}" in the install steps'))
def choose_install_os(ctx, name):
    ctx["ui"].page.locator("#scrList [data-scros]", has_text=name).click()


@when("I tap the copy button in the install steps")
def copy_install(ctx):
    ctx["ui"].page.locator("#scrList [data-scrcopy]").click()


@then(parsers.parse('"#{el_id}" does not contain "{text}"'))
def not_contains(ctx, el_id, text):
    assert text not in ctx["ui"].page.inner_text(f"#{el_id}")


@when(parsers.parse('I choose "{display}" in the display list'))
def choose_display(ctx, display):
    page = ctx["ui"].page
    page.locator("#sheet.on .item", has_text=display).locator("[data-disppick]").click()


@when(parsers.parse('display {n:d} is unplugged from "{name}"'))
def unplug_display(ctx, n, name):
    _pcs(ctx)[name].unplug_display(n)


@then(parsers.parse('"{name}" was asked to show display {n:d}'))
def asked_display(ctx, name, n):
    _wait(ctx["ui"], lambda: n in _pcs(ctx)[name].asked, f"asked for {_pcs(ctx)[name].asked}")


@then(parsers.parse('the Screen tab is on "{name}"'))
def screen_on(ctx, name):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("(scrPc()||{}).name") == name,
          f"showing {ui.page.evaluate('(scrPc()||{}).name')!r}")


@then(parsers.parse("the wall shows {n:d} monitors, all live"))
def wall_live(ctx, n):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate(
        "n => WALL.tiles.length===n && WALL.tiles.every(t=>t.state==='live' && t.el.querySelector('video').videoWidth>0)", n),
        f"wall: {ui.page.evaluate('WALL.tiles.map(t=>[t.disp,t.state,t.msg])')}")


@when(parsers.parse("I choose {n:d} monitors on the wall"))
def wall_choose(ctx, n):
    ctx["ui"].page.locator(f"#wallLayout [data-walln='{n}']").click()


@when("I show the next monitor on the first tile")
def wall_next(ctx):
    ctx["ui"].page.locator("#wallGrid .wtile").first.locator("[data-wnext]").click()


# Pop-outs open new windows the board model does not serve (it routes one page):
# what matters is the address each was opened with.
OPEN_SPY = "(()=>{if(window.__opened)return;window.__opened=[];const o=window.open;" \
           "window.open=(u,n,f)=>{__opened.push(u);return o.call(window,u,n,f);};})()"


@then("the wall fills the screen")
def wall_fs(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("document.fullscreenElement&&document.fullscreenElement.id==='wallWrap'"), "not full screen")


@when("I make the first monitor fill the screen")
def tile_fs(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("!document.fullscreenElement"), "still full screen")
    ui.page.locator("#wallGrid .wtile").first.locator("[data-wfs]").click()


@then("only that monitor fills the screen")
def tile_fs_on(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("!!(document.fullscreenElement&&document.fullscreenElement.classList.contains('wtile'))"),
          "the tile is not full screen")


@when("I leave full screen")
def leave_fs(ctx):
    # Esc, or the back gesture on a phone: the browser's own way out.
    ui = ctx["ui"]
    ui.page.evaluate("document.exitFullscreen()")
    _wait(ui, lambda: ui.page.evaluate("!document.fullscreenElement"), "still full screen")


@when("I am watching what the wall opens")
def spy(ctx):
    ctx["ui"].page.evaluate(OPEN_SPY)


@when("I pop out the first monitor")
def wall_pop(ctx):
    page = ctx["ui"].page
    page.evaluate(OPEN_SPY)
    page.locator("#wallGrid .wtile").first.locator("[data-wpop]").click()


@then("a window opens showing only that monitor")
def popped_one(ctx):
    urls = ctx["ui"].page.evaluate("window.__opened")
    assert len(urls) == 1 and "?d=" in urls[0] and urls[0].endswith("#watch"), urls


@then(parsers.parse("{n:d} windows open, one per monitor"))
def popped_all(ctx, n):
    urls = ctx["ui"].page.evaluate("window.__opened")
    ds = {u.split("?d=")[1].split("#")[0] for u in urls}
    assert len(urls) == n and len(ds) == n and all(u.endswith("#watch") for u in urls), urls


@then("there is no display button")
def no_display_button(ctx):
    assert not ctx["ui"].page.locator("#scrDisp").is_visible()


@then("there is a display button")
def display_button(ctx):
    _wait(ctx["ui"], lambda: ctx["ui"].page.locator("#scrDisp").is_visible(), "no display button")


@given(parsers.parse('a computer "{name}" is paired, running, and not allowed to record its screen'))
def paired_no_permission(ctx, browser, name):
    app = _new_app(ctx, name)
    pc = FakePc(browser, app, "end:permission")
    _pcs(ctx)[name] = pc
    _pair(ctx, app)
    with ctx["sim"].lock:
        app.beat()
    pc.serve(ctx["ui"].page)


@given(parsers.parse('a computer "{name}" is paired but not running'))
def paired_not_running(ctx, name):
    _pair(ctx, _new_app(ctx, name))


@given(parsers.parse('a computer "{name}" is paired but its app refuses connections'))
def refuses_connections(ctx, name):
    # A real address with nothing listening: the browser's socket fails at once.
    app = _new_app(ctx, name)
    app.ip, app.port = "127.0.0.1", 47899
    _pair(ctx, app)
    with ctx["sim"].lock:
        app.beat()


@given(parsers.parse('"{name}" turns viewers away with "{why}"'))
def turns_away(ctx, name, why):
    _pcs(ctx)[name].behaviour = "refuse:" + why


@when(parsers.parse('"{name}" has room again'))
def room_again(ctx, name):
    _pcs(ctx)[name].behaviour = "live"


@given(parsers.parse('someone in the middle answers for "{name}"'))
def middle(ctx, name):
    # The board vouches for one certificate; a different one answers.
    app = _apps(ctx)[name]
    with ctx["sim"].lock:
        app.fp = "ab" * 32
        app.beat()


# ---- When ----------------------------------------------------------------------------------
_BUTTON = {"Pair": "data-scrpair", "Not now": "data-scrno", "Dismiss": "data-scrno",
           "Show": "data-scrwatch", "Remove": "data-scrdel"}


@when(parsers.parse('I tap "{label}" for "{name}"'))
def tap_for(ctx, label, name):
    ui = ctx["ui"]
    sel = f'#scrList [{_BUTTON[label]}="{_apps(ctx)[name].id}"]'
    ui.page.locator(sel).wait_for(timeout=6000)
    ui.page.locator(sel).tap()
    ui.idle(300)


@when(parsers.parse('"{name}" shows its pairing code'))
def shows_code(ctx, name):
    with ctx["sim"].lock:
        _apps(ctx)[name].advance()
    # The dashboard learns the new state from its next list read.
    ctx["ui"].page.evaluate("scrList()")
    ctx["ui"].idle(300)


def _code_box(ctx, name):
    sel = f'[data-scrcode="{_apps(ctx)[name].id}"]'
    ctx["ui"].page.locator(sel).wait_for(timeout=6000)
    return ctx["ui"].page.locator(sel)


@when(parsers.parse('I type the code "{name}" shows'))
def type_code(ctx, name):
    box = _code_box(ctx, name)
    box.tap()
    ctx["ui"].page.keyboard.type(_apps(ctx)[name].code, delay=20)


@when(parsers.parse('I type "{code}" as the code for "{name}"'))
def type_literal(ctx, code, name):
    box = _code_box(ctx, name)
    box.tap()
    ctx["ui"].page.keyboard.type(code, delay=20)


@when(parsers.parse('I type a wrong code for "{name}" and press Enter'))
def type_wrong(ctx, name):
    app = _apps(ctx)[name]
    wrong = "%06d" % ((int(app.code) + 1) % 1_000_000)
    box = _code_box(ctx, name)
    box.tap()
    ctx["ui"].page.keyboard.type(wrong, delay=20)
    ctx["ui"].page.keyboard.press("Enter")
    ctx["ui"].idle(400)


@when(parsers.parse('I confirm the code for "{name}"'))
def confirm_code(ctx, name):
    ctx["ui"].page.locator(f'[data-scrok="{_apps(ctx)[name].id}"]').tap()
    ctx["ui"].idle(400)


def _stage(ctx):
    box = ctx["ui"].page.locator("#scrStage").bounding_box()
    return box["x"] + box["width"] / 2, box["y"] + box["height"] / 2


@when("I pinch outwards on the screen")
def pinch(ctx):
    ui = ctx["ui"]
    cx, cy = _stage(ctx)
    ui._touch("touchStart", [(cx - 20, cy, 0), (cx + 20, cy, 1)])
    for i in range(1, 9):
        ui.page.wait_for_timeout(16)
        ui._touch("touchMove", [(cx - 20 - 8 * i, cy, 0), (cx + 20 + 8 * i, cy, 1)])
    ui._touch("touchEnd", [])
    ui.idle(200)


@when("I double tap the screen")
def double_tap(ctx):
    """Two taps count as one double tap within 320 ms. Each is a command to the browser, and a slow machine can stretch
    the gap past that (CI, 2026-12-23): the app is then right to see two single taps, so the double tap is made again."""
    ui = ctx["ui"]
    cx, cy = _stage(ctx)
    ui.page.evaluate("""() => { if (window.__ends) return; window.__ends = [];
      document.addEventListener('pointerup', () => __ends.push(Date.now()), true); }""")
    for _ in range(6):
        ui.page.evaluate("__ends.length = 0")
        for _ in range(2):
            ui._touch("touchStart", [(cx, cy)])
            ui.page.wait_for_timeout(30)
            ui._touch("touchEnd", [])
            ui.page.wait_for_timeout(60)
        ends = ui.page.evaluate("__ends")
        assert len(ends) == 2, f"the page saw {len(ends)} taps end, not 2"
        if ends[1] - ends[0] < 300:
            break
        ui.idle(500)                       # well past the window: the next pair starts afresh
    else:
        raise AssertionError("this machine never sent two taps within 300 ms")
    ui.idle(200)


@when("I drag the zoomed picture")
def drag_picture(ctx):
    ctx["ui"].touch_drag("#scrStage", [(0, 0), (-30, -20), (-60, -40)])


@when("I hold Ctrl and scroll up on the screen")
def ctrl_wheel(ctx):
    page = ctx["ui"].page
    cx, cy = _stage(ctx)
    page.mouse.move(cx, cy)
    page.keyboard.down("Control")
    page.mouse.wheel(0, -120)
    page.keyboard.up("Control")
    ctx["ui"].idle(200)


@when("I drag the floating window by its title")
def drag_float(ctx):
    ctx["ui"].touch_drag("#scrFName", [(0, 0), (-60, -100), (-400, -900)])


@when("I resize the floating window")
def resize_float(ctx):
    ctx["ui"].touch_drag("#scrFSize", [(0, 0), (-40, 0), (-80, 0)])


@when(parsers.parse('the board is unplugged from "{name}"'))
def unplugged(ctx, name):
    pc = _pcs(ctx)[name]
    pc.behaviour = "refuse:closed"      # the app turns viewers away until plugged back
    pc.end("Stopped")


# ---- Then ----------------------------------------------------------------------------------
@then(parsers.parse('the screen says "{text}"'))
def screen_says(ctx, text):
    ui = ctx["ui"]
    _wait(ui, lambda: text in ui.page.inner_text("#scrMsg"), f'#scrMsg reads {ui.page.inner_text("#scrMsg")!r}')


@then(parsers.parse('the screen shows "{name}" live'))
def shows_live(ctx, name):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("document.getElementById('scrVideo').videoWidth > 0"),
          f'no picture; state {ui.page.evaluate("SCR.state + ` ` + SCR.why")}, msg {ui.page.inner_text("#scrMsg")!r}', tries=150)
    _wait(ui, lambda: name in ui.page.inner_text("#scrBadge"), f'#scrBadge reads {ui.page.inner_text("#scrBadge")!r}')
    # The message clears on the update after the picture arrives - waited for, not
    # read in the same instant (a busy CI runner landed between the two).
    _wait(ui, lambda: ui.page.inner_text("#scrMsg").strip() == "", f'#scrMsg still reads {ui.page.inner_text("#scrMsg")!r}')


@then(parsers.parse("the screen is zoomed to {pct:d}%"))
def zoomed_to(ctx, pct):
    ui = ctx["ui"]
    _wait(ui, lambda: f"{pct}%" in ui.page.inner_text("#scrBadge"), f'#scrBadge reads {ui.page.inner_text("#scrBadge")!r}')


@then("the screen is zoomed in")
def zoomed_in(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: "%" in ui.page.inner_text("#scrBadge"), f'#scrBadge reads {ui.page.inner_text("#scrBadge")!r}')


@then("the screen fits")
def fits(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: "%" not in ui.page.inner_text("#scrBadge"), f'#scrBadge reads {ui.page.inner_text("#scrBadge")!r}')


@then("the trackpad is in the Screen tab")
def pad_in_screen(ctx):
    assert ctx["ui"].page.evaluate("document.getElementById('padwrap').parentNode.id") == "scrPadSlot"


@then("the trackpad is back in the Trackpad tab")
def pad_home(ctx):
    assert ctx["ui"].page.evaluate("!!document.getElementById('padwrap').closest('#v-pad')")


@then("the floating window is shown, still live")
def float_live(ctx):
    ui = ctx["ui"]
    assert ui.page.locator("#scrFloat").is_visible()
    _wait(ui, lambda: ui.page.evaluate("document.getElementById('scrVideo').videoWidth > 0"), "the floating picture is blank")


@then("the frame rate is in the floating window's title bar, not over the picture")
def float_fps_in_title(ctx):
    # Seen live: the badge covered the top left of a small floating picture.
    ui = ctx["ui"]
    _wait(ui, lambda: "fps" in ui.page.inner_text("#scrFHead"), "no frame rate in the title bar")
    assert not ui.page.locator("#scrFloat .scrhead").is_visible(), "the frame's title bar repeats the window's"


@then("the floating window is inside the screen")
def float_inside(ctx):
    ui = ctx["ui"]
    vp = ui.page.viewport_size
    b = ui.page.locator("#scrFloat").bounding_box()
    tab = 60 if vp["width"] <= 767 else 0
    assert b["x"] >= 0 and b["y"] >= 0, b
    assert b["x"] + b["width"] <= vp["width"] and b["y"] + b["height"] <= vp["height"] - tab, (b, vp)


@then("the floating window is closed")
def float_closed(ctx):
    _wait(ctx["ui"], lambda: not ctx["ui"].page.locator("#scrFloat").is_visible(), "the floating window is still open")


@then(parsers.parse('"#{el_id}" is minimised'))
def minimised(ctx, el_id):
    assert "min" in (ctx["ui"].page.locator(f"#{el_id}").get_attribute("class") or "").split()
    assert not ctx["ui"].page.locator("#scrFBody").is_visible()


@then(parsers.parse('"#{el_id}" is not minimised'))
def not_minimised(ctx, el_id):
    assert "min" not in (ctx["ui"].page.locator(f"#{el_id}").get_attribute("class") or "").split()


@then(parsers.parse('"{name}" sees the viewer leave'))
def viewer_left(ctx, name):
    pc = _pcs(ctx)[name]
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("!SCR.h && SCR.state!=='live'"), "still watching")
    assert pc.hellos, "it never had a viewer"


@then(parsers.parse('"#{el_id}" does not contain "{text}"'))
def not_contains(ctx, el_id, text):
    ui = ctx["ui"]
    _wait(ui, lambda: text not in ui.page.inner_text(f"#{el_id}"), f"#{el_id} still contains {text!r}")


# ---- watch only ---------------------------------------------------------------------------
def _open_watch(ctx, browser, names, at="#watch", displays=1):
    """Pairs and serves the computers first, then opens the page straight at #watch
    and signs in - the way a TV or a second tablet would open it."""
    sim = ctx["sim"]
    sim.pin = "4826"
    ui = Dashboard(browser, sim, device="phone", answers=ctx["answers"], init=ctx["init"])
    for name in names:
        app = _new_app(ctx, name)
        pc = FakePc(browser, app, "live", displays=displays)
        _pcs(ctx)[name] = pc
        _pair(ctx, app)
        with sim.lock:
            app.beat()
        pc.serve(ui.page)
    ui.page.goto(ui.sim.URL + at)
    ui.page.wait_for_selector("#sheet.on .pinbox", timeout=8000)
    # As conftest._enter_pin does it (the step module cannot import conftest).
    ui.page.wait_for_function("""() => { const b = [...document.querySelectorAll('#sheet.on .pinbox')];
        return b.length && b.every(x => !x.value); }""", timeout=4000)
    ui.page.locator("#sheet.on .pinbox").first.click()
    ui.page.wait_for_timeout(120)
    for d in "4826":
        ui.page.keyboard.type(d)
        ui.page.wait_for_timeout(40)
    ui.page.wait_for_function("() => !document.getElementById('sheet').classList.contains('on')", timeout=5000)
    ui.idle(300)
    ctx["ui"] = ui


@given(parsers.parse('a computer "{name}" with {n:d} displays is paired and running, and this screen opens "#wall"'))
def wall_direct(ctx, browser, name, n):
    _open_watch(ctx, browser, [name], at="#wall", displays=n)


@given(parsers.parse('"{name}" with {n:d} displays is paired and running and this screen opens "#watch"'))
def watch_displays(ctx, browser, name, n):
    _open_watch(ctx, browser, [name], displays=n)


@given(parsers.parse('"{name}" is paired and running and this screen opens "#watch"'))
def watch_one(ctx, browser, name):
    _open_watch(ctx, browser, [name])


@given(parsers.parse('"{a}" and "{b}" are paired and running and this screen opens "#watch"'))
def watch_two(ctx, browser, a, b):
    _open_watch(ctx, browser, [a, b])


@given('nothing is paired and this screen opens "#watch"')
def watch_none(ctx, browser):
    _open_watch(ctx, browser, [])


@then("the dashboard is hidden behind the picture")
def dash_hidden(ctx):
    page = ctx["ui"].page
    assert page.evaluate("getComputedStyle(document.querySelector('.app')).display") == "none"
    assert page.evaluate("location.hash") == "#watch"
    assert page.locator("#watchWrap").is_visible()


@when("I open the screen on its own")
def open_solo(ctx):
    ui = ctx["ui"]
    # The new window loads from the board too; answer it here.
    ui.ctx.route("http://hidfi.test/**", lambda r: r.fulfill(body="<p>watch</p>", content_type="text/html"))
    with ui.page.expect_popup() as pop:
        ui.tap_id("scrSolo")
    w = pop.value
    w.wait_for_load_state()
    ctx["notes"]["popup"] = w.url
    w.close()


@then(parsers.parse('a new window opens at "#{hash_}"'))
def new_window(ctx, hash_):
    assert ctx["notes"].get("popup", "").endswith("#" + hash_), ctx["notes"].get("popup")


@when(parsers.parse("{n:d} seconds pass with nothing touched"))
def nothing_touched(ctx, n):
    ctx["ui"].page.wait_for_timeout(n * 1000)


@then("the watch bar is hidden")
def bar_hidden(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("getComputedStyle(document.getElementById('watchBar')).opacity") == "0",
          "the bar is still showing")


@then("the watch bar is shown")
def bar_shown(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("getComputedStyle(document.getElementById('watchBar')).opacity") == "1",
          "the bar did not come back")


@when("I touch the picture")
def touch_picture(ctx):
    ctx["ui"].tap_point("#scrStage")


@then("the page is full screen")
def is_fullscreen(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("!!document.fullscreenElement"), "not full screen")
    assert ui.page.get_attribute("#watchFs", "aria-label") == "Leave full screen"


@then("the page is not full screen")
def not_fullscreen(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: ui.page.evaluate("!document.fullscreenElement"), "still full screen")


@when(parsers.parse('I press "{key}" on the keyboard'))
def press_key(ctx, key):
    ctx["ui"].page.keyboard.press(key)
    ctx["ui"].idle(200)


@then("the picture is zoomed in")
def picture_zoomed(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: "scale(1.5" in (ui.page.get_attribute("#scrVideo", "style") or ""), "the picture is not zoomed")


@then("the picture fits the screen")
def picture_fits(ctx):
    ui = ctx["ui"]
    _wait(ui, lambda: "scale" not in (ui.page.get_attribute("#scrVideo", "style") or ""), "the picture is still zoomed")


@when(parsers.parse('I choose "{name}" in the list'))
def choose_in_list(ctx, name):
    sel = f'[data-watchpick="{_apps(ctx)[name].id}"]'
    ctx["ui"].page.locator(sel).wait_for(timeout=5000)
    ctx["ui"].page.locator(sel).tap()
    ctx["ui"].idle(300)


@when(parsers.parse('I open the install guide from "#{el_id}"'))
def open_guide(ctx, el_id):
    ui = ctx["ui"]
    # No network in tests: answer GitHub here.
    ui.ctx.route("https://github.com/**", lambda r: r.fulfill(body="<p>guide</p>", content_type="text/html"))
    with ui.page.expect_popup() as pop:
        ui.tap_id(el_id)
    w = pop.value
    w.wait_for_load_state()
    ctx["notes"]["guide"] = w.url
    w.close()


@then("the install guide opens on GitHub")
def guide_opened(ctx):
    assert ctx["notes"].get("guide") == "https://github.com/san-gitlogin/HID-Fi/blob/main/docs/COMPANION.md", ctx["notes"].get("guide")


# ---- double taps: the page never zooms (reported on the Screen tab's trackpad) --------------
WATCH_JS = """() => {
  window.__touchLog = [];
  for (const k of ['touchstart', 'touchend', 'dblclick'])
    // Bubbling, on window: runs after every handler of the page, so it sees
    // whether one of them told the browser to leave the touch alone.
    window.addEventListener(k, e => window.__touchLog.push({k: e.type, prevented: e.defaultPrevented,
      cancelable: e.cancelable, on: e.target.closest('#padarea') ? '#padarea' : e.target.closest('#scrStage') ? '#scrStage' : 'other'}));
}"""


@when("I watch what the browser is allowed to do with touches")
def watch_touches(ctx):
    ctx["ui"].page.evaluate(WATCH_JS)


@when(parsers.parse('I double tap with one finger on "{selector}"'))
def double_tap(ctx, selector):
    ui = ctx["ui"]
    x, y = ui._center(selector)        # scrolls it into the open, as a person does
    for _ in range(2):
        ui._touch("touchStart", [(x, y, 0)]); ui.page.wait_for_timeout(40)
        ui._touch("touchEnd", []); ui.page.wait_for_timeout(90)
    ui.idle(700)                       # past the double-tap window


@when(parsers.parse('I tap with one finger on "{selector}"'))
def one_tap(ctx, selector):
    ui = ctx["ui"]
    x, y = ui._center(selector)
    ui._touch("touchStart", [(x, y, 0)]); ui.page.wait_for_timeout(40)
    ui._touch("touchEnd", []); ui.idle(400)


@then(parsers.parse('the browser was told to leave every touch on "{selector}" alone'))
def touches_prevented(ctx, selector):
    log = [e for e in ctx["ui"].page.evaluate("window.__touchLog") if e["on"] == selector]
    ends = [e for e in log if e["k"] == "touchend"]
    assert len(ends) == 2, f"two taps, two touchends: {log}"
    # The zoom is decided on a touch's end (and a dblclick); the pad also gives up
    # its touch starts - the picture keeps them for the links inside it.
    kinds = ("touchstart", "touchend", "dblclick") if selector == "#padarea" else ("touchend", "dblclick")
    assert all(e["prevented"] for e in log if e["k"] in kinds), log


@then("the page is not zoomed")
def page_not_zoomed(ctx):
    s = ctx["ui"].page.evaluate("window.visualViewport ? visualViewport.scale : 1")
    assert abs(s - 1) < 1e-3, f"the page is zoomed to {s}"


@then("the picture is not zoomed")
def picture_not_zoomed(ctx):
    assert ctx["ui"].page.evaluate("SCR.z.s") == 1


@then("the picture is zoomed in")
def picture_zoomed(ctx):
    ui = ctx["ui"]
    for _ in range(20):
        if ui.page.evaluate("SCR.z.s") > 1.01:
            return
        ui.idle(100)
    raise AssertionError("the picture did not zoom")


@then(parsers.parse('the board receives two clicks of the "{button}" button'))
def two_clicks(ctx, button):
    sim, ui = ctx["sim"], ctx["ui"]
    mask = {"left": 1, "right": 2, "middle": 4}[button]
    n = lambda: sum(f[3] if len(f) > 3 else 1 for f in sim.frames("button") if f[1] == mask and f[2] == 2)
    for _ in range(30):
        if n() >= 2:
            return
        ui.idle(100)
    raise AssertionError(f"a double tap on the pad is two clicks; button frames: {sim.frames('button')}")


# ---- sound (docs/AUDIO.md) ---------------------------------------------------------------
def _paired_with(ctx, browser, name, **kw):
    app = _new_app(ctx, name)
    pc = FakePc(browser, app, "live", **kw)
    _pcs(ctx)[name] = pc
    _pair(ctx, app)
    with ctx["sim"].lock:
        app.beat()
    pc.serve(ctx["ui"].page)
    return pc


@given(parsers.parse('a computer "{name}" whose sound is "{system}" because "{why}" is paired and running'))
def paired_sound_state(ctx, browser, name, system, why):
    pc = _paired_with(ctx, browser, name, sound=system)
    pc.sound["why"] = {"system": None if why == "-" else why, "mic": None}


@given(parsers.parse('a computer "{name}" that also shares its microphone is paired and running'))
def paired_with_mic(ctx, browser, name):
    _paired_with(ctx, browser, name, mic="on")


@given(parsers.parse('a computer "{name}" from before sound is paired and running'))
def paired_before_sound(ctx, browser, name):
    _paired_with(ctx, browser, name, sound=None)


@when(parsers.parse('"{name}" switches its sound {state}'))
def switch_sound(ctx, name, state):
    _pcs(ctx)[name].set_sound(system=state)
    ctx["ui"].idle(300)


@when(parsers.parse("I set the volume to {n:d}%"))
def set_volume(ctx, n):
    ctx["ui"].page.evaluate("v => { const r = document.querySelector('#scrSnd [data-snd=vol]'); r.value = String(v);"
                            " r.dispatchEvent(new Event('input', {bubbles: true})); }", n)
    ctx["ui"].idle(200)


@when(parsers.parse("another window starts playing \"{name}\"'s sound"))
def other_window_plays(ctx, name):
    # What a second window's sndClaim() sends; a channel of the same name in this page receives it.
    # A channel kept alive, as another window's would be.
    ctx["ui"].page.evaluate("() => { window.__other = new BroadcastChannel('hidfi-sound');"
                            " window.__other.postMessage({pc: SCR.sel, from: 'another-window'}); }")
    ctx["ui"].idle(300)


def _sound(ctx):
    return ctx["ui"].page.evaluate("""() => { const w = SND.main, b = document.querySelector('#scrSnd [data-snd=btn]');
        return {muted: w.out.muted, pressed: b.getAttribute('aria-pressed'), dim: b.classList.contains('dim'),
                hidden: document.getElementById('scrSnd').hidden, track: w.track, volume: w.out.volume,
                slider: document.querySelector('#scrSnd [data-snd=vol]').value,
                sliderHidden: document.querySelector('#scrSnd [data-snd=vol]').hidden,
                tap: document.querySelector('#scrSnd [data-snd=tap]').hidden ? '' : document.querySelector('#scrSnd [data-snd=tap]').textContent,
                mic: !document.querySelector('#scrSnd [data-snd=mic]').hidden}; }""")


def _until(ctx, pred, what, ms=6000):
    ui = ctx["ui"]
    for _ in range(ms // 100):
        s = _sound(ctx)
        if pred(s):
            return s
        ui.idle(100)
    raise AssertionError(f"{what}: {_sound(ctx)}")


@then("the computer's sound is playing")
def sound_playing(ctx):
    _until(ctx, lambda s: s["track"] and not s["muted"] and s["pressed"] == "true" and not s["hidden"], "not playing")


@then("the computer's sound is muted")
def sound_muted(ctx):
    _until(ctx, lambda s: s["track"] and s["muted"] and s["pressed"] == "false", "not muted")


@then(parsers.parse("the volume is {n:d}%"))
def volume_is(ctx, n):
    _until(ctx, lambda s: s["track"] and abs(s["volume"] - n / 100) < 0.011 and s["slider"] == str(n), f"volume not {n}%")


@then(parsers.parse('the sound control says "{text}"'))
def sound_says(ctx, text):
    _until(ctx, lambda s: s["tap"] == text, f"no {text!r}")


@then("there is no volume slider")
def no_slider(ctx):
    _until(ctx, lambda s: s["track"] and s["sliderHidden"], "a slider is shown")


@then("the sound control is dimmed")
def sound_dimmed(ctx):
    _until(ctx, lambda s: not s["hidden"] and s["dim"], "not dimmed")


@then("the sound control is not dimmed")
def sound_not_dimmed(ctx):
    _until(ctx, lambda s: not s["hidden"] and not s["dim"], "still dimmed")


@then("the microphone indicator is shown")
def mic_shown(ctx):
    _until(ctx, lambda s: s["mic"], "no microphone indicator")


@then("there is no sound control")
def no_sound_control(ctx):
    ctx["ui"].idle(1500)
    s = _sound(ctx)
    assert s["hidden"] and not s["track"], s
    assert "m=audio" not in _pcs(ctx)["Studio PC"].offers[-1], "an app that says nothing about sound is not asked for it"


@then("the sound control is in the floating window")
def sound_in_float(ctx):
    assert ctx["ui"].page.evaluate("!!document.querySelector('#scrFloat #scrSnd') && !document.getElementById('scrSnd').hidden")


@then("exactly one tile has a sound control, and only one viewer asked for sound")
def wall_one_sound(ctx):
    page = ctx["ui"].page
    assert page.evaluate("document.querySelectorAll('#wallGrid .wtile .snd').length") == 1
    assert page.evaluate("WALL.tiles[0].el.querySelector('.snd') !== null"), "on the first tile"
    # Heard once: only one tile's picture carries a sound track, now and while it plays.
    for _ in range(10):
        n = page.evaluate("WALL.tiles.filter(t => { const s = t.el.querySelector('video').srcObject;"
                          " return s && s.getAudioTracks().length > 0; }).length")
        assert n <= 1, f"{n} tiles carry sound"
        ctx["ui"].idle(200)
    assert n == 1, "the first tile carries the sound"


@when("a moment passes")
def a_moment(ctx):
    ctx["ui"].idle(2500)        # longer than a slow device's play() takes to settle


@when(parsers.parse("the phone is {held}"))
def phone_held(ctx, held):
    size = {"upright": (390, 844), "on its side": (844, 390), "a small phone, upright": (320, 568)}[held]
    ui = ctx["ui"]
    ui.page.set_viewport_size({"width": size[0], "height": size[1]})
    ui.idle(400)


@then('"Tap for sound" sits over the picture, clear of every control')
def tap_fits(ctx):
    ui = ctx["ui"]
    r = ui.page.evaluate("""() => {
        const pic = document.getElementById('scrStage').getBoundingClientRect();
        const bar = document.getElementById('scrTools').getBoundingClientRect();
        const tap = document.querySelector('#scrSnd [data-snd=tap]').getBoundingClientRect();
        const others = [...document.querySelectorAll('#scrTools button, #scrTools input, #scrBadge button')]
            .filter(e => e.offsetParent && e.dataset.snd !== 'tap')
            .map(e => { const b = e.getBoundingClientRect(); return [e.id || e.dataset.snd, b.left, b.top, b.right, b.bottom]; });
        const hit = others.filter(o => tap.left < o[3] - 1 && o[1] < tap.right - 1 && tap.top < o[4] - 1 && o[2] < tap.bottom - 1).map(o => o[0]);
        return {onPicture: tap.left >= pic.left - 1 && tap.right <= pic.right + 1 && tap.top >= pic.top - 1 && tap.bottom <= pic.bottom + 1,
                centred: Math.abs((tap.left + tap.right) / 2 - (bar.left + bar.right) / 2) <= 2,
                hit, tap: [Math.round(tap.left), Math.round(tap.top), Math.round(tap.width), Math.round(tap.height)],
                pic: [Math.round(pic.left), Math.round(pic.top), Math.round(pic.width), Math.round(pic.height)],
                vw: innerWidth, scroll: document.documentElement.scrollWidth};
    }""")
    assert r["onPicture"] and r["centred"] and not r["hit"] and r["tap"][2] >= 44 and r["tap"][3] >= 36, json.dumps(r)
    assert r["scroll"] <= r["vw"] + 1, f"the page scrolls sideways: {r}"
    import os
    if os.environ.get("HIDFI_SHOTS"):   # look at it (tests/.out/tap-<width>.png)
        ui.page.screenshot(path=f"{os.environ['HIDFI_SHOTS']}/tap-{r['vw']}.png")


@then("the picture keeps moving")
def picture_moves(ctx):
    ui = ctx["ui"]
    ui.idle(800)
    r = ui.page.evaluate("""async () => {
        const v = document.getElementById('scrVideo'); let n = 0;
        const cb = () => { n++; v.requestVideoFrameCallback(cb); };
        v.requestVideoFrameCallback(cb);
        await new Promise(r => setTimeout(r, 2000));
        return {frames: n, paused: v.paused};
    }""")
    assert not r["paused"] and r["frames"] >= 10, f"the picture stopped: {r}"


@then("the sound plays through its own audio, and the picture's video was never unmuted or paused")
def ios_separate(ctx):
    r = ctx["ui"].page.evaluate("""() => { const w = SND.main;
        return {separate: w.out !== w.video, outTag: w.out.tagName, outMuted: w.out.muted, outPaused: w.out.paused,
                videoMuted: w.video.muted, videoPaused: w.video.paused,
                tracks: w.out.srcObject ? w.out.srcObject.getAudioTracks().length : 0}; }""")
    assert r == {"separate": True, "outTag": "AUDIO", "outMuted": False, "outPaused": False,
                 "videoMuted": True, "videoPaused": False, "tracks": 1}, r


@given(parsers.parse('a computer "{name}" is paired and running, and this dashboard is on it'))
def paired_here(ctx, browser, name):
    pc = _paired_with(ctx, browser, name)
    pc.sound["here"] = True       # D-38: the Companion saw this viewer come from its own address
