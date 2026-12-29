// Sound after a call, draft 1, proven on two C3 (E13). Plain C++: C3, S3 and Mac.
//
// A Mini always listens for its word, and what it hears stays in its memory: the last RING pieces, written over and over. Only
// after a call does sound leave it.
//  - it begins PRE pieces before the call was noticed: people do not wait after the word, and the big model wants to hear the
//  word itself again;
//  - the light is on exactly while sound may leave; muted, nothing is kept and nothing is called;
//  - every piece carries the session of the Core it is meant for (04_SECURITY S6): a recorded sentence is worth nothing after
//  that Core restarted, or at another one;
//    and the Core's own time: a call that was jammed and recorded cannot be played later (link.h). Session 0: the Mini is not
//    sure of the time, the Core tells it;
//  - every piece says its place, so what is missing is missing in its place, as silence. Nothing is heard twice;
//  - the radio's "arrived" is not "heard": a busy Core confirms pieces that it then has no room for (measured, E13). So every
//  piece also says what the Mini still has,
//    and the Core asks for exactly the first one it misses. Only what the ring has lost becomes silence;
//  - unanswered pieces wait in the ring. A Core that restarted hears again whatever the ring still holds;
//  - the Core says when it is enough (or: that was no call), and says it again as long as sound still comes. A hush is for one
//  call, never for the next;
//  - the word heard again while sound flows (the first may have been the TV) is told with every piece, so the computer can look
//  there too. A hush that does not know of it yet
//    ends the old call and begins the new one: nobody has to say it a third time;
//  - it ends by itself on both sides whatever happens: LONGEST_MS, LOST_MS without an answer, CUT_MS without sound.
#pragma once
#include "pack.h"
#include "seal.h"
namespace hm {
constexpr int RING = 240, PRE = 50;  // 20 ms a piece; packed (pack.h) 4.8 s are 59 KB; one second before the call
// A HID-Fi that has not answered in this call yet may not be there at all: FIRST_MS. One that has is waited for longer, the ring
// holds it.
constexpr uint32_t LONGEST_MS = 15000, FIRST_MS = 2000, LOST_MS = 3500, CUT_MS = 4000, HUSH_AGAIN_MS = 60;
constexpr uint32_t LONGEST = LONGEST_MS / 20 + PRE + 5;
static_assert(CUT_MS > LOST_MS, "the Core waits longer than the Mini tries");
static_assert((RING - PRE) * 20 > LOST_MS, "what waits for an answer is still there when it comes");
constexpr uint32_t S_FRESH_MS = 2000;
constexpr size_t S_HEAD = 24, S_BODY = S_HEAD + PACKED, S_WIRE = HEAD + S_BODY + TAG;
constexpr uint8_t F_LAST = 1;
struct Piece {
    uint64_t session = 0;
    uint32_t when = 0, call = 0;
    uint16_t place = 0, pre = 0, have = 0, again = 0;
    const uint8_t* code = nullptr;
};  // place: from the first piece of this call; pre: how many of them lie before the call; have: the oldest place the Mini can
    // still give; again: where the word was heard again, 0: nowhere
inline void put(const Piece& p, uint8_t* b) {
    Open::w32(b, p.session);
    Open::w32(b + 4, p.session >> 32);
    Open::w32(b + 8, p.call);
    Open::w16(b + 12, p.place);
    Open::w16(b + 14, p.pre);
    Open::w32(b + 16, p.when);
    Open::w16(b + 20, p.have);
    Open::w16(b + 22, p.again);
    memcpy(b + S_HEAD, p.code, PACKED);
}
inline Piece get(const uint8_t* b) {
    Piece p;
    p.session = Open::r32(b) | (uint64_t)Open::r32(b + 4) << 32;
    p.call = Open::r32(b + 8);
    p.place = Open::r16(b + 12);
    p.pre = Open::r16(b + 14);
    p.when = Open::r32(b + 16);
    p.have = Open::r16(b + 20);
    p.again = Open::r16(b + 22);
    p.code = b + S_HEAD;
    return p;
}

struct Talk {  // on the Mini
    enum End : uint8_t { NEVER, HUSHED, TOO_LONG, NOBODY, MUTED };
    uint8_t ring[RING][PACKED];
    Packer packer;
    uint32_t at = 0, kept = 0;                    // at: pieces since the start; kept: the oldest one that may still be used
    bool on = false, muted = false, met = false;  // met: answered in this call
    uint32_t call = 0, from = 0, next = 0, pre = 0, since = 0, answered = 0, firstNum = 0, lost = 0, again = 0;
    uint64_t session = 0;
    End end = NEVER;
    void heard(const int16_t* x) {
        if (muted && HM_FAULT != 111) return;
        packer.pack(x, ring[at % RING]);
        at++;
    }
    void mute(bool m) {
        muted = m;
        if (m && HM_FAULT != 112) {
            on = false;
            end = MUTED;
            kept = at;
            memset(ring, 0, sizeof ring);
            packer = Packer();
        }
    }
    uint32_t oldest() const {
        const uint32_t o = at > RING ? at - RING : 0;
        return o > kept ? o : kept;
    }
    // num: the number the next sealed piece will have. The word again in a call: only its place is noted.
    bool called(uint32_t now, uint64_t s, uint32_t num) {
        if (on) again = at;
        if (on || (muted && HM_FAULT != 111)) return false;
        const uint32_t o = oldest(), p = HM_FAULT == 113 ? 0 : PRE;
        from = at > p && at - p > o ? at - p : o;
        next = from;
        pre = at - from;
        call++;
        since = answered = now;
        session = s;
        firstNum = num;
        lost = again = 0;
        end = NEVER;
        met = false;
        return on = true;
    }
    bool light() const { return on; }
    // the next piece to seal and send, the same one again until sent(true). The caller puts in the Core's time and seals it under
    // a new number.
    bool piece(uint32_t now, Piece& p) {
        if (!on) return false;
        if (now - since > LONGEST_MS && HM_FAULT != 114) {
            on = false;
            end = TOO_LONG;
            return false;
        }
        if (now - answered > (met || HM_FAULT == 307 ? LOST_MS : FIRST_MS) && next < at && HM_FAULT != 115) {
            on = false;
            end = NOBODY;
            return false;
        }
        const uint32_t o = oldest();
        if (next < o) {
            lost += o - next;
            next = o;
        }
        if (next >= at) {
            answered = now;
            return false;
        }  // nothing to say: nobody has to answer
        p = {session,
             0,
             call,
             (uint16_t)(next - from),
             (uint16_t)pre,
             (uint16_t)(o > from ? o - from : 0),
             (uint16_t)(again ? again - from : 0),
             ring[next % RING]};
        if (HM_FAULT == 116) p.place = next - from - lost;
        return true;
    }
    // num: the number of the piece the radio speaks of. The Core's "I was restarted" may have come before it: then that piece
    // counts for nothing.
    void sent(uint32_t num, bool ok, uint32_t now) {
        if (!on || (num < firstNum && HM_FAULT != 129)) return;
        if (ok || HM_FAULT == 117) {
            next++;
            answered = now;
            met = HM_FAULT != 308;
        }
    }
    // "This is my session, this is my time", proven by key; num: which of my pieces it answers: that one was not taken, nor any
    // after it; place: go on from there. nextNum: the number of the next piece. An answer to something from before this call, or
    // from before the last such answer, would lead to a dead session.
    void here(uint64_t s, uint32_t num, uint32_t nextNum, uint32_t place) {
        if (!on || (num < firstNum && HM_FAULT != 118)) return;
        session = s;
        firstNum = nextNum;
        if (HM_FAULT != 119 && from + place <= at) {
            const uint32_t w = from + (HM_FAULT == 132 ? place + 1 : place), o = oldest();
            next = w > o ? w : o;
        }
    }
    // known: the last "again" that the Core had heard of. num: as for called(). -> true: a new call has begun
    bool hush(uint32_t c, uint32_t known, uint32_t now, uint32_t num) {
        if (!on || (c != call && HM_FAULT != 120)) return false;
        const uint32_t w = again;
        on = false;
        end = HUSHED;
        if (!w || w - from <= known || HM_FAULT == 133) return false;
        const uint32_t end_ = at;
        at = w;
        const bool r = called(now, session, num);
        at = end_;
        if (from < oldest()) next = oldest();
        return r;  // as if it had just been heard
    }
};

struct Ear {  // on the Core, one for every Mini
    enum Got : uint8_t {
        REFUSED,
        TAKEN,
        AGAIN,
        CLOSED,
        WHO
    };  // CLOSED: say hush (when due()); WHO: not my session, too late, or something is missing before it: say here, and `want`
    uint32_t start = 0, call = 0, next = 0, last = 0, said = 0, silence = 0, pre = 0, want = 0, again = 0;
    bool open = false, cut = false;
    // out(the packed piece, or nullptr for a silent one). o: opened and proven already. mine: this Core's session. fresh:
    // Target::fresh(p.when, now, S_FRESH_MS).
    template <class F> Got take(const Open& o, const Piece& p, uint64_t mine, bool fresh, uint32_t now, F out) {
        want = 0;
        if (p.session != mine && HM_FAULT != 121) return WHO;
        if (o.start < start && HM_FAULT != 122) return REFUSED;
        if (o.start == start && p.call < call && HM_FAULT != 123) return REFUSED;  // an earlier call: a recording
        if (p.place >= LONGEST) return REFUSED;
        const bool anew = o.start != start || p.call != call;
        if (!anew && !open && HM_FAULT != 124) return CLOSED;
        if (!anew && p.place < next && HM_FAULT != 125) {
            last = now;
            return AGAIN;
        }
        if (!anew) want = next > p.have ? next : p.have;
        if (!fresh && HM_FAULT != 130) return WHO;
        if (anew && p.place > p.have && p.have < p.pre) {
            want = p.have;
            return WHO;
        }  // its beginning was lost on the way
        if (!anew && p.place > want && HM_FAULT != 131) return WHO;
        if (anew) {
            start = o.start;
            call = p.call;
            next = p.place;
            open = true;
            cut = false;
            silence = again = 0;
            pre = p.pre > p.place ? p.pre - p.place : 0;
        }
        last = now;
        for (; next < p.place && HM_FAULT != 126; next++) {
            silence++;
            out((const uint8_t*)nullptr);
        }
        if (p.again > again && HM_FAULT != 134) again = p.again;
        next = p.place + 1;
        out(p.code);
        return TAKEN;
    }
    void close() {
        open = false;
        said = 0;
    }
    bool due(uint32_t now) {
        if (said && now - said < HUSH_AGAIN_MS) return false;
        said = now ? now : 1;
        return HM_FAULT != 127;
    }
    bool tick(uint32_t now) {
        if (!open || now - last < CUT_MS || HM_FAULT == 128) return false;
        cut = true;
        close();
        return true;
    }  // true: it broke off, go on with what there is
};
}  // namespace hm
