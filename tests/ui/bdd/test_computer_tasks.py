import json

import pytest
from pytest_bdd import given, parsers, scenarios, then, when

pytestmark = pytest.mark.ui
scenarios("features/computer_tasks.feature")


def _ui(ctx):
    return ctx["ui"]


@given("the board's agent link is on")
def link_on(ctx):
    ctx["sim"].agent_link = True


@given("the board's agent link is off")
def link_off(ctx):
    ctx["sim"].agent_link = False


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
    ui = _ui(ctx)
    ui.page.locator("#taskChips button", has_text=title).first.click()
    ui.idle(150)


def _until(ui, pred, what, tries=40):
    for _ in range(tries):
        if pred():
            return
        ui.idle(100)
    raise AssertionError(what)


@when(parsers.parse('the computer prints "{line}"'))
def computer_prints(ctx, line):
    ui, sim = _ui(ctx), ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    sim.term_output([line.replace('\\"', '"')])
    ui.idle(200)


@when(parsers.parse("the computer finishes with code {code:d}"))
def computer_finishes(ctx, code):
    ui, sim = _ui(ctx), ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    sim.term_output([], code=code)
    ui.idle(200)


@when("nothing comes back from the computer")
@when("nothing more comes back from the computer")
def nothing_back(ctx):
    ui, sim = _ui(ctx), ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    sim.term_silence()
    ui.idle(200)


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
