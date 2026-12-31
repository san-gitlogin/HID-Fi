"""tests/run.py's own arguments and pytest's stand on one line. 2026-12-31: every documented board run for the Mini ended with "invalid choice: '--mini-port'"."""
import argparse
import importlib.util

import pytest
from support import paths

pytestmark = pytest.mark.unit


@pytest.mark.parametrize("line, command, board, rest", [
    ("--board -- --mini-port /dev/x -k talk", "run", True, ["--mini-port", "/dev/x", "-k", "talk"]),
    ("doctor", "doctor", False, []), ("--board --mini-port=/dev/x", "run", True, ["--mini-port=/dev/x"]), ("--board --", "run", True, [])])
def test_what_follows_two_dashes_is_pytests(line, command, board, rest):
    spec = importlib.util.spec_from_file_location("hidfi_run", paths.TESTS / "run.py")
    run = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(run)
    ap = argparse.ArgumentParser()
    ap.add_argument("command", nargs="?", choices=["run", "doctor"], default="run")
    ap.add_argument("--board", action="store_true")
    args, passed = run.arguments(ap, line.split())
    assert (args.command, args.board, passed) == (command, board, rest)
