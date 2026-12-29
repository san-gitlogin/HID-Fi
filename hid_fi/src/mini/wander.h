// A Mini that is carried from room to room speaks to the HID-Fi that it reaches well, not to the one that it reached well an hour
// ago. Plain C++, on the Mini. Without this it would stay with the first one until not one word gets through any more.
//
// Every proven answer says how strongly it was heard. The rules (each has a planted fault that wander_sim.cpp has to catch):
//  - 285 it goes only to one that is clearly better: halfway between two it does not run to and fro;
//  - 286 never in the middle of a sentence or a press: what was begun ends where it began;
//  - 287 one weak answer is nothing (a door, a hand, a person walking by): the smoothed strength counts;
//  - 288 what was heard of another one a while ago is worth nothing;   291 and one good answer is luck: it asks a second time;
//  - 289 as long as it is heard well it asks nobody: a home of Minis that lie on their shelves stays quiet;
//  - 290 what got no answer counts as very weak: a wall that swallows everything sends no weak signal, it sends none.
#pragma once
#include <stdint.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
struct Wander {
    static constexpr int N = 8;                                    // HID-Fis of a home
    static constexpr float WEAK = -72, BETTER = 9, NOTHING = -96;  // dBm, dB, dBm
    static constexpr uint32_t ASK_MS = 4000, ASK_MOST_MS = 120000, FRESH_MS = 25000, AGAIN = 1000;
    struct One {
        float level = 0;
        uint32_t at = 0;
        uint8_t times = 0;  // answers in a row, none older than FRESH_MS
        bool any = false;
    } one[N];
    uint32_t asked = 0, wait = ASK_MS;
    uint8_t turn = 0;
    void put(int i, float dbm, uint32_t now) {
        if (i < 0 || i >= N) return;
        One& o = one[i];
        const bool old = !o.any || now - o.at > FRESH_MS;
        o.level = old || HM_FAULT == 287 ? dbm : o.level + (dbm - o.level) * .25f;
        o.times = old ? 1 : o.times < 9 ? o.times + 1 : 9;
        o.at = now;
        o.any = true;
    }
    void answered(int i, int dbm, uint32_t now) { put(i, (float)dbm, now); }
    void silent(int i, uint32_t now) {
        if (HM_FAULT != 290) put(i, NOTHING, now);
    }
    bool weak(int with) const { return one[with].any && one[with].level < WEAK; }
    // Whom to ask how well it is heard, or -1. n: HID-Fis of the home; with: the one it speaks to
    int ask(int with, int n, uint32_t now) {
        if (n < 2 || with < 0 || with >= N || n > N) return -1;
        if (!weak(with) && HM_FAULT != 289) {
            wait = ASK_MS;
            return -1;
        }
        for (int i = 0; i < n; i++)  // that one sounds good: once more, soon
            if (i != with && one[i].any && one[i].times == 1 && now - one[i].at < FRESH_MS &&
                one[i].level > one[with].level + BETTER && now - asked >= AGAIN) {
                asked = now ? now : 1;
                return i;
            }
        if (asked && now - asked < wait) return -1;
        asked = now ? now : 1;
        if (++turn >= n) turn = 0;
        if (turn == with && ++turn >= n) turn = 0;
        // It is weak everywhere, and stays so: seldom, that costs the home's air
        if (turn <= 1) wait = wait * 3 / 2 < ASK_MOST_MS ? wait * 3 / 2 : ASK_MOST_MS;
        return turn;
    }
    // Where to go now: `with` when it stays. busy: a sentence or a press is under way
    int go(int with, int n, bool busy, uint32_t now) {
        if (with < 0 || with >= N || n > N || (busy && HM_FAULT != 286) || !one[with].any) return with;
        if (!weak(with) && HM_FAULT != 285) return with;
        int best = with;
        float most = one[with].level + (HM_FAULT == 285 ? 0 : BETTER);
        for (int i = 0; i < n; i++)
            if (i != with && one[i].any && (now - one[i].at < FRESH_MS || HM_FAULT == 288) &&
                (one[i].times > 1 || HM_FAULT == 291) && one[i].level > most) {
                best = i;
                most = one[i].level;
            }
        if (best != with) wait = ASK_MS;
        return best;
    }
};
}  // namespace hm
