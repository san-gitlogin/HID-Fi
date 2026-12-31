"""The Mini's microphone (D-79): every test on real boards had given its sound over the cable, so nobody saw that the released program left the
microphone's L/R wire open, and 72 % of the sound was missing."""
import re

import pytest
from support import paths

pytestmark = pytest.mark.static
SOURCE = (paths.REPO / "mini" / "firmware" / "firmware.ino").read_text(encoding="utf-8")


def test_the_microphones_side_is_held_before_it_is_listened_to():
    there = re.search(r"static bool micThere\(\) \{(.*?)\n\}", SOURCE, re.S).group(1)
    assert re.search(r"SIDE_PIN = 10\b", SOURCE)
    assert there.index("pinMode(SIDE_PIN, OUTPUT)") < there.index("digitalWrite(SIDE_PIN, LOW)") < there.index("mic.begin(")


def test_a_microphone_that_loses_sound_is_none():
    there = re.search(r"static bool micThere\(\) \{(.*?)\n\}", SOURCE, re.S).group(1)
    assert "nothing += !v" in there and "nothing * 10 < all" in there
