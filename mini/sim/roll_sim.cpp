// Homes with nodes, Cores, a home network that splits, restarts, loss, a listener who plays old messages. Every Core's picture of
// the home is held against the truth, once a second. ./roll [homes]
#include "roll.h"
#include <cstdio>
#include <cstdlib>
#include <queue>
#include <random>
#include <string>
#include <vector>
using namespace hm;
struct Ev {
    uint32_t at;
    uint8_t kind;
    int to, from;
    Frame f;
    Heard h;
    bool operator<(const Ev& o) const { return (int32_t)(at - o.at) > 0; }
};  // kind 0: node to Core, 1: Core to node, 2: Core to Core
struct Node {
    Sender s;
    Teller t;
    int core = 0;
    bool on = true;
    uint32_t offAt = 0, onAt = 0, wake = 0;
    int32_t truth[4] = {};
    uint32_t changed[4] = {}, tries = 0;
    std::vector<int32_t> was[4];
};
static long said = 0, news = 0, shown = 0;
static std::string home(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    const int nc = 1 + r(4), nn = 1 + r(10);
    std::vector<Target> T(nc);
    static std::vector<Roll> R;
    R.assign(nc, Roll());
    std::vector<Node> N(nn);
    std::vector<uint32_t> up(nc), down(nc, 0);
    std::priority_queue<Ev> q;
    std::vector<Ev> tape;
    std::vector<std::vector<std::vector<size_t>>> last(nc, std::vector<std::vector<size_t>>(nn, std::vector<size_t>(4, 0)));
    const uint32_t t0 = p(.3) ? 0xFFFF0000u : r(1000000), END = 300000;
    const double loss = p(.5) ? .02 : .3;
    uint32_t split = t0, trouble = t0, deaf = 0;
    int deafCore = -1;
    auto running = [&](int c, uint32_t t) { return (int32_t)(t - down[c]) >= 0; };
    const uint32_t noCore = p(.1) ? 60000 + r(60000) : 0, storm = p(.2) ? 60000 + r(100000) : 0, dead = p(.15) ? 90000 : 0;
    long alone = 0;
    for (int c = 0; c < nc; c++) {
        T[c].start(c, g() | 1, t0);
        R[c].start(t0);
        up[c] = down[c] = t0;
    }
    for (int n = 0; n < nn; n++) {
        N[n].s.id = n + 1;
        N[n].s.key = g() | 1;
        N[n].s.start = 1;
        N[n].t.start(n + 1, t0);
        N[n].onAt = t0;
        N[n].core = r(nc);
        for (int c = 0; c < nc; c++) {
            T[c].key[n + 1] = N[n].s.key;
            R[c].pair(n + 1, true);
        }
        for (int i = 0; i < 4; i++) {
            N[n].truth[i] = r(100);
            N[n].was[i] = {N[n].truth[i]};
            N[n].changed[i] = t0;
            N[n].t.is(i, N[n].truth[i], t0);
        }
    }
    int together = 0;
    for (uint32_t k = 0; k < END; k += 5) {
        const uint32_t t = t0 + k;
        const bool allDown = noCore && k > noCore && k < noCore + 60000;
        if (k < 200000 && p(.00012)) {
            const int c = r(nc);
            down[c] = t + 500 + r(4000);
            T[c].start(c, g() | 1, down[c]);
            R[c].start(down[c]);
            for (int n = 0; n < nn; n++) {
                R[c].pair(n + 1, true);
                for (auto& z : last[c][n]) z = 0;
            }
            up[c] = down[c];
            if ((int32_t)(down[c] - trouble) > 0) trouble = down[c];
        }
        if (k < 200000 && p(.00005)) {
            split = t + 5000 + r(80000);
            if ((int32_t)(split - trouble) > 0) trouble = split;
        }
        if (allDown) trouble = t;
        if (dead && k == dead) {
            deafCore = 0;
            deaf = t;
        }
        for (int n = 0; n < nn; n++) {
            Node& x = N[n];
            if (x.on && k < 200000 && p(.00003)) {
                x.on = false;
                x.offAt = t;
                x.wake = p(.3) ? 0 : t + 1000 + r(90000);
                if (!x.wake) x.wake = t0 + END + 1;
            }
            if ((!x.on && (int32_t)(t - x.wake) >= 0) || (storm && k == storm - storm % 5)) {
                const auto key = x.s.key;
                const uint32_t st = x.s.start + 1;
                x.s = Sender();
                x.s.id = n + 1;
                x.s.key = key;
                x.s.start = st;
                x.t.start(n + 1, t);
                x.on = true;
                x.onAt = t;
                for (int i = 0; i < 4; i++) {
                    x.t.is(i, x.truth[i], t);
                    x.changed[i] = t;
                }
            }
            if (!x.on) continue;
            if (k < 230000 && p(.0004)) {
                const int i = r(4);
                int32_t v = r(100);
                if (v != x.truth[i]) {
                    x.truth[i] = v;
                    x.was[i].push_back(v);
                    x.changed[i] = t;
                    x.t.is(i, v, t);
                    news++;
                }
            }
            uint32_t b;
            if (x.s.r != WAITING && x.t.say(t, b)) {
                x.s.press(x.core, b, t);
                said++;
                if (allDown) alone++;
                if (storm && k - storm + storm % 5 < 5) together++;
            }
            const bool was = x.s.r == WAITING;
            Frame f;
            if (x.s.send(t, f)) {
                Ev e{t + 1, 0, x.core, n, f, {}};
                if (tape.size() < 4000) tape.push_back(e);
                if (!p(loss)) q.push(e);
            }
            if (was && x.s.r != WAITING) {
                const bool ok = x.s.r == OK;
                x.t.result(ok, x.s.session[x.core] ^ (uint64_t)x.core << 60, t);
                if (!ok && ++x.tries >= 1) {
                    x.tries = 0;
                    x.core = r(nc);
                }
            }
        }
        if (!tape.empty() && p(.01)) {
            Ev e = tape[r(tape.size())];
            e.at = t + 1;
            q.push(e);
        }  // played again, any time later
        if (!tape.empty() && p(.02)) {
            Ev e = tape.back();
            e.at = t + r(2900);
            q.push(e);
        }  // held back and played while it is still fresh
        while (!q.empty() && (int32_t)(t - q.top().at) >= 0) {
            Ev e = q.top();
            q.pop();
            if (e.kind == 0) {
                const int c = e.to;
                if (!running(c, t) || allDown || c == deafCore) continue;
                bool act = false;
                Frame a;
                if (e.f.type == HELLO) {
                    if (e.f.core != c || !good(T[c].key[e.f.node], e.f)) continue;
                    a = T[c].here(e.f, t);
                } else if (!T[c].take(e.f, t, act, a))
                    continue;
                if (act) {
                    Heard h{e.f.node, e.f.start, e.f.num, e.f.body, 0};
                    if (R[c].heard(h, t, true))
                        for (int d = 0; d < nc; d++)
                            if (d != c && (int32_t)(t - split) >= 0) q.push({t + 2 + r(30), 2, d, c, {}, h});
                }
                if (!p(loss)) q.push({t + 1, 1, e.from, c, a, {}});
            } else if (e.kind == 1) {
                Node& x = N[e.to];
                if (!x.on) continue;
                const bool was = x.s.r == WAITING;
                x.s.take(e.f, t);
                if (was && x.s.r != WAITING) {
                    x.t.result(x.s.r == OK, x.s.session[x.core] ^ (uint64_t)x.core << 60, t);
                    x.tries = 0;
                }
            } else if (running(e.to, t))
                R[e.to].heard(e.h, t, false);
        }
        if (k % SHARE_MS == 0 && (int32_t)(t - split) >= 0 && !allDown)
            for (int c = 0; c < nc; c++)
                if (running(c, t))
                    for (int d = 0; d < nc; d++)
                        if (d != c) {
                            uint32_t i = 0;
                            Heard h;
                            while (R[c].share(i, t, h)) {
                                h.age += 0;
                                q.push({t + 1 + r(20), 2, d, c, {}, h});
                            }
                        }
        if (k % 1000 == 0)
            for (int c = 0; c < nc; c++) {
                if (!running(c, t) || allDown) continue;
                const bool calm = (int32_t)(t - trouble) > (int32_t)(2 * GONE_MS) - 40000 && deafCore < 0;
                for (int n = 0; n < nn; n++) {
                    const Node& x = N[n];
                    const Seen s = R[c].seen(n + 1, t);
                    shown++;
                    if (s == AWAY && t - up[c] < GONE_MS && !R[c].n[n + 1].ever)
                        return "gone, says a Core that has only just started";
                    if (!x.on && t - x.offAt > GONE_MS + 4000 && t - up[c] > GONE_MS && s != AWAY)
                        return "off for long, and a Core shows it as there";
                    if (x.on && calm && t - x.onAt > 40000 && s != THERE) return "there, and a Core says " + std::to_string(s);
                    if (x.on && nc == 1 && loss < .1 && !storm && !R[c].n[n + 1].t[ALIVE].have) {
                        uint32_t lately = t0;
                        int known = 0;
                        for (int i = 0; i < 4; i++) {
                            const auto& z = R[c].n[n + 1].t[i];
                            known += z.have;
                            if (z.have && (int32_t)(z.at - lately) > 0) lately = z.at;
                        }
                        if (known == 4 && t - lately > 6000) return "its things are known, and not which version it has";
                    }
                    for (int i = 0; i < 4; i++) {
                        int32_t v;
                        if (!R[c].value(n + 1, i, v)) {
                            if (x.on && calm && t - x.onAt > 40000) return "a thing nobody has told of";
                            continue;
                        }
                        size_t z = last[c][n][i];
                        while (z < x.was[i].size() && x.was[i][z] != v) z++;
                        if (z == x.was[i].size()) return "an old state came back";
                        last[c][n][i] = z;
                        if (x.on && calm && t - x.changed[i] > 25000 && t - x.onAt > 40000 && v != x.truth[i])
                            return "a change was never told";
                    }
                }
                if (deafCore == c && nc == 1 && nn >= 3 && t - deaf > QUIET_MS + 2000 && !R[c].blind(t)) {
                    int had = 0;
                    for (auto& o : R[c].n) had += o.ever;
                    if (had >= 3) return "deaf, and it blames the others";
                }
            }
        if (allDown && k > noCore + 40000 && alone > nn * 12) return "no Core, and the air is full of calls";
    }
    if (storm && nn >= 6 && together > nn / 2) return "all spoke in the same moment after the power came back";
    return "";
}
int main(int c, char** v) {
    const int H = c > 1 ? atoi(v[1]) : 200;
    for (int i = 1; i <= H; i++) {
        const std::string e = home(i);
        if (!e.empty()) {
            printf("BROKEN in home %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    printf("%d homes of five minutes: %ld changes, %ld messages, %ld times a Core's picture held against the truth: right\n", H,
           news, said, shown);
}
