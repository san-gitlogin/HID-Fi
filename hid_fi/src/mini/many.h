// One Core, many things: "everything off". Several orders on their way at the same time, so that one dead lamp does not make the
// others wait. Plain C++.
//  - 171 all of them use one count: the same number twice under one key would give two contents away (04_SECURITY S3);
//  - 172 one order for one thing at a time, in the order they were given: "on" and then "off" must not overtake each other; 173 a
//  newer order for the same thing replaces one that has not left yet;
//  - 174 every order gets an answer for the person: done, refused, not known, not sent. None is forgotten;
//  - 175 who is known to be silent (roll.h; `late`) comes last and never takes more than half of the places.
#pragma once
#include "link.h"
#include "things.h"
#include <type_traits>
namespace hm {
template <int SLOTS_ = 12, int WAITERS = 48> struct Many {
    struct Order {
        uint8_t to = 0;
        uint32_t body = 0, id = 0;
        bool harmless = false;
    };
    struct Slot {
        Sender s;
        Order o;
        bool used = false;
    } s[SLOTS_];
    Order w[WAITERS];
    int n = 0;
    uint32_t num = 0, ids = 0;
    uint16_t me = 0;
    uint32_t start = 0;
    uint64_t late = 0;  // late: bit n: node n does not answer lately
    bool isLate(uint8_t to) const { return to >= CORES && (late >> (to - CORES) & 1) && HM_FAULT != 175; }
    void begin(uint16_t id, uint32_t start_) {
        *this = Many();
        me = id;
        start = start_;
        for (auto& x : s) {
            x.s.id = id;
            x.s.start = start_;
            x.s.key = 1;
        }
    }  // key 1: link.h's stand-in, wire.h has proven the real one
    // -> number of this order, 0: no room. replaced: an order that will not be sent any more, because this one is newer
    uint32_t give(uint8_t to, uint32_t body, bool harmless, uint32_t& replaced) {
        replaced = 0;
        for (int i = 0; i < n; i++)
            if (w[i].to == to && w[i].body >> 28 == body >> 28 && !((w[i].body | body) >> 24 & FLIP) && HM_FAULT != 173) {
                replaced = w[i].id;
                w[i].body = body;
                w[i].harmless = harmless;
                return w[i].id = ++ids;
            }
        if (n == WAITERS) return 0;
        w[n++] = {to, body, ++ids, harmless};
        return ids;
    }
    template <class F> auto with(Sender& x, F f) {
        if (HM_FAULT != 171) x.num = num;
        if constexpr (std::is_void_v<decltype(f())>) {
            f();
            num = x.num > num ? x.num : num;
        } else {
            auto r = f();
            num = x.num > num ? x.num : num;
            return r;
        }
    }
    // often. out(frame, to): put it on the air. told(order, Result, what the thing said)
    template <class O, class D> void tick(uint32_t now, O out, D told) {
        for (auto& x : s) {
            if (x.used && x.s.r != WAITING) end(x, told);
            if (!x.used) next(x, now);
            if (!x.used) continue;
            Frame f;
            if (with(x.s, [&] { return x.s.send(now, f); })) out(f, x.o.to);
            if (x.s.r != WAITING) end(x, told);
        }
    }
    template <class D> void take(const Frame& f, uint32_t now, D told) {
        for (auto& x : s)
            if (x.used && x.o.to == f.core) {
                with(x.s, [&] { x.s.take(f, now); });
                if (x.s.r != WAITING) end(x, told);
                return;
            }
    }
    bool idle() const {
        if (n) return false;
        for (auto& x : s)
            if (x.used) return false;
        return true;
    }

private:
    template <class D> void end(Slot& x, D told) {
        x.used = false;
        if (HM_FAULT == 174 && x.s.r != OK) return;
        told(x.o, x.s.r, x.s.told);
    }
    void next(Slot& x, uint32_t now) {
        int slow = 0;
        for (auto& y : s) slow += y.used && isLate(y.o.to);
        for (int turn = 0; turn < (slow < SLOTS_ / 2 ? 2 : 1); turn++)
            for (int i = 0; i < n; i++) {
                if (isLate(w[i].to) != (turn == 1)) continue;
                bool busy = false;
                for (auto& y : s) busy |= y.used && y.o.to == w[i].to;
                if (busy && HM_FAULT != 172) continue;
                if (HM_FAULT == 172 && n > 1 && i + 1 < n) continue;
                x.o = w[i];
                memmove(w + i, w + i + 1, sizeof(Order) * (n - i - 1));
                n--;
                x.used = true;
                with(x.s, [&] { x.s.press(x.o.to, x.o.body, now, x.o.harmless); });
                return;
            }
    }
};
}  // namespace hm
