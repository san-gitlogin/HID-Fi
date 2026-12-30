// A simulated home for link.h: nodes, Cores on several channels, a home network that splits, restarts, loss, an attacker who
// records everything. Promises checked at every step. ./sim [homes] -> exit 1 and the seed when one is broken.
#include "link.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <queue>
#include <random>
#include <string>
#include <vector>
using namespace hm;
struct Ev {
    uint32_t at;
    int core;
    bool toNode;
    int node;
    Frame f;
    bool operator<(const Ev& o) const { return (int32_t)(at - o.at) > 0; }
};
struct Stats {
    long press = 0, ok = 0, unknown = 0, notsent = 0, acts = 0, forged = 0, replays = 0, again = 0, nodeStarts = 0;
    std::vector<int> ms;
} S;
static std::string home(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    const int nc = 1 + r(6), nn = 1 + r(10);
    std::vector<Target> T(nc);
    std::vector<Sender> N(nn);
    std::vector<std::vector<double>> loss(nn, std::vector<double>(nc));
    std::vector<uint32_t> downTill(nc, 0);
    std::vector<int> part(nc, 0);
    uint32_t splitTill = 0;
    for (int n = 0; n < nn; n++) {
        N[n].id = n;
        N[n].start = 1 + r(5);
        N[n].key = g() | 1;
        for (int c = 0; c < nc; c++) {
            T[c].key[n] = N[n].key;
            loss[n][c] = p(.4) ? 1 : p(.5) ? .05 : .4;
        }
    }
    std::priority_queue<Ev> q;
    std::vector<Frame> air;
    struct Want {
        int core;
        uint32_t body, at;
        long press;
        bool twice;
    };
    std::map<long, int> did;
    std::map<long, uint64_t> where;
    std::vector<uint32_t> pressAt(nn, 0);
    std::vector<bool> twice(nn, false);
    std::map<std::pair<int, uint64_t>, Want> want;
    std::map<std::pair<int, uint64_t>, uint64_t> said;
    std::vector<long> pressNo(nn, -1);
    long presses = 0;
    auto wants = [&](int n, uint32_t) {
        const Sender& s = N[n];
        want[{n, (uint64_t)s.out.start << 32 | s.out.num}] = {s.out.core, s.out.body, pressAt[n], pressNo[n], twice[n]};
    };
    auto id64 = [](uint32_t st, uint32_t num) { return (uint64_t)st << 32 | num; };
    std::vector<bool> told(nn, true);
    auto up = [&](int c, uint32_t t) { return (int32_t)(t - downTill[c]) >= 0; };
    auto joined = [&](int a, int b, uint32_t t) { return a == b || (int32_t)(t - splitTill) >= 0 || part[a] == part[b]; };
    auto toHome = [&](const Frame& f, int c, uint32_t t) {
        if (f.core < nc && joined(c, f.core, t) && up(c, t)) q.push({t + (c == f.core ? 0 : 1 + r(8)), f.core, false, f.node, f});
    };
    const bool calm = p(.3);                              // nothing restarts, nothing splits: then every command arrives
    const uint32_t t0 = p(.3) ? 0xFFFFF000u : r(100000);  // some homes live across the wrap of the clock
    for (int c = 0; c < nc; c++) T[c].start(c, 1 + (g() >> 1), t0);
    std::vector<uint32_t> restarted(nc, t0 - 100000);
    uint32_t split = t0 - 100000;
    std::fill(downTill.begin(), downTill.end(), t0);
    splitTill = t0;
    for (uint32_t k = 0; k < 20000; k++) {
        const uint32_t t = t0 + k;
        if (!calm && p(.0002)) {
            int c = r(nc);
            downTill[c] = t + 300 + r(3000);
            T[c].start(c, 1 + (g() >> 1), downTill[c]);
            restarted[c] = t;
        }
        if (!calm && p(.0001)) {
            split = t;
            splitTill = t + r(4000);
            for (auto& x : part) x = r(2);
        }
        if (p(.0004)) {  // a node loses its power, also in the middle of a command; what it asked for is then nobody's to tell
            const int n = r(nn);
            Sender x;
            x.id = n;
            x.key = N[n].key;
            x.start = N[n].start + 1;
            N[n] = x;
            told[n] = true;
            S.nodeStarts++;
        }
        for (int n = 0; n < nn; n++) {
            Sender& s = N[n];
            if (s.r != WAITING && p(.003)) {
                twice[n] = p(.5);
                s.press(r(nc), (uint32_t)g(), t, twice[n]);
                pressAt[n] = t;
                told[n] = false;
                S.press++;
                pressNo[n] = presses++;
            }
            if (s.r == WAITING) wants(n, t);
            Frame f;
            if (s.send(t, f)) {
                wants(n, t);
                if (!said.emplace(std::make_pair(n, id64(f.start, f.num)), f.tag).second &&
                    said[{n, id64(f.start, f.num)}] != f.tag)
                    return "one number for two contents";
                air.push_back(f);
                for (int c = 0; c < nc; c++)
                    if (!p(loss[n][c])) toHome(f, c, t + 1);
            }
            if (s.r != WAITING && !told[n]) {
                told[n] = true;
                int d = did.count(pressNo[n]) ? did[pressNo[n]] : 0;
                if (s.r == OK) {
                    S.ok++;
                    S.ms.push_back(t - pressAt[n]);
                    if (d == 2 && twice[n])
                        S.again++;
                    else if (d != 1)
                        return "told done, but done " + std::to_string(d) + " times";
                }
                bool heard = false;
                for (int c = 0; c < nc; c++) heard |= loss[n][c] < .5;
                if (calm && heard && s.r != OK) return "calm home, a way there, and still not done";
                if (t - pressAt[n] > GIVE_UP_MS + 50) return "kept the person waiting longer than promised";
                const uint32_t asked = t - s.since + 4100;  // a restart or a split that reaches into this command
                if (heard && s.r != OK && t - restarted[s.out.core] > asked && t - split > asked) {
                    bool way = false;
                    for (int c = 0; c < nc; c++) way |= loss[n][c] < .5 && t - restarted[c] > asked;
                    if (way) return "nothing restarted, a way there, and still not done";
                }
                if (s.r == UNKNOWN) S.unknown++;
                if (s.r == NOT_SENT) {
                    S.notsent++;
                    if (d) return "told not sent, but it was done";
                }
            }
        }
        if (!air.empty() && p(.01)) {
            S.replays++;
            toHome(air[r(air.size())], r(nc), t);
        }  // recorded, played near any Core
        if (!air.empty() && p(.01)) {
            S.replays++;
            const Frame f = air[r(air.size())];
            q.push({t, 0, true, f.node, f});
        }  // old answers to the nodes
        if (!air.empty() && p(.01)) {
            const Frame f = air[r(air.size())];
            q.push({t, (int)r(nc), false, f.node, f});
        }  // a Core gets what is for another
        if (p(.01)) {
            S.forged++;
            const int fn = r(nn);
            Frame f{CMD, (uint8_t)r(nc), (uint16_t)fn, N[fn].start + r(2), T[r(nc)].session, 1 + r(1000), (uint32_t)g(), g()};
            toHome(f, r(nc), t);
        }
        if (!air.empty() && p(.005)) {
            Frame f = air[r(air.size())];
            f.body ^= 1u << r(32);
            if (p(.5)) f.core = r(nc);
            toHome(f, r(nc), t);
        }  // changed on the way
        while (!q.empty() && (int32_t)(t - q.top().at) >= 0) {
            Ev e = q.top();
            q.pop();
            if (e.toNode) {
                N[e.node].take(e.f, t);
                continue;
            }
            if (!up(e.core, t)) continue;
            Target& c = T[e.core];
            Frame a;
            bool act = false, answer = false;
            if (e.f.type == HELLO) {
                if (good(c.key[e.f.node], e.f) && e.f.core == c.id) {
                    a = c.here(e.f, t);
                    answer = true;
                }
            } else
                answer = c.take(e.f, t, act, a);
            if (act) {
                S.acts++;
                auto w = want.find({e.f.node, id64(e.f.start, e.f.num)});
                if (w == want.end()) return "did something nobody asked for";
                if (w->second.core != e.core) return "done on the wrong computer";
                if (w->second.body != e.f.body) return "did something else than asked";
                const int times = ++did[w->second.press];
                if (times > (w->second.twice ? 2 : 1)) return "done too often";
                if (times == 2 && where[w->second.press] == c.session) return "done twice without a restart";
                where[w->second.press] = c.session;
                if (!calm && w->second.twice && p(.05)) {
                    const uint32_t back = t + 1 + r(400);
                    downTill[e.core] = back;
                    c.start(e.core, 1 + (g() >> 1), back);
                    restarted[e.core] = t;
                    continue;
                }  // what it switched on makes its own board restart, before it could answer
                if (t - w->second.at > FRESH_MS + 100) return "done long after the person had given up";
            }
            if (answer && e.f.core != c.id) return "answered for another Core";
            if (answer)
                for (int b = 0; b < nc; b++)
                    if (joined(e.core, b, t) && up(b, t) && !p(loss[e.f.node][b]))
                        q.push({t + 1 + (b == e.core ? 0 : 1 + r(8)), b, true, e.f.node, a});
            if (answer) air.push_back(a);
        }
    }
    return "";
}
// A node whose clock runs wrong (ahead by far), and a recording of a press that never arrived: late is late. And the node is
// right again after one answer.
static const char* clocks() {
    Target T;
    Sender N;
    T.key[1] = N.key = 77;
    T.start(2, 5, 1000);
    N.id = 1;
    N.start = 1;
    Frame f, a;
    bool act;
    uint32_t t = 5000;
    auto run = [&] {
        for (int k = 0; k < 200 && N.r == WAITING; k++, t += 5)
            if (N.send(t, f)) {
                if (f.type == HELLO)
                    N.take(T.here(f, t), t);
                else if (T.take(f, t, act, a))
                    N.take(a, t);
            }
        return N.r == OK;
    };
    N.press(2, 1, t);
    if (!run()) return "the first press";
    N.press(2, 1, t);
    N.send(t, f);
    f.when += 600000 >> 4;
    f.num += 20;
    f.tag = sign(77, f);
    if (T.take(f, t, act, a) && act) return "a command from the future";
    N.r = NONE;
    // A day of silence, the node's clock 100 ppm fast; the next press is jammed and recorded, and played whenever the attacker
    // likes.
    t += 86400000;
    const uint32_t fast = 8640;
    std::vector<Frame> rec;
    N.press(2, 1, t + fast);
    for (int k = 0; k < 2600; k++)
        if (N.send(t + fast + k, f)) rec.push_back(f);
    if (N.r == OK) return "nobody heard it, and it says done";
    for (uint32_t late = FRESH_MS + 100; late < 60000; late += 50)
        for (auto& x : rec)
            if (x.type == CMD && T.take(x, t + late, act, a) && act) return "a node's fast clock opened the door to a recording";
    t += 60000;
    N.timeAt[2] = t;
    N.time[2] -= 100000;
    N.press(2, 1, t);
    if (!run()) return "a node with a wrong clock did not find back";
    t += 3600000u * 24 * 13;
    T.awake(t);
    t += 3600000u * 24 * 13;
    T.awake(t);
    t += 3600000u * 24 * 24;
    T.awake(t);
    N.press(2, 1, t);
    if (!run()) return "after fifty days";
    if (T.awake32(t) != 0xFFFFFFFFu) return "awake for fifty days, and it says less";
    // Done, but every answer is lost, and the node's clock is a second behind: its repeats look too late one day. Done already is
    // said again, not done again.
    N.press(2, 1, t);
    if (!run()) return "before the slow clock";
    N.time[2] -= 1000 >> 4;
    int acts = 0;
    N.press(2, 1, t);
    for (int k = 0; k < 2500 && N.r == WAITING; k++, t++)
        if (N.send(t, f) && T.take(f, t, act, a)) {
            acts += act;
            if (k > 2200) N.take(a, t);
        }
    if (acts != 1 || N.r != OK) return "a slow clock, answers lost: not done exactly once";
    // The target restarts late in a press, the renewed order is jammed and recorded: it counts from the press, not from the
    // repeat.
    for (int restart : {0, 1}) {
        N.press(2, 1, t, true);
        const uint32_t at = t;
        rec.clear();
        if (restart) T.start(2, 6, t + 2000);
        for (int k = 0; k < 2500; k++)
            if (N.send(at + k, f)) {
                if (k >= 2100 && k < 2145 && T.take(f, at + k, act, a) && !act)
                    N.take(a, at + k);
                else if (k >= 2145)
                    rec.push_back(f);
            }
        t = at + FRESH_MS + 100;
        for (; t < at + 20000; t += 20)
            for (auto& x : rec)
                if (T.take(x, t, act, a) && act) return "the last repeat, recorded, opened the door later than the press allows";
    }
    return nullptr;
}
// The time in a command is that of the press, also when it had to be said anew: the way to the Core is asked for a second later,
// somebody holds that command back, and plays it when the person has long given up. Among random homes this was met once in a
// thousand (2026-12-30: found by one compiler's order of things, not by another's).
static std::string heldBack() {
    for (uint32_t t0 : {1000u, 777777u, 0xFFFFF800u})
        for (uint32_t late : {200u, 700u, 1100u}) {
            const uint64_t key = 0x1234567890ABCDEFull;
            Target c;
            Sender s;
            c.start(2, 99, t0 - 60000);
            c.pair(5, key);
            s.id = 5;
            s.key = key;
            s.start = 1;
            s.press(2, 7, t0);
            Frame ask, f, a;
            if (!s.send(t0, ask) || ask.type != HELLO) return "it did not ask for the way first";
            s.take(c.here(ask, t0 + late), t0 + late);
            if (!s.send(t0 + late, f) || f.type != CMD) return "the way was told, and it said nothing";
            bool act = false;
            Target now = c;
            now.take(f, t0 + late + 5, act, a);
            if (!act) return "said anew in time, and refused";
            act = false;
            c.take(f, t0 + FRESH_MS + 150, act, a);
            if (act) return "held back and played after the person had given up, and it was done";
        }
    return "";
}

int main(int c, char** v) {
    if (const std::string e = heldBack(); !e.empty()) {
        printf("BROKEN: %s\n", e.c_str());
        return 1;
    }
    if (const char* e = clocks()) {
        printf("BROKEN: %s\n", e);
        return 1;
    }
    const int homes = c > 1 ? atoi(v[1]) : 300;
    for (int i = 1; i <= homes; i++) {
        std::string e = home(i);
        if (!e.empty()) {
            printf("BROKEN in home %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    std::sort(S.ms.begin(), S.ms.end());
    auto P = [&](double x) { return S.ms.empty() ? 0 : S.ms[(size_t)(x * (S.ms.size() - 1))]; };
    printf(
        "%d homes, %ld presses: %ld done (%d ms middle, %d ms 95%%, %d ms 99%%), %ld told not known, %ld not sent; %ld carried "
        "out, %ld of them a second time after a restart; %ld replays, %ld forged: none worked; %ld times a node was restarted\n",
        homes, S.press, S.ok, P(.5), P(.95), P(.99), S.unknown, S.notsent, S.acts, S.again, S.replays, S.forged, S.nodeStarts);
}
