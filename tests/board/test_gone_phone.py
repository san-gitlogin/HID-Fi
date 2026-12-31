"""A phone asks for the page and leaves the WiFi, or sends half a request: the keyboard and the mouse do not wait for it (D-69). Until v5.1 they
stood still for 10 s and for 5 s, and for more than a second at every ordinary load. Nobody needs the PIN to ask for the page."""
import gzip
import hashlib
import re
import socket
import time

import pytest

from support import paths

pytestmark = pytest.mark.board
GET = b"GET / HTTP/1.1\r\nHost: x\r\n\r\n"
LINE = b"GET / HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"


@pytest.fixture
def ip(board):
    end = time.time() + 40
    while not (s := board.status()).get("wifi_connected"):
        if time.time() > end:
            pytest.skip("the board is on no network")
        time.sleep(1)
    try:
        socket.create_connection((s["wifi_ip"], 80), 3).close()
    except OSError:
        pytest.skip("this computer does not reach the board over the network")
    return s["wifi_ip"]


def ask(ip, port, what):
    k = socket.socket()
    k.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)          # it takes little, and nobody reads it
    k.settimeout(5)
    k.connect((ip, port))
    k.sendall(what)
    return k


def slowest(board, seconds):
    """The longest that the cable waited for an answer: loop() went round in that time."""
    worst, end = 0, time.time() + seconds
    while time.time() < end:
        t = time.time()
        board.cmd({"cmd": "ping"}, "pong", timeout=30)
        worst = max(worst, time.time() - t)
    return worst


@pytest.mark.parametrize("port, what, phones, most", [
    (80, GET, 1, .3), (80, GET, 6, .3), (80, b"GET / HT", 1, .3), (80, b"POST /api/command HTTP/1.1\r\nHost: x\r\nContent-Length: 50\r\n\r\n{", 1, .3),
    (81, LINE, 2, .3), (81, b"GET / HT", 1, 2.5)], ids=["page", "six-pages", "half-a-line", "half-a-body", "live-line", "half-a-live-line"])
def test_a_phone_that_is_gone_holds_nobody_up(board, ip, port, what, phones, most):
    gone = [ask(ip, port, what) for _ in range(phones)]
    try:
        worst = slowest(board, 12)
    finally:
        for k in gone:
            k.close()
    assert worst < most, f"the keyboard waited {worst:.2f} s"


def page(ip):
    k, got = ask(ip, 80, GET), b""
    k.settimeout(20)
    while b := k.recv(65536):
        got += b
    head, body = got.split(b"\r\n\r\n", 1)
    assert int(re.search(rb"Content-Length: (\d+)", head)[1]) == len(body), "it was cut off"
    assert b"Content-Encoding: gzip" in head         # compressed for everybody (D-74); every browser reads it
    return gzip.decompress(body)


def test_a_second_visit_fetches_nothing(board, ip):
    k = ask(ip, 80, GET)
    head = k.recv(400)
    k.close()
    mark = re.search(rb'ETag: ("\w+")', head)[1]
    for m, code in ((mark, b"304"), (b'"another"', b"200")):
        k = ask(ip, 80, b"GET / HTTP/1.1\r\nHost: x\r\nIf-None-Match: " + m + b"\r\n\r\n")
        k.settimeout(10)
        got = k.recv(4096)
        k.close()
        assert got.split()[1] == code and (code != b"304" or b"Content-Encoding" not in got), got[:200]


def test_the_page_arrives_whole_and_the_keyboard_goes_on_meanwhile(board, ip):
    import threading
    want = re.search(r'WEB_INTERFACE\[\] PROGMEM = R"rawliteral\((.*?)\)rawliteral"', (paths.REPO / "hid_fi" / "web_ui.h").read_text(encoding="utf-8"), re.S)[1].encode()
    got, took = [], []

    def load():
        t = time.time()
        got.append(hashlib.sha256(page(ip)).hexdigest())
        took.append(time.time() - t)
    phones = [threading.Thread(target=load) for _ in range(4)]
    for p in phones:
        p.start()
    worst = slowest(board, 5)
    for p in phones:
        p.join(30)
    assert got == [hashlib.sha256(want).hexdigest()] * 4, "every phone has the whole page"
    assert worst < .3, f"the keyboard waited {worst:.2f} s while pages went out"
    assert max(took) < 12, f"four pages at the same time: {took}"


def test_a_request_in_pieces_is_understood(board, ip):
    """Slow is not gone: the rest of the line comes a second later, the body another second."""
    k = ask(ip, 80, b"GET /api/pi")
    time.sleep(1)
    k.sendall(b"ng HTTP/1.1\r\nHo")
    time.sleep(1)
    k.sendall(b"st: x\r\n\r\n")
    k.settimeout(8)
    assert k.recv(100).startswith(b"HTTP/1.1 200")
    k.close()
