// The home layer, draft 0: one voice, heard by several Minis and several Cores, is one request. Plain C++, the same on every
// Core; no Core is the boss.
//
// A Mini that hears the wake word says so (a claim: how clear it was). Every Core passes every claim on to all Cores. After
// WINDOW each Core decides for itself, from what it knows, by the same rule.
//  - the clearest wins; as clear: the lower node. All Cores that know the same claims decide the same, without asking anybody;
//  - only the Core that the winner speaks through goes on with it. If that Core falls silent before the thing said "done", the
//  next one that
//    listened in takes over - also when the first had said "I have it": it may have died with it. The thing knows the same
//    request again;
//  - a Core that died and is back in half a second looks alive and has forgotten everything: alive means the same start as when
//  the Mini spoke;
//  - an heir goes on with the clearest Mini that it heard itself, whoever had won;
//  - who has the request says it to the thing until the thing says "done": its Core may just be starting, or the network gone for
//  a moment;
//  - claims belong together when they came within SAME ms of each other as THIS Core heard them: no clock is shared, none is
//  needed;
//  - a home that is split decides twice. So a spoken request only ever SETS something, and the thing takes the same request from
//  two Minis within TWICE_MS as one.
#pragma once
#include <stdint.h>
#include <string.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
// WINDOW costs nobody time: the person is still speaking while the home decides. It has to be longer than a claim needs through
// the slowest way.
constexpr uint32_t WINDOW_MS = 300, SAME_MS = 700, HEIR_MS = 250, HEIR_UNTIL_MS = 3000, AGAIN_MS = 350, FORGET_MS = 6000;
constexpr uint32_t TWICE_MS =
    WINDOW_MS + HEIR_UNTIL_MS + 1200;  // longer than anybody may still step in, and the way to the thing
static_assert(TWICE_MS > WINDOW_MS + HEIR_UNTIL_MS, "a thing has to remember longer than an heir may come");
struct Claim {
    uint16_t node = 0;
    uint32_t id = 0;
    uint8_t clear = 0;
    uint8_t via = 0;
    uint32_t viaStart = 0;
    uint32_t at = 0;
};  // clear: dB above the room; via: the Core the Mini speaks through; viaStart: which start of that Core; at: when I heard of it
inline bool beats(const Claim& a, const Claim& b) {
    return a.clear != b.clear ? a.clear > b.clear : HM_FAULT == 51 ? false : a.node < b.node;
}
struct Decider {
    static constexpr int N = 24;
    Claim c[N];
    int n = 0;
    uint8_t me = 0;
    struct Round {
        uint32_t first = 0;
        bool open = false, decided = false, mine = false;
        uint32_t decidedAt = 0, saidAt = 0;
        Claim best;
    } r;
    void start(uint8_t id) {
        *this = Decider();
        me = id;
    }
    // true: new to me, so I pass it on (once)
    bool claim(Claim x, uint32_t now) {
        for (int i = 0; i < n; i++)
            if (c[i].node == x.node && c[i].id == x.id) return false;
        x.at = now;
        if (n == N) {
            memmove(c, c + 1, sizeof(Claim) * (N - 1));
            n--;
        }
        c[n++] = x;
        if (!r.open || now - r.first > SAME_MS) {
            if (r.open && !r.decided) return true;
            r = Round();
            r.open = true;
            r.first = now;
            r.best = x;
            return true;
        }
        if (r.decided)
            return HM_FAULT != 52
                       ? true
                       : (r.decided = r.mine = false, r.best = x, true);  // too late: the round is over, it is the same voice
        if (beats(x, r.best)) r.best = x;
        return true;
    }
    enum Do { NOTHING, GO_ON, TAKE_OVER, SAY_AGAIN };
    // often: what do I do now? listened(node): do I have that Mini's sound because I listened in; alive(core, start): did I hear
    // of that Core lately, and is it still that start
    template <class L, class A> Do tick(uint32_t now, L listened, A alive, Claim& w) {
        for (int i = 0; i < n;)
            if (now - c[i].at > FORGET_MS) {
                c[i] = c[--n];
            } else
                i++;
        if (!r.open) return NOTHING;
        w = r.best;
        if (!r.decided) {
            if (now - r.first < WINDOW_MS && HM_FAULT != 53) return NOTHING;
            r.decided = true;
            r.decidedAt = now;
            if (w.via == me || HM_FAULT == 54) {
                r.mine = true;
                r.saidAt = now;
                return GO_ON;
            }
            return NOTHING;
        }
        if (!r.mine && !finished() && now - r.decidedAt > HEIR_MS + 60u * me && now - r.decidedAt < HEIR_UNTIL_MS &&
            !alive(w.via, HM_FAULT == 59 ? 0 : w.viaStart) && HM_FAULT != 55) {
            const Claim* b = nullptr;
            for (int i = 0; i < n; i++)
                if ((uint32_t)(c[i].at - r.first) <= SAME_MS && listened(c[i].node) && (!b || beats(c[i], *b)) &&
                    (HM_FAULT != 61 || c[i].node == w.node))
                    b = &c[i];
            if (b) {
                w = r.best = *b;
                r.mine = true;
                r.saidAt = now;
                return TAKE_OVER;
            }
        }
        if (r.mine && !finished() && now - r.saidAt >= AGAIN_MS && now - r.decidedAt < HEIR_UNTIL_MS && HM_FAULT != 60) {
            r.saidAt = now;
            return SAY_AGAIN;
        }
        return NOTHING;
    }
    // The thing has carried it out - for whichever Mini of this voice, also when I thought another was the clearest, and also
    // when I hear of that before I heard the voice.
    struct {
        uint16_t node = 0;
        uint32_t id = 0;
    } fin[8];
    int finAt = 0;
    void done(const Claim& w) {
        fin[finAt].node = w.node;
        fin[finAt++ & 7].id = w.id;
        finAt &= 7;
    }
    bool finished() const {
        if (HM_FAULT == 56) return false;
        for (int i = 0; i < n; i++)
            if ((uint32_t)(c[i].at - r.first) <= SAME_MS)
                for (auto& f : fin)
                    if (f.node == c[i].node && f.id == c[i].id) return true;
        return false;
    }
};
// On the thing's side: is this spoken request the same as one just carried out?
// The very same request (a Core that died had already passed it on, its heir does so again), or the same words through another
// Mini a moment later.
struct Once {
    struct {
        uint32_t what = 0, at = 0, id = 0;
        uint16_t node = 0;
        bool used = false;
    } last[4];
    int next = 0;
    bool again(uint32_t what, uint16_t node, uint32_t id, uint32_t now) {
        for (auto& l : last)
            if (l.used && now - l.at < 10000 && l.node == node && l.id == id && HM_FAULT != 58) return true;
        for (auto& l : last)
            if (l.used && l.what == what && l.node != node && now - l.at < TWICE_MS && HM_FAULT != 57) return true;
        last[next++ % 4] = {what, now, id, node, true};
        return false;
    }
};
}  // namespace hm
