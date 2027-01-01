"""How hearing is counted (tests/support/hearing.py), and when a new speech engine is called worse: what decides about an update."""
import pytest

from support import hearing as h

pytestmark = pytest.mark.unit


def _row(text, heard, kind="page", call=True, ms=30):
    return {"kind": kind, "text": text, "heard": heard, "call": call, "ms": ms}


@pytest.mark.parametrize("said,heard", [
    ("set the light to fifty percent", "Set the light to 50%."), ("dim it to twenty one percent", "Dim it to 21%"), ("who is using port 8080", "Who is using port 8,080?"),
    ("what wifi am I on", "What Wi-Fi am I on?"), ("show my IP address", "Show my I.P. address."), ("tell me when it is five pm", "Tell me when it is 5 p.m."),
    ("the second one", "The 2nd one."), ("space on my disk", "Space on my disc.")])
def test_another_way_of_writing_is_no_mistake(said, heard):
    assert h.plain(said) == h.plain(heard)


def test_what_is_wrong_and_what_is_gone():
    a = h.plain("how much space is left on my disk")
    assert h.wrong(a, h.plain("how much space is left on my desk")) == 1 and h.gone(a, h.plain("how much space is left on my desk")) == 0
    assert h.gone(a, h.plain("left on my desk.")) == 4
    n = h.count([_row("how much space is left on my disk", "left on my desk."), _row("lock the computer", "Lock the computer.")])["page"]
    assert (n["exactly right"], n["half lost"], n["of"]) == (1, 1, 2)


def test_a_worse_engine_is_named_and_an_equal_one_is_not():
    rows = [_row("lock the computer", "Lock the computer.") for _ in range(100)] + [_row("stop", "stop", "mini") for _ in range(100)] \
        + [_row("tea", "", "none", call=False) for _ in range(50)]
    good = h.count(rows)
    assert h.worse(good, good) == []
    for change, what in (({"heard": "the computer"}, "exactly right"), ({"heard": ""}, "half lost"), ({"ms": 300}, "ms")):
        bad = h.count([{**r, **change} if r["kind"] == "page" and (i < 10 or "ms" in change) else r for i, r in enumerate(rows)])
        assert any(f"page: {what} " in w for w in h.worse(good, bad)), change
        assert h.worse(bad, good) == [], "better is never worse"
    bad = h.count([{**r, "call": not r["call"]} if i in (100, 101, 249) else r for i, r in enumerate(rows)])
    assert [w.split(" was")[0] for w in h.worse(good, bad)] == ["mini: calls", "none: taken for a call"]
