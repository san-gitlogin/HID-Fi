#include "things.h"
#include <cstdio>
#include <random>
#include <vector>
using namespace hm;
#define MUST(x)                                                                                                                  \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("BROKEN line %d: %s\n", __LINE__, #x);                                                                        \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (0)
#define MUST2(x)                                                                                                                 \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("BROKEN line %d: %s\n", __LINE__, #x);                                                                        \
            exit(1);                                                                                                             \
        }                                                                                                                        \
    } while (0)
static Thing mk(uint8_t no, What w, uint8_t does, const char* n, int danger = 1) {
    Thing t;
    t.no = no;
    t.what = w;
    t.does = does;
    t.danger = danger;
    t.to = 1;
    strncpy(t.name, n, NAME);
    return t;
}
int main() {
    Thing mic = mk(0, MIC, READ | TELLS, "Microphone", 0), relay = mk(1, SWITCH, READ | SET, "Water heater", 3),
          temp = mk(2, NUMBER, READ | TELLS, "\xE0\xAE\xB5\xE0\xAF\x86\xE0\xAE\xAA\xE0\xAF\x8D", 0),
          lamp = mk(3, LIGHT, READ | SET, "Lamp");
    lamp.to = 100;
    lamp.step = 5;
    relay.most_s = 3600;
    Thing all[] = {mic, relay, temp, lamp};
    MUST(!wrong(all, 4));
    Thing x = relay;
    x.after = AS_BEFORE;
    MUST(wrong(x));
    x = relay;
    x.after = ON;
    MUST(wrong(x));
    x = relay;
    x.most_s = 0;
    MUST(wrong(x));
    Thing two[] = {mic, lamp, lamp};
    MUST(wrong(two, 3));
    x = mic;
    x.does |= SET;
    MUST(!wrong(x));
    x.to = 2;
    MUST(wrong(x));
    x = mk(8, BUTTON, READ | SET, "Button", 0);
    MUST(wrong(x));
    x = lamp;
    x.danger = 0;
    MUST(wrong(x));
    x = lamp;
    x.name[0] = 0;
    MUST(wrong(x));
    x = lamp;
    strcpy(x.name, "\xC0\xAF");
    MUST(wrong(x));
    strcpy(x.name, "a\nb");
    MUST(wrong(x));
    strcpy(x.name, "\xED\xA0\x80");
    MUST(wrong(x));
    MUST(allowed(lamp, 0));
    MUST(allowed(lamp, 95));
    MUST(!allowed(lamp, 101));
    MUST(!allowed(lamp, -5));
    MUST(!allowed(lamp, 7));
    MUST(!allowed(mic, 0));
    x = lamp;
    x.from = INT32_MIN;
    x.to = INT32_MAX;
    x.step = 1;
    MUST(!wrong(x));
    MUST(allowed(x, INT32_MIN));
    MUST(allowed(x, INT32_MAX));
    std::mt19937 g(3);
    long fine = 0;
    for (auto& t : all) {
        uint8_t b[80];
        const size_t n = pack(t, b, sizeof b);
        MUST(n);
        Thing r;
        MUST(unpack(b, n, r) == n);
        MUST(!strcmp(r.name, t.name) && r.to == t.to && r.danger == t.danger && r.most_s == t.most_s && r.no == t.no);
        for (size_t k = 0; k < n; k++) {
            std::vector<uint8_t> cut(b, b + k);
            MUST(!unpack(cut.data(), k, r));
        }
        MUST(!pack(t, b, n - 1));
        uint8_t later[90];
        memcpy(later, b, n);
        later[0] = n + 3;
        memset(later + n, 7, 3);
        MUST(unpack(later, n + 3, r) == n + 3);
    }  // a node from the future
    for (int i = 0; i < 2000000; i++) {
        const size_t n = g() % 60;
        std::vector<uint8_t> b(n);
        for (auto& v : b) v = g() % 5 ? g() % 8 : g();
        if (n && g() % 2) b[0] = n;
        if (n > 23 && g() % 2) b[23] = g() % 24;
        Thing r;
        const size_t u = unpack(b.data(), n, r);
        if (u) {
            fine++;
            MUST(u <= n);
            MUST(!wrong(r));
            MUST(!(r.danger == 3 && r.after != OFF));
        }
    }
    MUST(fine > 100);
    Pin ok[] = {{5, 'o', "sck"}, {6, 'o', "ws"}, {7, 'i', "sd"}, {10, 'o', "lr"}, {8, 'o', "light"}, {9, 'i', "button"}};
    MUST(!wiring(ok, 6));
    Pin lux[] = {{8, 'o', "light"}, {8, 'o', "sda"}};
    MUST(wiring(lux, 2));
    Pin boot[] = {{2, 'i', "sensor"}};
    MUST(wiring(boot, 1));
    Pin usb[] = {{19, 'o', "relay"}};
    MUST(wiring(usb, 1));
    Pin none[] = {{12, 'o', "x"}};
    MUST(wiring(none, 1));
    {
        Thing pump = mk(4, SWITCH, READ | SET, "Pump", 2);
        Thing h[] = {mic, relay, temp, lamp, pump};
        uint32_t b;
        int at;
        int32_t v;
        auto told = [&](uint8_t no, int32_t x, uint8_t sure) {
            MUST2(order(no, x, sure, b));
            return may(h, 5, b, at, v);
        };
        MUST(told(3, 95, 0) == DID && at == 3 && v == 95);
        MUST(told(3, 7, 0) == NOT_ALLOWED);
        MUST(told(3, -5, HAND) == NOT_ALLOWED && v == -5);
        MUST(told(9, 0, HAND) == NO_THING);
        MUST(told(0, 0, HAND) == NOT_ALLOWED);
        MUST(told(4, 1, 0) == ASK_BACK);
        MUST(told(4, 1, BACK) == DID);
        MUST(told(1, 1, 0) == BY_HAND);
        MUST(told(1, 1, BACK) == BY_HAND);
        MUST(told(1, 1, HAND) == DID);
        MUST(!order(16, 0, 0, b));
        MUST(!order(1, 8388608, 0, b));
        MUST(!order(1, 0, 8, b));
        MUST(told(3, 95, FLIP) == NOT_ALLOWED);
        MUST(told(3, 95, FLIP | HAND) == DID && flipped(h[3], b, 0, v) == 95 && flipped(h[3], b, 95, v) == 0 &&
             flipped(h[3], b, 20, v) == 0);
        MUST(told(3, 95, HAND) == DID && flipped(h[3], b, 95, v) == 95);
        MUST(order(1, -8388608, 0, b));
        for (int i = 0; i < 1000000; i++) {
            const uint32_t z = g();
            const Told r = may(h, 5, z, at, v);
            if (r == DID) {
                MUST(at >= 0 && allowed(h[at], v));
                MUST(h[at].danger < 3 || (z >> 25 & 1));
                MUST(h[at].danger < 2 || (z >> 24 & 3));
            }
        }
    }
    {
        Thing pump = mk(4, SWITCH, READ | SET, "Pump", 2), text = mk(5, TEXT, SET, "Keyboard"),
              fan = mk(6, SWITCH, READ | SET, "Fan"), say = mk(7, SPEAKER, SET, "Speaker");
        MUST(again(lamp) && again(fan));
        MUST(!again(text));
        MUST(!again(say));
        MUST(!again(pump));
        MUST(!again(relay));
        MUST(!again(mic));
        MUST(!again(temp));
    }
    printf("things: described, packed, cut at every byte, two million scrambled ones (%ld readable, none contradicting itself)\n",
           fine);
}
