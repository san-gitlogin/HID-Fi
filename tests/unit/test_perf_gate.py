"""The performance gate itself (tests/support/perf.py): what it calls a regression.

2026-12-11: a heap soak with a baseline of 0 failed on 12 bytes - any ratio of 0
calls one byte a regression - and a WiFi p95 was judged against its history although
the gate's own rule says a radio tail swings 3x between identical runs.
"""
import pytest

from support import perf as P

pytestmark = pytest.mark.unit


def gate(base):
    g = P.Perf(update=False)
    g.base = dict(base)
    g.host = "mac"
    return g


def test_a_few_bytes_over_a_zero_baseline_is_not_a_regression_with_slack():
    gate({"mac/heap": 0}).check("heap", 12, "B", 2048, slack=256)


def test_without_slack_a_zero_baseline_still_catches_any_growth():
    with pytest.raises(AssertionError, match="regressed"):
        gate({"mac/heap": 0}).check("heap", 12, "B", 2048)


def test_slack_never_hides_a_real_leak():
    with pytest.raises(AssertionError, match="regressed"):
        gate({"mac/heap": 0}).check("heap", 600, "B", 2048, slack=256)


def test_the_budget_holds_whatever_the_slack():
    with pytest.raises(AssertionError, match="budget"):
        gate({"mac/heap": 3000}).check("heap", 3000, "B", 2048, slack=10**6)


def test_a_radio_tail_is_judged_by_its_budget_only():
    g = gate({"mac/wifi_ping_p95": 13.5})
    g.check("wifi_ping_p95", 48.0, "ms", 80, baseline=False)
    assert "mac/wifi_ping_p95" not in g.base, "a tail statistic must not keep a baseline"


def test_the_median_still_catches_a_slower_link():
    with pytest.raises(AssertionError, match="regressed"):
        gate({"mac/wifi_ping_p50": 8.0}).check("wifi_ping_p50", 20.0, "ms", 40)
