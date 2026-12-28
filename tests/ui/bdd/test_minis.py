from pytest_bdd import given, parsers, scenarios, then, when
import time

import pytest

from support.ui import Dashboard

pytestmark = pytest.mark.ui
scenarios("features/minis.feature")


def button(**kw):
    return dict({"no": 2, "kind": "button", "name": "Button"}, **kw)


def mic(**kw):
    return dict({"no": 0, "kind": "mic", "name": "Microphone", "from": 0, "to": 1}, **kw)


def home(nodes):
    return {"core": 2, "unsaved": False, "blind": False, "busy": 0, "nodes": nodes}


def four():
    return home([
        {"node": 1, "name": "Hall Mini", "room": "Hall", "is": "there", "ago": 4,
         "things": [mic(value=1, set=True), {"no": 1, "kind": "light", "name": "Lamp", "value": 60, "from": 0, "to": 100, "unit": 1, "set": True},
                    button(keys="F18", core=2)]},
        {"node": 4, "name": "Kitchen Mini", "room": "Kitchen", "is": "silent", "ago": 41,
         "things": [mic(value=0), {"no": 1, "kind": "switch", "name": "Fan", "value": 1, "from": 0, "to": 1, "set": True}, button(keys="CTRL+M", core=3)]},
        {"node": 7, "name": "Motor", "room": "", "is": "away", "ago": 7300,
         "things": [mic(), {"no": 3, "kind": "number", "name": "Temperature", "value": 213, "scale": -1, "unit": 2, "from": -400, "to": 1250}, button()]},
        {"node": 9, "name": "New one", "room": "Attic", "is": "unknown", "things": []},
    ])


def boxes(ctx):
    return ctx["ui"].page.locator("#miniRooms [data-mini-box]")


def wait(ctx, test, what, seconds=6):
    end = time.time() + seconds
    while time.time() < end:
        if test():
            return
        ctx["ui"].idle(60)
    raise AssertionError(what)


@given("this board is the Core of a home with four Minis")
def has_four(ctx):
    ctx["sim"].minis = four()


@given(parsers.parse("this board is the Core of a home with {n:d} Minis"))
def has_n(ctx, n):
    ctx["sim"].minis = home([{"node": i, "name": f"Mini number {i}", "room": f"Room {i % 9}", "is": "there", "ago": 1, "things": [mic(value=1), button()]}
                             for i in range(1, n + 1)])


@given("this board is the Core of a home with a pump")
def has_pump(ctx):
    ctx["sim"].minis = home([{"node": 3, "name": "Garden Mini", "room": "Garden", "is": "there", "ago": 2, "things": [
        {"no": 5, "kind": "switch", "name": "Water pump", "value": 0, "from": 0, "to": 1, "set": True, "danger": 2}]}])


@given("the pump is out of reach")
def pump_away(ctx):
    ctx["sim"].minis["nodes"][0].update({"is": "away", "ago": 900})


@given("I am on the Minis page")
def on_page(ctx, browser):
    if not ctx.get("ui"):
        ctx["ui"] = Dashboard(browser, ctx["sim"], device="phone", answers=ctx["answers"], init=ctx["init"]).open()
    ctx["ui"].page.locator("#btnMinis").wait_for(state="visible", timeout=5000)
    ctx["ui"].page.locator("#btnMinis").click()
    wait(ctx, lambda: ctx["ui"].page.locator("#miniRooms").inner_text().strip(), "the page stays empty")


@given(parsers.parse("the board is busy with a Mini for {n:d} questions"))
def busy(ctx, n):
    ctx["sim"].minis["busy"] = n


@given(parsers.parse("the things answer {n:d} questions later"))
def slow(ctx, n):
    ctx["sim"].minis["slow"] = n


@given(parsers.parse("the things refuse with {why:d}"))
def refuse(ctx, why):
    ctx["sim"].minis["why"] = why


@given(parsers.parse("{c:d} computers listen and the board knows {p:d} sentences"))
def helpers(ctx, c, p):
    ctx["sim"].minis.update(computers=c, phrases=p)


@given("the board hears none of its Minis")
def blind(ctx):
    ctx["sim"].minis["blind"] = True


@when("this board becomes the Core of a home")
def becomes(ctx):
    ctx["sim"].minis = four()
    ctx["ui"].page.evaluate("refresh()")
    ctx["ui"].idle(400)


@when("this board leaves its home")
def leaves(ctx):
    ctx["sim"].minis = None
    ctx["ui"].page.evaluate("refresh()")
    ctx["ui"].idle(400)


@when(parsers.parse('somebody speaks to "{name}"'))
def speaks(ctx, name):
    next(n for n in ctx["sim"].minis["nodes"] if n["name"] == name)["hears"] = True


@when(parsers.parse('what was said to "{name}" is being worked on'))
def works(ctx, name):
    n = next(n for n in ctx["sim"].minis["nodes"] if n["name"] == name)
    n.pop("hears"), n.update(works=True)


@when("somebody else turns the lamp off")
def other(ctx):
    ctx["sim"].minis["nodes"][0]["things"][1]["value"] = 0


@when(parsers.parse('I move "{label}" to {v:d}'))
def move(ctx, label, v):
    ctx["ui"].page.get_by_label(label, exact=True).fill(str(v))


@when(parsers.parse('I open the Mini "{name}"'))
def open_mini(ctx, name):
    ctx["ui"].page.get_by_role("button", name=f"Change {name}", exact=True).click()
    ctx["ui"].idle(200)


@when(parsers.parse('I empty "#{el_id}"'))
def empty(ctx, el_id):
    ctx["ui"].page.locator("#" + el_id).fill("")


@when(parsers.parse('somebody removes "{name}" at the computer'))
def gone(ctx, name):
    ctx["sim"].minis["nodes"] = [n for n in ctx["sim"].minis["nodes"] if n["name"] != name]


def chip(ctx, name):
    return ctx["ui"].page.locator("#miniRooms .chip", has_text=name)


@then(parsers.parse('"{name}" is still on and waits'))
def waits(ctx, name):
    assert chip(ctx, name).get_attribute("aria-pressed") == "true", "shown as off before the lamp said so"
    assert "wait" in chip(ctx, name).get_attribute("class")


@then(parsers.parse('"{name}" is still on'))
def still_on(ctx, name):
    wait(ctx, lambda: "wait" not in chip(ctx, name).get_attribute("class"), "it waits for ever")
    assert chip(ctx, name).get_attribute("aria-pressed") == "true"


@then(parsers.parse('after a moment "{name}" is off'))
def is_off(ctx, name):
    wait(ctx, lambda: chip(ctx, name).get_attribute("aria-pressed") == "false" and "wait" not in chip(ctx, name).get_attribute("class"), f"{name} is not off")


@then(parsers.parse('"{name}" cannot be tapped'))
def dead(ctx, name):
    assert chip(ctx, name).is_disabled()


@then(parsers.parse('in the end I see the message "{text}"'))
def in_the_end(ctx, text):
    wait(ctx, lambda: text in ctx["ui"].page.locator("#toasts").inner_text(), f"never told: {text}", 12)


@then(parsers.re(r'(after a moment )?the Mini "(?P<name>[^"]+)" says "(?P<text>.+)"$'))
def says(ctx, name, text):
    box = boxes(ctx).filter(has=ctx["ui"].page.get_by_text(name, exact=True))
    wait(ctx, lambda: box.count() == 1 and text in box.inner_text() or any(
        text in (i.get_attribute("value") or "") + " " + box.inner_text() for i in box.locator("input").all()), f"{name} does not say {text!r}: {box.all_inner_texts()}")


@then("the Minis icon is hidden")
def icon_hidden(ctx):
    assert not ctx["ui"].page.locator("#btnMinis").is_visible()


@then(parsers.parse("the Minis icon shows {n:d}"))
def icon_shows(ctx, n):
    wait(ctx, lambda: ctx["ui"].page.locator("#btnMinis").is_visible() and ctx["ui"].page.locator("#miniN").inner_text() == str(n), "the number is wrong")


@then(parsers.parse('the tab bar has no "{name}"'))
def no_tab(ctx, name):
    assert ctx["ui"].page.evaluate("n => [...document.querySelectorAll('#tabbar [data-v], #navlist [data-v]')].every(b => !b.textContent.includes(n))", name)


@then("there is no warning about the board's radio")
def no_warning(ctx):
    assert not ctx["ui"].page.locator("#miniBlind").is_visible()
    assert not ctx["ui"].page.locator("#miniUnsaved").is_visible()


@then("the board is not asked for its Minis any more")
def left_alone(ctx):
    ctx["ui"].idle(400)
    before = len(ctx["sim"].received("mini_list"))
    ctx["ui"].idle(4500)
    assert len(ctx["sim"].received("mini_list")) == before, "it goes on asking though nobody looks"


@then(parsers.parse('the Mini\'s shortcut still reads "{text}"'))
def still(ctx, text):
    assert ctx["ui"].page.locator("#mi_k2").input_value() == text


@then(parsers.parse("the list shows {n:d} Minis"))
def shows(ctx, n):
    wait(ctx, lambda: boxes(ctx).count() == n, f"not {n}")


def slider(ctx, label):
    return ctx["ui"].page.get_by_label(label, exact=True)


@when(parsers.parse('my finger pulls "{label}" to {v:d} and then scrolls the page'))
def pulled(ctx, label, v):
    # What a browser does when the touch becomes a scroll: input events, then pointercancel, and never a change.
    slider(ctx, label).evaluate("(b, v) => { b.value = v; b.dispatchEvent(new Event('input', {bubbles: true}));"
                                " b.dispatchEvent(new PointerEvent('pointercancel', {bubbles: true})); }", v)


@then(parsers.parse('after a moment the slider "{label}" stands at {v:d}'))
def stands_at(ctx, label, v):
    wait(ctx, lambda: slider(ctx, label).input_value() == str(v), f"the slider {label} never showed {v}")


@then("no lamp was set from this page")
def none_set(ctx):
    assert not ctx["sim"].received("mini_set")


@then(parsers.parse('the Mini "{name}" has nothing to mute'))
def no_mute(ctx, name):
    assert boxes(ctx).filter(has_text=name).count() == 1
    assert boxes(ctx).filter(has_text=name).locator("[data-mic]").count() == 0


@when(parsers.parse('I mute the Mini "{name}"'))
def mute_it(ctx, name):
    ctx["ui"].page.get_by_role("button", name=f"Mute {name}", exact=True).tap()


@when(parsers.parse('I let the Mini "{name}" listen again'))
def unmute_it(ctx, name):
    ctx["ui"].page.get_by_role("button", name=f"Let listen: {name}", exact=True).tap()


@when("a new program 0.10.0 is coming from the computer")
def program_comes(ctx):
    h = ctx["sim"].minis
    for n in h["nodes"]:
        n["v"] = "0.9.2"
    h["program"] = {"is": 1, "v": "0.10.0"}


@when("it goes out and 1 Mini has it")
def program_out(ctx):
    h = ctx["sim"].minis
    h["nodes"][0]["v"] = "0.10.0"
    h["program"] = {"is": 3, "v": "0.10.0"}


@when("one tried it three times and went back")
def program_back(ctx):
    ctx["sim"].minis["nodes"][1]["back"] = True


@when("it is over")
def program_over(ctx):
    h = ctx["sim"].minis
    h["program"] = None
    h["nodes"][1].pop("back")
    wait(ctx, lambda: not ctx["ui"].page.locator("#miniProg").is_visible(), "still said")


@then("nothing is said about a new program")
def no_program_line(ctx):
    wait(ctx, lambda: not ctx["ui"].page.locator("#miniProg").is_visible(), "a line about a program")
