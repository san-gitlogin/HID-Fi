"""When a core that has no pause is a reason to restart (hid_fi/overload.h, D-67). Up to v5.1 it was one after 5 s, and an update check beside
busy WiFi, or anybody on the network who sent enough, restarted the board, and with it the keyboard and the mouse, which were fine."""
import subprocess

import pytest

from support import firmware, paths

pytestmark = pytest.mark.unit
RULE = paths.REPO / "hid_fi" / "overload.h"


@pytest.fixture(scope="module")
def look():
    try:
        exe = firmware.build_host("overload_bench", paths.TESTS / "unit" / "firmware" / "overload_bench.cpp", extra_inputs=[RULE],
                                  flags=("-std=c++17", "-O2", f'-DOVERLOAD="{RULE}"'))
    except RuntimeError as e:
        pytest.skip(str(e))
    return lambda seen: int(subprocess.run([str(exe)], input=" ".join(f"{t % 2**32}:{w}" for t, w in seen), capture_output=True, text=True, timeout=30).stdout)


def every(n, who, start=1000, step=5000):
    return [(start + i * step, who) for i in range(n)]


def test_an_update_check_or_long_arithmetic_is_no_reason(look):
    assert look(every(11, "o")) == 0


def test_a_task_that_hangs_is_found_after_a_minute(look):
    assert look(every(30, "o")) == 12


def test_a_flood_from_the_network_may_last_five_minutes(look):
    assert look(every(59, "w")) == 0
    assert look(every(80, "w")) == 60, "a WiFi driver that hangs for good is found too"


def test_who_is_seen_at_the_moment_does_not_matter_much(look):
    """In a flood the look falls on another task now and then: it is still a flood."""
    assert look([(1000 + i * 5000, "o" if i % 4 == 1 else "w") for i in range(59)]) == 0


def test_a_pause_in_between_begins_it_anew(look):
    assert look(every(11, "o") + every(11, "o", 1000 + 11 * 5000 + 4000)) == 0


def test_the_clock_may_turn_over(look):
    assert look(every(30, "o", 2**32 - 22000)) == 12
