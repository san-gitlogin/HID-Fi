// Cores in one WiFi with somebody who records, holds back and sends again whatever he hears, and has no key. ./peers [homes]
#include "peers.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <queue>
#include <random>
#include <set>
#include <string>
#include <vector>
using namespace hm;
struct Ev {
    uint32_t at;
    int to;
    std::vector<uint8_t> w;
    bool operator<(const Ev& o) const { return (int32_t)(at - o.at) > 0; }
};
static long said = 0, got = 0, tried = 0;
static std::string home(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    const int n = 2 + r(4);
    uint8_t key[32];
    for (auto& k : key) k = g();
    std::vector<Peers> C(n);
    std::vector<uint32_t> up(n), skew(n);
    std::vector<double> rate(n);
    const uint32_t t0 = p(.3) ? 0xFFFFF000u : r(100000);
    const bool attack = p(.6), copy = p(.1), days = p(.3);
    std::priority_queue<Ev> q;
    std::vector<std::vector<uint8_t>> tape;
    std::map<uint32_t, uint32_t> sentAt;
    std::vector<std::set<uint32_t>> have(n);
    uint32_t id = 0;
    long questions = 0;
    bool dbl = false;
    struct Exp {
        uint32_t id, at;
        int from;
    };
    std::vector<Exp> exp;
    std::map<std::pair<int, int>, std::pair<uint64_t, int>>
        missed;  // the first word after a start only makes the other one ask: roll.h then tells everything
    auto clock = [&](int c, uint32_t t) { return skew[c] + (uint32_t)((double)(t - t0) * rate[c]); };
    auto all = [&](int c, uint32_t t, const std::vector<uint8_t>& w) {
        if (tape.size() < 3000) tape.push_back(w);
        for (int d = 0; d < n; d++)
            if (d != c) q.push({t + 1 + r(20), d, w});
    };
    for (int c = 0; c < n; c++) {
        skew[c] = g();
        rate[c] = 1 + (p(.5) ? 1 : -1) * 50e-6;
        up[c] = t0;
        C[c].start(c, key, g(), clock(c, t0));
    }
    if (copy) {
        C[n - 1].start(0, key, g(), clock(n - 1, t0));
    }  // two Cores with the same number
    const uint32_t step = days ? 50 : 1, END = days ? 60 * 3600 * 1000 / 20 : 20000;
    uint32_t next = t0;  // some homes run for hours, so that clocks part
    for (uint32_t k = 0; k < END; k += step) {
        const uint32_t t = t0 + (days ? k * 20 : k);
        for (int c = 0; c < n; c++) {
            if (p(days ? .0002 : .0001)) {
                C[c].start(copy && c == n - 1 ? 0 : c, key, g(), clock(c, t));
                up[c] = t;
                have[c].clear();
            }
        }
        if ((int32_t)(t - next) >= 0) {
            next = t + (days ? 20000 : 100 + r(300));
            const int c = r(n);
            uint8_t w[PEER_WIRE], x[40];
            memset(x, 7, sizeof x);
            Open::w32(x, ++id);
            const size_t z = C[c].say(x, 4 + r(36), clock(c, t), w);
            if (!z) return "not sealed";
            sentAt[id] = t;
            said++;
            exp.push_back({id, t, c});
            all(c, t, {w, w + z});
        }
        if (attack && !tape.empty() && p(.05)) {
            tried++;
            auto w = tape[p(.5) ? r(tape.size()) : tape.size() - 1];
            if (p(.2)) w[r(w.size())] ^= 1 << r(8);
            q.push({t + (p(.5) ? 0 : r(9000)), (int)r(n), w});
        }
        for (const uint32_t tick = t; !q.empty() && (int32_t)(tick - q.top().at) >= 0;) {
            const Ev e = q.top();
            q.pop();
            const uint32_t t = e.at;
            if (attack && p(.03)) {
                q.push({t + 2500 + r(5000), e.to, e.w});
                continue;
            }  // held back
            uint8_t back[PEER_WIRE], x[PEER_MOST];
            size_t bn, xn;
            const auto what = C[e.to].take(e.w.data(), e.w.size(), clock(e.to, t), g(), back, bn, x, xn);
            if (bn) {
                questions++;
                std::vector<uint8_t> w(back, back + bn);
                all(e.to, t, w);
            }
            if (what == Peers::DOUBLE) {
                dbl = true;
                if (!copy) {
                    bool own = true;
                    (void)own;
                    return "a double that is none";
                }
            }
            if (what == Peers::NEWS) {
                got++;
                const uint32_t i = Open::r32(x);
                if (!sentAt.count(i)) return "nobody said that";
                if (!have[e.to].insert(i).second) return "heard twice";
                if (t - sentAt[i] > LATE_MS + 1500) return "heard " + std::to_string(t - sentAt[i]) + " ms late";
            }
        }
        while (!exp.empty() && t - exp.front().at > 3000) {
            const Exp e = exp.front();
            exp.erase(exp.begin());
            if (attack || copy) continue;
            for (int d = 0; d < n; d++) {
                if (d == e.from || (int32_t)(e.at - up[d]) < 0 || (int32_t)(e.at - up[e.from]) < 0 || have[d].count(e.id))
                    continue;
                auto& f = missed[{d, e.from}];
                const uint64_t st = (uint64_t)up[d] << 32 | up[e.from];
                if (f.first != st) f = {st, 0};
                if (++f.second > 2) return "said, and somebody did not hear it";
            }
        }
    }
    if (questions > (days ? (long)n * n * 200 + 11000l * n * 2 : 80l * n * n)) return "a storm of questions";
    if (copy && !attack && !dbl) return "two Cores with one number, and nobody says so";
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
    printf("Core to Core: %d homes, %ld messages said, %ld heard, %ld times an old, held or changed one was sent again: none "
           "counted\n",
           H, said, got, tried);
}
