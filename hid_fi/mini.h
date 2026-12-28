// HID-Fi Mini: this board as a Core of a home. Small battery boards (Minis) speak to it over ESP-NOW, sealed.
// The rules themselves are plain C++ in src/mini/ (copied unchanged from the HID-Fi Mini project, tested there on the
// computer with planted faults); this file only ties them to the board: radio, cable, flash.
//
// What it promises the rest of HID-Fi:
//  - A board that belongs to no home starts nothing: no task, no ESP-NOW, no memory. One flash read at boot, that is all.
//  - loop() never waits for it. Everything runs in a task of its own on core 0; loop() only carries lines of the cable.
//  - Flash is written only while nobody types or moves the pointer (an erase stalls both cores, see otaEnsureErased).
//  - "Kept" is said to the computer only after the book was read back from flash: a Mini removed there stays removed here.
//  - No key ever leaves this board, in no reply and no log.
#pragma once
#include <esp_mac.h>
#include <esp_now.h>
#include <esp_partition.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "src/mini/link.h"
#include "src/mini/seal.h"
#include "src/mini/wire.h"
#include "src/mini/things.h"
#include "src/mini/pair.h"
#include "src/mini/peers.h"
#include "src/mini/book.h"
#include "src/mini/roll.h"

namespace mini {
constexpr int      ENTRIES   = 160;                                   // Minis, their things, buttons
constexpr size_t   PAGE_ROOM = 8 + 8 + ENTRIES * hm::ENTRY + 32;      // home, count and size, entries, hash
constexpr size_t   SECTOR    = 4096;
constexpr uint32_t BOOK_AT[2] = {0x00000, 0x10000}, HOME_AT[2] = {0x20000, 0x21000};   // in the "spare" partition
constexpr uint32_t HOME_MARK = 0x484D4648;                            // "HFMH"
constexpr uint32_t STILL_MS  = 3000;                                  // input this recent means someone is using it (as OTA_IN_USE_MS)
constexpr int      RADIO_PEERS = 16;                                  // ESP-NOW has room for 20; the oldest makes way
constexpr size_t   SECTORS = (PAGE_ROOM + SECTOR - 1) / SECTOR;
using Book = hm::Book<ENTRIES>;

struct Air  { uint8_t mac[6]; uint8_t b[hm::WIRE]; };
struct Key  { uint32_t at; char s[48]; };                              // a shortcut on its way to loop()
struct Line { uint8_t n; uint8_t b[hm::P_MAX]; };                     // n 0: a line that was damaged on its way

// Counters for loop() to read; each is written by the task alone.
struct Seen {
    volatile bool     running = false, home = false, unsaved = false, radio = false;
    volatile int      core = -1, entries = 0, nodes = 0, there = 0, peers = 0;
    volatile uint32_t acts = 0, refused = 0, saves = 0, cableLost = 0, eraseMaxMs = 0, writeMaxUs = 0, answerMaxUs = 0, stackFree = 0, keys = 0, keysLate = 0, keysUnknown = 0;
};
static Seen seen;
static QueueHandle_t airQ = nullptr, inQ = nullptr, outQ = nullptr, keyQ = nullptr;
static SemaphoreHandle_t sent = nullptr, lock = nullptr;             // lock: the book is read and changed by the task, and by a page that asks (Held)
static bool (*isStill)() = nullptr, (*isThere)() = nullptr;
static volatile bool stopNow = false, stopped = false;

static const esp_partition_t* part() {
    static const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spare");
    return p && p->size >= 0x22000 ? p : nullptr;                     // a board with the old table has none: no Minis there
}
static bool blank(uint32_t at, size_t n) {
    uint8_t b[256];
    for (size_t i = 0; i < n; i += sizeof b) {
        if (esp_partition_read(part(), at + i, b, sizeof b) != ESP_OK) return false;
        for (uint8_t v : b) if (v != 0xFF) return false;
    }
    return true;
}
static bool eraseSector(uint32_t at) {
    if (blank(at, SECTOR)) return true;
    const uint32_t t = millis();
    const bool ok = esp_partition_erase_range(part(), at, SECTOR) == ESP_OK;
    if (millis() - t > seen.eraseMaxMs) seen.eraseMaxMs = millis() - t;
    return ok;
}

// Which home this board belongs to: two places, a sector each (pair.h decides which one is valid).
struct HomeStore {
    bool put(int k, const uint8_t* b, size_t n) {
        uint8_t h[8]; hm::Open::w32(h, HOME_MARK); hm::Open::w32(h + 4, n);
        return eraseSector(HOME_AT[k]) && esp_partition_write(part(), HOME_AT[k] + 8, b, n) == ESP_OK &&
               esp_partition_write(part(), HOME_AT[k], h, 8) == ESP_OK;
    }
    size_t get(int k, uint8_t* b, size_t max) {
        uint8_t h[8];
        if (esp_partition_read(part(), HOME_AT[k], h, 8) != ESP_OK || hm::Open::r32(h) != HOME_MARK) return 0;
        const size_t n = hm::Open::r32(h + 4);
        return n && n <= max && esp_partition_read(part(), HOME_AT[k] + 8, b, n) == ESP_OK ? n : 0;
    }
    bool wipe(int k) { return eraseSector(HOME_AT[k]); }
};

static uint64_t rnd() { return (uint64_t)esp_random() << 32 | esp_random(); }
static uint64_t shortOf(const uint8_t* k) { return hm::r64(k) | 1; }  // link.h's stand-in; wire.h does the real proving

static void onAir(const esp_now_recv_info_t* i, const uint8_t* d, int n) {
    if (n != (int)hm::WIRE) return;
    Air a; memcpy(a.mac, i->src_addr, 6); memcpy(a.b, d, hm::WIRE);
    xQueueSend(airQ, &a, 0);
}
static void onSent(const esp_now_send_info_t*, esp_now_send_status_t) { xSemaphoreGive(sent); }

struct Core {
    HomeStore store; hm::Plug<HomeStore> plug{store};
    hm::Target target; hm::Peers peers; Book book; hm::Roll roll;
    uint8_t page[PAGE_ROOM];                                          // what is on its way to flash
    uint8_t macs[RADIO_PEERS][6]; int nMacs = 0, oldest = 0;
    uint32_t saves = 0, said = 0, sumAt = 0, saveAt = 0, gaveAt = 0, stepAt = 0, checkAt = 0;
    int giving = -1, saveStep = -1, savePlace = 0; size_t saveSize = 0; uint64_t savingSum = 0;
    bool on = false;

    // ---- the radio
    bool radioUp() {
        if (esp_now_init() != ESP_OK) return seen.radio = false;
        esp_now_register_recv_cb(onAir); esp_now_register_send_cb(onSent);
        nMacs = oldest = 0;
        return seen.radio = true;
    }
    void put(const uint8_t* mac, const uint8_t* b) {
        if (!esp_now_is_peer_exist(mac)) {
            uint8_t* place = nMacs < RADIO_PEERS ? macs[nMacs++] : macs[oldest];
            if (seen.peers == RADIO_PEERS) { esp_now_del_peer(place); oldest = (oldest + 1) % RADIO_PEERS; }
            memcpy(place, mac, 6); seen.peers = nMacs;
            esp_now_peer_info_t e = {}; memcpy(e.peer_addr, mac, 6); e.ifidx = WIFI_IF_STA; esp_now_add_peer(&e);
            esp_now_rate_config_t r = {}; r.rate = WIFI_PHY_RATE_6M; r.phymode = WIFI_PHY_MODE_11G; esp_now_set_peer_rate_config(mac, &r);
        }
        xSemaphoreTake(sent, 0);
        if (esp_now_send(mac, b, hm::WIRE) == ESP_OK) xSemaphoreTake(sent, pdMS_TO_TICKS(60));
    }
    void heard(const Air& a) {
        const uint32_t t = micros(); hm::Open o; hm::Frame f, answer; bool act = false, back; const hm::Entry* e;
        if (!on) return;
        if (!o.get(a.b, hm::WIRE) || o.node < 1 || o.node > 47 || !(e = book.find(hm::P_NODE, o.node)) || e->gone ||
            !hm::fromWire(e->d, a.b, hm::WIRE, f)) { seen.refused++; return; }
        f.tag = hm::sign(target.key[f.node], f);
        if (f.type == hm::HELLO && f.core == target.id) { answer = target.here(f, millis()); back = true; }
        else back = target.take(f, millis(), act, answer);
        if (act) {
            seen.acts++; roll.heard({f.node, f.start, f.num, f.body, 0}, millis(), true);
            target.tell(press(f), answer);
        }
        if (back) { uint8_t w[hm::WIRE]; if (hm::toWire(e->d, answer, ++said, w)) put(a.mac, w); }
        if (micros() - t > seen.answerMaxUs) seen.answerMaxUs = micros() - t;
    }

    // What the button does here. The keys themselves are pressed by loop(), which owns the keyboard.
    uint8_t press(const hm::Frame& f) {
        const char* s = book.shortcut(f.node, f.body >> 28, (int32_t)(f.body << 8) >> 8, target.id);
        if (!s) {                                                     // nothing to press, or another Core's: then the Mini asks that one itself
            const int c = book.keyCore(f.node, f.body >> 28, (int32_t)(f.body << 8) >> 8);
            return c < 0 ? hm::DID : hm::ASK_CORE + c;
        }
        if (!isThere()) return hm::NOT_THERE;
        // Its age counts from the press, not from its arrival: both waits together are never more than FRESH_MS.
        const uint32_t now = millis(); const int32_t age = (int32_t)((uint32_t)(target.awake(now) >> 4) - f.when) * 16;
        Key k; k.at = now - (age > 0 ? age : 0); strlcpy(k.s, s, sizeof k.s);
        return xQueueSend(keyQ, &k, 0) == pdTRUE ? hm::DID : hm::TOO_MANY;
    }

    // ---- the cable: messages between the computer and this Core, sealed as between Cores
    void cable(const uint8_t* b, size_t n) {
        if (!n || n + 1 > hm::P_MAX) return;
        Line l; l.n = n + 1; l.b[0] = hm::CARRY; memcpy(l.b + 1, b, n);
        if (xQueueSend(outQ, &l, 0) != pdTRUE) seen.cableLost++;      // the sums are told again: it heals
    }
    void tell(char what, uint64_t v) {
        static uint8_t w[hm::PEER_WIRE]; uint8_t m[9]; m[0] = what; hm::w64(m + 1, v);
        cable(w, peers.say(m, 9, millis(), w));
    }
    void carried(const uint8_t* b, size_t n) {
        static uint8_t back[hm::PEER_WIRE], x[hm::PEER_MOST]; size_t bn, xn;
        if (!on) return;
        const auto g = peers.take(b, n, millis(), rnd(), back, bn, x, xn);
        if (bn) cable(back, bn);
        if (g == hm::Peers::ASKED) sumAt = millis() + 40;
        if (g != hm::Peers::NEWS) return;
        if (x[0] == 'B' && xn == 1 + hm::ENTRY) {
            if (book.merge(Book::get(x + 1))) { keys(); sumAt = millis() + 60; saveAt = millis() + 400; }
        } else if (x[0] == 'S' && xn == 9) {
            const uint64_t mine = book.sum();
            if (hm::r64(x + 1) != mine) { if (giving < 0 && millis() - gaveAt > 1000) giving = 0; }
            else if (!book.changed && saveStep < 0) tell('K', mine);
            sumAt = millis() + 30;
        }
    }
    void give() {                                                     // one entry at a time: the radio is served between them
        if (giving < 0 || uxQueueSpacesAvailable(outQ) < 5) return;
        if (giving >= book.n) { giving = -1; gaveAt = millis(); sumAt = millis(); return; }
        static uint8_t w[hm::PEER_WIRE]; uint8_t m[1 + hm::ENTRY]; m[0] = 'B'; Book::put(book.e[giving++], m + 1);
        cable(w, peers.say(m, sizeof m, millis(), w));
    }

    // ---- the book in flash: [home 8][book.h's page], two places in turn
    void keys() {                                                     // a removed node has no key from this moment on
        int live = 0;
        for (int i = 1; i < 48; i++) {
            const hm::Entry* e = book.find(hm::P_NODE, i); const bool h = e && !e->gone; live += h;
            target.pair(i, h ? shortOf(e->d) : 0);
            if (roll.n[i].paired != h) roll.pair(i, h);
        }
        seen.nodes = live; seen.entries = book.n;
    }
    bool readPlace(int k, uint32_t& count) {
        return esp_partition_read(part(), BOOK_AT[k], page, PAGE_ROOM) == ESP_OK && !memcmp(page, plug.p.home, 8) &&
               Book::good(page + 8, PAGE_ROOM - 8, count);
    }
    void load(uint8_t me) {
        book.begin(me); saves = 0; int best = -1; uint32_t c = 0;
        for (int k = 0; k < 2; k++) if (readPlace(k, c) && c >= saves) { saves = c; best = k; }
        if (best >= 0 && readPlace(best, c)) book.load(page + 8);
        book.changed = false; saveStep = -1; saveAt = 0; giving = -1;
        // What another home left here is never used, and it goes: an empty book is written over both places.
        for (int k = 0; k < 2; k++) if (!readPlace(k, c) && !blank(BOOK_AT[k], SECTORS * SECTOR)) { book.changed = true; saveAt = millis() + 400; }
        seen.saves = saves;
    }
    void saveTick(bool still) {
        if (saveStep < 0) {
            if (!saveAt || (int32_t)(millis() - saveAt) < 0) return;
            saveAt = 0; if (!book.changed) return;
            memcpy(page, plug.p.home, 8);
            const size_t z = book.pack(saves + 1, page + 8, PAGE_ROOM - 8);
            if (!z) return;
            saveSize = z + 8; savePlace = (saves + 1) % 2; savingSum = book.sum(); book.changed = false; saveStep = 0; stepAt = millis();
        }
        if (!still || (int32_t)(millis() - stepAt) < 0) return;
        stepAt = millis() + 20;                                       // never two stalls back to back
        if (saveStep < (int)SECTORS) {                                // every sector, also those the new book does not need
            if (!eraseSector(BOOK_AT[savePlace] + saveStep * SECTOR)) { again(); return; }
            saveStep++; return;
        }
        const size_t at = (saveStep - SECTORS) * 1024;
        if (at < saveSize) {
            const uint32_t t = micros();
            if (esp_partition_write(part(), BOOK_AT[savePlace] + at, page + at, min((size_t)1024, saveSize - at)) != ESP_OK) { again(); return; }
            if (micros() - t > seen.writeMaxUs) seen.writeMaxUs = micros() - t;
            saveStep++; return;
        }
        uint32_t c = 0; const bool good = readPlace(savePlace, c) && c == saves + 1;
        if (!good) { again(); return; }
        saves++; seen.saves = saves; saveStep = -1;
        if (book.changed) { saveAt = millis(); return; }
        // The other place still holds something of another home: once more, there.
        uint32_t o; if (!readPlace(!savePlace, o) && !blank(BOOK_AT[!savePlace], SECTORS * SECTOR)) { book.changed = true; saveAt = millis(); return; }
        tell('K', savingSum);
    }
    void clearBook() { for (uint32_t a : BOOK_AT) for (size_t i = 0; i < SECTORS; i++) if (!blank(a + i * SECTOR, SECTOR)) { eraseSector(a + i * SECTOR); vTaskDelay(pdMS_TO_TICKS(20)); } }
    void again() { saveStep = -1; book.changed = true; saveAt = millis() + 5000; }

    // What a start does, also when the cable has given another home.
    void wake() {
        plug.changed = false; plug.load(); on = false; seen.home = false; seen.core = -1;
        if (!plug.has || plug.p.node < 48) { clearBook(); seen.nodes = seen.entries = 0; return; }   // given up over the cable: nothing of the home stays
        const uint8_t id = plug.p.node - 48;
        load(id); peers.start(id, plug.p.key, rnd(), millis()); target.start(id, rnd(), millis()); roll.start(millis());
        for (auto& k : target.key) k = 0;
        keys(); if (!seen.radio) radioUp(); seen.core = id; seen.home = on = true;
    }
    void line(const Line& l) {
        if (l.n > 1 && l.b[0] == hm::CARRY) { carried(l.b + 1, l.n - 1); return; }
        Line o; o.n = plug.take(l.b, l.n ? l.n : -1, o.b); xQueueSend(outQ, &o, pdMS_TO_TICKS(200));
        if (plug.changed) wake();
    }
    void tick(bool still) {
        Air a; Line l;
        const bool some = xQueueReceive(airQ, &a, pdMS_TO_TICKS(2)) == pdTRUE;
        xSemaphoreTake(lock, portMAX_DELAY);
        if (some) do heard(a); while (xQueueReceive(airQ, &a, 0) == pdTRUE);
        rest(still, l);
        xSemaphoreGive(lock);
    }
    void rest(bool still, Line& l) {
        if (xQueueReceive(inQ, &l, 0) == pdTRUE) line(l);
        give();
        if (on && sumAt && (int32_t)(millis() - sumAt) >= 0) { sumAt = 0; tell('S', book.sum()); }
        if (on) saveTick(still);
        seen.unsaved = book.changed || saveStep >= 0;
        if (millis() - checkAt < 1000) return;
        checkAt = millis(); int there = 0;
        for (int i = 1; i < 48; i++) there += roll.n[i].paired && roll.seen(i, millis()) == hm::THERE;
        seen.there = there; seen.stackFree = uxTaskGetStackHighWaterMark(nullptr);
        esp_now_peer_num_t n; if (on && esp_now_get_peer_num(&n) != ESP_OK) radioUp();   // WiFi was taken down and up again
    }
};
static Core* core = nullptr;

static void task(void*) {
    xSemaphoreTake(lock, portMAX_DELAY); core->plug.load(); core->wake(); xSemaphoreGive(lock);
    while (!stopNow) core->tick(isStill());
    if (seen.radio) esp_now_deinit();
    stopped = true; vTaskDelete(nullptr);
}
static bool start() {
    if (seen.running) return true;
    if (!part()) return false;
    void* m = heap_caps_malloc(sizeof(Core), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!m) return false;                                             // no PSRAM: 60 KB of the inner memory are not ours to take
    core = new (m) Core();
    airQ = xQueueCreate(24, sizeof(Air)); inQ = xQueueCreate(12, sizeof(Line)); outQ = xQueueCreate(12, sizeof(Line)); keyQ = xQueueCreate(8, sizeof(Key)); sent = xSemaphoreCreateBinary(); lock = xSemaphoreCreateMutex();
    if (!lock || !airQ || !inQ || !outQ || !keyQ || !sent) return false;
    esp_read_mac(core->plug.mac, ESP_MAC_WIFI_STA);
    return seen.running = xTaskCreatePinnedToCore(task, "mini", 8192, nullptr, 3, nullptr, 0) == pdPASS;
}

// ---- what hid_fi.ino calls, all from loop()'s task
static void begin(bool (*still)(), bool (*there)()) {
    isStill = still; isThere = there; if (!part()) return;
    HomeStore s; uint8_t b[hm::Paired::MAX + 4];
    if (s.get(0, b, sizeof b) || s.get(1, b, sizeof b)) start();
}
// The cable. A Mini line begins with 'H', a command with '{'. Taken as it comes, never waited for: a line of 400
// characters needs 35 ms, and the pointer does not wait that long. true: the characters were ours.
static bool cableIn(HardwareSerial& s) {
    static hm::Lines lines; static bool inside = false; static uint32_t at = 0;
    if (inside && millis() - at > 1000) { inside = false; lines = hm::Lines(); }
    if (!inside) { if (!s.available() || s.peek() != 'H') return false; inside = true; }
    while (s.available()) {
        at = millis(); const char c = s.read(); const int n = lines.take(c);
        if (n) {
            if (start()) { Line l; l.n = n > 0 ? n : 0; if (n > 0) memcpy(l.b, lines.b, n); if (xQueueSend(inQ, &l, 0) != pdTRUE) seen.cableLost++; }
            memset(&lines, 0, sizeof lines);
        }
        if (c == '\n') { inside = false; break; }
    }
    return true;
}
static void cableOut(HardwareSerial& s) {
    Line l; char t[hm::P_LINE + 1];
    if (!outQ || xQueuePeek(outQ, &l, 0) != pdTRUE || s.availableForWrite() < 2 * (l.n + 4) + 6) return;
    xQueueReceive(outQ, &l, 0); t[0] = '\n'; s.write((const uint8_t*)t, 1 + hm::toLine(l.b, l.n, t + 1));
}
// The next shortcut to press, if the keyboard is free. One that had to wait too long (a text was typing) is never pressed:
// nobody expects a key seconds after the button.
static const char* nextKey(bool free) {
    static Key k;
    while (keyQ && xQueuePeek(keyQ, &k, 0) == pdTRUE) {
        const bool late = millis() - k.at > hm::FRESH_MS;
        if (!late && !free) return nullptr;
        xQueueReceive(keyQ, &k, 0);
        if (!late) return k.s;
        seen.keysLate++;
    }
    return nullptr;
}
// ---- for the dashboard: all from loop(), which waits a few milliseconds at most; busy: ask again
struct Held {
    const bool ok;
    Held() : ok(seen.home && core && xSemaphoreTake(lock, pdMS_TO_TICKS(8)) == pdTRUE) {}
    ~Held() { if (ok) xSemaphoreGive(lock); }
};
static const char* kindOf(uint8_t w) {
    static const char* const K[] = {"?", "mic", "button", "switch", "light", "number", "text", "speaker"};
    return w < hm::WHAT_END ? K[w] : K[0];
}
constexpr int PER_PAGE = 6;                                           // a home of 47 does not go through one answer: it would hold loop()
static void list(JsonDocument& d, int from) {
    Book& b = core->book; const uint32_t now = millis(); int next = 0, n = 0;
    d["core"] = core->target.id; d["unsaved"] = (bool)seen.unsaved; d["total"] = (int)seen.nodes;
    d["blind"] = core->roll.blind(now);                               // all silent at once: that is this board's radio, not theirs
    JsonArray a = d["nodes"].to<JsonArray>();
    for (int i = max(1, from); i < 48; i++) {
        const hm::Entry* e = b.find(hm::P_NODE, i);
        if (!e || e->gone) continue;
        if (n++ == PER_PAGE) { next = i; break; }
        static const char* const S[] = {"unknown", "there", "silent", "away"};
        JsonObject o = a.add<JsonObject>(); const auto& r = core->roll.n[i];
        o["node"] = i; o["name"] = (const char*)e->d + 32; o["room"] = (const char*)e->d + 56; o["is"] = S[core->roll.seen(i, now)];
        if (r.ever) o["ago"] = (now - r.seen) / 1000;
        JsonArray ts = o["things"].to<JsonArray>();
        for (int t = 0; t < hm::MAX_THINGS; t++) {
            const hm::Entry* x = b.find(hm::P_THING, i << 4 | t); hm::Thing g;
            if (!x || !hm::sound(*x) || !hm::thingOf(*x, g)) continue;
            JsonObject q = ts.add<JsonObject>(); q["no"] = t; q["kind"] = kindOf(g.what); q["name"] = (const char*)g.name;
            int32_t v; if (g.what != hm::BUTTON && core->roll.value(i, t, v)) { q["value"] = v; q["to"] = g.to; if (g.scale) q["scale"] = g.scale; }
            const int c = g.what == hm::BUTTON ? b.keyCore(i, t, 1) : -1;
            if (c >= 0) { q["keys"] = b.shortcut(i, t, 1, c); q["core"] = c; }
        }
    }
    if (next) d["next"] = next;
}
static void changed() { core->keys(); core->sumAt = millis(); core->saveAt = millis() + 400; seen.unsaved = true; }
// nullptr: done. Otherwise what is wrong, for a person.
static const char* rename(int node, const char* name, const char* room) {
    const hm::Entry* e = core->book.find(hm::P_NODE, node); uint8_t d[80] = {};
    if (!e || e->gone) return "This Mini is not in the home any more";
    if (!*name) return "It needs a name";
    if (strlen(name) > hm::NAME || strlen(room) > hm::NAME) return "Too long: 23 letters at most, fewer in some scripts";
    memcpy(d, e->d, 32); strcpy((char*)d + 32, name); strcpy((char*)d + 56, room);
    if (!core->book.write(hm::P_NODE, node, d, 80)) return "This name cannot be used";
    changed(); return nullptr;
}
static const char* bind(int node, int no, const char* s) {            // s empty: the button presses nothing any more
    const hm::Entry* x = no >= 0 && no < hm::MAX_THINGS ? core->book.find(hm::P_THING, node << 4 | no) : nullptr; hm::Thing g;
    if (!x || !hm::thingOf(*x, g) || g.what != hm::BUTTON) return "This Mini has no such button";
    if (!*s) core->book.remove(hm::P_KEY, node << 4 | no);
    else if (!core->book.bindKey(node, no, core->target.id, s)) return "This shortcut cannot be used";
    changed(); return nullptr;
}
static const char* removeNode(int node) {
    if (!core->book.remove(hm::P_NODE, node)) return "This Mini is not in the home any more";
    changed(); return nullptr;
}
static bool needsRadio() { return seen.home && seen.nodes > 0; }      // a sleeping radio does not hear a Mini
static void forget() {                                                // factory reset: the home, its keys, the names of its rooms
    if (!part()) return;
    if (seen.running) {
        stopNow = true; for (int i = 0; i < 300 && !stopped; i++) delay(10);
        if (!stopped) return;                                         // never free what a task still uses; the caller sees home still true
        heap_caps_free(core); core = nullptr;
        vQueueDelete(airQ); vQueueDelete(inQ); vQueueDelete(outQ); vQueueDelete(keyQ); vSemaphoreDelete(sent); vSemaphoreDelete(lock); airQ = inQ = outQ = keyQ = nullptr; sent = lock = nullptr;
        stopNow = stopped = false;
    }
    for (uint32_t a : HOME_AT) eraseSector(a);
    for (uint32_t a : BOOK_AT) for (size_t i = 0; i < SECTORS; i++) eraseSector(a + i * SECTOR);
    seen.~Seen(); new (&seen) Seen();
}
}  // namespace mini
