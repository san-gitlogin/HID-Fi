// One new program for many nodes at once, over the air. Plain C++: C3, S3 and Mac.
//
// The sheet (48 bytes, signed by the maker) names chip, line of nodes, version, size and the hash of the table; the table holds a
// hash for every 4 KB of the program. The Core sends pieces one-to-one to whoever asks; all others listen in and ask only for
// their gaps. Pieces are not secret and not sealed: only what fits the signed table is ever written. The rules (each has a
// planted fault that update_sim.cpp has to catch):
//  - 91 no sheet without the maker's signature;                    92 only for this chip and this line of nodes;
//  - 93 never an older version, never the same again;              94 the table has to fit the sheet;
//  - 95 what the flash holds is found by looking at the flash: after a restart, and when another sheet comes;    96 a sector that
//  does not fit the table is not written;
//  - 97 what was written is read back; before the start all of it, once more;
//  - 98 a try is noted before it begins: after three a version is given up, by this node for good;               99 a new program
//  is kept only after it has spoken with a Core;
//  - 100 one node tries first, the others follow when it has proven itself; given up by the first: nobody else tries;
//  - 103 a newer version that nobody here can deliver is let go after a while, or the node waits for ever and refuses what there
//  is;
//  - 104 a Core that was restarted listens first, and whoever has begun to try goes on trying: else a second node would try a bad
//  version;
//  - 105 the news is told several times before anybody asks: who misses it would need the whole program once more;
//  - 106 and nobody asks for the program until all have had time to get the table: without it the pieces that fly past are worth
//  nothing;
//  - 107 whoever has nothing to do still answers the news with how it stands (has it, gave it up): the others wait for exactly
//  this;
//  - 310 whoever does not take a piece gets no more until it asks again, and not at once then: the chip repeats a big piece
//  dozens of times, 55 ms long, and with one after the other the Core's own WiFi has no air left (gone for 2 to 19 s,
//  2026-12-30);
//  - 101 what was just sent is not sent again because a second one asked;      102 a node that listens in and gets what it needs
//  does not ask.
#pragma once
#include <new>
#include "seal.h"
#include "link.h"
#ifdef ESP_PLATFORM
#include <mbedtls/sha256.h>
#elif !defined(HM_OWN_CRYPTO)
#include <openssl/sha.h>
#endif
namespace hm {
constexpr uint32_t SECTOR = 4096, PIECE = 1024, SHEET = 48, SIG = 64, SECTORS = 320, HASH = 16, TABLE = SECTORS * HASH;
constexpr int PARTS = SECTOR / PIECE, SLOTS = 4, TRIES = 3;
#ifndef HM_TRIAL_MS
#define HM_TRIAL_MS 60000
#endif
constexpr uint32_t U_QUIET_MS = 40, TRIAL_MS = HM_TRIAL_MS, U_SENT_MS = 150, U_LOST_MS = 180000, U_STUCK_MS = 20000,
                   LISTEN_MS = 10000, STAND_MS = 4000, GATHER_MS = 400, TABLE_MS = 300;
inline void sha(const uint8_t* b, size_t n, uint8_t out[32]) {
#ifdef ESP_PLATFORM
    mbedtls_sha256(b, n, out, 0);
#elif defined(HM_OWN_CRYPTO)
    hm_sha256(b, n, out);
#else
    SHA256(b, n, out);
#endif
}
struct Sheet {
    uint8_t chip = 0, line = 0;
    uint32_t version = 0, size = 0;
    uint8_t table[32] = {};
    void put(uint8_t* b) const {
        memcpy(b, "HFU1", 4);
        b[4] = chip;
        b[5] = line;
        b[6] = b[7] = 0;
        Open::w32(b + 8, version);
        Open::w32(b + 12, size);
        memcpy(b + 16, table, 32);
    }
    bool get(const uint8_t* b) {
        if (memcmp(b, "HFU1", 4)) return false;
        chip = b[4];
        line = b[5];
        version = Open::r32(b + 8);
        size = Open::r32(b + 12);
        memcpy(table, b + 16, 32);
        return version && size && size <= SECTORS * SECTOR;
    }
    int sectors() const { return (size + SECTOR - 1) / SECTOR; }
    uint32_t len(int s) const { return s + 1 < sectors() ? SECTOR : size - s * SECTOR; }
    uint32_t tableLen() const { return sectors() * HASH; }
};
inline int partsOf(uint32_t len) { return (len + PIECE - 1) / PIECE; }
constexpr uint16_t T_TABLE = 0x8000;  // a piece's place: T_TABLE | part of the table, or a sector
struct Ask {
    uint16_t what;
    uint8_t parts;
};  // parts: a bit for each piece that is missing
enum Phase : uint8_t { U_IDLE = 0, U_LOADING = 1, U_READY = 2, U_TRIAL = 3 };
struct Report {
    uint8_t chip, line, phase, tries;
    uint32_t version, tried, sheet;
    uint8_t n;
    Ask ask[SLOTS];
};  // what a node says of itself; tries: of the version `tried`
struct Note {
    uint32_t version = 0;
    uint8_t tries = 0;
};  // kept over restarts, written before a try
// Disk: bool write(sector, data, len) into the place that is not running; bool read(sector, data, len); uint32_t room(); bool
// note(Note); bool boot(): start it next time, on trial
template <class Disk> struct Updater {
    Disk* d;
    uint8_t chip = 0, line = 0;
    uint32_t version = 0;
    Note note;
    bool trial = false;
    uint32_t born = 0;
    bool (*proven)(const uint8_t* sheet, const uint8_t* sig) = nullptr;
    Sheet s;
    Phase phase = U_IDLE;
    uint8_t table[TABLE], tableGot = 0, have[SECTORS / 8 + 1] = {};
    bool tableOk = false;
    int left = 0;
    bool tell = false;
    uint32_t stood = 0;
    uint32_t useful = 0, came = 0, wait = U_QUIET_MS, wrote = 0, refused = 0;
    struct Slot {
        int sector = -1;
        uint8_t got = 0;
        uint8_t b[SECTOR];
    } slot[SLOTS];
    void begin(Disk* disk, uint32_t now) {
        d = disk;
        born = useful = now;
        phase = trial ? U_TRIAL : U_IDLE;
        s = Sheet();
        tableOk = false;
        tableGot = 0;
        for (auto& x : slot) x.sector = -1;
    }
    bool got(int k) const { return have[k / 8] >> (k % 8) & 1; }
    bool fits(int k, const uint8_t* b) const {
        uint8_t h[32];
        sha(b, s.len(k), h);
        return !memcmp(h, table + k * HASH, HASH);
    }
    bool offer(const uint8_t* sheet, const uint8_t* sig, uint32_t now) {  // true: something new begins
        Sheet n;
        if (phase == U_TRIAL || !n.get(sheet)) return false;
        if ((n.chip != chip || n.line != line) && !fault(92)) return false;
        if (n.chip == chip && n.line == line && phase == U_IDLE && now - stood > STAND_MS && !fault(107)) {
            tell = true;
            stood = now;
        }
        if (n.version <= version && !(fault(93) && n.version != version)) return false;
        if (n.version < s.version || (n.version == s.version && !memcmp(n.table, s.table, 32)) || n.size > d->room())
            return false;
        if (n.version == note.version && note.tries >= TRIES && !fault(98)) return false;
        if (!fault(91) && !proven(sheet, sig)) {
            refused++;
            return false;
        }  // last, because it is the slow one
        s = n;
        phase = U_LOADING;
        tableOk = false;
        tableGot = 0;
        for (auto& x : slot) x.sector = -1;
        useful = came = now;
        wait = fault(105) ? 0 : GATHER_MS;
        return true;
    }
    // Looks what is there already. b: room for a sector
    void look(uint8_t* b) {
        left = 0;
        if (!fault(95)) memset(have, 0, sizeof have);
        for (int k = 0; k < s.sectors(); k++) {
            if (fault(95) ? got(k) : d->read(k, b, s.len(k)) && fits(k, b))
                have[k / 8] |= 1 << (k % 8);
            else
                left++;
        }
        if (!left) phase = U_READY;
    }
    void piece(uint32_t v, uint16_t what, uint8_t part, const uint8_t* b, size_t n, uint32_t now) {
        if (phase != U_LOADING || v != s.version) return;
        if (what & T_TABLE) {
            const uint32_t at = (what & 0xFF) * PIECE;
            if (tableOk || part || at >= s.tableLen() || n != (s.tableLen() - at < PIECE ? s.tableLen() - at : PIECE)) return;
            const uint8_t bit = 1 << (at / PIECE);
            if (!(tableGot & bit)) {
                memcpy(table + at, b, n);
                tableGot |= bit;
                useful = came = now;
            }
            if (tableGot != (1 << partsOf(s.tableLen())) - 1) return;
            uint8_t h[32];
            sha(table, s.tableLen(), h);
            if (memcmp(h, s.table, 32) && !fault(94)) {
                tableGot = 0;
                refused++;
                return;
            }
            tableOk = true;
            look(slot[0].b);
            useful = now;
            wait = fault(106) ? 0 : TABLE_MS;
            return;
        }
        if (!tableOk || what >= s.sectors() || got(what) || part >= partsOf(s.len(what))) return;
        const uint32_t len = s.len(what), at = part * PIECE;
        if (n != (len - at < PIECE ? len - at : PIECE)) return;
        Slot* x = nullptr;
        for (auto& y : slot)
            if (y.sector == what) x = &y;
        if (!x)
            for (auto& y : slot)
                if (y.sector < 0) {
                    x = &y;
                    x->sector = what;
                    x->got = 0;
                    break;
                }
        if (!x || x->got >> part & 1) return;
        memcpy(x->b + at, b, n);
        x->got |= 1 << part;
        useful = came = now;
        wait = U_QUIET_MS;
        if (x->got != (1 << partsOf(len)) - 1) return;
        x->sector = -1;
        if (!fits(what, x->b) && !fault(96)) {
            refused++;
            return;
        }
        wrote++;
        const bool ok = d->write(what, x->b, len);
        if (!fault(97) && (!ok || !d->read(what, x->b, len) || !fits(what, x->b))) return;
        have[what / 8] |= 1 << (what % 8);
        if (!--left) phase = U_READY;
    }
    // Called often; true: tell this to a Core. dice: any random number, so that not all ask at once.
    bool speak(uint32_t now, uint32_t dice, Report& r) {
        if ((phase == U_LOADING || phase == U_READY) && now - came > (phase == U_READY ? U_LOST_MS : U_STUCK_MS) && !fault(103)) {
            phase = U_IDLE;
            s = Sheet();
        }
        if (phase == U_IDLE && tell && now - stood >= 100 + dice % 400) {
            tell = false;
            report(r);
            return true;
        }
        if (phase == U_IDLE || (now - useful < wait && !fault(102))) return false;
        report(r);
        useful = now;
        wait = phase == U_LOADING ? U_QUIET_MS + dice % 60 : 1000 + dice % 1000;
        if (phase != U_LOADING) return true;
        if (!tableOk) {
            for (int k = 0; k < partsOf(s.tableLen()); k++)
                if (!(tableGot >> k & 1)) r.ask[r.n++] = {(uint16_t)(T_TABLE | k), 1};
            return true;
        }
        for (auto& x : slot)
            if (x.sector >= 0) r.ask[r.n++] = {(uint16_t)x.sector, (uint8_t)(~x.got & ((1 << partsOf(s.len(x.sector))) - 1))};
        for (int k = 0; k < s.sectors() && r.n < SLOTS; k++) {
            bool in = got(k);
            for (auto& x : slot) in |= x.sector == k;
            if (!in) r.ask[r.n++] = {(uint16_t)k, (uint8_t)((1 << partsOf(s.len(k))) - 1)};
        }
        return true;
    }
    void report(Report& r) const { r = {chip, line, phase, note.tries, version, note.version, s.version, 0, {}}; }
    // The Core says go. Returns true when the chip should restart now.
    bool go(uint32_t v) {
        if (phase != U_READY || v != s.version) return false;
        if (!fault(97)) {
            look(slot[0].b);
            if (left) {
                phase = U_LOADING;
                wait = 0;
                return false;
            }
        }
        Note n = note;
        if (n.version != v) n = {v, 0};
        n.tries++;
        if (!fault(98) && !d->note(n)) return false;
        note = n;
        return d->boot();
    }
    // On trial: 0 wait, 1 keep it (it has spoken with a Core), -1 go back.
    int judge(uint32_t now, bool spoken) {
        if (phase != U_TRIAL) return 0;
        if (spoken || fault(99)) {
            trial = false;
            phase = U_IDLE;
            return 1;
        }
        return now - born > TRIAL_MS ? -1 : 0;
    }
};
// On the Core, for one sheet. It keeps nothing that a restart could lose: everything it decides on comes from what the nodes say.
struct Spreader {
    Sheet s;
    struct N {
        Report r;
        uint32_t at;
        bool known = false;
        uint8_t lost = 0;  // pieces in a row it did not take
        uint32_t notBefore = 0;
    } node[NODES];
    uint32_t sent[SECTORS] = {}, sentTable[8] = {}, wentAt = 0;
    uint8_t sentParts[SECTORS] = {};
    int first = -1;
    struct Job {
        uint16_t what;
        uint8_t parts;
        uint16_t to;
    } job[64];
    int head = 0, count = 0;
    uint32_t born = 0;
    bool listened = false;
    void begin(const Sheet& x, uint32_t now) {
        const Sheet keep = x;
        new (this) Spreader();
        s = keep;
        born = now;
    }  // in place: a second one does not fit on a chip's stack
    uint32_t told = 0;
    int tells = 0;
    bool news(uint32_t now) {
        if (tells && now - told < (tells < 6 && !fault(105) ? 60u : 2000u)) return false;
        told = now;
        tells++;
        return true;
    }  // time to show the sheet to all
    void hear(uint16_t id, const Report& r, uint32_t now) {
        if (id >= NODES || r.chip != s.chip || r.line != s.line) return;
        node[id].r = r;
        node[id].at = now;
        node[id].known = true;
        if (r.phase != U_LOADING || r.sheet != s.version) return;
        if (node[id].lost && (int32_t)(now - node[id].notBefore) < 0) return;
        for (int i = 0; i < r.n && i < SLOTS; i++) {
            uint8_t parts = r.ask[i].parts;
            const uint16_t w = r.ask[i].what;
            const bool t = w & T_TABLE;
            const int k = w & 0x7FFF;
            if (t ? k >= partsOf(s.tableLen()) : k >= s.sectors()) continue;
            uint32_t& at = t ? sentTable[k] : sent[k];
            if (at && now - at < (t ? 30 : U_SENT_MS) && !fault(101)) {
                if (t) continue;
                if (node[id].r.n && id != lastTo[k]) parts &= ~sentParts[k];
            }
            if (!parts) continue;
            bool in = false;
            for (int j = 0; j < count; j++) {
                Job& q = job[(head + j) % 64];
                if (q.what == w && !fault(101)) {
                    if (node[q.to < NODES ? q.to : id].lost && !fault(311)) q.to = id;  // to the one that is there
                    q.parts |= parts;
                    in = true;
                }
            }
            if (!in && count < 64) job[(head + count++) % 64] = {w, parts, id};
        }
    }
    // Did it take the piece? Not: nothing more for it, 0.2 s at first, 6.4 s at most, whatever it asks.
    void went(uint16_t to, bool taken, uint32_t now) {
        if (to >= NODES) return;
        N& n = node[to];
        if (taken) {
            n.lost = 0;
            return;
        }
        if (fault(310)) return;
        n.notBefore = now + (200u << n.lost);
        if (n.lost < 5) n.lost++;
        for (int j = 0; j < count; j++)
            if (job[(head + j) % 64].to == to) job[(head + j) % 64].parts = 0;
    }
    uint16_t lastTo[SECTORS] = {};
    bool next(uint32_t now, uint16_t& to, uint16_t& what, uint8_t& part) {  // the next piece to send
        while (count) {
            Job& q = job[head];
            if (!q.parts) {
                head = (head + 1) % 64;
                count--;
                continue;
            }
            part = 0;
            while (!(q.parts >> part & 1)) part++;
            q.parts &= ~(1 << part);
            to = q.to;
            what = q.what;
            if (what & T_TABLE)
                sentTable[what & 7] = stamp(now);
            else {
                const int k = what;
                if (now - sent[k] > U_SENT_MS) sentParts[k] = 0;
                sent[k] = stamp(now);
                sentParts[k] |= 1 << part;
                lastTo[k] = to;
            }
            return true;
        }
        return false;
    }
    bool stopped() const {
        for (auto& n : node)
            if (n.known && n.r.tried == s.version && n.r.tries >= TRIES && n.r.version != s.version) return true;
        return false;
    }  // tell the person
    bool mayGo(uint16_t id, uint32_t now) {
        if (id >= NODES || !node[id].known || node[id].r.phase != U_READY || node[id].r.sheet != s.version) return false;
        if (fault(100)) return true;
        if (stopped()) return false;
        for (auto& n : node)
            if (n.known && n.r.version == s.version && n.r.phase != U_TRIAL) return true;
        if (!fault(104)) {
            if (!listened && now - born < LISTEN_MS) return false;
            listened = true;
            if (first < 0)
                for (int i = 0; i < NODES; i++)
                    if (node[i].known && node[i].r.tried == s.version) {
                        first = i;
                        wentAt = node[i].at;
                    }
        }
        if (first >= 0 && first != id && now - wentAt < U_LOST_MS) return false;
        if (first != id) first = id;
        wentAt = now;
        return true;
    }
};
}  // namespace hm
