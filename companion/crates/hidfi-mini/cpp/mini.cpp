// A plain C interface around the rules of the Minis (hid_fi/src/mini). No memory is handed over, no exception, no global
// state: whoever calls owns the bytes. Every function says how many bytes it wrote, or that it did not work.
#include <new>
#include "book.h"
#include "peers.h"
#include "wire.h"
#include "house.h"
#include "sound.h"
#include "tunnel.h"
using namespace hm;

extern "C" {
bool hmc_key(const uint8_t* master, uint8_t kind, uint8_t core, uint64_t start, uint8_t* out) { return keyFor(master, kind, core, start, out); }
size_t hmc_seal(const uint8_t* key, uint8_t kind, uint8_t core, uint16_t node, uint64_t start, uint32_t num, const uint8_t* body, size_t n, uint8_t* out, size_t room) {
    if (n > 1400 || room < HEAD + n + TAG) return 0;
    Open o; o.kind = kind; o.core = core; o.node = node; o.len = (uint16_t)n; o.start = start; o.num = num;
    return seal(key, o, body, out) ? HEAD + n + TAG : 0;
}
// -> length of the body, or -1
int hmc_unseal(const uint8_t* key, const uint8_t* in, size_t n, uint8_t* body, size_t room) {
    Open o; if (n < HEAD + TAG || room < n - HEAD - TAG) return -1;
    return unseal(key, in, n, o, body) ? (int)o.len : -1;
}
}

// The sum and the page of a small book, for the comparison with the other side.
extern "C" bool hmc_test_book(const uint8_t* key, uint64_t* sum, uint8_t* page, size_t room, size_t* n) {
    static Book<60> b; b.begin(9); uint8_t d[80] = {}; memcpy(d, key, 32); strcpy((char*)d + 32, "Hall Mini"); strcpy((char*)d + 56, "Hall");
    if (!b.write(P_NODE, 5, d, 80) || !b.bindKey(5, 2, 3, "CTRL+M")) return false;
    *sum = b.sum(); *n = b.pack(3, page, room); return *n > 0;
}

// ---- a home, a board on a cable, a line to a Core (house.h). The handles belong to Rust; a line or an Adopt never outlives its house.
extern "C" void hm_random(uint8_t* b, size_t n);
static void rnd(uint8_t* b, size_t n) { hm_random(b, n); }
static size_t text(const std::string& s, char* out, size_t room) { if (out && s.size() <= room) memcpy(out, s.data(), s.size()); return s.size(); }      // how long it is; copied when it fits
struct LineBox { CoreLine l; struct Snd { int node; uint32_t call; uint16_t place; bool missing; int16_t pcm[SAMPLES]; }; std::vector<Snd> snd; std::vector<uint8_t> msg; LineBox(House& h, int me, bool listens) : l(h, rnd, me, listens) { l.hear = [this](int n, uint32_t c, uint16_t p, const int16_t* x) { Snd s; s.node = n; s.call = c; s.place = p; s.missing = !x; if (x) memcpy(s.pcm, x, sizeof s.pcm); else memset(s.pcm, 0, sizeof s.pcm); snd.push_back(s); }; } };
extern "C" {
void* hmc_house() { return new (std::nothrow) House(); }
void hmc_house_free(void* h) { delete (House*)h; }
void hmc_house_fresh(void* h) { ((House*)h)->fresh(rnd); }
void hmc_house_renew(void* h) { ((House*)h)->renew(rnd); }
size_t hmc_house_plain(void* h, uint8_t* out, size_t room) { const auto v = ((House*)h)->plain(); if (v.size() > room) return 0; memcpy(out, v.data(), v.size()); return v.size(); }
bool hmc_house_read(void* h, const uint8_t* in, size_t n) { return ((House*)h)->read(in, n); }
size_t hmc_house_list(void* h, char* o, size_t r) { return text(((House*)h)->list(), o, r); }
size_t hmc_house_names(void* h, char* o, size_t r) { return text(((House*)h)->names(), o, r); }
size_t hmc_house_acts(void* h, const char* room, const char* said, char* o, size_t r) { return text(((House*)h)->acts(room, said), o, r); }
const char* hmc_house_rename(void* h, int n, const char* name, const char* room) { return ((House*)h)->rename(n, name, room); }
const char* hmc_house_thing(void* h, int n, int no, const char* name, const char* room) { return ((House*)h)->thing(n, no, name, room); }
const char* hmc_house_shortcut(void* h, int n, int no, int core, const char* s) { return ((House*)h)->shortcut(n, no, core, s); }
const char* hmc_house_remove(void* h, int n) { return ((House*)h)->remove(n); }

void* hmc_adopt(void* h, int what, const char* name, const char* room, int core, bool yes, uint32_t now) { auto* a = new (std::nothrow) Adopt(*(House*)h, rnd, (Adopt::What)what, name, room, core, yes); if (a) a->start(now); return a; }
void hmc_adopt_free(void* a) { delete (Adopt*)a; }
size_t hmc_adopt_out(void* a, uint32_t now, char* line, size_t room) { uint8_t o[P_MAX]; const size_t n = ((Adopt*)a)->out(now, o); if (!n || room < P_LINE) return 0; return toLine(o, n, line); }
void hmc_adopt_in(void* a, const uint8_t* m, int n, uint32_t now) { ((Adopt*)a)->in(m, n, now); }
int hmc_adopt_state(void* a, bool* must_save, bool* ask, int* node, bool* belongs, bool* mine, uint16_t* place, uint8_t* mac, char* why, size_t room) { const Adopt& q = *(Adopt*)a; *must_save = q.mustSave; *ask = q.ask; *node = q.node; *belongs = q.belongs; *mine = q.mine; *place = q.place; memcpy(mac, q.mac, 6); const size_t n = q.why.size() < room - 1 ? q.why.size() : room - 1; memcpy(why, q.why.data(), n); why[n] = 0; return q.state; }
size_t hmc_adopt_plain(void* a, uint8_t* out, size_t room) { return hmc_house_plain(&((Adopt*)a)->h, out, room); }
void hmc_adopt_saved(void* a) { ((Adopt*)a)->saved(); }

// The cable's lines through a paired HID-Fi's web address (tunnel.h). A line, or nothing, -> own | encrypted | tag; 0: that is no line.
size_t hmc_tunnel_to(const uint8_t* key, const uint8_t* chal, const char* line, size_t len, uint8_t* own, uint8_t* out, size_t room) {
    Lines l; int n = 0; for (size_t i = 0; i < len && !n; i++) n = l.take(line[i]); if (n < 0 || (len && !n) || room < T_MAX) return 0;
    hm_random(own, T_OWN); memcpy(out, own, T_OWN); const size_t k = shut(key, T_BOARD, chal, own, l.b, n, out + T_OWN); return k ? T_OWN + k : 0; }
// -> the length of the line, 0: no answer yet, -1: not from that board
int hmc_tunnel_from(const uint8_t* key, const uint8_t* chal, const uint8_t* own, const uint8_t* in, size_t n, char* line, size_t room) {
    uint8_t b[P_MAX]; const int k = unshut(key, T_COMPUTER, chal, own, in, n, b); if (k <= 0 || room < P_LINE + 1) return k < 0 ? -1 : 0; return (int)toLine(b, k, line); }
// The board's half, for tests.
int hmc_test_tunnel_board(const uint8_t* key, const uint8_t* chal, const uint8_t* in, size_t n, char* line, size_t room) {
    uint8_t b[P_MAX]; if (n < T_OWN) return -1; const int k = unshut(key, T_BOARD, chal, in, in + T_OWN, n - T_OWN, b); if (k <= 0 || room < P_LINE + 1) return k < 0 ? -1 : 0; return (int)toLine(b, k, line); }
size_t hmc_test_tunnel_answer(const uint8_t* key, const uint8_t* chal, const uint8_t* own, const char* line, size_t len, uint8_t* out, size_t room) {
    Lines l; int n = 0; for (size_t i = 0; i < len && !n; i++) n = l.take(line[i]); if (n < 0 || room < T_MAX) return 0; return shut(key, T_COMPUTER, chal, own, l.b, n, out); }

// Characters from a cable -> messages of ours. > 0: so many bytes in out; 0: nothing yet; -1: ours, and damaged
void* hmc_lines() { return new (std::nothrow) Lines(); }
void hmc_lines_free(void* l) { delete (Lines*)l; }
int hmc_lines_take(void* l, uint8_t c, uint8_t* out) { Lines& q = *(Lines*)l; const int n = q.take((char)c); if (n > 0) { memcpy(out, q.b, n); memset(q.b, 0, sizeof q.b); } return n; }

void* hmc_line(void* h, int me, bool listens, uint32_t now) { auto* l = new (std::nothrow) LineBox(*(House*)h, me, listens); if (l) l->l.start(now); return l; }
void hmc_line_free(void* l) { delete (LineBox*)l; }
void hmc_line_in(void* l, const uint8_t* m, size_t n, uint32_t now) { ((LineBox*)l)->l.in(m, n, now); }
size_t hmc_line_out(void* l, uint32_t now, uint8_t* out, size_t room) { auto& b = *(LineBox*)l; if (!b.l.out(now, b.msg) || b.msg.size() > room) return 0; memcpy(out, b.msg.data(), b.msg.size()); return b.msg.size(); }
size_t hmc_line_event(void* l, char* out, size_t room) { auto& e = ((LineBox*)l)->l.events; if (e.empty()) return 0; const size_t n = text(e.front(), out, room); e.erase(e.begin()); return n <= room ? n : 0; }
bool hmc_line_sound(void* l, int* node, uint32_t* call, uint16_t* place, bool* missing, int16_t* pcm) { auto& s = ((LineBox*)l)->snd; if (s.empty()) return false; const auto& x = s.front(); *node = x.node; *call = x.call; *place = x.place; *missing = x.missing; memcpy(pcm, x.pcm, sizeof x.pcm); s.erase(s.begin()); return true; }
void hmc_line_state(void* l, uint32_t now, bool* friends, bool* same, bool* kept, bool* changed, bool* dead) { auto& q = ((LineBox*)l)->l; *friends = q.friends; *same = q.same; *kept = q.kept; *changed = q.changed; q.changed = false; *dead = q.dead(now); }
// What the Core hears from that Mini: 0 not known, 1 there, 2 silent, 3 away; its microphone 0 not known, 1 muted, 2 on; seconds since, 65535: never.
void hmc_line_there(void* l, int node, uint32_t now, uint8_t* is, uint8_t* mic, uint16_t* ago, uint32_t* version) { const auto s = ((LineBox*)l)->l.state(node, now); *is = s.is; *mic = s.mic; *ago = s.ago; *version = s.version; }
// A new program for the Minis, over this line. sheet: 112 bytes, app: as long as the sheet says; both stay where they are as long as the line lives. false: that is no sheet for that program
bool hmc_line_give(void* l, const uint8_t* sheet, size_t ns, const uint8_t* app, size_t na) { Sheet s; if (ns != SHEET + SIG || !s.get(sheet) || s.size != na) return false; return ((LineBox*)l)->l.giver.begin(sheet, app); }
// The speech model for the HID-Fi's own ear, over this line; it takes it only when it has none. As with hmc_line_give.
bool hmc_line_model(void* l, const uint8_t* sheet, size_t ns, const uint8_t* b, size_t nb) { StockSheet s; if (ns != SHEET + SIG || !s.get(sheet) || s.size != nb) return false; return ((LineBox*)l)->l.stock.begin(sheet, b); }
// state as in hmc_line_giving
int hmc_line_modelling(void* l, uint32_t* got, uint32_t* all) { const StockGiver& g = ((LineBox*)l)->l.stock; *got = g.there; *all = g.s.size; return g.sheet && g.mine ? g.state : 0; }
void hmc_line_give_end(void* l) { ((LineBox*)l)->l.giver.end(); }
// state: 0 nothing, 1 on its way to the HID-Fi, 2 there, 3 it arrived damaged. got of all: bytes at the HID-Fi
int hmc_line_giving(void* l, uint32_t* got, uint32_t* all) { const Giver& g = ((LineBox*)l)->l.giver; *got = g.there; *all = g.s.size; return g.sheet && g.mine ? g.state : 0; }
// What a Mini said about it: phase (update.h) 0 to 3, or -1: nothing. gave_up: it tried three times and went back
int hmc_line_giving_node(void* l, int node, uint32_t* version, bool* gave_up) { const Giver& g = ((LineBox*)l)->l.giver; if (node < 1 || node >= NODES || !g.node[node].known) return -1; *version = g.node[node].version; *gave_up = g.node[node].gaveUp; return g.node[node].phase; }
void hmc_line_touched(void* l, uint32_t now) { ((LineBox*)l)->l.touched(now); }
int hmc_line_order(void* l, int to, int no, int32_t v, uint8_t sure, int node, int k, int n, uint32_t now) { return ((LineBox*)l)->l.order(to, no, v, sure, node, k, n, now); }
void hmc_line_say(void* l, int what, int node, uint8_t x, uint32_t now) { auto& q = ((LineBox*)l)->l; if (what == 0) q.alive(node, now); else if (what == 1) q.enough(node, now); else q.finish(node, x, now); }
}

// ---- for tests: a Mini as it is on a chip (pair.h), its two places of flash in memory
struct TestStore { std::vector<uint8_t> s[2]; bool put(int k, const uint8_t* b, size_t n) { s[k].assign(b, b + n); return true; } size_t get(int k, uint8_t* b, size_t max) { if (s[k].empty() || s[k].size() > max) return 0; memcpy(b, s[k].data(), s[k].size()); return s[k].size(); } bool wipe(int k) { s[k].clear(); return true; } };
struct TestMini { TestStore st; Plug<TestStore> plug{st}; Lines in; Thing t[3]; };
extern "C" {
void* hmc_test_mini(uint8_t no) { auto* m = new TestMini(); for (int i = 0; i < 6; i++) m->plug.mac[i] = (uint8_t)(no + i); const char* N[] = {"Microphone", "Light", "Button"}; const uint8_t W[] = {MIC, LIGHT, BUTTON}, D[] = {READ | TELLS, 7, TELLS}; for (int i = 0; i < 3; i++) { m->t[i] = Thing(); m->t[i].no = i; m->t[i].what = W[i]; m->t[i].does = D[i]; m->t[i].to = i == 1 ? 100 : 0; m->t[i].danger = i == 1; strcpy(m->t[i].name, N[i]); } m->plug.things = m->t; m->plug.nThings = 3; m->plug.load(); return m; }
void hmc_test_mini_free(void* m) { delete (TestMini*)m; }
size_t hmc_test_mini_line(void* m, const uint8_t* line, size_t n, char* out, size_t room) { auto& q = *(TestMini*)m; for (size_t i = 0; i < n; i++) { const int z = q.in.take((char)line[i]); if (z) { uint8_t o[P_MAX]; const size_t k = q.plug.take(q.in.b, z, o); return room < P_LINE ? 0 : toLine(o, k, out); } } return 0; }
}
