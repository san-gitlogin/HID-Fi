// Every combination of WiFi, computers, a Core with or without phrases, and everything of it coming and going in the middle of a
// sentence. ./ladder [rounds for each combination]
#include "ladder.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <string>
#include <vector>
using namespace hm;
static long said = 0, ends[9] = {}, passed = 0, zombies = 0, tooLate = 0;
static uint32_t slowest = 0;
enum Kind {
    SIMPLE,
    FREE,
    NONSENSE,
    FALSE_CALL,
    ASKS,
    TASK
};  // SIMPLE: also in the phrases. ASKS: a pump: the helper has to ask back
struct Brain {
    bool runs = true, hangs = false;
    int has = -1;
    uint32_t sinceSound = 0, nextSign = 0, thinks = 0, wakes = 0;
    int step = 0;
    uint32_t at = 0;
    bool asked = false;
};  // a helper's own program
static std::string round_(uint64_t seed, int wifi, int comps, int phrases, bool calm) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    Helper h[HELPERS];
    Brain b[HELPERS];
    h[0] = {(uint8_t)(phrases ? PHRASES : CANNOT), true};
    bool net = wifi;
    std::vector<bool> cable(HELPERS, false);
    for (int i = 1; i <= comps; i++) {
        h[i].can = ALL_SPEECH;
        cable[i] = i == 1 && p(.4);
    }
    auto see = [&] {
        for (int i = 1; i <= comps; i++) h[i].there = b[i].runs && (cable[i] || net);
    };
    see();  // a program that hangs is still "there": only its silence tells
    uint32_t t = p(.3) ? 0xFFFFF000u : r(100000);
    Errand e;
    const Kind kind = (Kind)r(6);
    bool may[HELPERS];
    for (bool& x : may) x = p(.5);
    int took = 0;
    const int acts = kind == ASKS ? 1 : 1 + r(3);
    std::map<int, int> carried;
    std::vector<std::pair<uint32_t, int>> onWay;
    bool steady[HELPERS];
    for (bool& x : steady) x = true;
    said++;
    const uint32_t t0 = t, talk = 800 + r(5000);
    const bool any0 = [&] {
        for (auto& x : h)
            if (x.there && x.can) return true;
        return false;
    }();
    const bool begun = e.begin(7, t, h);
    if (begun != any0) return "somebody was there and it did not begin, or the other way round";
    if (!begun) {
        ends[e.end]++;
        return e.end == NOBODY_THERE ? "" : "nobody there, and not told";
    }
    std::vector<std::pair<uint32_t, bool>> trouble;
    uint32_t quietAt = 0, over = 0;
    bool ordered = false;
    int firstBy = -1, last = -1;
    bool answered = false;
    // The only computer's line is silent for up to 4.5 s, as one with lost packets is, and then goes on: nothing may be missing
    // of it
    const bool pause = calm && comps == 1 && p(.3);
    const uint32_t pauseAt = t + r(talk + 500), pauseMs = 1700 + r(2800);
    for (int k = 0; k < 90000 && !over; k += 5, t += 5) {
        if (pause && (int32_t)(t - pauseAt) >= 0 && t - pauseAt < 5) {
            b[1].hangs = true;
            b[1].wakes = pauseAt + pauseMs;
        }
        if (!calm) {
            if (p(.0004)) {
                net = !net && wifi;
            }
            if (p(.0006) && comps) {
                Brain& x = b[1 + r(comps)];
                const int w = r(3);
                if (w == 0)
                    x.runs = !x.runs;
                else if (w == 1) {
                    x.hangs = true;
                    x.wakes = t + 500 + r(12000);
                }
            }
        }
        for (int i = 1; i <= comps; i++)
            if (b[i].hangs && (int32_t)(t - b[i].wakes) >= 0) {
                b[i].hangs = false;
                zombies++;
            }
        see();
        for (int i = 0; i < HELPERS; i++)
            if (h[i].can && (!h[i].there || (b[i].hangs && !pause))) steady[i] = false;
        if (t - t0 >= talk && !quietAt) {
            quietAt = t;
            e.quiet(t);
        }
        if (e.on && e.with != last) {
            if (last >= 0) passed++;
            last = e.with;
            Brain& x = b[e.with];
            if (!e.replay() && last != e.with) return "?";
            x.has = 7;
            x.step = 0;
            x.asked = false;
            x.nextSign = t;
            x.at = t;
            x.thinks = 200 + r(1100);
            if (!calm && e.with && p(.06)) {
                x.thinks = 7000 + r(6000);
                for (bool& y : steady) y = false;
            }
        }  // an AI that thinks for long
        if (e.on && !e.speaking && t - e.silent > LAST_MS + 50 + (e.given ? ORDER_MS : 0))
            return "still at it long after the person spoke";
        for (int i = 0; i < HELPERS; i++) {
            Brain& x = b[i];
            if (x.has < 0 || x.hangs || !x.runs) continue;
            const bool heard = i == 0 || h[i].there;  // what he says does not arrive without a line
            if ((int32_t)(t - x.nextSign) >= 0) {
                x.nextSign = t + 500;
                if (heard) e.alive(i, 7, t);
            }
            if (!quietAt || t - quietAt < x.thinks || t - x.at < x.thinks) continue;
            const bool knows = kind == SIMPLE || (i > 0 && (kind == FREE || kind == ASKS));
            if (kind == TASK && i > 0) {
                if (heard) {
                    took += may[i] && i == e.with;
                    e.finish(i, 7, may[i] ? 0 : 3, t, h);
                }
                x.has = -1;
                continue;
            }  // something for a computer: only one that may
            if (kind == FALSE_CALL) {
                if (heard) e.finish(i, 7, i ? 2 : 1, t, h);
                x.has = -1;
                continue;
            }
            if (!knows) {
                if (heard) e.finish(i, 7, 1, t, h);
                x.has = -1;
                continue;
            }
            if (kind == ASKS && !x.asked) {
                x.asked = true;
                const bool sp = e.speaking;
                if (heard) e.asks(i, t);
                if (i != e.with && e.speaking && !sp) return "somebody without the errand has bought time";
                x.at = t;
                x.thinks = 1500 + r(3000);
                answered = p(.7);
                continue;
            }
            if (kind == ASKS && !answered) {
                if (heard) e.finish(i, 7, 0, t, h);
                x.has = -1;
                continue;
            }
            if (x.step < acts) {
                if (t - x.at < x.thinks + x.step * 20u) continue;
                const bool ok = heard && e.order(i, 7, x.step, acts, t);
                if (heard && !ok) {
                    x.has = -1;
                    tooLate++;
                    continue;
                }
                if (!heard) {
                    x.step++;
                    continue;
                }
                if (i != e.with) return "an order from somebody who does not have the errand (any more)";
                if (firstBy >= 0 && firstBy != i) return "two helpers gave orders for one sentence";
                firstBy = i;
                if (e.speaking ? false : t - e.silent > LAST_MS) return "an order long after the person spoke";
                ordered = true;
                carried[x.step]++;
                if (carried[x.step] > 1) return "done twice";
                const int fate = r(20);
                onWay.push_back({t + 5 + r(80), fate == 0 ? -1 : fate == 1 ? 0 : fate == 2 && !calm ? -2 : 1});
                x.step++;
            } else {
                if (heard) e.finish(i, 7, 0, t, h);
                x.has = -1;
            }
        }
        for (auto& w : onWay)
            if (w.second != -9 && (int32_t)(t - w.first) >= 0) {
                if (w.second != -2) e.result(w.second);
                w.second += w.second == -2 ? 0 : 0;
                w.first += 0;
                if (w.second != -2) trouble.push_back({t, w.second != 1});
                w.second = -9;
            }
        const bool was = e.on;
        e.tick(t, h);
        if (!e.on) {
            over = t;
            (void)was;
        }
    }
    if (!over) return "it never ends";
    ends[e.end]++;
    if (over - t0 > slowest) slowest = over - t0;
    int good = 0, bad = 0;
    for (auto& x : trouble) (x.second ? bad : good)++;
    if (e.end == ALL_DONE && (good != acts || kind == NONSENSE || kind == FALSE_CALL)) return "told done, and it is not";
    if (ordered && (e.end == NOBODY_THERE || e.end == NEEDS_COMPUTER || e.end == NOT_UNDERSTOOD || e.end == NO_CALL))
        return "something was done, and the person is told that nothing was";
    if (calm && kind == TASK) {
        bool one = false, pc = false;
        for (int i = 1; i <= comps; i++)
            if (steady[i]) {
                pc = true;
                one |= may[i];
            }
        if (one != (took == 1) || took > 1) return "a computer that may do it was there, and it was not the one that did";
        if (pc && e.end != NOT_UNDERSTOOD) return "a computer was there, and that is not told";
    }
    int best = -1;
    for (int i = 0; i < HELPERS; i++)
        if (h[i].can && steady[i] && (best < 0 || h[i].can > h[best].can)) best = i;  // somebody who was there all the time
    const bool could =
        best >= 0 && (kind == SIMPLE || ((kind == FREE || (kind == ASKS && answered)) && h[best].can == ALL_SPEECH));
    if (calm && could && !bad && !ordered) return "everybody was there, and nothing was done";
    if (calm && could && !bad && e.end != ALL_DONE) return "everything went well, and it is not told";
    if (calm && best >= 0 && h[best].can == PHRASES && kind == FREE && e.end != NEEDS_COMPUTER)
        return "needs the computer, and that is not told";
    if (calm && kind == NONSENSE && best >= 0 && h[best].can == ALL_SPEECH && e.end != NOT_UNDERSTOOD)
        return "nonsense is not told as such";
    if (calm && kind == FALSE_CALL && best >= 0 && h[best].can == ALL_SPEECH && e.end != NO_CALL)
        return "the television is answered";
    if (kind == SIMPLE && best >= 0 && !ordered) return "somebody who knows it was there all the time, and nothing was done";
    return "";
}
int main(int c, char** v) {
    const int N = c > 1 ? atoi(v[1]) : 4000;
    uint64_t seed = 1;
    int combos = 0;
    for (int calm = 1; calm >= 0; calm--)
        for (int wifi = 0; wifi < 2; wifi++)
            for (int comps = 0; comps < 3; comps++)
                for (int ph = 0; ph < 2; ph++) {
                    combos++;
                    for (int i = 0; i < N; i++, seed++) {
                        const std::string e = round_(seed, wifi, comps, ph, calm);
                        if (!e.empty()) {
                            printf("BROKEN (WiFi %d, computers %d, phrases %d, %s, number %llu): %s\n", wifi, comps, ph,
                                   calm ? "calm" : "coming and going", (unsigned long long)seed, e.c_str());
                            return 1;
                        }
                    }
                }
    printf("who helps: %d combinations, %ld sentences, %ld times passed on in the middle, %ld programs that hung and came back, "
           "%ld orders refused as too late or not his; ended: done %ld, partly %ld, not understood %ld, needs the computer %ld, "
           "nobody there %ld, not known %ld, no call %ld, refused %ld; the longest %u ms\n",
           combos, said, passed, zombies, tooLate, ends[1], ends[2], ends[3], ends[4], ends[5], ends[6], ends[7], ends[8],
           slowest);
}
