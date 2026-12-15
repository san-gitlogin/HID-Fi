"""The AI tab and its terminal (D-32): features/terminal.feature."""
import pytest
from pytest_bdd import parsers, scenarios, then, when

pytestmark = pytest.mark.ui
scenarios("features/terminal.feature")


def _until(ui, pred, what, tries=40):
    for _ in range(tries):
        if pred():
            return
        ui.idle(100)
    raise AssertionError(what)


@when(parsers.parse('the computer prints "{text}" in blue'))
def prints_in_blue(ctx, text):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    sim.term_output(["\x1b[34m" + text + "\x1b[0m"])        # what `ls --color` prints
    ui.idle(200)


@when(parsers.parse('I press the "{key}" key'))
def press_key(ctx, key):
    ctx["ui"].page.keyboard.press(key)
    ctx["ui"].idle(250)


@then(parsers.parse('"#{el_id}" does not contain "{text}"'))
def not_contains(ctx, el_id, text):
    assert text not in ctx["ui"].page.locator("#" + el_id).inner_text()


@then(parsers.parse('"#{el_id}" has aria-pressed "{value}"'))
def aria_pressed(ctx, el_id, value):
    assert ctx["ui"].page.get_attribute("#" + el_id, "aria-pressed") == value


@then(parsers.parse('"#{el_id}" eventually contains "{text}"'))
def eventually_contains(ctx, el_id, text):
    ui = ctx["ui"]
    _until(ui, lambda: text in ui.page.locator("#" + el_id).inner_text(), f"#{el_id} never contained {text!r}")


# The tasks card's steps (test_computer_tasks.py), for the scenario that runs a task from it.
@when(parsers.parse('I tap the task "{title}"'))
def tap_task(ctx, title):
    ui = ctx["ui"]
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
    ctx["ui"].page.locator("#btnTaskGo").click()
    ctx["ui"].idle(300)


@then(parsers.parse('the board receives a term_run whose line starts with "{start}"'))
def term_line_starts(ctx, start):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: any(str(g.get("line", "")).startswith(start) for g in sim.received("term_run")),
           f"no term_run starting {start!r}: {[g.get('line') for g in sim.received('term_run')]}")


@then(parsers.parse('"#{el_id}" is visible'))
def visible(ctx, el_id):
    assert ctx["ui"].page.locator("#" + el_id).is_visible()


@then("the prompt is empty")
def prompt_empty(ctx):
    assert ctx["ui"].page.input_value("#termLine") == ""


@then(parsers.parse('"#{el_id}" is hidden'))
def hidden(ctx, el_id):
    assert not ctx["ui"].page.locator("#" + el_id).is_visible()


@when(parsers.parse("the screen is {w:d} by {h:d}"))
@then(parsers.parse("the screen is {w:d} by {h:d}"))
def screen_is(ctx, w, h):
    ctx["ui"].page.set_viewport_size({"width": w, "height": h})
    ctx["ui"].idle(250)


from pytest_bdd import given  # noqa: E402


@given(parsers.parse('another phone is running the task "{title}"'))
def other_phone_task(ctx, title):
    r = ctx["sim"].handle({"cmd": "term_run", "line": "true", "title": title, "os": "mac"}, "serial")[0]
    assert r["status"] == "ok", r


@given(parsers.parse("the screen is {w:d} by {h:d}"))
def given_screen(ctx, w, h):
    screen_is(ctx, w, h)


@then(parsers.parse("the terminal's text is {px:d} px"))
def text_size(ctx, px):
    got = ctx["ui"].page.evaluate("getComputedStyle(document.getElementById('termLog')).fontSize")
    assert got == f"{px}px", got


@when(parsers.parse("the computer prints {n:d} lines"))
def prints_lines(ctx, n):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    sim.term_output([f"/Users/me/line {i}" for i in range(n)])
    ui.idle(250)


@when("I scroll the terminal to the top")
def scroll_top(ctx):
    ctx["ui"].page.evaluate("(()=>{const l=document.getElementById('termLog');l.scrollTop=0;"
                            "l.dispatchEvent(new Event('scroll'));})()")
    ctx["ui"].idle(150)


@then("the terminal shows its last line")
def at_bottom(ctx):
    assert ctx["ui"].page.evaluate("(()=>{const l=document.getElementById('termLog');"
                                   "return l.scrollHeight-l.scrollTop-l.clientHeight<48;})()")


@then(parsers.parse('the board receives "{cmd}" once'))
def receives_once(ctx, cmd):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: len(sim.received(cmd)) >= 1, f"no {cmd}")
    assert len(sim.received(cmd)) == 1, sim.received(cmd)


@when(parsers.parse('I press "{key}" in "#{el_id}"'))
def press_in(ctx, key, el_id):
    ctx["ui"].page.press("#" + el_id, key)
    ctx["ui"].idle(150)


@then(parsers.parse('the prompt holds "{text}"'))
def prompt_holds(ctx, text):
    assert ctx["ui"].page.input_value("#termLine") == text


@when("the computer prints mixed colour codes")
def prints_mixed(ctx):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    sim.term_output(["\x1b[2K\x1b[1;92mok\x1b[39m plain\x1b[0m", "\x1b[4;2mdim\x1b[0m \x1b[90mgrey\x1b[m"])
    ui.idle(200)


@when("I empty the prompt")
def empty_prompt(ctx):
    ctx["ui"].page.fill("#termLine", "")
    ctx["ui"].idle(100)


@when("the board's task ends while this page hears nothing")
def task_ends_unheard(ctx):
    ui, sim = ctx["ui"], ctx["sim"]
    _until(ui, lambda: sim.term is not None, "no task was running")
    ui.idle(3200)                       # past the 3 s a just-accepted task is given
    sim.term = None                     # the board ended it; the "done" event never reached this page


@when("the page asks the board how it is")
def page_refresh(ctx):
    ctx["ui"].page.evaluate("refresh()")
    ctx["ui"].idle(400)
