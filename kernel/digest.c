/* V1.36.0: MD4, MD5, SHA-256, HMAC and RC4 (include/digest.h). */
#include "digest.h"

static u32 rol(u32 value, u32 bits) { return (value << bits) | (value >> (32u - bits)); }
static u32 ror(u32 value, u32 bits) { return (value >> bits) | (value << (32u - bits)); }

static u32 le32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3]; }

static void clear(void *at, u32 bytes) {
    volatile u8 *p = (volatile u8 *)at;         /* Not taken away: what held a key is erased. */
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}

/* ---- MD4 (RFC 1320) ---- */

static void md4_block(u32 *st, const u8 *p) {
    static const u8 order2[16] = {0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15};
    static const u8 order3[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    static const u8 shift[12] = {3, 7, 11, 19, 3, 5, 9, 13, 3, 9, 11, 15};
    u32 x[16], a = st[0], b = st[1], c = st[2], d = st[3];
    for (u32 i = 0; i < 16u; ++i) x[i] = le32(p + 4u * i);
    for (u32 i = 0; i < 48u; ++i) {
        u32 f, k;
        if (i < 16u) {
            f = (b & c) | (~b & d);
            k = i;
        } else if (i < 32u) {
            f = ((b & c) | (b & d) | (c & d)) + 0x5a827999u;
            k = order2[i - 16u];
        } else {
            f = (b ^ c ^ d) + 0x6ed9eba1u;
            k = order3[i - 32u];
        }
        u32 t = rol(a + f + x[k], shift[(i >> 4) * 4u + (i & 3u)]);
        a = d;
        d = c;
        c = b;
        b = t;
    }
    st[0] += a;
    st[1] += b;
    st[2] += c;
    st[3] += d;
}

/* ---- MD5 (RFC 1321) ---- */

static const u32 md5_sines[64] = {
    0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
    0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
    0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
    0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
    0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
    0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
    0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
    0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u};

static void md5_block(u32 *st, const u8 *p) {
    static const u8 shift[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
    u32 x[16], a = st[0], b = st[1], c = st[2], d = st[3];
    for (u32 i = 0; i < 16u; ++i) x[i] = le32(p + 4u * i);
    for (u32 i = 0; i < 64u; ++i) {
        u32 f, g;
        if (i < 16u) {
            f = (b & c) | (~b & d);
            g = i;
        } else if (i < 32u) {
            f = (d & b) | (~d & c);
            g = (5u * i + 1u) & 15u;
        } else if (i < 48u) {
            f = b ^ c ^ d;
            g = (3u * i + 5u) & 15u;
        } else {
            f = c ^ (b | ~d);
            g = (7u * i) & 15u;
        }
        u32 t = d;
        d = c;
        c = b;
        b = b + rol(a + f + md5_sines[i] + x[g], shift[(i >> 4) * 4u + (i & 3u)]);
        a = t;
    }
    st[0] += a;
    st[1] += b;
    st[2] += c;
    st[3] += d;
}

/* ---- SHA-256 (FIPS 180-4) ---- */

static const u32 sha256_rounds[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

static void sha256_block(u32 *st, const u8 *p) {
    u32 w[64], v[8];
    for (u32 i = 0; i < 16u; ++i) w[i] = be32(p + 4u * i);
    for (u32 i = 16; i < 64u; ++i) {
        u32 s0 = ror(w[i - 15u], 7) ^ ror(w[i - 15u], 18) ^ (w[i - 15u] >> 3);
        u32 s1 = ror(w[i - 2u], 17) ^ ror(w[i - 2u], 19) ^ (w[i - 2u] >> 10);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    for (u32 i = 0; i < 8u; ++i) v[i] = st[i];
    for (u32 i = 0; i < 64u; ++i) {
        u32 e = v[4], a = v[0];
        u32 t1 = v[7] + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & v[5]) ^ (~e & v[6])) + sha256_rounds[i] + w[i];
        u32 t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        v[7] = v[6];
        v[6] = v[5];
        v[5] = v[4];
        v[4] = v[3] + t1;
        v[3] = v[2];
        v[2] = v[1];
        v[1] = v[0];
        v[0] = t1 + t2;
    }
    for (u32 i = 0; i < 8u; ++i) st[i] += v[i];
    clear(w, sizeof(w));
}

/* ---- The three, fed alike ---- */

u32 xo_digest_size(u32 kind) { return kind == XO_SHA256 ? 32u : 16u; }

void xo_digest_start(struct xo_digest *h, u32 kind) {
    static const u32 md_first[4] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};
    static const u32 sha_first[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                     0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    clear(h, sizeof(*h));
    h->kind = kind;
    for (u32 i = 0; i < 8u; ++i) h->state[i] = kind == XO_SHA256 ? sha_first[i] : i < 4u ? md_first[i] : 0;
}

static void compress(struct xo_digest *h, const u8 *p) {
    if (h->kind == XO_SHA256) sha256_block(h->state, p);
    else if (h->kind == XO_MD5) md5_block(h->state, p);
    else md4_block(h->state, p);
}

void xo_digest_add(struct xo_digest *h, const u8 *data, u32 bytes) {
    if (!data) return;
    h->total += bytes;
    while (bytes) {
        if (!h->held && bytes >= 64u) {         /* Whole blocks straight from the caller's bytes. */
            compress(h, data);
            data += 64;
            bytes -= 64u;
            continue;
        }
        u32 take = 64u - h->held;
        if (take > bytes) take = bytes;
        for (u32 i = 0; i < take; ++i) h->block[h->held + i] = data[i];
        h->held += take;
        data += take;
        bytes -= take;
        if (h->held == 64u) {
            compress(h, h->block);
            h->held = 0;
        }
    }
}

void xo_digest_finish(struct xo_digest *h, u8 *out) {
    u32 low = h->total << 3, high = h->total >> 29, big = h->kind == XO_SHA256;
    u8 tail[72];
    u32 pad = (h->held < 56u ? 56u : 120u) - h->held;
    for (u32 i = 0; i < sizeof(tail); ++i) tail[i] = 0;
    tail[0] = 0x80;
    for (u32 i = 0; i < 4u; ++i) {              /* The length in bits: big end first for SHA-256 only. */
        tail[pad + (big ? 7u - i : i)] = (u8)(low >> (8u * i));
        tail[pad + (big ? 3u - i : 4u + i)] = (u8)(high >> (8u * i));
    }
    u32 total = h->total;
    xo_digest_add(h, tail, pad + 8u);
    h->total = total;
    u32 words = big ? 8u : 4u;
    for (u32 i = 0; i < words; ++i)
        for (u32 k = 0; k < 4u; ++k) out[4u * i + k] = (u8)(h->state[i] >> (big ? 24u - 8u * k : 8u * k));
    clear(h, sizeof(*h));
    clear(tail, sizeof(tail));
}

/* ---- HMAC (RFC 2104): a 64-byte block for all three ---- */

void xo_hmac(u32 kind, const u8 *key, u32 key_bytes, const u8 *a, u32 a_bytes, const u8 *b, u32 b_bytes,
             const u8 *c, u32 c_bytes, u8 *out) {
    struct xo_digest h;
    u8 block[64], inner[32];
    u32 size = xo_digest_size(kind);
    for (u32 i = 0; i < 64u; ++i) block[i] = 0;
    if (key_bytes > 64u) {                      /* A long key is replaced by its hash. */
        xo_digest_start(&h, kind);
        xo_digest_add(&h, key, key_bytes);
        xo_digest_finish(&h, block);
    } else {
        for (u32 i = 0; i < key_bytes; ++i) block[i] = key[i];
    }
    for (u32 i = 0; i < 64u; ++i) block[i] ^= 0x36;
    xo_digest_start(&h, kind);
    xo_digest_add(&h, block, 64);
    xo_digest_add(&h, a, a_bytes);
    xo_digest_add(&h, b, b_bytes);
    xo_digest_add(&h, c, c_bytes);
    xo_digest_finish(&h, inner);
    for (u32 i = 0; i < 64u; ++i) block[i] ^= 0x36 ^ 0x5c;
    xo_digest_start(&h, kind);
    xo_digest_add(&h, block, 64);
    xo_digest_add(&h, inner, size);
    xo_digest_finish(&h, out);
    clear(block, sizeof(block));
    clear(inner, sizeof(inner));
}

/* ---- RC4 ---- */

void xo_rc4(const u8 key[16], u8 *data, u32 bytes) {
    u8 s[256];
    u32 j = 0;
    for (u32 i = 0; i < 256u; ++i) s[i] = (u8)i;
    for (u32 i = 0; i < 256u; ++i) {
        j = (j + s[i] + key[i & 15u]) & 255u;
        u8 t = s[i];
        s[i] = s[j];
        s[j] = t;
    }
    u32 i = 0;
    j = 0;
    for (u32 n = 0; n < bytes; ++n) {
        i = (i + 1u) & 255u;
        j = (j + s[i]) & 255u;
        u8 t = s[i];
        s[i] = s[j];
        s[j] = t;
        data[n] ^= s[(s[i] + s[j]) & 255u];
    }
    clear(s, sizeof(s));
}
