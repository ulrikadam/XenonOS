#ifndef XENONOS_SIGN_H
#define XENONOS_SIGN_H
#include "xenonos.h"

/* V1.87.0 (the user's "pouvoir mettre à jour XenonOS via internet"): Ed25519 signatures checked (kernel/sign.c),
 * and SHA-512, which they hash with. */
struct xo_sha512 {
    unsigned long long h[8], bytes;
    u8 buf[128];
    u32 n;
};
void xo_sha512_start(struct xo_sha512 *s);
void xo_sha512_add(struct xo_sha512 *s, const u8 *p, u32 n);
void xo_sha512_finish(struct xo_sha512 *s, u8 out[64]);

/* 1 when `signature` (R, then S) is `key`'s on the `bytes` of `message`; 0 otherwise, for any wrong input. */
u32 xo_sign_check(const u8 signature[64], const u8 *message, u32 bytes, const u8 key[32]);

#endif
