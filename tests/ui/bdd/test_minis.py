from pytest_bdd import given, parsers, scenarios, then, when
import pytest

pytestmark = pytest.mark.ui
scenarios("features/minis.feature")


def button(**kw):
    return dict({"no": 2, "kind": "button", "name": "Button"}, **kw)


def home(nodes):
    return {"core": 2, "unsaved": False, "blind": False, "busy": 0, "nodes": nodes}


def four():
    return home([
        {"node": 1, "name": "Hall Mini", "room": "Hall", "is": "there", "ago": 4,
         "things": [{"no": 0, "kind": "mic", "name": "Microphone", "value": 1, "to": 0},
                    {"no": 1, "kind": "light", "name": "Lamp", "value": 60, "to": 100}, button(keys="F18", core=2)]},
        {"node": 4, "name": "Kitchen Mini", "room": "Kitchen", "is": "silent", "ago": 41,
         "things": [{"no": 1, "kind": "switch", "name": "Fan", "value": 1, "to": 1}, button(keys="CTRL+M", core=3)]},
        {"node": 7, "name": "Motor", "room": "", "is": "away", "ago": 7300,
         "things": [{"no": 3, "kind": "number", "name": "Temperature", "value": 213, "scale": -1, "to": 500}, button()]},
        {"node": 9, "name": "New one", "room": "Attic", "is": "unknown", "things": []},
    ])


@given("this board is the Core of a home with four Minis")
def has_four(ctx):
    ctx["sim"].minis = four()


@given(parsers.parse("this board is the Core of a home with {n:d} Minis"))
def has_n(ctx, n):
    ctx["sim"].minis = home([{"node": i, "name": f"Mini number {i}", "room": "", "is": "there", "ago": 1, "things": [button()]}
                             for i in range(1, n + 1)])


@given(parsers.parse("the board is busy with a Mini for {n:d} questions"))
def busy(ctx, n):
    ctx["sim"].minis["busy"] = n


@given("the board hears none of its Minis")
def blind(ctx):
    ctx["sim"].minis["blind"] = True


@when("this board becomes the Core of a home")
def becomes(ctx):
    ctx["sim"].minis = four()
    ctx["ui"].page.evaluate("refresh()")
    ctx["ui"].idle(400)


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


@then(parsers.parse('the Mini\'s shortcut still reads "{text}"'))
def still(ctx, text):
    assert ctx["ui"].page.locator("#mi_k2").input_value() == text


@then("there is no warning about the board's radio")
def no_warning(ctx):
    assert not ctx["ui"].page.locator("#miniBlind").is_visible()
    assert not ctx["ui"].page.locator("#miniUnsaved").is_visible()


@then(parsers.parse('the list says nothing of "{text}"'))
def nothing_of(ctx, text):
    assert text not in ctx["ui"].page.locator("#miniList").inner_text()


@then("the Minis card is hidden")
def hidden(ctx):
    assert not ctx["ui"].page.locator("#miniCard").is_visible()


@then(parsers.parse("the list shows {n:d} Minis"))
def shows(ctx, n):
    ctx["ui"].idle(300)
    assert ctx["ui"].page.locator("#miniList .item").count() == n
