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
