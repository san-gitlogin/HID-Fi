"""HID-Fi Mini: what must never reach a person's board, and rules that two places have to share.

- a Mini runs only programs signed with HID-Fi's own release keys: src/mini/maker.h holds the same keys as ota.h;
- the bench's key is only there behind HM_BENCH_KEY, and nothing that builds for people sets that;
- the ear's library prints nowhere, and gives that back before its task ends (2026-12-29: broken answers, then a crash);
- the rules in src/mini know nothing of this board: they are the Mini's and the Companion's too.
"""
import re

import pytest

from support import paths

pytestmark = pytest.mark.static
FW = paths.REPO / "hid_fi"
MINI = FW / "src" / "mini"


def numbers(t):
    return [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", re.sub(r"//.*", "", t))]


def test_a_mini_believes_the_keys_of_the_releases_and_no_other():
    ota = (FW / "ota.h").read_text(encoding="utf-8")
    i = ota.index("OTA_RELEASE_KEYS[] = {")
    theirs = [numbers(k) for k in re.findall(r"\{\s*\{(.*?)\}\s*\}", ota[i:ota.index("\n};", i)], re.S)]
    maker = (MINI / "maker.h").read_text(encoding="utf-8")
    i = maker.index("MAKERS[][65] = {") + 16
    people, bench = maker[i:maker.index("\n};", i)].split("#ifdef HM_BENCH_KEY")
    mine = [numbers(k) for k in re.findall(r"\{(.*?)\}", people)]
    assert mine == theirs and len(theirs) >= 1 and all(len(k) == 65 for k in mine)
    assert len(re.findall(r"\{(.*?)\}", bench)) == 1, "one key for the tests, behind its switch"


def test_nothing_that_builds_for_people_knows_the_benchs_key():
    builds = [paths.REPO / "flash_esp.sh", *(paths.REPO / "tools").glob("*.sh"), *(paths.REPO / "tools").glob("*.py"),
              *(paths.REPO / ".github" / "workflows").glob("*.yml"), *FW.glob("*.ino"), *FW.glob("*.h")]
    assert len(builds) > 10
    for f in builds:
        assert "HM_BENCH_KEY" not in f.read_text(encoding="utf-8", errors="replace"), f


def test_the_ears_library_prints_nowhere_and_gives_it_back():
    t = (FW / "mini.h").read_text(encoding="utf-8")
    i = t.index("static void earTask(void*) {")
    body = t[i:t.index("\nstatic void earBegin", i)]
    assert body.index("speech_quiet(true)") < body.index("while (!stopNow)")
    assert body.index("speech_quiet(false)") < body.index("vTaskDelete(nullptr)")


def test_the_shared_rules_know_no_board():
    files = sorted(MINI.glob("*.h"))
    assert len(files) >= 15
    for f in files:
        t = re.sub(r"//.*", "", f.read_text(encoding="utf-8"))
        assert not re.search(r"\b(Arduino\.h|WiFi\.|esp_now_|xQueue|millis\(\)|Serial\.)", t), f"{f.name} is not only rules"
