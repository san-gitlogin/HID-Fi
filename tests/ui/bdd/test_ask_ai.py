import pytest
from pytest_bdd import parsers, scenarios, then

pytestmark = pytest.mark.ui
scenarios("features/ask_ai.feature")


def _until(ui, pred, what, tries=40):
    for _ in range(tries):
        if pred():
            return
        ui.idle(100)
    raise AssertionError(what)


@then(parsers.parse('the board receives a term_run titled "{title}" whose line contains "{text}"'))
def term_run_titled(ctx, title, text):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: any(g.get("title") == title and text in str(g.get("line", "")) for g in sim.received("term_run")),
           f"no term_run titled {title!r} containing {text!r}: {[g.get('line')[:160] for g in sim.received('term_run')]}")


@then("the board receives no term_run but the asking one")
def only_asking(ctx):
    ctx["ui"].idle(300)
    others = [g for g in ctx["sim"].received("term_run") if g.get("title") != "Asking Claude"]
    assert not others, others


@then(parsers.parse('"#{el_id}" is hidden'))
def el_hidden(ctx, el_id):
    ctx["ui"].idle(200)
    assert ctx["ui"].page.evaluate("i => document.getElementById(i).hidden", el_id)


# ---- option B: the stand-in Companion (tests/support/fake_pc.py) answers the ask --------------------------
import json  # noqa: E402

from pytest_bdd import given  # noqa: E402

from support import companion_sim as cs  # noqa: E402
from support.fake_pc import FakePc  # noqa: E402


@pytest.fixture(autouse=True)
def _close_pcs(ctx):
    yield
    for pc in ctx["notes"].get("ask_pcs", {}).values():
        try:
            pc.close()
        except Exception:
            pass


def _companion(ctx, browser, name, behaviour, reply):
    sim = ctx["sim"]
    app = cs.FakeApp(sim.comp, name=name, ip="192.168.1.%d" % (40 + len(ctx["notes"].get("ask_pcs", {}))))
    pc = FakePc(browser, app, behaviour)
    pc.ask_reply = reply
    ctx["notes"].setdefault("ask_pcs", {})[name] = pc
    with sim.lock:
        app.hello()
        sim.comp.command("companion_pair", {"id": app.id}, "serial")
        app.advance()
        sim.comp.command("companion_pair", {"id": app.id, "code": app.code}, "serial")
        app.beat()
    pc.serve(ctx["ui"].page)


@given(parsers.parse('a computer "{name}" is paired and running with Claude answering "{text}"'))
def companion_answering(ctx, browser, name, text):
    _companion(ctx, browser, name, "live", {"text": text.replace('\\"', '"'), "code": 0})


@given(parsers.parse('a computer "{name}" is paired and running with Claude missing'))
def companion_no_claude(ctx, browser, name):
    _companion(ctx, browser, name, "live", {"error": "no_claude"})


@given(parsers.parse('a computer "{name}" is paired and running but the board is not plugged into it'))
def companion_elsewhere(ctx, browser, name):
    _companion(ctx, browser, name, "refuse:closed", None)


@then(parsers.parse('the Companion on "{name}" was asked "{text}"'))
def companion_asked(ctx, name, text):
    pc = ctx["notes"]["ask_pcs"][name]
    _until(ctx["ui"], lambda: any(text in p for p in pc.prompts), f"the Companion was asked {pc.prompts}")


@then('the board received no "Asking Claude" task')
def no_asking_task(ctx):
    ctx["ui"].idle(300)
    assert not [g for g in ctx["sim"].received("term_run") if g.get("title") == "Asking Claude"]
