"""The lock on a release (support/evidence.py): each reason to refuse, one at a time."""
import copy

import pytest

from support import evidence as ev

pytestmark = pytest.mark.unit


def good():
    tests = [{"id": f"x/{m}", "tier": "perf" if "perf" in m else "static" if "http" in m else "board", "outcome": "passed"}
             for m in ev.MUST_PASS]
    tests += [{"id": f"{t}/test_{x}.py::t", "tier": t, "outcome": "passed"} for t in ev.TIERS for x in "ab"]
    return [{"tiers": list(ev.TIERS), "whole": True, "tests": tests}] + [{"check": c, "result": "ok"} for c in ev.RECORDED]


def test_all_there_is_a_yes():
    assert ev.verdict(good())[0] == []


def run_of(id_, tier, outcome, whole=False):
    return {"tiers": [tier], "whole": whole, "tests": [{"id": id_, "tier": tier, "outcome": outcome}]}


@pytest.mark.parametrize("tier", ev.TIERS)
def test_a_tier_that_never_ran_whole(tier):
    e = good()
    e[0]["tiers"].remove(tier)
    e.append(run_of(f"{tier}/test_a.py::t", tier, "passed"))          # only a part of it
    assert any(f"the {tier} tier has not run whole" in p for p in ev.verdict(e)[0])


@pytest.mark.parametrize("must", ev.MUST_PASS)
@pytest.mark.parametrize("how", ["skipped", "failed", "gone"])
def test_a_test_that_must_pass(must, how):
    e = good()
    t = next(t for t in e[0]["tests"] if must in t["id"])
    if how == "gone":
        e[0]["tests"].remove(t)
    else:
        t["outcome"] = how
    assert any(must in p for p in ev.verdict(e)[0])


@pytest.mark.parametrize("check", list(ev.RECORDED))
def test_a_check_nobody_wrote_down(check):
    assert any(check in p for p in ev.verdict([f for f in good() if f.get("check") != check])[0])


def test_the_newest_result_counts_and_the_failure_is_told():
    e = good() + [run_of("ui/test_a.py::t", "ui", "failed")]
    assert ev.verdict(e)[0] == ["failed last time it ran: ui/test_a.py::t"]
    problems, lines = ev.verdict(e + [run_of("ui/test_a.py::t", "ui", "passed")])
    assert problems == [] and "failed once, passed when run again: ui/test_a.py::t" in lines


def test_an_error_after_a_pass_is_a_failure():
    e = good()
    e[0]["tests"].append({"id": "ui/test_a.py::t", "tier": "ui", "outcome": "error"})       # its teardown
    assert ev.verdict(e)[0] == ["failed last time it ran: ui/test_a.py::t"]
    e = copy.deepcopy(e)
    e[0]["tests"].append({"id": "ui/test_a.py::t", "tier": "ui", "outcome": "passed"})
    assert ev.verdict(e)[0] == ["failed last time it ran: ui/test_a.py::t"]


def test_no_evidence_is_a_no():
    assert len(ev.verdict([])[0]) >= len(ev.TIERS) + len(ev.MUST_PASS) + len(ev.RECORDED)


def test_every_test_that_must_pass_exists():
    from support import paths
    for m in ev.MUST_PASS:
        file, name = m.split("::")
        found = list(paths.TESTS.glob(f"*/{file}"))
        assert found and f"def {name}(" in found[0].read_text(encoding="utf-8"), m
