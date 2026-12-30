// One voice at two Minis, or two people: made-up speech (syllables, words, pauses), rooms, distances, pieces that come late.
#include "nearby.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
using namespace hm;
static std::mt19937 g;
static float u(float a, float b) { return a + (b - a) * (g() % 100000) / 100000.f; }
// How loud somebody is, every 5 ms: syllables of 80 to 260 ms, each its own strength, sometimes a gap
static std::vector<float> person(int n) {
    std::vector<float> v(n, 0);
    for (int i = 0; i < n;) {
        const int len = (int)u(16, 52);
        const float loud = u(.15f, 1);
        for (int k = 0; k < len && i < n; k++, i++) v[i] = loud * sinf(3.1416f * (k + .5f) / len);
        i += u(0, 1) < .3f ? (int)u(8, 60) : 0;
    }
    return v;
}
struct Mini {
    Loudness l;
    std::vector<float> level;  // every 5 ms
    int from = 0;              // its call begins here
    uint32_t t0 = 0;
    int sent = 0;
};
int main(int c, char** argv) {
    const int H = c > 1 ? atoi(argv[1]) : 4000;
    int same = 0, both = 0, wrongEnd = 0, lost = 0, near_ = 0, far_ = 0, early = 0;
    for (int which = 0; which < 3;
         which++) {  // one rhythm, and the proportion of the two: 0 steady, 1 it swings, 2 only in the high sounds
        Loudness a, b;
        for (int i = 0; i < Loudness::N; i++) {
            const bool gap = i % 12 > 8, first = i / 12 % 2;
            const float r = gap ? 20 : 3000 + 900 * sinf(i * .9f);
            const float x = first ? 1 : .60f, y = first ? .60f : 1;
            a.v[i] = r * (which == 1 ? x : 1), b.v[i] = r * .6f * (which == 1 ? y : 1);
            a.high[i] = .3f * r * (which == 2 ? x : 1), b.high[i] = .2f * r * (which == 2 ? y : 1);
        }
        a.n = b.n = Loudness::N;
        a.zero = b.zero = 1000;
        if (Nearby::decide(a, b) != (which ? Nearby::BOTH : Nearby::FIRST)) {
            puts(which ? "BROKEN: two people who begin in the same instant are taken for one"
                       : "BROKEN: one steady voice is two requests");
            return 1;
        }
    }
    for (int h = 1; h <= H; h++) {
        g.seed(h);
        const bool two = h % 2, old = h % 10 == 4;  // old: the same words are said again a while later, at the other Mini
        const int n = 1000, word = 220;
        const auto p = person(n), q = h % 6 == 1 ? p : person(n);  // now and then two people say the same words
        Mini m[2];
        const float far = u(.12f, .85f), cross = u(.05f, .35f);
        const int offset = two ? (int)(u(0, 1) < .5f ? u(-110, -50) : u(50, 110)) : 0;
        for (int k = 0; k < 2; k++) {
            m[k].level.resize(n);
            float echo = 0;
            const float room = u(6, 40), tail = u(.80f, .93f);
            for (int i = 0; i < n; i++) {
                const float mine = i >= word ? p[i - word] : 0,
                            theirs = i >= word + offset && i - word - offset < n ? q[i - word - offset] : 0;
                float s = two ? (k ? theirs + cross * mine : mine + cross * theirs) : mine * (k ? far : 1);
                echo = echo * tail + s * (1 - tail) * .8f;
                m[k].level[i] = 6000 * (s + echo) + room * u(.8f, 1.2f);
            }
            m[k].from = word + (k && two ? offset : 0) + (int)u(-6, 6) + 130 - 200;  // a second before the end of its word
            if (m[k].from < 0) m[k].from = 0;
            m[k].t0 = 5000 + m[k].from * 5 + (old && k ? 2500 : 0);
        }
        const int louder = 0;
        Nearby::What w = Nearby::WAIT;
        uint32_t at = 0;
        for (uint32_t t = 5000; t < 14000 && w == Nearby::WAIT; t += 5) {
            for (auto& x : m) {
                // the second before the word comes at once, after it; the rest as it is spoken, now and then 80 ms late
                while (x.sent * 4 + x.from + 4 < n && t >= x.t0 + 1000 &&
                       t >= x.t0 + x.sent * 20 + 20 + (g() % 6 ? 0 : g() % 80)) {
                    int16_t b[320];
                    const float a = x.level[x.from + x.sent * 4 + 2];
                    for (int i = 0; i < 320; i++) b[i] = (int16_t)(a * 1.414f * sinf(i * .35f));
                    x.l.piece(b, 320, x.sent, t);
                    x.sent++;
                }
            }
            if (m[0].l.n && m[1].l.n) w = Nearby::decide(m[0].l, m[1].l), at = t;
        }
        if (w == Nearby::WAIT) {
            printf("BROKEN in case %d: never decided\n", h);
            return 1;
        }
        if (at < m[0].t0 + 1300 && w != Nearby::BOTH) early++;
        if (two) {
            both++;
            lost += w != Nearby::BOTH;
        } else if (old) {
            if (w != Nearby::BOTH) {
                printf("BROKEN in case %d: what was said later is ended by what was said before\n", h);
                return 1;
            }
        } else {
            same++;
            near_ += w == Nearby::FIRST + louder;
            far_ += w == Nearby::SECOND - louder;
            if (far < .5f) wrongEnd += w == Nearby::SECOND;
        }
    }
    printf("one voice at two Minis: %d times, the nearer one goes on %d, the farther one %d; two people: %d times, one of them "
           "ended %d\n",
           same, near_, far_, both, lost);
    if (near_ + far_ < same * .99) {
        puts("BROKEN: one voice is two requests");
        return 1;
    }
    if (lost > both * .01) {
        puts("BROKEN: somebody's request is ended because another one speaks too");
        return 1;
    }
    if (wrongEnd > same * .01) {
        puts("BROKEN: the Mini farther away goes on");
        return 1;
    }
    if (early > same * .02) {
        puts("BROKEN: decided before there was enough to compare");
        return 1;
    }
}
