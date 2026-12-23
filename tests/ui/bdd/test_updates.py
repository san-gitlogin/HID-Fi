import pytest
from pytest_bdd import given, parsers, scenarios, then

pytestmark = pytest.mark.ui
scenarios("features/updates.feature")

MB15 = 1572864        # 1.5 MB


def _wait(ui, pred, what, tries=60):
    for _ in range(tries):
        if pred():
            return
        ui.idle(100)
    raise AssertionError(what)


def _release(sim, version, sections=None, **kw):
    sim.ota["release"] = dict({"version": version, "size": MB15,
                               "changelog": [{"version": v, "text": f"What changed in {v}."}
                                             for v in (sections or [version])]}, **kw)


# ---- the board ---------------------------------------------------------------------

@given(parsers.parse('the board runs "{fw}"'))
def runs(ctx, fw):
    ctx["sim"].firmware = fw


@given(parsers.parse('a release "{v}" is published with sections "{secs}"'))
def published(ctx, v, secs):
    _release(ctx["sim"], v, [s.strip() for s in secs.split(",")])


@given(parsers.parse('a security release "{v}" is published fixing "{risk}"'))
def security(ctx, v, risk):
    _release(ctx["sim"], v, security=True, risk=risk)


@given(parsers.parse('a release "{v}" is published but signed by someone else'))
def bad_sig(ctx, v):
    _release(ctx["sim"], v, bad_signature=True)


@given("the update server cannot be reached")
def unreachable(ctx):
    ctx["sim"].ota["release"] = None


@given(parsers.parse('a release "{v}" is published that updates only from "{m}"'))
def too_old(ctx, v, m):
    _release(ctx["sim"], v, refusal="too_old")


@given("the board has found that release")
def found(ctx):
    ctx["sim"]._ota_checked()


@given(parsers.parse('the board is downloading "{v}" and has {n:d} percent'))
def downloading(ctx, v, n):
    _release(ctx["sim"], v)
    ctx["sim"].ota.update(step="downloading", available=v, total=MB15, bytes=MB15 * n // 100, hold=True)


@given("the download is paused because I am using the board")
def paused(ctx):
    ctx["sim"].ota["paused"] = True


@given(parsers.parse('the board is switching to "{v}"'))
def switching(ctx, v):
    _release(ctx["sim"], v)
    ctx["sim"].ota.update(step="switching", available=v, total=MB15, bytes=MB15, hold=True)


@given(parsers.parse('the board is ready to restart into "{v}"'))
def ready(ctx, v):
    _release(ctx["sim"], v)
    ctx["sim"].ota.update(step="ready", available=v, total=MB15, bytes=MB15)


@given(parsers.parse('the board is proving the new version "{fw}"'))
def proving(ctx, fw):
    ctx["sim"].firmware = fw
    ctx["sim"].ota.update(state="pending_verify", result="verifying", slot="app1", to=fw)


@given(parsers.parse('the board was updated from "{a}" to "{b}"'))
def updated(ctx, a, b):
    ctx["sim"].firmware = b
    ctx["sim"].ota.update(result="updated", slot="app1", to=b, fresh=True, **{"from": a})


@given(parsers.parse('the board was updated from "{a}" to "{b}" several restarts ago'))
def updated_long_ago(ctx, a, b):
    ctx["sim"].firmware = b
    ctx["sim"].ota.update(result="updated", slot="app1", to=b, fresh=False, **{"from": a})


@given(parsers.parse('the update to "{fw}" was not kept because "{why}"'))
def rolled_back(ctx, fw, why):
    ctx["sim"].ota.update(result="rolled_back", to=fw, why=why, fresh=True)


@given(parsers.parse('the board lost power while it downloaded "{version}"'))
def lost_power(ctx, version):
    ctx["sim"].ota.update(interrupted=version, step="idle", available="", error="")


@given("the board has the single-slot layout")
def single(ctx):
    ctx["sim"].ota.update(layout="single", slot="app0", state="single_slot")


# ---- what the page shows ---------------------------------------------------------------

@then(parsers.parse('"#{el_id}" eventually reads "{text}"'))
def eventually_reads(ctx, el_id, text):
    loc = ctx["ui"].page.locator(f"#{el_id}")
    _wait(ctx["ui"], lambda: loc.inner_text().strip() == text, f"#{el_id} reads {loc.inner_text()!r}")


@then(parsers.parse('"#{el_id}" eventually contains "{text}"'))
def eventually_contains(ctx, el_id, text):
    loc = ctx["ui"].page.locator(f"#{el_id}")
    _wait(ctx["ui"], lambda: text in loc.inner_text(), f"#{el_id} says {loc.inner_text()!r}")


@then(parsers.parse('"#{el_id}" is shown'))
def shown(ctx, el_id):
    _wait(ctx["ui"], lambda: ctx["ui"].page.locator(f"#{el_id}").is_visible(), f"#{el_id} is hidden")


@then(parsers.parse('"#{el_id}" is hidden'))
def hidden(ctx, el_id):
    _wait(ctx["ui"], lambda: not ctx["ui"].page.locator(f"#{el_id}").is_visible(), f"#{el_id} is visible")


@then(parsers.parse('"#{el_id}" is disabled'))
def disabled(ctx, el_id):
    _wait(ctx["ui"], lambda: ctx["ui"].page.locator(f"#{el_id}").is_disabled(), f"#{el_id} is enabled")


@then(parsers.parse('"#{el_id}" is on'))
def is_on(ctx, el_id):
    _wait(ctx["ui"], lambda: "on" in (ctx["ui"].page.locator(f"#{el_id}").get_attribute("class") or "").split(), "off")


@then(parsers.parse('"#{el_id}" is off'))
def is_off(ctx, el_id):
    _wait(ctx["ui"], lambda: "on" not in (ctx["ui"].page.locator(f"#{el_id}").get_attribute("class") or "").split(), "on")


@then(parsers.parse('the message "{text}" was shown once'))
def shown_once(ctx, text):
    """After a reload the board still reports the outcome; the page must not say it again."""
    ui = ctx["ui"]
    ui.idle(2500)
    assert not any(text in t for t in ui.toasts_ever()), f"said again after a reload: {ui.toasts_ever()}"


@then(parsers.parse('the message "{text}" was never shown'))
def never_shown(ctx, text):
    ui = ctx["ui"]
    ui.idle(2500)
    assert not any(text in t for t in ui.toasts_ever()), f"an old update announced as news: {ui.toasts_ever()}"


V48_NOTES = ("- **An AI tab** (D-32): everything AI in one place - a new **Terminal**. The\n"
             "  terminal keeps every command (`ota_check` too).\n"
             "- **HID-Fi Companion names your network** (D-33, D-34): never a guess.\n")


@given(parsers.parse('a release "{v}" is published with Markdown notes'))
def published_markdown(ctx, v):
    _release(ctx["sim"], v)
    ctx["sim"].ota["release"]["changelog"] = [{"version": v, "text": V48_NOTES}]


@then(parsers.parse('the release notes have {n:d} items, the first in bold "{text}"'))
def notes_items(ctx, n, text):
    page = ctx["ui"].page
    assert page.locator("#sheetin .relnotes li").count() == n
    assert page.locator("#sheetin .relnotes li").first.locator("b").first.inner_text() == text


@then(parsers.parse('the sheet shows no "{a}" and no "{b}"'))
def sheet_clean(ctx, a, b):
    t = ctx["ui"].page.locator("#sheetin").inner_text()
    assert a not in t and b not in t, t


@given(parsers.parse('a release "{v}" is published with the notes "{text}"'))
def published_notes(ctx, v, text):
    _release(ctx["sim"], v)
    ctx["sim"].ota["release"]["changelog"] = [{"version": v, "text": text}]


@then("the release notes hold no image and ran nothing")
def notes_inert(ctx):
    page = ctx["ui"].page
    assert page.locator("#sheetin img").count() == 0
    assert not page.evaluate("window.__pwned")
    assert "<img" in page.locator("#sheetin .relnotes").inner_text()
