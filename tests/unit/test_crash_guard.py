"""What the board prints when it crashes is recognised (support/board.py CRASH) - and nothing ordinary is."""
import pytest

from support.board import CRASH

pytestmark = pytest.mark.unit


@pytest.mark.parametrize("line", [
    "Guru Meditation Error: Core  0 panic'ed (LoadProhibited). Exception was unhandled.",
    "CORRUPT HEAP: Bad head at 0x3fccb2df. Expected 0xabba1234 got 0xba123400",
    "assert failed: multi_heap_free multi_heap_poisoning.c:279 (head != NULL)",
    "abort() was called at PC 0x4200f0a1 on core 1",
    "Last restart: panic", "Last restart: task_watchdog", "Last restart: interrupt_watchdog",
])
def test_a_crash(line):
    assert CRASH.search(line)


@pytest.mark.parametrize("line", [
    "Last restart: power_on", "Last restart: software", "[OTA] no connection (-5 after 35 ms, attempt 1: connection lost)",
    "[NET] Still no answer after joining again - restarting the board", '{"status":"ok","reset_reason":"software"}',
    "rst:0xc (RTC_SW_CPU_RST),boot:0x8 (SPI_FAST_FLASH_BOOT)",
])
def test_not_a_crash(line):
    assert not CRASH.search(line)
