// The bytes on the air for a command and its answers: link.h's frames, sealed by seal.h. Everything secret or decisive is inside.
#pragma once
#include "link.h"
#include "seal.h"
namespace hm {
constexpr size_t WIRE =
    HEAD + 24 + TAG;  // always the same length: what kind of answer it is cannot be told from outside by its size
inline void w64(uint8_t* b, uint64_t v) {
    Open::w32(b, v);
    Open::w32(b + 4, v >> 32);
}
inline uint64_t r64(const uint8_t* b) { return Open::r32(b) | (uint64_t)Open::r32(b + 4) << 32; }
// count: for answers, the Core's own running number over everything it ever says since its start (04_SECURITY S3)
inline bool toWire(const uint8_t master[32], const Frame& f, uint32_t count, uint8_t out[WIRE]) {
    Open o;
    o.kind = f.type;
    o.core = f.core;
    o.node = f.node;
    o.len = 24;
    const bool u = up(f.type);
    o.start = u ? f.start : f.session;
    o.num = u ? f.num : HM_FAULT == 31 ? f.num : count;
    uint8_t b[24], k[KEY];
    w64(b, f.session);
    Open::w32(b + 8, f.start);
    Open::w32(b + 12, f.num);
    Open::w32(b + 16, f.body);
    Open::w32(b + 20, f.when);
    return keyFor(master, f.type, f.core, f.session, k) && seal(k, o, b, out);
}
inline bool fromWire(const uint8_t master[32], const uint8_t* in, size_t n, Frame& f) {
    Open o;
    uint8_t b[24], k[KEY];
    if (n != WIRE || !o.get(in, n) || o.len != 24 || o.kind < CMD || o.kind > HERE) return false;
    if (!keyFor(master, o.kind, o.core, o.start, k) || !unseal(k, in, n, o, b)) return false;
    f = {o.kind, o.core, o.node, Open::r32(b + 8), r64(b), Open::r32(b + 12), Open::r32(b + 16), 0, Open::r32(b + 20)};
    return HM_FAULT == 32 ||
           (up(o.kind) ? f.start == o.start && f.num == o.num : f.session == o.start);  // outside and inside say the same
}
}  // namespace hm
