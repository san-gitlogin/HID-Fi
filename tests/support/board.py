"""One serial session to the board for a whole test run.

Opening the COM port reboots the board. Windows honours DTR/RTS being held low
before open(); the macOS CDC-ACM driver (the port shows as cu.usbmodem*) pulses
them anyway. Either way, a test run that opens the port per test reboots the
board per test, and every reboot drops the USB side for a few seconds - which
is how keystrokes get lost straight after an open. So the port is opened once,
the boot is waited out, and every test shares the session.

The legacy scripts in tests/ open the port themselves. Call release() before
running one, and the next acquire() re-opens (and re-boots) cleanly.
"""
import collections
import os
import re
import json
import time

import serial
import serial.tools.list_ports

# CH343 (this board) and CH340 bridges. Both appear under these IDs on every OS.
BRIDGE_IDS = {(0x1A86, 0x55D3), (0x1A86, 0x7523)}
NATIVE_USB_VID = 0x303A                     # Espressif: the board's own USB (HID side)
BOOT_SETTLE_S = 9.0                         # boot + host re-enumeration + 3 s OS detection


def find_ports():
    return [p.device for p in serial.tools.list_ports.comports() if (p.vid, p.pid) in BRIDGE_IDS]


# What a crash looks like on the COM port. Any test during which one of these is printed fails (conftest.py): until
# 2026-12-26 tests read past them, and the damaged memory behind them shipped in every version up to v5.0.
CRASH = re.compile(r"Guru Meditation|CORRUPT HEAP|assert failed:|abort\(\) was called|Stack canary|stack overflow in task|"
                   r"Last restart: (panic|interrupt_watchdog|task_watchdog|watchdog|cpu_lockup)")


class BoardError(Exception):
    pass


class Board:
    crashes = []                 # over all openings of the port in this run
    def __init__(self, port):
        self.port = port
        self.ser = None
        self.events = []            # unsolicited {"event": ...} lines seen while waiting
        # The update task's own log lines ("[OTA] ..." - versions and steps only),
        # for failure messages. Nothing else the board prints is kept: other lines
        # can carry a person's data.
        self.ota_log = collections.deque(maxlen=100)
        # The network supervisor's lines ("[NET]", "[STA] Joining/Online", "[WIFI]" - network
        # names, addresses and decisions only), so a failure can say whether the board was
        # on its network. Lines that hold anything else are not kept.
        self.net_log = collections.deque(maxlen=60)
        self.boots = 0

    # ---- session ------------------------------------------------------------
    def open(self, settle=BOOT_SETTLE_S):
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = self.port, 115200, 0.3
        s.dtr = False                       # set BEFORE open, as every test here does
        s.rts = False
        s.open()
        self.ser = s
        t0 = time.time()
        self.boot_s = None                  # seconds from open() to the boot event
        end = t0 + settle
        while time.time() < end:            # drain the boot banner, note the boot
            line = self._readline()
            if line and '"event":"boot"' in line.replace(" ", ""):
                self.boots += 1
                if self.boot_s is None:
                    self.boot_s = time.time() - t0
        self.ser.reset_input_buffer()
        return self

    def close(self):
        if self.ser:
            try:
                self.ser.close()
            finally:
                self.ser = None

    @property
    def is_open(self):
        return self.ser is not None

    def _readline(self):
        try:
            line = self.ser.readline().decode("utf-8", "replace").strip()
        except serial.SerialException as e:
            raise BoardError(f"serial port went away: {e}") from e
        # HIDFI_SERIAL_LOG=<file>: every line the board prints, for a crash report (Guru Meditation, the backtrace)
        # that the tests read past. Opt in only - lines can hold what a board was asked to type.
        if line and CRASH.search(line):
            Board.crashes.append(f"{time.strftime('%H:%M:%S')} {CRASH.search(line)[0]}")
        log = os.environ.get("HIDFI_SERIAL_LOG")
        if log and line:
            with open(log, "a", encoding="utf-8") as f:
                f.write(f"{time.strftime('%H:%M:%S')} {line}\n")
        return line

    # ---- protocol -----------------------------------------------------------
    def cmd(self, obj, want=None, timeout=10.0):
        """Send one JSON command; return the first reply (or the first error).

        want: the expected "reply" value. Events are collected, not returned.
        """
        if not self.ser:
            raise BoardError("board session is not open")
        self.ser.write((json.dumps(obj, ensure_ascii=False) + "\n").encode("utf-8"))
        self.ser.flush()
        end = time.time() + timeout
        while time.time() < end:
            line = self._readline()
            if not line.startswith("{"):
                if line.startswith("[OTA]"):
                    self.ota_log.append(line)
                elif line.startswith(("[NET]", "[STA] Joining", "[STA] Online", "[WIFI] ", "Last restart:", "Guru Meditation", "rst:")) \
                        and "assword" not in line:
                    self.net_log.append(f"{time.strftime('%H:%M:%S')} {line[:160]}")
                continue
            try:
                d = json.loads(line)
            except json.JSONDecodeError:
                continue
            if "event" in d:
                self.events.append(d)
                continue
            if want is None or d.get("reply") == want or d.get("status") == "error":
                return d
        raise BoardError(f"no reply to {obj.get('cmd')!r} within {timeout}s")

    def status(self):
        return self.cmd({"cmd": "status"}, "status")

    def wait_host(self, timeout=15.0):
        """Block until a host has the USB side mounted and OS detection settled."""
        end = time.time() + timeout
        st = {}
        while time.time() < end:
            st = self.status()
            if st.get("usb_mounted") and st.get("detect_phase") == "settled":
                return st
            time.sleep(0.5)
        raise BoardError(f"no host mounted the board's USB side within {timeout}s "
                         f"(usb_mounted={st.get('usb_mounted')}, detect_phase={st.get('detect_phase')}) - "
                         "is the USB port (not COM) plugged into this computer?")

    # ---- leave the board as it was found -------------------------------------
    def macros(self):
        """Every saved macro, slot -> (name, steps). Waits for the macro_list reply
        itself: right after the port opens the board is still printing its boot
        lines, and a reply taken at random once read as 'no macros' - a test then
        took slot 0 and deleted a person's macro (seen on a real board)."""
        r = self.cmd({"cmd": "macro_list"}, want="macro_list")
        if not isinstance(r.get("macros"), list):
            raise BoardError(f"no macro list from the board: {r}")
        out = {}
        for m in r["macros"]:
            g = self.cmd({"cmd": "macro_get", "slot": m["slot"]}, want="macro")
            out[m["slot"]] = (g.get("name", ""), list(g.get("steps") or []))
        return out

    def snapshot(self):
        st = self.status()
        saved = self.macros()
        macros = [{"slot": s} for s in saved]
        nets = self.cmd({"cmd": "wifi_networks"}, "wifi_networks").get("networks", [])
        return {
            # The owner's saved networks: a test that adds one can push the oldest out
            # (NET_MAX), and one went missing in a run that still "passed" (2026-11-23).
            # Names only in memory; printed as a count and a hash (conftest._redacted).
            "saved_networks": sorted(n.get("ssid", "") for n in nets),
            "preferred_network": next((n.get("ssid") for n in nets if n.get("preferred")), None),
            "macros": saved,
            "unicode_mac": bool(st.get("unicode_mac")),
            "unicode_linux": bool(st.get("unicode_linux")),
            "host_os_pin": st.get("host_os") if st.get("host_os_source") == "manual" else "auto",
            "power_mode": st.get("power_mode"),
            "macro_slots": sorted(m.get("slot") for m in macros if isinstance(m, dict)),
            "auth_set": bool(st.get("auth_set")),
            # D-20: the native-USB agent link is a setting a test may switch (the recovery tests turn it off)
            "agent_link": bool(st.get("agent_link")),
        }

    def restore(self, snap):
        """Put back what tests may have changed. Returns a list of what differed."""
        drift = []
        now = self.snapshot()
        for os_ in ("mac", "linux"):
            if now[f"unicode_{os_}"] != snap[f"unicode_{os_}"]:
                self.cmd({"cmd": "set_unicode", "os": os_, "on": snap[f"unicode_{os_}"]}, "unicode_set")
                drift.append(f"unicode_{os_}")
        if now["host_os_pin"] != snap["host_os_pin"]:
            self.cmd({"cmd": "set_host_os", "os": snap["host_os_pin"]}, "host_os_set")
            drift.append("host_os_pin")
        if snap["power_mode"] and now["power_mode"] != snap["power_mode"]:
            self.cmd({"cmd": "power_mode", "mode": snap["power_mode"]})
            drift.append("power_mode")
        for slot in set(now["macro_slots"]) - set(snap["macro_slots"]):
            self.cmd({"cmd": "macro_delete", "slot": slot})
            drift.append(f"macro_slot_{slot}")
        # And every macro that was there goes back as it was: removed or changed.
        for slot, (name, steps) in snap.get("macros", {}).items():
            if now.get("macros", {}).get(slot) != (name, steps) and steps:
                self.cmd({"cmd": "macro_save", "slot": slot, "name": name, "steps": steps}, want="macro_saved")
                drift.append(f"macro_slot_{slot}_restored")
        # A preference a test changed goes back (it moves nothing by itself); a saved
        # network that is gone cannot come back - its password is not known here - so
        # the run fails on it instead (conftest).
        pref = snap.get("preferred_network")
        if pref and now.get("preferred_network") != pref and pref in now.get("saved_networks", []):
            self.cmd({"cmd": "wifi_prefer", "ssid": pref, "force": True}, "wifi_prefer")
            drift.append("preferred_network")
        if "agent_link" in snap and now.get("agent_link") != snap["agent_link"]:
            self.set_agent_link(snap["agent_link"])
            drift.append("agent_link")
        self.cmd({"cmd": "key_release_all"})
        return drift

    def set_agent_link(self, on, timeout=30.0):
        """Switch the D-20 agent link (COM only needs no PIN). A change restarts the board - its USB device itself
        changes - and this returns once it answers again with a host on its USB side."""
        r = self.cmd({"cmd": "agent_link", "on": bool(on)}, "agent_link")
        if r.get("status") != "ok":
            raise BoardError(f"agent_link refused: {r.get('reply')}")
        if not r.get("changed"):
            return r
        time.sleep(1.5)                                   # the restart is 600 ms after the reply
        end, st = time.time() + timeout, {}
        while time.time() < end:
            try:
                st = self.status()
            except BoardError:
                continue
            if st.get("agent_link") == bool(on) and st.get("usb_mounted"):
                return r
            time.sleep(0.5)
        held = mac_holds_accessory(st.get("mac", ""))
        raise BoardError(
            f"the board did not come back with agent_link={on} within {timeout}s "
            f"(agent_link={st.get('agent_link')}, usb_mounted={st.get('usb_mounted')})"
            + (" - macOS is holding it for 'Allow accessory to connect?': the agent link changes the board's USB "
               "layout and each layout is a new accessory to the Mac. Answer the dialog once (Allow) and it is "
               "remembered" if held else ""))

    def free_macro_slot(self):
        used = set(self.macros())           # refuses rather than guess (see macros())
        for s in range(31, -1, -1):         # from the top: people fill slots from 0
            if s not in used:
                return s
        raise BoardError("no free macro slot - refusing to overwrite a saved macro")


def lan_url(url, board):
    """--board-url, corrected to where the board actually is now - or, if none was
    given, the board's own report of its home address.

    A router can hand the board a new address after a restart - that is what
    tests/board/test_home_network.py is about, and it happened during it. The
    board's own report of its home address beats one typed on the command line.
    The board's own access point (192.168.4.x) never moves, so it is left alone.
    """
    if url and "//192.168.4." in url:
        return url
    st = board.status()
    if not url:                                   # not given: wherever the board says it is
        ip = st.get("wifi_ip")
        return f"ws://{ip}:81" if st.get("wifi_connected") and ip else None
    ip = st.get("wifi_ip")
    if st.get("wifi_connected") and ip and f"//{ip}:" not in url:
        return f"ws://{ip}:81"
    return url


REACH_S = 45   # macOS keeps a host it failed to find "down" for 20 s (net.link.ether.inet.host_down_time)


def reachable(ip, port=80, wait=REACH_S):
    """Wait until this computer really reaches the board at ip (a TCP connect), not only
    until the board says it is online: right after a restart the board reports its
    address while macOS still answers "Host is down" for it - four tests failed in 3 s
    that way, straight after the rollback tests restarted it (2026-11-24). Fails, never
    skips: a board online and unreachable for this long is something to look at."""
    import socket
    import time
    end, err = time.time() + wait, None
    while time.time() < end:
        try:
            socket.create_connection((ip, port), timeout=3).close()
            return ip
        except OSError as e:
            err = e
            time.sleep(1)
    raise AssertionError(f"the board says it is online at {ip}, but this computer has not reached it in {wait} s: {err}")


def ws_connect(url, timeout=5, wait=REACH_S):
    """A WebSocket to the board, retried while it comes up: opening the COM port
    resets the board, and the serial tests that run first leave it rejoining
    WiFi - a WiFi test that connects at once timed out (seen in a full run)."""
    import time
    import websocket
    end = time.time() + wait
    while True:
        try:
            return websocket.create_connection(url, timeout=timeout)
        except Exception:
            if time.time() > end:
                raise
            time.sleep(1)


def mac_holds_accessory(mac):
    """True when macOS has the board attached but not set up - waiting on "Allow accessory to connect?"
    (ioreg: the device is !registered). Each USB layout is a separate accessory to the Mac: switching the agent
    link on or off asks again the first time (2026-12-10, v4.6 release run). False off macOS."""
    import platform
    import subprocess
    if platform.system() != "Darwin" or not mac:
        return False
    want = mac.replace(":", "").upper()
    out = subprocess.run(["ioreg", "-p", "IOUSB", "-l", "-w0"], capture_output=True, text=True).stdout
    head = None
    for line in out.splitlines():
        if "+-o " in line:
            head = line
        elif head and '"USB Serial Number"' in line and want in line.replace(":", "").upper():
            return "!registered" in head
    return False

