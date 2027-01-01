"""Shared fixtures and the safety rules for every tier.

Hardware tiers are opt-in. A test whose prerequisites are missing is SKIPPED with
the reason, never silently passed. The board gets one serial session for the
whole run (opening the port reboots it), and whatever settings tests touch are
snapshotted first and restored at the end.
"""
import importlib.util
import json
import time
import os
import platform
import shutil
import sys
from pathlib import Path

import webbrowser

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))

from support import paths  # noqa: E402

# The original standalone scripts live at tests/test_*.py and run on import, so
# pytest must not collect them directly - the tier wrappers run them instead.
collect_ignore_glob = ["test_*.py", "_*.py", ".build/*", ".reports/*"]


def pytest_addoption(parser):
    g = parser.getgroup("hidfi")
    g.addoption("--board", action="store_true", help="run tests that talk to a board on its COM port")
    g.addoption("--e2e", action="store_true", help="also type/move/click on this computer, into the test page")
    g.addoption("--perf", action="store_true", help="run performance and soak tests")
    g.addoption("--port", default=None, help="COM port of the board (default: auto-detect)")
    g.addoption("--sink", default="local", choices=("local", "remote"),
                help="local: the test page opens on this computer; remote: open the printed URL on the computer the board's USB is plugged into")
    g.addoption("--allow-input-source-switch", action="store_true",
                help="macOS: let the Unicode tests add and select 'Unicode Hex Input', then restore")
    g.addoption("--update-golden", action="store_true", help="rewrite golden files from the current code (review the diff!)")
    g.addoption("--strict-deps", action="store_true", help="fail, instead of warn, when installed versions differ from tests/deps.json")
    g.addoption("--soak-minutes", type=float, default=2.0, help="duration of the perf soak test")
    g.addoption("--mini-port", default=os.environ.get("HIDFI_MINI_PORT"),
                help="USB port of a HID-Fi Mini with its test build (python3 mini/mini.py build --bench): the tests with real Minis")
    g.addoption("--second-mini-port", default=os.environ.get("HIDFI_SECOND_MINI_PORT"), help="another one, for updates over the air; it may be erased")
    g.addoption("--board-url", default=os.environ.get("HIDFI_BOARD_URL"),
                help="the board's WebSocket, e.g. ws://192.168.4.1:81 - this machine must be on the board's network (or set HIDFI_BOARD_URL)")
    g.addoption("--board-pin", default=os.environ.get("HIDFI_PIN"),
                help="access PIN, if one is set - prefer the HIDFI_PIN environment variable; it is never stored or printed")


# ---- what each tier needs ----------------------------------------------------------
def _have_android():
    """The SDK and emulators live on the SSD's APFS build volume (android/build.sh)."""
    home = os.environ.get("ANDROID_HOME") or "/Volumes/HIDFi-Build/Android/sdk"
    if not (Path(home) / "emulator" / "emulator").exists():
        return "no Android SDK with an emulator (. /Volumes/HIDFi-Build/Android/env.sh; see android/build.sh)"
    return None


def _have_playwright():
    if importlib.util.find_spec("playwright") is None:
        return "playwright not installed (pip install -r tests/requirements.txt && python -m playwright install chromium)"
    return None


def _have_cli():
    return None if shutil.which("arduino-cli") else "arduino-cli not on PATH (see docs/FLASHING.md)"


def _have_cxx():
    return None if (shutil.which("clang++") or shutil.which("g++")) else "no C++ compiler (install Xcode CLT, build-essential, or MinGW)"


TIER_ORDER = ("android", "perf", "linux", "e2e", "board", "hostsim", "build", "ui", "unit", "static", "manual")


# tryfirst: pytest-xdist turns the xdist_group marker into the item's group in its
# own collection hook, so the marker has to be on the item before that runs -
# otherwise the compile tiers spread across workers and race on tests/.build.
@pytest.hookimpl(tryfirst=True)
def pytest_collection_modifyitems(config, items):
    reasons = {
        "ui": _have_playwright(),
        "build": _have_cli(),
        "unit": _have_cxx(),
        "android": _have_android(),
    }
    # A test with no tier is never selected by run.py (it runs `-m <tiers>`):
    # unit/test_companion.py's 36 pairing tests and unit/test_host_detect.py
    # sat outside every run that way until v4.0.2. Refuse, loudly.
    untiered = sorted({i.nodeid.split("::")[0] for i in items
                       if not {m.name for m in i.iter_markers()} & set(TIER_ORDER)})
    if untiered:
        raise pytest.UsageError("tests with no tier marker (add pytestmark = pytest.mark.<tier>): " + ", ".join(untiered))
    for item in items:
        # Real markers only - item.keywords also holds parameter ids, so a test
        # parametrized with "linux" would be mistaken for a Linux-only test.
        kw = {m.name for m in item.iter_markers()}
        # Carried on every report, so run.py's summary knows the tier even when
        # the test ran on a pytest-xdist worker.
        item.user_properties.append(("tier", next((t for t in TIER_ORDER if t in kw), "other")))
        # Tiers that compile share tests/.build: under pytest-xdist they stay on
        # one worker, in order, while everything else spreads out.
        if kw & {"build", "unit", "hostsim"}:
            item.add_marker(pytest.mark.xdist_group("compile"))
        if "manual" in kw:
            item.add_marker(pytest.mark.skip(reason="manual: needs a person or a real secret - see docs/TESTING.md"))
            continue
        if "linux" in kw and platform.system() != "Linux":
            item.add_marker(pytest.mark.skip(reason="Linux-only (evdev) - run on a Linux machine with the board's USB plugged in"))
            continue
        for tier, why in reasons.items():
            if tier in kw and why:
                item.add_marker(pytest.mark.skip(reason=why))
        if "e2e" in kw and not config.getoption("--e2e"):
            item.add_marker(pytest.mark.skip(reason="types/moves on this computer - opt in with --e2e"))
        elif ("board" in kw or "e2e" in kw or "linux" in kw) and not (config.getoption("--board") or config.getoption("--e2e")):
            item.add_marker(pytest.mark.skip(reason="needs a board on COM - opt in with --board"))
        if "perf" in kw and not config.getoption("--perf"):
            item.add_marker(pytest.mark.skip(reason="performance test - opt in with --perf"))


# ---- the board ----------------------------------------------------------------------
class _BoardHolder:
    """Lazily opened, explicitly releasable, so legacy scripts can have the port."""
    def __init__(self, port):
        self.port, self.board, self.snap = port, None, None

    def get(self):
        from support.board import Board
        if self.board is None:
            self.board = Board(self.port).open()
            if self.snap is None:
                self.snap = self.board.snapshot()
        return self.board

    def release(self):
        if self.board is not None:
            self.board.close()
            self.board = None


@pytest.fixture(scope="session")
def board_port(request):
    from support.board import find_ports
    port = request.config.getoption("--port")
    if port:
        return port
    ports = find_ports()
    if not ports:
        pytest.skip("no board found on any COM port (CH343/CH340) - plug in the COM cable, or pass --port")
    if len(ports) > 1:
        pytest.skip(f"several boards found {ports} - pass --port")
    return ports[0]


@pytest.fixture(scope="session")
def _board_holder(board_port):
    h = _BoardHolder(board_port)
    if not os.environ.get("HIDFI_KEEP_FIRMWARE"):
        from support import this_firmware
        this_firmware.ensure(h)
    yield h
    # Put back whatever the run changed, and say so.
    if h.snap is not None:
        b = h.get()
        drift = b.restore(h.snap)
        final = b.snapshot()
        h.release()
        paths.REPORTS.mkdir(parents=True, exist_ok=True)
        # Hashes, never contents: a macro can hold a person's data (it did - an
        # identity number), and this file and the failure message are read by people.
        (paths.REPORTS / "board_restore.json").write_text(
            json.dumps({"restored": drift, "final": _redacted(final)}, indent=1), encoding="utf-8")
        if final != h.snap:
            pytest.fail(f"board not left as found: before {_redacted(h.snap)} after {_redacted(final)}", pytrace=False)


def _redacted(snap):
    """A board snapshot fit to print: each macro's name and steps become a short hash."""
    import hashlib
    out = dict(snap)
    out["macros"] = {slot: hashlib.sha256(json.dumps(v, sort_keys=True).encode()).hexdigest()[:12]
                     for slot, v in (snap.get("macros") or {}).items()}
    nets = snap.get("saved_networks") or []
    out["saved_networks"] = f"{len(nets)} saved, {hashlib.sha256(json.dumps(nets).encode()).hexdigest()[:12]}"
    if snap.get("preferred_network"):
        out["preferred_network"] = hashlib.sha256(snap["preferred_network"].encode()).hexdigest()[:12]
    return out


def _this_computers_address():
    """The address this computer uses on its network now (a UDP connect sends nothing)."""
    import socket
    k = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        k.connect(("192.0.2.1", 9))                 # TEST-NET-1: never reached, only routed
        return k.getsockname()[0]
    except OSError:
        return None
    finally:
        k.close()


@pytest.fixture(autouse=True)
def _this_computer_stays_on_its_network(request):
    """A hardware test whose computer changed network meanwhile measured the change, not
    the board: on 2026-11-24 macOS moved this Mac from the extender to the board's own
    access point and on to the main router in 90 s, mid-run - an update test read 390 ms
    of input lag, another lost the board, and both looked like firmware bugs. Watched
    every second; any change makes the test an error that says so."""
    import threading
    if not any(k in request.node.keywords for k in ("board", "e2e", "perf", "linux")):
        yield
        return
    seen, stop = [_this_computers_address()], threading.Event()

    def watch():
        while not stop.wait(1):
            a = _this_computers_address()
            if a != seen[-1]:
                seen.append(a)
    t = threading.Thread(target=watch, daemon=True)
    t.start()
    yield
    stop.set()
    t.join(3)
    if len(seen) > 1:
        pytest.fail(f"this computer changed network during the test ({' -> '.join(str(a) for a in seen)}): "
                    "the result says nothing about the board - keep it on one network (macOS: turn off "
                    "Auto-Join for the board's own WiFi) and run it again", pytrace=False)


@pytest.fixture(autouse=True)
def _the_board_does_not_crash(request):
    """No test passes over a crash, whatever it was looking at. (A test that makes the board crash on purpose says so:
    pytest.mark.crashes_on_purpose.)"""
    if not any(k in request.node.keywords for k in ("board", "e2e", "perf", "linux")):
        yield
        return
    from support.board import Board
    before = len(Board.crashes)
    yield
    new = Board.crashes[before:]
    if new and "crashes_on_purpose" not in request.node.keywords:
        pytest.fail(f"the board crashed during this test: {new[:6]} - run again with HIDFI_SERIAL_LOG=<file> for the backtrace",
                    pytrace=False)


# D-17: the owner's router is never stressed by tests. Rehearsals move the board in its
# logic only (zero real joins - checked); every other real join is rationed.
ROUTER_JOINS_PER_10_MIN = 10
_router_joins = []          # times of real joins this session (board's radio_joins, restarts included)


def _radio(board):
    st = board.status()
    return st.get("radio_joins"), st.get("radio_drops"), st.get("uptime_sec", 0)


@pytest.fixture(autouse=True)
def _the_router_is_spared(request):
    if "board" not in request.fixturenames or not any(k in request.node.keywords for k in ("board", "e2e", "perf")):
        yield
        return
    b = request.getfixturevalue("board")
    j0, d0, up0 = _radio(b)
    if j0 is None:                              # firmware before D-17: nothing to read
        yield
        return
    now = time.time()
    _router_joins[:] = [t for t in _router_joins if now - t < 600]
    if len(_router_joins) >= ROUTER_JOINS_PER_10_MIN:
        wait = 600 - (now - _router_joins[0]) + 1
        print(f"\n  pausing {wait:.0f} s: {len(_router_joins)} real joins of the router in 10 minutes (D-17 budget)")
        time.sleep(wait)
    yield
    try:
        j1, d1, up1 = _radio(b)
    except Exception:
        return
    restarted = (up1 or 0) < up0
    joins = j1 if restarted else j1 - j0                  # restarted: everything since the boot
    drops = d1 if restarted else d1 - d0
    _router_joins.extend([time.time()] * max(0, joins))
    # A restart joins once at boot (the radio starts off): that one is the restart's, not the
    # rehearsal's. Anything beyond it is.
    if "rehearsal" in request.node.keywords and (joins - (1 if restarted else 0) > 0 or drops):
        pytest.fail(f"a rehearsal touched the real router: {joins} real join(s), {drops} real disconnect(s) - "
                    "it must move the board in its logic only (D-17)", pytrace=False)


@pytest.fixture
def board(_board_holder):
    """The shared serial session. Opens (one reboot) on first use."""
    return _board_holder.get()


@pytest.fixture
def board_released(_board_holder):
    """For legacy scripts that open the port themselves."""
    _board_holder.release()
    return _board_holder.port


# ---- golden files ---------------------------------------------------------------------
@pytest.fixture
def golden(request):
    """golden(name, data): compare with tests/golden/<name>.json, or rewrite it under --update-golden."""
    update = request.config.getoption("--update-golden")

    def _check(name, data):
        f = paths.GOLDEN / f"{name}.json"
        text = json.dumps(data, indent=1, ensure_ascii=False, sort_keys=True) + "\n"
        if update or not f.exists():
            paths.GOLDEN.mkdir(parents=True, exist_ok=True)
            f.write_text(text, encoding="utf-8")
            if not update:
                pytest.skip(f"created golden file {f.name} - commit it; it is the reference from now on")
            return
        want = json.loads(f.read_text(encoding="utf-8"))
        if want != data:
            raise AssertionError(_golden_diff(name, want, data))

    return _check


def _golden_diff(name, want, got):
    lines = [f"output differs from tests/golden/{name}.json. If the change is intended, rerun with "
             f"--update-golden and commit the diff; otherwise this is a regression."]
    if isinstance(want, dict) and isinstance(got, dict):
        for k in sorted(set(want) | set(got)):
            if want.get(k) != got.get(k):
                lines.append(f"  {k}:\n    golden {json.dumps(want.get(k), ensure_ascii=False)[:300]}\n    now    {json.dumps(got.get(k), ensure_ascii=False)[:300]}")
                if len(lines) > 12:
                    lines.append("  ...")
                    break
    return "\n".join(lines)


@pytest.fixture(scope="session")
def perf(request):
    from support.perf import Perf
    p = Perf(update=request.config.getoption("--update-golden"))
    yield p
    p.save()


# ---- the end-to-end test page (shared by e2e and perf) ---------------------------------
def _os_from_page(info):
    p = (info.get("platform") or "") + " " + (info.get("ua") or "")
    if "Mac" in p:
        return "mac"
    if "Win" in p:
        return "windows"
    if "Linux" in p or "X11" in p:
        return "linux"
    return "unknown"


@pytest.fixture(scope="session")
def sink(request, _board_holder):
    from support.sink import Sink
    remote = request.config.getoption("--sink") == "remote"
    board = _board_holder.get()
    st = board.wait_host()
    # HIDFI_SINK_PORT fixes the port, so the address can be given to the person at
    # the other computer before the run starts.
    s = Sink(port=int(os.environ.get("HIDFI_SINK_PORT") or 0), bind="0.0.0.0" if remote else "127.0.0.1")
    url = s.url(remote=remote)
    s.auto = None
    tw = request.config.get_terminal_writer()
    tw.line("")
    # On this Mac the harness opens and starts the page itself and proves the focus
    # before every command (support/sink_auto.py) - nobody has to click anything.
    if not remote and sys.platform == "darwin" and not os.environ.get("HIDFI_E2E_MANUAL"):
        from support.sink_auto import AutoPage
        tw.line(f"  Opening the test page by itself ({url}); keep hands off the keyboard and mouse.", yellow=True)
        try:
            s.auto = AutoPage(url, s)
        except RuntimeError as e:
            s.close()
            pytest.fail(f"the end-to-end page could not be opened by itself: {e}", pytrace=False)
        # The board clicks the page - only once macOS shows it in front and its window
        # topmost under the cursor - which starts it with a real user gesture.
        if not s.auto.aim():
            s.auto.close()
            s.close()
            pytest.fail("the test page's window was not in front under the cursor - nothing was clicked", pytrace=False)
        board.cmd({"cmd": "mouse_click", "button": "left", "count": 1}, None, timeout=10)
        if not s.wait_ready(timeout=20) or not s.auto.in_front():
            why = "the page never reported focus" if not s.info()["focused"] else "macOS does not show the test browser in front"
            s.auto.close()
            s.close()
            pytest.fail(f"the end-to-end page could not take the keyboard focus: {why}", pytrace=False)
        _canary(board, s)
        s.host_os = {"Darwin": "mac", "Windows": "windows", "Linux": "linux"}.get(platform.system(), "unknown")
        s.board_view = st
        yield s
        s.auto.close()
        s.close()
        return
    tw.line("=" * 72, yellow=True)
    if remote:
        tw.line(f"  Open {url} in a browser ON THE COMPUTER THE BOARD'S USB IS PLUGGED INTO,", yellow=True)
    else:
        tw.line(f"  Opening {url} in your browser.", yellow=True)
        webbrowser.open(url)
    tw.line("  Click Start, then leave that window in front. Do not touch the keyboard", yellow=True)
    tw.line("  or mouse until the run finishes - the board types and moves into that page.", yellow=True)
    tw.line("=" * 72, yellow=True)
    if not s.wait_ready(timeout=240):
        s.close()
        pytest.skip("the test page was not started within 4 minutes (open it and click Start)")
    s.host_os = _os_from_page(s.info()) if remote else \
        {"Darwin": "mac", "Windows": "windows", "Linux": "linux"}.get(platform.system(), "unknown")
    s.board_view = st
    yield s
    s.close()


CANARY = "hidfi canary 7Qx"


def _canary(board, s):
    """The whole path - board, USB, the OS, the page - proven once before any test: a
    known string typed must arrive exactly. A run that saw nothing never passes."""
    s.set_mode("text")
    s.clear()
    s.assert_focused()
    board.cmd({"cmd": "type", "text": CANARY}, "typed", timeout=30)
    got, _ = s.settle(quiet=0.6, timeout=15)
    s.clear()
    if got != CANARY:
        s.auto.close()
        s.close()
        pytest.fail(f"the canary did not arrive as typed (got {got!r}): the board's keyboard does not reach "
                    "this page - is its USB port (not COM) plugged into this computer?", pytrace=False)


@pytest.fixture
def host(sink):
    return sink.host_os


@pytest.fixture
def drive(board, sink):
    """drive(cmd, want=None): send one command, but only while the page has focus."""
    def _drive(obj, want=None, timeout=60):
        sink.assert_focused()          # the page focused AND (opened by the harness) the browser in front
        return board.cmd(obj, want, timeout=timeout)
    return _drive


@pytest.fixture(scope="session")
def host_os_name():
    return {"Darwin": "mac", "Windows": "windows", "Linux": "linux"}.get(platform.system(), "unknown")


# ---- the dashboard coverage contract ------------------------------------------------------
# Every BDD scenario records which controls it touched and which dashboard
# functions ran (tests/ui/bdd/conftest.py writes one file per process). When the
# whole BDD suite ran, they are merged here - on the xdist controller too - and
# checked against tests/golden. A control nobody touches, or a new function that
# never runs, fails the session. See docs/TESTING.md#the-dashboard-coverage-contract.
def pytest_sessionstart(session):
    if not hasattr(session.config, "workerinput"):
        from support import responsive, ui_contract, window_contract
        ui_contract.reset()
        responsive.reset()
        window_contract.reset()
        _speech_model()


def _speech_model():
    """Every test that builds the Companion needs it (38 MB, once). Without the network they say so themselves."""
    sys.path.insert(0, str(paths.REPO / "tools"))
    import speech
    try:
        speech.fetch()
    except (SystemExit, OSError) as e:
        print(f"the speech model is not here: {e}", file=sys.stderr)


def pytest_runtest_logreport(report):
    f = report.nodeid.split("::")[0].replace("\\", "/")
    if report.when == "call" and "ui/bdd/test_" in f:
        _bdd_ran.add(f.rsplit("/", 1)[-1])
    if report.when == "call" and "ui/companion/test_" in f:
        _window_ran.add(f.rsplit("/", 1)[-1])


_bdd_ran = set()
_window_ran = set()


def pytest_sessionfinish(session, exitstatus):
    if hasattr(session.config, "workerinput"):
        return
    from support import responsive, ui_contract, window_contract
    tr = session.config.pluginmanager.get_plugin("terminalreporter")
    for verdict in (ui_contract.check(session.config, _bdd_ran), responsive.finish(session.config),
                    window_contract.check(session.config, _window_ran)):
        if verdict is None:
            continue
        for line in verdict["lines"]:
            tr.write_line(line) if tr else print(line)
        if verdict["failed"] and session.exitstatus == 0:
            session.exitstatus = pytest.ExitCode.TESTS_FAILED
