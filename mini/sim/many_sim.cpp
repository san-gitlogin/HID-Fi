// One Core orders many nodes at once; some are dead, some far away, some restart. ./many [homes]
#include "many.h"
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
    bool up;
    int n;
    Frame f;
    bool operator<(const Ev& o) const { return (int32_t)(at - o.at) > 0; }
};
static long given = 0, ok = 0;
static std::vector<uint32_t> ms;
static std::string home(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    const int nn = 1 + r(40);
    static Many<> M;
    M.begin(asCore(3), 1 + r(9));
    std::vector<Target> T(nn);
    std::vector<double> loss(nn);
    std::vector<std::vector<int32_t>> is(nn, std::vector<int32_t>(2, -1));
    std::vector<std::vector<int32_t>> want(nn, std::vector<int32_t>(2, -1));
    std::vector<bool> restarted(nn, false), notSure(nn, false);
    const bool half = p(.2);
    int hidden = 0;
    const uint32_t t0 = p(.3) ? 0xFFFFF000u : r(100000);
    for (int i = 0; i < nn; i++) {
        T[i].start(atNode(i), g() | 1, t0);
        T[i].key[asCore(3)] = 1;
        loss[i] = p(half ? .5 : .15) ? 1 : p(.3) ? .4 : .02;
    }
    std::priority_queue<Ev> q;
    std::map<uint32_t, uint32_t> open;
    std::map<uint32_t, uint64_t> said;
    std::string bad;
    const uint32_t burst = t0 + 50;
    uint32_t now_ = t0;
    for (int i = 0; i < nn; i++)
        if (loss[i] == 1) {
            if (hidden < 4 && p(.2))
                hidden++;
            else
                M.late |= 1ull << i;
        }  // most of the dead ones are known to be dead
    auto told = [&](const Many<>::Order& o, Result res, uint32_t what) {
        if (!open.count(o.id)) bad = "an answer nobody waited for";
        if (res == OK) ms.push_back(now_ - open[o.id]);
        open.erase(o.id);
        if (res == OK) {
            ok++;
            if (what != DID) bad = "refused";
        } else
            notSure[o.to - CORES] = true;
    };
    for (uint32_t k = 0; k < 40000 && bad.empty(); k++) {
        const uint32_t t = now_ = t0 + k;
        auto give = [&](int i, int no, int v) {
            uint32_t b = 0, rep = 0;
            order(no, v, 0, b);
            const uint32_t id = M.give(atNode(i), b, true, rep);
            if (rep) {
                if (!open.count(rep)) bad = "replaced what was not there";
                open.erase(rep);
            }
            if (id) {
                open[id] = t;
                given++;
                want[i][no] = v;
            }
        };
        if (t == burst)
            for (int i = 0; i < nn; i++) give(i, 0, 1);
        if (k > 60 && k < 20000 && p(.004)) give(r(nn), r(2), r(100));
        if (k < 20000 && p(.0002)) {
            const int i = r(nn);
            T[i].start(atNode(i), g() | 1, t);
            is[i] = {-1, -1};
            restarted[i] = true;
        }
        M.tick(
            t,
            [&](const Frame& f, uint8_t to) {
                if (f.type == CMD || f.type == HELLO) {
                    auto s = said.emplace(f.num, f.tag);
                    if (!s.second && s.first->second != f.tag) bad = "one number for two contents";
                }
                if (!p(loss[to - CORES])) q.push({t + 1 + r(3), true, to - CORES, f});
            },
            told);
        while (!q.empty() && (int32_t)(t - q.top().at) >= 0) {
            Ev e = q.top();
            q.pop();
            if (e.up) {
                Frame a;
                bool act = false;
                if (e.f.type == HELLO)
                    a = T[e.n].here(e.f, t);
                else if (!T[e.n].take(e.f, t, act, a))
                    continue;
                if (act) {
                    is[e.n][e.f.body >> 28] = (int32_t)(e.f.body << 8) >> 8;
                }
                if (!p(loss[e.n])) q.push({t + 1, false, e.n, a});
            } else
                M.take(e.f, t, told);
        }
        if (k == 1500 && nn > 10)
            for (int i = 0; i < nn; i++)
                if (loss[i] < .1 && is[i][0] < 0 && !restarted[i]) return "one dead thing made the others wait";
        for (auto& o : open)
            if (t - o.second > 30000) return "an order without an answer";
    }
    if (!bad.empty()) return bad;
    if (!M.idle()) return "never idle";
    for (int i = 0; i < nn; i++)
        for (int j = 0; j < 2; j++)
            if (!restarted[i] && !notSure[i] && want[i][j] >= 0 && is[i][j] != want[i][j]) return "not what was ordered last";
    return "";
}
int main(int c, char** v) {
    const int H = c > 1 ? atoi(v[1]) : 300;
    for (int i = 1; i <= H; i++) {
        const std::string e = home(i);
        if (!e.empty()) {
            printf("BROKEN in home %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    std::sort(ms.begin(), ms.end());
    printf("%d homes, up to 40 things each: %ld orders, %ld done (%u ms middle, %u ms 95 %%), every one answered\n", H, given, ok,
           ms[ms.size() / 2], ms[ms.size() * 95 / 100]);
}
