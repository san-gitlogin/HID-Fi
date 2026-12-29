"""companion/mini-program: what every HID-Fi Companion puts on people's Minis. Not there yet, or right in every way."""
import json
import sys

import pytest

from support import paths

pytestmark = pytest.mark.static
sys.path[:0] = [str(paths.REPO / "tools"), str(paths.REPO / "mini")]


def test_the_program_that_ships_is_signed_and_made_of_this_code():
    folder = paths.REPO / "companion" / "mini-program"
    if not folder.exists():
        pytest.skip("made for a release: python3 mini/mini.py release (RELEASING.md 1b); tools/make_release.sh refuses without it")
    pytest.importorskip("cryptography")
    import mini
    import mini_check
    keys = [k["public_key"] for k in json.loads((paths.REPO / "tools" / "release_keys.json").read_text(encoding="utf-8"))["keys"]]
    assert mini_check.problems(folder, keys, mini.sources()) == []
