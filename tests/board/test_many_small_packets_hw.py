"""D-65: many small packets at once, some of them lost on the way, must not take the board off its network.

In v5.1 and before, 64 small messages in packets of their own, twice a second, took it away for 37 of 60 seconds: joined, a strong signal, and no
answer. The board has to stand it from anybody: a finger on the trackpad over a bad connection sends many small packets too. Nothing is pressed:
the messages hold a command that does not exist."""
import base64
import os
import socket
import subprocess
import threading
import time

import pytest

pytestmark = pytest.mark.board
AT_ONCE, EVERY, SECONDS = 100, 0.25, 60


def frame(b):
    m = os.urandom(4)
    return bytes([0x81, 0x80 | len(b)]) + m + bytes(c ^ m[i % 4] for i, c in enumerate(b))


def page(ip):
    s = socket.create_connection((ip, 81), timeout=3)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    s.sendall((f"GET / HTTP/1.1\r\nHost: {ip}:81\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: "
               f"{base64.b64encode(os.urandom(16)).decode()}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
    s.recv(2000)
    s.setblocking(False)
    return s


def test_many_small_packets_do_not_take_the_board_off_its_network(board):
    ip = board.cmd({"cmd": "wifi_status"}, "wifi_status").get("sta_ip")
    if not ip:
        pytest.skip("the board is on no network")
    p = subprocess.Popen(["ping", "-n", "-i", "0.2", ip], stdout=subprocess.PIPE, text=True)
    seen = []
    threading.Thread(target=lambda: [seen.append(time.time()) for ln in p.stdout if "bytes from" in ln], daemon=True).start()
    try:
        time.sleep(3)
        if not seen:
            pytest.skip("this computer does not reach the board over the network")
        begin, s, opened, sent = time.time(), None, 0, 0
        while time.time() < begin + SECONDS:
            try:
                if s is None or time.time() - opened > 6:               # a page that does not sign in is sent away after a while
                    if s:
                        s.close()
                    s, opened = page(ip), time.time()
                for _ in range(AT_ONCE):
                    s.send(frame(b'{"cmd":"none","x":"0123456789"}'))
                    sent += 1
                try:
                    while s.recv(65536):
                        pass
                except BlockingIOError:
                    pass
            except OSError:
                s = None
                time.sleep(.3)
            time.sleep(EVERY)
        end = time.time()
    finally:
        p.terminate()
    at = [begin, *[t for t in seen if begin < t < end], end]
    gone = [round(b - a, 1) for a, b in zip(at, at[1:]) if b - a > 2.5]
    assert not gone and sent > 50 * AT_ONCE, f"gone for {gone} s while {sent} small messages were sent"
    st = board.status()
    assert not st.get("heap_low"), f"free {st['free_heap']}, at worst {st['heap_floor']}"
