"""The WiFi is busy: a film, a download, a neighbour, an extender (E62, D-67, D-68). HID-Fi keeps its keyboard and mouse whatever arrives, comes
back by itself, and what is said to a Mini gets through. The traffic goes from this computer to the board's closed UDP port 9: nobody else's
device gets any of it."""
import socket
import threading
import time

import pytest

from support import mini_bench as mb
from support.board import BoardError

pytestmark = pytest.mark.board


class Traffic:
    """So many Mbit/s to the board, as long as the block lasts."""

    def __init__(self, ip, mbit):
        self.at, self.gap, self.go = (ip, 9), 1400 * 8 / (mbit * 1e6), True

    def _send(self):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.setblocking(False)
        due = time.time()
        while self.go:
            while due <= time.time():
                try:
                    s.sendto(b"\0" * 1400, self.at)
                except OSError:
                    pass
                due += self.gap
            time.sleep(.001)
        s.close()

    def __enter__(self):
        self.thread = threading.Thread(target=self._send, daemon=True)
        self.thread.start()
        return self

    def __exit__(self, *_):
        self.go = False
        self.thread.join(5)


def address(board):
    end = time.time() + 40                 # it has just been opened, which restarts it: the join takes some ten seconds
    while not (s := board.status()).get("wifi_connected"):
        if time.time() > end:
            pytest.skip("the board is on no network")
        time.sleep(1)
    ip = s["wifi_ip"]
    try:
        socket.create_connection((ip, 80), 3).close()
    except OSError:
        pytest.skip("this computer does not reach the board over the network")
    return ip


def test_a_flood_never_restarts_it_and_it_answers_at_once(board):
    """130 s, long enough for the update check after the start to fall into it: that check beside busy WiFi restarted v5.1 and before. And for three
    pings to the router, a rejoin and three more: those took a busy network for a dead one and restarted the board (D-73; 70 s caught it only now and then)."""
    board.close()
    board.open()
    ip = address(board)
    time.sleep(3)                          # the look at port 80 is over: closing a page waits for the network, and that is what is flooded
    up, slow, torn = board.cmd({"cmd": "ping"}, "pong")["uptime"], [], 0
    with Traffic(ip, 16):
        end = time.time() + 130
        while time.time() < end:
            t = time.time()
            try:
                now = board.cmd({"cmd": "ping"}, "pong", timeout=4)["uptime"]
            except BoardError:
                # The system's watchdog writes who is at work onto the same cable, into the middle of a line, and that answer cannot be read. A loop that
                # stands still answers the next question no sooner; one that goes round answers it at once.
                torn, t = torn + 1, time.time()
                now = board.cmd({"cmd": "ping"}, "pong", timeout=4)["uptime"]
            slow.append(time.time() - t)
            assert now >= up, f"it restarted: {board.status()['reset_reason']}"
            up = now
            time.sleep(.2)
    print(f"{len(slow)} answers, the slowest after {max(slow):.2f} s, {torn} torn by the watchdog's own lines")
    assert sorted(slow)[int(len(slow) * .95)] < .15 and max(slow) < 4, f"the cable waited: {sorted(slow)[-5:]}"
    assert torn <= 4, f"{torn} answers were not to be read"
    assert board.status()["link_heals"] == 0, "it took the busy network for a dead one, and joined it again"
    end = time.time() + 30
    while True:
        try:
            socket.create_connection((ip, 80), 2).close()
            break
        except OSError:
            assert time.time() < end, "30 s after the flood it is still not reachable"


def test_what_is_said_gets_through_busy_wifi(board, request):
    port = request.config.getoption("--mini-port")
    why = mb.why_not(port)
    if why:
        pytest.skip(why)
    if board.cmd({"cmd": "mini_status"}, "mini_status")["home"]:
        pytest.skip("this board is the Core of a home: not touched")
    ip, home = address(board), mb.Home(board, port)
    try:
        home.begin()
        home.app.click("tasks", on=True)
        time.sleep(1)
        lamp, ended = [], 0
        with Traffic(ip, 6):
            for k in range(4):
                lamp.append(home.says(f"Turn {'off' if k % 2 else 'on'} the kitchen light.")[mb.LIGHT] == (0 if k % 2 else 100))
            for _ in range(4):
                n = len(home.app.ais())
                home.says("Open the calculator.")
                home.says("Stop.")
                ended += len(home.app.ais()) == n + 1 and not mb.alive(home.app.ais()[-1])
        # Before D-68: 5 of 8 "stop" at this traffic
        assert sum(lamp) >= 3 and ended >= 3, f"lamp {lamp}, tasks begun and stopped {ended} of 4"
    finally:
        home.end()
