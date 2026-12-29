// The packed sound (pack.h): something like speech at many loudnesses, the loudest there is, silence, and bytes that nobody
// packed.
#include "pack.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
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
int main() {
    std::mt19937 g(5);
    double worst = 99;
    long pieces = 0;
    for (int loud : {60, 200, 700, 2500, 9000, 30000})
        for (int voice = 0; voice < 40; voice++) {
            const double f0 = 85 + g() % 170;
            std::vector<double> amp(14), ph(14);
            for (auto& a : amp) a = (g() % 1000) / 1000.0;
            for (auto& a : ph) a = (g() % 6283) / 1000.0;
            Packer p;
            std::vector<uint8_t> all;
            std::vector<int16_t> in;
            double sum = 0;
            for (auto a : amp) sum += a;
            for (int k = 0; k < 100; k++) {  // 2 s: syllables of 200 ms, each beginning suddenly
                int16_t x[SAMPLES];
                for (int i = 0; i < SAMPLES; i++) {
                    const double t = (k * SAMPLES + i) / 16000.0, env = std::pow(std::fabs(std::sin(t * 15.7)), .4);
                    double v = 0;
                    for (int h = 0; h < 14; h++) v += amp[h] * std::sin(6.283185 * f0 * (h + 1) * t + ph[h]);
                    x[i] = (int16_t)std::lround(loud * env * v / sum);
                }
                in.insert(in.end(), x, x + SAMPLES);
                all.resize(all.size() + PACKED);
                p.pack(x, all.data() + all.size() - PACKED);
                pieces++;
            }
            // Read in any order, each piece alone: some are lost on the way, and the next one has to be right all the same
            double err = 0, sig = 0;
            for (int k = 99; k >= 0; k -= 1 + g() % 2) {
                int16_t y[SAMPLES];
                unpack(all.data() + k * PACKED, y);
                for (int i = 0; i < SAMPLES; i++) {
                    const double a = in[k * SAMPLES + i], e = a - y[i];
                    err += e * e;
                    sig += a * a;
                }
            }
            const double db = 10 * std::log10(sig / (err + 1e-9));
            if (db < worst) worst = db;
            MUST(db > 14, "a voice of loudness %d comes out only %.1f dB above what the packing adds", loud, db);
        }
    // The loudest there is, up and down: it must not turn over
    Packer p;
    for (int k = 0; k < 200; k++) {
        int16_t x[SAMPLES], y[SAMPLES];
        uint8_t b[PACKED];
        for (int i = 0; i < SAMPLES; i++) x[i] = (i / 40 + k) & 1 ? 32767 : -32768;
        p.pack(x, b);
        MUST(p.step >= 0 && p.step <= 88, "the step left its table: %d", p.step);
        unpack(b, y);
        for (int i = 20; i < SAMPLES; i++)
            MUST(i % 40 < 20 || std::abs(x[i] - y[i]) < 9000, "the loudest sound turned over at %d: %d became %d", i, x[i], y[i]);
    }
    // Silence is silence, and a place that is missing (nothing but zeros) is it too
    uint8_t z[PACKED] = {};
    int16_t y[SAMPLES];
    unpack(z, y);
    for (int v : y) MUST(v == 0, "zeros are not silence");
    // Bytes that nobody packed: any sound, but no harm
    for (int k = 0; k < 20000; k++) {
        uint8_t b[PACKED];
        for (auto& v : b) v = g();
        unpack(b, y);
    }
    printf("%ld pieces of voices from 60 to 30000 loud, read alone and in any order: at least %.1f dB above what the packing "
           "adds; the loudest "
           "sound, silence and 20000 pieces of nonsense\n",
           pieces, worst);
}
