// Real encryption: every changed bit refused, no number used twice with a key, one kind's key useless for another; and what a
// real C3 sealed opens here (seal_test <hex lines>).
#include "seal.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>
using namespace hm;
using V = std::vector<uint8_t>;
#define MUST(x)                                                                                                                  \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("BROKEN line %d: %s\n", __LINE__, #x);                                                                        \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (0)
int main(int argc, char** argv) {
    std::mt19937_64 g(5);
    uint8_t master[32];
    for (auto& b : master) b = g();
    for (int t = 0; t < 300; t++) {  // there and back; then every bit
        Open o;
        o.kind = 1 + g() % 5;
        o.core = g() % 16;
        o.node = g();
        o.len = g() % 90;
        o.start = g();
        o.num = g();
        V body(o.len + 1), out(HEAD + o.len + TAG), back(o.len + 1);
        for (auto& b : body) b = g();
        uint8_t k[KEY];
        const uint64_t cs = (g() << 32) | o.start;
        MUST(keyFor(master, o.kind, o.core, cs, k));
        MUST(seal(k, o, body.data(), out.data()));
        Open p;
        MUST(unseal(k, out.data(), out.size(), p, back.data()));
        MUST(!memcmp(body.data(), back.data(), o.len));
        MUST(p.num == o.num && p.node == o.node && p.core == o.core);
        if (t < 40)
            for (size_t i = 0; i < out.size() * 8; i++) {
                V x = out;
                x[i / 8] ^= 1 << (i % 8);
                Open q;
                MUST(!unseal(k, x.data(), x.size(), q, back.data()));
            }
        for (size_t n = 0; n < out.size(); n++) {
            Open q;
            MUST(!unseal(k, out.data(), n, q, back.data()));
        }
    }
    // A home: 6 Cores that restart, 20 nodes, everything that is ever sealed: (key, number) at most once.
    std::set<std::string> used;
    std::map<std::string, int> keys;
    struct C {
        uint64_t start;
        uint32_t n = 0;
    };
    std::vector<C> cores(6);
    for (auto& c : cores) c.start = g();
    std::vector<uint32_t> nodeStart(20, 1), nodeNum(20, 0);
    std::vector<V> m(20, V(32));
    for (auto& x : m)
        for (auto& b : x) b = g();
    for (int i = 0; i < 60000; i++) {
        const int n = g() % 20, c = g() % 6;
        if (g() % 500 == 0) {
            nodeStart[n]++;
            nodeNum[n] = 0;
        }
        if (g() % 300 == 0) cores[c] = {g()};
        Open o;
        o.node = n;
        o.core = c;
        o.kind = 1 + g() % 5;
        uint8_t k[KEY], x[NONCE];
        if (up(o.kind)) {
            o.start = nodeStart[n];
            o.num = ++nodeNum[n];
        } else {
            o.start = (uint32_t)cores[c].start;
            o.num = ++cores[c].n;
        }
        MUST(keyFor(m[n].data(), o.kind, c, cores[c].start, k));
        nonceOf(o, x);
        MUST(used.insert(std::string((char*)k, KEY) + std::string((char*)x, NONCE)).second);
        MUST(up(o.kind) ||
             keys.emplace(std::string((char*)k, KEY), n * 100 + c).first->second == n * 100 + c);  // no two Cores with one key
    }
    uint8_t a[KEY], b[KEY], d1[KEY], d2[KEY], d3[KEY];
    keyFor(master, K_CMD, 1, 9, a);
    keyFor(master, K_SOUND, 1, 9, b);
    keyFor(master, K_DONE, 1, 9, d1);
    keyFor(master, K_DONE, 2, 9, d2);
    keyFor(master, K_DONE, 1, 10, d3);
    MUST(memcmp(a, b, KEY));
    MUST(memcmp(a, d1, KEY));
    MUST(memcmp(d1, d2, KEY));
    MUST(memcmp(d1, d3, KEY));
    uint8_t rfc[32];
    memset(rfc, 0x0b, 32);
    uint8_t want[KEY];
    hkdf(rfc, (const uint8_t*)"HFM1", 4, want);
    if (argc == 1) {
        printf("sealed and opened, every bit and length checked, 60,000 numbers never twice\n");
    }
    if (argc > 1) {
        uint8_t mk[32];
        for (int i = 0; i < 32; i++) mk[i] = i;
        int ok = 0;
        char line[4096];
        FILE* f = fopen(argv[1], "r");
        while (f && fgets(line, sizeof line, f)) {
            V x;
            for (size_t i = 0; i + 1 < strcspn(line, "\r\n"); i += 2) {
                char h[3] = {line[i], line[i + 1], 0};
                x.push_back(strtoul(h, 0, 16));
            }
            Open o;
            MUST(x.size() > HEAD && o.get(x.data(), x.size()));
            uint8_t k[KEY];
            keyFor(mk, o.kind, o.core, 0x1122334455667788ull, k);
            V body(o.len + 1);
            MUST(unseal(k, x.data(), x.size(), o, body.data()));
            for (int i = 0; i < o.len; i++) MUST(body[i] == (uint8_t)(i * 7 + o.num));
            ok++;
        }
        MUST(ok > 0);
        printf("%d messages sealed by the chip open here\n", ok);
    }
    return 0;
}
