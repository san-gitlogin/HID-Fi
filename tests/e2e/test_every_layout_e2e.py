"""D-56 with nobody picking anything: every keyboard layout this Mac has, one after another - the installed HID-Fi Companion
reads it, tells the board, and the real board types every character it can. One test each. Needs the Companion running and
paired with the board. Takes the Mac's input source for the run and puts it back (--allow-input-source-switch).

    python3 tests/run.py run --tier e2e --port <COM> --allow-input-source-switch -k every_layout
"""
import json
import platform
import shutil
import statistics
import subprocess
import sys
import time

import pytest

from support import layouts, paths

pytestmark = [pytest.mark.e2e, pytest.mark.skipif(platform.system() != "Darwin", reason="switches macOS input sources")]


def every():
    """{input source: the characters it has a key for}, as the Companion's reader sees them (held against macOS itself in
    unit/test_keymap_mac.py)."""
    if platform.system() != "Darwin" or not shutil.which("cargo"):
        return {}
    r = subprocess.run(["cargo", "run", "-q", "-p", "hidfi-keys", "--example", "layout", "--", "all"], cwd=paths.REPO / "companion",
                       capture_output=True, text=True, timeout=600)
    out = {}
    for line in r.stdout.splitlines():
        id_, table = line.split("\t")
        out[id_] = [c for i, c in enumerate(layouts.CHARS) if table[3 * i:3 * i + 2] != "00"]
    return out


HAS = every() if "--allow-input-source-switch" in sys.argv else {}
TOOK = {}


@pytest.fixture(scope="module")
def companions(_board_holder, sink, request):
    """The board on "auto", as it comes; back to what it was afterwards."""
    if not request.config.getoption("--allow-input-source-switch"):
        pytest.skip("switches this Mac's keyboard - rerun with --allow-input-source-switch")
    board = _board_holder.get()
    use = board.cmd({"cmd": "kb_layout"}, "kb_layout")["use"]
    r = board.cmd({"cmd": "kb_layout", "use": "auto"}, "kb_layout")
    end = time.time() + 45                          # the Companion says it at its next heartbeat
    while r["layout_from"] == "none" and time.time() < end:
        time.sleep(1)
        r = board.cmd({"cmd": "kb_layout"}, "kb_layout")
    if r["layout_from"] == "none":
        board.cmd({"cmd": "kb_layout", "use": use}, "kb_layout")
        pytest.skip("no HID-Fi Companion of this version, paired with this board, runs here")
    yield board
    board.cmd({"cmd": "kb_layout", "use": use}, "kb_layout")
    if TOOK:
        t = sorted(TOOK.values())
        (paths.TESTS / ".reports" / "layouts_known_after.json").write_text(json.dumps(TOOK, indent=1), encoding="utf-8")
        print(f"\n{len(t)} layouts: known to the board after {statistics.median(t):.1f} s in the middle, {t[-1]:.1f} s at most")


def _table(board, before, within=8):
    """The board's layout once it is another one than `before`: (name, seconds)."""
    t0 = time.time()
    while time.time() - t0 < within:
        r = board.cmd({"cmd": "kb_layout"}, "kb_layout")
        if r["layout"] != before:
            return r["layout"], time.time() - t0
        time.sleep(.1)
    return before, None


@pytest.mark.parametrize("source", sorted(HAS), ids=lambda s: str(s).rsplit(".", 1)[-1])
def test_every_layout(companions, sink, drive, source):
    from support.macos import input_source, tis
    board = companions
    if source not in tis("list").split():
        try:
            tis("enable", source)
        except RuntimeError:
            pytest.skip("macOS switches this one on only as part of a typing helper")
        tis("disable", source)
    before = board.cmd({"cmd": "kb_layout"}, "kb_layout")["layout"]
    with input_source(source):
        name, took = _table(board, before)
        if took is not None:
            TOOK[source] = took
        else:
            time.sleep(1)                          # the same name as before (US and its like): give it the time anyway
        sink.set_mode("text")
        sink.clear()
        has = HAS[source]
        r = drive({"cmd": "type", "text": "".join(layouts.CHARS), "whole": True}, "typed")
        if len(has) < len(layouts.CHARS):               # it has no key for some: all or nothing, then what it has
            assert r.get("error") == "not_whole" and r["skipped"] == len(layouts.CHARS) - len(has), (name, r)
            if has:
                assert drive({"cmd": "type", "text": "".join(has), "whole": True}, "typed")["status"] == "ok"
        else:
            assert r["status"] == "ok", (name, r)
        if not has:
            return
        got, _ = sink.settle()
        assert got == "".join(has), f"the board knows it as {name!r}"


def test_switching_quickly_ends_at_the_last_one(companions, sink, drive):
    """Somebody pressing the globe key through their languages, then typing: the board has the last one, not one on the way
    (2026-12-26: on a busy Mac it was three behind)."""
    from support.macos import input_source, tis
    ways = [s for s in ("French", "Russian", "German", "Greek", "Turkish-QWERTY-PC", "Lao") if "com.apple.keylayout." + s in HAS]
    with input_source("com.apple.keylayout.Spanish-ISO"):
        had = tis("list").split()
        new = [s for s in ("com.apple.keylayout." + w for w in ways) if s not in had]
        try:
            for s in new:
                tis("enable", s)
            for _ in range(3):
                for w in ways:
                    tis("select", "com.apple.keylayout." + w)
                    time.sleep(.55)                # each long enough to be noticed on its own
            tis("select", "com.apple.keylayout.German")
            t0 = time.time()
            while companions.cmd({"cmd": "kb_layout"}, "kb_layout")["layout"] != "German" and time.time() - t0 < 4:
                time.sleep(.1)
            took = time.time() - t0
            sink.set_mode("text")
            sink.clear()
            drive({"cmd": "type", "text": "zy{[]}@", "whole": True}, "typed")
            got, _ = sink.settle()
            assert got == "zy{[]}@" and took < 3, (got, took)
        finally:
            tis("select", "com.apple.keylayout.Spanish-ISO")
            for s in new:
                tis("disable", s)
