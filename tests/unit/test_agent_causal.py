"""tools/agent/causal.py - labelling OS notifications as caused by the agent's input or not.

Measured live on 2026-12-05 (docs/NIGHT_LOG.md): 100% precision and recall at <= 50 ms.
These synthetic timelines pin the rules that result depends on.
"""
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.TESTS.parent / "tools" / "agent"))
import causal  # noqa: E402

INPUTS = [{"t0": 1.000, "t1": 1.045}, {"t0": 3.000, "t1": 3.045}]


def ev(t, key):
    return {"t": t, "key": key}


def test_an_effect_inside_the_window_is_caused_and_outside_is_not():
    events = [ev(1.024, "doc"), ev(1.200, "doc"), ev(3.030, "doc")]
    assert causal.attribute(INPUTS, events, 0.05) == ["caused", "background", "caused"]


def test_a_live_element_is_never_caused_even_inside_the_window():
    events = [ev(1.024, "clock"), ev(1.025, "doc")]
    assert causal.attribute(INPUTS, events, 0.05, live={"clock"}) == ["live", "caused"]


def test_live_elements_come_from_a_quiet_baseline():
    base = [ev(0.1, "clock"), ev(0.5, "clock"), ev(0.7, "once")]
    assert causal.live_keys(base) == {"clock"}


def test_online_learning_needs_no_baseline():
    # a terminal scrolls every 100 ms; the agent types twice
    events = sorted([ev(0.1 * i, "term") for i in range(40)] + [ev(1.024, "doc"), ev(3.024, "doc")],
                    key=lambda e: e["t"])
    labels, live = causal.attribute_online(INPUTS, events, 0.05)
    got = [l for l, e in zip(labels, events) if e["key"] == "doc"]
    assert got == ["caused", "caused"] and live == {"term"}
    # the terminal's changes that fall inside an input window are not blamed on the agent
    assert all(l != "caused" for l, e in zip(labels, events) if e["key"] == "term" and e["t"] > 0.2)


def test_score():
    s = causal.score(["caused", "caused", "background"], [True, False, True])
    assert (s["tp"], s["fp"], s["fn"]) == (1, 1, 1)
