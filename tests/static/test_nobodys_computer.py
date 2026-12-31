"""Nothing in the repository names the computer it is worked on (2026-12-31: the window's samples in v6.0 had the owner's)."""
import re
import subprocess
import sys

import pytest
from support import paths

pytestmark = pytest.mark.static

EVERYBODYS = {"", "mac", "macbook", "macbook pro", "macbook air", "mac mini", "imac", "localhost", "runner"}


def names_of(text, computer):
    """Where a text has the computer's name, whatever its apostrophe and its capitals."""
    plain = text.replace("\u2019", "'").replace("%E2%80%99", "'").replace("\\'", "'").replace("\\u2019", "'").lower()
    return re.findall(re.escape(computer.replace("\u2019", "'").lower()), plain)


def test_the_check_sees_every_spelling():
    for t in ("SAM\u2019s MacBook Pro", "x('SAM\\'s MacBook Pro')", "Sam's MacBook Pro is asleep", "SAM\\u2019s MacBook Pro"):
        assert names_of(t, "Sam\u2019s MacBook Pro"), t
    assert not names_of("Ann's MacBook Pro", "Sam\u2019s MacBook Pro")


def test_no_file_names_this_computer():
    if sys.platform != "darwin":
        pytest.skip("asks macOS for the computer's name")
    name = subprocess.run(["scutil", "--get", "ComputerName"], capture_output=True, text=True).stdout.strip()
    if name.lower() in EVERYBODYS:
        pytest.skip("this computer's name is nobody's")
    root = paths.TESTS.parent
    files = subprocess.run(["git", "ls-files", "-z"], cwd=root, capture_output=True, text=True, check=True).stdout.split("\0")
    bad = []
    for f in filter(None, files):
        p = root / f
        if p.is_file() and p.stat().st_size < 5_000_000 and names_of(p.read_text(encoding="utf-8", errors="ignore"), name):
            bad.append(f)
    assert not bad, f"these files hold the name of this computer (use a made-up one): {bad}"
