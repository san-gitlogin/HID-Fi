"""The AI tab on the real thing: a real board, the installed HID-Fi Companion and the real dashboard in a browser that
stands in for the phone. No AI unless asked for. What it changes it puts back: the volume, its own remembered task.

  HIDFI_PIN=... HIDFI_AI_BOARD=esp-hid-xxxxxx.local python3 -m pytest tests/board/test_ai_tab_hw.py -s
  HIDFI_REAL_AI=1 adds the tests that ask the real Claude (they spend a little of the plan).

Typing goes into a window of its own, and only when nobody has touched the computer for two minutes. macOS.
"""
import json
import os
import re
import subprocess
import sys
import time

import pytest

pytestmark = [pytest.mark.board, pytest.mark.skipif(sys.platform != "darwin", reason="reads the volume and the front app of a Mac")]
HOST = os.environ.get("HIDFI_AI_BOARD")
NAME = "HID-Fi self test"
LOG = "#talkCard"


def sh(c):
    return subprocess.run(c, shell=True, capture_output=True, text=True, timeout=60).stdout.strip()


def volume():
    return int(sh("osascript -e 'output volume of (get volume settings)'"))


def idle():
    return int(sh("ioreg -c IOHIDSystem | awk '/HIDIdleTime/ {print int($NF/1e9); exit}'"))


@pytest.fixture(scope="module")
def pw():
    if not HOST or not os.environ.get("HIDFI_PIN"):
        pytest.skip("needs HIDFI_AI_BOARD (the board's address) and HIDFI_PIN")
    from playwright.sync_api import sync_playwright
    with sync_playwright() as p:
        yield p


@pytest.fixture(scope="module")
def browser(pw):
    b = pw.chromium.launch()
    yield b
    b.close()


def phone(browser):
    c = browser.new_context(viewport={"width": 390, "height": 844}, has_touch=True)
    c.add_init_script(f"try{{sessionStorage.setItem('pin',{json.dumps(os.environ['HIDFI_PIN'])})}}catch(e){{}}")
    p = c.new_page()
    p.errors = []
    p.on("pageerror", lambda e: p.errors.append(str(e)))
    p.goto(f"http://{HOST}/")
    p.wait_for_function("()=>document.getElementById('ltext').textContent==='live'", timeout=30000)
    p.evaluate("go('ai')")
    p.wait_for_function("()=>typeof mineAsk==='function'&&wsUp&&authOK", timeout=15000)
    return p


def ask(page, m):
    return page.evaluate("m=>new Promise(r=>mineAsk(m,r))", m)


def settled(page):
    """After the app was restarted the board points at the old one for a few seconds."""
    end = time.time() + 60
    while not ask(page, {"t": "recipes"}):
        assert time.time() < end, "HID-Fi Companion does not answer"
        time.sleep(1)


def forget(page):
    for r in (ask(page, {"t": "recipes"}) or {}).get("list", []):
        if r["name"].startswith(NAME):
            ask(page, {"t": "recipe_forget", "id": r["id"]})


@pytest.fixture
def page(browser):
    p = phone(browser)
    before = volume()
    p.wait_for_timeout(800)                                 # the conversation the computer still has, if any
    p.evaluate("TALK&&talkClose()")
    settled(p)
    forget(p)
    yield p
    try:
        p.evaluate("TALK&&TALK.busy&&!TALK.over&&talkStop()")
        p.evaluate("TALK&&talkClose()")
        forget(p)
    finally:
        sh(f"osascript -e 'set volume output volume {before}'")
        errors = p.errors
        p.context.close()
    assert not errors, errors


def keep(page, steps, params=(), name=NAME):
    got = ask(page, {"t": "recipe_save", "recipe": {"id": "", "name": name, "says": [], "params": list(params), "steps": steps}})
    assert got and got.get("saved"), got
    page.evaluate("x=>mineGot(x)", got)
    return got["saved"]


def run(page, name=NAME):
    page.locator("#mineList .taskrow", has_text=name).first.click()
    page.click("#btnMineRun")


def until(page, text, seconds=40):
    end = time.time() + seconds
    while time.time() < end:
        t = page.locator(LOG).inner_text()
        if text in t:
            return t
        time.sleep(.2)
    raise AssertionError(f"{text!r} not in the conversation:\n{page.locator(LOG).inner_text()}")


# First: the keys pressed by the tests below count as somebody at the computer.
def test_real_typing_after_a_yes_lands_in_the_window_that_was_named(page, pw):
    # The round before this one pressed keys too: wait it out. A person goes on using it, and then this is skipped.
    end = time.time() + 150
    while idle() < 120 and time.time() < end:
        time.sleep(2)
    if idle() < 120:
        pytest.skip(f"somebody used this computer {idle()} s ago: typing waits until it is free")
    b = pw.chromium.launch(headless=False)
    try:
        w = b.new_page()
        w.set_content("<title>HID-Fi self test</title><input id=i autofocus style='font-size:30px;width:90%'><p id=p></p>"
                      "<script>i.onkeydown=e=>{if(e.key==='Enter')p.textContent='ENTER '+i.value}</script>")
        w.bring_to_front()
        w.focus("#i")
        time.sleep(1.5)
        app = sh("lsappinfo info -only name $(lsappinfo front)").split('"')[-2]
        if "Chrom" not in app:
            pytest.skip(f"{app} is in front, not the test's own window")
        keep(page, [{"why": "Type it", "press": [{"text": "hello $WHO"}, {"keys": "ENTER"}], "app": app}], [{"name": "WHO", "ask": "Who?", "default": "World 42!"}])
        run(page)
        t = until(page, "Press these keys?")
        assert 'type "hello World 42!"' in t and f"in {app}" in t
        assert w.input_value("#i") == "", "nothing before the yes"
        page.get_by_role("button", name="Allow this once").click()
        until(page, "Done.")
        assert w.inner_text("#p") == "ENTER hello World 42!"
    finally:
        b.close()


real_ai = pytest.mark.skipif(not os.environ.get("HIDFI_REAL_AI"), reason="asks the real Claude: HIDFI_REAL_AI=1")


def test_a_remembered_task_runs_from_the_phone_and_its_result_is_the_answer(page):
    keep(page, [{"why": "Count", "run": "echo \"$WORD\" | wc -c | tr -d ' '", "save": "N", "check": "[[ -n \"$N\" ]]"},
                {"why": "Say it", "run": "echo \"$WORD has $((N-1)) letters\""}], [{"name": "WORD", "ask": "Which word?", "default": "zebra"}])
    t = time.time()
    run(page)
    until(page, "zebra has 5 letters")
    print(f"\n  from the tap to the answer: {time.time() - t:.1f} s")


def test_real_keys_change_the_real_volume_once_with_two_phones_open(page, browser):
    before = volume()
    if before < 20:
        sh("osascript -e 'set volume output volume 50'")
        before = 50
    keep(page, [{"why": "Turn it down", "press": [{"media": "volume_down"}]}, {"why": "Read it", "run": "sleep 1; osascript -e 'output volume of (get volume settings)'"}])
    other = phone(browser)                                  # sees the same conversation, and is offered the same keys
    run(page)
    other.evaluate("talkResume()")
    until(page, "Read it")
    end = time.time() + 15
    while page.locator(".tsaid").count() == 0 and time.time() < end:
        time.sleep(.2)
    said = int(page.locator(".tsaid").last.inner_text())
    other.context.close()
    print(f"\n  volume {before} -> {said}")
    assert said == volume()
    assert 0 < before - said <= 7, "one press of the volume key is a sixteenth"


def test_keys_for_an_app_that_is_not_in_front_are_not_pressed(page):
    keep(page, [{"why": "Type it", "press": [{"text": "must not appear"}], "app": "No Such App"}])
    run(page)
    t = until(page, "did not work this time", 40)
    assert "Press these keys?" not in t


def test_stop_ends_a_long_step(page):
    keep(page, [{"why": "Wait long", "run": "sleep 47"}])
    run(page)
    until(page, "Wait long")
    time.sleep(.5)
    assert sh("pgrep -fl 'sleep 4[7]'")
    page.click("#btnTalkStop")
    until(page, "Stopped")
    time.sleep(1)
    assert not sh("pgrep -fl 'sleep 4[7]'"), "the command goes on"


def test_the_page_reloaded_in_the_middle_finds_it_again(page):
    keep(page, [{"why": "Take a moment", "run": "sleep 6; echo it is there"}])
    run(page)
    until(page, "Take a moment")
    page.reload()
    page.wait_for_function("()=>document.getElementById('ltext').textContent==='live'", timeout=30000)
    page.evaluate("go('ai')")
    until(page, "it is there")


def answered(page, seconds=90):
    """The answer; or what the conversation shows instead."""
    end = time.time() + seconds
    while time.time() < end:
        if page.locator(".tsaid").count():
            return page.locator(".tsaid").last.inner_text()
        if page.locator(".tneed").count():
            break
        time.sleep(.2)
    raise AssertionError("no answer:\n" + page.locator(LOG).inner_text())


@real_ai
def test_the_real_claude_answers_and_is_remembered_and_extended(page):
    page.fill("#taskAsk", "how many cores does this computer's processor have? just the number in a sentence")
    page.click("#btnTaskAsk")
    first = answered(page)
    n = sh("sysctl -n hw.ncpu")
    assert re.search(rf"\b({n}|{sh('sysctl -n hw.physicalcpu')})\b", first), first
    page.click("#btnTalkKeep")
    page.wait_for_selector("#btnKeep", timeout=120000)
    page.fill("#keepName", NAME)
    page.click("#btnKeep")
    until(page, "Kept as")
    page.click("#btnTalkClose")
    page.locator("#mineList .taskrow", has_text=NAME).click()
    page.locator("#sheet details.tscmd summary").click()
    page.fill("#mineChange", "also say how much memory it has, in GB, in the same sentence")
    page.click("#btnMineChange")
    answered(page)
    page.click("#btnTalkKeep")
    page.wait_for_selector("#btnKeep", timeout=120000)
    assert "Update" in page.locator(".tkeep").inner_text()
    page.click("#btnKeep")
    until(page, "Updated")
    page.click("#btnTalkClose")
    t = time.time()
    run(page)
    said = answered(page, 30)
    print(f"\n  extended, run with no AI in {time.time() - t:.1f} s: {said}")
    assert str(int(sh("sysctl -n hw.memsize")) // 2**30) in said and re.search(rf"\b({n}|{sh('sysctl -n hw.physicalcpu')})\b", said)


def playing():
    """A browser that plays keeps the Mac awake, and says so."""
    return [l.strip() for l in sh("pmset -g assertions").splitlines() if re.search(r"Chrome|Safari|WebKit|coreaudiod|Arc|Firefox", l)
            and re.search(r"[Vv]ideo|[Aa]udio|[Pp]lay", l)]


from support.browser_tabs import close, tabs  # noqa: E402


@pytest.fixture
def own_tabs():
    """Whatever the test opened in the person's browser is closed again, whatever happens; a tab left behind fails it.
    (The owner found 20 YouTube tabs after a day of these runs, 2026-12-23.)"""
    ran = sh("pgrep -x 'Google Chrome'")
    before = tabs()
    yield
    time.sleep(1)
    close(i for i in tabs() if i not in before)
    left = {i: u for i, u in tabs().items() if i not in before}
    if not ran:
        sh("osascript -e 'tell application \"Google Chrome\" to if (count windows) is 0 then quit'")
    assert not left, f"left open: {left}"


def front_video():
    """The YouTube video in Chrome's front tab."""
    m = re.search(r"(?:v=|youtu\.be/|/live/)([\w-]{11})", sh("osascript -e 'tell application \"Google Chrome\" to get URL of active tab of front window'"))
    return m and m.group(1)


@pytest.mark.skipif(os.environ.get("HIDFI_REAL_AI") != "youtube", reason="opens YouTube on this computer: HIDFI_REAL_AI=youtube")
def test_the_owners_own_request_plays_on_the_screen_then_again_with_no_ai(page, own_tabs):
    """The request this stage began with. Opens pages in the default browser, quietly, and pauses at the end."""
    sh("osascript -e 'set volume output volume 6'")
    before = playing()
    t = time.time()
    page.fill("#taskAsk", "open youtube, find the channel THE NBX and see if they live streamed recently, I want to watch it")
    page.click("#btnTaskAsk")
    page.wait_for_selector(".tsaid, .tneed", timeout=170000)
    assert page.locator(".tneed").count() == 0, "it asked: " + page.locator(".tneed").inner_text()
    took = time.time() - t
    said = page.locator(".tsaid").last.inner_text()
    time.sleep(6)
    now = playing()
    opened = front_video()
    steps = page.locator(".tstep").count()
    print(f"\n  {took:.0f} s, {steps} commands, no tap: {said}\n  playing before: {before}\n  playing after:  {now}\n  opened: {opened}")
    page.evaluate("send({cmd:'media',key:'play_pause'})")
    assert [x for x in now if x not in before], "nothing began to play"

    page.click("#btnTalkKeep")
    page.wait_for_selector("#btnKeep, .tnote", timeout=170000)
    print("  " + page.locator(LOG).inner_text()[-500:].replace("\n", " | "))
    for x in page.locator(".tkeep .rsteps li").all_text_contents():
        print("  STEP " + x)
    page.fill("#keepName", NAME)
    page.click("#btnKeep")
    until(page, "Kept as")
    page.click("#btnTalkClose")
    t = time.time()
    run(page)
    page.wait_for_selector(".tsaid, .tneed", timeout=60000)
    print(f"  remembered, with no AI: {time.time() - t:.1f} s: {page.locator('.tsaid, .tneed').last.inner_text()}")
    assert page.locator(".tneed").count() == 0, "the remembered task asked:\n" + page.locator(LOG).inner_text()
    time.sleep(6)
    again = playing()
    page.evaluate("send({cmd:'media',key:'play_pause'})")
    assert again, "nothing plays"
    second = front_video()
    print(f"  opened: {second}")
    assert opened and second == opened, f"with the AI {opened}, remembered {second}: not what was asked for"
