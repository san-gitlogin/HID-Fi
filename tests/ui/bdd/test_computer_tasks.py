import json

import pytest
from pytest_bdd import given, parsers, scenarios, then, when

pytestmark = pytest.mark.ui
scenarios("features/computer_tasks.feature")


def _until(ui, pred, what, tries=40):
    for _ in range(tries):
        if pred():
            return
        ui.idle(100)
    raise AssertionError(what)


def _ui(ctx):
    return ctx["ui"]


@given("the board cannot tell which computer it is plugged into")
def os_unknown(ctx):
    ctx["sim"].host_manual = None
    ctx["sim"].host_detected = "unknown"


@given(parsers.parse('another phone is running the task "{title}"'))
def other_phone_task(ctx, title):
    r = ctx["sim"].handle({"cmd": "term_run", "line": "true", "title": title, "os": "mac"}, "serial")[0]
    assert r["status"] == "ok", r


@when(parsers.parse('I tap the task "{title}"'))
def tap_task(ctx, title):
    """As a person does: its group's tab first (unless a search shows it), then its row."""
    ui = _ui(ctx)
    row = ui.page.locator("#taskChips .taskrow", has_text=title)
    if not row.count():
        group = ui.page.evaluate("t => (TASKS.find(x => x.t === t) || {}).c", title)
        assert group, f"no task {title!r}"
        ui.page.locator(f'#taskTabs [data-taskgroup="{group}"]').click()
        ui.idle(100)
    ui.page.locator("#taskChips .taskrow", has_text=title).first.click()
    ui.idle(200)


@when("I run it")
def run_it(ctx):
    ui = _ui(ctx)
    ui.page.locator("#btnTaskGo").click()
    ui.idle(300)


@when(parsers.parse('I open "{label}"'))
def open_details(ctx, label):
    ui = _ui(ctx)
    ui.page.locator("details summary, button[aria-expanded]", has_text=label).first.click()
    ui.idle(150)


@when("I close the sheet")
def close_sheet(ctx):
    ui = _ui(ctx)
    ui.page.locator("#sheetin .sheeth .iconbtn").click()
    ui.idle(250)


@when(parsers.parse('I press the "{key}" key'))
def press_key(ctx, key):
    ui = _ui(ctx)
    ui.page.keyboard.press(key)
    ui.idle(250)


@then("the sheet is closed")
def sheet_closed(ctx):
    assert not _ui(ctx).page.evaluate("document.getElementById('sheet').classList.contains('on')")


@then(parsers.parse('the sheet says "{text}"'))
def sheet_says(ctx, text):
    _ui(ctx).page.wait_for_function("t => document.getElementById('sheet').classList.contains('on') && "
                                    "document.getElementById('sheetin').innerText.includes(t)", arg=text, timeout=4000)


@then(parsers.parse('the task list shows "{title}"'))
def list_shows(ctx, title):
    assert _ui(ctx).page.locator("#taskChips .taskrow", has_text=title).count(), title


@then(parsers.parse('the task list does not show "{title}"'))
def list_hides(ctx, title):
    assert not _ui(ctx).page.locator("#taskChips .taskrow", has_text=title).count(), title


@when(parsers.parse('I tap the task tab "{group}"'))
def tap_tab(ctx, group):
    ui = _ui(ctx)
    ui.page.locator(f'#taskTabs [data-taskgroup="{group}"]').click()
    ui.idle(150)


@when(parsers.parse('I focus the task tab "{group}"'))
def focus_tab(ctx, group):
    _ui(ctx).page.locator(f'#taskTabs [data-taskgroup="{group}"]').focus()


@then(parsers.parse('the task tab "{group}" is selected'))
def tab_selected(ctx, group):
    ui = _ui(ctx)
    assert ui.page.locator(f'#taskTabs [data-taskgroup="{group}"]').get_attribute("aria-selected") == "true"


@then(parsers.parse('"#{el_id}" is shown'))
def el_shown(ctx, el_id):
    assert _ui(ctx).page.evaluate("id => !document.getElementById(id).hidden", el_id), el_id


@then(parsers.parse('"#{el_id}" is hidden'))
def el_hidden(ctx, el_id):
    _ui(ctx).page.wait_for_function("id => document.getElementById(id).hidden", arg=el_id, timeout=4000)


@given("the computer takes the typing slowly")
def slow_typing(ctx):
    ctx["sim"].term_slow = True


@when("the typing has arrived")
def typing_arrived(ctx):
    ctx["sim"].term_typed()
    _ui(ctx).idle(200)


@then(parsers.parse('the task step "{name}" is current'))
def step_current(ctx, name):
    _ui(ctx).page.wait_for_function("n => [...document.querySelectorAll('#taskSteps li')].some(l => "
                                    "l.textContent === n && l.classList.contains('now'))", arg=name, timeout=4000)


@then("the typing progress shows")
def progress_shows(ctx):
    ui = _ui(ctx)
    ui.page.wait_for_function("() => !document.getElementById('taskProgRow').hidden", timeout=4000)
    ui.idle(400)
    assert ui.page.evaluate("document.getElementById('taskProg').getBoundingClientRect().width") > 0


@then("the answer shows large")
def answer_large(ctx):
    _ui(ctx).page.wait_for_function("() => document.getElementById('taskLines').classList.contains('big')", timeout=4000)


@then(parsers.parse("the board receives a {n:d}nd term_run"))
def nth_run(ctx, n):
    _until(_ui(ctx), lambda: len(ctx["sim"].received("term_run")) >= n, f"term_runs: {len(ctx['sim'].received('term_run'))}")


@then("the task's result shows in the card")
def result_in_card(ctx):
    ui = _ui(ctx)
    ui.page.wait_for_function("() => document.getElementById('taskOut').parentNode.id === 'taskHome' && "
                              "!document.getElementById('taskOut').hidden", timeout=4000)


@then("every task row is at least 44 px tall and says its name and what it does")
def rows_accessible(ctx):
    ui = _ui(ctx)
    bad = []
    for g in ui.page.evaluate("TASK_GROUPS.map(g => g[0])"):
        ui.page.locator(f'#taskTabs [data-taskgroup="{g}"]').click()
        ui.idle(80)
        bad += ui.page.evaluate("""() => [...document.querySelectorAll('#taskChips .taskrow')].filter(b => {
            const r = b.getBoundingClientRect(), t = (b.innerText || '').trim().split('\\n');
            return r.height < 44 || r.width < 44 || t.length < 2 || !t[0] || !t[1]; }).map(b => b.innerText)""")
    assert not bad, f"rows too small or without a name and description: {bad}"


@then(parsers.parse('the board receives a term_run whose line starts with "{start}"'))
def term_line_starts(ctx, start):
    ui, sim = _ui(ctx), ctx["sim"]
    _until(ui, lambda: any(str(g.get("line", "")).startswith(start) for g in sim.received("term_run")),
           f"no term_run starting {start!r}: {[g.get('line') for g in sim.received('term_run')]}")


@then(parsers.parse('the task banner reads "{title}"'))
def banner_reads(ctx, title):
    ui = _ui(ctx)
    ui.page.wait_for_function("t => !document.getElementById('taskBanner').hidden && "
                              "document.getElementById('taskBannerText').textContent === t", arg=title, timeout=4000)


@then("the task banner is hidden")
def banner_hidden(ctx):
    ui = _ui(ctx)
    ui.page.wait_for_function("() => document.getElementById('taskBanner').hidden", timeout=4000)



@when("the computer says the typing arrived changed")
def garbled_once(ctx):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    sim.term_garbled(False)
    ui.idle(200)


@when("the computer says the typing arrived changed again")
def garbled_twice(ctx):
    ctx["sim"].term_garbled(True)
    ctx["ui"].idle(200)


@then(parsers.parse('the keyboard focus is on the task "{title}"'))
def focus_on_task(ctx, title):
    _ui(ctx).page.wait_for_function("t => { const a = document.activeElement; return a && a.classList.contains('taskrow') "
                                    "&& a.innerText.includes(t); }", arg=title, timeout=3000)



@then(parsers.parse("the board receives a {n:d}st term_run only"))
def only_n_runs(ctx, n):
    _ui(ctx).idle(400)
    got = len(ctx["sim"].received("term_run"))
    assert got == n, f"{got} term_runs"


@then(parsers.parse('"#{el_id}" eventually contains "{text}"'))
def eventually_contains(ctx, el_id, text):
    ui = _ui(ctx)
    _until(ui, lambda: text in ui.page.locator("#" + el_id).inner_text(), f"#{el_id} never contained {text!r}")


@then(parsers.parse('the board sent a wake packet to "{name}"'))
def wake_sent(ctx, name):
    comp = ctx["sim"].comp
    _until(_ui(ctx), lambda: getattr(comp, "wol_sent", []), "no wake packet")
    x = next(p for p in comp.paired if p["name"] == name)
    assert x["wmac"] in comp.wol_sent


@given(parsers.parse('the board is on the home network at "{ip}"'))
def on_home_at(ctx, ip):
    ctx["sim"].sta.update(phase="online", ssid="HomeNet", ip=ip)
    ctx["sim"].net["last_ip"] = ip


@when("I tap the voice button")
def tap_voice(ctx):
    ui = _ui(ctx)
    # the Companion's HTTPS voice page stands in here (its real one is tested in hidfi-stream and end to end)
    ui.page.context.route("https://**/voice*", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>voice</p>"))
    with ui.page.context.expect_page(timeout=10000) as p:
        ui.page.locator("#btnVoice").click()
    ctx["voice_win"] = p.value
    _until(ui, lambda: "/voice#" in (ctx["voice_win"].url or ""), f"the window went to {ctx['voice_win'].url}")


@then("a voice window opens at the Companion's secure address with a ticket")
def voice_window(ctx):
    url = ctx["voice_win"].url
    assert url.startswith("https://") and "/voice#" in url and "ticket=" in url and "tn=" in url, url
    assert ctx["sim"].received("screen_ticket"), "the board gave a ticket"


@when(parsers.parse('the voice page says "{text}"'))
def voice_says(ctx, text):
    ui = _ui(ctx)
    origin = ui.page.evaluate("VOICE_ORIGIN")
    ui.page.evaluate("([o,t]) => window.dispatchEvent(new MessageEvent('message', {origin:o, data:{type:'hidfi-voice', text:t}}))",
                     [origin, text])
    ui.idle(200)


@when(parsers.parse('another site posts "{text}" as voice'))
def other_site(ctx, text):
    ui = _ui(ctx)
    ui.page.evaluate("t => window.dispatchEvent(new MessageEvent('message', {origin:'https://evil.example', data:{type:'hidfi-voice', text:t}}))", text)
    ui.idle(200)


@then(parsers.parse('"#{el_id}" holds "{text}"'))
def holds(ctx, el_id, text):
    assert _ui(ctx).page.input_value("#" + el_id) == text


@then(parsers.parse('the task "{title}" is listed'))
def task_listed(ctx, title):
    assert _ui(ctx).page.locator("#taskChips .taskrow", has_text=title).count() >= 1


@then("the search box is empty")
def search_empty(ctx):
    assert _ui(ctx).page.input_value("#taskAsk") == ""


@when(parsers.parse('the voice page says "{text}" and goes back'))
def voice_says_back(ctx, text):
    ui = _ui(ctx)
    origin = ui.page.evaluate("VOICE_ORIGIN")
    ui.page.evaluate("([o,t]) => window.dispatchEvent(new MessageEvent('message', {origin:o, data:{type:'hidfi-voice', text:t, back:true}}))",
                     [origin, text])
    ui.idle(300)


@then("the voice tab is closed")
def voice_closed(ctx):
    assert _ui(ctx).page.evaluate("VOICE_WIN && VOICE_WIN.closed"), "the dashboard closed the tab it opened"


@given("the browser blocks tabs a page opens by itself")
def blocks_tabs(ctx):
    # a browser's popup blocker: window.open after a wait gives null; a tap's own window.open still works
    _ui(ctx).page.evaluate("""() => { const real = window.open.bind(window);
        window.open = (u, n) => (u ? real(u, n) : null); }""")


@when("I tap the voice button with the tab blocked")
def tap_voice_blocked(ctx):
    ui = _ui(ctx)
    ui.page.context.route("https://**/voice*", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>voice</p>"))
    ui.page.locator("#btnVoice").click()
    ui.idle(400)


@when('I tap "Open voice" and the voice tab opens')
def tap_open_voice(ctx):
    ui = _ui(ctx)
    with ui.page.context.expect_page(timeout=10000) as p:
        ui.page.get_by_role("button", name="Open voice").click()
    ctx["voice_win"] = p.value
    ui.idle(250)
    assert not ui.page.evaluate("document.getElementById('sheet').classList.contains('on')"), "the sheet goes away"
    assert ui.page.evaluate("!!VOICE_WIN"), "the dashboard holds the tab, so it can close it on the way back"


@when("the voice tab is blocked on an iPhone")
def blocked_on_iphone(ctx):
    ui = _ui(ctx)
    ui.page.evaluate("""() => { Object.defineProperty(navigator, 'userAgent', {get: () =>
        'Mozilla/5.0 (iPhone; CPU iPhone OS 18_2 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.2 Mobile/15E148 Safari/604.1'});
        voiceBlocked('https://192.168.0.5:8787/voice#x'); }""")
    ui.idle(250)


@when("I tap the voice button expecting no voice tab")
def tap_voice_no_tab(ctx):
    ui = _ui(ctx)
    ui.page.context.route("https://**/voice*", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>voice</p>"))
    ui.page.locator("#btnVoice").click()
    ui.idle(600)
    opened = [p for p in ui.page.context.pages if p is not ui.page and not p.is_closed()]
    assert not any("/voice" in (p.url or "") for p in opened), [p.url for p in opened]


def _ask_ticket(ui, origin):
    ui.page.evaluate("""o => { window.__sent = []; window.postMessage = (d, to) => window.__sent.push([d, to]);
        window.dispatchEvent(new MessageEvent('message', {origin: o, source: window, data: {type: 'hidfi-voice-ticket'}})); }""",
                     origin)
    ui.idle(600)


@when("the voice page asks for a fresh ticket")
def ask_fresh(ctx):
    ui = _ui(ctx)
    _ask_ticket(ui, ui.page.evaluate("VOICE_ORIGIN"))


@when("another page asks for a fresh ticket")
def ask_fresh_other(ctx):
    _ask_ticket(_ui(ctx), "https://evil.example")


@then("the dashboard sent a fresh ticket to the voice page only")
def sent_fresh(ctx):
    ui = _ui(ctx)
    sent, origin = ui.page.evaluate("window.__sent"), ui.page.evaluate("VOICE_ORIGIN")
    assert len(sent) == 1 and sent[0][0]["type"] == "hidfi-voice-ticket" and sent[0][0]["ticket"], sent
    assert sent[0][1] == origin, "only to that Companion's page"


@then("the dashboard sent nothing to it")
def sent_nothing(ctx):
    assert _ui(ctx).page.evaluate("window.__sent") == []


@then(parsers.parse('the Companion on "{name}" was not asked anything'))
def companion_not_asked(ctx, name):
    _ui(ctx).idle(400)
    assert ctx["notes"]["ask_pcs"][name].prompts == [], "voice text is never sent to the AI by itself"


@then("no markup from the voice text ran")
def no_markup(ctx):
    ui = _ui(ctx)
    assert not ui.page.evaluate("window.__pwned"), "the text ran as page markup"
    assert ui.page.locator("#taskChips img, #taskNone img").count() == 0


@then(parsers.parse('voice is on "{name}"'))
def voice_on(ctx, name):
    ui = _ui(ctx)
    assert ui.page.evaluate("VOICE_PC") == ctx["notes"]["ask_pcs"][name].app.id


@then(parsers.parse('I do not see the message "{text}"'))
def no_toast(ctx, text):
    ui = _ui(ctx)
    ui.idle(300)
    assert not any(text in t for t in ui.toasts()), ui.toasts()


@when("the mic is tapped while signed out")
def mic_signed_out(ctx):
    # The mic button sits under the PIN prompt on a locked board; the tap reaches voiceStart as a press would.
    ui = _ui(ctx)
    ui.page.evaluate("() => { document.getElementById('btnVoice').dispatchEvent(new PointerEvent('pointerdown', {bubbles: true})); voiceStart(); }")
    ui.idle(600)


@then("the board was asked for a voice ticket, never a screen one")
def asked_voice_ticket(ctx):
    got = ctx["sim"].received("screen_ticket")
    assert got and all(g.get("for") == "voice" for g in got), got


@when("the dashboard checks for voice")
def check_voice(ctx):
    ui = _ui(ctx)
    ui.page.evaluate("voiceAvail()")
    ui.idle(500)


@then("the top bar's mic is shown")
def top_mic_shown(ctx):
    assert _ui(ctx).page.locator("#btnVoiceTop").is_visible()


@then("the top bar's mic is hidden")
def top_mic_hidden(ctx):
    ui = _ui(ctx)
    listed = ctx["sim"].comp.command("companion_list", {}, "wifi")
    assert not ui.page.locator("#btnVoiceTop").is_visible(), (listed["paired"], ui.page.evaluate("document.getElementById('btnVoiceTop').hidden"))


@when("I tap the top bar's mic")
def tap_top_mic(ctx):
    ui = _ui(ctx)
    ui.page.evaluate("voiceAvail()")
    ui.idle(400)
    ui.page.context.route("https://**/voice*", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>voice</p>"))
    with ui.page.context.expect_page(timeout=10000) as p:
        ui.page.locator("#btnVoiceTop").click()
    ctx["voice_win"] = p.value
    ui.idle(400)


@given("something is running on the computer")
def something_running(ctx):
    # the board's terminal event for a task running (as termEvent shows it on every tab)
    _ui(ctx).page.evaluate("termEvent({phase:'running',title:'Disk space'})")


@when("I tap the voice button twice quickly")
def tap_voice_twice(ctx):
    ui = _ui(ctx)
    ui.page.context.route("https://**/voice*", lambda r: r.fulfill(status=200, content_type="text/html", body="<p>voice</p>"))
    ui.page.locator("#btnVoice").click()
    ui.page.locator("#btnVoice").click()
    ui.idle(1200)


@then("the board was asked for one voice ticket")
def one_ticket(ctx):
    got = [g for g in ctx["sim"].received("screen_ticket") if g.get("for") == "voice"]
    assert len(got) == 1, got


@then(parsers.parse('the sheet does not say "{text}"'))
def sheet_not_says(ctx, text):
    ui = _ui(ctx)
    assert ui.page.evaluate("document.getElementById('sheet').classList.contains('on')"), "the open card stays"
    assert text not in ui.page.inner_text("#sheetin")


@then(parsers.parse('the Companion on "{name}" was asked "{text}"'))
def companion_asked(ctx, name, text):
    ui = _ui(ctx)
    for _ in range(40):
        if any(text in p for p in ctx["notes"]["ask_pcs"][name].prompts):
            return
        ui.idle(100)
    raise AssertionError(ctx["notes"]["ask_pcs"][name].prompts)


@when("the voice page says it is open and ready")
def voice_alive(ctx):
    ui = _ui(ctx)
    ui.page.evaluate("o => window.dispatchEvent(new MessageEvent('message', {origin: o, data: {type: 'hidfi-voice-alive'}}))",
                     ui.page.evaluate("VOICE_ORIGIN"))
    # listen inside the voice window itself (the dashboard cannot reach into another origin, rightly)
    ctx["voice_win"].evaluate("window.__in = []; addEventListener('message', e => window.__in.push(e.data))")
    ui.idle(200)


@when("I tap the voice button again")
def tap_voice_again(ctx):
    ui = _ui(ctx)
    ui.page.locator("#btnVoice").click()
    ui.idle(600)


@then("the voice page was told to get ready again")
def told_again(ctx):
    got = ctx["voice_win"].evaluate("window.__in")
    assert any(m.get("type") == "hidfi-voice-again" for m in got), got
