// agent_link.h - the agent link: a paired Companion drives the board over the same USB cable
// that is the keyboard (D-20, DESIGN.md F8; docs/AI_CONTROL_RESEARCH.md section 7).
//
// Off by default. `agent_link {"on":true}` (saved; it adds a USB serial interface, so it
// restarts the board, as the gamepad switch does) makes the native port a keyboard, mouse AND a
// serial link. Opening that link does not restart the board (unlike the COM bridge, whose
// DTR/RTS drive EN and GPIO0) and it exists on boards with no COM port (the Dongle).
//
// Any program on the computer could open the link, and hardware keystrokes reach places
// software input cannot (a UAC prompt, a login window). So:
//   - a session starts with {"op":"hello"}: the board answers a fresh random nonce;
//   - every command is {"id":<paired Companion id>,"seq":N,"cmd":"<command JSON>","mac":...},
//     mac = HMAC-SHA256(that pairing's key, "agent|" + nonce + "|" + N + "|" + cmd);
//     N must rise, so nothing recorded can be replayed, in this session or a later one;
//   - only input commands are taken (typing, keys, pointer, status) - never the PIN, the vault,
//     WiFi, recovery or settings;
//   - a session ends after AGENT_IDLE_MS without a good command.
// Uses compPaired and comp_* from companion.h: included after it.
#pragma once

#define AGENT_IDLE_MS (10UL * 60UL * 1000UL)

USBCDC*  agentSerial     = nullptr;   // exists only when the link is on (and not on a recovery boot)
bool     agentLinkOn     = false;     // NVS hid_cfg "agentl"
bool     agentSession    = false;
uint8_t  agentNonce[16];
uint32_t agentSeq        = 0;
uint32_t agentLastAt     = 0;
uint32_t agentRefused    = 0;         // bad proofs since boot, for status
bool     agentHeld       = false;     // D-25: a person paused the AI from a phone (not saved: a restart resumes)
uint32_t agentUsedAt     = 0;         // the last command the AI's computer got through, for phones
uint32_t agentToldAt     = 0;
char     agentWho[COMP_NAME_MAX + 1] = "";

static const char* const AGENT_ALLOWED[] = {
    "type", "press", "do", "open", "steps", "mouse_move", "mouse_abs", "mouse_click", "mouse_press",
    "mouse_release", "mouse_scroll", "key_down", "key_up", "key_release_all", "type_stop", "type_pause",
    "status", nullptr };

static bool agentAllowed(const char* cmd) {
    for (int i = 0; AGENT_ALLOWED[i]; i++) if (strcmp(cmd, AGENT_ALLOWED[i]) == 0) return true;
    return false;
}

static void agentSay(const char* status, const char* reply, const char* message = nullptr) {
    StaticJsonDocument<256> d;
    d["status"] = status; d["reply"] = reply;
    if (message) d["message"] = message;
    String out; serializeJson(d, out);
    serialLine(*agentSerial, out);
}

// One line from the link.
static void agentLine(const String& line) {
    JsonDocument in;
    if (deserializeJson(in, line)) { agentSay("error", "bad_json"); return; }
    if (strcmp(in["op"] | "", "hello") == 0) {
        esp_fill_random(agentNonce, sizeof(agentNonce));
        agentSession = true; agentSeq = 0; agentLastAt = millis();
        char hx[33]; comp_hex(agentNonce, 16, hx);
        StaticJsonDocument<160> d; d["status"] = "ok"; d["reply"] = "agent_hello"; d["nonce"] = hx;
        String out; serializeJson(d, out); serialLine(*agentSerial, out);
        return;
    }
    if (!agentSession) { agentSay("error", "no_session", "Send {\"op\":\"hello\"} first"); return; }
    uint8_t id[16], mac[32], want[32];
    const char* cmd = in["cmd"] | "";
    uint32_t seq = in["seq"] | 0UL;
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(in["mac"] | "", mac, 32) || !*cmd) {
        agentSay("error", "bad_request"); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { agentRefused++; agentSay("error", "unknown_pc", "This computer is not paired"); return; }
    if (seq <= agentSeq) { agentRefused++; agentSay("error", "stale_seq", "seq must rise"); return; }
    char nh[33]; comp_hex(agentNonce, 16, nh);
    String msg = String("agent|") + nh + "|" + String(seq) + "|" + cmd;
    if (comp_hmac(compPaired[i].key, msg.c_str(), want) != 0 || !comp_ct_equal(want, mac, 32)) {
        agentRefused++; agentSay("error", "bad_mac", "The proof is wrong"); return;
    }
    agentSeq = seq; agentLastAt = millis();
    JsonDocument body;
    if (deserializeJson(body, cmd)) { agentSay("error", "bad_json", "cmd is not JSON"); return; }
    const char* name = body["cmd"] | "";
    if (!agentAllowed(name)) { agentSay("error", "not_on_agent_link", "Only typing, keys, the pointer and status"); return; }
    // D-25: a person paused it from a phone - everything but status is refused until they resume.
    if (agentHeld && strcmp(name, "status") != 0) {
        agentSay("error", "paused_by_person", "Paused from the HID-Fi dashboard - ask the person to resume it"); return;
    }
    // D-25: every phone sees that an AI is using the board, by its computer's name (at most every 3 s).
    if (strcmp(name, "status") != 0) {
        agentUsedAt = millis();
        strncpy(agentWho, compPaired[i].name, COMP_NAME_MAX); agentWho[COMP_NAME_MAX] = 0;
        if (!agentToldAt || millis() - agentToldAt >= 3000) {
            agentToldAt = millis();
            StaticJsonDocument<160> e; e["event"] = "agent_use"; e["who"] = agentWho; e["cmd"] = name;
            String out; serializeJson(e, out);
            if (wifiEnabled) webSocket.broadcastTXT(out);
        }
    }
    // The proof stands in for the access PIN on this physical link, for these commands only.
    replySerial = agentSerial;
    processCommand(String(cmd), SRC_SERIAL);
    replySerial = &COM_SERIAL;
}

// From loop(): read without blocking, one command per pass (as the COM port and recovery link do).
static void agentTick() {
    static String line;
    static bool overflow = false;
    // One command per pass - but a terminal task's output (D-24) is drained up to 32 lines a pass: a command that
    // prints fast filled the port's queue and its lines were lost (600 lines -> 79, 2026-12-11).
    int lines = 0, most = termCapturing() ? 32 : 1;
    while (agentSerial->available() > 0) {
        int c = agentSerial->read();
        if (c < 0) break;
        if (c == '\n') {
            line.trim();
            if (overflow) { if (!termCapturing()) agentSay("error", "too_long"); }
            else if (line.length() > 0 && !termLine(line)) agentLine(line);   // D-24: a task's output first
            line = ""; overflow = false;
            if (++lines >= most) break;
            continue;
        }
        if (overflow) continue;
        if (line.length() >= SERIAL_LINE_MAX) {
            // A task's line too long to keep whole: its start goes to the phone, marked cut (it was dropped unseen).
            if (termCapturing()) termLongLine(line);
            overflow = true; line = ""; continue;
        }
        line += (char)c;
    }
    if (agentSession && millis() - agentLastAt >= AGENT_IDLE_MS) agentSession = false;
}

// Events (type_done, ...) also reach an open session, so an agent knows when typing ended.
static void agentEvent(const String& out) {
    if (agentSerial && agentSession) serialLine(*agentSerial, out);
}

void handleAgentLink(const JsonDocument& inDoc) {
    bool want = inDoc["on"] | false;
    // D-21: the dashboard can switch it on too, but never by someone who could not set a PIN - the link lets a
    // paired computer type through real hardware (the same rule as sharing the home internet)
    if (want && cmdSource != SRC_SERIAL && authToken.length() == 0) {
        StaticJsonDocument<256> e;
        e["status"] = "error"; e["reply"] = "pin_required";
        e["message"] = "Set an access PIN first: the agent link lets a paired computer type through this board.";
        sendJson(e);
        return;
    }
    bool changed = (want != agentLinkOn);
    if (changed) {
        preferences.begin("hid_cfg", false);
        preferences.putBool("agentl", want);
        preferences.end();
        pendingRestartAt = millis() + 600;   // the USB device itself changes
    }
    StaticJsonDocument<256> doc;
    doc["status"] = "ok"; doc["reply"] = "agent_link";
    doc["on"] = want; doc["changed"] = changed; doc["rebooting"] = changed;
    sendJson(doc);
}

// D-25: a person pauses or resumes the AI from a phone. Pausing releases every key and button at once.
void handleAgentHold(const JsonDocument& inDoc) {
    bool on = inDoc["on"] | false;
    agentHeld = on;
    if (on && hidReady) { Keyboard.releaseAll(); if (pointer) pointer->buttons(0); }
    StaticJsonDocument<200> d;
    d["status"] = "ok"; d["reply"] = "agent_hold"; d["on"] = on;
    sendJson(d);
    StaticJsonDocument<160> e; e["event"] = "agent_hold"; e["on"] = on; e["who"] = agentWho;
    String out; serializeJson(e, out);
    if (wifiEnabled) webSocket.broadcastTXT(out);
}

