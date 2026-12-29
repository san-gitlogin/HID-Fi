// The Minis' new program from a computer to the Core, over the sealed line (peers.h LINE), so that the Core can spread it
// (update.h). The Core keeps it in memory it does not need otherwise (PSRAM): nothing of its own is written, and after a restart
// the computer brings it again.
//   'U' sheet 48, signature 64: this is what I have          'u' place 4, up to 640 bytes: a part of it
//   'Q' version 4 (0: none), so many bytes 4, state 1, then of every Mini that said something: number 1, phase 1, version 4,
//   tries 1
// The Core says how far it is, the computer goes on from there: whatever is lost, cut off or sent twice, nobody has to remember
// anything. The faults that the test has to find:
//  - 261 a sheet that is not from the maker is refused before a single byte of the program;        262 a part that does not come
//  next is not taken;
//  - 263 the whole is held against the sheet before anything of it goes to a Mini;                 264 a newer sheet takes the
//  place of an older one, never the other way round;
//  - 265 two computers bring the same: the second one is no new beginning;                         266 a computer does not send
//  everything at once: at most WINDOW ahead of what was said to have come;
//  - 268 what came out wrong is begun again (another computer may have had a damaged one), later and later, but never given up
//  for good;
//  - 267 a part that got lost is sent again, or it stands still for ever.
#pragma once
#include "update.h"
namespace hm {
constexpr uint32_t PART = 640, WINDOW = 16 * PART, AGAIN_Q = 1500;
enum Taken : uint8_t { C_NONE = 0, C_TAKING = 1, C_WHOLE = 2, C_BAD = 3 };
constexpr size_t Q_HEAD = 10, Q_NODE = 7;
struct Taker {  // on the Core
    Sheet s;
    uint8_t sheet[SHEET + SIG] = {};
    uint8_t* b = nullptr;
    uint32_t room = 0, got = 0;
    Taken state = C_NONE;
    uint8_t table[TABLE];
    bool say = false;
    // -> true: something new begins. proven: the maker's signature. get(size): memory, or nullptr; it gives back what was there
    // before
    template <class P, class G> bool offer(const uint8_t* x, P proven, G get) {
        Sheet n;
        if (!n.get(x)) return false;
        say = true;
        if (state != C_NONE && !memcmp(sheet, x, SHEET) && state != C_BAD && HM_FAULT != 265) return false;
        if (state != C_NONE && n.version < s.version && HM_FAULT != 264) return false;
        if (HM_FAULT != 261 && !proven(x, x + SHEET)) return false;
        b = get(n.size);
        got = 0;
        if (!b) {
            state = C_NONE;
            return false;
        }
        s = n;
        memcpy(sheet, x, SHEET + SIG);
        room = n.size;
        state = C_TAKING;
        return true;
    }
    // -> true: it is whole and right, now
    bool part(uint32_t at, const uint8_t* x, size_t n) {
        if (state != C_TAKING || !n || n > PART || at > s.size || n > s.size - at) return false;
        if (at != got) {
            if (HM_FAULT != 262) return false;
            got = at;
        }
        memcpy(b + at, x, n);
        const uint32_t before = got;
        got += n;
        if (got / WINDOW != before / WINDOW || got == s.size) say = true;
        if (got < s.size) return false;
        for (int k = 0; k < s.sectors(); k++) {
            uint8_t h[32];
            sha(b + k * SECTOR, s.len(k), h);
            memcpy(table + k * HASH, h, HASH);
        }
        uint8_t h[32];
        sha(table, s.tableLen(), h);
        const bool right = !memcmp(h, s.table, 32) || HM_FAULT == 263;
        state = right ? C_WHOLE : C_BAD;
        if (!right) got = 0;
        return right;
    }
    size_t tell(const Spreader* w, uint8_t* m) const {
        m[0] = 'Q';
        Open::w32(m + 1, state == C_NONE ? 0 : s.version);
        Open::w32(m + 5, got);
        m[9] = state;
        size_t k = Q_HEAD;
        if (w && state == C_WHOLE)
            for (int i = 1; i < NODES; i++)
                if (w->node[i].known) {
                    const Report& r = w->node[i].r;
                    m[k] = i;
                    m[k + 1] = r.phase | (r.tried == s.version && r.tries >= TRIES && r.version != s.version ? 0x80 : 0);
                    Open::w32(m + k + 2, r.version);
                    m[k + 6] = r.tried == s.version ? r.tries : 0;
                    k += Q_NODE;
                }
        return k;
    }
};
struct Giver {  // on the computer
    const uint8_t *sheet = nullptr, *b = nullptr;
    Sheet s;
    uint32_t there = 0, sent = 0, heardAt = 0, movedAt = 0, offeredAt = 0;
    Taken state = C_NONE;
    int bad = 0;
    bool mine = false, offered = false;
    struct N {
        uint8_t phase = 0, tries = 0;
        uint32_t version = 0;
        bool known = false, gaveUp = false;
    } node[NODES];
    // sheet: with its signature behind it; program: s.size bytes. They stay where they are as long as this gives.
    bool begin(const uint8_t* sheet_, const uint8_t* program) {
        *this = Giver();
        if (!s.get(sheet_)) return false;
        sheet = sheet_;
        b = program;
        return true;
    }
    void end() { *this = Giver(); }
    void heard(const uint8_t* x, size_t n, uint32_t now) {
        if (!sheet || n < Q_HEAD || (n - Q_HEAD) % Q_NODE) return;
        heardAt = now;
        const uint32_t v = Open::r32(x + 1);
        mine = v == s.version;
        if (mine && x[9] == C_BAD && state != C_BAD) {
            bad++;
            offeredAt = now;
            offered = true;
        }
        state = (Taken)x[9];
        if (!mine) {
            offered = v > s.version;
            there = sent = 0;
            return;
        }  // a newer one is there: nothing to do
        const uint32_t g = Open::r32(x + 5);
        if (g > s.size) return;
        if (g != there || HM_FAULT == 267) {
            there = g;
            movedAt = now;
            if (sent < g) sent = g;
        }
        if (state == C_WHOLE)
            for (size_t i = Q_HEAD; i < n; i += Q_NODE) {
                const int k = x[i];
                if (k < 1 || k >= NODES) continue;
                node[k] = {(uint8_t)(x[i + 1] & 0x7F), x[i + 6], Open::r32(x + i + 2), true, (x[i + 1] & 0x80) != 0};
            }
    }
    // The next message for the Core, or 0. m: PEER_MOST bytes
    size_t next(uint32_t now, uint8_t* m) {
        if (!sheet) return 0;
        if (!mine || state == C_NONE || (state == C_BAD && HM_FAULT != 268)) {
            if (offered && now - offeredAt < 4000u << (bad < 8 ? bad : 8)) return 0;
            offered = true;
            offeredAt = now;
            m[0] = 'U';
            memcpy(m + 1, sheet, SHEET + SIG);
            return 1 + SHEET + SIG;
        }
        if (state != C_TAKING) return 0;
        if (sent > there && now - movedAt > AGAIN_Q && HM_FAULT != 267) {
            sent = there;
            movedAt = now;
        }  // it does not get further: once more from there. That it still speaks says nothing

        if (sent >= s.size || (sent - there >= WINDOW && HM_FAULT != 266)) return 0;
        const uint32_t n = s.size - sent < PART ? s.size - sent : PART;
        m[0] = 'u';
        Open::w32(m + 1, sent);
        memcpy(m + 5, b + sent, n);
        if (sent == there) movedAt = now;
        sent += n;
        return 5 + n;
    }
};
}  // namespace hm
