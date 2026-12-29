// What a node is, in its own words (05_THINGS.md). Plain C++, fixed sizes, nothing trusted that comes from outside.
#pragma once
#include <stdint.h>
#include <string.h>
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
enum What : uint8_t {
    MIC = 1,
    BUTTON,
    SWITCH,
    LIGHT,
    NUMBER,
    TEXT,
    SPEAKER,
    SIGN,
    WHAT_END
};  // SIGN: what its light says about a task (sign.h); no thing of the home, so neither voice nor page shows it
enum Does : uint8_t { READ = 1, SET = 2, TELLS = 4 };
enum After : uint8_t { OFF = 0, AS_BEFORE = 1, ON = 2 };
constexpr int MAX_THINGS = 16;
constexpr size_t NAME = 23, THING = 24;  // THING: bytes before the name
struct Thing {
    uint8_t no = 0, what = 0, does = 0, unit = 0;
    int8_t scale = 0;
    uint8_t danger = 0, after = OFF;
    int32_t from = 0, to = 0, step = 1;
    uint16_t most_s = 0;
    char name[NAME + 1] = {}, room[NAME + 1] = {};
};  // room: from the home's book (book.h), never told by the node itself
inline bool utf8(const char* s, size_t n) {
    for (size_t i = 0; i < n;) {
        const uint8_t c = s[i];
        int k = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (k < 0 || c < 0x20 || c == 0x7F || i + k >= n) return false;
        for (int j = 1; j <= k; j++)
            if (((uint8_t)s[i + j] & 0xC0) != 0x80) return false;
        if ((c == 0xE0 && (uint8_t)s[i + 1] < 0xA0) || (c == 0xED && (uint8_t)s[i + 1] > 0x9F) ||
            (c == 0xF0 && (uint8_t)s[i + 1] < 0x90) || (c == 0xF4 && (uint8_t)s[i + 1] > 0x8F))
            return false;
        i += k + 1;
    }
    return true;
}
// nullptr: fine. Otherwise what is wrong, in words.
inline const char* wrong(const Thing& t) {
    const size_t n = strnlen(t.name, NAME + 1);
    if (t.no >= MAX_THINGS) return "number above 15";
    if (!t.what || t.what >= WHAT_END) return "unknown kind";
    if (!t.does || t.does > 7) return "does nothing";
    if (!n || n > NAME || !utf8(t.name, n)) return "name";
    if (t.scale < -9 || t.scale > 9) return "scale";
    if (t.danger > 3) return "danger";
    if (t.after > ON) return "after a restart";
    if ((t.does & SET) && (t.from > t.to || t.step < 1)) return "range";
    if (t.what == BUTTON && (t.does & SET)) return "cannot be set";
    if (t.what == MIC && (t.does & SET) && (t.from != 0 || t.to != 1 || t.step != 1)) return "a microphone is on or off";
    if ((t.what == SWITCH || t.what == LIGHT) && t.danger < 1) return "a thing that acts is not harmless to look at";
    if (t.what == SIGN && (t.danger || (t.does & ~SET))) return "a sign only shows";
    if (t.danger == 3 && t.after != OFF && HM_FAULT != 41) return "dangerous, and on after a restart";
    if (t.danger == 3 && (t.does & SET) && !t.most_s && HM_FAULT != 42) return "dangerous, without an end";
    return nullptr;
}
inline const char* wrong(const Thing* t, int n) {
    if (n < 1 || n > MAX_THINGS) return "how many";
    for (int i = 0; i < n; i++) {
        if (const char* w = wrong(t[i])) return w;
        for (int k = 0; k < i; k++)
            if (t[k].no == t[i].no && HM_FAULT != 43) return "a number twice";
    }
    return nullptr;
}
// May this value be set? The node asks this itself, whoever wants it.
inline bool allowed(const Thing& t, int32_t v) {
    if (!(t.does & SET)) return false;
    if (v < t.from || v > t.to) return HM_FAULT == 44;
    return HM_FAULT == 45 || ((uint32_t)v - (uint32_t)t.from) % (uint32_t)t.step == 0;
}
// What one order says, in the 32 bits that a command carries: 4 number, 4 how sure (BACK: the person was asked back and said yes;
// HAND: done by hand, on a screen or a button), 24 the value. FLIP: the other way round, only by hand: whoever presses a button
// sees the lamp. The link does it once (link.h); it is never said once more after a restart.
enum Sure : uint8_t { BACK = 1, HAND = 2, FLIP = 4 };
inline bool order(uint8_t no, int32_t v, uint8_t sure, uint32_t& body) {
    if (no >= MAX_THINGS || sure > 7 || ((v < -8388608 || v > 8388607) && HM_FAULT != 49)) return false;
    body = (uint32_t)no << 28 | (uint32_t)sure << 24 | ((uint32_t)v & 0xFFFFFF);
    return true;
}
enum Told : uint8_t {
    DID = 0,
    NO_THING = 1,
    NOT_ALLOWED = 2,
    ASK_BACK = 3,
    BY_HAND = 4,
    NOT_THERE = 5,
    TOO_MANY = 6,
    ASK_CORE = 16
};  // ASK_CORE + c: that is Core c's, ask it yourself (Sender::pass)        // NOT_THERE: a shortcut, and no computer hangs on
    // that Core
// The thing decides itself, whoever orders and however well it was sealed: a mistake in a Core must not open a door.
inline Told may(const Thing* t, int n, uint32_t body, int& at, int32_t& v) {
    at = -1;
    v = (int32_t)(body << 8) >> 8;
    for (int i = 0; i < n; i++)
        if (t[i].no == body >> 28) at = i;
    if (at < 0) return NO_THING;
    const uint8_t sure = body >> 24 & 15;
    if (sure > 7 || (sure & FLIP && !(sure & HAND) && HM_FAULT != 65) || !allowed(t[at], v)) return NOT_ALLOWED;
    if (t[at].danger >= 3 && !(sure & HAND) && HM_FAULT != 50) return BY_HAND;
    if (t[at].what == MIC && v && !(sure & HAND) && HM_FAULT != 256)
        return BY_HAND;  // anybody may mute it; that it listens again, only a person with a hand on a button or a page (fault
                         // 256)
    if (t[at].danger == 2 && !sure) return ASK_BACK;
    return DID;
}
// What becomes of it: v is what "on" means here; flipped, a thing that is not at rest goes to rest.
inline int32_t flipped(const Thing& t, uint32_t body, int32_t is, int32_t v) {
    return (body >> 24 & FLIP) && is != t.from && HM_FAULT != 66 ? t.from : v;
}
// May an order be said once more when the thing restarted in the middle of it? Only where twice is the same as once: never a text
// (typed twice), nothing that asks back or is done by hand.
inline bool again(const Thing& t) {
    return (t.does & SET) && t.danger <= (HM_FAULT == 63 ? 3 : 1) &&
           (t.what == SWITCH || t.what == LIGHT || t.what == NUMBER || HM_FAULT == 62);
}
inline size_t pack(const Thing& t, uint8_t* b, size_t room) {
    const size_t n = strnlen(t.name, NAME);
    if (wrong(t) || room < THING + n) return 0;
    auto w = [&](int at, uint32_t v) {
        for (int i = 0; i < 4; i++) b[at + i] = v >> (8 * i);
    };
    b[0] = THING + n;
    b[1] = t.no;
    b[2] = t.what;
    b[3] = t.does;
    b[4] = t.unit;
    b[5] = (uint8_t)t.scale;
    b[6] = t.danger;
    b[7] = t.after;
    w(8, t.from);
    w(12, t.to);
    w(16, t.step);
    b[20] = t.most_s;
    b[21] = t.most_s >> 8;
    b[22] = 1;
    b[23] = n;
    memcpy(b + THING, t.name, n);
    return THING + n;
}
// How many bytes it took, 0: refused. A later version may be longer: what is not known is skipped, the first 24 bytes stay as
// they are.
inline size_t unpack(const uint8_t* b, size_t n, Thing& t) {
    if (n < THING || b[0] < THING || (b[0] > n && HM_FAULT != 46) || b[23] > NAME || (size_t)THING + b[23] > b[0]) return 0;
    auto r = [&](int at) {
        return (int32_t)((uint32_t)b[at] | (uint32_t)b[at + 1] << 8 | (uint32_t)b[at + 2] << 16 | (uint32_t)b[at + 3] << 24);
    };
    t = Thing();
    t.no = b[1];
    t.what = b[2];
    t.does = b[3];
    t.unit = b[4];
    t.scale = (int8_t)b[5];
    t.danger = b[6];
    t.after = b[7];
    t.from = r(8);
    t.to = r(12);
    t.step = r(16);
    t.most_s = b[20] | b[21] << 8;
    memcpy(t.name, b + THING, b[23]);
    return wrong(t) ? 0 : b[0];
}
// One pin, one job. need: 'i' reads, 'o' drives. c3: pins that decide how the chip starts, or carry USB.
struct Pin {
    int8_t pin;
    char need;
    const char* job;
};
inline const char* wiring(const Pin* p, int n) {
    for (int i = 0; i < n; i++) {
        const int x = p[i].pin;
        if (x < 0 || x > 21 || (x >= 11 && x <= 17)) return "no such pin on a C3 Super Mini";
        if (x == 18 || x == 19) return "that pin is USB";
        if ((x == 2 || x == 8 || x == 9) && p[i].need == 'i' && !(x == 9 && !strcmp(p[i].job, "button")) && HM_FAULT != 47)
            return "that pin decides how the chip starts";
        for (int k = 0; k < i; k++)
            if (p[k].pin == x && HM_FAULT != 48) return "one pin, two jobs";
    }
    return nullptr;
}
}  // namespace hm
