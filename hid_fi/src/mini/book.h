// The book of the home: which nodes belong to it, what they and their things are called, in which room, which button switches
// what - and the nodes' keys. Plain C++: every Core has it all, HID-Fi Companion too. Nobody is the boss: it may be changed on
// any computer or Core, also on two at once, also while others are off; they all end with the same book. (The home goes on when
// the computer is off.) The rules (each has a planted fault that book_sim.cpp has to catch):
//  - 191 the later change wins, everywhere, in whatever order they arrive; made at the same time: the higher editor's. All end
//  alike;
//  - 192 a removed key is dead for ever, whatever is written later: neither a Core that was off for a year nor a rename made
//  elsewhere at that moment brings a stolen Mini back (it needs a new pairing);       193 its key is wiped, only "removed" is
//  kept;
//  - 194 a change is newer than everything its editor has seen, or it would be lost without a word;              195 the same
//  number for a new Mini is a new entry, newer than the removal;
//  - 196 a damaged or senseless entry is refused as a whole;        197 a jump of the count that no person can have made is
//  refused: a mad Core must not lock the book for ever;
//  - 198 power may go while it is written: the old book or the new one, nothing between;         199 two things that a person
//  cannot tell apart by name are told.
#pragma once
#include "things.h"
#include "seal.h"
#ifndef ESP_PLATFORM
#ifndef HM_OWN_CRYPTO
#include <openssl/sha.h>
#endif
#else
#include <mbedtls/sha256.h>
#endif
namespace hm {
enum Page : uint8_t {
    P_NODE = 1,
    P_THING = 2,
    P_BOND = 3,
    P_DEAD = 4,
    P_KEY = 5,
    PAGE_END
};  // P_NODE id: node 1-47. P_THING id: node << 4 | thing. P_BOND id: 0-63. P_DEAD: 8 bytes of a removed key's hash, id: two of
    // them; count 1 and no editor, so that it is the same wherever it is written; never changed, never removed
constexpr uint32_t JUMP = 100000;
constexpr size_t DATA = 80, ENTRY = 12 + DATA;
constexpr int WHOLE_HOME = 600;  // entries in one home, the same for its computers and its HID-Fis: with less room a HID-Fi
                                 // leaves out what comes last, and nobody says so (2026-12-29: 27 Minis of 47)
struct Entry {
    uint32_t ver = 0;
    uint8_t page = 0, by = 0;
    uint16_t id = 0;
    bool gone = false;
    uint8_t n = 0, d[DATA] = {};
};
// data. P_NODE: key 32, name 24, room 24 (zero ended). P_THING: name 24, room 24 (empty: the node's), then what the node said of
// it (things.h, the 24 bytes before the name): so every Core and the voice know at once what it can do. The node itself still
// decides. P_BOND: from node, its button, to node, thing, how (1: the other way round), value 4
inline bool text(const uint8_t* s, bool may) {
    const size_t n = strnlen((const char*)s, 24);
    if (n > NAME || (!n && !may) || !utf8((const char*)s, n)) return false;
    for (size_t i = n; i < 24; i++)
        if (s[i]) return false;
    return true;
}
inline bool thingOf(const Entry& e, Thing& t) {
    if (e.page != P_THING || e.gone || e.n != 72) return false;
    uint8_t b[THING + NAME];
    const size_t k = strnlen((const char*)e.d, NAME);
    memcpy(b, e.d + 48, THING);
    b[0] = THING + k;
    b[23] = k;
    memcpy(b + THING, e.d, k);
    if (b[1] != (e.id & 15) || unpack(b, THING + k, t) != THING + k) return false;
    memcpy(t.room, e.d + 24, 24);
    t.room[NAME] = 0;
    return true;
}
inline bool thingIn(const Thing& t, const char* name, const char* room, uint8_t* d) {
    Thing x = t;
    memset(x.name, 0, sizeof x.name);
    strncpy(x.name, name, NAME);
    uint8_t b[THING + NAME];
    if (strlen(name) > NAME || strlen(room) > NAME || !pack(x, b, sizeof b)) return false;
    memset(d, 0, 72);
    strcpy((char*)d, name);
    strcpy((char*)d + 24, room);
    memcpy(d + 48, b, THING);
    d[48] = THING;
    d[71] = 0;
    return true;
}
// P_KEY id: node << 4 | button: this button presses a shortcut on the computer of one Core. data: Core, the shortcut as HID-Fi
// writes it (47, zero ended), then 8 bytes of the hash of the node's key: it is this Mini's, not its number's. A Mini that gets a
// freed number later must not press anything.
inline bool combo(const uint8_t* s) {
    const size_t n = strnlen((const char*)s, 47);
    if (HM_FAULT == 203) return true;
    if (!n || n > 46 || s[0] == ' ') return false;
    for (size_t i = 0; i < 47; i++)
        if (i < n ? s[i] < 0x20 || s[i] > 0x7E : s[i]) return false;
    return true;
}
inline bool sound(const Entry& e) {
    if (HM_FAULT == 196) return e.page && e.page < PAGE_END;
    if (!e.ver || !e.page || e.page >= PAGE_END || e.n > DATA) return false;
    const int node = e.page == P_THING || e.page == P_KEY ? e.id >> 4 : e.id;
    if (e.page == P_DEAD) {
        for (size_t i = 8; i < DATA; i++)
            if (e.d[i]) return false;
        return !e.gone && e.n == 8 && e.ver == 1 && !e.by && e.id == Open::r16(e.d);
    }
    if (e.page == P_BOND ? e.id > 63 : node < 1 || node > 47) return false;
    for (size_t i = e.n; i < DATA; i++)
        if (e.d[i]) return false;
    if (e.gone) return !e.n;
    if (e.page == P_NODE) {
        bool same = true;
        for (int i = 1; i < 32; i++) same &= e.d[i] == e.d[0];
        return e.n == 80 && !same && text(e.d + 32, false) && text(e.d + 56, true);
    }
    if (e.page == P_THING) {
        Thing t;
        return e.n == 72 && e.d[48] == THING && !e.d[71] && text(e.d, false) && text(e.d + 24, true) && thingOf(e, t);
    }
    if (e.page == P_KEY) return e.n == 56 && e.d[0] < 15 && combo(e.d + 1);
    return e.n == 9 && e.d[0] >= 1 && e.d[0] <= 47 && e.d[1] < MAX_THINGS && e.d[2] >= 1 && e.d[2] <= 47 && e.d[3] < MAX_THINGS &&
           e.d[4] <= 1 && e.d[0] != e.d[2];
}
// Homes are never of one version. What a later version writes (a kind of entry this one does not know, or a known kind in a way
// it does not understand) is kept and passed on like everything else, or two books would never be the same again and tell each
// other everything for ever; it is only not used. A key or a removal is always understood. So that an old version can also tidy
// up: kinds from OF_A_NODE on belong to the node id >> 4 and go with it.
constexpr uint8_t OF_A_NODE = 64;
inline bool fits(const Entry& e) {
    if (sound(e)) return true;
    if (HM_FAULT == 205 || !e.ver || !e.page || e.page == P_NODE || e.page == P_DEAD || e.n > DATA || (e.gone && e.n))
        return false;
    for (size_t i = e.n; i < DATA; i++)
        if (e.d[i]) return false;
    const int node = e.id >> 4;
    return e.page == P_BOND                                              ? e.id <= 63
           : e.page == P_THING || e.page == P_KEY || e.page >= OF_A_NODE ? node >= 1 && node <= 47
                                                                         : true;
}
template <int N> struct Book {
    Entry e[N];
    int n = 0;
    uint32_t top = 0;
    uint8_t me = 0;
    bool changed = false;
    void begin(uint8_t editor) {
        n = 0;
        top = 0;
        me = editor;
        changed = false;
    }
    Entry* find(uint8_t page, uint16_t id) {
        for (int i = 0; i < n; i++)
            if (e[i].page == page && e[i].id == id) return e + i;
        return nullptr;
    }
    static bool newer(const Entry& a, const Entry& b) {
        return a.ver != b.ver ? a.ver > b.ver : a.by != b.by ? a.by > b.by : memcmp(a.d, b.d, DATA) > 0;
    }
    static constexpr int KEPT = 24;  // places only for removals: taking somebody out never fails for want of room
    static void nameOf(const uint8_t* key, uint8_t* d) {
        uint8_t h[32];
        hash(key, 32, h);
        memcpy(d, h, 8);
    }
    bool dead(const Entry& x) {
        if (x.page != P_NODE || x.gone || HM_FAULT == 192) return false;
        uint8_t h[8];
        nameOf(x.d, h);
        return buried(h);
    }
    bool buried(const uint8_t* h) const {
        for (int i = 0; i < n; i++)
            if (e[i].page == P_DEAD && !memcmp(e[i].d, h, 8)) return true;
        return false;
    }
    static void bury(Entry& x) {
        x.gone = true;
        x.n = 0;
        memset(x.d, 0, DATA);
    }
    // from anybody (sealed on its way: peers.h). true: new to me, pass it on
    bool merge(Entry x) {
        if (!fits(x) || (x.ver > top + JUMP && HM_FAULT != 197)) return false;
        if (dead(x)) bury(x);
        if (x.page == P_DEAD && buried(x.d)) return false;
        Entry* o = x.page == P_DEAD ? nullptr : find(x.page, x.id);  // two removed keys may share an id: both stay
        if (o && !newer(x, *o) && HM_FAULT != 191) return false;
        if (o && HM_FAULT == 191 && x.ver == o->ver && x.by == o->by) return false;
        if (!o) {
            if (n == N) return false;
            o = &e[n++];
        }
        *o = x;
        if (x.page == P_DEAD)
            for (int i = 0; i < n; i++)
                if (dead(e[i])) bury(e[i]);
        if (x.ver > top && HM_FAULT != 194) top = x.ver;
        return changed = true;
    }
    // a person changes something here. false: senseless, or no room
    bool write(uint8_t page, uint16_t id, const uint8_t* d, uint8_t len) {
        Entry x;
        x.page = page;
        x.id = id;
        x.by = me;
        const Entry* o = find(page, id);
        if (len > DATA || (!o && n >= N - KEPT)) return false;
        x.ver = HM_FAULT == 195 && o && o->gone ? 1 : top + 1;
        x.n = len;
        memcpy(x.d, d, len);
        return sound(x) && merge(x);
    }
    bool remove(uint8_t page, uint16_t id) {
        Entry* o = find(page, id);
        if (!o || o->gone) return false;
        if (page == P_NODE && HM_FAULT != 193) {
            Entry k;
            k.page = P_DEAD;
            k.by = 0;
            k.ver = 1;
            k.n = 8;
            nameOf(o->d, k.d);
            k.id = Open::r16(k.d);
            merge(k);
            o = find(page, id);
        }
        Entry x;
        x.page = page;
        x.id = id;
        x.by = me;
        x.ver = top + 1;
        x.gone = true;
        if (HM_FAULT == 193) {
            o->gone = true;
            o->ver = x.ver;
            o->by = me;
            top++;
            return changed = true;
        }
        const bool r = merge(x);
        if (page == P_NODE)
            for (int i = 0; i < n; i++) {
                if (e[i].gone) continue;
                if (((e[i].page == P_THING || (e[i].page == P_KEY && HM_FAULT != 201) ||
                      (e[i].page >= OF_A_NODE && HM_FAULT != 206)) &&
                     e[i].id >> 4 == id) ||
                    (e[i].page == P_BOND && (e[i].d[0] == id || e[i].d[2] == id))) {
                    remove(e[i].page, e[i].id);
                }
            }
        return r;
    }
    // A person says what a button does. false: no such Mini, or no shortcut
    bool bindKey(uint16_t node, uint8_t no, uint8_t core, const char* s) {
        const Entry* o = find(P_NODE, node);
        if (!o || o->gone || no >= MAX_THINGS || strlen(s) > 46) return false;
        uint8_t d[56] = {};
        d[0] = core;
        strcpy((char*)d + 1, s);
        nameOf(o->d, d + 48);
        return write(P_KEY, node << 4 | no, d, 56);
    }
    // What this Core has to press when that button says v; nullptr: nothing. Only the press counts, not the letting go.
    const char* shortcut(uint16_t node, uint8_t no, int32_t v, uint8_t core) {
        if (v != 1 || no >= MAX_THINGS) return nullptr;
        const Entry *k = find(P_KEY, node << 4 | no), *o = find(P_NODE, node);
        if (!k || k->gone || !o || o->gone || (!sound(*k) && HM_FAULT != 207) || (k->d[0] != core && HM_FAULT != 202))
            return nullptr;
        uint8_t h[8];
        nameOf(o->d, h);
        return memcmp(h, k->d + 48, 8) && HM_FAULT != 204 ? nullptr : (const char*)k->d + 1;
    }
    // The Core whose computer that button's shortcut is for, or -1: the Mini has to ask that one.
    int keyCore(uint16_t node, uint8_t no, int32_t v) {
        const Entry* k = find(P_KEY, node << 4 | no);
        return k && !k->gone && shortcut(node, no, v, k->d[0]) ? k->d[0] : -1;
    }
    // The same for the same book, whatever the order: Cores say it now and then, and only who differs sends his book.
    uint64_t sum() const {
        uint64_t s = 0;
        for (int i = 0; i < n; i++) {
            uint8_t h[32], b[ENTRY];
            put(e[i], b);
#ifdef ESP_PLATFORM
            mbedtls_sha256(b, ENTRY, h, 0);
#elif defined(HM_OWN_CRYPTO)
            hm_sha256(b, ENTRY, h);
#else
            SHA256(b, ENTRY, h);
#endif
            uint64_t v;
            memcpy(&v, h, 8);
            s += v;
        }
        return s;
    }
    static void put(const Entry& x, uint8_t* b) {
        Open::w32(b, x.ver);
        b[4] = x.page;
        b[5] = x.by;
        Open::w16(b + 6, x.id);
        b[8] = x.gone;
        b[9] = x.n;
        b[10] = b[11] = 0;
        memcpy(b + 12, x.d, DATA);
    }
    static Entry get(const uint8_t* b) {
        Entry x;
        x.ver = Open::r32(b);
        x.page = b[4];
        x.by = b[5];
        x.id = Open::r16(b + 6);
        x.gone = b[8];
        x.n = b[9];
        memcpy(x.d, b + 12, DATA);
        return x;
    }
    // To flash, in two places in turn; the count and the hash come last. Nobody is told "removed" before that is done.
    // save(place, bytes, size) may be cut off anywhere. room: 8 + n * ENTRY + 32
    size_t pack(uint32_t count, uint8_t* b, size_t room) const {
        const size_t z = 8 + (size_t)n * ENTRY;
        if (room < z + 32) return 0;
        Open::w32(b, count);
        Open::w32(b + 4, n);
        for (int i = 0; i < n; i++) put(e[i], b + 8 + i * ENTRY);
        hash(b, z, b + z);
        return z + 32;
    }
    static bool good(const uint8_t* b, size_t room, uint32_t& count) {
        if (room < 40) return false;
        const uint32_t k = Open::r32(b + 4);
        if (k > (uint32_t)N || 8 + k * ENTRY + 32 > room) return false;
        uint8_t h[32];
        hash(b, 8 + k * ENTRY, h);
        count = Open::r32(b);
        return !memcmp(h, b + 8 + k * ENTRY, 32) || HM_FAULT == 198;
    }
    bool load(const uint8_t* b) {
        const uint32_t k = Open::r32(b + 4);
        n = 0;
        top = 0;
        for (uint32_t i = 0; i < k; i++) {
            const Entry x = get(b + 8 + i * ENTRY);
            if (!fits(x)) continue;
            e[n++] = x;
            if (x.ver > top) top = x.ver;
        }
        return true;
    }
    static void hash(const uint8_t* b, size_t z, uint8_t* h) {
#ifdef ESP_PLATFORM
        mbedtls_sha256(b, z, h, 0);
#elif defined(HM_OWN_CRYPTO)
        hm_sha256(b, z, h);
#else
        SHA256(b, z, h);
#endif
    }
    const char* room(const Entry& t) {
        if (t.d[24]) return (const char*)t.d + 24;
        Entry* o = find(P_NODE, t.id >> 4);
        return o && !o->gone ? (const char*)o->d + 56 : "";
    }
    // All things of the home as the voice needs them (meaning.h): ids[i] is node << 4 | thing. Things of a node that is gone are
    // left out.
    int all(Thing* t, uint16_t* ids, int most) {
        int k = 0;
        for (int i = 0; i < n && k < most; i++) {
            if (e[i].page != P_THING || e[i].gone || !sound(e[i])) continue;
            const Entry* o = find(P_NODE, e[i].id >> 4);
            if (!o || o->gone || !thingOf(e[i], t[k])) continue;
            strcpy(t[k].room, room(e[i]));
            ids[k++] = e[i].id;
        }
        return k;
    }
    // Two things with one name in one room: "turn on the lamp" would always have to ask which. -> the first pair, or false
    bool alike(uint16_t& a, uint16_t& b) {
        auto low = [](const char* x, const char* y) {
            for (;; x++, y++) {
                const char p = *x >= 'A' && *x <= 'Z' ? *x + 32 : *x, q = *y >= 'A' && *y <= 'Z' ? *y + 32 : *y;
                if (p != q) return false;
                if (!p) return true;
            }
        };
        if (HM_FAULT != 199)
            for (int i = 0; i < n; i++)
                for (int k = i + 1; k < n; k++)
                    if (e[i].page == P_THING && e[k].page == P_THING && !e[i].gone && !e[k].gone && sound(e[i]) && sound(e[k]) &&
                        low((char*)e[i].d, (char*)e[k].d) && low(room(e[i]), room(e[k]))) {
                        a = e[i].id;
                        b = e[k].id;
                        return true;
                    }
        return false;
    }
};
}  // namespace hm
