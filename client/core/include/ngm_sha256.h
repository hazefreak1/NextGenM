/* SHA-256 (FIPS 180-4), for checking downloaded files. */
#ifndef NGM_SHA256_H
#define NGM_SHA256_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ngm_sha256 {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    size_t used;
} ngm_sha256;

void ngm_sha256_init(ngm_sha256 *s);
void ngm_sha256_update(ngm_sha256 *s, const void *data, size_t len);
void ngm_sha256_final(ngm_sha256 *s, uint8_t out[32]);
void ngm_sha256_digest(const void *data, size_t len, uint8_t out[32]);
/* Lower-case hex, 64 characters + NUL. */
void ngm_sha256_hex(const uint8_t digest[32], char out[65]);

#ifdef __cplusplus
}
#endif
#endif
