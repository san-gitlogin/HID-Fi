// Core to Core over the home's own network (WiFi, UDP to all). Plain C++. Whoever is in the same WiFi can read, record, hold back
// and send again; he must not get anything out of it.
//
// All Cores of a home share one key (it came with the pairing). Every Core seals with a key of its own start (04_SECURITY S2), so
// no two ever use the same numbers. The rules (each has a planted fault that peers_sim.cpp has to catch):
//  - 181 a Core's start is only believed after it has answered a question of mine: a recording of last week has the right key,
//  but cannot answer;      182 every message counts once;
//  - 183 an answer is good for this question only, and only for a second;       184 what was held back for more than LATE_MS is
//  thrown away: "hush" or a call of just now is worth nothing later;
//  - 185 somebody else speaks with my number (a copied Core, two pairings): that is told, not swallowed; 186 a new start begins
//  to count anew, or nobody would hear a restarted Core;   189 and what was said before the proof counts as heard;
//  - 187 clocks run apart: the question is asked again every AGAIN_MS;          188 questions do not make a storm: whoever hears
//  nonsense asks seldom.
// On a line of WiFi between a computer and a Core (TCP, port LINE): one message after the other, each with its length before it
// (2 bytes), and nothing else. There is no pairing on it and no way to ask for it. Its words: 'S' sum of the book, 'B' an entry,
// 'K' kept in flash (book.h); from the computer 'V' (1: give me the sound; said again every few seconds), 'H' node 2, call 4,
// again 4 (enough of this call); from the Core 'P' node 2, call 4, place 2, pre 2, again 2, 20 ms of sound (pack.h); 'E' node 2, call
// 4, next 2 (it broke off). 'O' id 4, node 2, body 4 (things.h order), harmless 1: the computer wants a thing to do something;
// 'D' id 4, node 2, result 1, told 1: what became of it, always (5: this sentence is not yours any more). Behind an 'O' that
// comes from a voice: the Mini spoken to 2, its call 4, which order of how many 1, 1. 'W' node 2, call 4: I am still at it, every
// half second (ladder.h). 'F' node 2, call 4, what 1: finished (0 all ordered, 1 not understood, 2 that was no call). 'Z' node 2,
// call 4, end 1: how it ended (ladder.h Ended).
#pragma once
#include "link.h"
#include "seal.h"
namespace hm {
constexpr uint16_t LINE = 8786;
constexpr uint32_t VOICE_MS = 12000;  // VOICE_MS: for so long a 'V' is good
constexpr uint32_t LATE_MS = 2000, ANSWER_MS = 1000, ASK_AGAIN_MS = 600000, ASK_REST_MS = 250;
constexpr size_t PEER_MOST = 704, PEER_HEAD = 24, PEER_WIRE = HEAD + PEER_HEAD + PEER_MOST + TAG;
struct Peers {
    enum What : uint8_t { SAY = 1, WHO_ARE_YOU = 2, ME = 3 };
    enum Got : uint8_t {
        NO,
        NEWS,
        FRIEND,
        DOUBLE,
        ASKED
    };  // NEWS: a message for me; FRIEND: somebody has proven himself just now, tell him everything. ASKED: somebody has asked
        // who I am, and believes me in a moment: tell everything a little later, at most every 2 s (before that he threw it away)
    struct P {
        uint64_t is = 0, maybe = 0, question = 0, seen = 0;
        uint32_t top = 0, base = 0, asked = 0, heard = 0;
        bool ever = false;
    } p[CORES];
    uint8_t home[32] = {}, me = 0;
    uint64_t my = 0;
    uint32_t count = 0;
    uint32_t up = 0;
    void start(uint8_t id, const uint8_t key[32], uint64_t fresh, uint32_t now) {
        *this = Peers();
        me = id;
        my = fresh;
        memcpy(home, key, 32);
        up = now;
    }
    // -> bytes for the air (or 0). SAY: to all.
    size_t make(What what, uint8_t to, uint64_t a, uint64_t b, const uint8_t* x, size_t n, uint32_t now, uint8_t* w) {
        if (n > PEER_MOST) return 0;
        uint8_t m[PEER_HEAD + PEER_MOST], k[KEY];
        m[0] = what;
        m[1] = to;
        Open::w16(m + 2, 0);
        Open::w32(m + 4, now - up);
        Open::w32(m + 8, a);
        Open::w32(m + 12, a >> 32);
        Open::w32(m + 16, b);
        Open::w32(m + 20, b >> 32);
        if (n) memcpy(m + PEER_HEAD, x, n);
        Open o;
        o.kind = K_PEER;
        o.core = me;
        o.node = 0;
        o.len = PEER_HEAD + n;
        o.start = my;
        o.num = ++count;
        return keyFor(home, K_PEER, me, my, k) && seal(k, o, m, w) ? HEAD + PEER_HEAD + n + TAG : 0;
    }
    size_t say(const uint8_t* x, size_t n, uint32_t now, uint8_t* w) { return make(SAY, 255, 0, 0, x, n, now, w); }
    // w: what came in. back, backN: an answer to send at once (0: none). rnd: 64 fresh random bits. x, n: the message, when NEWS
    Got take(const uint8_t* w, size_t size, uint32_t now, uint64_t rnd, uint8_t* back, size_t& backN, uint8_t* x, size_t& n) {
        backN = n = 0;
        Open o;
        uint8_t m[PEER_HEAD + PEER_MOST], k[KEY];
        if (size > PEER_WIRE || !o.get(w, size) || o.kind != K_PEER || o.core >= CORES || o.len < PEER_HEAD) return NO;
        if (!keyFor(home, K_PEER, o.core, o.start, k) || !unseal(k, w, size, o, m)) return NO;
        if (o.core == me && (o.start == my || HM_FAULT == 185))
            return NO;  // my own words come back to me on some networks. Another start with my number: a recording of me from
                        // before, or a double. Only a double can answer
        P& q = p[o.core];
        const uint32_t when = Open::r32(m + 4);
        const uint64_t a = Open::r32(m + 8) | (uint64_t)Open::r32(m + 12) << 32,
                       b = Open::r32(m + 16) | (uint64_t)Open::r32(m + 20) << 32;
        if (m[0] == WHO_ARE_YOU) {
            if (m[1] != me || b != my) return NO;
            backN = make(ME, o.core, a, o.start, nullptr, 0, now, back);
            return ASKED;
        }  // answering costs nothing and gives nothing away
        if (m[0] == ME) {
            if (m[1] != me || b != my || o.start != q.maybe ||
                (HM_FAULT != 183 && (!q.question || a != q.question || now - q.asked > ANSWER_MS)))
                return NO;
            const bool anew = q.is != q.maybe;
            q.question = 0;
            if (o.core == me) {
                q.asked = now;
                return DOUBLE;
            }
            q.base = now - when;
            if (anew) {
                q.is = q.maybe;
                if (HM_FAULT != 186) {
                    q.top = o.num;
                    q.seen = HM_FAULT == 189 ? 1 : ~0ull;
                }
            }
            q.heard = q.asked = now;
            q.ever = true;
            return anew ? FRIEND : NO;
        }
        if (HM_FAULT == 181 && o.start != q.is) {
            q.is = o.start;
            q.top = 0;
            q.seen = 0;
            q.base = now - when;
        }
        if (o.start != q.is || (now - q.asked > ASK_AGAIN_MS && HM_FAULT != 187)) {
            if (now - q.asked >= ASK_REST_MS || (!q.ever && !q.maybe) || HM_FAULT == 188) {
                q.maybe = o.start;
                q.question = rnd ? rnd : 1;
                q.asked = now;
                backN = make(WHO_ARE_YOU, o.core, q.question, o.start, nullptr, 0, now, back);
            }
            if (o.start != q.is) return NO;
        }
        const int32_t late = (int32_t)(now - when - q.base);
        if (late < 0) q.base = now - when;
        if (late > (int32_t)LATE_MS && HM_FAULT != 184) return NO;
        if (o.num > q.top) {
            const uint32_t d = o.num - q.top;
            q.seen = d > 63 ? 0 : q.seen << d;
            q.top = o.num;
        }
        const uint32_t old = q.top - o.num;
        if (old > 63 || ((q.seen >> old & 1) && HM_FAULT != 182)) return NO;
        q.seen |= 1ull << old;
        q.heard = now;
        n = o.len - PEER_HEAD;
        memcpy(x, m + PEER_HEAD, n);
        return NEWS;
    }
    bool there(uint8_t c, uint32_t now) const { return p[c].is && now - p[c].heard < 35000; }
};
}  // namespace hm
