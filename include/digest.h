#ifndef XENONOS_DIGEST_H
#define XENONOS_DIGEST_H
#include "xenonos.h"

/* V1.36.0: what the network drives' sign-in (NTLMv2, kernel/smb.c) and the
 * signing of SMB 2 messages need: MD4, MD5, SHA-256, their HMAC, and RC4.
 * Written from the public specifications (RFC 1320, RFC 1321, FIPS 180-4,
 * RFC 2104, the RC4 description of MS-NLMP). Pure functions working on
 * bytes only: no hardware, no global state, the same on any byte order.
 *
 * MD4, MD5 and RC4 are old and weak; NTLMv2 is what home NAS and Windows
 * still ask for, nothing more. NOT hardened against timing analysis.
 */
enum { XO_MD4, XO_MD5, XO_SHA256 };
struct xo_digest {
    u32 kind;
    u32 state[8];
    u32 total;                          /* Bytes hashed so far (up to 4 GiB). */
    u32 held;
    u8 block[64];
};
void xo_digest_start(struct xo_digest *h, u32 kind);
void xo_digest_add(struct xo_digest *h, const u8 *data, u32 bytes);
/* Writes 16 bytes (MD4, MD5) or 32 (SHA-256), then erases the state. */
void xo_digest_finish(struct xo_digest *h, u8 *out);
u32 xo_digest_size(u32 kind);

/* HMAC (RFC 2104) of up to three pieces put end to end (a null piece is skipped); writes xo_digest_size. */
void xo_hmac(u32 kind, const u8 *key, u32 key_bytes, const u8 *a, u32 a_bytes, const u8 *b, u32 b_bytes,
             const u8 *c, u32 c_bytes, u8 *out);

/* RC4 with a 16-byte key over `bytes` bytes, in place (NTLM's key exchange: 16 bytes only). */
void xo_rc4(const u8 key[16], u8 *data, u32 bytes);

#endif
