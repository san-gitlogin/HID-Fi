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
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/idf_additions.h>
#include "mini_net.h"
#include "mini_speech.h"
#include "src/mini/link.h"
#include "src/mini/seal.h"
#include "src/mini/wire.h"
#include "src/mini/things.h"
#include "src/mini/pair.h"
#include "src/mini/peers.h"
#include "src/mini/book.h"
#include "src/mini/roll.h"
#include "src/mini/sound.h"
#include "src/mini/many.h"
#include "src/mini/ladder.h"
#include "src/mini/phrases.h"
#include "src/mini/courier.h"
#include "src/mini/maker.h"
#include "src/mini/sign.h"
#include "src/mini/nearby.h"
#include "src/mini/stock.h"

namespace mini {
constexpr int ENTRIES = hm::WHOLE_HOME;                         // Minis, their things, buttons
constexpr size_t PAGE_ROOM = 8 + 8 + ENTRIES * hm::ENTRY + 32;  // home, count and size, entries, hash
constexpr size_t SECTOR = 4096;
// In the "spare" partition: the speech model first (its library opens a partition by name and wants to find it at the beginning),
// the home behind it.
constexpr uint32_t BOOK_AT[2] = {0x2C0000, 0x2D0000}, HOME_AT[2] = {0x2E0000, 0x2E1000};  // in the "spare" partition
constexpr uint32_t HOME_MARK = 0x484D4648;                                                // "HFMH"
constexpr uint32_t STILL_MS = 3000;  // input this recent means someone is using it (as OTA_IN_USE_MS)
constexpr int RADIO_PEERS = 16;      // ESP-NOW has room for 20; the oldest makes way
constexpr size_t SECTORS = (PAGE_ROOM + SECTOR - 1) / SECTOR;
static_assert(BOOK_AT[0] + SECTORS * SECTOR <= BOOK_AT[1] && BOOK_AT[1] + SECTORS * SECTOR <= HOME_AT[0],
              "the home's book does not fit where it is kept");
using Book = hm::Book<ENTRIES>;

struct Air {
    uint8_t mac[6];
    uint16_t n;
    uint8_t b[max(max(hm::S_WIRE, hm::ASK_WIRE), hm::WIRE)];
};  // a press and its answers, or 20 ms of sound
struct Key {
    uint32_t at;
    char s[48];
};  // a shortcut on its way to loop()
struct Line {
    uint8_t n;
    uint8_t b[hm::P_MAX];
    uint8_t from = 0;
};  // from 0: the cable; else a paired computer over WiFi (tunnel.h).
    // n 0: a line that was damaged on its way

// Counters for loop() to read; each is written by the task alone.
struct Seen {
    volatile bool running = false, home = false, unsaved = false, radio = false;
    volatile int core = -1, entries = 0, nodes = 0, there = 0, peers = 0;
    volatile uint32_t acts = 0, refused = 0, saves = 0, cableLost = 0, sentLost = 0, pieces = 0, piecesLost = 0, eraseMaxMs = 0,
                      writeMaxUs = 0, answerMaxUs = 0, stackFree = 0, keys = 0, keysLate = 0, keysUnknown = 0, sound = 0,
                      soundLost = 0, nobody = 0, airFull = 0, orders = 0, ordersDone = 0, passedOn = 0, notYours = 0, errands = 0;
    volatile int model = 0;  // the speech model on its way here, in percent; 100: it has come
    volatile int earIs = 0, earThings = 0, phrases = 0, phrasesMade = 0, phrasesLeft = 0, hearMsMax = 0, hearMsAll = 0,
                 hearChunks = 0, surePct = 0, halves = 0, elsewhere = 0, earAt = 0, earSpoke = 0, earLetters = 0,
                 earMore = 0;  // this board's own ear
    volatile int lastEnd = 0;  // how the last errand ended (ladder.h Ended)
    volatile uint32_t tasks =
        0;  // how often a computer said "working" or "asking" at a Mini's light: the open pages look at that conversation
    volatile int program = 0;          // a new one for the Minis: 0 none, 1 coming, 2 here and nobody needs it, 3 going out
    volatile int lines = 0, ears = 0;  // computers on the WiFi line; those that take sound
};
static Seen seen;
static QueueHandle_t airQ = nullptr, inQ = nullptr, outQ = nullptr, keyQ = nullptr,
                     webQ = nullptr;  // webQ: the one newest answer for a computer over WiFi
static SemaphoreHandle_t sent = nullptr,
                         lock = nullptr;  // lock: the book is read and changed by the task, and by a page that asks (Held)
static bool (*isStill)() = nullptr, (*isThere)() = nullptr;
static volatile bool stopNow = false, stopped = false;

static const esp_partition_t* part() {
    static const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spare");
    return p && p->size >= 0x2E2000 ? p : nullptr;  // a board with the old table has none: no Minis there
}
static bool blank(uint32_t at, size_t n) {
    uint8_t b[256];
    for (size_t i = 0; i < n; i += sizeof b) {
        if (esp_partition_read(part(), at + i, b, sizeof b) != ESP_OK) return false;
        for (uint8_t v : b)
            if (v != 0xFF) return false;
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
        uint8_t h[8];
        hm::Open::w32(h, HOME_MARK);
        hm::Open::w32(h + 4, n);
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
    if (n != (int)hm::WIRE && n != (int)hm::S_WIRE && n != (int)hm::ASK_WIRE) return;
    static Air a;  // the WiFi task alone comes here
    memcpy(a.mac, i->src_addr, 6);
    a.n = n;
    memcpy(a.b, d, n);
    if (xQueueSend(airQ, &a, 0) != pdTRUE) seen.airFull++;
}
static volatile bool took = false;  // the last one confirmed what was sent to it
static void onSent(const esp_now_send_info_t*, esp_now_send_status_t s) {
    took = s == ESP_NOW_SEND_SUCCESS;
    xSemaphoreGive(sent);
}

// The WiFi line to a computer of this home (peers.h LINE): sealed messages between Core and computer, each with its length
// before it, and nothing else: nobody is paired over it. Whoever connects and proves nothing is sent away after FIVE seconds.
struct Net {
    static constexpr int MOST = 3;
    static constexpr size_t OUT = 48 * 1024;
    static constexpr uint32_t PROVE_MS = 5000, IDLE_MS = 30000;
    struct One {
        int fd = -1;
        bool proven = false;
        uint32_t since = 0, heard = 0, voice = 0;
        bool ears = false;
        uint8_t in[2 + hm::PEER_WIRE];
        size_t have = 0;
        uint8_t* out = nullptr;
        size_t head = 0, held = 0;
    } c[MOST];
    int door = -1;
    uint32_t triedAt = 0;
    void open(uint32_t now) {  // again and again: WiFi may come later
        if (door >= 0 || (triedAt && now - triedAt < 2000)) return;
        triedAt = hm::stamp(now);
        door = mininet_door(hm::LINE);
    }
    void drop(One& o) {
        if (o.fd >= 0) mininet_close(o.fd);
        o.fd = -1;
        o.proven = o.ears = false;
        o.have = o.head = o.held = 0;
        heap_caps_free(o.out);
        o.out = nullptr;
    }
    void shut() {
        for (auto& o : c) drop(o);
        if (door >= 0) mininet_close(door);
        door = -1;
    }
    void visitors(uint32_t now) {
        const int fd = mininet_visitor(door);
        if (fd < 0) return;
        One* at = nullptr;
        for (auto& o : c)
            if (o.fd < 0) at = &o;
        if (!at)
            for (auto& o : c)
                if (!o.proven && (!at || o.since - at->since > 0x7FFFFFFF))
                    at = &o;  // full: the oldest that has proven nothing makes way, never a computer of this home
        if (!at) {
            mininet_close(fd);
            return;
        }
        drop(*at);
        at->out = (uint8_t*)heap_caps_malloc(OUT, MALLOC_CAP_SPIRAM);
        if (!at->out) {
            mininet_close(fd);
            return;
        }
        at->fd = fd;
        at->since = at->heard = now;
    }
    void put(One& o, const uint8_t* b, size_t n) {  // a message goes out whole or not at all
        if (o.fd < 0 || !n) return;
        if (o.held + n + 2 > OUT) {
            seen.soundLost++;
            return;
        }
        const uint8_t h[2] = {(uint8_t)n, (uint8_t)(n >> 8)};
        auto add = [&](const uint8_t* p, size_t k) {
            for (size_t i = 0; i < k;) {
                const size_t at = (o.head + o.held) % OUT, m = min(k - i, OUT - at);
                memcpy(o.out + at, p + i, m);
                o.held += m;
                i += m;
            }
        };
        add(h, 2);
        add(b, n);
    }
    void push(One& o) {
        while (o.held) {
            const int g = mininet_put(o.fd, o.out + o.head, min(min(o.held, OUT - o.head), (size_t)2920));
            if (g < 0) drop(o);
            if (g <= 0) return;
            o.head = (o.head + g) % OUT;
            o.held -= g;
        }
    }
    template <class F> void tick(uint32_t now, F got) {
        open(now);
        if (door < 0) return;
        visitors(now);
        int n = 0, e = 0;
        for (auto& o : c) {
            for (int k = 0; o.fd >= 0 && k < 8; k++) {
                const size_t want = o.have < 2 ? 2 - o.have : 2 + (o.in[0] | o.in[1] << 8) - o.have;
                const int g = mininet_get(o.fd, o.in + o.have, want);
                if (g < 0) {
                    drop(o);
                    break;
                }
                if (!g) break;
                o.have += g;
                const size_t len = o.in[0] | o.in[1] << 8;
                if (o.have >= 2 && (!len || len > hm::PEER_WIRE)) {
                    drop(o);
                    break;
                }
                if (o.have >= 2 && o.have == 2 + len) {
                    o.have = 0;
                    got(o, o.in + 2, len);
                }
            }
            now = millis();  // not the time from before the messages: `heard` would lie ahead of it, and the difference is then
                             // 49 days
            if (o.fd >= 0 && now - (o.proven ? o.heard : o.since) > (o.proven ? IDLE_MS : PROVE_MS)) drop(o);
            if (o.ears && now - o.voice > hm::VOICE_MS) o.ears = false;
            if (o.fd >= 0) push(o);
            n += o.fd >= 0 && o.proven;
            e += o.fd >= 0 && o.ears;
        }
        seen.lines = n;
        seen.ears = e;
    }
};

// This board's own ear: whole sentences made from the home's names (phrases.h), for when no computer is there. A task of its
// own, the least important one on core 0: radio, WiFi and the pages come first.
static volatile int earFrom = -2;  // where its ear begins, in pieces of 20 ms from the moment the Mini noticed the call
struct Own {
    enum { NOTHING, HEARING, DONE_ };
    hm::PhraseList list;
    hm::Meaning meaning, mine;
    hm::Thing th[200], now[200];
    uint16_t ids[200], nowIds[200];
    int things = 0, nowThings = 0;
    volatile uint32_t dirtyAt = 0;  // the last change of a name
    volatile bool ready = false, dirty = true, works = false;
    volatile int state = NOTHING;
    int node = 0;
    uint32_t call = 0;
    int at = 0;
    volatile uint32_t alive = 0;
    volatile int found = -2;
    char said[hm::PHRASE] = "";
    hm::GoesOn more;
    bool known = false;  // known: a sentence was recognised; does the person go on?
};
struct Core {
    Own own;
    Net net;
    Net::One* via = nullptr;  // via: where the message just being read came from; none: the cable
    bool cableToo = false;    // a computer has spoken over the cable since the start
    struct Voice {
        hm::Ear ear;
        uint8_t key[hm::KEY];
        bool have = false;
        hm::Errand er;
        int16_t* tape = nullptr;
        uint8_t* packed = nullptr;  // behind it, the same as it came (pack.h): so it goes on to a computer
        uint16_t from = 0, n = 0, sent = 0, pre = 0;
        hm::Loudness loud;   // of this call, to tell whether another Mini hears the same voice
        uint64_t apart = 0;  // compared with these already: not the same
    } voice[48];  // tape: the sentence being said, in PSRAM only as long as the errand lasts (ladder.h). from: place of its first
                  // piece
    static constexpr int TAPES = 3;
    int tapes = 0;  // so many people may speak at the same time; half a megabyte each
    struct Did {
        uint32_t id = 0;
        uint8_t node = 0, thing = 0, r = 0, told = 0;
    } did[12];
    int didAt = 0;
    uint32_t pageId = 0;  // what became of the orders from a page: the page asks for it (mini_list)
    struct Where {
        uint8_t mac[6];
        bool known = false;
    } where[48];  // the radio address a node last proved itself from
    hm::Many<> many;
    struct Asked {
        uint32_t mine = 0, theirs = 0, call = 0;
        uint8_t speaker = 0, thing = 0;
        bool page = false;
    } asked[60];  // orders of the computers; mine: many's number
    HomeStore store;
    hm::Plug<HomeStore> plug{store};
    hm::Target target;
    hm::Peers peers;
    Book book;
    hm::Roll roll;
    uint8_t page[PAGE_ROOM];  // what is on its way to flash
    uint8_t macs[RADIO_PEERS][6];
    int nMacs = 0, oldest = 0;
    uint32_t saves = 0, said = 0, sumAt = 0, saveAt = 0, gaveAt = 0, stepAt = 0, checkAt = 0;
    int giving = -1, saveStep = -1, savePlace = 0;
    size_t saveSize = 0;
    uint64_t savingSum = 0;
    bool on = false;

    // ---- the speech model of this board's own ear (stock.h): a computer brings it, once. Only while no ear is at work with one
    struct Model {
        struct Flash {
            uint32_t ms() { return millis(); }
            bool erase(uint32_t at) { return esp_partition_erase_range(part(), at, SECTOR) == ESP_OK; }
            bool write(uint32_t at, const uint8_t* x, size_t n) { return esp_partition_write(part(), at, x, n) == ESP_OK; }
            bool read(uint32_t at, void* x, size_t n) { return esp_partition_read(part(), at, x, n) == ESP_OK; }
        } flash;
        hm::Stock<Flash>* s = nullptr;
        uint32_t saidAt = 0;
        // No model there. Not when the ear cannot start with the one it has (3: no memory, 4): writing it anew at every start
        // would cure nothing and wear the flash out
        static bool free() { return seen.earIs == 1; }
        void drop() {
            heap_caps_free(s);
            s = nullptr;
        }
        void offered(const uint8_t* x) {
            if (!free()) return;
            if (!s) {
                void* m = heap_caps_malloc(sizeof *s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (!m) return;
                s = new (m) hm::Stock<Flash>();
                s->begin(&flash);
                if (s->state == hm::C_WHOLE) s->state = hm::C_NONE;  // whole, and still not one for this ear
            }
            s->offer(x, hm::fromMaker);
        }
        void part_(const uint8_t* x, size_t n) {
            if (s) s->part(hm::Open::r32(x), x + 4, n - 4);
        }
        void tick(Core& c, bool still) {
            for (auto& v : c.voice) still = still && !v.ear.open && !v.er.on;  // somebody speaks: that goes first
            if (s && s->tick(still)) seen.earIs = 0;                           // the ear looks again
            const uint32_t now = millis();
            seen.model = !s                         ? 0
                         : s->state == hm::C_TAKING ? 1 + (int)(98ull * s->kept / s->s.size)
                         : s->state == hm::C_WHOLE  ? 100
                                                    : 0;
            if (!seen.lines || !((s && s->say) || now - saidAt > 2000)) return;
            saidAt = now;
            uint8_t m[10] = {'N', 0, 0, 0, 0, 0, 0, 0, 0, hm::C_NONE};
            if (s) {
                s->say = false;
                s->tell(m);
            } else if (!free()) {  // it has one, or has not looked yet: nothing is needed
                hm::Open::w32(m + 1, 0xFFFFFFFF);
                m[9] = hm::C_WHOLE;
            }
            c.all(m, sizeof m);
            if (s && s->state == hm::C_WHOLE && seen.earIs == 5) drop();
        }
    } model;

    // ---- a new program for the Minis (link/courier.h, link/update.h): a computer brings it, it lies in PSRAM, one Mini tries
    // it, the others follow
    struct Program {
        hm::Taker* taker = nullptr;
        hm::Spreader* w = nullptr;
        uint8_t* b = nullptr;
        uint32_t saidAt = 0, needAt = 0, pieceAt = 0;
        bool need = false;
        static constexpr uint32_t PACE_MS = 14;
        uint8_t aim[48][6] = {};
        uint8_t frame[hm::PIECE_WIRE];
        static void* psram(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
        void drop() {
            if (taker) {
                taker->~Taker();
                heap_caps_free(taker);
            }
            if (w) {
                w->~Spreader();
                heap_caps_free(w);
            }
            heap_caps_free(b);
            taker = nullptr;
            w = nullptr;
            b = nullptr;
            need = false;
            seen.program = 0;
        }
        void offered(const uint8_t* x) {
            if (!taker) {
                void* m = psram(sizeof(hm::Taker));
                if (!m) return;
                taker = new (m) hm::Taker();
            }
            hm::Sheet s;
            if (!s.get(x) || s.chip != hm::MINI_CHIP || s.line != hm::MINI_LINE) return;
            if (taker->offer(x, hm::fromMaker,
                             [this](uint32_t n) {
                                 heap_caps_free(b);
                                 return b = (uint8_t*)psram(n);
                             }) &&
                w) {
                w->~Spreader();
                heap_caps_free(w);
                w = nullptr;
            }
        }
        void part(const uint8_t* x, size_t n) {
            if (!taker || !taker->part(hm::Open::r32(x), x + 4, n - 4)) return;
            void* m = psram(sizeof(hm::Spreader));
            if (!m) return;
            w = new (m) hm::Spreader();
            w->begin(taker->s, millis());
            needAt = 0;
        }
        void asked(Core& c, const Air& a) {  // how a Mini stands, and what it lacks
            hm::Open o;
            uint8_t v[hm::ASKLEN], k[hm::KEY];
            const hm::Entry* e;
            if (!o.get(a.b, a.n) || o.node < 1 || o.node > 47 || o.len != hm::ASKLEN || !(e = c.book.find(hm::P_NODE, o.node)) ||
                e->gone || !hm::keyFor(e->d, hm::K_ASK, 0, 0, k) || !hm::unseal(k, a.b, a.n, o, v)) {
                seen.refused++;
                return;
            }
            c.here(o.node, a.mac);
            memcpy(aim[o.node], a.mac, 6);
            if (!w) return;
            w->hear(o.node, hm::askIn(v), millis());
            taker->say = true;
            if (!w->mayGo(o.node, millis())) return;
            hm::Open g;
            uint8_t n[4], f[hm::GO_WIRE], gk[hm::KEY];
            g.kind = hm::K_GO;
            g.core = c.target.id;
            g.node = o.node;
            g.len = 4;
            g.start = c.target.session;
            g.num = ++c.said;
            hm::Open::w32(n, w->s.version);
            if (hm::keyFor(e->d, hm::K_GO, c.target.id, c.target.session, gk) && hm::seal(gk, g, n, f)) c.put(a.mac, f, sizeof f);
        }
        // Somebody is there and older. Nothing is sent when nobody needs it.
        bool needed(Core& c) {
            for (int i = 1; i < 48; i++) {
                int32_t v = 0;
                if (c.roll.n[i].paired && c.roll.seen(i, millis()) == hm::THERE && c.roll.value(i, hm::ALIVE, v) &&
                    (uint32_t)v < w->s.version &&
                    !(w->node[i].known && w->node[i].r.tried == w->s.version && w->node[i].r.tries >= hm::TRIES))
                    return true;
            }
            return false;
        }
        void tick(Core& c) {
            const uint32_t now = millis();
            if (!taker) return;
            if (w && now - needAt > 1000) {
                needAt = now;
                need = needed(c) && !w->stopped();
            }
            seen.program = taker->state == hm::C_WHOLE ? need ? 3 : 2 : taker->state == hm::C_TAKING ? 1 : 0;
            if (seen.lines && (taker->say || now - saidAt > 1000)) {
                taker->say = false;
                saidAt = now;
                static uint8_t m[hm::PEER_MOST];
                c.all(m, taker->tell(w, m));
            }
            if (!w || !need) return;
            for (auto& v : c.voice)
                if (v.ear.open || v.er.on) return;  // somebody speaks: that goes first
            static const uint8_t ALL[6] = {255, 255, 255, 255, 255, 255};
            if (w->news(now)) {
                hm::clearHead(frame, hm::K_NEWS, 0, 0, hm::SHEET + hm::SIG, 0);
                memcpy(frame + hm::PHEAD, taker->sheet, hm::SHEET + hm::SIG);
                c.put(ALL, frame, hm::NEWS_WIRE);
            }
            // A Mini needs about 45 ms to put four pieces into its flash, and has room for five more meanwhile: quicker than
            // that, most of them are lost and asked for again.
            if (now - pieceAt < PACE_MS) return;
            uint16_t to, what;
            uint8_t p;
            if (!w->next(now, to, what, p)) return;
            pieceAt = now;
            size_t n;
            const uint8_t* from;
            if (what & hm::T_TABLE) {
                const uint32_t at = (what & 0xFF) * hm::PIECE;
                n = min<size_t>(hm::PIECE, w->s.tableLen() - at);
                from = taker->table + at;
            } else {
                const uint32_t len = w->s.len(what), at = p * hm::PIECE;
                n = min<size_t>(hm::PIECE, len - at);
                from = b + what * hm::SECTOR + at;
            }
            hm::clearHead(frame, hm::K_PIECE, p, what, n, w->s.version);
            memcpy(frame + hm::PHEAD, from, n);
            const bool taken = c.put(aim[to], frame, hm::PHEAD + n);
            seen.pieces++;
            if (!taken) seen.piecesLost++;
            w->went(to, taken, millis());
        }
    } program;

    // ---- the radio
    bool radioUp() {
        if (esp_now_init() != ESP_OK) return seen.radio = false;
        esp_now_register_recv_cb(onAir);
        esp_now_register_send_cb(onSent);
        nMacs = oldest = 0;
        return seen.radio = true;
    }
    // true: whoever it was for confirmed it (to all: it went out)
    bool put(const uint8_t* mac, const uint8_t* b,
             size_t size = hm::WIRE) {  // hm::WIRE long: a press, its answer, a hush. Longer: pieces of a program
        if (!esp_now_is_peer_exist(mac)) {
            uint8_t* place = nMacs < RADIO_PEERS ? macs[nMacs++] : macs[oldest];
            if (seen.peers == RADIO_PEERS) {
                esp_now_del_peer(place);
                oldest = (oldest + 1) % RADIO_PEERS;
            }
            memcpy(place, mac, 6);
            seen.peers = nMacs;
            esp_now_peer_info_t e = {};
            memcpy(e.peer_addr, mac, 6);
            e.ifidx = WIFI_IF_STA;
            esp_now_add_peer(&e);
            esp_now_rate_config_t r = {};
            r.rate = WIFI_PHY_RATE_6M;
            r.phymode = WIFI_PHY_MODE_11G;
            esp_now_set_peer_rate_config(mac, &r);
        }
        xSemaphoreTake(sent, 0);
        // A big piece nobody confirms takes the chip up to 61 ms. Waited for to the end: else the next one queues up behind it.
        const bool ok = esp_now_send(mac, b, size) == ESP_OK && xSemaphoreTake(sent, pdMS_TO_TICKS(100)) == pdTRUE && took;
        if (!ok) seen.sentLost++;  // told by mini_status: is the air bad for the Minis too, or only the WiFi?
        return ok;
    }
    void heard(const Air& a) {
        const uint32_t t = micros();
        hm::Open o;
        hm::Frame f, answer;
        bool act = false, back;
        const hm::Entry* e;
        if (!on) return;
        if (a.n == hm::S_WIRE) {
            sound(a);
            return;
        }
        if (a.n == hm::ASK_WIRE && a.b[1] == hm::K_ASK) {
            program.asked(*this, a);
            return;
        }
        if (o.get(a.b, hm::WIRE) && o.node == hm::asCore(target.id) && o.core >= hm::CORES) {  // a thing answers an order of mine
            const int n = o.core - hm::CORES;
            const hm::Entry* e = n >= 1 && n <= 47 ? book.find(hm::P_NODE, n) : nullptr;
            hm::Frame f;
            if (!e || e->gone || !hm::fromWire(e->d, a.b, hm::WIRE, f) || hm::up(f.type)) {
                seen.refused++;
                return;
            }
            here(n, a.mac);
            f.tag = hm::sign(1, f);
            many.take(f, millis(), [&](const auto& q, hm::Result r, uint32_t t) { told(q, r, t); });
            return;
        }
        if (!o.get(a.b, hm::WIRE) || o.node < 1 || o.node > 47 || !(e = book.find(hm::P_NODE, o.node)) || e->gone ||
            !hm::fromWire(e->d, a.b, hm::WIRE, f)) {
            seen.refused++;
            return;
        }
        here(f.node, a.mac);
        f.tag = hm::sign(target.key[f.node], f);
        if (f.type == hm::HELLO && f.core == target.id) {
            answer = target.here(f, millis());
            back = true;
        } else
            back = target.take(f, millis(), act, answer);
        if (act) {
            seen.acts++;
            roll.heard({f.node, f.start, f.num, f.body, 0}, millis(), true);
            target.tell(press(f), answer);
        }
        if (back) {
            uint8_t w[hm::WIRE];
            if (hm::toWire(e->d, answer, ++said, w)) put(a.mac, w);
        }
        if (micros() - t > seen.answerMaxUs) seen.answerMaxUs = micros() - t;
    }

    void here(int node, const uint8_t* mac) {
        memcpy(where[node].mac, mac, 6);
        where[node].known = true;
    }
    const uint8_t* to(int node) {
        static const uint8_t ALL[6] = {255, 255, 255, 255, 255, 255};
        return where[node].known ? where[node].mac : ALL;
    }  // not heard since this start: to all, sealed as always

    // ---- orders of a computer to a thing. The thing decides itself whether it may (things.h).
    void told(const hm::Many<>::Order& q, hm::Result r, uint32_t t) {
        seen.ordersDone += r == hm::OK && t == hm::DID;
        for (auto& k : asked)
            if (k.mine == q.id && q.id) {
                over(k, q.to - hm::CORES, r, t);
                return;
            }
    }
    void answer(uint32_t id, int node, uint8_t r, uint8_t t) {
        uint8_t m[9];
        m[0] = 'D';
        hm::Open::w32(m + 1, id);
        hm::Open::w16(m + 5, node);
        m[7] = r;
        m[8] = t;
        all(m, 9);
    }
    void over(Asked& k, int node, hm::Result r, uint32_t t) {
        if (k.page) {
            did[didAt++ % 12] = {k.theirs, (uint8_t)node, k.thing, (uint8_t)r, (uint8_t)t};
            k.mine = 0;
            return;
        }
        answer(k.theirs, node, r, t);
        k.mine = 0;
        if (k.speaker && voice[k.speaker].er.call == k.call)
            voice[k.speaker].er.result(r == hm::OK ? t == hm::DID : r == hm::NOT_SENT ? 0 : -1);
    }
    static constexpr uint8_t NOT_YOURS = 5;  // a result only computers see: this sentence is somebody else's by now
    // spoken: behind the order stand the Mini that was spoken to 2, its call 4, which order of how many 1, 1. Without: from a
    // page or a program, not from a voice
    void order(const uint8_t* x, bool spoken, int by, bool page = false) {
        const uint32_t id = hm::Open::r32(x + 1), body = hm::Open::r32(x + 7);
        const int node = hm::Open::r16(x + 5);
        const hm::Entry* e = node >= 1 && node <= 47 ? book.find(hm::P_NODE, node) : nullptr;
        Asked* at = nullptr;
        uint32_t replaced = 0;
        for (auto& k : asked)
            if (!k.mine) at = &k;
        const int who = spoken ? hm::Open::r16(x + 12) : 0;
        const uint32_t call = spoken ? hm::Open::r32(x + 14) : 0;
        if (spoken && (who < 1 || who > 47 || !voice[who].er.order(by, call, x[18], x[19], millis()))) {
            seen.notYours++;
            answer(id, node, NOT_YOURS, 0);
            return;
        }
        Asked now;
        now.theirs = id;
        now.speaker = who;
        now.call = call;
        now.page = page;
        now.thing = body >> 28;
        if (!page && !spoken && e && !e->gone) {
            const hm::Entry* t = book.find(hm::P_THING, node << 4 | now.thing);
            hm::Thing g;
            const uint32_t v = body & 0xffffff;
            if (t && !t->gone && hm::thingOf(*t, g) && g.what == hm::SIGN && (v == hm::WORKING_ || v == hm::ASKS_)) seen.tasks++;
        }
        if (!e || e->gone || !at) {
            over(now, node, hm::NOT_SENT, 0);
            return;
        }
        many.late = 0;
        for (int i = 1; i < 48; i++)
            if (roll.n[i].paired && roll.seen(i, millis()) >= hm::SILENT) many.late |= 1ull << i;
        const uint32_t n = many.give(hm::atNode(node), body, x[11] == 1, replaced);
        if (replaced)
            for (auto& k : asked)
                if (k.mine == replaced) over(k, node, hm::NOT_SENT, 0);  // a newer order for the same thing took its place
        if (!n) {
            over(now, node, hm::NOT_SENT, 0);
            return;
        }
        now.mine = n;
        *at = now;
        seen.orders++;
    }
    void sendOrders() {
        many.tick(
            millis(),
            [&](const hm::Frame& f, uint8_t t) {
                const int n = t - hm::CORES;
                const hm::Entry* e = book.find(hm::P_NODE, n);
                uint8_t w[hm::WIRE];
                if (e && !e->gone && hm::toWire(e->d, f, 0, w)) put(to(n), w);
            },
            [&](const auto& q, hm::Result r, uint32_t t) { told(q, r, t); });
    }

    // ---- who understands what is being said (ladder.h): the best helper that is there; if he goes silent, the next one gets the
    // sentence from its beginning
    int helper() const { return via ? 1 + (int)(via - net.c) : -1; }  // whoever is speaking on the line now
    void helpers(hm::Helper* h) const {
        for (int i = 0; i < hm::HELPERS; i++) h[i] = hm::Helper();
        h[0].there = true;
        h[0].can = own.ready && !own.dirty ? hm::PHRASES : hm::CANNOT;
        for (int i = 0; i < Net::MOST; i++) {
            h[1 + i].can = hm::ALL_SPEECH;
            h[1 + i].there = net.c[i].fd >= 0 && net.c[i].ears;
        }
    }
    void forget(Voice& v) {
        if (v.tape) {
            heap_caps_free(v.tape);
            v.tape = nullptr;
            tapes--;
        }
        v.n = v.sent = 0;
    }
    void ended(int node) {
        Voice& v = voice[node];
        const auto e = v.er.end;
        seen.lastEnd = e;
        seen.errands++;
        forget(v);
        uint8_t m[8];
        m[0] = 'Z';
        hm::Open::w16(m + 1, node);
        hm::Open::w32(m + 3, v.er.call);
        m[7] = e;
        all(m, 8);
        const bool sorry = e == hm::NOBODY_THERE || e == hm::NEEDS_COMPUTER || e == hm::NOT_KNOWN;
        if (v.ear.open || sorry) {
            const uint32_t c = v.ear.call, a = v.ear.again;
            v.ear.close();
            hush(node, v.ear.start, c, a, sorry);
        }
    }
    // The errand is this board's own: the sound goes to its ear from the moment of the call on, and what it understands goes the
    // way of every other order.
    void self(int node, Voice& v) {
        const uint32_t now = millis();
        if (v.er.given || v.er.finished)
            return;  // its orders are out, now the things answer: not the same sentence again (2026-12-29: that left the ear
                     // occupied for ever)
        if (own.state != Own::NOTHING && (own.node != node || own.call != v.er.call)) return;  // one after the other
        if (own.state == Own::NOTHING) {
            own.node = node;
            own.call = v.er.call;
            own.at = max(0, (int)v.pre - (int)v.from + earFrom) * hm::SAMPLES;
            own.found = -2;
            own.alive = now;
            own.state = Own::HEARING;
            return;
        }
        if (own.state == Own::HEARING) {
            if (now - own.alive < 1000) v.er.alive(0, v.er.call, now);
            return;
        }
        own.state = Own::NOTHING;
        v.er.quiet(now);
        hm::Helper h[hm::HELPERS];
        helpers(h);
        hm::Meaning& m = own.mine;
        const hm::Entry* e = book.find(hm::P_NODE, node);
        m.acts = 0;
        own.nowThings = book.all(own.now, own.nowIds, 200);
        if (own.found >= 0) m.of(own.said, own.now, own.nowThings, e && !e->gone ? (const char*)e->d + 56 : "", 1, 2);
        int n = 0;
        for (int k = 0; k < m.acts; k++) n += m.a[k].is == hm::Act::SET;
        if (n && n == m.acts)
            for (int k = 0; k < n; k++) {
                uint32_t body;
                uint8_t x[20] = {'O'};
                const hm::Act& a = m.a[k];
                hm::order(own.nowIds[a.thing] & 15, a.value, 0, body);
                hm::Open::w16(x + 5, own.nowIds[a.thing] >> 4);
                hm::Open::w32(x + 7, body);
                x[11] = hm::again(own.now[a.thing]);
                hm::Open::w16(x + 12, node);
                hm::Open::w32(x + 14, v.er.call);
                x[18] = k;
                x[19] = n;
                order(x, true, 0);
            }
        v.er.finish(0, v.er.call, n && n == m.acts ? 0 : 1, now, h);
        if (!v.er.on) ended(node);
    }
    // In the ear's own task. The sound is copied out under the lock, 32 ms at a time: the sentence may be thrown away at any
    // moment.
    void ear() {
        static int16_t pcm[1024];
        const int n = speech_chunk();
        // Names mostly come several at once (a new Mini with its things, the book from a computer): learned once, when they are
        // all here
        if (own.dirty && own.state == Own::NOTHING && millis() - own.dirtyAt < 1000) {
            vTaskDelay(pdMS_TO_TICKS(50));
            return;
        }
        if (own.dirty && own.state == Own::NOTHING) {
            own.dirty = false;
            own.ready = false;
            xSemaphoreTake(lock, portMAX_DELAY);
            own.things = book.all(own.th, own.ids, 200);
            xSemaphoreGive(lock);
            own.list.make(own.th, own.things, own.meaning, 1, 2);
            static const char* s[hm::PHRASES_MOST];
            for (int i = 0; i < own.list.n; i++) s[i] = own.list.t[i];
            seen.phrasesMade = own.list.n;
            seen.earThings = own.things;
            seen.phrases = own.list.n ? speech_list(s, own.list.n) : 0;
            seen.phrasesLeft = own.list.left;
            own.ready = seen.phrases > 0;
            return;
        }
        if (own.state != Own::HEARING) {
            vTaskDelay(pdMS_TO_TICKS(20));
            return;
        }
        static uint32_t cleanFor = 0;
        if (cleanFor != own.call + own.node * 0x1000000u) {
            speech_clean();
            own.more = hm::GoesOn();
            own.known = false;
            cleanFor = own.call + own.node * 0x1000000u;
        }
        bool have = false, over = false;
        xSemaphoreTake(lock, portMAX_DELAY);
        Voice& v = voice[own.node];
        if (!v.er.on || v.er.call != own.call || v.er.with != 0 || !v.tape)
            over = true;
        else if (own.at + n <= v.n * hm::SAMPLES) {
            memcpy(pcm, v.tape + own.at, n * 2);
            own.at += n;
            have = true;
        } else if (!v.ear.open) {
            memset(pcm, 0, n * 2);
            own.at += n;
            have = own.at < v.n * hm::SAMPLES + 16000;
            over = !have;
            own.found = over && !own.known ? -2 : own.found;
        }  // the sentence is all there: half a second of silence behind it, then it must have understood
        own.alive = millis();
        if (over) own.state = v.er.on && v.er.call == own.call && v.er.with == 0 ? Own::DONE_ : Own::NOTHING;
        xSemaphoreGive(lock);
        if (!have) {
            vTaskDelay(pdMS_TO_TICKS(8));
            return;
        }
        const float loud = hm::GoesOn::level(pcm, n);
        if (own.known) {  // "turn off the fan" was understood; "... and the light" would make it half of what was said
            const int g = own.more.after(loud, n / 16);
            if (g >= 0) {
                seen.earMore = own.more.loud;
                if (g) {
                    own.found = -2;
                    seen.halves++;
                }
                own.state = Own::DONE_;
            }
            vTaskDelay(1);
            return;
        }
        own.more.before(loud);
        own.more.line(loud, n / 16);
        const uint32_t t = millis();
        float sure = 0;
        const int r = speech_hear(pcm, &sure);
        const int ms = millis() - t;
        seen.hearChunks++;
        seen.hearMsAll += ms;
        if (ms > seen.hearMsMax) seen.hearMsMax = ms;
        if (r != -1) {
            own.found = r;
            if (r >= 0 && r < own.list.n) {
                strlcpy(own.said, own.list.t[r], sizeof own.said);
                seen.surePct = sure * 100;
                seen.earAt = own.at / 16;
                seen.earSpoke = own.more.spoke;
                seen.earLetters = strlen(own.said);
                own.known = true;
            } else
                own.state = Own::DONE_;
        }
        vTaskDelay(1);
    }
    int o_node(const Voice& v) const { return (int)(&v - voice); }
    // One voice that two Minis hear is one request (nearby.h). Looked at ten times a second as long as somebody speaks.
    uint32_t nearAt = 0;
    void nearest() {
        if (millis() - nearAt < 100) return;
        nearAt = millis();
        for (int i = 1; i < 48; i++) {
            Voice& a = voice[i];
            if (!a.er.on || a.er.given || !a.loud.n) continue;
            for (int j = i + 1; j < 48; j++) {
                Voice& b = voice[j];
                if (!b.er.on || b.er.given || !b.loud.n || a.apart >> j & 1) continue;
                const auto w = hm::Nearby::decide(a.loud, b.loud);
                if (w == hm::Nearby::WAIT) continue;
                a.apart |= 1ull << j;
                if (w == hm::Nearby::BOTH) continue;
                const int far = w == hm::Nearby::FIRST ? j : i;
                if (voice[far].er.elsewhere()) {
                    seen.elsewhere++;
                    ended(far);
                }
                if (far == i) break;
            }
        }
    }
    void errands() {
        nearest();
        const uint32_t now = millis();
        hm::Helper h[hm::HELPERS];
        helpers(h);
        if (own.state == Own::DONE_) {
            const Voice& o = voice[own.node];
            if (!o.er.on || o.er.call != own.call || o.er.with != 0) own.state = Own::NOTHING;
        }  // nobody waits for this answer any more
        for (int i = 1; i < 48; i++) {
            Voice& v = voice[i];
            if (!v.er.on) continue;
            v.er.tick(now, h);
            if (!v.er.on) {
                ended(i);
                continue;
            }
            if (v.er.replay() && v.sent) {
                v.sent = 0;
                seen.passedOn++;
            }
            if (v.er.with == 0) {
                self(i, v);
                continue;
            }
            Net::One* c = v.er.with > 0 ? &net.c[v.er.with - 1] : nullptr;
            static uint8_t m[13 + hm::PACKED], w[hm::PEER_WIRE];
            for (int k = 0; c && v.tape && v.sent < v.n && k < 6 && c->held < Net::OUT / 2;
                 k++, v.sent++) {  // a replay goes six times as fast as it was said
                m[0] = 'P';
                hm::Open::w16(m + 1, i);
                hm::Open::w32(m + 3, v.er.call);
                hm::Open::w16(m + 7, v.from + v.sent);
                hm::Open::w16(m + 9, v.pre);
                hm::Open::w16(m + 11, v.ear.again);
                memcpy(m + 13, v.packed + v.sent * hm::PACKED, hm::PACKED);
                net.put(*c, w, peers.say(m, sizeof m, now, w));
            }
        }
    }

    // ---- a voice. The Core understands nothing of it: it checks (sound.h) and hands it to the computers that asked for it,
    // sealed anew.
    void hush(int node, uint32_t start, uint32_t call, uint32_t again, uint32_t why) {  // why 1: nobody is there who could listen
        hm::Open o;
        o.kind = hm::K_HUSH;
        o.core = target.id;
        o.node = node;
        o.len = 24;
        o.start = (uint32_t)target.session;
        o.num = ++said;
        uint8_t b[24] = {}, k[hm::KEY], w[hm::WIRE];
        hm::Open::w32(b, start);
        hm::Open::w32(b + 4, call);
        hm::Open::w32(b + 8, again);
        hm::Open::w32(b + 12, why);
        const hm::Entry* e = book.find(hm::P_NODE, node);
        if (e && !e->gone && hm::keyFor(e->d, hm::K_HUSH, target.id, target.session, k) && hm::seal(k, o, b, w)) put(to(node), w);
    }
    void sound(const Air& a) {
        static uint8_t body[hm::S_BODY];
        hm::Open o;
        const hm::Entry* e;
        if (!o.get(a.b, a.n) || o.kind != hm::K_SOUND || o.core != target.id || o.node < 1 || o.node > 47 ||
            !(e = book.find(hm::P_NODE, o.node)) || e->gone) {
            seen.refused++;
            return;
        }
        Voice& v = voice[o.node];
        if (!v.have) v.have = hm::keyFor(e->d, hm::K_SOUND, 0, 0, v.key);
        if (!v.have || !hm::unseal(v.key, a.b, a.n, o, body) || o.len != hm::S_BODY) {
            seen.refused++;
            return;
        }
        const uint32_t now = millis();
        const hm::Piece p = hm::get(body);
        here(o.node, a.mac);
        const bool mine = p.session == target.session, fresh = target.fresh(p.when, now, hm::S_FRESH_MS);
        hm::Helper hs[hm::HELPERS];
        helpers(hs);
        bool any = false;
        for (auto& x : hs) any |= x.there && x.can;
        if (mine && fresh && !any && !(v.er.on && v.er.call == p.call)) {
            if (v.ear.due(now)) {
                seen.nobody++;
                hush(o.node, o.start, p.call, 0, 1);
            }
            return;
        }
        const uint32_t before = v.ear.call, beforeStart = v.ear.start;
        bool room = true;
        const auto r = v.ear.take(o, p, target.session, fresh, now, [&](const uint8_t* code) {
            if (v.ear.call != before || v.ear.start != beforeStart) {  // a new call: the errand begins, the last one is over
                if (!v.er.on || v.er.call != p.call) {
                    forget(v);
                    v.from = p.place;
                    v.pre = p.pre;
                    v.loud.start();
                    v.apart = 0;
                    for (auto& o : voice) o.apart &= ~(1ull << o_node(v));
                    if (tapes < TAPES && (v.tape = (int16_t*)heap_caps_malloc(
                                              (size_t)hm::LONGEST * (hm::SAMPLES * 2 + hm::PACKED), MALLOC_CAP_SPIRAM))) {
                        tapes++;
                        v.packed = (uint8_t*)(v.tape + (size_t)hm::LONGEST * hm::SAMPLES);
                    }
                    room = v.tape && v.er.begin(p.call, now, hs);
                }
            }
            if (!v.tape || v.n >= hm::LONGEST) return;
            int16_t* t = v.tape + v.n * hm::SAMPLES;
            uint8_t* as = v.packed + v.n * hm::PACKED;
            if (code) {
                memcpy(as, code, hm::PACKED);
                hm::unpack(code, t);
            } else {
                memset(as, 0, hm::PACKED);  // silence, packed
                memset(t, 0, hm::SAMPLES * 2);
            }
            v.loud.piece(code ? t : nullptr, hm::SAMPLES, v.n++, now);
        });
        if (!room) {
            forget(v);
            v.er.on = false;
            v.ear.close();
            hush(o.node, o.start, p.call, 0, 1);
            return;
        }  // too many speak at once, or nobody is left
        if (r == hm::Ear::TAKEN) {
            seen.sound++;  // it goes out with errands()
        } else if (r == hm::Ear::CLOSED) {
            if (v.ear.due(now)) hush(o.node, v.ear.start, v.ear.call, v.ear.again, 0);
        } else if (r == hm::Ear::WHO) {
            hm::Frame f{};
            f.type = hm::CMD;
            f.node = o.node;
            f.start = o.start;
            f.num = o.num;
            hm::Frame h = target.here(f, now);
            h.body = v.ear.want;
            uint8_t x[hm::WIRE];
            if (hm::toWire(e->d, h, ++said, x)) put(a.mac, x);
        }
    }
    void broken() {  // a call that ended in the middle: the computer goes on with what it has
        for (int i = 1; i < 48; i++) {
            Voice& v = voice[i];
            if (!v.ear.open || !v.ear.tick(millis())) continue;
            v.er.quiet(millis());
            uint8_t m[9];
            m[0] = 'E';
            hm::Open::w16(m + 1, i);
            hm::Open::w32(m + 3, v.ear.call);
            hm::Open::w16(m + 7, v.ear.next);
            all(m, 9);
        }
    }
    void all(const uint8_t* m, size_t n) {
        static uint8_t w[hm::PEER_WIRE];
        const size_t z = peers.say(m, n, millis(), w);
        for (auto& c : net.c)
            if (c.proven) net.put(c, w, z);
    }

    // What the button does here. The keys themselves are pressed by loop(), which owns the keyboard.
    uint8_t press(const hm::Frame& f) {
        const char* s = book.shortcut(f.node, f.body >> 28, (int32_t)(f.body << 8) >> 8, target.id);
        if (!s) {  // nothing to press, or another Core's: then the Mini asks that one itself
            const int c = book.keyCore(f.node, f.body >> 28, (int32_t)(f.body << 8) >> 8);
            return c < 0 ? hm::DID : hm::ASK_CORE + c;
        }
        if (!isThere()) return hm::NOT_THERE;
        // Its age counts from the press, not from its arrival: both waits together are never more than FRESH_MS.
        const uint32_t now = millis();
        const int32_t age = (int32_t)((uint32_t)(target.awake(now) >> 4) - f.when) * 16;
        Key k;
        k.at = now - (age > 0 ? age : 0);
        strlcpy(k.s, s, sizeof k.s);
        return xQueueSend(keyQ, &k, 0) == pdTRUE ? hm::DID : hm::TOO_MANY;
    }

    // ---- the cable: messages between the computer and this Core, sealed as between Cores
    void cable(const uint8_t* b, size_t n) {  // to whoever is being answered, or (via empty) to all
        if (!n) return;
        if (via) {
            net.put(*via, b, n);
            return;
        }
        for (auto& c : net.c)
            if (c.proven) net.put(c, b, n);
        if (!cableToo || n + 1 > hm::P_MAX) return;
        Line l;
        l.n = n + 1;
        l.b[0] = hm::CARRY;
        memcpy(l.b + 1, b, n);
        if (xQueueSend(outQ, &l, 0) != pdTRUE) seen.cableLost++;  // the sums are told again: it heals
    }
    void tell(char what, uint64_t v) {
        static uint8_t w[hm::PEER_WIRE];
        uint8_t m[9];
        m[0] = what;
        hm::w64(m + 1, v);
        cable(w, peers.say(m, 9, millis(), w));
    }
    void carried(const uint8_t* b, size_t n) {
        static uint8_t back[hm::PEER_WIRE], x[hm::PEER_MOST];
        size_t bn, xn;
        if (!on) return;
        const auto g = peers.take(b, n, millis(), rnd(), back, bn, x, xn);
        if (bn) cable(back, bn);
        if (via && (g == hm::Peers::NEWS || g == hm::Peers::FRIEND)) {
            via->proven = true;
            via->heard = millis();
        }
        if (g == hm::Peers::ASKED) sumAt = millis() + 40;
        if (g != hm::Peers::NEWS) return;
        if (x[0] == 'B' && xn == 1 + hm::ENTRY) {
            if (book.merge(Book::get(x + 1))) {
                keys();
                sumAt = millis() + 60;
                saveAt = millis() + 400;
            }
        } else if (x[0] == 'S' && xn == 9) {
            const uint64_t mine = book.sum();
            if (hm::r64(x + 1) != mine) {
                if (giving < 0 && millis() - gaveAt > 1000) giving = 0;
            } else if (!book.changed && saveStep < 0)
                tell('K', mine);
            sumAt = millis() + 30;
        } else if (x[0] == 'U' && xn == 1 + hm::SHEET + hm::SIG)
            program.offered(x + 1);
        else if (x[0] == 'u' && xn > 5)
            program.part(x + 1, xn - 1);
        else if (x[0] == 'M' && xn == 1 + hm::SHEET + hm::SIG)
            model.offered(x + 1);
        else if (x[0] == 'm' && xn > 5)
            model.part_(x + 1, xn - 1);
        else if (x[0] == 'V' && xn == 2 && via) {
            via->ears = x[1] == 1;
            via->voice = millis();
        } else if (x[0] == 'O' && (xn == 12 || xn == 20))
            order(x, xn == 20, helper());
        else if (x[0] == 'W' && xn == 7) {
            const int node = hm::Open::r16(x + 1);
            if (node > 0 && node < 48) voice[node].er.alive(helper(), hm::Open::r32(x + 3), millis());
        } else if (x[0] == 'F' && xn == 8) {
            const int node = hm::Open::r16(x + 1);
            hm::Helper h[hm::HELPERS];
            helpers(h);
            if (node > 0 && node < 48) voice[node].er.finish(helper(), hm::Open::r32(x + 3), x[7], millis(), h);
            if (node > 0 && node < 48 && !voice[node].er.on && voice[node].tape) ended(node);
        } else if (x[0] == 'H' && xn == 11) {
            const int node = hm::Open::r16(x + 1);
            if (node < 1 || node > 47) return;
            hm::Ear& ear = voice[node].ear;
            if (!ear.open || hm::Open::r32(x + 3) != ear.call || voice[node].er.with != helper()) return;
            voice[node].er.quiet(millis());
            const uint32_t again = hm::Open::r32(x + 7);
            ear.close();
            ear.again = again;
            hush(node, ear.start, ear.call, again, 0);
        }
    }
    void give() {  // one entry at a time: the radio is served between them
        if (giving < 0 || uxQueueSpacesAvailable(outQ) < 5) return;
        if (giving >= book.n) {
            giving = -1;
            gaveAt = millis();
            sumAt = millis();
            return;
        }
        static uint8_t w[hm::PEER_WIRE];
        uint8_t m[1 + hm::ENTRY];
        m[0] = 'B';
        Book::put(book.e[giving++], m + 1);
        cable(w, peers.say(m, sizeof m, millis(), w));
    }

    // ---- the book in flash: [home 8][book.h's page], two places in turn
    void keys() {  // a removed node has no key from this moment on
        int live = 0;
        for (int i = 1; i < 48; i++) {
            const hm::Entry* e = book.find(hm::P_NODE, i);
            const bool h = e && !e->gone;
            live += h;
            if (target.key[i] != (h ? shortOf(e->d) : 0)) {
                forget(voice[i]);
                voice[i] = Voice();
                where[i] = Where();
            }
            target.pair(i, h ? shortOf(e->d) : 0);
            if (roll.n[i].paired != h) roll.pair(i, h);
        }
        seen.nodes = live;
        seen.entries = book.n;
        own.dirtyAt = millis();
        own.dirty = true;
    }
    bool readPlace(int k, uint32_t& count) {
        return esp_partition_read(part(), BOOK_AT[k], page, PAGE_ROOM) == ESP_OK && !memcmp(page, plug.p.home, 8) &&
               Book::good(page + 8, PAGE_ROOM - 8, count);
    }
    void load(uint8_t me) {
        book.begin(me);
        saves = 0;
        int best = -1;
        uint32_t c = 0;
        for (int k = 0; k < 2; k++)
            if (readPlace(k, c) && c >= saves) {
                saves = c;
                best = k;
            }
        if (best >= 0 && readPlace(best, c)) book.load(page + 8);
        book.changed = false;
        saveStep = -1;
        saveAt = 0;
        giving = -1;
        // What another home left here is never used, and it goes: an empty book is written over both places.
        for (int k = 0; k < 2; k++)
            if (!readPlace(k, c) && !blank(BOOK_AT[k], SECTORS * SECTOR)) {
                book.changed = true;
                saveAt = millis() + 400;
            }
        seen.saves = saves;
    }
    void saveTick(bool still) {
        if (saveStep < 0) {
            if (!saveAt || (int32_t)(millis() - saveAt) < 0) return;
            saveAt = 0;
            if (!book.changed) return;
            memcpy(page, plug.p.home, 8);
            const size_t z = book.pack(saves + 1, page + 8, PAGE_ROOM - 8);
            if (!z) return;
            saveSize = z + 8;
            savePlace = (saves + 1) % 2;
            savingSum = book.sum();
            book.changed = false;
            saveStep = 0;
            stepAt = millis();
        }
        if (!still || (int32_t)(millis() - stepAt) < 0) return;
        stepAt = millis() + 20;         // never two stalls back to back
        if (saveStep < (int)SECTORS) {  // every sector, also those the new book does not need
            if (!eraseSector(BOOK_AT[savePlace] + saveStep * SECTOR)) {
                again();
                return;
            }
            saveStep++;
            return;
        }
        const size_t at = (saveStep - SECTORS) * 1024;
        if (at < saveSize) {
            const uint32_t t = micros();
            if (esp_partition_write(part(), BOOK_AT[savePlace] + at, page + at, min((size_t)1024, saveSize - at)) != ESP_OK) {
                again();
                return;
            }
            if (micros() - t > seen.writeMaxUs) seen.writeMaxUs = micros() - t;
            saveStep++;
            return;
        }
        uint32_t c = 0;
        const bool good = readPlace(savePlace, c) && c == saves + 1;
        if (!good) {
            again();
            return;
        }
        saves++;
        seen.saves = saves;
        saveStep = -1;
        if (book.changed) {
            saveAt = millis();
            return;
        }
        // The other place still holds something of another home: once more, there.
        uint32_t o;
        if (!readPlace(!savePlace, o) && !blank(BOOK_AT[!savePlace], SECTORS * SECTOR)) {
            book.changed = true;
            saveAt = millis();
            return;
        }
        tell('K', savingSum);
    }
    void clearBook() {
        for (uint32_t a : BOOK_AT)
            for (size_t i = 0; i < SECTORS; i++)
                if (!blank(a + i * SECTOR, SECTOR)) {
                    eraseSector(a + i * SECTOR);
                    vTaskDelay(pdMS_TO_TICKS(20));
                }
    }
    void again() {
        saveStep = -1;
        book.changed = true;
        saveAt = millis() + 5000;
    }

    // What a start does, also when the cable has given another home.
    void wake() {
        net.shut();
        cableToo = false;
        for (auto& v : voice) {
            forget(v);
            v = Voice();
        }
        plug.changed = false;
        plug.load();
        on = false;
        seen.home = false;
        seen.core = -1;
        if (!plug.has || plug.p.node < 48) {
            clearBook();
            seen.nodes = seen.entries = 0;
            return;
        }  // given up over the cable: nothing of the home stays
        const uint8_t id = plug.p.node - 48;
        load(id);
        peers.start(id, plug.p.key, rnd(), millis());
        target.start(id, rnd(), millis());
        roll.start(millis());
        for (auto& k : target.key) k = 0;
        // As a speaker this Core counts its starts like a node (link.h): a thing would take a second first word for a recording.
        // One small write at the start, never later.
        Preferences p;
        uint32_t starts = 0;
        if (p.begin("minicore", false)) {
            starts = p.getUInt("starts", 0) + 1;
            if (p.putUInt("starts", starts) != 4) starts = 0;
            p.end();
        }
        many.begin(hm::asCore(id), starts);
        for (auto& k : asked) k = Asked();
        keys();
        if (!seen.radio) radioUp();
        seen.core = id;
        seen.home = on = true;
    }
    void line(const Line& l) {
        if (l.from) {  // the talk that makes this board part of a home, nothing else: a line has its own way (LINE)
            if (!l.n || l.b[0] == hm::CARRY) return;
            Line o;
            o.n = plug.take(l.b, l.n, o.b);
            o.from = l.from;
            if (o.n) xQueueOverwrite(webQ, &o);
            if (plug.changed) wake();
            return;
        }
        if (l.n > 1 && l.b[0] == hm::CARRY) {
            cableToo = true;
            carried(l.b + 1, l.n - 1);
            return;
        }
        Line o;
        o.n = plug.take(l.b, l.n ? l.n : -1, o.b);
        xQueueSend(outQ, &o, pdMS_TO_TICKS(200));
        if (plug.changed) wake();
    }
    void tick(bool still) {
        Air a;
        Line l;
        const bool some = xQueueReceive(airQ, &a, pdMS_TO_TICKS(2)) == pdTRUE;
        xSemaphoreTake(lock, portMAX_DELAY);
        if (some) do
                heard(a);
            while (xQueueReceive(airQ, &a, 0) == pdTRUE);
        rest(still, l);
        xSemaphoreGive(lock);
    }
    uint32_t statesAt = 0;
    int micOf(int node) {  // which of its things is the microphone
        for (int t = 0; t < hm::MAX_THINGS; t++) {
            const hm::Entry* x = book.find(hm::P_THING, node << 4 | t);
            hm::Thing g;
            if (x && !x->gone && hm::sound(*x) && hm::thingOf(*x, g) && g.what == hm::MIC) return t;
        }
        return -1;
    }
    void rest(bool still, Line& l) {
        if (xQueueReceive(inQ, &l, 0) == pdTRUE) line(l);
        if (on) {
            net.tick(millis(), [&](Net::One& o, const uint8_t* b, size_t n) {
                via = &o;
                carried(b, n);
                via = nullptr;
            });
            broken();
            errands();
            sendOrders();
        }
        give();
        if (on && sumAt && (int32_t)(millis() - sumAt) >= 0) {
            sumAt = 0;
            tell('S', book.sum());
        }
        if (on) saveTick(still);
        seen.unsaved = book.changed || saveStep >= 0;
        if (on) program.tick(*this);
        if (on) model.tick(*this, still);
        if (on && seen.lines && millis() - statesAt > 3000) {
            statesAt = millis();
            static uint8_t m[hm::PEER_MOST];
            all(m, roll.states(statesAt, [this](int n) { return micOf(n); }, m));
        }
        if (millis() - checkAt < 1000) return;
        checkAt = millis();
        int there = 0;
        for (int i = 1; i < 48; i++) there += roll.n[i].paired && roll.seen(i, millis()) == hm::THERE;
        seen.there = there;
        seen.stackFree = uxTaskGetStackHighWaterMark(nullptr);
        esp_now_peer_num_t n;
        if (on && esp_now_get_peer_num(&n) != ESP_OK) radioUp();  // WiFi was taken down and up again
    }
};
static Core* core = nullptr;
static volatile bool earGone = true;
// Loading takes a second or two and, for a moment, a lot of memory: in the ear's own task, and only when there is room. A board
// that looks for an update or a page with many phones on it comes first; then the ear waits. (2026-12-28: loaded beside an update
// check it crashed.)
constexpr uint32_t EAR_ROOM = 90 * 1024;
static void earLoad() {
    uint8_t b[36];
    if (esp_partition_read(part(), 0, b, sizeof b) != ESP_OK || hm::Open::r32(b) != 2 || memcmp(b + 4, "mn7_en", 7)) {
        seen.earIs = 1;
        return;
    }  // no model (two parts: mn7_en and fst; without the second one the library crashes)
    if (speech_crashed()) {
        seen.earIs = 2;
        return;
    }  // it has just taken the whole board down: not again before the power has been off. Everything else goes on
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < EAR_ROOM) {
        seen.earIs = 7;
        return;
    }  // asked again
    if (!speech_begin("spare")) {
        seen.earIs = 3;
        return;
    }
    seen.earIs = speech_chunk() < 1 || speech_chunk() > 1024 ? 4 : 5;  // 5: it listens
}
static volatile bool early = false;  // it is being loaded before everything else
static void earTask(void*) {
    speech_quiet(true);
    while (!stopNow) {
        if (!seen.home) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (seen.earIs == 5) {
            core->ear();
            continue;
        }
        if (!early && (seen.earIs == 0 || seen.earIs == 7)) earLoad();
        if (seen.earIs != 5) vTaskDelay(pdMS_TO_TICKS(seen.earIs == 7 ? 3000 : 200));
    }
    speech_quiet(false);
    earGone = true;
    vTaskDelete(nullptr);
}
static void earBegin() { earGone = xTaskCreatePinnedToCore(earTask, "miniear", 8192, nullptr, 1, nullptr, 0) != pdPASS; }

static void task(void*) {
    xSemaphoreTake(lock, portMAX_DELAY);
    core->plug.load();
    core->wake();
    xSemaphoreGive(lock);
    earBegin();
    while (!stopNow) core->tick(isStill());
    for (int i = 0; i < 100 && !earGone; i++) vTaskDelay(pdMS_TO_TICKS(20));
    core->program.drop();
    core->model.drop();
    core->net.shut();
    for (auto& v : core->voice) core->forget(v);
    if (seen.radio) esp_now_deinit();
    stopped = true;
    vTaskDelete(nullptr);
}
static bool start() {
    if (seen.running) return true;
    if (!part()) return false;
    void* m = heap_caps_malloc(sizeof(Core), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!m) return false;  // no PSRAM: 60 KB of the inner memory are not ours to take
    core = new (m) Core();
    airQ = xQueueCreateWithCaps(24, sizeof(Air), MALLOC_CAP_SPIRAM);
    inQ = xQueueCreate(12, sizeof(Line));
    webQ = xQueueCreate(1, sizeof(Line));
    outQ = xQueueCreate(12, sizeof(Line));
    keyQ = xQueueCreate(8, sizeof(Key));
    sent = xSemaphoreCreateBinary();
    lock = xSemaphoreCreateMutex();
    if (!lock || !airQ || !inQ || !webQ || !outQ || !keyQ || !sent) return false;
    esp_read_mac(core->plug.mac, ESP_MAC_WIFI_STA);
    return seen.running = xTaskCreatePinnedToCore(task, "mini", 8192, nullptr, 3, nullptr, 0) == pdPASS;
}

// ---- what hid_fi.ino calls, all from loop()'s task
static bool homeSaved() {
    HomeStore s;
    uint8_t b[hm::Paired::MAX + 4];
    return s.get(0, b, sizeof b) || s.get(1, b, sizeof b);
}
// Loading the ear takes, for a second, 100 KB of the inner memory. Beside WiFi that left 29 KB (every board with a home, v6.0 too). So it is
// done while the board waits for its computer's USB and WiFi has not begun (D-88).
static void earFirst() {
    if (!part() || !homeSaved()) return;
    early = true;
    auto load = [](void*) {
        speech_quiet(true);
        earLoad();
        speech_quiet(false);
        early = false;
        vTaskDelete(nullptr);
    };
    if (xTaskCreatePinnedToCore(load, "earfirst", 8192, nullptr, 1, nullptr, 0) != pdPASS) early = false;
}
static void begin(bool (*still)(), bool (*there)()) {
    isStill = still;
    isThere = there;
    if (!part()) return;
    if (homeSaved()) start();
}
// The cable. A Mini line begins with 'H', a command with '{'. Taken as it comes, never waited for: a line of 400
// characters needs 35 ms, and the pointer does not wait that long. true: the characters were ours.
static bool cableIn(HardwareSerial& s) {
    static hm::Lines lines;
    static bool inside = false;
    static uint32_t at = 0;
    if (inside && millis() - at > 1000) {
        inside = false;
        lines = hm::Lines();
    }
    if (!inside) {
        if (!s.available() || s.peek() != 'H') return false;
        inside = true;
    }
    while (s.available()) {
        at = millis();
        const char c = s.read();
        const int n = lines.take(c);
        if (n) {
            if (start()) {
                Line l;
                l.n = n > 0 ? n : 0;
                if (n > 0) memcpy(l.b, lines.b, n);
                if (xQueueSend(inQ, &l, 0) != pdTRUE) seen.cableLost++;
            }
            memset(&lines, 0, sizeof lines);
        }
        if (c == '\n') {
            inside = false;
            break;
        }
    }
    return true;
}
// The same talk with a paired computer over WiFi (companion.h, "home"). n 0: it only asks whether there is an answer. -1: this
// board cannot; else the length of the answer in out, 0 when there is none yet. Never waits: the computer asks again.
static int web(int slot, const uint8_t* b, size_t n, uint8_t* out) {
    if (!start()) return -1;
    Line l;
    const uint8_t from = 1 + slot;
    if (n) {
        xQueueReceive(webQ, &l, 0);  // an answer to something older helps nobody
        l.n = n;
        memcpy(l.b, b, n);
        l.from = from;
        if (xQueueSend(inQ, &l, 0) != pdTRUE) seen.cableLost++;
        return 0;
    }
    if (xQueuePeek(webQ, &l, 0) != pdTRUE || l.from != from || xQueueReceive(webQ, &l, 0) != pdTRUE) return 0;
    memcpy(out, l.b, l.n);
    return l.n;
}
static void cableOut(HardwareSerial& s) {
    Line l;
    char t[hm::P_LINE + 1];
    if (!outQ || xQueuePeek(outQ, &l, 0) != pdTRUE || s.availableForWrite() < 2 * (l.n + 4) + 6) return;
    xQueueReceive(outQ, &l, 0);
    t[0] = '\n';
    s.write((const uint8_t*)t, 1 + hm::toLine(l.b, l.n, t + 1));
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
    ~Held() {
        if (ok) xSemaphoreGive(lock);
    }
};
static const char* kindOf(uint8_t w) {
    static const char* const K[] = {"?", "mic", "button", "switch", "light", "number", "text", "speaker", "sign"};
    return w < hm::WHAT_END ? K[w] : K[0];
}
constexpr int PER_PAGE = 6;  // a home of 47 does not go through one answer: it would hold loop()
static String versionOf(uint32_t v) {
    char t[16];
    snprintf(t, sizeof t, "%u.%u.%u", (unsigned)(v >> 16 & 255), (unsigned)(v >> 8 & 255), (unsigned)(v & 255));
    return String(t);
}
static void list(JsonDocument& d, int from) {
    Book& b = core->book;
    const uint32_t now = millis();
    int next = 0, n = 0;
    d["core"] = core->target.id;
    d["unsaved"] = (bool)seen.unsaved;
    d["total"] = (int)seen.nodes;
    d["blind"] = core->roll.blind(now);  // all silent at once: that is this board's radio, not theirs
    JsonArray a = d["nodes"].to<JsonArray>();
    for (int i = max(1, from); i < 48; i++) {
        const hm::Entry* e = b.find(hm::P_NODE, i);
        if (!e || e->gone) continue;
        if (n++ == PER_PAGE) {
            next = i;
            break;
        }
        static const char* const S[] = {"unknown", "there", "silent", "away"};
        JsonObject o = a.add<JsonObject>();
        const auto& r = core->roll.n[i];
        o["node"] = i;
        o["name"] = (const char*)e->d + 32;
        o["room"] = (const char*)e->d + 56;
        o["is"] = S[core->roll.seen(i, now)];
        if (r.ever) o["ago"] = (now - r.seen) / 1000;
        {
            int32_t pv = 0;
            if (core->roll.value(i, hm::ALIVE, pv) && pv > 0) o["v"] = versionOf(pv);
        }
        {
            const hm::Spreader* w = core->program.w;
            if (w && w->node[i].known && w->node[i].r.tried == w->s.version && w->node[i].r.version < w->s.version &&
                w->node[i].r.tries >= hm::TRIES)
                o["back"] = true;
        }  // it tried the new one three times, and went back
        const auto& v = core->voice[i];
        if (v.ear.open || (v.er.on && v.er.speaking))
            o["hears"] = true;
        else if (v.er.on)
            o["works"] = true;  // somebody speaks to it; somebody works on what was said
        JsonArray ts = o["things"].to<JsonArray>();
        for (int t = 0; t < hm::MAX_THINGS; t++) {
            const hm::Entry* x = b.find(hm::P_THING, i << 4 | t);
            hm::Thing g;
            if (!x || !hm::sound(*x) || !hm::thingOf(*x, g)) continue;
            if (g.what == hm::SIGN) continue;  // its light's own language, nothing to switch
            JsonObject q = ts.add<JsonObject>();
            q["no"] = t;
            q["kind"] = kindOf(g.what);
            q["name"] = (const char*)g.name;
            int32_t v;
            if (g.what != hm::BUTTON && core->roll.value(i, t, v)) q["value"] = v;
            if (g.what != hm::BUTTON) {
                q["from"] = g.from;
                q["to"] = g.to;
                if (g.step > 1) q["step"] = g.step;
                if (g.scale) q["scale"] = g.scale;
                if (g.unit) q["unit"] = g.unit;
            }
            if (g.does & hm::SET) {
                q["set"] = true;
                if (g.danger > 1) q["danger"] = g.danger;
            }
            const int c = g.what == hm::BUTTON ? b.keyCore(i, t, 1) : -1;
            if (c >= 0) {
                q["keys"] = b.shortcut(i, t, 1, c);
                q["core"] = c;
            }
        }
    }
    if (next) d["next"] = next;
    if (from > 1) return;
    if (seen.program && core->program.taker) {
        JsonObject p = d["program"].to<JsonObject>();
        p["is"] = (int)seen.program;
        p["v"] = versionOf(core->program.taker->s.version);
    }  // 1 coming from the computer, 2 here and nobody needs it, 3 going out
    d["computers"] = (int)seen.ears;
    d["phrases"] = core->own.ready ? (int)seen.phrases : 0;  // who can understand speech at this moment
    JsonArray h = d["did"].to<JsonArray>();
    for (auto& k : core->did)
        if (k.id) {
            JsonObject q = h.add<JsonObject>();
            q["id"] = k.id;
            q["node"] = k.node;
            q["thing"] = k.thing;
            q["ok"] = k.r == hm::OK && k.told == hm::DID;
            q["why"] = k.r == hm::OK ? (int)k.told : 100 + k.r;
        }
}
// By hand, from a page: 0 a value outside of what the thing can do, or no such thing; else the number of this order. What became
// of it stands in the list.
static uint32_t set(int node, int no, int32_t v, bool yes) {
    const hm::Entry* x =
        node > 0 && node < 48 && no >= 0 && no < hm::MAX_THINGS ? core->book.find(hm::P_THING, node << 4 | no) : nullptr;
    hm::Thing g;
    uint32_t body;
    if (!x || !hm::sound(*x) || !hm::thingOf(*x, g) || !hm::allowed(g, v) ||
        !hm::order(no, v, hm::HAND | (yes ? hm::BACK : 0), body))
        return 0;
    uint8_t b[12] = {'O'};
    const uint32_t id = ++core->pageId ? core->pageId : ++core->pageId;
    hm::Open::w32(b + 1, id);
    hm::Open::w16(b + 5, node);
    hm::Open::w32(b + 7, body);
    b[11] = hm::again(g);
    core->order(b, false, -1, true);
    return id;
}
static void changed() {
    core->keys();
    core->sumAt = millis();
    core->saveAt = millis() + 400;
    seen.unsaved = true;
}
// nullptr: done. Otherwise what is wrong, for a person.
static const char* rename(int node, const char* name, const char* room) {
    const hm::Entry* e = core->book.find(hm::P_NODE, node);
    uint8_t d[80] = {};
    if (!e || e->gone) return "This Mini is not in the home any more";
    if (!*name) return "It needs a name";
    if (strlen(name) > hm::NAME || strlen(room) > hm::NAME) return "Too long: 23 letters at most, fewer in some scripts";
    memcpy(d, e->d, 32);
    strcpy((char*)d + 32, name);
    strcpy((char*)d + 56, room);
    if (!core->book.write(hm::P_NODE, node, d, 80)) return "This name cannot be used";
    changed();
    return nullptr;
}
static const char* bind(int node, int no, const char* s) {  // s empty: the button presses nothing any more
    const hm::Entry* x = no >= 0 && no < hm::MAX_THINGS ? core->book.find(hm::P_THING, node << 4 | no) : nullptr;
    hm::Thing g;
    if (!x || !hm::thingOf(*x, g) || g.what != hm::BUTTON) return "This Mini has no such button";
    if (!*s)
        core->book.remove(hm::P_KEY, node << 4 | no);
    else if (!core->book.bindKey(node, no, core->target.id, s))
        return "This shortcut cannot be used";
    changed();
    return nullptr;
}
static const char* removeNode(int node) {
    if (!core->book.remove(hm::P_NODE, node)) return "This Mini is not in the home any more";
    changed();
    return nullptr;
}
static bool needsRadio() { return seen.home && seen.nodes > 0; }  // a sleeping radio does not hear a Mini
static void forget() {                                            // factory reset: the home, its keys, the names of its rooms
    if (!part()) return;
    if (seen.running) {
        stopNow = true;
        for (int i = 0; i < 500 && !stopped; i++) delay(10);
        if (!stopped) return;  // never free what a task still uses; the caller sees home still true
        heap_caps_free(core);
        core = nullptr;
        vQueueDeleteWithCaps(airQ);
        vQueueDelete(inQ);
        vQueueDelete(webQ);
        vQueueDelete(outQ);
        vQueueDelete(keyQ);
        vSemaphoreDelete(sent);
        vSemaphoreDelete(lock);
        airQ = inQ = outQ = keyQ = webQ = nullptr;
        sent = lock = nullptr;
        stopNow = stopped = false;
    }
    for (uint32_t a : HOME_AT) eraseSector(a);
    for (uint32_t a : BOOK_AT)
        for (size_t i = 0; i < SECTORS; i++) eraseSector(a + i * SECTOR);
    seen.~Seen();
    new (&seen) Seen();
}
}  // namespace mini
