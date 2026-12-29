// HID-Fi link, draft 0: what a command is on its way from a node to the one Core that carries it out. Plain C++: C3, S3 and Mac.
//
// The rules (each has a planted fault in sim.cpp that has to be caught):
//  - a node speaks to the home, any Core may carry it further; only the target acts on it;
//  - a command names the target's session: a number the target makes new at every start. A recording is worth nothing at a Core
//    that did not hear it, nor after the target restarted. No flash is written for it;
//  - the target acts once for a (node, session, number), and answers a repeat with the same answer;
//  - a node counts its own starts (in flash, before its first word) and its numbers begin again at every start: a later start is
//  new,
//    an earlier one is a recording;
//  - "done" is only told to the person when the target said so with the node's key. Silence is told as "not known", never as
//  done;
//  - a target that was restarted says how long it is awake. Awake since before the command was given: it cannot have done it, so
//  it is
//    sent again by itself. Restarted in between: nobody can know, and that is what the person is told. Only an order that sets a
//    harmless thing to a fixed state (things.h again) is said once more, once and within the same 2.5 s: a lamp that makes its
//    own board crash must not blink for ever;
//  - late is never: every command carries the target's own time (learned from its answers). Somebody who jams the radio, records
//  the press and plays
//    it an hour later (as with car keys) gets nothing. The target answers "this is my time"; a node whose clock is off is right
//    again after one answer;
//  - a number is used for one content only: whatever is changed (session, time) gets a new number;
//  - whatever is not proven by key changes nothing, not even "last seen".
#pragma once
#include <stdint.h>
#include <string.h>
#include <initializer_list>

namespace hm {

enum Type : uint8_t { CMD = 1, DONE = 2, HELLO = 3, HERE = 4 };
struct Frame {  // what is signed; on the air the body is encrypted too
    uint8_t type;
    uint8_t core;  // CMD: the target. DONE/HERE: who speaks
    uint16_t node;
    uint32_t start;
    uint64_t session;
    uint32_t num, body;
    uint64_t tag;
    uint32_t when = 0;  // start, num: the node's, also in an answer. when: the Core's time since its start, in 16 ms (2 years)
};
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
constexpr bool fault(int n) { return HM_FAULT == n; }

// A stand-in for AES-CCM so that the simulation has right and wrong keys. NOT cryptography; the chips use mbedTLS.
inline uint64_t sign(uint64_t key, const Frame& f) {
    uint64_t h = key ^ 0x9E3779B97F4A7C15ull;
    for (uint64_t v : {(uint64_t)f.type << 24 | (uint64_t)f.core << 16 | f.node, (uint64_t)f.start << 32 | f.num, f.session,
                       (uint64_t)f.when << 32 | f.body}) {
        h = (h ^ v) * 0xBF58476D1CE4E5B9ull;
        h ^= h >> 29;
        h = (h ^ key) * 0x94D049BB133111EBull;
        h ^= h >> 32;
    }
    return h;
}
inline bool good(uint64_t key, const Frame& f) { return fault(1) || (key && sign(key, f) == f.tag); }

constexpr int NODES = 64, CORES = 16, TARGETS = CORES + NODES;  // who can be told to do something: 0-15 a Core, 16 + n the node n
                                                                // itself. Who speaks: 1-47 a node, 48 + c the Core c
constexpr uint8_t atNode(int n) { return CORES + n; }
constexpr uint16_t asCore(int c) { return 48 + c; }
constexpr uint32_t RETRY_MS = 40, GIVE_UP_MS = 2500, SURE_MS = 100, FRESH_MS = GIVE_UP_MS + 500, AHEAD_MS = 500,
                   CLOCK_MS = 3600000;  // SURE_MS: clocks that differ, answers on their way. FRESH: a node repeats the same bytes
                                        // until it gives up. CLOCK: after an hour without an answer two cheap clocks are up to
                                        // 0.4 s apart: the node asks for the time before it says anything

struct Target {  // on the Core that acts
    uint8_t id = 0;
    uint64_t session = 0, key[NODES] = {};
    uint32_t top[NODES] = {}, from[NODES] = {}, last = 0;
    uint64_t seen[NODES] = {}, up = 0;
    uint8_t word[NODES] = {};  // up: awake for so long, ms; never wraps
    void start(uint8_t me, uint64_t fresh, uint32_t now) {
        id = me;
        last = now;
        up = 0;
        session = fault(2) ? 7 : fresh;
        memset(top, 0, sizeof top);
        memset(from, 0, sizeof from);
        memset(seen, 0, sizeof seen);
    }
    // A key arrives (pair.h 76, 77). A new one: the node begins anew. The same again: nothing changes, or what was heard before
    // would count as new.
    void pair(uint16_t node, uint64_t k) {
        if (node >= NODES || (key[node] == k && !fault(77))) return;
        key[node] = k;
        if (!fault(76)) {
            from[node] = top[node] = 0;
            seen[node] = 0;
        }
    }
    uint64_t awake(uint32_t now) {
        if ((int32_t)(now - last) > 0) {
            up += now - last;
            last = now;
        }
        return up;
    }  // called at least every 24 days
    uint32_t awake32(uint32_t now) {
        const uint64_t a = awake(now);
        return a > UINT32_MAX ? UINT32_MAX : a;
    }
    bool fresh(uint32_t when, uint32_t now, uint32_t ms) {
        const int32_t age = (int32_t)((uint32_t)(awake(now) >> 4) - when);
        return age <= (int32_t)(ms >> 4) + 1 && (age >= -(int32_t)(AHEAD_MS >> 4) || fault(18));
    }
    // act: carry it out now. The answer goes back in any case where true is returned.
    bool take(const Frame& f, uint32_t now, bool& act, Frame& answer) {
        act = false;
        if (f.type != CMD || f.node >= NODES || !good(key[f.node], f)) return false;
        if (f.core != id && !fault(3)) return false;
        answer = {DONE, id, f.node, f.start, session, f.num, 0, 0, (uint32_t)(awake(now) >> 4)};
        if (f.session != session && !fault(4)) {
            answer.type = HERE;
            answer.body = awake32(now);
            answer.tag = sign(key[f.node], answer);
            return true;
        }                                                        // "I was restarted"
        if (f.start < from[f.node] && !fault(12)) return false;  // from before the node's last start: a recording
        if (f.start > from[f.node] && !fault(11)) {
            from[f.node] = f.start;
            top[f.node] = 0;
            seen[f.node] = 0;
        }
        if (fault(16) && !fresh(f.when, now, FRESH_MS)) {
            answer = here(f, now);
            return true;
        }
        uint32_t& t = top[f.node];
        uint64_t& s = seen[f.node];
        // Done already: say so again, however late. Not done and too late: it never will be, so the node may ask anew under a new
        // number.
        const bool known = f.num <= t && t - f.num <= 63 && (s >> (t - f.num) & 1);
        if (!known && !fault(14) && !fresh(f.when, now, FRESH_MS)) {
            answer = here(f, now);
            return true;
        }
        if (f.num > t) {
            uint32_t d = f.num - t;
            s = d > 63 ? 0 : s << d;
            t = f.num;
        }
        const uint32_t back = t - f.num;
        if (back > 63) return false;  // older than it can remember: no act, no "done"
        act = !(s >> back & 1) || fault(5);
        if (act)
            word[f.node] = 0;
        else if (!back && !fault(67))
            answer.body = word[f.node];  // the answer got lost and the node asks again: the same words
        s |= 1ull << back;
        answer.tag = sign(key[f.node], answer);
        return true;
    }
    // After take() said act: what became of it (things.h Told), also for every repeat of the same question.
    void tell(uint8_t w, Frame& answer) {
        const uint16_t n = answer.node;
        word[n] = w;
        answer.body = w;
        answer.tag = sign(key[n], answer);
    }
    Frame here(const Frame& q, uint32_t now) {
        Frame f{HERE, id, q.node, q.start, session, q.num, awake32(now), 0, (uint32_t)(awake(now) >> 4)};
        const uint16_t node = q.node;
        f.tag = sign(key[node], f);
        return f;
    }
};

enum Result : uint8_t { NONE, WAITING, OK, UNKNOWN, NOT_SENT };
struct Sender {  // on the node: one command at a time
    uint16_t id = 0;
    uint64_t key = 0, session[TARGETS] = {};
    uint32_t start = 0, num = 0, asked = 0, time[TARGETS] = {}, timeAt[TARGETS] = {};
    Frame out{};
    Result r = NONE;
    uint32_t since = 0, next = 0, told = 0;
    bool bound = false, again = false, passed = false;
    uint16_t silent = 0, mayHave = 0;
    Frame left[CORES]{};  // told: what the other end says about it (things.h Told); r alone only means: it arrived and was dealt
                          // with
    uint32_t when(uint8_t core, uint32_t now) const { return time[core] + ((now - timeAt[core]) >> 4); }
    uint64_t sure(uint8_t core, uint32_t now) const {
        return now - timeAt[core] < CLOCK_MS || fault(17) ? session[core] : 0;
    }  // 0: ask first
    // What is about to be said is new: another session, or another time.
    // The time in it is always that of the press, never of the repeat: a recording of the last repeat would otherwise be good for
    // seconds longer.
    void renew(uint32_t now) {
        if (!fault(15)) out.num = ++num;
        out.session = session[out.core];
        out.when = when(out.core, now) - (fault(64) ? 0 : (now - since) >> 4);
        next = now;
    }
    void press(uint8_t core, uint32_t body, uint32_t now, bool harmless = false) {
        again = harmless;
        passed = false;
        silent = mayHave =
            0;  // silent: a bit for every Core that was left because it said nothing; mayHave: ... and that has this press
        out = {CMD, core, id, start, session[core], ++num, body, 0, when(core, now)};
        r = WAITING;
        since = next = now;
        bound = sure(core, now) != 0;
        if (!fault(10)) asked = 0;  // an answer to an older question is no answer to this one
    }
    // A shortcut belongs to one Core alone, and whoever hears the button knows which (things.h ASK_CORE). Nothing of this is for
    // orders that every Core would carry out. pass: "that is Core c's": the same press goes there, with the time of the press: it
    // does not get younger on the way, and nobody waits longer. A new order once only: two Cores with different books must not
    // send it to and fro.
    bool pass(uint8_t core, uint32_t now) {
        if (r != OK) return false;
        // It was asked before and silent: back to it, with the very same order under the same number. If it did hear it, it knows
        // it again. It may only have been looking for its WiFi for a moment.
        if (core < CORES && silent >> core & 1 && !fault(85)) {
            back(core, now);
            return true;
        }
        if (core < CORES && core != out.core && (!passed || fault(69))) {
            same(core, now);
            passed = true;
            return true;
        }
        if (mayHave) r = UNKNOWN;  // the way ends here, and one that said nothing may have done it: nobody knows
        return false;
    }
    // away: nobody answers there, not even the radio (off, too far, or busy with its WiFi): ask another Core whose it is. While
    // two books differ in that, both may do it, once each.
    bool away(uint8_t core, uint32_t now) {
        if (r != WAITING || core >= CORES || core == out.core || (silent >> core & 1 && fault(86))) return false;
        left[out.core] = out;
        silent |= 1u << out.core;
        if (bound) mayHave |= 1u << out.core;
        if (silent >> core & 1)
            back(core, now);
        else
            same(core, now);  // round and round, as long as there is time: any of them may be back by now
        return true;
    }
    void back(uint8_t core, uint32_t now) {
        out = left[core];
        bound = mayHave >> core & 1;
        r = WAITING;
        next = now;
        if (!bound)
            asked = 0;
        else if (fault(70))
            out.num = ++num;
    }
    void same(uint8_t core, uint32_t now) {  // the same press, for another Core
        const uint32_t t = since;
        const uint16_t a = silent, b = mayHave;
        const bool p = passed;
        press(core, out.body, now, again);
        silent = a;
        mayHave = b;
        passed = p;
        if (!fault(68)) {
            since = t;
            out.when -= (now - t) >> 4;
        }
    }
    bool send(uint32_t now, Frame& f) {  // called often; true: put f on the air
        if (r != WAITING) return false;
        if (now - since >= GIVE_UP_MS) {
            r = fault(6) ? OK : bound || (mayHave && !fault(84)) ? UNKNOWN : NOT_SENT;
            return false;
        }
        if ((int32_t)(now - next) < 0) return false;
        next = now + RETRY_MS;
        f = out;
        if (!bound) {
            f.type = HELLO;
            f.session = 0;
            f.when = 0;
            f.num = asked = ++num;
        }
        f.tag = sign(key, f);
        return true;
    }
    void take(const Frame& f, uint32_t now) {
        if (f.node != id || !good(key, f) || f.core >= TARGETS || (f.start != start && !fault(13))) return;
        if (f.type == HERE) {
            if (f.num != asked && f.num != out.num && !fault(7)) return;  // an old "here" would bind to a dead session
            const bool same = f.session == session[f.core];
            time[f.core] = f.when;
            timeAt[f.core] = now;
            session[f.core] = f.session;  // on its way it only got older: my idea of its time is never ahead
            if (r != WAITING || f.core != out.core) return;
            if (!bound) {
                bound = true;
                renew(now);
            } else if (same) {
                if (f.num == out.num) renew(now);
            }  // "too late": it was not done, and under this number it never will be
            else if (f.body >= now - since + SURE_MS || fault(9))
                renew(now);
            // Restarted while we were asking: it may have done it before. Never sent again by itself.
            else if (fault(8))
                renew(now);
            else if (again) {
                if (!fault(19)) again = false;
                if (fault(20)) since = now;
                renew(now);
            } else
                r = UNKNOWN;
        } else if (f.type == DONE && r == WAITING && f.core == out.core && f.num == out.num && f.session == out.session) {
            r = OK;
            told = f.body;
            time[f.core] = f.when;
            timeAt[f.core] = now;
        }
    }
};
}  // namespace hm
