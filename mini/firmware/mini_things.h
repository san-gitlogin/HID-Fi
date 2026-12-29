// What this Mini is and has: a microphone (INMP441), a button, its blue light, and the sign (sign.h) that shares the light.
#pragma once
#include "link.h"
#include "sign.h"
#include "things.h"
namespace home {
using namespace hm;
#ifdef MINI_BENCH
constexpr int LAMPS = 8, HAVE = 11;  // the automatic tests speak to a home of eight things on one board (E18)
#else
constexpr int LAMPS = 1, HAVE = 4;
#endif
constexpr int SIGN_NO = LAMPS, MIC_NO = LAMPS + 1, BUTTON_NO = LAMPS + 2;
static Thing things[HAVE];
static int32_t is[HAVE];
static Sign shown;
static Target orders;  // proves and counts what the home's HID-Fis want from it
static uint32_t lastNum = 0, lastTold = 0;
static void (*micSet)(bool) = nullptr;

static void thing(int no, uint8_t what, uint8_t does, const char* name, int from = 0, int to = 1, uint8_t danger = 0,
                  uint8_t unit = 0, int8_t scale = 0, int step = 1) {
    Thing& t = things[no];
    t = Thing();
    t.no = no;
    t.what = what;
    t.does = does;
    t.from = from;
    t.to = to;
    t.danger = danger;
    t.unit = unit;
    t.scale = scale;
    t.step = step;
    t.most_s = danger == 3 ? 60 : 0;
    strcpy(t.name, name);
    is[no] = does & SET ? from : 0;
}
// mic: is there a microphone at all; listens: it is not muted. -> how many things there are; nothing is said of one that is not
// there.
static int describe(bool mic, bool listens) {
#ifdef MINI_BENCH
    thing(0, LIGHT, 7, "Kitchen light", 0, 100, 1, 1);
    thing(1, LIGHT, 7, "Bedroom light", 0, 1, 1);
    thing(2, SWITCH, 7, "Bedroom fan", 0, 1, 1);
    thing(3, NUMBER, 7, "Bedroom curtain", 0, 100, 1, 1, 0, 5);
    thing(4, NUMBER, 7, "Heating", 160, 240, 1, 2, -1, 5);
    thing(5, SWITCH, 7, "Front door", 0, 1, 3);
    thing(6, SWITCH, 7, "Water pump", 0, 1, 2);
    thing(7, NUMBER, READ, "Kitchen temperature", -400, 1250, 0, 2, -1);
#else
    thing(0, LIGHT, 7, "Light", 0, 100, 1, 1);
#endif
    things[SIGN_NO] = Sign::thing(SIGN_NO);
    is[SIGN_NO] = 0;
    thing(MIC_NO, MIC, 7, "Microphone");
    is[MIC_NO] = listens;
    thing(BUTTON_NO, BUTTON, TELLS, "Button");
    if (!mic) {  // the button takes its place in the list, not its number
        things[MIC_NO] = things[BUTTON_NO];
        return HAVE - 1;
    }
    return HAVE;
}
static int count = HAVE;
static void start(uint16_t node, uint64_t fresh, uint32_t now) {
    orders = Target();
    for (auto& k : orders.key) k = 1;
    orders.start(node, fresh, now);
    lastNum = lastTold = 0;
}
// f: proven by wire.h already. true: `a` goes back. The same order again gets the same answer; 255: that was long ago.
static bool take(Frame f, uint32_t now, Frame& a) {
    if (f.core != orders.id) return false;
    f.tag = sign(1, f);
    if (f.type == HELLO) {
        a = orders.here(f, now);
        return true;
    }
    bool act = false;
    const bool answer = orders.take(f, now, act, a);
    if (act) {
        int at;
        int32_t v;
        const Told t = may(things, count, f.body, at, v);
        if (t == DID) {
            const Thing& x = things[at];
            if (x.what == SIGN) shown.set(v, now);
            if (x.what == MIC && micSet) micSet(v);
            is[x.no] = v;
        }
        lastNum = f.num;
        lastTold = t;
    }
    if (answer && a.type == DONE) a.body = f.num == lastNum ? lastTold : 255;
    return answer;
}
}  // namespace home
