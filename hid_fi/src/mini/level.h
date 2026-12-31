// How loud the microphone's sound goes on: as it is, unless it is too loud for 16 bits. Somebody who shouts, or stands close, was cut off
// at the top, and what is left of a word then is another word: of 25 voices "Hi ESP" woke the Mini 24 times when loud and 17 times
// when cut off (2026-12-31, D-78). Down at once, for the piece that needs it; up again in a few seconds, so that a sentence keeps its shape.
#pragma once
#include <math.h>
#include <stdint.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
struct Level {
    static constexpr float MOST = 22000, UP = 0.02f;  // the loudest it lets through; what it takes back with each piece of 20 ms
    static constexpr int SLIDE = 32;                  // samples from the old loudness to the new one: no click
    float now = 1;
    void piece(const float* in, int16_t* out, int n) {
        float top = 1;
        for (int i = 0; i < n; i++) top = fmaxf(top, fabsf(in[i]));
        const float up = HM_FAULT == 313 ? now : HM_FAULT == 314 ? 1 : now + (1 - now) * UP;
        const float to = top * up <= MOST || HM_FAULT == 315 ? up : fminf(now, MOST / top);
        for (int i = 0; i < n; i++) {
            const float g = i < SLIDE ? now + (to - now) * (i + 1) / SLIDE : to;
            out[i] = (int16_t)fmaxf(-32767, fminf(32767, in[i] * g));
        }
        now = to;
    }
};
}  // namespace hm
