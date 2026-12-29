// A whole house for home.h: two floors, Minis that hear a voice each at its own strength, Cores that die and return, a network
// that goes, comes back, flickers and splits.
// ./home_sim [houses]. Promises: see the "return"s.
#include "home.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <queue>
#include <random>
#include <string>
#include <vector>
using namespace hm;
struct M {
    uint32_t at;
    int to;
    int kind;
    Claim c;
    uint32_t what;
    bool operator<(const M& o) const { return (int32_t)(at - o.at) > 0; }
};  // kind 0 claim, 1 "I go on with it", 2 alive, 3 to the thing
struct {
    long voices = 0, one = 0, two = 0, none = 0, heirs = 0, unheard = 0, merged = 0, flicker = 0;
    std::vector<int> ms;
} S;
static std::string house(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    const int nc = 1 + r(6), nm = 1 + r(8);
    std::vector<Decider> D(nc);
    std::vector<uint32_t> down(nc), restarted(nc), born(nc, 1);
    std::vector<std::vector<uint32_t>> seenBorn(nc, std::vector<uint32_t>(nc, 1));
    std::vector<std::vector<uint32_t>> seen(nc, std::vector<uint32_t>(nc));
    std::vector<int> side(nc, 0);
    const int mood = r(4);  // 0 calm, 1 Cores die, 2 the network splits, 3 it flickers all the time
    const uint32_t t0 = p(.3) ? 0xFFFFE000u : 10000 + r(100000);
    for (int c = 0; c < nc; c++) {
        D[c].start(c);
        down[c] = t0;
        restarted[c] = t0 - 100000;
        for (int k = 0; k < nc; k++) seen[c][k] = t0;
    }
    std::vector<std::vector<bool>> hears(nm, std::vector<bool>(nc));
    for (auto& h : hears)
        for (int c = 0; c < nc; c++) h[c] = p(.55);
    std::vector<uint32_t> tellAt(nc, t0);
    std::priority_queue<M> q;
    uint32_t splitTill = t0, id = 0;
    Once thing;
    const int thingCore = r(nc);
    std::vector<uint64_t> knows(nc, 0);
    auto who = [](const Claim& c) { return (uint64_t)c.node << 32 | c.id; };
    std::vector<int> by(nc, 0);
    bool slow = false;
    auto up = [&](int c, uint32_t t) { return (int32_t)(t - down[c]) >= 0; };
    auto net = [&](int a, int b, uint32_t t) { return a == b || (int32_t)(t - splitTill) >= 0 || side[a] == side[b]; };
    auto all = [&](int from, int kind, const Claim& c, uint32_t what, uint32_t t) {
        for (int k = 0; k < nc; k++)
            if (k != from && net(from, k, t)) {
                uint32_t late = 1 + r(p(.02) ? 60 : 6);
                if (p(.0004)) {
                    late = 250 + r(500);
                    slow = true;
                }
                q.push({t + late, k, kind, c, what});
            }
    };
    struct Voice {
        uint32_t at = 0;
        int answers = 0, sets = 0;
        bool live = false, reach = false;
        uint32_t what = 0;
        std::vector<Claim> cl;
        int bestClear = -1, wonClear = -1, core = -1;
    } v;
    for (uint32_t k = 0; k < 40000; k++) {
        const uint32_t t = t0 + k;
        if (mood == 1 && p(.00015)) {
            int c = r(nc);
            down[c] = t + 200 + r(4000);
            restarted[c] = t;
            born[c]++;
            D[c].start(c);
        }
        if (mood >= 2 && (int32_t)(t - splitTill) >= 0 && p(mood == 3 ? .004 : .0004)) {
            splitTill = t + (mood == 3 ? 30 + r(300) : 500 + r(6000));
            for (auto& s : side) s = r(2);
            S.flicker++;
        }
        for (int c = 0; c < nc; c++)
            if (up(c, t) && t - tellAt[c] >= 100 && (int32_t)(t - tellAt[c]) >= 0) {
                tellAt[c] = t;
                all(c, 2, Claim{(uint16_t)c}, born[c], t);
            }
        if (v.live && t - v.at == 4500) {  // the voice is long over: what came of it?
            v.live = false;
            bool calm = !slow && (int32_t)(t - splitTill) > 5000;
            for (int c = 0; c < nc; c++) calm &= t - restarted[c] > 9500;
            if (v.answers == 1)
                S.one++;
            else if (v.answers > 1)
                S.two++;
            else
                (v.reach ? S.none : S.unheard)++;
            if (calm && v.reach && v.answers != 1) return "calm house, one voice, " + std::to_string(v.answers) + " answers";
            if (calm && v.reach && v.wonClear < v.bestClear) return "calm house, and not the Mini that heard best";
            if (v.answers && v.sets > 1) return "one voice, carried out twice";
            if (mood == 1 && !v.answers) {  // a Core died: was there one, awake all the time, that heard the best Mini too?
                const Claim* b = nullptr;
                for (auto& c : v.cl)
                    if (!b || beats(c, *b)) b = &c;
                if (b)
                    for (int c = 0; c < nc; c++)
                        if (hears[b->node - 100][c] && t - restarted[c] > 8000 && (int32_t)(v.at - down[c]) > 0 && c != b->via) {
                            bool others = true;
                            for (int o = 0; o < nc; o++)
                                if (o != b->via) others &= t - restarted[o] > 8000 && (int32_t)(v.at - down[o]) > 0;
                            if (others) return "the Core died, another one had heard it all, and nobody answered";
                        }
            }
            if (mood == 1 && !slow && !v.answers)
                for (int c = 0; c < nc; c++)
                    if (t - restarted[c] > 8000 && (int32_t)(v.at - down[c]) > 0)
                        for (auto& cl : v.cl)
                            if (hears[cl.node - 100][c])
                                return "a Core was awake all the time and had heard a Mini, and nobody answered";
            if (v.answers && !v.sets && !slow && v.core >= 0 && t - restarted[v.core] > 8000 &&
                (int32_t)(v.at - down[v.core]) > 0 && (int32_t)(down[thingCore] - v.at) < 1500 &&
                (int32_t)(splitTill - v.at) < 1500)
                return "the thing was there again in time, and it was not told";
            if (mood == 1 && !v.sets) {  // ... and carried out, also when it died with the request in its hands
                const Claim* b = nullptr;
                for (auto& c : v.cl)
                    if (!b || beats(c, *b)) b = &c;
                if (b && b->via != thingCore) {
                    bool others = true, heir = false;
                    for (int o = 0; o < nc; o++)
                        if (o != b->via) {
                            others &= t - restarted[o] > 8000 && (int32_t)(v.at - down[o]) > 0;
                            heir |= hears[b->node - 100][o];
                        }
                    if (others && heir) return "the Core died with the request in its hands, and it was never carried out";
                }
            }
            if (v.reach && !v.answers && mood != 1 && mood != 2) return "somebody spoke, a Core heard it, and nobody answered";
        }
        if (!v.live && p(.0006) &&
            k < 34000) {  // somebody speaks: every Mini that hears it says so through its best Core that is up; others listen in
            v = Voice();
            slow = false;
            std::fill(by.begin(), by.end(), 0);
            v.live = true;
            v.at = t;
            v.what = 1 + r(1000000);
            S.voices++;
            id++;
            for (int m = 0; m < nm; m++)
                if (p(.6)) {
                    std::vector<int> can;
                    for (int c = 0; c < nc; c++)
                        if (hears[m][c] && up(c, t)) can.push_back(c);
                    if (can.empty()) continue;
                    Claim c;
                    c.node = 100 + m;
                    c.id = id;
                    c.clear = 3 + r(30);
                    c.via = can[r(can.size())];
                    c.viaStart = born[c.via];
                    v.cl.push_back(c);
                    v.reach = true;
                    v.bestClear = std::max(v.bestClear, (int)c.clear);
                    const uint32_t search = p(.02) ? 310 + r(300) : 0;
                    if (search) slow = true;
                    for (int k2 : can) q.push({t + search + r(90), k2, 0, c, 0});
                }  // some have to look for their Core first
        }
        while (!q.empty() && (int32_t)(t - q.top().at) >= 0) {
            const M e = q.top();
            q.pop();
            if (!up(e.to, t)) continue;
            if (e.kind == 0) {
                if (D[e.to].claim(e.c, t)) all(e.to, 0, e.c, 0, t);
            }
            if (e.kind == 4) {
                D[e.to].done(e.c);
                knows[e.to] = who(e.c);
            }
            if (e.kind == 2) {
                seen[e.to][e.c.node] = t;
                seenBorn[e.to][e.c.node] = e.what;
            }
            if (e.kind == 3 && v.live) {
                if (thing.again(e.what, e.c.node, e.c.id, t))
                    S.merged++;
                else
                    v.sets++;
                D[thingCore].done(e.c);
                knows[thingCore] = who(e.c);
                all(thingCore, 4, e.c, 0, t);
            }
        }
        for (int c = 0; c < nc; c++)
            if (up(c, t)) {
                Claim w;
                const auto d = D[c].tick(
                    t, [&](uint16_t node) { return node >= 100 && hears[node - 100][c]; },
                    [&](int o, uint32_t st) { return o == c || (t - seen[c][o] < 350 && (!st || seenBorn[c][o] == st)); }, w);
                if (d == Decider::SAY_AGAIN) {
                    if (v.live && w.id == id && net(c, thingCore, t) && up(thingCore, t))
                        q.push({t + 5 + r(40), thingCore, 3, w, v.what});
                } else if (d != Decider::NOTHING) {
                    if (d == Decider::TAKE_OVER) {
                        S.heirs++;
                        if (knows[c] == who(w)) return "took over what it knew was done";
                    }
                    if (w.id == id && ++by[c] > 1 && restarted[c] - v.at > 100000) return "one Core answered one voice twice";
                    if (v.live && w.id == id) {
                        v.answers++;
                        v.core = c;
                        v.wonClear = w.clear;
                        S.ms.push_back(t - v.at);
                        if (net(c, thingCore, t) && up(thingCore, t)) q.push({t + 300 + r(200), thingCore, 3, w, v.what});
                    }
                }
            }
    }
    return "";
}
int main(int c, char** a) {
    const int n = c > 1 ? atoi(a[1]) : 3000;
    for (int i = 1; i <= n; i++) {
        std::string e = house(i);
        if (!e.empty()) {
            printf("BROKEN in house %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    std::sort(S.ms.begin(), S.ms.end());
    printf("%d houses, %ld voices: %ld answered once, %ld twice (split home; %ld times the thing took it as one), %ld by nobody "
           "(a Core died or the home was split), %ld out of everybody's reach; %ld times an heir took over; %ld times the "
           "network broke; answer after %d ms, 99 %% %d\n",
           n, S.voices, S.one, S.two, S.merged, S.none, S.unheard, S.heirs, S.flicker, S.ms[S.ms.size() / 2],
           S.ms[S.ms.size() * 99 / 100]);
}
