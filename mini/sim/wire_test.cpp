// Frames to bytes and back; every bit; and no answer of a Core ever sealed with a number it used before.
#include "wire.h"
#include <cstdio>
#include <random>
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
    std::mt19937_64 g(9);
    uint8_t m[32], other[32], w[WIRE];
    for (auto& b : m) b = g();
    for (auto& b : other) b = g();
    std::set<std::string> used;
    uint32_t count = 0;
    const uint64_t session = g();
    for (int i = 0; i < 4000; i++) {
        Frame f{(uint8_t)(1 + g() % 4), (uint8_t)(g() % 16), (uint16_t)g(), (uint32_t)g(), g(), (uint32_t)g(), (uint32_t)g(), 0,
                (uint32_t)g()},
            r;
        if (!up(f.type)) {
            f.session = session;
            f.core = 3;
            f.node = 5;
            f.num = g() % 50;
        }
        MUST(toWire(m, f, ++count, w));
        MUST(fromWire(m, w, WIRE, r));
        MUST(r.type == f.type && r.core == f.core && r.node == f.node && r.start == f.start && r.session == f.session &&
             r.num == f.num && r.body == f.body && r.when == f.when);
        MUST(!fromWire(other, w, WIRE, r));
        MUST(!fromWire(m, w, WIRE - 1, r));
        if (!up(f.type)) {
            uint8_t n[NONCE], k[KEY];
            Open o;
            o.get(w, WIRE);
            nonceOf(o, n);
            keyFor(m, f.type, f.core, f.session, k);
            MUST(used.insert(std::string((char*)k, KEY) + std::string((char*)n, NONCE)).second);
        }
        if (i < 60)
            for (size_t b = 0; b < WIRE * 8; b++) {
                w[b / 8] ^= 1 << (b % 8);
                MUST(!fromWire(m, w, WIRE, r));
                w[b / 8] ^= 1 << (b % 8);
            }
        if (up(f.type)) {
            Open o;
            o.get(w, WIRE);
            uint8_t k[KEY], b[24];
            keyFor(m, f.type, f.core, 0, k);
            unseal(k, w, WIRE, o, b);
            o.num++;
            seal(k, o, b, w);
            MUST(!fromWire(m, w, WIRE, r));
        }  // a node that says one number outside and another inside
    }
    printf("4,000 commands and answers to bytes and back, every bit checked, no number twice\n");
}
