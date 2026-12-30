"""The router check (D-29, hid_fi/link_check.h), compiled on this computer and run.

A board once stayed "online" for 20 minutes while the WiFi driver passed no packet at
all (2026-12-11), and nothing rejoined. Once a minute it now pings its router; after the
router has answered once, three misses in a row make it rejoin; if the router still
does not answer after that rejoin, or the board is not back on the network a minute
later, it restarts. A router that never answers ping
can never cause either. Every rule has a planted bug in
firmware/link_check_mutations.json that this file must catch.
"""
import json
import subprocess

import pytest

from support import firmware, paths

pytestmark = pytest.mark.unit
HERE = paths.TESTS / "unit" / "firmware"
LOGIC = paths.TESTS.parent / "hid_fi" / "link_check.h"
FIRST, EVERY, RETRY = 10000, 60000, 5000


def build(header, tag="link_check_bench"):
    return firmware.build_host(tag, HERE / "link_check_bench.cpp", extra_inputs=[header],
                               flags=("-std=c++17", "-O2", f'-DLINK_CHECK_H="{header}"'))


@pytest.fixture(scope="module")
def bench():
    try:
        return build(LOGIC)
    except RuntimeError as e:
        pytest.skip(str(e))


def ask(exe, lines):
    r = subprocess.run([str(exe)], input="\n".join(lines) + "\n", capture_output=True, text=True, timeout=60)
    if r.returncode != 0:
        raise RuntimeError(f"bench exited {r.returncode}")
    return r.stdout.splitlines()


def run(exe, lines):
    return ask(exe, lines)


SCENARIOS = {
    "three_misses_rejoin": (
        ["join 0", "tick 10000 1", "res 1 10000",
         "tick 70000 1", "res 0 70000", "tick 75000 1", "res 0 75000", "tick 80000 1", "res 0 80000", "st"],
        ["ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL", "0 0 0 140000 1 1 0"]),
    "two_misses_then_an_answer_is_fine": (
        ["join 0", "tick 10000 1", "res 1 10000",
         "tick 70000 1", "res 0 70000", "tick 75000 1", "res 0 75000", "tick 80000 1", "res 1 80000",
         "tick 140000 1", "res 0 140000", "tick 145000 1", "res 0 145000", "st"],
        ["ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE",
         "PROBE", "NONE", "PROBE", "NONE", "1 0 2 150000 0 0 0"]),
    "a_router_that_never_answers_never_rejoins": (
        ["join 0"] + sum(([f"tick {10000 + i * EVERY} 1", f"res 0 {10000 + i * EVERY}"] for i in range(10)), []) + ["st"],
        ["ok"] + ["PROBE", "NONE"] * 10 + ["0 0 0 610000 0 0 0"]),
    "nothing_before_it_is_due_or_while_one_is_out_or_offline": (
        ["join 0", "tick 9999 1", "tick 10000 0", "tick 10000 1", "tick 10001 1", "res 1 10500", "tick 70499 1", "tick 70500 1"],
        ["ok", "NONE", "NONE", "PROBE", "NONE", "NONE", "NONE", "PROBE"]),
    "a_router_known_to_answer_is_checked_from_the_join": (
        ["answered 7", "join 0 7", "tick 10000 1", "res 0 10000", "tick 15000 1", "res 0 15000", "tick 20000 1", "res 0 20000",
         "join 30000 7", "tick 40000 1", "res 0 40000", "tick 45000 1", "res 0 45000", "tick 50000 1", "res 0 50000"],
        ["1", "ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL",
         "ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "RESTART"]),
    "another_router_or_an_unknown_one_is_not_armed": (
        ["answered 7", "join 0 8", "st", "join 0 0", "st", "answered 0", "join 0 7", "st"],
        ["1", "ok", "0 0 0 10000 0 0 0", "ok", "0 0 0 10000 0 0 0", "0", "ok", "1 0 0 10000 0 0 0"]),
    "three_useless_restarts_and_the_router_no_longer_counts": (
        ["answered 7", "restarted", "restarted", "join 0 7", "st", "restarted", "join 0 7", "st", "answered 7", "answered 7", "join 0 7", "st"],
        ["1", "ok", "ok", "ok", "1 0 0 10000 0 0 0", "ok", "ok", "0 0 0 10000 0 0 0", "1", "0", "ok", "1 0 0 10000 0 0 0"]),
    "a_rejoin_starts_over_unarmed": (
        ["join 0", "tick 10000 1", "res 1 10000", "join 20000", "st",
         "tick 30000 1", "res 0 30000", "tick 90000 1", "res 0 90000", "tick 150000 1", "res 0 150000", "st"],
        ["ok", "PROBE", "NONE", "ok", "0 0 0 30000 0 0 0",
         "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "0 0 0 210000 0 0 0"]),
    "the_clock_wrapping_does_not_stop_it": (
        ["join 4294960000", "tick 4294967000 1", "tick 2704 1", "res 1 2704", "tick 62703 1", "tick 62704 1"],
        ["ok", "NONE", "PROBE", "NONE", "NONE", "PROBE"]),
    "a_heal_counts_and_the_next_join_rearms_it": (
        ["join 0", "tick 10000 1", "res 1 10000",
         "tick 70000 1", "res 0 70000", "tick 75000 1", "res 0 75000", "tick 80000 1", "res 0 80000",
         "join 90000", "tick 100000 1", "res 1 100000",
         "tick 160000 1", "res 0 160000", "tick 165000 1", "res 0 165000", "tick 170000 1", "res 0 170000", "st"],
        ["ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL",
         "ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL", "0 0 0 230000 2 1 0"]),
    "a_rejoin_that_did_not_help_restarts_the_board": (
        ["join 0", "tick 10000 1", "res 1 10000",
         "tick 70000 1", "res 0 70000", "tick 75000 1", "res 0 75000", "tick 80000 1", "res 0 80000",
         "join 90000", "tick 100000 1", "res 0 100000", "tick 105000 1", "res 0 105000", "tick 110000 1", "res 0 110000", "st"],
        ["ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL",
         "ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "RESTART", "0 0 0 170000 1 1 0"]),
    "a_rejoin_that_helped_late_never_restarts": (
        ["join 0", "tick 10000 1", "res 1 10000",
         "tick 70000 1", "res 0 70000", "tick 75000 1", "res 0 75000", "tick 80000 1", "res 0 80000",
         "join 90000", "tick 100000 1", "res 0 100000", "tick 105000 1", "res 0 105000", "tick 110000 1", "res 1 110000",
         "tick 170000 1", "res 0 170000", "st"],
        ["ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL",
         "ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "1 0 1 175000 1 0 0"]),
    "a_rejoin_that_never_gets_back_on_restarts_the_board": (
        ["join 0", "tick 10000 1", "res 1 10000",
         "tick 70000 1", "res 0 70000", "tick 75000 1", "res 0 75000", "tick 80000 1", "res 0 80000",
         "tick 100000 0", "tick 139999 0", "tick 140000 0", "tick 141000 0"],
        ["ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL",
         "NONE", "NONE", "RESTART", "NONE"]),
    "offline_without_a_rejoin_of_its_own_never_restarts": (
        ["join 0", "tick 10000 1", "res 1 10000"] + [f"tick {20000 + i * 30000} 0" for i in range(10)],
        ["ok", "PROBE", "NONE"] + ["NONE"] * 10),
    "back_in_time_after_a_rejoin_never_restarts_while_offline_later": (
        ["join 0", "tick 10000 1", "res 1 10000",
         "tick 70000 1", "res 0 70000", "tick 75000 1", "res 0 75000", "tick 80000 1", "res 0 80000",
         "join 90000", "tick 100000 1", "res 1 100000", "tick 200000 0", "tick 300000 0"],
        ["ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL",
         "ok", "PROBE", "NONE", "NONE", "NONE"]),
    "a_full_network_is_not_a_dead_one": (                   # D-73: 16 Mbit/s for a minute restarted the board
        ["answered 7", "join 0 7", "tick 10000 1", "res 0 12000 2800 2000"] +
        sum(([f"tick {17000 + i * 7000} 1", f"res 0 {19000 + i * 7000} 2800 2000"] for i in range(8)), []) + ["st",
         "tick 73000 1", "res 0 75000 40 2000", "tick 80000 1", "res 0 82000 199 2000", "tick 87000 1", "res 0 89000 0 2000"],
        ["1", "ok", "PROBE", "NONE"] + ["PROBE", "NONE"] * 8 + ["1 0 0 73000 0 0 0", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL"]),
    "full_after_the_rejoin_is_no_restart": (
        ["answered 7", "join 0 7", "tick 10000 1", "res 0 10000", "tick 15000 1", "res 0 15000", "tick 20000 1", "res 0 20000", "join 30000 7",
         "tick 40000 1", "res 0 42000 200 2000", "tick 47000 1", "res 0 49000 200 2000", "tick 54000 1", "res 0 56000 200 2000", "st"],
        ["1", "ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "HEAL", "ok", "PROBE", "NONE", "PROBE", "NONE", "PROBE", "NONE", "0 0 0 61000 1 1 0"]),
}


@pytest.mark.parametrize("name", sorted(SCENARIOS))
def test_scenario(bench, name):
    lines, want = SCENARIOS[name]
    assert run(bench, lines) == want


def test_every_planted_bug_is_caught(tmp_path):
    """Mutation testing: each planted bug in link_check.h must fail at least one scenario."""
    src = LOGIC.read_text(encoding="utf-8")
    muts = json.loads((HERE / "link_check_mutations.json").read_text(encoding="utf-8"))
    assert len(muts) >= 6
    for m in muts:
        assert src.count(m["find"]) == 1, f"mutation {m['name']!r}: its 'find' text no longer matches link_check.h exactly once"
        h = tmp_path / f"link_check_{abs(hash(m['name']))}.h"
        h.write_text(src.replace(m["find"], m["replace"]), encoding="utf-8")
        try:
            exe = build(h, tag=f"link_check_mut_{abs(hash(m['name'])) % 10**8}")
        except RuntimeError:
            continue                                    # a mutation that does not compile is caught
        caught = [n for n, (lines, want) in SCENARIOS.items() if run(exe, lines) != want]
        assert caught, f"planted bug {m['name']!r} went unnoticed by every scenario"
