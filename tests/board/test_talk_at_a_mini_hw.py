"""Whole conversations at real Minis (docs/TEST_PLAN_MINI_VOICE.md): the wake word on the chip, the radio, a real HID-Fi, the real Companion with its
speech model and its hands. Only the AI is scripted (support/scripted_ai.py). The same cases without a board: companion/.../minis/talks.rs.

    python3 tests/run.py --tier board --board -- --mini-port <a Mini> --second-mini-port <another one>

Both Minis need the test build, the HID-Fi belongs to no home. Nothing sounds in the room."""
import ctypes
import time

import pytest

from support import mini_bench as mb
from support.mini_bench import ASKS, DONE, LIGHT, NOT_POSSIBLE, NOTHING, SIGN, WORKING, until

pytestmark = [pytest.mark.board, pytest.mark.xdist_group("board")]

PLAN = [["clean", [["ask", "Which folder?", ["Downloads", "Desktop"]]]],
        ["folder", [["run", "mkdir {here}/made"]]],
        ["disk", [["run", "echo 42 GB free"]]],
        ["memory", [["run", "echo 18 GB"]]],
        ["documents", [["run", "sleep 9; echo 3 documents"]]],
        ["everything", [["run", "sleep 60; echo late"]]],
        ["sign", [["die"]]]]


@pytest.fixture(scope="module")
def talk(_board_holder, request, tmp_path_factory):
    ports = [request.config.getoption("--mini-port"), request.config.getoption("--second-mini-port")]
    why = mb.why_not(ports[0]) or (None if ports[1] else "needs a second Mini: --second-mini-port")
    if why:
        pytest.skip(why)
    import serial.tools.list_ports as lp
    board = _board_holder.get()
    if board.cmd({"cmd": "mini_status"}, "mini_status")["home"]:
        pytest.skip("this board is the Core of a home: not touched")
    here = tmp_path_factory.mktemp("talk")
    plan = [[w, [[x.replace("{here}", str(here)) if isinstance(x, str) else x for x in step] for step in steps]] for w, steps in PLAN]
    h, second = mb.Home(board, ports[0]), None
    try:
        h.begin(ai=plan)
        h.add(next(p.serial_number.replace(":", "").upper() for p in lp.comports() if p.device == ports[1]), "Second Mini", "Attic")
        second = mb.MiniCable(ports[1])
        second.do("keen 0.42")
        until("the app listens", lambda: h.core()["ears"] >= 1, 20)
        h.app.click("tasks", on=True)
        time.sleep(.5)
        h.here, h.second = here, second
        yield h
    finally:
        if second:
            second.close()
        h.end()


def at(h, cable, text, voice="Samantha"):
    n = h.core()["errands"]
    cable.hears(.4, mb.speech(mb.WAKE, voice), .15, mb.speech(text, voice), 1.0)
    until(f"something became of {text!r}", lambda: h.core()["errands"] > n, 9)


def light(h, want, seconds):
    try:
        until(f"the light says {want}", lambda: h.cable.things()[SIGN] == want, seconds, .15)
    except AssertionError as e:         # its log has no word of what was said
        log = h.app.folder.with_suffix(".log").read_text(encoding="utf-8", errors="replace").splitlines()
        raise AssertionError(f"{e}; light {h.cable.things()[SIGN]}, the app's log:\n" + "\n".join(log[-14:])) from None


@pytest.fixture(autouse=True)
def quiet(talk):
    """Each case begins with nothing going on, and with a conversation of its own."""
    yield
    talk.says("Stop.")


@pytest.mark.parametrize("voice", ["Samantha", "Daniel"])
def test_a_request_is_done_and_what_follows_belongs_to_it(talk, voice):
    n = len(talk.app.told())
    talk.says("How much space is left on my disk?", voice)
    light(talk, DONE, 10)
    talk.says("And how much memory does it have?", voice)
    until("the AI was told both", lambda: len(talk.app.told()) >= n + 2, 10)
    assert "disk" in talk.app.told()[n].lower() and "memory" in talk.app.told()[n + 1].lower()


@pytest.mark.parametrize("answer", ["Downloads.", "The second one."])
def test_its_question_is_answered_at_the_mini(talk, answer):
    talk.says("Clean up one of my folders.")
    light(talk, ASKS, 10)
    talk.says(answer)
    light(talk, DONE, 10)


def test_another_mini_may_answer_and_a_lamp_is_no_answer(talk):
    talk.says("Clean up one of my folders.")
    light(talk, ASKS, 10)
    assert talk.says("Turn on the kitchen light.")[LIGHT] == 100
    assert talk.cable.things()[SIGN] == ASKS, "it still asks"
    at(talk, talk.second, "Desktop.")
    light(talk, DONE, 10)


def test_no_voice_allows_a_change_and_everybody_may_refuse_it(talk):
    talk.says("Make a new folder.")
    light(talk, ASKS, 10)
    talk.says("Yes, please.")
    time.sleep(2)
    assert talk.cable.things()[SIGN] == ASKS and not (talk.here / "made").exists()
    talk.says("No, leave it.")
    light(talk, DONE, 10)
    assert not (talk.here / "made").exists()


def test_a_question_of_macos_on_the_screen_is_said_at_the_mini(talk):
    """A real window of macOS, our own, that closes by itself after four seconds."""
    cf = ctypes.CDLL("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
    cf.CFStringCreateWithCString.restype = ctypes.c_void_p
    cf.CFStringCreateWithCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32]
    text = lambda s: cf.CFStringCreateWithCString(None, s, 0x08000100)      # noqa: E731
    cf.CFUserNotificationDisplayNotice.argtypes = [ctypes.c_double, ctypes.c_ulong] + [ctypes.c_void_p] * 6
    talk.says("How many documents do I have?")
    light(talk, WORKING, 5)
    assert cf.CFUserNotificationDisplayNotice(4.0, 0, None, None, None, text(b"HID-Fi test"), text(b"This closes by itself."), None) == 0
    light(talk, ASKS, 3)
    light(talk, DONE, 15)


def test_what_cannot_be_done_is_shown_and_the_next_request_works(talk):
    talk.says("Sign the paper on my computer.")
    light(talk, NOT_POSSIBLE, 10)
    talk.says("How much space is left on my disk?")
    light(talk, DONE, 10)


def test_stop_from_the_other_mini(talk):
    talk.says("Look at everything on my computer.")
    light(talk, WORKING, 5)
    at(talk, talk.second, "Stop.")
    light(talk, NOTHING, 6)


def test_the_app_ends_in_the_middle_of_a_task_and_nothing_stays_behind(talk):
    talk.says("Look at everything on my computer.")
    light(talk, WORKING, 5)
    talk.app.kill()
    time.sleep(3)
    talk.app.start()
    until("the app listens again", lambda: talk.core()["ears"] >= 1 and talk.app.nodes, 40)
    # The app asks each cable what is there and reads it meanwhile: only then the answers are the test's again
    until("the app has looked at the cable", lambda: talk.app.cable(talk.mac).get("is") not in (None, "Asking"), 30)
    time.sleep(1)
    until("the light goes out by itself", lambda: talk.cable.shows() == NOTHING, 70, .5)       # after 65 s (sign.h)
    talk.says("How much space is left on my disk?")
    light(talk, DONE, 12)
