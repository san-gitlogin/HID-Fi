/*
  ============================================================================
  HID-Fi v3.8 — USB HID trackpad + remote + WiFi dashboard

  Board:  ESP32-S3-N16R8 (YD-ESP32-S3, 16MB Flash, 8MB PSRAM)

  Command inputs (same JSON protocol, same HID output):
    1. Serial (primary)      — UART0 via CH343 COM port. Never PIN-gated.
    2. WebSocket :81         — low-latency channel used by the dashboard.
                               Binary opcodes for pointer, JSON text for the rest.
    3. HTTP :80 /api/command — unchanged from v3.1, kept as a fallback.

  Why the WebSocket exists: this core's WebServer has no HTTP keep-alive, so a
  POST per pointer event paid a full TCP handshake, a header parse and a serial
  echo of the reply. That was the cursor lag. Binary frames on a persistent
  socket skip all three.

  Wiring: BOTH USB-C ports connect to the same PC
    "COM" port  → CH343 UART → JSON commands (COMx)
    "USB" port  → Native USB OTG → HID keyboard + mouse + media + system

  *** IMPORTANT HARDWARE STEPS ***
  1. Bridge the "USB-OTG" pads on the underside of the board!
  2. Disconnect the "USB" port when flashing via the "COM" port!

  Arduino IDE / arduino-cli settings (CRITICAL):
    Board:       ESP32S3 Dev Module
    USB Mode:    USB-OTG (TinyUSB)       ← REQUIRED for HID
    USB CDC On Boot: Disabled            ← firmware uses UART0 via CH343
    Flash 16MB · PSRAM OPI · Partition custom (hid_fi/partitions.csv: two 6.4 MB app slots) · Upload 921600

  Extra libraries: ArduinoJson, WebSockets (Links2004 arduinoWebSockets).

  Dashboard: connect to AP "ESP32-HID-XXXXXX" / "hid12345" → http://192.168.4.1/
             or http://esp-hid-xxxxxx.local/ once mDNS resolves.

  Serial / HTTP / WS JSON protocol (newline-delimited on serial):
    Unlock:   {"cmd":"unlock","password":"...","ctrl_alt_del":true}
    Lock:     {"cmd":"lock"} / {"cmd":"set_lock_state","state":"locked"}
    Keys:     {"cmd":"type","text":"...","enter":true} / {"cmd":"press","keys":"CTRL+ALT+DELETE"}
    Mouse:    {"cmd":"mouse_move","dx":10,"dy":0,"wheel":0,"pan":0}
              {"cmd":"mouse_click","button":"left|right|middle","count":1,"modifiers":"CTRL"}
              {"cmd":"mouse_press"|"mouse_release","button":"left"}
              {"cmd":"mouse_scroll","amount":-3,"pan":0}
              {"cmd":"mouse_abs","x":16384,"y":16384}      (absolute mode only)
    Wiggle:   {"cmd":"wiggle","mode":"single|interval|timed",...} / {"cmd":"wiggle_stop"}
    Media:    {"cmd":"media","key":"volume_up|mute|play_pause|next|prev|brightness_up|..."}
    System:   {"cmd":"system","action":"sleep|wake|power_off"}
    Gesture:  {"cmd":"gesture","name":"task_view|desktop_left|zoom_in|..."}
    Present:  {"cmd":"presenter","action":"next|prev|start|end|black|white"}
    Macros:   {"cmd":"macro_save","slot":0,"name":"...","steps":["key CTRL+S","delay 200"]}
              {"cmd":"macro_run"|"macro_get"|"macro_delete","slot":0} / {"cmd":"macro_list"}
    Modes:    {"cmd":"pointer_mode","mode":"relative|absolute"}   (instant: both pointers always exist)
              {"cmd":"gamepad_enable","on":true}                  (reboots)
              {"cmd":"gamepad","button":0,"pressed":true,"hat":0,"lx":0,"ly":0}
    Security: {"cmd":"set_auth","token":"1234"} / {"cmd":"auth","token":"1234"}
    LED:      {"cmd":"led_set"|"led_blink"|"led_status",...}
    WiFi:     {"cmd":"wifi_configure"|"wifi_status"|"wifi_disconnect"|"ap_configure",...}
    Misc:     ping, status, echo, test_hid, set_verbose, set_host_os

  WebSocket binary opcodes (little-endian), client -> board:
    0x01 MOVE [i16 dx][i16 dy][i8 wheel][i8 pan]
    0x02 BTN  [u8 mask][u8 action 0=release 1=press 2=click][u8 count]
    0x03 ABS  [u16 x][u16 y]        (0..32767, absolute mode)
    0x04 PING [u32 id]              -> 0x81 PONG [u32 id]
  ============================================================================
*/

#include <ArduinoJson.h>
#include <vector>
#include "overload.h"
#include "net_logic.h"      // which saved network to join (host-tested: tests/unit/test_net_logic.py)
#include "link_check.h"     // D-29: rejoin a network that stopped carrying packets (tests/unit/test_link_check.py)
#include "ping/ping_sock.h"
#include "USB.h"
#include "USBHIDKeyboard.h"
#include "USBHIDMouse.h"
#include "USBHIDConsumerControl.h"
#include "USBHIDSystemControl.h"
#include "USBHIDGamepad.h"
#include "pointer.h"          // both pointers in one device: no reboot to switch (D-19)
#include <WiFi.h>
#include <WiFiUdp.h>      // D-35: the Wake-on-LAN packet
#include <WebServer.h>
#include <WebSocketsServer.h>
#include "slow_client.h"
#include <ESPmDNS.h>
#include <Preferences.h>
// Station list and NVS statistics are not exposed by the Arduino layer, so these
// come straight from the IDF.
#include "esp_wifi.h"
#include "esp_netif.h"
#include "lwip/etharp.h"  // MAC -> IP for AP clients
#include "lwip/netif.h"
#include "lwip/tcpip.h"
#include "esp_netif_net_stack.h"
#include "nvs.h"

// The dashboard is edited in web_ui.h and sent from web_page.h, compressed (tools/build_page.py, D-74).
#include "host_detect.h"
#include "driver/temperature_sensor.h"
#include "combo.h"           // `press` without stopping the board (host-tested: tests/unit/test_combo.py)
#include <new>               // placement new for the typing engine's state (setup)
#include "typer.h"           // the text tab at a chosen pace, without stopping it (tests/unit/test_typer.py)
#define TYPER_COMBO '\x01'   // in the typing stream: a shortcut asked for while text types (see typerAddCombo)
#include "thermal.h"         // the chip's temperature and its four-hour log (host-tested: tests/unit/test_thermal.py)
#include "keymap.h"          // which key makes which character on this computer (D-56; tests/unit/test_keymap.py)
#include "web_page.h"
#include "mini.h"            // this board as a Core for HID-Fi Minis; starts nothing on a board without them
static_assert(std::is_same<decltype(INADDR_NONE), const IPAddress>::value, "a header has redefined INADDR_NONE: DHCP would become 255.255.255.255 (see mini_net.h)");

// Declared here, above everything, because arduino-cli hoists generated function
// prototypes to the top of the file and several of them name this enum in their
// signature (hostOs() returns it, hostOsName() takes it). An enum declared
// mid-file is invisible to those prototypes -- the same reason WiggleMode and the
// other enums exist where they do. See the HOST OS DETECTION block for the rest.
enum HostOS : uint8_t { OS_UNKNOWN, OS_WINDOWS, OS_MAC, OS_LINUX };

// TinyUSB is linked into the core, but the Arduino USB layer never exposes these
// and never calls them. A suspended host ignores HID reports completely, so
// without remote wakeup nothing we send can rouse a sleeping PC - not a key, not
// a click, not the System Wake usage.
extern "C" bool tud_suspended(void);
extern "C" bool tud_remote_wakeup(void);
extern "C" bool tud_mounted(void);

// Returns true if the bus was suspended and a resume was requested.
//
// This sits on the pointer hot path, so it must not sleep. The previous version
// did -- delay(120) on every report once a host suspended the bus, which is the
// one thing loop() is never allowed to do. The resume completes on the wire
// asynchronously; losing the report that triggered it is invisible, a cursor
// that stalls for an eighth of a second is not. Rate limited so a host that
// never armed us as a wake source cannot turn every pointer event into a
// rejected control transfer. system/wake does its own blocking wait, because
// there the user is explicitly asking and has nothing to feel lag in.
static bool usbWakeHost() {
    if (!tud_suspended()) return false;
    static uint32_t lastWakeReq = 0;
    uint32_t now = millis();
    if (now - lastWakeReq < 500) return false;
    lastWakeReq = now;
    return tud_remote_wakeup();           // false if the host never armed us as a wake source
}

// ==================== SERIAL PORT ====================
HardwareSerial ComSerial(0);  // UART0 (TX=GPIO43, RX=GPIO44) → CH343 COM port
#define COM_SERIAL ComSerial
void serialLine(Print& p, const String& line);   // a whole line in one write (defined by sendJson)

// ==================== USB HID ====================
// Composite HID: keyboard + both pointers (relative and absolute, pointer.h) + consumer
// control + system control, plus an optional gamepad. The mouse classes of the core allow one
// mouse per firmware with one shared report ID, so switching meant a reboot; DualPointer
// carries both with their own IDs. It is heap-allocated in setup() so its descriptor is
// added after the keyboard, as the single mouse was.
km::Tracked<USBHIDKeyboard> Keyboard;                    // keymap.h: remembers the modifiers it has down
USBHIDConsumerControl  Consumer;
USBHIDSystemControl    SystemCtl;
DualPointer           *pointer  = nullptr;
USBHIDGamepad         *Gamepad  = nullptr;
bool hidReady = false;

bool    absoluteMode   = false;          // persisted; how trackpad moves are sent (instant, no reboot)
bool    gamepadEnabled = false;          // persisted; changing it reboots
int32_t absX = 16384, absY = 16384;      // virtual cursor for absolute mode, 0..32767

// ==================== WiFi + WEB SERVER ====================
#define WS_MAX_CLIENTS 8
void wsTell(String& out);                    // an event for the pages that have signed in
// The WebSockets library has its own limit (5 unless told otherwise), and a
// #define here never reaches it: it is compiled on its own. hid_fi/build_opt.h
// gives every file the same number (the ESP32 core passes it to libraries too).
// Without it the board served 5 dashboard pages, and a 6th - three phones, a
// watch window each - showed "offline" with a PIN box that could never work.
static_assert(WEBSOCKETS_SERVER_CLIENT_MAX == WS_MAX_CLIENTS,
              "hid_fi/build_opt.h must set -DWEBSOCKETS_SERVER_CLIENT_MAX to WS_MAX_CLIENTS");
PatientServer    webServer(80);
PatientSockets   webSocket(81);
static PageOut   pageOut;
String  mdnsName  = "";
String  authToken = "";                  // empty = no PIN; WiFi clients unrestricted
// Wrong-PIN lockout is kept PER DEVICE (by IP address), so a stranger guessing
// PINs locks out only themselves, not the owner. A budget across the whole home
// network stops the same guessing from being spread over many addresses; the
// board's own access point and the USB cable are never subject to it.
struct PinGuard { uint32_t ip; uint8_t fails; uint32_t lockUntil; uint32_t lastAt; };
#define PIN_GUARDS        8
#define LAN_FAIL_BUDGET   20                 // wrong PINs from the home network...
#define LAN_FAIL_WINDOW   600000UL           // ...within ten minutes...
#define LAN_LOCK_MS       600000UL           // ...lock the home network out for ten
PinGuard pinGuards[PIN_GUARDS];
uint16_t lanFails       = 0;
uint32_t lanWindowStart = 0;
uint32_t lanLockUntil   = 0;
IPAddress pinPeer;                           // who is asking, set before every PIN check
// A socket that has not signed in by this deadline is closed, so connections
// that never authenticate cannot hold every slot and keep the owner out.
#define WS_AUTH_DEADLINE_MS 20000UL
// Vault state lives up here because set_auth and storage_info both consult it,
// and those run well before the vault's own section. See PASSWORD VAULT.
#define VAULT_SLOTS      12
#define VAULT_LABEL_MAX  48
#define VAULT_SECRET_MAX 128
enum VaultKind : uint8_t { VK_PASSWORD = 0, VK_PIN = 1 };
String   vaultPinCode  = "";             // empty = the access PIN guards the vault
uint8_t  vaultFails    = 0;
uint32_t vaultLockUntil = 0;
bool    wsAuthed[WS_MAX_CLIENTS];
// Reached over the home network rather than the board's own access point. Set
// once per connection - the client's address cannot change while it is open -
// so the binary hot path pays for a bool, never an address lookup.
bool    wsFromLan[WS_MAX_CLIENTS];
bool    wsOnLink[WS_MAX_CLIENTS];   // signed in from right on the board's network - opened by its .local name (D-10)
uint32_t wsOpenedAt[WS_MAX_CLIENTS];
unsigned long pendingRestartAt   = 0;    // deferred reboot so the reply can flush first
unsigned long consumerReleaseAt  = 0;    // deferred media-key release, keeps the socket free
Preferences preferences;

// Where the command being handled came from. Decides where the reply goes and
// whether it is echoed to the UART -- echoing a ~70 byte JSON line at 115200
// costs ~6 ms, which is far too much on the pointer path.
enum CmdSource { SRC_SERIAL = 0, SRC_HTTP = 1, SRC_WS = 2 };
CmdSource cmdSource   = SRC_SERIAL;
int       wsClientNum = -1;
bool      verboseLog  = false;           // true = echo every source to serial, as v3.3 did
bool wifiConnected = false;    // STA connected to external network
// Rehearsals (net_sim, net_fault) move the board between networks in its logic only: the
// radio stays associated with the real network (D-17). Tests never drop off and rejoin the
// owner's router - it lost its internet during a rehearsal run once (2026-11-25).
bool     staSimDown = false;     // down in the board's logic while the radio is still up
uint32_t staSimUpAt = 0;         // a rehearsed join completes then; 0: none that can
uint32_t staRadioJoins = 0;      // real joins (WiFi.begin) since start - status radio_joins
uint32_t staRadioDrops = 0;      // real disconnects asked for since start - status radio_drops
bool wifiEnabled = false;       // STA attempted / in use
String wifiIP = "";             // STA IP
String apIP = "192.168.4.1";   // AP IP (always this)
String apSSID = "ESP32-HID";   // AP SSID (configurable)
// A name people recognise ("Studio", "Office PC"), shown by the dashboard, HID-Fi Companion and phones; "" until
// one is given (owner 2026-12-18: "people can't remember MAC much"). Saved in hid_cfg "bname". Not the WiFi or
// mDNS name: those stay as they are, so nothing a phone already joined changes.
String boardName = "";
const size_t BOARD_NAME_MAX = 32;            // bytes of UTF-8

// A name as given, cleaned: trimmed, no control characters, at most BOARD_NAME_MAX bytes (cut on a character
// boundary). False when it is not acceptable as written; "" clears the name.
bool boardNameClean(const String& in, String& out) {
    String t = in; t.trim();
    if (t.length() > BOARD_NAME_MAX) return false;
    for (size_t i = 0; i < t.length(); i++) {
        uint8_t c = (uint8_t)t[i];
        if (c < 0x20 || c == 0x7f) return false;
    }
    out = t;
    return true;
}
bool setBoardName(const String& raw, String& why) {
    String n;
    if (!boardNameClean(raw, n)) { why = "A name is up to 32 letters (fewer for emoji and accents), without line breaks"; return false; }
    boardName = n;
    preferences.begin("hid_cfg", false);
    if (n.length()) preferences.putString("bname", n); else preferences.remove("bname");
    preferences.end();
    COM_SERIAL.printf("[NAME] Board name %s\n", n.length() ? "set" : "cleared");
    return true;
}
String apPassword = "hid12345"; // AP password (min 8 chars for WPA2); replaced at first start
bool   apPassGenerated = false;  // still the password this board made for itself
String apGenPassword;            // the one it made, so that is a fact, not a flag
unsigned long lastWifiCheck = 0;
#define WIFI_CHECK_INTERVAL 10000   // check connection every 10s
#define WIFI_CONNECT_TIMEOUT 15000  // 15s connection timeout

// ---- STA join state machine -------------------------------------------------
// Joining a network can take 15 seconds to resolve. Doing that in a while-loop
// blocks loop(), and loop() is what services the web server, the WebSocket
// heartbeat and the pointer stream. Blocking there makes the dashboard freeze at
// the exact moment the user is watching it for feedback, and can drop the socket
// outright.
//
// So the join is a state machine ticked from loop(). handleWifiConfigure()
// returns immediately with "connecting", and the dashboard polls wifi_status to
// watch it progress. Nothing blocks.
enum StaPhase : uint8_t {
    STA_IDLE,        // nothing in progress
    STA_CONNECTING,  // association under way
    STA_ONLINE,      // associated and holding an IP
    STA_FAILED,      // gave up - staError says why
    STA_RECONNECTING // a network that has worked before is gone; retrying until it is back
};
StaPhase staPhase   = STA_IDLE;
uint32_t staPhaseAt = 0;          // millis() when this phase started
String   staError   = "";         // human readable reason for STA_FAILED
String   staSsid    = "";         // network we are joining or joined

// Requested static addressing. Empty strings mean "use DHCP".
String staWantIp   = "";
String staWantGw   = "";
String staWantMask = "";
String staWantDns  = "";

// How we actually ended up addressed, which is not always what was asked for:
//   dhcp          - router assigned it
//   static        - we asked for a fixed address and got exactly that
//   dhcp_fallback - a static address was asked for, did not work, DHCP rescued us
String staIpMode      = "dhcp";
bool   staStaticTried = false;    // a static attempt is in flight, fallback still possible

// ---- Keeping the home network -------------------------------------------------
// Routers reboot, kick clients, and hand out a different address after a power
// cut. The core library retries some of that by itself and not the rest - and a
// join that timed out (a board that booted before the router did) ended with
// disconnect(), which it reads as "stay off". So one supervisor owns it: while a
// network is saved and we are not on it, try again - at once, then backing off
// to every 30 s - forever for a network that has worked before. The core's own
// auto-reconnect is switched off so the two never fight over the radio.
#define STA_RETRY_FIRST     1000     // first retry after a drop
#define STA_RETRY_MAX       30000    // back-off ceiling for a network that has worked
#define STA_RETRY_BADPASS   300000   // a worked-before network now refusing the password
#define AP_FALLBACK_MS      20000    // home network gone this long: bring the AP back
String   staSavedSsid = "", staSavedPass = "";   // the network being joined: one row of the table below
// Saved networks, like a phone's: up to NET_MAX, most recently used first. The
// supervisor joins the strongest one in range. Stored in wifi_cfg as n0..n4
// (JSON); the old single-network keys (ssid, pass, ip... sta_ok) keep mirroring
// row 0, so a downgrade to v3.10 still finds its network.
#define NET_MAX 5
String   netSsid[NET_MAX], netPass[NET_MAX], netIp[NET_MAX], netGw[NET_MAX], netMask[NET_MAX], netDns[NET_MAX];
bool     netOk[NET_MAX];              // has been online with these credentials
bool     netBad[NET_MAX];             // the router refused this new password: skip until re-entered
uint32_t netCoolUntil[NET_MAX];       // a worked-before network refusing its password: rest until then
// Where the board is used (docs/DECISIONS.md D-02, choices in net_logic.h):
String netMoveTo;                     // a move asked for now (by name: the list may reorder meanwhile), waiting for its answer to leave
uint32_t netMoveAt = 0;
#define NET_MOVE_DELAY_MS 3000              // the answer must be sent and acknowledged before the link drops: 300 ms lost it 1 in 3, 1.5 s still 1 in 3 just after a join (one TCP retransmission is ~1 s)
uint32_t netSmask[NET_MAX];           // that subnet's mask, raw as the router gave it; 0 not recorded yet (D-14)
uint32_t netNet[NET_MAX];             // the subnet it was on when joined (address & mask); 0 never
uint32_t netRouter[NET_MAX];          // its router: an id of the gateway's MAC (D-16); 0 not learned yet
uint32_t netRouterAt = 0;             // next try at learning the current network's router
uint8_t  netRouterTries = 0;          // tries since the last join (gives up until the next one)
bool     netRouterDone = true;
uint32_t netUsed[NET_MAX];            // when an owner device last reached the board over it; 0 never
bool     netAnchor[NET_MAX];          // the paired computer last reached it over this one
bool     netTried[NET_MAX];           // since start: joined, and no owner device came (not saved)
bool     netPwRefused[NET_MAX];       // has worked, but its router refused the saved password since
                                      // start - changed? (D-08; not saved, cleared by a join or re-entry)
uint32_t netUseCount = 0;             // the highest netUsed - "used" is a counter, not a clock
int8_t   netWhy = NET_NONE;           // why the board chose the network it is on
uint32_t netCheckAt = 0;              // the next look, while online, at whether to move
bool     netMoveScan = false;         // that look's scan is in flight
uint8_t  netCount = 0;
int8_t   netCurrent = -1;             // the row being joined or joined
bool     netLeaving = false;          // a move has left this network, and the board has not noticed yet
bool     staScanPending = false;      // the supervisor started a scan and is waiting for it
bool     staAway = false;             // the last scan found no saved network in range
uint32_t staScans = 0;
uint8_t  staBlindRound = 0;           // every few rounds, try a proven network unseen (hidden SSIDs)
#define  STA_AWAY_GAP_SOON 30000      // no saved network in range: scan again in 30 s...
#define  STA_AWAY_GAP_LATE 120000     // ...and every 2 minutes once away for 10, to keep the AP smooth
uint32_t staRetryAt   = 0;
linkchk::State linkChk;               // D-29: the router check (link_check.h)
static void linkCountOn();
linkchk::Memory linkMem;              // D-59: the router that answers, over restarts (NVS wifi_cfg ping_rt, ping_rs)
uint32_t staRetryGap  = STA_RETRY_FIRST;
bool     staSupervised = false;   // the join in flight was started by the supervisor or at boot
bool     staProven     = false;   // these credentials have been online at least once
uint32_t staDrops      = 0;       // times the home network went away since boot
uint32_t staTries      = 0;       // rejoin attempts since boot
uint8_t  staAuthFails  = 0;       // consecutive refusals of the password
uint32_t staDownSince  = 0;       // millis() it went away; 0 while online or never joined
uint32_t staOnlineSince = 0;
String   staLastIp     = "";      // the last address we held - kept while offline, and across reboots
String   staPrevIp     = "";      // the one before it, once it changes
uint32_t staIpChanges  = 0;
volatile uint8_t staLastReason = 0;   // 802.11 reason the router gave for letting us go
// Test fault (serial only, net_fault): until this time the network "vanishes" -
// the supervisor joins a name that does not exist, which is exactly what a
// powered-off router looks like. The boot variant survives the restart in RTC RAM.
uint32_t netFaultUntil = 0;
String   netFaultSsid = "";           // vanish one network only (empty: all of them)

// Test networks (serial only, net_sim): made-up networks in the board's scans, so the
// choices of D-02/D-10 run on the real board with no second router and nobody walking
// about. A made-up network is joined over the real one the board was on when the test
// began (the carrier) but counts as a network of its own (its own subnet) unless the
// test says it is the same network, like an extender. "owners" names the network the
// owner's devices are on: on any other they do not count, as if behind another router.
// speed runs the 5-minute and 2-minute timers that much faster. RAM only; it survives
// only the restart net_sim itself asks for (RTC memory, software restart).
struct NetSimNet { char ssid[33]; int8_t rssi; bool sameNet; bool otherRouter; };   // otherRouter: same subnet, another router (D-16)
struct NetSimState {
    uint32_t magic;
    uint8_t n; NetSimNet v[4];
    char owners[33];              // "" - wherever they really are; "-" - nowhere
    char hide[33];                // a real network the scans no longer see
    char shut[33];                // one that is seen and lets nobody in, as an extender that hangs (D-66)
    int8_t curRssi;               // 0, or the strength the board reads for its own link
    uint8_t speed;                // 1..60
    char carrier[33];
};
#define NET_SIM_MAGIC 0x5e7511a3u      // a3: NetSimState gained shut (an old layout is never read as this one)
RTC_NOINIT_ATTR NetSimState netSimRtc;
NetSimState netSim = {};
inline bool netSimOn() { return netSim.magic == NET_SIM_MAGIC; }
// Sharing the home internet with phones on the board's own WiFi (NAPT). Off by
// default: it lets anything on the board's WiFi reach the home network, and the
// traffic shares the radio with the pointer. Active only while both are up.
bool apShare = false;
bool apShareActive = false;
RTC_NOINIT_ATTR uint32_t rtcFaultMagic;
RTC_NOINIT_ATTR uint32_t rtcFaultSecs;
#define NET_FAULT_MAGIC 0x4E46A17Cu
#define NET_FAULT_SSID  "hidfi-test-no-such-network"

// ---- Recovery mode (docs/RECOVERY_MODE.md) -----------------------------------
// Recovery is USB only. On the COM cable it always works; on a board with no COM
// port (the HID-Fi Dongle) the native USB port carries HID only - so holding BOOT
// for 8 s, then letting go, restarts the board once with a serial link added
// beside HID. That press is the proof of holding the board; it changes nothing by
// itself. The link answers commands only (never the log, which carries the WiFi
// password at boot) and closes 5 minutes after its last command, on
// recovery_exit, or when the board loses power (RTC memory does not survive it).
RTC_NOINIT_ATTR uint32_t rtcRecoveryMagic;
#define RECOVERY_MAGIC   0x52454356u       // "RECV"
#define RECOVERY_HOLD_MS 8000UL
#define RECOVERY_IDLE_MS (5UL * 60UL * 1000UL)
USBCDC*  recoverySerial  = nullptr;        // exists only on a recovery boot
bool     recoveryBoot    = false;
uint32_t recoveryLastAt  = 0;              // millis() of its last command, or of the boot
bool     recoveryClosing = false;          // a restart out of it is under way
Print*   replySerial     = nullptr;        // where a serial reply goes: the COM port, or the link that asked

// Factory reset (docs/FACTORY_RESET.md). A paired computer's signed request does not
// erase anything: it restarts the board with the USB link open for 60 s and a one-use
// token, and the erase must come down that cable signed over the token - a paired
// computer elsewhere on the network cannot send down a cable it is not on. That link
// answers status, factory_reset and recovery_exit only.
#define RESET_MAGIC      0x52535450u       // "RSTP": a paired-reset boot
#define RESET_IDLE_MS    60000UL
RTC_NOINIT_ATTR uint8_t rtcResetPc[16];
RTC_NOINIT_ATTR uint8_t rtcResetTok[16];
bool     resetBoot    = false;             // this boot's link was opened by a paired computer, for a reset only
bool     resetTokLive = false;             // its token is unused
uint8_t  resetPc[16], resetTok[16];
// A computer that is not paired may ask; a person approves on the dashboard (PIN).
struct ResetRequest {
    uint8_t  state;                        // 0 none, 1 waiting, 2 declined, 3 approved
    uint8_t  id[16];
    char     name[33];
    uint32_t ip, at;
} resetReq = {};
#define RESET_REQ_MS 120000UL              // forgotten 120 s after its computer stops asking

// ---- Power ------------------------------------------------------------------
// Nearly all of this board's draw is the radio, not the processor: roughly
// 100-120 mA with WiFi awake against 30-40 mA with modem sleep on. CPU frequency
// scaling is deliberately NOT used, even though it looks like free savings -- it
// changes the clock the UART is derived from, and the UART is the link the PC
// service depends on. Saving 15 mA is not worth risking that.
//
// The tension is real and cannot be designed away. Modem sleep parks the radio
// between router beacons, which puts tens of milliseconds of jitter on the one
// path that has to feel instant. So instead of making the user choose once and
// live with it, BALANCED decides per moment: awake while someone is actually
// driving the pointer, asleep once nobody is. Any packet wakes it inside a
// single pass of loop().
enum PowerMode : uint8_t {
    PWR_PERFORMANCE,  // radio always awake - best feel, highest draw
    PWR_BALANCED,     // awake while in use, sleeps when idle  (default)
    PWR_SAVER         // radio sleep always on - lowest draw, jitter you can feel
};
PowerMode powerMode   = PWR_BALANCED;
bool      radioAwake  = true;      // what the driver was last told
uint32_t  lastInputAt = 0;         // millis() of the last client packet
uint32_t  lastHidAt = 0;           // millis() of the last packet that could press or move something -
                                   // not status polls: an update restarts only after a quiet spell
#define   POWER_IDLE_MS 45000      // quiet for this long -> let the radio sleep

// The access point costs power even with nobody on it, because an AP has to keep
// beaconing whether or not anyone is listening. Shutting it down once the board
// is reachable over the home network is the only change here that saves a large
// amount, and it shrinks the attack surface at the same time. Opt-in, because it
// removes a way in. Holding BOOT for two seconds always brings it back.
bool     apAutoOff   = false;
bool     apRunning   = true;
uint32_t apIdleSince = 0;
uint32_t pendingApRestartAt = 0;   // deferred so an ap_configure reply can flush
#define  AP_IDLE_MS 600000         // 10 minutes with no AP client

// ---- Health -----------------------------------------------------------------
// A remote control that quietly runs out of memory looks exactly like bad WiFi,
// so the number worth reporting is the worst the heap has ever been, not what it
// is right now -- the current value recovers and hides a leak that already
// happened. The IDF allocator maintains that low-water mark itself, exactly, so
// it is read rather than sampled. Sampling would miss the short spikes that are
// precisely the thing being looked for.
bool heapWarned = false;
#define  HEAP_WARN 40000           // below this, say so rather than misbehave

// A WebSocket text frame is a JSON command, and commands are small. Anything
// much larger is a bug or an attempt to exhaust the heap.
#define  WS_TEXT_MAX  4096   // a whole dashboard layout (UI_CONFIG_MAX 3000), escaped, in one save
#define  SERIAL_LINE_MAX 4096   // a whole dashboard layout (UI_CONFIG_MAX 3000) fits in one line, escaped
// One definition. The boot event and the status reply both send it, and two
// literals would eventually disagree about what is running.
// Test builds (tests/board/test_ota_rollback.py) carry a suffix, so one can
// never pass for a release: tools/make_release.sh refuses it.
#if defined(HIDFI_TEST_SELFTEST_FAIL) || defined(HIDFI_TEST_CRASH_AT_BOOT) || defined(HIDFI_TEST_OTA_KEY) \
    || defined(HIDFI_TEST_PATCH) || defined(HIDFI_TEST_LOOP_STATS) || defined(HIDFI_TEST_NO_FLASH_WRITE)
#define  FW_TEST_SUFFIX "-test"
#else
#define  FW_TEST_SUFFIX ""
#endif
// FW_SERIES is FW_VERSION's MAJOR.MINOR (tests/static/test_project_rules.py checks).
#define  FW_SERIES "6.1"
#ifndef HIDFI_TEST_PATCH
#define  FW_VERSION "hid_fi_v6.1" FW_TEST_SUFFIX
#else
// A test build that claims a newer patch of this series (tests/board/test_ota_download.py).
#define  FW_STR2(x) #x
#define  FW_STR(x) FW_STR2(x)
#define  FW_VERSION "hid_fi_v" FW_SERIES "." FW_STR(HIDFI_TEST_PATCH) FW_TEST_SUFFIX
#endif

// ==================== HARDWARE PINS ====================
#define BOOT_BUTTON    0    // GPIO0 — BOOT button
#define RGB_LED_PIN    48   // GPIO48 — WS2812 RGB LED

// ==================== STATE ====================
unsigned long commandCount = 0;
unsigned long wifiCommandCount = 0;

// ==================== MOUSE WIGGLE STATE (Phase 3.2) ====================
// Declared here (not at the appended block) so status handlers defined earlier
// in the file can reference them. In Arduino .ino only function prototypes are
// auto-hoisted — globals and enums are not.
enum WiggleMode { WIGGLE_NONE, WIGGLE_INTERVAL, WIGGLE_TIMED };
WiggleMode    wiggleMode      = WIGGLE_NONE;
int           wiggleAmplitude = 5;      // pixels per half-jiggle (net-zero)
unsigned long wiggleInterval  = 1000;   // ms between jiggles
unsigned long wiggleLastMove  = 0;
unsigned long wiggleStartMs   = 0;
unsigned long wiggleEndMs     = 0;      // TIMED mode only
unsigned long wiggleCount     = 0;

// ==================== LED STATE (WS2812 RGB on GPIO48) ====================
uint8_t ledR = 0, ledG = 0, ledB = 0;
bool    ledOn = false;
int           ledBlinkRemaining = 0;    // remaining ON phases
bool          ledBlinkPhaseOn   = false;
unsigned long ledBlinkLast      = 0;
int           ledBlinkOnMs       = 200;
int           ledBlinkOffMs      = 200;
uint8_t       ledBlinkR = 0, ledBlinkG = 0, ledBlinkB = 0;

// ==================== PC LOCK STATE TRACKING ====================
enum PCLockState { PC_STATE_UNKNOWN, PC_STATE_LOCKED, PC_STATE_UNLOCKED };
PCLockState pcLockState = PC_STATE_UNKNOWN;

const char* lockStateStr() {
    switch (pcLockState) {
        case PC_STATE_LOCKED:   return "locked";
        case PC_STATE_UNLOCKED: return "unlocked";
        default:                return "unknown";
    }
}

// ==================== HOST OS DETECTION ====================
// Which computer the board is plugged into steers the lock shortcut, the gesture
// combos, the app-switch modifier and the keyboard layout, so getting it wrong is
// immediately visible to whoever is holding the phone.
//
// It used to be probed by tapping Num Lock and timing the host's LED reply. That
// was wrong in three ways, all of them measured on real hardware: it changed
// state on the user's PC, the "no reply" branch never undid the toggle it had
// just caused, and an 800 ms window turned any slow host into a Mac. The same
// board against one Windows laptop resolved in 5 s on one boot and was still
// undecided 9 s into the next.
//
// Detection is now passive. A host identifies itself during enumeration without
// being asked anything, by the shape of its own descriptor reads:
//
//   String reads  the discriminator. macOS reads a string descriptor twice -
//                 two bytes first to learn its length, then the whole thing -
//                 so the same index arrives back to back. Windows and Linux ask
//                 once with a 255 byte read and never repeat an index. This is
//                 the signal the keyboardio FingerprintUSBHost work found and
//                 QMK's os_detection ships; there it is read off the setup
//                 packet's wLength, which the Arduino layer does not expose, so
//                 the back-to-back repeat is used as the same evidence.
//   SET_IDLE      NOT a discriminator. v3.7 assumed only Windows and Linux sent
//                 it; measured on a real Mac, macOS sends it too. Still counted
//                 and still reported, because it is evidence a host is there.
//   SET_PROTOCOL  every host sends it, so it only means "a host is enumerating
//                 us" and is what opens the decision window.
//   LED report    an unsolicited lock-key report. Windows sends one at
//                 enumeration to sync the lock LEDs, so it corroborates a PC,
//                 but it is corroboration only - macOS sends one whenever Caps
//                 Lock changes.
//
// Nothing is typed, so there is nothing to undo, and it re-arms whenever the bus
// drops - which is what makes carrying the board from a Mac to a PC work without
// a reboot.
//
// Deliberately NOT used: the MS OS string descriptor at index 0xEE, which only
// Windows requests. Windows caches that answer per VID/PID/bcdDevice under
// HKLM\SYSTEM\CurrentControlSet\Control\usbflags and never asks again. Verified
// on the development PC, where this board was already recorded as osvc=00 00. It
// would fire once on a fresh machine and then make that same machine look like a
// Mac on every plug-in afterwards.
HostOS hostOsDetected = OS_UNKNOWN;   // what this enumeration implied
HostOS hostOsManual   = OS_UNKNOWN;   // user override; OS_UNKNOWN = trust detection
// Which host OSes the user has set up for Unicode typing, as bits (1 << HostOS).
// A keyboard sends key positions, never characters, so emoji and accents need
// the host's own hex-entry method - and that method types junk on a host that
// was not set up for it. Hence per OS, off until the user says it is ready.
uint8_t unicodeHosts = 0;

const char* hostOsName(HostOS o) {
    switch (o) {
        case OS_WINDOWS: return "windows";
        case OS_MAC:     return "mac";
        case OS_LINUX:   return "linux";
        default:         return "unknown";
    }
}

// All four counters are written only from the USB event task and read only from
// loop(); a plain volatile is enough for that one-writer/one-reader hand-off.
volatile uint32_t ledEventCount   = 0;
volatile uint8_t  ledStateBits    = 0;
volatile uint32_t usbSetIdleCount = 0;   // SET_IDLE only - the Mac-vs-PC signal
volatile uint32_t usbCtrlCount    = 0;   // any HID control request - "a host is there"

void keyboardLedCb(void* /*arg*/, esp_event_base_t /*base*/, int32_t /*id*/, void* data) {
    arduino_usb_hid_keyboard_event_data_t* d = (arduino_usb_hid_keyboard_event_data_t*)data;
    ledStateBits = d->leds;
    ledEventCount++;
}

// Declared in USB.cpp with C++ linkage and no public header, so it is forward
// declared here exactly as the core's own .cpp files do. The event loop it posts
// to is created in the ESPUSB constructor, which runs before setup().
esp_err_t arduino_usb_event_handler_register_with(esp_event_base_t event_base, int32_t event_id,
                                                  esp_event_handler_t event_handler, void* event_handler_arg);

// What the host asked for, kept as values, not just counted (docs/AI_CONTROL_RESEARCH.md,
// idea 5). SET_PROTOCOL says which HID protocol the host wants: 0 = boot, which is what
// firmware (BIOS/UEFI) keyboard drivers select, 1 = report, which operating systems use.
// The log keeps the last few with the board's millis(), so a reset reads as
// "boot @t, then report @t+8 s": firmware, then the OS. Passive: nothing is sent.
volatile int8_t   usbProtocol  = -1;     // -1 = no SET_PROTOCOL since power-on
volatile int16_t  usbIdleRate  = -1;     // last SET_IDLE rate, 4 ms units (0 = report only on change)
#define USB_PROTO_LOG_LEN 8
volatile uint32_t usbProtoLogT[USB_PROTO_LOG_LEN] = {0};
volatile uint8_t  usbProtoLogP[USB_PROTO_LOG_LEN] = {0};
volatile uint8_t  usbProtoLogN = 0;      // entries written, wraps

void usbHidCtrlCb(void* /*arg*/, esp_event_base_t /*base*/, int32_t id, void* data) {
    const arduino_usb_hid_event_data_t* d = (const arduino_usb_hid_event_data_t*)data;
    if (id == ARDUINO_USB_HID_SET_IDLE_EVENT) {
        usbSetIdleCount++;
        if (d) usbIdleRate = d->set_idle.idle_rate;
    } else if (id == ARDUINO_USB_HID_SET_PROTOCOL_EVENT && d) {
        usbProtocol = (int8_t)d->set_protocol.protocol;
        uint8_t i = usbProtoLogN % USB_PROTO_LOG_LEN;
        usbProtoLogT[i] = millis();
        usbProtoLogP[i] = d->set_protocol.protocol;
        usbProtoLogN++;
    }
    usbCtrlCount++;
}

// How the host reads our string descriptors, which is the one signal that tells
// macOS from Windows. The core defines this callback __attribute__((weak)) in
// esp32-hal-tinyusb.c, so this definition replaces it at link time.
//
// It has to rebuild the descriptor itself, because the core's string table is
// file-static and unreachable from here. The strings come straight back out of
// the USB object, which is the same place the core got them, so the board
// enumerates byte for byte as it did before - same manufacturer, same product,
// same MAC-derived serial, so the host does not see a new device.
volatile uint32_t usbStrReqCount    = 0;  // GET_DESCRIPTOR(String) requests
volatile uint32_t usbStrRereadCount = 0;  // ...that asked for the same index again
#define USB_STR_SEQ_LEN 16
volatile uint8_t  usbStrSeq[USB_STR_SEQ_LEN] = {0};  // the last few indices asked for
volatile uint8_t  usbStrSeqHead = 0;
volatile uint16_t usbStrSeen   = 0;     // string indices (1..15) asked for since detectArm()
volatile uint16_t usbStrPaired = 0;     // ...that were asked for twice in a row
// "const uint16_t*", not "uint16_t const*": the same type, but Arduino's sketch preprocessing on Linux turned the
// latter into "uint16_tconst" and CI could not build (2026-12-18).
extern "C" const uint16_t* tud_descriptor_string_cb(uint8_t index, uint16_t /*langid*/) {
    static uint16_t desc[127];
    static uint8_t  lastIndex = 0xFF;   // only ever touched from the USB task

    usbStrReqCount++;
    if (index == lastIndex) usbStrRereadCount++;
    {
        uint16_t seen = usbStrSeen, paired = usbStrPaired;
        hdNote(index, lastIndex, &seen, &paired);
        usbStrSeen = seen; usbStrPaired = paired;
    }
    lastIndex = index;
    // Kept so the raw fingerprint can be read off a phone. An enumeration is a
    // dozen requests at most, so the last sixteen are the whole of it.
    usbStrSeq[usbStrSeqHead] = index;
    usbStrSeqHead = (usbStrSeqHead + 1) % USB_STR_SEQ_LEN;

    uint8_t chrCount;
    if (index == 0) {
        desc[1] = 0x0409;               // LANGID: English (United States)
        chrCount = 1;
    } else {
        const char* str;
        switch (index) {
            case 1:  str = USB.manufacturerName(); break;
            case 2:  str = USB.productName();      break;
            case 3:  str = USB.serialNumber();     break;
            // Interface names the core adds for itself. Cosmetic, but they must
            // resolve: a stalled string request during enumeration is the kind
            // of thing a host holds against a device.
            default: str = "TinyUSB Device";       break;
        }
        if (!str) return NULL;
        size_t len = strlen(str);
        if (len > 126) len = 126;
        chrCount = (uint8_t)len;
        for (uint8_t i = 0; i < chrCount; i++) desc[1 + i] = str[i];
    }
    desc[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * chrCount + 2));
    return desc;
}

// Ticked from loop(), so nothing here blocks.
enum DetectPhase : uint8_t {
    DET_IDLE,      // no host enumerating; counters baselined, waiting
    DET_WATCHING,  // a host turned up, collecting signals
    DET_SETTLED    // verdict reached for this enumeration
};
DetectPhase detectPhase = DET_IDLE;
uint32_t detectAt       = 0;      // millis() the window opened
bool     detectMounted  = false;  // last tud_mounted(), to spot the bus dropping
uint32_t detectIdleBase = 0;      // counter values when this enumeration began
uint32_t detectCtrlBase = 0;
uint32_t detectLedBase  = 0;
uint32_t detectStrBase  = 0;
uint32_t detectRerdBase = 0;
#define DETECT_WINDOW_MS 3000     // enumeration chatter is over well inside this

// The OS the rest of the firmware acts on, and where it came from.
HostOS hostOs() { return hostOsManual != OS_UNKNOWN ? hostOsManual : hostOsDetected; }
const char* hostOsSource() {
    if (hostOsManual   != OS_UNKNOWN) return "manual";
    if (hostOsDetected != OS_UNKNOWN) return "auto";
    // A host that enumerated us but said nothing we recognise. Saying so lets the
    // dashboard ask, instead of spinning on "Detecting..." forever the way the
    // Num Lock probe used to when its reply never came.
    return (detectPhase == DET_SETTLED) ? "undetermined" : "pending";
}
// True when the effective OS is a Mac - the one branch nearly every mapping needs.
inline bool hostIsMac() { return hostOs() == OS_MAC; }

const char* detectPhaseStr() {
    switch (detectPhase) {
        case DET_WATCHING: return "watching";
        case DET_SETTLED:  return "settled";
        default:           return "idle";
    }
}

void announceHostOs() {
    StaticJsonDocument<192> doc;
    doc["event"]            = "host_os";
    doc["host_os"]          = hostOsName(hostOs());
    doc["host_os_source"]   = hostOsSource();
    // Sent even when a manual pin is in force, so the dashboard can point out
    // that the pinned OS and the computer actually attached disagree.
    doc["host_os_detected"] = hostOsName(hostOsDetected);
    String out;
    serializeJson(doc, out);
    // Push it so an open dashboard reskins immediately rather than on its next poll.
    wsTell(out);
    serialLine(COM_SERIAL, out);
}

// Back to waiting for a host. Baselines the counters so only the next
// enumeration is judged, and leaves hostOsDetected alone on purpose: holding the
// last answer on screen until a new one is reached means a momentary bus glitch
// does not blank the UI, while a genuine move to another computer replaces it a
// few seconds after that computer enumerates us.
void detectArm() {
    detectIdleBase = usbSetIdleCount;
    detectCtrlBase = usbCtrlCount;
    detectLedBase  = ledEventCount;
    detectStrBase  = usbStrReqCount;
    detectRerdBase = usbStrRereadCount;
    usbStrSeen     = 0;
    usbStrPaired   = 0;
    detectPhase    = DET_IDLE;
}

// The verdict for the enumeration currently being judged, from the deltas since
// detectArm(). Split out because DET_SETTLED runs it again for a host that was
// still enumerating when the window closed.
HostOS detectVerdict() {
    uint32_t rereads = usbStrRereadCount - detectRerdBase;
    uint32_t strReqs = usbStrReqCount    - detectStrBase;
    uint32_t leds    = ledEventCount     - detectLedBase;

    // Positive Mac evidence: a host that reads a string's length before reading
    // the string itself, for string after string. It is a ratio rather than a
    // count because Windows does it too, just not as a habit - measured on
    // Windows 11 against this board, 11 string requests of which 2 were repeats.
    // macOS repeats every index, so half its requests or more are repeats.
    // The rule and why it changed: host_detect.h.
    if (hdLooksMac(rereads, strReqs, usbStrSeen, usbStrPaired)) return OS_MAC;
    // A host that read our strings straight through, or synced the lock LEDs at
    // enumeration. Linux does both exactly as Windows does and cannot be told
    // apart this way, so it reads as windows and a Linux user pins it by hand.
    if (strReqs >= 3 || leds > 0) return OS_WINDOWS;
    // Windows caches string descriptors per device, so a board it already knows
    // may say almost nothing on a replug. Guessing from silence is what made
    // v3.7 call every Mac a PC, so silence is reported as silence.
    return OS_UNKNOWN;
}

void kmCable(bool mounted);                 // kb_layout.h
void kmHostChanged();
void updateHostDetect() {
    if (!hidReady) return;
    uint32_t now = millis();

    // Detection keeps running even when the OS is pinned by hand. The pin still
    // wins everywhere it matters, but knowing what was actually detected is what
    // lets the dashboard flag a pin left over from a different computer.
    bool mounted = tud_mounted();
    if (detectMounted && !mounted) detectArm();
    if (detectMounted != mounted) kmCable(mounted);   // a layout belongs to the computer it was read from
    detectMounted = mounted;
    kmHostChanged();

    switch (detectPhase) {
        case DET_IDLE:
            if (mounted || usbCtrlCount != detectCtrlBase || ledEventCount != detectLedBase) {
                detectAt    = now;
                detectPhase = DET_WATCHING;
            }
            break;

        case DET_WATCHING: {
            if (now - detectAt < DETECT_WINDOW_MS) break;
            HostOS verdict = detectVerdict();
            detectPhase = DET_SETTLED;
            if (verdict != hostOsDetected) {
                hostOsDetected = verdict;
                announceHostOs();
            }
            break;
        }

        case DET_SETTLED:
            // A host slower than the window is what broke the old probe: it was
            // called a Mac and never reconsidered. Evidence arriving late now
            // answers an open question - but only an open one. A settled verdict
            // stands until the bus drops and a new enumeration replaces it,
            // because the host's own later traffic (a Caps Lock LED report, a
            // Device Manager refresh) is not another enumeration.
            if (hostOsDetected == OS_UNKNOWN) {
                HostOS late = detectVerdict();
                if (late != OS_UNKNOWN) {
                    hostOsDetected = late;
                    announceHostOs();
                }
            }
            break;

        default: break;
    }
}

// ==================== TIMING DEFAULTS (ms) ====================
#define WAKE_DELAY      1500  // after pressing Esc, wait for password field
#define CAD_DELAY       2000  // after Ctrl+Alt+Del, wait for password field
#define POST_TYPE_DELAY  200  // after typing password, before Enter
#define CHAR_DELAY        10  // between individual keystrokes

// ==================== RESPONSE BUFFERING ====================
// When a command arrives via WiFi, we execute the same handler as serial
// but also need to send the final JSON back over HTTP. We buffer it here.
String lastJsonResponse = "";

// ==================== FUNCTION PROTOTYPES ====================
void processCommand(const String& line, CmdSource src);
void handleUnlock(const JsonDocument& inDoc);
void handleType(const JsonDocument& inDoc);
void handlePress(const JsonDocument& inDoc);
void handleLock(const JsonDocument& inDoc);
void handleSetLockState(const JsonDocument& inDoc);
void handleSetHostOs(const JsonDocument& inDoc);
void handleTestHid();
void handlePing(bool fromWifi);
void handleDeviceStatus(bool fromWifi);
void handleEcho(const JsonDocument& inDoc);
void handleWifiConfigure(const JsonDocument& inDoc);
void handleWifiStatus();
void handleWifiDisconnect();
void handleApConfigure(const JsonDocument& inDoc);
bool pressKeyCombo(const char* comboStr);   // false: this computer's layout has no key for it, nothing pressed
extern const km::Map* kmNow;                 // keymap.h: how to type here; nullptr is US
bool pressQueued(const char* comboStr);
void pressTick();
void pressDrain();
void kmBegin();                             // kb_layout.h: the computer's keyboard layout
void kmNoKey(const char* what);
bool screenKey(const char* name, bool isDown);
void handleKbLayout(const JsonDocument& inDoc);
void handleKbTest();
extern typer::T* typerQp;
#define typerQ (*typerQp)            // allocated at the start of setup() - in PSRAM when there is some
extern uint8_t typeCps;
extern bool typeRhythm;
extern int typerSkipped;
void typerTick();
void termTypedHook();                   // term_task.h: the typing engine finished a job
#define FAST_BURST_MS 12                // the longest one loop() pass spends typing a fast job
void typerFinishChar();
void typerStop();
uint16_t typePlanOne(const char* text, uint16_t pos, typer::Op* ops, uint8_t* n, int* skipped);
void handleTypeSettings(const JsonDocument& inDoc);
void handleTypePause(const JsonDocument& inDoc);
void handleTypeStop();
uint8_t mapKeyName(const String& name);
int typeString(const char* text);
void handleSetUnicode(const JsonDocument& inDoc);
void handleUnicodeTest(const JsonDocument& inDoc);
void sendJson(const JsonDocument& doc);
void sendWifiResponse();
void setupWifi();
void startAP();
void staBeginJoin(const String& ssid, const String& pass, bool useStatic);
void updateStaJoin();
const char* staPhaseStr();
const char* wlStatusStr(int s);
void setupWebRoutes();
void checkWifiConnection();
void staCameOnline(const String& ip);
void netOwnerHere(bool computer);
bool netSimRides(const String& ssid);
uint32_t netSimSubnet(const String& ssid, uint32_t real);
uint32_t netSimRouter(const String& ssid, uint32_t real);
void netRouterTick();
void linkCheckTick();
void handleLinkCheck(JsonDocument& doc);
bool netSimOwnersAway();
uint32_t netSimMs(uint32_t ms);
uint32_t netSimMsHere(uint32_t ms);
int netSimLinkRssi();
void netScanResults(int n, std::vector<String>& names, std::vector<int>& rssi);
void handleNetSim(const JsonDocument& in);
void netMaybeMove();
void onStaEvent(arduino_event_id_t event, arduino_event_info_t info);
void staWentAway();
void staScheduleRetry();
void staSuperviseScan();
void netSelect(int i);
void netToFront(int i);
void netRemove(int i);
int netFind(const String& ssid);
void netSave();
void netLoad(const String& legacySsid, const String& legacyPass);
void handleWifiNetworks();
void handleWifiForget(const JsonDocument& inDoc);
void handleWifiPrefer(const JsonDocument& inDoc);
void wifiPreferCore(int i, bool now, bool force, int askerWs, JsonDocument& d);
void netMoveTick();
int netOfAddress(uint32_t ip);
int netOfComputer(uint32_t ip, uint32_t rt, bool onLink);   // D-33
bool netArpMac(uint32_t ip, uint8_t mac[6]);                 // D-35
void handleWol(const JsonDocument& in);                      // D-35, companion.h
void handleNetHere();
void handleMiniStatus();
void handleMiniLeave();
void miniKeys();
void miniTasks();
void handleMini(const char* cmd, const JsonDocument& in);
bool netHostIsName(const char* host);
void handleNetFault(const JsonDocument& inDoc);
void handleInternetShare(const JsonDocument& inDoc);
void applyInternetShare();
void handleWifiScan();

// Power + exposure (v3.4)
const char* powerModeStr();
const char* resetReasonStr();
void setRadioAwake(bool awake);
void noteActivity();
void applyPowerMode();
void updatePower();
void stopAP();
void restartAP();
void handlePowerMode(const JsonDocument& inDoc);
bool clientIsAp(const IPAddress& ip);
bool peerAllowed(const IPAddress& ip);
void staLinkLocalOnly();
const char* linkQuality(int rssi);
bool validUtf8(const char* s, size_t len);
bool hasControlChars(const char* s, size_t len);
void handleStorageInfo();
void handleClients();
void handleTempLog();

// Mouse / wiggle / LED (Phase 3.2)
void handleWiggle(const JsonDocument& inDoc);
void handleWiggleStop(const JsonDocument& inDoc);
void updateWiggle();
void doJiggle();
const char* wiggleModeStr();
void handleMouseMove(const JsonDocument& inDoc);
void handleMouseClick(const JsonDocument& inDoc);
void handleMousePress(const JsonDocument& inDoc);
void handleMouseRelease(const JsonDocument& inDoc);
void handleMouseScroll(const JsonDocument& inDoc);
uint8_t mapMouseButton(const char* name);
void pressModifiersOnly(const char* comboStr);
void handleLedSet(const JsonDocument& inDoc);
void handleLedBlink(const JsonDocument& inDoc);
void handleLedStatus();
void updateLedBlink();
void updateFind();
void ledApply(uint8_t r, uint8_t g, uint8_t b);
bool colorNameToRGB(const char* name, uint8_t& r, uint8_t& g, uint8_t& b);

// Trackpad / remote-control additions (v3.4)
void hidMouseMove(int32_t dx, int32_t dy, int32_t wheel, int32_t pan);
void hidMouseAbs(int32_t x, int32_t y);
void hidMouseButtons(uint8_t mask, uint8_t action, uint8_t count);
void replyRaw(String out);
void onWsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len);
void startWebSocket();
void startMdns(const String& suffix);
void handleMedia(const JsonDocument& inDoc);
void handleSystemCtl(const JsonDocument& inDoc);
void handleGesture(const JsonDocument& inDoc);
void handlePresenter(const JsonDocument& inDoc);
void handleMouseAbs(const JsonDocument& inDoc);
void handlePointerMode(const JsonDocument& inDoc);
void handleGamepadEnable(const JsonDocument& inDoc);
void handleGamepadCmd(const JsonDocument& inDoc);
void handleAuth(const JsonDocument& inDoc);
bool pinCheck(const char* candidate);
bool pinLocked();
uint32_t pinLockRemaining();
void handleSetAuth(const JsonDocument& inDoc);
void handleApPassword();
String makeApPassword();
void handleSetVerbose(const JsonDocument& inDoc);
void handleMacroSave(const JsonDocument& inDoc);
void handleMacroGet(const JsonDocument& inDoc);
void handleMacroList();
void handleMacroRun(const JsonDocument& inDoc);
void handleMacroDelete(const JsonDocument& inDoc);
void handleDo(const JsonDocument& inDoc);
void handleActions(const JsonDocument& inDoc);
void handleOpen(const JsonDocument& inDoc);
void handleSteps(const JsonDocument& inDoc);
void handleTermRun(const JsonDocument& inDoc);   // term_task.h (D-24)
extern uint8_t kbCharMs;
void handleAgentHold(const JsonDocument& inDoc); // agent_link.h (D-25)
void handleTermStop();
void termStatus(JsonDocument& doc);
static void termTick();
static bool termLine(const String& line);
static bool termCapturing();
static void termLongLine(const String& line);
uint16_t mediaUsage(const char* key);
void buildStatusDoc(JsonDocument& doc);
void handleUiSave(const JsonDocument& inDoc);
void handleUiGet();
void handleKeyDown(const JsonDocument& inDoc);
void handleKeyUp(const JsonDocument& inDoc);
void handleKeyReleaseAll();
void handlePcSave(const JsonDocument& inDoc);
void handlePcList();
void handlePcDelete(const JsonDocument& inDoc);
HostOS pcOs(int slot);
void handleVaultList();
void handleVaultSave(const JsonDocument& inDoc);
void handleVaultGet(const JsonDocument& inDoc);
void handleVaultType(const JsonDocument& inDoc);
void handleVaultDelete(const JsonDocument& inDoc);
void handleVaultWipe();
void handleVaultPin(const JsonDocument& inDoc);
void vaultWipeAll();
int  vaultCount();
String pcPassword(int slot);
uint8_t hidKeyFor(const char* name);

// Screen sharing with the companion app: pairing, heartbeats, viewer tickets.
// Uses the globals above, so it is included here, after them.
#include "companion.h"
// The agent link (D-20): a paired Companion over the native USB, off by default.
#include "agent_link.h"

// Updates: which slot runs, the self-test after an update, rollback (docs/OTA.md).
static void broadcastJson(const JsonDocument& doc);
#include "ota.h"
#define PC_SLOTS 8                  // saved computers (SAVED PC PASSWORDS)
static String pcKey(char kind, int slot);
static bool needHid();
#include "kb_layout.h"              // D-56: which layout the computer has, and typing by it

// ==================== CHIP TEMPERATURE ====================
// The ESP32-S3's own die sensor, kept by thermal.h: status shows now and the peak
// since start, temp_log the last four hours a minute at a time. It measures the chip,
// not the air (thermal.h says why that matters).
//
// Watching it must cost the input path nothing (DECISIONS.md D-13), so it is read by
// its own task on core 0 at the lowest working priority, never from loop() (core 1,
// where the pointer stream and the dashboard live). loop() and the handlers only copy
// what the task left, under a spinlock held for that copy alone. Every read is timed;
// thermal::guardTick switches the sensor off for good if reads turn slow. The driver
// starts in its -10..80 °C band and moves to 50..125 °C near the top (thermal::nextBand)
// so a hot chip is never read at a saturated band edge. Only this task touches the
// driver (it is not thread safe, per ESP-IDF).
temperature_sensor_handle_t tempSensor = nullptr;
thermal::Log thermalLog;                           // written by the task, under thermalMux
thermal::Guard thermalGuard;                       // ditto
thermal::Band thermalBand = thermal::BAND_LOW;     // the task's own
portMUX_TYPE thermalMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool thermalSensorUp = false;

static void thermalSensorStart() {
    if (tempSensor) {                              // a band change: start the driver again
        temperature_sensor_disable(tempSensor);
        temperature_sensor_uninstall(tempSensor);
        tempSensor = nullptr;
    }
    temperature_sensor_config_t low = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    temperature_sensor_config_t high = TEMPERATURE_SENSOR_CONFIG_DEFAULT(50, 125);
    temperature_sensor_config_t& cfg = thermalBand == thermal::BAND_HIGH ? high : low;
    if (temperature_sensor_install(&cfg, &tempSensor) != ESP_OK) { tempSensor = nullptr; return; }
    if (temperature_sensor_enable(tempSensor) != ESP_OK) {
        temperature_sensor_uninstall(tempSensor);
        tempSensor = nullptr;
    }
}

static void thermalTask(void*) {
    thermalSensorStart();
    thermalSensorUp = tempSensor != nullptr;
    for (;;) {
        const uint32_t t0 = micros();
        float c = NAN;
        const bool ok = tempSensor && temperature_sensor_get_celsius(tempSensor, &c) == ESP_OK;
        const uint32_t us = micros() - t0;
        int16_t now;
        bool on;
        portENTER_CRITICAL(&thermalMux);
        thermal::reading(thermalLog, c, ok, millis() / 1000);
        on = thermal::guardTick(thermalGuard, us);
        if (!on) thermalLog.nowDeci = thermal::NONE;
        now = thermalLog.nowDeci;
        portEXIT_CRITICAL(&thermalMux);
        if (!on) {                                 // too slow: never read again until the next start
            if (tempSensor) { temperature_sensor_disable(tempSensor); temperature_sensor_uninstall(tempSensor); tempSensor = nullptr; }
            thermalSensorUp = false;
            vTaskDelete(nullptr);
        }
        const thermal::Band b = thermal::nextBand(thermalBand, now);
        if (b != thermalBand) { thermalBand = b; thermalSensorStart(); thermalSensorUp = tempSensor != nullptr; }
        vTaskDelay(pdMS_TO_TICKS(thermal::SAMPLE_MS));
    }
}

void thermalBegin() {
    xTaskCreatePinnedToCore(thermalTask, "thermal", 4096, nullptr, 1, nullptr, 0);   // the driver logs, which needs stack
}

// What the task left, copied in one short critical section.
static void thermalSnapshot(int16_t& now, int16_t& peak, uint32_t& worstUs, bool& off, uint32_t& errors) {
    portENTER_CRITICAL(&thermalMux);
    now = thermalLog.nowDeci; peak = thermalLog.peakDeci; worstUs = thermalGuard.worstUs;
    off = thermalGuard.off; errors = thermalLog.errors;
    portEXIT_CRITICAL(&thermalMux);
}

void handleTempLog() {
    static int16_t pts[thermal::LOG_LEN];
    portENTER_CRITICAL(&thermalMux);               // 480 bytes copied, nothing else
    const uint16_t n = thermal::unroll(thermalLog, pts);
    const uint32_t last = thermal::lastLoggedAt(thermalLog), errors = thermalLog.errors;
    portEXIT_CRITICAL(&thermalMux);
    DynamicJsonDocument doc(512 + 8 * thermal::LOG_LEN);
    doc["status"] = "ok";
    doc["reply"] = "temp_log";
    doc["period_s"] = thermal::LOG_PERIOD_S;
    doc["uptime_sec"] = millis() / 1000;
    doc["last_s"] = last;
    doc["errors"] = errors;
    doc["sensor"] = (bool)thermalSensorUp;
    JsonArray t = doc.createNestedArray("tenths");   // oldest first, one per minute; null = no reading that minute
    for (uint16_t i = 0; i < n; i++) {
        if (pts[i] == thermal::NONE) t.add(nullptr);
        else t.add(pts[i]);
    }
    sendJson(doc);
}

// ==================== RECOVERY MODE ====================
// Why the board will not open recovery now, or nullptr: not while a restart would
// cost an update (ota_logic.h says which steps). A mere check is no reason - the
// board checks soon after joining WiFi, just when someone may be pressing BOOT.
const char* recoveryRefusal() {
    return otaRecoveryRefusal(otaPendingVerify(), job.step);   // ota_logic.h, unit-tested
}

void recoveryBlink(uint8_t r, uint8_t g, uint8_t b, int times, int onMs, int offMs) {
    ledBlinkR = r; ledBlinkG = g; ledBlinkB = b;
    ledBlinkOnMs = onMs; ledBlinkOffMs = offMs;
    ledBlinkRemaining = times;
    ledBlinkPhaseOn = true;
    ledBlinkLast = millis();
    ledApply(r, g, b);
}

// BOOT reached 8 s: say whether letting go will open recovery.
void recoveryHoldReached(const char* why) {
    StaticJsonDocument<160> doc;
    doc["event"] = "recovery";
    doc["state"] = why ? "refused" : "ready";
    if (why) doc["why"] = why;
    broadcastJson(doc);
    if (why) recoveryBlink(255, 0, 0, 2, 400, 250);       // red, twice: not now
    else     recoveryBlink(255, 110, 0, 3, 150, 150);     // amber, three quick: let go
    COM_SERIAL.printf("[REC] BOOT held 8 s: %s\n", why ? why : "letting go opens recovery");
}

// BOOT let go after 8 s: restart once with the recovery link. Nothing stays held.
void recoveryEnter() {
    rtcRecoveryMagic = RECOVERY_MAGIC;
    Keyboard.releaseAll();
    hidMouseButtons(0x07, 0, 1);
    COM_SERIAL.println("[REC] Restarting into recovery");
    pendingRestartAt = millis() + 100;
}

// Leave recovery: a restart into a normal boot, after any reply has left.
void recoveryClose(const char* why) {
    recoveryClosing = true;
    COM_SERIAL.printf("[REC] Closing (%s): restarting without the recovery link\n", why);
    Keyboard.releaseAll();
    hidMouseButtons(0x07, 0, 1);
    pendingRestartAt = millis() + 300;
}

// From loop(): the recovery link's lines, read without blocking (half a line
// never stalls the pointer path), one command per pass as on the COM port.
void recoveryTick() {
    static String line;
    static bool overflow = false;
    while (recoverySerial->available() > 0) {
        int c = recoverySerial->read();
        if (c < 0) break;
        if (c == '\n') {
            line.trim();
            replySerial = recoverySerial;
            if (overflow) recoverySerial->println("{\"status\":\"error\",\"message\":\"Line too long\"}");
            else if (line.length() > 0) processCommand(line, SRC_SERIAL);
            replySerial = &COM_SERIAL;
            recoveryLastAt = millis();
            line = "";
            overflow = false;
            break;
        }
        if (overflow) continue;
        if (line.length() >= SERIAL_LINE_MAX) { overflow = true; line = ""; continue; }
        line += (char)c;
    }
    if (!recoveryClosing && millis() - recoveryLastAt >= (resetBoot ? RESET_IDLE_MS : RECOVERY_IDLE_MS) && !recoveryRefusal())
        recoveryClose("idle");
}

void handleRecoveryExit() {
    StaticJsonDocument<192> doc;
    if (!recoveryBoot) {
        doc["status"] = "error"; doc["reply"] = "not_in_recovery";
        doc["message"] = "Recovery mode is not open";
    } else {
        if (!recoveryClosing) recoveryClose("asked");
        doc["status"] = "ok"; doc["reply"] = "recovery_exit"; doc["restart"] = true;
    }
    sendJson(doc);
}

// ==================== FACTORY RESET ====================
// docs/FACTORY_RESET.md. Kept: the board's own name and WiFi password (ap_genpw), and
// the update journal. Erased: everything a person set up.

// Nothing set up: no PIN, no home network, no paired computer, nothing stored.
bool boardIsFresh() {
    return authToken.length() == 0 && netCount == 0 && compPairedCount() == 0 && vaultCount() == 0 && !mini::seen.home;
}

void factoryWipe() {
    static const char* const gone[] = {"vault", "macros", "pcprof", "compan", "hid_cfg"};
    for (const char* ns : gone) { preferences.begin(ns, false); preferences.clear(); preferences.end(); }
    mini::forget();
    preferences.begin("wifi_cfg", false);
    String gen = preferences.getString("ap_genpw", "");
    preferences.clear();
    if (gen.length() >= 8) {                        // the board's own password is its password again
        preferences.putString("ap_genpw", gen);
        preferences.putBool("ap_gen", true);
        preferences.putString("ap_pass", gen);
    }
    preferences.end();
    preferences.begin("ota", false);                // the choices only: the journal stays
    preferences.remove("auto"); preferences.remove("autosec"); preferences.remove("src");
    preferences.end();
    COM_SERIAL.print("[RESET] Factory reset: settings, PIN, networks, vault, macros and pairings erased\r\n");
}

static void factoryReply(const char* reply, const char* message) {
    StaticJsonDocument<256> d;
    d["status"] = "error"; d["reply"] = reply; d["message"] = message;
    sendJson(d);
}

// {"cmd":"factory_reset","confirm":true} over USB (COM, or recovery mode opened with
// the pinhole) or over WiFi behind the PIN gate; {"cmd":"factory_reset","proof":hex}
// on a paired-reset link. An approved request names itself with "request".
void handleFactoryReset(const JsonDocument& in) {
    const char* why = recoveryRefusal();
    if (why) { factoryReply(why, "Not while an update is being installed or checked after a restart"); return; }
    const bool onResetLink = cmdSource == SRC_SERIAL && resetBoot && replySerial == recoverySerial;
    if (onResetLink) {
        uint8_t proof[32], want[32];
        int pi = compFindPaired(resetPc);
        char msg[96], idh[33], tokh[33];
        comp_hex(resetPc, 16, idh); comp_hex(resetTok, 16, tokh);
        snprintf(msg, sizeof(msg), "factory_reset|%s|%s", idh, tokh);
        bool ok = resetTokLive && pi >= 0 && comp_hex_parse(in["proof"] | "", proof, 32) &&
                  comp_hmac(compPaired[pi].key, msg, want) == 0 && comp_ct_equal(want, proof, 32);
        resetTokLive = false;                        // one try, right or wrong
        if (!ok) { factoryReply("bad_proof", "This computer could not prove it is paired with the board"); return; }
    } else if (!(in["confirm"] | false)) {
        factoryReply("confirm_needed", "Send \"confirm\": true - everything on the board will be erased");
        return;
    }
    bool approvedRequest = false;
    if (cmdSource != SRC_SERIAL && resetReq.state == 1) {
        uint8_t rid[16];
        if (comp_hex_parse(in["request"] | "", rid, 16) && comp_ct_equal(rid, resetReq.id, 16)) {
            resetReq.state = 3;
            approvedRequest = true;
        }
    }
    factoryWipe();
    StaticJsonDocument<160> d;
    d["status"] = "ok"; d["reply"] = "factory_reset"; d["restart"] = true;
    sendJson(d);
    Keyboard.releaseAll();
    hidMouseButtons(0x07, 0, 1);
    recoveryClosing = true;                          // a reset link must not stay open for another try
    // An approved request: long enough for the asking computer, which polls once a
    // second, to see "approved" - afterwards the board is off its home network.
    pendingRestartAt = millis() + (approvedRequest ? 2500 : 500);
}

void handleFactoryResetDecline(const JsonDocument& in) {
    uint8_t rid[16];
    StaticJsonDocument<160> d;
    if (resetReq.state == 1 && comp_hex_parse(in["request"] | "", rid, 16) && comp_ct_equal(rid, resetReq.id, 16)) {
        resetReq.state = 2;
        d["status"] = "ok"; d["reply"] = "factory_reset_decline";
    } else {
        d["status"] = "error"; d["reply"] = "no_request"; d["message"] = "No such request is waiting";
    }
    sendJson(d);
}

// POST /api/companion {op:"reset", id, chal, mac}: a paired computer asks; proof as
// for updates, HMAC-SHA256 over "reset|" id "|" chal. The board then restarts with
// the paired-reset link and gives the computer the token it must sign over the cable.
static void compReset(const JsonDocument& in, uint32_t) {
    uint8_t id[16], chal[16], mac[32], want[32];
    const char* ch = in["chal"] | "";
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(ch, chal, 16) || !comp_hex_parse(in["mac"] | "", mac, 32)) {
        compRefuse(400, "bad_request", "Malformed reset request"); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    CompPaired& c = compPaired[i];
    if (!compChalTake(c, chal)) { compRefuse(401, "stale_chal", "Ask for a new challenge"); return; }
    char msg[96], idh[33];
    comp_hex(id, 16, idh);
    snprintf(msg, sizeof(msg), "reset|%s|%s", idh, ch);
    if (comp_hmac(c.key, msg, want) != 0 || !comp_ct_equal(want, mac, 32)) {
        compRefuse(401, "bad_mac", "The reset request's proof is wrong"); return;
    }
    const char* why = recoveryRefusal();
    if (why) { compRefuse(409, why, "Not now"); return; }
    uint8_t tok[16];
    esp_fill_random(tok, 16);
    memcpy(rtcResetPc, id, 16); memcpy(rtcResetTok, tok, 16);
    rtcRecoveryMagic = RESET_MAGIC;
    char tokh[33]; comp_hex(tok, 16, tokh);
    comp_wipe(tok, 16);
    JsonDocument d;
    d["status"] = "ok"; d["token"] = tokh;
    compReply(200, d);
    Keyboard.releaseAll();
    hidMouseButtons(0x07, 0, 1);
    COM_SERIAL.print("[RESET] A paired computer asked: restarting with the USB link for 60 s\r\n");
    pendingRestartAt = millis() + 300;
}

// {op:"reset_request", name}: a computer that is not paired asks; the dashboard shows
// it, and a person approves with the PIN. One at a time.
static void compResetRequest(const JsonDocument& in, uint32_t ip) {
    const char* name = in["name"] | "";
    size_t n = strlen(name);
    bool plain = n > 0 && n <= 32;
    for (size_t k = 0; plain && k < n; k++) plain = (uint8_t)name[k] >= 0x20 && name[k] != 0x7F;
    if (!plain) { compRefuse(400, "bad_request", "A name of 1 to 32 printable characters"); return; }
    if (resetReq.state == 1 && millis() - resetReq.at < RESET_REQ_MS && resetReq.ip != ip) {
        compRefuse(409, "busy", "Another computer is already asking"); return;
    }
    resetReq.state = 1; resetReq.ip = ip; resetReq.at = millis();
    esp_fill_random(resetReq.id, 16);
    memcpy(resetReq.name, name, n); resetReq.name[n] = 0;
    char idh[33]; comp_hex(resetReq.id, 16, idh);
    StaticJsonDocument<160> ev;
    ev["event"] = "factory_reset_request"; ev["name"] = resetReq.name; ev["request"] = idh;
    broadcastJson(ev);
    JsonDocument d;
    d["status"] = "ok"; d["request"] = idh;
    compReply(200, d);
}

// {op:"reset_request_status", request}: waiting, declined, approved or unknown. The
// asking computer polls it, which keeps the request alive.
static void compResetRequestStatus(const JsonDocument& in, uint32_t ip) {
    uint8_t rid[16];
    const char* st = "unknown";
    if (comp_hex_parse(in["request"] | "", rid, 16) && resetReq.state && comp_ct_equal(rid, resetReq.id, 16)) {
        if (resetReq.state == 1 && millis() - resetReq.at >= RESET_REQ_MS) resetReq.state = 0;
        if (resetReq.state == 1 && resetReq.ip == ip) resetReq.at = millis();
        st = resetReq.state == 1 ? "pending" : resetReq.state == 2 ? "declined" : resetReq.state == 3 ? "approved" : "unknown";
    }
    JsonDocument d;
    d["status"] = "ok"; d["state"] = st;
    compReply(200, d);
}

// From loop(): a request nobody asks about any more is forgotten.
void resetRequestTick() {
    if (resetReq.state == 1 && millis() - resetReq.at >= RESET_REQ_MS) resetReq.state = 0;
}

// ==================== SETUP ====================
void setup() {
    overload_begin();                   // a busy core 0 is no reason to restart (D-67)
    // The typing engine's state (~4.3 KB, mostly its text queue) lives in PSRAM when the
    // board has it - the N16R8 has 8 MB - and in internal RAM otherwise. First, before
    // anything that could type.
    {
        void* tq = heap_caps_malloc(sizeof(typer::T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!tq) tq = malloc(sizeof(typer::T));
        typerQp = new (tq) typer::T();
    }
    COM_SERIAL.setRxBufferSize(2048);   // several Mini lines may wait while loop() sends a page
    COM_SERIAL.setTxBufferSize(2048);   // ... and nobody waits for the slow cable
    COM_SERIAL.begin(115200);
    
    unsigned long start = millis();
    while (!COM_SERIAL && millis() - start < 3000) {
        delay(10);
    }
    delay(500);
    
    pinMode(BOOT_BUTTON, INPUT_PULLUP);
    
    COM_SERIAL.println();
    COM_SERIAL.println("========================================");
    COM_SERIAL.printf("HID-Fi %s — ESP32-S3 USB HID + WiFi\n", FW_VERSION + 7);   // "v3.9", not "hid_fi_v3.9"
    COM_SERIAL.println("========================================");

    otaBoot();      // which slot runs; whether a new firmware must still prove itself

    // One-shot: cleared before anything else runs, so a crash or a reset in this
    // boot comes back normally. Never on a boot that must still prove an update.
    {
        const uint32_t magic = rtcRecoveryMagic;
        recoveryBoot = (magic == RECOVERY_MAGIC || magic == RESET_MAGIC) && !otaPendingVerify();
        resetBoot = recoveryBoot && magic == RESET_MAGIC;
        if (resetBoot) {
            memcpy(resetPc, rtcResetPc, 16); memcpy(resetTok, rtcResetTok, 16);
            resetTokLive = true;
        }
        memset(rtcResetPc, 0, 16); memset(rtcResetTok, 0, 16);
        rtcRecoveryMagic = 0;
    }
    replySerial = &COM_SERIAL;
    if (resetBoot) COM_SERIAL.println("[REC] Factory-reset boot: a paired computer may erase this board over USB for 60 s");
    else if (recoveryBoot) COM_SERIAL.println("[REC] Recovery boot: a serial link joins HID on the native USB for 5 minutes");

    for (int i = 0; i < WS_MAX_CLIENTS; i++) { wsAuthed[i] = false; wsFromLan[i] = false; wsOnLink[i] = false; wsOpenedAt[i] = 0; }

    preferences.begin("hid_cfg", true);
    absoluteMode   = preferences.getBool("abs", false);
    gamepadEnabled = preferences.getBool("gpad", false);
    agentLinkOn    = preferences.getBool("agentl", false);
    authToken      = preferences.getString("auth", "");
    verboseLog     = preferences.getBool("verbose", false);
    powerMode      = (PowerMode)preferences.getUChar("pwr", PWR_BALANCED);
    apAutoOff      = preferences.getBool("apoff", false);
    hostOsManual   = (HostOS)preferences.getUChar("os", OS_UNKNOWN);
    unicodeHosts   = preferences.getUChar("uni", 0);
    typeCps        = preferences.getUChar("tcps", 0);
    typeRhythm     = preferences.getBool("trhy", false);
    { String n; if (boardNameClean(preferences.getString("bname", ""), n)) boardName = n; }
    preferences.end();
    if (powerMode > PWR_SAVER) powerMode = PWR_BALANCED;   // guard against a bad stored value
    if (typeCps > typer::CPS_MAX) typeCps = 0;
    if (hostOsManual > OS_LINUX) hostOsManual = OS_UNKNOWN;

    preferences.begin("vault", true);
    vaultPinCode = preferences.getString("pin", "");
    preferences.end();
    compLoad();
    kmBegin();

    COM_SERIAL.printf("[HID] Initializing USB HID (pointer=%s, gamepad=%s)...\n",
                      absoluteMode ? "absolute" : "relative", gamepadEnabled ? "on" : "off");
    Keyboard.begin();
    // The host reports its lock-key LEDs here; Windows sends one at enumeration,
    // which corroborates a PC. Registered before USB.begin() so none is missed.
    Keyboard.onEvent(ARDUINO_USB_HID_KEYBOARD_LED_EVENT, keyboardLedCb);
    // SET_IDLE and SET_PROTOCOL only say a host is enumerating us - neither tells
    // a Mac from a PC, which the string-descriptor reads do. All of it is passive:
    // the board never types anything to find out. See HOST OS DETECTION.
    arduino_usb_event_handler_register_with(ARDUINO_USB_HID_EVENTS, ARDUINO_USB_HID_SET_IDLE_EVENT,
                                            usbHidCtrlCb, NULL);
    arduino_usb_event_handler_register_with(ARDUINO_USB_HID_EVENTS, ARDUINO_USB_HID_SET_PROTOCOL_EVENT,
                                            usbHidCtrlCb, NULL);
    pointer = new DualPointer(); pointer->begin();
    Consumer.begin();
    SystemCtl.begin();
    if (gamepadEnabled) { Gamepad = new USBHIDGamepad(); Gamepad->begin(); }
    if (recoveryBoot) {
        recoverySerial = new USBCDC(0);
        // The core's CDC restarts into the ROM loader on an esptool-style DTR/RTS
        // pattern or a 1200 baud "touch" - and opening a port pulses those lines.
        recoverySerial->enableReboot(false);
        recoverySerial->begin(115200);
        recoveryLastAt = millis();
    } else if (agentLinkOn) {               // D-20: the recovery link takes the place on a recovery boot
        agentSerial = new USBCDC(0);
        agentSerial->enableReboot(false);    // opening it never restarts the board
        agentSerial->setRxBufferSize(8192);  // D-24: a task's output arrives fast; the core's 256 dropped bytes
        agentSerial->begin(115200);
    }
    USB.begin();
    mini::earFirst();  // needs a lot of memory for a second: before WiFi does
    delay(2000);  // PC needs time to enumerate the USB HID device
    hidReady = true;
    COM_SERIAL.println("[HID] USB HID ready (keyboard + mouse + media + system)");

    // Initialize on-board RGB LED (WS2812 on GPIO48; requires the 'RGB' pad bridged)
    ledApply(0, 0, 0);
    if (recoveryBoot) ledApply(40, 16, 0);
    
    // Initialize WiFi (auto-connect if credentials saved)
    thermalBegin();
    setupWifi();
    otaStartWorker();   // update checks and installs run on core 0, never in loop()
    mini::begin([] { return millis() - lastHidAt >= mini::STILL_MS && !typer::busy(typerQ); }, [] { return hidReady && tud_mounted(); });
    
    COM_SERIAL.println("========================================");
    COM_SERIAL.println("Inputs: UART0 + HTTP :80 + WebSocket :81");
    COM_SERIAL.printf("AP:   %s (pw: %s) → http://%s/\n", apSSID.c_str(), apPassword.c_str(), apIP.c_str());
    COM_SERIAL.printf("STA:  %s\n", wifiConnected ? wifiIP.c_str() : "not connected — use dashboard or wifi_configure");
    if (mdnsName.length()) COM_SERIAL.printf("mDNS: http://%s.local/\n", mdnsName.c_str());
    COM_SERIAL.printf("PIN:  %s\n", authToken.length() ? "set" : "not set (WiFi clients unrestricted)");
    COM_SERIAL.printf("Last restart: %s\n", resetReasonStr());
    COM_SERIAL.println("========================================");
    
    // Boot event JSON
    StaticJsonDocument<448> doc;
    doc["event"] = "boot";
    doc["chip"] = "ESP32-S3";
    doc["firmware"] = FW_VERSION;
    doc["hid_ready"] = hidReady;
    doc["wifi_connected"] = wifiConnected;
    if (wifiConnected) doc["wifi_ip"] = wifiIP;
    doc["ap_ssid"] = apSSID;
    doc["ap_ip"] = apIP;
    doc["pc_state"] = lockStateStr();
    doc["pointer_mode"] = absoluteMode ? "absolute" : "relative";
    doc["host_os"] = hostOsName(hostOs());
    doc["host_os_source"] = hostOsSource();
    doc["reset_reason"] = resetReasonStr();
    doc["uptime"] = 0;
    sendJson(doc);
}

// ==================== LOOP ====================
// No fixed delay here: the pointer stream arrives on the WebSocket and every
// millisecond spent sleeping in loop() is a millisecond of cursor lag.
// Once a second: a socket that has not signed in within WS_AUTH_DEADLINE_MS of
// opening is closed. Only while a PIN is set - without one every socket is
// signed in from the start. The dashboard reconnects by itself and re-sends a
// kept PIN, so a person typing a PIN slowly only sees a reconnect.
void dropUnsignedSockets() {
    static uint32_t last = 0;
    if (millis() - last < 1000) return;
    last = millis();
    if (authToken.length() == 0) return;
    for (int i = 0; i < WS_MAX_CLIENTS; i++) {
        if (wsAuthed[i] || !wsOpenedAt[i]) continue;
        if (millis() - wsOpenedAt[i] > WS_AUTH_DEADLINE_MS) {
            wsOpenedAt[i] = 0;
            webSocket.disconnect(i);
        }
    }
}

#ifdef HIDFI_TEST_LOOP_STATS
// Test builds only: how long loop() passes take, per second (perf investigations).
volatile uint32_t loopMaxUs = 0, loopAvgUs = 0;
volatile uint32_t secMax[6] = {0};          // serial, ws, http, sta/power/comp, ota tick+service, rest
#define SEC_T0 uint32_t _st = micros();
#define SEC_END(i) { uint32_t _d = micros() - _st; if (_d > secMax[i]) secMax[i] = _d; _st = micros(); }
#else
#define SEC_T0
#define SEC_END(i)
#endif
void loop() {
#ifdef HIDFI_TEST_LOOP_STATS
    static uint32_t prev = 0, winAt = 0, n = 0, sum = 0, mx = 0;
    uint32_t now = micros();
    if (prev) { uint32_t d = now - prev; sum += d; n++; if (d > mx) mx = d; }
    prev = now;
    if (now - winAt > 1000000) { loopMaxUs = mx; loopAvgUs = n ? sum / n : 0; mx = sum = n = 0; winAt = now; }
#endif
#ifdef HIDFI_TEST_OTA_KEY
    // Test builds only: the whole heap, every two seconds. Damage is printed ("CORRUPT HEAP", which fails the test) when it
    // happens, not when somebody trips over it an hour later (docs/TESTING.md, wifi_tx_panic).
    static uint32_t heapAt = 0;
    if (millis() - heapAt > 2000) { heapAt = millis(); heap_caps_check_integrity_all(true); }
#endif
    SEC_T0
    // Handle serial commands (primary)
    mini::cableOut(COM_SERIAL);
    if (mini::cableIn(COM_SERIAL)) {}
    else if (COM_SERIAL.available()) {
        String line = COM_SERIAL.readStringUntil('\n');
        line.trim();
        // A line this long is line noise or a stuck sender, not a command.
        // Dropping it keeps a garbage stream from growing the heap.
        if (line.length() > SERIAL_LINE_MAX) {
            COM_SERIAL.println("{\"status\":\"error\",\"message\":\"Line too long\"}");
        } else if (line.length() > 0) {
            processCommand(line, SRC_SERIAL);
        }
    }
    if (recoverySerial) recoveryTick();
    if (agentSerial) agentTick();
    termTick();
    resetRequestTick();     // only on a recovery boot: one pointer test otherwise

    SEC_END(0)
    if (wifiEnabled) {
        webSocket.loop();          // input hot path first
        dropUnsignedSockets();
        SEC_END(1)
        webServer.handleClient();
        pageOut.tick();
        webSocket.tick();
        SEC_END(2)
        netMoveTick();             // a move asked for now, once its answer has left
        netRouterTick();           // D-16: which router this network is behind
        linkCheckTick();           // D-29: a ping to the router once a minute, off this task
        updateStaJoin();           // advances a join in progress, never blocks
        checkWifiConnection();
        updatePower();
        compTick();                // companion expiry, never blocks
        SEC_END(3)
    }
    otaTick();                     // a new firmware's self-test, once a second, never blocks
    otaService();                  // update checks, a ready update applied when idle - never blocks
    otaDownloadModeTick();         // a cable update over native USB asked for by the Companion
    SEC_END(4)

    // BOOT button. A quick tap runs the HID test; holding it for two seconds
    // brings the access point back if power saving switched it off. That hold is
    // the guaranteed way back in, so it works no matter what the network is
    // doing. Polled at 20 ms - the pin does not need 1 kHz.
    static unsigned long lastBtnPoll = 0;
    static bool lastButtonState = HIGH;
    static unsigned long btnDownAt = 0;
    static bool btnHoldDone = false;
    static bool btnRecoveryDone = false;     // 8 s reached in this hold
    static bool btnRecoveryArmed = false;    // ...and letting go will open recovery
    if (millis() - lastBtnPoll >= 20) {
        lastBtnPoll = millis();
        bool currentState = digitalRead(BOOT_BUTTON);

        if (currentState == LOW && lastButtonState == HIGH) {
            btnDownAt = millis();
            btnHoldDone = false;
            btnRecoveryDone = false;
            btnRecoveryArmed = false;
        }
        if (currentState == LOW && !btnRecoveryDone && millis() - btnDownAt >= RECOVERY_HOLD_MS) {
            btnRecoveryDone = true;
            const char* why = recoveryRefusal();
            btnRecoveryArmed = !why;
            recoveryHoldReached(why);
        }
        if (currentState == HIGH && lastButtonState == LOW && btnRecoveryArmed) {
            btnRecoveryArmed = false;
            recoveryEnter();
        }
        if (currentState == LOW && !btnHoldDone && millis() - btnDownAt >= 2000) {
            btnHoldDone = true;   // fires once per hold, not every poll
            if (!apRunning) {
                restartAP();
                StaticJsonDocument<160> doc;
                doc["event"] = "ap_restored";
                doc["ap_ssid"] = apSSID;
                doc["ap_ip"] = apIP;
                sendJson(doc);
            }
        }
        if (currentState == HIGH && lastButtonState == LOW && !btnHoldDone) {
            if (hidReady) {
                COM_SERIAL.println("[HID] Button press → typing test string");
                Keyboard.println("HID OK");
            }
            StaticJsonDocument<128> doc;
            doc["event"] = "button_press";
            doc["hid_test"] = "typed 'HID OK'";
            doc["uptime"] = millis() / 1000;
            sendJson(doc);
        }
        lastButtonState = currentState;
    }

    // Non-blocking background operations (a queued shortcut, typing, mouse wiggle, LED blink, OS probe)
    // A shortcut asked for while text is typing goes after the text, in order (never
    // between its letters). Only here: pressDrain() itself never waits for typing.
    if (!typer::busy(typerQ)) pressTick();
    miniKeys();
    miniTasks();
    typerTick();
    updateWiggle();
    updateLedBlink();
    updateFind();
    updateHostDetect();

    // The allocator's own low-water mark is exact. This tick only exists to say
    // something on the serial log the first time it goes low.
    static unsigned long lastHeapCheck = 0;
    if (millis() - lastHeapCheck >= 1000) {
        lastHeapCheck = millis();
        if (!heapWarned && ESP.getMinFreeHeap() < HEAP_WARN) {
            heapWarned = true;
            COM_SERIAL.printf("[MEM] Free heap has been as low as %u bytes\n",
                              (unsigned)ESP.getMinFreeHeap());
        }
    }

    if (consumerReleaseAt && millis() >= consumerReleaseAt) {
        Consumer.release();
        consumerReleaseAt = 0;
    }

    // Deferred so the ap_configure reply reaches the phone before the network it
    // arrived on disappears underneath it.
    if (pendingApRestartAt && (long)(millis() - pendingApRestartAt) >= 0) {
        pendingApRestartAt = 0;
        restartAP();
    }

    if (pendingRestartAt && (long)(millis() - pendingRestartAt) >= 0 && !otaRestartAllowed(otaPendingVerify())) {
        // A restart now would roll a new firmware back before its self-test: wait.
        if (!ota.restartDeferred) COM_SERIAL.println("[SYS] Restart waits for the update's self-test");
        ota.restartDeferred = true;
        pendingRestartAt = millis() + 1000;
    }
    if (pendingRestartAt && (long)(millis() - pendingRestartAt) >= 0) {
        COM_SERIAL.println("[SYS] Restarting to apply USB device change...");
        delay(50);
        ESP.restart();
    }

    delay(1);
}

// ==================== WiFi SETUP ====================
// Twelve characters from 31 that cannot be confused when read off a terminal
// (no 0/o, 1/l/i), grouped in fours: about 59 bits, easy to type on a phone.
String makeApPassword() {
    static const char A[] = "23456789abcdefghjkmnpqrstuvwxyz";
    String out;
    for (int g = 0; g < 3; g++) {
        if (g) out += '-';
        for (int i = 0; i < 4; i++) out += A[esp_random() % (sizeof(A) - 1)];
    }
    return out;
}

void setupWifi() {
    // Load saved AP config
    preferences.begin("wifi_cfg", true);
    String savedSSID = preferences.getString("ssid", "");
    String savedPass = preferences.getString("pass", "");
    String savedApSSID = preferences.getString("ap_ssid", "");
    String savedApPass = preferences.getString("ap_pass", "");
    // "No password" is a choice, and an empty string cannot tell it apart from
    // "never configured". Without this flag a deliberately open AP came back
    // password-protected after a reboot, and the phone could no longer join.
    bool savedApOpen = preferences.getBool("ap_open", false);
    // Static addressing is remembered too, so a reboot comes back on the same IP.
    staWantIp   = preferences.getString("ip", "");
    staWantGw   = preferences.getString("gw", "");
    staWantMask = preferences.getString("mask", "");
    staWantDns  = preferences.getString("dns", "");
    preferences.end();
    
    // AP SSID: a user-set custom name (via ap_configure) wins; otherwise default to
    // "ESP32-HID-XXXXXX" where XXXXXX is the last 3 octets of this chip's MAC, so
    // multiple boards in the same area each get a UNIQUE, identifiable network name.
    uint64_t efuse = ESP.getEfuseMac();  // bytes: (efuse>>0)=mac[0] ... (efuse>>40)=mac[5]
    char suffix[7];
    snprintf(suffix, sizeof(suffix), "%02X%02X%02X",
             (uint8_t)(efuse >> 24), (uint8_t)(efuse >> 32), (uint8_t)(efuse >> 40));
    if (savedApSSID.length() > 0) {
        apSSID = savedApSSID;
    } else {
        apSSID = "ESP32-HID-" + String(suffix);
    }
    if (savedApOpen)               apPassword = "";
    else if (savedApPass.length() >= 8) apPassword = savedApPass;
    else {
        // No password was ever set: make one for this board alone. A password
        // shared by every board (the old "hid12345") let anyone in range join,
        // and UK PSTI / ETSI EN 303 645 forbid universal defaults. It is random
        // from the hardware RNG - never derived from the MAC, which the board
        // broadcasts - and readable only over the USB cable (ap_password).
        apPassword = makeApPassword();
        preferences.begin("wifi_cfg", false);
        preferences.putString("ap_pass", apPassword);
        preferences.putBool("ap_open", false);
        preferences.putString("ap_genpw", apPassword);
        preferences.end();
        COM_SERIAL.println("[AP] This board made its own WiFi password - read it with ap_password over USB");
    }
    {
        // "Generated" means the password in use IS the one this board made, so it
        // stays true when someone changes it and puts it back. Boards from the first
        // v3.10 builds kept only a flag; their password then is the generated one.
        preferences.begin("wifi_cfg", false);
        apGenPassword = preferences.getString("ap_genpw", "");
        if (!apGenPassword.length() && preferences.getBool("ap_gen", false) && apPassword.length() >= 8) {
            apGenPassword = apPassword;
            preferences.putString("ap_genpw", apGenPassword);
        }
        preferences.remove("ap_gen");
        preferences.end();
        apPassGenerated = apGenPassword.length() >= 8 && apPassword == apGenPassword;
    }
    
    // Always start AP first — this is the primary access point
    startAP();
    
    // Then try STA if credentials are saved. This starts the join and returns -
    // boot used to sit in a busy-wait here, which left the access point and the
    // web server up but unable to answer anything until the join timed out.
    WiFi.onEvent(onStaEvent);
    WiFi.setAutoReconnect(false);       // the supervisor owns reconnecting (checkWifiConnection)
    // One network name on several access points (a mesh, an extender with the
    // router's name): join the strongest of them. The core's default is the first
    // one found on the channel sweep, which can be the far one (D-10).
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    netLoad(savedSSID, savedPass);
    {
        preferences.begin("wifi_cfg", true);
        apShare   = preferences.getBool("ap_share", false);
        staLastIp = preferences.getString("last_ip", "");
        linkMem.router = preferences.getUInt("ping_rt", 0);
        linkMem.restarts = preferences.getUChar("ping_rs", 0);
        preferences.end();
    }
    if (rtcFaultMagic == NET_FAULT_MAGIC) {     // net_fault at_boot: the router is "off" as we start
        rtcFaultMagic = 0;
        netFaultUntil = millis() + constrain(rtcFaultSecs, 5u, 600u) * 1000UL;
        COM_SERIAL.printf("[NET] Test fault: home network gone for %us from boot\n", (unsigned)rtcFaultSecs);
    }
    if (netSimRtc.magic == NET_SIM_MAGIC && esp_reset_reason() == ESP_RST_SW) {
        netSim = netSimRtc;                          // net_sim restart: the rehearsal goes on
        COM_SERIAL.printf("[NET] Test networks: %u, carried over the restart\n", (unsigned)netSim.n);
    }
    netSimRtc.magic = 0;
    if (netCount > 0) {
        // Look first, then join the strongest saved network in range.
        COM_SERIAL.printf("[WIFI] %u saved network(s) - looking for one in range\n", (unsigned)netCount);
        staRetryAt = millis();
        if (!staRetryAt) staRetryAt = 1;
    } else {
        COM_SERIAL.println("[WIFI] No STA credentials. AP-only mode.");
        COM_SERIAL.println("[WIFI] Connect to AP and use dashboard to configure STA network.");
    }

    startMdns(String(suffix));
}

// How many packets may be on their way inside the board at one time. Arduino's 32 are not enough (D-65): when one of many small packets is
// lost, the network layer keeps all that came after it in just these places. With 32 full the lost one finds no room when it is sent again, and
// nothing else does either: joined, a strong signal, and no answer for up to 80 s. A computer's whole TCP window in its smallest packets has
// to fit. Each takes only as much memory as it is long, and only while it waits. Set before Arduino sets the driver up; its own call then
// finds it running and changes nothing. The other numbers are Arduino's (WiFiGeneric.cpp, wifiLowLevelInit).
constexpr int WIFI_PLACES = 160;
static void wifiRoomForManySmallPackets() {
    if (!Network.begin()) return;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.static_tx_buf_num = 0;
    cfg.dynamic_tx_buf_num = 32;
    cfg.tx_buf_type = 1;
    cfg.cache_tx_buf_num = 4;
    cfg.static_rx_buf_num = 4;
    cfg.dynamic_rx_buf_num = WIFI_PLACES;
    const esp_err_t e = esp_wifi_init(&cfg);
    if (e != ESP_OK) COM_SERIAL.printf("[WIFI] set up the ordinary way (%s)\n", esp_err_to_name(e));
}

void startAP() {
    wifiRoomForManySmallPackets();
    WiFi.mode(WIFI_AP_STA);  // Always AP+STA so we can scan and connect later
    // An IPv6 link-local address on the home network, so the .local name
    // answers the IPv6 (AAAA) question too. Without it macOS and iOS wait 5 s
    // for that answer on every lookup: the dashboard by name took a minute to
    // load and every reconnect stalled (measured 5.0 s; 0.002 s for IPv4).
    // The web and WebSocket servers already listen dual-stack.
    WiFi.STA.enableIPv6(true);
    staLinkLocalOnly();

    // Radio sleep is decided by the power policy, not hard-coded here. See the
    // PowerMode notes with the globals for why this matters so much for feel.
    applyPowerMode();

    WiFi.softAP(apSSID.c_str(), apPassword.c_str());
    delay(100);  // softAP needs a moment
    
    apIP = WiFi.softAPIP().toString();
    apRunning = true;
    apIdleSince = millis();
    
    COM_SERIAL.println("[AP] ==============================");
    COM_SERIAL.printf("[AP] SSID: %s\n", apSSID.c_str());
    COM_SERIAL.printf("[AP] Password: %s\n", apPassword.c_str());
    COM_SERIAL.printf("[AP] IP: %s\n", apIP.c_str());
    COM_SERIAL.printf("[AP] Dashboard: http://%s/\n", apIP.c_str());
    COM_SERIAL.println("[AP] ==============================");
    
    // Start web server immediately (AP is always available)
    setupWebRoutes();
    webServer.begin();
    startWebSocket();
    wifiEnabled = true;
    COM_SERIAL.println("[AP] HTTP server on :80, WebSocket on :81");
}

// Persistent socket for the pointer stream. HTTP on this core has no keep-alive,
// so a per-event POST costs a whole TCP handshake -- that was the old lag.
void startWebSocket() {
    webSocket.begin();
    webSocket.onEvent(onWsEvent);
    webSocket.enableHeartbeat(15000, 4000, 2);
}

void startMdns(const String& suffix) {
    mdnsName = "esp-hid-" + suffix;
    mdnsName.toLowerCase();
    if (MDNS.begin(mdnsName.c_str())) {
        MDNS.addService("http", "tcp", 80);
        MDNS.addService("ws", "tcp", 81);
        MDNS.addService("hidfi", "tcp", 80);     // tools/hidfi.py find looks for this
        COM_SERIAL.printf("[MDNS] http://%s.local/\n", mdnsName.c_str());
    } else {
        COM_SERIAL.println("[MDNS] start failed");
        mdnsName = "";
    }
}

// ==================== POWER ====================
// Why the chip last restarted (ESP-IDF's own record). A brownout - the supply dipping
// while the radio transmits, from a weak USB port, a long cable or a battery running
// down - otherwise looks like a random restart, and a panic like a power cut.
const char* resetReasonStr() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:    return "power_on";
        case ESP_RST_EXT:        return "external";
        case ESP_RST_SW:         return "software";
        case ESP_RST_PANIC:      return "panic";
        case ESP_RST_INT_WDT:    return "interrupt_watchdog";
        case ESP_RST_TASK_WDT:   return "task_watchdog";
        case ESP_RST_WDT:        return "watchdog";
        case ESP_RST_DEEPSLEEP:  return "deep_sleep";
        case ESP_RST_BROWNOUT:   return "brownout";
        case ESP_RST_SDIO:       return "sdio";
        case ESP_RST_USB:        return "usb";
        case ESP_RST_JTAG:       return "jtag";
        case ESP_RST_EFUSE:      return "efuse";
        case ESP_RST_PWR_GLITCH: return "power_glitch";
        case ESP_RST_CPU_LOCKUP: return "cpu_lockup";
        default:                 return "unknown";
    }
}

const char* powerModeStr() {
    switch (powerMode) {
        case PWR_PERFORMANCE: return "performance";
        case PWR_SAVER:       return "saver";
        default:              return "balanced";
    }
}

// Only touch the driver on a real change. Calling into the WiFi stack is not
// free, and this is reachable from the pointer path.
void setRadioAwake(bool awake) {
    awake = awake || mini::needsRadio();
    if (awake == radioAwake) return;
    radioAwake = awake;
    WiFi.setSleep(!awake);
    COM_SERIAL.printf("[PWR] Radio %s\n", awake ? "awake" : "sleeping");
}

// Called for every client packet, including every pointer move. In the common
// case this is one store and one already-true comparison.
void noteActivity() {
    lastInputAt = millis();
    if (!radioAwake && powerMode != PWR_SAVER) setRadioAwake(true);
}

void applyPowerMode() {
    // BALANCED starts awake and is put to sleep later by updatePower(), so the
    // first thing a user does after boot always feels right.
    //
    // This writes to the driver unconditionally rather than going through
    // setRadioAwake(). At boot the core has already defaulted the S3 to
    // WIFI_PS_MIN_MODEM, so our idea of the state and the driver's disagree, and
    // a change-detecting call would skip the one write that actually matters.
    bool want = (powerMode != PWR_SAVER) || mini::needsRadio();
    radioAwake = want;
    WiFi.setSleep(!want);
    lastInputAt = millis();
    COM_SERIAL.printf("[PWR] Mode %s, radio %s\n", powerModeStr(), want ? "awake" : "sleeping");
}

// Ticked from loop(). Never blocks.
void updatePower() {
    if (!radioAwake && mini::needsRadio()) setRadioAwake(true);     // also in the saver mode: Minis speak when they like
    if (powerMode == PWR_BALANCED) {
        // A connected dashboard is a dashboard someone may touch in the next
        // second, so being connected is enough to hold the radio awake. Driving
        // this from state rather than only from packets is what makes the radio
        // wake the moment a client appears, instead of on its first move.
        bool inUse = webSocket.connectedClients() > 0 ||
                     (millis() - lastInputAt <= POWER_IDLE_MS);
        setRadioAwake(inUse);
    }

    if (!apAutoOff || !apRunning) return;
    // Never drop the AP unless the board is provably reachable another way.
    if (!wifiConnected || WiFi.softAPgetStationNum() > 0 || webSocket.connectedClients() > 0) {
        apIdleSince = millis();
        return;
    }
    if (millis() - apIdleSince > AP_IDLE_MS) stopAP();
}

void stopAP() {
    WiFi.softAPdisconnect(true);
    apRunning = false;
    apShareActive = false;
    COM_SERIAL.println("[PWR] AP stopped to save power. Hold BOOT for 2s to bring it back.");
}

void restartAP() {
    WiFi.mode(WIFI_AP_STA);   // softAPdisconnect(true) can drop us out of AP mode
    if (apPassword.length() >= 8) WiFi.softAP(apSSID.c_str(), apPassword.c_str());
    else                          WiFi.softAP(apSSID.c_str());
    delay(100);
    apIP = WiFi.softAPIP().toString();
    apRunning = true;
    apIdleSince = millis();
    apShareActive = false;      // a fresh AP: sharing is applied again on the next tick
    COM_SERIAL.printf("[AP] Back up: %s at %s\n", apSSID.c_str(), apIP.c_str());
}

// IPv6 is on for one reason: so the .local name answers the IPv6 question and
// browsers stop waiting 5 s for it. That needs only the link-local address.
// A router would also hand out a public IPv6 address, which could make the
// dashboard reachable from the internet where the router lets IPv6 in: so no
// autoconfigured addresses (in lwIP's own thread), and below, every request and
// socket from a non-local IPv6 address is refused.
static void staNoGlobalIp6Cb(void* arg) {
    struct netif* n = (struct netif*)arg;
    netif_set_ip6_autoconfig_enabled(n, 0);
    for (int i = 1; i < LWIP_IPV6_NUM_ADDRESSES; i++)        // 0 is the link-local one
        netif_ip6_addr_set_state(n, i, IP6_ADDR_INVALID);
}
void staLinkLocalOnly() {
    esp_netif_t* e = WiFi.STA.netif();
    struct netif* n = e ? (struct netif*)esp_netif_get_netif_impl(e) : nullptr;
    if (n) tcpip_callback(staNoGlobalIp6Cb, n);
}

// A peer this board answers: any IPv4 (home NAT or the board's own AP), and
// IPv6 only from the local link (fe80::/10) or a unique-local network (fc00::/7).
bool peerAllowed(const IPAddress& ip) {
    if (ip.type() != IPv6) return true;
    const uint8_t a = ip[0], b = ip[1];
    if (a == 0xfe && (b & 0xc0) == 0x80) return true;          // link-local
    if ((a & 0xfe) == 0xfc) return true;                        // unique local
    bool mapped = true;                                         // ::ffff:a.b.c.d is IPv4
    for (int i = 0; i < 10; i++) mapped = mapped && ip[i] == 0;
    return mapped && ip[10] == 0xff && ip[11] == 0xff;
}

// Everything on the board's own access point sits on the softAP subnet.
// Anything else reached us across the home network.
bool clientIsAp(const IPAddress& ip) {
    IPAddress ap = WiFi.softAPIP();
    return ip[0] == ap[0] && ip[1] == ap[1] && ip[2] == ap[2];
}

// dBm is meaningless to most people, and the thresholds are what actually
// predict whether the pointer will feel bad.
const char* linkQuality(int rssi) {
    if (rssi >= -55) return "strong";
    if (rssi >= -67) return "good";
    if (rssi >= -75) return "weak";
    return "very weak";
}

// An SSID is arbitrary bytes on the wire, so emoji work - but only if they are
// well formed. A truncated sequence would render as garbage on every phone that
// sees the network, and would break the JSON this board emits.
bool validUtf8(const char* s, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint8_t c = (uint8_t)s[i];
        size_t n;
        if      (c < 0x80)           n = 0;
        else if ((c & 0xE0) == 0xC0) n = 1;
        else if ((c & 0xF0) == 0xE0) n = 2;
        else if ((c & 0xF8) == 0xF0) n = 3;
        else return false;
        if (n > 0 && i + n >= len) return false;          // truncated sequence
        for (size_t k = 1; k <= n; k++)
            if (((uint8_t)s[i + k] & 0xC0) != 0x80) return false;
        i += n + 1;
    }
    return true;
}

bool hasControlChars(const char* s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        uint8_t c = (uint8_t)s[i];
        if (c < 0x20 || c == 0x7F) return true;
    }
    return false;
}

const char* staPhaseStr() {
    switch (staPhase) {
        case STA_CONNECTING: return "connecting";
        case STA_ONLINE:     return "online";
        case STA_FAILED:     return "failed";
        case STA_RECONNECTING: return "reconnecting";
        default:             return "idle";
    }
}

// The ESP32's status codes are approximate - a bad password often surfaces as
// WL_DISCONNECTED rather than WL_CONNECT_FAILED - so these are worded as
// likelihoods rather than verdicts.
const char* wlStatusStr(int s) {
    switch (s) {
        case WL_NO_SSID_AVAIL:  return "Network not found. Check the name, and that it is 2.4 GHz.";
        case WL_CONNECT_FAILED: return "The router refused the connection. The password is the usual cause.";
        case WL_CONNECTION_LOST:return "Connection lost during the join.";
        case WL_IDLE_STATUS:    return "Radio went idle before associating.";
        case WL_DISCONNECTED:   return "Could not associate. Usually a wrong password, or the network is out of range.";
        default:                return "Timed out waiting for the router.";
    }
}

// D-17: the radio is associated with a network and has an address.
bool radioOnline() { return WiFi.status() == WL_CONNECTED && (uint32_t)WiFi.localIP() != 0; }

// A rehearsal is on: net_sim, a staged absence (net_fault), or a rehearsed drop pending.
bool staRehearsing() { return netSimOn() || netFaultUntil || staSimDown; }

// The link as the board's logic sees it: the radio's, unless a rehearsal has it down.
bool staLinkUp() {
    if (staSimDown) {
        if (!staSimUpAt || (long)(millis() - staSimUpAt) < 0 || !radioOnline()) return false;
        staSimDown = false;
        staSimUpAt = 0;
    }
    return radioOnline();
}

// Leave the current network. In a rehearsal with the radio up, only in the board's logic.
void staDrop() {
    if (staRehearsing() && radioOnline()) { staSimDown = true; staSimUpAt = 0; return; }
    staRadioDrops++;
    WiFi.disconnect(false);   // keep the AP running
}

// In a rehearsal, can this network be "joined" without the radio: it is the one the
// radio is on (or a made-up one riding it), and nothing staged says it is not there.
bool staSimReachable(const String& ssid) {
    if (!radioOnline()) return false;
    if (netSimOn() && netSim.hide[0] && ssid == netSim.hide) return false;
    if (netSimOn() && netSim.shut[0] && ssid == netSim.shut) return false;
    if (netFaultUntil && (!netFaultSsid.length() || ssid == netFaultSsid)) return false;
    if (netSimRides(ssid)) return true;
    if (ssid != WiFi.SSID()) return false;
    return true;
}

// Starts a join and returns immediately. useStatic applies staWantIp if one is
// set; the fallback path calls this again with false.
void staBeginJoin(const String& ssid, const String& pass, bool useStatic) {
    staSsid = ssid;
    staError = "";
    staPhase = STA_CONNECTING;
    staPhaseAt = millis();

    // D-17: in a rehearsal the radio never leaves the network it is on. Joining that one, or
    // a made-up one riding it, completes after a moment; anything else - a real network
    // elsewhere, or one staged as not there - never does and times out like any join (a
    // rehearsal once really tried an out-of-range saved network and dropped the router).
    if (staRehearsing() && radioOnline()) {
        staStaticTried = false;
        staIpMode = "dhcp";
        staSimDown = true;
        staSimUpAt = staSimReachable(ssid) ? (millis() + 800) | 1 : 0;
        COM_SERIAL.printf("[STA] Joining %s (rehearsed, the radio stays on %s)...\n", ssid.c_str(), WiFi.SSID().c_str());
        return;
    }
    staSimDown = false;
    staSimUpAt = 0;
    staRadioJoins++;
    WiFi.disconnect(false);   // drop any previous association, keep the AP up

    staStaticTried = false;
    staIpMode = "dhcp";

    if (useStatic && staWantIp.length()) {
        IPAddress ip, gw, mask, dns;
        bool ok = ip.fromString(staWantIp) &&
                  gw.fromString(staWantGw.length() ? staWantGw : "0.0.0.0") &&
                  mask.fromString(staWantMask.length() ? staWantMask : "255.255.255.0");
        if (!dns.fromString(staWantDns.length() ? staWantDns : staWantGw)) dns = gw;
        // WiFi.config() only fails on malformed input. It cannot tell us the
        // address is already in use on the network - nothing on the ESP32 can,
        // because a static client never asks anyone's permission. The timeout
        // below is what actually catches a bad address.
        if (ok && WiFi.config(ip, gw, mask, dns)) {
            staStaticTried = true;
            staIpMode = "static";
            COM_SERIAL.printf("[STA] Requesting static %s via gw %s\n",
                              staWantIp.c_str(), gw.toString().c_str());
        } else {
            staError = "Static address details were not valid, using DHCP instead.";
            COM_SERIAL.println("[STA] Static config rejected, falling back to DHCP");
        }
    } else {
        // 0.0.0.0 everywhere puts the interface back on DHCP after a static try.
        WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE);
    }

    String joinSsid = ssid, joinPass = pass;
    if (netSimRides(ssid)) {                         // a made-up network: over the real one
        int c = netFind(String(netSim.carrier));
        joinSsid = netSim.carrier;
        joinPass = c >= 0 ? netPass[c] : String("");
    }
    WiFi.begin(joinSsid.c_str(), joinPass.c_str());
    COM_SERIAL.printf("[STA] Joining %s (%s)...\n", ssid.c_str(), staIpMode.c_str());
}

// Ticked from loop(). Advances or ends the join without ever blocking.
void updateStaJoin() {
    if (staPhase != STA_CONNECTING) return;

    if (staLinkUp()) {
        wifiConnected = true;
        wifiIP = WiFi.localIP().toString();

        // Association succeeding does not prove the static address was honoured.
        // Some routers hand out their own regardless, so compare what we got.
        if (staStaticTried && wifiIP != staWantIp) {
            staIpMode = "dhcp_fallback";
            staError  = "The router did not honour " + staWantIp + ", it assigned " + wifiIP + " instead.";
        }
        staCameOnline(wifiIP);
        COM_SERIAL.printf("[STA] Online as %s (%s), RSSI %d dBm\n",
                          wifiIP.c_str(), staIpMode.c_str(), WiFi.RSSI());
        return;
    }

    if (millis() - staPhaseAt < WIFI_CONNECT_TIMEOUT) return;

    // Timed out. A static address that cannot reach its gateway looks exactly
    // like this, so before giving up entirely, try once more on DHCP.
    if (staStaticTried) {
        COM_SERIAL.println("[STA] Static attempt timed out, retrying with DHCP");
        String pass;
        preferences.begin("wifi_cfg", true);
        pass = preferences.getString("pass", "");
        preferences.end();
        staBeginJoin(staSsid, pass, false);
        staIpMode = "dhcp_fallback";
        staError  = "Could not come up on " + staWantIp + ". It may already be in use, or outside the router's subnet.";
        return;
    }

    wifiConnected = false;
    wifiIP = "";
    // A network that has worked before is not "failed" because it is away: the
    // supervisor keeps trying. A new one the user just typed in is.
    staPhase = (staSupervised && staProven) ? STA_RECONNECTING : STA_FAILED;
    if (staAway) staError = "No saved network in range.";
    else if (staError.length() == 0 || staPhase == STA_RECONNECTING) staError = wlStatusStr(WiFi.status());
    COM_SERIAL.printf("[STA] Join %s: %s\n", staPhase == STA_FAILED ? "failed" : "attempt missed", staError.c_str());
    if (!staDownSince) staDownSince = millis();
    // Decide on the router's reason before our own disconnect replaces it.
    staScheduleRetry();
    staDrop();                // keep the AP running no matter what (D-17: a rehearsed join: no radio)
}

// The router told us why it let go. Runs on the WiFi task: store, nothing else.
void onStaEvent(arduino_event_id_t event, arduino_event_info_t info) {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) staLastReason = info.wifi_sta_disconnected.reason;
}

static bool staReasonIsPassword(uint8_t r) {
    return r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
           r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_MIC_FAILURE;
}

// D-66: the network that does not let the board in, for whatever reason (net_logic.h netRest)
String  staShut;                 // which one
uint8_t staShutFails = 0, staShutRests = 0;
bool    staOtherNear = false;    // another saved network was in range at the last look

void staScheduleRetry() {
    if (!netCount) return;
    if (staShut != staSavedSsid) { staShut = staSavedSsid; staShutFails = staShutRests = 0; }
    if (staShutFails < 255) staShutFails++;
    if (staReasonIsPassword(staLastReason)) {
        if (staAuthFails < 255) staAuthFails++;
    } else {
        staAuthFails = 0;
    }
    uint32_t gap;
    if (!staProven && staAuthFails) {
        // Never worked, and the router says the password is wrong: never try it
        // again until it is re-entered, and say so. Other saved networks still
        // get their turn.
        if (netCurrent >= 0) netBad[netCurrent] = true;
        staPhase = STA_FAILED;
        staError = "The router refused the password for " + staSavedSsid + ". Enter it again in Settings.";
        gap = STA_RETRY_FIRST * 5;
    } else if (!staProven && netCurrent >= 0) {
        // A new network that failed for another reason (out of range, no address):
        // rest it, so a network that has worked is preferred meanwhile.
        netCoolUntil[netCurrent] = millis() + STA_RETRY_BADPASS;
        gap = staRetryGap;
        staRetryGap = min<uint32_t>(staRetryGap * 2 + 1000, STA_RETRY_MAX);
    } else if (staProven && staAuthFails >= 3) {
        // Routers misreport, so it is not dropped - it rests, and the others are tried.
        if (netCurrent >= 0) { netCoolUntil[netCurrent] = millis() + STA_RETRY_BADPASS; netPwRefused[netCurrent] = true; }
        staError = "The router no longer accepts the saved password for " + staSavedSsid + ". If you changed it, enter it again in Settings.";
        staAuthFails = 0;
        gap = STA_RETRY_FIRST * 5;
    } else if (const uint32_t rest = staProven && netCurrent >= 0 ? netRest(staShutFails, staShutRests, staOtherNear) : 0) {
        netCoolUntil[netCurrent] = millis() + netSimMs(rest);
        if (!netCoolUntil[netCurrent]) netCoolUntil[netCurrent] = 1;
        staShutFails = 0;
        if (staShutRests < 255) staShutRests++;
        COM_SERIAL.printf("[STA] %s does not let the board in: another network for %lu min\n", staSavedSsid.c_str(), (unsigned long)(rest / 60000));
        gap = STA_RETRY_FIRST;
        staRetryGap = STA_RETRY_FIRST;
    } else {
        gap = staRetryGap;
        staRetryGap = min<uint32_t>(staRetryGap * 2 + 1000, STA_RETRY_MAX);
    }
    staRetryAt = millis() + gap;
    if (!staRetryAt) staRetryAt = 1;
}

// To every open page that has signed in, and to nobody else. Until 2026-12-29 events went to every open socket: with a PIN set,
// a device on the same network that had not signed in still read the output of terminal tasks (found by the Mini project's bench).
void wsTell(String& out) {
    if (!wifiEnabled) return;
    for (int i = 0; i < WS_MAX_CLIENTS; i++) if (wsAuthed[i] && webSocket.takes(i)) webSocket.sendTXT(i, out);
}
static void broadcastJson(const JsonDocument& doc) {
    String out;
    serializeJson(doc, out);
    wsTell(out);
    serialLine(COM_SERIAL, out);
    agentEvent(out);
}

// On the network: either a join just finished, or the address changed under us.
void staCameOnline(const String& ip) {
    // D-14: a computer right on the old network is not right on this one. Each paired
    // computer proves it again with its next heartbeat (every 20 s); until then none
    // counts as using the board here. Found on 09F7C8: a Mac's mark from before a move
    // lived on for the 60 s it stays online and made "bring" ask about someone using it.
    for (auto& c : compPaired) c.onLink = false;
    if (staShut == staSavedSsid) { staShut = ""; staShutFails = staShutRests = 0; }      // it lets the board in again
    staLinkLocalOnly();   // a reconnect may have brought router-given addresses back
    bool changed = staLastIp.length() && ip != staLastIp;
    if (changed) {
        staPrevIp = staLastIp;
        staIpChanges++;
        COM_SERIAL.printf("[NET] Address changed: %s -> %s\n", staPrevIp.c_str(), ip.c_str());
    }
    bool wasDown = staDownSince != 0;
    wifiConnected  = true;
    netLeaving     = false;
    wifiIP         = ip;
    staPhase       = STA_ONLINE;
    staDownSince   = 0;
    staOnlineSince = millis();
    staRetryAt     = 0;
    staRetryGap    = STA_RETRY_FIRST;
    staAuthFails   = 0;
    if (!staStaticTried && staIpMode != "dhcp_fallback") staError = "";
    // Remember the address across reboots too: after a power cut the router may
    // hand out a different one, and that is exactly when the owner needs telling.
    if (ip != staLastIp) {
        preferences.begin("wifi_cfg", false);
        preferences.putString("last_ip", ip);
        preferences.end();
    }
    staLastIp = ip;
    staProven = true;
    staAway = false;
    // Which network this is, by its subnet: a router and its extender share one (D-02).
    bool netDirty = false;
    if (netCurrent >= 0 && netCurrent < netCount) {
        netPwRefused[netCurrent] = false;            // it took the password after all
        uint32_t sn = netSimSubnet(netSsid[netCurrent], (uint32_t)WiFi.localIP() & (uint32_t)WiFi.subnetMask());
        if (sn && sn != netNet[netCurrent]) { netNet[netCurrent] = sn; netRouter[netCurrent] = 0; netDirty = true; }
        linkCountOn();
        netRouterDone = false; netRouterTries = 0; netRouterAt = millis() + 1500;   // D-16: learn its router
        linkchk::joined(linkChk, millis(), linkchk::answers(linkMem, netRouter[netCurrent]));   // D-29, D-59
        uint32_t sm = (uint32_t)WiFi.subnetMask();
        if (sn && sm && sm != netSmask[netCurrent]) { netSmask[netCurrent] = sm; netDirty = true; }
    }
    netCheckAt = millis() + netSimMs(120000);
    netMoveScan = false;
    staScanPending = false;
    staBlindRound = 0;                     // a new outage counts its rounds from the start
    // The network that worked goes to the front, proven - as on a phone.
    if (netCurrent >= 0 && (!netOk[netCurrent] || netCurrent != 0)) {
        netOk[netCurrent] = true;
        netBad[netCurrent] = false;
        netToFront(netCurrent);
        netSave();
        netDirty = false;
    }
    if (netDirty) netSave();
    // mDNS answers on the new address, not the old one.
    if (changed && mdnsName.length()) {
        MDNS.end();
        if (MDNS.begin(mdnsName.c_str())) {
            MDNS.addService("http", "tcp", 80);
            MDNS.addService("ws", "tcp", 81);
            MDNS.addService("hidfi", "tcp", 80);
        }
    }
    if (wasDown || changed) {
        StaticJsonDocument<256> ev;
        ev["event"]   = "sta_online";
        ev["ip"]      = ip;
        ev["changed"] = changed;
        if (changed) ev["prev_ip"] = staPrevIp;
        ev["mdns"]    = mdnsName;
        broadcastJson(ev);
    }
}

void staWentAway() {
    wifiConnected = false;
    netLeaving = false;
    wifiIP = "";
    staDrops++;
    staDownSince = millis();
    staPhase = staProven ? STA_RECONNECTING : STA_FAILED;
    staRetryGap = STA_RETRY_FIRST;
    COM_SERIAL.printf("[NET] Home network lost (reason %u) - access point still up, rejoining\n",
                      (unsigned)staLastReason);
    staScheduleRetry();
}

// Bring sharing in line with what is wanted and what is possible. The DHCP
// server must offer the home network's DNS, or phones connect and resolve nothing.
void applyInternetShare() {
    bool want = apShare && wifiConnected && apRunning;
    if (want == apShareActive) return;
    IPAddress apip(192, 168, 4, 1), mask(255, 255, 255, 0);
    if (want) {
        WiFi.softAPConfig(apip, apip, mask, IPAddress(192, 168, 4, 2), WiFi.dnsIP());
        apShareActive = WiFi.AP.enableNAPT(true);
        COM_SERIAL.printf("[NET] Sharing the home internet on the board's WiFi: %s\n", apShareActive ? "on" : "FAILED");
    } else {
        if (apRunning) {
            WiFi.AP.enableNAPT(false);
            WiFi.softAPConfig(apip, apip, mask);           // no DNS offered: nothing to resolve with
        }
        apShareActive = false;
        COM_SERIAL.println("[NET] Sharing the home internet: off");
    }
}

void handleInternetShare(const JsonDocument& inDoc) {
    StaticJsonDocument<320> d;
    if (!inDoc["on"].isNull()) {
        bool on = inDoc["on"].as<bool>();
        // Sharing opens the home network to anyone on the board's WiFi, so it is
        // never switched on over WiFi by someone who could not set a PIN.
        if (on && cmdSource != SRC_SERIAL && authToken.length() == 0) {
            d["status"]="error"; d["reply"]="pin_required";
            d["message"]="Set an access PIN first: sharing lets anything on the board's WiFi reach your home network.";
            sendJson(d); return;
        }
        apShare = on;
        preferences.begin("wifi_cfg", false);
        preferences.putBool("ap_share", apShare);
        preferences.end();
        applyInternetShare();
    }
    d["status"]="ok"; d["reply"]="internet_share";
    d["on"] = apShare;
    d["active"] = apShareActive;
    if (apShare && !apShareActive) d["waiting_for"] = wifiConnected ? "the access point" : "the home network";
    sendJson(d);
}

void checkWifiConnection() {
    if (millis() - lastWifiCheck < 500) return;
    lastWifiCheck = millis();

    if (netFaultUntil && (long)(millis() - netFaultUntil) >= 0) {
        netFaultUntil = 0;
        netFaultSsid = "";
        staRetryAt = millis();                 // the "router" is back: try now
        staRetryGap = STA_RETRY_FIRST;
        COM_SERIAL.println("[NET] Test fault over - the network is back");
    }
    applyInternetShare();
    // The board must never be unreachable: with the home network gone, the access
    // point comes back even if it was switched off to save power. Checked before
    // the join guard below - a rejoin attempt lasts 15 s and must not hold it up.
    if (apAutoOff && !apRunning && staDownSince && millis() - staDownSince > AP_FALLBACK_MS) {
        restartAP();
        StaticJsonDocument<160> ev;
        ev["event"] = "ap_restored"; ev["ap_ssid"] = apSSID; ev["ap_ip"] = apIP; ev["why"] = "home network lost";
        broadcastJson(ev);
    }
    // A join in flight owns the radio; updateStaJoin() resolves it.
    if (staPhase == STA_CONNECTING) return;

    const String logical = (netCurrent >= 0 && netCurrent < netCount) ? netSsid[netCurrent] : WiFi.SSID();
    bool up = staLinkUp() && !(netFaultUntil && (!netFaultSsid.length() || logical == netFaultSsid));
    if (up) {
        String ip = WiFi.localIP().toString();
        if (!wifiConnected || ip != wifiIP) staCameOnline(ip);
        netMaybeMove();
        return;
    }
    netMoveScan = false;
    if (wifiConnected) staWentAway();
    if (!netCount) return;

    if (staScanPending) { staSuperviseScan(); return; }
    if (!staRetryAt || (long)(millis() - staRetryAt) < 0) return;
    staRetryAt = 0;
    // Look before joining: a blind join of a network that is not there costs a
    // 15 s attempt that disturbs the board's own WiFi; a scan costs about two.
    int16_t r = WiFi.scanNetworks(true);
    if (r == WIFI_SCAN_FAILED) { staRetryAt = millis() + STA_RETRY_FIRST * 5; return; }
    staScanPending = true;
    staScans++;
}

// ---- where the board is used (docs/DECISIONS.md D-02) ------------------------
// An owner device reached the board over the home network: a dashboard signed in
// from it, or the paired Companion (computer). That network becomes the one the
// board prefers. Saved only when it changes, so the flash is not worn by use.
void netOwnerHere(bool computer) {
    if (!wifiConnected || netCurrent < 0 || netCurrent >= netCount) return;
    if (netSimOwnersAway()) return;
    // A move someone just asked for is on its way (wifiPreferCore): a heartbeat arriving
    // in the moment before it runs must not anchor the network being left. Found on
    // 09F7C8 (D-14): the Mac's Companion beat inside that moment and pulled the board
    // back to the network it had just been asked to leave.
    // Nor in the half second between leaving and noticing it is gone (2026-12-27).
    if (netMoveTo.length() || netLeaving) return;
    int i = netCurrent;
    bool dirty = false;
    if (!netUsed[i] || netUsed[i] != netUseCount) { netUsed[i] = ++netUseCount; dirty = true; }
    if (computer && !netAnchor[i]) {
        for (int k = 0; k < netCount; k++) netAnchor[k] = false;
        netAnchor[i] = true;
        dirty = true;
    }
    netTried[i] = false;
    if (dirty) { netSave(); COM_SERIAL.printf("[NET] %s is where the board is used%s\n", netSsid[i].c_str(), computer ? " (the paired computer)" : ""); }
}

// A page's own address bar: the board's .local name (not an IP, not 192.168.4.1).
bool netHostIsName(const char* host) {
    String h = String(host); h.toLowerCase();
    return mdnsName.length() && h == (mdnsName + ".local");
}

// net_here: a page opened by address found it can reach the board's .local name too,
// so it is right on the board's network after all (D-10). Signed-in sockets only.
void handleNetHere() {
    StaticJsonDocument<96> d;
    d["status"] = "ok"; d["reply"] = "net_here";
    if (cmdSource == SRC_WS && wsClientNum >= 0 && wsClientNum < WS_MAX_CLIENTS && wsAuthed[wsClientNum] && wsFromLan[wsClientNum]) {
        wsOnLink[wsClientNum] = true;
        netOwnerHere(false);
        d["counted"] = true;
    }
    sendJson(d);
}

// Someone is using the board over the home network right now: a signed-in page
// or the paired Companion. The board never moves away from them.
bool netOwnerNow() {
    if (netSimOwnersAway()) return false;
    for (int i = 0; i < WS_MAX_CLIENTS; i++) if (wsAuthed[i] && wsOnLink[i] && webSocket.clientIsConnected(i)) return true;
    return compOnLinkCount() > 0;
}

void netKnown(NetKnown* k) {
    for (int i = 0; i < netCount; i++) {
        bool staged = netFaultUntil && (!netFaultSsid.length() || netSsid[i] == netFaultSsid);   // staged absence
        bool cooling = netCoolUntil[i] && (long)(millis() - netCoolUntil[i]) < 0;
        k[i] = {netSsid[i].c_str(), !staged && !netBad[i] && !cooling, netNet[i], netUsed[i], netAnchor[i], netTried[i],
                netPwRefused[i], netSimRouter(netSsid[i], netRouter[i])};
    }
}

const char* netWhyName(int why) {
    switch (why) { case NET_PREFERRED: return "preferred"; case NET_STRONGEST: return "strongest";
                   case NET_COMING_HOME: return "coming_home"; case NET_LOOKING: return "looking";
                   case NET_ROAMING: return "roaming"; default: return ""; }
}

// While online: every 2 minutes, and only when there is something to decide - off
// the preferred network, or on one nobody has used - scan, and move if net_logic.h
// says so. Moving is forgetting the connection: the supervisor then chooses again
// with netChoose(), exactly as after a drop.
void netMaybeMove() {
    if (netMoveScan) {
        int16_t n = WiFi.scanComplete();
        if (n == WIFI_SCAN_RUNNING) return;
        netMoveScan = false;
        if (n < 0 || netCurrent < 0 || netCurrent >= netCount) return;
        std::vector<String> names;
        std::vector<int> rssi;
        netScanResults(n, names, rssi);
        n = names.size();
        std::vector<NetSeen> seen(n);
        for (int s = 0; s < n; s++) seen[s] = {names[s].c_str(), rssi[s]};
        NetKnown k[NET_MAX];
        netKnown(k);
        int why = NET_NONE;
        int to = netMoveFrom(k, netCount, netCurrent, seen.data(), n, netSimMsHere(millis() - staOnlineSince), netOwnerNow(), &why);
        WiFi.scanDelete();
        if (to < 0) {
            // Within one network: a much stronger access point than the weak one in use.
            to = netShouldRoam(k, netCount, netCurrent, seen.data(), n, netSimLinkRssi(), netOwnerNow());
            if (to < 0) return;
            why = NET_ROAMING;
        }
        if (why == NET_LOOKING) netTried[netCurrent] = true;
        COM_SERIAL.printf("[NET] %s: leaving %s for %s\n", why == NET_LOOKING ? "Nobody came" : why == NET_ROAMING ? "Roaming" : "Coming home",
                          netSsid[netCurrent].c_str(), netSsid[to].c_str());
        StaticJsonDocument<192> ev;
        ev["event"] = "wifi_moving"; ev["from"] = netSsid[netCurrent]; ev["to"] = netSsid[to]; ev["why"] = netWhyName(why);
        broadcastJson(ev);
        staDrop();
        staRetryAt = millis(); if (!staRetryAt) staRetryAt = 1;
        return;
    }
    if (netCurrent < 0 || netCurrent >= netCount || (long)(millis() - netCheckAt) < 0) return;
    netCheckAt = millis() + netSimMs(120000);
    NetKnown k[NET_MAX];
    netKnown(k);
    if (!netNeedsLook(k, netCount, netCurrent, netSimMsHere(millis() - staOnlineSince), netSimLinkRssi())) return;
    if (netOwnerNow()) return;
    if (WiFi.scanNetworks(true) != WIFI_SCAN_FAILED) netMoveScan = true;
}

// The scan the supervisor started has finished (or not yet): pick the strongest
// saved network in range and join it; with none in range, wait - longer the
// longer the board has been away - and now and then try a proven one unseen,
// because a hidden network never shows up in a scan.
void staSuperviseScan() {
    int16_t n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;
    staScanPending = false;
    // The choice itself is net_logic.h, the same header the host tests compile.
    std::vector<String> names;
    std::vector<int> rssi;
    netScanResults(n, names, rssi);
    n = names.size();
    std::vector<NetSeen> seen(n);
    for (int k = 0; k < n; k++) seen[k] = {names[k].c_str(), rssi[k]};
    NetKnown known[NET_MAX];
    netKnown(known);
    int why = NET_NONE;
    int best = netChoose(known, netCount, seen.data(), n, &why);
    staOtherNear = best >= 0 && netOtherNear(known, netCount, best, seen.data(), n);
    netWhy = why;
    if (!staDownSince) staDownSince = millis();
    if (best < 0) {
        staAway = true;
        int proven = -1;
        for (int i = 0; i < netCount && proven < 0; i++) if (netOk[i] && !netBad[i]) proven = i;
        if (proven >= 0 && ++staBlindRound >= 4) {
            staBlindRound = 0;
            best = proven;                                  // maybe hidden: try it unseen
        } else {
            staPhase = proven >= 0 ? STA_RECONNECTING : (staPhase == STA_FAILED ? STA_FAILED : STA_RECONNECTING);
            if (!staError.length() || staError.startsWith("No saved network"))
                staError = "No saved network in range.";
            staRetryAt = millis() + ((millis() - staDownSince) > 600000UL ? STA_AWAY_GAP_LATE : STA_AWAY_GAP_SOON);
            if (!staRetryAt) staRetryAt = 1;
            return;
        }
    } else {
        staAway = false;
    }
    netSelect(best);
    staTries++;
    staSupervised = true;
    bool staged = netFaultUntil && (!netFaultSsid.length() || staSavedSsid == netFaultSsid);
    staBeginJoin(staged ? String(NET_FAULT_SSID) : staSavedSsid, staSavedPass, true);
    staSsid = staSavedSsid;
    // staBeginJoin() clears the error; while away, the status keeps saying why.
    if (staAway) staError = "No saved network in range - trying " + staSavedSsid + " unseen, in case it is hidden.";
}

// ---- the saved-network table ------------------------------------------------
void netSelect(int i) {
    netCurrent   = i;
    staSavedSsid = netSsid[i];
    staSavedPass = netPass[i];
    staProven    = netOk[i];
    staWantIp = netIp[i]; staWantGw = netGw[i]; staWantMask = netMask[i]; staWantDns = netDns[i];
}

void netToFront(int i) {
    if (i <= 0) return;
    String s = netSsid[i], p = netPass[i], ip = netIp[i], gw = netGw[i], m = netMask[i], d = netDns[i];
    bool ok = netOk[i], bad = netBad[i]; uint32_t cool = netCoolUntil[i];
    uint32_t sn = netNet[i], sm = netSmask[i], us = netUsed[i], rt = netRouter[i]; bool an = netAnchor[i], tr = netTried[i], pr = netPwRefused[i];
    for (int k = i; k > 0; k--) {
        netSsid[k] = netSsid[k-1]; netPass[k] = netPass[k-1]; netIp[k] = netIp[k-1]; netGw[k] = netGw[k-1];
        netMask[k] = netMask[k-1]; netDns[k] = netDns[k-1]; netOk[k] = netOk[k-1]; netBad[k] = netBad[k-1];
        netCoolUntil[k] = netCoolUntil[k-1];
        netNet[k] = netNet[k-1]; netSmask[k] = netSmask[k-1]; netUsed[k] = netUsed[k-1]; netAnchor[k] = netAnchor[k-1]; netTried[k] = netTried[k-1];
        netRouter[k] = netRouter[k-1];
        netPwRefused[k] = netPwRefused[k-1];
    }
    netSsid[0] = s; netPass[0] = p; netIp[0] = ip; netGw[0] = gw; netMask[0] = m; netDns[0] = d;
    netOk[0] = ok; netBad[0] = bad; netCoolUntil[0] = cool;
    netNet[0] = sn; netSmask[0] = sm; netUsed[0] = us; netAnchor[0] = an; netTried[0] = tr; netPwRefused[0] = pr;
    netRouter[0] = rt;
    if (netCurrent == i) netCurrent = 0; else if (netCurrent >= 0 && netCurrent < i) netCurrent++;
}

void netRemove(int i) {
    for (int k = i; k < netCount - 1; k++) {
        netSsid[k] = netSsid[k+1]; netPass[k] = netPass[k+1]; netIp[k] = netIp[k+1]; netGw[k] = netGw[k+1];
        netMask[k] = netMask[k+1]; netDns[k] = netDns[k+1]; netOk[k] = netOk[k+1]; netBad[k] = netBad[k+1];
        netCoolUntil[k] = netCoolUntil[k+1];
        netNet[k] = netNet[k+1]; netSmask[k] = netSmask[k+1]; netUsed[k] = netUsed[k+1]; netAnchor[k] = netAnchor[k+1]; netTried[k] = netTried[k+1];
        netRouter[k] = netRouter[k+1];
        netPwRefused[k] = netPwRefused[k+1];
    }
    netCount--;
    netSsid[netCount] = netPass[netCount] = "";
    netNet[netCount] = netSmask[netCount] = netUsed[netCount] = netRouter[netCount] = 0;
    netAnchor[netCount] = netTried[netCount] = netPwRefused[netCount] = false;
    if (netCurrent == i) netCurrent = -1; else if (netCurrent > i) netCurrent--;
}

int netFind(const String& ssid) {
    for (int i = 0; i < netCount; i++) if (netSsid[i] == ssid) return i;
    return -1;
}

void netSave() {
    preferences.begin("wifi_cfg", false);
    for (int i = 0; i < NET_MAX; i++) {
        char key[4]; snprintf(key, sizeof(key), "n%d", i);
        if (i >= netCount) { preferences.remove(key); continue; }
        StaticJsonDocument<384> d;
        d["s"] = netSsid[i]; d["p"] = netPass[i]; d["ok"] = netOk[i];
        if (netIp[i].length()) { d["ip"] = netIp[i]; d["gw"] = netGw[i]; d["mask"] = netMask[i]; d["dns"] = netDns[i]; }
        if (netNet[i]) d["sn"] = netNet[i];
        if (netSmask[i]) d["sm"] = netSmask[i];      // older firmware ignores it: no format change
        if (netRouter[i]) d["rt"] = netRouter[i];    // D-16; older firmware ignores it too
        if (netUsed[i]) d["us"] = netUsed[i];
        if (netAnchor[i]) d["an"] = true;
        String out; serializeJson(d, out);
        preferences.putString(key, out);
    }
    // Row 0 mirrored to the v3.10 keys, so a downgrade still has its network.
    if (netCount) {
        preferences.putString("ssid", netSsid[0]); preferences.putString("pass", netPass[0]);
        preferences.putString("ip", netIp[0]); preferences.putString("gw", netGw[0]);
        preferences.putString("mask", netMask[0]); preferences.putString("dns", netDns[0]);
        preferences.putBool("sta_ok", netOk[0]);
    } else {
        preferences.remove("ssid"); preferences.remove("pass"); preferences.remove("ip"); preferences.remove("gw");
        preferences.remove("mask"); preferences.remove("dns"); preferences.remove("sta_ok");
    }
    preferences.end();
}

// Read the table; a board coming from v3.10 has only the single-network keys,
// which become row 0 - proven if they were.
void netLoad(const String& legacySsid, const String& legacyPass) {
    netCount = 0;
    preferences.begin("wifi_cfg", true);
    for (int i = 0; i < NET_MAX; i++) {
        char key[4]; snprintf(key, sizeof(key), "n%d", i);
        String raw = preferences.getString(key, "");
        if (!raw.length()) break;
        StaticJsonDocument<384> d;
        if (deserializeJson(d, raw) || !(d["s"] | "")[0]) break;
        netSsid[netCount] = d["s"].as<String>(); netPass[netCount] = d["p"] | "";
        netOk[netCount] = d["ok"] | false;
        netIp[netCount] = d["ip"] | ""; netGw[netCount] = d["gw"] | "";
        netMask[netCount] = d["mask"] | ""; netDns[netCount] = d["dns"] | "";
        netBad[netCount] = false; netCoolUntil[netCount] = 0;
        netNet[netCount] = d["sn"] | 0u; netSmask[netCount] = d["sm"] | 0u; netUsed[netCount] = d["us"] | 0u; netAnchor[netCount] = d["an"] | false;
        netRouter[netCount] = d["rt"] | 0u;
        netTried[netCount] = netPwRefused[netCount] = false;
        if (netUsed[netCount] > netUseCount) netUseCount = netUsed[netCount];
        netCount++;
    }
    bool legacyOk = preferences.getBool("sta_ok", false);
    preferences.end();
    if (netCount == 0 && legacySsid.length()) {
        netSsid[0] = legacySsid; netPass[0] = legacyPass; netOk[0] = legacyOk;
        netIp[0] = staWantIp; netGw[0] = staWantGw; netMask[0] = staWantMask; netDns[0] = staWantDns;
        netBad[0] = false; netCoolUntil[0] = 0;
        netNet[0] = netSmask[0] = netUsed[0] = netRouter[0] = 0; netAnchor[0] = netTried[0] = netPwRefused[0] = false;
        netCount = 1;
        netSave();
        COM_SERIAL.printf("[WIFI] Saved network %s carried over from the single-network settings\n", legacySsid.c_str());
    }
    // D-09: with no network marked used - after an update from before D-02, or a
    // downgrade that saved the list without the marks (v4.2.2 does) - the network
    // the board was last on becomes the one it is used over (see net_logic.h).
    // Seeding makes the history, so it cannot repeat; no flag is kept (one did
    // keep a board that went down to v4.2.2 and back from seeding again).
    if (netCount) {
        NetKnown known[NET_MAX];
        netKnown(known);
        int s = netSeedFrom(known, netCount);
        if (s >= 0) { netUsed[s] = ++netUseCount; netSave(); COM_SERIAL.printf("[NET] %s, where it was last, is where the board is used\n", netSsid[s].c_str()); }
    }
    if (netCount) netSelect(0);
}

// The saved networks, never their passwords.
void handleWifiNetworks() {
    DynamicJsonDocument d(1536);
    d["status"] = "ok"; d["reply"] = "wifi_networks"; d["max"] = NET_MAX;
    NetKnown known[NET_MAX];
    netKnown(known);
    int prefIdx = netPreferred(known, netCount);
    JsonArray a = d.createNestedArray("networks");
    for (int i = 0; i < netCount; i++) {
        JsonObject o = a.createNestedObject();
        o["ssid"] = netSsid[i];
        o["proven"] = netOk[i];
        o["static"] = netIp[i].length() > 0;
        o["current"] = (i == netCurrent && wifiConnected);
        if (netBad[i]) o["refused"] = true;
        if (netPwRefused[i]) o["password_changed"] = true;   // D-08: worked, now refused
        if (netUsed[i]) o["used"] = true;                     // D-02: an owner device reached the board over it
        if (netAnchor[i]) o["computer"] = true;               // the paired computer did
        if (netRouter[i]) o["router_known"] = true;           // D-16: which router it is behind is known (never the address)
        if (i == prefIdx) o["preferred"] = true;
    }
    sendJson(d);
}

// The owner makes a saved network the preferred one (D-02, rule 8): it ranks as the
// paired computer's would. The board moves there when nobody is using it on the one
// it is on now, or at once with "now": true.
void handleWifiPrefer(const JsonDocument& inDoc) {
    String ssid = inDoc["ssid"] | "";
    int i = netFind(ssid);
    StaticJsonDocument<256> d;
    if (i < 0) { d["status"] = "error"; d["message"] = "Not a saved network"; sendJson(d); return; }
    int asker = (cmdSource == SRC_WS) ? wsClientNum : -1;   // over USB or HTTP every page counts
    wifiPreferCore(i, inDoc["now"] | false, inDoc["force"] | false, asker, d);
    sendJson(d);
}

// Make saved network i the preferred one, and with now move there at once (D-02, D-10;
// the dashboard's wifi_prefer and the Companion's "bring", D-14). Moving now cuts off
// anyone using the board right on its network, so it is asked first: busy and using in
// d, nothing changed, unless force. The one asking (askerWs) does not count.
void wifiPreferCore(int i, bool now, bool force, int askerWs, JsonDocument& d) {
    String ssid = netSsid[i];
    if (now && !force) {
        int others = compOnLinkCount();
        for (int k = 0; k < WS_MAX_CLIENTS; k++)
            if (k != askerWs && wsAuthed[k] && wsOnLink[k] && webSocket.clientIsConnected(k)) others++;
        if (others) {
            d["status"] = "ok"; d["reply"] = "wifi_prefer"; d["ssid"] = ssid; d["busy"] = true; d["using"] = others;
            return;                                     // nothing changed
        }
    }
    netMoveTo = "";              // a newer choice replaces a move still waiting to run (D-14)
    netUsed[i] = ++netUseCount;
    for (int k = 0; k < netCount; k++) netAnchor[k] = (k == i);
    netTried[i] = false;
    netSave();
    bool here = wifiConnected && netCurrent >= 0 && netCurrent < netCount;
    NetKnown known[NET_MAX];
    netKnown(known);
    bool onIt = here && netSameNet(known, netCurrent, i);
    if (!onIt && now) {
        // The answer goes out first (D-14): moving drops this network, and a reply sent
        // after it never arrived - the Companion's "bring" timed out on 09F7C8. The move
        // runs from loop() a moment later (netMoveTick).
        netMoveTo = ssid;
        netMoveAt = millis() + NET_MOVE_DELAY_MS;
    } else if (!onIt) {
        netCheckAt = millis();                       // look at once, then move when nobody is using it here
    }
    COM_SERIAL.printf("[WIFI] %s is preferred\n", ssid.c_str());
    d["status"] = "ok"; d["reply"] = "wifi_prefer"; d["ssid"] = ssid; d["on_it"] = onIt;
}

// A move asked for now, run once its answer has left (wifiPreferCore).
void netMoveTick() {
    if (!netMoveTo.length() || (int32_t)(millis() - netMoveAt) < 0) return;
    const String ssid = netMoveTo;
    netMoveTo = "";
    const int i = netFind(ssid);
    if (i < 0) return;                             // forgotten meanwhile
    if (wifiConnected) { netLeaving = true; staDrop(); }
    // A join still on its way (a network just added) finishes even after a disconnect -
    // the driver completes the association - and the board then sat on the wrong network,
    // thinking it was the one it had been joining, until the next look 2 minutes on.
    // So the asked-for network is joined at once, replacing the one on its way. Found on
    // 09F7C8 (tests/board/test_networks_rehearsed.py). Out of range, that join times out
    // and the supervisor chooses again, as after any failed join.
    if (staPhase == STA_CONNECTING && staSsid != ssid) {
        COM_SERIAL.printf("[WIFI] Join of %s replaced: %s asked for now\n", staSsid.c_str(), ssid.c_str());
        netSelect(i);
        staSupervised = true; staTries++;
        staBeginJoin(staSavedSsid, staSavedPass, true);
        staRetryAt = 0;
    } else {
        staRetryAt = millis(); if (!staRetryAt) staRetryAt = 1;
    }
}

// The saved network an address is on (net_logic.h netForAddress), or -1.
// D-35: the MAC the board's ARP table holds for an address (it talked to it moments ago).
bool netArpMac(uint32_t ip, uint8_t mac[6]) {
    bool found = false;
    LOCK_TCPIP_CORE();
    for (size_t e = 0; e < ARP_TABLE_SIZE && !found; e++) {
        ip4_addr_t* eip = nullptr; struct netif* eif = nullptr; struct eth_addr* eth = nullptr;
        if (etharp_get_entry(e, &eip, &eif, &eth) && eip && eth && eip->addr == ip) { memcpy(mac, eth->addr, 6); found = true; }
    }
    UNLOCK_TCPIP_CORE();
    return found;
}

// D-33: the saved network a paired computer is on - its subnet and its router (net_logic.h).
int netOfComputer(uint32_t ip, uint32_t rt, bool onLink) {
    return netForComputer(netNet, netSmask, netRouter, netCount, ip, rt, (wifiConnected ? netCurrent : -1), onLink);
}
int netOfAddress(uint32_t ip) {
    return netForAddress(netNet, netSmask, netCount, ip, (wifiConnected ? netCurrent : -1));
}

void handleWifiForget(const JsonDocument& inDoc) {
    String ssid = inDoc["ssid"] | "";
    int i = netFind(ssid);
    StaticJsonDocument<192> d;
    if (i < 0) { d["status"] = "error"; d["message"] = "Not a saved network"; sendJson(d); return; }
    bool wasCurrent = (i == netCurrent);
    netRemove(i);
    netSave();
    COM_SERIAL.printf("[WIFI] Forgot %s\n", ssid.c_str());
    if (wasCurrent) {
        // Off this one; the supervisor looks for another saved network at once.
        staSavedSsid = staSavedPass = ""; staProven = false;
        if (wifiConnected) staDrop();
        staRetryAt = millis(); if (!staRetryAt) staRetryAt = 1;
    }
    d["status"] = "ok"; d["reply"] = "wifi_forgotten"; d["ssid"] = ssid; d["left"] = netCount;
    sendJson(d);
}

// Serial only: rehearse a bad night for the home network without touching the
// router. drop - the router lets us go; vanish - it is off for s seconds;
// at_boot - and it was off when the board started; with ssid, only that network
// vanishes (one home gone, another still there); ap_off - auto-off fired;
// ip_was - pretend we last
// held that address, so the next join proves the change is noticed; clear.
void handleNetFault(const JsonDocument& inDoc) {
    StaticJsonDocument<224> d;
    if (cmdSource != SRC_SERIAL) {
        d["status"]="error"; d["reply"]="usb_only"; d["message"]="Network tests run over the USB cable only";
        sendJson(d); return;
    }
    const char* kind = inDoc["kind"] | "";
    uint32_t secs = constrain((uint32_t)(inDoc["s"] | 30), 5u, 600u);
    if (!strcmp(kind, "drop")) {
        // D-17: the router's "let go", rehearsed - unless radio:true asks for the real thing
        // (tests/board/test_real_router.py, opt-in, spaced): one real disconnect, counted.
        if (radioOnline() && !(inDoc["radio"] | false)) { staSimDown = true; staSimUpAt = 0; }
        else { staRadioDrops++; WiFi.disconnect(false); }
    } else if (!strcmp(kind, "vanish")) {
        if (inDoc["at_boot"] | false) {
            rtcFaultMagic = NET_FAULT_MAGIC; rtcFaultSecs = secs;
            pendingRestartAt = millis() + 300;
        } else {
            netFaultUntil = millis() + secs * 1000UL;
            netFaultSsid = String(inDoc["ssid"] | "");     // one network, or all of them
            if (!netFaultSsid.length() || (netCurrent >= 0 && netCurrent < netCount && netSsid[netCurrent] == netFaultSsid))
                staDrop();
        }
    } else if (!strcmp(kind, "ap_off")) {
        stopAP();                                   // as auto-off would, without the 10 minute wait
    } else if (!strcmp(kind, "ip_was")) {
        staLastIp = String(inDoc["ip"] | "");
    } else if (!strcmp(kind, "clear")) {
        netFaultUntil = 0; netFaultSsid = ""; rtcFaultMagic = 0; staRetryAt = millis();
    } else {
        d["status"]="error"; d["message"]="kind is drop, vanish, ap_off, ip_was or clear"; sendJson(d); return;
    }
    d["status"]="ok"; d["reply"]="net_fault"; d["kind"]=kind;
    if (!strcmp(kind, "vanish")) d["s"] = secs;
    sendJson(d);
}

// ---- net_sim (see the state above) -------------------------------------------
int netSimIndex(const String& ssid) {
    if (!netSimOn()) return -1;
    for (int i = 0; i < netSim.n; i++) if (ssid == netSim.v[i].ssid) return i;
    return -1;
}
// A made-up network that is not just another access point of the carrier.
bool netSimRides(const String& ssid) { return netSimIndex(ssid) >= 0 && ssid != netSim.carrier; }

// The scan as the decisions see it: the real results less a hidden network, plus the
// made-up ones. n is WiFi.scanComplete()'s count (negative: none).
void netScanResults(int n, std::vector<String>& names, std::vector<int>& rssi) {
    for (int s = 0; s < n; s++) {
        String ssid = WiFi.SSID(s);
        if (netSimOn() && netSim.hide[0] && ssid == netSim.hide) continue;
        names.push_back(ssid); rssi.push_back((int)WiFi.RSSI(s));
    }
    if (!netSimOn()) return;
    for (int i = 0; i < netSim.n; i++) { names.push_back(String(netSim.v[i].ssid)); rssi.push_back(netSim.v[i].rssi); }
}

// A made-up network has a subnet of its own (10.66.<n>.0), unless it is the carrier's.
// A made-up network has a router of its own too, unless it is the carrier's (D-16).
uint32_t netSimRouter(const String& ssid, uint32_t real) {
    int i = netSimIndex(ssid);
    if (i < 0 || (netSim.v[i].sameNet && !netSim.v[i].otherRouter) || ssid == netSim.carrier) return real;
    return 0x5A000000u | (uint32_t)(i + 1);
}

// D-16: which router the current network is behind - its gateway's MAC, from the ARP
// table, read under the network stack's lock. Asked for once if the entry is not there
// yet; tried every 2 s for ~30 s after a join, then left until the next join. Not a
// secret and never printed: only an id of it is kept.
void netRouterTick() {
    if (netRouterDone || !wifiConnected || netCurrent < 0 || netCurrent >= netCount) return;
    if ((long)(millis() - netRouterAt) < 0) return;
    netRouterAt = millis() + 2000;
    if (++netRouterTries > 15) { netRouterDone = true; return; }
    ip4_addr_t gw; gw.addr = (uint32_t)WiFi.gatewayIP();
    const uint32_t me = (uint32_t)WiFi.localIP();
    if (!gw.addr || !me) return;
    uint8_t mac[6]; bool found = false;
    LOCK_TCPIP_CORE();
    for (size_t e = 0; e < ARP_TABLE_SIZE && !found; e++) {
        ip4_addr_t* eip = nullptr; struct netif* eif = nullptr; struct eth_addr* eth = nullptr;
        if (etharp_get_entry(e, &eip, &eif, &eth) && eip && eth && eip->addr == gw.addr) {
            memcpy(mac, eth->addr, 6);
            found = true;
        }
    }
    if (!found) {
        struct netif* n = nullptr;
        NETIF_FOREACH(n) {
            if (netif_ip4_addr(n)->addr == me) { etharp_request(n, &gw); break; }
        }
    }
    UNLOCK_TCPIP_CORE();
    if (!found) return;
    netRouterDone = true;
    const uint32_t id = netGwId(mac);
    if (id != netRouter[netCurrent]) {
        if (netRouter[netCurrent]) { linkChk.armed = false; linkChk.misses = 0; }   // another router: it has not answered yet
        netRouter[netCurrent] = id;
        netSave();
        COM_SERIAL.printf("[NET] %s: its router is known now\n", netSsid[netCurrent].c_str());
    }
}

// D-29: is the network really carrying packets? The WiFi driver can wedge with the link
// "up" and nothing going in or out (2026-12-11: 20 minutes, until unplugged). One ping
// to the router a minute, sent and timed by esp_ping on its own task - loop() only
// starts it and reads two flags. The rules are in link_check.h. A test can shorten
// the times and make answers count as lost ({"cmd":"link_check","fast":true,"deaf_s":30}),
// never saved: a restart forgets both.
esp_ping_handle_t linkPing = nullptr;
uint32_t linkPingTo = 0;              // the router address that session pings
bool linkPingBusy = false;            // a ping was started (it ends with linkPingEnded)
volatile bool linkPingGot = false, linkPingEnded = false;
uint32_t linkDeafUntil = 0;

// D-73: how many packets the home network has given us. Counted where the WiFi task hands them to the network stack: one more instruction each.
static volatile uint32_t linkIn = 0;
static uint32_t linkInAt = 0, linkAskedAt = 0;
static netif_input_fn linkInput = nullptr;
static err_t linkCount(struct pbuf* p, struct netif* n) { linkIn = linkIn + 1; return linkInput(p, n); }
static void linkCountOn() {                          // at every join: the driver may have set the interface up anew
    esp_netif_t* e = WiFi.STA.netif();
    struct netif* n = e ? (struct netif*)esp_netif_get_netif_impl(e) : nullptr;
    if (!n || !n->input || n->input == linkCount) return;
    LOCK_TCPIP_CORE();
    linkInput = n->input;
    n->input = linkCount;
    UNLOCK_TCPIP_CORE();
}

static void linkPingOk(esp_ping_handle_t, void*)  { linkPingGot = true; }
static void linkPingEnd(esp_ping_handle_t, void*) { linkPingEnded = true; }

static void linkMemSave() {
    preferences.begin("wifi_cfg", false);
    preferences.putUInt("ping_rt", linkMem.router);
    preferences.putUChar("ping_rs", linkMem.restarts);
    preferences.end();
}

// The rejoin did not help: the WiFi driver itself is stuck. Never under someone using
// the board (a phone connected, e.g. on its own access point) - the check asks again.
static void linkRestart(const char* why) {
    if (webSocket.connectedClients() > 0) {
        COM_SERIAL.printf("[NET] Still %s - a restart waits while a phone is connected\n", why);
        linkChk.suspect = true;
        linkChk.healAt = millis();
        return;
    }
    COM_SERIAL.printf("[NET] Still %s - restarting the board\n", why);
    Keyboard.releaseAll();
    hidMouseButtons(0x07, 0, 1);
    if (linkMem.restarts < 255) linkMem.restarts++;
    linkMemSave();
    pendingRestartAt = millis() + 100;
}

void linkCheckTick() {
    const uint32_t now = millis();
    if (linkChk.inFlight && linkPing) {
        if (!linkPingEnded) return;
        bool ok = linkPingGot && !(linkDeafUntil && (int32_t)(linkDeafUntil - now) > 0);
        if (linkDeafUntil && (int32_t)(linkDeafUntil - now) <= 0) linkDeafUntil = 0;
        const uint32_t in = linkIn - linkInAt, took = now - linkAskedAt;
        const bool full = linkchk::busy(in, took);
        if (!ok && full) COM_SERIAL.printf("[NET] No answer from the router, but %lu packets a second from the network: it is busy, not gone\n", (unsigned long)((uint64_t)in * 1000 / took));
        const linkchk::Act a = linkchk::result(linkChk, ok, now, full);
        if (ok && netCurrent >= 0 && linkchk::remember(linkMem, netRouter[netCurrent])) linkMemSave();   // only when it changed
        if (a == linkchk::HEAL && wifiConnected) {
            COM_SERIAL.print("[NET] The network stopped answering (3 pings to its router) - joining it again\n");
            StaticJsonDocument<96> ev;
            ev["event"] = "wifi_rejoin"; ev["why"] = "no_answer";
            broadcastJson(ev);
            staDrop();
            staRetryAt = millis(); if (!staRetryAt) staRetryAt = 1;
        } else if (a == linkchk::RESTART) {
            linkRestart("no answer after joining again");
        }
        return;
    }
    const IPAddress gw = WiFi.gatewayIP();
    const linkchk::Act a = linkchk::tick(linkChk, now, wifiConnected && (uint32_t)gw != 0);
    if (a == linkchk::RESTART) { linkRestart("not back on the network a minute after joining again"); return; }
    if (a != linkchk::PROBE) return;
    if (linkPing && linkPingBusy && !linkPingEnded) {   // a ping from before a rejoin is still out
        linkChk.inFlight = false;
        linkChk.nextAt = now + 500;
        return;
    }
    // One session, kept: its task waits between pings, so a ping allocates nothing (a
    // session a minute showed up in the heap soak, 2026-12-11). A new router address, a new one.
    if (linkPing && linkPingTo != (uint32_t)gw) {
        esp_ping_delete_session(linkPing);
        linkPing = nullptr;
    }
    if (!linkPing) {
        esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
        cfg.count = 1;
        cfg.timeout_ms = 2000;
        cfg.task_stack_size = 3072;
        cfg.target_addr.type = IPADDR_TYPE_V4;
        cfg.target_addr.u_addr.ip4.addr = (uint32_t)gw;
        esp_ping_callbacks_t cb = {};
        cb.on_ping_success = linkPingOk;
        cb.on_ping_end = linkPingEnd;
        if (esp_ping_new_session(&cfg, &cb, &linkPing) != ESP_OK) linkPing = nullptr;
        linkPingTo = (uint32_t)gw;
    }
    linkPingGot = false;
    linkPingEnded = false;
    linkInAt = linkIn;
    linkAskedAt = now;
    linkPingBusy = linkPing && esp_ping_start(linkPing) == ESP_OK;
    if (!linkPingBusy) {
        linkChk.inFlight = false;                    // could not even ask: not a miss, ask later
        linkChk.nextAt = now + linkChk.every;
    }
}

// {"cmd":"mini_status"} -> what there is to know about this board as a Core. Counts only: no key, no name.
void handleMiniStatus() {
    const auto& m = mini::seen; StaticJsonDocument<512> d;
    d["status"] = "ok"; d["reply"] = "mini_status"; d["possible"] = mini::part() != nullptr; d["running"] = m.running;
    d["home"] = m.home; d["core"] = m.core; d["radio"] = m.radio; d["channel"] = WiFi.channel();
    d["nodes"] = m.nodes; d["there"] = m.there; d["entries"] = m.entries; d["unsaved"] = m.unsaved; d["saves"] = m.saves;
    d["acts"] = m.acts; d["refused"] = m.refused; d["radio_peers"] = m.peers; d["cable_lost"] = m.cableLost;
    d["sent_lost"] = m.sentLost; d["pieces"] = m.pieces; d["pieces_lost"] = m.piecesLost;
    d["erase_ms_max"] = m.eraseMaxMs; d["write_us_max"] = m.writeMaxUs; d["answer_us_max"] = m.answerMaxUs;
    d["keys"] = m.keys; d["keys_late"] = m.keysLate; d["keys_unknown"] = m.keysUnknown;
    d["lines"] = m.lines; d["ears"] = m.ears; d["sound"] = m.sound; d["sound_lost"] = m.soundLost; d["nobody"] = m.nobody; d["orders"] = m.orders; d["orders_done"] = m.ordersDone; d["passed_on"] = m.passedOn; d["not_yours"] = m.notYours; d["last_end"] = m.lastEnd; d["errands"] = m.errands; d["phrases"] = m.phrases; d["phrases_left"] = m.phrasesLeft; d["phrases_made"] = m.phrasesMade; d["ear"] = m.earIs; d["ear_things"] = m.earThings; d["ear_step"] = speech_step;
    { JsonArray a = d["phrases_trouble"].to<JsonArray>(); for (int i = 0; i < 4; i++) a.add((int)speech_trouble[i]); } d["hear_ms_max"] = m.hearMsMax; d["hear_ms"] = m.hearChunks ? m.hearMsAll / m.hearChunks : 0; d["sure"] = m.surePct; d["halves"] = m.halves; d["elsewhere"] = m.elsewhere; d["model"] = m.model; { JsonArray a = d["heard_len"].to<JsonArray>(); a.add(m.earLetters); a.add(m.earSpoke); a.add(m.earAt); a.add(m.earMore); a.add(m.halves); } d["psram"] = ESP.getFreePsram(); d["air_full"] = m.airFull;
    d["program"] = m.program; d["tasks"] = m.tasks; d["stack_free"] = m.stackFree; d["heap"] = ESP.getFreeHeap();
    sendJson(d);
}

extern combo::Q pressQueue;
static bool miniKnows(const char* s) {
    String t[8]; const int n = comboTokens(s, t);
    for (int i = 0; i < n; i++) if (!mapKeyName(t[i]) && !(t[i].length() == 1 && (uint8_t)t[i].charAt(0) < 0x80)) return false;
    return n > 0;
}
// A Mini's button: the same shortcuts as `press`, the same queue. Only with room in it, so loop() never waits.
// A name nobody knows presses nothing at all: half a shortcut is another one.
void miniKeys() {
    const char* s = mini::nextKey(!typer::busy(typerQ) && pressQueue.count < combo::QLEN);
    if (!s) return;
    lastHidAt = millis(); noteActivity();
    if (miniKnows(s) && pressQueued(s)) mini::seen.keys++; else mini::seen.keysUnknown++;
}

// Somebody asked a Mini for something on the computer. A question of the AI is answered on a page: those that are open look now.
void miniTasks() {
    static uint32_t told = 0; const uint32_t n = mini::seen.tasks;
    if (n == told) return;
    told = n;
    String t = "{\"event\":\"mini_task\"}"; wsTell(t);
}
// The Minis of this home, for the dashboard: mini_list (six at a time: "from"), mini_name, mini_key, mini_remove. No key is in any answer.
void handleMini(const char* cmd, const JsonDocument& in) {
    JsonDocument d; d["status"] = "ok"; d["reply"] = cmd;
    const int node = in["node"] | 0; const char* why = nullptr;
    if (!strcmp(cmd, "mini_key")) {
        const char* s = in["keys"] | "";
        if (*s && !miniKnows(s)) why = "This board does not know one of these keys";
    }
    mini::Held h;
    if (!mini::seen.home) { d["home"] = false; if (strcmp(cmd, "mini_list")) why = "This board is not the Core of a home"; }
    else if (!h.ok) { why = "Busy for a moment"; d["busy"] = true; }
    else if (why) {}
    else if (!strcmp(cmd, "mini_list")) { d["home"] = true; mini::list(d, in["from"] | 1); }
    else if (!strcmp(cmd, "mini_name")) why = mini::rename(node, in["name"] | "", in["room"] | "");
    else if (!strcmp(cmd, "mini_key")) why = mini::bind(node, in["button"] | -1, in["keys"] | "");
    else if (!strcmp(cmd, "mini_set")) {
        const uint32_t id = mini::set(node, in["thing"] | -1, in["value"] | INT32_MIN, in["yes"] | false);
        if (id) d["id"] = id; else why = "This cannot be set";
    }
    else why = mini::removeNode(node);
    if (why) { d["status"] = "error"; d["message"] = why; }
    sendJson(d);
}

// {"cmd":"mini_leave"}: this board belongs to no home any more. Over the cable only, like the way in.
void handleMiniLeave() {
    StaticJsonDocument<192> d;
    if (cmdSource != SRC_SERIAL) { d["status"] = "error"; d["reply"] = "mini_leave"; d["message"] = "Only over the USB cable"; sendJson(d); return; }
    mini::forget();
    d["status"] = mini::seen.home ? "error" : "ok"; d["reply"] = "mini_leave"; d["home"] = mini::seen.home; sendJson(d);
}

// {"cmd":"link_check"} -> its state. Tests only, USB only: "fast":true|false, "deaf_s":<n>.
void handleLinkCheck(JsonDocument& doc) {
    if ((!doc["fast"].isNull() || !doc["deaf_s"].isNull()) && cmdSource != SRC_SERIAL) {
        StaticJsonDocument<160> e;
        e["status"]="error"; e["reply"]="usb_only"; e["message"]="Network tests run over the USB cable only";
        sendJson(e); return;
    }
    if (!doc["fast"].isNull()) {
        bool f = doc["fast"] | false;
        linkChk.every = f ? 3000 : linkchk::EVERY_MS;
        linkChk.retry = f ? 1000 : linkchk::RETRY_MS;
        linkChk.first = f ? 2000 : linkchk::FIRST_MS;
        linkChk.back = f ? 20000 : linkchk::BACK_MS;
        if ((int32_t)(linkChk.nextAt - (millis() + linkChk.every)) > 0) linkChk.nextAt = millis() + linkChk.every;
    }
    if (!doc["deaf_s"].isNull()) {
        uint32_t n = doc["deaf_s"] | 0;
        if (n > 600) n = 600;
        linkDeafUntil = n ? millis() + n * 1000 : 0;
        if (n && !linkDeafUntil) linkDeafUntil = 1;
    }
    StaticJsonDocument<192> d;
    d["status"] = "ok"; d["reply"] = "link_check";
    d["armed"] = linkChk.armed; d["misses"] = linkChk.misses; d["heals"] = linkChk.heals;
    d["fast"] = linkChk.every != linkchk::EVERY_MS;
    d["deaf"] = linkDeafUntil != 0;
    sendJson(d);
}

uint32_t netSimSubnet(const String& ssid, uint32_t real) {
    int i = netSimIndex(ssid);
    if (i < 0 || netSim.v[i].sameNet || netSim.v[i].otherRouter || ssid == netSim.carrier) return real;
    return (uint32_t)IPAddress(10, 66, (uint8_t)(i + 1), 0);
}

bool netSimOwnersAway() {
    if (!netSimOn() || !netSim.owners[0]) return false;
    if (!strcmp(netSim.owners, "-")) return true;
    if (netCurrent < 0 || netCurrent >= netCount) return true;
    int o = netFind(String(netSim.owners));
    if (o < 0) return true;
    NetKnown k[NET_MAX];
    netKnown(k);
    return !netSameNet(k, netCurrent, o);
}

uint32_t netSimMs(uint32_t ms) { return netSimOn() && netSim.speed > 1 ? ms / netSim.speed : ms; }
uint32_t netSimMsHere(uint32_t ms) { return netSimOn() && netSim.speed > 1 ? ms * netSim.speed : ms; }
int netSimLinkRssi() { return netSimOn() && netSim.curRssi ? netSim.curRssi : WiFi.RSSI(); }

// {"cmd":"net_sim","nets":[{"ssid":"SIM-B","rssi":-45,"same_net":false}],"owners":"SIM-B",
//  "hide":"","shut":"","link_rssi":0,"speed":15} turns it on (each field optional after the first);
// "off":true ends it; "restart":true restarts the board with it kept. USB only.
void handleNetSim(const JsonDocument& in) {
    DynamicJsonDocument d(768);
    if (cmdSource != SRC_SERIAL) {
        d["status"]="error"; d["reply"]="usb_only"; d["message"]="Network tests run over the USB cable only";
        sendJson(d); return;
    }
    bool asks = !in["nets"].isNull() || !in["owners"].isNull() || !in["hide"].isNull() || !in["shut"].isNull() || !in["link_rssi"].isNull() ||
                !in["speed"].isNull() || !in["restart"].isNull();
    if (!asks && !(in["off"] | false)) {
        // nothing asked: only say how things stand
    } else if (in["off"] | false) {
        bool on = netSimOn();
        // D-17: on a made-up network when it ends, the board goes back to the real one in
        // its logic first - its next join is then of the network the radio is on: no radio.
        if (on && radioOnline() && netCurrent >= 0 && netCurrent < netCount && netSsid[netCurrent] != WiFi.SSID()) {
            staSimDown = true; staSimUpAt = 0;
        }
        netSim = {}; netSimRtc.magic = 0;
        if (on) { COM_SERIAL.println("[NET] Test networks off"); staRetryAt = millis(); }
    } else {
        if (!netSimOn()) {
            netSim = {}; netSim.magic = NET_SIM_MAGIC; netSim.speed = 1;
            String c = (wifiConnected && netCurrent >= 0 && netCurrent < netCount) ? netSsid[netCurrent] : String("");
            if (!c.length()) { netSim.magic = 0; d["status"]="error"; d["reply"]="net_sim"; d["message"]="Join a real network first"; sendJson(d); return; }
            strlcpy(netSim.carrier, c.c_str(), sizeof netSim.carrier);
        }
        if (in["nets"].is<JsonArrayConst>()) {
            netSim.n = 0;
            for (JsonObjectConst o : in["nets"].as<JsonArrayConst>()) {
                if (netSim.n >= 4) break;
                NetSimNet& v = netSim.v[netSim.n++];
                strlcpy(v.ssid, o["ssid"] | "", sizeof v.ssid);
                v.rssi = (int8_t)constrain((int)(o["rssi"] | -60), -100, -1);
                v.sameNet = o["same_net"] | false;
                v.otherRouter = o["other_router"] | false;   // the carrier's subnet behind another router (D-16)
            }
            // A made-up network that has gone: if the board is on it, it is off it now.
            if (wifiConnected && netCurrent >= 0 && netCurrent < netCount && netSimIndex(netSsid[netCurrent]) < 0 &&
                netSsid[netCurrent] != netSim.carrier) staDrop();
        }
        if (!in["owners"].isNull()) strlcpy(netSim.owners, in["owners"] | "", sizeof netSim.owners);
        if (!in["hide"].isNull()) strlcpy(netSim.hide, in["hide"] | "", sizeof netSim.hide);
        if (!in["shut"].isNull()) strlcpy(netSim.shut, in["shut"] | "", sizeof netSim.shut);
        if (!in["link_rssi"].isNull()) netSim.curRssi = (int8_t)constrain((int)(in["link_rssi"] | 0), -100, 0);
        if (!in["speed"].isNull()) netSim.speed = (uint8_t)constrain((int)(in["speed"] | 1), 1, 60);
        netCheckAt = millis();                       // decide again now, with what the test changed
        if (in["restart"] | false) { netSimRtc = netSim; pendingRestartAt = millis() + 300; }
    }
    d["status"]="ok"; d["reply"]="net_sim"; d["on"]=netSimOn();
    if (netSimOn()) {
        d["carrier"]=netSim.carrier; d["owners"]=netSim.owners; d["hide"]=netSim.hide; d["shut"]=netSim.shut;
        d["link_rssi"]=netSim.curRssi; d["speed"]=netSim.speed;
        JsonArray a = d.createNestedArray("nets");
        for (int i = 0; i < netSim.n; i++) { JsonObject o = a.createNestedObject(); o["ssid"]=netSim.v[i].ssid; o["rssi"]=netSim.v[i].rssi; o["same_net"]=netSim.v[i].sameNet; o["other_router"]=netSim.v[i].otherRouter; }
    }
    if (wifiConnected && netCurrent >= 0 && netCurrent < netCount) d["network"] = netSsid[netCurrent];
    sendJson(d);
}

// ==================== WEB ROUTES ====================
// /api/scan is a plain GET, so it never reached the gate in processCommand and
// any device on the home network could list the networks around you without a
// PIN. It answers to the same rules as everything else now: on the board's own
// access point radio range is the limit, on a LAN a PIN is required, and the
// dashboard sends it in a header rather than the URL so it stays out of logs.
bool scanAllowed() {
    pinPeer = webServer.client().remoteIP();
    if (clientIsAp(pinPeer)) return true;
    if (authToken.length()) {
        String tok = webServer.header("X-Auth");
        return tok.length() && !pinLocked() && pinCheck(tok.c_str());
    }
    return !wifiConnected;   // not on a network at all, so nothing to expose it to
}

void setupWebRoutes() {
    // WebServer discards every header it was not told to keep.
    static const char* keepHeaders[] = { "X-Auth", "If-None-Match" };
    webServer.collectHeaders(keepHeaders, 2);
    // Serve dashboard at root
    // Every request: refused from a public IPv6 address (see peerAllowed).
    webServer.addMiddleware([](WebServer& s, Middleware::Callback next) {
        if (!peerAllowed(s.client().remoteIP())) {
            s.send(403, "text/plain", "Only from the local network");
            return true;
        }
        return next();
    });
    webServer.on("/", HTTP_GET, []() {
        // The browser keeps the page and asks whether it is still the same one: then nothing is sent again.
        if (webServer.header("If-None-Match") == WEB_PAGE_MARK) {
            webServer.sendHeader("ETag", WEB_PAGE_MARK);
            webServer.sendHeader("Cache-Control", "no-cache");
            webServer.send(304);
            return;
        }
        pageOut.begin(webServer.client(), "text/html", WEB_PAGE_MARK, (const char*)WEB_PAGE, sizeof WEB_PAGE);   // 190 KB, a bite at a time: nobody waits for a slow phone
    });
    
    // POST /api/command — accepts same JSON as serial
    webServer.on("/api/command", HTTP_POST, []() {
        if (!webServer.hasArg("plain")) {
            webServer.send(400, "application/json", "{\"status\":\"error\",\"message\":\"No body\"}");
            return;
        }
        String body = webServer.arg("plain");
        if (verboseLog) {
            COM_SERIAL.printf("[HTTP] POST /api/command from %s\n",
                              webServer.client().remoteIP().toString().c_str());
        }
        processCommand(body, SRC_HTTP);
    });
    
    // POST /api/companion - the companion app's own endpoint (companion.h).
    // Outside processCommand on purpose: it is authenticated by the pairing
    // key, so the PIN and LAN gates stay exactly as they are.
    webServer.on("/api/companion", HTTP_POST, handleCompanionHttp);

    // GET /api/status — quick status (includes AP info)
    webServer.on("/api/status", HTTP_GET, []() {
        DynamicJsonDocument doc(2560);
        buildStatusDoc(doc);
        String resp;
        serializeJson(doc, resp);
        webServer.send(200, "application/json", resp);
    });
    
    // GET /api/scan - scan WiFi networks
    webServer.on("/api/scan", HTTP_GET, []() {
        if (!scanAllowed()) {
            // With a PIN set it only needs that PIN (said "set a PIN", which it had).
            webServer.send(403, "application/json", authToken.length()
                ? "{\"status\":\"error\",\"reply\":\"lan_locked\",\"message\":\"Sign in with the access PIN to scan over your home network.\"}"
                : "{\"status\":\"error\",\"reply\":\"lan_locked\",\"message\":\"Set an access PIN before scanning over your home network.\"}");
            return;
        }
        if (verboseLog) COM_SERIAL.println("[HTTP] GET /api/scan - scanning networks...");
        handleWifiScan();
    });
    
    // GET /api/ping — lightweight health check
    webServer.on("/api/ping", HTTP_GET, []() {
        webServer.send(200, "application/json",
                      "{\"status\":\"ok\",\"reply\":\"pong\"}");
    });
    
    // 404
    webServer.onNotFound([]() {
        webServer.send(404, "application/json",
                      "{\"status\":\"error\",\"message\":\"Not found. Dashboard at / or API at /api/command\"}");
    });
}

// ==================== WIFI SCAN ====================
// WiFi.scanNetworks() blocks for two to four seconds. That is the same freeze the
// join used to cause: loop() stops, so the web server, the socket heartbeat and
// the pointer stream all stop with it. The scan is started and then polled
// instead, and the dashboard asks again until results appear.
void handleWifiScan() {
    int n = WiFi.scanComplete();   // -1 running, -2 none started, >= 0 result count

    if (n == WIFI_SCAN_RUNNING) {
        webServer.send(200, "application/json",
                      "{\"status\":\"ok\",\"reply\":\"scan\",\"scanning\":true}");
        return;
    }

    if (n == WIFI_SCAN_FAILED) {
        // The radio is shared with the AP and with any join in flight. Scanning
        // on top of an association attempt disturbs it, so refuse politely
        // rather than sabotage the thing the user asked for first.
        if (staPhase == STA_CONNECTING) {
            webServer.send(200, "application/json",
                "{\"status\":\"ok\",\"reply\":\"scan\",\"scanning\":false,\"busy\":true,"
                "\"message\":\"Still joining a network. Scanning will work once that finishes.\"}");
            return;
        }
        WiFi.scanNetworks(true);   // async - returns immediately
        webServer.send(200, "application/json",
                      "{\"status\":\"ok\",\"reply\":\"scan\",\"scanning\":true}");
        return;
    }

    DynamicJsonDocument doc(3072);
    doc["status"] = "ok";
    doc["reply"] = "scan";
    doc["scanning"] = false;
    doc["count"] = n;
    JsonArray networks = doc.createNestedArray("networks");
    
    for (int i = 0; i < n && i < 16; i++) {
        JsonObject net = networks.createNestedObject();
        net["ssid"] = WiFi.SSID(i);
        net["rssi"] = WiFi.RSSI(i);
        net["quality"] = linkQuality(WiFi.RSSI(i));
        net["channel"] = WiFi.channel(i);
        
        switch (WiFi.encryptionType(i)) {
            case WIFI_AUTH_OPEN:           net["encryption"] = "Open"; break;
            case WIFI_AUTH_WEP:            net["encryption"] = "WEP"; break;
            case WIFI_AUTH_WPA_PSK:        net["encryption"] = "WPA"; break;
            case WIFI_AUTH_WPA2_PSK:       net["encryption"] = "WPA2"; break;
            case WIFI_AUTH_WPA_WPA2_PSK:   net["encryption"] = "WPA/WPA2"; break;
            case WIFI_AUTH_WPA2_ENTERPRISE:net["encryption"] = "WPA2-Ent"; break;
            case WIFI_AUTH_WPA3_PSK:       net["encryption"] = "WPA3"; break;
            default:                       net["encryption"] = "Unknown"; break;
        }
    }
    
    // Frees the driver's copy. It also makes the next call start a fresh scan,
    // which is exactly what should happen when the user taps Scan again.
    WiFi.scanDelete();
    
    String resp;
    serializeJson(doc, resp);
    webServer.send(200, "application/json", resp);
}

// ==================== COMMAND DISPATCH ====================
void processCommand(const String& line, CmdSource src) {
    cmdSource = src;
    pinPeer = (src == SRC_WS && wsClientNum >= 0) ? webSocket.remoteIP((uint8_t)wsClientNum)
            : (src == SRC_HTTP) ? webServer.client().remoteIP() : IPAddress((uint32_t)0);
    const bool fromWifi = (src != SRC_SERIAL);

    commandCount++;
    if (fromWifi) wifiCommandCount++;
    
    lastJsonResponse = "";  // clear buffer
    
    StaticJsonDocument<1024> inDoc;
    DeserializationError error = deserializeJson(inDoc, line);
    
    if (error) {
        StaticJsonDocument<256> errDoc;
        errDoc["status"] = "error";
        errDoc["message"] = "Invalid JSON";
        errDoc["parse_error"] = error.c_str();
        if (!fromWifi) errDoc["received"] = line.substring(0, 100);
        
        if (fromWifi) {
            String resp;
            serializeJson(errDoc, resp);
            replyRaw(resp);
        } else {
            sendJson(errDoc);
        }
        return;
    }
    
    const char* cmd = inDoc["cmd"] | "unknown";
    // A link opened by a paired computer's request (not by the pinhole) erases only:
    // never the WiFi password, a PIN reset or anything else physical access allows.
    if (!fromWifi && resetBoot && replySerial == recoverySerial &&
        strcmp(cmd, "status") && strcmp(cmd, "ping") && strcmp(cmd, "factory_reset") && strcmp(cmd, "recovery_exit")) {
        factoryReply("not_allowed", "This link was opened for a factory reset only");
        return;
    }
    if (!otaQueryOnly(cmd)) lastHidAt = millis();
    if (!fromWifi || verboseLog) {
        COM_SERIAL.printf("%s cmd=%s\n", fromWifi ? "[WIFI]" : (replySerial != &COM_SERIAL ? "[REC]" : "[UART]"), cmd);
    }

    // Exposure gate. Joining a home network changes who can reach this board in a
    // way that is easy to miss: on the access point an attacker has to be in
    // radio range, but on a LAN every device on that network can reach it -
    // including anything on it that is already compromised, and anything a
    // guest brought in. This board types into a logged-in PC, so it is not
    // something to leave open to a whole subnet.
    //
    // Without a PIN, LAN clients are told to set one instead of being served.
    // Read-only and recovery commands stay available so that is actually
    // possible from where they are standing. The access point is unaffected, and
    // USB serial is never gated.
    if (fromWifi && authToken.length() == 0 && wifiConnected) {
        IPAddress rip = (src == SRC_WS && wsClientNum >= 0)
                        ? webSocket.remoteIP((uint8_t)wsClientNum)
                        : webServer.client().remoteIP();
        bool safe = !strcmp(cmd, "status")      || !strcmp(cmd, "ping") ||
                    !strcmp(cmd, "wifi_status") || !strcmp(cmd, "set_auth") ||
                    !strcmp(cmd, "auth")        || !strcmp(cmd, "ui_get");
        if (!safe && !clientIsAp(rip)) {
            StaticJsonDocument<320> doc;
            doc["status"]  = "error";
            doc["reply"]   = "lan_locked";
            doc["message"] = "Set an access PIN before using this board over your home network. "
                             "Every device on that network can reach it, not just people in radio range.";
            sendJson(doc);
            sendWifiResponse();
            return;
        }
    }

    // PIN gate. Only WiFi transports are gated -- the USB serial link is physical
    // access and is what the PC auto-unlock service uses, so it stays open.
    if (fromWifi && authToken.length() && strcmp(cmd, "auth") != 0 && strcmp(cmd, "ping") != 0) {
        bool ok = (src == SRC_WS && wsClientNum >= 0 && wsClientNum < WS_MAX_CLIENTS && wsAuthed[wsClientNum]);
        // An HTTP request may carry the PIN inline. Only count it as an attempt
        // when one was actually supplied, or an ordinary unauthenticated request
        // would lock out the legitimate user.
        if (!ok && src == SRC_HTTP) {
            const char* tok = inDoc["token"] | "";
            if (tok[0]) ok = !pinLocked() && pinCheck(tok);
        }
        if (!ok) {
            StaticJsonDocument<192> doc;
            doc["status"]  = "error";
            doc["reply"]   = "auth_required";
            doc["message"] = "Access PIN required";
            if (pinLocked()) doc["retry_in"] = (int)pinLockRemaining();
            sendJson(doc);
            sendWifiResponse();
            return;
        }
    }
    
    // --- Ping / Status need special handling for direct HTTP response ---
    // A shortcut still going out (press, combo.h) finishes before anything that could
    // type, so keys never arrive out of order or under a queued modifier. Read-only
    // commands, and press itself, do not wait for it.
    static const char* const NO_TYPING[] = {"press", "status", "ping", "temp_log", "wifi_status", "wifi_networks",
        "storage_info", "clients", "ui_get", "echo", "actions", "macro_list", "vault_list", "pc_list", "ota_status",
        "type_settings", "type_pause", "type_stop", "mini_status", "mini_list"};
    bool typing = true;
    for (const char* c : NO_TYPING) if (!strcmp(cmd, c)) { typing = false; break; }
    if (typing) pressDrain();

    if (strcmp(cmd, "ping") == 0) {
        handlePing(fromWifi);
        return;
    }
    if (strcmp(cmd, "status") == 0) {
        handleDeviceStatus(fromWifi);
        return;
    }
    
    // --- All other commands: execute, then send buffered response ---
    if (strcmp(cmd, "echo") == 0) {
        handleEcho(inDoc);
    }
    else if (strcmp(cmd, "unlock") == 0) {
        handleUnlock(inDoc);
    }
    else if (strcmp(cmd, "type") == 0) {
        handleType(inDoc);
    }
    else if (strcmp(cmd, "type_settings") == 0) {
        handleTypeSettings(inDoc);
    }
    else if (strcmp(cmd, "type_pause") == 0) {
        handleTypePause(inDoc);
    }
    else if (strcmp(cmd, "type_stop") == 0) {
        handleTypeStop();
    }
    else if (strcmp(cmd, "press") == 0) {
        handlePress(inDoc);
    }
    else if (strcmp(cmd, "lock") == 0) {
        handleLock(inDoc);
    }
    else if (strcmp(cmd, "test_hid") == 0) {
        handleTestHid();
    }
    else if (strcmp(cmd, "wifi_configure") == 0) {
        handleWifiConfigure(inDoc);
    }
    else if (strcmp(cmd, "wifi_status") == 0) {
        handleWifiStatus();
    }
    else if (strcmp(cmd, "wifi_disconnect") == 0) {
        handleWifiDisconnect();
    }
    else if (strcmp(cmd, "ap_configure") == 0) {
        handleApConfigure(inDoc);
    }
    else if (strcmp(cmd, "power_mode") == 0) {
        handlePowerMode(inDoc);
    }
    else if (strcmp(cmd, "storage_info") == 0) {
        handleStorageInfo();
    }
    else if (strcmp(cmd, "temp_log") == 0) {
        handleTempLog();
    }
    else if (strcmp(cmd, "clients") == 0) {
        handleClients();
    }
    else if (strcmp(cmd, "set_lock_state") == 0) {
        handleSetLockState(inDoc);
    }
    else if (strcmp(cmd, "set_host_os") == 0) {
        handleSetHostOs(inDoc);
    }
    else if (strcmp(cmd, "set_unicode") == 0) {
        handleSetUnicode(inDoc);
    }
    else if (strcmp(cmd, "kb_layout") == 0) handleKbLayout(inDoc);
    else if (strcmp(cmd, "kb_test") == 0) handleKbTest();
    else if (strcmp(cmd, "unicode_test") == 0) {
        handleUnicodeTest(inDoc);
    }
    else if (strcmp(cmd, "wiggle") == 0) {
        handleWiggle(inDoc);
    }
    else if (strcmp(cmd, "wiggle_stop") == 0) {
        handleWiggleStop(inDoc);
    }
    else if (strcmp(cmd, "mouse_move") == 0) {
        handleMouseMove(inDoc);
    }
    else if (strcmp(cmd, "mouse_click") == 0) {
        handleMouseClick(inDoc);
    }
    else if (strcmp(cmd, "mouse_press") == 0) {
        handleMousePress(inDoc);
    }
    else if (strcmp(cmd, "mouse_release") == 0) {
        handleMouseRelease(inDoc);
    }
    else if (strcmp(cmd, "mouse_scroll") == 0) {
        handleMouseScroll(inDoc);
    }
    else if (strcmp(cmd, "led_set") == 0) {
        handleLedSet(inDoc);
    }
    else if (strcmp(cmd, "led_blink") == 0) {
        handleLedBlink(inDoc);
    }
    else if (strcmp(cmd, "led_status") == 0) {
        handleLedStatus();
    }
    else if (strcmp(cmd, "media") == 0) {
        handleMedia(inDoc);
    }
    else if (strcmp(cmd, "system") == 0) {
        handleSystemCtl(inDoc);
    }
    else if (strcmp(cmd, "gesture") == 0) {
        handleGesture(inDoc);
    }
    else if (strcmp(cmd, "presenter") == 0) {
        handlePresenter(inDoc);
    }
    else if (strcmp(cmd, "mouse_abs") == 0) {
        handleMouseAbs(inDoc);
    }
    // {"cmd":"board_name","name":"Studio"} - "" clears it. Over WiFi it needs the PIN like every setting.
    else if (strcmp(cmd, "board_name") == 0) {
        String why;
        JsonDocument d;
        if (inDoc["name"].isNull()) { d["status"] = "ok"; d["reply"] = "board_name"; d["name"] = boardName; sendJson(d); }
        else if (setBoardName(String(inDoc["name"] | ""), why)) { d["status"] = "ok"; d["reply"] = "board_name"; d["name"] = boardName; sendJson(d); }
        else { d["status"] = "error"; d["reply"] = "bad_name"; d["message"] = why; sendJson(d); }
    }
    else if (strcmp(cmd, "pointer_mode") == 0) {
        handlePointerMode(inDoc);
    }
    else if (strcmp(cmd, "gamepad_enable") == 0) {
        handleGamepadEnable(inDoc);
    }
    else if (strcmp(cmd, "agent_hold") == 0) {
        handleAgentHold(inDoc);
    }
    else if (strcmp(cmd, "agent_link") == 0) {
        handleAgentLink(inDoc);
    }
    else if (strcmp(cmd, "gamepad") == 0) {
        handleGamepadCmd(inDoc);
    }
    else if (strcmp(cmd, "auth") == 0) {
        handleAuth(inDoc);
    }
    else if (strcmp(cmd, "set_auth") == 0) {
        handleSetAuth(inDoc);
    }
    else if (strcmp(cmd, "ap_password") == 0) {
        handleApPassword();
    }
    else if (strcmp(cmd, "factory_reset") == 0) {
        handleFactoryReset(inDoc);
    }
    else if (strcmp(cmd, "factory_reset_decline") == 0) {
        handleFactoryResetDecline(inDoc);
    }
    else if (strcmp(cmd, "set_verbose") == 0) {
        handleSetVerbose(inDoc);
    }
    else if (strcmp(cmd, "macro_save") == 0) {
        handleMacroSave(inDoc);
    }
    else if (strcmp(cmd, "macro_get") == 0) {
        handleMacroGet(inDoc);
    }
    else if (strcmp(cmd, "macro_list") == 0) {
        handleMacroList();
    }
    else if (strcmp(cmd, "macro_run") == 0) {
        handleMacroRun(inDoc);
    }
    else if (strcmp(cmd, "do") == 0)      handleDo(inDoc);
    else if (strcmp(cmd, "net_fault") == 0) handleNetFault(inDoc);
    else if (strcmp(cmd, "net_sim") == 0) handleNetSim(inDoc);
    else if (strcmp(cmd, "link_check") == 0) handleLinkCheck(inDoc);
    else if (strcmp(cmd, "mini_status") == 0) {
        if (cmdSource == SRC_SERIAL && !inDoc["ear_from"].isNull()) mini::earFrom = inDoc["ear_from"] | -2;      // for tests, over the cable, until the next start
        if (cmdSource == SRC_SERIAL && (inDoc["dump"] | false)) mininet_dump();
        if (cmdSource == SRC_SERIAL && !inDoc["ear_sure"].isNull()) speech_threshold = inDoc["ear_sure"] | 0.0f;
        if (cmdSource == SRC_SERIAL && !inDoc["ear_say"].isNull()) { char o[160]; COM_SERIAL.printf("[EAR] %s\n", speech_sounds(inDoc["ear_say"] | "", o, sizeof o) ? o : "-"); }
        handleMiniStatus();
    }
    else if (strcmp(cmd, "mini_leave") == 0) handleMiniLeave();
    else if (strcmp(cmd, "mini_list") == 0) handleMini(cmd, inDoc);
    else if (strcmp(cmd, "mini_name") == 0) handleMini(cmd, inDoc);
    else if (strcmp(cmd, "mini_key") == 0) handleMini(cmd, inDoc);
    else if (strcmp(cmd, "mini_remove") == 0) handleMini(cmd, inDoc);
    else if (strcmp(cmd, "mini_set") == 0) handleMini(cmd, inDoc);
    else if (strcmp(cmd, "wifi_networks") == 0) handleWifiNetworks();
    else if (strcmp(cmd, "wifi_forget") == 0) handleWifiForget(inDoc);
    else if (strcmp(cmd, "wifi_prefer") == 0) handleWifiPrefer(inDoc);
    else if (strcmp(cmd, "net_here") == 0) handleNetHere();
    else if (strcmp(cmd, "internet_share") == 0) handleInternetShare(inDoc);
    else if (strcmp(cmd, "actions") == 0) handleActions(inDoc);
    else if (strcmp(cmd, "open") == 0)    handleOpen(inDoc);
    else if (strcmp(cmd, "steps") == 0)   handleSteps(inDoc);
    else if (strcmp(cmd, "term_run") == 0)  handleTermRun(inDoc);
    else if (strcmp(cmd, "term_stop") == 0) handleTermStop();
    else if (strcmp(cmd, "macro_delete") == 0) {
        handleMacroDelete(inDoc);
    }
    else if (strcmp(cmd, "ui_save") == 0) {
        handleUiSave(inDoc);
    }
    else if (strcmp(cmd, "ui_get") == 0) {
        handleUiGet();
    }
    else if (strcmp(cmd, "key_down") == 0) {
        handleKeyDown(inDoc);
    }
    else if (strcmp(cmd, "key_up") == 0) {
        handleKeyUp(inDoc);
    }
    else if (strcmp(cmd, "key_release_all") == 0) {
        handleKeyReleaseAll();
    }
    else if (strcmp(cmd, "pc_save") == 0) {
        handlePcSave(inDoc);
    }
    else if (strcmp(cmd, "pc_list") == 0) {
        handlePcList();
    }
    else if (strcmp(cmd, "pc_delete") == 0) {
        handlePcDelete(inDoc);
    }
    else if (strcmp(cmd, "vault_list") == 0) {
        handleVaultList();
    }
    else if (strcmp(cmd, "vault_save") == 0) {
        handleVaultSave(inDoc);
    }
    else if (strcmp(cmd, "vault_get") == 0) {
        handleVaultGet(inDoc);
    }
    else if (strcmp(cmd, "vault_type") == 0) {
        handleVaultType(inDoc);
    }
    else if (strcmp(cmd, "vault_delete") == 0) {
        handleVaultDelete(inDoc);
    }
    else if (strcmp(cmd, "vault_wipe") == 0) {
        handleVaultWipe();
    }
    else if (strcmp(cmd, "vault_pin") == 0) {
        handleVaultPin(inDoc);
    }
    else if (strcmp(cmd, "ota_status") == 0) {
        handleOtaStatus();
    }
    else if (strcmp(cmd, "ota_check") == 0) {
        handleOtaCheck();
    }
    else if (strcmp(cmd, "ota_install") == 0) {
        handleOtaInstall();
    }
    else if (strcmp(cmd, "ota_cancel") == 0) {
        handleOtaCancel();
    }
    else if (strcmp(cmd, "ota_apply") == 0) {
        handleOtaApply();
    }
    else if (strcmp(cmd, "ota_settings") == 0) {
        handleOtaSettings(inDoc);
    }
    else if (strcmp(cmd, "ota_source") == 0) {
        handleOtaSource(inDoc, cmdSource == SRC_SERIAL);
    }
    else if (strcmp(cmd, "companion_list") == 0) {
        handleCompanionList();
    }
    else if (strcmp(cmd, "companion_pair") == 0) {
        handleCompanionPair(inDoc);
    }
    else if (strcmp(cmd, "companion_unpair") == 0) {
        handleCompanionUnpair(inDoc);
    }
    else if (strcmp(cmd, "wol") == 0) {             // D-35
        handleWol(inDoc);
    }
    else if (strcmp(cmd, "screen_ticket") == 0) {
        handleScreenTicket(inDoc);
    }
    else if (strcmp(cmd, "recovery_exit") == 0) {
        handleRecoveryExit();
    }
    else {
        StaticJsonDocument<256> doc;
        doc["status"] = "error";
        doc["message"] = "Unknown command";
        doc["cmd"] = cmd;
        sendJson(doc);
    }
    
    // If WiFi request, send buffered response
    if (fromWifi) {
        sendWifiResponse();
    }
}

// ==================== RESPONSE HELPERS ====================
// A line and its end in ONE write. println() is two (the text, then "\r\n"), and
// the update worker on the other core logs too: its line could land between them,
// joining a reply to "[OTA] ..." so the host could parse neither (measured: 3 of
// 1230 echo replies across six update checks). One write is one uart lock, the same
// bytes on the wire. A copy, so the caller's text (often a WiFi reply too) is untouched.
void serialLine(Print& p, const String& line) {
    String l;
    l.reserve(line.length() + 2);
    l += line;
    l += "\r\n";
    p.write((const uint8_t*)l.c_str(), l.length());
}

void sendJson(const JsonDocument& doc) {
    String output;
    serializeJson(doc, output);
    lastJsonResponse = output;        // buffer for the WiFi reply
    // Echo only what the serial user asked for. A ~70 byte line costs ~6 ms at
    // 115200, which would otherwise be paid on every WiFi pointer command.
    if (cmdSource == SRC_SERIAL) serialLine(*replySerial, output);   // the COM port, or the recovery link that asked
    else if (verboseLog) serialLine(COM_SERIAL, output);
}

// Taken by value: WebSocketsServer::sendTXT wants a non-const String&.
void replyRaw(String out) {
    if (cmdSource == SRC_WS) {
        if (wsClientNum >= 0 && webSocket.takes((uint8_t)wsClientNum)) webSocket.sendTXT((uint8_t)wsClientNum, out);
    } else if (cmdSource == SRC_HTTP) {
        webServer.send(200, "application/json", out);
    }
}

void sendWifiResponse() {
    replyRaw(lastJsonResponse.length() > 0 ? lastJsonResponse : String("{\"status\":\"ok\"}"));
}

// ==================== UNLOCK ====================
void handleUnlock(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<192> doc;
        doc["status"] = "error";
        doc["message"] = "USB HID not initialized";
        doc["pc_state"] = lockStateStr();
        sendJson(doc);
        return;
    }
    
    const char* password = inDoc["password"] | "";
    // A saved profile can stand in for a typed password. The password itself is
    // only ever read out of NVS here, never sent anywhere.
    String pwBuf(password);
    int profile = inDoc["profile"] | -1;
    if (pwBuf.length() == 0 && profile >= 0) pwBuf = pcPassword(profile);
    password = pwBuf.c_str();
    if (pwBuf.length() == 0) {
        StaticJsonDocument<192> doc;
        doc["status"] = "error";
        doc["message"] = "Password is required";
        doc["pc_state"] = lockStateStr();
        sendJson(doc);
        return;
    }
    
    bool force = inDoc["force"] | false;
    
    if (!force && pcLockState == PC_STATE_UNLOCKED) {
        COM_SERIAL.println("[UNLOCK] PC already unlocked — skipping");
        StaticJsonDocument<192> doc;
        doc["status"] = "ok";
        doc["reply"] = "already_unlocked";
        doc["pc_state"] = "unlocked";
        doc["message"] = "PC is already in unlocked state";
        sendJson(doc);
        return;
    }
    
    bool useCtrlAltDel = inDoc["ctrl_alt_del"] | false;
    // A saved slot carries the OS of the computer it belongs to, which is not
    // always the one attached now. Esc into a Mac login window collapses the
    // password field, so getting this from the slot rather than from detection
    // is what makes a board that travels between machines safe to use.
    HostOS slotOs = (profile >= 0) ? pcOs(profile) : OS_UNKNOWN;
    bool mac = (slotOs != OS_UNKNOWN) ? (slotOs == OS_MAC) : hostIsMac();
    // macOS is fussier than Windows here: pressing Esc at the login window collapses
    // the password field, and the field can take longer to appear and take focus,
    // so a Mac gets a gentler wake and a longer wait by default.
    int defWake = useCtrlAltDel ? CAD_DELAY : (mac ? 2500 : WAKE_DELAY);
    int wakeDelay = inDoc["wake_delay"] | defWake;
    int postTypeDelay = inDoc["post_type_delay"] | POST_TYPE_DELAY;

    // A Saved PC types by its own layout, saved with it; a password typed by hand by the layout in use, once a person
    // saw it come out right; otherwise US, as always. What cannot be typed whole is not typed at all (D-56).
    const km::Map* how = profile >= 0 ? pcMap(profile) : kmForSecret();
    if (!km::can(how, password)) { kmCannotType(how, true); return; }

    COM_SERIAL.printf("[UNLOCK] Starting unlock sequence (os=%s prev_state=%s)...\n",
                      hostOsName(slotOs != OS_UNKNOWN ? slotOs : hostOs()), lockStateStr());

    // Step 1: Wake
    if (useCtrlAltDel) {
        COM_SERIAL.println("[UNLOCK] Step 1: Ctrl+Alt+Delete");
        pressKeyCombo("CTRL+ALT+DELETE");
    } else if (mac) {
        // Esc would dismiss the Mac login field. A net-zero mouse jiggle wakes the
        // display without cancelling anything, then a Shift tap surfaces the
        // password field and focuses it, ready for typing.
        COM_SERIAL.println("[UNLOCK] Step 1: jiggle + Shift to wake the Mac login window");
        usbWakeHost();
        hidMouseMove(4, 0, 0, 0);  delay(60);
        hidMouseMove(-4, 0, 0, 0); delay(60);
        Keyboard.press(KEY_LEFT_SHIFT); delay(60); Keyboard.releaseAll();
    } else {
        COM_SERIAL.println("[UNLOCK] Step 1: Esc to wake/clear");
        Keyboard.press(KEY_ESC);
        delay(50);
        Keyboard.releaseAll();
    }
    
    // Step 2: Wait for password field
    COM_SERIAL.printf("[UNLOCK] Step 2: Waiting %dms\n", wakeDelay);
    delay(wakeDelay);
    
    // Step 3: Type password
    COM_SERIAL.printf("[UNLOCK] Step 3: Typing (%d chars)\n", strlen(password));
    { KmUse as(how); typeString(password); }
    
    // Step 4: Enter
    delay(postTypeDelay);
    COM_SERIAL.println("[UNLOCK] Step 4: Enter");
    Keyboard.press(KEY_RETURN);
    delay(50);
    Keyboard.releaseAll();
    
    pcLockState = PC_STATE_UNLOCKED;
    COM_SERIAL.println("[UNLOCK] Done — state set to unlocked");
    
    StaticJsonDocument<384> doc;
    doc["status"] = "ok";
    doc["reply"] = "unlock_done";
    doc["pc_state"] = "unlocked";
    doc["note"] = "State set optimistically - ESP32 cannot verify password acceptance";
    JsonArray steps = doc.createNestedArray("steps");
    steps.add(useCtrlAltDel ? "ctrl_alt_del" : "wake");
    steps.add("wait");
    steps.add("type");
    steps.add("enter");
    sendJson(doc);
}

// ==================== TYPE ====================
void handleType(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "USB HID not initialized";
        sendJson(doc);
        return;
    }
    
    const char* text = inDoc["text"] | "";
    if (strlen(text) == 0) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "No text provided";
        sendJson(doc);
        return;
    }
    
    bool pressEnter = inDoc["enter"] | false;
    const size_t len = strlen(text);
    if (len > typer::TEXT) {
        StaticJsonDocument<160> doc;
        doc["status"] = "error"; doc["reply"] = "typed"; doc["error"] = "too_long";
        doc["message"] = "Too long to type at once: up to 4096 bytes";
        sendJson(doc);
        return;
    }

    // What cannot be typed is counted first, so the answer says it at once; the text then
    // types from loop() at the chosen pace (typer.h) - the board answers everything else
    // meanwhile. More text while typing goes after it.
    int skipped = 0;
    {
        typer::Op scratch[typer::PLAN]; uint8_t n = 0;
        for (uint16_t i = 0; i < len && i < typer::TEXT; ) {
            if (text[i] == '\n' || text[i] == TYPER_COMBO) { i++; continue; }
            i = typePlanOne(text, i, scratch, &n, &skipped);
        }
    }
    // "whole": all of it or nothing, so the dashboard can hand a text no key makes to the Companion - one text goes one
    // way, never half by keys and half inserted (D-57).
    // Letters that only look like a phone's typographic quotes (Yapese, Q'eqchi': U+02BC, U+00B4) are no key's either then:
    // no phone makes them by itself, so somebody means them. The quotes a phone does make stay plain, for commands.
    if (inDoc["whole"] | false)
        for (const char* p = text; *p; p++)
            if ((p[0] == '\xCA' && p[1] == '\xBC') || (p[0] == '\xC2' && p[1] == '\xB4')) skipped++;
    if (skipped && (inDoc["whole"] | false)) {
        StaticJsonDocument<224> doc;
        doc["status"] = "error"; doc["reply"] = "typed"; doc["error"] = "not_whole"; doc["skipped"] = skipped;
        doc["message"] = "Some of these characters are on no key of the computer's keyboard: nothing was typed";
        sendJson(doc);
        return;
    }
    const bool fresh = !typer::busy(typerQ);
    // The marker byte of a shortcut in the typing stream never comes from text (a control
    // character the board typed as nothing anyway): add() leaves it out.
    if (!typer::add(typerQ, text, (uint16_t)len, pressEnter, TYPER_COMBO)) {
        StaticJsonDocument<224> doc;
        doc["status"] = "error"; doc["reply"] = "typed"; doc["error"] = "too_much";
        doc["left"] = typerQ.total - typerQ.typed;
        doc["message"] = "Still typing the text before - wait for it, or stop it";
        sendJson(doc);
        return;
    }
    if (fresh) typerSkipped = 0;
    typer::pace(typerQ, typeCps, typeRhythm, esp_random());
    usbWakeHost();
    COM_SERIAL.printf("[TYPE] Typing %u characters (%u cps)\n", (unsigned)len, (unsigned)typeCps);

    StaticJsonDocument<256> doc;
    doc["status"] = "ok";
    doc["reply"] = "typed";
    doc["length"] = len;
    doc["skipped"] = skipped;
    doc["enter"] = pressEnter;
    doc["queued"] = typerQ.total - typerQ.typed;      // characters still to type, this text included
    doc["cps"] = typeCps;
    sendJson(doc);
    typerTick();                                      // its first key goes now
}

// Typing pace (keyboard view, Advanced): cps 0 (the board's own pace) or 1..60 characters a
// second, and rhythm - each gap varied a little. Saved; applies to what is still typing.
void handleTypeSettings(const JsonDocument& inDoc) {
    StaticJsonDocument<192> d;
    if (!inDoc["cps"].isNull()) {
        const int c = inDoc["cps"] | -1;
        if (!inDoc["cps"].is<int>() || c < 0 || c > typer::CPS_MAX) {
            d["status"] = "error"; d["reply"] = "type_settings";
            d["message"] = "cps is 0 (the board's own pace) or 1 to 60";
            sendJson(d); return;
        }
        typeCps = (uint8_t)c;
    }
    if (!inDoc["rhythm"].isNull()) typeRhythm = inDoc["rhythm"] | false;
    preferences.begin("hid_cfg", false);
    preferences.putUChar("tcps", typeCps);
    preferences.putBool("trhy", typeRhythm);
    preferences.end();
    typer::pace(typerQ, typeCps, typeRhythm, esp_random());
    d["status"] = "ok"; d["reply"] = "type_settings"; d["cps"] = typeCps; d["rhythm"] = typeRhythm;
    sendJson(d);
}

// Pause or go on (between characters - never with a key down).
void handleTypePause(const JsonDocument& inDoc) {
    typerQ.paused = typer::busy(typerQ) && (inDoc["on"] | true);   // only while something types
    StaticJsonDocument<160> d;
    d["status"] = "ok"; d["reply"] = "type_pause"; d["paused"] = typerQ.paused;
    d["left"] = typer::busy(typerQ) ? typerQ.total - typerQ.typed : 0;
    sendJson(d);
}

// Stop: what is left is not typed; the engine's keys are lifted.
void handleTypeStop() {
    const int left = typer::busy(typerQ) ? typerQ.total - typerQ.typed : 0;
    typerStop();
    StaticJsonDocument<128> d;
    d["status"] = "ok"; d["reply"] = "type_stop"; d["dropped"] = left;
    sendJson(d);
}

// ==================== PRESS ====================
void handlePress(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "USB HID not initialized";
        sendJson(doc);
        return;
    }
    
    const char* keys = inDoc["keys"] | "";
    if (strlen(keys) == 0) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "No keys specified";
        sendJson(doc);
        return;
    }
    
    if (!pressQueued(keys)) { kmNoKey(keys); return; }   // never waits: pressTick() finishes it from loop()

    StaticJsonDocument<384> doc;
    doc["status"] = "ok";
    doc["reply"] = "pressed";
    doc["keys"] = keys;
    // Names mapKeyName() does not know were not pressed. Still "ok" (the rest went out, as
    // always), but said, so an agent is not told a shortcut worked when nothing happened -
    // a model's "⌘+⇧+F" pressed nothing for four turns (docs/AI_CONTROL_RESEARCH.md, R11).
    {
        String tokens[8];
        const int n = comboTokens(keys, tokens);
        JsonArray unknown;
        for (int i = 0; i < n; i++) {
            const bool oneAscii = tokens[i].length() == 1 && (uint8_t)tokens[i].charAt(0) < 0x80;
            if (mapKeyName(tokens[i]) == 0 && !oneAscii) {
                if (unknown.isNull()) unknown = doc.createNestedArray("unknown");
                unknown.add(tokens[i]);
            }
        }
    }
    sendJson(doc);
}

// ==================== KEY COMBO PARSER ====================
// Two passes: modifiers first, in a report of their own, then the other keys.
// comboKeys() presses one pass; pressKeyCombo() is the whole combination at once
// (macros and steps, which wait by design); `press` goes through combo.h instead,
// so a shortcut never stops the pointer (pressQueue below).
static int comboTokens(const char* comboStr, String tokens[8]) {
    String combo = String(comboStr);
    combo.toUpperCase();
    int tokenCount = 0, startIdx = 0;
    while (startIdx <= (int)combo.length() && tokenCount < 8) {
        int plusIdx = combo.indexOf('+', startIdx);
        if (plusIdx == -1) {
            tokens[tokenCount] = combo.substring(startIdx);
            tokens[tokenCount].trim();
            if (tokens[tokenCount].length() > 0) tokenCount++;
            break;
        }
        tokens[tokenCount] = combo.substring(startIdx, plusIdx);
        tokens[tokenCount].trim();
        if (tokens[tokenCount].length() > 0) tokenCount++;
        startIdx = plusIdx + 1;
    }
    return tokenCount;
}

// The key a shortcut's token means on this computer: a modifier or KEY_* code, a character for the core's US table, or -
// with a layout (keymap.h) - the position of that letter there, D-56. *shift: that key needs Shift. 0: no such token,
// or *none: the layout has no key for it.
static uint16_t comboKey(const String& tok, bool* shift, bool* none) {
    *shift = *none = false;
    uint8_t k = mapKeyName(tok);
    if (k == 0 && tok.length() == 1) {
        char c = tok.charAt(0);
        if (c >= 'A' && c <= 'Z') c += 32;               // lowercase for HID
        if ((uint8_t)c < 0x80) k = (uint8_t)c;           // >= 0x80 is a raw keycode to press()
    }
    const km::Key* m = km::cut(kmNow, k);
    if (!m) return k;
    *none = !m->u;
    *shift = m->f & km::F_SHIFT;
    return m->u ? km::RAW | m->u : 0;
}

// A shortcut whose key this layout does not have is not pressed at all: its modifiers alone would open the Start menu.
static bool comboMissing(const char* comboStr) {
    if (!kmNow) return false;
    String tokens[8];
    const int n = comboTokens(comboStr, tokens);
    bool sh, none;
    for (int i = 0; i < n; i++) { comboKey(tokens[i], &sh, &none); if (none) return true; }
    return false;
}

// Presses the modifiers (mods) or the other keys (!mods) of a combination; returns
// whether there were any modifiers (pass 1 only).
static bool comboKeys(const char* comboStr, bool mods) {
    String tokens[8];
    const int tokenCount = comboTokens(comboStr, tokens);
    bool hasModifier = false;
    for (int i = 0; i < tokenCount; i++) {
        bool shift, none;
        const uint16_t k = comboKey(tokens[i], &shift, &none);
        const bool isMod = k >= 0x80 && k <= 0x87;
        if (mods) {
            if (isMod) { Keyboard.press((uint8_t)k); hasModifier = true; }
        } else if (k != 0 && !isMod) {
            if (shift) Keyboard.pressRaw(km::LSHIFT);
            Keyboard.down(k);
        }
    }
    return hasModifier;
}

// ---- the text tab at a chosen pace (typer.h) ------------------------------------
// `type` queues its text here and loop() types it one character at a time - the same
// keys and waits typeString would send, plus the pace's gap. Settings: type_settings.
typer::T* typerQp = nullptr;         // ~4.3 KB: allocated in setup(), PSRAM first (static RAM budget)
uint8_t typeCps = 0;                 // characters a second; 0: the board's own pace (the default)
bool    typeRhythm = false;          // vary each gap a little, as a person types
static uint16_t typerHeld[8];        // keys the engine has down now: stop releases exactly these
static uint8_t typerHeldN = 0;
int            typerSkipped = 0;     // what could not be typed, for type_done
// A shortcut asked for while text is typing takes its place in the text, in order: a
// marker byte (TYPER_COMBO) in the stream, its keys here. Before, type then press then type
// went out in that order because each call waited; now nothing waits, so the order is kept
// this way (a shortcut must never land between the letters of a text sent before it).
static String  typerCombos[8];
static uint8_t typerComboHead = 0, typerComboCount = 0;

bool typerAddCombo(const char* s) {
    if (typerComboCount >= 8) return false;
    const char m = TYPER_COMBO;
    if (!typer::add(typerQ, &m, 1, false)) return false;
    typerCombos[(typerComboHead + typerComboCount) % 8] = s;
    typerComboCount++;
    return true;
}

// The keys of a shortcut, planned as comboKeys/pressKeyCombo press them: modifiers in a
// report of their own, 30 ms, the keys, held 120 ms; then lifted - exactly those keys,
// keys before modifiers (releaseAll would also drop a key the person is holding).
static uint8_t comboPlan(const char* s, typer::Op* ops) {
    String tokens[8];
    const int nt = comboTokens(s, tokens);
    uint8_t n = 0, nh = 0, nm = 0;
    uint16_t held[16], mods[8];
    bool shift, none;
    if (comboMissing(s)) return 0;                       // the layout changed since it was asked for
    for (int i = 0; i < nt; i++) {
        const uint16_t k = comboKey(tokens[i], &shift, &none);
        if (k >= 0x80 && k <= 0x87) { ops[n++] = {typer::PRESS, k}; mods[nm++] = k; }
    }
    if (nm) ops[n++] = {typer::WAIT, (uint16_t)combo::MOD_MS};
    for (int i = 0; i < nt; i++) {
        const uint16_t k = comboKey(tokens[i], &shift, &none);
        if (!k || (k >= 0x80 && k <= 0x87)) continue;
        if (shift) { ops[n++] = {typer::PRESS, km::RAW | km::LSHIFT}; held[nh++] = km::RAW | km::LSHIFT; }
        ops[n++] = {typer::PRESS, k}; held[nh++] = k;
    }
    ops[n++] = {typer::WAIT, (uint16_t)combo::HOLD_MS};
    while (nh) ops[n++] = {typer::RELEASE, held[--nh]};
    while (nm) ops[n++] = {typer::RELEASE, mods[--nm]};
    return n;
}

static void typerKey(const typer::Op& o) {
    if (o.k == typer::PRESS) {
        Keyboard.down(o.v);
        if (typerHeldN < 8) typerHeld[typerHeldN++] = o.v;
    } else {
        Keyboard.up(o.v);
        for (uint8_t i = 0; i < typerHeldN; i++)
            if (typerHeld[i] == o.v) { typerHeld[i] = typerHeld[--typerHeldN]; break; }
    }
}

// Plan the character at typerQ.pos. A newline - the Enter option, or a line break in the
// text - is pressed as the Enter button always pressed it: 100 ms after the text, held 50.
static void typerPlan() {
    typer::Op ops[typer::PLAN];
    uint8_t n = 0;
    if (typerQ.text[typerQ.pos] == TYPER_COMBO) {
        String s = typerComboCount ? typerCombos[typerComboHead] : String("");
        if (typerComboCount) { typerComboHead = (typerComboHead + 1) % 8; typerComboCount--; }
        usbWakeHost();
        typer::setPlan(typerQ, ops, comboPlan(s.c_str(), ops), typerQ.pos + 1, millis());
        return;
    }
    if (typerQ.text[typerQ.pos] == '\n') {
        ops[0] = {typer::WAIT, 100}; ops[1] = {typer::PRESS, KEY_RETURN};
        ops[2] = {typer::WAIT, 50};  ops[3] = {typer::RELEASE, KEY_RETURN};
        typer::setPlan(typerQ, ops, 4, typerQ.pos + 1, millis());
        return;
    }
    int sk = 0;
    const uint16_t next = typePlanOne(typerQ.text, typerQ.pos, ops, &n, &sk);
    typerSkipped += sk;
    typer::setPlan(typerQ, ops, n, next, millis());
}

void typerTick() {
    // D-31: a fast job (a terminal task's 1-2 ms keys) holds its short gaps here instead of waiting for the next
    // loop() pass - each pass also serves phones and WiFi, and the keys went out at 6.6 ms each instead of 2
    // (measured on a Mac, 2026-12-12). Bounded: at most FAST_BURST_MS per pass, so the pointer is never held up.
    const bool fast = kbCharMs < CHAR_DELAY;
    const uint32_t t0 = millis();
    for (int guard = 0; guard < (fast ? 400 : 8); guard++) {
        typer::Op o{};
        const typer::Act a = typer::tick(typerQ, millis(), &o);
        if (a == typer::IDLE) {
            if (!fast || !typerQ.hold || millis() - t0 >= FAST_BURST_MS) return;
            const int32_t left = (int32_t)(typerQ.nextAt - millis());
            if (left > 2) return;                       // a real pause (a rhythm, a line end): give the loop back
            while ((int32_t)(typerQ.nextAt - millis()) > 0) delayMicroseconds(50);
            continue;
        }
        if (a == typer::NEED_PLAN) { typerPlan(); continue; }
        if (a == typer::DONE) {
            kbCharMs = CHAR_DELAY;               // a fast job's pace ends with it
            termTypedHook();                     // D-31: a terminal task says "typed" when its last key is out
            StaticJsonDocument<128> ev;
            ev["event"] = "type_done"; ev["typed"] = typerQ.typed; ev["skipped"] = typerSkipped;
            broadcastJson(ev);
            return;
        }
        typerKey(o);
    }
}

// Before anything typed directly (typeString, a combination pressed in place): a character
// the engine is halfway through is finished at once - a few tens of ms - so no key is ever
// left down under it. The rest of the text goes on afterwards.
void typerFinishChar() {
    while (typerQ.planned) {
        typer::Op o{};
        const typer::Act a = typer::tick(typerQ, millis(), &o);
        if (a == typer::DO_PRESS || a == typer::DO_RELEASE) typerKey(o);
        else if (a == typer::IDLE && typerQ.planned) delay(1);
        else break;
    }
}

// Forget the rest, and lift exactly the keys the engine has down (a key the person holds
// stays held).
void typerStop() {
    typer::stop(typerQ);
    typerComboHead = typerComboCount = 0;
    for (uint8_t i = 0; i < typerHeldN; i++) Keyboard.up(typerHeld[i]);
    typerHeldN = 0;
}

bool pressKeyCombo(const char* comboStr) {
    if (comboMissing(comboStr)) return false;
    typerFinishChar();               // never under a key the typing engine has down
    pressDrain();                    // a queued shortcut goes out first, in order
    usbWakeHost();
    if (comboKeys(comboStr, true)) delay(combo::MOD_MS);  // host must see modifier in its own HID report
    comboKeys(comboStr, false);
    delay(combo::HOLD_MS);  // hold combo
    Keyboard.releaseAll();
    return true;
}

// `press`: queued, advanced by pressTick() from loop() - same reports, same timing,
// nothing else waits. A full queue finishes its oldest first: nothing is dropped.
combo::Q pressQueue;

static void pressAct(combo::Act a, const char* s) {
    if (a == combo::PRESS_MODS) { usbWakeHost(); comboKeys(s, true); }
    else if (a == combo::PRESS_KEYS) comboKeys(s, false);
    else if (a == combo::RELEASE) Keyboard.releaseAll();
}

void pressTick() {
    const char* s = nullptr;
    const combo::Act a = combo::tick(pressQueue, millis(), &s);
    if (a != combo::NONE) pressAct(a, s);
}

// Finish everything queued now (before anything else that types), waiting as the
// old path did. Costs nothing when the queue is empty, which is nearly always.
void pressDrain() {
    while (combo::busy(pressQueue)) {
        pressTick();
        delay(1);
    }
}

static bool comboHasMods(const char* comboStr) {
    String tokens[8];
    const int n = comboTokens(comboStr, tokens);
    for (int i = 0; i < n; i++) { uint8_t k = mapKeyName(tokens[i]); if (k >= 0x80 && k <= 0x87) return true; }
    return false;
}

bool pressQueued(const char* comboStr) {
    if (comboMissing(comboStr)) return false;
    // While text is typing, the shortcut goes after it, in the same stream (in order).
    if (typer::busy(typerQ) && typerAddCombo(comboStr)) return true;
    const bool mods = comboHasMods(comboStr);
    while (!combo::push(pressQueue, comboStr, mods)) {
        if (!combo::busy(pressQueue)) return pressKeyCombo(comboStr);   // too long to queue: the old way
        const char* s = nullptr;                     // full: finish the oldest, then queue
        combo::Act a;
        do { a = combo::tick(pressQueue, millis(), &s); if (a != combo::NONE) pressAct(a, s); else delay(1); }
        while (a != combo::RELEASE);
    }
    pressTick();                                     // its modifiers go down now
    return true;
}

uint8_t mapKeyName(const String& name) {
    // Modifiers
    if (name == "CTRL" || name == "CONTROL")    return KEY_LEFT_CTRL;
    if (name == "ALT" || name == "OPTION")      return KEY_LEFT_ALT;
    if (name == "SHIFT")                        return KEY_LEFT_SHIFT;
    if (name == "GUI" || name == "WIN" || name == "WINDOWS" || name == "META"
        || name == "CMD" || name == "COMMAND" || name == "SUPER")
                                                return KEY_LEFT_GUI;
    // Right-hand modifiers. pressKeyCombo treats 0x80-0x87 as modifiers, and
    // these land in that range, so they chord correctly. ALTGR is Right Alt.
    if (name == "RCTRL"  || name == "RIGHTCTRL")  return KEY_RIGHT_CTRL;
    if (name == "RSHIFT" || name == "RIGHTSHIFT") return KEY_RIGHT_SHIFT;
    if (name == "RALT"   || name == "ALTGR")      return KEY_RIGHT_ALT;
    if (name == "RGUI"   || name == "RIGHTGUI")   return KEY_RIGHT_GUI;
    // Common keys
    if (name == "ENTER" || name == "RETURN")    return KEY_RETURN;
    if (name == "ESC" || name == "ESCAPE")      return KEY_ESC;
    if (name == "TAB")                          return KEY_TAB;
    if (name == "SPACE")                        return ' ';
    if (name == "BACKSPACE" || name == "BS")    return KEY_BACKSPACE;
    if (name == "DELETE" || name == "DEL")       return KEY_DELETE;
    if (name == "INSERT" || name == "INS")       return KEY_INSERT;
    if (name == "HOME")                         return KEY_HOME;
    if (name == "END")                          return KEY_END;
    if (name == "PAGEUP" || name == "PGUP")     return KEY_PAGE_UP;
    if (name == "PAGEDOWN" || name == "PGDN")   return KEY_PAGE_DOWN;
    if (name == "CAPSLOCK" || name == "CAPS")   return KEY_CAPS_LOCK;
    // Arrow keys
    if (name == "UP")                           return KEY_UP_ARROW;
    if (name == "DOWN")                         return KEY_DOWN_ARROW;
    if (name == "LEFT")                         return KEY_LEFT_ARROW;
    if (name == "RIGHT")                        return KEY_RIGHT_ARROW;
    // Function keys
    if (name == "F1")  return KEY_F1;   if (name == "F2")  return KEY_F2;
    if (name == "F3")  return KEY_F3;   if (name == "F4")  return KEY_F4;
    if (name == "F5")  return KEY_F5;   if (name == "F6")  return KEY_F6;
    if (name == "F7")  return KEY_F7;   if (name == "F8")  return KEY_F8;
    if (name == "F9")  return KEY_F9;   if (name == "F10") return KEY_F10;
    if (name == "F11") return KEY_F11;  if (name == "F12") return KEY_F12;
    // F13-F24: on no ordinary keyboard, so free on every computer for a Mini's button or a shortcut of one's own.
    if (name.length() == 3 && name[0] == 'F' && isdigit(name[1]) && isdigit(name[2])) {
        const int f = name.substring(1).toInt();
        if (f >= 13 && f <= 24) return KEY_F13 + (f - 13);
    }
    // System keys used by real shortcuts: PrtSc is how both Windows and Linux
    // take a screenshot, Menu is the context-menu key, Pause is Win+Pause.
    if (name == "PRINTSCREEN" || name == "PRTSC" || name == "PRTSCN" || name == "SYSRQ")
                                                return KEY_PRINT_SCREEN;
    if (name == "MENU" || name == "APPS" || name == "CONTEXT")
                                                return KEY_MENU;
    if (name == "PAUSE" || name == "BREAK")     return KEY_PAUSE;
    if (name == "SCROLLLOCK")                   return KEY_SCROLL_LOCK;
    if (name == "NUMLOCK")                      return KEY_NUM_LOCK;
    // '+' cannot survive the tokeniser, which splits on it, so it needs a name.
    // The keypad one is what browsers accept for zoom in.
    if (name == "PLUS")                         return KEY_KP_PLUS;
    if (name == "MINUS")                        return '-';
    if (name == "EQUALS" || name == "EQUAL")    return '=';
    // Keypad. These are distinct HID usages from the number row, and a real
    // numpad has to send them: applications that separate the two (Excel, CAD,
    // games bound to KP keys) see a different key. Without a name here they
    // would fall through hidKeyFor()'s single-character path and send the
    // top-row digit instead, which looks right and is not.
    if (name == "KP0") return KEY_KP_0;   if (name == "KP1") return KEY_KP_1;
    if (name == "KP2") return KEY_KP_2;   if (name == "KP3") return KEY_KP_3;
    if (name == "KP4") return KEY_KP_4;   if (name == "KP5") return KEY_KP_5;
    if (name == "KP6") return KEY_KP_6;   if (name == "KP7") return KEY_KP_7;
    if (name == "KP8") return KEY_KP_8;   if (name == "KP9") return KEY_KP_9;
    if (name == "KPDOT" || name == "KPPERIOD")  return KEY_KP_DOT;
    if (name == "KPPLUS")                       return KEY_KP_PLUS;
    if (name == "KPMINUS")                      return KEY_KP_MINUS;
    if (name == "KPSTAR" || name == "KPASTERISK") return KEY_KP_ASTERISK;
    if (name == "KPSLASH")                      return KEY_KP_SLASH;
    if (name == "KPENTER")                      return KEY_KP_ENTER;
    // The Mac's keyboard assistant asks for "the key beside Shift": a place, whatever letter is on it (0x88 + usage).
    if (name == "POS_Z")                        return 0x88 + 0x1D;
    if (name == "POS_SLASH")                    return 0x88 + 0x38;
    return 0;
}

// ==================== TYPE STRING ====================
// Every key action and wait below goes through kbPress/kbRelease/kbWait. Typed directly
// (typeString) they go out at once, as always. For the typing engine (typer.h, the text
// tab at a chosen pace) one character's actions are recorded instead (typePlanOne) and
// loop() plays them back - the same keys and the same waits, so nothing about how a
// character is typed changes with the pace.
static typer::Op* kbRec = nullptr;
static uint8_t kbRecN = 0;
static void kbOp(uint8_t k, uint16_t v) { if (kbRecN < typer::PLAN) kbRec[kbRecN++] = {k, v}; }
static void kbPress(uint16_t c)   { if (kbRec) kbOp(typer::PRESS, c);   else Keyboard.down(c); }
static void kbRelease(uint16_t c) { if (kbRec) kbOp(typer::RELEASE, c); else Keyboard.up(c); }
static void kbWait(uint16_t ms)  { if (kbRec) kbOp(typer::WAIT, ms);   else delay(ms); }
// Text arrives as UTF-8, but kbPress() reads every byte >= 0x88 as a raw
// HID keycode and 0x80-0x87 as a modifier. Fed a phone's smart quote (E2 80 99)
// it typed Keypad-2, tapped Ctrl, then 'n' - and a degree sign (C2 B0) pressed
// F1 then Enter. So no byte >= 0x80 may ever reach press(): decode the text,
// fold the punctuation phone keyboards substitute on their own back to the
// ASCII the user meant, and skip anything a US layout cannot produce.
static const char* asciiFold(uint32_t cp) {
    switch (cp) {
        case 0x00A0: case 0x2002: case 0x2003: case 0x2004: case 0x2005:
        case 0x2006: case 0x2007: case 0x2008: case 0x2009: case 0x200A:
        case 0x202F: case 0x205F: case 0x3000:
            return " ";
        case 0x2018: case 0x2019: case 0x201A: case 0x201B:
        case 0x2032: case 0x02BC: case 0x00B4:
            return "'";
        case 0x201C: case 0x201D: case 0x201E: case 0x201F:
        case 0x2033: case 0x00AB: case 0x00BB:
            return "\"";
        case 0x2010: case 0x2011: case 0x2012: case 0x2013:
        case 0x2014: case 0x2015: case 0x2212:
            return "-";
        case 0x2026:
            return "...";
        case 0x200B: case 0x200C: case 0x200D: case 0x2060: case 0xFEFF:
            return "";                    // invisible - nothing to type, nothing lost
        default:
            return nullptr;
    }
}

// The key timing of the text being typed: CHAR_DELAY, or shorter for one typing job that asked for it (a terminal
// task, D-24: a shell buffers what it is typed; the task's start line proves the command arrived whole). Back to
// CHAR_DELAY when that job ends.
uint8_t kbCharMs = CHAR_DELAY;
// With a layout (kmNow, keymap.h) a character goes out as its position there; false: no key makes it, nothing pressed.
static bool typeAscii(char c) {
    const km::Key* k = km::text(kmNow, (uint8_t)c);
    if (k && !k->u) return false;
    const uint16_t key = k ? km::RAW | k->u : (uint16_t)(uint8_t)c;
    const bool shift = k && ((k->f & km::F_SHIFT) != 0) != ((k->f & km::F_CAPS) && (ledStateBits & 0x02));
    const bool altgr = k && (k->f & km::F_ALTGR);
    if (shift) kbPress(km::RAW | km::LSHIFT);
    if (altgr) kbPress(km::RAW | km::RALT);
    kbPress(key);
    kbWait(kbCharMs);
    kbRelease(key);
    if (altgr) kbRelease(km::RAW | km::RALT);
    if (shift) kbRelease(km::RAW | km::LSHIFT);
    kbWait(kbCharMs);
    if (k && (k->f & km::F_SPACE)) { kbPress(' '); kbWait(kbCharMs); kbRelease(' '); kbWait(kbCharMs); }
    return true;
}

// Unicode entry through the host's own input method. Only macOS and Linux have
// one that needs no software installed: Windows' Alt+numpad hex is capped at 16
// bits (no emoji) and off unless a registry value is set, so it is not used.
//   macOS  - "Unicode Hex Input" selected: hold Option, type UTF-16 hex. Code
//            points above U+FFFF go in as a surrogate pair under one Option hold.
//   Linux  - IBus/GTK: Ctrl+Shift+U, hex, Space.
// A manual OS pin is saved on the board and travels with it, so "pinned to
// mac" can be plugged into a PC. There, Option is Alt: Alt+F opens menus and
// Alt+D jumps to the address bar, so the hex digits would fire commands. What
// enumeration actually saw overrides the pin for this one purpose. Windows is
// always detected (it syncs the lock LEDs at enumeration); Linux enumerates as
// Windows, so a Linux pin is only vetoed by a detected Mac.
static bool unicodeSafeOn(HostOS o) {
    if (o == OS_MAC)   return hostOsDetected != OS_WINDOWS && hostOsDetected != OS_LINUX;
    if (o == OS_LINUX) return hostOsDetected != OS_MAC;
    return false;
}

static bool unicodeReady() {
    HostOS o = hostOs();
    return (o == OS_MAC || o == OS_LINUX) && (unicodeHosts & (1 << o)) && unicodeSafeOn(o);
}

static void typeHex(uint32_t v, int digits) {
    static const char hx[] = "0123456789abcdef";
    for (int d = digits - 1; d >= 0; d--) typeAscii(hx[(v >> (4 * d)) & 0xF]);
}

static void typeUnicode(uint32_t cp, HostOS os) {
    // "Unicode Hex Input" is itself a US layout; on Linux the digits and the "u" are read through the computer's own.
    const km::Map* const keep = kmNow;
    if (os == OS_MAC) {
        kmNow = nullptr;
        kbPress(KEY_LEFT_ALT);
        kbWait(CHAR_DELAY);
        if (cp > 0xFFFF) {
            uint32_t v = cp - 0x10000;
            typeHex(0xD800 + (v >> 10), 4);
            typeHex(0xDC00 + (v & 0x3FF), 4);
        } else {
            typeHex(cp, 4);
        }
        kbRelease(KEY_LEFT_ALT);   // the character commits on release
        kbWait(CHAR_DELAY);
        kmNow = keep;
    } else {
        const km::Key* const uk = km::cut(kmNow, 'u');
        const uint16_t u = uk && uk->u ? km::RAW | uk->u : 'u';
        // Caps Lock stops IBus taking Ctrl+Shift+U, so lift it for the entry
        // and put it back (QMK does the same). Release only what was pressed
        // here - releaseAll() would also drop a key the user is holding.
        bool caps = ledStateBits & 0x02;
        if (caps) { kbPress(KEY_CAPS_LOCK); kbWait(CHAR_DELAY); kbRelease(KEY_CAPS_LOCK); kbWait(CHAR_DELAY); }
        kbPress(KEY_LEFT_CTRL);
        kbPress(KEY_LEFT_SHIFT);
        kbPress(u);
        kbWait(CHAR_DELAY);
        kbRelease(u);
        kbRelease(KEY_LEFT_SHIFT);
        kbRelease(KEY_LEFT_CTRL);
        kbWait(CHAR_DELAY);
        typeHex(cp, cp > 0xFFFF ? (cp > 0xFFFFF ? 6 : 5) : 4);
        typeAscii(' ');                   // commits the character
        if (caps) { kbPress(KEY_CAPS_LOCK); kbWait(CHAR_DELAY); kbRelease(KEY_CAPS_LOCK); kbWait(CHAR_DELAY); }
    }
}

// The character at s[i]: typed (or counted in *skipped); returns where the next starts.
static size_t typeOneAt(const uint8_t* s, size_t i, int* skipped) {
    uint8_t c = s[i];
    if (c < 0x80) { if (!typeAscii((char)c)) (*skipped)++; return i + 1; }

    // Well-formed UTF-8 only (Unicode Table 3-7). The bounds on the second
    // byte reject overlong forms, UTF-16 surrogates and anything past
    // U+10FFFF - JSON can carry a lone "\ud800", and typed through a
    // host's hex entry it would land as a broken character. Each
    // ill-formed run counts once, as its maximal subpart.
    size_t n; uint32_t cp; uint8_t lo = 0x80, hi = 0xBF;
    if      (c >= 0xC2 && c <= 0xDF) { n = 1; cp = c & 0x1F; }
    else if (c >= 0xE0 && c <= 0xEF) { n = 2; cp = c & 0x0F;
                                       if (c == 0xE0) lo = 0xA0;
                                       if (c == 0xED) hi = 0x9F; }
    else if (c >= 0xF0 && c <= 0xF4) { n = 3; cp = c & 0x07;
                                       if (c == 0xF0) lo = 0x90;
                                       if (c == 0xF4) hi = 0x8F; }
    else { (*skipped)++; return i + 1; }        // C0, C1, F5-FF, stray continuation
    size_t k = 1;
    for (; k <= n; k++) {
        uint8_t b = s[i + k];
        if (b < lo || b > hi) break;            // also stops at the NUL
        cp = (cp << 6) | (b & 0x3F);
        lo = 0x80; hi = 0xBF;
    }
    if (k <= n) { (*skipped)++; return i + k; }  // ill-formed or truncated
    i += n + 1;

    // The host can take the real character, so give it exactly what was
    // typed - curly quotes included - rather than an ASCII stand-in.
    if (unicodeReady()) { typeUnicode(cp, hostOs()); return i; }

    const char* fold = asciiFold(cp);
    if (!fold) { (*skipped)++; return i; }
    bool all = true;
    for (; *fold; fold++) all = typeAscii(*fold) && all;
    if (!all) (*skipped)++;
    return i;
}

// Returns how many characters could not be typed and were skipped.
int typeString(const char* text) {
    typerFinishChar();                    // a character the engine is halfway through goes first
    usbWakeHost();
    int skipped = 0;
    const uint8_t* s = (const uint8_t*)text;
    size_t i = 0;
    while (s[i]) i = typeOneAt(s, i, &skipped);
    return skipped;
}

// For the typing engine: the key actions of the character at text[pos], recorded, not
// sent; returns where the next character starts. *skipped counts one that cannot be typed.
uint16_t typePlanOne(const char* text, uint16_t pos, typer::Op* ops, uint8_t* n, int* skipped) {
    kbRec = ops; kbRecN = 0;
    const size_t next = typeOneAt((const uint8_t*)text, pos, skipped);
    *n = kbRecN;
    kbRec = nullptr;
    return (uint16_t)next;
}

// ==================== LOCK ====================
void handleLock(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<192> doc;
        doc["status"] = "error";
        doc["message"] = "USB HID not initialized";
        doc["pc_state"] = lockStateStr();
        sendJson(doc);
        return;
    }
    
    bool force = inDoc["force"] | false;
    
    if (!force && pcLockState == PC_STATE_LOCKED) {
        COM_SERIAL.println("[LOCK] PC already locked — skipping");
        StaticJsonDocument<192> doc;
        doc["status"] = "ok";
        doc["reply"] = "already_locked";
        doc["pc_state"] = "locked";
        doc["message"] = "PC is already in locked state";
        sendJson(doc);
        return;
    }
    
    // Win+L locks Windows and most Linux desktops; macOS uses Control+Command+Q.
    // Sent through pressKeyCombo so it also wakes a suspended bus first.
    const char* combo = hostIsMac() ? "CTRL+GUI+Q" : "GUI+L";
    COM_SERIAL.printf("[LOCK] Sending %s for %s (prev_state=%s)...\n",
                      combo, hostOsName(hostOs()), lockStateStr());
    if (!pressKeyCombo(combo)) { kmNoKey(combo); return; }    // never "locked" when nothing was pressed

    pcLockState = PC_STATE_LOCKED;

    StaticJsonDocument<192> doc;
    doc["status"] = "ok";
    doc["reply"] = "locked";
    doc["pc_state"] = "locked";
    doc["combo"] = combo;
    sendJson(doc);
}

// ==================== SET LOCK STATE ====================
void handleSetLockState(const JsonDocument& inDoc) {
    const char* state = inDoc["state"] | "";
    
    if (strcmp(state, "locked") == 0) {
        pcLockState = PC_STATE_LOCKED;
    } else if (strcmp(state, "unlocked") == 0) {
        pcLockState = PC_STATE_UNLOCKED;
    } else if (strcmp(state, "unknown") == 0) {
        pcLockState = PC_STATE_UNKNOWN;
    } else {
        StaticJsonDocument<192> doc;
        doc["status"] = "error";
        doc["message"] = "Invalid state. Use: locked, unlocked, or unknown";
        doc["pc_state"] = lockStateStr();
        sendJson(doc);
        return;
    }
    
    COM_SERIAL.printf("[STATE] PC lock state manually set to: %s\n", lockStateStr());

    StaticJsonDocument<192> doc;
    doc["status"] = "ok";
    doc["reply"] = "state_set";
    doc["pc_state"] = lockStateStr();
    sendJson(doc);
}

// ==================== SET HOST OS ====================
// "mac" / "windows" / "linux" pin the OS by hand and persist it; "auto" clears
// the override and re-arms detection. The manual choice is what makes the feature
// trustworthy: detection cannot tell Linux from Windows, and a user who knows
// better must always be able to correct it.
void handleSetHostOs(const JsonDocument& inDoc) {
    String os = String(inDoc["os"] | "");
    os.toLowerCase();

    if (os == "auto") {
        hostOsManual = OS_UNKNOWN;
        hostOsDetected = OS_UNKNOWN;
        // Re-judge this enumeration rather than baselining the counters away. The
        // host has not changed and it only reads our descriptors once, when it
        // first sets the keyboard up - zeroing the evidence here would guarantee
        // an "undetermined" verdict until the cable was physically replugged.
        detectAt    = millis();
        detectPhase = DET_WATCHING;
    } else if (os == "mac" || os == "macos") {
        hostOsManual = OS_MAC;
    } else if (os == "windows" || os == "win") {
        hostOsManual = OS_WINDOWS;
    } else if (os == "linux") {
        hostOsManual = OS_LINUX;
    } else {
        StaticJsonDocument<192> doc;
        doc["status"] = "error";
        doc["message"] = "Invalid os. Use: mac, windows, linux, or auto";
        doc["host_os"] = hostOsName(hostOs());
        sendJson(doc);
        return;
    }

    preferences.begin("hid_cfg", false);
    preferences.putUChar("os", (uint8_t)hostOsManual);
    preferences.end();

    COM_SERIAL.printf("[OS] Host OS set to %s (source=%s)\n", hostOsName(hostOs()), hostOsSource());

    StaticJsonDocument<192> doc;
    doc["status"] = "ok";
    doc["reply"] = "host_os_set";
    doc["host_os"] = hostOsName(hostOs());
    doc["host_os_source"] = hostOsSource();
    doc["host_os_detected"] = hostOsName(hostOsDetected);
    sendJson(doc);
}

// {"cmd":"set_unicode","os":"mac","on":true} - the user has set this OS up for
// Unicode typing. "os" defaults to the computer the board is plugged into.
void handleSetUnicode(const JsonDocument& inDoc) {
    String os = String(inDoc["os"] | hostOsName(hostOs()));
    os.toLowerCase();
    HostOS o = (os == "mac" || os == "macos") ? OS_MAC : (os == "linux") ? OS_LINUX : OS_UNKNOWN;
    StaticJsonDocument<192> doc;
    if (o == OS_UNKNOWN) {
        doc["status"] = "error";
        doc["message"] = "Unicode typing works on mac or linux only";
        sendJson(doc);
        return;
    }
    if (inDoc["on"] | false) unicodeHosts |=  (1 << o);
    else                     unicodeHosts &= ~(1 << o);
    preferences.begin("hid_cfg", false);
    preferences.putUChar("uni", unicodeHosts);
    preferences.end();
    doc["status"] = "ok";
    doc["reply"] = "unicode_set";
    doc["unicode_mac"]   = (bool)(unicodeHosts & (1 << OS_MAC));
    doc["unicode_linux"] = (bool)(unicodeHosts & (1 << OS_LINUX));
    sendJson(doc);
}

// {"cmd":"unicode_test","os":"mac"} - type a known sample through that OS's
// Unicode entry whether or not it is switched on, so the user can see for
// themselves if the computer is set up. HID cannot read the answer back, so
// the dashboard asks the user, and only their yes turns the setting on.
#define UNICODE_TEST_SAMPLE "\xC3\xA9\xF0\x9F\x98\x80"   // e-acute, then U+1F600
void handleUnicodeTest(const JsonDocument& inDoc) {
    StaticJsonDocument<192> doc;
    if (!hidReady) {
        doc["status"] = "error"; doc["message"] = "USB HID not initialized"; sendJson(doc); return;
    }
    String os = String(inDoc["os"] | hostOsName(hostOs()));
    os.toLowerCase();
    HostOS o = (os == "mac" || os == "macos") ? OS_MAC : (os == "linux") ? OS_LINUX : OS_UNKNOWN;
    if (o == OS_UNKNOWN) {
        doc["status"] = "error"; doc["message"] = "Unicode typing works on mac or linux only"; sendJson(doc); return;
    }
    if (!unicodeSafeOn(o)) {
        doc["status"] = "error";
        doc["message"] = o == OS_MAC ? "This computer looks like a PC - the macOS test would press Alt shortcuts here, so it was not sent"
                                     : "This computer looks like a Mac - the Linux test was not sent";
        sendJson(doc); return;
    }
    usbWakeHost();
    typeUnicode(0x00E9, o);
    typeUnicode(0x1F600, o);
    doc["status"] = "ok";
    doc["reply"] = "unicode_test_sent";
    doc["os"] = hostOsName(o);
    doc["sample"] = UNICODE_TEST_SAMPLE;
    sendJson(doc);
}

// ==================== TEST HID ====================
void handleTestHid() {
    if (!hidReady) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "USB HID not initialized";
        sendJson(doc);
        return;
    }
    
    const char* testStr = "HID_OK";
    typeString(testStr);
    
    StaticJsonDocument<256> doc;
    doc["status"] = "ok";
    doc["reply"] = "test_hid";
    doc["typed"] = testStr;
    sendJson(doc);
}

// ==================== PING / STATUS / ECHO ====================
void handlePing(bool fromWifi) {
    StaticJsonDocument<320> doc;
    doc["status"] = "ok";
    doc["reply"] = "pong";
    doc["uptime"] = millis() / 1000;
    doc["hid_ready"] = hidReady;
    doc["wifi_connected"] = wifiConnected;
    doc["cmd_count"] = commandCount;
    doc["pc_state"] = lockStateStr();
    doc["wiggle_active"] = (wiggleMode != WIGGLE_NONE);
    
    String output;
    serializeJson(doc, output);
    if (!fromWifi) serialLine(*replySerial, output);
    else if (verboseLog) serialLine(COM_SERIAL, output);
    
    if (fromWifi) replyRaw(output);
}

// Single source of truth for the status payload: /api/status, the `status`
// command and the dashboard all read the same fields.
// Distinct devices among the open dashboards, by address: a phone with the
// dashboard and its watch-only window open is one device with two pages (seen
// live: three phones read as 5).
static uint8_t wsDevices() {
    uint32_t seen[WS_MAX_CLIENTS];
    uint8_t n = 0;
    for (int i = 0; i < WS_MAX_CLIENTS; i++) {
        if (!webSocket.clientIsConnected((uint8_t)i)) continue;
        uint32_t a = (uint32_t)webSocket.remoteIP((uint8_t)i);
        bool dup = false;
        for (uint8_t j = 0; j < n && !dup; j++) dup = seen[j] == a;
        if (!dup) seen[n++] = a;
    }
    return n;
}

void buildStatusDoc(JsonDocument& doc) {
    termStatus(doc);                         // D-24: a terminal task running for a phone
    doc["status"] = "ok";
    const bool recOpen = recoveryBoot && !recoveryClosing;
    doc["recovery"] = recOpen;
    if (recOpen) {
        uint32_t idle = millis() - recoveryLastAt;
        const uint32_t win = resetBoot ? RESET_IDLE_MS : RECOVERY_IDLE_MS;
        doc["recovery_left_s"] = (idle >= win) ? 0 : (win - idle + 999) / 1000;
        doc["recovery_kind"] = resetBoot ? "reset" : "button";
    }
    doc["fresh"] = boardIsFresh();
    if (resetReq.state == 1) {
        JsonObject r = doc["reset_request"].to<JsonObject>();
        r["name"] = resetReq.name;
        char rid[33]; comp_hex(resetReq.id, 16, rid);
        r["request"] = rid;                          // approving or declining still needs the PIN
        uint32_t age = millis() - resetReq.at;
        r["left_s"] = age >= RESET_REQ_MS ? 0 : (RESET_REQ_MS - age + 999) / 1000;
    }
    otaStatusFields(doc);
    otaJobFields(doc);
#ifdef HIDFI_TEST_LOOP_STATS
    doc["loop_us_max"] = loopMaxUs;
    doc["loop_us_avg"] = loopAvgUs;
    JsonArray sm = doc["loop_sec_max_us"].to<JsonArray>();
    for (int i = 0; i < 5; i++) { sm.add(secMax[i]); secMax[i] = 0; }
#endif
    doc["reply"] = "status";
    doc["chip"] = "ESP32-S3";
    doc["firmware"] = FW_VERSION;
    doc["uptime_sec"] = millis() / 1000;
    doc["reset_reason"] = resetReasonStr();
    doc["free_heap"] = ESP.getFreeHeap();
    doc["heap_floor"] = ESP.getMinFreeHeap();
    doc["heap_low"] = (ESP.getMinFreeHeap() < HEAP_WARN);
    // The chip's own temperature (thermal.h), as its task left it: null when the sensor gives nothing.
    {
        int16_t tn, tp; uint32_t tus, terr; bool toff;
        thermalSnapshot(tn, tp, tus, toff, terr);
        if (tn == thermal::NONE) doc["temp_c"] = nullptr;
        else doc["temp_c"] = tn / 10.0;
        if (tp == thermal::NONE) doc["temp_peak_c"] = nullptr;
        else doc["temp_peak_c"] = tp / 10.0;
        doc["temp_us_max"] = tus;                  // the slowest read since start, in microseconds
        doc["temp_off"] = toff ? "slow" : (thermalSensorUp ? "" : "no_sensor");
    }
    doc["total_psram"] = ESP.getPsramSize();
    doc["free_psram"] = ESP.getFreePsram();
    doc["flash_size"] = ESP.getFlashChipSize();
    doc["hid_ready"] = hidReady;
    doc["usb_mounted"] = tud_mounted();
    doc["usb_suspended"] = tud_suspended();
    // Power. radio_awake is the honest answer to "why does it feel slow".
    doc["power_mode"] = powerModeStr();
    doc["type_cps"] = typeCps;                 // typing pace: 0 the board's own, else characters a second
    doc["type_rhythm"] = typeRhythm;
    doc["typing"] = typer::busy(typerQ);       // text still typing (type_left characters), maybe paused
    doc["type_left"] = typer::busy(typerQ) ? typerQ.total - typerQ.typed : 0;
    doc["type_paused"] = typer::busy(typerQ) && typerQ.paused;
    doc["radio_awake"] = radioAwake;
    doc["ap_auto_off"] = apAutoOff;
    doc["ap_running"] = apRunning;
    doc["ap_share"] = apShare;
    doc["ap_share_active"] = apShareActive;
    // Exposure. lan_open true means the board is on a home network with no PIN,
    // which the dashboard turns into a warning rather than leaving it implicit.
    doc["lan_exposed"] = (wifiConnected && authToken.length() == 0);
    if (mini::seen.home) { doc["minis"] = mini::seen.nodes; doc["minis_there"] = mini::seen.there; }      // only on the Core of a home: the dashboard then shows its Minis
    // Everything the dashboard needs to narrate a join as it happens.
    doc["sta_phase"] = staPhaseStr();
    doc["sta_error"] = staError;
    doc["sta_ip_mode"] = staIpMode;
    doc["sta_target"] = staSsid;
    if (staPhase == STA_CONNECTING) {
        uint32_t spent = millis() - staPhaseAt;
        doc["sta_elapsed_ms"] = spent;
        doc["sta_timeout_ms"] = WIFI_CONNECT_TIMEOUT;
    }
    doc["cmd_count"] = commandCount;
    doc["wifi_cmd_count"] = wifiCommandCount;
    doc["wifi_connected"] = wifiConnected;
    doc["wifi_ip"] = wifiIP;
    // How the home network has behaved: enough to answer "did it drop, and where
    // did it go" without a serial log.
    doc["sta_last_ip"] = staLastIp;
    if (staPrevIp.length()) doc["sta_prev_ip"] = staPrevIp;
    doc["sta_ip_changes"] = staIpChanges;
    doc["sta_known"] = netCount;
    doc["sta_away"] = staAway && !wifiConnected;
    doc["sta_scans"] = staScans;
    doc["sta_drops"] = staDrops;
    doc["link_armed"] = linkChk.armed;          // D-29: the router has answered a ping since the join
    doc["link_heals"] = linkChk.heals;          // rejoins because the network stopped carrying packets
    doc["radio_joins"] = staRadioJoins;      // D-17: real joins since start (rehearsed ones are not)
    doc["radio_drops"] = staRadioDrops;      // D-17: real disconnects asked for since start
    if (staDownSince) doc["sta_down_s"] = (millis() - staDownSince) / 1000;
    if (staRetryAt && !wifiConnected) doc["sta_retry_in_s"] = (long)(staRetryAt - millis()) > 0 ? (staRetryAt - millis()) / 1000 : 0;
    if (staLastReason && !wifiConnected) doc["sta_reason"] = WiFi.STA.disconnectReasonName((wifi_err_reason_t)staLastReason);
    doc["wifi_ssid"] = wifiConnected ? WiFi.SSID() : "";
    doc["wifi_rssi"] = wifiConnected ? WiFi.RSSI() : 0;
    doc["wifi_quality"] = wifiConnected ? linkQuality(WiFi.RSSI()) : "";
    doc["ap_ssid"] = apSSID;
    doc["ap_ip"] = apIP;
    doc["ap_clients"] = WiFi.softAPgetStationNum();
    // One radio serves both interfaces, so this is the channel for the access
    // point AND the home network. Joining a router drags the access point onto
    // that router's channel, which is why phones sometimes reconnect on a join.
    doc["channel"] = WiFi.channel();
    // Two different addresses: the station side is what a router's DHCP table
    // and MAC filter see, the AP side is what a phone sees when it joins us.
    doc["mac"] = WiFi.macAddress();
    doc["ap_mac"] = WiFi.softAPmacAddress();
    doc["ws_clients"] = webSocket.connectedClients();
    doc["ws_devices"] = wsDevices();
    // Signed-in pages right on the board's network now (D-10): opened by its name, or
    // they reached it (net_here). A page routed in from another network is not one.
    int onLink = 0;
    for (int i = 0; i < WS_MAX_CLIENTS; i++) onLink += wsAuthed[i] && wsOnLink[i] && webSocket.clientIsConnected(i);
    doc["ws_onlink"] = onLink;
    doc["ws_max"]     = WS_MAX_CLIENTS;
    doc["mdns"] = mdnsName;
    doc["name"] = boardName;                 // "" until named
    doc["pc_state"] = lockStateStr();
    // What the board believes it is plugged into, and whether that was probed or
    // set by hand. The dashboard uses it to pick Mac vs PC shortcuts and layout.
    doc["host_os"] = hostOsName(hostOs());
    doc["host_os_source"] = hostOsSource();
    // What enumeration concluded regardless of any manual pin, so the dashboard
    // can warn that a pin is left over from a different computer. The raw signal
    // counts are what make a detection argument settleable instead of guesswork.
    doc["host_os_detected"] = hostOsName(hostOsDetected);
    doc["detect_phase"] = detectPhaseStr();
    doc["unicode_mac"]   = (bool)(unicodeHosts & (1 << OS_MAC));
    doc["unicode_linux"] = (bool)(unicodeHosts & (1 << OS_LINUX));
    kmFields(doc);                                // D-56: the computer's keyboard layout, and who said so
    doc["usb_set_idle"] = usbSetIdleCount;
    doc["usb_ctrl_reqs"] = usbCtrlCount;
    doc["usb_led_reports"] = ledEventCount;
    doc["usb_str_reqs"] = usbStrReqCount;
    doc["usb_str_rereads"] = usbStrRereadCount;
    doc["usb_protocol"] = usbProtocol < 0 ? "none" : (usbProtocol == 0 ? "boot" : "report");
    doc["agent_link"] = agentLinkOn;              // D-20: the native-USB agent link is switched on
    doc["agent_held"] = agentHeld;                // D-25: paused from a phone
    if (agentHeld && agentWho[0]) doc["agent_who"] = agentWho;
    if (agentUsedAt && millis() - agentUsedAt < 8000) { doc["agent_active"] = agentWho; }   // D-25: an AI is using it now
    doc["agent_session"] = agentSerial && agentSession;
    doc["agent_refused"] = agentRefused;
    doc["usb_idle_rate"] = usbIdleRate;
    {   // "ms:b ms:r ...", oldest first: when the host chose boot (firmware) or report (an OS)
        String log;
        uint8_t n = usbProtoLogN, have = n < USB_PROTO_LOG_LEN ? n : USB_PROTO_LOG_LEN;
        for (uint8_t k = 0; k < have; k++) {
            uint8_t i = (uint8_t)(n - have + k) % USB_PROTO_LOG_LEN;
            if (log.length()) log += ' ';
            log += String(usbProtoLogT[i]) + ':' + (usbProtoLogP[i] ? 'r' : 'b');
        }
        doc["usb_proto_log"] = log;
    }
    doc["usb_str_paired"] = hdBits(usbStrPaired);   // strings read as back-to-back pairs
    doc["usb_str_seen"]   = hdBits(usbStrSeen);     // different strings read
    // The raw fingerprint, oldest first, so a wrong verdict can be diagnosed from
    // the phone instead of from a rebuild with logging in it.
    {
        String seq;
        for (uint8_t i = 0; i < USB_STR_SEQ_LEN; i++) {
            uint8_t v = usbStrSeq[(usbStrSeqHead + i) % USB_STR_SEQ_LEN];
            if (seq.length()) seq += ',';
            seq += v;
        }
        doc["usb_str_seq"] = seq;
    }
    doc["pointer_mode"] = absoluteMode ? "absolute" : "relative";
    doc["gamepad"] = gamepadEnabled;
    doc["auth_set"] = (authToken.length() > 0);
    // Screen sharing: counts only, so the dashboard knows whether to offer it and
    // can show a pairing request. Names, addresses and keys come from
    // companion_list, which is PIN-gated like every command.
    doc["comp_paired"]  = compPairedCount();
    doc["comp_online"]  = compOnlineCount();
    doc["comp_routed"]  = compRoutedCount() > 0;   // D-10: the paired computer reaches the board through another router
    {   // D-02: which network the board prefers, and why it is on the one it is on
        NetKnown known[NET_MAX];
        netKnown(known);
        int p = netPreferred(known, netCount);
        doc["wifi_preferred"] = p >= 0 ? netSsid[p] : String("");
        doc["wifi_choice"] = wifiConnected ? netWhyName(netWhy) : "";
    }
    doc["comp_pending"] = compPendingCount();
    doc["ap_open"] = (apPassword.length() == 0);
    doc["ap_pass_generated"] = apPassGenerated;
    doc["ap_pass_default"] = (apPassword == "hid12345");
    doc["verbose"] = verboseLog;
    doc["wiggle_active"] = (wiggleMode != WIGGLE_NONE);
    doc["wiggle_mode"] = wiggleModeStr();
    doc["led_on"] = ledOn;
}

void handleDeviceStatus(bool fromWifi) {
    DynamicJsonDocument doc(2560);
    buildStatusDoc(doc);
    doc["boot_button"] = (digitalRead(BOOT_BUTTON) == LOW) ? "pressed" : "released";
    
    String output;
    serializeJson(doc, output);
    if (!fromWifi) serialLine(*replySerial, output);
    else if (verboseLog) serialLine(COM_SERIAL, output);
    
    if (fromWifi) replyRaw(output);
}

void handleEcho(const JsonDocument& inDoc) {
    const char* data = inDoc["data"] | "";
    StaticJsonDocument<512> doc;
    doc["status"] = "ok";
    doc["reply"] = "echo";
    doc["data"] = data;
    doc["length"] = strlen(data);
    sendJson(doc);
}

// ==================== WiFi MANAGEMENT COMMANDS ====================
void handleWifiConfigure(const JsonDocument& inDoc) {
    const char* ssid = inDoc["ssid"] | "";
    const char* pass = inDoc["password"] | "";

    if (strlen(ssid) == 0) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "SSID is required";
        sendJson(doc);
        return;
    }

    // Optional static addressing. Absent or empty means DHCP.
    staWantIp   = String(inDoc["ip"]      | "");
    staWantGw   = String(inDoc["gateway"] | "");
    staWantMask = String(inDoc["subnet"]  | "");
    staWantDns  = String(inDoc["dns"]     | "");

    // A static address without a gateway cannot route anywhere, so reject it here
    // rather than letting the user watch a 15 second timeout for no reason.
    if (staWantIp.length()) {
        IPAddress probe;
        if (!probe.fromString(staWantIp)) {
            StaticJsonDocument<192> d;
            d["status"]="error"; d["message"]="That is not a valid IPv4 address";
            sendJson(d); return;
        }
        if (staWantGw.length() == 0) {
            StaticJsonDocument<224> d;
            d["status"]="error"; d["message"]="A static address needs a gateway, usually your router";
            sendJson(d); return;
        }
    }

    // A row in the saved-network table: a new network goes in front (the oldest
    // drops off when all NET_MAX are used); re-entering one updates it. A new
    // password is unproven until it works.
    int row = netFind(String(ssid));
    if (row < 0) {
        if (netCount == NET_MAX) { COM_SERIAL.printf("[WIFI] Forgetting %s to make room\n", netSsid[NET_MAX-1].c_str()); netRemove(NET_MAX - 1); }
        row = netCount++;
        netOk[row] = false;
    } else if (netPass[row] != pass) {
        netOk[row] = false;
    }
    netSsid[row] = ssid; netPass[row] = pass;
    netIp[row] = staWantIp; netGw[row] = staWantGw; netMask[row] = staWantMask; netDns[row] = staWantDns;
    netBad[row] = false; netCoolUntil[row] = 0; netPwRefused[row] = false;
    netToFront(row);
    netSave();
    netSelect(0);
    COM_SERIAL.printf("[STA] Saved network: %s (%u saved)\n", ssid, (unsigned)netCount);

    staAuthFails = 0; staLastReason = 0; staScanPending = false;
    staSupervised = false; staRetryAt = 0; staDownSince = 0;
    wifiConnected = false;
    wifiIP = "";
    staBeginJoin(String(ssid), String(pass), true);

    // Returns straight away. The join runs in loop() and the dashboard polls
    // wifi_status to follow it, because a 15 second block here would freeze the
    // very page that is waiting for the answer.
    StaticJsonDocument<288> doc;
    doc["status"] = "ok";
    doc["reply"] = "wifi_connecting";
    doc["ssid"] = ssid;
    doc["phase"] = staPhaseStr();
    doc["ip_mode"] = staIpMode;
    doc["timeout_ms"] = WIFI_CONNECT_TIMEOUT;
    doc["ap_still_active"] = true;   // the AP never drops, so you cannot lock yourself out
    sendJson(doc);
}

void handleWifiStatus() {
    StaticJsonDocument<512> doc;
    doc["status"] = "ok";
    doc["reply"] = "wifi_status";
    doc["sta_connected"] = wifiConnected;
    doc["sta_enabled"] = wifiEnabled;
    doc["sta_ip"] = wifiIP;
    doc["sta_phase"] = staPhaseStr();
    doc["sta_error"] = staError;
    doc["sta_ip_mode"] = staIpMode;
    doc["sta_target"] = staSsid;
    doc["want_ip"] = staWantIp;
    if (wifiConnected) {
        doc["sta_ssid"] = WiFi.SSID();
        doc["sta_rssi"] = WiFi.RSSI();
        doc["sta_channel"] = WiFi.channel();
        doc["sta_gateway"] = WiFi.gatewayIP().toString();
        doc["sta_subnet"] = WiFi.subnetMask().toString();
        doc["sta_dns"] = WiFi.dnsIP().toString();
    }
    
    doc["ap_ssid"] = apSSID;
    doc["ap_ip"] = apIP;
    doc["ap_clients"] = WiFi.softAPgetStationNum();
    doc["mac"] = WiFi.macAddress();
    doc["ap_mac"] = WiFi.softAPmacAddress();
    preferences.begin("wifi_cfg", true);
    String savedSSID = preferences.getString("ssid", "");
    preferences.end();
    doc["saved_ssid"] = savedSSID;
    
    sendJson(doc);
}

void handleWifiDisconnect() {
    WiFi.disconnect(false);  // disconnect STA but keep AP running
    wifiConnected = false;
    wifiIP = "";
    staPhase = STA_IDLE;
    staError = "";
    staSsid = "";
    staIpMode = "dhcp";
    staWantIp = staWantGw = staWantMask = staWantDns = "";
    staSavedSsid = staSavedPass = "";
    staProven = false; staRetryAt = 0; staDownSince = 0; staScanPending = false;
    netCount = 0; netCurrent = -1;
    netSave();                                  // every saved network, and the v3.10 keys
    WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE);   // back to DHCP for next time

    preferences.begin("wifi_cfg", false);
    preferences.remove("ssid");
    preferences.remove("pass");
    preferences.remove("ip");
    preferences.remove("gw");
    preferences.remove("mask");
    preferences.remove("dns");
    preferences.remove("sta_ok");
    preferences.end();
    
    COM_SERIAL.println("[STA] Disconnected and STA credentials cleared. AP still active.");
    
    StaticJsonDocument<128> doc;
    doc["status"] = "ok";
    doc["reply"] = "wifi_disconnected";
    doc["ap_still_active"] = true;
    sendJson(doc);
}

void handleApConfigure(const JsonDocument& inDoc) {
    const char* newSsid = inDoc["ssid"] | "";
    const char* newPass = inDoc["password"] | "";
    // Explicit, because the alternative is guessing from an empty field - and
    // guessing wrong there silently drops the password off the network.
    bool wantOpen = inDoc["open"] | false;
    size_t ssidLen = strlen(newSsid);
    size_t passLen = strlen(newPass);
    
    if (ssidLen == 0) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "AP SSID is required";
        sendJson(doc);
        return;
    }
    // 802.11 caps the SSID at 32 BYTES, not characters. An emoji is four bytes,
    // so a name that looks short on screen can still be too long here.
    if (ssidLen > 32) {
        StaticJsonDocument<224> doc;
        doc["status"] = "error";
        doc["message"] = "Network name is too long. The limit is 32 bytes, and an emoji uses four.";
        doc["bytes"] = (int)ssidLen;
        doc["max_bytes"] = 32;
        sendJson(doc);
        return;
    }
    // Mangled bytes would produce a name that no device can display or retype,
    // and would corrupt the JSON this board emits.
    if (!validUtf8(newSsid, ssidLen) || hasControlChars(newSsid, ssidLen)) {
        StaticJsonDocument<224> doc;
        doc["status"] = "error";
        doc["message"] = "Network name must be valid text. Control characters are not allowed.";
        sendJson(doc);
        return;
    }
    if (passLen > 0 && passLen < 8) {
        StaticJsonDocument<128> doc;
        doc["status"] = "error";
        doc["message"] = "AP password must be at least 8 characters. To remove it, send open:true.";
        sendJson(doc);
        return;
    }
    if (passLen > 63) {
        StaticJsonDocument<160> doc;
        doc["status"] = "error";
        doc["message"] = "AP password can be at most 63 bytes";
        sendJson(doc);
        return;
    }
    
    apSSID = String(newSsid);
    // Three distinct intents, and an empty field alone cannot express which:
    //   open=true      -> deliberately remove the password
    //   password given -> use it
    //   neither        -> rename only, keep the password that is already set
    if (wantOpen)          apPassword = "";
    else if (passLen > 0)  apPassword = String(newPass);
    // else: apPassword is left exactly as it was

    // Persist it. Boot reads ap_ssid/ap_pass back out of wifi_cfg, but nothing
    // used to write them, so every rename survived only until the next reboot.
    preferences.begin("wifi_cfg", false);
    preferences.putString("ap_ssid", apSSID);
    preferences.putString("ap_pass", apPassword);
    preferences.putBool("ap_open", apPassword.length() == 0);
    apPassGenerated = apGenPassword.length() >= 8 && apPassword == apGenPassword;
    preferences.end();

    // Restarting the AP drops every client on it, including the phone waiting
    // for this reply. Defer it so the answer gets out first.
    pendingApRestartAt = millis() + 300;
}

// ==================== STORAGE INVENTORY ====================
// What is actually sitting in flash, for anyone working on the board. No secret
// is ever returned - passwords and the PIN report only whether they are set and
// how long they are, which is enough to debug with and useless to steal.
void handleStorageInfo() {
    DynamicJsonDocument doc(3072);
    doc["status"] = "ok";
    doc["reply"] = "storage_info";

    nvs_stats_t st;
    if (nvs_get_stats(NULL, &st) == ESP_OK) {
        JsonObject n = doc.createNestedObject("nvs");
        n["used_entries"]  = st.used_entries;
        n["free_entries"]  = st.free_entries;
        n["total_entries"] = st.total_entries;
        n["namespaces"]    = st.namespace_count;
        n["percent_used"]  = st.total_entries ? (int)((st.used_entries * 100) / st.total_entries) : 0;
    }

    JsonObject c = doc.createNestedObject("hid_cfg");
    preferences.begin("hid_cfg", true);
    c["pointer_mode"] = preferences.getBool("abs", false) ? "absolute" : "relative";
    c["gamepad"]      = preferences.getBool("gpad", false);
    c["pin_set"]      = preferences.getString("auth", "").length() > 0;
    c["verbose"]      = preferences.getBool("verbose", false);
    c["power_mode"]   = powerModeStr();
    c["ap_auto_off"]  = preferences.getBool("apoff", false);
    c["ui_bytes"]     = (int)preferences.getString("ui", "").length();
    preferences.end();

    JsonObject v = doc.createNestedObject("vault");
    v["entries"]       = vaultCount();     // how many, never what
    v["slots"]         = VAULT_SLOTS;
    v["vault_pin_set"] = vaultPinCode.length() > 0;

    JsonObject w = doc.createNestedObject("wifi_cfg");
    preferences.begin("wifi_cfg", true);
    String sSsid = preferences.getString("ssid", "");
    w["sta_ssid"]      = sSsid;
    w["sta_pass_set"]  = preferences.getString("pass", "").length() > 0;
    w["ap_ssid"]       = preferences.getString("ap_ssid", "");
    w["ap_pass_set"]   = preferences.getString("ap_pass", "").length() >= 8;
    w["ap_open"]       = preferences.getBool("ap_open", false);
    w["static_ip"]     = preferences.getString("ip", "");
    w["static_gw"]     = preferences.getString("gw", "");
    w["static_mask"]   = preferences.getString("mask", "");
    w["static_dns"]    = preferences.getString("dns", "");
    preferences.end();

    doc["note"] = "Macros are listed by macro_list, saved PCs by pc_list and vault entries by vault_list. No password, secret or PIN is ever returned by any of them.";
    sendJson(doc);
}

// ==================== CONNECTED CLIENTS ====================
void handleClients() {
    DynamicJsonDocument doc(3072);
    doc["status"] = "ok";
    doc["reply"] = "clients";
    JsonArray arr = doc.createNestedArray("clients");

    // Which browsers are holding a live dashboard socket right now. Matched by
    // IP further down, so a client shows as "dashboard open" rather than merely
    // "associated".
    IPAddress wsPeers[WS_MAX_CLIENTS];
    int wsPeerCount = 0;
    for (int i = 0; i < WS_MAX_CLIENTS; i++) {
        IPAddress p = webSocket.remoteIP((uint8_t)i);
        if ((uint32_t)p != 0) wsPeers[wsPeerCount++] = p;
    }

    wifi_sta_list_t sta;
    if (esp_wifi_ap_get_sta_list(&sta) == ESP_OK) {
        // esp_netif_get_sta_list() was removed in the IDF this core is built on.
        // The ARP table is where that function got its answers anyway, so read it
        // directly: every station that has spoken IP to us is in here. Matching on
        // the MAC alone is enough - only AP clients carry these addresses.
        for (int i = 0; i < sta.num && i < 8; i++) {
            JsonObject o = arr.createNestedObject();
            const uint8_t* m = sta.sta[i].mac;
            char mac[18];
            snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                     m[0], m[1], m[2], m[3], m[4], m[5]);
            o["mac"]     = mac;
            o["rssi"]    = sta.sta[i].rssi;
            o["quality"] = linkQuality(sta.sta[i].rssi);

            uint32_t ipRaw = 0;
            for (size_t e = 0; e < ARP_TABLE_SIZE; e++) {
                ip4_addr_t*      eip = nullptr;
                struct netif*    eif = nullptr;
                struct eth_addr* eth = nullptr;
                if (!etharp_get_entry(e, &eip, &eif, &eth)) continue;
                if (!eth || !eip) continue;
                if (memcmp(eth->addr, m, 6) == 0) { ipRaw = eip->addr; break; }
            }
            if (ipRaw) {
                IPAddress ip(ipRaw);
                o["ip"] = ip.toString();
                bool onDash = false;
                for (int w = 0; w < wsPeerCount; w++) {
                    if ((uint32_t)wsPeers[w] == ipRaw) { onDash = true; break; }
                }
                o["dashboard"] = onDash;
            } else {
                o["ip"] = "";
                o["dashboard"] = false;
            }
        }
    }
    doc["count"]    = arr.size();
    doc["attached"] = WiFi.softAPgetStationNum();

    // Every open dashboard, from either network - the number in the dashboard's
    // header counts these, and a tab left open on a laptop over the home network
    // is never in the access-point list above. "you" is the one asking.
    JsonArray dash = doc.createNestedArray("dashboards");
    for (int i = 0; i < WS_MAX_CLIENTS; i++) {
        if (!webSocket.clientIsConnected((uint8_t)i)) continue;
        IPAddress p = webSocket.remoteIP((uint8_t)i);
        JsonObject o = dash.createNestedObject();
        o["ip"]        = p.toString();
        o["network"]   = clientIsAp(p) ? "board" : "home";
        o["signed_in"] = authToken.length() > 0 && wsAuthed[i];
        o["you"]       = (cmdSource == SRC_WS && wsClientNum == i);
    }
    // Worth stating plainly: this is not a limitation that can be fixed here.
    doc["note"] = "Device names are not shown. A WiFi client is never required to tell the access point its name, and most phones now send a random MAC as well.";
    sendJson(doc);
}

// ==================== POWER MODE COMMAND ====================
void handlePowerMode(const JsonDocument& inDoc) {
    String m = String(inDoc["mode"] | "");
    m.toLowerCase();

    if (m.length()) {
        if      (m == "performance") powerMode = PWR_PERFORMANCE;
        else if (m == "balanced")    powerMode = PWR_BALANCED;
        else if (m == "saver")       powerMode = PWR_SAVER;
        else {
            StaticJsonDocument<192> d;
            d["status"] = "error";
            d["message"] = "Unknown mode (performance|balanced|saver)";
            sendJson(d);
            return;
        }
    }

    if (!inDoc["ap_auto_off"].isNull()) {
        apAutoOff = inDoc["ap_auto_off"].as<bool>();
        apIdleSince = millis();
        // Turning the option off should give the access point back immediately,
        // not at some point in the future.
        if (!apAutoOff && !apRunning) restartAP();
    }

    preferences.begin("hid_cfg", false);
    preferences.putUChar("pwr", (uint8_t)powerMode);
    preferences.putBool("apoff", apAutoOff);
    preferences.end();

    applyPowerMode();

    StaticJsonDocument<384> doc;
    doc["status"] = "ok";
    doc["reply"] = "power_mode";
    doc["mode"] = powerModeStr();
    doc["radio_awake"] = radioAwake;
    doc["ap_auto_off"] = apAutoOff;
    doc["ap_running"] = apRunning;
    doc["idle_after_ms"] = POWER_IDLE_MS;
    sendJson(doc);
}

// ============================================================================
//                MOUSE + WIGGLE + LED  (Phase 3.2 additions)
// ============================================================================
// All handlers below use the SAME request/response contract as the existing
// commands: exactly ONE JSON object is emitted per command via sendJson()
// (buffered for WiFi, echoed to serial). Background operations (interval/timed
// wiggle, LED blink) are driven non-blocking from loop() via updateWiggle() /
// updateLedBlink() so the command reader stays responsive to a stop command.

// ==================== WIGGLE (state declared in the globals section) ====================

const char* wiggleModeStr() {
    switch (wiggleMode) {
        case WIGGLE_INTERVAL: return "interval";
        case WIGGLE_TIMED:    return "timed";
        default:              return "idle";
    }
}

// One net-zero jiggle: move right then back left → cursor returns to origin,
// so the cursor never drifts across the screen over thousands of iterations.
// Two separate HID reports are sent, so the OS idle timer is reset either way.
void doJiggle() {
    hidMouseMove(wiggleAmplitude, 0, 0, 0);
    delay(6);
    hidMouseMove(-wiggleAmplitude, 0, 0, 0);
    wiggleCount++;
}

// Non-blocking wiggle driver — called every loop() iteration.
void updateWiggle() {
    if (wiggleMode == WIGGLE_NONE) return;
    unsigned long now = millis();

    // TIMED auto-stop
    if (wiggleMode == WIGGLE_TIMED && now >= wiggleEndMs) {
        unsigned long total   = wiggleCount;
        unsigned long elapsed = (now - wiggleStartMs) / 1000;
        wiggleMode = WIGGLE_NONE;
        COM_SERIAL.printf("[WIGGLE] Timed run complete (%lu jiggles, %lus)\n", total, elapsed);
        // Async completion event on serial only. It has no "reply"/"status"
        // field, so existing serial readers (pc_unlocker/unlock_client) skip it.
        StaticJsonDocument<192> evt;
        evt["event"]       = "wiggle_complete";
        evt["count"]       = total;
        evt["elapsed_sec"] = elapsed;
        String out;
        serializeJson(evt, out);
        serialLine(COM_SERIAL, out);
        return;
    }

    if (now - wiggleLastMove >= wiggleInterval) {
        if (hidReady) doJiggle();
        wiggleLastMove = now;
    }
}

void handleWiggle(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<160> doc;
        doc["status"] = "error";
        doc["message"] = "USB HID not initialized";
        sendJson(doc);
        return;
    }

    const char* mode = inDoc["mode"] | "single";
    bool force       = inDoc["force"] | false;
    int amplitude    = inDoc["amplitude"] | 5;
    if (amplitude < 1)   amplitude = 1;
    if (amplitude > 100) amplitude = 100;

    bool isBackground = (strcmp(mode, "interval") == 0) || (strcmp(mode, "timed") == 0);

    // Busy check: a background wiggle is already running and no force override.
    if (isBackground && wiggleMode != WIGGLE_NONE && !force) {
        COM_SERIAL.printf("[WIGGLE] Rejected — already running (%s)\n", wiggleModeStr());
        StaticJsonDocument<256> doc;
        doc["status"]      = "error";
        doc["reply"]       = "busy";
        doc["message"]     = "A wiggle is already running — send wiggle_stop or pass force:true";
        doc["wiggle_mode"] = wiggleModeStr();
        sendJson(doc);
        return;
    }

    if (strcmp(mode, "single") == 0) {
        wiggleAmplitude = amplitude;
        doJiggle();
        COM_SERIAL.printf("[WIGGLE] Single jiggle (amplitude=%d)\n", amplitude);
        StaticJsonDocument<192> doc;
        doc["status"]    = "ok";
        doc["reply"]     = "wiggle_done";
        doc["mode"]      = "single";
        doc["amplitude"] = amplitude;
        sendJson(doc);
        return;
    }
    else if (strcmp(mode, "interval") == 0) {
        unsigned long interval = inDoc["interval_ms"] | 1000;
        if (interval < 50) interval = 50;
        wiggleAmplitude = amplitude;
        wiggleInterval  = interval;
        wiggleStartMs   = millis();
        wiggleLastMove  = 0;   // fire first jiggle on next loop() immediately
        wiggleCount     = 0;
        wiggleMode      = WIGGLE_INTERVAL;
        COM_SERIAL.printf("[WIGGLE] Interval started (amplitude=%d, every %lums)%s\n",
                          amplitude, interval, force ? " [forced restart]" : "");
        StaticJsonDocument<256> doc;
        doc["status"]      = "ok";
        doc["reply"]       = "wiggle_started";
        doc["mode"]        = "interval";
        doc["amplitude"]   = amplitude;
        doc["interval_ms"] = interval;
        sendJson(doc);
        return;
    }
    else if (strcmp(mode, "timed") == 0) {
        unsigned long interval = inDoc["interval_ms"] | 1000;
        unsigned long duration = inDoc["duration_s"] | 60;
        if (interval < 50) interval = 50;
        if (duration < 1)  duration = 1;
        wiggleAmplitude = amplitude;
        wiggleInterval  = interval;
        wiggleStartMs   = millis();
        wiggleEndMs     = wiggleStartMs + duration * 1000UL;
        wiggleLastMove  = 0;
        wiggleCount     = 0;
        wiggleMode      = WIGGLE_TIMED;
        COM_SERIAL.printf("[WIGGLE] Timed started (amplitude=%d, every %lums, for %lus)%s\n",
                          amplitude, interval, duration, force ? " [forced restart]" : "");
        StaticJsonDocument<288> doc;
        doc["status"]      = "ok";
        doc["reply"]       = "wiggle_started";
        doc["mode"]        = "timed";
        doc["amplitude"]   = amplitude;
        doc["interval_ms"] = interval;
        doc["duration_s"]  = duration;
        sendJson(doc);
        return;
    }
    else {
        StaticJsonDocument<192> doc;
        doc["status"]  = "error";
        doc["message"] = "Invalid wiggle mode (use single|interval|timed)";
        sendJson(doc);
    }
}

void handleWiggleStop(const JsonDocument& inDoc) {
    if (wiggleMode == WIGGLE_NONE) {
        // Idempotent: stopping when nothing runs is a success, not an error.
        StaticJsonDocument<160> doc;
        doc["status"]  = "ok";
        doc["reply"]   = "not_running";
        doc["message"] = "No wiggle is currently running";
        sendJson(doc);
        return;
    }
    unsigned long total   = wiggleCount;
    unsigned long elapsed = (millis() - wiggleStartMs) / 1000;
    const char* prevMode  = wiggleModeStr();
    wiggleMode = WIGGLE_NONE;
    COM_SERIAL.printf("[WIGGLE] Stopped (%s, %lu jiggles, %lus)\n", prevMode, total, elapsed);
    StaticJsonDocument<224> doc;
    doc["status"]       = "ok";
    doc["reply"]        = "wiggle_stopped";
    doc["stopped_mode"] = prevMode;
    doc["count"]        = total;
    doc["elapsed_sec"]  = elapsed;
    sendJson(doc);
}

// ==================== MOUSE MOVE / CLICK / SCROLL ====================
uint8_t mapMouseButton(const char* name) {
    String b = String(name);
    b.toLowerCase();
    if (b == "right")   return MOUSE_RIGHT;
    if (b == "middle")  return MOUSE_MIDDLE;
    if (b == "back" || b == "backward") return MOUSE_BACKWARD;
    if (b == "forward") return MOUSE_FORWARD;
    return MOUSE_LEFT;
}

static int clampInt8(int v) {
    if (v > 127)  return 127;
    if (v < -127) return -127;
    return v;
}

// Press only the keyboard modifiers from a combo string like "CTRL+SHIFT".
// Used to support modifier+click combinations (e.g. Ctrl+Click).
void pressModifiersOnly(const char* comboStr) {
    String combo = String(comboStr);
    combo.toUpperCase();
    int start = 0;
    while (start <= (int)combo.length()) {
        int plus = combo.indexOf('+', start);
        String tok = (plus == -1) ? combo.substring(start) : combo.substring(start, plus);
        tok.trim();
        if (tok.length() > 0) {
            uint8_t k = mapKeyName(tok);
            if (k >= 0x80 && k <= 0x87) Keyboard.press(k);
        }
        if (plus == -1) break;
        start = plus + 1;
    }
}

void handleMouseMove(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    int dx    = constrain((int)(inDoc["dx"] | 0), -2000, 2000);
    int dy    = constrain((int)(inDoc["dy"] | 0), -2000, 2000);
    int wheel = clampInt8(inDoc["wheel"] | 0);
    int pan   = clampInt8(inDoc["pan"] | 0);
    hidMouseMove(dx, dy, wheel, pan);
    if (verboseLog) COM_SERIAL.printf("[MOUSE] move dx=%d dy=%d wheel=%d pan=%d\n", dx, dy, wheel, pan);
    StaticJsonDocument<192> doc;
    doc["status"]="ok"; doc["reply"]="mouse_moved";
    doc["dx"]=dx; doc["dy"]=dy; doc["wheel"]=wheel; doc["pan"]=pan;
    sendJson(doc);
}

void handleMouseClick(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    const char* button    = inDoc["button"] | "left";
    const char* modifiers = inDoc["modifiers"] | "";
    int count = inDoc["count"] | 1;
    if (count < 1)  count = 1;
    if (count > 10) count = 10;
    uint8_t mask = mapMouseButton(button);

    bool hasMods = strlen(modifiers) > 0;
    if (hasMods) { pressModifiersOnly(modifiers); delay(30); }
    hidMouseButtons(mask, 2, (uint8_t)count);
    if (hasMods) { delay(30); Keyboard.releaseAll(); }

    if (verboseLog) COM_SERIAL.printf("[MOUSE] click button=%s count=%d mods=%s\n", button, count, modifiers);
    StaticJsonDocument<224> doc;
    doc["status"]="ok"; doc["reply"]="mouse_clicked";
    doc["button"]=button; doc["count"]=count;
    if (hasMods) doc["modifiers"]=modifiers;
    sendJson(doc);
}

void handleMousePress(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    const char* button = inDoc["button"] | "left";
    hidMouseButtons(mapMouseButton(button), 1, 1);
    if (verboseLog) COM_SERIAL.printf("[MOUSE] press button=%s\n", button);
    StaticJsonDocument<160> doc; doc["status"]="ok"; doc["reply"]="mouse_pressed"; doc["button"]=button; sendJson(doc);
}

void handleMouseRelease(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    const char* button = inDoc["button"] | "left";
    hidMouseButtons(mapMouseButton(button), 0, 1);
    if (verboseLog) COM_SERIAL.printf("[MOUSE] release button=%s\n", button);
    StaticJsonDocument<160> doc; doc["status"]="ok"; doc["reply"]="mouse_released"; doc["button"]=button; sendJson(doc);
}

void handleMouseScroll(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    int amount = clampInt8(inDoc["amount"] | 0);
    int pan    = clampInt8(inDoc["pan"] | 0);
    hidMouseMove(0, 0, amount, pan);
    if (verboseLog) COM_SERIAL.printf("[MOUSE] scroll amount=%d pan=%d\n", amount, pan);
    StaticJsonDocument<160> doc; doc["status"]="ok"; doc["reply"]="mouse_scrolled"; doc["amount"]=amount; doc["pan"]=pan; sendJson(doc);
}

// ==================== LED (WS2812 RGB on GPIO48) ====================
// State is declared in the globals section. Requires the on-board 'RGB' solder
// pad to be bridged. If it is not bridged, these writes are harmless no-ops.
// Values are 0-255 per channel; keep them modest (WS2812 full brightness is very bright).

void ledApply(uint8_t r, uint8_t g, uint8_t b) {
    ledR = r; ledG = g; ledB = b;
    ledOn = (r || g || b);
    rgbLedWrite(RGB_LED_PIN, r, g, b);
}

bool colorNameToRGB(const char* name, uint8_t& r, uint8_t& g, uint8_t& b) {
    String c = String(name);
    c.toLowerCase();
    if (c == "red")     { r=60; g=0;  b=0;  return true; }
    if (c == "green")   { r=0;  g=60; b=0;  return true; }
    if (c == "blue")    { r=0;  g=0;  b=60; return true; }
    if (c == "yellow")  { r=45; g=45; b=0;  return true; }
    if (c == "cyan")    { r=0;  g=45; b=45; return true; }
    if (c == "magenta" || c == "purple") { r=45; g=0; b=45; return true; }
    if (c == "white")   { r=40; g=40; b=40; return true; }
    if (c == "orange")  { r=60; g=25; b=0;  return true; }
    if (c == "off" || c == "black") { r=0; g=0; b=0; return true; }
    return false;
}

// Non-blocking LED blink driver — called every loop() iteration.
void updateLedBlink() {
    if (ledBlinkRemaining <= 0) return;
    unsigned long now = millis();
    if (ledBlinkPhaseOn) {
        if (now - ledBlinkLast >= (unsigned long)ledBlinkOnMs) {
            ledApply(0, 0, 0);
            ledBlinkPhaseOn = false;
            ledBlinkLast = now;
            ledBlinkRemaining--;   // one full ON pulse counted
        }
    } else {
        if (ledBlinkRemaining > 0 && now - ledBlinkLast >= (unsigned long)ledBlinkOffMs) {
            ledApply(ledBlinkR, ledBlinkG, ledBlinkB);
            ledBlinkPhaseOn = true;
            ledBlinkLast = now;
        }
    }
}

// "Which one is this?": a paired computer asks (companion.h compBlink). The RGB light is only there on boards whose 'RGB' pad is
// bridged; the small TX light beside the COM port is on every one, and lights while something is written to it.
static uint8_t findKeep[3] = {};
static bool findOn = false;
static uint32_t findAt = 0, findTx = 0;
void findMe(bool on) {
    if (on && !findOn) {
        findKeep[0] = ledR; findKeep[1] = ledG; findKeep[2] = ledB;
    }
    if (!on && !findOn) return;
    ledBlinkRemaining = 0;
    findOn = on;
    findAt = millis();
    findTx = 0;
    if (!on) ledApply(findKeep[0], findKeep[1], findKeep[2]);
}
// Twice a second, 10 s long. Never waits: what does not fit into the port's buffer is left out.
void updateFind() {
    if (!findOn) return;
    const uint32_t t = millis() - findAt;
    if (t >= 10000) { findMe(false); return; }
    const bool lit = t % 500 < 250;
    if (lit != ledOn) ledApply(0, lit ? 45 : 0, lit ? 45 : 0);
    if (lit && millis() - findTx >= 10 && COM_SERIAL.availableForWrite() >= 64) {
        findTx = millis();
        COM_SERIAL.print("[FIND] this one                                               \n");
    }
}

void handleLedSet(const JsonDocument& inDoc) {
    findOn = false;
    ledBlinkRemaining = 0;  // a solid set cancels any running blink
    uint8_t r, g, b;
    if (!inDoc["color"].isNull()) {
        const char* color = inDoc["color"] | "off";
        if (!colorNameToRGB(color, r, g, b)) {
            StaticJsonDocument<192> doc;
            doc["status"]  = "error";
            doc["message"] = "Unknown color name (red|green|blue|yellow|cyan|magenta|white|orange|off)";
            sendJson(doc);
            return;
        }
    } else if (inDoc["off"] | false) {
        r = g = b = 0;
    } else {
        r = (uint8_t) constrain((int)(inDoc["r"] | 0), 0, 255);
        g = (uint8_t) constrain((int)(inDoc["g"] | 0), 0, 255);
        b = (uint8_t) constrain((int)(inDoc["b"] | 0), 0, 255);
    }
    ledApply(r, g, b);
    COM_SERIAL.printf("[LED] set r=%u g=%u b=%u (on=%d)\n", r, g, b, ledOn);
    StaticJsonDocument<192> doc;
    doc["status"]="ok"; doc["reply"]="led_set";
    doc["r"]=r; doc["g"]=g; doc["b"]=b; doc["on"]=ledOn;
    sendJson(doc);
}

void handleLedBlink(const JsonDocument& inDoc) {
    int times = inDoc["times"] | 3;
    if (times < 1)   times = 1;
    if (times > 100) times = 100;
    int onMs  = inDoc["on_ms"]  | 200;
    int offMs = inDoc["off_ms"] | 200;
    if (onMs < 20)  onMs = 20;
    if (offMs < 20) offMs = 20;

    uint8_t r, g, b;
    if (!inDoc["color"].isNull()) {
        if (!colorNameToRGB(inDoc["color"] | "blue", r, g, b)) { r=0; g=0; b=60; }
    } else {
        r = (uint8_t) constrain((int)(inDoc["r"] | 0),  0, 255);
        g = (uint8_t) constrain((int)(inDoc["g"] | 0),  0, 255);
        b = (uint8_t) constrain((int)(inDoc["b"] | 0),  0, 255);
        if (!(r || g || b)) { b = 60; }   // default to blue if nothing given
    }

    findOn = false;
    ledBlinkR = r; ledBlinkG = g; ledBlinkB = b;
    ledBlinkOnMs = onMs; ledBlinkOffMs = offMs;
    ledBlinkRemaining = times;
    ledBlinkPhaseOn = true;
    ledBlinkLast = millis();
    ledApply(r, g, b);   // start with the first ON phase immediately

    COM_SERIAL.printf("[LED] blink r=%u g=%u b=%u times=%d on=%dms off=%dms\n", r, g, b, times, onMs, offMs);
    StaticJsonDocument<256> doc;
    doc["status"]="ok"; doc["reply"]="led_blink_started";
    doc["times"]=times; doc["on_ms"]=onMs; doc["off_ms"]=offMs;
    doc["r"]=r; doc["g"]=g; doc["b"]=b;
    sendJson(doc);
}

void handleLedStatus() {
    StaticJsonDocument<256> doc;
    doc["status"]="ok"; doc["reply"]="led_status";
    doc["on"]=ledOn; doc["r"]=ledR; doc["g"]=ledG; doc["b"]=ledB;
    doc["blinking"]        = (ledBlinkRemaining > 0);
    doc["blink_remaining"] = ledBlinkRemaining;
    doc["pin"]             = RGB_LED_PIN;
    doc["note"]            = "RGB LED requires the on-board 'RGB' pad to be bridged";
    sendJson(doc);
}

// ============================================================================
//         TRACKPAD / REMOTE CONTROL  (v3.4 additions)
// ============================================================================

// ==================== POINTER PLUMBING ====================
// The HID relative report carries a signed byte per axis, so a fast swipe used
// to be clipped at 127 and the cursor fell behind the finger. Split the motion
// across as many reports as it needs instead. In absolute mode (a preference now,
// D-19) trackpad relative moves drive the virtual cursor of the board instead.
void hidMouseMove(int32_t dx, int32_t dy, int32_t wheel, int32_t pan) {
    if (!hidReady || !pointer) return;
    usbWakeHost();
    if (absoluteMode) {
        absX = constrain(absX + dx * 8, 0, 32767);
        absY = constrain(absY + dy * 8, 0, 32767);
        pointer->moveAbs((int16_t)absX, (int16_t)absY,
                     (int8_t)constrain(wheel, -127, 127), (int8_t)constrain(pan, -127, 127));
        return;
    }
    dx    = constrain(dx, -4000, 4000);
    dy    = constrain(dy, -4000, 4000);
    wheel = constrain(wheel, -127, 127);
    pan   = constrain(pan, -127, 127);
    while (dx || dy || wheel || pan) {
        int8_t sx = (int8_t)constrain(dx, -127, 127);
        int8_t sy = (int8_t)constrain(dy, -127, 127);
        int8_t sw = (int8_t)constrain(wheel, -127, 127);
        int8_t sp = (int8_t)constrain(pan, -127, 127);
        pointer->moveRel(sx, sy, sw, sp);
        dx -= sx; dy -= sy; wheel -= sw; pan -= sp;
    }
}

// Absolute moves work in either mode: the absolute pointer always exists.
void hidMouseAbs(int32_t x, int32_t y) {
    if (!hidReady || !pointer) return;
    usbWakeHost();
    absX = constrain(x, 0, 32767);
    absY = constrain(y, 0, 32767);
    pointer->moveAbs((int16_t)absX, (int16_t)absY, 0, 0);
}

// action: 0 = release, 1 = press, 2 = click
void hidMouseButtons(uint8_t mask, uint8_t action, uint8_t count) {
    if (!hidReady || !pointer) return;
    usbWakeHost();
    if (action == 1)      pointer->press(mask);
    else if (action == 0) pointer->release(mask);
    else {
        if (count < 1) count = 1;
        if (count > 10) count = 10;
        for (uint8_t i = 0; i < count; i++) {
            pointer->press(mask);
            pointer->release(mask);
            if (i + 1 < count) delay(55);
        }
    }
}

// ==================== WEBSOCKET ====================
// Binary opcodes carry the pointer stream: no HTTP headers, no JSON parse, no
// reply, no serial echo. Text frames are ordinary JSON commands.
#define WS_OP_MOVE     0x01
#define WS_OP_BTN      0x02
#define WS_OP_ABS      0x03
#define WS_OP_PING     0x04
#define WS_OP_GAMEPAD  0x05
#define WS_OP_CONSUMER 0x06
#define WS_OP_KEY      0x07
#define WS_OP_PONG     0x81

static inline int16_t  rdI16(const uint8_t* p) { return (int16_t)(p[0] | (p[1] << 8)); }
static inline uint16_t rdU16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rdU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void onWsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len) {
    switch (type) {
        case WStype_CONNECTED:
            if (!peerAllowed(webSocket.remoteIP(num))) {   // a public IPv6 peer: never
                webSocket.disconnect(num);
                return;
            }
            if (num < WS_MAX_CLIENTS) {
                wsAuthed[num]  = (authToken.length() == 0);
                wsFromLan[num] = !clientIsAp(webSocket.remoteIP(num));
                wsOnLink[num] = false;
                wsOpenedAt[num] = millis();
            }
            noteActivity();
            COM_SERIAL.printf("[WS] client %u connected\n", num);
            if (authToken.length()) {
                webSocket.sendTXT(num, "{\"status\":\"error\",\"reply\":\"auth_required\"}");
            }
            break;

        case WStype_DISCONNECTED:
            if (num < WS_MAX_CLIENTS) { wsAuthed[num] = false; wsFromLan[num] = false; wsOnLink[num] = false; wsOpenedAt[num] = 0; }
            // A dashboard can vanish mid-chord - phone locked, tab killed, WiFi
            // dropped - while it is holding Alt for the app switcher or the left
            // button for a drag. That would leave the host unusable, so once the
            // last client is gone, let everything go.
            if (webSocket.connectedClients() <= 1) {
                Keyboard.releaseAll();
                hidMouseButtons(0x07, 0, 1);
            }
            COM_SERIAL.printf("[WS] client %u disconnected\n", num);
            break;

        case WStype_BIN: {
            if (len < 1) break;
            if (payload[0] == WS_OP_PING && len >= 5) {
                uint8_t out[5] = { WS_OP_PONG, payload[1], payload[2], payload[3], payload[4] };
                webSocket.sendBIN(num, out, 5);
                break;
            }
            if (num < WS_MAX_CLIENTS && !wsAuthed[num]) break;
            // The LAN gate in processCommand() covers JSON commands only. Without
            // this, any device on the home network could still press keys, move
            // the pointer and click while no PIN is set - exactly what the gate
            // says it refuses. Same rule: on the LAN, no PIN, board on a network.
            if (num < WS_MAX_CLIENTS && wsFromLan[num] && authToken.length() == 0 && wifiConnected) break;
            if (!hidReady) break;
            noteActivity();
            lastHidAt = millis();
            commandCount++;
            wifiCommandCount++;
            // A shortcut still going out (press, combo.h) holds its modifiers: a key, a
            // click or a scroll arriving now would get them (Ctrl+V, a Ctrl-click, a zoom).
            // Those finish it first - only when one is queued, which is rare; a plain
            // pointer move never waits.
            if (combo::busy(pressQueue) &&
                (payload[0] == WS_OP_KEY || payload[0] == WS_OP_BTN ||
                 (payload[0] == WS_OP_MOVE && len >= 7 && (payload[5] || payload[6]))))
                pressDrain();
            if (payload[0] == WS_OP_MOVE && len >= 7) {
                hidMouseMove(rdI16(payload + 1), rdI16(payload + 3),
                             (int8_t)payload[5], (int8_t)payload[6]);
            } else if (payload[0] == WS_OP_BTN && len >= 4) {
                hidMouseButtons(payload[1], payload[2], payload[3]);
            } else if (payload[0] == WS_OP_ABS && len >= 5) {
                hidMouseAbs(rdU16(payload + 1), rdU16(payload + 3));
            } else if (payload[0] == WS_OP_GAMEPAD && len >= 10) {
                if (Gamepad) {
                    Gamepad->send((int8_t)payload[1], (int8_t)payload[2],   // left stick
                                  (int8_t)payload[3], (int8_t)payload[4],   // right stick
                                  0, 0,                                     // triggers
                                  payload[5], rdU32(payload + 6));
                }
            } else if (payload[0] == WS_OP_CONSUMER && len >= 3) {
                // Release is deferred to loop() so a knob detent never blocks the socket.
                Consumer.press(rdU16(payload + 1));
                consumerReleaseAt = millis() + 12;
            } else if (payload[0] == WS_OP_KEY && len >= 3) {
                // [op][1=down 0=up][key name]. The NAME is sent rather than a
                // resolved HID code so mapKeyName() stays the single source of
                // truth - the dashboard never needs its own copy of the keymap.
                // Typing this way skips the JSON parse, the dispatch chain and
                // the reply frame, which is three quarters of the old cost.
                char name[24];
                size_t n = len - 2;
                if (n >= sizeof(name)) n = sizeof(name) - 1;
                memcpy(name, payload + 2, n);
                name[n] = 0;
                if (hidKeyFor(name)) {
                    usbWakeHost();
                    if (!screenKey(name, payload[1])) {      // no answer goes back for a frame: say it as an event
                        JsonDocument ev;
                        ev["event"] = "no_key"; ev["key"] = name; ev["layout"] = kmName();
                        broadcastJson(ev);
                    }
                }
            }
            break;
        }

        case WStype_TEXT: {
            // Refuse oversized frames before copying anything. Copying it twice to
            // find out it was too big is itself the heap exhaustion we are
            // guarding against.
            if (len == 0 || len > WS_TEXT_MAX) {
                webSocket.sendTXT(num, "{\"status\":\"error\",\"message\":\"Command too large\"}");
                break;
            }
            noteActivity();
            // One allocation. The old malloc/memcpy/String/free did the same job
            // with two, on every single command.
            String line((const char*)payload, len);
            wsClientNum = num;
            processCommand(line, SRC_WS);
            break;
        }

        default:
            break;
    }
}

// ==================== MEDIA / SYSTEM ====================
uint16_t mediaUsage(const char* key) {
    String k(key); k.toLowerCase();
    if (k == "volume_up"   || k == "vol_up")   return CONSUMER_CONTROL_VOLUME_INCREMENT;
    if (k == "volume_down" || k == "vol_down") return CONSUMER_CONTROL_VOLUME_DECREMENT;
    if (k == "mute")                           return CONSUMER_CONTROL_MUTE;
    if (k == "play_pause"  || k == "play")     return CONSUMER_CONTROL_PLAY_PAUSE;
    if (k == "next")                           return CONSUMER_CONTROL_SCAN_NEXT;
    if (k == "prev"        || k == "previous") return CONSUMER_CONTROL_SCAN_PREVIOUS;
    if (k == "stop")                           return CONSUMER_CONTROL_STOP;
    if (k == "rewind")                         return CONSUMER_CONTROL_REWIND;
    if (k == "fast_forward")                   return CONSUMER_CONTROL_FAST_FORWARD;
    if (k == "brightness_up")                  return CONSUMER_CONTROL_BRIGHTNESS_INCREMENT;
    if (k == "brightness_down")                return CONSUMER_CONTROL_BRIGHTNESS_DECREMENT;
    if (k == "browser_back")                   return CONSUMER_CONTROL_BACK;
    if (k == "browser_forward")                return CONSUMER_CONTROL_FORWARD;
    if (k == "search")                         return CONSUMER_CONTROL_SEARCH;
    if (k == "home")                           return CONSUMER_CONTROL_HOME;
    if (k == "calculator")                     return CONSUMER_CONTROL_CALCULATOR;
    if (k == "sleep")                          return CONSUMER_CONTROL_SLEEP;
    if (k == "power")                          return CONSUMER_CONTROL_POWER;
    return 0;
}

void handleMedia(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    const char* key = inDoc["key"] | "";
    uint16_t usage = (uint16_t)(inDoc["usage"] | 0);
    if (!usage) usage = mediaUsage(key);
    if (!usage) {
        StaticJsonDocument<224> d;
        d["status"]="error";
        d["message"]="Unknown media key (volume_up|volume_down|mute|play_pause|next|prev|stop|brightness_up|brightness_down|browser_back|browser_forward|search|home|calculator|sleep|power)";
        sendJson(d); return;
    }
    Consumer.press(usage);
    delay(12);
    Consumer.release();   // else the host repeats the key
    StaticJsonDocument<192> doc;
    doc["status"]="ok"; doc["reply"]="media_sent"; doc["key"]=key; doc["usage"]=usage;
    sendJson(doc);
}

void handleSystemCtl(const JsonDocument& inDoc) {
    String a = String(inDoc["action"] | "");
    a.toLowerCase();

    // Waking is not a HID report at all. A sleeping host has the bus suspended
    // and reads nothing we send, so the resume has to happen on the wire first.
    if (a == "wake") {
        bool wasSuspended = tud_suspended();
        bool allowed = wasSuspended ? tud_remote_wakeup() : false;
        if (wasSuspended) delay(150);
        SystemCtl.press(SYSTEM_CONTROL_WAKE_HOST);
        delay(12);
        SystemCtl.release();
        // Some machines ignore the System Wake usage but stir for any HID
        // activity, so follow it with a net-zero nudge.
        hidMouseMove(2, 0, 0, 0);
        delay(30);
        hidMouseMove(-2, 0, 0, 0);
        COM_SERIAL.printf("[WAKE] suspended=%d remote_wakeup_allowed=%d\n", wasSuspended, allowed);
        StaticJsonDocument<320> doc;
        doc["status"]="ok"; doc["reply"]="system_sent"; doc["action"]=a;
        doc["was_suspended"]=wasSuspended;
        doc["remote_wakeup"]=allowed;
        if (wasSuspended && !allowed) {
            doc["message"]="The host has not armed this device as a wake source. Enable 'Allow this device to wake the computer' on the HID keyboard in Device Manager, and allow USB wake in the BIOS.";
        }
        sendJson(doc);
        return;
    }

    uint8_t v = 0;
    if (a == "sleep" || a == "standby") v = SYSTEM_CONTROL_STANDBY;
    else if (a == "power_off")          v = SYSTEM_CONTROL_POWER_OFF;
    if (!v) {
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="Invalid action (sleep|wake|power_off)";
        sendJson(d); return;
    }
    SystemCtl.press(v);
    delay(12);
    SystemCtl.release();
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="system_sent"; doc["action"]=a;
    sendJson(doc);
}

// ==================== GESTURES ====================
void handleGesture(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    String n = String(inDoc["name"] | "");
    n.toLowerCase();
    const char* combo = nullptr;
    // The same gesture is a different shortcut on macOS: Cmd where Windows uses
    // Ctrl, and its own combos for Mission Control and Spaces. mac() picks the
    // Mac string, everything else keeps the Windows/Linux one it always sent.
    bool mac = hostIsMac();
    #define GMAP(m,w) (mac ? (m) : (w))

    if      (n == "switch_app")    combo = GMAP("GUI+TAB",   "ALT+TAB");
    else if (n == "task_view")     combo = GMAP("CTRL+UP",   "GUI+TAB");        // Mission Control
    else if (n == "desktop_left")  combo = GMAP("CTRL+LEFT", "CTRL+GUI+LEFT");
    else if (n == "desktop_right") combo = GMAP("CTRL+RIGHT","CTRL+GUI+RIGHT");
    else if (n == "show_desktop")  combo = GMAP("F11",       "GUI+D");
    else if (n == "back")          combo = GMAP("GUI+LEFT",  "ALT+LEFT");
    else if (n == "forward")       combo = GMAP("GUI+RIGHT", "ALT+RIGHT");
    else if (n == "close_tab")     combo = GMAP("GUI+W",     "CTRL+W");
    else if (n == "new_tab")       combo = GMAP("GUI+T",     "CTRL+T");
    else if (n == "copy")          combo = GMAP("GUI+C",     "CTRL+C");
    else if (n == "paste")         combo = GMAP("GUI+V",     "CTRL+V");
    else if (n == "undo")          combo = GMAP("GUI+Z",     "CTRL+Z");
    else if (n == "zoom_in" || n == "zoom_out") {
        // Windows and Linux zoom with Ctrl + wheel; on macOS that is an
        // accessibility screen zoom that is off by default, so use the app-level
        // Cmd +/- that every Mac app honours.
        if (mac) {
            const char* z = (n == "zoom_in") ? "GUI+PLUS" : "GUI+MINUS";
            if (!pressKeyCombo(z)) { kmNoKey(z); return; }
        } else {
            Keyboard.press(KEY_LEFT_CTRL);
            delay(25);
            hidMouseMove(0, 0, (n == "zoom_in") ? 1 : -1, 0);
            delay(25);
            Keyboard.releaseAll();
        }
        StaticJsonDocument<160> doc;
        doc["status"]="ok"; doc["reply"]="gesture_done"; doc["name"]=n;
        sendJson(doc);
        return;
    }
    #undef GMAP

    if (!combo) {
        const char* keys = inDoc["keys"] | "";
        if (strlen(keys) > 0) combo = keys;
    }
    if (!combo) {
        StaticJsonDocument<256> d;
        d["status"]="error";
        d["message"]="Unknown gesture (switch_app|task_view|desktop_left|desktop_right|show_desktop|back|forward|close_tab|new_tab|copy|paste|undo|zoom_in|zoom_out) or pass keys";
        sendJson(d); return;
    }
    if (!pressKeyCombo(combo)) { kmNoKey(combo); return; }
    StaticJsonDocument<192> doc;
    doc["status"]="ok"; doc["reply"]="gesture_done"; doc["name"]=n; doc["keys"]=combo;
    sendJson(doc);
}

void handlePresenter(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    String a = String(inDoc["action"] | "");
    a.toLowerCase();
    if      (a == "next")  pressKeyCombo("RIGHT");
    else if (a == "prev")  pressKeyCombo("LEFT");
    else if (a == "start") pressKeyCombo("F5");
    else if (a == "end")   pressKeyCombo("ESC");
    else if (a == "black" || a == "white") {
        const char* k = a == "black" ? "b" : "w";
        if (!kmNow) typeString(k);
        else if (!pressKeyCombo(k)) { kmNoKey(k); return; }   // a shortcut there: the key counts, not the letter it types
    }
    else {
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="Invalid action (next|prev|start|end|black|white)";
        sendJson(d); return;
    }
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="presenter_done"; doc["action"]=a;
    sendJson(doc);
}

void handleMouseAbs(const JsonDocument& inDoc) {
    hidMouseAbs(inDoc["x"] | 0, inDoc["y"] | 0);
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="mouse_abs"; doc["x"]=absX; doc["y"]=absY;
    sendJson(doc);
}

// ==================== MODE SWITCHES ====================
// The pointer mode is instant (both pointers always exist, D-19): it only says how the
// trackpad relative moves are sent. The reboot field is still accepted and ignored, for old callers.
void handlePointerMode(const JsonDocument& inDoc) {
    String m = String(inDoc["mode"] | "");
    m.toLowerCase();
    if (m != "relative" && m != "absolute") {
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="Invalid mode (relative|absolute)";
        sendJson(d); return;
    }
    bool want = (m == "absolute");
    bool changed = (want != absoluteMode);
    if (changed) {
        preferences.begin("hid_cfg", false);
        preferences.putBool("abs", want);
        preferences.end();
        if (pointer && pointer->held()) pointer->buttons(0);   // nothing stays down across the switch
        absoluteMode = want;
    }
    StaticJsonDocument<256> doc;
    doc["status"]="ok"; doc["reply"]="pointer_mode";
    doc["mode"]=m; doc["changed"]=changed; doc["rebooting"]=false;
    sendJson(doc);
}

// The gamepad still changes the USB device itself, so it still needs a reboot.
void handleGamepadEnable(const JsonDocument& inDoc) {
    bool want = inDoc["on"] | false;
    bool changed = (want != gamepadEnabled);
    if (changed) {
        preferences.begin("hid_cfg", false);
        preferences.putBool("gpad", want);
        preferences.end();
    }
    bool reboot = (inDoc["reboot"] | true) && changed;
    if (reboot) pendingRestartAt = millis() + 600;

    StaticJsonDocument<256> doc;
    doc["status"]="ok"; doc["reply"]="gamepad_enable";
    doc["on"]=want; doc["changed"]=changed; doc["rebooting"]=reboot;
    if (changed && !reboot) doc["note"]="Saved - takes effect on next boot";
    sendJson(doc);
}

void handleGamepadCmd(const JsonDocument& inDoc) {
    if (!Gamepad) {
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="Gamepad disabled - send gamepad_enable {on:true} (reboots)";
        sendJson(d); return;
    }
    if (!inDoc["hat"].isNull()) Gamepad->hat((uint8_t)constrain((int)(inDoc["hat"] | 0), 0, 8));
    if (!inDoc["button"].isNull()) {
        uint8_t b = (uint8_t)constrain((int)(inDoc["button"] | 0), 0, 31);
        if (inDoc["pressed"] | false) Gamepad->pressButton(b);
        else                          Gamepad->releaseButton(b);
    }
    if (!inDoc["lx"].isNull() || !inDoc["ly"].isNull()) {
        Gamepad->leftStick((int8_t)constrain((int)(inDoc["lx"] | 0), -127, 127),
                           (int8_t)constrain((int)(inDoc["ly"] | 0), -127, 127));
    }
    if (!inDoc["rx"].isNull() || !inDoc["ry"].isNull()) {
        Gamepad->rightStick((int8_t)constrain((int)(inDoc["rx"] | 0), -127, 127),
                            (int8_t)constrain((int)(inDoc["ry"] | 0), -127, 127));
    }
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="gamepad_sent";
    sendJson(doc);
}

// ==================== ACCESS PIN ====================
// A four digit PIN is only 10,000 guesses, which a script clears in minutes at
// socket speed. The lockout is what turns it into a real lock, so every path
// that tests a PIN goes through pinCheck() - including the inline HTTP token,
// which would otherwise be a way to guess around handleAuth entirely.
//
// Serial is exempt. Physical access is already game over, and it has to stay
// usable as the way back in after locking yourself out.
// Index of this address's guard, or -1. (An index rather than a pointer: the
// Arduino build writes prototypes above the type, so the signature stays plain.)
static int pinGuardFor(uint32_t ip, bool create) {
    int oldest = 0;
    for (int i = 0; i < PIN_GUARDS; i++) {
        if (pinGuards[i].ip == ip && ip) return i;
        if (pinGuards[i].lastAt < pinGuards[oldest].lastAt) oldest = i;
    }
    if (!create) return -1;
    // A full table forgets the device it heard from longest ago - never one that
    // is locked out right now, or an attacker could flush their own lock.
    for (int i = 0; i < PIN_GUARDS; i++) if (!pinGuards[i].ip) { oldest = i; break; }
    PinGuard& o = pinGuards[oldest];
    if (o.ip && o.lockUntil && (int32_t)(millis() - o.lockUntil) < 0) {
        for (int i = 0; i < PIN_GUARDS; i++) {
            PinGuard& c = pinGuards[i];
            if (!c.lockUntil || (int32_t)(millis() - c.lockUntil) >= 0) { oldest = i; break; }
        }
    }
    pinGuards[oldest] = PinGuard{ ip, 0, 0, millis() };
    return oldest;
}

static bool peerOnAp() { return (uint32_t)pinPeer != 0 && clientIsAp(pinPeer); }

static bool lanLocked() {
    return !peerOnAp() && lanLockUntil != 0 && (int32_t)(millis() - lanLockUntil) < 0;
}

bool pinLocked() {
    if (lanLocked()) return true;
    int i = pinGuardFor((uint32_t)pinPeer, false);
    return i >= 0 && pinGuards[i].lockUntil != 0 && (int32_t)(millis() - pinGuards[i].lockUntil) < 0;
}

uint32_t pinLockRemaining() {
    uint32_t r = 0;
    if (lanLocked()) r = (lanLockUntil - millis()) / 1000 + 1;
    int i = pinGuardFor((uint32_t)pinPeer, false);
    if (i >= 0 && pinGuards[i].lockUntil && (int32_t)(millis() - pinGuards[i].lockUntil) < 0) {
        uint32_t own = (pinGuards[i].lockUntil - millis()) / 1000 + 1;
        if (own > r) r = own;
    }
    return r;
}

bool pinCheck(const char* candidate) {
    PinGuard* g = &pinGuards[pinGuardFor((uint32_t)pinPeer, true)];
    g->lastAt = millis();
    if (authToken == candidate) {
        g->fails = 0;
        g->lockUntil = 0;
        return true;
    }
    if (g->fails < 250) g->fails++;
    // one free retry, then 5s, 15s, 60s, 5min for every attempt after that
    static const uint32_t backoff[] = { 0, 0, 5000, 15000, 60000, 300000 };
    uint32_t wait = backoff[g->fails < 6 ? g->fails : 5];
    if (wait) g->lockUntil = millis() + wait;
    if (!peerOnAp()) {
        if (millis() - lanWindowStart > LAN_FAIL_WINDOW) { lanWindowStart = millis(); lanFails = 0; }
        if (++lanFails >= LAN_FAIL_BUDGET) {
            lanLockUntil = millis() + LAN_LOCK_MS;
            COM_SERIAL.println("[AUTH] too many wrong PINs from the home network - locked there for 10 min (AP and USB still work)");
        }
    }
    COM_SERIAL.printf("[AUTH] wrong PIN from %s (%u in a row, lock %lus)\n",
                      pinPeer.toString().c_str(), g->fails, (unsigned long)(wait / 1000));
    return false;
}

void handleAuth(const JsonDocument& inDoc) {
    const char* tk = inDoc["token"] | "";
    StaticJsonDocument<224> doc;
    if (authToken.length() == 0) {
        doc["status"]="ok"; doc["reply"]="auth_ok"; doc["message"]="No PIN configured";
        sendJson(doc); return;
    }
    if (cmdSource != SRC_SERIAL && pinLocked()) {
        doc["status"]="error"; doc["reply"]="auth_locked";
        doc["retry_in"]=(int)pinLockRemaining();
        doc["message"]="Too many wrong PINs";
        sendJson(doc); return;
    }
    bool ok = (cmdSource == SRC_SERIAL) ? (authToken == tk) : pinCheck(tk);
    if (ok) {
        if (cmdSource == SRC_WS && wsClientNum >= 0 && wsClientNum < WS_MAX_CLIENTS) {
            wsAuthed[wsClientNum] = true;
            // D-10: only a device right on the board's network counts as using it here.
            // A page opened by the board's .local name is (the name does not cross a
            // router); one opened by address may be routed in from another network,
            // and says so later with net_here if it can reach the name.
            if (wsFromLan[wsClientNum] && netHostIsName(inDoc["host"] | "")) { wsOnLink[wsClientNum] = true; netOwnerHere(false); }
        }
        doc["status"]="ok"; doc["reply"]="auth_ok";
    } else {
        doc["status"]="error"; doc["reply"]="auth_failed"; doc["message"]="Wrong PIN";
        if (pinLocked()) doc["retry_in"]=(int)pinLockRemaining();
    }
    sendJson(doc);
}

void handleSetAuth(const JsonDocument& inDoc) {
    String tk = String(inDoc["token"] | "");
    if (tk.length() > 0 && tk.length() < 4) {
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="PIN must be at least 4 characters (or empty to disable)";
        sendJson(d); return;
    }
    // Claiming the board. With no PIN yet, anyone who can reach it could set
    // one - including someone else on the home network - and that PIN would then
    // be theirs. So over WiFi the first PIN needs proof of ownership: the board's
    // own WiFi password, which only someone given it, or someone holding the
    // board (USB), can know. An open access point has no password to prove, so
    // its first PIN can only be set from that access point. USB needs nothing.
    if (cmdSource != SRC_SERIAL && authToken.length() == 0 && tk.length() > 0) {
        const char* given = inDoc["ap_password"] | "";
        bool ok = apPassword.length() ? (apPassword == given) : peerOnAp();
        if (!ok) {
            StaticJsonDocument<320> d;
            d["status"]="error"; d["reply"]="ap_password_required";
            d["message"] = apPassword.length()
                ? (given[0] ? "That is not this board's WiFi password."
                            : "Enter this board's WiFi password to set the first PIN.")
                : "This board's WiFi is open. Connect to it to set the first PIN.";
            sendJson(d); return;
        }
    }
    // The access PIN is what guards the vault unless a separate vault PIN was
    // set. Serial can call this without proving anything, so changing the PIN
    // has to destroy what it was guarding - otherwise anyone with the cable
    // could set a PIN of their own and then use it. Proving you knew the old
    // one keeps the vault: that is a user changing their PIN, not an attacker
    // taking it over.
    bool vaultGuardedByAccessPin = (vaultPinCode.length() == 0);
    bool provedOld = authToken.length() && (authToken == String(inDoc["old"] | ""));
    bool wipeVault = vaultGuardedByAccessPin && !provedOld && vaultCount() > 0;
    if (wipeVault) vaultWipeAll();
    // A paired computer's screen is guarded by the access PIN alone, so a PIN
    // set without proving the old one removes every pairing (companion.h).
    bool wipePairings = !provedOld && compPairedCount() > 0;
    if (wipePairings) compWipeAll();

    authToken = tk;
    preferences.begin("hid_cfg", false);
    preferences.putString("auth", authToken);
    preferences.end();

    // Existing sockets must re-authenticate against the new PIN.
    for (int i = 0; i < WS_MAX_CLIENTS; i++) wsAuthed[i] = (authToken.length() == 0);
    if (authToken.length() && cmdSource == SRC_WS && wsClientNum >= 0 && wsClientNum < WS_MAX_CLIENTS) {
        wsAuthed[wsClientNum] = true;
        if (wsFromLan[wsClientNum] && netHostIsName(inDoc["host"] | "")) { wsOnLink[wsClientNum] = true; netOwnerHere(false); }
    }
    if (wipeVault) COM_SERIAL.println("[AUTH] PIN replaced without the old one - vault erased");
    if (wipePairings) COM_SERIAL.println("[AUTH] PIN replaced without the old one - paired computers removed");

    StaticJsonDocument<224> doc;
    doc["status"]="ok"; doc["reply"]="auth_set"; doc["auth_set"]=(authToken.length() > 0);
    doc["vault_wiped"]=wipeVault;
    doc["pairings_wiped"]=wipePairings;
    sendJson(doc);
}

// The board's WiFi password, over the USB cable only. Holding the board is
// ownership; nothing that travels over WiFi ever carries this password.
void handleApPassword() {
    StaticJsonDocument<256> doc;
    if (cmdSource != SRC_SERIAL) {
        doc["status"]="error"; doc["reply"]="usb_only";
        doc["message"]="The WiFi password is only shown over the USB cable.";
        sendJson(doc); return;
    }
    doc["status"]="ok"; doc["reply"]="ap_password";
    doc["ssid"]=apSSID; doc["password"]=apPassword;
    doc["open"]=(apPassword.length() == 0); doc["generated"]=apPassGenerated;
    sendJson(doc);
}

void handleSetVerbose(const JsonDocument& inDoc) {
    verboseLog = inDoc["on"] | false;
    preferences.begin("hid_cfg", false);
    preferences.putBool("verbose", verboseLog);
    preferences.end();
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="verbose_set"; doc["verbose"]=verboseLog;
    sendJson(doc);
}

// ==================== MACROS (stored in NVS, 8 slots) ====================
// Macros, in NVS next to the WiFi settings, the PIN and the vault - which must
// always be able to save. So: 32 slots, 1000 characters each, 4000 in all, and
// a save that would leave the store with under NVS_RESERVE free entries (one
// page kept for NVS's own garbage collection, plus room for those) is refused.
// Measured on two boards in use: 630 entries, 257-278 used.
#define MACRO_SLOTS        32
#define MACRO_STEPS_MAX    1000
#define MACRO_NAME_MAX     40
#define MACRO_TOTAL_MAX    4000
#define NVS_RESERVE        160

// Entries a string of n bytes takes in NVS: one header, then 32-byte chunks.
static int nvsEntriesFor(size_t n) { return 1 + (int)((n + 1 + 31) / 32); }

// Room for `need` more entries while keeping the reserve.
static bool nvsHasRoomFor(int need) {
    nvs_stats_t st;
    if (nvs_get_stats(NULL, &st) != ESP_OK) return true;   // cannot tell: the write itself is checked
    return (int)st.free_entries - need >= NVS_RESERVE;
}

static void macroError(const char* msg) {
    StaticJsonDocument<224> d; d["status"]="error"; d["message"]=msg; sendJson(d);
}

static bool macroSlotKeys(int slot, char* nameKey, char* stepKey) {
    if (slot < 0 || slot >= MACRO_SLOTS) return false;
    snprintf(nameKey, 4, "n%d", slot);
    snprintf(stepKey, 4, "s%d", slot);
    return true;
}

void handleMacroSave(const JsonDocument& inDoc) {
    int slot = inDoc["slot"] | -1;
    char nk[4], sk[4];
    if (!macroSlotKeys(slot, nk, sk)) {
        macroError("slot must be 0-31"); return;
    }
    JsonArrayConst steps = inDoc["steps"].as<JsonArrayConst>();
    if (steps.isNull() || steps.size() == 0) {
        StaticJsonDocument<160> d; d["status"]="error"; d["message"]="steps[] is required"; sendJson(d); return;
    }
    String joined;
    for (JsonVariantConst v : steps) {
        if (joined.length()) joined += '\n';
        joined += v.as<const char*>();
    }
    if (joined.length() > MACRO_STEPS_MAX) { macroError("macro too long (max 1000 chars)"); return; }
    String name = inDoc["name"] | "macro";
    if (name.length() > MACRO_NAME_MAX) name = name.substring(0, MACRO_NAME_MAX);

    // What all the other macros already take, so the total stays bounded.
    preferences.begin("macros", false);
    size_t others = 0;
    for (int i = 0; i < MACRO_SLOTS; i++) {
        if (i == slot) continue;
        char n2[4], s2[4]; macroSlotKeys(i, n2, s2);
        others += preferences.getString(s2, "").length() + preferences.getString(n2, "").length();
    }
    size_t had = preferences.getString(sk, "").length() + preferences.getString(nk, "").length();
    if (others + joined.length() + name.length() > MACRO_TOTAL_MAX) {
        preferences.end();
        macroError("Macros are full (4000 characters in all) - delete one first"); return;
    }
    int need = nvsEntriesFor(joined.length()) + nvsEntriesFor(name.length()) - (had ? nvsEntriesFor(had) : 0);
    if (need > 0 && !nvsHasRoomFor(need)) {
        preferences.end();
        macroError("The board's storage is nearly full - delete a macro or a text shortcut first"); return;
    }
    bool ok = preferences.putString(nk, name) == name.length() || name.length() == 0;
    ok = ok && preferences.putString(sk, joined) == joined.length();
    preferences.end();
    if (!ok) { macroError("Could not save - the board's storage is full"); return; }

    StaticJsonDocument<192> doc;
    doc["status"]="ok"; doc["reply"]="macro_saved"; doc["slot"]=slot; doc["steps"]=(int)steps.size();
    sendJson(doc);
}

void handleMacroGet(const JsonDocument& inDoc) {
    int slot = inDoc["slot"] | -1;
    char nk[4], sk[4];
    if (!macroSlotKeys(slot, nk, sk)) {
        macroError("slot must be 0-31"); return;
    }
    preferences.begin("macros", true);
    String name = preferences.getString(nk, "");
    String body = preferences.getString(sk, "");
    preferences.end();

    DynamicJsonDocument doc(2560);
    doc["status"]="ok"; doc["reply"]="macro"; doc["slot"]=slot; doc["name"]=name;
    JsonArray arr = doc.createNestedArray("steps");
    int start = 0;
    while (start < (int)body.length()) {
        int nl = body.indexOf('\n', start);
        if (nl < 0) nl = body.length();
        arr.add(body.substring(start, nl));
        start = nl + 1;
    }
    sendJson(doc);
}

void handleMacroList() {
    preferences.begin("macros", true);
    StaticJsonDocument<768> doc;
    doc["status"]="ok"; doc["reply"]="macro_list";
    JsonArray arr = doc.createNestedArray("macros");
    for (int i = 0; i < MACRO_SLOTS; i++) {
        char nk[4], sk[4];
        macroSlotKeys(i, nk, sk);
        String name = preferences.getString(nk, "");
        if (name.length() == 0) continue;
        JsonObject o = arr.createNestedObject();
        o["slot"] = i;
        o["name"] = name;
    }
    preferences.end();
    sendJson(doc);
}

// Verbs: "key COMBO", "text literal", "delay ms", "click left|right|middle", in
// any case - a phone capitalises the first word ("Text ..."). A line with no verb
// is typed as it is. Seen live: such lines were skipped without a word, and a
// macro reported done having typed nothing.
static bool macroVerb(const String& ln, const char* verb) {
    size_t n = strlen(verb);
    return ln.length() > n && strncasecmp(ln.c_str(), verb, n) == 0;
}
// True when the line did all it says; a key or letter this computer's keyboard does not have is left out and counted.
static bool runMacroLine(const String& ln) {
    if      (macroVerb(ln, "key "))   return pressKeyCombo(ln.substring(4).c_str());
    else if (macroVerb(ln, "text "))  return typeString(ln.substring(5).c_str()) == 0;
    else if (macroVerb(ln, "delay ")) delay(constrain(ln.substring(6).toInt(), 0, 5000));
    else if (macroVerb(ln, "click ")) hidMouseButtons(mapMouseButton(ln.substring(6).c_str()), 2, 1);
    else                              return typeString(ln.c_str()) == 0;
    return true;
}

void handleMacroRun(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    int slot = inDoc["slot"] | -1;
    char nk[4], sk[4];
    if (!macroSlotKeys(slot, nk, sk)) {
        macroError("slot must be 0-31"); return;
    }
    preferences.begin("macros", true);
    String name = preferences.getString(nk, "");
    String body = preferences.getString(sk, "");
    preferences.end();
    if (body.length() == 0) {
        StaticJsonDocument<160> d; d["status"]="error"; d["message"]="slot is empty"; sendJson(d); return;
    }

    int executed = 0, start = 0, notAll = 0;
    while (start < (int)body.length()) {
        int nl = body.indexOf('\n', start);
        if (nl < 0) nl = body.length();
        String ln = body.substring(start, nl);
        ln.trim();
        if (ln.length()) { if (!runMacroLine(ln)) notAll++; executed++; delay(20); }
        start = nl + 1;
    }

    StaticJsonDocument<224> doc;
    doc["status"]="ok"; doc["reply"]="macro_done";
    doc["slot"]=slot; doc["name"]=name; doc["steps"]=executed;
    if (notAll) doc["incomplete"] = notAll;          // lines with something this computer's keyboard cannot type
    sendJson(doc);
}

// ==================== ACTIONS (for agents and scripts) ====================
// One name per thing a person does - "copy", "lock", "screenshot_area" - and the
// board presses the keys that do it on the computer it is plugged into. An agent
// (or a typed-decision model choosing from a list) sends a word, not a key combo
// it had to look up and get right per OS. {"cmd":"actions"} lists the names that
// work on this computer. Every row is also a row of the dashboard's shortcut
// table with the same label and the same keys - tests/static checks that, so the
// two never disagree. An empty column: that OS has no equivalent, and the action
// is refused there rather than faked.
// Columns: name, label (as in the dashboard), macOS, Windows, Linux (GNOME).
static const char* const ACTIONS[][5] = {
    {"copy",              "Copy",                     "GUI+C",           "CTRL+C",          "CTRL+C"},
    {"cut",               "Cut",                      "GUI+X",           "CTRL+X",          "CTRL+X"},
    {"paste",             "Paste",                    "GUI+V",           "CTRL+V",          "CTRL+V"},
    {"paste_plain",       "Paste without formatting", "GUI+ALT+SHIFT+V", "CTRL+SHIFT+V",    "CTRL+SHIFT+V"},
    {"undo",              "Undo",                     "GUI+Z",           "CTRL+Z",          "CTRL+Z"},
    {"redo",              "Redo",                     "GUI+SHIFT+Z",     "CTRL+Y",          "CTRL+SHIFT+Z"},
    {"select_all",        "Select all",               "GUI+A",           "CTRL+A",          "CTRL+A"},
    {"save",              "Save",                     "GUI+S",           "CTRL+S",          "CTRL+S"},
    {"save_as",           "Save as",                  "GUI+SHIFT+S",     "CTRL+SHIFT+S",    "CTRL+SHIFT+S"},
    {"new",               "New",                      "GUI+N",           "CTRL+N",          "CTRL+N"},
    {"open_file",         "Open",                     "GUI+O",           "CTRL+O",          "CTRL+O"},
    {"print",             "Print",                    "GUI+P",           "CTRL+P",          "CTRL+P"},
    {"find",              "Find",                     "GUI+F",           "CTRL+F",          "CTRL+F"},
    {"find_next",         "Find next",                "GUI+G",           "F3",              "CTRL+G"},
    {"find_previous",     "Find previous",            "GUI+SHIFT+G",     "SHIFT+F3",        "CTRL+SHIFT+G"},
    {"replace",           "Replace",                  "GUI+ALT+F",       "CTRL+H",          "CTRL+H"},
    {"close_window",      "Close window",             "GUI+W",           "CTRL+W",          "CTRL+W"},
    {"quit",              "Quit application",         "GUI+Q",           "ALT+F4",          "CTRL+Q"},
    {"preferences",       "Preferences",              "GUI+,",           "CTRL+,",          "CTRL+,"},
    {"bold",              "Bold",                     "GUI+B",           "CTRL+B",          "CTRL+B"},
    {"italic",            "Italic",                   "GUI+I",           "CTRL+I",          "CTRL+I"},
    {"underline",         "Underline",                "GUI+U",           "CTRL+U",          "CTRL+U"},
    {"word_left",         "Word left",                "ALT+LEFT",        "CTRL+LEFT",       "CTRL+LEFT"},
    {"word_right",        "Word right",               "ALT+RIGHT",       "CTRL+RIGHT",      "CTRL+RIGHT"},
    {"line_start",        "Start of line",            "GUI+LEFT",        "HOME",            "HOME"},
    {"line_end",          "End of line",              "GUI+RIGHT",       "END",             "END"},
    {"doc_start",         "Start of document",        "GUI+UP",          "CTRL+HOME",       "CTRL+HOME"},
    {"doc_end",           "End of document",          "GUI+DOWN",        "CTRL+END",        "CTRL+END"},
    {"select_word_left",  "Select word left",         "ALT+SHIFT+LEFT",  "CTRL+SHIFT+LEFT", "CTRL+SHIFT+LEFT"},
    {"select_word_right", "Select word right",        "ALT+SHIFT+RIGHT", "CTRL+SHIFT+RIGHT","CTRL+SHIFT+RIGHT"},
    {"select_to_line_start","Select to start of line","GUI+SHIFT+LEFT",  "SHIFT+HOME",      "SHIFT+HOME"},
    {"select_to_line_end","Select to end of line",    "GUI+SHIFT+RIGHT", "SHIFT+END",       "SHIFT+END"},
    {"delete_word_left",  "Delete word left",         "ALT+BACKSPACE",   "CTRL+BACKSPACE",  "CTRL+BACKSPACE"},
    {"delete_word_right", "Delete word right",        "ALT+DELETE",      "CTRL+DELETE",     "CTRL+DELETE"},
    {"page_up",           "Page up",                  "PAGEUP",          "PAGEUP",          "PAGEUP"},
    {"page_down",         "Page down",                "PAGEDOWN",        "PAGEDOWN",        "PAGEDOWN"},
    {"switch_app",        "Switch app",               "GUI+TAB",         "ALT+TAB",         "ALT+TAB"},
    {"switch_app_back",   "Switch app backwards",     "GUI+SHIFT+TAB",   "ALT+SHIFT+TAB",   "ALT+SHIFT+TAB"},
    {"overview",          "Mission Control / Task view","CTRL+UP",       "GUI+TAB",         "GUI"},
    {"show_desktop",      "Show desktop",             "F11",             "GUI+D",           "GUI+D"},
    {"minimise",          "Minimise window",          "GUI+M",           "GUI+DOWN",        "GUI+H"},
    {"maximise",          "Maximise / full screen",   "CTRL+GUI+F",      "GUI+UP",          "GUI+UP"},
    {"snap_left",         "Snap window left",         "",                "GUI+LEFT",        "GUI+LEFT"},
    {"snap_right",        "Snap window right",        "",                "GUI+RIGHT",       "GUI+RIGHT"},
    {"next_desktop",      "Next desktop",             "CTRL+RIGHT",      "CTRL+GUI+RIGHT",  "GUI+PAGEDOWN"},
    {"previous_desktop",  "Previous desktop",         "CTRL+LEFT",       "CTRL+GUI+LEFT",   "GUI+PAGEUP"},
    {"close_app_window",  "Close the active window",  "GUI+W",           "ALT+F4",          "ALT+F4"},
    {"lock",              "Lock the screen",          "CTRL+GUI+Q",      "GUI+L",           "GUI+L"},
    {"search",            "Search",                   "GUI+SPACE",       "GUI+S",           "GUI"},
    {"file_manager",      "File manager",             "",                "GUI+E",           "GUI+E"},
    {"settings",          "Settings",                 "",                "GUI+I",           ""},
    {"run_dialog",        "Run dialog",               "",                "GUI+R",           "ALT+F2"},
    {"task_manager",      "Force quit / Task Manager","GUI+ALT+ESC",     "CTRL+SHIFT+ESC",  ""},
    {"emoji",             "Emoji picker",             "CTRL+GUI+SPACE",  "GUI+.",           "CTRL+."},
    {"clipboard_history", "Clipboard history",        "",                "GUI+V",           ""},
    {"notifications",     "Notifications",            "",                "GUI+N",           "GUI+V"},
    {"context_menu",      "Context menu (no Menu key)","",               "SHIFT+F10",       "SHIFT+F10"},
    {"screenshot",        "Whole screen",             "GUI+SHIFT+3",     "GUI+PRINTSCREEN", "SHIFT+PRINTSCREEN"},
    {"screenshot_area",   "Selected area",            "GUI+SHIFT+4",     "GUI+SHIFT+S",     "PRINTSCREEN"},
    {"screenshot_window", "Active window",            "",                "ALT+PRINTSCREEN", "ALT+PRINTSCREEN"},
    {"new_tab",           "New tab",                  "GUI+T",           "CTRL+T",          "CTRL+T"},
    {"close_tab",         "Close tab",                "GUI+W",           "CTRL+W",          "CTRL+W"},
    {"reopen_tab",        "Reopen closed tab",        "GUI+SHIFT+T",     "CTRL+SHIFT+T",    "CTRL+SHIFT+T"},
    {"next_tab",          "Next tab",                 "CTRL+TAB",        "CTRL+TAB",        "CTRL+TAB"},
    {"previous_tab",      "Previous tab",             "CTRL+SHIFT+TAB",  "CTRL+SHIFT+TAB",  "CTRL+SHIFT+TAB"},
    {"address_bar",       "Address bar",              "GUI+L",           "CTRL+L",          "CTRL+L"},
    {"reload",            "Reload",                   "GUI+R",           "CTRL+R",          "CTRL+R"},
    {"back",              "Back",                     "GUI+LEFT",        "ALT+LEFT",        "ALT+LEFT"},
    {"forward",           "Forward",                  "GUI+RIGHT",       "ALT+RIGHT",       "ALT+RIGHT"},
    {"private_window",    "Private window",           "GUI+SHIFT+N",     "CTRL+SHIFT+N",    "CTRL+SHIFT+N"},
    {"zoom_in",           "Zoom in",                  "GUI+EQUALS",      "CTRL+EQUALS",     "CTRL+EQUALS"},
    {"zoom_out",          "Zoom out",                 "GUI+MINUS",       "CTRL+MINUS",      "CTRL+MINUS"},
    {"zoom_reset",        "Reset zoom",               "GUI+0",           "CTRL+0",          "CTRL+0"},
    {"full_screen",       "Full screen",              "CTRL+GUI+F",      "F11",             "F11"},
    {"history",           "History",                  "GUI+Y",           "CTRL+H",          "CTRL+H"},
    {"downloads",         "Downloads",                "GUI+SHIFT+J",     "CTRL+J",          "CTRL+J"},
    {"bookmark",          "Bookmark this page",       "GUI+D",           "CTRL+D",          "CTRL+D"},
    {"new_folder",        "New folder",               "GUI+SHIFT+N",     "CTRL+SHIFT+N",    "CTRL+SHIFT+N"},
    {"rename",            "Rename",                   "ENTER",           "F2",              "F2"},
    {"go_up",             "Go up a folder",           "GUI+UP",          "ALT+UP",          "ALT+UP"},
    {"trash",             "Move to trash",            "GUI+BACKSPACE",   "DELETE",          "DELETE"},
    {"properties",        "Get info / properties",    "GUI+I",           "ALT+ENTER",       "CTRL+I"},
};
static const int ACTION_COUNT = sizeof(ACTIONS) / sizeof(ACTIONS[0]);

static int actionIndex(const char* name) {
    for (int i = 0; i < ACTION_COUNT; i++) if (!strcmp(ACTIONS[i][0], name)) return i;
    return -1;
}
// The column for an OS; an unknown host gets the Windows keys, which is also
// what the rest of the firmware assumes before detection settles.
static int actionCol(HostOS os) { return os == OS_MAC ? 2 : os == OS_LINUX ? 4 : 3; }

static HostOS osFromDoc(const JsonDocument& inDoc) {
    const char* o = inDoc["os"] | "";
    if (!strcmp(o, "mac"))     return OS_MAC;
    if (!strcmp(o, "windows")) return OS_WINDOWS;
    if (!strcmp(o, "linux"))   return OS_LINUX;
    return hostOs();
}

// The one place an action becomes keys. Returns nullptr when the name is not an
// action, "" when it has no equivalent on this OS.
static const char* actionKeys(const char* name, HostOS os) {
    int i = actionIndex(name);
    return i < 0 ? nullptr : ACTIONS[i][actionCol(os)];
}

// Open an app the way a person would: the OS's own search launcher, the name,
// Enter. Windows Start and macOS Spotlight and GNOME's overview all take the name
// you see ("Calculator", "System Settings", "Text Editor"). The pauses let the
// launcher appear and find it; they are the slowest step, not the HID.
// False: this computer's keyboard cannot type the name now (Russian letters on the keys, say) - nothing is pressed.
static bool openApp(const char* app, HostOS os) {
    if (!km::can(kmNow, app)) return false;
    pressKeyCombo(os == OS_MAC ? "GUI+SPACE" : "GUI");
    delay(os == OS_MAC ? 500 : 700);
    typeString(app);
    delay(os == OS_WINDOWS ? 900 : 700);
    return pressKeyCombo("ENTER");
}

// Run an exact command or URL through the run box (Windows Win+R, GNOME Alt+F2).
// macOS has no run box, so it is refused there.
static bool runLine(const char* line, HostOS os) {
    if (os == OS_MAC || !km::can(kmNow, line)) return false;
    if (os == OS_LINUX) {
        pressKeyCombo("ALT+F2");
        delay(600);
        // A URL is not a command: GNOME's box runs commands, so hand it to xdg-open.
        if (strstr(line, "://")) typeString("xdg-open ");
        typeString(line);
    } else {
        pressKeyCombo("GUI+R");
        delay(500);
        typeString(line);
    }
    delay(150);
    pressKeyCombo("ENTER");
    return true;
}

static bool needHid() {
    if (hidReady) return true;
    StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d);
    return false;
}

void handleDo(const JsonDocument& inDoc) {
    if (!needHid()) return;
    const char* a = inDoc["a"] | (inDoc["action"] | "");
    HostOS os = osFromDoc(inDoc);
    const char* keys = actionKeys(a, os);
    StaticJsonDocument<256> d;
    if (!keys) {
        d["status"]="error"; d["reply"]="unknown_action";
        d["message"]="Not an action. {\"cmd\":\"actions\"} lists them.";
    } else if (!keys[0]) {
        d["status"]="error"; d["reply"]="no_equivalent";
        d["message"]="No equivalent on this computer's OS";
        d["os"]=hostOsName(os);
    } else {
        if (!pressKeyCombo(keys)) { kmNoKey(keys); return; }
        d["status"]="ok"; d["reply"]="done"; d["a"]=a; d["keys"]=keys; d["os"]=hostOsName(os);
    }
    sendJson(d);
}

// The names that work on this computer, as one space-separated string: about a
// kilobyte, and the cheapest form for a model to read or choose from. With
// "keys":true, name -> keys instead.
void handleActions(const JsonDocument& inDoc) {
    HostOS os = osFromDoc(inDoc);
    int col = actionCol(os);
    bool withKeys = inDoc["keys"] | false;
    DynamicJsonDocument d(withKeys ? 6144 : 2560);
    d["status"]="ok"; d["reply"]="actions"; d["os"]=hostOsName(os);
    if (withKeys) {
        JsonObject m = d.createNestedObject("a");
        for (int i = 0; i < ACTION_COUNT; i++) if (ACTIONS[i][col][0]) m[ACTIONS[i][0]] = ACTIONS[i][col];
    } else {
        String names;
        for (int i = 0; i < ACTION_COUNT; i++) {
            if (!ACTIONS[i][col][0]) continue;
            if (names.length()) names += ' ';
            names += ACTIONS[i][0];
        }
        d["a"] = names;
    }
    d["also"] = "open <app> | run <command or url> | type <text> | key <combo> | wait <ms> | click left|right|middle";
    sendJson(d);
}

void handleOpen(const JsonDocument& inDoc) {
    if (!needHid()) return;
    HostOS os = osFromDoc(inDoc);
    const char* app = inDoc["app"] | "";
    const char* run = inDoc["run"] | "";
    StaticJsonDocument<256> d;
    if (app[0]) {
        if (!openApp(app, os)) { kmCannotType(kmNow, false); return; }
        d["status"]="ok"; d["reply"]="opened"; d["via"]= os == OS_MAC ? "spotlight" : os == OS_LINUX ? "overview" : "start";
    } else if (run[0]) {
        if (os != OS_MAC && !km::can(kmNow, run)) { kmCannotType(kmNow, false); return; }
        if (runLine(run, os)) { d["status"]="ok"; d["reply"]="opened"; d["via"]="run"; }
        else { d["status"]="error"; d["reply"]="no_equivalent"; d["message"]="macOS has no run box - use app"; }
    } else {
        d["status"]="error"; d["message"]="Give app (a name, as in the OS's search) or run (a command or URL)";
    }
    d["os"]=hostOsName(os);
    sendJson(d);
}

// Several steps in one call, so an agent does not pay a round trip per key.
// "s" is an array of lines - an array, so text may hold any character.
//   do NAME | open APP | run LINE | type TEXT | key COMBO | wait MS | click BUTTON
// At most 32 steps and 10 s of waiting. It stops at the first step it cannot do
// and says which.
#define STEPS_MAX       32
#define STEPS_WAIT_MAX  10000
void handleSteps(const JsonDocument& inDoc) {
    if (!needHid()) return;
    JsonArrayConst s = inDoc["s"].as<JsonArrayConst>();
    HostOS os = osFromDoc(inDoc);
    StaticJsonDocument<320> d;
    if (s.isNull() || s.size() == 0 || s.size() > STEPS_MAX) {
        d["status"]="error"; d["message"]="s is an array of 1 to 32 steps"; sendJson(d); return;
    }
    static const char* const CANNOT = "the computer's keyboard cannot type these letters now";
    uint32_t waited = 0;
    int i = 0;
    for (JsonVariantConst v : s) {
        String ln = v.as<String>();
        int sp = ln.indexOf(' ');
        String verb = sp < 0 ? ln : ln.substring(0, sp);
        String arg  = sp < 0 ? String("") : ln.substring(sp + 1);
        const char* bad = nullptr;
        if (verb == "do") {
            const char* k = actionKeys(arg.c_str(), os);
            if (!k) bad = "unknown action"; else if (!k[0]) bad = "no equivalent on this OS";
            else if (!pressKeyCombo(k)) bad = "the computer's keyboard has no key for it";
        }
        else if (verb == "open")  { if (!arg.length()) bad = "open needs an app name"; else if (!openApp(arg.c_str(), os)) bad = CANNOT; }
        else if (verb == "run" && os != OS_MAC && !km::can(kmNow, arg.c_str())) bad = CANNOT;
        else if (verb == "run")   { if (!arg.length() || !runLine(arg.c_str(), os)) bad = "run needs a line, and not on macOS"; }
        else if (verb == "type")  { if (km::can(kmNow, arg.c_str())) typeString(arg.c_str()); else bad = CANNOT; }
        else if (verb == "key")   { if (!arg.length()) bad = "key needs a combo"; else if (!pressKeyCombo(arg.c_str())) bad = "the computer's keyboard has no key for it"; }
        else if (verb == "click") hidMouseButtons(mapMouseButton(arg.length() ? arg.c_str() : "left"), 2, 1);
        else if (verb == "wait") {
            uint32_t ms = (uint32_t)constrain(arg.toInt(), 0, 5000);
            if (waited + ms > STEPS_WAIT_MAX) bad = "more than 10 s of waiting";
            else { delay(ms); waited += ms; }
        }
        else bad = "unknown step";
        if (bad) {
            d["status"]="error"; d["reply"]="steps_stopped"; d["at"]=i; d["message"]=bad; d["done"]=i;
            sendJson(d); return;
        }
        i++;
        delay(20);
    }
    d["status"]="ok"; d["reply"]="steps_done"; d["done"]=i; d["os"]=hostOsName(os);
    sendJson(d);
}

// Terminal tasks for the phone (D-24): after openApp/runLine/typeString, which they use.
#include "term_task.h"

void handleMacroDelete(const JsonDocument& inDoc) {
    int slot = inDoc["slot"] | -1;
    char nk[4], sk[4];
    if (!macroSlotKeys(slot, nk, sk)) {
        macroError("slot must be 0-31"); return;
    }
    preferences.begin("macros", false);
    preferences.remove(nk);
    preferences.remove(sk);
    preferences.end();
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="macro_deleted"; doc["slot"]=slot;
    sendJson(doc);
}

// ==================== DASHBOARD LAYOUT (custom buttons / knobs) ====================
// Held on the board rather than in one browser's localStorage so the same custom
// controls appear on every phone or laptop that opens the dashboard.
#define UI_CONFIG_MAX 3000

void handleUiSave(const JsonDocument& inDoc) {
    const char* data = inDoc["data"] | "";
    size_t n = strlen(data);
    if (n > UI_CONFIG_MAX) {
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="layout too large"; d["max"]=UI_CONFIG_MAX;
        sendJson(d); return;
    }
    preferences.begin("hid_cfg", false);
    if (n == 0) preferences.remove("ui");
    else {
        size_t had = preferences.getString("ui", "").length();
        int need = nvsEntriesFor(n) - (had ? nvsEntriesFor(had) : 0);
        if (need > 0 && !nvsHasRoomFor(need)) {
            preferences.end();
            StaticJsonDocument<224> d; d["status"]="error";
            d["message"]="The board's storage is nearly full - delete a macro or a text shortcut first";
            sendJson(d); return;
        }
        if (preferences.putString("ui", data) != n) {
            preferences.end();
            StaticJsonDocument<192> d; d["status"]="error"; d["message"]="Could not save - the board's storage is full";
            sendJson(d); return;
        }
    }
    preferences.end();

    StaticJsonDocument<192> doc;
    doc["status"]="ok"; doc["reply"]="ui_saved"; doc["bytes"]=(int)n;
    sendJson(doc);
}

void handleUiGet() {
    preferences.begin("hid_cfg", true);
    String data = preferences.getString("ui", "");
    preferences.end();

    StaticJsonDocument<UI_CONFIG_MAX + 256> doc;
    doc["status"]="ok"; doc["reply"]="ui"; doc["data"]=data;
    sendJson(doc);
}

// ==================== DISCRETE KEY PRESS / RELEASE ====================
// `press` sends a whole combo and lets go. These hold a key down instead, so the
// on-screen keyboard can do real chords - hold Alt with one finger, strike Tab
// with another - the way a physical keyboard behaves.
uint8_t hidKeyFor(const char* name) {
    if (!name || !name[0]) return 0;
    String n(name);
    n.toUpperCase();
    uint8_t k = mapKeyName(n);
    if (k) return k;
    if (strlen(name) == 1) {
        char c = name[0];
        if (c >= 'A' && c <= 'Z') c += 32;   // HID wants the unshifted key
        return (uint8_t)c < 0x80 ? (uint8_t)c : 0;   // 0x80 and up is a raw key code to press(): 0xB0 is Enter
    }
    return 0;
}

void handleKeyDown(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    const char* key = inDoc["key"] | "";
    uint8_t k = hidKeyFor(key);
    if (!k) {
        StaticJsonDocument<192> d; d["status"]="error"; d["message"]="Unknown key"; d["key"]=key; sendJson(d); return;
    }
    usbWakeHost();
    if (!screenKey(key, true)) { kmNoKey(key); return; }
    if (verboseLog) COM_SERIAL.printf("[KEY] down %s\n", key);
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="key_down"; doc["key"]=key;
    sendJson(doc);
}

void handleKeyUp(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<128> d; d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    const char* key = inDoc["key"] | "";
    uint8_t k = hidKeyFor(key);
    if (!k) {
        StaticJsonDocument<192> d; d["status"]="error"; d["message"]="Unknown key"; d["key"]=key; sendJson(d); return;
    }
    screenKey(key, false);
    if (verboseLog) COM_SERIAL.printf("[KEY] up %s\n", key);
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="key_up"; doc["key"]=key;
    sendJson(doc);
}

// Safety net: a dashboard that reloads mid-chord would otherwise leave a
// modifier stuck down on the host.
void handleKeyReleaseAll() {
    Keyboard.releaseAll();
    StaticJsonDocument<128> doc;
    doc["status"]="ok"; doc["reply"]="key_release_all";
    sendJson(doc);
}

// ==================== PASSWORD VAULT ====================
// Secrets the user asks the board to remember and type for them - a login
// password, a card PIN, a door code. The point is that it is typed by a device
// rather than by the user, so it is never on a keyboard somebody could be
// watching and never in a clipboard.
//
// Every rule here exists to stop one thing: a secret leaving the board without
// the PIN being presented for that specific act. See SECURITY.md.
//
//  - Nothing is stored until an access PIN exists. Without one, a stored secret
//    is a secret anybody in radio range can use.
//  - Getting a secret OUT - reading it back or typing it - needs the PIN in that
//    request, every time. There is no session that keeps the vault open, so
//    "type this into the focused window" asks again each time; that keystroke is
//    indistinguishable from the secret itself.
//  - Putting one IN, renaming it or deleting it does not, because none of those
//    discloses anything. Asking for a PIN to save a password nobody can read
//    back buys nothing and costs the user every time. Tampering is the accepted
//    price; disclosure is not.
//  - The gate is checked on EVERY transport, USB serial included. This is the
//    one exception to serial being ungated: serial is open so the board can be
//    recovered, not so it can be read. It is rate limited on serial too, because
//    an ungated 4 digit guess loop over a cable is no guess loop at all.
//  - Wiping is deliberately NOT gated. Destroying a secret discloses nothing and
//    it is the way back if the vault PIN is forgotten.
//
// The slot counts and the vault's own PIN are declared with the other auth
// globals near the top, because set_auth and storage_info need them.
static String vaultKey(char kind, int slot) { return String(kind) + String(slot); }

const char* vaultKindName(uint8_t k) { return k == VK_PIN ? "pin" : "password"; }

bool vaultLocked() {
    return vaultLockUntil != 0 && (int32_t)(millis() - vaultLockUntil) < 0;
}
uint32_t vaultLockRemaining() {
    return vaultLocked() ? ((vaultLockUntil - millis()) / 1000) + 1 : 0;
}

// Which PIN opens the vault right now. The separate one when it exists, the
// access PIN otherwise, and "" when neither is set - in which case the vault
// refuses to hold anything at all.
const String& vaultGateCode() { return vaultPinCode.length() ? vaultPinCode : authToken; }

// Same escalating backoff as the access PIN, on its own counter so guessing at
// the vault cannot lock a user out of the dashboard and vice versa.
bool vaultPinCheck(const String& candidate) {
    if (vaultGateCode().length() && vaultGateCode() == candidate) {
        vaultFails = 0;
        vaultLockUntil = 0;
        return true;
    }
    if (vaultFails < 250) vaultFails++;
    static const uint32_t backoff[] = { 0, 0, 5000, 15000, 60000, 300000 };
    uint32_t wait = backoff[vaultFails < 6 ? vaultFails : 5];
    if (wait) vaultLockUntil = millis() + wait;
    COM_SERIAL.printf("[VAULT] wrong PIN (%u consecutive, lock %lus)\n",
                      vaultFails, (unsigned long)(wait / 1000));
    return false;
}

// One door for every vault command that touches a secret. Replies with the
// reason and returns false when it is shut, so each handler is two lines.
bool vaultOpen(const JsonDocument& inDoc) {
    StaticJsonDocument<256> d;
    if (vaultGateCode().length() == 0) {
        d["status"]="error"; d["reply"]="vault_locked";
        d["message"]="Set an access PIN first. Without one the vault would guard nothing.";
        sendJson(d); return false;
    }
    if (vaultLocked()) {
        d["status"]="error"; d["reply"]="vault_locked";
        d["retry_in"]=(int)vaultLockRemaining();
        d["message"]="Too many wrong PINs";
        sendJson(d); return false;
    }
    if (!vaultPinCheck(String(inDoc["pin"] | ""))) {
        d["status"]="error"; d["reply"]="vault_denied";
        d["message"]="PIN required";
        if (vaultLocked()) d["retry_in"]=(int)vaultLockRemaining();
        sendJson(d); return false;
    }
    return true;
}

int vaultCount() {
    int n = 0;
    preferences.begin("vault", true);
    for (int i = 0; i < VAULT_SLOTS; i++) {
        if (preferences.getString(vaultKey('l', i).c_str(), "").length()) n++;
    }
    preferences.end();
    return n;
}

// Used by set_auth: the access PIN is what guards the vault unless a separate
// one was set, so changing it without proving you knew it has to destroy what
// it was guarding. Otherwise ungated serial set_auth would be a way in.
void vaultWipeAll() {
    preferences.begin("vault", false);
    preferences.clear();
    preferences.end();
    vaultPinCode = "";
    vaultFails = 0;
    vaultLockUntil = 0;
}

void handleVaultList() {
    DynamicJsonDocument doc(2048);
    doc["status"]="ok"; doc["reply"]="vault_list";
    JsonArray a = doc.createNestedArray("entries");
    preferences.begin("vault", true);
    for (int i = 0; i < VAULT_SLOTS; i++) {
        String label = preferences.getString(vaultKey('l', i).c_str(), "");
        if (label.length() == 0) continue;
        JsonObject o = a.createNestedObject();
        o["slot"]  = i;
        o["label"] = label;                // purpose and kind only - never the secret,
        o["type"]  = vaultKindName(preferences.getUChar(vaultKey('t', i).c_str(), VK_PASSWORD));
    }                                      // and not the length either
    preferences.end();
    doc["slots"]        = VAULT_SLOTS;
    doc["auth_set"]     = authToken.length() > 0;
    doc["vault_pin_set"]= vaultPinCode.length() > 0;
    doc["locked"]       = vaultLocked();
    if (vaultLocked()) doc["retry_in"] = (int)vaultLockRemaining();
    sendJson(doc);
}

void handleVaultSave(const JsonDocument& inDoc) {
    if (authToken.length() == 0) {
        StaticJsonDocument<288> d;
        d["status"]="error"; d["reply"]="vault_locked";
        d["message"]="Set an access PIN first. Without one, anybody in radio range could have these typed out.";
        sendJson(d); return;
    }

    String label = String(inDoc["label"] | "");
    label.trim();
    if (label.length() > VAULT_LABEL_MAX) label = label.substring(0, VAULT_LABEL_MAX);
    String secret = String(inDoc["secret"] | "");
    if (secret.length() > VAULT_SECRET_MAX) secret = secret.substring(0, VAULT_SECRET_MAX);

    int slot = inDoc["slot"] | -1;
    preferences.begin("vault", false);
    bool occupied = (slot >= 0 && slot < VAULT_SLOTS)
                    && preferences.getString(vaultKey('l', slot).c_str(), "").length() > 0;
    // Editing must not need the secret retyped, because the dashboard is never
    // given it to put back in the field. An empty secret keeps the stored one.
    if (label.length() == 0 || (secret.length() == 0 && !occupied)) {
        preferences.end();
        StaticJsonDocument<224> d;
        d["status"]="error"; d["message"]="label and secret are both required";
        sendJson(d); return;
    }
    if (slot < 0 || slot >= VAULT_SLOTS) {
        for (int i = 0; i < VAULT_SLOTS; i++) {
            if (preferences.getString(vaultKey('l', i).c_str(), "").length() == 0) { slot = i; break; }
        }
    }
    if (slot < 0 || slot >= VAULT_SLOTS) {
        preferences.end();
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="All vault slots are in use";
        sendJson(d); return;
    }
    String kindReq = String(inDoc["type"] | "");
    kindReq.toLowerCase();
    uint8_t kind = occupied ? preferences.getUChar(vaultKey('t', slot).c_str(), VK_PASSWORD) : VK_PASSWORD;
    if (kindReq == "pin")           kind = VK_PIN;
    else if (kindReq == "password") kind = VK_PASSWORD;
    // A PIN that is not digits is a password wearing the wrong label, and the
    // dashboard shows a number pad for it. Refuse rather than silently store it.
    if (kind == VK_PIN && secret.length()) {
        for (size_t i = 0; i < secret.length(); i++) {
            if (!isdigit((unsigned char)secret[i])) {
                preferences.end();
                StaticJsonDocument<224> d;
                d["status"]="error"; d["message"]="A PIN can only contain digits";
                sendJson(d); return;
            }
        }
    }

    preferences.putString(vaultKey('l', slot).c_str(), label);
    if (secret.length()) preferences.putString(vaultKey('s', slot).c_str(), secret);
    preferences.putUChar(vaultKey('t', slot).c_str(), kind);
    preferences.end();
    // Label and kind only. The secret and its length are never written to a log.
    COM_SERIAL.printf("[VAULT] saved slot %d (%s, %s)\n", slot, label.c_str(), vaultKindName(kind));

    StaticJsonDocument<256> doc;
    doc["status"]="ok"; doc["reply"]="vault_saved"; doc["slot"]=slot;
    doc["label"]=label; doc["type"]=vaultKindName(kind);
    sendJson(doc);
}

// The one command that hands a secret back, and the reason the gate above exists.
void handleVaultGet(const JsonDocument& inDoc) {
    if (!vaultOpen(inDoc)) return;
    int slot = inDoc["slot"] | -1;
    if (slot < 0 || slot >= VAULT_SLOTS) {
        StaticJsonDocument<160> d;
        d["status"]="error"; d["message"]="Invalid slot"; sendJson(d); return;
    }
    preferences.begin("vault", true);
    String label  = preferences.getString(vaultKey('l', slot).c_str(), "");
    String secret = preferences.getString(vaultKey('s', slot).c_str(), "");
    uint8_t kind  = preferences.getUChar(vaultKey('t', slot).c_str(), VK_PASSWORD);
    preferences.end();
    if (label.length() == 0) {
        StaticJsonDocument<160> d;
        d["status"]="error"; d["message"]="Empty slot"; sendJson(d); return;
    }
    COM_SERIAL.printf("[VAULT] revealed slot %d (%s)\n", slot, label.c_str());
    StaticJsonDocument<384> doc;
    doc["status"]="ok"; doc["reply"]="vault_secret"; doc["slot"]=slot;
    doc["label"]=label; doc["type"]=vaultKindName(kind);
    doc["secret"]=secret;
    sendJson(doc);
}

// Types a stored secret into whatever the host has focused. The PIN is demanded
// here exactly as it is for a reveal: the keystrokes ARE the secret, and the
// board cannot see where they are going.
void handleVaultType(const JsonDocument& inDoc) {
    if (!hidReady) {
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="USB HID not initialized"; sendJson(d); return;
    }
    if (!vaultOpen(inDoc)) return;
    int slot = inDoc["slot"] | -1;
    if (slot < 0 || slot >= VAULT_SLOTS) {
        StaticJsonDocument<160> d;
        d["status"]="error"; d["message"]="Invalid slot"; sendJson(d); return;
    }
    preferences.begin("vault", true);
    String label  = preferences.getString(vaultKey('l', slot).c_str(), "");
    String secret = preferences.getString(vaultKey('s', slot).c_str(), "");
    preferences.end();
    if (label.length() == 0 || secret.length() == 0) {
        StaticJsonDocument<160> d;
        d["status"]="error"; d["message"]="Empty slot"; sendJson(d); return;
    }
    const km::Map* how = kmForSecret();              // US unless a person saw this computer's layout come out right
    if (!km::can(how, secret.c_str())) { kmCannotType(how, true); return; }
    { KmUse as(how); typeString(secret.c_str()); }
    if (inDoc["enter"] | false) {
        delay(POST_TYPE_DELAY);
        Keyboard.press(KEY_RETURN);
        delay(50);
        Keyboard.releaseAll();
    }
    COM_SERIAL.printf("[VAULT] typed slot %d (%s)\n", slot, label.c_str());
    StaticJsonDocument<224> doc;
    doc["status"]="ok"; doc["reply"]="vault_typed"; doc["slot"]=slot; doc["label"]=label;
    sendJson(doc);
}

void handleVaultDelete(const JsonDocument& inDoc) {
    int slot = inDoc["slot"] | -1;
    if (slot < 0 || slot >= VAULT_SLOTS) {
        StaticJsonDocument<160> d;
        d["status"]="error"; d["message"]="Invalid slot"; sendJson(d); return;
    }
    preferences.begin("vault", false);
    preferences.remove(vaultKey('l', slot).c_str());
    preferences.remove(vaultKey('s', slot).c_str());
    preferences.remove(vaultKey('t', slot).c_str());
    preferences.end();
    COM_SERIAL.printf("[VAULT] deleted slot %d\n", slot);
    StaticJsonDocument<192> doc;
    doc["status"]="ok"; doc["reply"]="vault_deleted"; doc["slot"]=slot;
    sendJson(doc);
}

// Ungated on purpose: it only destroys. It is also the only way back when the
// vault PIN has been forgotten, which is the same bargain a browser profile
// makes - lose the password, lose what it protected.
void handleVaultWipe() {
    int had = vaultCount();
    vaultWipeAll();
    COM_SERIAL.printf("[VAULT] wiped (%d entries destroyed)\n", had);
    StaticJsonDocument<224> doc;
    doc["status"]="ok"; doc["reply"]="vault_wiped"; doc["destroyed"]=had;
    sendJson(doc);
}

// Sets, changes or resets the vault's own PIN.
//
// Two ways in, and the difference is the whole point. Knowing the current vault
// PIN changes it and keeps everything. Not knowing it, and falling back to the
// access PIN, is a *reset* - and a reset erases the vault. Otherwise anyone
// holding the access PIN could simply overwrite the vault PIN and read
// everything, which would make the separate PIN decorative.
void handleVaultPin(const JsonDocument& inDoc) {
    StaticJsonDocument<288> d;
    if (authToken.length() == 0) {
        d["status"]="error"; d["reply"]="vault_locked";
        d["message"]="Set an access PIN first.";
        sendJson(d); return;
    }
    if (vaultLocked()) {
        d["status"]="error"; d["reply"]="vault_locked";
        d["retry_in"]=(int)vaultLockRemaining();
        d["message"]="Too many wrong PINs";
        sendJson(d); return;
    }
    String next = String(inDoc["new_pin"] | "");
    bool digitsOnly = true;
    for (size_t i = 0; i < next.length(); i++) {
        if (!isdigit((unsigned char)next[i])) { digitsOnly = false; break; }
    }
    if (next.length() && (next.length() != 4 || !digitsOnly)) {
        d["status"]="error";
        d["message"]="The vault PIN is four digits (or empty to go back to the access PIN)";
        sendJson(d); return;
    }

    String byVault  = String(inDoc["pin"] | "");       // the current vault PIN
    String byAccess = String(inDoc["access"] | "");    // the access PIN, for a reset
    bool haveVaultPin = vaultPinCode.length() > 0;
    bool knowsVault   = haveVaultPin && byVault.length() && byVault == vaultPinCode;
    bool knowsAccess  = byAccess.length() && byAccess == authToken;

    if (!knowsVault && !knowsAccess) {
        // One counter for both, so guessing at either is throttled the same way.
        vaultPinCheck(byVault.length() ? byVault : byAccess);
        d["status"]="error"; d["reply"]="vault_denied";
        d["message"] = haveVaultPin ? "Wrong PIN" : "Wrong access PIN";
        if (vaultLocked()) d["retry_in"]=(int)vaultLockRemaining();
        sendJson(d); return;
    }
    vaultFails = 0;
    vaultLockUntil = 0;

    // Reset rather than change: the vault PIN is being replaced by someone who
    // could not produce it, so what it was guarding does not survive.
    bool wipe = haveVaultPin && !knowsVault;
    if (wipe) {
        int had = vaultCount();
        vaultWipeAll();
        COM_SERIAL.printf("[VAULT] PIN reset with the access PIN - %d entries destroyed\n", had);
    }

    vaultPinCode = next;
    preferences.begin("vault", false);
    if (next.length()) preferences.putString("pin", next);
    else               preferences.remove("pin");
    preferences.end();
    COM_SERIAL.printf("[VAULT] vault PIN %s\n", next.length() ? "set" : "cleared (access PIN now guards it)");

    StaticJsonDocument<224> doc;
    doc["status"]="ok"; doc["reply"]="vault_pin_set";
    doc["vault_pin_set"]=(vaultPinCode.length() > 0);
    doc["vault_wiped"]=wipe;
    sendJson(doc);
}

// ==================== SAVED PC PASSWORDS ====================
// A slot holds a name, a password and which OS that computer is. The password
// can be written and it can be used, but there is deliberately no command that
// reads one back - not over WiFi, not over serial.
//
// The OS is stored per slot because unlocking is not the same on both: a Mac
// login window is woken with a jiggle and a Shift, a PC with Esc, and Esc on a
// Mac collapses the password field. Detection describes the computer the board
// is plugged into *now*, which is not necessarily the one a saved password
// belongs to - a board carried to a second machine would otherwise type a Mac
// wake into a Windows login screen. OS_UNKNOWN means "follow the attached
// computer", which is what a slot saved before this existed does.
//
// NVS is not encrypted. Anyone holding this board can dump its flash and read
// these, and anyone in radio range could unlock the PC with a single request.
// The access PIN is what closes the second hole, so saving is refused until one
// is set. That is a real control, not a formality.
static String pcKey(char kind, int slot) { return String(kind) + String(slot); }

// The OS saved against a slot, or OS_UNKNOWN for "whatever is attached".
HostOS pcOs(int slot) {
    if (slot < 0 || slot >= PC_SLOTS) return OS_UNKNOWN;
    preferences.begin("pcprof", true);
    uint8_t v = preferences.getUChar(pcKey('o', slot).c_str(), OS_UNKNOWN);
    preferences.end();
    return (v > OS_LINUX) ? OS_UNKNOWN : (HostOS)v;
}

void handlePcSave(const JsonDocument& inDoc) {
    if (authToken.length() == 0) {
        StaticJsonDocument<288> d;
        d["status"]="error";
        d["message"]="Set an access PIN first. Without one, anybody in radio range could unlock this PC with a saved password.";
        sendJson(d); return;
    }
    String name = String(inDoc["name"] | "");
    String pw   = String(inDoc["password"] | "");
    name.trim();
    int slot = inDoc["slot"] | -1;
    const char* keys = inDoc["keys"] | "";
    if (!strcmp(keys, "here") && !kmForSecret()) {
        StaticJsonDocument<224> d;
        d["status"]="error"; d["reply"]="layout_not_tested";
        d["message"]="Test this computer's keyboard layout first (Settings), so the password is not typed wrong";
        sendJson(d); return;
    }

    preferences.begin("pcprof", false);
    bool occupied = (slot >= 0 && slot < PC_SLOTS)
                    && preferences.getString(pcKey('n', slot).c_str(), "").length() > 0;
    // Editing an existing slot must not force the password to be typed again -
    // the dashboard cannot show it, so asking for it would mean losing it to a
    // rename. An empty password on an occupied slot keeps the stored one.
    if (name.length() == 0 || (pw.length() == 0 && !occupied)) {
        preferences.end();
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="name and password are both required";
        sendJson(d); return;
    }
    if (slot < 0 || slot >= PC_SLOTS) {
        for (int i = 0; i < PC_SLOTS; i++) {
            if (preferences.getString(pcKey('n', i).c_str(), "").length() == 0) { slot = i; break; }
        }
    }
    if (slot < 0 || slot >= PC_SLOTS) {
        preferences.end();
        StaticJsonDocument<192> d;
        d["status"]="error"; d["message"]="All slots are in use";
        sendJson(d); return;
    }
    // Unspecified means "the computer this was saved from", which is the answer
    // the user would have given anyway. "auto" is the explicit opt out.
    String osReq = String(inDoc["os"] | "");
    osReq.toLowerCase();
    HostOS os;
    if      (osReq == "mac")     os = OS_MAC;
    else if (osReq == "windows") os = OS_WINDOWS;
    else if (osReq == "linux")   os = OS_LINUX;
    else if (osReq == "auto")    os = OS_UNKNOWN;
    else if (occupied)           os = (HostOS)preferences.getUChar(pcKey('o', slot).c_str(), OS_UNKNOWN);
    else                         os = hostOs();

    preferences.putString(pcKey('n', slot).c_str(), name);
    if (pw.length()) preferences.putString(pcKey('p', slot).c_str(), pw);
    preferences.putUChar(pcKey('o', slot).c_str(), (uint8_t)os);
    // The sign-in screen's layout: "here" keeps the one in use now, "us" is as before; left out keeps what was saved.
    if (!strcmp(keys, "here")) {
        preferences.putBytes(pcKey('m', slot).c_str(), kmForSecret()->text, sizeof(kmPc.text));
        preferences.putString(pcKey('y', slot).c_str(), kmName());
    } else if (!strcmp(keys, "us") || !occupied) {
        for (char c : {'m', 'y'}) if (preferences.isKey(pcKey(c, slot).c_str())) preferences.remove(pcKey(c, slot).c_str());
    }
    const String keysName = preferences.getString(pcKey('y', slot).c_str(), "US");
    preferences.end();
    COM_SERIAL.printf("[PC] saved profile %d (%s) os=%s, password %s\n",
                      slot, name.c_str(), hostOsName(os), pw.length() ? "updated" : "unchanged");
    StaticJsonDocument<256> doc;
    doc["status"]="ok"; doc["reply"]="pc_saved"; doc["slot"]=slot; doc["name"]=name;
    doc["os"] = hostOsName(os);
    doc["keys"] = keysName;
    sendJson(doc);
}

void handlePcList() {
    StaticJsonDocument<1536> doc;
    doc["status"]="ok"; doc["reply"]="pc_list";
    JsonArray a = doc.createNestedArray("profiles");
    preferences.begin("pcprof", true);
    for (int i = 0; i < PC_SLOTS; i++) {
        String n = preferences.getString(pcKey('n', i).c_str(), "");
        if (n.length() == 0) continue;
        JsonObject o = a.createNestedObject();
        o["slot"] = i;
        o["name"] = n;                 // names only - never the password
        uint8_t v = preferences.getUChar(pcKey('o', i).c_str(), OS_UNKNOWN);
        o["os"] = hostOsName(v > OS_LINUX ? OS_UNKNOWN : (HostOS)v);
        o["keys"] = preferences.isKey(pcKey('y', i).c_str()) ? preferences.getString(pcKey('y', i).c_str(), "US") : String("US");
    }
    preferences.end();
    doc["auth_set"] = authToken.length() > 0;
    doc["slots"] = PC_SLOTS;
    sendJson(doc);
}

void handlePcDelete(const JsonDocument& inDoc) {
    int slot = inDoc["slot"] | -1;
    if (slot < 0 || slot >= PC_SLOTS) {
        StaticJsonDocument<160> d;
        d["status"]="error"; d["message"]="Invalid slot";
        sendJson(d); return;
    }
    preferences.begin("pcprof", false);
    preferences.remove(pcKey('n', slot).c_str());
    preferences.remove(pcKey('p', slot).c_str());
    preferences.remove(pcKey('o', slot).c_str());
    for (char c : {'m', 'y'}) if (preferences.isKey(pcKey(c, slot).c_str())) preferences.remove(pcKey(c, slot).c_str());
    preferences.end();
    COM_SERIAL.printf("[PC] deleted profile %d\n", slot);
    StaticJsonDocument<160> doc;
    doc["status"]="ok"; doc["reply"]="pc_deleted"; doc["slot"]=slot;
    sendJson(doc);
}

String pcPassword(int slot) {
    if (slot < 0 || slot >= PC_SLOTS) return String("");
    preferences.begin("pcprof", true);
    String pw = preferences.getString(pcKey('p', slot).c_str(), "");
    preferences.end();
    return pw;
}
