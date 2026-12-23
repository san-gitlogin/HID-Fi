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

# alone: beside the parallel dashboard tests the emulator went offline and 91 tests failed (2026-12-23); alone, none.
pytestmark = [pytest.mark.android, pytest.mark.alone]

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
    adb("shell", "settings", "put", "system", "font_scale", "1.0")
    return device


def screen():
    """What is on screen: [(text or description, (x1, y1, x2, y2))]."""
    adb("shell", "uiautomator", "dump", "/sdcard/ui.xml")
    xml = adb("shell", "cat", "/sdcard/ui.xml")
    out = []
    for n in ET.fromstring(xml[xml.index("<"):]).iter("node"):
        # A button's icon travels in its label (an image span on U+2060): read what a person reads.
        t = (n.get("text") or n.get("content-desc") or "").replace("\u2060", "").replace("\ufffc", "").strip()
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
    wait_for("Add your boards")
    wait_for("Add to your phone")
    wait_for("Each dashboard still asks for its PIN")


def test_the_companions_link_adds_the_boards_after_saying_what_it_adds(fresh):
    launch(link())
    wait_for("Add 2 boards from Santhu’s MacBook?")
    wait_for("Studio & <Lab>")                      # a name is text, shown as given
    wait_for("No PIN or password comes to this phone")
    tap("Add")
    wait_for("2 boards")
    wait_for("Desk")
    wait_for("More for Desk")                       # the address is behind the card's menu (Copy address)
    wait_for("Ask Claude")


def test_a_board_the_phone_cannot_reach_says_so_in_seconds_and_never_hangs(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    t0 = time.time()
    wait_for("Not reachable", timeout=20)
    wait_for("Is this phone on the board's WiFi?")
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
    wait_for("Add your boards")


def test_removing_a_board_asks_first_and_keep_keeps_it(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    assert not [t for t, _ in screen() if t.lower() == "remove"], "Remove is behind the card's menu, not beside Open"
    tap("More for Desk")
    tap("Remove from this phone")
    wait_for("Remove Desk?")
    wait_for("Only from this phone")
    tap("Keep")
    wait_for("1 board")
    tap("More for Desk")
    tap("Remove from this phone")
    tap("Remove", timeout=5)          # the dialog's button
    wait_for("Desk removed from this phone")
    wait_for("Add your boards")


def test_ask_needs_words_and_says_nothing_runs_until_run(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    tap("Ask Claude")
    wait_for("Nothing runs until you tap Run there")
    # The dialog's own "Ask" button (Android 8 draws dialog buttons in capitals).
    _, (x1, y1, x2, y2) = [s for s in screen() if s[0].lower() == "ask"][-1]
    adb("shell", "input", "tap", str((x1 + x2) // 2), str((y1 + y2) // 2))
    wait_for("Type or say what you want first")


# Phone widths people have: the emulator's own (Pixel 5, 393 dp), 360 dp and 320 dp (the smallest current phones),
# and 393 dp with text at 130 % (Settings, Font size) - each with the look approved below.
LOOKS = {"393dp": (None, None, 1.0), "360dp": ("720x1280", 320, 1.0), "320dp": ("480x854", 240, 1.0),
         "large-text": (None, None, 1.3)}
GOLDEN = paths.TESTS / "golden" / "android"


def _approved(img_png, name):
    """The screen against its approved look (tests/golden/android): the reviewed design, held. Status bar and gesture
    bar left out (a clock). A new or changed look fails until a person looks at it and sets HIDFI_APPROVE=1."""
    import io
    from PIL import Image, ImageChops, ImageStat
    img = Image.open(io.BytesIO(img_png)).convert("L")
    w, h = img.size
    body = img.crop((0, int(h * 0.06), w, int(h * 0.94))).resize((w // 4, int(h * 0.88) // 4))
    GOLDEN.mkdir(parents=True, exist_ok=True)
    gold = GOLDEN / f"{name}.png"
    if os.environ.get("HIDFI_APPROVE") == "1" or not gold.exists():
        body.save(gold)
        if os.environ.get("HIDFI_APPROVE") != "1":
            pytest.fail(f"no approved look for {name} yet: look at {gold}, then commit it (or HIDFI_APPROVE=1)")
        return
    want = Image.open(gold).convert("L")
    assert want.size == body.size, f"{name}: the screen's shape changed {want.size} -> {body.size}"
    diff = ImageStat.Stat(ImageChops.difference(want, body)).mean[0]
    assert diff < 2.5, (f"{name} looks different from its approved look (mean change {diff:.1f}/255) - if this is a "
                        f"design change, review it and approve with HIDFI_APPROVE=1")


@pytest.mark.parametrize("look", list(LOOKS))
def test_the_look_holds_at_every_width_and_text_size(fresh, look):
    size, dens, scale = LOOKS[look]
    if size:
        adb("shell", "wm", "size", size)
        adb("shell", "wm", "density", str(dens))
    adb("shell", "settings", "put", "system", "font_scale", str(scale))
    try:
        launch(link())
        # A tap during the re-layout after a size change can miss: tap until the dialog is gone, then read the page.
        wait_for("Not now", timeout=20)             # the dialog is up before it is answered
        end = time.time() + 20
        while time.time() < end and any(t == "Not now" for t, _ in screen()):
            tap("Add")
        wait_for("2 boards \u00b7")
        end = time.time() + 20                    # both checked, the snackbar gone: a still picture
        while time.time() < end and sum(t == "Not reachable" for t, _ in screen()) < 2:
            time.sleep(1)
        time.sleep(7)
        seen = screen()
        w = int((size or adb("shell", "wm", "size").split()[-1]).split("x")[0])
        off = [(t, b) for t, b in seen if b[2] > w or b[0] < 0]
        assert not off, f"past the screen's edge ({look}): {off}"
        # One filled primary per card; buttons in a row the same height and at least 48 dp; nothing destructive on the face.
        assert not [t for t, _ in seen if t.lower() == "remove"]
        d = int(re.findall(r"\d+", adb("shell", "wm", "density"))[-1])
        opens = [b for t, b in seen if t == "Open"]
        asks = [b for t, b in seen if t == "Ask Claude"]
        assert opens and asks, f"no Open / Ask Claude ({look}): {[t for t, _ in seen]}"
        for (x1, y1, x2, y2) in opens + asks:
            if y2 < int(adb("shell", "wm", "size").split()[-1].split("x")[1]) - 200:
                assert y2 - y1 >= 48 * d / 160 - 2, f"a {y2 - y1} px button ({look}): under 48 dp"
        # Side margins: nothing in the page touches the screen's edges (at least 12 dp each side).
        edge = [(t, b) for t, b in seen if t not in ("", ) and (b[0] < 12 * d / 160 or b[2] > w - 12 * d / 160)
                and t not in ("Not now",)]
        assert not edge, f"against the screen's edge ({look}): {edge[:4]}"
        title = [b for t, b in seen if t == "HID-Fi"]
        assert title and title[0][1] >= 24 * d / 160, f"the title is under the status bar ({look}): {title}"
        png = subprocess.run([ADB, "-s", Device.serial, "exec-out", "screencap", "-p"], capture_output=True, env=ENV).stdout
        shots = paths.TESTS / ".reports" / "android"
        shots.mkdir(parents=True, exist_ok=True)
        (shots / f"api{fresh}-{look}.png").write_bytes(png)
        _approved(png, f"api{fresh}-{look}")
    finally:
        adb("shell", "settings", "put", "system", "font_scale", "1.0")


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

    def stop():
        while procs:
            p = procs.pop()
            p.terminate()
            p.wait(10)
    start.stop = stop
    yield start
    stop()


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


@pytest.fixture
def setup_server():
    """The Companion's own setup server (examples/pocket_serve.rs = pocket::serve), the emulator reaches it at
    10.0.2.2. One per test: a code works for 10 minutes and then the server stops, as it should - a whole run across
    four Android versions takes longer than that."""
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


def test_turning_the_phone_while_asking_to_add_keeps_the_question(fresh):
    """A rotation or text-size change recreates the page: the boards must still be offered (found 2026-12-18)."""
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    wait_for("Add 1 board")
    adb("shell", "settings", "put", "system", "font_scale", "1.15")     # a configuration change, as a rotation is
    try:
        wait_for("Add 1 board", timeout=15)
        tap("Add")
        wait_for("1 board ·")
    finally:
        adb("shell", "settings", "put", "system", "font_scale", "1.0")


# ---- the Home Screen: the widget and the long-press shortcuts, as a person meets them --------------------------------

def _size():
    return tuple(map(int, adb("shell", "wm", "size").split()[-1].split("x")))


def _home():
    adb("shell", "input", "keyevent", "3")
    time.sleep(1.5)


def _middle(b):
    return str((b[0] + b[2]) // 2), str((b[1] + b[3]) // 2)


def _placed():
    """How many HID-Fi widgets a Home Screen holds, as Android itself counts them."""
    dump = adb("shell", "dumpsys", "appwidget")
    live = dump.split("Hosts:")[0].split("Widgets:")[-1]
    return len(re.findall(r"provider=.*?BoardWidget", live))


def _opened():
    """The web addresses Android was asked to open, from its own log."""
    return [ln for ln in adb("logcat", "-d", "-s", "ActivityManager:I", "ActivityTaskManager:I").splitlines()
            if "START" in ln and "android.intent.action.VIEW" in ln and "http://" in ln]


def _add_widget(api):
    """From the Home Screen's own widget list, dragged onto the page. Android 12 and later list the apps, and one opens
    to its widgets with the name under the picture; before that it is one long list with the picture under the name."""
    old = api < 31
    w, h = _size()
    _home()
    adb("shell", "input", "swipe", str(w // 2), str(h // 2), str(w // 2), str(h // 2), "1200")
    tap("Widgets", timeout=10)
    end = time.time() + 60
    while time.time() < end:
        seen = screen()
        names = [b for t, b in seen if "hid-fi boards" in t.lower() and h * 0.1 < b[1] < h * (0.7 if old else 1)]
        if names:
            y = int(_middle(names[0])[1]) + int(h * (0.08 if old else -0.04))
            x = names[0][0] + w // 8 if old else int(_middle(names[0])[0])
            adb("shell", "input", "draganddrop", str(x), str(max(y, 0)), str(w // 2), str(int(h * 0.4)), "2500")
            time.sleep(2)
            return
        ours = [b for t, b in seen if t.lower().startswith("hid-fi")]
        if ours and not old:
            adb("shell", "input", "tap", *_middle(ours[0]))
            time.sleep(1.5)
            continue
        adb("shell", "input", "swipe", str(w // 2), str(int(h * 0.75)), str(w // 2), str(int(h * 0.45)), "600")
        time.sleep(0.8)
    raise AssertionError(f"HID-Fi is not in the widget list: {[t for t, _ in screen()][:25]}")


def test_the_widget_from_the_widget_list_to_a_tap(fresh, model_board):
    """Added from the launcher's list, it shows each board and its state, Refresh checks them now, and a removed
    board leaves it. Until 2026-12-23 this was only ever checked by hand."""
    port = model_board("02:00:5E:10:00:0A")
    launch("hidfi://add?v=1&c=Lab%20Mac&b=" + urllib.parse.quote(f"02005E10000A|Lab|esp-hid-10000a.local|10.0.2.2:{port}")
           + "&b=" + urllib.parse.quote("68EE8F4C39EC|Desk|esp-hid-4c39ec.local"))
    tap("Add")
    wait_for("2 boards")
    wait_for("Online", timeout=20)
    if not _placed():
        _add_widget(fresh)
    assert _placed() == 1, "the widget was not placed"
    _home()
    wait_for("Lab", timeout=15)
    wait_for("Online", timeout=30)
    wait_for("Desk")
    wait_for("Not reachable", timeout=30)
    png = subprocess.run([ADB, "-s", Device.serial, "exec-out", "screencap", "-p"], capture_output=True, env=ENV).stdout
    shots = paths.TESTS / ".reports" / "android"
    shots.mkdir(parents=True, exist_ok=True)
    (shots / f"api{fresh}-widget.png").write_bytes(png)
    w, h = _size()
    off = [(t, b) for t, b in screen() if b[0] < 0 or b[2] > w]
    assert not off, f"past the screen's edge: {off}"
    # A row opens that board's own dashboard (the browser is asked for its address), not the app.
    before = set(_opened())          # not cleared: Android 8 sometimes refuses to clear its log
    label = [b for t, b in screen() if t.startswith("Lab")][0]
    adb("shell", "input", "tap", *_middle(label))
    end = time.time() + 15
    while time.time() < end:
        started = [ln for ln in _opened() if ln not in before]
        if started:
            break
        time.sleep(1)
    assert started, "tapping the board's row opened nothing"
    assert PKG + "/" not in started[0], started[0]
    _home()


def test_the_widget_refresh_notices_a_board_that_went_away(fresh, model_board):
    port = model_board("02:00:5E:10:00:0A")
    launch("hidfi://add?v=1&b=" + urllib.parse.quote(f"02005E10000A|Lab|esp-hid-10000a.local|10.0.2.2:{port}"))
    tap("Add")
    wait_for("Online", timeout=20)
    if not _placed():
        _add_widget(fresh)
    _home()
    wait_for("Online", timeout=30)
    model_board.stop()
    tap("Check every board now")
    wait_for("Not reachable", timeout=30)


def test_with_its_boards_gone_the_widget_says_what_to_do(fresh):
    launch(link(boards=(("68EE8F4C39EC", "Desk"),)))
    tap("Add")
    wait_for("1 board")
    if not _placed():
        _add_widget(fresh)
    launch()
    tap("More for Desk")
    tap("Remove from this phone")
    tap("Remove", timeout=5)
    wait_for("Add your boards")
    _home()
    wait_for("No boards yet", timeout=20)


def test_long_press_on_the_icon_offers_each_board(fresh):
    launch(link())
    tap("Add")
    wait_for("2 boards")
    dump = adb("shell", "dumpsys", "shortcut", PKG)
    ours = [s for s in dump.split("ShortcutInfo {")[1:] if "intent" in s.lower()]
    assert len(ours) >= 2, dump[-600:]
    for host in ("esp-hid-4c39ec.local", "esp-hid-09f7c8.local"):
        assert any(host in s for s in ours), f"no shortcut opens {host}"


@pytest.mark.parametrize("boards", [1, 2])
def test_the_quick_settings_tile_opens_the_board_or_the_list(fresh, boards):
    """One board: straight to its dashboard. More: the app, to choose."""
    every = (("68EE8F4C39EC", "Desk"), ("DCB4D909F7C8", "Studio"))
    launch(link(boards=every[:boards]))
    tap("Add")
    wait_for(f"{boards} board")
    tile = f"{PKG}/{PKG}.BoardTile"
    adb("shell", "cmd", "statusbar", "add-tile", tile)
    try:
        _home()
        before = set(_opened())
        adb("shell", "cmd", "statusbar", "expand-settings")
        time.sleep(3)
        adb("shell", "cmd", "statusbar", "click-tile", tile)
        if boards == 2:
            wait_for("2 boards", timeout=20)
            wait_for("Studio")
            assert not set(_opened()) - before, "with two boards the tile must not pick one"
            return
        end = time.time() + 20
        while time.time() < end and not set(_opened()) - before:
            time.sleep(1)
        assert set(_opened()) - before, "the tile opened nothing"
    finally:
        adb("shell", "cmd", "statusbar", "collapse", check=False)
        adb("shell", "cmd", "statusbar", "remove-tile", tile, check=False)
        _home()
