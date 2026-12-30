"""HID-Fi Companion opens the port of a chip to see whether it is a Mini. That restarts nothing (D-71): until 2026-12-30 every look did, a Mini's at each
start of the app, and an ESP32's that another program was just writing."""
import subprocess

import pytest

from support import mini_bench as mb
from support import paths

pytestmark = pytest.mark.board


def test_opening_a_minis_port_does_not_restart_it(request):
    port = request.config.getoption("--mini-port")
    why = mb.why_not(port)
    if why:
        pytest.skip(why)
    said = [subprocess.run(["cargo", "run", "-q", "-p", "hidfi-flash", "--features", "serial", "--example", "look", "--", port], cwd=paths.REPO / "companion",
                           capture_output=True, text=True, check=True, timeout=300).stdout.strip() for _ in range(4)]
    assert all(s.endswith("restarted: false") for s in said), said
