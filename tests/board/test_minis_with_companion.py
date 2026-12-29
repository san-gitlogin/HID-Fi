"""A home as people have it: a real HID-Fi, a real Mini, the real Companion. From pairing to a spoken order and back.

    python3 tests/run.py --tier board --board -- --mini-port /dev/cu.usbmodemXXXX

Needs a HID-Fi on its COM port that belongs to no home, and an ESP32-C3 with the Mini's test build. Nothing sounds in the room: speech
goes into the Mini over its cable. Everything is taken away again: the home, the pairings, the app's folder."""
import json
import os
import re
import subprocess
import time

import pytest

from support import mini_bench as mb
from support.mini_bench import WAKE, until

pytestmark = [pytest.mark.board, pytest.mark.xdist_group("board")]
TEST_NAME = "HID-Fi hardware test"
LIGHT, BEDROOM_LIGHT, FAN, DOOR, PUMP, SIGN, MIC = 0, 1, 2, 5, 6, 8, 9            # the things of the test build (mini_things.h)
NOTHING, WORKING, DONE, NOT_POSSIBLE, ASKS = range(5)                            # its light's language (sign.h)


@pytest.fixture(scope="module")
def mini_port(request):
    port = request.config.getoption("--mini-port")
    why = mb.why_not(port)
    if why:
        pytest.skip(why)
    return port


class Home:
    """The HID-Fi, a Mini and a computer, all of one home."""

    def __init__(self, board, port):
        import serial.tools.list_ports as lp
        self.board, self.port, self.apps, self.cable = board, port, [], None
        self.mac = next(p.serial_number.replace(":", "").upper() for p in lp.comports() if p.device == port)
        self.board_mac = board.status()["mac"].replace(":", "").upper()

    def core(self, **o):
        cmd = {"cmd": "mini_status", **o}
        return self.board.cmd(cmd, cmd["cmd"])

    def listed(self):
        return self.core(cmd="mini_list")["nodes"]

    def computer(self, **k):
        a = mb.App(self.board_mac, **k)
        self.apps.append(a)
        a.pair(self.board)
        return a

    def begin(self):
        mb.build_app()
        for c in self.board.cmd({"cmd": "companion_list"}, "companion_list").get("paired", []):       # of a run that was cut off
            if c["name"] == TEST_NAME and not c.get("online"):
                self.board.cmd({"cmd": "companion_unpair", "id": c["id"]}, "companion_unpair")
        self.app = self.computer()
        until("the HID-Fi is offered for the Minis", lambda: any(b["mac"] == self.board_mac for b in self.app.minis["boards"]), 30)
        self.app.click("join", mac=self.board_mac, yes=False)
        until("the HID-Fi is in the home, over WiFi", lambda: self.board_mac in self.app.cores, 25)
        until("the Mini is seen on its cable", lambda: self.app.cable(self.mac).get("is") not in (None, "Asking"), 15)
        if self.app.cable(self.mac)["is"] == "Others":
            self.app.click("setup", mac=self.mac, name="Hall Mini", room="Hall", yes=False)
            until("without a yes it is not taken from another home", lambda: "another home" in str(self.app.cable(self.mac)["note"]), 15)
        self.app.click("setup", mac=self.mac, name="Hall Mini", room="Hall", yes=True)
        until("the Mini is in the home", lambda: self.app.cable(self.mac)["is"].startswith("Ours") and not self.app.cable(self.mac)["busy"], 20)
        until("the HID-Fi hears it over the air", lambda: self.core()["there"] == 1, 30)
        until("and has written it down", lambda: not self.core()["unsaved"], 15)
        self.node = self.listed()[0]["node"]
        self.cable = mb.MiniCable(self.port)
        self.cable.do("keen 0.42")
        return self

    def end(self):
        if self.cable:
            self.cable.close()
        ids = [a.id for a in self.apps if a.id]
        for a in self.apps:
            a.throw_away()
        left = self.board.cmd({"cmd": "mini_leave"}, "mini_leave")
        for i in ids:
            self.board.cmd({"cmd": "companion_unpair", "id": i}, "companion_unpair")
        assert left["home"] is False

    def says(self, text, voice="Samantha", after=1.0):
        """Somebody says it to the Mini. -> its things afterwards"""
        n = self.core()["errands"]
        self.cable.hears(.4, mb.speech(WAKE, voice), .15, mb.speech(text, voice), after)
        until(f"something became of {text!r}", lambda: self.core()["errands"] > n, 9)
        time.sleep(.5)
        return self.cable.things()

    def sign(self, want, seconds):
        until(f"the Mini's light says {want}", lambda: self.cable.things()[SIGN] == want, seconds, .2)


@pytest.fixture(scope="module")
def home(_board_holder, mini_port):
    board = _board_holder.get()
    if board.cmd({"cmd": "mini_status"}, "mini_status")["home"]:
        pytest.skip("this board is the Core of a home: not touched")
    h = Home(board, mini_port)
    try:
        yield h.begin()
    finally:
        h.end()


def test_the_name_given_in_the_app_is_on_the_board(home):
    assert [(n["name"], n["room"]) for n in home.listed()] == [("Hall Mini", "Hall")]


def test_names_go_both_ways(home):
    assert home.board.cmd({"cmd": "mini_name", "node": home.node, "name": "Entrance", "room": "Below"}, "mini_name")["status"] == "ok"
    until("the dashboard's name is in the app", lambda: home.app.nodes[0]["name"] == "Entrance", 15)
    home.app.click("rename", node=home.node, name="Hall Mini", room="Hall")
    until("the app's name is on the board", lambda: home.listed()[0]["name"] == "Hall Mini", 15)


SENTENCES = [("Turn on the kitchen light.", {LIGHT: 100}), ("Turn on the bedroom fan.", {FAN: 1}),
             ("Set the kitchen light to fifty percent.", {LIGHT: 50}), ("Turn off the bedroom fan and the kitchen light.", {FAN: 0, LIGHT: 0}),
             ("Open the front door.", {}), ("Turn on the kitchen light if it rains.", {}), ("Turn on the bedroom light.", {BEDROOM_LIGHT: 1})]


@pytest.mark.parametrize("voice", ["Samantha", "Daniel"])
def test_what_is_said_is_done_and_nothing_else(home, voice):
    until("the app listens", lambda: home.core()["ears"] >= 1, 20)
    missed, was = [], home.cable.things()
    for text, change in SENTENCES:
        now = home.says(text, voice)
        want = [change.get(i, v) for i, v in enumerate(was)]
        if now[:SIGN] != want[:SIGN]:
            assert now[:SIGN] == was[:SIGN], f"{text!r}: something else was done, or half of it: {was} -> {now}"
            missed.append(text)
        was = now
    assert len(missed) <= 1, f"not understood: {missed}"


@pytest.mark.parametrize("answer, pump, light", [(None, 0, NOT_POSSIBLE), ("No, leave it.", 0, NOT_POSSIBLE), ("Yes, please.", 1, DONE)])
def test_what_needs_a_yes_is_asked_back(home, answer, pump, light):
    home.cable.hears(.4, mb.speech(WAKE, "Samantha"), .15, mb.speech("Turn on the water pump.", "Samantha"), 2.6,
                     *([mb.speech(answer, "Samantha")] if answer else []), 8)
    now = home.cable.things()
    assert (now[PUMP], now[SIGN]) == (pump, light)


def alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def test_a_request_for_the_computer(home):
    """Off until a person allows it; then the AI gets the words, the light says how it stands, and "stop" ends it."""
    home.says("Open the calculator.")
    assert not home.app.ais(), "nobody has allowed it"
    told = home.core()["tasks"]
    home.app.click("tasks", on=True)
    time.sleep(.5)
    home.says("Open the calculator.")
    assert len(home.app.ais()) == 1 and "calculator" in home.app.ai_log.read_text(encoding="utf-8").lower()
    home.sign(WORKING, 5)
    assert home.core()["tasks"] > told, "the open dashboards are told, so that a question is seen"
    home.says("How much space is left?")
    assert len(home.app.ais()) == 1 and alive(home.app.ais()[0]), "a second request does not end the first"
    assert home.says("Turn on the kitchen light.")[LIGHT] == 100, "the home goes on meanwhile"
    home.says("Stop.")
    assert not alive(home.app.ais()[0])
    home.sign(NOTHING, 5)
    home.says("Open the calculator.")
    os.kill(home.app.ais()[-1], 15)
    home.sign(NOT_POSSIBLE, 5)
    home.app.click("tasks", on=False)


def test_muted_it_hears_nothing_also_after_a_restart(home):
    until("the app knows that it listens", lambda: home.app.there(home.node).get("mic") is True, 25)
    home.app.click("mic", node=home.node, on=False)
    until("the app shows it muted", lambda: home.app.there(home.node).get("mic") is False, 25)
    was = home.cable.things()
    assert was[MIC] == 0
    wakes = home.cable.do("stat")["wakes"]
    home.cable.hears(.4, mb.speech(WAKE, "Samantha"), .15, mb.speech("Turn on the bedroom fan.", "Samantha"), 1)
    time.sleep(2)
    now = home.cable.things()
    assert now == was and home.cable.do("stat")["wakes"] <= wakes + 1, "its wake word may still be noticed; no sound leaves it"
    home.cable.do("restart")
    time.sleep(4)
    assert home.cable.things()[MIC] == 0, "still muted after a restart"
    until("back in the home by itself", lambda: home.listed()[0]["is"] == "there" and home.listed()[0].get("ago", 99) < 5, 20)
    home.app.click("mic", node=home.node, on=True)
    until("by hand it listens again", lambda: home.app.there(home.node).get("mic") is True, 25)
    assert home.cable.things()[MIC] == 1


def test_its_button_presses_a_shortcut_exactly_as_often(home):
    r = home.board.cmd({"cmd": "mini_key", "node": home.node, "button": 10, "keys": "F18"}, "mini_key")       # a key that nothing listens to
    assert r["status"] == "ok", r
    time.sleep(1)
    before = home.core()["keys"]
    for _ in range(5):
        home.cable.do("press")
        time.sleep(.25)
    until("five presses", lambda: home.core()["keys"] == before + 5, 4)
    time.sleep(1)
    assert home.core()["keys"] == before + 5


@pytest.mark.parametrize("away", [1, 12, 40])
def test_the_app_killed_and_started_again_takes_the_home_up_by_itself(home, away):
    home.app.kill()
    time.sleep(away)
    home.app.start()
    until("its line and the Mini are back", lambda: home.core()["lines"] == 1 and home.app.there(home.node).get("seen") == "There", 40)
    home.board.cmd({"cmd": "mini_name", "node": home.node, "name": f"Name {away}", "room": "Hall"}, "mini_name")
    until("it hears of what changes", lambda: home.app.nodes and home.app.nodes[0]["name"] == f"Name {away}", 15)
    home.app.click("rename", node=home.node, name="Hall Mini", room="Hall")
    until("named as before", lambda: home.listed()[0]["name"] == "Hall Mini", 15)


def test_a_second_computer_opens_the_home_and_both_work(home):
    import base64
    home.app.click("save_home")
    path, code = until("the home is saved, with a code", lambda: home.app.minis["saved"], 10)
    file = open(path, "rb").read()
    assert b"Hall" not in file, "no name stands in it"
    home.app.click("hide_code")
    until("the code is gone from the window", lambda: not home.app.minis["saved"], 5)
    two = home.computer(cables=False)
    try:
        def opens(with_code):
            two.click("open_home", file=base64.b64encode(file).decode(), code=with_code, replace=False)
        opens("0000-0000-0000-0000-0000")
        until("a wrong code opens nothing", lambda: "does not belong" in (two.minis.get("not_opened") or ""), 10)
        assert not two.minis["home"]
        opens(code.lower())
        until("the same Mini", lambda: two.nodes and two.nodes[0]["name"] == "Hall Mini", 10)
        until("both have their line", lambda: home.core()["lines"] == 2, 30)
        until("the second one sees it in reach", lambda: two.there(home.node).get("seen") == "There", 30)
        two.click("rename", node=home.node, name="Named there", room="Hall")
        until("a name given there is here", lambda: home.app.nodes[0]["name"] == "Named there", 15)
        home.app.click("rename", node=home.node, name="Hall Mini", room="Hall")
        until("and back", lambda: two.nodes[0]["name"] == "Hall Mini", 15)
        # A request goes to the one that may do it, whichever is asked first
        home.app.click("tasks", on=True)
        time.sleep(1)
        n = len(home.app.ais())
        home.says("Open the calculator.")
        assert len(home.app.ais()) == n + 1 and not two.ais()
        home.says("Stop.")
        assert not alive(home.app.ais()[-1])
        home.app.click("tasks", on=False)
    finally:
        two.quit()
    until("the other one is gone, the home goes on", lambda: home.core()["lines"] == 1, 40)


def test_a_stolen_hidfi_is_worth_nothing_and_every_name_stays(home):
    home.app.click("renew_home", yes=True)
    until("new keys, and no HID-Fi is trusted", lambda: home.app.nodes and not home.app.cores and home.app.nodes[0].get("old"), 10)
    until("the old line is gone", lambda: home.core()["lines"] == 0, 10)
    home.cable.close()
    until("the Mini is no longer one of ours", lambda: home.app.cable(home.mac).get("is") == "Others", 15)
    until("the HID-Fi is offered again", lambda: any(b["mac"] == home.board_mac for b in home.app.minis["boards"]), 30)
    home.app.click("join", mac=home.board_mac, yes=False)
    until("it asks first", lambda: any(b["mac"] == home.board_mac and b["ask"] for b in home.app.minis["boards"]), 15)
    home.app.click("join", mac=home.board_mac, yes=True)
    until("the new home is on the HID-Fi", lambda: home.board_mac in home.app.cores and home.core()["nodes"] == 1 and home.core()["lines"] == 1, 40)
    time.sleep(18)
    assert home.core()["there"] == 0, "the Mini still has its old key: it is not heard"
    home.app.click("setup", mac=home.mac, name="Hall Mini", room="Hall", yes=True)
    until("plugged in once, it is ours again", lambda: home.app.cable(home.mac)["is"].startswith("Ours") and not home.app.nodes[0].get("old"), 20)
    until("and is heard", lambda: home.core()["there"] == 1, 30)
    home.cable = mb.MiniCable(home.port)
    home.cable.do("keen 0.42")
    assert home.says("Turn on the kitchen light.")[LIGHT] == 100


def test_the_network_is_never_gone(home, request):
    """D-65: with a home and the app HID-Fi's WiFi carried nothing for up to 80 s, about every ten minutes."""
    minutes = request.config.getoption("--soak-minutes")
    ip = home.board.cmd({"cmd": "wifi_status"}, "wifi_status")["sta_ip"]
    p = subprocess.Popen(["ping", "-n", "-i", "0.5", ip], stdout=subprocess.PIPE, text=True)
    last, gaps, end = time.time(), [], time.time() + 60 * minutes
    try:
        for line in p.stdout:
            if "bytes from" in line:
                if time.time() - last > 2.5:
                    gaps.append(round(time.time() - last, 1))
                last = time.time()
            if time.time() > end:
                break
    finally:
        p.terminate()
    assert not gaps and time.time() - last < 2.5, f"gone for {gaps} s in {minutes} minutes"


def test_without_the_computer_the_board_understands_the_simple_ones(home):
    """Last: the app is ended. What the board does not understand is never done, and never by half."""
    home.app.quit()
    until("nobody else listens", lambda: home.core()["ears"] == 0 and home.core()["phrases"] > 10, 60)
    right, was = 0, home.cable.things()
    for text, change in [("Turn on the kitchen light.", {LIGHT: 100}), ("Turn on the bedroom fan.", {FAN: 1}),
                         ("Turn off the kitchen light.", {LIGHT: 0}), ("Turn off the bedroom fan.", {FAN: 0})]:
        now = home.says(text, "Moira", 1.6)
        want = [change.get(i, v) for i, v in enumerate(was)]
        assert now[:SIGN] in (want[:SIGN], was[:SIGN]), f"{text!r}: {was} -> {now}"
        right += now[:SIGN] == want[:SIGN]
        was = now
    assert right >= 2, f"{right} of 4"
    assert home.says("Open the front door.", "Moira", 1.6)[DOOR] == was[DOOR]


def test_no_word_of_it_is_anywhere(home):
    """Nothing that was said stands in a file or a log; only the AI was told, that is what it is for."""
    said = re.compile(rb"fifty percent|if it rains|calculator|kitchen light\.|space is left|leave it", re.I)
    looked, found = 0, []
    for a in home.apps:
        for f in [*a.folder.rglob("*"), a.folder.with_suffix(".log")]:
            if f.is_file() and not f.is_symlink() and f.name not in ("ai.log", "claude"):
                looked += 1
                found += [(f.name, m) for m in set(said.findall(f.read_bytes()))]
    assert looked >= 4 and not found, found


def test_removed_in_the_app_it_is_a_stranger(home):
    home.app.start()
    until("the app is back", lambda: home.core()["lines"] == 1, 40)
    home.app.click("remove", node=home.node)
    until("gone from the board too", lambda: home.core()["nodes"] == 0, 15)
    assert json.dumps(home.listed()) == "[]"
