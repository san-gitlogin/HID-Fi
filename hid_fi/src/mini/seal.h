// The link's sealing (04_SECURITY.md): AES-128-CTR, then HMAC-SHA256 over the head and what was encrypted, cut to 12 bytes; keys
// by HKDF-SHA256. The same rules on the Mac (OpenSSL) and on the chips (mbedTLS).
#pragma once
#include <stdint.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <mbedtls/aes.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/md.h>
#else
#ifdef HM_OWN_CRYPTO  // a program that brings its own (the Companion: RustCrypto): three plain functions, nothing else of the
                      // rules changes
extern "C" {
void hm_sha256(const uint8_t* in, size_t n, uint8_t out[32]);
void hm_hmac(const uint8_t key[32], const uint8_t* in, size_t n, uint8_t out[32]);
void hm_aes_ctr(const uint8_t key[16], const uint8_t iv[16], const uint8_t* in, uint8_t* out, size_t n);
}
#else
#include <openssl/evp.h>
#include <openssl/hmac.h>
#endif
#endif
#ifndef HM_FAULT
#define HM_FAULT 0
#endif
namespace hm {
// A time to compare with later; 0 is kept for "never". It must not lie ahead of now, not even by one: now - at would be 49 days,
// and whatever waits for it happens again at once. (`now | 1` did that at every even millisecond: 64 messages instead of one,
// D-65.)
inline uint32_t stamp(uint32_t now) { return now ? now : 0xFFFFFFFF; }
constexpr size_t KEY = 48, TAG = 12, HEAD = 20, NONCE = 12;  // KEY: 16 to encrypt, 32 to sign - never one for both
enum Kind : uint8_t {
    K_CMD = 1,
    K_DONE = 2,
    K_HELLO = 3,
    K_HERE = 4,
    K_SOUND = 5,
    K_ASK = 6,
    K_NEWS = 7,
    K_PIECE = 8,
    K_GO = 9,
    K_HUSH = 10,
    K_PEER = 11
};
struct Open {  // what everybody may read and nobody may change
    uint8_t version = 1, kind = 0, core = 0, flags = 0;
    uint16_t node = 0;
    uint16_t len = 0;
    uint64_t start = 0;
    uint32_t num = 0;  // start: of whoever speaks: the node's count, or the Core's 64 random bits (they make its key)
    void put(uint8_t* b) const {
        b[0] = version;
        b[1] = kind;
        b[2] = core;
        b[3] = flags;
        w16(b + 4, node);
        w16(b + 6, len);
        w32(b + 8, start);
        w32(b + 12, start >> 32);
        w32(b + 16, num);
    }
    bool get(const uint8_t* b, size_t n) {
        if (n < HEAD + TAG || b[0] != 1) return false;
        version = b[0];
        kind = b[1];
        core = b[2];
        flags = b[3];
        node = r16(b + 4);
        len = r16(b + 6);
        start = r32(b + 8) | (uint64_t)r32(b + 12) << 32;
        num = r32(b + 16);
        return n == HEAD + len + TAG;
    }
    static void w16(uint8_t* b, uint16_t v) {
        b[0] = v;
        b[1] = v >> 8;
    }
    static void w32(uint8_t* b, uint32_t v) {
        w16(b, v);
        w16(b + 2, v >> 16);
    }
    static uint16_t r16(const uint8_t* b) { return b[0] | b[1] << 8; }
    static uint32_t r32(const uint8_t* b) { return r16(b) | (uint32_t)r16(b + 2) << 16; }
};
inline bool up(uint8_t kind) { return kind == K_CMD || kind == K_HELLO || kind == K_SOUND || kind == K_ASK; }
inline bool hkdf(const uint8_t master[32], const uint8_t* info, size_t n, uint8_t out[KEY]) {
#ifdef ESP_PLATFORM
    return mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), nullptr, 0, master, 32, info, n, out, KEY) == 0;
#else
    uint8_t zero[32] = {}, prk[32], t[32], m[100];
    unsigned l = 32;
    if (n > 60) return false;
#ifdef HM_OWN_CRYPTO
    (void)l;
    hm_hmac(zero, master, 32, prk);
    memcpy(m, info, n);
    m[n] = 1;
    hm_hmac(prk, m, n + 1, t);
    memcpy(out, t, 32);
    memcpy(m, t, 32);
    memcpy(m + 32, info, n);
    m[32 + n] = 2;
    hm_hmac(prk, m, 33 + n, t);
    memcpy(out + 32, t, KEY - 32);
    return true;
#else
    if (!HMAC(EVP_sha256(), zero, 32, master, 32, prk, &l)) return false;
    memcpy(m, info, n);
    m[n] = 1;
    if (!HMAC(EVP_sha256(), prk, 32, m, n + 1, t, &l)) return false;
    memcpy(out, t, 32);
    memcpy(m, t, 32);
    memcpy(m + 32, info, n);
    m[32 + n] = 2;
    if (!HMAC(EVP_sha256(), prk, 32, m, 33 + n, t, &l)) return false;
    memcpy(out + 32, t, KEY - 32);
    return true;
#endif
#endif
}
// The key for a message: way up, sound, or down from this Core since this start of it.
inline bool keyFor(const uint8_t master[32], uint8_t kind, uint8_t core, uint64_t coreStart, uint8_t out[KEY]) {
    uint8_t i[20] = {'H', 'F', 'M', '1', (uint8_t)(kind == K_SOUND && HM_FAULT != 21 ? 's' : up(kind) ? 'u' : 'd')};
    if (!up(kind)) {
        if (HM_FAULT != 22) i[5] = core;
        if (HM_FAULT != 23)
            for (int k = 0; k < 8; k++) i[6 + k] = coreStart >> (8 * k);
    }
    return hkdf(master, i, sizeof i, out);
}
inline void nonceOf(const Open& o, uint8_t n[NONCE]) {
    n[0] = o.kind;
    n[1] = o.core;
    Open::w16(n + 2, o.node);
    Open::w32(n + 4, o.start);
    Open::w32(n + 8, o.num);
    if (HM_FAULT == 24) Open::w32(n + 8, 0);
}
inline bool ctr(const uint8_t key[KEY], const uint8_t n[NONCE], const uint8_t* in, uint8_t* out, size_t len) {
    uint8_t iv[16] = {};
    memcpy(iv, n, NONCE);
    if (!len) return true;
#ifdef ESP_PLATFORM
    mbedtls_aes_context a;
    uint8_t block[16];
    size_t off = 0;
    mbedtls_aes_init(&a);
    const bool ok = mbedtls_aes_setkey_enc(&a, key, 128) == 0 && mbedtls_aes_crypt_ctr(&a, len, &off, iv, block, in, out) == 0;
    mbedtls_aes_free(&a);
    return ok;
#elif defined(HM_OWN_CRYPTO)
    hm_aes_ctr(key, iv, in, out, len);
    return true;
#else
    EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
    int l;
    const bool ok = EVP_EncryptInit_ex(c, EVP_aes_128_ctr(), 0, key, iv) && EVP_EncryptUpdate(c, out, &l, in, len);
    EVP_CIPHER_CTX_free(c);
    return ok;
#endif
}
// The head goes in whole, so version, kind, target and flags are signed as well; the head holds the number.
inline bool mac(const uint8_t key[KEY], const uint8_t* msg, size_t n, uint8_t tag[32]) {
    if (HM_FAULT == 25) {
        static thread_local uint8_t t[1600];
        memcpy(t, msg, n);
        t[3] = 0;
        msg = t;
    }
#ifdef ESP_PLATFORM
    return mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key + 16, 32, msg, n, tag) == 0;
#elif defined(HM_OWN_CRYPTO)
    hm_hmac(key + 16, msg, n, tag);
    return true;
#else
    unsigned l = 32;
    return HMAC(EVP_sha256(), key + 16, 32, msg, n, tag, &l) != nullptr;
#endif
}
// out: HEAD + len + TAG bytes
inline bool seal(const uint8_t key[KEY], const Open& o, const uint8_t* body, uint8_t* out) {
    uint8_t n[NONCE], t[32];
    nonceOf(o, n);
    o.put(out);
    if (!ctr(key, n, body, out + HEAD, o.len) || !mac(key, out, HEAD + o.len, t)) return false;
    memcpy(out + HEAD + o.len, t, TAG);
    return true;
}
// Signed first, opened after: nothing unproven is ever decrypted. The comparison takes the same time wherever it differs.
inline bool unseal(const uint8_t key[KEY], const uint8_t* in, size_t size, Open& o, uint8_t* body) {
    if (!o.get(in, size)) return false;
    uint8_t n[NONCE], t[32];
    if (!mac(key, in, HEAD + o.len, t)) return false;
    uint8_t d = 0;
    for (size_t i = 0; i < (HM_FAULT == 27 ? 1 : TAG); i++) d |= t[i] ^ in[HEAD + o.len + i];
    if (d && HM_FAULT != 26) return false;
    nonceOf(o, n);
    return ctr(key, n, in + HEAD, body, o.len);
}
}  // namespace hm
