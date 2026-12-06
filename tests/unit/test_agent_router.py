"""tools/agent/router.py - a small model's answer is kept only when the tools showed it.
Cases are the real R11 failures (docs/AI_CONTROL_RESEARCH.md) and their successes."""
import sys

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.TESTS.parent / "tools" / "agent"))
import router  # noqa: E402


def t(tool, out):
    return {"tool": tool, "args": {}, "out": out}


def test_a_shown_fact_is_accepted():
    assert router.grounded("macOS 15.8.1", [t("sh", "exit 0\n15.8.1")])[0]


def test_a_miscount_is_escalated():
    listing = "exit 0\n/a/axevents.swift\n/a/axsurvey.swift\n/a/chromium.swift\n/a/termread.swift"
    ok, why = router.grounded("3", [t("sh", listing)])
    assert not ok and "3" in why


def test_done_after_no_visible_change_is_escalated():
    ok, why = router.grounded("Done.", [t("key", "ok GUI+SHIFT+F · no visible change")])
    assert not ok


def test_done_after_a_failed_command_is_escalated():
    assert not router.grounded("Done. Final names: a1.md", [t("sh", "exit 1\nmv: a5.md is not a directory")])[0]


def test_done_with_the_change_shown_is_accepted():
    assert router.grounded("Done, the Fonts panel is showing.", [t("key", 'ok GUI+T · + panel "Fonts"')])[0]


def test_no_tools_no_trust():
    assert not router.grounded("15.8.1", [])[0]


def test_giving_up_is_escalated():
    ok, why = router.grounded("The app in front is TextEdit, not an app with a Fonts panel.",
                              [t("see", 'app: TextEdit | window: "doc" | focus: textarea ""')])
    assert not ok and "gives up" in why
