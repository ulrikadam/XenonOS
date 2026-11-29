#ifndef XENONOS_CRYPTO_H
#define XENONOS_CRYPTO_H
#include "xenonos.h"

/* The calculations WPA2-Personal needs on the host side (Wi-Fi study, step
 * 5, docs/WIFI.md): SHA-1, HMAC-SHA1, PBKDF2, the 802.11 PRF, AES-128 and
 * the AES key wrap. Written from the public specifications (FIPS 180,
 * RFC 2104, RFC 8018, IEEE 802.11, FIPS 197, RFC 3394). Pure functions: no
 * hardware, no global state except tables built once. They work on bytes
 * only, so the result does not depend on the processor's byte order.
 *
 * NOT hardened against timing or power analysis: good enough to join one's
 * own home network, not a general-purpose cryptographic library.
 */
struct xo_sha1 {
    u32 state[5];
    u32 total;                          /* Bytes hashed so far (messages under 512 MB). */
    u32 held;
    u8 block[64];
};
void xo_sha1_start(struct xo_sha1 *h);
void xo_sha1_add(struct xo_sha1 *h, const u8 *data, u32 bytes);
void xo_sha1_finish(struct xo_sha1 *h, u8 out[20]);

/* HMAC-SHA1 of up to three pieces put end to end (a null piece is skipped). */
void xo_hmac_sha1(const u8 *key, u32 key_bytes, const u8 *a, u32 a_bytes, const u8 *b, u32 b_bytes,
                  const u8 *c, u32 c_bytes, u8 out[20]);

/* PBKDF2-HMAC-SHA1. WPA2 turns a passphrase into its 32-byte master key
 * with the network name as salt and 4096 rounds. */
void xo_pbkdf2_sha1(const u8 *password, u32 password_bytes, const u8 *salt, u32 salt_bytes,
                    u32 rounds, u8 *out, u32 out_bytes);

/* IEEE 802.11 PRF: `out_bytes` (at most 80) from a key, an ASCII label
 * (without its final zero) and data of at most 128 bytes. */
void xo_wpa_prf(const u8 *key, u32 key_bytes, const char *label, const u8 *data, u32 data_bytes,
                u8 *out, u32 out_bytes);

struct xo_aes128 {
    u8 round_key[11][16];
};
void xo_aes128_key(struct xo_aes128 *aes, const u8 key[16]);
void xo_aes128_encrypt(const struct xo_aes128 *aes, const u8 in[16], u8 out[16]);
void xo_aes128_decrypt(const struct xo_aes128 *aes, const u8 in[16], u8 out[16]);

/* RFC 3394 key wrap with a 16-byte key. `bytes` is the length of the plain
 * data, a multiple of 8 from 16 to 256; the wrapped form is 8 bytes longer.
 * Unwrap returns 1 only when the integrity check passes; on failure `out`
 * is erased. */
u32 xo_aes_wrap(const u8 key[16], const u8 *plain, u32 bytes, u8 *out);
u32 xo_aes_unwrap(const u8 key[16], const u8 *wrapped, u32 bytes, u8 *out);

/* Checks a few published results. 0 when all match, else the number of the
 * first check that fails. Takes a fraction of a second. */
u32 xo_crypto_selftest(void);

#endif
