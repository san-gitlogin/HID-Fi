// Sound at 38 % of its size (ADPCM, six bits a sample): from the Mini's memory over the radio and over the WiFi line to the
// computer. 20 ms are 244 bytes instead of 640. On a connection with long answers or lost packets the whole size did not get
// through in real time, and "stop" was not heard (E62). Four bits would do for the computer's big model, but the board's own
// small ear understood 14 of 25 sentences instead of 18 with it; with six bits 18 (E64). Every piece can be read alone: what the
// packer knew before it stands at its beginning. Planted faults: 303 the pieces lean on each other, 304 the step runs off its
// table's end, 305 a loud sound turns over.
#pragma once
#include <stdint.h>
#include <string.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
constexpr int SAMPLES = 320;  // 20 ms
constexpr size_t PACKED =
    4 + SAMPLES / 4 * 3;  // before 2, step 1, nothing 1, then four samples in three bytes, the first one lowest
struct Packer {
    int32_t was = 0;
    int step = 0;
    static int size(int i) {
        static const int16_t S[89] = {7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,   21,    23,
                                      25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,   73,    80,
                                      88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,  253,   279,
                                      307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,  876,   963,
                                      1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749, 3024,  3327,
                                      3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493, 10442, 11487,
                                      12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
        return S[i < 0 ? 0 : i > 88 ? 88 : i];
    }
    // What six bits mean, for both sides the same: the sign, and how many 32nds of the step (always an odd number: the middle of
    // its field).
    int16_t hear(uint8_t c) {
        static const int8_t N[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
        const int m = c & 31, d = (2 * m + 1) * size(step) / 32;
        was += c & 32 ? -d : d;
        if (HM_FAULT == 305)
            was = (int16_t)was;
        else
            was = was > 32767 ? 32767 : was < -32768 ? -32768 : was;
        step += N[m >> 2];
        if (HM_FAULT != 304) step = step < 0 ? 0 : step > 88 ? 88 : step;
        return (int16_t)was;
    }
    void pack(const int16_t* x, uint8_t* b) {
        b[0] = (uint8_t)(HM_FAULT == 303 ? 0 : was);
        b[1] = (uint8_t)(HM_FAULT == 303 ? 0 : was >> 8);
        b[2] = (uint8_t)(HM_FAULT == 303 ? 0 : step);
        b[3] = 0;
        b += 4;
        for (int i = 0; i < SAMPLES; i += 4, b += 3) {
            uint32_t four = 0;
            for (int k = 0; k < 4; k++) {
                const int d = x[i + k] - was, m = (d < 0 ? -d : d) * 16 / size(step);
                const uint8_t c = (d < 0 ? 32 : 0) | (m > 31 ? 31 : m);
                hear(c);
                four |= (uint32_t)c << 6 * k;
            }
            b[0] = (uint8_t)four;
            b[1] = (uint8_t)(four >> 8);
            b[2] = (uint8_t)(four >> 16);
        }
    }
};
inline void unpack(const uint8_t* b, int16_t* x) {
    Packer p;
    p.was = (int16_t)(b[0] | b[1] << 8);
    p.step = b[2] > 88 ? 88 : b[2];  // whatever comes over the radio: never beyond the table
    b += 4;
    for (int i = 0; i < SAMPLES; i += 4, b += 3) {
        const uint32_t four = b[0] | b[1] << 8 | (uint32_t)b[2] << 16;
        for (int k = 0; k < 4; k++) x[i + k] = p.hear(four >> 6 * k & 63);
    }
}
}  // namespace hm
