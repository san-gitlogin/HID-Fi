// courier.h: computers bring a program to a Core over lines that break; the Core restarts; somebody brings a wrong one.
#include "courier.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <random>
#include <string>
#include <vector>
using namespace hm;
static std::mt19937_64 g;
static uint32_t r(uint32_t n) { return g() % n; }
static bool p(double x) { return (g() >> 11) * 0x1p-53 < x; }
struct Prog {
    std::vector<uint8_t> b, sheet;
};
static Prog make(uint32_t version, uint32_t size, bool maker) {
    Prog x;
    x.b.resize(size);
    for (auto& c : x.b) c = g();
    Sheet s;
    s.chip = 1;
    s.line = 2;
    s.version = version;
    s.size = size;
    std::vector<uint8_t> t;
    for (int k = 0; k < s.sectors(); k++) {
        uint8_t h[32];
        sha(x.b.data() + k * SECTOR, s.len(k), h);
        t.insert(t.end(), h, h + HASH);
    }
    sha(t.data(), t.size(), s.table);
    x.sheet.resize(SHEET + SIG);
    s.put(x.sheet.data());
    x.sheet[SHEET] = maker ? 0x77 : 0x11;
    return x;
}
static bool proven(const uint8_t*, const uint8_t* sig) { return sig[0] == 0x77; }
static long arrived = 0, cuts = 0, restarts = 0, wrong_ = 0;
static std::string home(int no) {
    g.seed(no);
    const uint32_t size = 1 + r(120000);
    Prog good = make(5, size, true), older = make(4, 1 + r(60000), true), thief = make(9, 1 + r(60000), false),
         torn = make(5, size, true);
    torn.sheet = good.sheet;
    if (size > 1)
        torn.b[r(size)] ^= 1;
    else
        torn.b[0] ^= 1;
    static Taker T;
    new (&T) Taker();
    static std::vector<uint8_t> mem;
    auto get = [](uint32_t n) {
        mem.assign(n, 0);
        return mem.data();
    };
    struct Computer {
        Giver G;
        Prog* p;
        std::deque<std::pair<uint32_t, std::vector<uint8_t>>> up, down;
        bool on = true;
        uint32_t back = 0;
    };
    const bool lonely = no % 10 == 0;
    std::vector<Computer> C(lonely ? 1 : 1 + r(3));
    C[0].p = lonely ? &torn : &good;
    for (size_t i = 1; i < C.size(); i++) C[i].p = p(.4) ? &good : p(.5) ? &older : p(.6) ? &thief : &torn;
    bool tornHere = false;
    const bool tornAlways = no % 3;
    (void)tornAlways;
    for (auto& c : C) {
        c.G.begin(c.p->sheet.data(), c.p->b.data());
        tornHere |= c.p == &torn;
    }
    const uint32_t t0 = p(.2) ? 0xFFFFF000u : r(100000), rate = 1 + r(4);
    uint32_t busiest = 0, stands = t0, lastGot = 0;
    bool cut = p(.5), dies = p(.3);
    const double lost = p(.4) ? .02 : 0;
    int begins = 0;
    for (uint32_t t = t0; t - t0 < 240000; t++) {
        if (cut && p(.0002)) {
            auto& c = C[r(C.size())];
            if (c.on) {
                c.on = false;
                c.back = t + r(4000);
                c.up.clear();
                c.down.clear();
                cuts++;
            }
        }
        if (t - t0 == 20000 && !tornAlways)
            for (auto& c : C)
                if (c.p == &torn) c.on = false, c.back = t + 1000000;  // the damaged one is switched off
        if (dies && p(.00005)) {
            restarts++;
            dies = false;
            new (&T) Taker();
            for (auto& c : C) {
                c.up.clear();
                c.down.clear();
                c.on = false;
                c.back = t + 500;
            }
        }
        for (auto& c : C) {
            if (!c.on) {
                if ((int32_t)(t - c.back) >= 0) {
                    c.on = true;
                    c.G.begin(c.p->sheet.data(), c.p->b.data());
                }
                continue;
            }
            uint8_t m[800];
            while (size_t n = c.G.next(t, m)) {
                if (n > 704) return "longer than a message can be";
                c.up.push_back({t + rate * (1 + c.up.size()), std::vector<uint8_t>(m, m + n)});
                if (c.up.size() > 4000) return "everything at once";
            }
            busiest = std::max<uint32_t>(busiest, c.up.size());
            while (!c.up.empty() && (int32_t)(t - c.up.front().first) >= 0) {
                auto x = c.up.front().second;
                c.up.pop_front();
                if (p(lost)) continue;
                if (x[0] == 'U') {
                    const Sheet before = T.s;
                    const bool was = T.state != C_NONE, same = was && T.state != C_BAD && !memcmp(T.sheet, x.data() + 1, SHEET);
                    if (T.offer(x.data() + 1, proven, get)) {
                        begins++;
                        if (same) return "the same once more is a new beginning";
                        if (x[1 + SHEET] != 0x77) return "a sheet that is not from the maker is taken";
                        if (was && T.s.version < before.version) return "an older one takes the place of a newer one";
                    }
                } else if (T.part(Open::r32(x.data() + 1), x.data() + 5, x.size() - 5)) {
                    const Prog& o = T.s.version == 5 ? good : older;
                    if (mem != o.b) return "said to be whole, and it is another program";
                    arrived++;
                }
            }
            while (!c.down.empty() && (int32_t)(t - c.down.front().first) >= 0) {
                auto x = c.down.front().second;
                c.down.pop_front();
                c.G.heard(x.data(), x.size(), t);
            }
        }
        if (T.state == C_BAD) wrong_++;
        if (T.say || t % 1000 == 0) {
            T.say = false;
            uint8_t m[400];
            const size_t n = T.tell(nullptr, m);
            for (auto& c : C)
                if (c.on) c.down.push_back({t + rate, std::vector<uint8_t>(m, m + n)});
        }
        if (lonely && T.state == C_WHOLE) return "a damaged program is whole";
        if (lonely && t - t0 > 60000) return "";
        if (T.state == C_WHOLE && T.s.version == 5 && !cut && !dies && t - t0 > 5000) {
            if (busiest > WINDOW / PART + 2) return "more on its way than was agreed";
            if (begins > 3 + (int)C.size() && !tornHere) return "it begins again and again";
            return "";
        }
        if (T.got != lastGot) {
            lastGot = T.got;
            stands = t;
        }
        if (T.state == C_WHOLE && T.s.version == 5 && t - stands > 3000) return "";
        if (T.state != C_WHOLE && t - stands > 140000) return lonely || tornAlways ? "" : "it stands still";
    }
    return tornHere ? "" : "it never arrived";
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
    printf("a program to the Core: %d homes, %ld arrived whole, %ld lines cut, %ld restarts, %ld ms with a wrong one on the Core "
           "and never used\n",
           H, arrived, cuts, restarts, wrong_);
}
