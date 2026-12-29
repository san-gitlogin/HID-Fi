"""Two real Minis in one home, and speech in both at the same moment (nearby.h): one voice in reach of both is one request, done by the nearer one;
two people get what each of them asked for.

    python3 tests/run.py --tier board --board -- --mini-port <a Mini> --second-mini-port <another one>

Both need the test build. Nothing sounds in the room: the sound goes in over the cables, the farther one softer and with its own noise."""
import threading

import pytest

from support import mini_bench as mb
from support.mini_bench import FAN, LIGHT, SIGN, WAKE, until

pytestmark = [pytest.mark.board, pytest.mark.xdist_group("board")]


@pytest.fixture(scope="module")
def two(_board_holder, request):
    ports = [request.config.getoption("--mini-port"), request.config.getoption("--second-mini-port")]
    why = mb.why_not(ports[0]) or (None if ports[1] else "needs a second Mini: --second-mini-port")
    if why:
        pytest.skip(why)
    import serial.tools.list_ports as lp
    board = _board_holder.get()
    if board.cmd({"cmd": "mini_status"}, "mini_status")["home"]:
        pytest.skip("this board is the Core of a home: not touched")
    h = mb.Home(board, ports[0])
    second = None
    try:
        h.begin()
        h.add(next(p.serial_number.replace(":", "").upper() for p in lp.comports() if p.device == ports[1]), "Second Mini", "Attic")
        second = mb.MiniCable(ports[1])
        second.do("keen 0.42")
        until("the app listens", lambda: h.core()["ears"] >= 1, 20)
        yield h, h.cable, second
    finally:
        if second:
            second.close()
        h.end()


def both(h, one, other):
    """The two sounds begin at the same moment. -> what the Minis' things are afterwards"""
    import time
    n, go = h.core()["errands"], threading.Barrier(2)

    def play(cable, parts):
        go.wait()
        cable.hears(*parts)
    ts = [threading.Thread(target=play, args=x) for x in (one, other)]
    [t.start() for t in ts]
    [t.join() for t in ts]
    until("something became of both", lambda: h.core()["errands"] >= n + 2, 12)
    time.sleep(.6)
    return one[0].things(), other[0].things()


def spoken(text, voice, loud):
    return [.4, mb.speech(WAKE, voice) * loud, .15, mb.speech(text, voice) * loud, 1.2]


@pytest.mark.parametrize("voice, text, thing", [("Samantha", "Turn on the kitchen light.", LIGHT), ("Daniel", "Turn on the bedroom fan.", FAN)])
@pytest.mark.parametrize("nearer", [0, 1])
def test_one_voice_is_one_request_and_the_nearer_mini_does_it(two, voice, text, thing, nearer):
    h, a, b = two
    off = text.replace("Turn on", "Turn off")
    for sentence, on in ((off, False), (text, True)):
        was, elsewhere = (a.things(), b.things()), h.core()["elsewhere"]
        now = both(h, (a, spoken(sentence, voice, 1 if nearer == 0 else .3)), (b, spoken(sentence, voice, 1 if nearer == 1 else .3)))
        assert h.core()["elsewhere"] == elsewhere + 1, "both heard it, and only one goes on"
        far = 1 - nearer
        assert now[far][:SIGN] == was[far][:SIGN], f"the farther one did something: {was[far]} -> {now[far]}"
        assert bool(now[nearer][thing]) == on, f"{sentence!r} at the nearer one: {was[nearer]} -> {now[nearer]}"


def test_two_people_at_two_minis_both_get_what_they_asked_for(two):
    h, a, b = two
    for x in (a, b):
        h_was = x.things()
        assert len(h_was) > SIGN
    elsewhere = h.core()["elsewhere"]
    now = both(h, (a, spoken("Turn off the kitchen light.", "Samantha", 1)), (b, [.35, *spoken("Turn on the bedroom fan.", "Daniel", 1)]))
    assert h.core()["elsewhere"] == elsewhere, "two voices are not one"
    assert now[0][LIGHT] == 0 and now[1][FAN] == 1, now
