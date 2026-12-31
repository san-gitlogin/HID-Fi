// From written words to what the home shall do, draft 0 (English). Plain C++, no memory of its own, the same on a Core and in the
// Companion.
//
// The rule that makes it safe: something is only done when EVERY word of the request is understood. A word that nobody expected
// means: this was not (only) a command, so ask, do not guess.
//  - "not", "if", "when", "in ten minutes", "until" anywhere: nothing is done at all. Doing it now would be the opposite of what
//  was said;
//  - a spoken request only ever sets a value, it never turns "the other way round": heard twice it does the same (home.h);
//  - two things that fit: the one in the room of the Mini that heard it, otherwise ask which;
//  - three things a speech model writes for a soft voice are read as what was said (E20): "Turned on ...", "Said / sent the ..."
//  (set), "Closer ..." as the very first word, "20, 1" (somebody thinks before the one), "the light in the bedroom fan" (a whole
//  name after "in": "and"), "for 40 %";
//  - danger 2 (things.h) asks back, danger 3 (doors, heat, mains) is never done by voice: a television can speak.
#pragma once
#include "things.h"
namespace hm {
struct Act {
    enum Is : uint8_t { SET, READ, CONFIRM, NEVER, WHICH, RANGE, LATER, UNKNOWN } is = UNKNOWN;
    int16_t thing = -1;
    int32_t value = 0;
};  // thing: place in the list, not its number. WHICH: one Act for each that fits
struct Meaning {
    static constexpr int WORDS = 40, LONG = 23, ACTS = 64, HOME = 200;
    char w[WORDS][LONG + 1];
    bool ends[WORDS];
    int n = 0;
    Act a[ACTS];
    int acts = 0;
    bool torn = false, more = false;
    static bool in(const char* x, const char* list) {
        const size_t k = strlen(x);
        if (!k) return false;
        for (const char* p = list; (p = strstr(p, x)); p += k)
            if ((p == list || p[-1] == ' ') && (!p[k] || p[k] == ' ')) return true;
        return false;
    }
    // letters of every script are letters; ' goes away: don't -> dont. false: too long to be a command
    bool cut(const char* s) {
        n = 0;
        int k = 0;
        bool any = false;
        auto done = [&] {
            if (k) {
                w[n][k] = 0;
                ends[n] = false;
                n++;
                k = 0;
            }
        };
        for (; *s; s++) {
            const uint8_t c = *s;
            const bool dot = c == '.' && s[1] >= '0' && s[1] <= '9' && k && w[n][k - 1] >= '0' && w[n][k - 1] <= '9';
            if (c == '\'' || (c == 0xE2 && (uint8_t)s[1] == 0x80 && (uint8_t)s[2] == 0x99)) {
                if (c != '\'') s += 2;
                continue;
            }
            if (c == '%') {
                done();
                if (n >= WORDS) return false;
                strcpy(w[n], "percent");
                ends[n++] = false;
                if (n >= WORDS) return false;
                continue;
            }
            if (c == 0xC2 && (uint8_t)s[1] == 0xB0) {
                done();
                if (n >= WORDS) return false;
                strcpy(w[n], "degrees");
                ends[n++] = false;
                s++;
                if ((s[1] | 32) == 'c' && !(s[2] >= 'a' && s[2] <= 'z')) s++;
                if (n >= WORDS) return false;
                continue;
            }
            if (c >= 0x80 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || dot) {
                if (n >= WORDS || k >= LONG) return false;
                w[n][k++] = c >= 'A' && c <= 'Z' ? c + 32 : c;
                any = true;
                continue;
            }
            if (c == '-' && k && w[n][k - 1] >= '0' && w[n][k - 1] <= '9') return false;  // 5-10: a range, no command
            if (c == '-' && s[1] >= '0' && s[1] <= '9' && !k) {
                if (n >= WORDS) return false;
                w[n][k++] = '-';
                continue;
            }
            done();
            if ((c == '.' || c == '!' || c == '?' || c == ';') && n) ends[n - 1] = true;
        }
        done();
        return any;
    }
    // a number in digits or words, in tenths. from: moves behind it
    bool number(int& i, int to, int32_t& tenths) const {
        static const char* ONE[] = {"zero",     "one",     "two",     "three",     "four",     "five",    "six",
                                    "seven",    "eight",   "nine",    "ten",       "eleven",   "twelve",  "thirteen",
                                    "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
        static const char* TEN[] = {"twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};
        const char* p = w[i];
        const bool minus = *p == '-';
        if (minus) p++;
        if (*p >= '0' && *p <= '9') {
            int32_t v = 0;
            int d = 0;
            for (; *p >= '0' && *p <= '9'; p++)
                if ((v = v * 10 + *p - '0') > 100000) return false;
            if (*p == '.') {
                p++;
                d = *p++ - '0';
            }
            if (*p) return false;
            i++;
            if (v >= 20 && v <= 90 && v % 10 == 0 && !strchr(w[i - 1], '.') && !ends[i - 1] && i < to && w[i][0] >= '1' &&
                w[i][0] <= '9' && (!w[i][1] || HM_FAULT == 156)) {
                v += w[i][0] - '0';
                i++;
            }
            tenths = (v * 10 + d) * (minus ? -1 : 1);
            return true;
        }
        for (int k = 0; k < 20; k++)
            if (!strcmp(w[i], ONE[k])) {
                i++;
                if (k == 1 && i < to && !strcmp(w[i], "hundred")) {
                    i++;
                    k = 100;
                }
                tenths = k * 10;
                return true;
            }
        for (int k = 0; k < 8; k++)
            if (!strcmp(w[i], TEN[k])) {
                int v = (k + 2) * 10;
                i++;
                if (i < to)
                    for (int m = 1; m < 10; m++)
                        if (!strcmp(w[i], ONE[m])) {
                            v += m;
                            i++;
                            break;
                        }
                tenths = v * 10;
                return true;
            }
        if (!strcmp(w[i], "hundred") || !strcmp(w[i], "half")) {
            tenths = w[i][1] == 'u' ? 1000 : 500;
            i++;
            return true;
        }
        return false;
    }
    bool half(int i, int to) const {
        return HM_FAULT != 152 && i + 2 < to && !strcmp(w[i], "and") && in(w[i + 1], "a the") && !strcmp(w[i + 2], "half");
    }  // "21 and a half"
    static bool same(const char* x, const char* y) {
        const size_t a = strlen(x), b = strlen(y);
        if (a == b) return !strcmp(x, y);
        return a > 2 && b > 2 && ((a == b + 1 && x[b] == 's') || (b == a + 1 && y[a] == 's')) && !strncmp(x, y, a < b ? a : b);
    }
    static const char* plain(const char* x) {
        return in(x, "lamp lamps bulb bulbs lights") ? "light" : in(x, "curtains blinds blind") ? "curtain" : x;
    }
    static bool named(const Thing& t, const char* x) {  // is x a word of its name, or of its kind?
        if (t.what == SIGN && HM_FAULT != 254) return false;
        x = plain(x);
        if (t.what == MIC) return of_(t.name, x);  // only by its own name: "turn off the kitchen" is not about its microphone
        if (t.what == LIGHT && !strcmp(x, "light")) return true;
        return (*t.room && of_(t.room, x)) || of_(t.name, x);
    }
    static bool of_(const char* name, const char* x) {
        char o[NAME + 1];
        int k = 0;
        for (const char* p = name;; p++) {
            const char c = *p;
            if (c && c != ' ' && c != '-') {
                if (c != '\'') o[k++] = c >= 'A' && c <= 'Z' ? c + 32 : c;
                continue;
            }
            o[k] = 0;
            if (k && same(plain(o), x)) return true;
            k = 0;
            if (!c) return false;
        }
    }
    // was every word of its own name said? "The reading lamp", when there is a lamp and a reading lamp in the room
    static bool all_(const Thing& t, const char* const* said, int k) {
        char o[NAME + 1];
        int z = 0;
        for (const char* p = t.name;; p++) {
            const char c = *p;
            if (c && c != ' ' && c != '-') {
                if (c != '\'') o[z++] = c >= 'A' && c <= 'Z' ? c + 32 : c;
                continue;
            }
            o[z] = 0;
            if (z) {
                bool hit = false;
                for (int i = 0; i < k; i++) hit |= same(plain(o), plain(said[i]));
                if (!hit) return false;
            }
            z = 0;
            if (!c) return true;
        }
    }
    static int words(const char* s) {
        int k = 0;
        for (bool was = false; *s; s++) {
            const bool l = *s != ' ' && *s != '-';
            k += l && !was;
            was = l;
        }
        return k;
    }
    static bool toValue(const Thing& t, int32_t tenths, int32_t& v) {
        int64_t x = tenths;
        int e = t.scale + 1;
        for (; e > 0; e--) {
            if (x % 10) return false;
            x /= 10;
        }
        for (; e < 0; e++)
            if ((x *= 10) > INT32_MAX || x < INT32_MIN) return false;
        v = (int32_t)x;
        return true;
    }
    // the whole name of a thing that can be set, word by word from i on: how many words, or 0
    int whole(const Thing& t, int i) const {
        if (!(t.does & SET)) return 0;
        const int r = *t.room ? run(t.room, i) : 0, w = run(t.name, i + r);
        return w ? r + w : 0;
    }
    int run(const char* name, int i) const {
        char o[NAME + 1];
        int k = 0, m = 0;
        for (const char* p = name;; p++) {
            const char c = *p;
            if (c && c != ' ' && c != '-') {
                if (c != '\'') o[k++] = c >= 'A' && c <= 'Z' ? c + 32 : c;
                continue;
            }
            o[k] = 0;
            if (k) {
                if (i + m >= n || !same(plain(o), plain(w[i + m])) || (m && ends[i + m - 1])) return 0;
                m++;
            }
            k = 0;
            if (!c) return m;
        }
    }
    void mend(const Thing* t, int things) {
        for (int i = 0; i < (HM_FAULT == 153 ? n : n ? 1 : 0); i++) {
            if (!strcmp(w[i], "turned"))
                strcpy(w[i], "turn");
            else if (!strcmp(w[i], "opened"))
                strcpy(w[i], "open");
            else if (in(w[i], "closed closer"))
                strcpy(w[i], "close");
            else if (in(w[i], "said sent sat"))
                strcpy(w[i], "set");
        }
        for (int i = 1; i + 1 < n; i++)
            if (!strcmp(w[i], "in") && !ends[i - 1]) {
                const int j = i + 1 + in(w[i + 1], "the a my our");
                bool full = false;
                for (int k = 0; j < n && k < things && k < HOME; k++)
                    full |= whole(t[k], j) > 1 || (HM_FAULT == 154 && named(t[k], w[j]));
                if (full) strcpy(w[i], "and");
            }
    }
    void add(Act::Is is, int thing = -1, int32_t v = 0) {
        if (acts == ACTS) {
            more = true;
            return;
        }
        {
            a[acts].is = is;
            a[acts].thing = thing;
            a[acts++].value = v;
        }
    }
    // room: where the Mini stands that heard it, or "". -> how many Acts. 0: this was no command
    int of(const char* text, const Thing* t, int things, const char* room, uint8_t percent, uint8_t celsius) {
        acts = 0;
        torn = more = false;
        if (!cut(text)) return 0;
        mend(t, things);
        int from = 0;
        char verb = 0;
        for (int i = 0; i < n; i++)
            if (in(w[i], "not dont doesnt didnt never cannot cant wont shouldnt without except but instead unless nobody") &&
                HM_FAULT != 141)
                return 0;
        for (int i = 0; i < n; i++)
            if (in(w[i], "if when until till after before later while once every minute minutes second seconds hour hours "
                         "tomorrow tonight morning evening oclock am pm soon") &&
                HM_FAULT != 142) {
                add(Act::LATER);
                return acts;
            }
        for (int i = 0; i <= n; i++) {
            const bool cutHere = i == n || (in(w[i], "and then also") && !half(i, n)) || (i && ends[i - 1]);
            if (!cutHere || i < from) continue;
            if (i > from) {
                const int was = acts;
                const bool own = starts(from, i), known = clause(from, i, t, things, room, percent, celsius, verb);
                if (!known) {
                    if (!was) return 0;
                    add(Act::UNKNOWN);
                }
                // a rest that has no verb of its own and is not understood belongs to what was said before it: "21 and the app
                // degrees" is not 21
                if (was && !own && HM_FAULT != 151)
                    for (int k = was; k < acts; k++)
                        if (a[k].is == Act::UNKNOWN) torn = true;
            }
            if (i < n && ends[i ? i - 1 : 0] && i) verb = 0;
            from = i < n && in(w[i], "and then also") ? i + 1 : i;
        }
        bool does = false;
        for (int k = 0; k < acts; k++) does |= a[k].is == Act::SET || a[k].is == Act::CONFIRM;
        if (more && HM_FAULT != 158) {
            acts = 0;
            add(Act::UNKNOWN);
        }  // more than I can keep: half of "all the lights" is not what was said
        if (torn && does && HM_FAULT != 150) {
            acts = 0;
            add(Act::UNKNOWN);
        }  // "turn on and off the light": the half that can be understood is not what was meant
        return acts;
    }
    bool starts(int i, int to) const {
        for (; i < to; i++)
            if (in(w[i], "turn switch put set make change dim open raise close shut lower")) return true;
        return false;
    }
    // one request. verb: goes over to the next ("the light and the fan"): + on, - off, = to a number. false: no command at all
    bool clause(int i, int to, const Thing* t, int things, const char* room, uint8_t percent, uint8_t celsius, char& verb) {
        const bool ask = in(w[i], "is are what whats how");
        bool said = false, all = false, everything = false, on = false, off = false, num = false, pct = false, deg = false;
        int32_t x = 0;
        const char* o[WORDS];
        int k = 0;
        bool begun = false;
        if (ask) i++;
        while (i < to) {
            const char* q = w[i];
            int32_t y;
            if (!begun && in(q, "please can could would will you hey hi esp okay ok now just so well i want to need like id lets "
                                "let us me go ahead kindly")) {
                i++;
                continue;
            }
            if (in(q, "turn switch put set make change dim")) {
                if (begun && said) return false;
                said = begun = true;
                i++;
                continue;
            }
            if (in(q, "open raise")) {
                on = said = begun = true;
                i++;
                continue;
            }
            if (in(q, "close shut lower")) {
                off = said = begun = true;
                i++;
                continue;
            }
            if (!strcmp(q, "on")) {
                on = begun = true;
                i++;
                continue;
            }
            if (!strcmp(q, "off")) {
                off = begun = true;
                i++;
                continue;
            }
            if (!strcmp(q, "everything")) {
                everything = begun = true;
                i++;
                continue;
            }
            if (in(q, "all every both")) {
                all = begun = true;
                i++;
                continue;
            }
            if (number(i, to, y)) {
                if (half(i, to)) {
                    y += y < 0 ? -5 : 5;
                    i += 3;
                }
                if (num) return false;
                num = begun = true;
                x = y;
                continue;
            }
            if (!strcmp(q, "percent")) {
                pct = true;
                i++;
                continue;
            }
            if (in(q, "degrees degree celsius")) {
                deg = true;
                i++;
                continue;
            }
            if (!strcmp(q, "for")) {
                int z = i + 1;
                if (z < to && number(z, to, y) && ((z < to && in(w[z], "percent degrees degree celsius")) || HM_FAULT == 155)) {
                    i++;
                    continue;
                }
            }
            if (in(q, "the a my our your this in of to at please now it is there currently")) {
                i++;
                continue;
            }
            begun = true;
            o[k++] = q;
            i++;
        }
        if ((pct || deg) && !num) return false;
        if ((on && off) || (num && off) || (pct && deg)) {
            add(Act::UNKNOWN);
            return true;
        }
        if (everything) {
            // "Turn everything off": every lamp and switch that does no harm. Not on, and nothing that asks for a yes (316, 317)
            int n = 0;
            for (int j = 0; j < things && off && !k && !num && !ask; j++)
                if ((t[j].what == LIGHT || t[j].what == SWITCH) && t[j].does & SET && !t[j].from && (t[j].danger < 2 || HM_FAULT == 316))
                    add(Act::SET, j, HM_FAULT == 317 ? t[j].to : 0), n++;
            if (!n) add(Act::UNKNOWN);
            return true;
        }
        if (said && !k) torn = true;
        const char v = num ? '=' : on ? '+' : off ? '-' : said ? 0 : verb;
        if (!ask && !v) {
            if (said) {
                add(Act::UNKNOWN);
                return true;
            }
            return false;
        }
        int fit[HOME], f = 0, exact = -1, ex = 0;
        const bool known = k > 0 && things <= HOME;
        for (int j = 0; known && j < things; j++) {
            if (!(t[j].does & (ask ? READ : SET))) continue;
            int hit = 0;
            for (int m = 0; m < k; m++) hit += named(t[j], o[m]);
            if (hit == k || (HM_FAULT == 143 && hit)) {
                fit[f++] = j;
                if (HM_FAULT == 157 ? k >= words(t[j].name) : all_(t[j], o, k)) exact = j, ex++;
            }
        }
        if (!f) {
            if (!said && !ask && !verb) return false;
            add(Act::UNKNOWN);
            return true;
        }  // "the show is on": no command. "turn on the show": one, but of what?
        if (!ask) verb = v;
        if (f > 1 && !all && ex == 1) fit[0] = exact, f = 1;
        if (f > 1 && !all && room && *room) {
            int g = 0, last = 0;
            for (int j = 0; j < f; j++) {
                char r[NAME + 1];
                int c = 0;
                bool here = true;
                for (const char* p = room;; p++) {
                    if (*p && *p != ' ' && c < (int)NAME) {
                        r[c++] = *p >= 'A' && *p <= 'Z' ? *p + 32 : *p;
                        continue;
                    }
                    r[c] = 0;
                    if (c && !named(t[fit[j]], r)) here = false;
                    c = 0;
                    if (!*p) break;
                }
                if (here) g++, last = fit[j];
            }
            if (g == 1 && HM_FAULT != 149) fit[0] = last, f = 1;
        }
        if (f > 1 && !all && HM_FAULT != 144) {
            for (int j = 0; j < f; j++) add(Act::WHICH, fit[j]);
            return true;
        }
        for (int j = 0; j < f; j++) {
            const Thing& h = t[fit[j]];
            if (ask) {
                add(Act::READ, fit[j]);
                continue;
            }
            int32_t to_ = v == '+' ? h.to : h.from;
            if (v != '=' && HM_FAULT != 148 &&
                !(h.from == 0 && (h.what == SWITCH || h.what == LIGHT || (h.what == NUMBER && percent && h.unit == percent)))) {
                add(Act::UNKNOWN, fit[j]);
                continue;
            }  // "turn on the temperature" is not "as hot as it goes"
            if (v == '=') {
                if ((pct && h.unit != percent) || (deg && h.unit != celsius) || h.what == SWITCH) {
                    add(Act::UNKNOWN, fit[j]);
                    continue;
                }
                if (!toValue(h, x, to_)) {
                    add(Act::RANGE, fit[j]);
                    continue;
                }
            }
            if (h.danger >= 3 && HM_FAULT != 145)
                add(Act::NEVER, fit[j]);
            else if (!allowed(h, to_) && HM_FAULT != 146)
                add(Act::RANGE, fit[j]);
            else
                add(h.danger == 2 && HM_FAULT != 147 ? Act::CONFIRM : Act::SET, fit[j], to_);
        }
        return true;
    }
};
}  // namespace hm
