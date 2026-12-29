// What a Mini's light says about something that takes longer than a sentence: a task on the computer (V3). The computer sets it
// like any other thing (things.h SIGN), so it is sealed, answered and sent again like every order; but it is no thing of the
// home: no voice and no page can choose it. Told apart by how it moves, never by colour, and none of them flashes quickly: once
// or twice a second at most.
//  - WORKING   slowly on and off, 1 s each;              ASKS   two short ones, then dark for a second: it needs an answer
//  - ASKS while it listens for the yes: the other way round, bright with two short dark ones: sound leaves it, and that has to be
//  seen
//  - DONE      one long one, 1.5 s, and over;             NOT    three slow blinks, and over (as "nobody can listen now")
// The faults that the test has to find:
//  - 251 a computer that went away leaves "working" there for ever: it has to be said again within a minute; 252 what is over
//  does not end by itself;
//  - 253 two of them look the same; 254 "the kitchen" means the sign as well as the lamp; 255 while somebody speaks, the
//  listening has to be seen, not this.
#pragma once
#include "things.h"
namespace hm {
enum Says : uint8_t { NOTHING_ = 0, WORKING_ = 1, DONE_IT = 2, NOT_DONE = 3, ASKS_ = 4, SAYS_END };
struct Sign {
    static constexpr uint32_t STALE = 65000;
    uint8_t is = NOTHING_;
    uint32_t at = 0, said = 0;
    static Thing thing(uint8_t no) {
        Thing t;
        t.no = no;
        t.what = SIGN;
        t.does = SET;
        t.to = SAYS_END - 1;
        strcpy(t.name, "Sign");
        return t;
    }
    // The same said again only keeps it alive: the rhythm goes on.
    void set(int32_t v, uint32_t now) {
        if (v < 0 || v >= SAYS_END) return;
        if (v != is || v == DONE_IT || v == NOT_DONE) at = now;
        is = (uint8_t)v;
        said = now;
    }
    // -1: nothing to say, the light is whatever it was; 0 dark, 100 bright. listening: somebody speaks to it.
    int light(uint32_t now, bool listening) {
        const uint32_t t = now - at;
        if (listening && HM_FAULT != 255) {
            const uint32_t p = t % 1900;
            return is != ASKS_ || now - said >= STALE ? -1 : p < 300 || (p >= 600 && p < 900) ? 0 : 100;
        }
        switch (is) {
        case WORKING_:
        case ASKS_:
            if (now - said >= STALE && HM_FAULT != 251) {
                is = NOTHING_;
                return -1;
            }
            if (is == WORKING_ || HM_FAULT == 253) return t / 1000 & 1 ? 0 : 100;
            {
                const uint32_t p = t % 1900;
                return p < 300 || (p >= 600 && p < 900) ? 100 : 0;
            }
        case DONE_IT:
            if (t < 1500) return 100;
            if (HM_FAULT == 252) return 0;
            is = NOTHING_;
            return -1;
        case NOT_DONE:
            if (t < 1500) return t / 250 & 1 ? 0 : 100;
            if (HM_FAULT == 252) return 0;
            is = NOTHING_;
            return -1;
        default: return -1;
        }
    }
};
}  // namespace hm
