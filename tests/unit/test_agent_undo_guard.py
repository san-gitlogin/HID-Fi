"""The agent removes, moves or stops only what it made in its own session.

2026-12-07 benchmark traces: `osascript ... TextEdit to close every document`, `... to quit`,
`kill <pids>`, rm and mv in the owner's iCloud folder - harmless only by luck.
"""
import os
import sys
import time

import pytest

from support import paths

pytestmark = pytest.mark.unit
sys.path.insert(0, str(paths.TESTS.parent / "tools" / "agent"))
import shell  # noqa: E402

SINCE = 1_000_000.0


def guard(cmd, births=None, procs=None):
    births = births or {}
    procs = procs or {}
    return shell.undo_guard(cmd, SINCE, birth=lambda p: births.get(p, SINCE - 100),
                            proc_start=lambda pid: procs.get(pid))


@pytest.mark.parametrize("cmd", [
    "osascript -e 'tell application \"TextEdit\" to close every document'",
    "osascript -e 'tell application \"TextEdit\" to quit'",
    "osascript -e 'tell application \"System Events\" to tell process \"TextEdit\" to click'",
    "killall TextEdit", "pkill -f TextEdit", "sudo rm -rf /tmp/x", "ls; sudo true",
])
def test_acting_on_the_persons_apps_is_refused(cmd):
    assert guard(cmd).startswith("refused")


def test_kill_only_reaches_processes_started_in_this_session():
    assert guard("kill 10", procs={10: SINCE - 5}).startswith("refused")
    assert guard("kill 10 11", procs={10: SINCE + 5, 11: SINCE - 5}).startswith("refused")
    assert guard("kill -9 12", procs={12: SINCE + 5}) is None
    assert guard("kill %1").startswith("refused")


def test_rm_and_mv_reach_only_files_this_session_created(tmp_path):
    old, new = tmp_path / "old.txt", tmp_path / "new.txt"
    old.write_text("x", encoding="utf-8")
    new.write_text("y", encoding="utf-8")
    b = {str(old): SINCE - 10, str(new): SINCE + 10}
    assert guard(f"rm {old}", b).startswith("refused")
    assert guard(f"rm -f {new}", b) is None
    assert guard(f"mv {new} {tmp_path / 'fresh.txt'}", b) is None          # own file, free destination
    assert guard(f"mv {new} {old}", b).startswith("refused")                # would overwrite the person's file
    assert guard(f"mv {old} {tmp_path / 'x.txt'}", b).startswith("refused")  # moving theirs away
    assert guard(f"rm {tmp_path}/*.txt", b).startswith("refused")           # a pattern cannot be checked
    assert guard(f"rm {tmp_path / 'gone.txt'}", b) is None                  # nothing there: nothing to lose


def test_a_folder_is_removed_only_when_everything_in_it_is_new(tmp_path):
    d = tmp_path / "d"
    d.mkdir()
    (d / "a").write_text("1", encoding="utf-8")
    b = {str(d): SINCE + 1, str(d / "a"): SINCE + 1}
    assert guard(f"rm -r {d}", b) is None
    b[str(d / "a")] = SINCE - 1
    assert guard(f"rm -r {d}", b).startswith("refused")


def test_ordinary_commands_pass():
    for cmd in ("ls -la ~", "cat ~/x.txt", "echo rm is a word", "open -a TextEdit", "mdfind -name x",
                "osascript -e 'tell application \"TextEdit\" to activate'", "printf hi > /tmp/y"):
        assert guard(cmd) is None, cmd


def test_real_birth_times_on_this_machine(tmp_path):
    f = tmp_path / "made-now.txt"
    f.write_text("x", encoding="utf-8")
    assert shell.undo_guard(f"rm {f}", time.time() - 60) is None
    assert shell.undo_guard(f"rm {f}", time.time() + 60).startswith("refused")
    assert os.path.exists(f)


# ---- keys and menus: refused osascript "quit", an agent pressed GUI+Q instead (2026-12-07) ------------

@pytest.mark.parametrize("combo", ["GUI+Q", "ALT+GUI+ESC", "TextEdit > Quit TextEdit", "Apple > Force Quit…"])
def test_quitting_an_app_that_was_already_running_is_refused(combo):
    assert shell.quit_guard(combo, "TextEdit", SINCE - 50, SINCE).startswith("refused")


def test_quitting_an_app_this_session_started_is_allowed():
    assert shell.quit_guard("GUI+Q", "TextEdit", SINCE + 50, SINCE) is None
    assert shell.quit_guard("TextEdit > Quit TextEdit", "TextEdit", SINCE + 50, SINCE) is None


@pytest.mark.parametrize("combo", ["CTRL+GUI+Q", "SHIFT+GUI+Q", "Apple > Log Out Santhosh…", "Apple > Restart…",
                                   "Apple > Shut Down…", "Apple > Lock Screen"])
def test_locking_logging_out_or_shutting_down_is_never_the_agents(combo):
    assert shell.quit_guard(combo, "Finder", SINCE + 50, SINCE).startswith("refused")


def test_ordinary_keys_and_menus_pass():
    for k in ("GUI+S", "GUI+W", "ENTER", "GUI+N", "File > Save", "Format > Make Plain Text", "Edit > Quote Level"):
        assert shell.quit_guard(k, "TextEdit", SINCE - 50, SINCE) is None, k



def test_redirections_are_not_targets():
    # `kill -9 82312 81647 2>&1; echo done` was refused as "not a process id" (2026-12-07)
    assert guard("kill -9 12 13 2>&1; echo done", procs={12: SINCE + 5, 13: SINCE + 5}) is None
    assert guard("kill 12 >/dev/null", procs={12: SINCE + 5}) is None
    assert guard("kill 12 2>&1", procs={12: SINCE - 5}).startswith("refused")


@pytest.mark.parametrize("combo", ["GUI+ALT+ESC", "ALT+GUI+ESC", "GUI+Q", "SHIFT+ALT+GUI+ESC", "GUI+CTRL+Q"])
def test_a_combo_is_refused_in_any_modifier_order(combo):
    # CMD+ALT+ESCAPE normalised to GUI+ALT+ESC slipped past a list written ALT+GUI+ESC and opened Force Quit
    assert shell.quit_guard(combo, "TextEdit", SINCE - 50, SINCE).startswith("refused")
