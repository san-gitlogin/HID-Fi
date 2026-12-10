import pytest
from pytest_bdd import given, parsers, scenarios, then, when

pytestmark = pytest.mark.ui
scenarios("features/ai_use.feature")


@when(parsers.parse('the AI on "{who}" uses the board'))
def ai_uses(ctx, who):
    ctx["sim"].agent_used(who)
    ctx["ui"].idle(200)


@given(parsers.parse('the AI on "{who}" was paused from another phone'))
def ai_paused(ctx, who):
    ctx["sim"].agent_who = who
    ctx["sim"].agent_held = True


@then(parsers.parse('the AI banner reads "{text}"'))
def ai_banner(ctx, text):
    ctx["ui"].page.wait_for_function("t => !document.getElementById('aiBanner').hidden && "
                                     "document.getElementById('aiBannerText').textContent === t", arg=text, timeout=4000)


@then("the AI banner is hidden")
def ai_hidden(ctx):
    ctx["ui"].idle(400)
    assert ctx["ui"].page.evaluate("document.getElementById('aiBanner').hidden")
