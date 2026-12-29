"""HID-Fi Mini: what must never reach a person's board, and rules that two places have to share.

- a Mini runs only programs signed with HID-Fi's own release keys: src/mini/maker.h holds the same keys as ota.h;
- the bench's key is only there behind HM_BENCH_KEY, and nothing that builds for people sets that;
- the ear's library prints nowhere, and gives that back before its task ends (2026-12-29: broken answers, then a crash);
- the rules in src/mini know nothing of this board: they are the Mini's and the Companion's too.
"""
import json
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
    mine = [numbers(k) for k in re.findall(r"\{(.*?)\}", people, re.S)]
    assert mine == theirs and len(theirs) >= 1 and all(len(k) == 65 for k in mine)
    test_key = json.loads((paths.TESTS / "vectors" / "ota_v1.json").read_text(encoding="utf-8"))["test_public_key"]
    assert [numbers(k) for k in re.findall(r"\{(.*?)\}", bench, re.S)] == [list(bytes.fromhex(test_key))], "the public test key, behind its switch"
    assert list(bytes.fromhex(test_key)) not in mine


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


def test_the_minis_loop_keeps_no_time_to_compare_later():
    """A time taken before a message came in lies before the message's own: the difference is 49 days (four times on 2026-12-28/29)."""
    s = (paths.REPO / "mini" / "firmware" / "firmware.ino").read_text(encoding="utf-8")
    body = re.sub(r"//.*", "", s[s.index("\nvoid loop() {"):])
    assert not re.search(r"=\s*millis\(\)", body)


def test_nothing_of_the_mini_names_a_computer_or_a_person():
    files = [f for d in ("mini", "hid_fi/src/mini") for f in (paths.REPO / d).rglob("*")
             if f.is_file() and ".build" not in f.parts and "__pycache__" not in f.parts]
    assert len(files) > 40
    for f in files:
        t = f.read_text(encoding="utf-8")
        assert not re.search(r"/Users/|/Volumes/|usbmodem\d|([0-9A-F]{2}:){5}[0-9A-F]{2}", t), f


def test_no_time_is_put_one_ahead():
    """`now | 1` lies ahead of now at every even millisecond, and now - that is 49 days: seal.h stamp() instead (D-65)."""
    files = [*MINI.glob("*.h"), *FW.glob("mini*"), *(paths.REPO / "mini" / "firmware").glob("*.*"), *(paths.REPO / "mini" / "sim").glob("*.cpp")]
    assert len(files) > 40
    for f in files:
        for ln in f.read_text(encoding="utf-8").splitlines():
            if "HM_FAULT == 275" not in ln:
                assert not re.search(r"\b(now|t|millis\(\))\s*\|\s*1\b", ln.split("//")[0]), f"{f.name}: {ln.strip()}"


def test_the_wifi_driver_has_room_for_many_small_packets():
    """D-65: a whole TCP window in the smallest packets has to fit, or one lost packet stops everything that comes in."""
    s = re.sub(r"//.*", "", (FW / "hid_fi.ino").read_text(encoding="utf-8"))
    assert int(re.search(r"WIFI_PLACES = (\d+)", s)[1]) >= 128
    setup = s[s.index("static void wifiRoomForManySmallPackets() {"):]
    setup = setup[:setup.index("\n}")]
    assert "cfg.dynamic_rx_buf_num = WIFI_PLACES;" in setup and "esp_wifi_init(&cfg)" in setup
    start = s[s.index("void startAP() {"):]
    assert start.index("wifiRoomForManySmallPackets();") < start.index("WiFi.mode("), "Arduino would set the driver up first, with its 32"
    assert "WIFI_OFF" not in s, "switched off and on, the driver is Arduino's again"


def test_the_speech_model_is_written_only_when_there_is_none():
    """An ear that cannot start for lack of memory (3) is no reason to write 2.7 MB into the flash at every start."""
    s = (paths.REPO / "hid_fi" / "mini.h").read_text(encoding="utf-8")
    assert re.search(r"static bool free\(\) \{ return seen\.earIs == 1; \}", s)


def test_only_one_place_decides_when_a_busy_core_restarts_the_board():
    """D-67: until then the system did, after 5 s, and restarted a keyboard that was fine."""
    where = [f.name for f in sorted((paths.REPO / "hid_fi").iterdir()) if f.suffix in (".ino", ".h", ".cpp") and "esp_task_wdt" in f.read_text(encoding="utf-8")]
    assert where == ["overload.cpp"]
    s = (paths.REPO / "hid_fi" / "overload.cpp").read_text(encoding="utf-8")
    assert "trigger_panic = false" in s and "esp_system_abort" in s, "it looks as before, and a real hang still ends in a restart"
    ino = (paths.REPO / "hid_fi" / "hid_fi.ino").read_text(encoding="utf-8")
    assert re.search(r"void setup\(\) \{\n    overload_begin\(\);", ino), "from the very beginning"


def test_the_update_check_leaves_the_idle_task_its_turns():
    s = (paths.REPO / "hid_fi" / "ota.h").read_text(encoding="utf-8")
    assert re.search(r'otaWorker, "ota", \d+, nullptr, 0, nullptr, 0\)', s), "priority 0, core 0"