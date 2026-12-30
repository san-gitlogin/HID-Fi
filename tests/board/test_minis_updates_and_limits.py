"""What needs the test build of the firmware on the board: a new program for two Minis over the air (good ones and bad ones), a new chip that
becomes a Mini, all 47 Minis there can be, and a speech library that crashes.

    python3 tests/run.py --tier board --board -- --mini-port <a Mini> --second-mini-port <another one>

Both Minis carry the test build; the second one is erased by one test and set up again. The public test key signs (HM_BENCH_KEY): only a
test build believes it. Afterwards the board carries this checkout's ordinary firmware again."""
import json
import os
import re
import subprocess
import sys
import threading
import time

import pytest

from support import firmware, mini_bench as mb, paths, this_firmware
from support.mini_bench import until

pytestmark = [pytest.mark.board, pytest.mark.xdist_group("board")]
TOOL = [sys.executable, str(paths.REPO / "mini" / "mini.py")]
ENV = {**os.environ, "HIDFI_MINI_BUILD": str(paths.CACHE / "mini")}
sys.path.insert(0, str(paths.REPO / "mini"))
import mini  # noqa: E402

OLD = mini.version(type("A", (), {"as_": None}))           # what the code is now; the tests' own are all newer


@pytest.fixture(scope="module")
def board(_board_holder):
    from support.ota_board import install, wait_status
    b, *_ = install(_board_holder, firmware.build_variant("minibench", ["HM_BENCH_KEY"]))
    wait_status(b, lambda s: s.get("ota_state") == "valid" and s.get("wifi_connected"), 170, "the test build proving itself")
    if b.cmd({"cmd": "mini_status"}, "mini_status")["home"]:
        pytest.skip("this board is the Core of a home: not touched")
    yield b
    this_firmware.ensure(_board_holder)


def tool(*a, **env):
    r = subprocess.run([*TOOL, *a], env={**ENV, **env}, capture_output=True, text=True)
    assert r.returncode == 0, r.stdout[-1500:] + r.stderr[-1500:]


@pytest.fixture(scope="module")
def ports(request):
    p = [request.config.getoption("--mini-port"), request.config.getoption("--second-mini-port")]
    why = mb.why_not(p[0]) or (None if p[1] else "needs a second Mini: --second-mini-port")
    if why:
        pytest.skip(why)
    tool("build", "--bench")
    return p


def fresh(ports):
    for p in ports:
        tool("flash", p, "--bench")
    time.sleep(3)


def app_with(version, tmp, bad=None):
    """The Companion as it would come with that version of the Mini's program, signed with the test key."""
    pem = tmp / "test.pem"
    pem.write_text(json.loads((paths.TESTS / "vectors" / "ota_v1.json").read_text(encoding="utf-8"))["test_private_key_pem"], encoding="utf-8")
    tool("build", "--bench", "--as", version, *(["--bad", str(bad)] if bad else []))
    out = paths.CACHE / "mini" / f"packed-{version}"
    tool("pack", "--bench", "--as", version, "--key", str(pem), "--to", str(out))
    return mb.build_app(carries=out)


def serial_of(port):
    import serial.tools.list_ports as lp
    return next(p.serial_number.replace(":", "").upper() for p in lp.comports() if p.device == port)


# 1: it crashes as soon as it has started; 3: it runs and never speaks (firmware.ino MINI_BAD)
@pytest.mark.parametrize("version, bad, seconds", [("99.2.0", None, 240), ("99.3.1", 1, 200), ("99.3.3", 3, 420)])
def test_a_new_program_over_the_air(board, ports, tmp_path, version, bad, seconds):
    fresh(ports)
    h = mb.Home(board, ports[0])
    try:
        h.begin(app=app_with(version, tmp_path, bad))
        h.add(serial_of(ports[1]), "Second Mini", "Attic")
        until("the app knows that both are older", lambda: h.app.minis["old"] == 2, 60)
        h.app.click("update_all", on=True)
        up = lambda: h.app.minis["update"] or {}  # noqa: E731
        until("all of it is at the HID-Fi", lambda: up().get("percent") == 100, 120)
        until("the dashboard's list says so", lambda: h.core(cmd="mini_list").get("program") == {"is": 3, "v": version}, 30)
        if bad:
            until("one tried it, and went back by itself", lambda: len(up().get("gave_up", [])) == 1, seconds)
            time.sleep(10)
            assert up()["done"] == 0 and len(up()["gave_up"]) == 1, "nobody else tries it"
            until("both are there with the old one", lambda: h.core()["there"] == 2, 60)
            assert [n["v"] for n in h.listed()] == [OLD, OLD] and sum(1 for n in h.listed() if n.get("back")) == 1
        else:
            until("both have it", lambda: up().get("done") == 2 and h.app.minis["old"] == 0, seconds)
            assert [n["v"] for n in h.listed()] == [version, version]
            assert h.says("Turn on the kitchen light.")[mb.LIGHT] == 100, "and they work"
    finally:
        h.end()


def test_a_mini_that_goes_in_the_middle_keeps_nobody_waiting(board, ports, tmp_path):
    """D-72: pieces went on to a Mini that had gone, 55 ms of the radio each, also what the other one asked for. Measured 2026-12-30: 7 pieces for one
    that goes, 1 with the rule."""
    fresh(ports)
    h, second, p = mb.Home(board, ports[0]), None, None
    try:
        h.begin(app=app_with("99.4.0", tmp_path))
        h.add(serial_of(ports[1]), "Second Mini", "Attic")
        second = mb.MiniCable(ports[1])
        until("the app knows that both are older", lambda: h.app.minis["old"] == 2, 60)
        p = subprocess.Popen(["ping", "-n", "-i", "0.2", board.cmd({"cmd": "wifi_status"}, "wifi_status")["sta_ip"]], stdout=subprocess.PIPE, text=True)
        came = []
        threading.Thread(target=lambda: came.extend(time.time() for line in p.stdout if "bytes from" in line), daemon=True).start()
        h.app.click("update_all", on=True)
        until("it is taking the new one", lambda: 0 < second.do("stat")["left"] < 200, 150, .1)
        second.do("gone")
        gone, vain = time.time(), h.core()["pieces_lost"]
        until("the other one has it all the same", lambda: any(n.get("v") == "99.4.0" for n in h.core(cmd="mini_list").get("nodes", [])), 150, 1)      # "busy" is asked again
        time.sleep(5)
        came = [t for t in list(came) if t > gone] + [time.time()]
        gaps = [round(b - a, 1) for a, b in zip([gone, *came], came) if b - a > 1.5]
        assert not gaps, f"HID-Fi's WiFi carried nothing for {gaps} s"
        assert h.core()["pieces_lost"] - vain < 3, "piece after piece to a Mini that has gone"
    finally:
        if p:
            p.terminate()
        if second:
            second.do("restart")
            second.close()
        h.end()


def test_a_new_chip_becomes_a_mini_with_one_click(board, ports, tmp_path):
    """The second chip is emptied completely, as it comes from the shop. It takes nothing and answers nothing: until 2026-12-29 all of the app's
    Minis waited for it, and the app could not even be ended."""
    fresh(ports[:1])
    mac = serial_of(ports[1])
    esptool = firmware.esptool_path()
    subprocess.run([esptool, "--chip", "esp32c3", "--port", ports[1], "erase-flash"], check=True, capture_output=True)
    h = mb.Home(board, ports[0])
    try:
        h.begin(app=app_with("99.1.1", tmp_path))
        until("the empty board is seen", lambda: h.app.cable(mac).get("is") not in (None, "Asking"), 40)
        h.app.click("make", mac=mac, keep=False)
        until("its program is being written", lambda: (h.app.cable(mac).get("making") or 0) > 20, 40)
        assert h.listed()[0].get("ago", 99) < 20, "the home goes on meanwhile"
        until("it is a new Mini and says its version", lambda: h.app.cable(mac).get("is") == "New" and h.app.cable(mac).get("version") == "99.1.1", 90)
        h.app.click("setup", mac=mac, name="Second Mini", room="Attic", yes=False)
        until("and belongs to the home", lambda: h.app.cable(mac).get("is", "").startswith("Ours"), 20)
        until("the HID-Fi hears both", lambda: h.core()["there"] == 2, 30)
    finally:
        h.end()


def pings(ip, work, seconds):
    """The board's answers to a page while something else is asked of it. -> (median, 95 %) in ms"""
    import threading
    from websockets.sync.client import connect
    took, end = [], time.time() + seconds

    def ask():
        while time.time() < end:
            with connect(f"ws://{ip}:81/", open_timeout=6) as w:
                begun = time.time()
                time.sleep(.2)
                while time.time() < min(end, begun + 6):           # a page that does not sign in is sent away after a while
                    t = time.perf_counter()
                    w.send('{"cmd":"ping"}')
                    while "pong" not in str(w.recv(timeout=5)):
                        pass
                    took.append(1000 * (time.perf_counter() - t))
                    time.sleep(.02)
    t = threading.Thread(target=ask)
    t.start()
    n = 0
    while time.time() < end - .5:
        work(n)
        n += 1
    t.join()
    took.sort()
    return took[len(took) // 2], took[int(len(took) * .95)]


def test_a_house_with_all_the_minis_there_can_be(board, request):
    """47 Minis and 188 things: all of it on the board, its own ear has its sentences, and nobody who uses the board waits longer."""
    if mb.why_not("not needed here"):
        pytest.skip(mb.why_not("not needed here"))
    app = mb.App(board.status()["mac"].replace(":", "").upper(), cables=False, home=mb.full_house, program=mb.build_app())
    core = lambda **o: board.cmd({"cmd": "mini_status", **o}, o.get("cmd", "mini_status"))  # noqa: E731
    try:
        app.pair(board)
        mac = until("the HID-Fi is offered", lambda: app.minis.get("boards") and app.minis["boards"][0]["mac"], 30)
        app.click("join", mac=mac, yes=False)
        until("the whole book is on the board", lambda: core()["nodes"] == 47, 60)
        until("and written down", lambda: not core()["unsaved"], 60)
        names, at = [], 1
        while at:
            page = until("the list, or busy for a moment: the page asks again too", lambda: (p := core(cmd="mini_list", **{"from": at})) and "nodes" in p and p, 5)
            names += [n["name"] for n in page["nodes"]]
            at = page.get("next")
        assert names == [f"Mini {i}" for i in range(1, 48)]
        if core()["ear"] == 5:
            until("its own ear has all the sentences there is room for", lambda: core()["phrases"] >= 190, 120)
            assert core()["phrases_left"] > 0, "it says that others found no room"
            print(f"{core()['phrases']} sentences learned in {core()['phrases_trouble'][3]} ms")
            assert board.status()["reset_reason"] != "task_watchdog", "learning them took the board down"
        ip = board.cmd({"cmd": "wifi_status"}, "wifi_status")["sta_ip"]
        rounds = [(pings(ip, lambda n: (board.status(), time.sleep(.2)), 15),
                   pings(ip, lambda n: (core(cmd="mini_list", **{"from": 1 + 6 * (n % 8)}), time.sleep(.2)), 15)) for _ in range(3)]
        plain, listing = (sorted(r[k][1] for r in rounds)[1] for k in (0, 1))
        assert listing < plain + 15, f"95 %: {listing:.0f} ms while the Minis are listed, {plain:.0f} ms with its own status"
    finally:
        app.throw_away()
        board.cmd({"cmd": "mini_leave"}, "mini_leave")
        if app.id:
            board.cmd({"cmd": "companion_unpair", "id": app.id}, "companion_unpair")


def erase(board, *sectors):
    """Over the COM cable. The port is not always free at once after it was closed; whatever happens, the board is open again afterwards."""
    board.close()
    try:
        for at in sectors:
            for left in (3, 2, 1, 0):
                time.sleep(1)
                r = subprocess.run([mini.esptool(), "--chip", "esp32s3", "--port", board.port, "erase-region", hex(at), "0x1000"],
                                   capture_output=True, text=True)
                if not r.returncode:
                    break
                assert left, f"esptool, four times: {(r.stdout + r.stderr)[-600:]}"
    finally:
        time.sleep(1)
        board.open()
        time.sleep(4)


def test_a_hidfi_without_a_speech_model_gets_it_from_the_app(board, ports, tmp_path):
    """Nobody clicks anything. The power goes in the middle of it, and it begins again; then the board understands without a computer."""
    fresh(ports[:1])
    h = mb.Home(board, ports[0])
    try:
        app = app_with("99.2.0", tmp_path)
        erase(board, 0xCD0000, 0xF8F000)             # the model's first sector and its sheet; before the app runs: something restarted the chip in between
        h.begin(app=app)
        until("it has none", lambda: h.core()["ear"] == 1, 60)
        until("it is coming", lambda: 5 < h.core()["model"] < 90, 90)
        board.ser.rts = True                                                   # its reset line: as if the power had gone
        time.sleep(.2)
        board.ser.rts = False
        time.sleep(6)
        until("half a model is none", lambda: h.core()["ear"] == 1, 60)
        t = time.time()
        until("it is there, and the ear works with it", lambda: h.core()["ear"] == 5 and h.core()["phrases"] > 0, 420)
        print(f"the speech model came in {time.time() - t:.0f} s")
        h.app.quit()
        until("nobody else listens", lambda: h.core()["ears"] == 0, 60)
        # Its own ear is modest, and which of these sentences it understands depends on the voice (15 of 25 with five voices, 2026-12-30): that
        # it understands at all is what the model brought. last_end 1: understood, and the thing has done it (ladder.h ALL_DONE)
        ends = []
        for voice in ("Karen", "Moira"):
            for x in ("on", "off"):
                now = h.says(f"Turn {x} the kitchen light.", voice, 1.6)[mb.LIGHT]
                ends.append(h.core()["last_end"])
                assert ends[-1] != 1 or now == (100 if x == "on" else 0), f"told done, and the lamp is at {now}"
        assert ends.count(1) >= 2, f"it understood too little: {ends}, {h.core()}"
    finally:
        h.end()


@pytest.mark.crashes_on_purpose
def test_a_speech_library_that_crashes_does_it_once(board, ports):
    fresh(ports[:1])
    h = mb.Home(board, ports[0])
    try:
        h.begin()
        if h.core()["ear"] == 1:
            pytest.skip("this board has no speech model of its own")
        until("the board's own ear works", lambda: h.core()["ear"] == 5 and h.core()["phrases"] > 0, 60)
        assert h.core(ear_sure=-7)["status"] == "ok"                        # the test build: the next list of sentences crashes in the library
        board.cmd({"cmd": "mini_name", "node": h.node, "name": "Hall Mini", "room": "Cellar"}, "mini_name")
        time.sleep(20)
        assert re.search("panic", board.status()["reset_reason"])
        assert h.core()["ear"] == 2 and h.core()["home"] and h.core()["nodes"] == 1, "its ear stays off, the home is there"
        until("the Mini and the app are back", lambda: h.core()["there"] == 1 and h.core()["lines"] == 1, 60)
        up = board.cmd({"cmd": "ping"}, "pong")["uptime"]
        board.cmd({"cmd": "mini_name", "node": h.node, "name": "Hall Mini", "room": "Hall"}, "mini_name")
        time.sleep(20)
        assert board.cmd({"cmd": "ping"}, "pong")["uptime"] > up, "another change does not take it down again"
        assert h.says("Turn on the kitchen light.")[mb.LIGHT] == 100, "the computer understands meanwhile"
    finally:
        h.end()
