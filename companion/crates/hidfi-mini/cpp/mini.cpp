// A plain C interface around the rules of the Minis (hid_fi/src/mini). No memory is handed over, no exception, no global
// state: whoever calls owns the bytes. Every function says how many bytes it wrote, or that it did not work.
#include <new>
#include "book.h"
#include "peers.h"
#include "wire.h"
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
