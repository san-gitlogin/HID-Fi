// Whose programs a Mini runs, and a HID-Fi passes on: the keys that HID-Fi's own releases are signed with (hid_fi/ota.h
// OTA_RELEASE_KEYS; tools/makers.py holds the two against each other). HM_BENCH_KEY adds one that exists for the tests only;
// nothing for people is ever built with it.
#pragma once
#include <mbedtls/bignum.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/ecp.h>
#include "update.h"
namespace hm {
static const uint8_t MAKERS[][65] = {
    {4,   73,  77,  255, 181, 55,  133, 14,  196, 21,  7,   14,  117, 139, 26, 98,  149, 151, 132, 221, 34, 234,
     177, 117, 108, 198, 53,  215, 237, 198, 227, 160, 175, 118, 187, 18,  75, 107, 233, 232, 255, 102, 78, 130,
     162, 21,  9,   188, 224, 53,  247, 107, 1,   36,  28,  165, 71,  212, 62, 203, 139, 137, 93,  125, 163},
    {4,   238, 86,  163, 46,  215, 150, 101, 246, 244, 88, 14,  199, 205, 248, 27,  132, 187, 93, 40,  211, 75,
     34,  148, 210, 74,  189, 22,  147, 77,  184, 31,  47, 237, 234, 167, 123, 250, 156, 137, 15, 197, 12,  228,
     196, 103, 206, 20,  61,  171, 136, 196, 153, 236, 5,  57,  86,  151, 236, 204, 159, 80,  87, 226, 154},
#ifdef HM_BENCH_KEY
    // The public test key (tests/vectors/ota_v1.json): anybody can sign with it, so only a test build believes it
    {4,   70,  247, 60,  47,  170, 7,   140, 192, 237, 57,  64,  41,  190, 57, 175, 205, 167, 253, 3,   175, 170,
     133, 6,   129, 54,  121, 220, 122, 101, 144, 87,  251, 166, 166, 131, 43, 26,  1,   121, 241, 193, 191, 118,
     237, 193, 203, 145, 57,  83,  103, 254, 233, 27,  178, 235, 106, 159, 70, 34,  77,  54,  44,  230, 38},
#endif
};
// ECDSA P-256 over SHA-256 of the sheet. 0.3 s on a C3: asked last, once for each sheet.
inline bool fromMaker(const uint8_t* sheet, const uint8_t* sig) {
    uint8_t h[32];
    sha(sheet, SHEET, h);
    mbedtls_ecp_group g;
    mbedtls_ecp_point k;
    mbedtls_mpi r, z;
    mbedtls_ecp_group_init(&g);
    mbedtls_ecp_point_init(&k);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&z);
    bool ok = !mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_SECP256R1) && !mbedtls_mpi_read_binary(&r, sig, 32) &&
              !mbedtls_mpi_read_binary(&z, sig + 32, 32),
         one = false;
    for (const auto& m : MAKERS)
        if (ok && !one)
            one = !mbedtls_ecp_point_read_binary(&g, &k, m, 65) && !mbedtls_ecp_check_pubkey(&g, &k) &&
                  !mbedtls_ecdsa_verify(&g, h, 32, &k, &r, &z);
    mbedtls_mpi_free(&z);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&k);
    mbedtls_ecp_group_free(&g);
    return ok && one;
}
// How the pieces lie on the air (update.h), the same on both ends
constexpr size_t PHEAD = 12, ASKLEN = 21 + SLOTS * 3, ASK_WIRE = HEAD + ASKLEN + TAG, GO_WIRE = HEAD + 4 + TAG,
                 NEWS_WIRE = PHEAD + SHEET + SIG, PIECE_WIRE = PHEAD + PIECE;
constexpr uint8_t MINI_CHIP = 1, MINI_LINE = 1;  // an ESP32-C3; a Mini with microphone, button and light
inline void clearHead(uint8_t* b, uint8_t kind, uint8_t part, uint16_t what, uint16_t len, uint32_t v) {
    b[0] = 1;
    b[1] = kind;
    b[2] = part;
    b[3] = 0;
    Open::w16(b + 4, what);
    Open::w16(b + 6, len);
    Open::w32(b + 8, v);
}
inline void askOut(const Report& r, uint8_t* b) {
    memset(b, 0, ASKLEN);
    b[0] = r.chip;
    b[1] = r.line;
    b[2] = r.phase;
    b[3] = r.tries;
    Open::w32(b + 4, r.version);
    Open::w32(b + 8, r.tried);
    Open::w32(b + 12, r.sheet);
    b[16] = r.n;
    for (int i = 0; i < r.n; i++) {
        Open::w16(b + 21 + i * 3, r.ask[i].what);
        b[23 + i * 3] = r.ask[i].parts;
    }
}
inline Report askIn(const uint8_t* b) {
    Report r;
    r.chip = b[0];
    r.line = b[1];
    r.phase = b[2];
    r.tries = b[3];
    r.version = Open::r32(b + 4);
    r.tried = Open::r32(b + 8);
    r.sheet = Open::r32(b + 12);
    r.n = b[16] < SLOTS ? b[16] : SLOTS;
    for (int i = 0; i < r.n; i++) r.ask[i] = {Open::r16(b + 21 + i * 3), b[23 + i * 3]};
    return r;
}
}  // namespace hm
