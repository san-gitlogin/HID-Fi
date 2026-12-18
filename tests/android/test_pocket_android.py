"""HID-Fi Pocket for Android (android/, docs/DECISIONS.md D-40) in real emulators: Android 8 (API 26, the oldest it
supports) and Android 16 (API 36, the newest), each at a phone size and a small one.

Drives the installed app as a person would - through adb taps on what UI Automator says is on screen - and checks what
a person reads. The hand-off link is the one the Companion's setup page makes (pocket::android_link). The emulator
cannot see a board (no mDNS to the home network), which is exactly the "not on the board's WiFi" case: the app must
say so within seconds per board, never hang. A board that answers is proven on a real phone, not here.

Opt in: `python tests/run.py --tier android` (boots emulators: about 2 GB of memory each, one at a time).
"""
import os
import re
import subprocess
import time
import urllib.parse
import xml.etree.ElementTree as ET

import pytest

from support import paths

pytestmark = pytest.mark.android

SDK = os.environ.get("ANDROID_HOME") or "/Volumes/HIDFi-Build/Android/sdk"
ENV = dict(os.environ, ANDROID_HOME=SDK, ANDROID_SDK_ROOT=SDK,
           ANDROID_USER_HOME=str(os.path.dirname(SDK)) + "/user", ANDROID_AVD_HOME=str(os.path.dirname(SDK)) + "/avd")
ADB = f"{SDK}/platform-tools/adb"
PKG = "in.hidfi.pocket"
APIS = [26, 29, 33, 36]


def sh(*a, timeout=120, check=True):
    r = subprocess.run(list(a), capture_output=True, text=True, timeout=timeout, env=ENV)
    if check and r.returncode:
        raise AssertionError(f"{a[0]} failed: {r.stderr[-500:]}")
    return r.stdout


def adb(*a, **k):
    return sh(ADB, "-s", Device.serial, *a, **k)


class Device:
    serial = ""


def _avd(api):
    name = f"hidfi_api{api}"
    have = sh(f"{SDK}/emulator/emulator", "-list-avds")
    if name not in have.split():
        img = f"system-images;android-{api};google_apis;arm64-v8a"
        sh(f"{SDK}/cmdline-tools/latest/bin/avdmanager", "create", "avd", "-n", name, "-k", img, "-d", "pixel_5",
           "--force", timeout=300)
    return name


@pytest.fixture(scope="module")
def apk():
    r = subprocess.run([str(paths.REPO / "android" / "build.sh")], capture_output=True, text=True, timeout=600, env=ENV)
    assert r.returncode == 0, r.stdout[-800:] + r.stderr[-800:]
    return str(paths.REPO / "android" / "out" / "hidfi-pocket.apk")


@pytest.fixture(scope="module", params=APIS, ids=[f"android-api{a}" for a in APIS])
def device(request, apk):
    api = request.param
    if not os.path.isdir(f"{SDK}/system-images/android-{api}"):
        pytest.skip(f"no Android {api} image (sdkmanager \"system-images;android-{api};google_apis;arm64-v8a\")")
    name = _avd(api)
    port = 5580 + (api % 10) * 2
    Device.serial = f"emulator-{port}"
    emu = subprocess.Popen([f"{SDK}/emulator/emulator", "-avd", name, "-port", str(port), "-no-window", "-no-audio",
                            "-no-boot-anim", "-no-snapshot", "-gpu", "swiftshader_indirect", "-memory", "2048"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=ENV)
    try:
        end = time.time() + 300
        while time.time() < end:
            if sh(ADB, "-s", Device.serial, "shell", "getprop", "sys.boot_completed", check=False).strip() == "1":
                break
            time.sleep(3)
        else:
            pytest.fail(f"Android {api} did not boot in 5 minutes")
        _network_up(api)
        adb("shell", "settings", "put", "global", "window_animation_scale", "0")
        adb("shell", "settings", "put", "global", "transition_animation_scale", "0")
        adb("shell", "input", "keyevent", "82")          # unlock
        adb("install", "-r", "-g", apk, timeout=180)
        yield api
    finally:
        sh(ADB, "-s", Device.serial, "emu", "kill", check=False)
        try:
            emu.wait(60)
        except subprocess.TimeoutExpired:
            emu.kill()


def _network_up(api, timeout=90):
    """"Boot completed" is not "network up": Android 13's emulator said booted while it could reach nothing
    (2026-12-18). Wait until it opens a connection to this Mac (10.0.2.2), or fail saying so - a harness problem,
    never reported as the app's."""
    import socket
    srv = socket.socket()
    srv.bind(("127.0.0.1", 0))
    srv.listen(8)
    srv.settimeout(0.5)
    port = srv.getsockname()[1]
    stop = []

    def answer():          # accept and close at once: a connection that stays open makes nc wait forever
        while not stop:
            try:
                srv.accept()[0].close()
            except OSError:
                pass
    import threading
    threading.Thread(target=answer, daemon=True).start()
    try:
        end = time.time() + timeout
        while time.time() < end:
            out = sh(ADB, "-s", Device.serial, "shell", f"toybox nc -w 2 10.0.2.2 {port} </dev/null && echo up",
                     check=False)
            if "up" in out:
                return
            sh(ADB, "-s", Device.serial, "shell", "svc wifi enable; svc data enable", check=False)
            time.sleep(3)
        pytest.fail(f"Android {api}'s emulator never reached this Mac (10.0.2.2) - its network did not come up")
    finally:
        stop.append(1)
        srv.close()


@pytest.fixture
def fresh(device):
    adb("shell", "pm", "clear", PKG)
    adb("shell", "wm", "size", "reset")
    adb("shell", "wm", "density", "reset")
    return device


def screen():
    """What is on screen: [(text or description, (x1, y1, x2, y2))]."""
    adb("shell", "uiautomator", "dump", "/sdcard/ui.xml")
    xml = adb("shell", "cat", "/sdcard/ui.xml")
    out = []
    for n in ET.fromstring(xml[xml.index("<"):]).iter("node"):
        t = n.get("text") or n.get("content-desc") or ""
        b = list(map(int, re.findall(r"\d+", n.get("bounds", "[0,0][0,0]"))))
        if t:
            out.append((t, tuple(b)))
    return out


def wait_for(text, timeout=15):
    end = time.time() + timeout
    seen = []
    while time.time() < end:
        seen = screen()
        for t, b in seen:
            if text.lower() in t.lower():     # Android 8 draws dialog buttons in capitals
                return t, b
        time.sleep(0.7)
    raise AssertionError(f"never saw {text!r}; the screen showed: {[t for t, _ in seen][:25]}")


def tap(label, timeout=15):
    """Taps the control whose whole text is `label` (any case): "Add" is the button, never a title holding the word."""
    end = time.time() + timeout
    seen = []
    while time.time() < end:
        seen = screen()
        hits = [b for t, b in seen if t.strip().lower() == label.lower()]
        if hits:
            x1, y1, x2, y2 = hits[-1]            # the topmost layer (a dialog) is dumped last
            adb("shell", "input", "tap", str((x1 + x2) // 2), str((y1 + y2) // 2))
            time.sleep(0.6)
            return
        time.sleep(0.7)
    raise AssertionError(f"no control {label!r}; the screen showed: {[t for t, _ in seen][:25]}")


def launch(uri=None):
    if uri:
        adb("shell", "am", "start", "-W", "-a", "android.intent.action.VIEW", "-d", f"'{uri}'", PKG)
    else:
        adb("shell", "am", "start", "-W", "-n", f"{PKG}/.MainActivity")
    time.sleep(1)


def link(computer="Santhu’s MacBook", ai="Claude", boards=(("68EE8F4C39EC", "Desk"), ("DCB4D909F7C8", "Studio & <Lab>"))):
    """The hand-off the Companion's setup page makes (pocket::android_link), as hidfi://add."""
    q = [("v", "1"), ("c", computer)] + ([("ai", ai)] if ai else [])
    q += [("b", f"{m}|{label}|esp-hid-{m[6:].lower()}.local") for m, label in boards]
    return "hidfi://add?" + urllib.parse.urlencode(q, quote_via=urllib.parse.quote)


def test_with_no_boards_it_says_how_to_add_them(fresh):
    launch()
    wait_for("Add to your phone")
    wait_for("No boards yet")
    wait_for("Nothing here unlocks a board")


def test_the_companions_link_adds_the_boards_after_saying_what_it_adds(fresh):
    launch(link())
    wait_for("Add 2 boards from Santhu’s MacBook?")
    wait_for("Studio & <Lab>")                      # a name is text, shown as given
    wait_for("No PIN or password comes to this phone")
    tap("Add")
    wait_for("2 boards")
    wait_for("Desk")
    wait_for("esp-hid-4c39ec.local")
    wait_for("Ask Claude")


def test_a_board_the_phone_cannot_reach_says_so_in_seconds_and_never_hangs(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    t0 = time.time()
    wait_for("Not reachable - is this phone on the board's WiFi?", timeout=20)
    # 3 s to connect + 3 s to read at most, plus the screen dump itself.
    assert time.time() - t0 < 15


def test_the_same_link_again_updates_rather_than_doubling(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    wait_for("1 board")
    launch(link(boards=(("68EE8F4C39EC", "Desk now"),)))
    tap("Add")
    wait_for("Updated - already here")
    wait_for("Desk now")
    assert "2 boards" not in [t for t, _ in screen()], "the same board handed over again is not doubled"


@pytest.mark.parametrize("bad", [
    "hidfi://add?v=2&b=68EE8F4C39EC%7CDesk%7Cesp-hid-4c39ec.local",           # a version it does not know
    "hidfi://add?v=1&b=68EE8F4C39EC%7CDesk%7Cevil.example.com",               # an address that is not that board's
    "hidfi://add?v=1&b=XYZ%7CDesk%7Cesp-hid-4c39ec.local",                    # not a MAC
    "hidfi://add?v=1&b=68EE8F4C39EC%7CDesk",                                  # a part missing
    "hidfi://add?v=1",                                                        # no boards
])
def test_a_link_with_nothing_usable_adds_nothing_and_says_what_to_do(fresh, bad):
    launch(bad)
    wait_for("Nothing to add")
    wait_for("Add to your phone")
    tap("OK")
    wait_for("No boards yet")


def test_removing_a_board_asks_first_and_keep_keeps_it(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    tap("Remove")
    wait_for("Remove Desk?")
    wait_for("Only from this phone")
    tap("Keep")
    wait_for("1 board")
    tap("Remove")
    tap("Remove", timeout=5)          # the dialog's button
    wait_for("No boards yet")


def test_ask_needs_words_and_says_nothing_runs_until_run(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    tap("Ask Claude")
    wait_for("Nothing runs until you tap Run there")
    # The dialog's own "Ask" button (Android 8 draws dialog buttons in capitals).
    _, (x1, y1, x2, y2) = [s for s in screen() if s[0].lower() == "ask"][-1]
    adb("shell", "input", "tap", str((x1 + x2) // 2), str((y1 + y2) // 2))
    wait_for("Type or say what you want first")


@pytest.mark.parametrize("size", ["720x1280", "1080x2400"])
def test_everything_fits_across_a_small_and_a_tall_phone(fresh, size):
    adb("shell", "wm", "size", size)
    launch(link())
    tap("Add")
    wait_for("2 boards")
    w = int(size.split("x")[0])
    off = [(t, b) for t, b in screen() if b[2] > w or b[0] < 0]
    assert not off, f"past the screen's edge at {size}: {off}"
    shots = paths.TESTS / ".reports" / "android"
    shots.mkdir(parents=True, exist_ok=True)
    (shots / f"api{fresh}-{size}.png").write_bytes(
        subprocess.run([ADB, "-s", Device.serial, "exec-out", "screencap", "-p"], capture_output=True, env=ENV).stdout)
    h = int(size.split("x")[1])
    # Nothing under the status bar (Android 15+ draws apps edge to edge): the title starts below 24 dp.
    dens = int(re.findall(r"\d+", adb("shell", "wm", "density"))[-1])
    title = [b for t, b in screen() if t == "HID-Fi"]
    assert title and title[0][1] >= 24 * dens / 160, f"the title is under the status bar at {size}: {title}"
    for label in ("Open", "Remove"):
        hits = [b for t, b in screen() if t.lower() == label.lower()]
        # A button cut by the bottom edge is scrolled to, not small: measure those fully on screen.
        whole = [b for b in hits if b[3] < h - 150]
        assert whole, f"no whole {label} button on screen at {size}: {hits}"
        for (x1, y1, x2, y2) in whole:
            assert y2 - y1 >= 40, f"{label} is {y2 - y1} px tall at {size}: too small for a finger"


@pytest.fixture
def model_board():
    """The board model (companion/tests/model_board.py) on this Mac - the emulator reaches it at 10.0.2.2."""
    def start(mac):
        p = subprocess.Popen(["python3", str(paths.REPO / "companion" / "tests" / "model_board.py"), "4826"],
                             stdout=subprocess.PIPE, text=True, env=dict(os.environ, MAC=mac))
        port = int(p.stdout.readline().strip())
        procs.append(p)
        return port
    procs = []
    yield start
    for p in procs:
        p.terminate()
        p.wait(10)


def test_a_board_that_answers_by_its_address_shows_online_with_its_firmware_and_wifi(fresh, model_board):
    # Android before 12 cannot resolve esp-hid-xxxxxx.local: the address handed over with it is asked next.
    port = model_board("02:00:5E:10:00:0A")
    launch("hidfi://add?v=1&c=Lab%20Mac&b=" + urllib.parse.quote(f"02005E10000A|Lab|esp-hid-10000a.local|10.0.2.2:{port}"))
    tap("Add")
    t, _ = wait_for("Online", timeout=20)
    assert "WiFi" in t or "v" in t, t


def test_another_device_at_the_boards_address_is_never_shown_as_the_board(fresh, model_board):
    port = model_board("02:00:5E:10:00:0B")          # answers, but it is not this board
    launch("hidfi://add?v=1&b=" + urllib.parse.quote(f"02005E10000A|Lab|esp-hid-10000a.local|10.0.2.2:{port}"))
    tap("Add")
    wait_for("Another device answers at its address", timeout=20)
    assert not [t for t, _ in screen() if t.startswith("Online")]


def test_a_public_address_in_the_link_is_never_used(fresh, model_board):
    launch("hidfi://add?v=1&b=" + urllib.parse.quote("02005E10000A|Lab|esp-hid-10000a.local|8.8.8.8"))
    tap("Add")
    wait_for("Not reachable", timeout=20)


@pytest.fixture(scope="module")
def setup_server():
    """The Companion's own setup server (examples/pocket_serve.rs = pocket::serve), the emulator reaches it at
    10.0.2.2. Yields the page's path; stops when the test module ends."""
    r = subprocess.run(["cargo", "build", "-q", "-p", "hidfi-companion", "--example", "pocket_serve"],
                       cwd=paths.REPO / "companion", capture_output=True, text=True, timeout=1800)
    assert r.returncode == 0, r.stderr[-600:]
    exe = paths.REPO / "companion" / "target" / "debug" / "examples" / "pocket_serve"
    p = subprocess.Popen([str(exe), "Lab Mac", "Claude", "68EE8F4C39EC=Desk", "DCB4D909F7C8=Studio"],
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    line = p.stdout.readline()             # "/p/<code>/ on port N" once signed (a Mac signs in 5-8 s)
    m = re.match(r"(/p/[0-9a-f]{32}/) on port (\d+)", line)
    assert m, f"the setup server said {line!r}"
    yield f"http://10.0.2.2:{m.group(2)}{m.group(1)}"
    p.terminate()
    p.wait(10)


def test_from_the_companions_setup_page_in_chrome_to_the_boards_in_the_app(fresh, setup_server):
    """The whole Android hand-off: the code's page in the phone's browser, 'Add to the HID-Fi app', the app."""
    if "com.android.chrome" not in adb("shell", "pm", "list", "packages", "com.android.chrome"):
        pytest.skip(f"no Chrome in the Android {fresh} image")
    adb("shell", "pm", "clear", "com.android.chrome")
    adb("shell", 'echo "_ --disable-fre --no-default-browser-check --no-first-run" > /data/local/tmp/chrome-command-line')
    adb("shell", "am", "set-debug-app", "--persistent", "com.android.chrome")
    adb("shell", "am", "start", "-a", "android.intent.action.VIEW", "-d", setup_server, "com.android.chrome")
    # Chrome's own offers (notifications, on Android 13+) cover the page until answered: decline them as they come.
    end = time.time() + 40
    while time.time() < end:
        seen = [t.strip() for t, _ in screen()]
        if any("From Lab Mac" in t for t in seen):
            break
        if any(t.lower() == "no thanks" for t in seen):
            tap("No thanks")
        time.sleep(1)
    else:
        raise AssertionError(f"the setup page never showed; the screen showed: {seen[:20]}")
    tap("Add to the HID-Fi app", timeout=20)
    wait_for("Add 2 boards from Lab Mac?", timeout=20)
    tap("Add")
    wait_for("2 boards")
    wait_for("Studio")
