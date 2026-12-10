import json

import pytest
from pytest_bdd import given, parsers, scenarios, then

pytestmark = pytest.mark.ui
scenarios("features/ask_ai.feature")

# The AI service, stood in for in the page: fetch() to api.anthropic.com answers what the scenario says and
# records each request (headers, body). Everything else goes to the network as before.
FAKE_AI = """
window.__AI = window.__AI || {mode: 'answer', text: '{}', status: 200};
window.__AI_CALLS = [];
const realFetch = window.fetch.bind(window);
window.fetch = (url, opt) => {
  if (!String(url).startsWith('https://api.anthropic.com/')) return realFetch(url, opt);
  const a = window.__AI;
  window.__AI_CALLS.push({headers: (opt && opt.headers) || {}, body: JSON.parse((opt && opt.body) || '{}')});
  if (a.mode === 'offline') return Promise.reject(new TypeError('Failed to fetch'));
  const body = a.status === 200 ? {content: [{type: 'text', text: a.text}]} : {error: {message: a.text}};
  return Promise.resolve(new Response(JSON.stringify(body), {status: a.status, headers: {'content-type': 'application/json'}}));
};
"""


def _set(ctx, mode="answer", text="{}", status=200):
    js = "window.__AI = " + json.dumps({"mode": mode, "text": text, "status": status}) + ";"
    if ctx.get("ui"):
        ctx["ui"].page.evaluate(js)
    else:
        ctx["init"].append(js)
    if not ctx.get("ai_fake"):
        ctx["ai_fake"] = True
        ctx["init"].append(FAKE_AI)


def _calls(ctx):
    return ctx["ui"].page.evaluate("window.__AI_CALLS || []")


@given(parsers.parse('this phone has the AI key "{key}"'))
def has_key(ctx, key):
    ctx["init"].append("try{localStorage.setItem('aiKey', " + json.dumps(key) + ")}catch(e){}")
    if not ctx.get("ai_fake"):
        ctx["ai_fake"] = True
        ctx["init"].append(FAKE_AI)


@given(parsers.re(r"the AI will answer (?P<answer>\{.*\})$"))
def ai_answers(ctx, answer):
    json.loads(answer)
    _set(ctx, text=answer)


@given(parsers.parse('the AI will answer the text "{text}"'))
def ai_text(ctx, text):
    _set(ctx, text=text)


@given("the AI will refuse the key")
def ai_refuses(ctx):
    _set(ctx, text="invalid x-api-key", status=401)


@given("the AI cannot be reached")
def ai_offline(ctx):
    _set(ctx, mode="offline")


@then(parsers.parse('the AI was asked with the key "{key}" for "{shell}"'))
def asked_with(ctx, key, shell):
    c = _calls(ctx)
    assert c, "the AI was never asked"
    h, b = c[-1]["headers"], c[-1]["body"]
    assert h.get("x-api-key") == key and h.get("anthropic-dangerous-direct-browser-access") == "true", h
    assert shell in b.get("system", ""), b.get("system")


@then(parsers.parse('the AI was last asked with the output "{text}"'))
def asked_with_output(ctx, text):
    ctx["ui"].idle(300)
    msgs = _calls(ctx)[-1]["body"]["messages"]
    assert any(text in m["content"] for m in msgs), msgs


@then("the AI was never asked")
def never_asked(ctx):
    ctx["ui"].idle(300)
    assert not _calls(ctx)


@then("the board never received the AI key")
def board_no_key(ctx):
    sent = json.dumps(ctx["sim"].received())
    assert "sk-ant" not in sent, "the AI key reached the board"


@then(parsers.parse('this phone keeps the AI key "{key}"'))
def keeps_key(ctx, key):
    assert ctx["ui"].page.evaluate("localStorage.getItem('aiKey')") == key


@then(parsers.parse('"#{el_id}" is hidden'))
def el_hidden(ctx, el_id):
    ctx["ui"].idle(200)
    assert ctx["ui"].page.evaluate("i => document.getElementById(i).hidden", el_id)
