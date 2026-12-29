// Homes whose book is changed on several computers and Cores, some of them off for long, with old copies, damaged entries, a mad
// Core and power cuts while writing. ./book [homes]
#include "book.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <strings.h>
#include <vector>
using namespace hm;
using B = Book<160>;
static bool twins() {
    B b;
    b.begin(1);
    Entry k;
    k.page = P_DEAD;
    k.ver = 1;
    k.n = 8;
    k.id = 0x0707;
    memset(k.d, 7, 8);
    if (!b.merge(k)) return false;
    k.d[5] = 9;
    if (!b.merge(k) || b.merge(k)) return false;
    uint8_t h[8];
    memset(h, 7, 8);
    return b.buried(h) && b.buried(k.d);
}
// The small rules about buttons and shortcuts, one after the other. "": all kept
static std::string buttons() {
    B b;
    b.begin(1);
    uint8_t d[DATA] = {};
    for (int i = 0; i < 32; i++) d[i] = i + 1;
    strcpy((char*)d + 32, "Mini");
    if (b.bindKey(5, 2, 3, "CTRL+C")) return "a shortcut for a Mini that does not exist";
    b.write(P_NODE, 5, d, 80);
    if (!b.bindKey(5, 2, 3, "CTRL+C")) return "a shortcut was refused";
    const char* s = b.shortcut(5, 2, 1, 3);
    if (!s || strcmp(s, "CTRL+C")) return "the button does not press its shortcut";
    if (b.shortcut(5, 2, 1, 4)) return "another Core pressed it too";
    if (b.shortcut(5, 2, 0, 3)) return "letting go pressed it";
    if (b.shortcut(5, 1, 1, 3) || b.shortcut(6, 2, 1, 3)) return "another button pressed it";
    for (const char* w : {"", " A", "A\nB", "A\x7F", "\xE2\x8C\x98+C", "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"})
        if (b.bindKey(5, 2, 3, w)) return "a senseless shortcut was taken";
    if (b.bindKey(5, 2, 15, "A") || b.bindKey(5, 16, 3, "A")) return "a senseless place was taken";
    B c = b;
    c.begin(2);
    for (int i = 0; i < b.n; i++) c.merge(b.e[i]);
    b.remove(P_NODE, 5);
    if (b.shortcut(5, 2, 1, 3)) return "removed, and its button still presses";
    for (int i = 0; i < b.n; i++)
        if (b.e[i].page == P_KEY && !b.e[i].gone) return "removed, and its shortcut is still in the book";
    // Meanwhile, on the other computer, somebody changed the shortcut: later it comes back, and the number belongs to another
    // Mini by then.
    for (int i = 0; i < 9; i++) c.bindKey(5, 2, 3, "WIN+L");
    d[0] = 99;
    b.write(P_NODE, 5, d, 80);
    for (int i = 0; i < c.n; i++) b.merge(c.e[i]);
    const Entry* o = b.find(P_NODE, 5);
    if (!o || o->gone || o->d[0] != 99) return "?";
    if (b.shortcut(5, 2, 1, 3)) return "a new Mini pressed the old one's shortcut";
    if (!b.bindKey(5, 2, 3, "F18") || strcmp(b.shortcut(5, 2, 1, 3), "F18")) return "and cannot get one of its own";
    // From a later version: a shortcut with something this one does not understand
    Entry z = *b.find(P_KEY, 5 << 4 | 2);
    z.ver++;
    z.n = 60;
    z.d[59] = 1;
    if (!b.merge(z)) return "a later version's shortcut was thrown away";
    if (b.shortcut(5, 2, 1, 3)) return "pressed what it does not understand";
    return b.keyCore(5, 2, 1) == -1 ? "" : "sent the Mini away for what it does not understand";
}
static long changes = 0, cuts = 0, junk = 0, later = 0;
static std::string home(uint64_t seed) {
    std::mt19937_64 g(seed);
    auto r = [&](uint32_t n) { return (uint32_t)(g() % n); };
    auto p = [&](double x) { return (g() >> 11) * 0x1.0p-53 < x; };
    const int c = 2 + r(4);
    static std::vector<B> b;
    b.assign(c, B());
    std::vector<bool> on(c, true);
    static std::vector<std::vector<uint8_t>> f;
    f.assign(c * 2, std::vector<uint8_t>(8 + 160 * ENTRY + 32, 0xFF));
    std::vector<uint32_t> count(c, 0);
    std::vector<Entry> old;
    std::vector<std::vector<uint8_t>> killed;
    for (int i = 0; i < c; i++) b[i].begin(i + 1);
    static const char* W[] = {"Lamp", "Fan", "lamp", "Heating", "\xE0\xAE\xB5\xE0\xAF\x80", "Door"};
    static const char* RM[] = {"Kitchen", "Bedroom", ""};
    std::string bad;
    auto name = [&](uint8_t* d, const char* s) {
        memset(d, 0, 24);
        strcpy((char*)d, s);
    };
    auto save = [&](int i, bool cut) {
        auto& a = f[i * 2 + (count[i] + 1) % 2];
        static std::vector<uint8_t> x(8 + 160 * ENTRY + 32);
        const size_t z = b[i].pack(count[i] + 1, x.data(), x.size());
        if (!z) {
            bad = "does not fit";
            return;
        }
        if (cut) {
            cuts++;
            const size_t k = r(z);
            std::copy(x.begin(), x.begin() + k, a.begin());
            return;
        }
        std::copy(x.begin(), x.begin() + z, a.begin());
        count[i]++;
        b[i].changed = false;
    };
    auto boot = [&](int i) {
        uint32_t n0 = 0, n1 = 0;
        const bool g0 = B::good(f[i * 2].data(), f[i * 2].size(), n0), g1 = B::good(f[i * 2 + 1].data(), f[i * 2 + 1].size(), n1);
        const uint8_t me = b[i].me;
        b[i].begin(me);
        if (g0 || g1) {
            const int w = g0 && (!g1 || n0 > n1) ? 0 : 1;
            b[i].load(f[i * 2 + w].data());
            count[i] = w ? n1 : n0;
        }
        b[i].me = me;
    };
    struct Last {
        uint32_t t = 0;
        bool gone = false;
        std::vector<uint8_t> d;
    };
    for (int step = 0; step < 300 && bad.empty(); step++) {
        const int i = r(c);
        if (p(.05)) {
            on[i] = !on[i];
            if (on[i]) {
                const uint64_t was = b[i].sum();
                const bool saved = !b[i].changed;
                boot(i);
                if (saved && b[i].sum() != was) return "after the restart another book";
            }
            continue;
        }
        if (!on[i]) continue;
        if (p(.5)) {
            changes++;
            const size_t before = killed.size();
            const uint16_t node = 1 + r(6);
            uint8_t d[DATA] = {};
            const uint64_t was = b[i].sum();
            if (p(.25)) {
                Entry* o = b[i].find(P_NODE, node);
                if (o && !o->gone) old.push_back(*o);
                if (o && !o->gone) killed.push_back(std::vector<uint8_t>(o->d, o->d + 32));
                if (b[i].remove(P_NODE, node)) {
                    o = b[i].find(P_NODE, node);
                    for (auto v : o->d)
                        if (v) return "removed, and its key still lies there";
                    for (int k = 0; k < b[i].n; k++)
                        if ((b[i].e[k].page == P_THING || b[i].e[k].page == P_KEY || b[i].e[k].page >= OF_A_NODE) &&
                            b[i].e[k].id >> 4 == node && !b[i].e[k].gone)
                            return "its things are still there";
                }
            } else if (p(.12)) {
                later++;
                Entry x;
                x.ver = b[i].top + 1;
                x.by = b[i].me;
                const int w = r(3);
                x.page = w == 0 ? 6 + r(3) : w == 1 ? 70 + r(3) : (int)P_THING;
                x.id = w ? node << 4 | r(3) : r(300);
                if (w == 2) {
                    Thing t;
                    t.no = x.id & 15;
                    t.what = LIGHT;
                    t.does = 7;
                    t.to = 1;
                    t.danger = 1;
                    if (!thingIn(t, "Later", "", x.d)) return "?";
                    x.d[50] = WHAT_END + 2;
                    x.n = 72;
                } else {
                    x.n = r(81);
                    for (int k = 0; k < x.n; k++) x.d[k] = 1 + r(255);
                }
                if (!b[i].merge(x)) return "a later version's entry was thrown away";
                static Thing th[200];
                static uint16_t ids[200];
                const int m = b[i].all(th, ids, 200);
                if (w == 2)
                    for (int k = 0; k < m; k++)
                        if (ids[k] == x.id) return "a thing nobody understands is offered to the voice";
            } else if (Entry* w = b[i].find(P_NODE, node); w && !w->gone && p(.2)) {
                static const char* S[] = {"CTRL+C", "F18", "WIN+SHIFT+S"};
                const uint8_t no = r(3), co = r(3);
                const char* t = S[r(3)];
                if (!b[i].bindKey(node, no, co, t)) return "a person's shortcut was refused";
                const char* h = b[i].shortcut(node, no, 1, co);
                if (!h || strcmp(h, t)) return "the button does not press what was said";
            } else {
                int len;
                uint8_t pg = 1 + r(3);
                uint16_t id = node;
                if (pg == P_NODE) {
                    Entry* w = b[i].find(P_NODE, node);
                    if (w && !w->gone && p(.6))
                        memcpy(d, w->d, 32);
                    else
                        for (int k = 0; k < 32; k++) d[k] = g();
                    name(d + 32, W[r(6)]);
                    name(d + 56, RM[r(3)]);
                    len = 80;
                } else if (pg == P_THING) {
                    id = node << 4 | r(3);
                    Thing t;
                    t.no = id & 15;
                    t.what = p(.5) ? LIGHT : NUMBER;
                    t.does = 7;
                    t.to = 100;
                    t.danger = 1 + r(2);
                    if (!thingIn(t, W[r(6)], RM[r(3)], d)) return "a thing does not fit";
                    len = 72;
                } else {
                    id = r(8);
                    d[0] = node;
                    d[1] = r(3);
                    d[2] = node % 6 + 1;
                    d[3] = r(3);
                    d[4] = r(2);
                    d[5] = r(100);
                    len = 9;
                }
                if (!b[i].write(pg, id, d, len)) return "a person's change was refused";
                const Entry* o = b[i].find(pg, id);
                if (!o || o->gone || memcmp(o->d, d, len) || b[i].sum() == was) return "changed, and it is not in the book";
                for (int k = 0; k < b[i].n; k++)
                    if (&b[i].e[k] != o && b[i].e[k].ver >= o->ver) return "a change that is older than what its editor had seen";
            }
            if (p(.1)) {
                save(i, true);
                boot(i); /* not saved, so nobody was told "removed" */
                killed.resize(before);
            } else
                save(i, false);
            continue;
        }
        if (p(.15)) {
            junk++;
            Entry x = b[i].n ? b[i].e[r(b[i].n)] : Entry();
            const int k = r(4);
            if (k == 0)
                x.d[r(DATA)] ^= 1 << r(8);
            else if (k == 1)
                x.n = r(256);
            else if (k == 2)
                x.id = r(65536);
            else
                x.page = r(256);
            if (k) {
                x.ver = b[i].top + 5;
                if (b[i].merge(x) && !fits(x)) return "a senseless entry was taken";
            }
            Entry mad;
            mad.ver = 0xFFFFFFF0u;
            mad.page = P_NODE;
            mad.id = 1;
            mad.by = 200;
            mad.gone = true;
            if (b[i].merge(mad)) return "a mad Core locked the book";
            continue;
        }
        if (!old.empty() && p(.2)) {
            const Entry x = old[r(old.size())];
            b[i].merge(x);
            const Entry* o = b[i].find(P_NODE, x.id);
            if (o && o->ver < x.ver) return "?";
            if (o && !o->gone && o->ver == x.ver) {
                for (int k = 0; k < b[i].n; k++)
                    if (b[i].e[k].page == P_NODE && b[i].e[k].id == x.id && b[i].e[k].gone) return "??";
            }
        }
        const int k = r(c);
        if (k != i && on[k] && b[k].sum() != b[i].sum()) {
            std::vector<int> o(b[k].n);
            for (int z = 0; z < b[k].n; z++) o[z] = z;
            std::shuffle(o.begin(), o.end(), g);
            for (int z : o)
                if (!p(.2)) {
                    uint8_t w[ENTRY];
                    B::put(b[k].e[z], w);
                    b[i].merge(B::get(w));
                }
            if (p(.8)) save(i, false);
        }
    }
    if (!bad.empty()) return bad;
    for (int i = 0; i < c; i++) on[i] = true;
    for (auto& x : old) b[0].merge(x);
    std::vector<Entry> truth;
    for (int i = 0; i < c; i++)
        for (int z = 0; z < b[i].n; z++) {
            bool f_ = false;
            for (auto& t : truth)
                if (t.page == b[i].e[z].page && t.id == b[i].e[z].id) {
                    f_ = true;
                    if (B::newer(b[i].e[z], t)) t = b[i].e[z];
                }
            if (!f_) truth.push_back(b[i].e[z]);
        }
    for (int round = 0; round < 3; round++)
        for (int i = 0; i < c; i++)
            for (int k = 0; k < c; k++)
                if (i != k)
                    for (int z = 0; z < b[k].n; z++) b[i].merge(b[k].e[z]);
    for (int i = 0; i < c; i++) {
        if (b[i].sum() != b[0].sum()) return "all have talked, and the books differ";
        for (auto& t : truth) {
            if (t.page == P_DEAD) continue;
            const Entry* o = b[i].find(t.page, t.id);
            if (!o || o->ver != t.ver || ((o->gone != t.gone || memcmp(o->d, t.d, DATA)) && t.page != P_NODE))
                return "the last change did not win";
        }
    }
    for (auto& k : killed)
        for (int i = 0; i < c; i++)
            for (int z = 0; z < b[i].n; z++)
                if (b[i].e[z].page == P_NODE && !b[i].e[z].gone && !memcmp(b[i].e[z].d, k.data(), 32))
                    return "a removed Mini is back";
    uint16_t x, y;
    bool real = false;
    for (int i = 0; i < b[0].n; i++)
        for (int k = 0; k < i; k++) {
            auto& u = b[0].e[i];
            auto& v = b[0].e[k];
            if (u.page == P_THING && v.page == P_THING && !u.gone && !v.gone && sound(u) && sound(v) &&
                !strcasecmp((char*)u.d, (char*)v.d) && !strcasecmp(b[0].room(u), b[0].room(v)))
                real = true;
        }
    if (real != b[0].alike(x, y)) return "two that nobody can tell apart, and it says nothing";
    return "";
}
int main(int c, char** v) {
    const int H = c > 1 ? atoi(v[1]) : 1000;
    if (const std::string e = buttons(); !e.empty()) {
        printf("BROKEN: %s\n", e.c_str());
        return 1;
    }
    if (!twins()) {
        puts("BROKEN: two removed keys with one short number");
        return 1;
    }
    for (int i = 1; i <= H; i++) {
        const std::string e = home(i);
        if (!e.empty()) {
            printf("BROKEN in home %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    printf("the book: %d homes, %ld changes on several computers, %ld power cuts while writing, %ld senseless entries, %ld of a "
           "later version: all end alike\n",
           H, changes, cuts, junk, later);
}
