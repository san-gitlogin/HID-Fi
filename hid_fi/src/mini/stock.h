// The speech model for HID-Fi's own ear, from a computer over the sealed line (peers.h LINE) into the board's flash. Plain C++.
// It is far bigger than the memory that is free, so every sector goes to its place as it comes.
//   'M' sheet 48, signature 64: this is what I have         'm' place 4, up to 640 bytes: a part of it
//   'N' version 4 (0: none), so many bytes 4, state 1
// The board says how far it is, the computer goes on from there (as in courier.h). The faults that the test has to find:
//  - 292 a sheet that is not from the maker is refused before a single byte is erased;
//  - 293 the first sector is written last, and of it the first four bytes, by which the ear knows a model: the power may go at
//  any moment, and there is a whole model or none, never a half one;
//  - 294 flash is written only while nobody uses the board: writing stops both cores for a moment, and a key would be late;
//  - 295 the whole is read back out of the flash and held against the sheet before it counts;
//  - 296 a part that does not come next is not taken;
//  - 297 the model that is there already is not written again: flash wears out;
//  - 301 one step (45 ms to erase, 15 to write), then a rest: nothing else runs on that core meanwhile, and after five seconds of
//  it the watchdog restarts the board (2026-12-29: it did, at 45 %);
//  - 302 it says that it has a sector when that is in its place, not before, or the whole way takes a quarter of an hour;
//  - 298 what is bigger than its place is refused: the home's book lies behind it.
#pragma once
#include "courier.h"
namespace hm {
constexpr uint32_t STOCK_REST_MS = 30;
constexpr uint32_t STOCK_ROOM = 0x2BF000, STOCK_SHEET = 0x2BF000;  // the model; its sheet in the sector behind it, then the book
struct StockSheet {
    uint32_t version = 0, size = 0;
    uint8_t sum[32] = {};
    void put(uint8_t* b) const {
        memset(b, 0, SHEET);
        memcpy(b, "HFM1", 4);
        Open::w32(b + 8, version);
        Open::w32(b + 12, size);
        memcpy(b + 16, sum, 32);
    }
    bool get(const uint8_t* b) {
        if (memcmp(b, "HFM1", 4)) return false;
        version = Open::r32(b + 8);
        size = Open::r32(b + 12);
        memcpy(sum, b + 16, 32);
        return version && size > SECTOR && (size <= STOCK_ROOM || HM_FAULT == 298);
    }
};
// The sum: every sector is hashed together with the sum so far, so nobody ever needs the whole in memory
struct Sum {
    uint8_t x[32 + SECTOR];
    void begin() { memset(x, 0, 32); }
    void add(const uint8_t* b, uint32_t n) {
        uint8_t h[32];
        memcpy(x + 32, b, n);
        sha(x, 32 + n, h);
        memcpy(x, h, 32);
    }
};
// Flash: uint32_t ms() the time; bool erase(at) one sector; bool write(at, data, n); bool read(at, data, n)
template <class Flash> struct Stock {
    Flash* f = nullptr;
    StockSheet s;
    uint8_t sheet[SHEET + SIG] = {}, first[SECTOR], b[SECTOR];
    uint32_t got = 0, kept = 0, checked = 0;  // came; is in the flash; was read back
    Taken state = C_NONE;
    uint32_t restFrom = 0;
    uint8_t clear = 0, last = 0;  // steps: what was there before is no model any more; the first sector and the sheet
    bool say = false, rested = false, empty = false;  // empty: the sector `kept` is erased
    Sum sum;
    // It begins with how many parts it has
    static bool known(const uint8_t* m) { return Open::r32(m) >= 1 && Open::r32(m) <= 8; }
    // After a start: what is there?
    void begin(Flash* flash) {
        f = flash;
        state = C_NONE;
        got = kept = checked = 0;
        uint8_t x[SHEET + SIG], m[4];
        if (!f->read(STOCK_SHEET, x, sizeof x) || !s.get(x) || !f->read(0, m, 4) || !known(m)) return;
        memcpy(sheet, x, sizeof x);
        got = kept = s.size;
        state = C_WHOLE;
    }
    // -> true: a new one begins, and what was there goes with the next tick(): whoever uses it has let go of it before
    template <class P> bool offer(const uint8_t* x, P proven) {
        StockSheet n;
        if (!n.get(x)) return false;
        say = true;
        if (state != C_NONE && state != C_BAD && !memcmp(sheet, x, SHEET) && HM_FAULT != 297) return false;
        if (state != C_NONE && state != C_BAD && n.version < s.version) return false;
        if (HM_FAULT != 292 && !proven(x, x + SHEET)) return false;
        s = n;
        memcpy(sheet, x, SHEET + SIG);
        got = kept = checked = 0;
        state = C_TAKING;
        clear = last = 0;
        empty = false;
        return true;
    }
    bool part(uint32_t at, const uint8_t* x, size_t n) {
        if (state != C_TAKING || !n || n > PART || at > s.size || n > s.size - at) return false;
        if (at != got) {
            if (HM_FAULT != 296) return false;
            got = at;
        }
        if (got + n > kept + SECTOR) return false;  // the last sector is not written yet: once more, later
        for (size_t i = 0; i < n; i++) b[(got + i) % SECTOR] = x[i];
        got += n;
        if (HM_FAULT == 302 && got % SECTOR == 0) say = true;
        return true;
    }
    // The computer never sends across the end of a sector: so much from here on
    static uint32_t upTo(uint32_t at, uint32_t size) {
        uint32_t n = SECTOR - at % SECTOR;
        if (n > PART) n = PART;
        return n < size - at ? n : size - at;
    }
    // often. still: nobody uses the board. One step at most. -> true: there is a whole model, now
    bool tick(bool still) {
        if (state != C_TAKING || (!still && HM_FAULT != 294)) return false;
        if (HM_FAULT != 301 && rested && f->ms() - restFrom < STOCK_REST_MS) return false;
        if (clear < 2) {
            const uint32_t at = clear ? STOCK_SHEET : 0;
            if (!(HM_FAULT == 293 && !at) && !did(f->erase(at))) return bad();
            clear++;
            return false;
        }
        const uint32_t end = kept + SECTOR < s.size ? kept + SECTOR : s.size;
        if (kept < s.size) {
            if (got < end) return false;
            if (!kept) memcpy(first, b, SECTOR);
            if (kept || HM_FAULT == 293) {
                if (!empty) {
                    if (!did(f->erase(kept))) return bad();
                    empty = true;
                    return false;
                }
                if (!did(f->write(kept, b, end - kept))) return bad();
                empty = false;
            }
            kept = end;
            say = true;
            return false;
        }
        if (!checked) sum.begin();
        if (checked < s.size) {
            const uint32_t n = s.size - checked < SECTOR ? s.size - checked : SECTOR;
            if (!checked)
                memcpy(b, first, SECTOR);
            else if (!f->read(checked, b, n))
                return bad();
            sum.add(b, n);
            checked += n;
            return false;
        }
        if (memcmp(sum.x, s.sum, 32) && HM_FAULT != 295) return bad();
        if (last == 0 && !did(f->write(STOCK_SHEET, sheet, sizeof sheet))) return bad();
        if (last == 1 && HM_FAULT != 293 && !did(f->write(4, first + 4, SECTOR - 4))) return bad();
        if (last == 2 && HM_FAULT != 293 && !did(f->write(0, first, 4))) return bad();
        if (++last < 3) return false;
        state = C_WHOLE;
        say = true;
        return true;
    }
    bool did(bool ok) {
        restFrom = f->ms();
        rested = true;
        return ok;
    }
    bool bad() {
        state = C_BAD;
        got = kept = checked = 0;
        say = true;
        return false;
    }
    size_t tell(uint8_t* m) const {
        m[0] = 'N';
        Open::w32(m + 1, state == C_NONE ? 0 : s.version);
        // A sector that has come and is not in the flash yet does not count: the next one would find no room, and wait for its
        // turn
        const bool full = state == C_TAKING && got > kept && (got == s.size || got % SECTOR == 0);
        Open::w32(m + 5, full && HM_FAULT != 302 ? kept : got);
        m[9] = state;
        return 10;
    }
};
struct StockGiver {  // on the computer. Slower than courier.h on purpose: one sector, then the board's word that it is kept
    const uint8_t *sheet = nullptr, *b = nullptr;
    StockSheet s;
    uint32_t there = 0, sent = 0, movedAt = 0, offeredAt = 0;
    Taken state = C_NONE;
    int bad = 0;
    bool mine = false, offered = false, newer = false;  // newer: the board has a better one
    bool begin(const uint8_t* sheet_, const uint8_t* model) {
        *this = StockGiver();
        if (!s.get(sheet_)) return false;
        sheet = sheet_;
        b = model;
        return true;
    }
    void heard(const uint8_t* x, size_t n, uint32_t now) {
        if (!sheet || n != 10) return;
        const uint32_t v = Open::r32(x + 1), g = Open::r32(x + 5);
        const Taken was = state;
        state = (Taken)x[9];
        mine = v == s.version;
        if (!mine) {
            offered = offered && state != C_NONE;
            there = sent = 0;
            newer = v > s.version;
            return;
        }
        if (state == C_BAD && was != C_BAD) {
            bad++;
            offered = true;
            offeredAt = now;
        }
        if (g <= s.size && g != there) {
            there = g;
            movedAt = now;
            if (sent < g || g == 0) sent = g;
        }
    }
    size_t next(uint32_t now, uint8_t* m) {
        if (!sheet) return 0;
        if (newer) return 0;
        if (!mine || state == C_NONE || state == C_BAD) {
            if (offered && now - offeredAt < 4000u << (bad < 8 ? bad : 8)) return 0;
            offered = true;
            offeredAt = now;
            m[0] = 'M';
            memcpy(m + 1, sheet, SHEET + SIG);
            return 1 + SHEET + SIG;
        }
        if (state != C_TAKING) return 0;
        if (sent > there && now - movedAt > AGAIN_Q) sent = there, movedAt = now;
        if (sent >= s.size || (sent > there && sent % SECTOR == 0)) return 0;
        const uint32_t n = Stock<int>::upTo(sent, s.size);
        m[0] = 'm';
        Open::w32(m + 1, sent);
        memcpy(m + 5, b + sent, n);
        if (sent == there) movedAt = now;
        sent += n;
        return 5 + n;
    }
};
}  // namespace hm
