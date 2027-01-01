"""A cancel that was answered "stopping" stops the update (2027-01-01: the update task cleared the mark after it had come)."""
import re

import pytest

from support import paths

pytestmark = pytest.mark.static

SRC = re.sub(r"//[^\n]*", "", (paths.SKETCH / "ota.h").read_text(encoding="utf-8"))


def body(name):
    i = SRC.index("{", re.search(rf"static [\w ]+\*?\s?{name}\([^)]*\) \{{", SRC).start())
    depth = 0
    for j in range(i, len(SRC)):
        depth += {"{": 1, "}": -1}.get(SRC[j], 0)
        if not depth:
            return SRC[i:j + 1]


def test_only_a_new_request_forgets_a_cancel():
    asks = body("otaAskCheck") + body("otaAskInstall")
    assert asks.count("job.cancel = false") == 2
    assert SRC.count("job.cancel = false") == 2, "somebody else clears the mark: a cancel that has just come is lost"


def test_a_request_is_asked_for_in_one_place():
    """With its step: asked for without it, an automatic install was downloaded twice."""
    assert SRC.count("job.reqInstall = true") == 1 and SRC.count("job.reqCheck = true") == 1
    ask = body("otaAskInstall")
    assert ask.index("job.cancel = false") < ask.index("job.step = OTA_STEP_DOWNLOADING") < ask.index("job.reqInstall = true")


def test_switching_and_cancelling_exclude_each_other():
    for f in ("otaMaySwitch", "otaActCancel"):
        b = body(f)
        assert b.index("xSemaphoreTake(otaMux") < b.index("job.cancel") < b.index("xSemaphoreGive(otaMux"), f
    assert SRC.count("job.step = OTA_STEP_SWITCHING") == 1
