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
