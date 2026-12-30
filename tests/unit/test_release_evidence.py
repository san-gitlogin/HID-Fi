"""The lock on a release (support/evidence.py): each reason to refuse, one at a time."""
import copy
import re

import pytest

from support import evidence as ev, paths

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


# ---- what a run still says after another commit ----
FILES = {"ui/test_a.py": "def test_1(\ndef test_2(", "board/test_b.py": "def test_b(", "board/test_c.py": "from board.test_b import x\ndef test_c("}


def book(now, **trees):
    """usable() over made-up commits: {commit: (what is shared, {test file: content})}"""
    runs = [{"commit": "old", "tiers": ["ui", "board", "static"], "whole": True, "tests": [
        {"id": "ui/test_a.py::test_1", "tier": "ui", "outcome": "passed"}, {"id": "ui/test_a.py::test_2[x]", "tier": "ui", "outcome": "passed"},
        {"id": "board/test_b.py::test_b", "tier": "board", "outcome": "passed"}, {"id": "board/test_c.py::test_c", "tier": "board", "outcome": "passed"},
        {"id": "static/test_s.py::test_s", "tier": "static", "outcome": "passed"}]}, {"commit": "old", "check": "linux", "result": "ok"}]
    return lambda *more: ev.usable(runs + list(more), now, lambda c: trees[c], FILES.__getitem__)


SAME = {"ui/test_a.py": 1, "board/test_b.py": 1, "board/test_c.py": 1}
ids = lambda out: {t["id"] for f in out for t in f.get("tests", [])}


def test_nothing_changed_but_the_static_tier_runs_on_the_commit_itself():
    out, again = book("new", old=("s", SAME), new=("s", SAME))()
    assert again == [] and len(ids(out)) == 4 and out[0]["tiers"] == ["ui", "board"]


def test_the_product_changed_and_nothing_counts():
    out, again = book("new", old=("s", SAME), new=("other", SAME))()
    assert out == [] and len(again) == 3


def test_a_test_file_changed_and_every_test_in_it_runs_again():
    b = book("new", old=("s", SAME), new=("s", {**SAME, "ui/test_a.py": 2}))
    out, again = b()
    assert ids(out) == {"board/test_b.py::test_b", "board/test_c.py::test_c"}
    assert [a.split(": ")[1] for a in again] == ["ui/test_a.py::test_1", "ui/test_a.py::test_2[x]"]
    part = {"commit": "new", "tiers": ["ui"], "whole": False, "tests": [{"id": "ui/test_a.py::test_1", "tier": "ui", "outcome": "passed"}]}
    assert [a.split(": ")[1] for a in b(part)[1]] == ["ui/test_a.py::test_2[x]"]


def test_a_test_file_that_imports_a_changed_one_runs_again_too():
    out, again = book("new", old=("s", SAME), new=("s", {**SAME, "board/test_b.py": 2}))()
    assert ids(out) == {"ui/test_a.py::test_1", "ui/test_a.py::test_2[x]"} and len(again) == 2


def test_a_new_test_file_has_to_run():
    FILES["ui/test_new.py"] = "def test_n("
    out, again = book("new", old=("s", SAME), new=("s", {**SAME, "ui/test_new.py": 1}))()
    assert again == ["never ran: ui/test_new.py"]


def test_a_worker_group_is_not_part_of_a_tests_name():
    assert ev.plain("unit/test_a.py::test_x[1@2]@compile") == "unit/test_a.py::test_x[1@2]"
    assert ev.plain("unit/test_a.py::test_x[a@b]") == "unit/test_a.py::test_x[a@b]"
    assert ev.plain("compile/test_a.py::test_x@compile_mini-build") == "compile/test_a.py::test_x"        # a group with a hyphen: passed, and the lock said "never ran"


def test_a_later_skip_takes_no_pass_back_and_hides_no_failure():
    must = ev.MUST_PASS[0]
    assert ev.verdict(good() + [run_of(f"x/{must}", "board", "skipped")])[0] == []
    bad = good() + [run_of("ui/test_a.py::t", "ui", "failed"), run_of("ui/test_a.py::t", "ui", "skipped")]
    assert ev.verdict(bad)[0] == ["failed last time it ran: ui/test_a.py::t"]


def test_a_test_that_only_names_a_must_pass_is_not_it():
    must = ev.MUST_PASS[0]
    e = good()
    e[0]["tests"] = [t for t in e[0]["tests"] if must not in t["id"]] + [
        {"id": f"unit/test_release_evidence.py::test_a_test_that_must_pass[gone-{must}]", "tier": "unit", "outcome": "passed"}]
    assert any(must in p for p in ev.verdict(e)[0])


def test_a_changed_bench_runs_the_unit_tier_again_and_nothing_else():
    FILES["unit/test_u.py"] = "def test_u("
    was = {**SAME, "unit/test_u.py": 1, "unit/firmware/x_bench.cpp": 1}
    b = book("new", old=("s", was), new=("s", {**was, "unit/firmware/x_bench.cpp": 2}))
    seen = {"commit": "old", "tiers": ["unit"], "whole": True, "tests": [{"id": "unit/test_u.py::test_u", "tier": "unit", "outcome": "passed"}]}
    out, again = b(seen)
    assert again == ["changed, and not run again: unit/test_u.py::test_u"] and len(ids(out)) == 4


def test_a_rust_test_file_is_no_product_and_everything_else_of_the_companion_is(monkeypatch):
    """Such a file goes into no program: a change of it says nothing about the board, and does not take 3 hours of its tests back (2026-12-30). What it
    tests runs in the static tier, which counts only on the commit itself. Tests inside a source file, and the Companion's Python tests, stay product."""
    def of(*paths_):
        ev.tree.cache_clear()
        monkeypatch.setattr(ev, "_git", lambda *a: "\n".join(f"100644 blob {h}\t{p}" for p, h in paths_))
        return ev.tree("x")[0]
    base = [("companion/crates/a/src/lib.rs", 1), ("companion/crates/a/tests/talk.rs", 1), ("companion/crates/a/src/minis/tests.rs", 1), ("companion/tests/system.py", 1),
            ("companion/crates/a/examples/serve.rs", 1), ("companion/crates/a/Cargo.toml", 1)]
    same = of(*base)
    for i, (p, _) in enumerate(base):
        changed = of(*base[:i], (p, 2), *base[i + 1:])
        assert (changed == same) == (p == "companion/crates/a/tests/talk.rs"), p
    ev.tree.cache_clear()


def _gh(runs, jobs=(("gate", "success"),)):
    def gh(*a):
        return runs if a[1] == "list" else {"jobs": [{"name": n, "conclusion": c} for n, c in jobs]}
    return gh


def _ran(n, sha="abc", status="completed"):
    return {"databaseId": n, "status": status, "url": f"https://example.org/{n}", "headSha": sha}


def test_githubs_gate_counts_only_for_this_commit_and_only_when_green():
    assert ev.ci("abc", _gh([_ran(1)]))[0]
    assert not ev.ci("abc", _gh([]))[0]
    assert not ev.ci("abc", _gh([_ran(1, "other")]))[0]
    assert "still running" in ev.ci("abc", _gh([_ran(1), _ran(2, status="in_progress")]))[1], "the newest counts"
    for jobs in ((("gate", "failure"),), (("gate", "skipped"),), (("pinned", "success"),)):
        assert not ev.ci("abc", _gh([_ran(1)], jobs))[0], jobs


def test_the_gate_waits_for_every_job_that_stands_for_a_release():
    s = (paths.REPO / ".github" / "workflows" / "tests.yml").read_text(encoding="utf-8")
    jobs = set(re.findall(r"^  ([a-z-]+):$", s[s.index("\njobs:"):], re.M)) - {"gate", "latest-dependencies"}
    needs = set(re.search(r"needs: \[(.*?)\]", s)[1].split(", "))
    assert jobs == needs and "if: always()" in s[s.index("  gate:"):], "a job that nobody waits for"
