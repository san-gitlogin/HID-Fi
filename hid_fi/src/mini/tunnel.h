// What is said over a cable to make a board part of a home (pair.h), said over WiFi between a HID-Fi and a computer it is paired
// with. The key of the whole home goes through here, over plain HTTP: so every message is encrypted and signed with a key of its
// own.
//   the key: from the pairing's key, the way it goes, the board's challenge (good once), and 16 random bytes of the computer
//   computer -> board: own(16) | encrypted(n) | tag(12)       board -> computer: encrypted(n) | tag(12), with the same challenge
//   and the same own bytes
// The faults that the test has to find:
//  - 241 without the computer's own bytes: who hands the computer one challenge twice gets two messages under one key, and reads
//  both, the home's key among them;
//  - 242 the way is not in the key: a computer's own message comes back to it as the board's answer;
//  - 243 the challenge is not in the key: a message recorded once can be said again later;
//  - 244 the tag is not looked at; 245 the computer's own bytes are not signed with the rest: changed on the way, nobody notices.
#pragma once
#include "pair.h"
#include "seal.h"
namespace hm {
constexpr size_t T_CHAL = 16, T_OWN = 16, T_MAX = T_OWN + P_MAX + TAG;
constexpr uint8_t T_BOARD = 't', T_COMPUTER = 'f';  // to the board, from the board
inline bool tunnelKey(const uint8_t master[32], uint8_t way, const uint8_t chal[T_CHAL], const uint8_t own[T_OWN],
                      uint8_t out[KEY]) {
    uint8_t i[6 + T_CHAL + T_OWN] = {'H', 'F', 'M', '1', 'w', way};
    if (HM_FAULT == 242) i[5] = 0;
    if (HM_FAULT != 243) memcpy(i + 6, chal, T_CHAL);
    if (HM_FAULT != 241 && HM_FAULT != 245) memcpy(i + 6 + T_CHAL, own, T_OWN);
    return hkdf(master, i, sizeof i, out);
}
inline bool tunnelTag(const uint8_t k[KEY], const uint8_t* own, const uint8_t* enc, size_t n, uint8_t t[32]) {
    uint8_t m[T_OWN + P_MAX];
    memcpy(m, own, T_OWN);
    if (HM_FAULT == 245) memset(m, 0, T_OWN);
    memcpy(m + T_OWN, enc, n);
    return mac(k, m, T_OWN + n, t);
}
// -> n + TAG bytes, or 0
inline size_t shut(const uint8_t master[32], uint8_t way, const uint8_t* chal, const uint8_t* own, const uint8_t* body, size_t n,
                   uint8_t* out) {
    uint8_t k[KEY], t[32];
    const uint8_t none[NONCE] = {};
    if (n > P_MAX) return 0;
    const bool ok = tunnelKey(master, way, chal, own, k) && ctr(k, none, body, out, n) && tunnelTag(k, own, out, n, t);
    memset(k, 0, sizeof k);
    if (!ok) return 0;
    memcpy(out + n, t, TAG);
    return n + TAG;
}
// -> bytes in body, or -1: not from the one it should be from, or not for this question
inline int unshut(const uint8_t master[32], uint8_t way, const uint8_t* chal, const uint8_t* own, const uint8_t* in, size_t len,
                  uint8_t* body) {
    uint8_t k[KEY], t[32], d = 0;
    const uint8_t none[NONCE] = {};
    if (len < TAG || len > P_MAX + TAG) return -1;
    const size_t n = len - TAG;
    if (!tunnelKey(master, way, chal, own, k) || !tunnelTag(k, own, in, n, t)) return -1;
    for (size_t i = 0; i < TAG; i++) d |= t[i] ^ in[n + i];
    const bool ok = (!d || HM_FAULT == 244) && ctr(k, none, in, body, n);
    memset(k, 0, sizeof k);
    return ok ? (int)n : -1;
}
}  // namespace hm
