"""D-29 on the real board: a network that stops carrying packets is joined again.

On 2026-12-11 a board stayed "online" at -47 dBm for 20 minutes while not one packet
went in or out (Espressif's WiFi driver wedged after a run of dropped connections), and
the phone could not reach it until it was unplugged. The board now pings its router once
a minute; armed by one answer, three misses in a row make it rejoin. The rules are proven
in tests/unit/test_link_check.py; this proves the real thing: the ping goes out on the
real radio and is answered, and a rejoin really happens and really comes back.

The test knobs (USB only, never saved): "fast" asks every 3 s, "deaf_s" counts every
answer as lost. Each test puts them back. Needs --board and the board on a network.
"""
import time

import pytest

pytestmark = pytest.mark.board


def lc(board, **kw):
    return board.cmd({"cmd": "link_check", **kw}, "link_check")


def until(board, what, ok, timeout):
    end, last = time.time() + timeout, None
    while time.time() < end:
        last = board.status()
        if ok(last):
            return last
        time.sleep(0.5)
    raise AssertionError(f"{what} within {timeout}s - last: wifi={last and last.get('wifi_connected')} "
                         f"armed={last and last.get('link_armed')} heals={last and last.get('link_heals')} "
                         f"log={list(board.net_log)[-5:]}")


@pytest.fixture
def online(board):
    st = until(board, "the board joined a network", lambda s: s.get("wifi_connected"), 60)
    lc(board, fast=True, deaf_s=0)
    yield st
    lc(board, fast=False, deaf_s=0)


def test_the_router_answers_and_it_never_rejoins(board, online):
    heals = online["link_heals"]
    until(board, "the router answered a ping (armed)", lambda s: s.get("link_armed"), 15)
    drops = board.status()["radio_drops"]
    time.sleep(20)                                   # ~6 more pings at the fast pace
    st = board.status()
    assert st["link_heals"] == heals and st["radio_drops"] == drops and st["wifi_connected"], \
        f"a network that answers was left: heals {heals}->{st['link_heals']}, drops {drops}->{st['radio_drops']}"
    assert st["link_armed"]


def test_a_network_that_stops_answering_is_joined_again(board, online):
    until(board, "the router answered a ping (armed)", lambda s: s.get("link_armed"), 15)
    heals, joins = board.status()["link_heals"], board.status()["radio_joins"]
    board.net_log.clear()
    board.events.clear()
    assert lc(board, deaf_s=12)["deaf"]
    st = until(board, "a rejoin after three missed pings", lambda s: s.get("link_heals") == heals + 1, 20)
    assert any("stopped answering" in x for x in board.net_log), list(board.net_log)
    assert any(e.get("event") == "wifi_rejoin" and e.get("why") == "no_answer" for e in board.events), \
        [e.get("event") for e in board.events]
    # It really left and really came back, on the same network, and checks again.
    st = until(board, "back online after the rejoin", lambda s: s.get("wifi_connected") and s.get("radio_joins") > joins, 40)
    time.sleep(13)                                   # deaf_s runs out; the rejoin starts the check over
    st = until(board, "armed again after the rejoin", lambda s: s.get("link_armed"), 15)
    assert st["link_heals"] == heals + 1, "it kept rejoining once the network answered again"


def test_the_knobs_are_usb_only_and_the_reply_has_its_shape(board, online):
    r = lc(board)
    assert {"armed", "misses", "heals", "fast", "deaf"} <= set(r) and r["fast"] is True and r["deaf"] is False
    st = board.status()
    assert isinstance(st["link_armed"], bool) and isinstance(st["link_heals"], int)


def test_a_rejoin_that_does_not_help_restarts_the_board(board, online):
    """The driver stuck for good: a rejoin, still no answer, then a restart (no phone is connected)."""
    until(board, "the router answered a ping (armed)", lambda s: s.get("link_armed"), 15)
    up = board.status()["uptime_sec"]
    board.net_log.clear()
    lc(board, deaf_s=90)
    end = time.time() + 75
    while time.time() < end and not any("restarting the board" in x for x in board.net_log):
        try:
            board.status()
        except Exception:
            pass
        time.sleep(0.5)
    assert any("joining it again" in x for x in board.net_log), list(board.net_log)
    assert any("restarting the board" in x for x in board.net_log), list(board.net_log)
    st = until(board, "back after the restart", lambda s: s.get("uptime_sec", 10**9) < 60 and s.get("wifi_connected"), 60)
    assert st["uptime_sec"] < up or st["uptime_sec"] < 60
    r = lc(board)
    assert r["fast"] is False and r["deaf"] is False, "the test knobs must not survive a restart"


def test_a_rejoin_that_cannot_get_back_on_restarts_the_board(board, online):
    """2026-12-11: after the rejoin the board could not associate, over and over. Staged: right after the
    rejoin starts, the network vanishes (net_fault) - with "fast", 20 s later the board restarts."""
    until(board, "the router answered a ping (armed)", lambda s: s.get("link_armed"), 15)
    board.net_log.clear()
    lc(board, deaf_s=8)
    end = time.time() + 30
    while time.time() < end and not any("joining it again" in x for x in board.net_log):
        board.status()
        time.sleep(0.3)
    assert any("joining it again" in x for x in board.net_log), list(board.net_log)
    board.cmd({"cmd": "net_fault", "kind": "vanish", "s": 120}, "net_fault")
    end = time.time() + 60
    while time.time() < end and not any("restarting the board" in x for x in board.net_log):
        try:
            board.status()
        except Exception:
            pass
        time.sleep(0.5)
    assert any("not back on the network" in x and "restarting the board" in x for x in board.net_log), list(board.net_log)
    st = until(board, "back online after the restart", lambda s: s.get("uptime_sec", 10**9) < 90 and s.get("wifi_connected"), 60)
    assert lc(board)["fast"] is False


def test_a_phone_connected_holds_the_restart_until_it_leaves(board, online):
    """Someone using the board (here: dashboard sockets, kept open as a phone keeps one) - the restart waits;
    when they leave, it goes ahead. The sockets reconnect by themselves: a board with an access PIN drops a
    socket that has not signed in (after about 8 s here), and the test never holds the PIN."""
    import threading
    from support.board import lan_url, ws_connect
    url = lan_url(None, board)
    assert url, "the board is not on a network this computer reaches"
    stop = threading.Event()

    def phone(delay):
        time.sleep(delay)
        while not stop.is_set():
            try:
                ws = ws_connect(url, timeout=3, wait=2)
                opened = time.time()
                while not stop.is_set() and time.time() - opened < 4:   # the board drops a socket unsigned for ~8 s
                    time.sleep(0.2)
                ws.close()
            except Exception:
                time.sleep(0.5)
    phones = [threading.Thread(target=phone, args=(d,), daemon=True) for d in (0, 2)]   # always one open
    until(board, "the router answered a ping (armed)", lambda s: s.get("link_armed"), 15)
    try:
        board.net_log.clear()
        lc(board, deaf_s=150)
        end = time.time() + 30
        while time.time() < end and not any("joining it again" in x for x in board.net_log):
            board.status()
            time.sleep(0.3)
        assert any("joining it again" in x for x in board.net_log), list(board.net_log)
        lc(board, fast=False)                   # pings every 5 s again: time for the phones to come back
        # The phones come back once the board is back: a connection tried while it rejoins makes macOS
        # call the board "down" for 20 s (net.link.ether.inet.host_down_time), and the test's phones
        # then missed the moment that matters (the first run of this test).
        time.sleep(2)
        until(board, "back online after the rejoin", lambda s: s.get("wifi_connected"), 40)
        for t in phones:
            t.start()
        up = board.status()["uptime_sec"]
        end = time.time() + 70
        while time.time() < end and not any("waits while a phone is connected" in x for x in board.net_log):
            board.status()
            time.sleep(0.5)
        assert any("waits while a phone is connected" in x for x in board.net_log), list(board.net_log)
        assert not any("restarting the board" in x for x in board.net_log), list(board.net_log)
        assert board.status()["uptime_sec"] >= up, "it restarted under a connected phone"
    finally:
        stop.set()
        for t in phones:
            if t.is_alive() or t.ident:
                t.join(timeout=20)
    end = time.time() + 90                      # nobody connected now: the restart goes ahead
    while time.time() < end and not any("restarting the board" in x for x in board.net_log):
        try:
            board.status()
        except Exception:
            pass
        time.sleep(0.5)
    assert any("restarting the board" in x for x in board.net_log), list(board.net_log)
    until(board, "back online after the restart", lambda s: s.get("uptime_sec", 10**9) < 90 and s.get("wifi_connected"), 60)
