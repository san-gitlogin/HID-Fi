"""Dropped connections never stick or crash the board (docs/TESTING.md, wifi_tx_panic: fixed 2026-12-26).

The update server drops two connections the instant they open, then the board has to get through: 30 rounds, about four minutes.
Before the fix one round in ten got stuck or crashed, so 30 clean ones by luck are 3 in 100. HIDFI_DROP_ROUNDS=60 for more,
HIDFI_DROP_LOG=<file> gets one line a round, HIDFI_SERIAL_LOG=<file> everything the board prints.
"""
import os
import subprocess
import time

import pytest

from board.test_ota_download import NEXT, check, env, fresh  # noqa: F401
from support.ota_board import wait_status

pytestmark = [pytest.mark.board, pytest.mark.slow]
ROUNDS = int(os.environ.get("HIDFI_DROP_ROUNDS", "30"))


def story(board, log):
    """What the board and this computer saw, for the log file: a stuck round without it could not be explained (2026-12-26)."""
    s = board.status()
    ip = s.get("wifi_ip")
    ping = subprocess.run(["ping", "-c", "2", "-t", "3", ip], capture_output=True, text=True).returncode == 0 if ip else None
    print("   ", {k: s.get(k) for k in ("wifi_connected", "link_armed", "link_heals", "ota_step", "ota_error", "uptime_sec", "ws_clients")},
          f"this computer reaches it: {ping}", file=log)
    for line in list(board.ota_log)[-8:] + list(board.net_log)[-10:]:
        print("      ", line, file=log, flush=True)


def test_drops(env):
    board, srv, stuck, restarts, panics = fresh(env), env["srv"], 0, 0, 0
    heap = []
    log = open(os.environ.get("HIDFI_DROP_LOG", os.devnull), "a", encoding="utf-8")
    for n in range(ROUNDS):
        srv.faults["drop"], t0 = 2, time.time()
        board.net_log.clear()                    # board.boots counts port openings only: a crash is read from what the board prints
        st = check(board)
        ok = st["ota_available"] == NEXT
        srv.faults["drop"] = 0
        back = 0.0
        if not ok:
            stuck += 1
            print(f"{n + 1} STUCK at {time.strftime('%H:%M:%S')}", file=log)
            story(board, log)
            for _ in range(8):                   # plain checks until one gets through: how long it takes to heal itself
                wait_status(board, lambda s: s.get("wifi_connected") and s.get("ota_step") in ("idle", None), 200, "the board back on its network")
                if check(board)["ota_available"] == NEXT:
                    break
                print(f"    check failed {time.time() - t0:.0f} s in", file=log)
                story(board, log)
            else:
                pytest.fail(f"round {n + 1}: the board never got through again")
            back = time.time() - t0
        s = board.status()
        lines = list(board.net_log)
        again, crashed = sum("Last restart:" in x for x in lines), sum("Last restart: panic" in x for x in lines)
        restarts, panics = restarts + again, panics + crashed
        heap.append(s.get("free_heap", 0))
        print(f"{n + 1} {'ok' if ok else 'STUCK'} back {back:.0f} s restarts {again} crashes {crashed} heap {s.get('free_heap')} rssi {s.get('wifi_rssi')}", file=log, flush=True)
    print(f"stuck {stuck} of {ROUNDS}, restarts {restarts}, of them crashes {panics}", file=log, flush=True)
    assert (stuck, restarts, panics) == (0, 0, 0), f"{ROUNDS} rounds: {stuck} stuck, {restarts} restarts, {panics} of them crashes"
    lost = max(heap[:5]) - max(heap[-5:])
    assert lost < 4096, f"{lost} bytes of memory gone after {ROUNDS} rounds of dropped connections: {heap[:3]} .. {heap[-3:]}"
