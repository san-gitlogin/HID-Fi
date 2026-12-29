// Who is there and whose microphone is on: from the Core's roll over the line to the computer (roll.h states, house.h 'R'), and
// who may switch a microphone (things.h).
#include "house.h"
#include "roll.h"
#include "phrases.h"
#include <random>
using namespace hm;
#define MUST(x)                                                                                                                  \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("BROKEN line %d: %s\n", __LINE__, #x);                                                                        \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (0)
static std::mt19937_64 g(5);
static void rnd(uint8_t* b, size_t n) {
    for (size_t i = 0; i < n; i++) b[i] = g();
}
int main() {
    static House h;
    h.fresh(rnd);
    static Roll R;
    R.start(1000);
    for (int i = 1; i <= 47; i++) {
        uint8_t k[32];
        rnd(k, 32);
        if (i != 9) h.writeNode(i, k, "Mini", "Hall");
        R.pair(i, true);
    }
    uint32_t now = 1000;
    for (int i = 1; i <= 47; i++)
        if (i != 5)
            MUST(R.heard({(uint16_t)i, 1, 1, 9u << 28 | (uint32_t)(i % 2), 0}, now,
                         true));  // thing 9 is the microphone; 5 was never heard; the odd ones are on
    MUST(R.heard({2, 1, 3, 15u << 28 | 0x000203, 0}, now, true));
    now = 1000 + 40000;
    for (int i = 1; i <= 47; i++)
        if (i != 5 && i % 3) R.heard({(uint16_t)i, 1, 2, 3u << 28, 0}, now, true);  // every third is silent since
    uint8_t m[PEER_MOST], w[PEER_WIRE], back[PEER_WIRE];
    const size_t n = R.states(now, [](int i) { return i == 7 ? -1 : 9; }, m);
    MUST(n == 1 + 47 * 7 && n <= PEER_MOST);
    Peers C;
    C.start(3, h.key, 77, now);
    static CoreLine L(h, rnd, 8, false);
    L.start(now);
    std::vector<uint8_t> o;
    uint8_t x[PEER_MOST];
    size_t bn, xn;
    MUST(L.state(1, now).is == NOT_YET && !L.state(1, now).mic);
    for (uint32_t t = 0; t < 3000 && !L.friends; t += 10) {
        while (L.out(now + t, o)) {
            uint64_t q;
            rnd((uint8_t*)&q, 8);
            C.take(o.data(), o.size(), now + t, q, back, bn, x, xn);
            if (bn) L.in(back, bn, now + t);
        }
        const size_t z = C.say(m, 1, now + t, w);
        L.in(w, z, now + t);
    }
    MUST(L.friends);
    now += 3000;
    size_t z = C.say(m, n, now, w);
    L.in(w, z, now);
    for (int i = 1; i <= 47; i++) {
        const auto s = L.state(i, now);
        if (i == 9) {
            MUST(s.is == NOT_YET);
            continue;
        }
        MUST(s.is == (i == 5 ? NOT_YET : i % 3 ? THERE : SILENT));
        MUST(s.mic == (i == 7 || i == 5 ? 0 : i % 2 ? 2 : 1));
        MUST(s.version == (i == 2 ? 0x203 : 0));
        MUST(s.ago == (i == 5 ? 65535 : i % 3 ? 0 : 40));
    }
    MUST(L.state(1, now + 14000).is == THERE);
    MUST(L.state(1, now + 15000).is == NOT_YET && L.state(1, now + 15000).mic == 0);
    MUST(L.state(0, now).is == NOT_YET && L.state(48, now).is == NOT_YET && L.state(-3, now).is == NOT_YET);
    for (int i = 0; i < 20000; i++) {
        const size_t k = g() % 60;
        rnd(m, k);
        m[0] = 'R';
        z = C.say(m, k ? k : 1, now, w);
        L.in(w, z, now);
        for (int j = 1; j < 48; j++) MUST(L.state(j, now).is <= AWAY && L.state(j, now).mic <= 2);
    }
    // The microphone: off by anybody, on only by hand; not by "the kitchen"
    Thing mic;
    mic.no = 9;
    mic.what = MIC;
    mic.does = READ | SET | TELLS;
    mic.to = 1;
    strcpy(mic.name, "Microphone");
    strcpy(mic.room, "Kitchen");
    MUST(!wrong(mic));
    int at;
    int32_t v;
    uint32_t b;
    auto told = [&](int32_t y, uint8_t sure) {
        order(9, y, sure, b);
        return may(&mic, 1, b, at, v);
    };
    MUST(told(0, 0) == DID && told(0, HAND) == DID && told(1, HAND) == DID && told(1, 0) == BY_HAND && told(1, BACK) == BY_HAND &&
         told(2, HAND) == NOT_ALLOWED);
    MUST(!again(mic));
    Thing lamp;
    lamp.what = LIGHT;
    lamp.does = 7;
    lamp.danger = 1;
    lamp.to = 100;
    strcpy(lamp.name, "Light");
    strcpy(lamp.room, "Kitchen");
    Thing both[] = {mic, lamp};
    static Meaning M;
    M.of("turn off the kitchen", both, 2, "Hall", 1, 2);
    MUST(M.acts == 1 && M.a[0].is == Act::SET && M.a[0].thing == 1);
    static PhraseList p;
    p.make(both, 2, M, 1, 2);
    MUST(p.n > 0);
    for (int i = 0; i < p.n; i++) MUST(!strstr(p.t[i], "microphone"));
    printf("47 Minis over the line: there, silent, never heard, microphones on and muted; old news is no news; nobody but a hand "
           "switches a microphone on\n");
}
