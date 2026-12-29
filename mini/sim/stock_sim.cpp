// The speech model on its way into the board's flash: the power goes at any moment, parts get lost, two computers bring it,
// somebody uses the board, somebody else's model, one that is too big.
#include "stock.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <random>
#include <vector>
using namespace hm;
static std::mt19937 g;
constexpr uint32_t ALL = 0x2E2000, BEHIND = 0x2C0000;
struct Disk {
    std::vector<uint8_t> d = std::vector<uint8_t>(ALL, 0xFF);
    long left = -1;  // so many more operations, then the power is gone in the middle of one
    long erased = 0, wrote = 0;
    bool on = true, outside = false, rot = false;
    uint32_t now = 0, ended = 0;
    bool hurried = false;
    uint32_t ms() { return now; }
    // While the flash works, nothing else runs on that core. Somebody else needs a turn in between
    void takes(uint32_t t) {
        if (ended && now - ended < 25) hurried = true;
        ended = now += t;
    }
    bool step() {
        if (!on) return false;
        if (left > 0 && --left == 0) on = false;
        return on;
    }
    bool erase(uint32_t at) {
        if (at + SECTOR > BEHIND) outside = true;
        takes(45);
        const bool whole = step();
        for (uint32_t i = 0; i < (whole ? SECTOR : g() % SECTOR); i++) d[at + i] = 0xFF;
        erased++;
        return whole;
    }
    bool write(uint32_t at, const uint8_t* x, size_t n) {
        if (at + n > BEHIND) outside = true;
        takes(n > 256 ? 15 : 1);
        const bool whole = step();
        for (size_t i = 0; i < (whole ? n : g() % n); i++) d[at + i] &= x[i];  // flash only ever clears bits
        if (rot && at) d[at + 5] ^= 0x10, rot = false;
        wrote++;
        return whole;
    }
    bool read(uint32_t at, void* x, size_t n) {
        memcpy(x, &d[at], n);
        return on;
    }
};
static bool maker(const uint8_t*, const uint8_t* sig) { return sig[0] == 0x77; }
static std::vector<uint8_t> model(uint32_t size, uint32_t version, std::vector<uint8_t>& sheet) {
    std::vector<uint8_t> m(size);
    for (auto& x : m) x = g();
    m[0] = 2, m[1] = m[2] = m[3] = 0;
    static Sum s;
    s.begin();
    for (uint32_t i = 0; i < size; i += SECTOR) s.add(&m[i], size - i < SECTOR ? size - i : SECTOR);
    StockSheet t;
    t.version = version, t.size = size;
    memcpy(t.sum, s.x, 32);
    sheet.assign(SHEET + SIG, 0x77);
    t.put(sheet.data());
    return m;
}
#define BROKEN(...) return printf("BROKEN in case %d: ", h), printf(__VA_ARGS__), puts(""), 1
int main(int c, char** argv) {
    const int H = c > 1 ? atoi(argv[1]) : 400;
    long slowest = 0, cuts = 0, seconds = 0, whole = 0;
    for (int h = 1; h <= H; h++) {
        g.seed(h);
        std::vector<uint8_t> sheet, sheet2;
        const uint32_t size = SECTOR + 1 + g() % (30 * SECTOR);
        const auto m = model(size, 2, sheet);
        const auto older = model(SECTOR * 2 + 7, 1, sheet2);
        Disk d;
        for (uint32_t i = BEHIND; i < ALL; i++) d.d[i] = (uint8_t)(i * 7);
        // Sometimes the older one is there already
        const bool had = h % 3 == 0;
        if (had) {
            for (size_t i = 0; i < older.size(); i++) d.d[i] = older[i];
            for (size_t i = 0; i < sheet2.size(); i++) d.d[STOCK_SHEET + i] = sheet2[i];
        }
        static Stock<Disk> s;
        s.begin(&d);
        if (had && s.state != C_WHOLE) BROKEN("it does not know the model that is there");
        {  // somebody else's, and one that is too big
            auto bad = sheet;
            bad[SHEET] = 0;
            s.offer(bad.data(), maker);
            if (d.erased || s.state == C_TAKING) BROKEN("it takes a model that is not from the maker");
            StockSheet t;
            t.version = 9, t.size = STOCK_ROOM + 1;
            auto big = sheet;
            t.put(big.data());
            s.offer(big.data(), maker);
            if (s.state == C_TAKING) BROKEN("it takes a model that is bigger than its place");
        }
        if (h % 2) d.left = 1 + g() % 40;
        if (h % 5 == 0) d.rot = true;
        StockGiver a[2];
        for (auto& x : a) x.begin(sheet.data(), m.data());
        std::deque<std::vector<uint8_t>> up, down;
        uint32_t busyTo = 0, saidAt = 0;
        bool done = false;
        for (uint32_t t = 1000; t < 900000 && !done; t += 10) {
            if (!d.on) {  // the power comes back
                cuts++;
                d.on = true;
                d.left = g() % 3 ? -1 : 1 + g() % 40;
                s.begin(&d);
                uint32_t first;
                memcpy(&first, &d.d[0], 4);
                if (first != 0xFFFFFFFF && s.state != C_WHOLE && first == 2) {
                    bool same = true;
                    for (uint32_t i = 0; i < size; i++) same &= d.d[i] == m[i];
                    if (!same) BROKEN("after the power was gone the ear finds half a model");
                }
                if (s.state == C_WHOLE && s.s.version == 2)
                    for (uint32_t i = 0; i < size; i++)
                        if (d.d[i] != m[i]) BROKEN("half a model counts as a whole one");
                up.clear(), down.clear();
            }
            if (h % 7 && t >= busyTo && g() % 900 == 0) busyTo = t + 200 + g() % 6000;
            const bool still = t >= busyTo;
            for (int k = 0; k < 2; k++) {
                uint8_t x[5 + PART + 64];
                for (int j = 0; j < 7; j++)
                    if (const size_t n = a[k].next(t, x); n && (h % 7 == 0 || g() % 60)) up.push_back({x, x + n});
            }
            const long before = d.erased + d.wrote;
            for (int j = 0; j < 4 && up.size(); j++) {
                const auto x = up.front();
                up.pop_front();
                if (x[0] == 'M')
                    s.offer(&x[1], maker);
                else
                    s.part(Open::r32(&x[1]), &x[5], x.size() - 5);
            }
            d.now = t;
            s.tick(still);
            t = d.now;
            if (d.hurried) BROKEN("nobody else gets a turn while it writes: the watchdog restarts the board");
            if (!still && d.erased + d.wrote != before) BROKEN("it writes while somebody uses the board");
            if (s.say || t - saidAt > 1000) {
                uint8_t x[10];
                s.tell(x);
                s.say = false;
                saidAt = t;
                if (h % 7 == 0 || g() % 40)
                    for (auto& y : a) y.heard(x, 10, t);
            }
            if (s.state == C_BAD && h % 5 && d.on) BROKEN("it came out damaged, and the flash was not to blame");
            done = s.state == C_WHOLE && s.s.version == 2;
            if (done) seconds += t / 1000;
            if (done && h % 14 == 0 && h % 5) {  // nobody in the way, no power cut
                const long each = (t - 1000) / (size / SECTOR + 1);
                if (each > slowest) slowest = each;
                if (size > 10 * SECTOR && each > 300) BROKEN("nobody is in the way, and a sector takes %ld ms", each);
            }
        }
        if (!done) BROKEN("it never comes to an end (%u of %u, state %d)", s.got, size, s.state);
        for (uint32_t i = 0; i < size; i++)
            if (d.d[i] != m[i]) BROKEN("what lies in the flash is not what was sent");
        const long was = d.erased + d.wrote;
        s.offer(sheet.data(), maker);
        for (int i = 0; i < 100; i++) d.now += 50, s.tick(true);
        if (d.erased + d.wrote != was || s.state != C_WHOLE) BROKEN("the same model is written once more");
        for (uint32_t i = BEHIND; i < ALL; i++)
            if (d.d[i] != (uint8_t)(i * 7)) BROKEN("the home's book is damaged");
        if (d.outside) BROKEN("it writes outside of its place");
        whole++;
    }
    printf("%ld models brought, the power gone %ld times on the way, %.1f s each; undisturbed at most %ld ms a sector\n", whole,
           cuts, (double)seconds / whole, slowest);
}
