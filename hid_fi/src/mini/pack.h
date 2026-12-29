// Sound at a quarter of its size (IMA ADPCM, four bits a sample): from the Mini's memory over the radio and over the WiFi line to
// the computer. 20 ms are 164 bytes instead of 640. On a connection with long answers or lost packets the whole size did not get
// through in real time, and "stop" was not heard (E62). Every piece can be read alone: what the packer knew before it stands at
// its beginning. Planted faults: 303 the pieces lean on each other, 304 the step runs off its table's end, 305 a loud sound turns
// over.
#pragma once
#include <stdint.h>
#include <string.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
constexpr int SAMPLES = 320;                // 20 ms
constexpr size_t PACKED = 4 + SAMPLES / 2;  // before 2, step 1, nothing 1, then two samples a byte, the first one low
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
    // What four bits mean, for both sides the same.
    int16_t hear(uint8_t c) {
        static const int8_t N[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
        const int s = size(step);
        const int d = (s >> 3) + (c & 1 ? s >> 2 : 0) + (c & 2 ? s >> 1 : 0) + (c & 4 ? s : 0);
        was += c & 8 ? -d : d;
        if (HM_FAULT == 305)
            was = (int16_t)was;
        else
            was = was > 32767 ? 32767 : was < -32768 ? -32768 : was;
        step += N[c & 7];
        if (HM_FAULT != 304) step = step < 0 ? 0 : step > 88 ? 88 : step;
        return (int16_t)was;
    }
    void pack(const int16_t* x, uint8_t* b) {
        b[0] = (uint8_t)(HM_FAULT == 303 ? 0 : was);
        b[1] = (uint8_t)(HM_FAULT == 303 ? 0 : was >> 8);
        b[2] = (uint8_t)(HM_FAULT == 303 ? 0 : step);
        b[3] = 0;
        memset(b + 4, 0, PACKED - 4);
        for (int i = 0; i < SAMPLES; i++) {
            const int s = size(step);
            int d = x[i] - was;
            uint8_t c = 0;
            if (d < 0) {
                c = 8;
                d = -d;
            }
            if (d >= s) c |= 4, d -= s;
            if (d >= s >> 1) c |= 2, d -= s >> 1;
            if (d >= s >> 2) c |= 1;
            hear(c);
            b[4 + i / 2] |= i & 1 ? c << 4 : c;
        }
    }
};
inline void unpack(const uint8_t* b, int16_t* x) {
    Packer p;
    p.was = (int16_t)(b[0] | b[1] << 8);
    p.step = b[2] > 88 ? 88 : b[2];  // whatever comes over the radio: never beyond the table
    for (int i = 0; i < SAMPLES; i++) x[i] = p.hear(i & 1 ? b[4 + i / 2] >> 4 : b[4 + i / 2] & 15);
}
}  // namespace hm
