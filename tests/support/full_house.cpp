// A home with all the Minis there can be, for a test: full_house <file>. The same house.h as everywhere; nobody has these keys.
#include "house.h"
#include <cstdlib>
#include <random>
using namespace hm;
int main(int c, char** v) {
    std::random_device g;
    Random rnd = [&](uint8_t* b, size_t n) {
        for (size_t i = 0; i < n; i++) b[i] = (uint8_t)g();
    };
    static House h;
    h.fresh(rnd);
    static const char* const W[] = {"Reading lamp", "Ceiling lamp", "Corner lamp",  "Table lamp", "Floor lamp",
                                    "Wall lamp",    "Door light",   "Window light", "Desk lamp",  "Shelf light",
                                    "Mirror light", "Stair light",  "Night light",  "Fan"};
    static const char* const R[] = {"Hall", "Kitchen", "Bedroom", "Garden", "Attic", "Office", "Bath"};
    for (int i = 1; i < 48; i++) {
        uint8_t k[32];
        rnd(k, 32);
        if (!h.writeNode(i, k, "Mini " + std::to_string(i), R[i % 7])) return 1;
        House::Mac m;
        m.mac[0] = 2;
        m.mac[5] = (uint8_t)i;
        m.node = (uint16_t)i;
        h.known.push_back(m);
        for (int j = 0; j < 4; j++) {
            Thing t;
            t.no = j;
            t.what = j == 0 ? MIC : j == 3 ? BUTTON : LIGHT;
            t.does = j == 0 ? READ | TELLS : j == 3 ? TELLS : 7;
            t.to = j == 1 || j == 2 ? 100 : 0;
            t.danger = j == 1 || j == 2;
            uint8_t d[72];
            const std::string n = j == 0 ? "Microphone" : j == 3 ? "Button" : W[i / 7 * 2 + j - 1];
            if (!thingIn(t, n.c_str(), "", d) || !h.book.write(P_THING, i << 4 | j, d, 72)) return 2;
        }
        if (h.shortcut(i, 3, 0, "F18")) return 3;
    }
    const auto p = h.plain();
    FILE* f = c > 1 && !p.empty() ? fopen(v[1], "wb") : nullptr;
    if (!f) return 4;
    fwrite(p.data(), 1, p.size(), f);
    fclose(f);
    printf("%zu bytes, %d entries\n", p.size(), h.book.n);
}
