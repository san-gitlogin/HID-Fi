// Homes with all kinds of names: can the Core say of every harmless thing how it is called without a computer, and is no sentence
// misunderstood? ./phrases [homes]
#include "phrases.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>
#include <string>
using namespace hm;
static Meaning m;
static PhraseList L;
static Thing t[Meaning::HOME];
static long sentences = 0, things = 0, which = 0, mute = 0, over = 0, none = 0;
// In another room a sentence may mean something else ("the TV" there is a heater): a question or a no is right there, only never
// something wrong.
static std::string home(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    static const char* N[] = {"Light",         "Lamp",
                              "Fan",           "Tube light",
                              "Curtain",       "Geyser",
                              "Motor",         "Reading lamp",
                              "Heating",       "AC",
                              "Kitchen light", "Off switch",
                              "Lamp 2",        "\xE0\xAE\xB5\xE0\xAE\xBF\xE0\xAE\xB3\xE0\xAE\x95\xE0\xAF\x8D",
                              "Night light",   "TV",
                              "All",           "Percent"};
    static const char* R[] = {"Kitchen", "Hall", "Bedroom", "Pooja room", "", "Amma's room", "Room 3", "Balcony"};
    const int n = 1 + r(r(4) ? 20 : 150);
    for (int i = 0; i < n; i++) {
        Thing& x = t[i];
        x = Thing();
        x.no = i % 15;
        const int k = r(5);
        x.what = k == 0 ? SWITCH : k < 3 ? LIGHT : k == 3 ? NUMBER : BUTTON;
        x.does = k == 4 ? TELLS : 7;
        x.to = k == 0 ? 1 : 100;
        if (k == 1) x.to = 1;
        x.unit = x.to == 100 ? 1 : 0;
        x.danger = k == 4 ? 0 : r(6) ? 1 : 2 + r(2);
        x.most_s = x.danger == 3 ? 60 : 0;
        if (k == 3 && !r(4)) {
            x.unit = 2;
            x.from = 160;
            x.to = 240;
            x.step = 5;
            x.scale = -1;
        }
        strcpy(x.name, N[r(18)]);
        strcpy(x.room, R[r(8)]);
    }
    L.make(t, n, m, 1, 2);
    if (L.n > PHRASES_MOST) return "more than fit";
    over += L.left;
    sentences += L.n;
    std::set<std::string> seen;
    std::vector<bool> has(n, false);
    std::vector<const char*> rooms(R, R + 8);
    for (int i = 0; i < L.n; i++) {
        const std::string s = L.t[i];
        if (!seen.insert(s).second) return "twice: " + s;
        for (char c : s)
            if (!((c >= 'a' && c <= 'z') || c == ' ')) return "cannot be told to the recogniser: " + s;
        if (s.size() >= PHRASE) return "too long";
        bool any = false;
        for (const char* w : rooms) {
            m.of(s.c_str(), t, n, w, 1, 2);
            if (!m.acts) return "means nothing: " + s;
            for (int k = 0; k < m.acts; k++) {
                const Act& a = m.a[k];
                if (a.is == Act::SET) {
                    any = true;
                    if (t[a.thing].danger > 1) return "dangerous, and nobody can ask back: " + s;
                    if (m.acts == 1) has[a.thing] = true;
                } else if (a.is == Act::WHICH)
                    any = true;
            }
        }
        if (!any) return "does nothing anywhere: " + s;
    }
    for (int i = 0; i < n; i++) {
        const Thing& x = t[i];
        if (!(x.does & SET) || x.danger > 1 || x.from) continue;
        things++;
        if (L.isMute(i)) {
            mute++;
            continue;
        }
        if (has[i] || L.left) continue;
        bool twin = false;
        for (int k = 0; k < n; k++) twin |= k != i && (t[k].does & SET) && !strcmp(t[k].name, x.name);
        if (twin) {
            which++;
            continue;
        }
        m.of((std::string("turn on the ") + x.name).c_str(), t, n, x.room, 1, 2);
        if (m.acts == 1 && m.a[0].is == Act::SET && m.a[0].thing == i)
            return std::string("can be said, and is not in the list: ") + x.room + " / " + x.name;
        none++;
    }
    return "";
}
// Loudness as in a room: 32 ms a piece
static bool goesOn() {
    std::mt19937 g(7);
    auto u = [&](float a, float b) { return a + (b - a) * (g() % 10000) / 10000.f; };
    for (int i = 0; i < 20000; i++) {
        const float room = u(5, 250), voice = room * u(5, 40);
        GoesOn w;
        auto say = [&](bool speaks) { return speaks ? voice * u(.35f, 1) : room * u(.7f, 1.3f); };
        for (int k = 0; k < 8; k++) w.before(say(false));
        for (int k = 0; k < 45; k++) w.before(say(k % 9 != 8));
        const int kind = g() % 3, tail = 32 * (g() % 7), pause = kind == 2 ? 1000 : (int)(g() % 7) * 32,
                  more = kind ? 600 + (int)(g() % 900) : 0;
        int r = -1, t = 0;  // 0: that was all, 1: it goes on, 2: something else after a pause of its own
        for (; r < 0 && t < 5000; t += 32)
            r = w.after(say(t < tail || (kind && t >= tail + pause && t < tail + pause + more)), 32);
        if (t >= 5000) {
            puts("BROKEN: it listens for ever");
            return false;
        }
        if (kind == 1 && r != 1) {
            puts("BROKEN: half a sentence is done");
            return false;
        }
        if (kind != 1 && r != 0) {
            puts("BROKEN: a whole sentence is refused");
            return false;
        }
        if (t > 900) {
            puts("BROKEN: a person is kept waiting");
            return false;
        }
    }
    return true;
}
int main(int c, char** v) {
    if (!goesOn()) return 1;
    const int H = c > 1 ? atoi(v[1]) : 2000;
    for (int i = 1; i <= H; i++) {
        const std::string e = home(i);
        if (!e.empty()) {
            printf("BROKEN in home %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    // a big home: what did not fit is told
    for (int i = 0; i < 150; i++) {
        Thing& x = t[i];
        x = Thing();
        x.no = i % 15;
        x.what = LIGHT;
        x.does = 7;
        x.to = 100;
        x.unit = 1;
        x.danger = 1;
        strcpy(x.name, "Lamp");
        std::string r = "Room ";
        r += (char)('a' + i % 26);
        r += (char)('a' + i / 26);
        strcpy(x.room, r.c_str());
    }
    L.make(t, 150, m, 1, 2);
    if (L.n != PHRASES_MOST || !L.left) {
        puts("BROKEN: does not say that something did not fit");
        return 1;
    }
    printf("without a computer: %d homes, %ld harmless things, %ld sentences, none misunderstood; %ld things with a name that "
           "cannot be told, %ld that share their name, %ld without a sentence, %ld sentences did not fit\n",
           H, things, sentences, mute, which, none, over);
}
