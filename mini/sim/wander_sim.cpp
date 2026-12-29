// A Mini that is carried through a house with two to five HID-Fis, lies on a shelf, or stands halfway: whom does it speak to?
#include "wander.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace hm;
static std::mt19937 g;
static float u(float a, float b) { return a + (b - a) * (g() % 100000) / 100000.f; }
static float bell() { return (u(-1, 1) + u(-1, 1) + u(-1, 1)) * 1.0f; }
int main(int c, char** argv) {
    const int H = c > 1 ? atoi(argv[1]) : 2000;
    {
        Wander w;
        w.answered(1, -50, 1000), w.answered(1, -50, 2000), w.answered(0, -85, 60000);
        if (w.go(0, 2, false, 60000) != 0) {
            puts("BROKEN: it goes by what it heard a minute ago");
            return 1;
        }
        w.answered(1, -50, 61000);
        if (w.go(0, 2, false, 61000) != 0) {
            puts("BROKEN: one good answer is enough for it");
            return 1;
        }
        if (w.ask(0, 2, 62100) != 1) {
            puts("BROKEN: it does not ask the good one again");
            return 1;
        }
        w.answered(1, -52, 62100);
        if (w.go(0, 2, true, 62100) != 0) {
            puts("BROKEN: it goes in the middle of a sentence");
            return 1;
        }
        if (w.go(0, 2, false, 62100) != 1) {
            puts("BROKEN: it stays, although another one is far better");
            return 1;
        }
    }
    long asksShelf = 0, shelfHours = 0, weakTicks = 0, stay = 0, betterThere = 0;
    long moves = 0, halfway = 0, midway = 0, wrong = 0;
    for (int h = 1; h <= H; h++) {
        g.seed(h);
        const int kind = h % 4;  // 0 and 1: carried; 2: on a shelf near one; 3: halfway between two
        const int n = kind == 3 ? 2 : 2 + g() % 4;
        float x[5], y[5], wall[5][2];
        for (int i = 0; i < n; i++) {
            x[i] = kind == 3 ? i * 22.f : i * u(11, 16), y[i] = u(-3, 3);
            wall[i][0] = u(0, 5), wall[i][1] = u(0, 5);
        }
        float px = kind == 3 ? 11 : kind == 2 ? x[0] + 2 : x[0] + 1, py = 1, to = px;
        Wander w;
        int with = 0, old = 0;
        uint32_t next = 1000, talkEnds = 0, walkAt = 60000;
        const uint32_t end = kind < 2 ? 900000 : 1800000;
        const float dead = u(0, 1) < .3f ? 14 : 99;  // behind that many metres there is a wall that nothing gets through
        auto real = [&](int i) {
            const float d = std::fmax(1.f, std::hypot(px - x[i], py - y[i]));
            return d > dead ? -120.f : -38 - 30 * std::log10(d) - wall[i][(int)std::fabs(px) / 6 % 2];
        };
        auto say = [&](int i, uint32_t t) {
            const float s = real(i) + 2.5f * bell() - (g() % 12 ? 0 : u(8, 22));  // now and then somebody stands in the way
            if (s > -92)
                w.answered(i, (int)s, t);
            else
                w.silent(i, t);
        };
        for (uint32_t t = 1000; t < end; t += 100) {
            if (kind < 2 && t >= walkAt) to = x[g() % n] + u(-2, 2), walkAt = t + (uint32_t)u(60000, 200000);
            if (std::fabs(to - px) > .15f) px += to > px ? .12f : -.12f;  // 1.2 m a second
            if (t >= talkEnds && g() % 600 == 0) talkEnds = t + 5000;
            const bool talk = t < talkEnds;
            if (t >= next || (talk && t % 500 == 0)) say(with, t), next = t + 15000;
            if (!talk) {
                const int a = w.ask(with, n, t);
                if (a == with || a >= n) {
                    printf("BROKEN in case %d: it asks itself, or nobody\n", h);
                    return 1;
                }
                if (a >= 0) say(a, t), asksShelf += kind == 2;
            }
            old = with;
            with = w.go(with, n, talk, t);
            if (with != old) {
                moves++;
                halfway += kind == 3;
                midway += talk;
                wrong += real(with) < real(old) - 3;
            }
            if (kind < 2) {
                float best = -200;
                for (int i = 0; i < n; i++) best = std::fmax(best, real(i));
                if (real(with) < -88 && best > -80) weakTicks++;
                if (real(0) < -88 && best > -80) stay++;
                betterThere += best > -80;
            }
        }
        if (kind == 2) shelfHours++;
    }
    const double lost = 100. * weakTicks / betterThere, before = 100. * stay / betterThere;
    printf("carried: out of reach although another one is near %.2f %% of the time (staying with the first: %.1f %%); %ld moves, "
           "%ld to a worse one; halfway %.2f moves an hour; "
           "on a shelf %.2f questions an hour\n",
           lost, before, moves, wrong, halfway * 2. / (H / 4.), asksShelf * 2. / shelfHours);
    if (midway) {
        puts("BROKEN: it goes in the middle of a sentence");
        return 1;
    }
    if (halfway * 2. / (H / 4.) > 1.5) {
        puts("BROKEN: halfway between two it runs to and fro");
        return 1;
    }
    if (asksShelf * 2. / shelfHours > 6) {
        puts("BROKEN: it asks around although it is heard well");
        return 1;
    }
    if (wrong > moves * .02) {
        puts("BROKEN: it goes to one that is heard worse");
        return 1;
    }
    if (lost > before / 5) {
        puts("BROKEN: it stays with one that it does not reach");
        return 1;
    }
}
