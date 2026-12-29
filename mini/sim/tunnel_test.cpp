// tunnel.h: with somebody in between who reads, repeats, mixes and changes everything. Real cryptography (OpenSSL).
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "tunnel.h"
using namespace hm;
#define MUST(x, ...)                                                                                                             \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("BROKEN: ");                                                                                                  \
            printf(__VA_ARGS__);                                                                                                 \
            printf("\n");                                                                                                        \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (0)
int main(int c, char** v) {
    std::mt19937_64 g(7);
    const int N = c > 1 ? atoi(v[1]) : 20000;
    auto rnd = [&](uint8_t* b, size_t n) {
        for (size_t i = 0; i < n; i++) b[i] = g();
    };
    long bad = 0;
    for (int i = 0; i < N; i++) {
        uint8_t key[32], chal[16], chal2[16], own[16], own2[16], a[P_MAX], b[P_MAX], x[P_MAX + TAG], y[P_MAX + TAG],
            z[P_MAX + TAG];
        rnd(key, 32);
        rnd(chal, 16);
        rnd(chal2, 16);
        rnd(own, 16);
        rnd(own2, 16);
        rnd(a, P_MAX);
        rnd(b, P_MAX);
        const size_t n = i < (int)P_MAX + 1 ? i : g() % (P_MAX + 1);
        const size_t l = shut(key, T_BOARD, chal, own, a, n, x);
        MUST(l == n + TAG && unshut(key, T_BOARD, chal, own, x, l, z) == (int)n && !memcmp(z, a, n),
             "what was sent does not arrive, %zu bytes", n);
        // One challenge handed out twice: what is under the two messages must not show
        shut(key, T_BOARD, chal, own2, b, n, y);
        if (n >= 16) {
            size_t same = 0;
            for (size_t k = 0; k < n; k++) same += (x[k] ^ y[k]) == (a[k] ^ b[k]);
            MUST(same < n, "two messages under one key: the home's key can be read");
        }
        MUST(unshut(key, T_COMPUTER, chal, own, x, l, z) < 0, "a computer's own message passes for the board's answer");
        MUST(unshut(key, T_BOARD, chal2, own, x, l, z) < 0, "an old message is good for a new challenge");
        MUST(unshut(key, T_BOARD, chal, own2, x, l, z) < 0, "the computer's own bytes were changed, and nobody noticed");
        memcpy(y, x, l);
        y[g() % l] ^= 1 << (g() % 8);
        MUST(unshut(key, T_BOARD, chal, own, y, l, z) < 0, "a changed message is taken");
        const size_t k = g() % l;
        MUST(unshut(key, T_BOARD, chal, own, x, k, z) < 0, "a message that was cut off is taken");
        key[g() % 32] ^= 1;
        MUST(unshut(key, T_BOARD, chal, own, x, l, z) < 0, "a wrong key opens it");
        bad += 6;
    }
    uint8_t q[P_MAX + 40] = {}, o[P_MAX + 60];
    MUST(!shut(q, T_BOARD, q, q, q, P_MAX + 1, o) && unshut(q, T_BOARD, q, q, q, P_MAX + TAG + 1, o) < 0, "too long, and taken");
    printf("the tunnel: %d messages arrived, %ld tricks refused\n", N, bad);
}
