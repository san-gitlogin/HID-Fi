// A new program for a whole home, a few thousand times: gaps, forgers, power cuts, bad programs, Cores that restart, nodes of
// another kind, a newer program in the middle.
#include "update.h"
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <vector>
using namespace hm;
typedef std::vector<uint8_t> Bytes;
static std::mt19937 R;
static uint32_t r(uint32_t n) { return R() % n; }
static bool p(double x) { return r(1000000) < x * 1e6; }
static int world;
static void broken(const char* w) {
    printf("BROKEN in home %d: %s\n", world, w);
    exit(1);
}
struct Program {
    Bytes image, table;
    Sheet s;
    uint8_t sheet[SHEET], sig[SIG];
    int health;
};  // health: 0 good, 1 crashes at once, 2 runs but cannot speak
static const uint8_t MAKER[16] = {42, 1, 7}, THIEF[16] = {66, 6};
static void sign(const uint8_t* who, const uint8_t* sheet, uint8_t* sig) {
    uint8_t b[16 + SHEET];
    memcpy(b, who, 16);
    memcpy(b + 16, sheet, SHEET);
    sha(b, sizeof b, sig);
    memset(sig + 32, 0, 32);
}
static bool proven(const uint8_t* sheet, const uint8_t* sig) {
    uint8_t t[SIG];
    sign(MAKER, sheet, t);
    return !memcmp(t, sig, SIG);
}
static Program make(uint8_t chip, uint8_t line, uint32_t v, int health, const uint8_t* who, const Bytes* like) {
    Program q;
    q.health = health;
    q.image.resize(SECTOR * r(10) + 1 + r(SECTOR));
    for (size_t i = 0; i < q.image.size(); i += 1 + i % 7) q.image[i] = R();
    if (like)
        for (size_t i = 0; i < std::min(like->size(), q.image.size()) / 2; i++) q.image[i] = (*like)[i];
    q.s.chip = chip;
    q.s.line = line;
    q.s.version = v;
    q.s.size = q.image.size();
    q.table.resize(q.s.tableLen());
    for (int k = 0; k < q.s.sectors(); k++) {
        uint8_t h[32];
        sha(&q.image[k * SECTOR], q.s.len(k), h);
        memcpy(&q.table[k * HASH], h, HASH);
    }
    sha(q.table.data(), q.table.size(), q.s.table);
    q.s.put(q.sheet);
    sign(who, q.sheet, q.sig);
    return q;
}
struct Dead {};
constexpr double AIR = 1.7;
struct Node {
    Bytes place[2];
    int run = 0;
    bool onTrial = false, bootNext = false;
    Note kept;
    uint32_t version = 1, oldVersion = 1;
    int health = 0;
    double die = 0, rot = 0;
    uint8_t chip = 0, line = 0;
    uint32_t start = 0;
    Updater<Node> u;
    const std::vector<Program>* all;
    int starts = 0;
    std::map<uint32_t, int> tried;
    long writes = 0;
    uint32_t off = 0;
    uint32_t room() { return 320 * SECTOR; }
    bool write(int k, const uint8_t* b, uint32_t n) {
        bool right = false;
        for (auto& q : *all)
            right |= !memcmp(q.sig, goodSig2(q).data(), SIG) && q.s.chip == chip && q.s.line == line && q.s.version > version &&
                     k < q.s.sectors() && n == q.s.len(k) && std::equal(b, b + n, q.image.begin() + k * SECTOR);
        if (!right) broken("something was written that is not from a newer program of the maker for this kind of node");
        Bytes& f = place[!run];
        if (f.size() < (k + 1) * SECTOR) f.resize((k + 1) * SECTOR, 0xFF);
        writes++;
        const bool cut = p(die);
        const uint32_t m = cut ? r(n) : n;
        std::fill(f.begin() + k * SECTOR, f.begin() + (k + 1) * SECTOR, 0xFF);
        std::copy(b, b + m, f.begin() + k * SECTOR);
        if (cut) throw Dead();
        if (p(rot)) f[k * SECTOR + r(n)] ^= 4;
        return true;
    }
    bool read(int k, uint8_t* b, uint32_t n) {
        Bytes& f = place[!run];
        if (f.size() < k * SECTOR + n) return false;
        std::copy(f.begin() + k * SECTOR, f.begin() + k * SECTOR + n, b);
        return true;
    }
    bool note(Note n) {
        if (p(die)) throw Dead();
        kept = n;
        if (p(die)) throw Dead();
        return true;
    }
    bool boot() {
        bootNext = true;
        return true;
    }
    void wake(uint32_t now) {  // what the chip's own start-up program does, then ours
        starts++;
        u = Updater<Node>();
        if (onTrial) {
            onTrial = false;
            run = !run;
            version = oldVersion;
            health = 0;
        }  // it was not kept: back
        if (bootNext) {
            bootNext = false;
            const Program* q = nullptr;
            const Bytes& f = place[!run];
            for (auto& x : *all)
                if (x.s.version == u32tried && f.size() >= x.image.size() &&
                    std::equal(x.image.begin(), x.image.end(), f.begin()))
                    q = &x;
            if (!q) broken("a program was started that is not one the maker signed");
            if (q->sig[0] != goodSig(*q)) broken("a program of a thief was started");
            if (q->s.chip != chip || q->s.line != line) broken("a program for another kind of node was started");
            if (q->s.version <= version) broken("an older version was started");
            oldVersion = version;
            run = !run;
            version = q->s.version;
            health = q->health;
            onTrial = true;
            if (++tried[version] > TRIES) broken("a version was tried again and again");
            if (health == 1) {
                start = now + 300;
                return wake(now);
            }
        }
        start = now;
        u.chip = chip;
        u.line = line;
        u.version = version;
        u.note = kept;
        u.trial = onTrial;
        u.proven = proven;
        u.begin(this, now);
    }
    uint32_t u32tried = 0;
    static Bytes goodSig2(const Program& q) {
        Bytes t(SIG);
        sign(MAKER, q.sheet, t.data());
        return t;
    }
    static uint8_t goodSig(const Program& q) {
        uint8_t t[SIG];
        sign(MAKER, q.sheet, t);
        return t[0];
    }
};
int main(int ac, char** av) {
    const int worlds = ac > 1 ? atoi(av[1]) : 1500;
    long done = 0, back = 0, refused = 0, cuts = 0;
    double air = 0, need = 0, allAsks = 0, allNodes = 0;
    std::vector<uint32_t> took;
    for (world = ac > 2 ? worlds : 0; world < worlds + (ac > 2); world++) {
        R.seed(world);
        const bool calm = p(.3);
        const int nn = 1 + r(calm ? 20 : 8);
        const uint32_t t0 = p(.2) ? 0xFFFFFFFFu - r(60000) : r(100000);
        uint32_t t = t0;
        std::vector<Program> all;
        std::vector<std::unique_ptr<Node>> N;
        std::vector<double> loss;
        const int bad = !calm && p(.3) ? 1 + r(2) : 0;
        Bytes old = make(1, 1, 1, 0, MAKER, nullptr).image;
        all.push_back(make(1, 1, 5, bad, MAKER, &old));
        all.push_back(make(1, 1, 5, 0, THIEF, &old));
        all.push_back(make(2, 1, 9, 0, MAKER, nullptr));
        all.push_back(make(1, 2, 9, 0, MAKER, nullptr));
        all.push_back(make(1, 1, 3, 0, MAKER, nullptr));
        all.push_back(make(1, 1, 6, 0, MAKER, &all[0].image));
        for (int i = 0; i < nn; i++) {
            N.emplace_back(new Node());
            Node& n = *N[i];
            n.all = &all;
            n.off = t;
            n.chip = calm || p(.85) ? 1 : 2;
            n.line = calm || p(.9) ? 1 : 2;
            n.version = n.oldVersion = p(.2) ? 4 : 1;
            n.place[0] = old;
            if (p(.3)) {
                n.place[1] = all[r(all.size())].image;
                n.place[1].resize((n.place[1].size() + SECTOR - 1) / SECTOR * SECTOR);
            }
            n.wake(t);
            loss.push_back(calm ? .05 : p(.2) ? .4 : r(100) / 1000.0);
        }
        Program* cur = &all[0];
        Spreader S;
        S.begin(cur->s, t);
        uint32_t coreDown = t, quiet = t + 40000;
        const bool newer = !calm && p(.3);
        const uint32_t swap = t0 + 200 + r(3000), limit = t0 + 1500000;
        std::deque<std::pair<uint32_t, int>> vain;
        long sentPieces = 0, asks = 0;
        uint32_t slowest = 0;
        int gone = 0;
        auto life = [&](int i, auto f) {
            Node& n = *N[i];
            try {
                f(n);
            } catch (Dead&) {
                cuts++;
                n.bootNext = false;
                n.wake(t);
            }
        };
        auto onAir = [&](const Program& q, uint16_t to, uint16_t what, uint8_t part, bool forged) {
            const bool tb = what & T_TABLE;
            const Bytes& src = tb ? q.table : q.image;
            const size_t at = tb ? (what & 0xFF) * PIECE : what * SECTOR + part * PIECE;
            if (at >= src.size()) return false;
            const size_t len =
                std::min<size_t>(PIECE, (tb ? src.size() : std::min<size_t>(src.size(), (what + 1) * SECTOR)) - at);
            Bytes b(src.begin() + at, src.begin() + at + len);
            if (forged) b[r(len)] ^= 1 + r(255);
            bool taken = false;
            for (int i = 0; i < nn; i++)
                if ((int32_t)(t - N[i]->off) >= 0 && !p(i == to ? loss[i] * loss[i] : loss[i])) {
                    taken |= i == to;
                    life(i, [&](Node& n) { n.u.piece(q.s.version, what, part, b.data(), len, t); });
                }
            return taken;
        };
        bool finished = false;
        while (t - t0 < limit - t0 && !finished) {
            const bool rough = !calm && (int32_t)(quiet - t) > 0;
            for (auto& n : N) {
                n->die = rough ? .01 : 0;
                n->rot = rough ? .004 : 0;
            }
            if (rough && p(all[0].health ? .002 : .0004)) {
                coreDown = t + r(3000);
                S.begin(cur->s, t);
            }
            if (rough && p(.002)) {
                const int i = r(nn);
                if (N[i]->bootNext) {
                } else {
                    N[i]->wake(t);
                    if (p(.3)) N[i]->off = t + r(5000);
                }
            }
            if (newer && cur == &all[0] && (int32_t)(t - swap) >= 0) {
                cur = &all[5];
                S.begin(cur->s, t);
            }
            const bool up = (int32_t)(t - coreDown) >= 0;
            bool busy = false;
            if (up && S.news(t)) {
                for (int i = 0; i < nn; i++)
                    if (!p(loss[i])) N[i]->u.offer(cur->sheet, cur->sig, t);
            }
            if (rough && p(.02)) {
                const Program& q = all[r(all.size())];
                for (int i = 0; i < nn; i++)
                    if (p(.7)) N[i]->u.offer(q.sheet, q.sig, t);
                if (p(.7)) onAir(p(.7) ? *cur : q, 999, p(.2) ? T_TABLE : r(cur->s.sectors()), r(4), true);
            }
            if (rough && p(.0008)) {
                const Program& q = all[r(all.size())];
                for (auto& n : N) n->u.offer(q.sheet, q.sig, t);
                for (int k = 0; k < partsOf(q.table.size()); k++) onAir(q, 999, T_TABLE | k, 0, false);
                for (int k = 0; k < q.s.sectors(); k++)
                    for (int m = 0; m < partsOf(q.s.len(k)); m++) onAir(q, 999, k, m, false);
            }  // a whole Core of somebody else, or an old recording
            uint16_t to, what;
            uint8_t part;
            if (up && S.next(t, to, what, part)) {
                sentPieces++;
                const bool taken = onAir(*cur, to, what, part, false);
                S.went(to, taken, t);
                if (!taken && to < nn && (int32_t)(t - N[to]->off) < 0) {
                    // It is off: the chip repeats the piece, and nobody else has the air meanwhile.
                    t += 55;
                    vain.push_back({t, to});
                    while (t - vain.front().first > 1000) vain.pop_front();
                    if (std::count_if(vain.begin(), vain.end(), [&](auto& v) { return v.second == to; }) > 3)
                        broken("piece after piece to a node that is off: the Core's own WiFi starves");
                }
                busy = true;
            }
            finished = true;
            for (int i = 0; i < nn; i++) {
                if ((int32_t)(t - N[i]->off) < 0) {
                    finished = false;
                    continue;
                }
                life(i, [&](Node& n) {
                    Report q;
                    if (n.health != 2 && n.u.speak(t, R(), q) && (asks += q.phase == U_LOADING, true) && up &&
                        !p(loss[i] * loss[i])) {
                        S.hear(i, q, t);
                        if (q.phase == U_READY && S.mayGo(i, t) && !p(loss[i])) {
                            n.u32tried = cur->s.version;
                            if (n.u.go(cur->s.version)) {
                                gone++;
                                n.wake(t);
                            }
                        }
                    }
                    const int j = n.u.judge(t, up && n.health == 0 && p(.02));
                    if (j > 0) {
                        n.onTrial = false;
                        done++;
                        if (n.health) broken("a program that cannot speak was kept");
                    } else if (j < 0) {
                        back++;
                        n.wake(t);
                    }
                    const bool mine = n.chip == 1 && n.line == 1;
                    if (mine && n.version != cur->s.version && !(cur->health && S.stopped())) finished = false;
                    if (n.onTrial) finished = false;
                    if (n.u.phase == U_LOADING) busy = true;
                });
            }
            if (rough) finished = false;
            if (finished) slowest = t - t0;
            t += busy ? 1 : r(2) ? 1 : 25;
        }
        int bads = 0;
        for (auto& n : N) {
            refused += n->u.refused;
            if (n->chip == 1 && n->line == 1 && !cur->health && n->version != cur->s.version) {
                if (getenv("T"))
                    for (int i = 0; i < nn; i++) {
                        Node& m = *N[i];
                        printf(" node %d chip %d/%d version %u phase %d sheet %u left %d tableOk %d noted %u x%d starts %d "
                               "health %d trial %d; home sheet %u health %d, first %d stopped %d loss %.2f\n",
                               i, m.chip, m.line, m.version, m.u.phase, m.u.s.version, m.u.left, m.u.tableOk, m.kept.version,
                               m.kept.tries, m.starts, m.health, m.onTrial, cur->s.version, cur->health, S.first, S.stopped(),
                               loss[i]);
                    }
                broken("the home is calm and a node did not get the new version");
            }
            if (cur->health && n->version == cur->s.version) broken("a node is left with a program that does not work");
            if (n->chip != 1 || n->line != 1)
                if (n->version > 4) broken("another kind of node was changed");
            bads += n->tried.count(5) && all[0].health;
            if (n->writes > 200) broken("the flash is written again and again");
        }
        if (bads > 1 && !calm && S.first >= 0 && fault(100)) broken("a bad version was tried by more than one node");
        if (bads > 3) broken("a bad version was tried by many nodes");
        if (calm) {
            air += sentPieces;
            allAsks += asks;
            allNodes += nn;
            if (asks > 12 * nn + 40) {
                if (getenv("T")) printf("asks %ld nodes %d\n", asks, nn);
                broken("in a calm home the nodes ask and ask");
            }
            need += cur->image.size() / double(PIECE) + 1;
            took.push_back(slowest);
            if (sentPieces > 3 * (long)(cur->image.size() / PIECE + 2)) {
                if (getenv("T")) printf("nodes %d, program %zu bytes, pieces sent %ld\n", nn, cur->image.size(), sentPieces);
                broken("in a calm home the program went over the air more than three times");
            }
        }
    }
    if (getenv("T")) printf("air %.3f\n", air / need);
    if (worlds >= 500 && air / need > AIR) broken("all calm homes together: too much air");
    std::sort(took.begin(), took.end());
    printf("updates: %d homes, %ld nodes kept a new version, %ld went back, %ld power cuts, %ld forged pieces or sheets refused; "
           "a whole calm home costs %.2f times the air of one program, %.1f questions a node\n",
           worlds, done, back, cuts, refused, air / need, allAsks / allNodes);
}
