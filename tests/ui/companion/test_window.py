import json
"""Steps for features/window.feature: the Companion's window, driven as a
person would, in Chromium and WebKit (conftest.py)."""
import copy
import re

import pytest
from pytest_bdd import given, parsers, scenarios, then, when

pytestmark = pytest.mark.ui

scenarios("features/window.feature")

# Speed is measured alone, after the parallel phase (run.py, marker "timing").
# Marked here, not only by the feature's @timing tag: in a full run the
# dashboard's pytest_bdd_apply_tag (ui/bdd/conftest.py) handles every feature's
# tags and keeps none but known_issue as markers - so the tag alone put the
# scenario in the parallel phase on CI, while a run of this folder alone
# (which never loads that conftest) behaved.
test_fifty_boards_draw_and_update_quickly = pytest.mark.timing(test_fifty_boards_draw_and_update_quickly)  # noqa: F821

ADD = "ControlOrMeta"      # the add-to-selection key: Command on a Mac, Control elsewhere


def names(text):
    """'"a", "b" and "c"' -> ['a', 'b', 'c']."""
    return re.findall(r'"([^"]*)"', text)


def card(win, name):
    p = win.page
    c = p.locator(".card").filter(has=p.locator(".name span", has_text=re.compile("^" + re.escape(name) + "$")))
    assert c.count() == 1, f"{c.count()} cards named {name}"
    return c


def new_sent(win):
    s = win.sent
    got = s[getattr(win, "mark", 0):]
    win.mark = len(s)
    return got


# ---- given ----

@given(parsers.parse("the window is {w:d} px wide"))
def _width(win, w):
    win.width = w
    if win.page:
        win.page.set_viewport_size({"width": w, "height": win.height})


@given("the clock is 3 seconds after the last answer")
def _clock(win, states):
    # Playwright's clock takes seconds since the epoch.
    win.clock_at = (states["one-online"]["boards"][0]["latency"]["last_ok"] + 3000) / 1000


@given("the window is open in a browser, not the app")
def _browser(win):
    win.in_browser = True


@then(parsers.parse('the clipboard holds "{text}" where the browser lets a test read it'))
def _clipboard(win, text):
    if win.engine != "chromium":
        return      # WebKit gives a test no clipboard reading permission; the note above is its proof
    assert win.page.evaluate("navigator.clipboard.readText()") == text


@given("the person asked for reduced motion")
def _reduced(win):
    win.reduced = True


# ---- when ----

@when(parsers.re(r'the app shows "(?P<state>[^"]+)"'))
def _show(win, state):
    p = win.open()
    # Which cards started their entry animation (a slow machine may finish it
    # before a test looks).
    p.evaluate("""() => { if (!window.__anim) { window.__anim = [];
        document.addEventListener('animationstart', e => e.target.dataset && e.target.dataset.mac
          && window.__anim.push(e.target.dataset.mac), true); } }""")
    win.show(state)
    win.page.wait_for_timeout(30)


@when(parsers.re(r'the app shows "(?P<state>[^"]+)" with every round trip 10 ms slower'))
def _show_slower(win, state):
    win.page.evaluate("for (const [,r] of __S.cards) r.e.__mark = 1")
    d = copy.deepcopy(win.states[state])
    for c in d["boards"]:
        if c["latency"] and c["latency"]["ms"] is not None:
            c["latency"]["ms"] += 10
            c["latency"]["last"] += 10
    win.show(state, d)


@when(parsers.re(r'the app shows "(?P<state>[^"]+)" (?P<n>\d+) times with new round trips'))
def _show_many(win, state, n):
    n = int(n)
    times = []
    for i in range(n):
        d = copy.deepcopy(win.states[state])
        for c in d["boards"]:
            if c["latency"] and c["latency"]["ms"] is not None:
                c["latency"]["ms"] = (c["latency"]["ms"] + 7 * (i + 1)) % 240
        win.show(state, d)
        times.append(win.page.evaluate("__S.lastRender"))
    win.update_times = times


@when(parsers.parse('I click "{label}" on "{name}"'))
def _click_on(win, label, name):
    b = card(win, name).get_by_role("button", name=label, exact=True)
    assert b.count() == 1, f"{b.count()} buttons {label!r} on {name}"
    b.click()


@when(parsers.parse('I click "{label}" in the selection bar'))
def _click_bar(win, label):
    win.page.locator("#bulk").get_by_role("button", name=label, exact=True).click()


@when(parsers.re(r'I click "(?P<label>[^"]+)"$'))
def _click(win, label):
    b = win.page.get_by_role("button", name=label, exact=True)
    assert b.count() == 1, f"{b.count()} buttons {label!r}"
    b.click()


@when(parsers.parse('I click the switch "{label}"'))
def _switch(win, label):
    win.page.get_by_role("switch", name=label, exact=True).click()


@when(parsers.parse('I click the card "{name}"'))
def _click_card(win, name):
    card(win, name).locator(".statusline").click()


@when(parsers.parse('I click the card "{name}" holding the add key'))
def _click_card_add(win, name):
    card(win, name).locator(".statusline").click(modifiers=[ADD])


@when(parsers.parse('I click the card "{name}" holding Shift'))
def _click_card_shift(win, name):
    card(win, name).locator(".statusline").click(modifiers=["Shift"])


@when(parsers.parse('I tick the box of "{name}"'))
def _tick(win, name):
    card(win, name).locator("[data-role=sel]").click()


@when("I select every card with Command or Control A")
def _select_all(win):
    win.page.locator("#grid .card").first.locator(".statusline").click()
    win.page.keyboard.press(f"{ADD}+a")


@when(parsers.parse('I open the details of "{name}"'))
@when(parsers.parse('I close the details of "{name}"'))
def _details(win, name):
    card(win, name).locator("[data-role=more]").click()
    # They slide for a quarter of a second: a click meanwhile lands where the button was (1 in 90 on a busy Mac).
    card(win, name).evaluate("e => Promise.all(e.getAnimations({subtree: true}).filter(a => a instanceof CSSTransition)"
                             ".map(a => a.finished.catch(() => 0)))")


@when(parsers.parse('I copy "{key}" of "{name}"'))
def _copy(win, key, name):
    card(win, name).get_by_role("button", name=f"Copy {key}", exact=True).click()


@when(parsers.parse('I answer "{answer}"'))
def _answer(win, answer):
    win.page.locator("#scrim .dialog").get_by_role("button", name=answer, exact=True).click()


@when(parsers.parse('I press "{key}"'))
def _press(win, key):
    win.prev_focus = win.page.evaluate("visible().indexOf(document.activeElement && document.activeElement.dataset.mac)")
    win.page.keyboard.press(key)


@when(parsers.parse('I filter "{label}"'))
def _filter(win, label):
    win.page.locator("#filter button", has_text=re.compile("^" + re.escape(label) + r" \d+$")).click()


@when(parsers.parse('I put the focus on "{label}" of "{name}"'))
def _focus_btn(win, label, name):
    card(win, name).get_by_role("button", name=label, exact=True).focus()


@when(parsers.parse('I put the focus on the card "{name}"'))
def _focus_card(win, name):
    card(win, name).focus()


@when("5 seconds pass")
def _pass(win):
    win.page.clock.run_for(5000)


# ---- then: fits ----

@then("nothing scrolls sideways and no text is cut off")
def _fits(win):
    r = win.page.evaluate("""() => {
      const out = {side: document.scrollingElement.scrollWidth - innerWidth, cut: []};
      for (const e of document.querySelectorAll('.btn,.chip,.chip .t,.mini h3,.mini .where,.name span,.pill,.seg button,.switch,.link,.lat,#bcount')) {
        if (!e.offsetParent || e.closest('.details') && !e.closest('.card.open')) continue;
        if (e.scrollWidth > e.clientWidth + 1) out.cut.push(e.textContent.trim().slice(0, 40));
      }
      return out;
    }""")
    assert r["side"] <= 0, f"scrolls sideways by {r['side']} px"
    assert not r["cut"], f"cut off: {r['cut']}"


@then("every button is inside its card or panel and at least 34 px tall")
def _buttons(win):
    bad = win.page.evaluate("""() => {
      const out = [];
      for (const b of document.querySelectorAll('.btn,.switch,.link')) {
        if (!b.offsetParent || b.closest('.details') && !b.closest('.card.open') || b.closest('#bulk:not(.on)')) continue;
        const r = b.getBoundingClientRect(), box = b.closest('.upd,.zone,.card,.mini,.banner,.computer,.notes,#bulk,.dialog');
        const p = box && box.getBoundingClientRect();
        if (r.height < 34) out.push(b.textContent.trim() + ': ' + Math.round(r.height) + ' px tall');
        if (p && (r.left < p.left - 1 || r.right > p.right + 1)) out.push(b.textContent.trim() + ': outside its ' + box.className);
      }
      return out;
    }""")
    assert not bad, bad


@then("the page reported no error")
def _no_error(win):
    assert not win.errors, win.errors


@then(parsers.parse("the boards are in {n:d} column(s)"))
def _columns(win, n):
    cols = win.page.evaluate("getComputedStyle(document.getElementById('grid')).gridTemplateColumns.split(' ').length")
    assert cols == n


# ---- then: what it says ----

@then(parsers.parse('the card "{name}" reads "{label}"'))
def _reads(win, name, label):
    assert card(win, name).locator(".st").inner_text() == label


@then(parsers.parse('the card "{name}" shows "{text}"'))
def _shows(win, name, text):
    t = card(win, name).inner_text()
    assert text in t, f"{text!r} not in {t!r}"


@then(parsers.parse('the round trip of "{name}" reads "{text}" and is {quality}'))
def _rtt(win, name, text, quality):
    lat = card(win, name).locator(".lat")
    assert lat.is_visible() and lat.inner_text().strip() == text, lat.inner_text()
    assert quality in lat.get_attribute("class").split(), lat.get_attribute("class")


@then(parsers.parse('the card "{name}" has no round trip'))
def _no_rtt(win, name):
    assert not card(win, name).locator(".lat").is_visible()


@then(parsers.parse('this computer reads "{text}"'))
def _computer(win, text):
    assert text in win.page.locator(".computer").inner_text()


@then(parsers.parse('the card "{name}" shows the code "{code}"'))
def _code(win, name, code):
    assert card(win, name).locator(".digits").inner_text() == code


def order(win):
    return win.page.evaluate("[...document.querySelectorAll('#grid .card .name span')].map(e => e.textContent)")


@then(parsers.parse('the first card is "{name}"'))
def _first(win, name):
    assert order(win)[0] == name, order(win)


@then(parsers.parse('the last card is "{name}"'))
def _last(win, name):
    assert order(win)[-1] == name, order(win)


@then(parsers.parse("the counts read {which}"))
def _counts(win, which):
    t = win.page.locator("#counts").inner_text()
    for n in names(which):
        assert n in t, f"{n!r} not in {t!r}"


@then(parsers.parse('the window reads "{text}"'))
def _window_reads(win, text):
    t = win.page.locator("body").inner_text()
    assert text in t, f"{text!r} not on the page"


@then(parsers.parse('the window does not read "{text}"'))
def window_not_reads(win, text):
    assert text.lower() not in win.page.locator("body").inner_text().lower()


@then(parsers.parse("there are {n:d} steps and no card"))
def _steps(win, n):
    assert win.page.locator(".empty li").count() == n
    assert win.page.locator(".card").count() == 0


@then("nothing in the page ran from a name")
def _no_xss(win):
    assert win.page.evaluate("window.__pwned") is None
    assert win.page.locator("#grid img, .computer script").count() == 0


@then(parsers.parse('the card "{name}" has the button "{label}"'))
def _has_button(win, name, label):
    assert card(win, name).get_by_role("button", name=label, exact=True).is_visible()


@then(parsers.parse('the card "{name}" has no button "{label}" in view'))
def _no_button(win, name, label):
    c = card(win, name)
    b = c.get_by_role("button", name=label, exact=True, include_hidden=True)
    assert b.count() == 1, "it is there - under Details"
    assert b.evaluate("b => !!b.closest('.details')") and "open" not in (c.get_attribute("class") or "").split()


@then(parsers.parse('there is a banner "{title}"'))
def _banner(win, title):
    assert title in win.page.locator("#banners").inner_text()


@then(parsers.parse('no card mentions "{text}"'))
def _no_mention(win, text):
    for t in win.page.locator(".card").all_inner_texts():
        assert text not in t, t


@then(parsers.parse('the switch "{a}" is on and "{b}" is off'))
def _switches(win, a, b):
    p = win.page
    assert p.get_by_role("switch", name=a, exact=True).get_attribute("aria-checked") == "true"
    assert p.get_by_role("switch", name=b, exact=True).get_attribute("aria-checked") == "false"


@then(parsers.parse('"{label}" cannot be clicked'))
def _disabled(win, label):
    assert win.page.get_by_role("button", name=label, exact=True).is_disabled()


@then(parsers.parse('the details of "{name}" read "{key}" as "{value}"'))
def _detail(win, name, key, value):
    got = card(win, name).evaluate("""(c, k) => {
      for (const dt of c.querySelectorAll('dt')) if (dt.textContent === k) return dt.nextElementSibling.querySelector('span').textContent;
      return null; }""", key)
    assert got == value, f"{key}: {got!r}"


@then(parsers.parse('the details of "{name}" are {how}'))
def _details_state(win, name, how):
    c = card(win, name)
    is_open = "open" in (c.get_attribute("class") or "").split()
    assert is_open == (how == "open")
    assert c.locator("[data-role=more]").get_attribute("aria-expanded") == ("true" if is_open else "false")


# ---- recovery mode ----

@when(parsers.re(r"the app answers (?P<j>\{.*\})$"))
def _rec_answer(win, j):
    win.page.evaluate("j => window.recDone(j)", json.loads(j))


@when(parsers.parse('I type "{text}" into "{placeholder}" on "{name}"'))
def _type_into(win, text, placeholder, name):
    f = card(win, name).get_by_placeholder(placeholder, exact=True)
    assert f.count() == 1, f"{f.count()} fields {placeholder!r} on {name}"
    f.fill(text)


@then(parsers.re(r"the app is asked for recovery (?P<j>\{.*\})$"))
def _rec_asked(win, j):
    got = [m for m in new_sent(win) if m.startswith("rec:")]
    assert [json.loads(m[4:]) for m in got] == [json.loads(j)], got


@then("the app is not asked for recovery")
def _rec_not_asked(win):
    got = [m for m in new_sent(win) if m.startswith("rec:")]
    assert not got, got


@then(parsers.parse('the card "{name}" does not show "{text}"'))
def _not_shows(win, name, text):
    t = card(win, name).inner_text()
    assert text not in t, f"{text!r} is shown: {t!r}"


@then(parsers.parse('the card "{name}" has no button "{label}"'))
def _no_button(win, name, label):
    assert card(win, name).get_by_role("button", name=label, exact=True).count() == 0


@then(parsers.parse('the card "{name}" has no field "{placeholder}"'))
def _no_field(win, name, placeholder):
    assert card(win, name).get_by_placeholder(placeholder, exact=True).count() == 0


# ---- then: what the app is asked ----

@then(parsers.re(r'the app is asked (?P<which>"[^"]+"(?:(?:, | and )"[^"]+")*)(?P<only> only)?$'))
def _asked(win, which, only):
    got = new_sent(win)
    want = names(which)
    for w in want:
        assert w in got, f"{w!r} not in {got}"
    if only or len(want) > 1:
        assert sorted(got) == sorted(want), got


@then("the app was asked nothing")
def _asked_nothing(win):
    assert new_sent(win) == []


@then(parsers.parse('a note says "{text}"'))
def _toast(win, text):
    # Copying is asynchronous: the note comes when the clipboard answered.
    win.page.wait_for_function("t => document.getElementById('toast').classList.contains('on') && "
                               "document.getElementById('toast').textContent.includes(t)", arg=text, timeout=3000)


@then(parsers.re(r'a dialog asks "(?P<title>[^"]+)" naming (?P<who>.+)$'))
def _dialog(win, title, who):
    p = win.page
    assert "on" in p.locator("#scrim").get_attribute("class").split()
    assert p.locator("#dt").inner_text() == title
    body = p.locator("#dbody").inner_text()
    for n in names(who):
        assert n in body, f"{n} not named in {body!r}"
    assert p.evaluate("document.activeElement.id") == "dno", "the safe answer has the focus"


@then("no dialog is open")
def _no_dialog(win):
    assert "on" not in (win.page.locator("#scrim").get_attribute("class") or "").split()


@then(parsers.parse('the focus is back on "{label}"'))
def _focus_back(win, label):
    assert win.page.evaluate("document.activeElement.textContent") == label


# ---- then: selection ----

def selected(win):
    return win.page.evaluate("[...document.querySelectorAll('.card[aria-selected=true] .name span')].map(e => e.textContent)")


@then(parsers.parse('only "{name}" is selected'))
def _only(win, name):
    assert selected(win) == [name], selected(win)


@then(parsers.re(r'"(?P<a>[^"]+)" and "(?P<b>[^"]+)" are selected$'))
def _two(win, a, b):
    assert sorted(selected(win)) == sorted([a, b]), selected(win)


@then(parsers.parse("{n:d} cards are selected"))
def _n_selected(win, n):
    assert win.page.evaluate("__S.sel.size") == n, selected(win)


@then("nothing is selected")
def _none(win):
    assert win.page.evaluate("__S.sel.size") == 0 and selected(win) == []


@then(parsers.parse('the selection bar reads "{text}"'))
def _bar(win, text):
    assert "on" in win.page.locator("#bulk").get_attribute("class").split()
    assert win.page.locator("#bcount").inner_text() == text


@then("the selection bar is hidden")
def _bar_hidden(win):
    assert "on" not in (win.page.locator("#bulk").get_attribute("class") or "").split()


@then(parsers.re(r'the selection bar offers (?P<which>.+?)(?P<only> only)?$'))
def _offers(win, which, only):
    got = win.page.locator("#bacts button").all_inner_texts()
    assert got == names(which), got


@then(parsers.re(r'"(?P<name>[^"]+)" has the focus'))
def _focus(win, name):
    assert win.page.evaluate("document.activeElement.querySelector && (document.activeElement.querySelector('.name span')||{}).textContent") == name


@then("the card below has the focus")
def _below(win):
    r = win.page.evaluate("""() => ({i: visible().indexOf(document.activeElement.dataset.mac), n: visible().length,
        cols: getComputedStyle(document.getElementById('grid')).gridTemplateColumns.split(' ').length})""")
    assert r["i"] == min(r["n"] - 1, win.prev_focus + r["cols"]), r


@then(parsers.parse('"{label}" of "{name}" has the focus'))
def _btn_focus(win, label, name):
    assert card(win, name).get_by_role("button", name=label, exact=True).evaluate("b => b === document.activeElement")


@then("no card was built again")
def _kept(win):
    assert win.page.evaluate("[...__S.cards.values()].every(r => r.e.__mark === 1)")


@then(parsers.parse('the card "{name}" arrives with an animation'))
def _arrives(win, name):
    mac = card(win, name).get_attribute("data-mac")
    win.page.wait_for_function("m => (window.__anim || []).includes(m)", arg=mac, timeout=3000)


# ---- then: filter ----

@then(parsers.parse("the filter reads {which}"))
def _filter_reads(win, which):
    assert win.page.locator("#filter button").all_inner_texts() == names(which)


@then(parsers.parse("{n:d} cards are shown"))
def _shown(win, n):
    assert win.page.locator("#grid .card").count() == n


@then("there is no filter")
def _no_filter(win):
    assert not win.page.locator("#filter").is_visible()


# ---- then: fast, accessible, calm ----

def _timed_here(win):
    # Speed is judged in the engines the window runs in: Chromium (WebView2 on
    # Windows; Linux's browsers) everywhere, WebKit on macOS. Playwright's Linux
    # WebKit is another port, software-rendered, that no person runs it in; the
    # real engines are also timed by companion/tests/window_real.py.
    import platform
    if win.engine == "webkit" and platform.system() != "Darwin":
        pytest.skip("WebKit's speed is judged on macOS, where the window runs in it")


@given("the window counts the clocks it makes")
def _count_clocks(win):
    # The first one takes Windows 80 ms, and each toLocaleTimeString makes its own (GitHub's Windows, 2027-01-01)
    win.open().evaluate("""() => { const D = Intl.DateTimeFormat; window.__clocks = 0; window.__own = 0;
        Intl.DateTimeFormat = function (...a) { window.__clocks++; return new D(...a); };
        const t = Date.prototype.toLocaleTimeString; window.__right = d => t.call(d, [], {hour: "2-digit", minute: "2-digit"});
        for (const k of ["toLocaleTimeString", "toLocaleString", "toLocaleDateString"]) {
            const was = Date.prototype[k]; Date.prototype[k] = function (...a) { window.__own++; return was.apply(this, a); }; } }""")


@then("it has made 1 clock and the times are right")
def _one_clock(win):
    assert win.page.evaluate("[window.__clocks, window.__own]") == [1, 0]
    at = next(n["last"]["at"] for n in win.states["minis-last-request"]["minis"]["nodes"] if n["last"])
    right = win.page.evaluate("s => window.__right(new Date(s * 1000))", at)
    assert right in win.page.evaluate("document.body.innerText + document.body.textContent"), right


@then(parsers.parse("drawing took under {ms:d} ms"))
def _draw_time(win, ms):
    _timed_here(win)
    t = win.page.evaluate("__S.lastRender")
    assert t < ms, f"{t:.1f} ms"


@then("each update fits in one frame of a 60 Hz screen")
def _update_time(win):
    _timed_here(win)
    # 16.7 ms is the whole frame: an update inside it never drops one.
    assert max(win.update_times) < 16.7, [round(t, 1) for t in win.update_times]


@then("every button has an accessible name")
def _names(win):
    bad = win.page.evaluate("""() => [...document.querySelectorAll('button')].filter(b =>
        !(b.getAttribute('aria-label') || b.textContent.trim())).map(b => b.outerHTML.slice(0, 80))""")
    assert not bad, bad


@then("the grid is a list where several can be selected")
def _listbox(win):
    g = win.page.locator("#grid")
    assert g.get_attribute("role") == "listbox" and g.get_attribute("aria-multiselectable") == "true"


@then("every card says its board and state")
def _card_labels(win):
    for c in win.page.locator("#grid .card").all():
        label = c.get_attribute("aria-label")
        assert c.get_attribute("role") == "option" and label.startswith("HID-Fi ") and ", " in label, label
        assert c.get_attribute("aria-selected") in ("true", "false")


@then("the switches say whether they are on")
def _switch_state(win):
    for s in win.page.get_by_role("switch").all():
        assert s.get_attribute("aria-checked") in ("true", "false")


@then("nothing on the page moves")
def _calm(win):
    moving = win.page.evaluate("""() => [...document.querySelectorAll('*')].filter(e => {
        const s = getComputedStyle(e);
        return (s.animationName !== 'none' && parseFloat(s.animationDuration) > 0) ||
               s.transitionDuration.split(',').some(d => parseFloat(d) > 0);
      }).map(e => e.className || e.tagName).slice(0, 5)""")
    assert not moving, moving


# ---- factory reset (docs/FACTORY_RESET.md) ----

@given("the window's clock can be fast-forwarded")
def _fr_clock(win):
    import time
    win.clock_at = time.time()


@when(parsers.parse("{n:d} seconds pass in the window"))
def _fr_pass(win, n):
    win.page.clock.run_for(n * 1000)


def _dialog(win):
    return win.page.locator("#frscrim")


@then(parsers.parse('the factory-reset dialog reads "{text}"'))
def _fr_reads(win, text):
    assert _dialog(win).is_visible(), "the factory-reset dialog is not open"
    assert text in _dialog(win).inner_text(), _dialog(win).inner_text()


@then("the factory-reset dialog is closed")
def _fr_closed(win):
    assert not _dialog(win).is_visible()


@when(parsers.parse('I tick "{label}" in the dialog'))
def _fr_tick(win, label):
    _dialog(win).get_by_label(label).check()


@when(parsers.parse('I click "{label}" in the dialog'))
def _fr_click(win, label):
    _dialog(win).get_by_role("button", name=label, exact=True).click()


@when("I click the dialog's background")
def _fr_bg(win):
    win.page.locator("#frscrim").click(position={"x": 5, "y": 5})


@then(parsers.parse('the dialog has the button "{label}"'))
def _fr_has(win, label):
    assert _dialog(win).get_by_role("button", name=label, exact=True).count() == 1


@then(parsers.parse('the dialog has no button "{label}"'))
def _fr_has_not(win, label):
    assert _dialog(win).get_by_role("button", name=label, exact=True).count() == 0


@then(parsers.parse('the dialog\'s "{label}" cannot be clicked'))
def _fr_disabled(win, label):
    assert _dialog(win).get_by_role("button", name=label, exact=True).is_disabled()


@then(parsers.parse('the app is sent "{msg}"'))
def _fr_sent(win, msg):
    assert msg in win.sent, win.sent


@then(parsers.parse('the app is not sent "{msg}"'))
def _fr_not_sent(win, msg):
    assert msg not in win.sent, win.sent


@then(parsers.re(r'the step "(?P<label>[^"]+)" (?P<how>is done|is under way|is to come|failed)'))
def _fr_step(win, label, how):
    want = {"is done": "done", "is under way": "doing", "is to come": "todo", "failed": "failed"}[how]
    li = _dialog(win).locator(".frsteps li", has_text=label)
    assert li.count() == 1 and li.get_attribute("data-s") == want, (label, li.get_attribute("data-s") if li.count() else None)



@then(parsers.parse('the card "{name}" has a select box titled "{title}"'))
def _sel_titled(win, name, title):
    # An unlabelled box on hover read as a glitch (the owner's screenshot, 2026-12-16).
    s = card(win, name).locator(".sel")
    assert s.get_attribute("title") == title and s.get_attribute("aria-label") == title
    assert s.is_visible() or s.evaluate("e => getComputedStyle(e).display") != "none"


def _wifi_chip(win, name):
    return card(win, name).locator(".chip.wifi")


@then(parsers.parse('the card "{name}" has the WiFi chip "{text}" saying "{title}"'))
def _wifi_chip_says(win, name, text, title):
    c = _wifi_chip(win, name)
    assert c.count() == 1, f"{name}: {c.count()} WiFi chips"
    assert c.inner_text().strip() == text
    assert title in (c.get_attribute("title") or ""), c.get_attribute("title")
    assert title in (c.get_attribute("aria-label") or ""), "said to screen readers too"


@then(parsers.parse('the WiFi chip on "{name}" warns'))
def _wifi_chip_warns(win, name):
    assert "warn" in (_wifi_chip(win, name).get_attribute("class") or "")


@then(parsers.parse('the WiFi chip on "{name}" shows its name as text and fits the card'))
def _wifi_chip_text(win, name):
    c = _wifi_chip(win, name)
    assert c.locator("b").count() == 0, "a network name is never page markup"
    assert "<b>upstairs</b>" in c.inner_text()
    chip = c.bounding_box()
    box = card(win, name).bounding_box()
    assert chip["x"] + chip["width"] <= box["x"] + box["width"] + 0.5, (chip, box)
    assert win.page.evaluate("e => e.scrollWidth > e.clientWidth", c.locator(".t").element_handle()), "a long name is cut with ..."


@then(parsers.parse('the card "{name}" has no WiFi chip'))
def _wifi_chip_none(win, name):
    assert _wifi_chip(win, name).count() == 0


def _ren(win, name):
    return card(win, name).locator(".ren")


@when(parsers.parse('I give "{name}" the name "{text}"'))
def _give_name(win, name, text):
    f = _ren(win, name).locator("input")
    f.fill(text)
    f.press("Enter")
    win.page.wait_for_timeout(100)


@then(parsers.parse('the app is sent the name "{text}" for "{mac}"'))
def _sent_name(win, text, mac):
    want = "name:" + mac + ":" + json.dumps(text, ensure_ascii=False)   # as JSON.stringify writes it
    assert want in win.sent, win.sent


@then(parsers.parse('the app is sent the computer\'s name for "{mac}"'))
def _sent_pc_name(win, mac):
    pc = win.page.evaluate("S.m.computer.name")
    assert pc and ("name:" + mac + ":" + json.dumps(pc[:64], ensure_ascii=False)) in win.sent, win.sent


@then(parsers.parse('the name box on "{name}" says "{text}"'))
def _ren_says(win, name, text):
    t = _ren(win, name).locator(".rmsg").text_content()   # the details may be folded
    assert text in t, t


@then(parsers.parse('the name box on "{name}" cannot be saved'))
def _ren_no_save(win, name):
    assert _ren(win, name).get_by_role("button", name="Save").is_disabled()


@then(parsers.parse('the name box on "{name}" cannot be used and says "{text}"'))
def _ren_disabled(win, name, text):
    r = _ren(win, name)
    assert r.locator("input").is_disabled() and r.get_by_role("button", name="Save", include_hidden=True).is_disabled()
    assert text in r.locator(".rmsg").text_content()


@when(parsers.parse('I tap the name link "{label}" on "{name}"'))
def _ren_link(win, label, name):
    _ren(win, name).get_by_role("button", name=re.compile("^" + re.escape(label))).click()
    win.page.wait_for_timeout(100)


@then(parsers.parse('the app is sent a cleared name for "{mac}"'))
def _sent_cleared(win, mac):
    assert f'name:{mac}:""' in win.sent, win.sent


@then("the phone code is not shown")
def _pk_hidden(win):
    assert not win.page.locator("#pkqr").is_visible()


@then("the phone code is shown, black on white, at least 160 pixels wide")
def _pk_shown(win):
    q = win.page.locator("#pkqr")
    assert q.is_visible()
    box = q.locator("svg").bounding_box()
    assert box and box["width"] >= 160 and abs(box["width"] - box["height"]) < 2, box
    assert win.page.evaluate("getComputedStyle(document.getElementById('pkqr')).backgroundColor") == "rgb(255, 255, 255)"
    assert q.locator("path[fill='#000']").count() == 1


@then("the phone code, as drawn, decodes to the address shown under it")
def _pk_decodes(win):
    # Pixels, not the model: what a phone camera would see (OpenCV's decoder; macOS Vision agreed, 2026-12-18).
    cv2 = pytest.importorskip("cv2")
    import numpy as np
    png = win.page.locator("#pkqr").screenshot()
    img = cv2.imdecode(np.frombuffer(png, np.uint8), cv2.IMREAD_GRAYSCALE)
    img = cv2.copyMakeBorder(img, 20, 20, 20, 20, cv2.BORDER_CONSTANT, value=255)
    got, _, _ = cv2.QRCodeDetector().detectAndDecode(img)
    assert got and got == win.page.inner_text("#pkurl").strip(), (got, win.page.inner_text("#pkurl"))


@when(parsers.parse('I tap Save in the name box on "{name}"'))
def _ren_save(win, name):
    _ren(win, name).get_by_role("button", name="Save").click()
    win.page.wait_for_timeout(100)


@then(parsers.re(r'the switch "(?P<a>[^"]+)" is (?P<how>on|off)$'))
def _one_switch(win, a, how):
    assert win.page.get_by_role("switch", name=a, exact=True).get_attribute("aria-checked") == ("true" if how == "on" else "false")


@then(parsers.parse('the app is asked to copy a text with "{a}" and "{b}"'))
def _asked_copy(win, a, b):
    got = [m for m in new_sent(win) if m.startswith("copy:")]
    assert len(got) == 1 and a in got[0] and b in got[0], got


# ---- Minis ----

def mini(win, name):
    m = win.page.get_by_role("article", name=name, exact=True)
    assert m.count() == 1, f"{m.count()} Minis named {name!r}"
    return m


def mini_sent(win):
    return [json.loads(m[5:]) for m in win.sent if m.startswith("mini:")]


@when(parsers.parse('I write "{text}" as the {field} of the Mini "{name}"'))
def _mini_write(win, text, field, name):
    mini(win, name).get_by_label(field.capitalize(), exact=True).fill(text)


@when(parsers.parse('I click "{label}" on the Mini "{name}"'))
def _mini_click(win, label, name):
    mini(win, name).get_by_role("button", name=label, exact=True).click()


@when(parsers.parse('the app says "{text}" about a Mini'))
def _mini_said(win, text):
    d = copy.deepcopy(win.states["minis-many"])
    d["minis"]["said"] = {"no": 1, "good": True, "text": text}
    win.show("minis-many", d)


@then(parsers.parse('the Mini "{name}" shows "{text}"'))
def _mini_shows(win, name, text):
    assert text in mini(win, name).inner_text()


@then(parsers.parse('the Mini "{name}" has no button "{label}"'))
def _mini_no_button(win, name, label):
    assert mini(win, name).get_by_role("button", name=label, exact=True).count() == 0


@then(parsers.parse('the {field} of the Mini "{name}" is "{text}"'))
@then(parsers.re(r'the (?P<field>name|room) of the Mini "(?P<name>[^"]+)" is "(?P<text>)"$'))
def _mini_field(win, field, name, text):
    assert mini(win, name).get_by_label(field.capitalize(), exact=True).input_value() == text


@then(parsers.parse('"{label}" on the Mini "{name}" cannot be clicked'))
def _mini_off(win, label, name):
    assert mini(win, name).get_by_role("button", name=label, exact=True).is_disabled()


@then(parsers.re(r"the app is asked about a Mini (?P<j>\{.*\})$"))
def _mini_asked(win, j):
    assert mini_sent(win) == [json.loads(j)]


@then("the app is asked nothing about a Mini")
def _mini_nothing(win):
    assert mini_sent(win) == []


@then(parsers.re(r"the app is asked last about a Mini (?P<j>\{.*\})$"))
def _mini_asked_last(win, j):
    assert mini_sent(win)[-1] == json.loads(j)


@when(parsers.parse('I open the details of the Mini "{name}"'))
def _mini_details(win, name):
    m = mini(win, name)
    m.get_by_role("button", name="Details", exact=True).click()
    m.get_by_role("button", name="Copy MAC").wait_for()
    win.page.wait_for_timeout(300)      # it unfolds


@when(parsers.parse('I open "{summary}"'))
def _open_fold(win, summary):
    win.page.locator("summary", has_text=summary).click()


@when(parsers.parse('I show the Minis "{which}"'))
def _mini_segment(win, which):
    win.page.locator("#mseg").get_by_role("button", name=re.compile(f"^{which} [0-9]+$")).click()


@when(parsers.parse("the app shows {n:d} Minis"))
def _thousands(win, n):
    d = copy.deepcopy(win.states["minis-47"])
    one = next(x for x in d["minis"]["nodes"] if x["is"] == "there")
    d["minis"]["nodes"] = [{**one, "node": i, "mac": f"0A0B0C{i:06X}", "name": f"Mini {i}"} for i in range(1, n + 1)]
    win.show("minis-47", d)


@then(parsers.parse("at most {n:d} Minis are drawn"))
def _drawn(win, n):
    assert 0 < win.page.locator("#mgrid > .mini").count() <= n


@when("I scroll to the end again and again")
def _scroll(win):
    was = -1
    for _ in range(200):
        now = win.page.evaluate("async () => { scrollTo(0, 1e9); await new Promise(r => requestAnimationFrame(() => setTimeout(r, 30))); return document.querySelectorAll('#mgrid > .mini').length }")
        if now == was:
            return
        was = now


@then(parsers.parse('the last Mini is "{name}"'))
def _last_mini(win, name):
    assert win.page.locator("#mgrid > .mini h3").last.inner_text() == name


@then("nothing about Minis is shown")
def _mini_none(win):
    assert not win.page.locator("#minis").is_visible()


@then("the window is not closed")
def _not_closed(win):
    assert "close" not in win.sent


@then(parsers.parse('a short message says "{text}"'))
def _toast(win, text):
    assert "on" in win.page.locator("#toast").get_attribute("class").split()
    assert win.page.locator("#toast").inner_text() == text


@then("there is no short message")
def _no_toast(win):
    assert "on" not in (win.page.locator("#toast").get_attribute("class") or "").split()


@then("the button for the second HID-Fi cannot be clicked")
def _mini_second(win):
    assert win.page.locator("[data-role=minijoin]").is_disabled()
    assert win.page.locator("#mgrid > .mini h3").all_inner_texts()[-1] == "Add another HID-Fi"


@then(parsers.parse('the first Mini card is "{name}"'))
def _mini_first(win, name):
    assert win.page.locator("#mgrid > .mini h3").first.inner_text() == name


@then(parsers.parse('the Minis stand in the order "{names}"'))
def _mini_order(win, names):
    assert win.page.locator("#mgrid > .mini h3").all_inner_texts() == names.split(", ")


@when(parsers.parse('I click the first "{label}"'))
def _click_first(win, label):
    win.page.locator("#mgrid").get_by_role("button", name=label, exact=True).first.click()


HOME_FILE = b"HIDFI-HOME1 not a real one"


@when(parsers.parse('I choose a saved home and the code "{code}"'))
def _choose_home(win, code):
    win.page.locator("#mfile").set_input_files({"name": "x.hidfi-home", "mimeType": "application/octet-stream", "buffer": HOME_FILE})
    win.page.get_by_label("Its code").fill(code)


@then(parsers.re(r'the app is given the saved home with the code "(?P<code>[^"]+)", and it replaces (?P<what>nothing|the one here)$'))
def _given_home(win, code, what):
    import base64
    win.page.wait_for_function("__sent.some(m => m.startsWith('mini:'))")
    assert mini_sent(win) == [{"op": "open_home", "file": base64.b64encode(HOME_FILE).decode(), "code": code, "replace": what != "nothing"}]
    assert win.page.get_by_label("Its code").input_value() == "", "the code does not stay on the page"


@when("the file has been read")
def _file_read(win):
    win.page.locator("#scrim.on").wait_for()


@then(parsers.parse('the first Mini is "{name}"'))
def _first_mini(win, name):
    assert win.page.locator("#mgrid > .mini h3").first.inner_text() == name


@when(parsers.parse('I look for the Mini "{words}"'))
def _find_mini(win, words):
    win.page.get_by_role("searchbox").fill(words)


@then(parsers.parse('the Minis shown are "{names}"'))
def _shown_minis(win, names):
    assert win.page.locator("#mgrid > .mini:visible h3").all_inner_texts() == names.split(", ")


@then(parsers.parse("{n:d} Minis are shown"))
def _count_minis(win, n):
    assert win.page.locator("#mgrid > .mini:visible").count() == n


@then("there is no search for Minis")
def _no_search(win):
    assert not win.page.locator("#mfind").is_visible()
