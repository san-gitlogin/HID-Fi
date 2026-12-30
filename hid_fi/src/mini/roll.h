// Who is there, and how is everything? Plain C++: nodes, Cores and the Mac. (roll as in roll call)
//
// A node tells its Core every change of its things, and that it is still there; both are the same sealed message as a button
// press (link.h CMD: fresh, once). A Core passes what it hears on to the other Cores. So every Core knows the whole home, none is
// the boss, and any of them can show it. The rules (each has a planted fault that roll_sim.cpp has to catch):
//  - 161 the newest counts, by the node's own count (start, number), never by when it arrived: an old message that comes late
//  does not bring the old state back;
//  - 162 a change that nobody took is kept and told later; only the last state, never a queue of old ones;       163 a change
//  while the message is on its way is told again;
//  - 164 a Core that has restarted has forgotten everything: the node tells it all once more;
//  - 312 and what there is to know about the node itself comes right behind its things, not with the next sign of life;
//  - 165 a Core that has only just started says "I do not know yet", never "gone";                                166 whoever is
//  silent for GONE_MS is gone, on every Core;
//  - 167 what comes from another Core is as old as that Core says it is, plus the way: passing on does not make it young;
//  - 168 a node that finds nobody asks ever more seldom, or a home without a Core drowns in calls;               169 and nodes
//  that start together do not speak together;
//  - 170 a Core that hears nobody at all any more says that the trouble is its own, not that twenty things have died.
#pragma once
#include "link.h"
#include "things.h"
namespace hm {
constexpr uint32_t BEAT_MS = 15000, QUIET_MS = 35000, GONE_MS = 65000, NOT_MORE_MS = 150, SHARE_MS = 10000;
constexpr uint8_t ALIVE =
    15;          // thing number 15 says nothing about a thing: "I am here", with what there is to know about the node itself
struct Teller {  // on a node, for the Core it speaks to
    int32_t v[MAX_THINGS] = {}, sent = 0;
    uint16_t have = 0, dirty = 0;
    uint8_t at = 0, now_ = 0;
    uint32_t next = 0, fails = 0;
    uint64_t session = 0;
    bool busy = false, known = false;  // known: this start of the Core has heard my ALIVE
    uint32_t state = 0;
    void start(uint16_t node, uint32_t now) {
        *this = Teller();
        next = now + (HM_FAULT == 169 ? 0 : (node * 397u) % 2000);
    }
    void is(uint8_t no, int32_t x, uint32_t now) {
        if (no >= ALIVE || (have >> no & 1 && v[no] == x)) return;
        v[no] = x;
        have |= 1u << no;
        dirty |= 1u << no;
        if (((session && !fails) || HM_FAULT == 169) && (int32_t)(next - now) > (int32_t)NOT_MORE_MS)
            next = now + (busy ? NOT_MORE_MS : 0);
    }
    // often, while nothing else is on its way: true: say body. session: what the Sender knows of this Core
    bool say(uint32_t now, uint32_t& body) {
        if (busy || (int32_t)(now - next) < 0) return false;
        now_ = ALIVE;
        int32_t x = (int32_t)state;
        for (int i = 0; i < ALIVE; i++) {
            const uint8_t k = (at + i) % ALIVE;
            if (dirty >> k & 1) {
                now_ = k;
                x = v[k];
                at = k + 1;
                break;
            }
        }
        sent = x;
        busy = order(now_, x, 0, body);
        return busy;
    }
    void result(bool ok, uint64_t s, uint32_t now) {
        busy = false;
        if (!ok) {
            if (HM_FAULT == 162) dirty = 0;
            if (fails < 6) fails++;
            const uint32_t w = HM_FAULT == 168 ? 100 : 1000u << fails;
            next = now + (w < BEAT_MS ? w : BEAT_MS) + (now * 31 + at * 97) % 500;
            return;
        }
        fails = 0;
        if (s != session && HM_FAULT != 164) dirty = have;
        if (s != session && HM_FAULT != 312) known = false;
        session = s;  // another start of it, or another Core
        if (now_ < ALIVE && (v[now_] == sent || HM_FAULT == 163)) dirty &= ~(1u << now_);
        if (now_ == ALIVE || HM_FAULT == 312) known = true;
        next = now + (dirty || !known ? NOT_MORE_MS : BEAT_MS - (now * 31 + at * 97) % 1500);
    }
};
struct Heard {
    uint16_t node;
    uint32_t start, num, body, age;
};  // what one Core tells the others; age: ms since the node said it
enum Seen : uint8_t { NOT_YET, THERE, SILENT, AWAY };  // NOT_YET: I have not been awake long enough to know
struct Roll {                                          // on every Core
    struct One {
        bool paired = false, ever = false;
        uint32_t seen = 0;
        struct Val {
            uint32_t start = 0, num = 0, at = 0;
            int32_t v = 0;
            bool have = false;
        } t[MAX_THINGS];
    } n[NODES];
    uint32_t up = 0, heardAny = 0;
    void start(uint32_t now) {
        *this = Roll();
        up = heardAny = now;
    }
    void pair(uint16_t node, bool on) {
        if (node < NODES) {
            if (!on) n[node] = One();
            n[node].paired = on;
        }
    }
    // h: proven, fresh and heard once (Target::take said act), or from another Core over the home's own sealed way. true: new to
    // me, so pass it on
    bool heard(const Heard& h, uint32_t now, bool own) {
        if (h.node >= NODES || !n[h.node].paired) return false;
        One& o = n[h.node];
        const uint32_t age = HM_FAULT == 167 ? 0 : h.age, at = now - age;
        if (age > 86400000u) return false;
        if (!o.ever || (int32_t)(at - o.seen) > 0) {
            o.seen = at;
            o.ever = true;
        }
        if (own) heardAny = now;
        auto& t = o.t[h.body >> 28];
        if (t.have && (h.start < t.start || (h.start == t.start && h.num <= t.num)) && HM_FAULT != 161) return false;
        t = {h.start, h.num, at, (int32_t)(h.body << 8) >> 8, true};
        return true;
    }
    Seen seen(uint16_t node, uint32_t now) const {
        const One& o = n[node];
        const uint32_t q = o.ever ? now - o.seen : now - up;
        if (q >= GONE_MS && HM_FAULT != 166) return AWAY;
        if (!o.ever) return HM_FAULT == 165 ? AWAY : NOT_YET;
        return q >= QUIET_MS ? SILENT : THERE;
    }
    bool value(uint16_t node, uint8_t no, int32_t& v) const {
        const auto& t = n[node].t[no & 15];
        if (t.have) v = t.v;
        return t.have;
    }  // not known: v stays as it was, never a 0 that looks like a value
    // Everybody who spoke to me went silent at once: that is me (my radio, my channel), not them.
    bool blind(uint32_t now) const {
        int had = 0, gone = 0;
        for (auto& o : n)
            if (o.paired && o.ever) {
                had++;
                gone += now - o.seen >= QUIET_MS;
            }
        return had >= 3 && gone == had && HM_FAULT != 170;
    }
    // 'R' on the line to a computer (peers.h): node 1, seen 1 | microphone 4 bits up (0 not known, 1 muted, 2 on), seconds since
    // it was heard 2, its program's version 3 (what it says as ALIVE; 0 not known). mic(node): the number of its microphone, or
    // -1
    template <class F> size_t states(uint32_t now, F mic, uint8_t* m) const {
        size_t k = 1;
        m[0] = 'R';
        for (int i = 1; i < NODES; i++) {
            if (!n[i].paired) continue;
            const uint32_t ago = n[i].ever ? (now - n[i].seen) / 1000 : 65535;
            int32_t v = 0;
            const int no = mic(i);
            const bool have = no >= 0 && value(i, no, v);
            m[k] = i;
            m[k + 1] = seen(i, now) | (have ? v ? 2 : 1 : 0) << 4;
            m[k + 2] = ago > 65535 ? 255 : ago & 255;
            m[k + 3] = ago > 65535 ? 255 : ago >> 8;
            int32_t ver = 0;
            value(i, ALIVE, ver);
            m[k + 4] = ver;
            m[k + 5] = ver >> 8;
            m[k + 6] = ver >> 16;
            k += 7;
        }
        return k;
    }
    // everything I know, one after the other, for a Core that is new or was cut off. i: 0 to begin; false: that was all
    bool share(uint32_t& i, uint32_t now, Heard& h) const {
        for (; i < NODES * MAX_THINGS; i++) {
            const One& o = n[i / MAX_THINGS];
            const auto& t = o.t[i % MAX_THINGS];
            if (!o.paired || !t.have) continue;
            h = {(uint16_t)(i / MAX_THINGS), t.start, t.num, (uint32_t)(i % MAX_THINGS) << 28 | ((uint32_t)t.v & 0xFFFFFF),
                 now - t.at};
            i++;
            return true;
        }
        return false;
    }
};
}  // namespace hm
