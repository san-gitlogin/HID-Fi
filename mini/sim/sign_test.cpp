#include "sign.h"
#include "meaning.h"
#include "phrases.h"
#include <cstdio>
#include <set>
#include <string>
using namespace hm;
#define MUST(x)                                                                                                                  \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("BROKEN line %d: %s\n", __LINE__, #x);                                                                        \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (0)
int main() {
    // What an eye sees in four seconds, a letter for each 50 ms; and nothing flashes more than three times in any second
    // (light-sensitive people)
    std::set<std::string> seen;
    for (int v = 1; v < SAYS_END; v++)
        for (uint32_t t0 : {0u, 0xFFFFFF00u}) {  // also over the end of the clock
            Sign s;
            s.set(v, t0);
            std::string e;
            int changes[80] = {};
            char was = 'x';
            for (int i = 0; i < 80; i++) {
                const int l = s.light(t0 + i * 50, false);
                MUST(l == -1 || l == 0 || l == 100);
                const char c = l < 0 ? '.' : l ? '#' : ' ';
                changes[i] = c == '#' && was != '#';
                was = c;
                e += c;
            }
            for (int i = 0; i + 20 <= 80; i++) {
                int n = 0;
                for (int k = 0; k < 20; k++) n += changes[i + k];
                MUST(n <= 3);
            }
            if (t0 == 0)
                MUST(seen.insert(e).second);
            else
                MUST(seen.count(e));
        }
    for (int v : {DONE_IT, NOT_DONE}) {
        Sign s;
        s.set(v, 9);
        MUST(s.light(9, false) == 100);
        MUST(s.light(1600, false) == -1);
        MUST(s.is == NOTHING_);
    }
    {
        Sign s;
        s.set(WORKING_, 0);
        for (uint32_t t = 0; t < 300000; t += 100) {
            if (t % 25000 == 0) s.set(WORKING_, t);
            MUST(s.light(t, false) == (t / 1000 & 1 ? 0 : 100));
        }
        MUST(s.light(275000 + 64000, false) >= 0);
        MUST(s.light(275000 + 65000, false) == -1);
    }
    {
        Sign s;
        s.set(WORKING_, 0);
        MUST(s.light(100, true) == -1);
        s.set(ASKS_, 0);
        int bright = 0;
        for (int i = 0; i < 1900; i++) bright += s.light(i, true) == 100;
        MUST(bright == 1300 && s.light(100, true) == 0 && s.light(400, true) == 100);
        s.set(ASKS_, 0);
        MUST(s.light(100, false) == 100);
        s.set(NOTHING_, 200);
        MUST(s.light(200, false) == -1);
        s.set(99, 300);
        s.set(-1, 300);
        MUST(s.is == NOTHING_);
    }
    // A thing like any other on the way, and none for a voice
    Thing sign = Sign::thing(9), lamp;
    lamp.what = LIGHT;
    lamp.does = READ | SET;
    lamp.danger = 1;
    lamp.to = 100;
    strcpy(lamp.name, "Light");
    MUST(!wrong(sign));
    Thing r;
    uint8_t b[80];
    const size_t n = pack(sign, b, sizeof b);
    MUST(n && unpack(b, n, r) == n && r.what == SIGN);
    int at;
    int32_t v;
    uint32_t body;
    MUST(order(9, ASKS_, 0, body) && may(&sign, 1, body, at, v) == DID && v == ASKS_);
    MUST(order(9, SAYS_END, 0, body) && may(&sign, 1, body, at, v) == NOT_ALLOWED);
    MUST(!again(sign));
    Thing x = sign;
    x.danger = 1;
    MUST(wrong(x));
    x = sign;
    x.does |= TELLS;
    MUST(wrong(x));
    strcpy(sign.room, "Kitchen");
    strcpy(lamp.room, "Kitchen");
    Thing h[] = {sign, lamp};
    static Meaning m;
    for (const char* t : {"turn on the kitchen", "turn on the kitchen light", "turn off the light"}) {
        m.of(t, h, 2, "Kitchen", 1, 2);
        MUST(m.acts == 1 && m.a[0].is == Act::SET && m.a[0].thing == 1);
    }
    m.of("turn on the sign", h, 2, "Kitchen", 1, 2);
    for (int i = 0; i < m.acts; i++) MUST(m.a[i].is != Act::SET);
    static PhraseList p;
    p.make(h, 2, m, 1, 2);
    MUST(p.n > 0);
    for (int i = 0; i < p.n; i++) MUST(!strstr(p.t[i], "sign"));
    printf("the sign: four rhythms, no two alike, none that flickers; gone by itself; no voice reaches it\n");
}
