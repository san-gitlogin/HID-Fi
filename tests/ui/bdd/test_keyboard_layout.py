import pytest
from pytest_bdd import given, parsers, scenarios, then, when

from support import kb_sim, layouts

pytestmark = pytest.mark.ui
scenarios("features/keyboard_layout.feature")


def _push(ctx):
    ctx["sim"]._push({"event": "kb_layout", **ctx["sim"].kb.fields()})
    if ctx["ui"]:
        ctx["ui"].idle(200)


def _read(ctx, id_, without=""):
    sim = ctx["sim"]
    if sim.host_detected not in layouts.OS_BIT:
        sim.host_detected = "windows"
    os_ = sim.host_os()
    t = layouts.builtin()[id_, os_]
    cut = {c: k for c, k in layouts.cuts(t).items() if c.lower() not in without}
    assert sim.kb.from_companion(layouts.wire(t, cut), dict(kb_sim.known(os_))[id_])
    _push(ctx)


@given(parsers.parse('the computer\'s keyboard is "{id_}", read by the Companion'))
@when(parsers.parse('the computer\'s keyboard becomes "{id_}"'))
def companion_reads(ctx, id_):
    _read(ctx, id_)


@given(parsers.parse('the computer\'s keyboard has no key for "{letters}"'))
def no_key_for(ctx, letters):
    ctx["sim"].host_detected = "windows"
    _read(ctx, "fr", without=letters)


@given("that keyboard is tested")
@when("that keyboard is tested")
def tested(ctx):
    kb = ctx["sim"].kb
    kb.proven.add(kb.hash())
    _push(ctx)


@when("the board's cable leaves the computer")
def unplugged(ctx):
    ctx["sim"].kb.unplugged()
    _push(ctx)


@when(parsers.parse('I search the keyboards for "{text}"'))
def search(ctx, text):
    ctx["ui"].page.locator("#kb_q").fill(text)
    ctx["ui"].idle(150)


def _offered(ctx):
    return [r.locator("b").inner_text() for r in ctx["ui"].page.locator("#kb_l [data-kb]").all() if r.is_visible()]


@then(parsers.parse('the keyboards offered are "{names}"'))
def offered(ctx, names):
    assert _offered(ctx) == names.split(", ")


@when(parsers.parse('I pick the keyboard "{name}"'))
def pick(ctx, name):
    ctx["ui"].page.locator("#kb_l [data-kb]").filter(has_text=name).first.click()
    ctx["ui"].idle(300)


@when(parsers.parse("I wait {s:d} seconds"))
def wait(ctx, s):
    ctx["ui"].idle(s * 1000)


@when("I open the editor for a new saved PC")
def new_pc(ctx):
    ctx["ui"].page.locator("#btnPcNew").click()
    ctx["ui"].idle(300)


@then(parsers.parse('the saved PC "{name}" shows "{text}"'))
def pc_shows(ctx, name, text):
    row = ctx["ui"].page.locator("#pcList .item").filter(has_text=name)
    row.wait_for(timeout=4000)
    assert text in row.inner_text()


@when(parsers.parse("the board says a text stopped after {n:d} characters with {left:d} left, because the keyboard changed"))
def stopped(ctx, n, left):
    ctx["sim"]._push({"event": "type_done", "typed": n, "skipped": 0, "stopped": "layout", "left": left})


@when(parsers.parse('the board says the on-screen key "{key}" has no key'))
def no_key(ctx, key):
    ctx["sim"]._push({"event": "no_key", "key": key, "layout": "Italian"})
    ctx["ui"].idle(150)


@then(parsers.parse('the message "{text}" was shown once'))
def once(ctx, text):
    ctx["ui"].idle(300)
    assert sum(text in t for t in ctx["ui"].toasts_ever()) == 1, ctx["ui"].toasts_ever()


@then(parsers.parse('I never see the message "{text}"'))
def never_toast(ctx, text):
    ctx["ui"].idle(400)
    assert not any(text in t for t in ctx["ui"].toasts_ever()), ctx["ui"].toasts_ever()


@when(parsers.parse('I choose "{name}" as its sign-in keyboard'))
def sign_in_keyboard(ctx, name):
    ctx["ui"].page.locator("#pc_kb [data-pckb]").filter(has_text=name).click()
    ctx["ui"].idle(100)
