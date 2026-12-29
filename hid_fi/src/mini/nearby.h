// One voice in the ears of two Minis is one request: the nearer one goes on, the other falls silent. Two people who speak at the
// same time are two requests. For Minis that speak through the same Core.
//
// The same voice comes to both at the same moment and gets louder and softer in the same rhythm; two people never keep the same
// rhythm. So the Core writes down how loud every 20 ms are, sets the two side by side by the time of hearing, and compares. It
// costs nobody time: the person is still speaking. When in doubt both go on, as if there were no such rule: nobody loses what
// they asked for. (3000 cases with
// computer voices, echo, noise and voices across the room, E55: one voice seen as one 97 of 100 times; two people taken for
// one 1.3 of 100 times, but 25 when they begin within 0.15 s of each other.)
//  - 281 only when they are alike is one of them ended;
//  - 282 the one that hears the voice louder goes on, that is the nearer one, not the one that was first;
//  - 283 set side by side by the time of hearing, not by the word: everybody says "Hi ESP" in much the same rhythm;
//  - 284 not before there is enough to compare, and not for ever: what cannot be told after 2.4 s are two requests.
#pragma once
#include <math.h>
#include <stdint.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
struct Loudness {
    static constexpr int N = 120;  // the first 2.4 s of a call: a second before its word, and what follows
    float v[N];
    int n = 0;
    uint32_t zero = 0;  // when its first piece was heard, as well as is known: a piece may come late, never early
    void start() { n = 0; }
    // x nullptr: 20 ms that are missing. place: the how manieth 20 ms of the call this is
    void piece(const int16_t* x, int samples, int place, uint32_t now) {
        const uint32_t z = now - (uint32_t)place * 20;
        if (!n || (int32_t)(z - zero) < 0) zero = z;
        if (n >= N) return;
        float m = 0, s = 0;
        for (int i = 0; x && i < samples; i++) m += x[i];
        m /= samples;
        for (int i = 0; x && i < samples; i++) s += (x[i] - m) * (x[i] - m);
        v[n] = x ? sqrtf(s / samples) : n ? v[n - 1] : 0;
        n++;
    }
    float part(int percent) const {
        float a[N];
        for (int i = 0; i < n; i++) {
            int k = i;
            for (; k && a[k - 1] > v[i]; k--) a[k] = a[k - 1];
            a[k] = v[i];
        }
        return n ? a[(n - 1) * percent / 100] : 0;
    }
    // How loud the voice is, without the room. All Minis have the same microphone, so the louder one is the nearer one
    float voice() const { return part(95) - part(10); }
};
struct Nearby {
    static constexpr int NEED = 80, LAG = 3;  // pieces to compare; how far the two clocks may be apart, in pieces
    static constexpr float ALIKE = .92f;
    static constexpr uint32_t APART_MS = 1200;          // begun further apart than this: not the same words
    enum What : uint8_t { WAIT, BOTH, FIRST, SECOND };  // who goes on
    // -1 to 1; -2: not enough to say
    static float alike(const Loudness& a, const Loudness& b) {
        const int shift = HM_FAULT == 283 ? 0 : (int)lroundf((int32_t)(b.zero - a.zero) / 20.f);
        const float la = 1.6f * a.part(10), lb = 1.6f * b.part(10);
        float best = -2;
        for (int lag = -LAG; lag <= LAG; lag++) {
            float sa = 0, sb = 0, aa = 0, bb = 0, ab = 0;
            int k = 0;
            for (int i = 0; i < b.n; i++) {
                const int j = i + shift + lag;  // piece i of b was heard when piece j of a was
                if (j < 0 || j >= a.n) continue;
                const float x = sqrtf(fmaxf(a.v[j] - la, 0)),
                            y = sqrtf(fmaxf(b.v[i] - lb, 0));  // no louder than the room says nothing
                sa += x, sb += y, aa += x * x, bb += y * y, ab += x * y, k++;
            }
            if (k < (HM_FAULT == 284 ? 12 : NEED)) continue;
            const float va = aa - sa * sa / k, vb = bb - sb * sb / k;
            if (va <= 0 || vb <= 0) continue;
            const float r = (ab - sa * sb / k) / sqrtf(va * vb);
            if (r > best) best = r;
        }
        return best;
    }
    static What decide(const Loudness& a, const Loudness& b) {
        const int32_t apart = (int32_t)(b.zero - a.zero);
        if (apart > (int32_t)APART_MS || apart < -(int32_t)APART_MS) return BOTH;
        const float r = alike(a, b);
        if (r < -1) return a.n >= Loudness::N && b.n >= Loudness::N ? BOTH : WAIT;
        if (r < ALIKE && HM_FAULT != 281) return BOTH;
        return (HM_FAULT == 282 ? apart >= 0 : a.voice() >= b.voice()) ? FIRST : SECOND;
    }
};
}  // namespace hm
