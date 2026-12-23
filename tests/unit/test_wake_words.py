"""Requests like "turn on my PC and play NBX" (D-43): the page's own wakeSplit, run in Node on some that are about waking and some that are not."""
import json
import re
import shutil
import subprocess

import pytest

from support import paths

pytestmark = pytest.mark.unit

ASKS = {
    "turn on my pc and play nbx": "play nbx",
    "Turn my computer on, then open youtube": "open youtube",
    "wake up the mac": "",
    "wake my laptop up and play music": "play music",
    "please switch on the PC.": "",
    "power on the computer and then show my IP": "show my IP",
}
OTHERS = ["turn on my pc's bluetooth", "turn on bluetooth", "turn my pc volume up", "turn on my pc speakers", "wake me up at 7",
          "turn on the computer lights and play", "turn on my pc android emulator", "play nbx", "don't turn on my pc",
          "how do I turn on my pc", "turn off my pc and go", "turn my pc on silent"]


@pytest.mark.skipif(not shutil.which("node"), reason="needs Node")
def test_only_a_request_to_turn_the_computer_on_is_split():
    page = (paths.REPO / "hid_fi" / "web_ui.h").read_text(encoding="utf-8")
    code = re.search(r"const WAKE_ASK=.*;\nfunction wakeSplit.*", page).group(0)
    out = subprocess.run(["node", "-e", code + f";console.log(JSON.stringify({json.dumps(list(ASKS) + OTHERS)}.map(wakeSplit)))"],
                         capture_output=True, text=True, check=True, timeout=30).stdout
    got = dict(zip(list(ASKS) + OTHERS, json.loads(out)))
    assert {q: got[q] for q in ASKS} == {q: {"wake": True, "rest": r} for q, r in ASKS.items()}
    assert {q: got[q] for q in OTHERS} == {q: {"wake": False, "rest": q} for q in OTHERS}
