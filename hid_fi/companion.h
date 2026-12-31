// HID-Fi companion: the board's side of screen sharing.
//
// The board is a directory and a trust anchor, never a video path: it pairs a
// computer running the companion app, remembers where that app is listening,
// and hands a signed-in dashboard a short-lived ticket to watch it. The video
// goes from the computer straight to the phone. Protocol: companion/DESIGN.md.
//
// Rules this file keeps, and why:
// - The app never holds a WebSocket. Three features count WebSocket clients
//   (release-all on the last disconnect, radio sleep, AP auto-off), so it speaks
//   short HTTP requests to /api/companion instead.
// - Nothing here is reachable without an access PIN set (F4): no PIN, no
//   pairing and no tickets.
// - The pairing key never leaves the board in any reply, on any transport.
// - A blind access-PIN reset removes every pairing (compWipeAll from set_auth),
//   the same rule as the vault.
// - Every input is bounded before it is copied, and nothing waits: the two
//   X25519 operations per pairing take tens of milliseconds, once.
//
// Included once from hid_fi.ino, after the globals it uses.
#pragma once

#include "companion_crypto.h"
#include "esp_random.h"
#include "src/mini/tunnel.h"

namespace mini { static int web(int slot, const uint8_t* b, size_t n, uint8_t* out); }   // mini.h

bool kmFromCompanion(const char* hex, const String& name);  // kb_layout.h
uint32_t kmAutoHash();
bool kmListening();

#define COMP_PAIRED_MAX   4
#define COMP_PENDING_MAX  4
#define COMP_NAME_MAX     32
#define COMP_BODY_MAX     1100          // the largest is a keyboard layout (op "keys", D-56): ~850
#define COMP_PENDING_MS   120000UL   // an unanswered pairing request is forgotten 2 min after its computer stops asking
#define COMP_ONLINE_MS    60000UL    // a computer counts as online for 60 s after a heartbeat
#define COMP_CHAL_MS      30000UL
#define COMP_CHALS        4
#define COMP_CODE_TRIES   3
#define COMP_RATE_SLOTS   8
#define COMP_RATE_WINDOW  5000UL
#define COMP_RATE_MAX     25         // requests per address per window; the app needs ~2

enum CompPhase : uint8_t { CP_FREE = 0, CP_PENDING, CP_CONFIRM, CP_CODE_SHOWN, CP_ABORTED };

struct CompPending {
    CompPhase phase;
    uint8_t  id[16];
    char     name[COMP_NAME_MAX + 1];
    uint8_t  aPub[32];
    uint8_t  commit[32];
    uint8_t  bSec[32];       // held only between Pair and the reveal
    uint8_t  bPub[32];
    uint8_t  nB[16];
    uint8_t  key[32];        // derived at the reveal; stored only when the code is confirmed
    uint32_t code;
    uint8_t  tries;
    uint32_t ip;
    uint32_t at;             // created or last moved on
};

struct CompPaired {
    bool     used;
    uint8_t  id[16];
    char     name[COMP_NAME_MAX + 1];
    uint8_t  key[32];
    // D-35: this computer's MAC on the board's network, learned from the ARP table when its
    // Companion beats right on the board's network - where a Wake-on-LAN packet reaches it.
    uint8_t  wmac[6];
    bool     wmacKnown;
    // Runtime only, from the last good heartbeat.
    uint32_t ip;
    uint16_t port;
    char     fp[65];
    char     tn[33];
    uint32_t seenAt;
    bool     voice;           // D-36: its voice page is serving (a Companion before 4.8.1 never says so)
    bool     onLink;          // the computer is right on the board's network (D-10): the address
                              // it says it used is the one the request came from
    // Live challenges: a few at once, because one Companion asks from more than
    // one place (its heartbeat and an update can overlap - found end to end, a
    // single slot made the second one "expired"). Each is single use.
    uint8_t  chal[COMP_CHALS][16];
    uint32_t chalAt[COMP_CHALS];
    bool     chalLive[COMP_CHALS];
};

struct CompRate { uint32_t ip; uint32_t windowAt; uint16_t count; };

CompPending compPending[COMP_PENDING_MAX];
CompPaired  compPaired[COMP_PAIRED_MAX];
CompRate    compRate[COMP_RATE_SLOTS];

static int compRng(void*, unsigned char* out, size_t len) { esp_fill_random(out, len); return 0; }

static void compPendingFree(CompPending& p) { comp_wipe(&p, sizeof(p)); p.phase = CP_FREE; }

static bool compOnline(const CompPaired& c) {
    return c.used && c.seenAt && (millis() - c.seenAt) < COMP_ONLINE_MS;
}

// ---- NVS: namespace "compan", keys i0..i3 (id), n0..n3 (name), k0..k3 (key) ----

static void compNvsKey(char kind, int i, char* out) { out[0] = kind; out[1] = (char)('0' + i); out[2] = 0; }

void compLoad() {
    for (int i = 0; i < COMP_PAIRED_MAX; i++) comp_wipe(&compPaired[i], sizeof(CompPaired));
    for (int i = 0; i < COMP_PENDING_MAX; i++) compPendingFree(compPending[i]);
    preferences.begin("compan", true);
    for (int i = 0; i < COMP_PAIRED_MAX; i++) {
        char k[3];
        CompPaired& c = compPaired[i];
        compNvsKey('i', i, k);
        // isKey first: asking the length of a key that is not there makes some
        // core debug levels log an error per empty slot at every boot.
        if (!preferences.isKey(k) || preferences.getBytesLength(k) != 16) continue;
        preferences.getBytes(k, c.id, 16);
        compNvsKey('k', i, k);
        if (!preferences.isKey(k) || preferences.getBytesLength(k) != 32) { comp_wipe(&c, sizeof(c)); continue; }
        preferences.getBytes(k, c.key, 32);
        compNvsKey('n', i, k);
        String n = preferences.getString(k, "Computer");
        strncpy(c.name, n.c_str(), COMP_NAME_MAX);
        c.name[COMP_NAME_MAX] = 0;
        compNvsKey('w', i, k);      // D-35, optional: older firmware never wrote it
        c.wmacKnown = preferences.isKey(k) && preferences.getBytesLength(k) == 6 && preferences.getBytes(k, c.wmac, 6) == 6;
        c.used = true;
    }
    preferences.end();
}

static bool compStore(int slot) {
    CompPaired& c = compPaired[slot];
    char k[3];
    preferences.begin("compan", false);
    compNvsKey('i', slot, k); bool ok = preferences.putBytes(k, c.id, 16) == 16;
    compNvsKey('k', slot, k); ok = ok && preferences.putBytes(k, c.key, 32) == 32;
    compNvsKey('n', slot, k); ok = ok && preferences.putString(k, c.name) > 0;
    preferences.end();
    return ok;
}

static void compForget(int slot) {
    char k[3];
    preferences.begin("compan", false);
    compNvsKey('i', slot, k); preferences.remove(k);
    compNvsKey('k', slot, k); preferences.remove(k);
    compNvsKey('w', slot, k); if (preferences.isKey(k)) preferences.remove(k);
    compNvsKey('n', slot, k); preferences.remove(k);
    preferences.end();
    comp_wipe(&compPaired[slot], sizeof(CompPaired));
}

// From set_auth: a PIN replaced without proving the old one removes every
// pairing, or the cable would be a way to watch a paired computer's screen.
void compWipeAll() {
    preferences.begin("compan", false);
    preferences.clear();
    preferences.end();
    for (int i = 0; i < COMP_PAIRED_MAX; i++) comp_wipe(&compPaired[i], sizeof(CompPaired));
    for (int i = 0; i < COMP_PENDING_MAX; i++) compPendingFree(compPending[i]);
}

int compPairedCount() { int n = 0; for (auto& c : compPaired) n += c.used; return n; }
int compPendingCount() {
    int n = 0;
    for (auto& p : compPending) n += (p.phase != CP_FREE && p.phase != CP_ABORTED);
    return n;
}
int compOnlineCount() { int n = 0; for (auto& c : compPaired) n += compOnline(c); return n; }
int compOnLinkCount() { int n = 0; for (auto& c : compPaired) n += compOnline(c) && c.onLink; return n; }
int compRoutedCount() { int n = 0; for (auto& c : compPaired) n += compOnline(c) && !c.onLink; return n; }

static int compFindPaired(const uint8_t id[16]) {
    for (int i = 0; i < COMP_PAIRED_MAX; i++)
        if (compPaired[i].used && memcmp(compPaired[i].id, id, 16) == 0) return i;
    return -1;
}

static int compFindPending(const uint8_t id[16]) {
    for (int i = 0; i < COMP_PENDING_MAX; i++)
        if (compPending[i].phase != CP_FREE && memcmp(compPending[i].id, id, 16) == 0) return i;
    return -1;
}

// Called from loop() through compTick(): expiry only, never blocks.
void compTick() {
    static uint32_t last = 0;
    if (millis() - last < 1000) return;
    last = millis();
    for (auto& p : compPending)
        if (p.phase != CP_FREE && millis() - p.at > COMP_PENDING_MS) compPendingFree(p);
    for (auto& c : compPaired)
        for (int s = 0; s < COMP_CHALS; s++)
            if (c.chalLive[s] && millis() - c.chalAt[s] > COMP_CHAL_MS) { c.chalLive[s] = false; comp_wipe(c.chal[s], 16); }
}

// ---- the app's endpoint: POST /api/companion ----

static bool compRateOk(uint32_t ip) {
    int slot = -1, oldest = 0;
    for (int i = 0; i < COMP_RATE_SLOTS; i++) {
        if (compRate[i].ip == ip) { slot = i; break; }
        if (compRate[i].windowAt < compRate[oldest].windowAt) oldest = i;
    }
    if (slot < 0) { slot = oldest; compRate[slot] = CompRate{ ip, millis(), 0 }; }
    CompRate& r = compRate[slot];
    if (millis() - r.windowAt > COMP_RATE_WINDOW) { r.windowAt = millis(); r.count = 0; }
    return ++r.count <= COMP_RATE_MAX;
}

static void compReply(int code, const JsonDocument& d) {
    String out;
    serializeJson(d, out);
    webServer.send(code, "application/json", out);
}

static void compRefuse(int code, const char* reply, const char* message) {
    JsonDocument d;
    d["status"] = "error"; d["reply"] = reply; d["message"] = message;
    if (!strcmp(reply, "rate_limited")) d["retry_ms"] = COMP_RATE_WINDOW;
    compReply(code, d);
}

static const char* compPhaseStr(CompPhase p) {
    switch (p) {
        case CP_PENDING:    return "pending";
        case CP_CONFIRM:    return "confirm";
        case CP_CODE_SHOWN: return "code_shown";
        case CP_ABORTED:    return "aborted";
        default:            return "none";
    }
}

// The state an app sees for its id. b_pub and nB are not secret: they are the
// board's half of the exchange, and only useful with the app's own private key.
static void compReplyState(const uint8_t id[16]) {
    JsonDocument d;
    d["status"] = "ok";
    int pi = compFindPending(id);
    if (pi >= 0) {
        CompPending& p = compPending[pi];
        d["state"] = compPhaseStr(p.phase);
        if (p.phase == CP_CONFIRM) {
            char hx[65];
            comp_hex(p.bPub, 32, hx); d["b_pub"] = hx;
            comp_hex(p.nB, 16, hx);   d["n_b"] = hx;
        }
    } else {
        d["state"] = compFindPaired(id) >= 0 ? "paired" : "none";
    }
    compReply(200, d);
}

static void compHello(const JsonDocument& in, uint32_t ip) {
    uint8_t id[16], aPub[32], commit[32];
    const char* name = in["name"] | "";
    if ((in["v"] | 0) != 1) { compRefuse(400, "unsupported", "Protocol version not supported"); return; }
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(in["a_pub"] | "", aPub, 32) ||
        !comp_hex_parse(in["commit"] | "", commit, 32) || strlen(name) > COMP_NAME_MAX) {
        compRefuse(400, "bad_request", "Malformed hello"); return;
    }
    int pi = compFindPending(id);
    if (pi >= 0) {
        CompPending& p = compPending[pi];
        // The same attempt polling: answer where it stands.
        if (memcmp(p.aPub, aPub, 32) == 0 && memcmp(p.commit, commit, 32) == 0) { compReplyState(id); return; }
        // A new attempt from the same app (it restarted): start over. The old
        // half-finished one cannot be resumed with new keys.
        compPendingFree(p);
    }
    // One pending request per address, so one machine cannot fill the list.
    for (auto& p : compPending)
        if (p.phase != CP_FREE && p.ip == ip) compPendingFree(p);
    int slot = -1;
    for (int i = 0; i < COMP_PENDING_MAX; i++) if (compPending[i].phase == CP_FREE) { slot = i; break; }
    if (slot < 0) { compRefuse(503, "full", "Too many computers are asking to pair right now"); return; }
    CompPending& p = compPending[slot];
    compPendingFree(p);
    p.phase = CP_PENDING;
    memcpy(p.id, id, 16); memcpy(p.aPub, aPub, 32); memcpy(p.commit, commit, 32);
    strncpy(p.name, name[0] ? name : "Computer", COMP_NAME_MAX); p.name[COMP_NAME_MAX] = 0;
    // The app cleans the name too, but the board does not trust it to: no
    // control characters reach a dashboard or the serial log.
    for (char* q = p.name; *q; q++) if ((uint8_t)*q < 0x20 || *q == 0x7f) *q = ' ';
    p.ip = ip; p.at = millis();

    // Tell open dashboards now, so the request shows without waiting for a poll.
    JsonDocument ev;
    ev["event"] = "companion_pending"; ev["name"] = p.name;
    String out; serializeJson(ev, out);
    wsTell(out);
    compReplyState(id);
}

static void compReveal(const JsonDocument& in) {
    uint8_t id[16], nA[16], c[32], shared[32];
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(in["n_a"] | "", nA, 16)) {
        compRefuse(400, "bad_request", "Malformed reveal"); return;
    }
    int pi = compFindPending(id);
    if (pi < 0 || compPending[pi].phase != CP_CONFIRM) { compRefuse(409, "not_ready", "Nothing to reveal yet"); return; }
    CompPending& p = compPending[pi];
    if (comp_commit(p.aPub, nA, c) != 0 || !comp_ct_equal(c, p.commit, 32)) {
        // Someone answered with a nonce that does not match what was promised.
        // That attempt is dead; the user starts again.
        compPendingFree(p);
        compRefuse(400, "bad_mac", "The reveal does not match the commitment"); return;
    }
    int rc = comp_x25519(p.bSec, p.aPub, shared, compRng, nullptr);
    comp_wipe(p.bSec, 32);
    if (rc != 0 || comp_sas(p.aPub, p.bPub, nA, p.nB, &p.code) != 0 ||
        comp_derive_key(shared, p.aPub, p.bPub, nA, p.nB, p.key) != 0) {
        comp_wipe(shared, 32);
        compPendingFree(p);
        compRefuse(400, "bad_request", "Unusable key"); return;
    }
    comp_wipe(shared, 32);
    p.phase = CP_CODE_SHOWN;
    p.at = millis();
    compReplyState(id);
}

// A new challenge in a free slot, else in place of the oldest.
static void compChalIssue(CompPaired& c, uint8_t out[16]) {
    int s = 0;
    for (int k = 0; k < COMP_CHALS; k++) {
        if (!c.chalLive[k] || millis() - c.chalAt[k] > COMP_CHAL_MS) { s = k; break; }
        if ((int32_t)(c.chalAt[k] - c.chalAt[s]) < 0) s = k;
    }
    esp_fill_random(c.chal[s], 16);
    c.chalAt[s] = millis(); c.chalLive[s] = true;
    memcpy(out, c.chal[s], 16);
}

// True when `chal` is one of this computer's live challenges - which is then used
// up, whatever the proof turns out to be, so a request can never be replayed.
static bool compChalTake(CompPaired& c, const uint8_t chal[16]) {
    bool found = false;
    for (int s = 0; s < COMP_CHALS; s++) {
        bool hit = c.chalLive[s] && millis() - c.chalAt[s] <= COMP_CHAL_MS && comp_ct_equal(c.chal[s], chal, 16);
        if (hit) { c.chalLive[s] = false; comp_wipe(c.chal[s], 16); found = true; }
    }
    return found;
}

static void compNetFacts(JsonDocument& d, uint32_t computerIp, uint32_t computerRt, bool onLink);   // D-14, below

// D-35: remember the computer's MAC (from the board's ARP table - it just talked to it) for
// Wake-on-LAN. Saved only when it changes: a heartbeat every few seconds must not wear the flash.
static void compLearnWakeMac(CompPaired& c, uint32_t ip) {
    uint8_t mac[6];
    if (!netArpMac(ip, mac)) return;
    if (c.wmacKnown && !memcmp(c.wmac, mac, 6)) return;
    int slot = &c - compPaired;
    char k[3];
    compNvsKey('w', slot, k);
    preferences.begin("compan", false);
    bool ok = preferences.putBytes(k, mac, 6) == 6;
    preferences.end();
    if (ok) { memcpy(c.wmac, mac, 6); c.wmacKnown = true; COM_SERIAL.printf("[WOL] %s: its address for Wake-on-LAN is known\n", c.name); }
}

// D-35: send the Wake-on-LAN packet to one paired computer (id) or every one the board knows.
void handleWol(const JsonDocument& in) {
    JsonDocument d;
    d["reply"] = "wol";
    if (!wifiConnected) { d["status"] = "error"; d["message"] = "The board is not on a home network: a wake packet goes out over it"; sendJson(d); return; }
    uint8_t want[16]; const bool one = comp_hex_parse(in["id"] | "", want, 16);
    const IPAddress bcast((uint32_t)WiFi.localIP() | ~(uint32_t)WiFi.subnetMask());
    int sent = 0; JsonArray names = d["names"].to<JsonArray>();
    WiFiUDP u; uint8_t pkt[102];
    for (auto& c : compPaired) {
        if (!c.used || !c.wmacKnown || (one && memcmp(c.id, want, 16))) continue;
        netWolPacket(c.wmac, pkt);
        for (int r = 0; r < 3; r++) for (uint16_t port : {(uint16_t)9, (uint16_t)7}) {
            if (u.beginPacket(bcast, port)) { u.write(pkt, sizeof(pkt)); u.endPacket(); }
        }
        names.add(c.name); sent++;
    }
    if (!sent) { d["status"] = "error"; d["message"] = "No computer to wake yet: a paired computer is learned when its HID-Fi Companion runs on this network"; sendJson(d); return; }
    d["status"] = "ok"; d["sent"] = sent;
    COM_SERIAL.printf("[WOL] sent to %d computer(s)\n", sent);
    sendJson(d);
}

static void compChal(const JsonDocument& in) {
    uint8_t id[16];
    if (!comp_hex_parse(in["id"] | "", id, 16)) { compRefuse(400, "bad_request", "Malformed id"); return; }
    int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    CompPaired& c = compPaired[i];
    uint8_t ch[16];
    compChalIssue(c, ch);
    char hx[33]; comp_hex(ch, 16, hx);
    comp_wipe(ch, 16);
    JsonDocument d; d["status"] = "ok"; d["chal"] = hx;
    compReply(200, d);
}

static void compBeat(const JsonDocument& in, uint32_t ip) {
    uint8_t id[16], chal[16], mac[32], want[32];
    const char* fp = in["fp"] | "";
    const char* tn = in["tn"] | "";
    const char* ch = in["chal"] | "";
    long port = in["port"] | 0L;
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(ch, chal, 16) ||
        !comp_hex_parse(in["mac"] | "", mac, 32) || !comp_hex_ok(fp, 32) || !comp_hex_ok(tn, 16) ||
        port < 1024 || port > 65535) {
        compRefuse(400, "bad_request", "Malformed heartbeat"); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    CompPaired& c = compPaired[i];
    // A challenge is good for one heartbeat, right or wrong, so a recorded
    // heartbeat can never be replayed.
    if (!compChalTake(c, chal)) { compRefuse(401, "stale_chal", "Ask for a new challenge"); return; }
    char msg[200];
    char idh[33]; comp_hex(id, 16, idh);
    snprintf(msg, sizeof(msg), "beat|%s|%ld|%s|%s|%s", idh, port, fp, tn, ch);
    if (comp_hmac(c.key, msg, want) != 0 || !comp_ct_equal(want, mac, 32)) {
        compRefuse(401, "bad_mac", "The heartbeat proof is wrong"); return;
    }
    bool wasOnline = compOnline(c);
    // The address is where the request came from, never one the app claims.
    c.ip = ip; c.port = (uint16_t)port;
    strncpy(c.fp, fp, 64); c.fp[64] = 0;
    strncpy(c.tn, tn, 32); c.tn[32] = 0;
    c.seenAt = millis();
    c.voice = in["voice"] | false;
    // D-02/D-10: the paired computer anchors the network - but only when it is right
    // on it. The Companion says which local address it used; a request that came from
    // another address was routed in from another network (a router in between), and a
    // computer there cannot reach the board by name. Older Companions send nothing.
    // D-14 (found on 09F7C8, 2026-11-23): traffic between a main router's subnet and
    // an extender's own subnet can arrive with the computer's own address (no address
    // translation on that path), so "said == came from" held for a Mac on the other subnet - it was counted right on
    // the board's network, anchored it there and made "bring" ask about someone using
    // it. Right on its network also means inside the board's own subnet (or its access
    // point).
    const char* via = in["via"] | "";
    IPAddress said;
    const uint32_t sm = (uint32_t)WiFi.subnetMask(), me = (uint32_t)WiFi.localIP();
    const bool local = clientIsAp(IPAddress(ip)) || (wifiConnected && sm && (ip & sm) == (me & sm));
    c.onLink = local && (!via[0] || (said.fromString(via) && (uint32_t)said == ip));
    if (!clientIsAp(IPAddress(ip)) && c.onLink) { netOwnerHere(true); compLearnWakeMac(c, ip); }
    if (!wasOnline) {
        JsonDocument ev;
        ev["event"] = "companion_online"; ev["name"] = c.name;
        String out; serializeJson(ev, out);
        wsTell(out);
    }
    JsonDocument d; d["status"] = "ok";
    d["keys"] = kmAutoHash();                 // D-56: 0 - none; the Companion sends the layout again when this is not its own
    compNetFacts(d, via[0] ? (uint32_t)said : ip, in["rt"] | (uint32_t)0, c.onLink);
    compReply(200, d);
}

// D-14: where the board is against where the computer is, named, for the Companion to
// say "This Mac is on X, the board is on Y" instead of "not on this WiFi". The
// computer's network is the saved one whose subnet holds the address the computer says
// it used AND whose router is the computer's router (D-33: a subnet repeats from home to
// home); unknown otherwise - never guessed.
static void compNetFacts(JsonDocument& d, uint32_t computerIp, uint32_t computerRt, bool onLink) {
    JsonObject n = d["net"].to<JsonObject>();
    n["board"] = (wifiConnected && netCurrent >= 0 && netCurrent < netCount) ? netSsid[netCurrent] : String("");
    n["here"] = onLink;
    int k = netOfComputer(computerIp, computerRt, onLink);
    n["computer"] = k >= 0 ? netSsid[k] : String("");
    // Where to look for the board when it has moved to another of these networks and
    // its old address is stale: each saved network's subnet, with its own mask (none
    // for a network whose mask was never recorded). Not secret: no names, no passwords.
    JsonArray subs = n["subnets"].to<JsonArray>();
    for (int i = 0; i < netCount; i++) {
        if (!netNet[i] || !netSmask[i]) continue;
        char sn[40];
        IPAddress a(netNet[i]), m(netSmask[i]);
        snprintf(sn, sizeof(sn), "%u.%u.%u.%u/%u.%u.%u.%u", a[0], a[1], a[2], a[3], m[0], m[1], m[2], m[3]);
        subs.add(sn);
    }
}

// D-14: "Bring the board to this computer's network", from the paired Companion. Signed
// over a fresh challenge like a heartbeat. The board moves to the saved network the
// computer's address is on, by the dashboard's own rule (wifiPreferCore): it asks first
// when someone is using the board right on its network (busy, using) unless force.
static void compBring(const JsonDocument& in, uint32_t ip) {
    uint8_t id[16], chal[16], mac[32], want[32];
    const char* ch = in["chal"] | "";
    const char* via = in["via"] | "";
    const bool force = in["force"] | false;
    IPAddress said;
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(ch, chal, 16) ||
        !comp_hex_parse(in["mac"] | "", mac, 32) || !via[0] || !said.fromString(via) || strlen(via) > 15) {
        compRefuse(400, "bad_request", "Malformed request"); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    CompPaired& c = compPaired[i];
    if (!compChalTake(c, chal)) { compRefuse(401, "stale_chal", "Ask for a new challenge"); return; }
    char msg[160], idh[33];
    comp_hex(id, 16, idh);
    snprintf(msg, sizeof(msg), "bring|%s|%s|%d|%s", idh, via, force ? 1 : 0, ch);
    if (comp_hmac(c.key, msg, want) != 0 || !comp_ct_equal(want, mac, 32)) {
        compRefuse(401, "bad_mac", "The request proof is wrong"); return;
    }
    // D-33: only a network proven to be the computer's (its subnet and its router), never one
    // that merely shares the subnet - at home that was the other home's network, 350 km away.
    int k = netOfComputer((uint32_t)said, in["rt"] | (uint32_t)0, c.onLink);
    if (k < 0) {
        compRefuse(409, "unknown_network", "The board does not know this computer's network: add this computer's WiFi on the dashboard first");
        return;
    }
    JsonDocument d;
    if (wifiConnected && netCurrent >= 0 && netCurrent < netCount && netSsid[netCurrent] == netSsid[k] && c.onLink) {
        d["status"] = "ok"; d["ssid"] = netSsid[k]; d["here"] = true;
        compReply(200, d); return;
    }
    wifiPreferCore(k, true, force, -1, d);
    COM_SERIAL.printf("[COMP] %s asked the board to its network %s\n", c.name, netSsid[k].c_str());
    compReply(200, d);
}

// A paired computer names the board ("name|<id>|<name as hex>|<chal>", HMAC with its pairing key): the same
// trust as "bring". The name is hex in the proof so any character - "|" too - is unambiguous.
bool setBoardName(const String& raw, String& why);
static void compName(const JsonDocument& in, uint32_t ip) {
    uint8_t id[16], chal[16], mac[32], want[32];
    const char* ch = in["chal"] | "";
    const char* nh = in["name_hex"] | "";
    size_t nl = strlen(nh);
    bool hexOnly = true;
    for (size_t k = 0; k < nl; k++) if (!isxdigit((unsigned char)nh[k])) hexOnly = false;
    if (!hexOnly || !comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(ch, chal, 16) ||
        !comp_hex_parse(in["mac"] | "", mac, 32) || nl % 2 || nl > 2 * BOARD_NAME_MAX + 64) {
        compRefuse(400, "bad_request", "Malformed request"); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    CompPaired& c = compPaired[i];
    if (!compChalTake(c, chal)) { compRefuse(401, "stale_chal", "Ask for a new challenge"); return; }
    char idh[33]; comp_hex(id, 16, idh);
    String msg = String("name|") + idh + "|" + nh + "|" + ch;
    if (comp_hmac(c.key, msg.c_str(), want) != 0 || !comp_ct_equal(want, mac, 32)) {
        compRefuse(401, "bad_mac", "The request proof is wrong"); return;
    }
    String name;
    for (size_t k = 0; k + 1 < nl; k += 2) {
        char b[3] = {nh[k], nh[k + 1], 0};
        name += (char)strtol(b, nullptr, 16);
    }
    String why;
    JsonDocument d;
    if (!setBoardName(name, why)) { compRefuse(400, "bad_name", why.c_str()); return; }
    COM_SERIAL.printf("[COMP] %s named the board\n", c.name);
    d["status"] = "ok"; d["name"] = boardName;
    compReply(200, d);
}

// "Which one is this?": its light blinks for 10 s ("blink|<id>|<1 or 0>|<chal>", HMAC with the pairing key). Changes nothing else.
void findMe(bool on);
static void compBlink(const JsonDocument& in) {
    uint8_t id[16], chal[16], mac[32], want[32];
    const char* ch = in["chal"] | "";
    const bool on = in["on"] | false;
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(ch, chal, 16) || !comp_hex_parse(in["mac"] | "", mac, 32)) {
        compRefuse(400, "bad_request", "Malformed request"); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    CompPaired& c = compPaired[i];
    if (!compChalTake(c, chal)) { compRefuse(401, "stale_chal", "Ask for a new challenge"); return; }
    char idh[33]; comp_hex(id, 16, idh);
    String msg = String("blink|") + idh + (on ? "|1|" : "|0|") + ch;
    if (comp_hmac(c.key, msg.c_str(), want) != 0 || !comp_ct_equal(want, mac, 32)) {
        compRefuse(401, "bad_mac", "The request proof is wrong"); return;
    }
    findMe(on);
    JsonDocument d;
    d["status"] = "ok"; d["reply"] = "blink";
    compReply(200, d);
}

// D-56: the layout of the computer this board's USB cable is in, read by its Companion: "keys|<id>|<table>|<name as
// hex>|<chal>", HMAC with the pairing key. An empty table: it types like a US keyboard. The Companion sends it only for
// a board it sees on its own USB; here the cable must have been in for a moment, so a late message from the computer the
// board just left is not taken for the new one's.
static void compKeys(const JsonDocument& in) {
    uint8_t id[16], chal[16], mac[32], want[32];
    const char* ch = in["chal"] | "";
    const char* nh = in["name_hex"] | "";
    const char* map = in["map"] | "";
    const size_t nl = strlen(nh);
    bool hexOnly = true;
    for (size_t k = 0; k < nl; k++) if (!isxdigit((unsigned char)nh[k])) hexOnly = false;
    if (!hexOnly || nl % 2 || nl > 80 || !comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(ch, chal, 16) ||
        !comp_hex_parse(in["mac"] | "", mac, 32)) {
        compRefuse(400, "bad_request", "Malformed request"); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    if (!compChalTake(compPaired[i], chal)) { compRefuse(401, "stale_chal", "Ask for a new challenge"); return; }
    char idh[33]; comp_hex(id, 16, idh);
    const String msg = String("keys|") + idh + "|" + map + "|" + nh + "|" + ch;
    if (comp_hmac(compPaired[i].key, msg.c_str(), want) != 0 || !comp_ct_equal(want, mac, 32)) {
        compRefuse(401, "bad_mac", "The request proof is wrong"); return;
    }
    if (!kmListening()) { compRefuse(409, "not_ready", "The cable was just plugged in: ask again in a moment"); return; }
    String name;
    for (size_t k = 0; k + 1 < nl; k += 2) {
        char b[3] = {nh[k], nh[k + 1], 0};
        const char c = (char)strtol(b, nullptr, 16);
        name += (uint8_t)c < 0x20 || c == 0x7f ? ' ' : c;    // no control characters reach a dashboard or the log
    }
    if (!kmFromCompanion(map, name)) { compRefuse(400, "bad_layout", "That is not a keyboard layout"); return; }
    JsonDocument d;
    d["status"] = "ok";
    d["keys"] = kmAutoHash();
    compReply(200, d);
}

// {op:"home", id, chal, box}: this board becomes the HID-Fi of a home of Minis, asked by a paired computer. The same talk as over the cable,
// each message encrypted and signed for itself (src/mini/tunnel.h): the key of the whole home goes through here. box: own bytes, message, tag, as
// hex; an empty message asks for the answer. The reply carries the next challenge, so that one talk is a handful of requests.
static void compHome(const JsonDocument& in) {
    uint8_t id[16], chal[16], b[hm::T_MAX], m[hm::P_MAX], a[hm::P_MAX];
    const char* box = in["box"] | "";
    const size_t bl = strlen(box);
    if (!comp_hex_parse(in["id"] | "", id, 16) || !comp_hex_parse(in["chal"] | "", chal, 16) || bl % 2 ||
        bl / 2 < hm::T_OWN + hm::TAG || bl / 2 > sizeof(b) || !comp_hex_parse(box, b, bl / 2)) {
        compRefuse(400, "bad_box", "Malformed request"); return;
    }
    const int i = compFindPaired(id);
    if (i < 0) { compRefuse(404, "unknown_pc", "This computer is not paired"); return; }
    CompPaired& c = compPaired[i];
    if (!compChalTake(c, chal)) { compRefuse(401, "stale_chal", "Ask for a new challenge"); return; }
    const int n = hm::unshut(c.key, hm::T_BOARD, chal, b, b + hm::T_OWN, bl / 2 - hm::T_OWN, m);
    if (n < 0) { compRefuse(401, "bad_mac", "The request's proof is wrong"); return; }
    const int k = mini::web(i, m, n, a);
    comp_wipe(m, sizeof(m));
    if (k < 0) { compRefuse(409, "no_minis", "This board cannot work with Minis"); return; }
    uint8_t o[hm::P_MAX + hm::TAG];
    const size_t ol = hm::shut(c.key, hm::T_COMPUTER, chal, b, a, k, o);
    comp_wipe(a, sizeof(a));
    if (!ol) { compRefuse(500, "no_minis", "This board cannot work with Minis"); return; }
    char hx[2 * sizeof(o) + 1], next[33];
    comp_hex(o, ol, hx);
    compChalIssue(c, chal);
    comp_hex(chal, 16, next);
    JsonDocument d;
    d["status"] = "ok"; d["box"] = hx; d["chal"] = next;
    compReply(200, d);
}

static void compOta(const JsonDocument& in, uint32_t ip);   // updates, in ota.h
static void compReset(const JsonDocument& in, uint32_t ip);              // factory reset, in hid_fi.ino
static void compResetRequest(const JsonDocument& in, uint32_t ip);
static void compResetRequestStatus(const JsonDocument& in, uint32_t ip);

// webServer has already buffered the body; this refuses an oversized one before
// any further copy or parse.
void handleCompanionHttp() {
    uint32_t ip = (uint32_t)webServer.client().remoteIP();
    if (!compRateOk(ip)) { compRefuse(429, "rate_limited", "Too many requests"); return; }
    if (authToken.length() == 0) {
        compRefuse(403, "pin_required", "Set an access PIN on the board before sharing a screen"); return;
    }
    if (!webServer.hasArg("plain")) { compRefuse(400, "bad_request", "No body"); return; }
    const String& body = webServer.arg("plain");
    if (body.length() > COMP_BODY_MAX) { compRefuse(413, "bad_request", "Body too large"); return; }
    JsonDocument in;
    if (deserializeJson(in, body)) { compRefuse(400, "bad_request", "Invalid JSON"); return; }
    const char* op = in["op"] | "";
    if      (!strcmp(op, "hello"))  compHello(in, ip);
    else if (!strcmp(op, "state")) {
        uint8_t id[16];
        if (!comp_hex_parse(in["id"] | "", id, 16)) { compRefuse(400, "bad_request", "Malformed id"); return; }
        // A request waiting for a person stays while its computer keeps asking
        // (the app polls every second). Seen live: it expired 2 min after the
        // first ask, before anyone looked at a dashboard, and was never shown.
        // It goes when the app stops asking, or on "Not now"; the code steps
        // after approval keep their fixed timer.
        int pi = compFindPending(id);
        if (pi >= 0 && compPending[pi].phase == CP_PENDING && compPending[pi].ip == ip) compPending[pi].at = millis();
        compReplyState(id);
    }
    else if (!strcmp(op, "reveal")) compReveal(in);
    else if (!strcmp(op, "chal"))   compChal(in);
    else if (!strcmp(op, "beat"))   compBeat(in, ip);
    else if (!strcmp(op, "ota"))    compOta(in, ip);        // hid_fi/ota.h
    else if (!strcmp(op, "bring"))  compBring(in, ip);      // D-14: to the computer's network
    else if (!strcmp(op, "keys"))   compKeys(in);           // D-56: the computer's keyboard layout
    else if (!strcmp(op, "home"))   compHome(in);           // Minis: this board becomes part of a home
    else if (!strcmp(op, "name"))   compName(in, ip);       // a name people recognise
    else if (!strcmp(op, "blink"))  compBlink(in);          // which one is this?
    else if (!strcmp(op, "reset"))  compReset(in, ip);      // docs/FACTORY_RESET.md
    else if (!strcmp(op, "reset_request")) compResetRequest(in, ip);
    else if (!strcmp(op, "reset_request_status")) compResetRequestStatus(in, ip);
    else compRefuse(400, "bad_request", "Unknown op");
}

// ---- dashboard commands, through processCommand (PIN-gated like all others) ----

static bool compIdArg(const JsonDocument& in, uint8_t id[16]) {
    if (comp_hex_parse(in["id"] | "", id, 16)) return true;
    JsonDocument d;
    d["status"] = "error"; d["reply"] = "bad_request"; d["message"] = "id must be 32 lowercase hex digits";
    sendJson(d);
    return false;
}

void handleCompanionList() {
    JsonDocument d;
    d["status"] = "ok"; d["reply"] = "companion_list";
    d["pin_set"] = authToken.length() > 0;
    char hx[33];
    JsonArray pc = d["paired"].to<JsonArray>();
    for (auto& c : compPaired) {
        if (!c.used) continue;
        JsonObject o = pc.add<JsonObject>();
        comp_hex(c.id, 16, hx); o["id"] = hx;
        o["name"] = c.name;
        o["online"] = compOnline(c);
        o["wake"] = c.wmacKnown;          // D-35: the board can send it a Wake-on-LAN packet
        o["voice"] = compOnline(c) && c.voice;   // D-36: its voice page is serving
        if (c.seenAt) {
            o["ip"] = IPAddress(c.ip).toString();
            o["port"] = c.port;
            o["seen_s"] = (millis() - c.seenAt) / 1000;
        }
    }
    JsonArray pe = d["pending"].to<JsonArray>();
    for (auto& p : compPending) {
        if (p.phase == CP_FREE) continue;
        JsonObject o = pe.add<JsonObject>();
        comp_hex(p.id, 16, hx); o["id"] = hx;
        o["name"] = p.name;
        o["state"] = compPhaseStr(p.phase);
        o["ip"] = IPAddress(p.ip).toString();
    }
    sendJson(d);
}

// Two steps, one command. Without "code": approve the request, which makes the
// board's key and lets the app reveal. With "code": the six digits the computer
// shows. Three wrong codes end the attempt.
void handleCompanionPair(const JsonDocument& in) {
    uint8_t id[16];
    if (!compIdArg(in, id)) return;
    JsonDocument d;
    if (authToken.length() == 0) {
        d["status"] = "error"; d["reply"] = "pin_required";
        d["message"] = "Set an access PIN before pairing a computer";
        sendJson(d); return;
    }
    int pi = compFindPending(id);
    if (pi < 0) {
        d["status"] = "error"; d["reply"] = "not_found"; d["message"] = "That computer is no longer asking to pair";
        sendJson(d); return;
    }
    CompPending& p = compPending[pi];
    const char* code = in["code"] | "";
    if (!code[0]) {
        if (p.phase != CP_PENDING) {
            d["status"] = "error"; d["reply"] = "not_ready"; d["message"] = "Already approved";
            sendJson(d); return;
        }
        esp_fill_random(p.bSec, 32);
        esp_fill_random(p.nB, 16);
        if (comp_x25519(p.bSec, nullptr, p.bPub, compRng, nullptr) != 0) {
            compPendingFree(p);
            d["status"] = "error"; d["reply"] = "failed"; d["message"] = "Could not make a key";
            sendJson(d); return;
        }
        p.phase = CP_CONFIRM; p.at = millis();
        d["status"] = "ok"; d["reply"] = "companion_pair"; d["state"] = "confirm";
        sendJson(d); return;
    }
    if (p.phase != CP_CODE_SHOWN) {
        d["status"] = "error"; d["reply"] = "not_ready";
        d["message"] = "The computer has not shown its code yet";
        sendJson(d); return;
    }
    // Exactly six digits.
    bool shape = strlen(code) == 6;
    uint32_t got = 0;
    for (int i = 0; shape && i < 6; i++) {
        if (code[i] < '0' || code[i] > '9') shape = false;
        else got = got * 10 + (uint32_t)(code[i] - '0');
    }
    if (!shape || got != p.code) {
        if (++p.tries >= COMP_CODE_TRIES) {
            uint8_t keepId[16]; memcpy(keepId, p.id, 16);
            char keepName[COMP_NAME_MAX + 1]; memcpy(keepName, p.name, sizeof(keepName));
            uint32_t keepIp = p.ip;
            compPendingFree(p);
            // Kept as "aborted" so the app can tell the user, instead of polling forever.
            p.phase = CP_ABORTED; memcpy(p.id, keepId, 16); memcpy(p.name, keepName, sizeof(keepName));
            p.ip = keepIp; p.at = millis();
            d["status"] = "error"; d["reply"] = "aborted";
            d["message"] = "Wrong code three times. Start pairing again on the computer.";
        } else {
            d["status"] = "error"; d["reply"] = "wrong_code";
            d["message"] = "That is not the code on the computer";
            d["tries_left"] = COMP_CODE_TRIES - p.tries;
        }
        sendJson(d); return;
    }
    int slot = compFindPaired(id);
    if (slot < 0) for (int i = 0; i < COMP_PAIRED_MAX; i++) if (!compPaired[i].used) { slot = i; break; }
    if (slot < 0) {
        d["status"] = "error"; d["reply"] = "full";
        d["message"] = "Four computers are paired already. Remove one first.";
        sendJson(d); return;
    }
    CompPaired& c = compPaired[slot];
    comp_wipe(&c, sizeof(c));
    c.used = true;
    memcpy(c.id, p.id, 16); memcpy(c.key, p.key, 32);
    memcpy(c.name, p.name, sizeof(c.name));
    bool stored = compStore(slot);
    compPendingFree(p);
    if (!stored) {
        compForget(slot);
        d["status"] = "error"; d["reply"] = "failed"; d["message"] = "Could not save the pairing";
        sendJson(d); return;
    }
    d["status"] = "ok"; d["reply"] = "companion_pair"; d["state"] = "paired"; d["name"] = c.name;
    sendJson(d);
}

void handleCompanionUnpair(const JsonDocument& in) {
    uint8_t id[16];
    if (!compIdArg(in, id)) return;
    JsonDocument d;
    int i = compFindPaired(id), pi = compFindPending(id);
    if (pi >= 0) compPendingFree(compPending[pi]);
    if (i >= 0) compForget(i);
    d["status"] = "ok"; d["reply"] = "companion_unpair"; d["removed"] = (i >= 0 || pi >= 0);
    sendJson(d);
}

// A ticket lets one viewer watch for as long as the app keeps its ticket nonce
// (90 s). Refused over serial: serial has no PIN, and the screen is not
// something the cable should be able to open.
void handleScreenTicket(const JsonDocument& in) {
    uint8_t id[16];
    if (!compIdArg(in, id)) return;
    JsonDocument d;
    if (cmdSource == SRC_SERIAL) {
        d["status"] = "error"; d["reply"] = "wifi_only";
        d["message"] = "Screens are only shown on a signed-in dashboard";
        sendJson(d); return;
    }
    if (authToken.length() == 0) {
        d["status"] = "error"; d["reply"] = "pin_required";
        d["message"] = "Set an access PIN before sharing a screen";
        sendJson(d); return;
    }
    int i = compFindPaired(id);
    if (i < 0) { d["status"] = "error"; d["reply"] = "not_found"; d["message"] = "That computer is not paired"; sendJson(d); return; }
    CompPaired& c = compPaired[i];
    if (!compOnline(c)) {
        d["status"] = "error"; d["reply"] = "pc_offline";
        d["message"] = "The companion app on that computer is not running";
        sendJson(d); return;
    }
    // D-36: a ticket names what it is for. "for":"voice" signs "vtk|...", which the Companion takes only on its
    // voice page - a voice ticket seen by someone in the middle can never open the screen.
    bool voice = !strcmp(in["for"] | "", "voice");
    uint8_t vn[16], t[32];
    char vnh[33], th[65], msg[80];
    esp_fill_random(vn, 16);
    comp_hex(vn, 16, vnh);
    snprintf(msg, sizeof(msg), "%s|%s|%s", voice ? "vtk" : "tkt", c.tn, vnh);
    if (comp_hmac(c.key, msg, t) != 0) {
        d["status"] = "error"; d["reply"] = "failed"; d["message"] = "Could not sign a ticket";
        sendJson(d); return;
    }
    comp_hex(t, 32, th);
    d["status"] = "ok"; d["reply"] = "screen_ticket";
    d["id"] = in["id"] | "";
    d["name"] = c.name;
    d["ip"] = IPAddress(c.ip).toString();
    d["port"] = c.port;
    d["fp"] = c.fp;
    d["tn"] = c.tn;
    d["vn"] = vnh;
    d["ticket"] = th;
    d["for"] = voice ? "voice" : "screen";
    sendJson(d);
}
