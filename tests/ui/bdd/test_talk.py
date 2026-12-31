"""Steps for features/talk.feature: the stand-in Companion (support/fake_pc.py) keeps the conversation as server.rs does."""
import json

import pytest
from pytest_bdd import given, parsers, scenarios, then, when

from support import companion_sim as cs
from support.fake_pc import FakePc

pytestmark = pytest.mark.ui
scenarios("features/talk.feature")


@pytest.fixture(autouse=True)
def _close(ctx):
    yield
    if ctx["notes"].get("talk_pc"):
        ctx["notes"]["talk_pc"].close()


def _pc(ctx):
    return ctx["notes"]["talk_pc"]


def _until(ctx, pred, what, tries=60):
    for _ in range(tries):
        if pred():
            return
        ctx["ui"].idle(100)
    raise AssertionError(what() if callable(what) else what)


def _log(ctx):
    return ctx["ui"].page.locator("#talkCard").inner_text()


@given("the board is plugged into a Mac computer now")
def mac_now(ctx):
    ctx["ui"].page.evaluate("applyHostOs('mac','manual','mac')")


@given(parsers.parse('a computer "{name}" that keeps conversations is paired and running'))
def talking_pc(ctx, browser, name):
    sim = ctx["sim"]
    app = cs.FakeApp(sim.comp, name=name, ip="192.168.1.20")
    pc = FakePc(browser, app, "live")
    pc.talks = True
    ctx["notes"]["talk_pc"], ctx["notes"]["n"] = pc, 0
    with sim.lock:
        app.hello()
        sim.comp.command("companion_pair", {"id": app.id}, "serial")
        app.advance()
        sim.comp.command("companion_pair", {"id": app.id, "code": app.code}, "serial")
        app.beat()
    pc.serve(ctx["ui"].page)


@when(parsers.parse('I ask the computer "{text}"'))
def ask(ctx, text):
    page, pc = ctx["ui"].page, _pc(ctx)
    page.evaluate("go('ai')")
    page.fill("#taskAsk", text)
    page.click("#btnTaskAsk")
    _until(ctx, lambda: pc.talk_log and pc.talk_log[0]["text"] == text, lambda: f"the computer was asked {pc.talk_log}")
    _until(ctx, lambda: text in _log(ctx), "the request shows in the conversation")


@then(parsers.parse('the computer was asked "{text}"'))
def was_asked(ctx, text):
    assert _pc(ctx).talk_log[0] == {"t": "asked_for", "text": text}


def _n(ctx):
    ctx["notes"]["n"] += 1
    return ctx["notes"]["n"]


@when(parsers.parse('Claude runs "{why}" and it works'))
def runs(ctx, why):
    n = _n(ctx)
    _pc(ctx).happen({"t": "step", "n": n, "why": why, "command": "ls", "kind": "look"},
                    {"t": "step_done", "n": n, "code": 0, "text": "fine", "ms": 1200})
    ctx["ui"].idle(150)


@when(parsers.parse('Claude says "{text}"'))
def says(ctx, text):
    _pc(ctx).happen({"t": "said", "text": text})


@when(parsers.re(r'Claude wants to run "(?P<command>.*)" which (?P<kind>changes things|is dangerous)'))
def wants(ctx, command, kind):
    ctx["ui"].idle(100)
    _pc(ctx).happen({"t": "need_allow", "id": 100 + _n(ctx), "why": "Do it", "command": command, "reason": command,
                     "once": kind == "is dangerous"})
    _until(ctx, lambda: command in _log(ctx), "the command is shown")


@when(parsers.parse('Claude asks "{question}" with "{a}" or "{b}"'))
def asks(ctx, question, a, b):
    _pc(ctx).happen({"t": "need_answer", "id": 100 + _n(ctx), "question": question, "choices": [a, b]})
    _until(ctx, lambda: question in _log(ctx), "the question is shown")


@when("a question comes up on the computer's own screen")
def on_screen(ctx):
    _pc(ctx).happen({"t": "step", "n": _n(ctx), "why": "Look into the folder", "command": "ls", "kind": "look"}, {"t": "on_screen", "open": True})
    ctx["ui"].idle(150)


@when("the question on the computer's own screen is answered")
def off_screen(ctx):
    _pc(ctx).happen({"t": "on_screen", "open": False})
    ctx["ui"].idle(150)


@when(parsers.parse('I tap "{label}" in the conversation'))
def tap_in(ctx, label):
    ctx["ui"].page.locator("#talkLog").get_by_role("button", name=label, exact=True).click()


@when(parsers.parse('I answer "{text}"'))
def answer(ctx, text):
    page = ctx["ui"].page
    page.fill("#talkLog .tneed input", text)
    page.locator("#talkLog .tneed").get_by_role("button", name="Send").click()


@when(parsers.parse('I say more: "{text}"'))
def more(ctx, text):
    ctx["ui"].page.fill("#talkMore", text)
    ctx["ui"].page.click("#btnTalkSend")


@when(parsers.parse('"{text}" is heard'))
def heard(ctx, text):
    ctx["ui"].page.evaluate("t => { VOICE_FROM = curView; voiceHeard(t); }", text)


@when("the phone's line to the computer drops")
def drops(ctx):
    _pc(ctx).drop_line()
    ctx["ui"].idle(200)


@when(parsers.parse('the conversation ends with "{reason}"'))
def ends(ctx, reason):
    _pc(ctx).happen({"t": "ended", "reason": reason, "text": ""})


@then(parsers.parse("the computer is told {payload}"))
def told(ctx, payload):
    want, pc = json.loads(payload), _pc(ctx)
    _until(ctx, lambda: any(all(m.get(k) == v for k, v in want.items()) for m in pc.told), lambda: f"it was told {pc.told}")


@then(parsers.parse('the computer was not told "{kind}"'))
def not_told(ctx, kind):
    ctx["ui"].idle(300)
    assert not [m for m in _pc(ctx).told if m["t"] == kind], _pc(ctx).told


@then(parsers.parse('the conversation reads "{text}"'))
def reads(ctx, text):
    _until(ctx, lambda: text in _log(ctx), lambda: f"{text!r} not in the conversation: {_log(ctx)!r}")


@then(parsers.parse('the conversation says "{text}"'))
def state(ctx, text):
    _until(ctx, lambda: text in ctx["ui"].page.locator("#talkState").inner_text(),
           lambda: f"it says {ctx['ui'].page.locator('#talkState').inner_text()!r}")


@then(parsers.re(r'"(?P<text>.*)" is in the conversation (?P<n>once|\d+ times)'))
def times(ctx, text, n):
    ctx["ui"].idle(300)
    assert _log(ctx).split("\n").count(text) == (1 if n == "once" else int(n.split()[0])), _log(ctx)


@then("I was not asked to allow anything")
def nothing_asked(ctx):
    assert ctx["ui"].page.locator("#talkLog .tneed").count() == 0
    assert not [m for m in _pc(ctx).told if m["t"] in ("allow", "answer")]        # the list is loaded with the tab


@then("the board receives no typed command")
def nothing_typed(ctx):
    assert not ctx["sim"].received("term_run")


@then(parsers.re(r'"(?P<sel>#\w+)" is (?P<no>not )?on the screen'))
def on_screen(ctx, sel, no):
    _until(ctx, lambda: ctx["ui"].page.locator(sel).is_visible() == (not no), f"{sel} visible: expected {not no}")


# ---- remembered tasks ----------------------------------------------------------------------------------------------
def _recipe(name, ask, value, id=""):
    return {"id": id, "name": name, "says": ["play the newest stream"], "params": [{"name": "CHANNEL", "ask": ask, "default": value}],
            "steps": [{"why": "Find it", "run": "echo \"$CHANNEL\"", "save": "ID", "check": "[[ -n \"$ID\" ]]"}]}


@when(parsers.parse('Claude writes it down as "{name}" with the blank "{ask}" set to "{value}"'))
def writes_down(ctx, name, ask, value):
    _pc(ctx).happen({"t": "recipe", "recipe": _recipe(name, ask, value), "problem": ""})
    _until(ctx, lambda: ctx["ui"].page.locator("#btnKeep").is_visible(), "the task to keep is shown")


@when(parsers.parse('Claude cannot write it down because "{why}"'))
def cannot_write(ctx, why):
    _pc(ctx).happen({"t": "recipe", "problem": why})


@when(parsers.parse('I name it "{name}"'))
def name_it(ctx, name):
    ctx["ui"].page.fill("#keepName", name)


@given(parsers.parse('the computer remembers "{name}" with the blank "{ask}" set to "{value}"'))
def has_one(ctx, name, ask, value):
    _pc(ctx).recipes = [_recipe(name, ask, value, "r1")]


@then("the computer remembers nothing")
def remembers_none(ctx):
    _until(ctx, lambda: not _pc(ctx).recipes, lambda: f"it has {_pc(ctx).recipes}")


@then(parsers.re(r'the computer remembers "(?P<name>[^"]*)"$'))
def remembers(ctx, name):
    _until(ctx, lambda: [r["name"] for r in _pc(ctx).recipes] == [name], lambda: f"it has {_pc(ctx).recipes}")


@when(parsers.parse('I empty the field "{sel}"'))
def empty_field(ctx, sel):
    ctx["ui"].page.fill(sel, "")
    assert ctx["ui"].page.input_value(sel) == ""


@then(parsers.parse('its blank is kept as "{value}"'))
def blank_kept(ctx, value):
    _until(ctx, lambda: [p["default"] for r in _pc(ctx).recipes for p in r["params"]] == [value], lambda: f"it has {_pc(ctx).recipes}")


@when(parsers.parse('I tap "{name}" among the remembered tasks'))
def tap_mine(ctx, name):
    row = ctx["ui"].page.locator("#mineList .taskrow", has_text=name)
    _until(ctx, lambda: row.count() == 1, f"{name!r} among the remembered tasks")
    row.click()
    ctx["ui"].idle(300)


@when("I open what it does")
def open_details(ctx):
    ctx["ui"].page.locator("#sheet details.tscmd summary").click()


@when(parsers.parse('the remembered task says "{text}"'))
def replay_says(ctx, text):
    runs(ctx, "Find it")
    _pc(ctx).happen({"t": "said", "text": text})
    ctx["ui"].idle(200)


@then(parsers.re(r'"(?P<sel>#\w+)" shows "(?P<text>.*)"'))
def shows(ctx, sel, text):
    _until(ctx, lambda: text.lower() in ctx["ui"].page.locator(sel).inner_text().lower(),
           lambda: f"{sel} shows {ctx['ui'].page.locator(sel).inner_text()!r}")


@when("I empty the search")
def empty_search(ctx):
    ctx["ui"].page.fill("#taskAsk", "")


@given(parsers.parse('"{text}" can only mean it, with "{value}"'))
def can_only_mean(ctx, text, value):
    r = _pc(ctx).recipes[0]
    _pc(ctx).meant = {"text": text, "id": r["id"], "name": f"{r['name']}: {value}", "values": {"CHANNEL": value}}


@when(parsers.parse('the dashboard is opened by a link that says "{text}"'))
def by_link(ctx, text):
    import urllib.parse
    page = ctx["ui"].page
    page.goto("about:blank")
    page.goto(ctx["sim"].URL + "#voice=" + urllib.parse.quote(text))
    _until(ctx, lambda: page.locator("#mv0").count() == 1, "the task, ready to run", tries=120)


@then(parsers.parse('"{sel}" holds "{value}"'))
def holds(ctx, sel, value):
    assert ctx["ui"].page.input_value(sel) == value


@then(parsers.parse('I see "{text}"'))
def see_text(ctx, text):
    _until(ctx, lambda: text in ctx["ui"].page.locator("body").inner_text(), f"{text!r} on the page")


@given("the computer never says which task is meant")
def mute_meant(ctx):
    _pc(ctx).mute_meant = True


@when("a sheet is open")
def a_sheet(ctx):
    ctx["ui"].page.evaluate("sheet('Half filled','<input>')")


# ---- waking the computer first (D-43) ------------------------------------------------------------------------------
def _gone_quiet(ctx):
    """Its Companion stopped answering long enough ago for the board to know."""
    sim, app = ctx["sim"], _pc(ctx).app
    with sim.lock:
        for x in sim.comp.paired:
            if x["id"] == app.id and x.get("seen") is not None:
                x["seen"] -= cs.ONLINE_S + 5
    ctx["notes"]["woken"] = []
    sim.on_wake = lambda: ctx["notes"]["woken"].append(1)


@given("the computer is asleep and lets the board wake it")
def sleeps(ctx):
    _gone_quiet(ctx)
    ctx["sim"].host_asleep = True


@given("the computer is asleep and refuses to be woken")
def sleeps_unarmed(ctx):
    _gone_quiet(ctx)
    ctx["sim"].host_asleep_unarmed = True


@given("the computer is off the cable but known on the network")
def off_cable(ctx):
    _gone_quiet(ctx)
    sim = ctx["sim"]
    sim.usb_mounted = False
    sim.sta.update(phase="online", ssid="HomeNet", ip="192.168.1.11")
    sim.comp.paired[0]["wmac"] = "aa:bb:cc:00:11:22"


@given("the computer is awake and its app is closed")
def app_closed(ctx):
    _gone_quiet(ctx)


@when(parsers.parse('I ask the sleeping computer "{text}"'))
def ask_sleeping(ctx, text):
    page = ctx["ui"].page
    page.evaluate("go('ai')")
    page.fill("#taskAsk", text)
    page.click("#btnTaskAsk")
    ctx["ui"].idle(700)


@then("the computer is woken over the cable")
def woken(ctx):
    _until(ctx, lambda: ctx["notes"]["woken"], "the board woke it")


@then("no wake was sent")
def not_woken(ctx):
    ctx["ui"].idle(1500)
    assert not ctx["notes"].get("woken") and not getattr(ctx["sim"].comp, "wol_sent", [])


@then("a wake packet went to it")
def packet(ctx):
    _until(ctx, lambda: getattr(ctx["sim"].comp, "wol_sent", []), "a wake packet")


@when("the computer's app answers again")
def app_back(ctx):
    with ctx["sim"].lock:
        _pc(ctx).app.beat()
    ctx["ui"].idle(3000)


@then("the computer was asked nothing")
def asked_nothing(ctx):
    ctx["ui"].idle(2500)
    assert not _pc(ctx).talk_log


@then(parsers.parse('the conversation no longer reads "{text}"'))
def no_longer(ctx, text):
    _until(ctx, lambda: text not in _log(ctx), lambda: _log(ctx))


@then(parsers.parse('the conversation comes to read "{text}"'))
def comes_to(ctx, text):
    _until(ctx, lambda: text in _log(ctx), lambda: _log(ctx), tries=200)


@then(parsers.parse('"{text}" is offered in the conversation'))
def offered(ctx, text):
    assert ctx["ui"].page.locator("#talkLog button", has_text=text).is_visible()


# ---- real keys and a look at the screen (D-44) ---------------------------------------------------------------------
def _sent(ctx):
    return [c for _, c in list(ctx["sim"].log) if isinstance(c, dict)]


@when(parsers.parse("the AI has the board press {a} and {b}"))
def ai_presses(ctx, a, b):
    runs(ctx, "Press it")
    _pc(ctx).press(71, [json.loads(a), json.loads(b)])


@then(parsers.re(r"the board was sent (?P<want>\{.*\})$"))
def board_sent(ctx, want):
    want = json.loads(want)
    _until(ctx, lambda: any(want.items() <= c.items() for c in _sent(ctx)), lambda: f"it was sent {_sent(ctx)[-6:]}")


@then(parsers.re(r"the board was sent (?P<want>\{.*\}) only once$"))
def board_sent_once(ctx, want):
    want = json.loads(want)
    ctx["ui"].idle(1500)
    assert sum(want.items() <= c.items() for c in _sent(ctx)) == 1


@then(parsers.re(r"the board was not sent (?P<want>\{.*\})$"))
def board_not_sent(ctx, want):
    want = json.loads(want)
    ctx["ui"].idle(600)
    assert not any(want.items() <= c.items() for c in _sent(ctx))


@when("the phone's line drops and comes back")
def line_back(ctx):
    before = len(_pc(ctx).told)
    _pc(ctx).drop_line()
    _until(ctx, lambda: any(m["t"] == "task_since" for m in _pc(ctx).told[before:]), "the phone came back")
    ctx["ui"].idle(500)


@when(parsers.re(r'the AI has the board do (?P<todo>\[.*\])$'))
def ai_does(ctx, todo):
    runs(ctx, "Write it")
    _pc(ctx).press(72, json.loads(todo))


@given(parsers.re(r'the computer types what no key makes(, but says "(?P<why>.*)")?$'))
def computer_puts(ctx, why):
    _pc(ctx).puts = why or ""


@when("the person pauses the AI on the board")
def pauses_ai(ctx):
    _until(ctx, lambda: any(m["t"] == "press_insert" for m in _pc(ctx).told), "the text was handed to the computer")
    ctx["sim"]._push({"event": "agent_hold", "on": True, "who": "Work"})


@then(parsers.parse("in this order: the board got {a}, the computer typed text {n:d}, the board got {b}"))
def in_order(ctx, a, n, b):
    _until(ctx, lambda: any(m["t"] == "pressed" for m in _pc(ctx).told), lambda: f"told {_pc(ctx).told}, sent {_sent(ctx)[-6:]}")
    sent, a, b = _sent(ctx), json.loads(a), json.loads(b)
    ia, ib = (next(i for i, c in enumerate(sent) if w.items() <= c.items()) for w in (a, b))
    tried = next(i for i, c in enumerate(sent) if c.get("cmd") == "type" and c.get("whole"))
    assert ia < tried < ib, sent
    assert [(m["id"], m["n"]) for m in _pc(ctx).told if m["t"] == "press_insert"] == [(72, n)]


@when("the AI is paused on the board")
def ai_paused(ctx):
    ctx["ui"].page.evaluate("AI_HELD=true")


@when(parsers.re(r'the AI asks to press "(?P<shown>.*)" every time$'))
def ai_asks_press(ctx, shown):
    _pc(ctx).happen({"t": "need_allow", "id": 5, "why": "Search for it", "command": shown.replace("\\\"", '"'), "reason": "x", "once": True, "what": "press"})


@when("the AI asks to see the screen")
def ai_asks_see(ctx):
    _pc(ctx).happen({"t": "need_allow", "id": 6, "why": "Check that it plays", "command": "", "reason": "x", "once": False, "what": "see"})


@given(parsers.parse('the computer remembers a task that types and presses keys in "{app}"'))
def has_keys(ctx, app):
    _pc(ctx).recipes = [{"id": "k1", "name": "Play it", "says": [], "asks": True, "params": [{"name": "SONG", "ask": "Which song?", "default": "lofi"}],
                         "steps": [{"why": "Open it", "run": f"open -a {app}"},
                                   {"why": "Search", "press": [{"keys": "ctrl+l"}, {"text": "$SONG"}, {"keys": "ENTER"}], "app": app}]}]


@then("the keys are still in what the computer remembers")
def keys_kept(ctx):
    _until(ctx, lambda: _pc(ctx).recipes[0]["name"] == "Evening", "saved")
    s = _pc(ctx).recipes[0]["steps"][1]
    assert s["press"] == [{"keys": "ctrl+l"}, {"text": "$SONG"}, {"keys": "ENTER"}] and s["app"] == "Spotify" and "run" not in s


@when(parsers.parse('the AI asks to press keys in "{app}"'))
def ai_asks_in(ctx, app):
    _pc(ctx).happen({"t": "need_allow", "id": 8, "why": "Search", "command": f"press ENTER\nin {app}", "reason": "x", "once": True, "what": "press"})


@then(parsers.parse('the computer remembers both "{a}" and "{b}"'))
def remembers_both(ctx, a, b):
    _until(ctx, lambda: sorted(r["name"] for r in _pc(ctx).recipes) == sorted([a, b]), lambda: f"it has {_pc(ctx).recipes}")


@when(parsers.parse('I tap the "{sel}" control and more arrives for it at that moment'))
def close_and_more(ctx, sel):
    page = ctx["ui"].page
    ctx["notes"]["errors"] = []
    page.on("pageerror", lambda e: ctx["notes"]["errors"].append(str(e)))
    # What the socket's own handler gets when the close and a message cross on the way.
    page.evaluate("""s=>{const h=TALK.ws.onmessage,c=TALK.conv,u=TALK.upto;document.querySelector(s).click();
      setTimeout(()=>h({data:JSON.stringify({t:'task',conv:c,upto:u+1,events:[{t:'said',text:'late'}]})}),0);}""", sel)
    ctx["ui"].idle(300)


@then("the page had no error")
def no_error(ctx):
    assert not ctx["notes"]["errors"], ctx["notes"]["errors"]


@given(parsers.parse('another AI app "{name}" is using the computer'))
def other_app(ctx, name):
    pc = _pc(ctx)
    pc.conv, pc.talk_log = pc.conv + 1, [{"t": "asked_for", "text": f"{name} is using this computer", "by": name}]


@when("the other AI app is done")
def other_done(ctx):
    _pc(ctx).happen({"t": "ended", "reason": "left", "text": ""})


@when("the question is settled somewhere else")
def settled_elsewhere(ctx):
    _until(ctx, lambda: "see your screen?" in _log(ctx), lambda: _log(ctx))
    _pc(ctx).happen({"t": "answered", "id": 6})


@when("a step is running")
def step_runs(ctx):
    _pc(ctx).happen({"t": "step", "n": 1, "why": "Open it", "command": "open -a Calendar", "kind": "show"})
    ctx["ui"].page.wait_for_selector("#talkLog .tstep .tdot.run")


@when("its mark is remembered")
def mark_kept(ctx):
    assert ctx["ui"].page.evaluate("(window.__dot=document.querySelector('#talkLog .tstep .tdot')).getAnimations().length") == 1


@when("the step works")
def step_works(ctx):
    _pc(ctx).happen({"t": "step_done", "n": 1, "code": 0, "text": "", "ms": 30})
    ctx["ui"].page.wait_for_selector("#talkLog .tstep .tdot:not(.run)")


@then("its mark is another element that does not turn")
def mark_new(ctx):
    now = ctx["ui"].page.evaluate("(()=>{const d=document.querySelector('#talkLog .tstep .tdot');return{same:d===window.__dot,turns:d.getAnimations().length,"
                                  "tf:getComputedStyle(d).transform}})()")
    assert now == {"same": False, "turns": 0, "tf": "none"}, now


@when("the dashboard is opened anew on its AI tab")
def opened_on_ai(ctx):
    page = ctx["ui"].page
    page.goto("about:blank")
    page.goto(ctx["sim"].URL + "#ai")


@when('I open the "AI" tab as soon as the page is there')
def ai_at_once(ctx):
    page = ctx["ui"].page
    page.reload()
    page.wait_for_function("()=>wsUp")
    page.evaluate("go('ai')")


@then(parsers.parse('the computer was told "{kind}" exactly once'))
def told_once(ctx, kind):
    ctx["ui"].idle(2000)            # the page's own late check comes 1.2 s after it connects
    assert len([m for m in _pc(ctx).told if m["t"] == kind]) == 1, _pc(ctx).told


@when("the dashboard is opened anew on its AI tab, never signed in")
def opened_unsigned(ctx):
    ctx["ui"].page.evaluate("sessionStorage.removeItem('pin')")
    opened_on_ai(ctx)
    ctx["ui"].idle(1500)


@when("the computer forgets the conversation and the phone's line drops")
def forgotten(ctx):
    pc = _pc(ctx)
    pc.talk_log = []
    pc.drop_line()


@when("the computer stays out of reach until the phone gives up")
def out_of_reach(ctx):
    pc = _pc(ctx)
    pc.behaviour = "refuse:busy"
    pc.drop_line()
    ctx["ui"].idle(300)
    ctx["ui"].page.evaluate("talkGone()")       # what the last of its tries does, minutes later


@when(parsers.parse('the computer can be reached again, having said "{text}"'))
def reachable_again(ctx, text):
    pc = _pc(ctx)
    pc.behaviour = "live"
    pc.talk_log.append({"t": "said", "text": text})


@then(parsers.parse('the conversation has the request "{text}" once'))
def request_once(ctx, text):
    mine = ctx["ui"].page.locator("#talkLog .tme").all_inner_texts()
    assert mine == [text], mine


@when("the conversation grows far longer than the screen and goes on working")
def grows_long(ctx):
    pc = _pc(ctx)
    for i in range(12):
        pc.happen({"t": "said", "text": f"Part {i}: " + "a sentence that fills a line or two. " * 4})
    pc.happen({"t": "asked_for", "text": "and more"}, {"t": "step", "n": 9, "why": "Tidying", "command": "ls"})
    _until(ctx, lambda: "Tidying" in _log(ctx), lambda: _log(ctx))
    ctx["ui"].page.evaluate("document.querySelector('#talkLog').lastElementChild.scrollIntoView({block:'end'})")
    ctx["ui"].idle(300)


@then("Stop can be tapped without scrolling")
def stop_in_reach(ctx):
    top = ctx["ui"].page.evaluate("""() => { const b = document.getElementById('btnTalkStop'), r = b.getBoundingClientRect();
        const at = document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2);
        return {top: r.top, bar: document.querySelector('main').getBoundingClientRect().top, hit: b === at || b.contains(at),
                scrolled: document.querySelector('main').scrollTop,
                gap: b.closest('.ch').getBoundingClientRect().top - document.querySelector('main').getBoundingClientRect().top}; }""")
    assert top["hit"] and top["top"] >= top["bar"] - 1 and top["scrolled"] > 300, top
    assert abs(top["gap"]) < 1, f"text shows above the header: {top}"


@when(parsers.parse("{n:d} steps come one after the other"))
def steps_come(ctx, n):
    page, pc = ctx["ui"].page, _pc(ctx)
    at = page.locator("#talkLog .tstep").count()
    for i in range(at + 1, at + n + 1):
        pc.happen({"t": "step", "n": i, "why": f"Step {i}", "command": "ls"})
        pc.happen({"t": "step_done", "n": i, "code": 0, "ms": 10, "text": "x"})
        ctx["ui"].idle(30)
    _until(ctx, lambda: page.locator("#talkLog .tstep").count() == at + n, "the steps are there")
    ctx["ui"].idle(150)


@when("I scroll up to the first step")
def to_the_first(ctx):
    ctx["ui"].page.evaluate("document.querySelector('#talkLog .tstep').scrollIntoView({block:'center'})")
    ctx["ui"].idle(200)


def _step_seen(ctx, which):
    return ctx["ui"].page.evaluate("""w => { const a = document.querySelectorAll('#talkLog .tstep'), e = a[w < 0 ? a.length - 1 : w],
        r = e.getBoundingClientRect(), at = document.elementFromPoint(r.left + 40, r.top + r.height / 2);
        return e.contains(at); }""", which)


@then("the newest step is in view")
def newest_seen(ctx):
    assert _step_seen(ctx, -1)


@then("the first step is still in view")
def first_seen(ctx):
    assert _step_seen(ctx, 0)


@when("the computer is slow to say what the conversation before was")
def slow_look(ctx):
    pc, page = _pc(ctx), ctx["ui"].page
    pc.slow_look = True
    opened_on_ai(ctx)
    _until(ctx, lambda: pc.held, "the page asks for the conversation before")
    # Everything the conversation shows from here on, however briefly.
    page.evaluate("""()=>{window.__seen='';new MutationObserver(()=>{window.__seen+=$('talkLog').textContent+'\\n'})
                     .observe($('talkLog'),{childList:true,subtree:true,characterData:true})}""")


@when("the page looks for the conversation a second time")
def looks_twice(ctx):
    n = len(_pc(ctx).held)
    ctx["ui"].page.evaluate("talkResume()")
    _until(ctx, lambda: len(_pc(ctx).held) > n, "it asks again")


@when("the late answer arrives now")
def late_answer(ctx):
    _pc(ctx).let_look(now=True)
    ctx["ui"].idle(400)


@then(parsers.parse('"{text}" was never shown, not even for a moment'))
def never_shown(ctx, text):
    ctx["ui"].idle(400)
    seen = ctx["ui"].page.evaluate("window.__seen")
    assert seen and text not in seen, seen


@when("it says so only after the next request has begun")
def look_waits(ctx):
    _pc(ctx).look_waits = True


@when(parsers.parse('I tap "Run it" on its sheet'))
def run_it(ctx):
    ctx["ui"].page.click("#btnMineRun")


@when("the app is started again, with nothing kept")
def app_again(ctx):
    _pc(ctx).conv = 0
    forgotten(ctx)


# ---- found by the coverage contract, 2026-12-24 --------------------------------------------------------------------
@when(parsers.re(r'I answer "(?P<text>.*)" with Enter'))
def answer_enter(ctx, text):
    box = ctx["ui"].page.locator("#talkLog .tneed input")
    box.fill(text)
    box.press("Enter")


@given("the computer can turn voice into text")
def has_voice(ctx):
    with ctx["sim"].lock:
        _pc(ctx).app.beat(voice=True)
    page = ctx["ui"].page
    page.evaluate("voiceAvail()")            # the page looks by itself every 30 s
    _until(ctx, lambda: page.evaluate("!document.getElementById('btnVoiceTop').hidden"), "voice is offered")


@when("I tap the microphone in the conversation")
def talk_mic(ctx):
    page = ctx["ui"].page
    page.context.route("https://**/voice*", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>voice</p>"))
    with page.context.expect_page(timeout=10000) as p:
        ctx["ui"].tap_id("btnTalkMic")
    ctx["voice_win"] = p.value


@then("the voice page of the computer opens")
def voice_opened(ctx):
    _until(ctx, lambda: "/voice#" in ctx["voice_win"].url and "ticket=" in ctx["voice_win"].url, lambda: ctx["voice_win"].url)
    assert _pc(ctx).app.ip in ctx["voice_win"].url, ctx["voice_win"].url


@when("the computer cannot be reached")
def not_reached(ctx):
    pc = _pc(ctx)
    ctx["notes"]["hellos"] = len(pc.hellos)
    pc.behaviour = "refuse:busy"
    pc.drop_line()


@when("the phone has tried once in vain")
def tried_once(ctx):
    _until(ctx, lambda: ctx["ui"].page.evaluate("TALK.tries") >= 2, "the phone tried again")


@given(parsers.parse('a second computer "{name}" is known on the network too'))
def second_pc(ctx, name):
    sim = ctx["sim"]
    app = cs.FakeApp(sim.comp, name=name, ip="192.168.1.21")
    with sim.lock:
        app.hello()
        sim.comp.command("companion_pair", {"id": app.id}, "serial")
        app.advance()
        sim.comp.command("companion_pair", {"id": app.id, "code": app.code}, "serial")
        mine = next(x for x in sim.comp.paired if x["id"] == app.id)
        mine["wmac"] = "aa:bb:cc:00:11:33"
        if mine.get("seen") is not None:
            mine["seen"] -= cs.ONLINE_S + 60
    ctx["notes"].setdefault("ids", {})[name] = app.id


@when(parsers.parse('I choose the computer "{name}"'))
def choose_pc(ctx, name):
    ctx["ui"].page.locator("#wakeWhich").get_by_role("button", name=name, exact=True).click()


@then(parsers.parse('a wake packet went only to "{name}"'))
def packet_only(ctx, name):
    sent = lambda: getattr(ctx["sim"].comp, "wol_sent", [])
    _until(ctx, sent, "a wake packet")
    assert set(map(str, sent())) and all(_is_for(x, ctx["notes"]["ids"][name], "aa:bb:cc:00:11:33") for x in sent()), sent()


def _is_for(sent, id_, mac):
    return id_ in str(sent) or mac in str(sent).lower()


@given("the computer is off the cable and the board never learned it")
def off_cable_unknown(ctx):
    _gone_quiet(ctx)
    ctx["sim"].usb_mounted = False
    for x in ctx["sim"].comp.paired:
        x.pop("wmac", None)


@given("the board does not know its computer yet")
def os_unknown(ctx):
    ctx["ui"].page.evaluate("OS_SRC='auto';OS_DET=''")


@when("the computer's app is closed now")
def app_closed_now(ctx):
    _gone_quiet(ctx)


@when("I leave its name empty")
def keep_no_name(ctx):
    ctx["ui"].page.fill("#keepName", "")


@when("I empty its name")
def empty_name(ctx):
    ctx["ui"].page.fill("#mineName", "")


@given("the board is plugged into a Windows computer now")
def windows_now(ctx):
    ctx["sim"].host_detected = "windows"
    ctx["ui"].page.evaluate("applyHostOs('win','manual','win')")


@when("the computer turns everybody away")
def turns_away(ctx):
    _pc(ctx).behaviour = "refuse:busy"


# ---- seen on the owner's iPhone, 2026-12-24 ------------------------------------------------------------------------
@when(parsers.parse('I open "{name}" with the conversation scrolled out of sight'))
def open_far_down(ctx, name):
    page = ctx["ui"].page
    page.locator("#mineList .taskrow", has_text=name).wait_for()
    page.evaluate("""() => { const m = document.querySelector('main'), c = document.getElementById('talkCard');
        m.scrollTop += c.getBoundingClientRect().bottom - m.getBoundingClientRect().top + 40; }""")
    ctx["ui"].idle(150)
    assert not _in_sight(page, "#talkCard"), "the conversation is still in sight: this would prove nothing"
    page.locator("#mineList .taskrow", has_text=name).evaluate("b => b.click()")      # without scrolling to it
    ctx["ui"].idle(300)


def _in_sight(page, sel):
    return page.evaluate("""s => { const b = document.querySelector(s).getBoundingClientRect(),
        m = document.querySelector('main'), r = m.getBoundingClientRect(),
        end = r.bottom - (parseFloat(getComputedStyle(m).paddingBottom) || 0);
        return b.height > 0 && b.bottom > r.top + 1 && b.top < end - 1; }""", sel)


@when(parsers.re("I (?P<do>run|change) it"))
def run_or_change(ctx, do):
    page = ctx["ui"].page
    if do == "run":
        page.locator("#btnMineRun").click()
    else:
        page.locator("#sheet details.tscmd summary").click()
        page.fill("#mineChange", "and set the volume to 30")
        page.press("#mineChange", "Enter")
    _until(ctx, lambda: any(m["t"] == "recipe_" + do for m in _pc(ctx).told), "the computer was told")


@then("the request of the conversation is in sight")
def request_in_sight(ctx):
    _until(ctx, lambda: _in_sight(ctx["ui"].page, "#talkLog .tme"), "the new request is out of sight")


@then(parsers.re(r'there is room between "(?P<a>#\w+)" and "(?P<b>#\w+)"'))
def room_between(ctx, a, b):
    gap = ctx["ui"].page.evaluate("([a, b]) => document.querySelector(b).getBoundingClientRect().top - "
                                  "document.querySelector(a).getBoundingClientRect().bottom", [a, b])
    assert gap >= 8, f"{gap} px"


def _mini_news(ctx):
    ctx["sim"]._push({"event": "mini_task"})


@when(parsers.parse('somebody asks at a Mini "{text}"'))
def asked_at_a_mini(ctx, text):
    pc = _pc(ctx)
    pc.conv, pc.talk_log = pc.conv + 1, [{"t": "asked_for", "text": text}]
    _mini_news(ctx)
    ctx["ui"].idle(300)


@when("the board says that a Mini was asked for something")
def mini_news(ctx):
    _mini_news(ctx)
    ctx["ui"].idle(600)


@when(parsers.parse('the AI of that task asks "{question}" with "{a}" or "{b}"'))
def task_asks(ctx, question, a, b):
    _pc(ctx).happen({"t": "need_answer", "id": 100 + _n(ctx), "question": question, "choices": [a, b]})


@when("the conversation ends and its line is closed")
def over_and_closed(ctx):
    _pc(ctx).happen({"t": "ended", "reason": "idle", "text": ""})
    ctx["ui"].idle(200)
    _pc(ctx).drop_line()
    _until(ctx, lambda: ctx["ui"].page.evaluate("!!TALK&&TALK.over&&!TALK.ws"), "over, and its line closed")


@then(parsers.parse('the bar says "{text}"'))
def bar_says(ctx, text):
    _until(ctx, lambda: text in ctx["ui"].page.inner_text("#talkBar"), lambda: ctx["ui"].page.inner_text("#talkBar"))


@then(parsers.parse('the conversation does not read "{text}"'))
def reads_not(ctx, text):
    assert text not in _log(ctx)


@then(parsers.parse('the conversation reads "{text}" once'))
def reads_once(ctx, text):
    assert _log(ctx).count(text) == 1, _log(ctx)


@then("all of it can be read on a small phone, with room to what is below it")
def bar_fits(ctx):
    """Seen on the owner's iPhone, 2026-12-29: "Claude needs a...", and the bar stuck to the card below it."""
    page = ctx["ui"].page
    was = page.viewport_size
    for width in (375, 320):
        page.set_viewport_size({"width": width, "height": 667})
        page.wait_for_timeout(200)
        b = page.evaluate("""() => { const t = document.getElementById('talkBarText'), r = document.createRange(); r.selectNodeContents(t);
            const bar = document.getElementById('talkBar').getBoundingClientRect(), box = t.getBoundingClientRect(), all = r.getBoundingClientRect();
            const next = [...document.querySelectorAll('main > .view.on .card')].map(c => c.getBoundingClientRect().top).filter(y => y >= bar.bottom - 1);
            return {cut: all.height > box.height + 1 || all.width > box.width + 1, gap: Math.min(...next) - bar.bottom}; }""")
        assert not b["cut"] and b["gap"] >= 8, (width, b)
    page.set_viewport_size(was)
