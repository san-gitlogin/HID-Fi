// Host bench for everything in the firmware that presses keys (docs/TEST_PLAN_KEYBOARD.md, the map).
//
// tests/unit/test_keys.py slices the sketch's own handlers out of hid_fi.ino into gen_keys.inc and compiles them here
// against the installed ESP32 core's USBHIDKeyboard and the installed ArduinoJson. Only the hardware is a stand-in:
// time is a counter that delay() moves, storage is a map, USB reports are recorded.
//
//   keys_bench run <commands.jsonl>   each line is a command as a phone sends it (plus "_os", "_layout", "_caps");
//                                     prints one JSON line: the reply, and every report with its time
#include <cstdarg>      // va_start: macOS brings it along, Linux does not
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <strings.h>

#define PROGMEM
#define SHIFT           0x80
#define ALT_GR          0x40
#define ISO_KEY         0x64
#define ISO_REPLACEMENT 0x32
#define HID_KEY_SHIFT_LEFT 0xE1

// ---- just enough of Arduino -----------------------------------------------------------------------------
class String {
public:
    std::string s;
    String() {}
    String(const char* c) : s(c ? c : "") {}
    String(const std::string& c) : s(c) {}
    explicit String(char c) : s(1, c) {}
    explicit String(int v) : s(std::to_string(v)) {}
    explicit String(unsigned v) : s(std::to_string(v)) {}
    size_t length() const { return s.size(); }
    const char* c_str() const { return s.c_str(); }
    char charAt(size_t i) const { return i < s.size() ? s[i] : 0; }
    char operator[](size_t i) const { return charAt(i); }
    int indexOf(char c, int from = 0) const { auto p = s.find(c, from); return p == std::string::npos ? -1 : (int)p; }
    String substring(int a) const { return a >= (int)s.size() ? String() : String(s.substr(a)); }
    String substring(int a, int b) const { return a >= (int)s.size() || b <= a ? String() : String(s.substr(a, b - a)); }
    void toUpperCase() { for (auto& c : s) if (c >= 'a' && c <= 'z') c -= 32; }
    void toLowerCase() { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; }
    void trim() { auto w = [](char c) { return isspace((unsigned char)c); };
        while (!s.empty() && w(s.back())) s.pop_back();
        size_t i = 0; while (i < s.size() && w(s[i])) i++; s.erase(0, i); }
    long toInt() const { return atol(s.c_str()); }
    bool startsWith(const char* p) const { return s.rfind(p, 0) == 0; }
    bool operator==(const char* o) const { return s == o; }
    bool operator==(const String& o) const { return s == o.s; }
    String& operator+=(const String& o) { s += o.s; return *this; }
    String& operator+=(char c) { s += c; return *this; }
    friend String operator+(const String& a, const String& b) { return String(a.s + b.s); }
    // what ArduinoJson writes into and reads from
    size_t write(uint8_t c) { s += (char)c; return 1; }
    size_t write(const uint8_t* b, size_t n) { s.append((const char*)b, n); return n; }
};
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 0
#define ARDUINOJSON_ENABLE_ARDUINO_STREAM 0
#define ARDUINOJSON_ENABLE_ARDUINO_PRINT 0
#define ARDUINOJSON_ENABLE_PROGMEM 0
#include <ArduinoJson.h>
namespace ArduinoJson {
template <> struct Converter<String> {
    static void toJson(const String& v, JsonVariant d) { d.set(v.s); }
    static String fromJson(JsonVariantConst v) { return String(v.is<const char*>() ? v.as<const char*>() : ""); }
    static bool checkJson(JsonVariantConst v) { return v.is<const char*>(); }
};
}

#include "gen_keycodes.inc"      // KEY_* from the installed core
#include "gen_layout.inc"

static uint32_t nowMs = 0;
static uint32_t millis() { return nowMs; }
static void delay(uint32_t ms) { nowMs += ms; }
static void delayMicroseconds(uint32_t) { static int n = 0; if (++n % 20 == 0) nowMs++; }
static uint32_t esp_random() { return 7; }
#define constrain(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))

typedef struct { uint8_t modifiers; uint8_t reserved; uint8_t keys[6]; } KeyReport;
static std::string trace;
static uint32_t t0 = 0;
static void note(const char* f, ...) {
    char b[160]; int n = snprintf(b, sizeof b, "%s%u ", trace.empty() ? "" : " | ", nowMs - t0);
    va_list a; va_start(a, f); vsnprintf(b + n, sizeof b - n, f, a); va_end(a); trace += b;
}
class Kbd {
public:
    KeyReport _keyReport{}; const uint8_t* _asciimap = KeyboardLayout_en_US; bool shiftKeyReports = false;
    void sendReport(KeyReport* k) {
        std::string s; char b[8]; snprintf(b, 8, "%02x:", k->modifiers); s = b;
        for (int i = 0; i < 6; i++) if (k->keys[i]) { snprintf(b, 8, " %02x", k->keys[i]); s += b; }
        note("%s", s.c_str());
    }
    size_t pressRaw(uint8_t k); size_t releaseRaw(uint8_t k);
    size_t press(uint8_t k); size_t release(uint8_t k); void releaseAll(void);
};
#include "gen_core.inc"
static struct { void println(const char*) {} void printf(const char*, ...) {} } COM_SERIAL;
class Preferences {                                  // one map for all of NVS
public:
    static std::map<std::string, std::string>& all() { static std::map<std::string, std::string> m; return m; }
    std::string ns;
    std::string k(const char* n) { return ns + "/" + n; }
    bool begin(const char* n, bool = false) { ns = n; return true; }
    void end() {}
    bool isKey(const char* n) { return all().count(k(n)); }
    bool remove(const char* n) { return all().erase(k(n)); }
    String getString(const char* n, const char* d = "") { return isKey(n) ? String(all()[k(n)]) : String(d); }
    size_t putString(const char* n, const String& v) { all()[k(n)] = v.s; return v.length(); }
    uint8_t getUChar(const char* n, uint8_t d = 0) { return isKey(n) ? (uint8_t)all()[k(n)][0] : d; }
    size_t putUChar(const char* n, uint8_t v) { all()[k(n)] = std::string(1, (char)v); return 1; }
    bool getBool(const char* n, bool d = false) { return getUChar(n, d); }
    size_t putBool(const char* n, bool v) { return putUChar(n, v); }
    uint32_t getUInt(const char* n, uint32_t d = 0) { uint32_t v = d; if (isKey(n)) memcpy(&v, all()[k(n)].data(), 4); return v; }
    size_t putUInt(const char* n, uint32_t v) { all()[k(n)] = std::string((char*)&v, 4); return 4; }
    size_t getBytesLength(const char* n) { return isKey(n) ? all()[k(n)].size() : 0; }
    size_t getBytes(const char* n, void* p, size_t z) { if (!isKey(n)) return 0; auto& v = all()[k(n)]; if (v.size() > z) return 0; memcpy(p, v.data(), v.size()); return v.size(); }
    size_t putBytes(const char* n, const void* p, size_t z) { all()[k(n)] = std::string((const char*)p, z); return z; }
};
static Preferences preferences;

// ---- the rest of the sketch, as far as the handlers look at it ---------------------------------------------
enum HostOS : uint8_t { OS_UNKNOWN, OS_WINDOWS, OS_MAC, OS_LINUX };
static HostOS curOs = OS_WINDOWS, hostOsDetected = OS_UNKNOWN;
static HostOS hostOs() { return curOs; }
static bool hostIsMac() { return curOs == OS_MAC; }
static const char* hostOsName(HostOS o) { static const char* n[] = {"unknown", "windows", "mac", "linux"}; return n[o]; }
static uint8_t unicodeHosts = 0;
static volatile uint8_t ledStateBits = 0;
static bool hidReady = true, verboseLog = false;
static String authToken = "x";
enum PcLockState { PC_STATE_UNKNOWN, PC_STATE_LOCKED, PC_STATE_UNLOCKED };
static PcLockState pcLockState = PC_STATE_UNKNOWN;
static const char* lockStateStr() { static const char* n[] = {"unknown", "locked", "unlocked"}; return n[pcLockState]; }
static std::string reply, events;
static void sendJson(const JsonDocument& d) { reply.clear(); serializeJson(d, reply); }
static void broadcastJson(const JsonDocument& d) { std::string e; serializeJson(d, e); events += (events.empty() ? "" : ",") + e; }
static void usbWakeHost() {}
static void termTypedHook() {}
static void hidMouseMove(int x, int y, int w, int p) { note("move %d %d %d %d", x, y, w, p); }
static void hidMouseButtons(uint8_t m, int a, int n) { note("mouse %d %d %d", m, a, n); }
static uint8_t mapMouseButton(const char* b) { return !strcmp(b, "right") ? 2 : !strcmp(b, "middle") ? 4 : 1; }
static bool vaultOpen(const JsonDocument&) { return true; }
static uint32_t vaultLockUntil = 0;
static uint16_t absX = 0, absY = 0;
static void hidMouseAbs(int x, int y) { note("abs %d %d", x, y); }

#include "typer.h"
#include "combo.h"
#include "keymap.h"
static km::Tracked<Kbd> Keyboard;
extern const km::Map* kmNow;
static bool tud_mounted() { return true; }
#include "gen_keys.inc"

static void settle(int most) {                       // loop(), until nothing is left to press (or for `most` ms)
    for (int i = 0; i < most; i++) {
        typerTick();
        if (!typer::busy(typerQ)) pressTick();
        if (!typer::busy(typerQ) && !combo::busy(pressQueue)) return;
        nowMs++;
    }
    if (most == 400000) note("NEVER SETTLED");
}

static void one(JsonDocument& in) {
    const char* os = in["_os"] | "windows";
    curOs = !strcmp(os, "mac") ? OS_MAC : !strcmp(os, "linux") ? OS_LINUX : OS_WINDOWS;
    ledStateBits = (in["_caps"] | false) ? 2 : 0;
    if (!(in["_keep"] | false)) {
        pcLockState = PC_STATE_UNKNOWN; typerStop(); memset(&Keyboard._keyReport, 0, sizeof(KeyReport));
        Preferences::all().clear();
        kmCable(false); kmBegin();
        nowMs += 1000;
    }
    for (JsonPair kv : in["_nvs"].as<JsonObject>()) Preferences::all()[kv.key().c_str()] = kv.value().as<std::string>();
    trace.clear(); reply.clear(); events.clear(); t0 = nowMs;
    if (in["_layout"].is<const char*>()) {           // as the Companion sends it: the table, or "" for a US one
        if (!kmFromCompanion(in["_layout"], String(in["_name"] | "Test"))) { printf("{\"refused\":true}\n"); return; }
    }
    if (in["_unplug"] | false) { kmCable(false); kmCable(true); }
    if (in["_hostchange"] | false) kmHostChanged();
    trace.clear();                                   // a layout change lets every key go: not part of the command
    dispatch(in);
    settle(in["_nosettle"] | 400000);
    bool held = Keyboard._keyReport.modifiers; for (int i = 0; i < 6; i++) held |= Keyboard._keyReport.keys[i] != 0;
    printf("{\"reply\":%s,\"events\":[%s],\"keys\":\"%s\",\"held\":%s}\n", reply.empty() ? "null" : reply.c_str(),
           events.c_str(), trace.c_str(), held ? "true" : "false");
}

int main(int argc, char** argv) {
    if (argc < 3 || strcmp(argv[1], "run")) { fprintf(stderr, "usage: keys_bench run <commands.jsonl>\n"); return 2; }
    typerQp = new typer::T();
    std::ifstream f(argv[2]); std::string line;
    while (std::getline(f, line)) {
        JsonDocument in;
        if (deserializeJson(in, line)) { fprintf(stderr, "bad line: %s\n", line.c_str()); return 1; }
        one(in);
    }
    return 0;
}
