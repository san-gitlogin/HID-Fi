// Who understands what a person says, when the computer may be off, the WiFi away, or either of them goes away in the middle
// (02_PLAN_DRAFT 6d). Plain C++, on the Core, one Errand for every Mini that speaks.
//
// No fixed brain: whoever is there helps, the best one first (a computer understands everything, the Core itself fixed phrases).
// The Core keeps the sentence, so when a helper goes away the next one gets the same sound from its beginning; nobody has to say
// it again. The rules (each has a planted fault that ladder_sim.cpp has to catch):
//  - 211 only the helper that has the errand may give orders: one that hung and comes back is too late;     212 after the first
//  order the errand is never passed on: another one would do it again;
//  - 213 a helper shows every SIGN_MS that it lives. A line that is silent is dead, also when nobody has told so;       214
//  whoever was tried is not asked again for this sentence;
//  - 215 every errand ends, and the person is told how: done, only partly, not understood, nobody there, not known;     216
//  "done" only when all that was announced was carried out by the things themselves;
//  - 217 late is never: LAST_MS after the person stopped speaking no order is taken any more;                           218 a
//  helper with fixed phrases that does not know the sentence has not understood it: that is told as "needs the computer", not as
//  nonsense;
//  - 219 a question ("shall I really?") can only be asked by the helper that has the errand; time for the answer counts as
//  speaking;    220 not a call after all (the computer has looked twice): it ends without a word to the person;
//  - 225 a computer that has understood it but may not do it, or has nothing to stop, says so (3): then the next computer gets
//  the same sentence;    226 only another computer: fixed phrases know nothing of it, and "needs the computer" would be wrong.
#pragma once
#include <stdint.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
constexpr int HELPERS = 6;
// SIGN_MS: another computer takes over from one that is silent. ALONE_MS: where only the Core's own ear is left, which knows a
// few sentences: one lost packet can keep a line silent for 1.5 s, and "stop" went to an ear that does not know it (E62).
constexpr uint32_t SIGN_MS = 1500, ALONE_MS = 5000, LAST_MS = 9000, ORDER_MS = 3500, ERRAND_MS = 60000;
enum Can : uint8_t { CANNOT = 0, PHRASES = 1, ALL_SPEECH = 2 };  // higher is better
struct Helper {
    uint8_t can = CANNOT;
    bool there = false;
};  // 0: the Core itself; 1.. the computers on its line (WiFi or cable). Where two are equally good the lower number is asked
    // first
enum Ended : uint8_t { NOT_YET_, ALL_DONE, PARTLY, NOT_UNDERSTOOD, NEEDS_COMPUTER, NOBODY_THERE, NOT_KNOWN, NO_CALL, REFUSED_IT };
struct Errand {
    bool on = false;
    uint32_t call = 0, began = 0, silent = 0, sign = 0, orderAt = 0;
    int8_t with = -1;
    uint8_t tried = 0, of = 0, given = 0, done = 0, bad = 0, unsure = 0;
    bool speaking = true, phrasesOnly = false, again = false, finished = false;
    Ended end = NOT_YET_;
    // A call begins. -> whether anybody is there at all
    bool begin(uint32_t call_, uint32_t now, const Helper* h) {
        *this = Errand();
        on = true;
        call = call_;
        began = sign = now;
        next(now, h);
        again = false;
        return on;
    }
    // Whom the sound goes to; again: from its beginning (the caller takes it back when done so)
    bool replay() {
        const bool r = again;
        again = false;
        return r;
    }
    // The person has stopped (or: the helper asks something, and the person has time again).
    void quiet(uint32_t now) {
        if (speaking) {
            speaking = false;
            silent = now;
        }
    }
    void asks(int who, uint32_t now) {
        if (on && (who == with || HM_FAULT == 219)) {
            speaking = true;
            sign = now;
        }
    }
    void alive(int who, uint32_t c, uint32_t now) {
        if (on && who == with && c == call) sign = now;
    }
    // May this helper give order number k (from 0) of n now? Once true, the errand is his to the end.
    bool order(int who, uint32_t c, uint8_t k, uint8_t n, uint32_t now) {
        if (!on || c != call || finished || !n || k >= n) return false;
        if (who != with && HM_FAULT != 211) return false;
        if (!speaking && now - silent > LAST_MS && HM_FAULT != 217) return false;
        if (k != given || (given && n != of)) return false;
        given++;
        of = n;
        sign = orderAt = now;
        return true;
    }
    // What the thing said to it: 1 done, 0 refused, -1 nobody knows
    void result(int r) {
        if (!on) return;
        if (r > 0)
            done++;
        else if (r == 0)
            bad++;
        else
            unsure++;
    }
    // The helper has finished. what: 0 all orders given, 1 not understood, 2 that was no call, 3 understood, but not for me:
    // another computer
    void finish(int who, uint32_t c, int what, uint32_t now, const Helper* h) {
        if (!on || who != with || c != call || finished) return;
        if (what == 2 && !given) {
            close(HM_FAULT == 220 ? NOT_UNDERSTOOD : NO_CALL);
            return;
        }
        if (!given && what == 3 && HM_FAULT != 225) {
            bool other = false;
            for (int i = 0; i < HELPERS; i++)
                other |= i != who && !(tried >> i & 1) && h[i].there && (h[i].can == ALL_SPEECH || (HM_FAULT == 226 && h[i].can));
            if (other) {
                next(now, h);
                return;
            }
        }
        if (!given) {
            if (what == 0) what = 1;
            if (h[who].can == PHRASES && HM_FAULT != 218) {
                phrasesOnly = true;
                next(now, h);
                return;
            }
            close(NOT_UNDERSTOOD);
            return;
        }
        finished = true;
        orderAt = now;
    }
    // The same voice was heard by a Mini nearer to the person (nearby.h): this one ends without a word. Not once an order is out.
    bool elsewhere() {
        if (!on || given) return false;
        close(NO_CALL);
        return true;
    }
    // often. h: who is there now
    void tick(uint32_t now, const Helper* h) {
        if (!on) return;
        bool other = with < 0 || h[with].can != ALL_SPEECH || given || HM_FAULT == 306;  // is there somebody as good as this one?
        for (int i = 0; i < HELPERS && !other; i++)
            other = i != with && h[i].there && h[i].can == ALL_SPEECH && !(tried >> i & 1);
        const bool gone = with < 0 || !h[with].there || (now - sign > (other ? SIGN_MS : ALONE_MS) && HM_FAULT != 213);
        if (given) {  // nothing is passed on any more, only waited for
            const int told = done + bad + unsure;
            const bool whole = given == of;
            if (told == given && (whole || gone || finished)) {
                settle(whole);
                return;
            }
            if (now - orderAt > ORDER_MS && (whole || gone || finished) && HM_FAULT != 215) {
                unsure += given - told;
                settle(whole);
                return;
            }
            if (gone && HM_FAULT == 212) {
                given = done = bad = unsure = 0;
                next(now, h);
            }
            return;
        }
        if (gone) {
            next(now, h);
            return;
        }
        if ((!speaking && now - silent > LAST_MS && HM_FAULT != 217) || now - began > ERRAND_MS) {
            if (HM_FAULT != 215) close(phrasesOnly ? NEEDS_COMPUTER : NOT_KNOWN);
        }
    }

private:
    void settle(bool whole) {
        if (HM_FAULT == 216) {
            close(ALL_DONE);
            return;
        }
        close(done == of && whole ? ALL_DONE : unsure ? NOT_KNOWN : done ? PARTLY : bad ? REFUSED_IT : NOT_KNOWN);
    }
    void close(Ended e) {
        on = false;
        end = e;
        with = -1;
    }
    void next(uint32_t now, const Helper* h) {
        if (with >= 0 && HM_FAULT != 214) tried |= 1 << with;
        int best = -1;
        for (int i = 0; i < HELPERS; i++)
            if (h[i].there && h[i].can && !(tried >> i & 1) && !(phrasesOnly && h[i].can == PHRASES) &&
                (best < 0 || h[i].can > h[best].can))
                best = i;
        if (best < 0) {
            close(phrasesOnly ? NEEDS_COMPUTER : NOBODY_THERE);
            return;
        }
        with = best;
        sign = now;
        again = true;
    }
};
}  // namespace hm
