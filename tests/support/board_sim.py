"""A behavioural model of the HID-Fi board, for driving the real dashboard in Chromium.

Every reply here is shaped like the firmware's (hid_fi/hid_fi.ino); where the
firmware has rules the dashboard depends on - the access PIN gate and its
lockout, the vault and its separate PIN, saved PCs needing a PIN, the WiFi join
phases, reboots for pointer mode and the gamepad, the access point restart -
they are modelled the same way. tests/board/test_sim_contract.py sends the same
commands to a real board and to this model and fails if the replies differ in
shape, so the model cannot drift from the firmware unnoticed.

Plugged into Playwright with page.route_web_socket(): the dashboard's own
WebSocket code runs unchanged and talks to this object.

    sim = BoardSim(pin="1234")
    sim.attach(page)                 # routes HTTP + WebSocket
    page.goto(sim.URL)
    ...
    sim.received("vault_save")       # what the dashboard sent
    sim.advance(60)                  # skip a lockout without waiting
"""
import base64
import json
import os
import re
import struct
import threading
import time

from support.kb_sim import Keyboard

URL = "http://hidfi.test/"
WS_URL = "ws://hidfi.test:81/"
AP_URL = "http://192.168.4.1/"
LAN_PAGE_URL, LAN_PAGE_WS = "http://192.168.1.77/", "ws://192.168.1.77:81/"   # the board's home-network address
AP_WS_URL = "ws://192.168.4.1:81/"

OP = {1: "move", 2: "button", 3: "abs", 4: "ping", 5: "gamepad", 6: "consumer", 7: "key"}
GESTURES = ["switch_app", "task_view", "desktop_left", "desktop_right", "show_desktop", "back",
            "forward", "close_tab", "new_tab", "copy", "paste", "undo", "zoom_in", "zoom_out"]
MEDIA = ["volume_up", "vol_up", "volume_down", "vol_down", "mute", "play_pause", "play", "next", "prev",
         "previous", "stop", "rewind", "fast_forward", "brightness_up", "brightness_down", "browser_back",
         "browser_forward", "search", "home", "calculator", "sleep", "power"]
BACKOFF = [0, 0, 5, 15, 60, 300]
VAULT_SLOTS, PC_SLOTS, MACRO_SLOTS = 12, 8, 32   # hid_fi.ino: MACRO_SLOTS 32
MEDIA_MSG = ("Unknown media key (volume_up|volume_down|mute|play_pause|next|prev|stop|brightness_up|"
             "brightness_down|browser_back|browser_forward|search|home|calculator|sleep|power)")



def _load_actions():
    """The firmware's ACTIONS table, read from hid_fi.ino itself, so the model
    can never drift from it: name -> (label, mac, windows, linux)."""
    src = open(os.path.join(os.path.dirname(__file__), "..", "..", "hid_fi", "hid_fi.ino"), encoding="utf-8").read()
    body = src[src.index("static const char* const ACTIONS[][5]"):]
    body = body[:body.index("};")]
    rows = re.findall(r'\{\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)"\s*\}', body)
    return {r[0]: r[1:] for r in rows}


ACTIONS = _load_actions()
ACTION_COL = {"mac": 1, "windows": 2, "linux": 3}


def term_closer(os_):
    """term_task.h termCloser(): what closes the task's own terminal window after it."""
    if os_ != "mac":
        return "; exit"
    return ("; T=$(tty);(sleep 1;osascript -e \"tell app \\\"Terminal\\\" to close (windows whose tty of selected tab is \\\"$T\\\")\")"
            "</dev/null>&/dev/null&disown;exit")


def term_sum(b):
    """term_task.h termSum(): what `cksum` prints for these bytes."""
    c, n = 0, len(b)
    while n:
        b, n = b + bytes([n & 255]), n >> 8
    for x in b:
        c ^= x << 24
        for _ in range(8):
            c = (c << 1 ^ (0x04C11DB7 if c >> 31 else 0)) & 0xFFFFFFFF
    return c ^ 0xFFFFFFFF


def term_sum_windows(b):
    """term_task.h termSumWindows()."""
    x = 0
    for v in b:
        x = (x * 257 + v + 1) % 2147483647
    return x


def term_wrapped(line, os_, sn, tok, close=True):
    """term_task.h termWrapped(), character for character (tests/board/test_sim_contract.py compares them)."""
    b64 = base64.b64encode(line.encode("utf-8")).decode()
    raw = line.encode("utf-8")
    if os_ == "windows":
        return ("try{$u=[Text.Encoding]::UTF8;$hf=(Get-PnpDevice -Class Ports -PresentOnly|?{(Get-PnpDeviceProperty -InstanceId $_.InstanceId "
                "-KeyName DEVPKEY_Device_Parent).Data -like '*" + sn + "'}|%{[regex]::Match($_.FriendlyName,'COM\\d+').Value}"
                "|select -First 1);$hp=[IO.Ports.SerialPort]::new($hf,115200);$hp.Encoding=$u;$hp.DtrEnable=1;$hp.Open();"
                "$hp.WriteLine('HIDFI-OUT " + tok + "');$global:LASTEXITCODE=0;$hok=1;"
                "try{$hb=[Convert]::FromBase64String('" + b64 + "')}catch{$hb=@()};"
                "$hx=0;$hb|%{$hx=($hx*257+$_+1)%2147483647};if($hx -ne " + str(term_sum_windows(raw)) + "){$hp.WriteLine('HIDFI-GARBLED');$hok=0}else{"
                "$hs='[Console]::OutputEncoding=[Text.Encoding]::UTF8;'+$u.GetString($hb)+[char]10+'exit $LASTEXITCODE';"
                "[Console]::OutputEncoding=$u;$he=[Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($hs));"
                "& powershell.exe -nop -noni -enc $he 2>&1|%{\"$_\"}|%{$_;$hp.WriteLine($_)};"
                "$hok=$LASTEXITCODE -eq 0};"
                "$hc=if($LASTEXITCODE){$LASTEXITCODE}elseif($hok){0}else{1};"
                "$hp.WriteLine(\"HIDFI-END " + tok + " $hc\")}finally{if($hp){$hp.Close()}}" + ("; exit" if close else ""))
    port = ("/dev/cu.usbmodem" + sn + "*") if os_ == "mac" else ("/dev/serial/by-id/*" + sn + "*")
    return ("s=;trap s=1 INT;c=$(echo " + b64 + "|base64 -d);{ echo HIDFI-OUT " + tok + ";"
            "if [ -n \"$s\" ];then false;elif [ \"$(printf %s \"$c\"|cksum)\" = \"" + f"{term_sum(raw)} {len(raw)}" + "\" ];then (zshexit_functions=();eval \"$c\") 2>&1;"
            "else echo HIDFI-GARBLED;false;fi;echo HIDFI-END " + tok + " $?;}|tee $(ls " + port + ")" + (term_closer(os_) if close else ""))


ALSO = "open <app> | run <command or url> | type <text> | key <combo> | wait <ms> | click left|right|middle"


NVS_RESERVE = 160                   # hid_fi.ino: never let a save leave fewer entries free


def nvs_entries(n):
    """NVS entries a string of n bytes takes: a header, then 32-byte chunks (nvsEntriesFor)."""
    return 1 + (n + 1 + 31) // 32


def macro_line(ln):
    """What runMacroLine() in hid_fi.ino does with one macro line: (verb, argument).
    Verbs in any case - a phone capitalises the first word; no verb types the line."""
    for verb in ("key", "text", "delay", "click"):
        if len(ln) > len(verb) + 1 and ln[:len(verb) + 1].lower() == verb + " ":
            return (verb, ln[len(verb) + 1:])
    return ("text", ln)

class _Lock:
    """The firmware's escalating lockout: one free retry, then 5s, 15s, 60s, 5 min."""
    def __init__(self, sim):
        self.sim, self.fails, self.until = sim, 0, 0.0

    def locked(self):
        return self.until > self.sim.now()

    def remaining(self):
        return int(self.until - self.sim.now()) + 1 if self.locked() else 0

    def fail(self):
        self.fails = min(self.fails + 1, 250)
        wait = BACKOFF[min(self.fails, 5)]
        if wait:
            self.until = self.sim.now() + wait

    def ok(self):
        self.fails, self.until = 0, 0.0


LAN_FAIL_BUDGET, LAN_FAIL_WINDOW, LAN_LOCK = 20, 600.0, 600.0
AP_IP, LAN_IP = "192.168.4.2", "192.168.1.50"


_KEY_NAMES = None


def _key_names():
    """Every name the firmware's mapKeyName() accepts, read from hid_fi.ino itself."""
    global _KEY_NAMES
    if _KEY_NAMES is None:
        import re
        from support import firmware
        t = firmware.ino_text()
        body = t[t.index("uint8_t mapKeyName(const String& name) {"):]
        body = body[:body.index("\n}\n")]
        _KEY_NAMES = set(re.findall(r'name == "([^"]+)"', body)) | {f"F{n}" for n in range(13, 25)}   # F13-F24: a rule there, not a list
    return _KEY_NAMES


class BoardSim:
    URL = URL

    def __init__(self, pin="", host_os="mac", detected=None, firmware="hid_fi_v3.10", mac="B8:1F:3F:DA:1A:2C"):
        self.mac = mac             # what /api/status reports (two boards: two MACs)
        self.lock = threading.RLock()
        # Things the firmware does a moment after replying (a reboot, an AP restart,
        # closing a socket that never signed in). They used to run on
        # threading.Timer threads - but a Playwright object may only be used from
        # its own thread. Playwright 1.63 let the close through anyway, as a side
        # effect of an error the model swallowed; 1.64 does not, and the dashboard
        # never saw its socket close. Now they wait here, and tick() runs them from
        # a route handler - the one place Playwright lets a callback make blocking
        # calls (an exposed function cannot: it runs on the event loop itself and
        # deadlocks). The page asks for /__sim_tick every 100 ms, see attach().
        self._due = []
        self._offset = 0.0
        self.t0 = time.time()
        self.pin = pin
        self._reset_pin_guards()
        self.vault_pin = ""
        self.vlock = _Lock(self)
        self.vault = {}            # slot -> {label, type, secret}
        self.pcs = {}              # slot -> {name, os, password}
        self.minis = None          # the home of Minis this board is the Core of (mini_list), None: none
        self.macros = {}           # slot -> {name, steps:[...]}
        self.macro_ran = []        # the last macro_run, as (verb, argument) per line
        self.nvs_free_entries = 373  # what storage_info reports free; a test lowers it to fill the store
        self.ui = ""
        self.firmware = firmware
        # Recovery mode (docs/RECOVERY_MODE.md): opened by BOOT held 8 s and let go,
        # which restarts the board with a serial link on its native USB. Scenarios
        # open it with enter_recovery(); any restart closes it, as the one-shot flag does.
        self.recovery, self.recovery_until = False, 0.0
        # Factory reset (docs/FACTORY_RESET.md): a paired computer's signed request opens
        # the link for 60 s with a one-use token (reset_boot); the erase must come down
        # the link. A computer that is not paired may ask; the dashboard approves.
        self.reset_boot, self.reset_pc, self.reset_tok, self.reset_tok_live = False, None, None, False
        self.reset_req = None              # {"id", "name", "ip", "at", "state": waiting|declined|approved}
        self.wiped = 0                     # factory resets done
        self.host_manual = None
        self.host_detected = detected or host_os
        self.kb = Keyboard(self.host_os)          # D-56: the computer's keyboard layout
        self.usb_mounted = True       # False: the USB port is in no computer (only COM, or a charger)
        self.unicode = {"mac": False, "linux": False}
        self.power_mode, self.ap_auto_off = "balanced", False
        self.board_name = ""                       # hid_cfg "bname" (a factory reset clears it)
        self.type_cps, self.type_rhythm = 0, False            # typing pace (type_settings)
        self.typing = None                                    # text still typing: total/bytes/paused
        # v3.10: a board that was never given a password makes its own at first start.
        self.ap_ssid, self.ap_pass, self.ap_open = "ESP32-HID-DA1A2C", "k7m2-x9qp-4tre", False
        self.ap_genpw = self.ap_pass       # the password this board made (apGenPassword)
        self.ap_ssid_own = self.ap_ssid    # its own name, which a factory reset gives back
        self.peer = None                   # who is asking: an IP, or None for USB serial
        self.outbox = []                   # every text frame sent to a page
        self.dropped_unsigned = 0
        self.auth_deadline = 20.0          # seconds a socket has to sign in (WS_AUTH_DEADLINE_MS)
        self.pointer_mode, self.gamepad = "relative", False
        self.pc_state = "unknown"
        self.wiggle = None         # {"mode":..., "interval_ms":..., "since":...}
        self.verbose = False
        self.ap_running = True
        # The chip's temperature (hid_fi/thermal.h): now, the peak, and the minute log
        # oldest first in tenths (None = a minute the sensor gave nothing).
        self.temp_c, self.temp_peak_c, self.temp_log = 47.5, 49.2, [462, 468, None, 475]
        self.ap_clients = [{"ip": "192.168.4.2", "mac": "AA:BB:CC:00:11:22", "rssi": -40,
                            "quality": "excellent", "dashboard": True}]
        self.host_asleep = False      # suspended its USB; wakes when asked to (`on_wake` is called then)
        self.on_wake = None
        self.host_asleep_unarmed = False
        self.phone_on_lan = False
        self.refusing = False              # new sockets are turned away
        self.swallow = set()               # commands to receive once and never answer (a lost reply)
        self.ws_max = 8                    # WS_MAX_CLIENTS: dashboard pages at once
        self.ota = {"layout": "two_slot", "slot": "app0", "state": "valid", "result": "none",
                    "to": "", "from": "", "why": "", "restart_deferred": False,
                    # the download engine (hid_fi/ota.h): scenarios stage these
                    "step": "idle", "bytes": 0, "total": 0, "auto": True, "auto_security": False,
                    "available": "", "error": "", "release": None, "apply_asked": False}
        self.refused = 0                   # ...and how many have been
        self.fail_next = {}                # cmd -> error message, used once
        self.term = None                   # D-24: the terminal task running, if any
        self.agent_held = False            # D-25: paused from a phone
        self.agent_who = ""                # D-25: the computer whose AI used the board last
        self.agent_used_at = None
        self.term_log = []                 # every term_run accepted, for scenarios
        self.actions_done = []             # (action, keys) the agent commands pressed, in order
        self.refuse_after_ap = False       # ...from the moment the AP restarts
        self.refuse_after_reboot = False   # ...from the moment it reboots          # the dashboard reached over the home network, not the AP   # host suspended the bus and did not arm USB wake
        self.sta = {"phase": "idle", "ssid": "", "ip": "", "error": "", "ip_mode": "dhcp", "since": 0.0, "want_ip": ""}
        # The supervisor's record of the home network (checkWifiConnection / staCameOnline).
        self.net = {"last_ip": "", "prev_ip": "", "changes": 0, "drops": 0, "down_since": None, "reason": ""}
        self.ap_share = False              # internet_share: NAPT on the board's own WiFi
        # Saved networks, most recently used first (the firmware's net* table), and
        # what is in range right now: ssid -> RSSI (a scenario sets it).
        self.nets = []                     # [{"ssid", "password", "proven", "static", "refused"}]
        self.air = {}
        # D-02 (docs/DECISIONS.md): rows of self.nets may carry subnet, used, computer
        # and tried - what the firmware remembers; use_count is its netUseCount.
        self.use_count = 0
        self.net_why = ""
        self.others_on_link = 0
        self.name_reachable = True    # D-10: this device can reach the board's .local name       # scenarios: devices right on the board's network not modelled as sockets
        self.scans = 0
        self.away = False
        self.networks = [{"ssid": "HomeNet", "rssi": -48, "quality": "excellent", "channel": 6, "encryption": "WPA2"},
                         {"ssid": "Cafe Guest", "rssi": -71, "quality": "fair", "channel": 11, "encryption": "Open"}]
        self.join_succeeds = {"HomeNet"}
        self.scan_calls = 0
        self.log = []              # (transport, decoded command or frame)
        self.sockets = []
        self.cmd_count = 0
        self.boots = 0
        self.http_status_calls = 0
        # Screen sharing: pairings, heartbeats and tickets (hid_fi/companion.h).
        from support.companion_sim import CompanionBoard
        self.comp = CompanionBoard(self)

    # ---- time ------------------------------------------------------------------------
    def now(self):
        return time.time() + self._offset

    def advance(self, seconds):
        """Fast-forward the board's clock - lockouts and join timeouts expire."""
        self._offset += seconds

    # ---- what the dashboard sent -------------------------------------------------------
    def received(self, cmd=None):
        with self.lock:
            return [c for t, c in self.log if isinstance(c, dict) and (cmd is None or c.get("cmd") == cmd)]

    def frames(self, op=None):
        with self.lock:
            return [c for t, c in self.log if isinstance(c, tuple) and (op is None or c[0] == op)]

    def clear_log(self):
        with self.lock:
            self.log.clear()

    # "Generated" is a fact about the password in use, not a flag: it is true while
    # that password is the one the board made (apPassGenerated in the firmware).
    @property
    def ap_gen(self):
        return len(self.ap_genpw) >= 8 and self.ap_pass == self.ap_genpw

    @ap_gen.setter
    def ap_gen(self, made_it):
        self.ap_genpw = self.ap_pass if made_it else ""

    # ---- status ------------------------------------------------------------------------
    def host_os(self):
        return self.host_manual or self.host_detected

    @staticmethod

    def board_name_clean(raw):

        """hid_fi.ino boardNameClean: trimmed (Arduino String.trim: ASCII whitespace), <= 32 bytes, no controls."""

        t = raw.strip(" \t\r\n\v\f")

        if len(t.encode()) > 32 or any(ord(ch) < 0x20 or ord(ch) == 0x7f for ch in t):

            return False, ""

        return True, t


    def status(self):
        up = int(self.now() - self.t0)
        online = self.sta["phase"] == "online"
        return {
            "status": "ok", "reply": "status", "chip": "ESP32-S3", "firmware": self.firmware, "uptime_sec": up, "reset_reason": "power_on",
            "free_heap": 225000, "heap_floor": 220000, "heap_low": False, "temp_c": self.temp_c, "temp_peak_c": self.temp_peak_c, "temp_us_max": 41, "temp_off": "", "total_psram": 8388608,
            "free_psram": 8371508, "flash_size": 16777216, "hid_ready": True, "usb_mounted": self.usb_mounted,
            "usb_suspended": self.host_asleep or self.host_asleep_unarmed, "power_mode": self.power_mode,
            "type_cps": self.type_cps, "type_rhythm": self.type_rhythm, "typing": self.typing is not None,
            "type_left": self.typing["total"] if self.typing else 0,
            "type_paused": bool(self.typing and self.typing["paused"]), "radio_awake": self.power_mode != "saver",
            "ap_auto_off": self.ap_auto_off, "ap_running": self.ap_running,
            "ap_share": self.ap_share, "ap_share_active": self.ap_share and online, "lan_exposed": online and not self.pin,
            "sta_phase": self.sta["phase"], "sta_error": self.sta["error"], "sta_ip_mode": self.sta["ip_mode"],
            "sta_target": self.sta["ssid"], "cmd_count": self.cmd_count, "wifi_cmd_count": self.cmd_count,
            "wifi_connected": online, "wifi_ip": self.sta["ip"],
            "sta_last_ip": self.net["last_ip"], "sta_ip_changes": self.net["changes"], "sta_drops": self.net["drops"],
            "link_armed": self.__dict__.get("link", {}).get("armed", False),
            "link_heals": self.__dict__.get("link", {}).get("heals", 0),
            "radio_joins": self.net.get("radio_joins", 0), "radio_drops": 0,
            **({"minis": len(self.minis["nodes"]), "minis_there": sum(n["is"] == "there" for n in self.minis["nodes"])}
               if self.minis is not None else {}),
            "sta_known": len(self.nets), "sta_away": self.away and not online, "sta_scans": self.scans,
            **({"sta_prev_ip": self.net["prev_ip"]} if self.net["prev_ip"] else {}),
            **({"sta_down_s": int(self.now() - self.net["down_since"])} if self.net["down_since"] is not None else {}),
            **({"sta_retry_in_s": 3} if self.sta["phase"] == "reconnecting" else {}),
            **({"sta_reason": self.net["reason"]} if self.net["reason"] and not online else {}),
            "wifi_ssid": self.sta["ssid"] if online else "",
            "wifi_preferred": (self.nets[self.net_preferred()]["ssid"] if self.net_preferred() is not None else ""),
            "wifi_choice": self.net_why if online else "",
            "wifi_rssi": -48 if online else 0, "wifi_quality": "excellent" if online else "",
            "ap_ssid": self.ap_ssid, "ap_ip": "192.168.4.1", "ap_clients": 1, "channel": 6,
            "mac": self.mac, "ap_mac": "BA" + self.mac[2:], "ws_clients": sum(1 for k in self.sockets if k["open"]),
            "ws_devices": len({k.get("ip") or AP_IP for k in self.sockets if k["open"]}),
            "ws_onlink": sum(1 for k in self.sockets if k["open"] and k.get("authed") and k.get("on_link")),
            "ws_max": self.ws_max,
            "mdns": self.MDNS, "name": self.board_name, "pc_state": self.pc_state, "host_os": self.host_os(),
            "host_os_source": "manual" if self.host_manual else "auto", "host_os_detected": self.host_detected,
            "detect_phase": "settled", "unicode_mac": self.unicode["mac"], "unicode_linux": self.unicode["linux"],
            **self.kb.fields(),
            "usb_set_idle": 1, "usb_ctrl_reqs": 2, "usb_led_reports": 0, "usb_str_reqs": 10, "usb_str_rereads": 5, "usb_protocol": "report", "usb_idle_rate": 0, "usb_proto_log": "812:r",
            "usb_str_paired": 4, "usb_str_seen": 4,
            "usb_str_seq": "0,0,0,0,0,0,2,2,1,1,3,3,4,4,0,0", "pointer_mode": self.pointer_mode,
            "gamepad": self.gamepad, "auth_set": bool(self.pin), "verbose": self.verbose,
            "agent_link": getattr(self, "agent_link", False), "agent_session": False, "agent_refused": 0,
            "agent_held": self.agent_held,
            **({"agent_who": self.agent_who} if self.agent_held and self.agent_who else {}),
            **({"agent_active": self.agent_who} if self.agent_used_at is not None and self.now() - self.agent_used_at < 8 else {}),
            "ap_open": self.ap_open, "ap_pass_generated": self.ap_gen and not self.ap_open,
            "ap_pass_default": self.ap_pass == "hid12345",
            "wiggle_active": self.wiggle is not None, "wiggle_mode": self.wiggle["mode"] if self.wiggle else "idle",
            "led_on": False, "boot_button": "released",
            "recovery": self.recovery,
            **({"recovery_left_s": max(0, int(self.recovery_until - self.now() + 0.999)),
                "recovery_kind": "reset" if self.reset_boot else "button"} if self.recovery else {}),
            "fresh": self.fresh(),
            **({"term": {"title": self.term["title"], "phase": "running" if self.term["started"] else "typed",
                         "s": int(self.now() - self.term["at"])}} if self.term else {}),
            **({"reset_request": {"name": self.reset_req["name"], "request": self.reset_req["id"],
                                  "left_s": max(0, int(self.reset_req["at"] + 120 - self.now() + 0.999))}}
               if self._reset_waiting() else {}),
            **self.comp.counts(),
            **self.ota_fields(),
        }

    # ---- updates (hid_fi/ota.h) -------------------------------------------------------------
    # A board on the two-slot layout running app0, nothing in progress. Scenarios
    # change self.ota to stage the other states.
    def ota_fields(self):
        o = self.ota
        return {"ota_layout": o["layout"], "ota_slot": o["slot"], "ota_state": o["state"],
                "ota_result": o["result"], "comp_api": 1, **self.ota_job_fields()}

    def ota_job_fields(self):
        o = self.ota
        return {"ota_step": o["step"], "ota_bytes": o["bytes"], "ota_total": o["total"], "ota_auto": o["auto"],
                "ota_auto_security": o["auto_security"], "ota_available": o["available"], "ota_error": o["error"],
                "ota_paused": o.get("paused", False), "ota_interrupted": o.get("interrupted", "")}

    def ota_command(self, c, body, transport):
        """The update commands, replying as hid_fi/ota.h does. Network work is the
        scenario's to stage (self.ota["release"], .later() for progress)."""
        o = self.ota
        OK = lambda reply, **kw: dict({"status": "ok", "reply": reply}, **kw)   # as in _dispatch
        busy = o["step"] not in ("idle", "ready")
        if c == "ota_check":
            if o["layout"] != "two_slot":
                return {"status": "error", "reply": c, "message": "single_slot"}
            if o["state"] == "pending_verify":
                return {"status": "error", "reply": c, "message": "verifying"}
            if busy:
                return {"status": "error", "reply": c, "message": "busy"}
            o["error"], o["available"] = "", ""      # a new check forgets the last one
            o["step"] = "checking"
            self.later(0.3, self._ota_checked)
            return OK(c, step="checking")
        if c == "ota_install":
            if o["state"] == "pending_verify":
                return {"status": "error", "reply": c, "message": "verifying"}
            if busy or o["step"] == "ready":
                return {"status": "error", "reply": c, "message": "busy"}
            if not o["available"]:
                return {"status": "error", "reply": c, "message": "nothing_to_install"}
            o["error"] = ""
            o["interrupted"] = ""
            o["step"], o["bytes"], o["total"] = "downloading", 0, (o["release"] or {}).get("size", 1600000)
            self.later(0.3, self._ota_progress)
            return OK(c, step="downloading")
        if c == "ota_cancel":
            if o["step"] == "switching":
                return {"status": "error", "reply": c, "message": "switching"}
            if o["step"] in ("checking", "downloading", "verifying"):
                o["step"], o["error"], o["bytes"] = "idle", "cancelled", 0
                return OK(c, done="stopping")
            if o["step"] == "ready":
                o["step"], o["apply_asked"] = "idle", False
                return OK(c, done="switched_back")
            return OK(c, done="nothing")
        if c == "ota_apply":
            if o["step"] != "ready":
                return {"status": "error", "reply": c, "message": "not_ready"}
            o["apply_asked"] = True
            return OK(c, waiting_for_idle=False)
        if c == "ota_settings":
            if isinstance(body.get("auto"), bool):
                o["auto"] = body["auto"]
            if isinstance(body.get("auto_security"), bool):
                o["auto_security"] = body["auto_security"]
            return OK(c, auto=o["auto"], auto_security=o["auto_security"])
        if c == "ota_source":
            if transport != "serial":
                return {"status": "error", "reply": c, "message": "usb_only"}
            default = "https://github.com/san-gitlogin/HID-Fi/releases/latest/download/"
            if "url" in body:                  # empty restores GitHub; no url only reads
                u = body["url"] or ""
                self.ota["source"] = (u if u.endswith("/") else u + "/") if u else ""
            return OK(c, url=self.ota.get("source") or default)
        return None

    def _ota_event(self):
        o = self.ota
        ev = {"event": "ota_progress", "step": o["step"], "bytes": o["bytes"], "total": o["total"]}
        if o["error"] and o["step"] == "idle":
            ev["error"] = o["error"]
        self._push(ev)

    def _ota_checked(self):
        o, r = self.ota, self.ota["release"]
        o["step"] = "idle"
        if r is None:
            o["error"] = "no_connection"
        elif r.get("bad_signature"):
            o["error"] = "bad_signature"
        else:
            newer = tuple(map(int, r["version"].split("."))) > tuple(map(int, self.firmware.split("_v")[1].split("-")[0].split(".")))
            o["available"] = r["version"] if newer and not r.get("refusal") else ""
            o["error"] = r.get("refusal", "")
        self._ota_event()

    def _ota_progress(self):
        o = self.ota
        if o["step"] != "downloading" or o.get("hold"):
            return
        o["bytes"] = min(o["total"], o["bytes"] + max(1, o["total"] // 4))
        if o["bytes"] >= o["total"]:
            o["step"] = "ready"
        elif not o.get("hold"):
            self.later(0.3, self._ota_progress)
        self._ota_event()

    # ---- Playwright wiring --------------------------------------------------------------
    # ---- timed side effects, on Playwright's thread --------------------------------------
    def later(self, delay, fn):
        with self.lock:
            self._due.append((time.monotonic() + delay, fn))

    def tick(self):
        """Run whatever is due. Called by the page (on Playwright's thread) and at the
        start of every command, so it also runs in tests with no page at all."""
        now = time.monotonic()
        with self.lock:
            ready = [f for t, f in self._due if t <= now]
            self._due = [(t, f) for t, f in self._due if t > now]
        for fn in ready:
            fn()

    def attach(self, page, html, ip=None):
        # Both ways a phone reaches a real board: a name on the home network, and
        # the board's own access point, where the page knows it is at 192.168.4.1.
        # `ip` is this phone's address as the board sees it; by default an AP
        # client, or a home-network one when phone_on_lan is set.
        where = lambda: ip or (LAN_IP if self.phone_on_lan else AP_IP)
        page.add_init_script("if (location.protocol === 'http:') "
                             "setInterval(() => fetch('/__sim_tick').catch(() => {}), 100)")
        # D-10: also by the board's .local name and by its home-network address, as a
        # phone reaches a real board. name_reachable False: this device is on another
        # network, so the name does not resolve here (the address may still be routed in).
        name = f"http://{self.MDNS}.local/"
        for base, ws in ((URL, WS_URL), (AP_URL, AP_WS_URL), (name, f"ws://{self.MDNS}.local:81/"),
                         (LAN_PAGE_URL, LAN_PAGE_WS)):
            page.route(base + "**", lambda route, req, base=base: self._answer(lambda: (
                route.abort("addressunreachable") if base == name and not self.name_reachable
                else self._http(route, req, html, where()))))
            page.route_web_socket(ws, lambda w: self._ws(w, where()))

    @staticmethod
    def _answer(fn):
        """Answer a page, unless it has just closed. The clock below asks every 100 ms, so a test can end
        between a question and its answer; Playwright then raised that in whichever test ran NEXT - two voice
        tests failed for a page they never opened (2026-12-24). Every other error still fails."""
        from playwright.sync_api import Error
        try:
            return fn()
        except Error as e:
            if "has been closed" not in str(e):
                raise

    def _http(self, route, req, html, ip=AP_IP):
        self.peer = ip
        from urllib.parse import urlsplit
        path = urlsplit(req.url).path or "/"
        if path == "/__sim_tick":                   # the model's clock, see later()
            self.tick()
            return route.fulfill(status=204)
        if path in ("/", ""):
            return route.fulfill(body=html, content_type="text/html")
        if path.startswith("/api/status"):
            self.http_status_calls += 1
            return route.fulfill(json=self.status())
        if path.startswith("/api/ping"):
            return route.fulfill(json={"status": "ok", "reply": "pong"})
        if path.startswith("/api/scan"):
            # scanAllowed(): from the AP always; over the LAN only with the PIN, or
            # when the board is on no network at all.
            if self.phone_on_lan:
                ok = (self._pin_check(req.headers.get("x-auth", "")) and not self.pin_locked()) if self.pin \
                    else self.sta["phase"] != "online"
                if not ok:
                    return route.fulfill(status=403, json={"status": "error", "reply": "lan_locked",
                                         "message": "Sign in with the access PIN to scan over your home network."
                                         if self.pin else "Set an access PIN before scanning over your home network."})
            return route.fulfill(json=self._scan())
        if path.startswith("/api/companion") and req.method == "POST":
            with self.lock:
                code, r = self.comp.http(req.post_data or "", ip)
            return route.fulfill(status=code, json=r)
        if path.startswith("/api/command"):
            try:
                body = json.loads(req.post_data or "{}")
            except json.JSONDecodeError:
                return route.fulfill(json={"status": "error", "message": "Invalid JSON"})
            with self.lock:
                self.log.append(("http", body))
            if self.pin and body.get("cmd") not in ("auth", "ping"):
                tok = body.get("token", "")
                ok = bool(tok) and not self.pin_locked() and self._pin_check(tok)
                if not ok:
                    r = {"status": "error", "reply": "auth_required", "message": "Access PIN required"}
                    if self.pin_locked():
                        r["retry_in"] = self.pin_remaining()
                    return route.fulfill(json=r)
            replies = self.handle(body, "http", ip=ip)
            return route.fulfill(json=replies[0] if replies else {})
        return route.fulfill(status=404, json={"status": "error", "message": "Not found. Dashboard at / or API at /api/command"})

    def _ws(self, ws, ip=AP_IP):
        # The WebSockets library has WS_MAX slots (8, from hid_fi/build_opt.h);
        # with all taken it closes a new connection at once, before it opens.
        full = sum(1 for k in self.sockets if k["open"]) >= self.ws_max
        if self.refusing or full:                  # e.g. the phone has not rejoined the new AP yet
            # A real network failure: hand the socket to the actual host, which
            # does not exist (hidfi.test), so the browser fails the connection
            # itself and fires onerror, as it does when a board is out of reach.
            self.refused += 1
            try:
                ws.connect_to_server()
            except Exception:
                pass
            return
        # Everything the board says to a page is kept, so a test can prove what
        # never travels over WiFi (the board's WiFi password, a stored secret).
        _send = ws.send

        def recorded(m):
            self.outbox.append(m if isinstance(m, str) else "")
            return _send(m)
        try:
            ws.send = recorded
        except Exception:
            pass
        sock = {"ws": ws, "authed": not self.pin, "open": True, "ip": ip, "opened": self.now()}
        with self.lock:
            self.sockets.append(sock)
        if self.pin:
            ws.send(json.dumps({"status": "error", "reply": "auth_required"}))
            # dropUnsignedSockets(): not signed in by the deadline, the board closes it
            def drop_if_unsigned():
                if sock["open"] and not sock["authed"] and self.pin:
                    sock["open"] = False
                    self.dropped_unsigned += 1
                    with self.lock:
                        if sock in self.sockets:
                            self.sockets.remove(sock)
                    ws.close(code=1000, reason="did not sign in")
            self.later(self.auth_deadline, drop_if_unsigned)

        def on_message(msg):
            if not sock["open"]:
                return
            if isinstance(msg, (bytes, bytearray)):
                return self._binary(sock, bytes(msg))
            if len(msg.encode()) > 4096:              # WS_TEXT_MAX in hid_fi.ino
                return ws.send(json.dumps({"status": "error", "message": "Command too large"}))
            try:
                body = json.loads(msg)
            except json.JSONDecodeError:
                return ws.send(json.dumps({"status": "error", "message": "Invalid JSON"}))
            with self.lock:
                self.log.append(("ws", body))
                self.peer = ip
            if self.pin and not sock["authed"] and body.get("cmd") not in ("auth", "ping"):
                r = {"status": "error", "reply": "auth_required", "message": "Access PIN required"}
                if self.pin_locked():
                    r["retry_in"] = self.pin_remaining()
                return ws.send(json.dumps(r))
            for r in self.handle(body, "ws", sock, ip=ip):
                ws.send(json.dumps(r))
            self._after(body)

        ws.on_message(on_message)

        def on_close(*_):
            sock["open"] = False
        try:
            ws.on_close(on_close)
        except Exception:
            pass

    def _binary(self, sock, data):
        op = data[0]
        if op == 4 and len(data) >= 5:                    # PING is answered even before auth
            return sock["ws"].send(bytes([0x81]) + data[1:5])
        if not sock["authed"]:
            return
        if self._lan_locked():                         # wsFromLan && no PIN && on a network
            return
        with self.lock:
            if op == 1 and len(data) >= 7:
                dx, dy, wh, pan = struct.unpack("<hhbb", data[1:7])
                self.log.append(("ws", ("move", dx, dy, wh, pan)))
            elif op == 2 and len(data) >= 4:
                self.log.append(("ws", ("button", data[1], data[2], data[3])))
            elif op == 3 and len(data) >= 5:
                self.log.append(("ws", ("abs",) + struct.unpack("<HH", data[1:5])))
            elif op == 5 and len(data) >= 10:
                self.log.append(("ws", ("gamepad",) + tuple(data[1:10])))
            elif op == 6 and len(data) >= 3:                 # [op][u16 usage] - firmware: len >= 3
                self.log.append(("ws", ("consumer", struct.unpack("<H", data[1:3])[0])))
            elif op == 7 and len(data) >= 3:
                self.log.append(("ws", ("key", bool(data[1]), data[2:].decode("utf-8", "replace"))))
            else:
                self.log.append(("ws", ("unknown", op, data.hex())))

    def _after(self, body):
        """Side effects the firmware performs after replying: reboots, AP restart."""
        c = body.get("cmd")
        if c in ("pointer_mode", "gamepad_enable") and getattr(self, "_reboot_pending", False):
            self._reboot_pending = False
            self.later(0.6, self.reboot)
        if c == "ap_configure" and getattr(self, "_ap_restart_pending", False):
            self._ap_restart_pending = False
            if self.refuse_after_ap:
                self.refusing = True
            self.later(0.3, self.drop_all)

    def drop_all(self):
        with self.lock:
            socks, self.sockets = list(self.sockets), []
        for s in socks:
            s["open"] = False
            s["ws"].close(code=1006, reason="board restarted")   # code given: Playwright needs it

    def enter_recovery(self, window_s=300):
        """BOOT held 8 s and let go: the restart into recovery mode."""
        self.reboot()
        self.recovery, self.recovery_until = True, self.now() + window_s

    def fresh(self):
        """Nothing set up (hid_fi.ino boardIsFresh): no PIN, no home network, no
        paired computer, nothing in the vault."""
        return not self.pin and not self.nets and not self.comp.paired and not self.vault

    def _reset_waiting(self):
        r = self.reset_req
        if r and r["state"] == "waiting" and self.now() - r["at"] >= 120:
            r["state"] = "gone"
        return bool(r) and r["state"] == "waiting"

    def factory_wipe(self):
        """factoryWipe(): everything a person set up; the board's own name and
        WiFi password, and the update journal, stay."""
        self.pin, self.vault_pin = None, ""
        self.vault, self.pcs, self.macros, self.ui = {}, {}, {}, ""
        self.comp.paired = []
        self.nets = []
        self.sta = {"phase": "idle", "ssid": "", "ip": "", "error": "", "ip_mode": "dhcp", "since": 0.0, "want_ip": ""}
        self.host_manual = None
        self.unicode = {"mac": False, "linux": False}
        self.power_mode, self.ap_auto_off = "balanced", False
        self.board_name = ""                       # hid_cfg "bname" (a factory reset clears it)
        self.type_cps, self.type_rhythm = 0, False            # typing pace (type_settings)
        self.typing = None                                    # text still typing: total/bytes/paused
        self.pointer_mode, self.gamepad, self.verbose, self.ap_share = "relative", False, False, False
        self.ap_ssid = self.ap_ssid_own
        if len(self.ap_genpw) >= 8:
            self.ap_pass, self.ap_open = self.ap_genpw, False
        self.ota["auto"], self.ota["auto_security"] = True, False
        self.wiped += 1

    def open_reset_link(self, pc_id, token, window_s=60):
        """compReset accepted: the restart into the paired-reset link."""
        self.reboot()
        self.recovery, self.recovery_until = True, self.now() + window_s
        self.reset_boot, self.reset_pc, self.reset_tok, self.reset_tok_live = True, pc_id, token, True

    def reboot(self):
        if self.refuse_after_reboot:   # stuck in the bootloader, or a bad cable
            self.refusing = True
        self.boots += 1
        self.recovery = False          # the flag is read and cleared at boot: a restart closes recovery
        self.reset_boot, self.reset_tok_live = False, False
        self.reset_req = None          # RAM only
        self.t0 = self.now()
        # Pairing requests live in RAM (hid_fi/companion.h); pairings are in NVS.
        self.comp.pending = []
        self._reset_pin_guards()
        self.wiggle = None
        self.drop_all()

    # ---- the command surface ----------------------------------------------------------------
    # Wrong-PIN lockout per device (the firmware's PinGuard table), plus a budget
    # across the whole home network. The board's own AP is never under the budget.
    def _reset_pin_guards(self):
        self.guards, self.lan_fails, self.lan_window, self.lan_lock_until = {}, 0, 0.0, 0.0

    def _guard(self, ip):
        return self.guards.setdefault(ip or "", _Lock(self))

    @staticmethod
    def _on_ap(ip):
        return bool(ip) and ip.startswith("192.168.4.")

    def pin_locked(self, ip=None):
        ip = self.peer if ip is None else ip
        lan = not self._on_ap(ip) and self.lan_lock_until > self.now()
        return lan or self._guard(ip).locked()

    def pin_remaining(self, ip=None):
        ip = self.peer if ip is None else ip
        r = int(self.lan_lock_until - self.now()) + 1 if (not self._on_ap(ip) and self.lan_lock_until > self.now()) else 0
        return max(r, self._guard(ip).remaining())

    def _pin_check(self, tok):
        g = self._guard(self.peer)
        if self.pin and tok == self.pin:
            g.ok()
            return True
        g.fail()
        if not self._on_ap(self.peer):
            if self.now() - self.lan_window > LAN_FAIL_WINDOW:
                self.lan_window, self.lan_fails = self.now(), 0
            self.lan_fails += 1
            if self.lan_fails >= LAN_FAIL_BUDGET:
                self.lan_lock_until = self.now() + LAN_LOCK
        return False

    def _vault_gate(self):
        return self.vault_pin or self.pin

    def _vault_open(self, body):
        if not self._vault_gate():
            return {"status": "error", "reply": "vault_locked",
                    "message": "Set an access PIN first. Without one the vault would guard nothing."}
        if self.vlock.locked():
            return {"status": "error", "reply": "vault_locked", "retry_in": self.vlock.remaining(), "message": "Too many wrong PINs"}
        if body.get("pin", "") == self._vault_gate():
            self.vlock.ok()
            return None
        self.vlock.fail()
        r = {"status": "error", "reply": "vault_denied", "message": "PIN required"}
        if self.vlock.locked():
            r["retry_in"] = self.vlock.remaining()
        return r

    def _scan(self):
        self.scan_calls += 1
        if self.sta["phase"] == "connecting":
            return {"status": "ok", "reply": "scan", "scanning": False, "busy": True,
                    "message": "Still joining a network. Scanning will work once that finishes."}
        if self.scan_calls == 1:
            return {"status": "ok", "reply": "scan", "scanning": True}
        return {"status": "ok", "reply": "scan", "scanning": False, "count": len(self.networks), "networks": self.networks}

    def _tick_sta(self):
        s = self.sta
        if s["phase"] == "connecting" and self.now() - s["since"] > 1.5:
            if s["ssid"] in self.join_succeeds:
                s["phase"] = "online"
                s["ip"] = s["want_ip"] or "192.168.1.77"
                self.net["last_ip"] = s["ip"]
                self._net_worked(s["ssid"])
            else:
                s["phase"] = "failed"
                s["error"] = "Wrong password, or the network refused the board"

    # ---- saved networks (netLoad / netSave / staSuperviseScan) ------------------------
    def _net_add(self, ssid, password, static=False):
        row = next((n for n in self.nets if n["ssid"] == ssid), None)
        if row is None:
            if len(self.nets) == 5:
                self.nets.pop()                     # the oldest makes room
            row = {"ssid": ssid, "password": password, "proven": False, "static": static, "refused": False}
        else:
            self.nets.remove(row)
            if row["password"] != password:
                row["proven"] = False
            row.update(password=password, static=static, refused=False, pw_refused=False)
        self.nets.insert(0, row)

    def _net_worked(self, ssid):
        row = next((n for n in self.nets if n["ssid"] == ssid), None)
        if row:
            self.nets.remove(row)
            row.update(proven=True, refused=False)
            self.nets.insert(0, row)

    # ---- net_logic.h, the same rules (checked against it in tests/unit/test_net_logic.py)
    WORKABLE, LOOK_S = -85, 300
    MDNS = "esp-hid-da1a2c"

    def _users(self):
        return [i for i, n in enumerate(self.nets) if n.get("used") or n.get("computer")]

    def prefer(self, row, now, force, asker):
        """wifiPreferCore (hid_fi.ino): the dashboard's wifi_prefer and the Companion's bring (D-14)."""
        OK = lambda reply, **kw: dict({"status": "ok", "reply": reply}, **kw)
        ssid = row["ssid"]
        # D-10: moving now cuts off anyone else right on the board's network - asked first.
        if now and not force:
            others = sum(1 for k in self.sockets if k is not asker and k["open"] and k.get("authed") and k.get("on_link"))
            others += self.others_on_link
            if others:
                return OK("wifi_prefer", ssid=ssid, busy=True, using=others)
        self.use_count += 1
        row["used"] = self.use_count
        for n in self.nets:
            n["computer"] = n is row
        row["tried"] = False
        cur = next((i for i, n in enumerate(self.nets) if n["ssid"] == self.sta["ssid"]), None)
        on_it = self.sta["phase"] == "online" and cur is not None and self._same(cur, self.nets.index(row))
        if not on_it and now and row["ssid"] in self.air:
            self.sta.update(ssid=row["ssid"])
            self.net_why = "preferred"
            for c in self.comp.paired:            # staCameOnline: nobody is right on a new network yet (D-14)
                c["on_link"] = False
        return OK("wifi_prefer", ssid=ssid, on_it=on_it)

    def net_preferred(self):
        """netPreferred(): the paired computer's network, else the one used most recently."""
        u = self._users()
        return max(u, key=lambda i: (bool(self.nets[i].get("computer")), self.nets[i].get("used", 0), -i)) if u else None

    def _same(self, a, b):
        """netSameNet: one subnet and one router (D-16; a router not learned splits nothing)."""
        if a == b:
            return True
        A, B = self.nets[a], self.nets[b]
        if not A.get("subnet") or A.get("subnet") != B.get("subnet"):
            return False
        return not A.get("gw") or not B.get("gw") or A.get("gw") == B.get("gw")

    def _best_of(self, p):
        c = [(self.air[n["ssid"]], -i) for i, n in enumerate(self.nets)
             if not n["refused"] and not n.get("pw_refused") and self._same(i, p) and n["ssid"] in self.air]
        return (-max(c)[1], max(c)[0]) if c else (None, None)

    def net_choose(self):
        """netChoose(): (index, why) or (None, "")."""
        p = self.net_preferred()
        if p is not None:
            i, r = self._best_of(p)
            if i is not None and r >= self.WORKABLE:
                return i, "preferred"
        for allow_tried in (False, True):
            c = [(self.air[n["ssid"]], -i) for i, n in enumerate(self.nets)
                 if not n["refused"] and (allow_tried or (not n.get("tried") and not n.get("pw_refused"))) and n["ssid"] in self.air]
            if c:
                return -max(c)[1], "strongest"
        return None, ""

    def net_move(self, here_s, owner_now=False):
        """netMoveFrom() for the network the board is on: (ssid it would move to, why) or (None, "")."""
        cur = next((i for i, n in enumerate(self.nets) if n["ssid"] == self.sta["ssid"]), None)
        if cur is None or owner_now:
            return None, ""
        p = self.net_preferred()
        if p is not None and not self._same(cur, p):
            i, r = self._best_of(p)
            if i is not None and r >= self.WORKABLE:
                return self.nets[i]["ssid"], "coming_home"
        if p is not None:                              # D-15: the preferred one away
            cur_last = max((n.get("used", 0) for i, n in enumerate(self.nets) if self._same(i, cur)), default=0)
            homes = [i for i, n in enumerate(self.nets) if n.get("used", 0) > cur_last
                     and not self._same(i, p) and not self._same(i, cur)]
            for h in sorted(homes, key=lambda i: -self.nets[i]["used"]):
                i, r = self._best_of(h)
                if i is not None and r >= self.WORKABLE:
                    return self.nets[i]["ssid"], "coming_home"
        if any(self._same(i, cur) for i in self._users()) or here_s < self.LOOK_S:
            return None, ""
        c = [(self.air[n["ssid"]], -i) for i, n in enumerate(self.nets)
             if not n["refused"] and not n.get("tried") and not n.get("pw_refused") and not self._same(i, cur) and n["ssid"] in self.air]
        return (self.nets[-max(c)[1]]["ssid"], "looking") if c else (None, "")

    def net_check(self, here_s, owner_now=False):
        """netMaybeMove(): the look while online; moving tells the pages, then joins."""
        to, why = self.net_move(here_s, owner_now)
        if to is None:
            return None
        frm = self.sta["ssid"]
        if why == "looking":
            next(n for n in self.nets if n["ssid"] == frm)["tried"] = True
        self._push({"event": "wifi_moving", "from": frm, "to": to, "why": why})
        self.net_search()
        return self.sta["ssid"]

    def owner_here(self, computer=False):
        """netOwnerHere(): an owner device reached the board over the network it is on."""
        with self.lock:
            if self.sta["phase"] != "online":
                return
            row = next((n for n in self.nets if n["ssid"] == self.sta["ssid"]), None)
            if row is None:
                return
            if not row.get("used") or row.get("used") != self.use_count:
                self.use_count += 1
                row["used"] = self.use_count
            if computer and not row.get("computer"):
                for n in self.nets:
                    n["computer"] = False
                row["computer"] = True
            row["tried"] = False

    def net_search(self):
        """staSuperviseScan(): netChoose() over the saved networks in range, or away."""
        with self.lock:
            self.scans += 1
            i, why = self.net_choose()
            if i is None:
                self.away = True
                self.sta.update(phase="reconnecting", ip="", error="No saved network in range.")
                return None
            self.away = False
            self.net_why = why
            best = self.nets[i]
            ip = self.net["last_ip"] or "192.168.1.77"
        self.net_back(ip)
        with self.lock:
            self.sta.update(ssid=best["ssid"])
            self._net_worked(best["ssid"])
        return best["ssid"]

    # ---- the home network having a bad night (scenarios drive these) -----------------
    def finish_typing(self):
        """The text still typing is all typed: type_done, as typer.h's DONE."""
        if self.typing:
            job, self.typing = self.typing, None
            self._push({"event": "type_done", "typed": job["total"], "skipped": job["skipped"]})

    # ---- D-24 terminal tasks: what the computer sends back, as a scenario says ------------------------------------
    def _term_event(self, phase, **kw):
        if self.term:
            self._push(dict({"event": "term", "phase": phase, "title": self.term["title"]}, **kw))

    def _term_end(self, phase, **kw):
        if self.term:
            t = self.term
            self._push(dict({"event": "term", "phase": phase, "title": t["title"], "lines": t["lines"],
                             "truncated": False, "ms": int((self.now() - t["at"]) * 1000)}, **kw))
            self.term = None

    def term_typed(self):
        """A slow computer (term_slow) has finished taking the typing."""
        with self.lock:
            self._term_event("typed")

    def term_output(self, lines, code=None):
        """The computer ran it: HIDFI-OUT, each line, and (with a code) HIDFI-END."""
        with self.lock:
            if not self.term:
                return
            if not self.term["started"]:
                self.term["started"] = True
                self._term_event("running")
            if lines:                       # one batch, as term_task.h termFlush() sends them
                self.term["lines"] += len(lines)
                self._term_event("out", lines=list(lines))
            if code is not None:
                self._term_end("done", code=code)

    def agent_used(self, who, cmd="type"):
        """The paired computer's AI got a command through the agent link (agent_link.h agentLine)."""
        with self.lock:
            self.agent_who, self.agent_used_at = who, self.now()
            self._push({"event": "agent_use", "who": who, "cmd": cmd})

    def term_garbled(self, retried):
        """The computer said the fast typing arrived changed: the board retypes once, slowly (retried=False), or
        gives up after that (retried=True) - nothing ran either way."""
        with self.lock:
            if not self.term:
                return
            if not retried:
                self.term["started"] = False
                self._term_event("retrying")
            else:
                self._term_end("garbled")

    def term_silence(self):
        """Nothing came back before the time ran out (no terminal, a locked screen, keys elsewhere)."""
        with self.lock:
            if self.term:
                self._term_end("timeout" if self.term["started"] else "no_result")

    def _after_reply(self, fn):
        self.later(0.05, fn)                # after the reply, as the firmware sends it before typing

    def _push(self, ev):
        """wsTell(): to the pages that have signed in, and to nobody else."""
        for k in list(self.sockets):
            if k["open"] and k["authed"]:
                try:
                    k["ws"].send(json.dumps(ev))
                except Exception:
                    pass

    def net_drop(self, reason="BEACON_TIMEOUT"):
        """staWentAway(): the router let the board go; it keeps the AP up and rejoins."""
        with self.lock:
            self.sta.update(phase="reconnecting", ip="")
            self.net.update(drops=self.net["drops"] + 1, down_since=self.now(), reason=reason)

    def net_back(self, ip=None):
        """staCameOnline(): back on the network - at the same address, or a new one."""
        with self.lock:
            ip = ip or self.net["last_ip"] or "192.168.1.77"
            changed = bool(self.net["last_ip"]) and ip != self.net["last_ip"]
            if changed:
                self.net.update(prev_ip=self.net["last_ip"], changes=self.net["changes"] + 1)
            self.net.update(last_ip=ip, down_since=None, reason="")
            self.sta.update(phase="online", ip=ip)
            ev = {"event": "sta_online", "ip": ip, "changed": changed, "mdns": "esp-hid-da1a2c"}
            if changed:
                ev["prev_ip"] = self.net["prev_ip"]
        self._push(ev)

    def handle(self, b, transport="serial", sock=None, ip=None, link=False):
        """link: the serial arrives on the native USB recovery link, not the COM port."""
        self.tick()
        with self.lock:
            self.via_link = link and transport == "serial"
            self.peer = ip if transport != "serial" else None
            self.cmd_count += 1
            self._tick_sta()
            if b.get("cmd") in self.swallow:
                self.swallow.discard(b.get("cmd"))
                return []
            r = self._dispatch(b, transport, sock)
        return [] if r is None else [r]

    LAN_SAFE = ("status", "ping", "wifi_status", "set_auth", "auth", "ui_get")

    def _lan_locked(self):
        """processCommand(): a phone reaching the board over the home network, with no
        PIN set, is refused everything but reading and setting a PIN. Since v3.9 the
        socket's binary frames (keys, pointer, buttons, media) are dropped the same
        way (wsFromLan in onWsEvent); before, they went straight through."""
        return self.phone_on_lan and not self.pin and self.sta["phase"] == "online"

    # ---- actions for agents (handleDo / handleActions / handleOpen / handleSteps) ---------
    def _os_of(self, b):
        o = b.get("os", "")
        return o if o in ACTION_COL else self.host_os()

    @staticmethod
    def knows_key(name):
        """miniKnows() in the firmware: a name of its list, or one plain character."""
        return name in _key_names() or (len(name) == 1 and ord(name) < 128)

    @staticmethod
    def _keys(name, os_):
        row = ACTIONS.get(name)
        return None if row is None else row[ACTION_COL.get(os_, 2)]   # unknown host: Windows keys

    def _agent(self, c, b, OK, E):
        os_ = self._os_of(b)
        osname = os_ if os_ in ACTION_COL else "unknown"
        if c == "actions":
            col = ACTION_COL.get(os_, 2)
            if b.get("keys"):
                a = {n: r[col] for n, r in ACTIONS.items() if r[col]}
            else:
                a = " ".join(n for n, r in ACTIONS.items() if r[col])
            return OK("actions", os=osname, a=a, also=ALSO)
        if c == "do":
            name = b.get("a") or b.get("action") or ""
            k = self._keys(name, os_)
            if k is None:
                return E("Not an action. {\"cmd\":\"actions\"} lists them.", reply="unknown_action")
            if not k:
                return E("No equivalent on this computer's OS", reply="no_equivalent", os=osname)
            if self.kb.missing_key(k):
                return self.kb.no_key(k)
            self.actions_done.append((name, k))
            return OK("done", a=name, keys=k, os=osname)
        if c == "open":
            if self.kb.cannot(b.get("app") or ("" if os_ == "mac" else b.get("run")) or ""):
                return self.kb.cannot_type(False, None)
            if b.get("app"):
                self.actions_done.append(("open", b["app"]))
                return OK("opened", via={"mac": "spotlight", "linux": "overview"}.get(os_, "start"), os=osname)
            if b.get("run"):
                if os_ == "mac":
                    return E("macOS has no run box - use app", reply="no_equivalent", os=osname)
                self.actions_done.append(("run", b["run"]))
                return OK("opened", via="run", os=osname)
            return dict(E("Give app (a name, as in the OS's search) or run (a command or URL)"), os=osname)
        # steps
        st = b.get("s")
        if not isinstance(st, list) or not 1 <= len(st) <= 32:
            return E("s is an array of 1 to 32 steps")
        waited = 0
        for i, ln in enumerate(st):
            verb, _, arg = str(ln).partition(" ")
            bad = None
            if verb == "do":
                k = self._keys(arg, os_)
                bad = "unknown action" if k is None else ("no equivalent on this OS" if not k else None)
                if not bad and self.kb.missing_key(k):
                    bad = "the computer's keyboard has no key for it"
            elif verb in ("open", "run", "type") and arg and not (verb == "run" and os_ == "mac") and self.kb.cannot(arg):
                bad = "the computer's keyboard cannot type these letters now"
            elif verb == "open":
                bad = None if arg else "open needs an app name"
            elif verb == "run":
                bad = None if (arg and os_ != "mac") else "run needs a line, and not on macOS"
            elif verb == "key":
                bad = None if arg else "key needs a combo"
                if arg and self.kb.missing_key(arg):
                    bad = "the computer's keyboard has no key for it"
            elif verb in ("type", "click"):
                pass
            elif verb == "wait":
                try:
                    ms = max(0, min(5000, int(arg)))
                except ValueError:
                    ms = 0
                if waited + ms > 10000:
                    bad = "more than 10 s of waiting"
                waited += ms
            else:
                bad = "unknown step"
            if bad:
                return E(bad, reply="steps_stopped", at=i, done=i)
            self.actions_done.append(("step", ln))
        return OK("steps_done", done=len(st), os=osname)

    def _dispatch(self, b, transport, sock):
        c = b.get("cmd")
        E = lambda msg, **kw: dict({"status": "error", "message": msg}, **kw)
        OK = lambda reply, **kw: dict({"status": "ok", "reply": reply}, **kw)
        if c in self.fail_next:            # a scenario asked for this one to be refused
            return E(self.fail_next.pop(c))
        if transport in ("ws", "http") and c not in self.LAN_SAFE and self._lan_locked():
            return {"status": "error", "reply": "lan_locked",
                    "message": "Set an access PIN before using this board over your home network. "
                               "Every device on that network can reach it, not just people in radio range."}

        if getattr(self, "via_link", False) and self.reset_boot and c not in ("status", "ping", "factory_reset", "recovery_exit"):
            return E("This link was opened for a factory reset only", reply="not_allowed")
        if c == "status":
            return self.status()
        if c in ("companion_list", "companion_pair", "companion_unpair", "screen_ticket", "wol"):
            return self.comp.command(c, b, transport)
        if c == "ping":
            return OK("pong", uptime=int(self.now() - self.t0), hid_ready=True, wifi_connected=self.sta["phase"] == "online",
                      cmd_count=self.cmd_count, pc_state=self.pc_state, wiggle_active=self.wiggle is not None)
        if c == "echo":
            d = b.get("data", "")
            return OK("echo", data=d, length=len(d.encode()))
        if c == "auth":
            if not self.pin:
                return OK("auth_ok", message="No PIN configured")
            if transport != "serial" and self.pin_locked():
                return E("Too many wrong PINs", reply="auth_locked", retry_in=self.pin_remaining())
            if self._pin_check(b.get("token", "")):
                if sock:
                    sock["authed"] = True
                # D-10: only a page opened by the board's .local name is right on its
                # network; one opened by address may be routed in (net_here says later).
                if transport != "serial" and self.peer and not str(self.peer).startswith("192.168.4.") \
                        and str(b.get("host", "")).lower() == self.MDNS + ".local":
                    if sock:
                        sock["on_link"] = True
                    self.owner_here()
                return OK("auth_ok")
            r = E("Wrong PIN", reply="auth_failed")
            if self.pin_locked():
                r["retry_in"] = self.pin_remaining()
            return r
        if c == "set_auth":
            tk = b.get("token", "")
            if 0 < len(tk) < 4:
                return E("PIN must be at least 4 characters (or empty to disable)")
            if transport != "serial" and not self.pin and tk:
                given = b.get("ap_password", "")
                ok = (given == self.ap_pass) if not self.ap_open else self._on_ap(self.peer)
                if not ok:
                    msg = (("That is not this board's WiFi password." if given else
                            "Enter this board's WiFi password to set the first PIN.") if not self.ap_open else
                           "This board's WiFi is open. Connect to it to set the first PIN.")
                    return E(msg, reply="ap_password_required")
            wipe = not self.vault_pin and not (self.pin and b.get("old") == self.pin) and bool(self.vault)
            if wipe:
                self.vault.clear()
            # companion.h: a PIN set without the old one removes every paired computer.
            wipe_pairs = not (self.pin and b.get("old") == self.pin) and bool(self.comp.paired)
            if wipe_pairs:
                self.comp.wipe()
            self.pin = tk
            for s in self.sockets:
                s["authed"] = not tk
            if tk and sock:
                sock["authed"] = True
            return OK("auth_set", auth_set=bool(tk), vault_wiped=wipe, pairings_wiped=wipe_pairs)

        # --- keyboard -------------------------------------------------------------------
        if c == "type":
            t = b.get("text", "")
            if not t:
                return E("No text provided")
            from support.corpus import expect
            off, osk, _on, nsk = expect(t.encode())
            uni = self.unicode.get(self.host_os(), False)
            skipped = nsk if uni else osk
            enter = bool(b.get("enter"))
            # typer.h: answered at once, typed from loop() at the pace; more text goes after it
            job = self.typing or {"total": 0, "bytes": 0, "paused": False, "skipped": 0}
            nbytes = len(t.encode()) + (1 if enter else 0)
            if len(t.encode()) > 4096:
                return {"status": "error", "reply": "typed", "error": "too_long",
                        "message": "Too long to type at once: up to 4096 bytes"}
            if not uni:                          # D-56: printable characters on no key of the computer's layout
                n = self.kb.now()
                skipped += sum(1 for ch in t if n and "!" <= ch <= "~" and ch not in n[0])
            if b.get("whole"):                   # letters that only look like a phone's quotes
                skipped += sum(ch in "\u02bc\u00b4" for ch in t)
            if skipped and b.get("whole"):
                return {"status": "error", "reply": "typed", "error": "not_whole", "skipped": skipped,
                        "message": "Some of these characters are on no key of the computer's keyboard: nothing was typed"}
            if job["bytes"] + nbytes > 4096:
                return {"status": "error", "reply": "typed", "error": "too_much", "left": job["total"],
                        "message": "Still typing the text before - wait for it, or stop it"}
            job["total"] += len(t) + (1 if enter else 0)
            job["bytes"] += nbytes
            job["skipped"] += skipped
            self.typing = job
            r = OK("typed", length=len(t.encode()), skipped=skipped, enter=enter, queued=job["total"], cps=self.type_cps)
            if not self.type_cps:
                self.finish_typing()                          # the board's own pace: done at once
            return r
        if c == "type_settings":
            if "cps" in b:
                v = b["cps"]
                if not isinstance(v, int) or isinstance(v, bool) or not 0 <= v <= 60:
                    return {"status": "error", "reply": "type_settings", "message": "cps is 0 (the board's own pace) or 1 to 60"}
                self.type_cps = v
            if "rhythm" in b:
                self.type_rhythm = bool(b["rhythm"])
            return OK("type_settings", cps=self.type_cps, rhythm=self.type_rhythm)
        if c == "type_pause":
            on = bool(b.get("on", True)) and self.typing is not None       # only while something types
            if self.typing:
                self.typing["paused"] = on
            return OK("type_pause", paused=on, left=self.typing["total"] if self.typing else 0)
        if c == "type_stop":
            left = self.typing["total"] if self.typing else 0
            self.typing = None
            return OK("type_stop", dropped=left)
        if c == "press":
            k = b.get("keys", "")
            if not k:
                return E("No keys specified")
            if self.kb.missing_key(k):
                return self.kb.no_key(k)
            r = OK("pressed", keys=k)
            unknown = [t for t in (p.strip().upper() for p in k.split("+")) if t
                       and t not in _key_names() and not (len(t) == 1 and ord(t) < 0x80)]
            if unknown:
                r["unknown"] = unknown
            return r
        if c == "internet_share":
            online = self.sta["phase"] == "online"
            if "on" in b:
                if b["on"] and transport != "serial" and not self.pin:
                    return E("Set an access PIN first: sharing lets anything on the board's WiFi reach your "
                             "home network.", reply="pin_required")
                self.ap_share = bool(b["on"])
            r = OK("internet_share", on=self.ap_share, active=self.ap_share and online)
            if self.ap_share and not online:
                r["waiting_for"] = "the home network"
            return r
        if c == "net_fault":
            if transport != "serial":
                return E("Network tests run over the USB cable only", reply="usb_only")
            kind = b.get("kind", "")
            if kind not in ("drop", "vanish", "ap_off", "ip_was", "clear"):
                return E("kind is drop, vanish, ap_off, ip_was or clear")
            r = OK("net_fault", kind=kind)
            if kind == "vanish":
                r["s"] = max(5, min(600, int(b.get("s", 30))))
            return r
        if c == "link_check":
            # D-29: the router check (its rules are proven in tests/unit/test_link_check.py, the
            # rejoin on the real board in tests/board/test_link_check_hw.py); the model keeps the
            # reply's shape and the USB-only rule for the test knobs.
            lc = self.__dict__.setdefault("link", {"armed": False, "misses": 0, "heals": 0, "fast": False, "deaf": False})
            if ("fast" in b or "deaf_s" in b) and transport != "serial":
                return E("Network tests run over the USB cable only", reply="usb_only")
            if "fast" in b:
                lc["fast"] = bool(b["fast"])
            if "deaf_s" in b:
                lc["deaf"] = int(b.get("deaf_s") or 0) > 0
            return OK("link_check", **lc)
        if c == "mini_status":
            # The Core of a home of Minis (hid_fi/mini.h). The model has no radio: a board without a home.
            return OK("mini_status", possible=True, running=False, home=False, core=-1, radio=False, channel=6, nodes=0,
                      there=0, entries=0, unsaved=False, saves=0, acts=0, refused=0, radio_peers=0, cable_lost=0, sent_lost=0, pieces=0, pieces_lost=0,
                      erase_ms_max=0, write_us_max=0, answer_us_max=0, stack_free=0, heap=160000)
        if c in ("mini_list", "mini_name", "mini_key", "mini_remove", "mini_set"):
            # The Minis of this home (hid_fi/mini.h). self.minis: None on a board without a home, else
            # {"core", "unsaved", "blind", "busy": answers still to refuse, "nodes": as mini_list gives them}.
            home = self.minis
            if home is None:
                if c == "mini_list":
                    return OK(c, home=False)
                return E("This board is not the Core of a home", reply=c, home=False)
            if home.get("busy", 0) > 0:
                home["busy"] -= 1
                return E("Busy for a moment", reply=c, busy=True)
            nodes = sorted(home["nodes"], key=lambda n: n["node"])
            if c == "mini_list":
                rest = [n for n in nodes if n["node"] >= int(b.get("from", 1))]
                r = OK(c, home=True, core=home["core"], unsaved=home["unsaved"], total=len(nodes), blind=home["blind"],
                       nodes=json.loads(json.dumps(rest[:6])))
                if len(rest) > 6:
                    r["next"] = rest[6]["node"]
                if int(b.get("from", 1)) <= 1:
                    # who can understand speech now, and what became of the last orders of a page; an order is
                    # answered by the thing itself, so the list says it one question later (home["slow"]: that many later)
                    r.update(computers=home.get("computers", 1), phrases=home.get("phrases", 0))
                    if home.get("program"):
                        r["program"] = home["program"]
                    for o in home.setdefault("orders", []):
                        if o["wait"] > 0:
                            o["wait"] -= 1
                            continue
                        if not o.get("told"):
                            o["told"] = True
                            n = next((n for n in home["nodes"] if n["node"] == o["node"]), None)
                            t = next((t for t in (n or {}).get("things", []) if t["no"] == o["thing"]), None)
                            o["why"] = home.get("why", 0) if n and n["is"] == "there" else 104
                            if not n or t is None:
                                o["why"] = 104
                            elif not o["why"]:
                                t["value"] = o["value"]
                    r["did"] = [{"id": o["id"], "node": o["node"], "thing": o["thing"], "ok": o["why"] == 0, "why": o["why"]}
                                for o in home["orders"][-12:] if o.get("told")]
                return r
            m = next((n for n in nodes if n["node"] == b.get("node", 0)), None)
            if c == "mini_name":
                name, room = b.get("name", ""), b.get("room", "")
                if m is None:
                    return E("This Mini is not in the home any more", reply=c)
                if not name:
                    return E("It needs a name", reply=c)
                if len(name.encode()) > 23 or len(room.encode()) > 23:
                    return E("Too long: 23 letters at most, fewer in some scripts", reply=c)
                m["name"], m["room"] = name, room
            elif c == "mini_set":
                t = next((t for t in (m or {}).get("things", []) if t["no"] == b.get("thing")), None)
                v = b.get("value")
                if t is None or not t.get("set") or not isinstance(v, int) or not t["from"] <= v <= t["to"] \
                        or (v - t["from"]) % t.get("step", 1):
                    return E("This cannot be set", reply=c)
                home["last"] = home.get("last", 0) + 1
                home.setdefault("orders", []).append({"id": home["last"], "node": m["node"], "thing": t["no"], "value": v,
                                                      "wait": home.get("slow", 0)})
                return OK(c, id=home["last"])
            elif c == "mini_key":
                keys = b.get("keys", "")
                if keys and not all(self.knows_key(t.strip()) for t in keys.upper().split("+") if t.strip()):
                    return E("This board does not know one of these keys", reply=c)
                t = next((t for t in (m or {}).get("things", []) if t["no"] == b.get("button") and t["kind"] == "button"), None)
                if t is None:
                    return E("This Mini has no such button", reply=c)
                t.pop("keys", None), t.pop("core", None)
                if keys:
                    t.update(keys=keys, core=home["core"])
            else:
                if m is None:
                    return E("This Mini is not in the home any more", reply=c)
                home["nodes"].remove(m)
            home["unsaved"] = True
            return OK(c)
        if c == "mini_leave":
            if transport != "serial":
                return E("Only over the USB cable", reply="mini_leave")
            return OK("mini_leave", home=False)
        if c == "net_sim":
            # Made-up networks for the board's scans (the firmware's decisions are proven on
            # the real board, tests/board/test_networks_rehearsed.py); the model keeps the
            # reply's shape and the USB-only rule.
            if transport != "serial":
                return E("Network tests run over the USB cable only", reply="usb_only")
            sim = getattr(self, "net_sim", None)
            asks = any(k in b for k in ("nets", "owners", "hide", "link_rssi", "speed", "restart"))
            if b.get("off"):
                sim = None
            elif asks:
                if sim is None:
                    if self.sta["phase"] != "online":
                        return E("Join a real network first", reply="net_sim")
                    sim = {"carrier": self.sta.get("ssid", ""), "owners": "", "hide": "", "link_rssi": 0, "speed": 1, "nets": []}
                if "nets" in b:
                    sim["nets"] = [{"ssid": n.get("ssid", ""), "rssi": max(-100, min(-1, int(n.get("rssi", -60)))),
                                    "same_net": bool(n.get("same_net")),
                                    "other_router": bool(n.get("other_router"))} for n in b["nets"][:4]]
                for k in ("owners", "hide"):
                    if k in b:
                        sim[k] = str(b[k])
                if "link_rssi" in b:
                    sim["link_rssi"] = max(-100, min(0, int(b["link_rssi"])))
                if "speed" in b:
                    sim["speed"] = max(1, min(60, int(b["speed"])))
            self.net_sim = sim
            r = OK("net_sim", on=sim is not None)
            if sim is not None:
                r.update(sim)
            if self.sta["phase"] == "online":
                r["network"] = self.sta.get("ssid", "")
            return r
        if c in ("do", "actions", "open", "steps"):
            return self._agent(c, b, OK, E)
        if c in ("key_down", "key_up"):
            k = b.get("key", "")
            if not k or (len(k) > 1 and not re.fullmatch(r"[A-Za-z0-9_]+", k)):
                return E("Unknown key", key=k)
            return OK(c, key=k)
        if c == "key_release_all":
            return OK("key_release_all")
        if c == "test_hid":
            return OK("test_hid", typed="HID OK")
        if c == "set_unicode":
            os_ = b.get("os", self.host_os())
            if os_ in ("mac", "macos", "linux"):
                self.unicode["mac" if os_.startswith("mac") else "linux"] = bool(b.get("on"))
                return OK("unicode_set", unicode_mac=self.unicode["mac"], unicode_linux=self.unicode["linux"])
            return E("Unicode typing works on mac or linux only")
        if c == "kb_layout":
            r = self.kb.cmd_layout(b)
            if r["status"] == "ok" and any(k in b for k in ("use", "places", "right")):
                self._push({"event": "kb_layout", **self.kb.fields()})
            return r
        if c == "kb_test":
            return self.kb.cmd_test()
        if c == "unicode_test":
            os_ = b.get("os", self.host_os())
            if os_ not in ("mac", "macos", "linux"):
                return E("Unicode typing works on mac or linux only")
            if (os_.startswith("mac") and self.host_detected in ("windows", "linux")) or (os_ == "linux" and self.host_detected == "mac"):
                return E("This computer looks like a PC - the macOS test would press Alt shortcuts here, so it was not sent"
                         if os_.startswith("mac") else "This computer looks like a Mac - the Linux test was not sent")
            return OK("unicode_test_sent", os="mac" if os_.startswith("mac") else "linux", sample="é\U0001F600")

        # --- pointer --------------------------------------------------------------------
        if c == "mouse_move":
            return OK("mouse_moved", dx=b.get("dx", 0), dy=b.get("dy", 0), wheel=b.get("wheel", 0), pan=b.get("pan", 0))
        if c == "mouse_click":
            return OK("mouse_clicked", button=b.get("button", "left"), count=b.get("count", 1), modifiers=b.get("modifiers", ""))
        if c in ("mouse_press", "mouse_release"):
            return OK({"mouse_press": "mouse_pressed", "mouse_release": "mouse_released"}[c], button=b.get("button", "left"))
        if c == "mouse_scroll":
            return OK("mouse_scrolled", amount=b.get("amount", 0), pan=b.get("pan", 0))
        if c == "mouse_abs":              # D-19: the absolute pointer always exists
            return OK("mouse_abs", x=max(0, min(32767, int(b.get("x", 0) or 0))), y=max(0, min(32767, int(b.get("y", 0) or 0))))
        if c == "pointer_mode":
            m = str(b.get("mode", "")).lower()
            if m not in ("relative", "absolute"):
                return E("Invalid mode (relative|absolute)")
            changed = m != self.pointer_mode
            self.pointer_mode = m                 # D-19: instant, both pointers always exist
            return OK("pointer_mode", mode=m, changed=changed, rebooting=False)
        if c == "wiggle":
            mode = b.get("mode", "single")
            if mode in ("interval", "timed") and self.wiggle and not b.get("force"):
                return E("A wiggle is already running — send wiggle_stop or pass force:true", reply="busy", wiggle_mode=self.wiggle["mode"])
            amp = max(1, min(100, int(b.get("amplitude", 5))))
            if mode == "single":
                return OK("wiggle_done", mode="single", amplitude=amp)
            if mode in ("interval", "timed"):
                self.wiggle = {"mode": mode, "interval_ms": max(50, int(b.get("interval_ms", 1000))), "since": self.now()}
                return OK("wiggle_started", mode=mode, amplitude=amp, interval_ms=self.wiggle["interval_ms"],
                          duration_s=b.get("duration_s", 0))
            return E("Invalid wiggle mode (use single|interval|timed)")
        if c == "wiggle_stop":
            if not self.wiggle:
                return OK("not_running", message="No wiggle is currently running")
            w, self.wiggle = self.wiggle, None
            return OK("wiggle_stopped", stopped_mode=w["mode"], count=1, elapsed_sec=int(self.now() - w["since"]))

        # --- media, system, gestures, presenter, gamepad -----------------------------------
        if c == "media":
            k = b.get("key", "")
            if k not in MEDIA and not b.get("usage"):
                return E(MEDIA_MSG)
            return OK("media_sent", key=k, usage=b.get("usage", 0))
        if c == "system":
            a = b.get("action", "")
            if a not in ("sleep", "standby", "wake", "power_off"):
                return E("Invalid action (sleep|wake|power_off)")
            r = OK("system_sent", action=a)
            if a == "wake":
                r.update(was_suspended=self.host_asleep or self.host_asleep_unarmed, remote_wakeup=not self.host_asleep_unarmed)
                if self.host_asleep:
                    self.host_asleep = False
                    if self.on_wake:
                        self.on_wake()
                if self.host_asleep_unarmed:
                    r["message"] = ("The host has not armed this device as a wake source. Enable 'Allow this device "
                                    "to wake the computer' on the HID keyboard in Device Manager, and allow USB wake in the BIOS.")
            return r
        if c == "gesture":
            n = b.get("name", "")
            if n not in GESTURES and not b.get("keys"):
                return E("Unknown gesture (" + "|".join(GESTURES) + ") or pass keys")
            return OK("gesture_done", name=n, keys=b.get("keys", ""))
        if c == "presenter":
            a = b.get("action", "")
            if a not in ("next", "prev", "start", "end", "black", "white"):
                return E("Invalid action (next|prev|start|end|black|white)")
            return OK("presenter_done", action=a)
        if c == "term_run":                 # D-24: term_task.h - a command typed into a terminal, output brought back
            line = b.get("line") or ""
            os_ = self._os_of(b)
            if not line or len(line) > 1500:
                return E("Give the command in line (up to 1500 characters)", reply="term_run", error="bad_line")
            if "\n" in line or "\r" in line:
                return E("One line only", reply="term_run", error="bad_line")
            if b.get("dry"):
                if os_ not in ACTION_COL:
                    return E("Which computer is this? Choose it in Settings > Computer", reply="term_run", error="os_unknown")
                return OK("term_run", os=os_, dry=True, typed=term_wrapped(line, os_, self.mac.replace(":", "").upper(),
                                                                      "0123456789abcdef", not b.get("here")))
            if self.term:
                return E("A task is already running on the computer", reply="term_run", error="busy",
                         title=self.term["title"])
            if not getattr(self, "agent_link", False):
                return E("Results come back over the board's USB link: switch on Settings > AI agent link "
                         "(the board restarts)", reply="term_run", error="no_link")
            if os_ not in ACTION_COL:
                return E("Which computer is this? Choose it in Settings > Computer", reply="term_run", error="os_unknown")
            title = (b.get("title") or line[:60])[:80]      # term_task.h: it rides in every event
            self.term = {"title": title, "line": line, "os": os_, "started": False, "lines": 0, "at": self.now()}
            self.term_log.append(dict(self.term))
            # term_slow (a scenario's choice): it stays "typing" until term_typed(), so the typing stage shows
            self._after_reply(lambda: (self._term_event("typing"), None if getattr(self, "term_slow", False)
                                       else self._term_event("typed")))
            return OK("term_run", os=os_, title=title)
        if c == "term_stop":
            if not self.term:
                return OK("term_stop", stopped=False)
            self._after_reply(lambda: self._term_end("stopped"))
            return OK("term_stop", stopped=True)
        if c == "agent_hold":               # D-25: a person pauses / resumes the AI from a phone
            on = bool(b.get("on"))
            self.agent_held = on
            self._after_reply(lambda: self._push({"event": "agent_hold", "on": on, "who": self.agent_who}))
            return OK("agent_hold", on=on)
        if c == "agent_link":               # D-20: the native-USB agent link, off by default
            want = bool(b.get("on"))
            if want and transport != "serial" and not self.pin:      # D-21
                return E("Set an access PIN first: the agent link lets a paired computer type through this board.",
                         reply="pin_required")
            changed = want != getattr(self, "agent_link", False)
            self.agent_link = want
            self._reboot_pending = changed
            return OK("agent_link", on=want, changed=changed, rebooting=changed)
        if c == "gamepad_enable":
            want = bool(b.get("on"))
            changed = want != self.gamepad
            self.gamepad = want
            reboot = b.get("reboot", True) and changed
            self._reboot_pending = reboot
            r = OK("gamepad_enable", on=want, changed=changed, rebooting=reboot)
            if changed and not reboot:
                r["note"] = "Saved - takes effect on next boot"
            return r
        if c == "gamepad":
            if not self.gamepad:
                return E("Gamepad disabled - send gamepad_enable {on:true} (reboots)")
            return OK("gamepad_sent")

        # --- session --------------------------------------------------------------------
        if c == "lock":
            if not b.get("force") and self.pc_state == "locked":
                return OK("already_locked", pc_state="locked", message="PC is already in locked state")
            combo = "CTRL+GUI+Q" if self.host_os() == "mac" else "GUI+L"
            if self.kb.missing_key(combo):
                return self.kb.no_key(combo)
            self.pc_state = "locked"
            return OK("locked", pc_state="locked", combo=combo)
        if c == "unlock":
            if b.get("profile") is not None:
                p = self.pcs.get(int(b["profile"]))
                if not p:
                    return E("No saved PC in that slot", pc_state=self.pc_state)
            elif not b.get("password"):
                return E("Password is required", pc_state=self.pc_state)
            if not b.get("force") and self.pc_state == "unlocked":
                return OK("already_unlocked", pc_state="unlocked", message="PC is already in unlocked state")
            saved = b.get("profile") is not None
            how = self.pcs[int(b["profile"])].get("table") if saved else self.kb.secret()
            if how and self.kb.cannot(self.pcs[int(b["profile"])]["password"] if saved else b["password"], how):
                return self.kb.cannot_type(True, how)
            self.pc_state = "unlocked"
            return OK("unlock_done", pc_state="unlocked")
        if c == "set_lock_state":
            s = b.get("state", "")
            if s not in ("locked", "unlocked", "unknown"):
                return E("Invalid state. Use: locked, unlocked, or unknown", pc_state=self.pc_state)
            self.pc_state = s
            return OK("state_set", pc_state=s)
        if c == "pc_list":
            return OK("pc_list", profiles=[{"slot": k, "name": v["name"], "os": v["os"], "keys": v.get("keys", "US")}
                                          for k, v in sorted(self.pcs.items())],
                      auth_set=bool(self.pin), slots=PC_SLOTS)
        if c == "pc_save":
            if not self.pin:
                return E("Set an access PIN first. Without one, anybody in radio range could unlock this PC with a saved password.")
            name, pw, slot = (b.get("name") or "").strip(), b.get("password", ""), b.get("slot", -1)
            occupied = slot in self.pcs
            if b.get("keys") == "here" and not self.kb.secret():
                return E("Test this computer's keyboard layout first (Settings), so the password is not typed wrong", reply="layout_not_tested")
            if not name or (not pw and not occupied):
                return E("name and password are both required")
            if not (0 <= slot < PC_SLOTS):
                slot = next((i for i in range(PC_SLOTS) if i not in self.pcs), -1)
            if slot < 0:
                return E("All slots are in use")
            os_ = (b.get("os") or "").lower()
            if os_ not in ("mac", "windows", "linux", "auto"):
                os_ = self.pcs[slot]["os"] if occupied else self.host_os()
            was = self.pcs.get(slot, {})
            how = ({"keys": self.kb.name(), "table": self.kb.now()} if b.get("keys") == "here" else
                   {"keys": "US", "table": None} if b.get("keys") == "us" or not occupied else
                   {"keys": was.get("keys", "US"), "table": was.get("table")})
            self.pcs[slot] = {"name": name, "os": os_, "password": pw or was.get("password", ""), **how}
            return OK("pc_saved", slot=slot, name=name, os=os_, keys=how["keys"])
        if c == "pc_delete":
            s = b.get("slot", -1)
            if not (0 <= s < PC_SLOTS):
                return E("Invalid slot")
            self.pcs.pop(s, None)
            return OK("pc_deleted", slot=s)

        # --- vault ----------------------------------------------------------------------
        if c == "vault_list":
            r = OK("vault_list", entries=[{"slot": k, "label": v["label"], "type": v["type"]} for k, v in sorted(self.vault.items())],
                   slots=VAULT_SLOTS, auth_set=bool(self.pin), vault_pin_set=bool(self.vault_pin), locked=self.vlock.locked())
            if self.vlock.locked():
                r["retry_in"] = self.vlock.remaining()
            return r
        if c == "vault_save":
            if not self.pin:
                return E("Set an access PIN first. Without one, anybody in radio range could have these typed out.", reply="vault_locked")
            label, secret, slot = (b.get("label") or "").strip()[:32], b.get("secret", ""), b.get("slot", -1)
            occupied = slot in self.vault
            if not label or (not secret and not occupied):
                return E("label and secret are both required")
            if not (0 <= slot < VAULT_SLOTS):
                slot = next((i for i in range(VAULT_SLOTS) if i not in self.vault), -1)
            if slot < 0:
                return E("All vault slots are in use")
            kind = (b.get("type") or (self.vault[slot]["type"] if occupied else "password")).lower()
            kind = kind if kind in ("pin", "password") else "password"
            if kind == "pin" and secret and not secret.isdigit():
                return E("A PIN can only contain digits")
            self.vault[slot] = {"label": label, "type": kind, "secret": secret or self.vault[slot]["secret"]}
            return OK("vault_saved", slot=slot, label=label, type=kind)
        if c == "vault_get":
            deny = self._vault_open(b)
            if deny:
                return deny
            s = b.get("slot", -1)
            if not (0 <= s < VAULT_SLOTS):
                return E("Invalid slot")
            if s not in self.vault:
                return E("Empty slot")
            v = self.vault[s]
            return OK("vault_secret", slot=s, label=v["label"], type=v["type"], secret=v["secret"])
        if c == "vault_type":
            deny = self._vault_open(b)
            if deny:
                return deny
            s = b.get("slot", -1)
            if not (0 <= s < VAULT_SLOTS):
                return E("Invalid slot")
            if s not in self.vault:
                return E("Empty slot")
            how = self.kb.secret()
            if how and self.kb.cannot(self.vault[s]["secret"], how):
                return self.kb.cannot_type(True, how)
            return OK("vault_typed", slot=s, label=self.vault[s]["label"])
        if c == "vault_delete":
            s = b.get("slot", -1)
            if not (0 <= s < VAULT_SLOTS):
                return E("Invalid slot")
            self.vault.pop(s, None)
            return OK("vault_deleted", slot=s)
        if c == "vault_wipe":
            n = len(self.vault)
            self.vault.clear()
            return OK("vault_wiped", destroyed=n)
        if c == "vault_pin":
            if not self.pin:
                return E("Set an access PIN first.", reply="vault_locked")
            if self.vlock.locked():
                return E("Too many wrong PINs", reply="vault_locked", retry_in=self.vlock.remaining())
            nxt = b.get("new_pin", "")
            if nxt and (len(nxt) != 4 or not nxt.isdigit()):
                return E("The vault PIN is four digits (or empty to go back to the access PIN)")
            by_vault, by_access = b.get("pin", ""), b.get("access", "")
            have = bool(self.vault_pin)
            knows_vault = have and by_vault and by_vault == self.vault_pin
            knows_access = by_access and by_access == self.pin
            if not knows_vault and not knows_access:
                self.vlock.fail()
                r = E("Wrong PIN" if have else "Wrong access PIN", reply="vault_denied")
                if self.vlock.locked():
                    r["retry_in"] = self.vlock.remaining()
                return r
            self.vlock.ok()
            wipe = have and not knows_vault
            if wipe:
                self.vault.clear()
            self.vault_pin = nxt
            return OK("vault_pin_set", vault_pin_set=bool(nxt), vault_wiped=wipe)

        # --- macros and dashboard layout -------------------------------------------------------
        if c == "macro_list":
            return OK("macro_list", macros=[{"slot": k, "name": v["name"]} for k, v in sorted(self.macros.items())])
        if c in ("macro_save", "macro_get", "macro_run", "macro_delete"):
            s = b.get("slot", -1)
            if not isinstance(s, int) or not (0 <= s < MACRO_SLOTS):
                return E("slot must be 0-31")
            if c == "macro_save":
                steps = b.get("steps") or []
                if not steps:
                    return E("steps[] is required")
                joined = "\n".join(steps)
                if len(joined) > 1000:
                    return E("macro too long (max 1000 chars)")
                name = (b.get("name") or "macro")[:40]
                others = sum(len("\n".join(m["steps"])) + len(m["name"]) for k, m in self.macros.items() if k != s)
                if others + len(joined) + len(name) > 4000:
                    return E("Macros are full (4000 characters in all) - delete one first")
                if self.nvs_free_entries - nvs_entries(len(joined)) - nvs_entries(len(name)) < NVS_RESERVE:
                    return E("The board's storage is nearly full - delete a macro or a text shortcut first")
                self.macros[s] = {"name": name, "steps": list(steps)}
                return OK("macro_saved", slot=s, steps=len(steps))
            if c == "macro_get":
                m = self.macros.get(s, {"name": "", "steps": []})
                return OK("macro", slot=s, name=m["name"], steps=m["steps"])
            if c == "macro_run":
                if s not in self.macros:
                    return E("slot is empty")
                steps = [x.strip() for x in self.macros[s]["steps"] if x.strip()]
                self.macro_ran = [macro_line(x) for x in steps]
                return OK("macro_done", slot=s, name=self.macros[s]["name"], steps=len(steps))
            self.macros.pop(s, None)
            return OK("macro_deleted", slot=s)
        if c == "ui_get":
            return OK("ui", data=self.ui)
        if c == "ui_save":
            d = b.get("data", "")
            if len(d) > 3000:                       # UI_CONFIG_MAX in hid_fi.ino
                return E("layout too large", max=3000)
            grow = nvs_entries(len(d)) - (nvs_entries(len(self.ui)) if self.ui else 0)
            if grow > 0 and self.nvs_free_entries - grow < NVS_RESERVE:
                return E("The board's storage is nearly full - delete a macro or a text shortcut first")
            self.ui = d
            return OK("ui_saved", bytes=len(d))

        # --- network, power, settings ------------------------------------------------------
        if c == "wifi_status":
            s = self.sta
            # Like handleWifiStatus(): the link details exist only while connected.
            link = dict(sta_ssid=s["ssid"], sta_rssi=-52, sta_channel=6, sta_gateway="192.168.1.1",
                        sta_subnet="255.255.255.0", sta_dns="192.168.1.1") if s["phase"] == "online" else {}
            return OK("wifi_status", sta_connected=s["phase"] == "online", sta_enabled=True, sta_ip=s["ip"],
                      sta_phase=s["phase"], sta_error=s["error"], sta_ip_mode=s["ip_mode"], sta_target=s["ssid"],
                      want_ip=s["want_ip"], ap_ssid=self.ap_ssid, ap_ip="192.168.4.1", ap_clients=1,
                      mac="B8:1F:3F:DA:1A:2C", ap_mac="BA:1F:3F:DA:1A:2C", saved_ssid=s["ssid"], **link)
        if c == "wifi_configure":
            ssid = b.get("ssid", "")
            if not ssid:
                return E("SSID is required")
            ip, gw = b.get("ip", ""), b.get("gateway", "")
            if ip:
                if not re.fullmatch(r"(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})", ip) or any(int(x) > 255 for x in ip.split(".")):
                    return E("That is not a valid IPv4 address")
                if not gw:
                    return E("A static address needs a gateway, usually your router")
            self._net_add(ssid, b.get("password", ""), static=bool(ip))
            self.sta.update(phase="connecting", ssid=ssid, ip="", error="", ip_mode="static" if ip else "dhcp",
                            since=self.now(), want_ip=ip)
            return OK("wifi_connecting", ssid=ssid, phase="connecting", ip_mode=self.sta["ip_mode"],
                      timeout_ms=15000, ap_still_active=True)
        if c == "wifi_disconnect":
            self.sta.update(phase="idle", ip="", error="")
            self.nets = []
            return OK("wifi_disconnected", ap_still_active=True)
        if c == "wifi_networks":
            online = self.sta["phase"] == "online"
            nets = []
            for n in self.nets:
                o = {"ssid": n["ssid"], "proven": n["proven"], "static": n["static"],
                     "current": online and n["ssid"] == self.sta["ssid"]}
                if n["refused"]:
                    o["refused"] = True
                if n.get("pw_refused"):
                    o["password_changed"] = True
                if n.get("used"):
                    o["used"] = True
                if n.get("computer"):
                    o["computer"] = True
                if n.get("gw"):
                    o["router_known"] = True              # D-16 (never the address)
                nets.append(o)
            p = self.net_preferred()
            if p is not None:
                nets[p]["preferred"] = True
            return OK("wifi_networks", max=5, networks=nets)
        if c == "net_here":
            if sock and sock.get("authed") and self.peer and not str(self.peer).startswith("192.168.4."):
                sock["on_link"] = True
                self.owner_here()
                return OK("net_here", counted=True)
            return OK("net_here")
        if c == "wifi_prefer":
            ssid = b.get("ssid", "")
            row = next((n for n in self.nets if n["ssid"] == ssid), None)
            if row is None:
                return E("Not a saved network")
            return self.prefer(row, bool(b.get("now")), bool(b.get("force")), sock)
        if c == "wifi_forget":
            ssid = b.get("ssid", "")
            row = next((n for n in self.nets if n["ssid"] == ssid), None)
            if row is None:
                return E("Not a saved network")
            self.nets.remove(row)
            if self.sta["ssid"] == ssid and self.sta["phase"] == "online":
                self.sta.update(phase="reconnecting", ip="")
            return OK("wifi_forgotten", ssid=ssid, left=len(self.nets))
        if c == "ap_configure":
            ssid, pw, open_ = b.get("ssid", ""), b.get("password", ""), bool(b.get("open"))
            n = len(ssid.encode())
            if n == 0:
                return E("AP SSID is required")
            if n > 32:
                return E("Network name is too long. The limit is 32 bytes, and an emoji uses four.", bytes=n, max_bytes=32)
            if any(ord(ch) < 0x20 or ord(ch) == 0x7F for ch in ssid):
                return E("Network name must be valid text. Control characters are not allowed.")
            if 0 < len(pw.encode()) < 8:
                return E("AP password must be at least 8 characters. To remove it, send open:true.")
            if len(pw.encode()) > 63:
                return E("AP password can be at most 63 bytes")
            self.ap_ssid = ssid
            if open_:
                self.ap_pass, self.ap_open = "", True
            elif pw:
                self.ap_pass, self.ap_open = pw, False
            self._ap_restart_pending = True
            return None                                   # the firmware sends no reply here (see docs)
        if c == "board_name":                       # hid_fi.ino boardNameClean / setBoardName
            if b.get("name") is None:
                return OK("board_name", name=self.board_name)
            ok, n = self.board_name_clean(str(b.get("name")))
            if not ok:
                return dict(E("A name is up to 32 letters (fewer for emoji and accents), without line breaks"), reply="bad_name")
            self.board_name = n
            return OK("board_name", name=n)
        if c == "power_mode":
            m = b.get("mode")
            if m is not None and m not in ("performance", "balanced", "saver"):
                return E("Unknown mode (performance|balanced|saver)")
            if m:
                self.power_mode = m
            if "ap_auto_off" in b:
                self.ap_auto_off = bool(b["ap_auto_off"])
            return OK("power_mode", mode=self.power_mode, ap_auto_off=self.ap_auto_off, ap_running=self.ap_running,
                      radio_awake=self.power_mode != "saver", idle_after_ms=30000)
        if c == "set_host_os":
            os_ = str(b.get("os", "")).lower()
            table = {"auto": None, "mac": "mac", "macos": "mac", "windows": "windows", "win": "windows", "linux": "linux"}
            if os_ not in table:
                return E("Invalid os. Use: mac, windows, linux, or auto", host_os=self.host_os())
            self.host_manual = table[os_]
            return OK("host_os_set", host_os=self.host_os(), host_os_source="manual" if self.host_manual else "auto",
                      host_os_detected=self.host_detected)
        if c == "recovery_exit":
            if not self.recovery:
                return E("Recovery mode is not open", reply="not_in_recovery")
            self.recovery = False                       # recoveryClosing: status says so at once
            self.later(0.3, self.reboot)
            return OK("recovery_exit", restart=True)
        if c == "factory_reset":
            o = self.ota
            if o.get("state") == "pending_verify":
                return E("Not while an update is being installed or checked after a restart", reply="verifying")
            if o.get("step") in ("downloading", "verifying", "switching", "ready"):
                return E("Not while an update is being installed or checked after a restart", reply="busy")
            if getattr(self, "via_link", False) and self.reset_boot:
                from support.companion_sim import mac as _mac
                pc = next((x for x in self.comp.paired if x["id"] == self.reset_pc), None)
                good = self.reset_tok_live and pc is not None and \
                    b.get("proof") == _mac(pc["key"], f"factory_reset|{self.reset_pc}|{self.reset_tok}")
                self.reset_tok_live = False
                if not good:
                    return E("This computer could not prove it is paired with the board", reply="bad_proof")
            elif b.get("confirm") is not True:
                return E('Send "confirm": true - everything on the board will be erased', reply="confirm_needed")
            approved = transport != "serial" and self._reset_waiting() and b.get("request") == self.reset_req["id"]
            if approved:
                self.reset_req["state"] = "approved"
            # As the firmware: storage is erased now, but what the board runs with (the
            # PIN in RAM, the pairings it loaded) holds until the restart 0.5 s later.
            self.recovery = False
            self.later(2.5 if approved else 0.5, lambda: (self.factory_wipe(), self.reboot()))
            return OK("factory_reset", restart=True)
        if c == "factory_reset_decline":
            if self._reset_waiting() and b.get("request") == self.reset_req["id"]:
                self.reset_req["state"] = "declined"
                return OK("factory_reset_decline")
            return E("No such request is waiting", reply="no_request")
        if c == "ap_password":
            if transport != "serial":
                return E("The WiFi password is only shown over the USB cable.", reply="usb_only")
            return OK("ap_password", ssid=self.ap_ssid, password="" if self.ap_open else self.ap_pass,
                      open=self.ap_open, generated=self.ap_gen)
        if c == "set_verbose":
            self.verbose = bool(b.get("on"))
            return OK("verbose_set", verbose=self.verbose)
        if c == "temp_log":
            up = int(self.now() - self.t0)
            return OK("temp_log", period_s=60, uptime_sec=up, last_s=up - up % 60, errors=0, sensor=self.temp_c is not None,
                      tenths=list(self.temp_log))
        if c == "storage_info":
            return OK("storage_info",
                      nvs={"used_entries": 172, "free_entries": 458, "total_entries": 630, "namespaces": 7, "percent_used": 27},
                      hid_cfg={"pointer_mode": self.pointer_mode, "gamepad": self.gamepad, "pin_set": bool(self.pin),
                               "verbose": self.verbose, "power_mode": self.power_mode, "ap_auto_off": self.ap_auto_off,
                               "ui_bytes": len(self.ui)},
                      vault={"entries": len(self.vault), "slots": VAULT_SLOTS, "vault_pin_set": bool(self.vault_pin)},
                      wifi_cfg={"sta_ssid": self.sta["ssid"], "sta_pass_set": False, "ap_ssid": self.ap_ssid,
                                "ap_pass_set": bool(self.ap_pass), "ap_open": self.ap_open, "static_ip": "",
                                "static_gw": "", "static_mask": "", "static_dns": ""},
                      note="Macros are listed by macro_list, saved PCs by pc_list and vault entries by vault_list. "
                           "No password, secret or PIN is ever returned by any of them.")
        if c == "clients":
            dash = [{"ip": k.get("ip") or AP_IP, "network": "board" if self._on_ap(k.get("ip") or AP_IP) else "home",
                     "signed_in": bool(self.pin) and k["authed"], "you": k is sock}
                    for k in self.sockets if k["open"]]
            return OK("clients", clients=list(self.ap_clients), count=len(self.ap_clients), attached=len(self.sockets),
                      dashboards=dash,
                      note="Device names are not shown. A WiFi client is never required to tell the access point "
                           "its name, and most phones now send a random MAC as well.")
        if c in ("ota_check", "ota_install", "ota_cancel", "ota_apply", "ota_settings", "ota_source"):
            return self.ota_command(c, b, transport)
        if c == "ota_status":
            o = self.ota
            extra = {}
            if o["state"] == "pending_verify":
                extra["selftest"] = {"waiting_for": o.get("waiting_for", "running"),
                                     "remaining_s": o.get("remaining_s", 60), "needs_network": o.get("needs_network", False)}
            if o["release"] and not o["release"].get("bad_signature"):
                r = o["release"]
                extra["release"] = {"version": r["version"], "size": r.get("size", 1600000),
                                    "security": r.get("security", False), "risk": r.get("risk", ""),
                                    "installable": bool(o["available"]), "changelog": r.get("changelog", [])}
            return OK("ota_status", **self.ota_fields(), firmware=self.firmware, to=o["to"], **{"from": o["from"]},
                      why=o["why"], restart_deferred=o["restart_deferred"], fresh=o.get("fresh", False), stack_free=4200, **extra)
        if c in ("led_set", "led_blink", "led_status"):
            return OK({"led_set": "led_set", "led_blink": "led_blink_started", "led_status": "led_status"}[c],
                      on=False, r=0, g=0, b=0)
        return {"status": "error", "message": "Unknown command", "cmd": c}
