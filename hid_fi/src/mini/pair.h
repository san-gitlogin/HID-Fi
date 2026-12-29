// Pairing is a plug (04_SECURITY S1): the computer gives a Mini its key over USB. Plain C++, the same on the C3 and on the
// computer.
//
// The rules (each has a planted fault that pair_test.cpp has to catch):
//  - 71 a line that was cut or changed on its way changes nothing;            72 a Mini that has a home is only taken over when
//  the person said yes;
//  - 73 power lost while writing: the Mini is as before, or paired, nothing between. Two places: the new key never goes where the
//  valid one is (a real C3 lost both, once in 60);
//      74 "done" is only said after reading back what was written;
//  - 75 the key never comes out again: the Mini proves that it has it;        76 a node with a new key begins anew on the Cores,
//  or its first start looks like a recording;
//  - 77 the same key told to a Core again changes nothing, or an old recording would be new again;
//  - 78 an empty Mini always gets a key that never existed before: it may have used the last one and lost its count;
//  - 79 a proof answers this question, not an older one;                      80 the order names the Mini it is for: cables are
//  moved;
//  - 83 the place before is emptied afterwards: a key that was given up does not lie around;
//  - 81 the computer keeps the old key until the Mini has proven the new one; 82 a key that is no key (all the same) is refused.
// A line: "HFM " + hex(verb, seq, payload, crc32) + newline. Whatever else comes over the cable (a chip's start-up text) is
// passed over.
#pragma once
#include "link.h"
#include "seal.h"
#include "things.h"
namespace hm {
constexpr size_t P_MAX = 200, P_LINE = 2 * P_MAX + 8, ASK = 16, WHO_LEN = 33;
// A line may also carry a message between Cores (peers.h) when a Core hangs on the computer's cable: first byte CARRY.
constexpr uint8_t CARRY = 0x50;
enum Verb : uint8_t { WHO = 1, GIVE = 2, FORGET = 3, WHAT_HAVE = 4, ANSWER = 0x80 };
enum Given : uint8_t { G_OK = 0, G_HAS_HOME = 1, G_BAD = 2, G_FLASH = 3, G_GARBLED = 4, G_NOT_ME = 5 };
inline uint32_t crc32(const uint8_t* b, size_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *b++;
        for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    }
    return ~c;
}
struct Paired {  // what a Mini keeps, as one piece of flash
    static constexpr size_t MAX = 8 + 2 + 32 + 1 + CORES * 7 + 4;
    uint8_t home[8] = {}, key[32] = {}, n = 0, core[CORES][7] = {};
    uint16_t node = 0;  // core: id, then its address
    size_t put(uint8_t* b) const {
        memcpy(b, home, 8);
        Open::w16(b + 8, node);
        memcpy(b + 10, key, 32);
        b[42] = n;
        memcpy(b + 43, core, n * 7u);
        return 43 + n * 7u;
    }
    bool get(const uint8_t* b, size_t len) {
        if (len < 43 || b[42] > CORES || len != 43 + b[42] * 7u) return false;
        memcpy(home, b, 8);
        node = Open::r16(b + 8);
        memcpy(key, b + 10, 32);
        n = b[42];
        memcpy(core, b + 43, n * 7u);
        bool same = true;
        for (int i = 1; i < 32; i++) same &= key[i] == key[0];
        if (same && !fault(82)) return false;
        for (int i = 0; i < n; i++)
            if (core[i][0] >= CORES) return false;
        return node > 0 && node < NODES;
    }
};
// bytes -> line; out has room for P_LINE
inline size_t toLine(const uint8_t* b, size_t n, char* out) {
    uint8_t c[4];
    Open::w32(c, crc32(b, n));
    memcpy(out, "HFM ", 4);
    size_t k = 4;
    const char* h = "0123456789abcdef";
    for (size_t i = 0; i < n + 4; i++) {
        const uint8_t v = i < n ? b[i] : c[i - n];
        out[k++] = h[v >> 4];
        out[k++] = h[v & 15];
    }
    out[k++] = '\n';
    return k;
}
struct Lines {  // characters -> bytes. >0: a whole message in b; -1: ours, but damaged; 0: nothing yet
    uint8_t b[P_MAX];
    size_t n = 0;
    int state = 0;  // state: 0..3 waiting for that letter of "HFM ", 4 inside, 9 not ours
    int take(char c) {
        if (c == '\r') return 0;
        if (c == '\n') {
            const int s = state;
            const size_t k = n;
            state = 0;
            n = 0;
            if (s == 8) return -1;
            if (s != 4) return 0;
            if (k & 1 || k < 12) return -1;
            const size_t m = k / 2 - 4;
            return Open::r32(b + m) == crc32(b, m) || fault(71) ? (int)m : -1;
        }
        if (state < 4) {
            state = c == "HFM "[state] ? state + 1 : 9;
            return 0;
        }
        if (state != 4) return 0;
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0 || n >= 2 * P_MAX) {
            state = 8;
            return 0;
        }
        b[n / 2] = n & 1 ? b[n / 2] | v : v << 4;
        n++;
        return 0;
    }
};
inline bool proof(const uint8_t key[32], const uint8_t ask[ASK], const uint8_t* who,
                  uint8_t out[TAG]) {  // over everything the Mini says of itself; its own key, never one that signs commands
    uint8_t i[20] = {'H', 'F', 'M', '1', 'p'}, k[KEY], m[ASK + WHO_LEN] = {}, t[32];
    if (!fault(79)) memcpy(m, ask, ASK);
    memcpy(m + ASK, who, WHO_LEN - TAG);
    if (!hkdf(key, i, sizeof i, k) || !mac(k, m, ASK + WHO_LEN - TAG, t)) return false;
    memcpy(out, t, TAG);
    return true;
}
// The Mini's side. Store has two places, 0 and 1: bool put(place, bytes, n); size_t get(place, bytes, max); bool wipe(place). A
// place that is being written when the power goes may hold anything.
template <class Store> struct Plug {
    Store* st;
    uint8_t mac[6] = {};
    uint32_t starts = 0, turn[2] = {};
    int at = 0;
    Paired p;
    const Thing* things = nullptr;
    int nThings = 0;
    bool has = false, changed = false;  // changed: begin again with what is stored
    explicit Plug(Store& s) : st(&s) {}
    // In a place: which turn (4 bytes, the higher one is valid), Paired, crc32.
    bool read(int place, Paired& q, uint32_t& t, bool& any) {
        uint8_t b[Paired::MAX + 4];
        const size_t n = st->get(place, b, sizeof b);
        any = n > 0;
        if (n <= 8 || Open::r32(b + n - 4) != crc32(b, n - 4) || !q.get(b + 4, n - 8)) return false;
        t = Open::r32(b);
        return t != 0;
    }
    void load() {
        turn[0] = turn[1] = 0;
        Paired q[2];
        bool any[2];
        const bool a = read(0, q[0], turn[0], any[0]), b = read(1, q[1], turn[1], any[1]);
        has = a || b;
        at = a && b ? turn[1] > turn[0] : b;
        p = has ? q[at] : Paired();
        for (int k = 0; k < 2; k++)
            if (any[k] && !(has && k == at) && !fault(83)) st->wipe(k);  // also half a key
    }
    bool keep(const Paired& q) {
        uint8_t b[Paired::MAX + 4], r[Paired::MAX + 4];
        const int to = has && !fault(73) ? !at : at;
        Open::w32(b, (has ? turn[at] : 0) + 1);
        const size_t n = 4 + q.put(b + 4);
        Open::w32(b + n, crc32(b, n));
        const bool ok = st->put(to, b, n + 4);
        if (fault(74)) {
            p = q;
            return has = true;
        }
        const bool same = ok && st->get(to, r, sizeof r) == n + 4 && !memcmp(b, r, n + 4);
        load();
        return same;
    }
    size_t say(uint8_t verb, uint8_t seq, uint8_t result, const uint8_t* ask, uint8_t* o) {
        o[0] = verb | ANSWER;
        o[1] = seq;
        o[2] = result;
        uint8_t* w = o + 3;
        memset(w, 0, WHO_LEN);
        w[0] = has;
        memcpy(w + 1, mac, 6);
        Open::w32(w + 17, starts);
        if (has) {
            memcpy(w + 7, p.home, 8);
            Open::w16(w + 15, p.node);
            if (ask) proof(p.key, ask, w, w + 21);
            if (fault(75)) memcpy(w + 21, p.key, TAG);
        }
        return 3 + WHO_LEN;
    }
    // One message in, the answer out (room for P_MAX). WHO: ask. GIVE: ask, address, yes, Paired. FORGET: ask, address, home.
    size_t take(const uint8_t* in, int n, uint8_t* o) {
        if (n < 0) return say(0, 0, G_GARBLED, nullptr, o);
        if (n < (int)(2 + ASK)) return say(0, 0, G_BAD, nullptr, o);
        const uint8_t v = in[0], s = in[1], *ask = in + 2, *b = ask + ASK;
        const size_t len = n - 2 - ASK;
        if (v == WHO && !len) return say(v, s, G_OK, ask, o);
        // What it is made of, one thing after the other: behind the usual answer the number of things and the thing itself
        // (things.h). No secret, so without a question of who asks.
        if (v == WHAT_HAVE) {
            if (len != 1 || (*b >= nThings && *b)) return say(v, s, G_BAD, ask, o);
            const size_t k = say(v, s, G_OK, ask, o);
            o[k] = nThings;
            return k + 1 + (*b < nThings ? pack(things[*b], o + k + 1, P_MAX - k - 1) : 0);
        }
        if ((v != GIVE && v != FORGET) || len < 7) return say(v, s, G_BAD, ask, o);
        if (memcmp(b, mac, 6) && !fault(80)) return say(v, s, G_NOT_ME, ask, o);
        if (v == FORGET) {
            if (len != 14 || !has || memcmp(b + 6, p.home, 8)) return say(v, s, G_BAD, ask, o);
            bool ok = st->wipe(!at);
            ok &= st->wipe(at);
            load();
            changed = true;
            return say(v, s, ok && !has ? G_OK : G_FLASH, ask, o);
        }
        Paired q;
        if (!q.get(b + 7, len - 7)) return say(v, s, G_BAD, ask, o);
        if (has && memcmp(q.key, p.key, 32) && b[6] != 1 && !fault(72)) return say(v, s, G_HAS_HOME, ask, o);
        const bool ok = keep(q);
        changed = true;
        return say(v, s, ok ? G_OK : G_FLASH, ask, o);
    }
};
// The computer's side: what it knows of one Mini. Whoever uses it saves the entry whenever decide() returns GIVE_IT or READY,
// before doing anything else.
struct Known {
    uint8_t mac[6] = {}, key[32] = {}, fresh[32] = {};
    uint16_t node = 0;
    bool hasKey = false, hasFresh = false;
    uint32_t told = 0;
};  // told: a bit per Core that has the key
enum Step : uint8_t { READY, GIVE_IT, ASK_PERSON, WRONG_ONE };
inline bool proves(const uint8_t key[32], const uint8_t ask[ASK], const uint8_t* who) {
    uint8_t t[TAG], d = 0;
    if (!proof(key, ask, who, t)) return false;
    for (size_t i = 0; i < TAG; i++) d |= t[i] ^ who[21 + i];
    return !d;
}
template <class Random> Step decide(Known& e, const uint8_t ask[ASK], const uint8_t* who, bool yes, Random random32) {
    if (memcmp(e.mac, who + 1, 6)) return WRONG_ONE;
    if (who[0]) {
        if (e.hasFresh && proves(e.fresh, ask, who)) {
            memcpy(e.key, e.fresh, 32);
            e.hasKey = true;
            e.hasFresh = false;
            e.told = 0;
            return READY;
        }
        if (e.hasKey && proves(e.key, ask, who)) {
            e.hasFresh = false;
            return READY;
        }
        if (!yes) return ASK_PERSON;
    }
    if (!(fault(78) && e.hasKey))
        random32(e.fresh);
    else
        memcpy(e.fresh, e.key, 32);
    e.hasFresh = true;
    if (fault(81)) {
        memcpy(e.key, e.fresh, 32);
        e.hasKey = true;
        e.told = 0;
    }
    return GIVE_IT;
}
inline size_t askWho(uint8_t seq, const uint8_t ask[ASK], uint8_t* o) {
    o[0] = WHO;
    o[1] = seq;
    memcpy(o + 2, ask, ASK);
    return 2 + ASK;
}
inline size_t askWhat(uint8_t seq, const uint8_t ask[ASK], uint8_t no, uint8_t* o) {
    o[0] = WHAT_HAVE;
    o[1] = seq;
    memcpy(o + 2, ask, ASK);
    o[18] = no;
    return 19;
}
inline size_t giveIt(uint8_t seq, const uint8_t ask[ASK], const uint8_t mac[6], bool yes, const Paired& p, uint8_t* o) {
    o[0] = GIVE;
    o[1] = seq;
    memcpy(o + 2, ask, ASK);
    memcpy(o + 18, mac, 6);
    o[24] = yes;
    return 25 + p.put(o + 25);
}
inline size_t forgetIt(uint8_t seq, const uint8_t ask[ASK], const uint8_t mac[6], const uint8_t home[8], uint8_t* o) {
    o[0] = FORGET;
    o[1] = seq;
    memcpy(o + 2, ask, ASK);
    memcpy(o + 18, mac, 6);
    memcpy(o + 24, home, 8);
    return 32;
}
}  // namespace hm
