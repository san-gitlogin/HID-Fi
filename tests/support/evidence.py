"""What was tested on exactly this code - and whether that is enough for a release.

run.py writes one file a run (tests/.reports/evidence/), with the commit it ran on. A run on uncommitted code counts for nothing.
tools/release_ready.py reads them; tools/make_release.sh refuses without its yes.

What a run still says after another commit:
- anything of the product (hid_fi/, companion/, android/) or of what tests share (support, golden files, vectors, conftest, run.py)
  changed: nothing. All of it runs again;
- a program the unit tests build on the computer (tests/unit/firmware/) changed: nothing about the unit and hostsim tiers;
- a Rust test file (companion/crates/*/tests/, in no program) changed: nothing about Rust's tests, which the static tier runs, on the very
  commit that is released, and GitHub on four systems;
- one test file changed: nothing about that file and the test files that import it. Those run again, every test in them;
- the static tier reads the whole repository: it counts only on the very commit that is released.

The rule: every tier in TIERS ran whole (no -k) at least once, the newest result of every test is not a failure, every test in
MUST_PASS passed (not skipped), and every check in RECORDED was written down with its result.
"""
import functools
import hashlib
import json
import re
import subprocess
import time

from support import paths

CODE = ("hid_fi", "mini", "companion", "android", "tests")
TIERS = ("static", "unit", "build", "ui", "board", "e2e", "perf")
# Each of these stands for something that went wrong once. Skipped is not passed.
MUST_PASS = (
    "test_ota_drops.py::test_drops",                                        # v5.0 and before: damaged memory
    "test_ota_download.py::test_a_check_rides_out_a_wifi_blip",
    "test_ota_download.py::test_a_cancel_is_never_forgotten_whenever_it_comes",   # up to v6.0: "stopping", and it went on
    "test_link_check_hw.py::test_a_network_dead_from_the_join_is_noticed",  # D-59
    "test_link_check_hw.py::test_a_network_that_stops_answering_is_joined_again",
    "test_http_client_order.py::test_no_connection_is_declared_after_its_http_client",
    "test_networks_rehearsed.py::test_asked_to_move_a_computer_still_there_does_not_pull_it_back",
    "test_ota_rollback.py::test_a_crash_before_the_verdict_goes_back",
    "test_perf.py::test_heap_under_sustained_load",
    "test_perf.py::test_memory_with_a_home_and_a_look_for_updates",                                  # D-88
    "test_everything_at_once_hw.py::test_everything_at_once",                                        # D-88: needs HIDFI_PIN and both Minis
    "test_typing_under_load_e2e.py::test_typing_is_exact_while_everything_else_goes_on",
    "test_perf.py::test_key_to_host_latency",
    "test_perf.py::test_typing_throughput",
    "test_perf.py::test_pointer_to_host_latency",
    "test_events_only_when_signed_in.py::test_an_event_goes_only_to_sockets_that_have_signed_in",   # D-64
    "test_mini_sim.py::test_the_rules_hold_and_every_planted_fault_is_caught",
    "test_minis_with_companion.py::test_what_is_said_is_done_and_nothing_else",
    "test_minis_with_companion.py::test_what_needs_a_yes_is_asked_back",
    "test_minis_with_companion.py::test_a_request_for_the_computer",
    "test_minis_with_companion.py::test_muted_it_hears_nothing_also_after_a_restart",
    "test_many_small_packets_hw.py::test_many_small_packets_do_not_take_the_board_off_its_network",   # D-65
    "test_minis_with_companion.py::test_the_network_is_never_gone",                                  # D-65
    "test_minis_with_companion.py::test_no_word_of_it_is_anywhere",
    "test_minis_updates_and_limits.py::test_a_hidfi_without_a_speech_model_gets_it_from_the_app",
    "test_two_minis_at_once.py::test_one_voice_is_one_request_and_the_nearer_mini_does_it",
    "test_two_minis_at_once.py::test_two_people_at_two_minis_both_get_what_they_asked_for",
    "test_minis_updates_and_limits.py::test_a_new_program_over_the_air",
    "test_minis_updates_and_limits.py::test_a_mini_that_goes_in_the_middle_keeps_nobody_waiting",
    "test_minis_updates_and_limits.py::test_a_new_chip_becomes_a_mini_with_one_click",
    "test_minis_updates_and_limits.py::test_a_house_with_all_the_minis_there_can_be",
    "test_busy_air.py::test_a_flood_never_restarts_it_and_it_answers_at_once",                       # D-67
    "test_busy_air.py::test_what_is_said_gets_through_busy_wifi",                                    # D-68
    "test_a_look_restarts_nothing.py::test_opening_a_minis_port_does_not_restart_it",                # D-71
    "test_gone_phone.py::test_a_phone_that_is_gone_holds_nobody_up",                                 # D-69
    "test_gone_phone.py::test_the_page_arrives_whole_and_the_keyboard_goes_on_meanwhile",
    "test_gone_phone.py::test_a_second_visit_fetches_nothing",                                       # D-74
    "test_term_wrapper.py::test_no_single_wrong_key_gets_past_the_check",                            # D-84
    "test_overload.py::test_a_task_that_hangs_is_found_after_a_minute",
    "test_mini_build.py::test_packed_and_signed_it_passes_the_release_check_and_the_test_build_does_not",
)
# Run by other programs: their result is recorded by hand, with what was run (tools/release_ready.py --record).
RECORDED = {
    "command-rules": "policy_parser.py 25000 <new seed> in the Windows VM, shell_reader.py 12000 <new seed>, awk_sed_real.py, vars_real.py "
                     "(2026-12-27: a block hidden behind an option was not seen on Windows)",
    "lint-all-systems": "tools/lint_all_systems.sh /Volumes/HIDFi-Build",
    "linux": "tests/docker/run.sh, or GitHub's tests workflow (pinned)",
    "windows-vm": "companion/tests/windows/README.md with the .exe that ships",
    "ci": "GitHub's tests workflow on exactly this commit, its job 'gate' green: tools/release_ready.py --ci asks GitHub and writes it down",
}
BAD = ("failed", "error", "fixed?")


def _git(*a):
    return subprocess.run(["git", *a], cwd=paths.TESTS.parent, capture_output=True, text=True, check=True).stdout.strip()


BENCH = "tests/unit/firmware/"               # built and run by the unit tests, and by hostsim through them


RUST_TESTS = re.compile(r"companion/crates/[^/]+/tests/[^/]+\.rs")      # cargo builds each into a test program of its own, never into ours


def _is_test(path):
    return re.fullmatch(r"tests/.*/test_\w+\.py", path) is not None


@functools.lru_cache(None)
def tree(commit):
    """(the product and what tests share, as one hash; {test file: its content}) of a commit"""
    shared, tests = [], {}
    for line in _git("ls-tree", "-r", commit, "--", *CODE).splitlines():
        what, path = line.split("\t", 1)
        if _is_test(path) or path.startswith(BENCH):
            tests[path[len("tests/"):]] = what.split()[2]
        elif path != "tests/support/evidence.py" and not RUST_TESTS.fullmatch(path):        # this file only keeps the books
            shared.append(line)
    return hashlib.sha256("\n".join(shared).encode()).hexdigest()[:16], tests


def code():
    """(the commit, is anything of the code changed and not committed)"""
    return _git("rev-parse", "HEAD"), bool(_git("status", "--porcelain", "--", *CODE))


def stale(then, now, text):
    """The test files whose results from `then` say nothing `now`: changed, gone, or importing one that is."""
    out = {f for f in set(then) | set(now) if then.get(f) != now.get(f)}
    if any(f.startswith("unit/firmware/") for f in out):
        out = {f for f in out if not f.startswith("unit/firmware/")} | {f for f in now if f.startswith(("unit/test_", "hostsim/"))}
    while True:
        names = {f.rsplit("/", 1)[1][:-3] for f in out}
        more = {f for f in now if f.endswith(".py") and f not in out and any(re.search(rf"import.*\b{n}\b|from\s[\w.]*\b{n}\b", text(f)) for n in names)}
        if not more:
            return out
        out |= more


def _text(f):
    return (paths.TESTS / f).read_text(encoding="utf-8")


def folder():
    return paths.REPORTS / "evidence"


def _write(commit, kind, data):
    folder().mkdir(parents=True, exist_ok=True)
    f = folder() / f"{time.time_ns()}-{kind}.json"
    f.write_text(json.dumps({"at": time.strftime("%Y-%m-%dT%H:%M:%S"), "commit": commit, **data}, indent=1), encoding="utf-8")
    return f


def save_run(commit, rows, tiers, whole):
    return _write(commit, "run", {"tiers": list(tiers), "whole": whole,
                                  "tests": [{k: r[k] for k in ("id", "tier", "outcome")} for r in rows]})


def record(commit, check, result):
    if check not in RECORDED:
        raise ValueError(f"{check} is not one of {', '.join(RECORDED)}")
    return _write(commit, "note", {"check": check, "result": result})


def ci(commit, gh=None):
    """What GitHub says about this commit: (is its gate green, in words). Never from another commit, never half of it."""
    gh = gh or (lambda *a: json.loads(subprocess.run(["gh", *a], cwd=paths.TESTS.parent, capture_output=True, text=True, check=True).stdout))
    runs = gh("run", "list", "--workflow", "tests.yml", "--commit", commit, "--json", "databaseId,status,url,headSha")
    runs = [r for r in runs if r["headSha"] == commit]
    if not runs:
        return False, "no run on this commit: push it, then Actions > tests > Run workflow"
    new = max(runs, key=lambda r: r["databaseId"])                  # the newest counts, also when an older one was green
    if new["status"] != "completed":
        return False, f"still running: {new['url']}"
    gates = [j for j in gh("run", "view", str(new["databaseId"]), "--json", "jobs")["jobs"] if j["name"] == "gate"]
    return bool(gates) and gates[0]["conclusion"] == "success", f"gate {gates[0]['conclusion'] if gates else 'missing'}: {new['url']}"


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
            if v[1] != "skipped" or k not in last:      # a run that left it out (another tier's) takes nothing back
                last[k] = v
    problems = [f"the {t} tier has not run whole on this code" for t in TIERS if t not in whole]
    for t in TIERS:
        if t in whole and not any(v == (t, "passed") for v in last.values()):
            problems.append(f"nothing of the {t} tier passed (all skipped?)")
    problems += [f"failed last time it ran: {k}" for k, v in sorted(last.items()) if v[1] in BAD]
    for m in MUST_PASS:
        got = [v[1] for k, v in last.items() if k.split("[")[0].endswith("/" + m)]      # not a test that only names it
        if not got or any(g != "passed" for g in got):
            problems.append(f"must pass, and did not ({', '.join(sorted(set(got))) or 'never ran'}): {m}")
    problems += [f"not recorded: {c} ({how})" for c, how in RECORDED.items() if c not in notes]
    count = lambda o: sum(v[1] == o for v in last.values())
    lines = [f"{count('passed')} passed, {count('skipped')} skipped, {sum(v[1] in BAD for v in last.values())} failing"]
    lines += [f"failed once, passed when run again: {k}" for k in sorted(first_bad) if last[k][1] not in BAD]
    lines += [f"{c}: {r}" for c, r in notes.items()]
    return problems, lines


def plain(test_id):
    return re.sub(r"@[\w-]+$", "", test_id)


def usable(files, now, tree=tree, text=_text):
    """(the evidence that still counts for commit `now`, what has to run again) - see the top of this file"""
    shared, tests = tree(now)
    out, lost, fresh = [], set(), set()
    for f in files:
        was, then = tree(f["commit"])
        if was != shared:
            continue
        if "check" in f:
            out.append(f)
            continue
        old = stale(then, tests, text)
        keep = []
        for t in f["tests"]:
            file = t["id"].split("::")[0]
            if file in old or (t["tier"] == "static" and f["commit"] != now):
                name = t["id"].split("::")[-1].split("[")[0].split("@")[0]
                if t["tier"] != "static" and file in tests and f"def {name}(" in text(file):
                    lost.add(t["id"])                       # still there, so it has to be seen again
            else:
                keep.append(t)
                fresh.add(t["id"])
        tiers = [x for x in f["tiers"] if x != "static" or f["commit"] == now]
        out.append({**f, "tests": keep, "tiers": tiers})
    seen = {i.split("::")[0] for i in fresh}
    again = [f"changed, and not run again: {i}" for i in sorted(lost - fresh)]
    again += [f"never ran: {t}" for t in sorted(tests) if t.endswith(".py") and t.split("/")[0] in TIERS and t.split("/")[0] != "static" and t not in seen
              and not any(x.startswith(t + "::") for x in lost)]
    return out, again


def load(now):
    files = [json.loads(f.read_text(encoding="utf-8")) for f in sorted(folder().glob("*.json"))]
    for f in files:                                 # `test_x@compile`: only which worker ran it, not another test
        for t in f.get("tests", []):
            t["id"] = plain(t["id"])
    return usable([f for f in files if f.get("commit")], now)
