#include "level.h"
#include <cstdio>
#include <cstdlib>
using namespace hm;
#define MUST(x)                                             \
    do {                                                    \
        if (!(x)) {                                         \
            printf("BROKEN line %d: %s\n", __LINE__, #x);   \
            return 1;                                       \
        }                                                   \
    } while (0)
int main() {
    constexpr int N = 320;
    float in[N];
    int16_t out[N];
    auto tone = [&](float loud, int k) {
        for (int i = 0; i < N; i++) in[i] = loud * sinf((k * N + i) * 0.17f);
    };
    // What is not too loud goes on untouched, to the last bit
    Level l;
    for (int k = 0; k < 50; k++) {
        tone(9000, k);
        l.piece(in, out, N);
        for (int i = 0; i < N; i++) MUST(out[i] == (int16_t)in[i]);
    }
    // Twenty times too loud: after the first 2 ms nothing is cut off, and the shape stays that of the sound
    for (int k = 0; k < 50; k++) {
        tone(440000, k);
        l.piece(in, out, N);
        for (int i = k ? 0 : Level::SLIDE; i < N; i++) {
            MUST(abs(out[i]) <= Level::MOST + 1);
            MUST(fabsf(out[i] - in[i] * l.now) < 2 || k == 0 || i < Level::SLIDE);
        }
    }
    // Quiet again: slowly back, never a jump, and all of it after ten seconds
    float was = l.now;
    for (int k = 0; k < 500; k++) {
        tone(500, k);
        l.piece(in, out, N);
        MUST(l.now >= was && l.now - was < 0.025f);
        was = l.now;
    }
    MUST(l.now > 0.99f);
    // Nothing at all does no harm
    for (int i = 0; i < N; i++) in[i] = 0;
    l.piece(in, out, N);
    MUST(out[7] == 0);
    printf("level: good\n");
    return 0;
}
