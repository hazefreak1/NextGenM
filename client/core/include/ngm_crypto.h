/* Encryption of the session (protocol 5): X25519 key exchange (RFC 7748)
 * and ChaCha20-Poly1305 (RFC 8439). Small portable C, no dependencies;
 * tested against the RFC vectors and the server's implementation. */
#ifndef NGM_CRYPTO_H
#define NGM_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* out = scalar * point (both 32 bytes). */
void ngm_x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
/* out = scalar * base point (the public key of a secret key). */
void ngm_x25519_base(uint8_t out[32], const uint8_t scalar[32]);

/* ChaCha20-Poly1305: out = ciphertext (len bytes) followed by the 16-byte tag. */
void ngm_aead_seal(uint8_t *out, const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, size_t aad_len,
                   const uint8_t *in, size_t len);
/* in = ciphertext + tag (len includes the tag). Returns 0 and writes len-16
   bytes, or -1 if the tag does not match (nothing usable is written). */
int ngm_aead_open(uint8_t *out, const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, size_t aad_len,
                  const uint8_t *in, size_t len);

/* Session keys of protocol 5 (client side, same as protocol/src/secure.rs):
   my_secret = the client's one-time secret, share/server_key/confirm from
   WELCOME. Returns 0, or -1 if a key is unusable or confirm does not match. */
int ngm_session_keys(const uint8_t my_secret[32], const uint8_t share[32], const uint8_t server_key[32], uint32_t token,
                     const uint8_t confirm[16], uint8_t c2s[32], uint8_t s2c[32]);
/* Builds a SEALED packet: out gets 16 + len + 16 bytes. dir 0 = client to
   server, 1 = server to client. */
void ngm_session_seal(uint8_t *out, const uint8_t key[32], uint32_t dir, uint32_t token, uint64_t counter,
                      const uint8_t *packet, size_t len);
/* Opens a SEALED packet (n bytes). Returns the inner length and the counter,
   or -1. The replay check is the caller's. */
int ngm_session_open(uint8_t *out, const uint8_t key[32], uint32_t dir, const uint8_t *buf, size_t n, uint64_t *counter);

/* Fingerprint of a server key as people compare it: 8 groups of 4 hex
   digits of SHA-256(key), e.g. "1a2b:3c4d:...". out needs 40 bytes. */
void ngm_key_fingerprint(const uint8_t key[32], char out[40]);

/* Fills buf with unpredictable bytes (OS random source). Returns 0 or -1. */
int ngm_random(void *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
