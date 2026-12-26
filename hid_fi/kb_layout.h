// kb_layout.h - which keyboard layout the computer has, and who said so (D-56, docs/KEYBOARD_LANGUAGES.md).
//
//   auto  the paired Companion on this very USB cable reads it from the computer and sends it, signed (op "keys")
//   hand  a person picked it in Settings from the layouts this board knows (km_tables.h)
//   us    a person said "type as before"; also what is used whenever nothing is known
//
// The layout belongs to the computer, not to a phone. One read by the Companion is forgotten the moment the cable leaves
// that computer; one picked by hand counts only on the kind of computer it was picked for. Passwords use a layout only
// after a person saw a test line come out right with exactly that table (kmProven): a wrong password locks accounts.
#pragma once
#include "km_tables.h"

#define KM_NAME_MAX   40
#define KM_SETTLE_MS  3000UL           // after plugging in: a message from the computer before may still be on its way
#define KM_PROVEN     6                // layouts confirmed by a person, newest first

const km::Map* kmNow = nullptr;        // how to type now; nullptr: US, the old code untouched
static km::Map kmAuto, kmHand, kmPc;   // read by the Companion; picked by hand; a Saved PC's own, while it types
static bool    kmAutoHave = false;
static String  kmAutoName, kmHandId;   // kmHandId "": not by hand
static bool    kmUs = false;           // "as before", by hand
static bool    kmPos = false;          // the on-screen keyboard presses places, not letters (games)
static uint32_t kmOk[KM_PROVEN] = {0};
static uint32_t kmMountedAt = 0;
static HostOS  kmOs = OS_UNKNOWN;
static km::Screen kmScreen;

// For the length of one text: another way of typing (a password), then back.
struct KmUse {
    const km::Map* keep;
    explicit KmUse(const km::Map* m) : keep(kmNow) { kmNow = m; }
    ~KmUse() { kmNow = keep; }
};

// One name, a table per kind of computer: French on a Mac puts @ elsewhere than French on a PC.
static const km::Builtin* kmBuiltin(const String& id, HostOS os) {
    for (const auto& b : km::BUILTIN) if (id == b.id && (b.os & (1 << os))) return &b;
    return nullptr;
}
static bool kmKnown(const String& id) { for (const auto& b : km::BUILTIN) if (id == b.id) return true; return false; }

static String kmName() {
    if (!kmNow) return "US";
    if (kmNow == &kmAuto) return kmAutoName;
    const km::Builtin* b = kmBuiltin(kmHandId, kmOs);
    return b ? String(b->name) : String("");
}
static const char* kmSource() {
    if (kmUs) return "us";
    if (kmHandId.length()) return kmNow ? "hand" : "hand_other";      // picked for another kind of computer
    return kmAutoHave || kmAutoName.length() ? "auto" : "none";       // told that it is a US one, too
}
static bool kmProvenMap(const km::Map& m) {
    const uint32_t h = km::hash(m);
    for (uint32_t k : kmOk) if (k == h) return true;
    return false;
}
// The layout a password may use: the one in use, if a person confirmed it. nullptr: US, as always.
static const km::Map* kmForSecret() { return kmNow && kmProvenMap(*kmNow) ? kmNow : nullptr; }

static void kmFields(JsonDocument& d) {
    d["layout"] = kmName();
    d["layout_from"] = kmSource();
    d["layout_ok"] = kmNow ? kmProvenMap(*kmNow) : true;
    d["layout_places"] = kmPos;
}

static void kmAllUp() { kmScreen.n = 0; if (hidReady) Keyboard.releaseAll(); }

// Before the table changes: nothing half typed, no screen key left down under a position nobody remembers.
static void kmLetGo() {
    typerFinishChar();
    pressDrain();
    kmAllUp();
    if (typer::busy(typerQ)) {                    // the rest would come out in the other layout: stop, and say how far
        JsonDocument ev;
        ev["event"] = "type_done"; ev["typed"] = typerQ.typed; ev["skipped"] = typerSkipped;
        ev["stopped"] = "layout"; ev["left"] = typerQ.total - typerQ.typed;
        typerStop();
        kbCharMs = CHAR_DELAY;
        termTypedHook();
        broadcastJson(ev);
    }
}

static void kmChoose() {
    const km::Map* want = nullptr;                // US: by hand, or because nothing is known
    if (kmUs) {}
    else if (kmHandId.length()) {
        const km::Builtin* b = kmBuiltin(kmHandId, hostOs());
        if (b) {
            memcpy(kmHand.text, b->text, sizeof(kmHand.text));
            km::cutsFromText(kmHand);
            want = &kmHand;
        }
    }
    else if (kmAutoHave) want = &kmAuto;
    if (want != kmNow) kmLetGo();
    kmNow = want;
    kmOs = hostOs();
}

void kmBegin() {
    preferences.begin("hid_cfg", true);
    kmHandId = preferences.getString("kbl", "");
    kmUs  = preferences.getBool("kbus", false);
    kmPos = preferences.getBool("kbpos", false);
    if (preferences.getBytesLength("kbok") == sizeof(kmOk)) preferences.getBytes("kbok", kmOk, sizeof(kmOk));
    preferences.end();
    if (!kmKnown(kmHandId)) kmHandId = "";
    kmChoose();
}

static void kmAnnounce() {
    JsonDocument ev;
    ev["event"] = "kb_layout";
    kmFields(ev);
    broadcastJson(ev);
}

// From updateHostDetect(): plugged in, pulled out, or another kind of computer.
void kmCable(bool mounted) {
    if (mounted) { kmMountedAt = millis(); return; }
    if (!kmAutoHave && !kmAutoName.length()) return;
    if (kmNow == &kmAuto) kmLetGo();
    kmAutoHave = false; kmAutoName = "";
    kmChoose();
    kmAnnounce();
}
void kmHostChanged() {
    if (kmOs == hostOs()) return;
    const km::Map* was = kmNow;
    kmChoose();
    if (was != kmNow) kmAnnounce();
}

// The Companion's table (companion.h checked who sent it). hex "" says: this computer types like a US one.
bool kmFromCompanion(const char* hex, const String& name) {
    static km::Map m;
    const bool us = !hex[0];
    if (!us && !km::parse(hex, m)) return false;
    const bool plain = us || (km::isUS(m, KeyboardLayout_en_US) && km::cutsUS(m, KeyboardLayout_en_US));
    if (plain ? !kmAutoHave && kmAutoName == name : kmAutoHave && !memcmp(&m, &kmAuto, sizeof(m)) && kmAutoName == name) return true;
    const bool inUse = kmNow == &kmAuto;
    if (inUse) { kmLetGo(); kmNow = nullptr; }
    kmAutoHave = !plain;
    kmAutoName = name;
    if (!plain) kmAuto = m;
    kmChoose();
    kmAnnounce();
    COM_SERIAL.printf("[KEYS] the computer's layout: %s\n", kmAutoName.c_str());
    return true;
}
// What the Companion compares with, in every heartbeat's answer: a board that restarted has forgotten.
// 1: told, and it types as US; 0: nobody told - or a restarted board would look the same as one that knows (found on Desk).
uint32_t kmAutoHash() { return kmAutoHave ? km::hash(kmAuto) : kmAutoName.length() ? 1 : 0; }
// Just plugged in: a message from the computer it left may still be on its way.
bool kmListening() { return tud_mounted() && millis() - kmMountedAt >= KM_SETTLE_MS; }

// A shortcut or text this computer's layout has no key for: said, never replaced by a neighbour.
void kmNoKey(const char* what) {
    StaticJsonDocument<320> d;
    d["status"] = "error"; d["reply"] = "no_key"; d["keys"] = what; d["layout"] = kmName();
    d["message"] = String("The computer's ") + kmName() + " keyboard has no key for that, so nothing was pressed";
    sendJson(d);
}
static void kmCannotType(const km::Map* m, bool secret) {
    StaticJsonDocument<320> d;
    d["status"] = "error"; d["reply"] = "cannot_type"; d["layout"] = m == kmNow ? kmName() : String("");
    d["message"] = secret ? "A character of it is on no key of that computer's keyboard, so nothing was typed"
                          : "The computer's keyboard cannot type these letters now. Switch it to an English (Latin) one, or pick its layout in Settings";
    sendJson(d);
}

// {"cmd":"kb_layout"} says what is used and what can be picked. {"use":"auto"|"us"|"<id>"} picks; {"places":bool} makes
// the on-screen keyboard press places; {"right":"<hash>"}: a person saw the test line come out right with this table.
void handleKbLayout(const JsonDocument& in) {
    JsonDocument d;
    d["reply"] = "kb_layout";
    const char* use = in["use"] | "";
    const bool places = in["places"].is<bool>(), right = in["right"].is<const char*>();
    if (use[0]) {
        const bool hand = strcmp(use, "auto") && strcmp(use, "us");
        if (hand && !kmKnown(use)) {
            d["status"] = "error"; d["reply"] = "unknown_layout"; d["message"] = "This board does not know that layout";
            sendJson(d); return;
        }
        kmLetGo();
        kmNow = nullptr;
        kmUs = !strcmp(use, "us");
        kmHandId = hand ? use : "";
        kmChoose();
    }
    if (places) { kmAllUp(); kmPos = in["places"]; }
    if (right) {
        char h[9]; snprintf(h, sizeof(h), "%08x", kmNow ? (unsigned)km::hash(*kmNow) : 0u);
        if (!kmNow || strcmp(h, in["right"])) {
            d["status"] = "error"; d["reply"] = "layout_changed"; d["message"] = "The computer's keyboard changed meanwhile: test it again";
            sendJson(d); return;
        }
        if (!kmProvenMap(*kmNow)) {
            memmove(kmOk + 1, kmOk, sizeof(kmOk) - sizeof(kmOk[0]));
            kmOk[0] = km::hash(*kmNow);
        }
    }
    if (use[0] || places || right) {
        preferences.begin("hid_cfg", false);
        preferences.putString("kbl", kmHandId);
        preferences.putBool("kbus", kmUs);
        preferences.putBool("kbpos", kmPos);
        preferences.putBytes("kbok", kmOk, sizeof(kmOk));
        preferences.end();
        kmAnnounce();
    }
    d["status"] = "ok";
    kmFields(d);
    d["use"] = kmUs ? String("us") : kmHandId.length() ? kmHandId : String("auto");
    d["read"] = kmAutoName;                        // what the Companion says, also when something else was picked
    JsonArray a = d["known"].to<JsonArray>();
    for (const auto& b : km::BUILTIN) if (b.os & (1 << hostOs())) { JsonObject o = a.add<JsonObject>(); o["id"] = b.id; o["name"] = b.name; }
    sendJson(d);
}

// Every character a US keyboard has, in groups an eye can compare, typed where the person can see it. The same way
// passwords would go.
static const char KM_TEST[] = "abcdefgh ijklmnop qrstuvwxyz ABCDEFGH IJKLMNOP QRSTUVWXYZ 01234 56789 !\"#$%&'( )*+,-./ :;<=>?@ [\\]^_` {|}~";
void handleKbTest() {
    if (!needHid()) return;
    String line, missing;
    for (const char* c = KM_TEST; *c; c++) {
        const km::Key* k = km::text(kmNow, (uint8_t)*c);
        if (k && !k->u) missing += *c; else line += *c;
    }
    typeString(line.c_str());
    JsonDocument d;
    d["status"] = "ok"; d["reply"] = "kb_test"; d["line"] = line; d["missing"] = missing;
    char h[9]; snprintf(h, sizeof(h), "%08x", kmNow ? (unsigned)km::hash(*kmNow) : 0u);
    d["hash"] = h;
    kmFields(d);
    sendJson(d);
}

// One key of the on-screen keyboard. False: nothing makes that character there (or the name is unknown).
bool screenKey(const char* name, bool isDown) {
    const uint8_t k = hidKeyFor(name);
    if (!k) return false;
    if (k >= 0x80 && k <= 0x87 && !isDown) km::screenModUp(kmScreen, 1 << (k - 0x80));
    if (km::printable(k)) {
        // Up without a down of ours: that key came up already (another label on it was pressed). Never its US place.
        if (!isDown) { if (km::screenUp(kmScreen, Keyboard, k) || (kmNow && !kmPos)) return true; }
        else if (kmNow && !kmPos) return km::screenDown(kmScreen, Keyboard, kmNow, k, ledStateBits & 0x02);
    }
    if (isDown) Keyboard.press(k); else Keyboard.release(k);
    return true;
}

// ---- a Saved PC's own layout: the sign-in screen has no Companion to ask --------------------------------------
// Kept as the table itself (188 bytes), not a name: exactly what the person confirmed. None: US, as before D-56.
static const km::Map* pcMap(int slot) {
    if (slot < 0 || slot >= PC_SLOTS) return nullptr;
    preferences.begin("pcprof", true);
    const String k = pcKey('m', slot);
    const bool have = preferences.isKey(k.c_str()) && preferences.getBytesLength(k.c_str()) == sizeof(kmPc.text);
    memset(&kmPc, 0, sizeof(kmPc));
    if (have) preferences.getBytes(k.c_str(), kmPc.text, sizeof(kmPc.text));
    preferences.end();
    return have && km::sane(kmPc) ? &kmPc : nullptr;
}
