// keymap.h - which key makes which character on the computer the board is plugged into (D-56).
//
// A USB keyboard sends key positions; the computer's own layout makes the letters. The core types a US layout, so on a
// French computer Ctrl+A was Ctrl+Q and a password came out wrong. A Map says, for each of the 94 printable ASCII
// characters, the position and modifiers that type it there (text) and the key a shortcut with it presses (cut).
// No map means US: the old code runs untouched, byte for byte (tests/unit/test_keys.py, golden/keys_v5.json).
//
// Pure logic, no Arduino: the same header is compiled on the computer by the tests.
#pragma once
#include <stdint.h>
#include <string.h>

namespace km {

constexpr uint8_t FIRST = 33, N = 94;                  // '!'..'~'
constexpr uint8_t F_SHIFT = 1, F_ALTGR = 2, F_SPACE = 4, F_CAPS = 8;
// F_SPACE: an accent key - the character appears when Space follows. F_CAPS: Caps Lock works on this key like Shift.
struct Key { uint8_t u, f; };                          // u: USB usage, 0 when no key makes it
struct Map { Key text[N]; Key cut[N]; };               // cut: only F_SHIFT counts
constexpr uint16_t RAW = 0x100;                        // a usage, not a code for the core's press()
constexpr uint8_t LSHIFT = 0xE1, RSHIFT = 0xE5, RALT = 0xE6;
constexpr size_t HEX_LEN = 2 * N * 3;                  // as sent: usage (2 digits) and flags (1), text then cut

inline bool printable(uint8_t c) { return c >= FIRST && c < FIRST + N; }
inline const Key* text(const Map* m, uint8_t c) { return m && printable(c) ? &m->text[c - FIRST] : nullptr; }
inline const Key* cut(const Map* m, uint8_t c)  { return m && printable(c) ? &m->cut[c - FIRST] : nullptr; }

// Keys a keyboard has where characters are: letters, digits, punctuation, the extra European, Brazilian and Japanese ones.
inline bool usageOk(uint8_t u) {
    return (u >= 0x04 && u <= 0x27) || (u >= 0x2D && u <= 0x38) || u == 0x64 || u == 0x87 || u == 0x89;
}

// A table that could press something else than a character key, or gives two characters one key, is broken: refused
// whole. Two shortcuts letters on one key too: one of them would do the other's work.
inline bool sane(const Map& m) {
    int have = 0;
    for (int i = 0; i < N; i++) {
        const Key a = m.text[i], c = m.cut[i];
        if (a.u ? !usageOk(a.u) || a.f > 15 : a.f != 0) return false;
        if (c.u ? !usageOk(c.u) || c.f > F_SHIFT : c.f != 0) return false;
        have += (a.u != 0) + (c.u != 0);
        const bool letter = i + FIRST >= 'a' && i + FIRST <= 'z';
        for (int j = 0; j < i; j++) {
            const Key b = m.text[j], d = m.cut[j];
            if (a.u && a.u == b.u && ((a.f ^ b.f) & (F_SHIFT | F_ALTGR)) == 0) return false;
            if (letter && c.u && j + FIRST >= 'a' && c.u == d.u) return false;
        }
    }
    return have > 0;
}

inline int hex1(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

inline bool parse(const char* s, Map& m) {
    if (!s || strlen(s) != HEX_LEN) return false;
    for (int i = 0; i < 2 * N; i++, s += 3) {
        const int a = hex1(s[0]), b = hex1(s[1]), f = hex1(s[2]);
        if (a < 0 || b < 0 || f < 0) return false;
        Key* dst = i < N ? &m.text[i] : &m.cut[i - N];
        dst->u = (uint8_t)(a << 4 | b); dst->f = (uint8_t)f;
    }
    return sane(m);
}

// Shortcuts from the typing table alone (a layout chosen by hand): what a person would press there.
inline void cutsFromText(Map& m) {
    for (int i = 0; i < N; i++) {
        const Key t = m.text[i];
        const uint8_t c = (uint8_t)(i + FIRST);
        Key& k = m.cut[i];
        k = {0, 0};
        if (!t.u || (t.f & (F_ALTGR | F_SPACE))) continue;
        if (c >= 'A' && c <= 'Z') k = {m.text[c + 32 - FIRST].u, 0};
        else if (c >= '0' && c <= '9') k = {t.u, 0};      // French digits need Shift, their shortcuts do not
        else k = {t.u, (uint8_t)(t.f & F_SHIFT)};
    }
    // Zoom in is "=" on a US keyboard; where "=" needs Shift and "+" does not, the "+" key is the one people press.
    const Key plus = m.text['+' - FIRST];
    if ((m.cut['=' - FIRST].f & F_SHIFT) && plus.u && !plus.f) m.cut['=' - FIRST] = {plus.u, 0};
}

// The US table, from the core's own (bit 7: Shift), to see that a layout is US after all: then no map is used.
inline bool isUS(const Map& m, const uint8_t* us) {
    for (int i = 0; i < N; i++) {
        const uint8_t k = us[i + FIRST];
        if (m.text[i].u != (k & 0x7F) || ((m.text[i].f & ~F_CAPS) != ((k & 0x80) ? F_SHIFT : 0))) return false;
    }
    return true;
}

// Its shortcuts too: a layout can type like US and still move them (Dvorak with QWERTY shortcuts, the other way round).
inline bool cutsUS(const Map& m, const uint8_t* us) {
    for (int i = 0; i < N; i++) if (m.cut[i].u && m.cut[i].u != (us[i + FIRST] & 0x7F)) return false;
    return true;
}

inline uint32_t hash(const Map& m) {                   // FNV-1a: which layout a person confirmed
    uint32_t h = 2166136261u;
    for (int i = 0; i < N; i++) for (uint8_t b : {m.text[i].u, m.text[i].f}) { h ^= b; h *= 16777619u; }
    return h ? h : 1;
}

inline bool can(const Map* m, const char* s) {         // every printable ASCII character of s has a key
    for (; m && *s; s++) { const Key* k = text(m, (uint8_t)*s); if (k && !k->u) return false; }
    return true;
}

// The character a US key means with Shift held: what the on-screen keyboard's label says.
inline uint8_t usShift(uint8_t c) {
    if (c >= 'a' && c <= 'z') return c - 32;
    static const char from[] = "`1234567890-=[]\\;',./", to[] = "~!@#$%^&*()_+{}|:\"<>?";
    const char* p = c ? strchr(from, c) : nullptr;
    return p ? (uint8_t)to[p - from] : c;
}

// The board's keyboard, remembering which modifiers it has down - whoever pressed them (screen keys need to know).
template <class Base> class Tracked : public Base {
    uint8_t m = 0;
    uint16_t g = 0;
public:
    size_t press(uint8_t k)      { if (k >= 0x80 && k <= 0x87) m |= 1 << (k - 0x80); return Base::press(k); }
    size_t release(uint8_t k)    { if (k >= 0x80 && k <= 0x87) m &= ~(1 << (k - 0x80)); return Base::release(k); }
    size_t pressRaw(uint8_t k)   { if (k >= 0xE0 && k <= 0xE7) m |= 1 << (k - 0xE0); return Base::pressRaw(k); }
    size_t releaseRaw(uint8_t k) { if (k >= 0xE0 && k <= 0xE7) m &= ~(1 << (k - 0xE0)); return Base::releaseRaw(k); }
    void releaseAll()            { m = 0; g++; Base::releaseAll(); }
    uint8_t mods() const { return m; }
    uint16_t gen() const { return g; }                 // changes when everything was let go
    void down(uint16_t k) { if (k & RAW) pressRaw((uint8_t)k); else press((uint8_t)k); }
    void up(uint16_t k)   { if (k & RAW) releaseRaw((uint8_t)k); else release((uint8_t)k); }
};

// A layout the board knows without asking the computer (km_tables.h): typing only, shortcuts follow from it.
struct Builtin { const char* id; const char* name; uint8_t os; Key text[N]; };       // os: bits 1 << HostOS it is right on

// The on-screen keyboard: the label is what arrives. Each held key remembers the position and the modifiers it changed,
// so letting go undoes exactly that, also when the layout changed meanwhile.
struct Held { uint8_t c, u, added, lifted; };
struct Screen { Held h[8]; uint8_t n = 0; uint16_t gen = 0; };

// False when no key makes it there (nothing pressed).
template <class K> bool screenDown(Screen& s, K& kb, const Map* m, uint8_t c, bool caps) {
    if (s.gen != kb.gen()) { s.n = 0; s.gen = kb.gen(); }
    for (uint8_t i = 0; i < s.n; i++) if (s.h[i].c == c) return true;             // already down (a repeat)
    uint8_t mods = kb.mods();                                                      // what the person holds: without what our
    for (uint8_t i = 0; i < s.n; i++) mods = (mods & ~s.h[i].added) | s.h[i].lifted;   // keys added, with what they lifted
    if (mods & 0x40) { kb.press(c); return true; }                                 // AltGr held by the person: the position
    Held h{c, 0, 0, 0};
    uint8_t want = 0, sh = mods & 0x22;
    bool space = false;
    if (mods & 0x9D) {                                                             // Ctrl, Alt or the Windows/Cmd key: a shortcut
        const Key* k = cut(m, c);
        if (!k || !k->u) return false;
        h.u = k->u;
        want = sh || (k->f & F_SHIFT) ? F_SHIFT : 0;
    } else {
        const uint8_t ch = sh ? usShift(c) : c;
        const Key* k = text(m, ch);
        if (!k || !k->u) return false;
        h.u = k->u;
        want = k->f & (F_SHIFT | F_ALTGR);
        const bool letter = (ch | 32) >= 'a' && (ch | 32) <= 'z';
        if (caps && (k->f & F_CAPS) && !letter) want ^= F_SHIFT;                       // letters: Caps Lock does what it says
        space = k->f & F_SPACE;
    }
    for (uint8_t i = 0; i < s.n; i++)                   // two labels on one key there (German 7 and /): that key must come up first
        if (s.h[i].u == h.u) { screenUp(s, kb, s.h[i].c); break; }
    if (s.n >= sizeof s.h / sizeof s.h[0]) return false;
    if (sh && !(want & F_SHIFT)) { h.lifted = sh; if (sh & 0x02) kb.releaseRaw(LSHIFT); if (sh & 0x20) kb.releaseRaw(RSHIFT); }
    const uint8_t now = kb.mods();                      // another held key may have changed them: this one says how it needs them
    if (!(want & F_SHIFT) && !sh && (now & 0x20)) kb.releaseRaw(RSHIFT);
    if (!(want & F_ALTGR) && (now & 0x40)) kb.releaseRaw(RALT);
    if (sh && (want & F_SHIFT) && !(now & 0x22)) kb.pressRaw(sh & 0x02 ? LSHIFT : RSHIFT);
    if (!sh && (want & F_SHIFT)) { h.added |= 0x20; kb.pressRaw(RSHIFT); }
    if (want & F_ALTGR) { h.added |= 0x40; kb.pressRaw(RALT); }
    kb.pressRaw(h.u);
    s.h[s.n++] = h;
    if (space) { screenUp(s, kb, c); kb.press(' '); kb.release(' '); }
    return true;
}

// True when it was one of ours; false: the caller lets it go the old way.
template <class K> bool screenUp(Screen& s, K& kb, uint8_t c) {
    if (s.gen != kb.gen()) { s.n = 0; s.gen = kb.gen(); }
    for (uint8_t i = 0; i < s.n; i++) {
        if (s.h[i].c != c) continue;
        const Held h = s.h[i];
        s.h[i] = s.h[--s.n];
        kb.releaseRaw(h.u);
        uint8_t still = 0, lifted = 0;                  // another held key may still need what this one changed
        for (uint8_t j = 0; j < s.n; j++) { still |= s.h[j].added; lifted |= s.h[j].lifted; }
        if ((h.added & 0x20) && !(still & 0x20)) kb.releaseRaw(RSHIFT);
        if ((h.added & 0x40) && !(still & 0x40)) kb.releaseRaw(RALT);
        if ((h.lifted & 0x02) && !(lifted & 0x02)) kb.pressRaw(LSHIFT);
        if ((h.lifted & 0x20) && !(lifted & 0x20)) kb.pressRaw(RSHIFT);
        return true;
    }
    return false;
}

// The person let go of a modifier while a key held it lifted: it must not come back.
inline void screenModUp(Screen& s, uint8_t bit) { for (uint8_t i = 0; i < s.n; i++) s.h[i].lifted &= ~bit; }

}  // namespace km
