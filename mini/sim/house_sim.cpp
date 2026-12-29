// The computer's side (house.h) against real Minis (pair.h Plug) and a Core (peers.h, book.h): cables that lose and damage,
// boards swapped, the plug pulled, the program ended anywhere, other homes, nonsense, a slow cable. ./house [homes]
#include <algorithm>
#include "house.h"
#include <cstdlib>
#include <map>
#include <random>
#include <set>
using namespace hm;
static long set_ = 0, refused = 0, killed = 0, swapped = 0, synced = 0, slowOnes = 0;
static std::mt19937_64 g;
static uint32_t r(uint32_t n) { return (uint32_t)(g() % n); }
static bool p(double x) { return (double)(g() >> 11) * 0x1.0p-53 < x; }
static void rnd(uint8_t* b, size_t n) {
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)g();
}
struct Store {
    std::vector<uint8_t> s[2];
    bool put(int k, const uint8_t* b, size_t n) {
        s[k].assign(b, b + n);
        return true;
    }
    size_t get(int k, uint8_t* b, size_t max) {
        if (s[k].empty() || s[k].size() > max) return 0;
        memcpy(b, s[k].data(), s[k].size());
        return s[k].size();
    }
    bool wipe(int k) {
        s[k].clear();
        return true;
    }
};
struct Mini {
    Store st;
    Plug<Store> plug{st};
    Thing t[4];
    int n = 0;
    bool mad = false;
    explicit Mini(int no) {
        for (int i = 0; i < 6; i++) plug.mac[i] = (uint8_t)(no * 31 + i * 7 + 1);
        n = 1 + r(3);
        for (int i = 0; i < n; i++) {
            t[i] = Thing();
            t[i].no = i;
            t[i].what = i == 0 ? MIC : i == 1 ? LIGHT : BUTTON;
            t[i].does = i == 0 ? READ | TELLS : i == 1 ? 7 : TELLS;
            t[i].to = i == 1 ? 100 : 0;
            t[i].danger = i == 1;
            strcpy(t[i].name, i == 0 ? "Microphone" : i == 1 ? "Light" : "Button");
        }
        plug.things = t;
        plug.nThings = n;
        plug.load();
    }
    size_t answer(const uint8_t* in, int k, uint8_t* o) {
        size_t z = plug.take(in, k, o);
        if (mad && z > 40 && in[0] == WHAT_HAVE) o[3 + WHO_LEN + 1 + r(20)] ^= 0xFF;
        return z;
    }
};
static std::string checkHome(House& h) {
    std::set<int> nodes;
    for (auto& k : h.known)
        if (!nodes.insert(k.node).second) return "one number for two Minis";
    return "";
}
static std::string setup() {
    static House h, other;
    h = House();
    other = House();
    h.fresh(rnd);
    other.fresh(rnd);
    const uint8_t c[8] = {1, 3, 1, 2, 3, 4, 5, 6};
    memcpy(h.cores, c, 8);
    memcpy(other.cores, c, 8);
    std::vector<Mini> m;
    const int n = 2 + r(5);
    for (int i = 0; i < n; i++) m.emplace_back(i + 1);
    for (auto& x : m) {
        x.plug.st = &x.st;
        x.plug.things = x.t;
    }
    std::vector<uint8_t> disk = h.plain();
    std::map<int, std::string> given;
    uint32_t t = p(.2) ? 0xFFFFE000u : r(100000);
    for (int turn = 0; turn < 12; turn++) {
        int i = r(n);
        const bool strange = p(.15);
        House& mineH = strange ? other : h;
        const bool yes = p(.5);
        const bool core = p(.1);
        m[i].mad = p(.06);
        const bool had = m[i].plug.has, hadOther = had && memcmp(m[i].plug.p.home, mineH.home, 8);
        const std::string nm = "Mini " + std::to_string(r(50));
        Adopt a(mineH, rnd, core ? Adopt::CORE : Adopt::MINI, nm, "Hall", 2, yes);
        a.start(t);
        set_++;
        auto live = [&] {
            int k = 0;
            for (int j = 0; j < mineH.book.n; j++) k += !mineH.book.e[j].gone;
            return k;
        };
        const int before = live();
        const double lose = p(.5) ? 0 : .25;
        const uint32_t t0 = t;
        bool cut = false, exchanged = false;
        int cur = i;
        uint8_t o[P_MAX], b[P_MAX];
        while (a.state == Adopt::WORKING && !cut) {
            if (a.mustSave) {
                if (p(.06)) {
                    cut = true;
                    break;
                }
                if (&mineH == &h) disk = h.plain();
                if (p(.06)) {
                    cut = true;
                    break;
                }
                a.saved();
            }
            const size_t k = a.out(t, o);
            if (a.mustSave && k) return "handed over before it was saved";
            if (k) {
                if (o[0] == GIVE && &mineH == &h) {
                    House* z = new House();
                    const bool ok = z->read(disk.data(), disk.size());
                    bool in = false;
                    for (auto& q : z->known)
                        if (!memcmp(q.mac, m[cur].plug.mac, 6)) in = q.hasFresh;
                    delete z;
                    if (!core && cur == i && (!ok || !in)) return "a key on its way that is not on the disk";
                }
                if (p(.01) && !exchanged && n > 1) {
                    cur = (i + 1) % n;
                    exchanged = true;
                    swapped++;
                }
                if (!p(lose)) {
                    const bool was = m[cur].plug.has;
                    uint8_t wasHome[8];
                    memcpy(wasHome, m[cur].plug.p.home, 8);
                    const size_t z = m[cur].answer(o, (int)k, b);
                    if (o[0] == GIVE && was && memcmp(wasHome, m[cur].plug.p.home, 8) && !yes)
                        return "taken from another home without a yes";
                    if (!p(lose)) a.in(b, (int)z, t + 5);
                }
            }
            if (p(.002)) {
                cut = true;
                break;
            }
            t += 10;
            if (t - t0 > 60000) return "it never ends";
        }
        if (cut) {
            killed++;
            h.read(disk.data(), disk.size());
            if (!h.open) return "the disk's copy is not readable";
        } else {
            if (a.mustSave) {
                if (&mineH == &h) disk = h.plain();
                a.saved();
            }
            for (int k = 0; k < n; k++)
                if (!memcmp(a.mac, m[k].plug.mac, 6))
                    i = k;  // the board that answered: it may have been swapped before its first word
            if (a.state == Adopt::GOOD) {
                if (!core) {
                    const Entry* e = mineH.node(a.node);
                    if (!e || memcmp(e->d, m[i].plug.p.key, 32)) return "good, and the Mini has another key";
                    if (nm != (const char*)e->d + 32) return "good, and not the name that was given";
                    int things = 0;
                    for (int k = 0; k < mineH.book.n; k++)
                        things += mineH.book.e[k].page == P_THING && !mineH.book.e[k].gone && mineH.book.e[k].id >> 4 == a.node;
                    if (things < m[i].n) return "good, and not all it has is in the book";
                    if (!strange) {
                        const Entry* q = m[i].n > 1 ? h.book.find(P_THING, a.node << 4 | 1) : nullptr;
                        if (q && given.count(a.node) && given[a.node] != (const char*)q->d)
                            return "a name that a person gave is gone";
                        if (q && p(.5)) {
                            h.thing(a.node, 1, "My lamp", "Hall");
                            given[a.node] = "My lamp";
                            disk = h.plain();
                        }
                    }
                } else if (memcmp(m[i].plug.p.key, mineH.key, 32))
                    return "good, and the Core does not have the home's key";
            } else {
                refused++;
                if (a.why.empty()) return "bad, and no word why";
                if (a.ask && yes) return "asks although the answer was yes";
                if (live() != before) return "it did not work, and something was written down all the same";
                if (lose == 0 && !exchanged && !m[i].mad && !core && !(hadOther && !yes) &&
                    a.why.find("add one first") == std::string::npos && a.why != "it belongs to another home")
                    return "nothing was wrong, and it did not work: " + a.why;
            }
        }
        for (auto& x : m)
            if (x.plug.has && x.plug.p.node < 48 && !memcmp(x.plug.p.home, h.home, 8)) {
                const Known k = h.asKnown(x.plug.mac);
                if (!(k.hasKey && !memcmp(k.key, x.plug.p.key, 32)) && !(k.hasFresh && !memcmp(k.fresh, x.plug.p.key, 32)))
                    return "a Mini has a key of this home that the home does not know";
            }
        if (std::string e = checkHome(h); !e.empty()) return e;
        for (auto& x : m) {
            x.plug.load();
            x.mad = false;
        }
        if (core && a.state == Adopt::GOOD) {
            m[i] = Mini(i + 1);
            m[i].plug.st = &m[i].st;
            m[i].plug.things = m[i].t;
            memcpy(h.cores, c, 8);
            memcpy(other.cores, c, 8);
            disk = h.plain();
        }
    }
    return "";
}
// A HID-Fi was lost: the home gets new keys, and everything a person has named stays
static long renewed = 0;
static std::string lost() {
    static House h;
    h = House();
    h.fresh(rnd);
    const uint8_t c[8] = {1, 0, 1, 2, 3, 4, 5, 6};
    memcpy(h.cores, c, 8);
    std::vector<Mini> m;
    const int n = 1 + r(6);
    for (int i = 0; i < n; i++) m.emplace_back(i + 1);
    for (auto& x : m) {
        x.plug.st = &x.st;
        x.plug.things = x.t;
    }
    uint32_t t = 0;
    auto put = [&](Mini& x, const std::string& name, bool yes, Adopt& a) {
        a.start(t);
        uint8_t o[P_MAX], b[P_MAX];
        while (a.state == Adopt::WORKING && t < 200000) {
            if (a.mustSave) a.saved();
            if (const size_t k = a.out(t, o)) {
                const size_t z = x.answer(o, (int)k, b);
                a.in(b, (int)z, t + 5);
            }
            t += 10;
        }
        return a.state == Adopt::GOOD;
    };
    std::map<int, std::string> name, room, lamp, press;
    for (int i = 0; i < n; i++) {
        Adopt a(h, rnd, Adopt::MINI, "Mini " + std::to_string(i), "Room " + std::to_string(r(3)), 0, false);
        if (!put(m[i], "", false, a)) return "it could not be set up";
        const Entry* e = h.node(a.node);
        name[a.node] = (const char*)e->d + 32;
        room[a.node] = (const char*)e->d + 56;
        if (m[i].n > 1 && p(.6)) {
            h.thing(a.node, 1, "My lamp", "Attic");
            lamp[a.node] = "My lamp";
        }
        if (m[i].n > 2 && p(.6)) {
            h.shortcut(a.node, 2, 0, "CTRL+M");
            press[a.node] = "CTRL+M";
        }
    }
    if (n > 1 && p(.3)) {
        const int x = m[0].plug.p.node;
        h.remove(x);
        name.erase(x);
        lamp.erase(x);
        press.erase(x);
    }
    std::vector<std::vector<uint8_t>> keys;
    keys.push_back(std::vector<uint8_t>(h.key, h.key + 32));
    keys.push_back(std::vector<uint8_t>(h.home, h.home + 8));
    for (auto& x : m) keys.push_back(std::vector<uint8_t>(x.plug.p.key, x.plug.p.key + 32));
    h.renew(rnd);
    renewed++;
    std::vector<uint8_t> all = h.plain();
    for (auto& k : keys)
        if (std::search(all.begin(), all.end(), k.begin(), k.end()) != all.end())
            return "a key of the lost home is still in the new one";
    static House z;
    if (!z.read(all.data(), all.size())) return "the new home cannot be read";
    h = z;
    if (h.cores[0]) return "a HID-Fi of the old home is still trusted";
    auto same = [&](const char* when) -> std::string {
        for (auto& q : name) {
            const Entry* e = h.node(q.first);
            if (!e || q.second != (const char*)e->d + 32 || room[q.first] != (const char*)e->d + 56)
                return std::string("a name or a room is gone ") + when;
        }
        for (auto& q : lamp) {
            const Entry* e = h.book.find(P_THING, q.first << 4 | 1);
            if (!e || e->gone || q.second != (const char*)e->d) return std::string("a lamp's name is gone ") + when;
        }
        for (auto& q : press) {
            const Entry* e = h.book.find(P_KEY, q.first << 4 | 2);
            uint8_t w[8];
            if (!e || e->gone || q.second != (const char*)e->d + 1) return std::string("a shortcut is gone ") + when;
            House::Bk::nameOf(h.node(q.first)->d, w);
            if (memcmp(w, e->d + 48, 8)) return std::string("a shortcut that is not this Mini's ") + when;
        }
        return "";
    };
    if (std::string e = same("at once"); !e.empty()) return e;
    for (auto& q : name)
        if (!h.old(q.first)) return "nobody says that this Mini has to be plugged in";
    if ((h.list().find("\"old\":true") != std::string::npos) != !name.empty()) return "the list does not say it";
    memcpy(h.cores, c, 8);
    for (auto& x : m) {
        const int no = x.plug.p.node;
        if (!name.count(no)) continue;
        Adopt a(h, rnd, Adopt::MINI, name[no], room[no], 0, false);
        if (put(x, "", false, a) || !a.ask) return "a Mini with an old key is taken without a yes";
        if (!h.old(no)) return "asked, and now nobody says that it is still an old one";
        Adopt b(h, rnd, Adopt::MINI, name[no], room[no], 0, true);
        if (!put(x, "", true, b)) return "it does not get its new key: " + b.why;
        if (b.node != no || h.old(no) || memcmp(h.node(no)->d, x.plug.p.key, 32)) return "it is another one now";
    }
    return same("after they were plugged in");
}
// The Core: what mini.h does with S, B, K, on a line of `rate` ms for each message in each direction
static std::string line() {
    static House h;
    static Book<600> cb;
    h = House();
    h.fresh(rnd);
    cb.begin(3);
    const int nodes = r(26);
    for (int i = 1; i <= nodes; i++) {
        uint8_t k[32];
        rnd(k, 32);
        h.writeNode(i, k, "Mini", "Hall");
        for (int j = 0; j < 4; j++) {
            Thing t;
            t.no = j;
            t.what = LIGHT;
            t.does = 7;
            t.to = 1;
            t.danger = 1;
            uint8_t d[72];
            thingIn(t, "Lamp", "", d);
            h.book.write(P_THING, i << 4 | j, d, 72);
        }
    }
    if (p(.4)) {
        uint8_t d[80] = {};
        rnd(d, 32);
        strcpy((char*)d + 32, "Core's");
        cb.write(P_NODE, 40, d, 80);
    }
    Peers C;
    const uint32_t rate = p(.4) ? 36 : 1, writes = p(.5) ? 300 : 3000 + r(4000), t0 = p(.2) ? 0xFFFFF800u : r(100000);
    slowOnes += rate > 1;
    uint64_t s;
    rnd((uint8_t*)&s, 8);
    C.start(3, h.key, s, t0);
    CoreLine L(h, rnd, 15, true);
    L.start(t0);
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> up, down;
    uint32_t upFree = t0, downFree = t0, dirty = 0, giveAt = 0;
    int giving = -1;
    bool onFlash = true;
    uint32_t sumAt = 0;
    uint8_t w[PEER_WIRE], x[PEER_MOST], back[PEER_WIRE];
    auto send = [&](const uint8_t* m, size_t n, uint32_t t) {
        const size_t z = C.say(m, n, t, w);
        downFree = ((int32_t)(downFree - t) > 0 ? downFree : t) + rate;
        down.push_back({downFree, std::vector<uint8_t>(w, w + z)});
    };
    auto sum = [&](char c, uint32_t t) {
        uint8_t m[9];
        m[0] = c;
        const uint64_t v = cb.sum();
        for (int i = 0; i < 8; i++) m[1 + i] = (uint8_t)(v >> (8 * i));
        send(m, 9, t);
    };
    uint32_t listening = 0;
    for (uint32_t t = t0; t - t0 < 40000; t++) {
        std::vector<uint8_t> o;
        if ((int32_t)(upFree - t) <= 0 || HM_FAULT == 238)
            while (L.out(t, o)) {
                upFree = ((int32_t)(upFree - t) > 0 ? upFree : t) + rate;
                up.push_back({upFree, o});
                if (HM_FAULT != 238 && (rate > 1 || up.size() > 63)) break;  // a quick line takes all there is, as the app does
            }
        while (!up.empty() && (int32_t)(t - up.front().first) >= 0) {
            auto m = std::move(up.front().second);
            up.erase(up.begin());
            size_t bn, xn;
            uint64_t q;
            rnd((uint8_t*)&q, 8);
            const auto k = C.take(m.data(), m.size(), t, q, back, bn, x, xn);
            if (bn) {
                downFree = ((int32_t)(downFree - t) > 0 ? downFree : t) + rate;
                down.push_back({downFree, std::vector<uint8_t>(back, back + bn)});
            }
            if (k == Peers::ASKED) sumAt = t + 40;
            if (k != Peers::NEWS) continue;
            if (x[0] == 'V') {
                if (listening && t - listening < 3000)
                    return "\"I listen\" is said again and again: small messages fill the board's WiFi";
                listening = stamp(t);
            }
            if (x[0] == 'B') {
                if (cb.merge(Book<600>::get(x + 1))) {
                    dirty = stamp(t);
                    onFlash = false;
                    sumAt = t + 60;
                }
            } else if (x[0] == 'S') {
                uint64_t v = 0;
                for (int i = 0; i < 8; i++) v |= (uint64_t)x[1 + i] << (8 * i);
                if (v != cb.sum()) {
                    if (giving < 0 && (!giveAt || t - giveAt > 1000)) giving = 0;
                } else if (onFlash)
                    sum('K', t);
                sumAt = t + 30;
            }
        }
        if (dirty && t - dirty > writes) {
            dirty = 0;
            onFlash = true;
            sum('K', t);
        }
        if (sumAt && (int32_t)(t - sumAt) >= 0) {
            sumAt = 0;
            sum('S', t);
        }
        if (giving >= 0 && (int32_t)(downFree - t) <= 0) {
            if (giving < cb.n) {
                uint8_t m[1 + ENTRY];
                m[0] = 'B';
                Book<600>::put(cb.e[giving++], m + 1);
                send(m, sizeof m, t);
            } else {
                giving = -1;
                giveAt = stamp(t);
                sumAt = t;
            }
        }
        while (!down.empty() && (int32_t)(t - down.front().first) >= 0) {
            auto m = std::move(down.front().second);
            down.erase(down.begin());
            L.in(m.data(), m.size(), t);
        }
        if (L.kept && !(onFlash && cb.sum() == h.book.sum())) return "told as kept, and it is not on the Core's flash";
        if (L.kept) {
            synced++;
            if (cb.n != h.book.n) return "?";
            return "";
        }
        if (L.dead(t)) return "the line is called dead, and the Core is there";
    }
    return rate > 1 ? "a slow cable: the two never have the same book" : "the two never have the same book";
}
int main(int c, char** v) {
    const int H = c > 1 ? atoi(v[1]) : 400;
    for (int i = 1; i <= H; i++) {
        g.seed(i);
        std::string e = setup();
        if (e.empty() && i % 3 == 0) e = line();
        if (e.empty() && i % 3 == 1) e = lost();
        if (!e.empty()) {
            printf("BROKEN in home %d: %s\n", i, e.c_str());
            return 1;
        }
    }
    {
        static House h;
        h.fresh(rnd);
        Adopt a(h, rnd, Adopt::LOOK);
        a.start(0);
        uint8_t o[P_MAX];
        uint32_t t = 0;
        for (; t < 30000 && a.state == Adopt::WORKING; t += 10) a.out(t, o);
        if (a.state != Adopt::BAD || t > 13000) {
            puts("BROKEN: an empty cable, and it waits for ever");
            return 1;
        }
        static House z;
        z.fresh(rnd);
        std::vector<uint8_t> q = h.plain();
        if (!z.read(q.data(), q.size())) {
            puts("BROKEN: cannot read what it wrote");
            return 1;
        }
        for (size_t i = 0; i < q.size(); i += 7)
            if (z.read(q.data(), i)) {
                puts("BROKEN: a cut file is taken");
                return 1;
            }
    }
    printf("the computer's side: %d homes, %ld times a board set up, %ld refused with a word, %ld times the program ended in the "
           "middle, %ld boards swapped; %ld books handed over and kept, %ld of them on a slow cable; %ld homes got new keys\n",
           H, set_, refused, killed, swapped, synced, slowOnes, renewed);
}
