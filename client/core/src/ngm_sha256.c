#include "ngm_sha256.h"

#include <string.h>

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void block(ngm_sha256 *s, const uint8_t *p) {
    uint32_t w[64], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3];
    e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
    s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

void ngm_sha256_init(ngm_sha256 *s) {
    static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, iv, sizeof(iv));
    s->len = 0;
    s->used = 0;
}

void ngm_sha256_update(ngm_sha256 *s, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    s->len += len;
    if (s->used) {
        size_t n = 64 - s->used < len ? 64 - s->used : len;
        memcpy(s->buf + s->used, p, n);
        s->used += n;
        p += n;
        len -= n;
        if (s->used < 64) return;
        block(s, s->buf);
        s->used = 0;
    }
    while (len >= 64) {
        block(s, p);
        p += 64;
        len -= 64;
    }
    memcpy(s->buf, p, len);
    s->used = len;
}

void ngm_sha256_final(ngm_sha256 *s, uint8_t out[32]) {
    uint64_t bits = s->len * 8;
    int i;
    s->buf[s->used++] = 0x80;
    if (s->used > 56) {
        memset(s->buf + s->used, 0, 64 - s->used);
        block(s, s->buf);
        s->used = 0;
    }
    memset(s->buf + s->used, 0, 56 - s->used);
    for (i = 0; i < 8; i++) s->buf[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    block(s, s->buf);
    for (i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(s->h[i] >> 24);
        out[4 * i + 1] = (uint8_t)(s->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(s->h[i] >> 8);
        out[4 * i + 3] = (uint8_t)s->h[i];
    }
}

void ngm_sha256_digest(const void *data, size_t len, uint8_t out[32]) {
    ngm_sha256 s;
    ngm_sha256_init(&s);
    ngm_sha256_update(&s, data, len);
    ngm_sha256_final(&s, out);
}

void ngm_sha256_hex(const uint8_t d[32], char out[65]) {
    static const char hex[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 32; i++) {
        out[2 * i] = hex[d[i] >> 4];
        out[2 * i + 1] = hex[d[i] & 15];
    }
    out[64] = 0;
}

void ngm_hmac_sha256(const void *key, size_t key_len, const void *msg, size_t msg_len, uint8_t out[32]) {
    uint8_t k[64], pad[64], inner[32];
    ngm_sha256 s;
    int i;
    memset(k, 0, sizeof(k));
    if (key_len > 64) ngm_sha256_digest(key, key_len, k);
    else memcpy(k, key, key_len);
    for (i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    ngm_sha256_init(&s);
    ngm_sha256_update(&s, pad, 64);
    ngm_sha256_update(&s, msg, msg_len);
    ngm_sha256_final(&s, inner);
    for (i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    ngm_sha256_init(&s);
    ngm_sha256_update(&s, pad, 64);
    ngm_sha256_update(&s, inner, 32);
    ngm_sha256_final(&s, out);
}

void ngm_pbkdf2_sha256(const void *password, size_t pw_len, const void *salt, size_t salt_len, uint32_t iterations,
                       uint8_t out[32]) {
    /* one block (32 bytes); HMAC keyed with the password, pads computed once */
    uint8_t k[64], ipad[64], opad[64], u[32], first[256];
    ngm_sha256 base_i, base_o, s;
    uint32_t n;
    int i;
    memset(k, 0, sizeof(k));
    if (pw_len > 64) ngm_sha256_digest(password, pw_len, k);
    else memcpy(k, password, pw_len);
    for (i = 0; i < 64; i++) {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5c;
    }
    ngm_sha256_init(&base_i);
    ngm_sha256_update(&base_i, ipad, 64);
    ngm_sha256_init(&base_o);
    ngm_sha256_update(&base_o, opad, 64);
    /* U1 = HMAC(P, salt || INT(1)) */
    if (salt_len > sizeof(first) - 4) salt_len = sizeof(first) - 4;
    memcpy(first, salt, salt_len);
    first[salt_len] = 0; first[salt_len + 1] = 0; first[salt_len + 2] = 0; first[salt_len + 3] = 1;
    s = base_i;
    ngm_sha256_update(&s, first, salt_len + 4);
    ngm_sha256_final(&s, u);
    s = base_o;
    ngm_sha256_update(&s, u, 32);
    ngm_sha256_final(&s, u);
    memcpy(out, u, 32);
    for (n = 1; n < iterations; n++) {
        s = base_i;
        ngm_sha256_update(&s, u, 32);
        ngm_sha256_final(&s, u);
        s = base_o;
        ngm_sha256_update(&s, u, 32);
        ngm_sha256_final(&s, u);
        for (i = 0; i < 32; i++) out[i] ^= u[i];
    }
}
