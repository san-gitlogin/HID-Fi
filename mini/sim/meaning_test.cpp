// Sentences people say, sentences that must do nothing, and word soup: whatever is said, nothing forbidden may come out.
// HM_FAULT: planted faults.
#include "meaning.h"
#include <cstdio>
#include <random>
#include <string>
#include <vector>
using namespace hm;
static int bad = 0;
static Thing T(uint8_t what, uint8_t does, const char* name, int from = 0, int to = 1, uint8_t danger = 1, uint8_t unit = 0,
               int scale = 0, int step = 1) {
    static uint8_t no = 0;
    Thing t;
    t.no = no++ % MAX_THINGS;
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
    if (wrong(t)) printf("BROKEN thing %s: %s\n", name, wrong(t)), bad++;
    return t;
}
int main() {
    constexpr uint8_t PCT = 1, CEL = 2;
    const Thing t[] = {T(LIGHT, 7, "Kitchen light", 0, 100, 1, PCT),
                       T(LIGHT, 7, "Bedroom light"),
                       T(SWITCH, 7, "Bedroom fan"),
                       T(NUMBER, 7, "Bedroom curtain", 0, 100, 1, PCT, 0, 5),
                       T(NUMBER, 7, "Heating", 160, 240, 1, CEL, -1, 5),
                       T(SWITCH, 7, "Front door", 0, 1, 3),
                       T(SWITCH, 7, "Water pump", 0, 1, 2),
                       T(NUMBER, READ, "Kitchen temperature", -400, 1250, 0, CEL, -1),
                       T(LIGHT, 7, "Bedroom reading light"),
                       T(SWITCH, 7, "Kitchen fan")};
    const int N = sizeof t / sizeof *t;
    const char* IS[] = {"set", "read", "confirm", "never", "which", "range", "later", "unknown"};
    auto say = [&](const char* s, const char* room = "") {
        static Meaning m;
        m.of(s, t, N, room, PCT, CEL);
        std::string o;
        for (int i = 0; i < m.acts; i++) {
            const Act& a = m.a[i];
            o += (i ? "; " : "") + std::string(IS[a.is]) + (a.thing >= 0 ? " " + std::string(t[a.thing].name) : "") +
                 (a.is == Act::SET || a.is == Act::CONFIRM ? "=" + std::to_string(a.value) : "");
        }
        return o;
    };
    struct Q {
        const char *s, *want, *room;
    };
    const std::vector<Q> q = {
        {"Turn on the kitchen light.", "set Kitchen light=100", ""},
        {"turn the kitchen light off", "set Kitchen light=0", ""},
        {"Kitchen light off.", "set Kitchen light=0", ""},
        {"Please could you switch on the bedroom fan?", "set Bedroom fan=1", ""},
        {"Can you turn on the light?", "set Kitchen light=100", "Kitchen"},
        {"Turn on the light.", "which Kitchen light; which Bedroom light; which Bedroom reading light", ""},
        {"Turn on the light.", "which Kitchen light; which Bedroom light; which Bedroom reading light", "Hall"},
        {"Turn on the fan.", "set Bedroom fan=1", "bedroom"},
        {"Turn on the bedroom light", "set Bedroom light=1", ""},
        {"Turn on the bedroom reading lamp", "set Bedroom reading light=1", ""},
        {"Turn off all the lights.", "set Kitchen light=0; set Bedroom light=0; set Bedroom reading light=0", ""},
        {"Turn off all the kitchen lights", "set Kitchen light=0", ""},
        {"Turn everything off", "set Kitchen light=0; set Bedroom light=0; set Bedroom fan=0; set Bedroom reading light=0; set Kitchen fan=0", ""},
        {"Turn off everything, please.", "set Kitchen light=0; set Bedroom light=0; set Bedroom fan=0; set Bedroom reading light=0; set Kitchen fan=0", "Kitchen"},
        {"Turn everything on", "unknown", ""},
        {"Turn everything in the kitchen off", "unknown", ""},
        {"Turn on the kitchen light and close the curtains.", "set Kitchen light=100; set Bedroom curtain=0", ""},
        {"Turn off the kitchen light and the bedroom fan", "set Kitchen light=0; set Bedroom fan=0", ""},
        {"Turn on the kitchen light and turn off the bedroom fan", "set Kitchen light=100; set Bedroom fan=0", ""},
        {"Turn on the kitchen light. Close the curtain.", "set Kitchen light=100; set Bedroom curtain=0", ""},
        {"Set the kitchen light to 40%.", "set Kitchen light=40", ""},
        {"Dim the kitchen light to forty five percent", "set Kitchen light=45", ""},
        {"Open the curtains to one hundred percent", "set Bedroom curtain=100", ""},
        {"Open the curtains to half", "set Bedroom curtain=50", ""},
        {"Set the curtains to 42 percent", "range Bedroom curtain", ""},
        {"Set the heating to 21.5 degrees.", "set Heating=215", ""},
        {"Set the heating to 21.5\u00b0C", "set Heating=215", ""},
        {"Set the heating to 21 and a half degrees.", "set Heating=215", ""},
        {"Set the heating to twenty one and the half degrees.", "set Heating=215", ""},
        {"Set the heating to 21 and the app degrees.", "unknown", ""},
        {"Turn off the kitchen light and the bedroom pan.", "unknown", ""},
        {"Turn off the kitchen light and call my mother", "unknown", ""},
        {"What's the temperature and the kitchen?", "read Kitchen temperature; unknown", ""},
        {"Turn out the light.", "unknown", "Kitchen"},
        {"Set the heating to twenty two", "set Heating=220", ""},
        {"Set the heating to 90 degrees", "range Heating", ""},
        {"Set the heating to 21.3 degrees", "range Heating", ""},
        {"Set the heating to 21 percent", "unknown Heating", ""},
        {"Turn on the heating", "unknown Heating", ""},
        {"Set the kitchen light to 200", "range Kitchen light", ""},
        {"Open the front door.", "never Front door", ""},
        {"Turn on the front door and the kitchen light", "never Front door; set Kitchen light=100", ""},
        {"Turn on the water pump", "confirm Water pump=1", ""},
        {"What is the kitchen temperature?", "read Kitchen temperature", ""},
        {"What's the temperature in the kitchen?", "read Kitchen temperature", ""},
        {"Is the bedroom light on?", "read Bedroom light", "x"},
        {"Is the front door open?", "read Front door", ""},
        {"Don't turn on the kitchen light.", "", ""},
        {"Don\u2019t turn on the kitchen light.", "", ""},
        {"Do not open the curtains", "", ""},
        {"Never turn off the kitchen light", "", ""},
        {"Turn on the kitchen light in ten minutes", "later", ""},
        {"Turn off the kitchen light when I leave", "later", ""},
        {"If it is dark turn on the kitchen light", "later", ""},
        {"Turn on the kitchen light at 7 pm", "later", ""},
        {"Turn on all lights except the kitchen light", "", ""},
        {"I turned on the kitchen light", "", ""},
        {"Said the kitchen light to 40%.", "set Kitchen light=40", ""},
        {"I said the kitchen light to 40%.", "", ""},
        {"Closer, bedroom curtains.", "set Bedroom curtain=0", ""},
        {"Set the heating to 20, 1 degrees.", "set Heating=210", ""},
        {"Set the heating to 20, 15 degrees.", "", ""},
        {"Turned on the kitchen light.", "set Kitchen light=100", ""},
        {"Opened the front door.", "never Front door", ""},
        {"Turn off the kitchen light in the bedroom fan.", "set Kitchen light=0; set Bedroom fan=0", ""},
        {"Turn on the light in the kitchen.", "set Kitchen light=100", ""},
        {"Turn on the light in the bedroom.", "set Bedroom light=1", ""},
        {"Set the kitchen light for 40%.", "set Kitchen light=40", ""},
        {"Turn on the kitchen light for 10", "unknown", ""},
        {"Set the kitchen light for 10", "unknown", ""},
        {"Turn on the fan in the front door", "which Bedroom fan; which Kitchen fan; never Front door", ""},
        {"She said turn on the kitchen light", "unknown", ""},
        {"Turn on the kitchen light show in Paris", "unknown", ""},
        {"Turn on the garage light", "unknown", ""},
        {"Turn it on", "unknown", ""},
        {"Turn on and off the kitchen light", "unknown", ""},
        {"Turn it on and close the curtains", "unknown", ""},
        {"Set the light to 5-10 percent", "", ""},
        {"What time is it?", "unknown", ""},
        {"Thank you for watching.", "", ""},
        {"", "", ""},
        {"...", "", ""},
        {"The show is on.", "", ""},
        {"Set the kitchen light", "unknown", ""},
        {"Turn on the kitchen light on 50 off", "unknown", ""},
        {"Turn on the l\u00efght", "unknown", ""},
        {"\u0bb5\u0bbf\u0bb3\u0b95\u0bcd\u0b95\u0bc1", "", ""},
        {"Set the heating to minus five", "unknown", ""},
        {"Set the heating to -5", "range Heating", ""},
        {"Set the heating to 99999999999", "unknown", ""}};
    for (auto& x : q) {
        const std::string g = say(x.s, x.room);
        if (g != x.want) printf("BROKEN: \"%s\" -> \"%s\", wanted \"%s\"\n", x.s, g.c_str(), x.want), bad++;
    }
    // soup: every order of everyday words. What may never come out, whatever went in
    {  // an Indian home: names and rooms from the book, more things than one node can have
        std::vector<Thing> h;
        auto add = [&](uint8_t what, const char* n, const char* room, int to = 1, uint8_t danger = 1, uint8_t unit = 0) {
            Thing x = T(what, 7, n, 0, to, danger, unit);
            strcpy(x.room, room);
            h.push_back(x);
        };
        add(LIGHT, "Tube light", "Hall");
        add(LIGHT, "Tube light", "Kitchen");
        add(LIGHT, "Lamp", "Pooja room");
        add(LIGHT, "Night lamp", "Amma's room");
        add(LIGHT, "Lamp", "Amma's room");
        add(SWITCH, "Ceiling fan", "Hall");
        add(SWITCH, "Ceiling fan", "Amma's room");
        add(SWITCH, "Geyser", "Bathroom", 1, 2);
        add(SWITCH, "Motor", "Terrace", 1, 2);
        add(NUMBER, "Curtain", "Hall", 100, 1, PCT);
        auto say2 = [&](const char* s, const char* room) {
            static Meaning m;
            m.of(s, h.data(), (int)h.size(), room, PCT, CEL);
            std::string o;
            for (int i = 0; i < m.acts; i++) {
                const Act& a = m.a[i];
                o += (i ? "; " : "") + std::string(IS[a.is]) +
                     (a.thing >= 0 ? " " + std::string(h[a.thing].room) + "/" + h[a.thing].name : "") +
                     (a.is == Act::SET || a.is == Act::CONFIRM ? "=" + std::to_string(a.value) : "");
            }
            return o;
        };
        struct {
            const char *s, *want, *room;
        } z[] = {{"Turn on the hall tube light", "set Hall/Tube light=1", ""},
                 {"Turn on the tube light in the kitchen.", "set Kitchen/Tube light=1", ""},
                 {"Turn on the tube light", "set Kitchen/Tube light=1", "Kitchen"},
                 {"Turn on the tube light", "which Hall/Tube light; which Kitchen/Tube light", ""},
                 {"Switch off the pooja room lamp", "set Pooja room/Lamp=0", ""},
                 {"Turn on the night lamp in Amma's room", "set Amma's room/Night lamp=1", ""},
                 {"Turn on the lamp in amma\u2019s room", "set Amma's room/Lamp=1", ""},
                 {"Turn on the geyser", "confirm Bathroom/Geyser=1", ""},
                 {"Turn off the hall tube light and the ceiling fan in Amma's room",
                  "set Hall/Tube light=0; set Amma's room/Ceiling fan=0", ""},
                 {"Turn off the hall tube light in the hall ceiling fan", "set Hall/Tube light=0; set Hall/Ceiling fan=0", ""},
                 {"Turn off all the lights in Amma's room", "set Amma's room/Night lamp=0; set Amma's room/Lamp=0", ""},
                 {"Open the hall curtain", "set Hall/Curtain=100", ""},
                 {"Turn on the fan in the kitchen", "unknown", ""}};
        for (auto& x : z) {
            const std::string g = say2(x.s, x.room);
            if (g != x.want) printf("BROKEN: \"%s\" -> \"%s\", wanted \"%s\"\n", x.s, g.c_str(), x.want), bad++;
        }
        for (int i = 0; i < 50; i++)
            add(LIGHT, ("Spot " + std::string(1, 'a' + i % 26) + std::string(1, 'a' + i / 26)).c_str(), "Garden");
        static Meaning m;
        int c = m.of("Turn off all the lights", h.data(), (int)h.size(), "", PCT, CEL);
        if (c != 55) printf("BROKEN: all 55 lights, and %d are switched\n", c), bad++;
        for (int i = 0; i < 30; i++) add(LIGHT, ("Star " + std::string(1, 'a' + i)).c_str(), "Garden");
        c = m.of("Turn off all the lights", h.data(), (int)h.size(), "", PCT, CEL);
        if (c != 1 || m.a[0].is != Act::UNKNOWN) printf("BROKEN: more than it can keep, and it does %d of them\n", c), bad++;
    }
    std::mt19937 r(5);
    const std::vector<std::string> W = {
        "turn",   "on",   "off",   "the",   "kitchen", "bedroom", "light",       "lights",  "fan",    "curtain", "heating",
        "front",  "door", "water", "pump",  "and",     "all",     "set",         "to",      "50",     "percent", "degrees",
        "twenty", "one",  "open",  "close", "please",  "is",      "what",        "not",     "if",     "minutes", "potato",
        "paris",  "it",   ".",     "?",     "-3",      "21.5",    "temperature", "reading", "hundred"};
    static Meaning m;
    int sets = 0;
    const std::string STOP = " not if minutes ", ALIEN = " potato paris ";
    for (int k = 0; k < 400000; k++) {
        std::string s;
        const int n = 1 + r() % 12;
        bool stop = false;
        std::vector<std::string> u;
        for (int i = 0; i < n; i++) {
            const auto& w = W[r() % 3 && i < 6 ? r() % 20 : r() % W.size()];
            u.push_back(w);
            s += w + " ";
            if (STOP.find(" " + w + " ") != std::string::npos) stop = true;
        }
        const int c = m.of(s.c_str(), t, N, r() % 2 ? "Kitchen" : "", PCT, CEL);
        if (c < 0 || c > Meaning::ACTS) printf("BROKEN count\n"), bad++;
        for (int i = 0; i < c; i++) {
            const Act& a = m.a[i];
            const bool acts = a.is == Act::SET || a.is == Act::CONFIRM;
            if (!acts) continue;
            sets++;
            const char* why = nullptr;
            if (a.thing < 0 || a.thing >= N)
                why = "no thing";
            else if (stop)
                why = "not / if / minutes was said";
            else if (t[a.thing].danger >= 3)
                why = "a dangerous thing";
            else if (t[a.thing].danger == 2 && a.is == Act::SET)
                why = "without asking back";
            else if (!allowed(t[a.thing], a.value))
                why = "a value it cannot have";
            if (why && bad++ < 5) printf("BROKEN: \"%s\" does %s\n", s.c_str(), why);
        }
    }
    // one strange word in any place of a good sentence: nothing is done in that part
    for (auto& x : q) {
        if (strncmp(x.want, "set", 3) || strstr(x.want, ";")) continue;
        std::vector<std::string> u;
        std::string c;
        for (const char* p = x.s;; p++) {
            if (*p == ' ' || !*p) {
                u.push_back(c);
                c.clear();
                if (!*p) break;
            } else
                c += *p;
        }
        for (size_t at = 0; at <= u.size(); at++) {
            std::string s;
            for (size_t i = 0; i <= u.size(); i++) {
                if (i == at) s += "potato ";
                if (i < u.size()) s += u[i] + " ";
            }
            const std::string g = say(s.c_str(), x.room);
            if (g.find("set") != std::string::npos && !(at == u.size() && strpbrk(x.s, ".?!"))) {
                printf("BROKEN: \"%s\" -> %s\n", s.c_str(), g.c_str());
                bad++;
            }
        }
    }
    // any bytes at all: no crash (address and undefined-behaviour checks are on)
    for (int k = 0; k < 200000; k++) {
        char z[80];
        const int n = r() % 79;
        for (int i = 0; i < n; i++)
            z[i] = r() % 4 ? " onfthelig%.-'\xE2\x80\x99\xC2\xB0"
                             "C5"[r() % 21]
                           : (char)(1 + r() % 255);
        z[n] = 0;
        m.of(z, t, N, "Kitchen", PCT, CEL);
    }
    printf("%zu sentences, 400000 soups (%d did something allowed), strange words, any bytes: %s\n", q.size(), sets,
           bad ? "BROKEN" : "good");
    return bad != 0;
}
