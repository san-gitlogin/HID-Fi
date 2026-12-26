"""What was tested on exactly this code - and whether that is enough for a release.

run.py writes one file a run (tests/.reports/evidence/<code>/), named by the content of hid_fi/, companion/, android/ and tests/
as committed: change one of them and the evidence is for other code. A run on uncommitted code counts for nothing.
tools/release_ready.py reads them; tools/make_release.sh refuses without its yes.

The rule: every tier in TIERS ran whole (no -k) at least once, the newest result of every test is not a failure, every test in
MUST_PASS passed (not skipped), and every check in RECORDED was written down with its result.
"""
import hashlib
import json
import subprocess
import time

from support import paths

CODE = ("hid_fi", "companion", "android", "tests")
TIERS = ("static", "unit", "build", "ui", "board", "e2e", "perf")
# Each of these stands for something that went wrong once. Skipped is not passed.
MUST_PASS = (
    "test_ota_drops.py::test_drops",                                        # v5.0 and before: damaged memory
    "test_ota_download.py::test_a_check_rides_out_a_wifi_blip",
    "test_link_check_hw.py::test_a_network_dead_from_the_join_is_noticed",  # D-59
    "test_link_check_hw.py::test_a_network_that_stops_answering_is_joined_again",
    "test_http_client_order.py::test_no_connection_is_declared_after_its_http_client",
    "test_networks_rehearsed.py::test_asked_to_move_a_computer_still_there_does_not_pull_it_back",
    "test_ota_rollback.py::test_a_crash_before_the_verdict_goes_back",
    "test_perf.py::test_heap_under_sustained_load",
    "test_perf.py::test_key_to_host_latency",
    "test_perf.py::test_typing_throughput",
    "test_perf.py::test_pointer_to_host_latency",
)
# Run by other programs: their result is recorded by hand, with what was run (tools/release_ready.py --record).
RECORDED = {
    "command-rules": "policy_parser.py 25000 <new seed> in the Windows VM, shell_reader.py 12000 <new seed>, awk_sed_real.py, vars_real.py "
                     "(2026-12-27: a block hidden behind an option was not seen on Windows)",
    "lint-all-systems": "tools/lint_all_systems.sh /Volumes/HIDFi-Build",
    "linux": "tests/docker/run.sh, or GitHub's tests workflow (pinned)",
    "windows-vm": "companion/tests/windows/README.md with the .exe that ships",
}
BAD = ("failed", "error", "fixed?")


def _git(*a):
    return subprocess.run(["git", *a], cwd=paths.TESTS.parent, capture_output=True, text=True, check=True).stdout.strip()


def code():
    """(name of the committed code, is anything of it changed and not committed)"""
    trees = [_git("rev-parse", f"HEAD:{d}") for d in CODE]
    dirty = bool(_git("status", "--porcelain", "--", *CODE))
    return hashlib.sha256(" ".join(trees).encode()).hexdigest()[:16], dirty


def folder(name):
    return paths.REPORTS / "evidence" / name


def _write(name, kind, data):
    d = folder(name)
    d.mkdir(parents=True, exist_ok=True)
    f = d / f"{time.time_ns()}-{kind}.json"
    f.write_text(json.dumps({"at": time.strftime("%Y-%m-%dT%H:%M:%S"), **data}, indent=1), encoding="utf-8")
    return f


def save_run(name, rows, tiers, whole):
    return _write(name, "run", {"tiers": list(tiers), "whole": whole,
                                "tests": [{k: r[k] for k in ("id", "tier", "outcome")} for r in rows]})


def record(name, check, result):
    if check not in RECORDED:
        raise ValueError(f"{check} is not one of {', '.join(RECORDED)}")
    return _write(name, "note", {"check": check, "result": result})


def verdict(files):
    """(problems, lines to read) from the evidence files' contents, oldest first."""
    whole, last, first_bad, notes = set(), {}, set(), {}
    for f in files:
        if "check" in f:
            notes[f["check"]] = f["result"]
            continue
        if f["whole"]:
            whole |= set(f["tiers"])
        seen = {}
        for t in f["tests"]:                    # call and teardown can both report: the worse one counts
            if seen.get(t["id"], ("", ""))[1] not in BAD:
                seen[t["id"]] = (t["tier"], t["outcome"])
        for k, v in seen.items():
            if v[1] in BAD:
                first_bad.add(k)
            last[k] = v
    problems = [f"the {t} tier has not run whole on this code" for t in TIERS if t not in whole]
    for t in TIERS:
        if t in whole and not any(v == (t, "passed") for v in last.values()):
            problems.append(f"nothing of the {t} tier passed (all skipped?)")
    problems += [f"failed last time it ran: {k}" for k, v in sorted(last.items()) if v[1] in BAD]
    for m in MUST_PASS:
        got = [v[1] for k, v in last.items() if m in k]
        if not got or any(g != "passed" for g in got):
            problems.append(f"must pass, and did not ({', '.join(sorted(set(got))) or 'never ran'}): {m}")
    problems += [f"not recorded: {c} ({how})" for c, how in RECORDED.items() if c not in notes]
    count = lambda o: sum(v[1] == o for v in last.values())
    lines = [f"{count('passed')} passed, {count('skipped')} skipped, {sum(v[1] in BAD for v in last.values())} failing"]
    lines += [f"failed once, passed when run again: {k}" for k in sorted(first_bad) if last[k][1] not in BAD]
    lines += [f"{c}: {r}" for c, r in notes.items()]
    return problems, lines


def load(name):
    return [json.loads(f.read_text(encoding="utf-8")) for f in sorted(folder(name).glob("*.json"))]
