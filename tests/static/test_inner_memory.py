"""What needs much of the inner memory for a moment comes before WiFi, or takes its memory outside (D-88)."""
import re

import pytest

from support import paths

pytestmark = pytest.mark.static


def code(name):
    return re.sub(r"//[^\n]*", "", (paths.SKETCH / name).read_text(encoding="utf-8"))


def test_the_ear_is_loaded_before_wifi_begins():
    setup = code("hid_fi.ino").split("void setup()", 1)[1]
    assert setup.index("mini::earFirst();") < setup.index("delay(2000);") < setup.index("setupWifi();") < setup.index("mini::begin(")
    ear = code("mini.h")
    assert "if (!early && (seen.earIs == 0 || seen.earIs == 7)) earLoad();" in ear, "never loaded twice at once"
    first = ear.split("static void earFirst()", 1)[1]
    assert first.index("homeSaved()") < first.index("earLoad()"), "a board without a home loads nothing"


def test_secure_connections_take_their_large_pieces_outside():
    ota = code("ota.h")
    begin = ota.split("void otaStartWorker()", 1)[1]
    assert begin.index("mbedtls_platform_set_calloc_free(tlsMemory, heap_caps_free)") < begin.index("xTaskCreatePinnedToCore(otaWorker")
    assert "MALLOC_CAP_SPIRAM" in ota.split("static void* tlsMemory(", 1)[1].split("}", 1)[0]
