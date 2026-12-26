"""Steps for features/any_language.feature: the stand-in Companion (support/fake_pc.py) takes letters as server.rs `insert`."""
import pytest
from pytest_bdd import given, parsers, scenarios, then, when

from support import companion_sim as cs
from support.fake_pc import FakePc

pytestmark = pytest.mark.ui
scenarios("features/any_language.feature")


def _pc(ctx, browser, name, inserts=None, behaviour="live", held=False):
    sim, pcs = ctx["sim"], ctx["notes"].setdefault("ask_pcs", {})       # conftest closes them
    app = cs.FakeApp(sim.comp, name=name, ip=f"192.168.1.{40 + len(pcs)}")
    pc = pcs[name] = FakePc(browser, app, behaviour)
    pc.inserts, pc.insert_held = inserts, held
    with sim.lock:
        app.hello()
        sim.comp.command("companion_pair", {"id": app.id}, "serial")
        app.advance()
        sim.comp.command("companion_pair", {"id": app.id, "code": app.code}, "serial")
        app.beat()
    pc.serve(ctx["ui"].page)


@given(parsers.parse('a computer "{name}" that takes letters is paired and running'))
def takes(ctx, browser, name):
    _pc(ctx, browser, name, "")


@given(parsers.parse('a computer "{name}" that takes letters slowly is paired and running'))
def slowly(ctx, browser, name):
    _pc(ctx, browser, name, "", held=True)


@given(parsers.parse('a computer "{name}" that takes letters but says "{why}" is paired and running'))
def says(ctx, browser, name, why):
    _pc(ctx, browser, name, why)


@given(parsers.parse('a computer "{name}" whose Companion takes no letters is paired and running'))
def old(ctx, browser, name):
    _pc(ctx, browser, name)


@given(parsers.parse('a computer "{name}" that says "closed" is paired and running'))
def closed(ctx, browser, name):
    _pc(ctx, browser, name, behaviour="refuse:closed")


def _send(ctx, text, box, button):
    page = ctx["ui"].page
    page.locator(box).fill(text)
    page.locator(button).click()
    ctx["ui"].idle(500)


@when(parsers.re(r'I send the text "(?P<text>[^"]*)"$'))
def send(ctx, text):
    _send(ctx, text, "#typeText", "#btnType")


@when(parsers.parse('I send the text "{text}" with Enter'))
def send_enter(ctx, text):
    _send(ctx, text, "#typeText", "#btnTypeEnter")


@when(parsers.parse('I send the text "{text}" from the trackpad\'s text box'))
def send_pad(ctx, text):
    page = ctx["ui"].page
    page.evaluate("t=>{document.getElementById('pkText').value=t;document.getElementById('pkSend').click()}", text)
    ctx["ui"].idle(500)


@when("the computer's line drops")
def drops(ctx):
    list(ctx["notes"]["ask_pcs"].values())[-1].insert_ws.close()
    ctx["ui"].idle(300)


def _got(ctx, name):
    return ctx["notes"]["ask_pcs"][name].inserted


@then(parsers.re(r'the computer "(?P<name>\w+)" got the text "(?P<text>[^"]*)"$'))
def got(ctx, name, text):
    assert _got(ctx, name) == [text]


@then(parsers.parse('the computer "{name}" got the text "{text}" and Enter'))
def got_enter(ctx, name, text):
    assert _got(ctx, name) == [text + "\n"]


@then(parsers.parse('the computer "{name}" got nothing'))
def got_nothing(ctx, name):
    assert _got(ctx, name) == []


def _typed(ctx):
    """What the board really typed: a refused "whole" typed nothing."""
    from support.corpus import expect
    return [c["text"] for c in ctx["sim"].received("type") if not (c.get("whole") and (expect(c["text"].encode())[1] or set("\u02bc\u00b4") & set(c["text"])))]


@then("the board typed nothing by keys")
def no_keys(ctx):
    assert _typed(ctx) == []


@then(parsers.parse('the board typed "{text}" by keys'))
def by_keys(ctx, text):
    assert _typed(ctx) == [text]


@then("the text box is empty")
def empty(ctx):
    assert ctx["ui"].page.locator("#typeText").input_value() == ""


@then(parsers.parse('the text box still has "{text}"'))
def still(ctx, text):
    assert ctx["ui"].page.locator("#typeText").input_value() == text


@then("the writing bar is gone")
def bar_gone(ctx):
    assert not ctx["ui"].page.locator("#insProg").is_visible()


@when(parsers.parse('I send "{text}" {n:d} times'))
def send_many(ctx, text, n):
    _send(ctx, text * n, "#typeText", "#btnType")


@then(parsers.parse('the computer "{name}" got "{text}" {n:d} times'))
def got_many(ctx, name, text, n):
    assert _got(ctx, name) == [text * n]


@then(parsers.parse('the text box still has "{text}" {n:d} times'))
def still_many(ctx, text, n):
    assert ctx["ui"].page.locator("#typeText").input_value() == text * n
