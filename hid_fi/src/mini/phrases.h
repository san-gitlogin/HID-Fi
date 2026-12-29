// What a Core can understand without any computer: up to 200 whole sentences (MultiNet on the S3), made by itself from the names
// and rooms of this home. Plain C++.
//
// What such a sentence does is not written down here: the sentence that was recognised goes through meaning.h like one that a
// computer wrote down, with the room of the Mini that heard it. So there is one set of rules, and a changed name needs nothing
// but a new list.
//  - 221 only what is harmless (danger 0 and 1): a Core without a computer cannot ask back;       222 what did not fit is
//  counted, and a person can be told; the most useful sentences come first: every thing once before anything a second time;
//  - 223 a sentence is only taken when meaning.h understands it, and as an order for just this thing (or: "which one?"); 224 only
//  what the recogniser can be told: letters and spaces ("Amma's" is told as "ammas", and meaning.h reads it so too). A name in
//  another script or with a number is reported, not guessed.
//  - 227 the recogniser is content with a sentence at the beginning of a longer one: "turn off the fan and the light", "turn on
//  the light if it rains". Whoever goes on speaking has not said this sentence: nothing is done (2026-12-29: half of it was);
//  - 228 but the end of the last word is no going on, nor is the noise of a room;       229 and what comes after a pause of its
//  own is another matter: nobody is kept waiting for ever.
#pragma once
#include <math.h>
#include "meaning.h"
namespace hm {
constexpr int PHRASES_MOST = 200;
constexpr size_t PHRASE = 64;
struct PhraseList {
    char t[PHRASES_MOST][PHRASE];
    int n = 0, left = 0;
    uint64_t mute[(Meaning::HOME + 63) / 64] =
        {};  // left: sentences without room; mute: things that have no sentence of their own (bit: index)
    bool isMute(int i) const { return mute[i / 64] >> (i % 64) & 1; }
    // m: a Meaning to work with (it is large)
    void make(const Thing* th, int things, Meaning& m, uint8_t percent, uint8_t celsius) {
        n = left = 0;
        memset(mute, 0, sizeof mute);
        if (things > Meaning::HOME) things = Meaning::HOME;
        for (int i = 0; i < things; i++)
            if (takes(th[i]) && !can(th[i])) mute[i / 64] |= 1ull << (i % 64);
        for (int turn = 0; turn < 5; turn++)
            for (int i = 0; i < things; i++) {
                const Thing& x = th[i];
                if (!takes(x) || !can(x)) continue;
                const bool onOff =
                               x.from == 0 && (x.what == SWITCH || x.what == LIGHT || (x.what == NUMBER && x.unit == percent)),
                           dim = x.from == 0 && x.to == 100 && x.unit == percent;
                if (turn == 0 && onOff) {
                    add("turn on the ", x, true, "", i, th, things, m, percent, celsius);
                    add("turn off the ", x, true, "", i, th, things, m, percent, celsius);
                }
                if (turn == 1 && x.what == NUMBER && onOff) {
                    add("open the ", x, true, "", i, th, things, m, percent, celsius);
                    add("close the ", x, true, "", i, th, things, m, percent, celsius);
                }
                if (turn == 2 && onOff) {
                    add("turn on the ", x, false, "", i, th, things, m, percent, celsius);
                    add("turn off the ", x, false, "", i, th, things, m, percent, celsius);
                }
                if (turn == 3 && dim) add("set the ", x, true, " to fifty percent", i, th, things, m, percent, celsius);
                if (turn == 4 && dim) {
                    add("set the ", x, true, " to twenty percent", i, th, things, m, percent, celsius);
                    add("set the ", x, true, " to eighty percent", i, th, things, m, percent, celsius);
                }
            }
        static const char* const ALL_[] = {"turn off all the lights", "turn on all the lights"};
        for (const char* s : ALL_) {
            m.of(s, th, things, "", percent, celsius);
            bool good = m.acts > 0;
            for (int k = 0; k < m.acts; k++) good &= m.a[k].is == Act::SET;
            if (good) put(s);
        }
    }

private:
    static bool takes(const Thing& x) {
        return (x.does & SET) && (x.danger <= 1 || HM_FAULT == 221) && x.what != TEXT && x.what != SPEAKER && x.what != SIGN &&
               x.what != MIC;
    }
    static bool plain(const char* s, bool may) {
        if (!*s) return may;
        for (; *s; s++)
            if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == ' ' || (*s == '\'' && s[1])))
                return HM_FAULT == 224;
        return true;
    }
    static bool can(const Thing& x) { return plain(x.name, false) && plain(x.room, true); }
    void put(const char* s) {
        for (int i = 0; i < n; i++)
            if (!strcmp(t[i], s)) return;
        if (n == PHRASES_MOST) {
            if (HM_FAULT != 222) left++;
            return;
        }
        strcpy(t[n++], s);
    }
    static void low(char* o, const char* s) {
        o += strlen(o);
        for (; *s; s++)
            if (*s != '\'') *o++ = *s >= 'A' && *s <= 'Z' ? *s + 32 : *s;
        *o = 0;
    }
    void add(const char* a, const Thing& x, bool room, const char* z, int me, const Thing* th, int things, Meaning& m, uint8_t pc,
             uint8_t c) {
        char s[PHRASE];
        if (strlen(a) + strlen(x.room) + 1 + strlen(x.name) + strlen(z) >= PHRASE) {
            left++;
            return;
        }
        s[0] = 0;
        low(s, a);
        char r[NAME + 2] = "", nm[NAME + 1] = "";
        low(r, x.room);
        low(nm, x.name);
        if (room && *r && strncmp(nm, r, strlen(r))) {
            low(s, r);
            low(s, " ");
        }
        low(s, nm);
        low(s, z);
        m.of(s, th, things, x.room, pc, c);
        bool good = m.acts > 0;
        for (int k = 0; k < m.acts; k++)
            good &= ((m.a[k].is == Act::SET || (HM_FAULT == 221 && m.a[k].is == Act::CONFIRM)) && m.a[k].thing == me) ||
                    (m.a[k].is == Act::WHICH && m.acts > 1);
        if (good || HM_FAULT == 223) put(s);
    }
};
// Does somebody go on speaking after the sentence that was recognised? Told the loudness of each piece of sound, before and
// after.
struct GoesOn {
    static constexpr int TAIL = 160, LOOK = 640,
                         SPEECH = 64;  // ms: the last word fades, how long to listen, that much speech is more than a rest (E50:
                                       // 0 ms after 16 whole sentences, 96 and 160 after two longer ones)
    float top = 0, low = 1e9f, soft = 0;
    int past = 0, loud = 0, spoke = 0;
    bool any = false;
    static float level(const int16_t* x, int n) {
        float m = 0, s = 0;
        for (int i = 0; i < n; i++) m += x[i];
        m /= n > 0 ? n : 1;
        for (int i = 0; i < n; i++) s += (x[i] - m) * (x[i] - m);
        return sqrtf(s / (n > 0 ? n : 1));
    }
    void before(float v) {
        soft = any ? soft + .3f * (v - soft) : v;
        any = true;
        if (soft > top) top = soft;
        if (soft < low) low = soft;
    }
    // How long somebody has spoken until now, ms.
    void line(float v, int ms) {
        if (v > low + .25f * (top - low) && v > .15f * top) spoke += ms;
    }
    // -1: listen on; 0: that was all; 1: it goes on
    int after(float v, int ms) {
        if (HM_FAULT == 227) return 0;
        past += ms;
        if (past <= TAIL && HM_FAULT != 228) return -1;
        const float line = low + .25f * (top - low);
        if (v > line && v > .15f * top) loud += ms;
        if (loud >= SPEECH) return 1;
        return past >= TAIL + LOOK && HM_FAULT != 229 ? 0 : -1;
    }
};
}  // namespace hm
