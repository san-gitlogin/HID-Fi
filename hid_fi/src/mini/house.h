// The computer's side of a home, without any cable, file, window or clock of its own: what it knows (House), how it sets up a
// Mini or a Core on a cable (Adopt), how it talks with a Core (CoreLine). Plain C++; used by keeper/ and by HID-Fi's Companion
// (Rust, through a C interface).
//
// Whoever uses it does the rest: carries bytes, saves House::plain() sealed, gives the time. The rules (house_sim.cpp plants a
// fault for each):
//  - 231 a Mini's new key is saved before it is handed over: `mustSave` stops everything until saved() was called;       232
//  another board on the same cable in the middle: stop, never go on with it;
//  - 233 what already belongs to another home is only taken when a person said yes;        234 what a Mini says it has is written
//  down whole or not at all;
//  - 235 no number is given to two Minis, also not one whose setting up was cut off;        236 names that a person gave stay
//  when the same Mini is set up again;
//  - 237 "kept" is only what the Core said after writing it down;                           238 a Core is given the book one
//  entry at a time, or a slow cable makes the last ones too late;
//  - 240 a key that a Mini has is not forgotten before it stands in the book: pulled out between the two, it would be a stranger
//  in its own home;
//  - 271 a HID-Fi that was lost holds every key of the home: after renew() none of them is good any more;      272 nor is one of
//  the Minis' keys;
//      273 names, rooms and shortcuts stay;      274 which Minis have to be plugged in once more is said;
//  - 275 what is said again every few seconds is said once then, not as often as somebody asks whether there is anything to say;
//  - 239 a board that answers nonsense, or nothing, ends in words and in time, never in waiting.
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "book.h"
#include "ladder.h"
#include "meaning.h"
#include "pair.h"
#include "pack.h"
#include "peers.h"
#include "stock.h"
#include "courier.h"
#include "roll.h"
namespace hm {
using Random = std::function<void(uint8_t*, size_t)>;
inline std::string js(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += (char)c;
        } else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else
            o += (char)c;
    }
    return o + "\"";
}
inline std::string macText(const uint8_t* m) {
    char b[13];
    for (int i = 0; i < 6; i++) snprintf(b + 2 * i, 3, "%02x", m[i]);
    return b;
}

struct House {
    static constexpr int ENTRIES = WHOLE_HOME;
    using Bk = Book<ENTRIES>;
    struct Mac {
        uint8_t mac[6] = {};
        bool hasFresh = false;
        uint16_t node = 0;
        uint8_t fresh[32] = {};
    };  // a Mini that was set up here, or is being set up
    Bk book;
    uint8_t home[8] = {}, key[32] = {}, cores[1 + CORES * 7] = {};
    std::vector<Mac> known;
    uint32_t count = 0;
    bool open = false;
    Thing things[200];
    uint16_t ids[200];
    int nThings = 0;

    void fresh(const Random& rnd) {
        rnd(home, 8);
        rnd(key, 32);
        memset(cores, 0, sizeof cores);
        known.clear();
        book.begin(100);
        count = 0;
        open = true;
    }
    static constexpr uint8_t OLD =
        0x4F;  // in Mac::fresh while there is no fresh key: this Mini still has a key of the home before
    // A HID-Fi was lost or stolen. A new home with the same names; the HID-Fis join it again, and each Mini gets its new key over
    // its cable.
    void renew(const Random& rnd) {
        const std::vector<Mac> was = known;
        std::vector<Entry> nodes, more;
        uint8_t before[40];
        memcpy(before, home, 8);
        memcpy(before + 8, key, 32);
        for (int i = 0; i < book.n; i++) {
            const Entry& q = book.e[i];
            if (q.gone) continue;
            if (q.page == P_NODE)
                nodes.push_back(q);
            else if ((q.page == P_THING || q.page == P_KEY) && node(q.id >> 4))
                more.push_back(q);
        }
        fresh(rnd);
        if (HM_FAULT == 271) {
            memcpy(home, before, 8);
            memcpy(key, before + 8, 32);
        }
        for (auto& q : nodes) {
            uint8_t k[32];
            rnd(k, 32);
            if (HM_FAULT == 272) memcpy(k, q.d, 32);
            writeNode(q.id, k, (const char*)q.d + 32, HM_FAULT == 273 ? "" : (const char*)q.d + 56);
        }
        for (auto& q : more) {
            if (q.page == P_THING)
                book.write(P_THING, q.id, q.d, 72);
            else
                book.bindKey(q.id >> 4, q.id & 15, q.d[0], (const char*)q.d + 1);
        }
        for (auto& k : was)
            if (node(k.node)) {
                Mac m;
                memcpy(m.mac, k.mac, 6);
                m.node = k.node;
                m.fresh[0] = HM_FAULT == 274 ? 0 : OLD;
                known.push_back(m);
            }
    }
    bool old(int n) const {
        for (auto& k : known)
            if (k.node == n) return !k.hasFresh && k.fresh[0] == OLD;
        return false;
    }
    // Everything, in the clear: only ever sealed on a disk. Empty: it does not fit.
    std::vector<uint8_t> plain() {
        std::vector<uint8_t> v;
        auto add = [&](const void* p, size_t n) { v.insert(v.end(), (const uint8_t*)p, (const uint8_t*)p + n); };
        auto w32 = [&](uint32_t x) {
            uint8_t b[4];
            Open::w32(b, x);
            add(b, 4);
        };
        add(home, 8);
        add(key, 32);
        add(cores, sizeof cores);
        w32((uint32_t)known.size());
        for (auto& k : known) {
            const uint8_t h[3] = {k.hasFresh, (uint8_t)k.node, (uint8_t)(k.node >> 8)};
            add(k.mac, 6);
            add(h, 3);
            add(k.fresh, 32);
        }
        std::vector<uint8_t> b(8 + ENTRIES * ENTRY + 32);
        const size_t z = book.pack(++count, b.data(), b.size());
        if (!z) return {};
        add(b.data(), z);
        return v;
    }
    bool read(const uint8_t* q, size_t n) {
        const size_t fix = 40 + sizeof cores + 4;
        const uint8_t* end = q + n;
        open = false;
        if (n < fix + 40) return false;
        memcpy(home, q, 8);
        memcpy(key, q + 8, 32);
        memcpy(cores, q + 40, sizeof cores);
        if (cores[0] > CORES) return false;
        q += 40 + sizeof cores;
        const uint32_t m = Open::r32(q);
        q += 4;
        if (m > 200 || (size_t)(end - q) < m * 41 + 40) return false;
        known.clear();
        for (uint32_t i = 0; i < m; i++, q += 41) {
            Mac k;
            memcpy(k.mac, q, 6);
            k.hasFresh = q[6];
            k.node = Open::r16(q + 7);
            memcpy(k.fresh, q + 9, 32);
            known.push_back(k);
        }
        if (!Bk::good(q, end - q, count)) return false;
        book.begin(100);
        return open = book.load(q);
    }

    // ---- who is who
    Mac* of(const uint8_t* m) {
        for (auto& k : known)
            if (!memcmp(k.mac, m, 6)) return &k;
        return nullptr;
    }
    Entry* node(int n) {
        Entry* e = n > 0 && n < 48 ? book.find(P_NODE, n) : nullptr;
        return e && !e->gone ? e : nullptr;
    }
    Known asKnown(const uint8_t* mac) {
        Known e;
        memcpy(e.mac, mac, 6);
        const Mac* k = of(mac);
        if (!k) return e;
        e.node = k->node;
        e.hasFresh = k->hasFresh;
        memcpy(e.fresh, k->fresh, 32);
        if (const Entry* b = node(k->node)) {
            e.hasKey = true;
            memcpy(e.key, b->d, 32);
        }
        return e;
    }
    int freeNode() {
        for (int i = 1; i < 48; i++) {
            bool used = false;
            if (HM_FAULT != 235)
                for (auto& z : known) used |= z.node == i;
            if (!used && !node(i)) return i;
        }
        return 0;
    }

    // ---- a person changes something. nullptr: done; otherwise what is wrong, in words
    static bool nameOk(const std::string& n, const std::string& r) {
        return !n.empty() && n.size() <= NAME && r.size() <= NAME && utf8(n.c_str(), n.size()) && utf8(r.c_str(), r.size());
    }
    bool writeNode(int n, const uint8_t* k, const std::string& name, const std::string& room) {
        uint8_t d[80] = {};
        if (!nameOk(name, room)) return false;
        memcpy(d, k, 32);
        memcpy(d + 32, name.data(), name.size());
        memcpy(d + 56, room.data(), room.size());
        if (!book.write(P_NODE, n, d, 80)) return false;
        for (int i = 0; i < book.n; i++) {
            const Entry e = book.e[i];
            if (e.page != P_KEY || e.gone || e.id >> 4 != n) continue;
            uint8_t h[8];
            Bk::nameOf(k, h);
            if (memcmp(h, e.d + 48, 8)) book.bindKey(n, e.id & 15, e.d[0], (const char*)e.d + 1);
        }  // the same Mini with a new key keeps its shortcuts
        return true;
    }
    const char* rename(int n, const std::string& name, const std::string& room) {
        const Entry* e = node(n);
        if (!e) return "no such Mini";
        uint8_t k[32];
        memcpy(k, e->d, 32);
        return writeNode(n, k, name, room) ? nullptr : "the name or the room is too long (23 letters) or empty";
    }
    const char* thing(int n, int no, const std::string& name, const std::string& room) {
        const Entry* e = node(n) ? book.find(P_THING, n << 4 | (no & 15)) : nullptr;
        Thing t;
        uint8_t d[72];
        if (!e || !thingOf(*e, t)) return "no such thing";
        return !name.empty() && nameOk(name, room) && thingIn(t, name.c_str(), room.c_str(), d) &&
                       book.write(P_THING, n << 4 | no, d, 72)
                   ? nullptr
                   : "the name or the room is too long (23 letters) or empty";
    }
    const char* shortcut(int n, int no, int core, const std::string& s) {
        const Entry* e = node(n) ? book.find(P_THING, n << 4 | (no & 15)) : nullptr;
        Thing t;
        if (!e || !thingOf(*e, t) || t.what != BUTTON) return "that is no button";
        if (s.empty()) return book.remove(P_KEY, n << 4 | no) ? nullptr : "it presses nothing";
        return book.bindKey(n, no, core, s.c_str()) ? nullptr : "that is no shortcut";
    }
    const char* remove(int n) {
        if (!node(n) || !book.remove(P_NODE, n)) return "no such Mini";
        for (size_t i = 0; i < known.size();)
            if (known[i].node == n)
                known.erase(known.begin() + i);
            else
                i++;
        return nullptr;
    }

    // ---- what there is, as JSON. Never a key.
    static const char* kind(uint8_t w) {
        static const char* const K[] = {"", "mic", "button", "switch", "light", "number", "text", "speaker", "sign"};
        return w < WHAT_END ? K[w] : "";
    }
    std::string thingJson(const Entry& e) {
        Thing t;
        if (!thingOf(e, t)) return "{}";
        char b[220];
        snprintf(b, sizeof b, "\"danger\":%d,\"from\":%d,\"to\":%d,\"step\":%d,\"scale\":%d,\"unit\":%d,\"set\":%s", t.danger,
                 (int)t.from, (int)t.to, (int)t.step, t.scale, t.unit, t.does & SET ? "true" : "false");
        std::string k;
        const Entry* q = book.find(P_KEY, e.id);
        if (q && !q->gone && sound(*q)) k = ",\"keys\":" + js((const char*)q->d + 1) + ",\"core\":" + std::to_string(q->d[0]);
        return "{\"no\":" + std::to_string(e.id & 15) + ",\"kind\":\"" + kind(t.what) + "\",\"name\":" + js(t.name) +
               ",\"room\":" + js(book.room(e)) + "," + b + k + "}";
    }
    std::string list() {
        std::string l, c;
        for (int i = 0; i < book.n; i++) {
            const Entry& e = book.e[i];
            if (e.page != P_NODE || e.gone) continue;
            std::string t;
            for (int k = 0; k < book.n; k++)
                if (book.e[k].page == P_THING && !book.e[k].gone && book.e[k].id >> 4 == e.id && sound(book.e[k]))
                    t += (t.empty() ? "" : ",") + thingJson(book.e[k]);
            std::string m;
            for (auto& k : known)
                if (k.node == e.id) m = macText(k.mac);
            l += (l.empty() ? "" : ",") + std::string("{\"node\":") + std::to_string(e.id) +
                 ",\"name\":" + js((const char*)e.d + 32) + ",\"room\":" + js((const char*)e.d + 56) + ",\"mac\":" + js(m) +
                 (old(e.id) ? ",\"old\":true" : "") + ",\"things\":[" + t + "]}";
        }
        for (int i = 0; i < cores[0]; i++) {
            const uint8_t* q = cores + 1 + 7 * i;
            c += (c.empty() ? "" : ",") + std::string("{\"core\":") + std::to_string(q[0]) + ",\"mac\":" + js(macText(q + 1)) +
                 "}";
        }
        return "{\"nodes\":[" + l + "],\"cores\":[" + c + "]}";
    }
    // What people call the things and rooms here, a line for each: "lamp", "kitchen lamp", "kitchen"
    std::string names() {
        nThings = book.all(things, ids, 200);
        std::string l = "\n";
        auto once = [&l](std::string w) {
            for (auto& c : w)
                if (c >= 'A' && c <= 'Z') c += 32;
            if (!w.empty() && l.find("\n" + w + "\n") == std::string::npos) l += w + "\n";
        };
        auto said = [this](int i) { return things[i].what != MIC && things[i].what != BUTTON && things[i].what != SIGN; };
        for (int i = 0; i < nThings; i++)
            if (said(i)) {
                const std::string n = things[i].name, r = things[i].room;
                once(n);
                if (!r.empty()) once(r + " " + n);
            }
        for (int i = 0; i < nThings; i++)
            if (said(i)) once(things[i].room);
        return l.substr(1);
    }
    // What a sentence means in this home; room: where the Mini that heard it stands
    std::string acts(const std::string& room, const std::string& text) {
        nThings = book.all(things, ids, 200);
        static Meaning m;
        m.of(text.c_str(), things, nThings, room.c_str(), 1, 2);
        static const char* const IS[] = {"set", "read", "confirm", "never", "which", "range", "later", "unknown"};
        std::string l;
        for (int i = 0; i < m.acts; i++) {
            const Act& q = m.a[i];
            l += (l.empty() ? "" : ",") + std::string("{\"is\":\"") + IS[q.is] + "\"" +
                 (q.thing >= 0
                      ? ",\"node\":" + std::to_string(ids[q.thing] >> 4) + ",\"thing\":" + std::to_string(ids[q.thing] & 15) +
                            ",\"name\":" + js(std::string(things[q.thing].room) + " / " + things[q.thing].name) +
                            ",\"value\":" + std::to_string(q.value)
                      : "") +
                 "}";
        }
        return "[" + l + "]";
    }
};

// One board on one cable is made part of the home. Whoever uses it: give in() every message of pair.h that comes, send what out()
// gives (pair.h toLine), call it often; when mustSave, save the house and say saved().
struct Adopt {
    enum What { LOOK, MINI, CORE };
    enum State { WORKING, GOOD, BAD };
    static constexpr uint32_t AGAIN = 400, GIVE_MS = 1500, WHOLE = 12000;
    House& h;
    Random rnd;
    What what;
    std::string name, room;
    int core;
    bool yes;
    State state = WORKING;
    std::string why;
    bool ask = false, mustSave = false;
    uint8_t mac[6] = {};
    int node = 0;
    bool belongs = false, mine = false;
    uint16_t place = 0;
    Adopt(House& h_, Random r, What w, std::string n = "", std::string ro = "", int c = 0, bool y = false)
        : h(h_), rnd(std::move(r)), what(w), name(std::move(n)), room(std::move(ro)), core(c), yes(y) {}
    void start(uint32_t now) {
        began = now;
        if (what == MINI && !House::nameOk(name, room)) {
            fail("the name or the room is too long (23 letters) or empty");
            return;
        }
        if (what == MINI && !h.cores[0]) {
            fail("this home has no HID-Fi yet: add one first");
            return;
        }
        if (what == CORE && (core < 0 || core > 7)) {
            fail("a HID-Fi has a number from 0 to 7");
            return;
        }
        who(now);
    }
    // -> bytes of a message for the board, or 0. It says the same again until it is answered.
    size_t out(uint32_t now, uint8_t* o) {
        if (state != WORKING || mustSave) return 0;
        if (now - began > WHOLE && HM_FAULT != 239) {
            fail(heard ? "it does not answer as it should" : "nothing answers on this cable");
            return 0;
        }
        if ((int32_t)(now - next) < 0) return 0;
        if (++tries > (step == GIVING ? 3 : 20)) {
            if (step == GIVING) {
                who(now);
                return 0;
            }
            if (HM_FAULT != 239) {
                fail(heard ? "it does not answer as it should" : "nothing answers on this cable");
                return 0;
            }
        }
        next = now + (step == GIVING ? GIVE_MS : AGAIN);
        rnd(question, ASK);
        seq++;
        if (!seq) seq = 1;
        if (step == ASKING) return askWho(seq, question, o);
        if (step == READING) return askWhat(seq, question, (uint8_t)at, o);
        Paired p;
        memcpy(p.home, h.home, 8);
        if (what == CORE) {
            memcpy(p.key, h.key, 32);
            p.node = asCore(core);
        } else {
            memcpy(p.key, e.fresh, 32);
            p.node = e.node;
            p.n = h.cores[0];
            memcpy(p.core, h.cores + 1, p.n * 7u);
        }
        return giveIt(seq, question, mac, yes || HM_FAULT == 233, p, o);
    }
    void saved() { mustSave = false; }
    void in(const uint8_t* a, int n, uint32_t now) {
        if (state != WORKING || mustSave || n < (int)(3 + WHO_LEN) || a[1] != seq || !(a[0] & ANSWER)) return;
        const uint8_t* w = a + 3;
        const uint8_t verb = a[0] & 0x7F;
        if (verb != (step == ASKING ? WHO : step == GIVING ? GIVE : WHAT_HAVE)) return;
        if (!heard)
            memcpy(mac, w + 1, 6);
        else if (memcmp(mac, w + 1, 6) && HM_FAULT != 232) {
            fail("another board is on the cable now");
            return;
        }
        heard = true;
        if (step == ASKING)
            asked(w, now);
        else if (step == GIVING) {
            if (a[2] == G_HAS_HOME) {
                ask = true;
                fail("it belongs to another home");
                return;
            }
            who(now);
        } else
            had(a, n, now);
    }

private:
    enum Step { ASKING, GIVING, READING } step = ASKING;
    Known e;
    uint8_t question[ASK] = {}, seq = 0;
    uint32_t next = 0, began = 0;
    int tries = 0, at = 0, all = 0, rounds = 0;
    bool heard = false;
    std::vector<Thing> got;
    void fail(const char* s) {
        state = BAD;
        why = s;
    }
    void who(uint32_t now) {
        step = ASKING;
        tries = 0;
        next = now;
        if (++rounds > 8) fail("it does not answer as it should");
    }
    void asked(const uint8_t* w, uint32_t now) {
        belongs = w[0];
        place = Open::r16(w + 15);
        const bool homes = w[0] && proves(h.key, question, w);
        e = h.asKnown(mac);
        const bool known = w[0] && ((e.hasKey && proves(e.key, question, w)) || (e.hasFresh && proves(e.fresh, question, w)));
        mine = homes || known;
        if (what == LOOK) {
            node = known ? e.node : 0;
            state = GOOD;
            why = !w[0] ? "new: it belongs nowhere" : mine ? "it belongs to this home" : "it belongs to another home";
            return;
        }
        if (what == CORE) {
            if (h.of(mac)) {
                fail("this one is a Mini of this home");
                return;
            }
            if (homes && place == asCore(core)) {
                uint8_t c[sizeof h.cores] = {};
                for (int i = 0; i < h.cores[0]; i++) {
                    const uint8_t* q = h.cores + 1 + 7 * i;
                    if (q[0] != core && memcmp(q + 1, mac, 6)) memcpy(c + 1 + 7 * c[0]++, q, 7);
                }
                uint8_t* q = c + 1 + 7 * c[0]++;
                q[0] = (uint8_t)core;
                memcpy(q + 1, mac, 6);
                memcpy(h.cores, c, sizeof c);
                state = GOOD;
                why = "it is a HID-Fi of this home";
                mustSave = true;
                return;
            }
            if (w[0] && !homes && !yes && HM_FAULT != 233) {
                ask = true;
                fail("it belongs to another home");
                return;
            }
            give(now);
            return;
        }
        const Step st = hold(decide(e, question, w, yes || HM_FAULT == 233, [&](uint8_t* z) { rnd(z, 32); }));
        (void)st;
        if (state != WORKING) return;
        House::Mac* k = h.of(mac);
        if (!k) {
            const int f = h.freeNode();
            if (!f) {
                fail("this home is full: 47 Minis");
                return;
            }
            House::Mac m;
            memcpy(m.mac, mac, 6);
            m.node = (uint16_t)f;
            h.known.push_back(m);
            k = &h.known.back();
        }
        node = e.node = k->node;
        const Entry* in = h.node(k->node);
        const bool noted = in && !memcmp(in->d, e.key, 32);
        k->hasFresh = e.hasFresh || (!noted && HM_FAULT != 240);
        if (e.hasFresh)
            memcpy(k->fresh, e.fresh, 32);
        else if (k->hasFresh)
            memcpy(k->fresh, e.key, 32);
        else
            memset(k->fresh, 0, 32);
        if (last == GIVE_IT) {
            give(now);
            mustSave = HM_FAULT != 231;
        } else {
            step = READING;
            at = 0;
            all = 1;
            tries = 0;
            next = now;
            got.clear();
        }
    }
    hm::Step last = READY;
    Step hold(hm::Step s) {
        last = s;
        if (s == ASK_PERSON) {
            ask = true;
            fail("it belongs to another home");
        } else if (s == WRONG_ONE)
            fail("another board is on the cable now");
        return ASKING;
    }
    void give(uint32_t now) {
        step = GIVING;
        tries = 0;
        next = now;
    }
    void had(const uint8_t* a, int n, uint32_t now) {
        const uint8_t* z = a + 3 + WHO_LEN;
        Thing t;
        if (a[2] || n < (int)(3 + WHO_LEN + 1) || !(all = z[0]) || all > MAX_THINGS || !unpack(z + 1, n - 4 - WHO_LEN, t)) {
            fail("what it says of itself makes no sense: nothing was written down");
            return;
        }
        got.push_back(t);
        if (HM_FAULT == 234 && !write()) return;
        if (++at < all) {
            tries = 0;
            next = now;
            return;
        }
        if (wrong(got.data(), (int)got.size())) {
            fail("what it says of itself makes no sense: nothing was written down");
            return;
        }
        if (!write()) return;
        if (House::Mac* k = h.of(mac)) {
            k->hasFresh = false;
            memset(k->fresh, 0, 32);
        }
        state = GOOD;
        why = "it belongs to this home";
        mustSave = true;
    }
    bool write() {
        const Entry* b = h.node(e.node);
        (void)b;
        if (!h.writeNode(e.node, e.key, name, room)) {
            fail("the home's book is full");
            return false;
        }
        for (auto& t : got) {
            const uint16_t id = e.node << 4 | t.no;
            const Entry* o = h.book.find(P_THING, id);
            const bool had = o && !o->gone && HM_FAULT != 236;
            const std::string nm = had ? (const char*)o->d : t.name, rm = had ? (const char*)o->d + 24 : "";
            uint8_t d[72];
            if (!thingIn(t, nm.c_str(), rm.c_str(), d) || !h.book.write(P_THING, id, d, 72)) {
                fail("the home's book is full");
                return false;
            }
        }
        return true;
    }
};

// The talk with one Core, over WiFi or a cable. in(): a sealed message; out(): sealed messages to send, one after the other;
// events(): what a person or the rest of the program should know, as JSON; sound goes to `hear`.
struct CoreLine {
    House& h;
    Random rnd;
    Peers p;
    int me;
    bool listens;
    std::vector<std::string> events;
    std::function<void(int node, uint32_t call, uint16_t place, const int16_t* pcm)> hear;  // pcm nullptr: 20 ms that are missing
    bool friends = false, same = false, kept = false, changed = false;
    int gave = 0;
    struct Call {
        uint32_t call = 0, again = 0;
        uint16_t next = 0;
        bool any = false;
    } calls[NODES];
    struct Want {
        uint32_t at;
        bool told = false;
    };
    std::vector<Want> wants;
    uint32_t firstId = 0;
    struct There {
        uint8_t is = NOT_YET, mic = 0;
        uint16_t ago = 65535;
        uint32_t version = 0, at = 0;
        bool told = false;
    } there[NODES];  // what the Core hears from the Minis; old news is no news (246 a node that is not in the book; 247 the Core
                     // has not said it for STATES_OLD)
    static constexpr uint32_t STATES_OLD = 15000;
    There state(int n, uint32_t now) const {
        return n > 0 && n < NODES && there[n].told && (now - there[n].at < STATES_OLD || HM_FAULT == 247) ? there[n] : There();
    }
    CoreLine(House& h_, Random r, int me_, bool l) : h(h_), rnd(std::move(r)), me(me_), listens(l) {}
    void start(uint32_t now) {
        uint64_t s;
        rnd((uint8_t*)&s, 8);
        rnd((uint8_t*)&firstId, 4);
        p.start((uint8_t)me, h.key, s, now);
        began = heardAt = now;
        sumAt = now;
    }
    bool out(uint32_t now, std::vector<uint8_t>& w) {
        if (!q.empty()) {
            w = std::move(q.front());
            q.erase(q.begin());
            return true;
        }
        if (giving >= 0) {
            if (giving < h.book.n) {
                uint8_t m[1 + ENTRY];
                m[0] = 'B';
                House::Bk::put(h.book.e[giving++], m + 1);
                say(m, sizeof m, now);
                gave++;
                if (HM_FAULT == 238)
                    while (giving < h.book.n) {
                        House::Bk::put(h.book.e[giving++], m + 1);
                        say(m, sizeof m, now);
                        gave++;
                    }
            } else {
                giving = -1;
                gaveAt = stamp(now);
                sum(now);
            }
        } else if ((int32_t)(now - sumAt) >= 0)
            sum(now);
        else if (listens && friends && (!voiceAt || now - voiceAt > 4000)) {
            voiceAt = HM_FAULT == 275 ? now | 1 : stamp(now);
            const uint8_t m[2] = {'V', 1};
            say(m, 2, now);
        }
        if (q.empty() && friends && giving < 0) {
            uint8_t m[PEER_MOST];
            if (const size_t n = giver.next(now, m))
                say(m, n, now);
            else if (const size_t k = stock.next(now, m))
                say(m, k, now);  // or the speech model for the HID-Fi itself
        }  // a new program for the Minis, when there is nothing else to say
        if (q.empty()) return false;
        w = std::move(q.front());
        q.erase(q.begin());
        return true;
    }
    Giver giver;
    StockGiver stock;
    // The Core has said nothing for so long that this line is dead, or nobody of this home is there.
    bool dead(uint32_t now) const { return now - heardAt > (friends ? 20000u : 8000u); }
    void in(const uint8_t* b, size_t n, uint32_t now) {
        size_t bn, xn;
        uint64_t r;
        rnd((uint8_t*)&r, 8);
        const auto g = p.take(b, n, now, r, back, bn, x, xn);
        if (bn) q.emplace_back(back, back + bn);
        if (g == Peers::FRIEND) {
            friends = true;
            heardAt = now;
            sumAt = now;
            voiceAt = 0;
            events.push_back("{\"friend\":true}");
        }
        if (g == Peers::DOUBLE) events.push_back("{\"double\":true}");
        if (g != Peers::NEWS) return;
        heardAt = now;
        const uint8_t t = x[0];
        if ((t == 'P' && xn == 13 + PACKED) || (t == 'E' && xn == 9)) {
            voice(t);
            return;
        }
        if (t == 'Q') {
            giver.heard(x, xn, now);
            return;
        }
        if (t == 'N') {
            stock.heard(x, xn, now);
            return;
        }
        if (t == 'R' && xn % 7 == 1) {
            for (size_t i = 1; i < xn; i += 7) {
                const int k = x[i];
                if (k < 1 || k >= NODES || (x[i + 1] & 15) > AWAY || (x[i + 1] >> 4) > 2) continue;
                if (HM_FAULT != 246 && !h.node(k)) continue;
                there[k] = {(uint8_t)(x[i + 1] & 15),
                            (uint8_t)(x[i + 1] >> 4),
                            Open::r16(x + i + 2),
                            (uint32_t)(x[i + 4] | x[i + 5] << 8 | x[i + 6] << 16),
                            now,
                            true};
            }
            return;
        }
        if (t == 'Z' && xn == 8) {
            const int node = Open::r16(x + 1);
            if (node < NODES)
                events.push_back("{\"over\":" + std::to_string(x[7]) + ",\"node\":" + std::to_string(node) +
                                 ",\"call\":" + std::to_string(Open::r32(x + 3)) + "}");
            return;
        }
        if (t == 'D' && xn == 9) {
            const uint32_t k = Open::r32(x + 1) - firstId;
            if (k < wants.size() && !wants[k].told) {
                wants[k].told = true;
                events.push_back("{\"did\":" + std::to_string(k) + ",\"result\":" + std::to_string(x[7]) +
                                 ",\"told\":" + std::to_string(x[8]) + ",\"node\":" + std::to_string(Open::r16(x + 5)) +
                                 ",\"ms\":" + std::to_string(now - wants[k].at) + "}");
            }
            return;
        }
        if (t == 'B' && xn == 1 + ENTRY) {
            if (h.book.merge(House::Bk::get(x + 1))) {
                changed = true;
                events.push_back("{\"book\":true}");
            }
            return;
        }
        if ((t == 'S' || t == 'K') && xn == 9) {
            if (r64_(x + 1) == h.book.sum()) {
                same = true;
                if (t == 'K' || HM_FAULT == 237) kept = true;
                sumAt = now + (kept ? 5000 : 1000);
            } else {
                same = kept = false;
                if (t == 'S' && giving < 0 && (!gaveAt || now - gaveAt > 1200)) giving = 0;
            }
        }
    }
    // The book was changed here: tell it at once
    void touched(uint32_t now) {
        same = kept = false;
        sumAt = now;
        gaveAt = 0;
    }
    // An order. node 0: by hand or from a program; else the sentence said to that Mini, order k of n (ladder.h). -> its number,
    // or -1: no such thing, or it cannot be set to that
    int order(int to, int no, int32_t v, uint8_t sure, int node, int k, int n, uint32_t now) {
        const Entry* e = h.node(to) && no >= 0 && no < MAX_THINGS ? h.book.find(P_THING, to << 4 | no) : nullptr;
        Thing t;
        uint32_t body;
        if (!e || !thingOf(*e, t) || !hm::order((uint8_t)no, v, sure, body)) return -1;
        if (node && (node >= NODES || !calls[node].any)) return -1;
        uint8_t m[20];
        m[0] = 'O';
        Open::w32(m + 1, firstId + (uint32_t)wants.size());
        Open::w16(m + 5, (uint16_t)to);
        Open::w32(m + 7, body);
        m[11] = again(t);
        if (node) {
            Open::w16(m + 12, (uint16_t)node);
            Open::w32(m + 14, calls[node].call);
            m[18] = (uint8_t)k;
            m[19] = (uint8_t)n;
        }
        wants.push_back({now});
        say(m, node ? 20 : 12, now);
        return (int)wants.size() - 1;
    }
    void alive(int node, uint32_t now) {
        if (!spoken(node)) return;
        uint8_t m[7];
        m[0] = 'W';
        Open::w16(m + 1, (uint16_t)node);
        Open::w32(m + 3, calls[node].call);
        say(m, 7, now);
    }
    void enough(int node, uint32_t now) {
        if (!spoken(node)) return;
        uint8_t m[11];
        m[0] = 'H';
        Open::w16(m + 1, (uint16_t)node);
        Open::w32(m + 3, calls[node].call);
        Open::w32(m + 7, calls[node].again);
        say(m, 11, now);
    }
    void finish(int node, uint8_t what, uint32_t now) {
        if (!spoken(node)) return;
        uint8_t m[8];
        m[0] = 'F';
        Open::w16(m + 1, (uint16_t)node);
        Open::w32(m + 3, calls[node].call);
        m[7] = what;
        say(m, 8, now);
    }

private:
    std::vector<std::vector<uint8_t>> q;
    uint8_t w_[PEER_WIRE], back[PEER_WIRE], x[PEER_MOST];
    int giving = -1;
    uint32_t began = 0, heardAt = 0, sumAt = 0, gaveAt = 0, voiceAt = 0;
    bool spoken(int node) const { return node > 0 && node < NODES && calls[node].any; }
    static uint64_t r64_(const uint8_t* b) { return Open::r32(b) | (uint64_t)Open::r32(b + 4) << 32; }
    void say(const uint8_t* m, size_t n, uint32_t now) {
        const size_t z = p.say(m, n, now, w_);
        if (z) q.emplace_back(w_, w_ + z);
    }
    void sum(uint32_t now) {
        sumAt = now + (same ? 5000 : 400);
        uint8_t m[9];
        m[0] = 'S';
        const uint64_t v = h.book.sum();
        for (int i = 0; i < 8; i++) m[1 + i] = (uint8_t)(v >> (8 * i));
        say(m, 9, now);
    }
    void voice(uint8_t t) {
        const int node = Open::r16(x + 1);
        if (node < 1 || node >= NODES || !listens) return;
        Call& c = calls[node];
        const uint32_t call = Open::r32(x + 3);
        const uint16_t place = Open::r16(x + 7);
        if (t == 'E') {
            if (c.any && call == c.call)
                events.push_back("{\"cut\":" + std::to_string(call) + ",\"node\":" + std::to_string(node) + "}");
            return;
        }
        const uint16_t pre = Open::r16(x + 9), ag = Open::r16(x + 11);
        if (!c.any || c.call != call || place < c.next) {
            c = {call, 0, place, true};
            events.push_back("{\"opened\":" + std::to_string(call) + ",\"node\":" + std::to_string(node) +
                             ",\"pre\":" + std::to_string(pre) + ",\"place\":" + std::to_string(place) + "}");
        }
        if (place - c.next > (int)LONGEST_) return;
        for (; c.next < place; c.next++)
            if (hear) hear(node, call, c.next, nullptr);
        if (hear) {
            int16_t pcm[SAMPLES];
            unpack(x + 13, pcm);
            hear(node, call, place, pcm);
        }
        c.next = place + 1;
        if (ag && ag != c.again) {
            c.again = ag;
            events.push_back("{\"again\":" + std::to_string(ag) + ",\"node\":" + std::to_string(node) +
                             ",\"call\":" + std::to_string(call) + "}");
        }
    }
    static constexpr uint32_t LONGEST_ = 900;
};
}  // namespace hm
