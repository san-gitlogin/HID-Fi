// What a Core can understand without any computer: up to 200 whole sentences (MultiNet on the S3), made by itself from the names and rooms of this home. Plain C++.
//
// What such a sentence does is not written down here: the sentence that was recognised goes through meaning.h like one that a computer wrote down, with the room of the Mini that heard it. So there is one set of rules, and a changed name needs nothing but a new list.
//  - 221 only what is harmless (danger 0 and 1): a Core without a computer cannot ask back;       222 what did not fit is counted, and a person can be told; the most useful sentences come first: every thing once before anything a second time;
//  - 223 a sentence is only taken when meaning.h understands it, and as an order for just this thing (or: "which one?");       224 only what the recogniser can be told: letters and spaces ("Amma's" is told as "ammas", and meaning.h reads it so too). A name in another script or with a number is reported, not guessed.
#pragma once
#include "meaning.h"
namespace hm {
constexpr int PHRASES_MOST = 200; constexpr size_t PHRASE = 64;
struct PhraseList {
    char t[PHRASES_MOST][PHRASE]; int n = 0, left = 0; uint64_t mute[(Meaning::HOME + 63) / 64] = {};       // left: sentences without room; mute: things that have no sentence of their own (bit: index)
    bool isMute(int i) const { return mute[i / 64] >> (i % 64) & 1; }
    // m: a Meaning to work with (it is large)
    void make(const Thing* th, int things, Meaning& m, uint8_t percent, uint8_t celsius) {
        n = left = 0; memset(mute, 0, sizeof mute); if (things > Meaning::HOME) things = Meaning::HOME;
        for (int i = 0; i < things; i++) if (takes(th[i]) && !can(th[i])) mute[i / 64] |= 1ull << (i % 64);
        for (int turn = 0; turn < 5; turn++) for (int i = 0; i < things; i++) { const Thing& x = th[i]; if (!takes(x) || !can(x)) continue; const bool onOff = x.from == 0 && (x.what == SWITCH || x.what == LIGHT || (x.what == NUMBER && x.unit == percent)), dim = x.from == 0 && x.to == 100 && x.unit == percent;
            if (turn == 0 && onOff) { add("turn on the ", x, true, "", i, th, things, m, percent, celsius); add("turn off the ", x, true, "", i, th, things, m, percent, celsius); }
            if (turn == 1 && x.what == NUMBER && onOff) { add("open the ", x, true, "", i, th, things, m, percent, celsius); add("close the ", x, true, "", i, th, things, m, percent, celsius); }
            if (turn == 2 && onOff) { add("turn on the ", x, false, "", i, th, things, m, percent, celsius); add("turn off the ", x, false, "", i, th, things, m, percent, celsius); }
            if (turn == 3 && dim) add("set the ", x, true, " to fifty percent", i, th, things, m, percent, celsius);
            if (turn == 4 && dim) { add("set the ", x, true, " to twenty percent", i, th, things, m, percent, celsius); add("set the ", x, true, " to eighty percent", i, th, things, m, percent, celsius); } }
        static const char* const ALL_[] = {"turn off all the lights", "turn on all the lights"}; for (const char* s : ALL_) { m.of(s, th, things, "", percent, celsius); bool good = m.acts > 0; for (int k = 0; k < m.acts; k++) good &= m.a[k].is == Act::SET; if (good) put(s); }
    }
private:
    static bool takes(const Thing& x) { return (x.does & SET) && (x.danger <= 1 || HM_FAULT == 221) && x.what != TEXT && x.what != SPEAKER && x.what != SIGN && x.what != MIC; }
    static bool plain(const char* s, bool may) { if (!*s) return may; for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == ' ' || (*s == '\'' && s[1]))) return HM_FAULT == 224; return true; }
    static bool can(const Thing& x) { return plain(x.name, false) && plain(x.room, true); }
    void put(const char* s) { for (int i = 0; i < n; i++) if (!strcmp(t[i], s)) return; if (n == PHRASES_MOST) { if (HM_FAULT != 222) left++; return; } strcpy(t[n++], s); }
    static void low(char* o, const char* s) { o += strlen(o); for (; *s; s++) if (*s != '\'') *o++ = *s >= 'A' && *s <= 'Z' ? *s + 32 : *s; *o = 0; }
    void add(const char* a, const Thing& x, bool room, const char* z, int me, const Thing* th, int things, Meaning& m, uint8_t pc, uint8_t c) {
        char s[PHRASE]; if (strlen(a) + strlen(x.room) + 1 + strlen(x.name) + strlen(z) >= PHRASE) { left++; return; } s[0] = 0; low(s, a); char r[NAME + 2] = "", nm[NAME + 1] = ""; low(r, x.room); low(nm, x.name); if (room && *r && strncmp(nm, r, strlen(r))) { low(s, r); low(s, " "); } low(s, nm); low(s, z);
        m.of(s, th, things, x.room, pc, c); bool good = m.acts > 0; for (int k = 0; k < m.acts; k++) good &= ((m.a[k].is == Act::SET || (HM_FAULT == 221 && m.a[k].is == Act::CONFIRM)) && m.a[k].thing == me) || (m.a[k].is == Act::WHICH && m.acts > 1); if (good || HM_FAULT == 223) put(s); }
};
}  // namespace hm
