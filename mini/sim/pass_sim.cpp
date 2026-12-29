// A button whose shortcut belongs to another Core than the one that hears the Mini: "ask Core c", and the Mini does (link.h
// pass). Loss, slow ways, restarts, Cores with different books. ./pass [homes]
#include "link.h"
#include "things.h"
#include <cstdio>
#include <cstdlib>
#include <queue>
#include <random>
#include <string>
#include <vector>
using namespace hm;
struct Ev {
    uint32_t at;
    int core;
    bool toNode;
    Frame f;
    bool operator<(const Ev& o) const { return (int32_t)(at - o.at) > 0; }
};
static long presses = 0, done = 0, passedOn = 0, circles = 0, around = 0, both = 0, backTo = 0, repeats = 0;
static uint32_t slowest = 0;
static std::string home(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    const int nc = 2 + r(3);
    std::vector<Target> T(nc);
    std::vector<int> owner(nc);
    std::vector<double> loss(nc);
    std::vector<bool> off(nc);
    Sender s;
    s.id = 3;
    s.start = 1;
    s.key = g() | 1;
    uint32_t t = p(.3) ? 0xFFFFF000u : r(100000);
    const int o = r(nc);
    const bool agree = p(.8);
    for (int c = 0; c < nc; c++) {
        T[c].start(c, 1 + (g() >> 1), t);
        T[c].pair(3, s.key);
        owner[c] = agree ? o : r(nc);
        loss[c] = p(.6) ? 0 : p(.5) ? .4 : .97;
        off[c] = p(.25);
    }
    for (int k = 0; k < 6; k++) {
        std::priority_queue<Ev> q;
        const uint32_t at = t;
        int did = 0, hops = 0;
        std::vector<int> by(nc);
        int silent = 0, asked = 0;
        uint32_t didAt = 0;
        bool late = false, counted = false;
        presses++;
        for (int c = 0; c < nc; c++)
            if (p(.15)) off[c] = !off[c];
        std::vector<bool> was = off;
        std::vector<uint32_t> blink(nc, t);
        if (p(.4)) {
            blink[r(nc)] = t + r(900);
            if (p(.3)) blink[o] = t + r(900);
        }
        s.press(r(nc), 7, t);
        const int first = s.out.core;
        for (; t - at < 9000; t++) {
            if (p(.0001)) {
                const int c = r(nc);
                if (p(.5)) off[c] = !off[c];
                was[c] = true;
                late = true;
                T[c].start(c, 1 + (g() >> 1), t);
            }
            if (const bool known = s.told >= ASK_CORE && s.silent >> (s.told - ASK_CORE) & 1;
                s.r == hm::OK && s.told >= ASK_CORE && s.pass(s.told - ASK_CORE, t)) {
                if (!known)
                    hops++;
                else
                    backTo++;
            }  // back to one that was silent: the same order, no new one
            Frame f;
            if (s.send(t, f) && f.core < nc) {
                const bool there = !off[f.core] && (int32_t)(t - blink[f.core]) >= 0 && !p(loss[f.core]);
                if (there) {
                    const uint32_t w = r(p(.05) ? 3500 : 4);
                    late |= w > 4;
                    q.push({t + 1 + w, f.core, false, f});
                }
                silent = there && !p(loss[f.core]) ? 0 : silent + 1;
                if (silent >= 3) {
                    silent = 0;
                    for (int i = 1; i < nc; i++)
                        if (s.away((s.out.core + i) % nc, t)) {
                            asked++;
                            break;
                        }
                }
            }
            while (!q.empty() && (int32_t)(q.top().at - t) <= 0) {
                Ev e = q.top();
                q.pop();
                if (e.toNode) {
                    s.take(e.f, t);
                    continue;
                }
                if (off[e.core]) continue;
                Target& c = T[e.core];
                Frame a;
                bool act = false, back = true;
                if (e.f.type == HELLO)
                    a = c.here(e.f, t);
                else
                    back = c.take(e.f, t, act, a);
                if (act) {
                    const int w = owner[e.core];
                    if (w == e.core) {
                        did++;
                        by[e.core]++;
                        didAt = t;
                        c.tell(DID, a);
                    } else
                        c.tell(ASK_CORE + w, a);
                } else if (back && a.type == DONE)
                    repeats++;
                if (back && !p(loss[e.core])) q.push({t + 1 + r(3), 0, true, a});
            }
            for (int x : by)
                if (x > 1) return "pressed twice on one computer";
            if (did > 1 && agree) return "pressed twice";
            if (did > 1 && !counted) {
                counted = true;
                both++;
            }
            if (hops > 1) return "sent to and fro";
            if (did && didAt - at > FRESH_MS + 100) return "pressed long after the button";
            if (s.r == WAITING && t - at > GIVE_UP_MS + 50) return "the person waits longer than promised";
        }
        const bool ok = s.r == hm::OK && s.told == DID;
        if (ok && !did) return "told done, and nothing was pressed";
        if (s.r == NOT_SENT && did) return "told not sent, and it was pressed";
        if (s.r == hm::OK && s.told >= ASK_CORE) {
            circles++;
            if (agree && !late && !was[o] && loss[o] == 0 && hops && !asked)
                return "all books say the same, and nobody pressed it";
            if (did) return "told not mine, and it was pressed";
        }
        if (agree && !late && !was[o] && loss[o] == 0 && (first == o || loss[first] == 0) && !ok) {
            bool other = !was[first];
            for (int c = 0; c < nc; c++) other |= !was[c] && c == o;
            if (other)
                return was[first] ? "the first Core was off, the right one was there, and nothing was pressed"
                                  : "both were there, and nothing was pressed";
        }
        around += ok && was[first];
        done += ok;
        passedOn += ok && hops;
        if (ok && didAt - at > slowest) slowest = didAt - at;
        t += 200 + r(4000);
    }
    return "";
}
int main(int c, char** v) {
    const int H = c > 1 ? atoi(v[1]) : 20000;
    for (int i = 1; i <= H; i++) {
        const std::string e = home(i);
        if (!e.empty()) {
            printf("BROKEN in home %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    printf("ask the other Core: %d homes, %ld presses, %ld done, %ld of them passed on, %ld repeats answered, %ld times nobody "
           "left to ask, %ld times back to a silent one, %ld although the first Core was off, %ld once on each of two computers "
           "(two books, a lost answer), the latest %u ms after the button\n",
           H, presses, done, passedOn, repeats, circles, backTo, around, both, slowest);
}
