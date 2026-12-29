// Many Minis calling through a bad radio: lost pieces, lost answers, outages, restarts of either side, a mute, and somebody who
// plays recordings. Every piece carries its own place in time, as three steps of loudness that survive the packing (pack.h), so
// what comes out can be compared with what was said.
#include "link.h"
#include "sound.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <vector>
using namespace hm;
using V = std::vector<uint8_t>;
#define MUST(x, ...)                                                                                                             \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("BROKEN (home %d, %u ms): ", home, now);                                                                      \
            printf(__VA_ARGS__);                                                                                                 \
            printf("\n");                                                                                                        \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (0)
int main(int argc, char** argv) {
    const int H = argc > 1 ? atoi(argv[1]) : 1500;
    long calls = 0, whole = 0, cuts = 0, replays = 0, longest = 0, restarts = 0, words = 0, second = 0, swallowed = 0;
    for (int home = 0; home < H; home++) {
        std::mt19937_64 g(home * 7919ull + 3);
        auto R = [&](int n) { return (int)(g() % n); };
        uint8_t master[32];
        for (auto& b : master) b = g();
        uint8_t ks[KEY];
        keyFor(master, K_SOUND, 0, 0, ks);
        auto t = std::make_unique<Talk>();
        Ear e;
        uint32_t now = g();
        Target T;
        Sender S;
        T.start(0, g(), now);
        S.session[0] = T.session;
        S.timeAt[0] = now;  // clocks begin anywhere, also just before they wrap
        uint32_t mstart = 1, num = 0, tick = 1;
        uint64_t mine = T.session;
        struct Rec {
            uint32_t at, start, call;
            V w;
        };
        std::vector<Rec> tape;
        std::vector<uint32_t> oldHere;
        std::vector<uint64_t> oldHereS;
        int busy = 0;
        uint32_t busyAt = now - 100000;
        const bool slow = R(10) == 0;  // a radio that carries a third of what is said: the ring runs over, and what is lost has
                                       // to be missing in its place
        bool answered = false;         // in this call, as the radio told it
        const int loss = R(3) ? R(8) : 0, lostAnswer = R(3) ? R(8) : 0;
        uint32_t outSince = now, outUntil = now, outageAt = now + (R(2) ? R(20000) : 9999999),
                 outageLong = R(4) ? 50 + R(2900) : 3000 + R(3500);
        uint32_t nextPiece = now, nextCall = now + 300 + R(3000), stopAt = 0;
        bool stopWanted = false, coreOpen = false, disturbed = false, muted = false;
        std::vector<int64_t> got;
        int64_t toldAgain = -1, againAt = -1, calledAt = -1, heardAt = -1;
        uint32_t mutedAt = 0, hushed = 0, onSince = 0;
        int muteAt = R(5) == 0 ? 4000 + R(12000) : -1;
        int16_t x[SAMPLES];
        auto val = [](const uint8_t* code) {
            int16_t p[SAMPLES];
            unpack(code, p);
            int64_t v = 0;
            for (int d = 2; d >= 0; d--) {
                long s = 0;
                for (int i = 60; i < 100; i++) s += p[d * 106 + i];
                v = v * 16 + std::lround(s / 40.0 / 1500 + 7.5);
            }
            return v;
        };
        auto finish = [&](bool clean) -> const char* {  // one call as the Core heard it
            coreOpen = false;
            if (got.empty()) return "a call without sound";
            int64_t base = -1;
            for (size_t i = 0; i < got.size(); i++)
                if (got[i] >= 0) {
                    if (base < 0) base = got[i] - i;
                    if (got[i] - (int64_t)i != base) return "sound in the wrong place, or twice";
                }
            if (base < 0) return "nothing but silence";
            if (heardAt >= 0 && base < heardAt - PRE) return "sound from long before the call left the Mini";
            if (!disturbed && clean) {
                if (heardAt >= PRE && base != heardAt - PRE) return "the second before the call is missing";
                for (auto v : got)
                    if (v < 0) return "a hole although the radio was only a little bad";
                whole++;
            }
            got.clear();
            return nullptr;
        };
        auto core = [&](const V& w, bool recording) -> const char* {  // what arrives at the Core; "" = fine
            Open o;
            static uint8_t body[S_BODY];
            if (!unseal(ks, w.data(), w.size(), o, body) || o.kind != K_SOUND || o.len != S_BODY) return "own sound refused";
            Piece p = get(body);
            const bool fresh = o.start != e.start || p.call != e.call;
            std::vector<int64_t> add;
            const uint32_t from_ = t->from;
            auto r = e.take(o, p, mine, T.fresh(p.when, now, S_FRESH_MS), now,
                            [&](const uint8_t* q) { add.push_back(q ? val(q) : -1); });
            if (recording && r == Ear::TAKEN) return "a recording was heard as if it were said now";
            if (r == Ear::TAKEN && !recording && p.again) toldAgain = std::max<int64_t>(toldAgain, from_ + p.again);
            if (r == Ear::TAKEN) {
                if (fresh) {
                    if (coreOpen) {
                        if (auto m = finish(false)) return m;
                    }
                    coreOpen = true;
                    heardAt = calledAt;
                    got.clear();
                    calls++;
                    if (!stopWanted) {
                        stopWanted = true;
                        stopAt = now + 500 + R(6000);
                        if (R(12) == 0) stopAt = now + 100000;
                    }
                }
                got.insert(got.end(), add.begin(), add.end());
            } else if (!add.empty())
                return "sound came out of something not taken";
            if (r == Ear::WHO && !recording) {
                if (R(100) >= lostAnswer) {
                    t->here(mine, o.num, num + 1, e.want);
                    S.session[0] = mine;
                    S.time[0] = T.awake(now) >> 4;
                    S.timeAt[0] = now;
                }
                oldHere.push_back(o.num);
                oldHereS.push_back(mine);
            }
            if (r == Ear::CLOSED && e.due(now) && R(100) >= lostAnswer) {
                const bool mine_ = t->on && p.call == t->call, unknown = mine_ && t->again && t->again - t->from > e.again;
                const bool knew = mine_ && t->again && toldAgain >= (int64_t)t->again;
                const bool b = t->hush(p.call, e.again, now, num + 1);
                if (unknown && !b) return "the word was said again, and the hush swallowed it";
                if (b && knew) return "one word began two calls";
                if (b) {
                    second++;
                    calledAt = againAt;
                    onSince = now;
                    answered = false;
                    disturbed = true;
                    stopWanted = false;
                }
            }
            return nullptr;
        };
        for (int ms = 0; ms < 40000; ms++, now++) {
            if ((int32_t)(now - nextPiece) >= 0) {
                nextPiece += 20;
                for (int i = 0; i < SAMPLES; i++) x[i] = (int16_t)((((tick >> 4 * std::min(i / 106, 2)) & 15) - 7.5) * 1500);
                const uint32_t before = t->at;
                t->heard(x);
                MUST(!muted || t->at == before, "muted, and it still keeps what it hears");
                tick++;
            }
            // tick counts pieces of the whole evening, Talk's own count starts again with the Mini
            if ((int32_t)(now - nextCall) >= 0) {
                nextCall = now + (R(3) ? 2500 + R(9000) : 100 + R(900));
                const int have = (int)(t->at - t->kept);
                const bool r = t->called(now, S.sure(0, now), num + 1);
                MUST(!(r && muted), "called although muted");
                if (!r && t->on) {
                    againAt = tick;
                    words++;
                }
                if (r) {
                    calledAt = tick;
                    onSince = now;
                    disturbed = have < PRE || coreOpen || slow;
                    answered = false;
                    if (R(6) == 0 && (int32_t)(outUntil - now) <= 0) {
                        outageAt = now + R(120);
                        outageLong = 50 + R(1400);
                    }
                    if (!coreOpen) stopWanted = false;
                }
            }
            if (now == outageAt) {
                outUntil = now + outageLong;
                outSince = now;
            }
            const bool out = (int32_t)(outUntil - now) > 0;
            // Up to 2.9 s without the radio, and nothing of what was said may be missing; at the very beginning 1.4 s
            if (out && (outageLong > 2900 || (!answered && outageLong > 1450))) disturbed = true;
            if (ms == muteAt) {
                t->mute(true);
                muted = true;
                mutedAt = now;
                disturbed = true;
            }
            if (muted && now - mutedAt == 3000) {
                t->mute(false);
                muted = false;
            }
            if (R(30000) == 0) {
                restarts++;
                T.start(0, g(), now);
                mine = T.session;
                e = Ear();
                coreOpen = false;
                got.clear();
                disturbed = true;
                stopWanted = false;
            }  // the Core restarts and has forgotten everything
            if (R(40000) == 0) {
                restarts++;
                *t = Talk();
                t->muted = muted;
                mstart++;
                toldAgain = -1;
                num = 0;
                S = Sender();
                disturbed = true;
            }
            for (int k = 0; k < 3; k++) {  // up to three pieces a millisecond would be too much; one takes about 1.2 ms
                Piece p;
                if (ms % (slow ? 60 : 2) || k) break;
                const bool was = t->on;
                const bool r = t->piece(now, p);
                if (was && !t->on) longest = std::max<long>(longest, now - onSince);
                MUST(!(was && !t->on && t->end == Talk::NOBODY && answered && !disturbed),
                     "it gave up although the radio came back within 2.9 s");
                if (!r) break;
                MUST(t->light(), "sound leaves and the light is off");
                MUST(!muted, "sound leaves although muted");
                MUST(now - onSince <= LONGEST_MS + (slow ? 65 : 5), "it does not stop by itself");
                MUST(val(p.code) >= calledAt - PRE, "sound from long before the call leaves the Mini");
                p.when = S.when(0, now);
                Open o;
                o.kind = K_SOUND;
                o.node = 5;
                o.len = S_BODY;
                o.start = mstart;
                o.num = ++num;
                static uint8_t b[S_BODY];
                put(p, b);
                V w(S_WIRE);
                MUST(seal(ks, o, b, w.data()), "seal");
                const bool arrives = !out && R(100) >= loss;
                if (R(10) == 0 && tape.size() < 3000) tape.push_back({now, mstart, p.call, w});
                bool ack = arrives && R(100) >= lostAnswer;
                if (busy > 0) {
                    busy--;
                    if (arrives) {
                        swallowed++;
                        ack = true;
                        busyAt = now;
                    }
                } else if (R(700) == 0)
                    busy = R(60);
                else if (arrives) {
                    const char* m = core(w, false);
                    MUST(!m || !*m, "%s", m);
                }
                answered |= ack;
                t->sent(num, ack, now);
                break;
            }
            // a lost answer to a piece is no lost piece; whoever plays recordings does so whenever the Core is quiet, and right
            // after a restart
            if (!tape.empty() && !coreOpen && !t->on && R(60) == 0) {
                const auto& x = tape[R(tape.size())];
                if (now - x.at > S_FRESH_MS + 100) {
                    replays++;
                    const char* m = core(x.w, true);
                    MUST(!m || !*m, "%s", m);
                }
            }
            // ... and the last call into the middle of the next one, when it is still quite new
            if (coreOpen && !tape.empty() && R(40) == 0) {
                const auto& x = tape[tape.size() - 1 - R(std::min<size_t>(tape.size(), 60))];
                if (x.start < e.start || (x.start == e.start && x.call < e.call)) {
                    replays++;
                    const char* m = core(x.w, true);
                    MUST(!m || !*m, "%s", m);
                }
            }
            if (!oldHere.empty() && t->on && R(400) == 0) {
                const int i = R(oldHere.size());
                if (oldHere[i] < t->firstNum && oldHereS[i] != mine) {
                    const uint64_t s = t->session;
                    t->here(oldHereS[i], oldHere[i], num + 1, 0);
                    MUST(t->session == s, "an old answer led the Mini to a dead session");
                }
            }
            if (t->on && t->call > 1 && R(500) == 0) {
                t->hush(t->call - 1, 0, now, num + 1);
                MUST(t->on, "the hush for the last call ended this one");
            }
            if (coreOpen && stopWanted && (int32_t)(now - stopAt) >= 0) {
                e.close();
                const char* m = finish(true);
                MUST(!m, "%s", m);
                hushed = now;
            }
            if (hushed && now - hushed > 1500) {
                hushed = 0;
            }
            if (hushed && now - hushed == 1000 && !out && !disturbed && loss + lostAnswer < 10 && now - busyAt > 1000)
                MUST(!t->on || now - onSince < 1000, "told to stop, and it goes on");
            if (e.tick(now)) {
                cuts++;
                const char* m = finish(false);
                MUST(!m, "%s", m);
            }
            MUST(!e.open || now - e.last <= CUT_MS, "the Core waits for ever");
            MUST(!t->on || now - onSince <= LONGEST_MS + (slow ? 65 : 5), "the Mini talks for ever");
            MUST(!(t->on && out && now - outSince > (answered ? LOST_MS : FIRST_MS) + 100 &&
                   now - onSince > (answered ? LOST_MS : FIRST_MS) + 100),
                 "nobody answers and the Mini does not notice");
        }
    }
    printf("%d homes, %ld calls, %ld of them whole from a second before the call, %ld broke off, %ld restarts, %ld recordings "
           "played: none was heard; %ld pieces confirmed by a busy Core and not taken; the word said %ld times in the middle of "
           "a call, %ld times just before a hush\n",
           H, calls, whole, cuts, restarts, replays, swallowed, words, second);
    return whole > 0 && replays > 0 ? 0 : 1;
}
