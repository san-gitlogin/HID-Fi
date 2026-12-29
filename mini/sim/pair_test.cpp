// Pairing in a thousand unlucky homes: cables pulled, lines damaged, power lost while writing, computers that crash, Minis that
// are erased, moved, taken over.
#include "pair.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>
using namespace hm;
using std::string;
static std::mt19937_64 R;
static uint32_t r(uint32_t n) { return R() % n; }
static bool p(double x) { return r(1000000) < x * 1e6; }
static void rnd(uint8_t* b, int n) {
    for (int i = 0; i < n; i++) b[i] = R();
}
static int world;
static void broken(const char* w) {
    printf("BROKEN in home %d: %s\n", world, w);
    exit(1);
}
struct Dead {};
struct Flash {
    std::vector<uint8_t> v[2];
    double die = 0, fail = 0;  // as the real one behaved: whoever loses power while writing may find the old piece, the new one,
                               // half of it, or nothing
    void step(int k, std::vector<uint8_t> n) {
        if (p(die)) {
            const int w = r(4);
            if (w == 1)
                v[k] = n;
            else if (w == 2) {
                v[k] = n;
                v[k].resize(r(n.size() + 1));
            } else if (w == 3)
                v[k].clear();
            throw Dead();
        }
        v[k] = n;
        if (p(die)) throw Dead();
    }
    bool put(int k, const uint8_t* b, size_t n) {
        if (p(fail)) {
            if (p(.5)) v[k].clear();
            return false;
        }
        step(k, std::vector<uint8_t>(b, b + n));
        return true;
    }
    size_t get(int k, uint8_t* b, size_t m) {
        if (v[k].empty() || v[k].size() > m) return 0;
        memcpy(b, v[k].data(), v[k].size());
        return v[k].size();
    }
    bool wipe(int k) {
        step(k, {});
        return true;
    }
};
static std::set<std::pair<string, uint32_t>> used;
static std::vector<string> keys;
struct Mini {
    Flash f;
    uint32_t count = 0;
    uint8_t mac[6];
    Plug<Flash> g{f};
    Lines in;
    void boot() {
        in = Lines();
        g = Plug<Flash>(f);
        memcpy(g.mac, mac, 6);
        g.starts = ++count;
        g.load();
        if (g.has && !used.insert({string((char*)g.p.key, 32), count}).second) broken("a key was used twice with the same start");
    }
    string hear(const string& s) {
        string out;
        for (char c : s) {
            const int n = in.take(c);
            if (!n) continue;
            uint8_t o[P_MAX];
            char l[P_LINE];
            const size_t k = g.take(in.b, n, o);
            out.append(l, toLine(o, k, l));
            if (g.changed) boot();
        }
        return out;
    }
};
struct Holds {
    bool has = false;
    string key, home;
    bool operator==(const Holds& o) const { return has == o.has && key == o.key && home == o.home; }
    bool operator!=(const Holds& o) const { return !(*this == o); }
};
static Holds holds(const Mini& m) {
    Flash f = m.f;
    f.die = f.fail = 0;
    Plug<Flash> g(f);
    g.load();
    Holds h;
    h.has = g.has;
    if (g.has) {
        h.key.assign((char*)g.p.key, 32);
        h.home.assign((char*)g.p.home, 8);
    }
    return h;
}
static string hexOf(const uint8_t* b, int n) {
    string s;
    char t[3];
    for (int i = 0; i < n; i++) {
        snprintf(t, 3, "%02x", b[i]);
        s += t;
    }
    return s;
}
static string noise(string s, double bad) {
    if (s.size() && p(bad)) {
        const int w = r(4);
        if (w == 0)
            s.resize(r(s.size() + 1));
        else if (w == 1)
            s[r(s.size())] ^= 1 << r(7);
        else if (w == 2)
            s = "ESP-ROM:esp32c3-api1\r\nboot:0x8\r\n" + s;
        else
            s.erase(r(s.size()), 1 + r(5));
    }
    return s;
}
struct Core {
    Target t;
    bool on = true;
};
struct Home {
    uint8_t id[8];
    std::map<string, Known> book;
    std::vector<Core> cores;
    uint16_t next = 1;
};
int main(int ac, char** av) {
    const int worlds = ac > 1 ? atoi(av[1]) : 3000;
    long paired = 0, asked = 0, lost = 0, moved = 0, taken = 0;
    {
        Lines l;
        for (int i = 0; i < 2000000; i++)
            if (l.take("HFM 0123456789abcdef\n\r x"[r(24)]) > 0) broken("noise was taken for a message");
        string s = "\nHFM ";
        s += string(5000, 'a') + "\n";
        int got = 0;
        for (char c : s) got = l.take(c);
        if (got != -1) broken("an endless line was taken");
    }
    for (world = 0; world < worlds; world++) {
        R.seed(world);
        used.clear();
        keys.clear();
        std::vector<Mini> M(3);
        std::vector<Home> H(2);
        for (auto& m : M) {
            rnd(m.mac, 6);
            m.boot();
        }
        for (auto& h : H) {
            rnd(h.id, 8);
            h.cores.resize(1 + r(3));
            for (size_t i = 0; i < h.cores.size(); i++) h.cores[i].t.start(i, R(), 0);
        }
        std::map<string, string> given;
        const double bad = p(.3) ? 0 : .15;
        uint8_t seq = 0;
        std::vector<std::pair<Core*, Frame>> tape;
        auto round = [&](Home& h, int plugged, bool yes, bool rough) {  // the person clicks once; what comes back
            Mini* m = &M[plugged];
            const string want((char*)m->mac, 6);
            Known& saved = h.book[want];
            if (!saved.node) {
                memcpy(saved.mac, m->mac, 6);
                saved.node = h.next++;
            }
            for (int tries = 0; tries < (rough ? 4 : 8); tries++) {
                Known e = saved;
                uint8_t ask[ASK], o[P_MAX];
                rnd(ask, ASK);
                char l[P_LINE];
                const double nb = rough ? bad : 0;
                bool have = false;
                uint8_t who[WHO_LEN], res = 0;
                auto talk = [&](size_t n) {
                    ++seq;
                    o[1] = seq;
                    const string line = "\n" + string(l, toLine(o, n, l));
                    have = false;
                    string back;
                    m->f.die = rough ? .06 : 0;
                    m->f.fail = rough ? .03 : 0;
                    const Holds before = holds(*m);
                    bool died = false;
                    try {
                        back = m->hear(noise(line, nb));
                    } catch (Dead&) {
                        died = true;
                        lost++;
                    }
                    m->f.die = m->f.fail = 0;
                    if (died) {
                        m->boot();
                        const Holds now = holds(*m);
                        if (now != before && !(now.has && now.key == given[want] && want == string((char*)m->mac, 6)))
                            broken("power was lost while writing and the Mini has neither the old home nor the new one");
                    }
                    for (auto& k : keys)
                        if (back.find(k) != string::npos) broken("a key came out over the cable");
                    back = noise(back, nb);
                    Lines c;
                    for (char x : back) {
                        const int k = c.take(x);
                        if (k == (int)(3 + WHO_LEN) && c.b[1] == seq && c.b[0] == (o[0] | ANSWER)) {
                            have = true;
                            res = c.b[2];
                            memcpy(who, c.b + 3, WHO_LEN);
                        }
                    }
                };
                Mini* const mine = m;
                if (rough && p(.05)) m = &M[r(3)];  // somebody plugged in another one
                talk(askWho(0, ask, o));
                m = mine;
                if (!have) continue;
                const Step s = decide(e, ask, who, yes, [](uint8_t* k) { rnd(k, 32); });
                if (s == WRONG_ONE) {
                    moved++;
                    return s;
                }
                if (s == ASK_PERSON) {
                    asked++;
                    return s;
                }
                if (rough && p(.05)) return s;  // the computer crashed before it saved
                saved = e;
                if (rough && p(.05)) return s;  // ... and right after
                if (s == READY) {
                    if (!m->g.has || memcmp(m->g.p.key, e.key, 32)) broken("told ready, but the Mini has another key");
                    paired++;
                    return s;
                }
                keys.push_back(hexOf(e.fresh, 12));
                given[want] = string(
                    (char*)e.fresh,
                    32);  // a line that lost only its end is completed by the next one: the key may arrive with the next question
                Paired q;
                memcpy(q.home, h.id, 8);
                memcpy(q.key, e.fresh, 32);
                q.node = e.node;
                q.n = h.cores.size();
                for (int i = 0; i < q.n; i++) q.core[i][0] = i;
                Mini* const w = m;
                if (rough && p(.05)) m = &M[r(3)];  // the cable is moved to another one just now
                const bool had = m->g.has;
                const string oldKey((char*)m->g.p.key, 32);
                const Holds had0 = holds(*m);
                rnd(ask, ASK);
                talk(giveIt(0, ask, e.mac, yes, q, o));
                if (m != w && holds(*m) != had0) broken("the cable was moved and another Mini took the key");
                if (had && !yes && holds(*m) != had0) broken("a Mini with a home was taken over and nobody said yes");
                if (had && holds(*m) != had0) taken++;
                if (have && res == G_OK && holds(*m).key != string((char*)q.key, 32))
                    broken("the Mini said done and has not kept it");
                if (!m->g.has && had) broken("a Mini lost its home without getting a new one");
                m = w;
            }
            return GIVE_IT;
        };
        auto tell = [&](Home& h, bool all) {
            for (auto& [k, e] : h.book)
                if (e.hasKey)
                    for (size_t i = 0; i < h.cores.size(); i++)
                        if (all || (h.cores[i].on && (!(e.told >> i & 1) || p(.2)))) {
                            h.cores[i].t.pair(e.node, Open::r32(e.key) | (uint64_t)Open::r32(e.key + 4) << 32);
                            e.told |= 1u << i;
                        }
        };
        std::vector<Sender> S(3);
        auto press = [&](int i, Home& h, bool must) {  // the real rules of link.h, on every Core of the home
            Mini& m = M[i];
            if (!m.g.has || memcmp(m.g.p.home, h.id, 8)) return;
            const uint64_t k = Open::r32(m.g.p.key) | (uint64_t)Open::r32(m.g.p.key + 4) << 32;
            for (auto& c : h.cores) {
                Sender& s = S[i];
                if (s.start != m.count || s.key != k) {
                    s = Sender();
                    s.start = m.count;
                    s.key = k;
                }
                s.id = m.g.p.node;
                bool did = false;
                uint32_t t = 0;
                s.press(c.t.id, 1, t);
                for (; t < 400 && s.r == WAITING; t += 5) {
                    Frame f, a;
                    bool act;
                    if (!s.send(t, f)) continue;
                    if (f.type == HELLO) {
                        if (good(c.t.key[f.node], f)) s.take(c.t.here(f, t), t);
                        continue;
                    }
                    if (c.t.take(f, t, act, a)) {
                        did |= act;
                        if (act) tape.push_back({&c, f});
                        s.take(a, t);
                    }
                }
                if (must && !did) broken("the Mini is paired and a Core does not act on it");
            }
        };
        for (int ev = 0; ev < 30; ev++) {
            const int i = r(3);
            Home& h = H[p(.8) ? 0 : 1];
            if (p(.5))
                round(h, i, p(.3), true);
            else if (p(.15)) {
                M[i].f.v[0].clear();
                M[i].f.v[1].clear();
                M[i].count = 0;
                M[i].boot();
            } else if (p(.3))
                M[i].boot();
            else if (p(.4))
                tell(h, false);
            else
                press(i, h, false);
            if (p(.1)) h.cores[r(h.cores.size())].on = p(.6);
            if (tape.size() && p(.3)) {
                auto& [c, f] = tape[r(tape.size())];
                Frame a;
                bool act;
                if (c->t.take(f, 0, act, a) && act) broken("a recording was carried out");
            }
        }
        // the evening is calm: everything has to work, whatever happened before
        for (int i = 0; i < 3; i++) {
            if (round(H[0], i, true, false) != READY) broken("in a calm home pairing does not come to an end");
        }
        // one more try on the same Mini that is cut short must not lock out the key it has
        {
            Known& e = H[0].book[string((char*)M[0].mac, 6)];
            uint8_t ask[ASK] = {}, w[WHO_LEN] = {};
            memcpy(w + 1, M[0].mac, 6);
            w[0] = 1;
            Known x = e;
            decide(x, ask, w, true, [](uint8_t* k) { rnd(k, 32); });
            e = x;
        }  // somebody asked for a new key, then the cable came out
        tell(H[0], true);
        tell(H[0], true);
        for (int i = 0; i < 3; i++) {
            M[i].boot();
            press(i, H[0], true);
        }
        for (auto& [c, f] : tape) {
            Frame a;
            bool act;
            if (c->t.take(f, 0, act, a) && act) broken("a recording was carried out");
        }
        tell(H[0], true);
        for (auto& [c, f] : tape) {
            Frame a;
            bool act;
            if (c->t.take(f, 0, act, a) && act) broken("a recording was carried out after the key was told again");
        }
        // an old proof is no proof
        {
            uint8_t a1[ASK], a2[ASK], o[P_MAX], q[P_MAX];
            rnd(a1, ASK);
            rnd(a2, ASK);
            M[0].g.take(q, askWho(1, a1, q), o);
            if (!proves(M[0].g.p.key, a1, o + 3) || proves(M[0].g.p.key, a2, o + 3)) broken("an old proof was accepted");
            Paired other;
            rnd(other.home, 8);
            rnd(other.key, 32);
            other.node = 1;
            const Holds mine = holds(M[0]);
            const size_t n = M[0].g.take(q, giveIt(2, a1, M[0].mac, false, other, q), o);  // another computer that does not ask
            if (holds(M[0]) != mine || n != 3 + WHO_LEN || o[2] != G_HAS_HOME)
                broken("a computer that did not ask the person took the Mini over");
            Paired z = M[0].g.p;
            memset(z.key, 0, 32);
            const Holds b = holds(M[0]);
            M[0].g.take(q, giveIt(2, a1, M[0].mac, true, z, q), o);
            if (holds(M[0]) != b) broken("a key of nothing but zeros was taken");
            M[0].boot();
            if (M[0].f.v[0].size() && M[0].f.v[1].size()) broken("a key that was given up still lies in the flash");
            M[0].g.take(q, forgetIt(3, a1, M[0].mac, H[1].id, q), o);
            if (o[2] == G_OK || holds(M[0]) != mine) broken("another home made it forget");
            for (int k = 0; k < 6; k++) {
                M[0].f.die = .3;
                bool died = false;
                try {
                    M[0].g.take(q, forgetIt(4, a1, M[0].mac, H[0].id, q), o);
                } catch (Dead&) {
                    died = true;
                }
                M[0].f.die = 0;
                const Holds now = holds(M[0]);
                if (now.has && now != mine) broken("forgetting brought an older key back");
                if (!died) {
                    if (o[2] != G_OK || now.has || M[0].f.v[0].size() || M[0].f.v[1].size())
                        broken("it said forgotten and was not");
                    break;
                }
                M[0].boot();
                if (!M[0].g.has) break;
            }
        }
    }
    printf("pairing: %d homes, %ld times ready, %ld times the person was asked, %ld times taken over, %ld times the power went "
           "while writing, %ld times another Mini was on the cable\n",
           worlds, paired, asked, taken, lost, moved);
}
