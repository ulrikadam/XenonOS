#include "crypto.h"

/* See include/crypto.h. Everything is done byte by byte: no word is ever
 * read from or written to memory in the processor's own byte order. */

static void copy(u8 *to, const u8 *from, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) to[i] = from[i];
}

static void clear(u8 *at, u32 bytes) {
    volatile u8 *p = at;
    for (u32 i = 0; i < bytes; ++i) p[i] = 0;
}

/* ---- SHA-1 (FIPS 180) ---- */

static u32 rol(u32 value, u32 bits) { return (value << bits) | (value >> (32u - bits)); }

static void sha1_block(struct xo_sha1 *h, const u8 *p) {
    u32 w[80];
    for (u32 i = 0; i < 16u; ++i)
        w[i] = ((u32)p[i * 4] << 24) | ((u32)p[i * 4 + 1] << 16) | ((u32)p[i * 4 + 2] << 8) | p[i * 4 + 3];
    for (u32 i = 16; i < 80u; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    u32 a = h->state[0], b = h->state[1], c = h->state[2], d = h->state[3], e = h->state[4];
    for (u32 i = 0; i < 80u; ++i) {
        u32 f, k;
        if (i < 20u) { f = (b & c) | (~b & d); k = 0x5a827999u; }
        else if (i < 40u) { f = b ^ c ^ d; k = 0x6ed9eba1u; }
        else if (i < 60u) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdcu; }
        else { f = b ^ c ^ d; k = 0xca62c1d6u; }
        u32 t = rol(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol(b, 30);
        b = a;
        a = t;
    }
    h->state[0] += a;
    h->state[1] += b;
    h->state[2] += c;
    h->state[3] += d;
    h->state[4] += e;
}

void xo_sha1_start(struct xo_sha1 *h) {
    h->state[0] = 0x67452301u;
    h->state[1] = 0xefcdab89u;
    h->state[2] = 0x98badcfeu;
    h->state[3] = 0x10325476u;
    h->state[4] = 0xc3d2e1f0u;
    h->total = h->held = 0;
}

void xo_sha1_add(struct xo_sha1 *h, const u8 *data, u32 bytes) {
    if (!data) return;
    h->total += bytes;
    for (u32 i = 0; i < bytes; ++i) {
        h->block[h->held++] = data[i];
        if (h->held == 64u) {
            sha1_block(h, h->block);
            h->held = 0;
        }
    }
}

void xo_sha1_finish(struct xo_sha1 *h, u8 out[20]) {
    u32 bits_high = h->total >> 29, bits_low = h->total << 3;
    u8 pad = 0x80;
    xo_sha1_add(h, &pad, 1);
    pad = 0;
    while (h->held != 56u) xo_sha1_add(h, &pad, 1);
    u8 length[8] = {(u8)(bits_high >> 24), (u8)(bits_high >> 16), (u8)(bits_high >> 8), (u8)bits_high,
                    (u8)(bits_low >> 24), (u8)(bits_low >> 16), (u8)(bits_low >> 8), (u8)bits_low};
    xo_sha1_add(h, length, 8);
    for (u32 i = 0; i < 5u; ++i) {
        out[i * 4] = (u8)(h->state[i] >> 24);
        out[i * 4 + 1] = (u8)(h->state[i] >> 16);
        out[i * 4 + 2] = (u8)(h->state[i] >> 8);
        out[i * 4 + 3] = (u8)h->state[i];
    }
    clear((u8 *)h, sizeof(*h));
}

/* ---- HMAC-SHA1 (RFC 2104) ---- */

void xo_hmac_sha1(const u8 *key, u32 key_bytes, const u8 *a, u32 a_bytes, const u8 *b, u32 b_bytes,
                  const u8 *c, u32 c_bytes, u8 out[20]) {
    struct xo_sha1 h;
    u8 block[64], inner[20];
    for (u32 i = 0; i < 64u; ++i) block[i] = 0;
    if (key_bytes > 64u) {                  /* A long key is replaced by its hash. */
        xo_sha1_start(&h);
        xo_sha1_add(&h, key, key_bytes);
        xo_sha1_finish(&h, block);
    } else {
        copy(block, key, key_bytes);
    }
    for (u32 i = 0; i < 64u; ++i) block[i] ^= 0x36;
    xo_sha1_start(&h);
    xo_sha1_add(&h, block, 64);
    xo_sha1_add(&h, a, a_bytes);
    xo_sha1_add(&h, b, b_bytes);
    xo_sha1_add(&h, c, c_bytes);
    xo_sha1_finish(&h, inner);
    for (u32 i = 0; i < 64u; ++i) block[i] ^= 0x36 ^ 0x5c;
    xo_sha1_start(&h);
    xo_sha1_add(&h, block, 64);
    xo_sha1_add(&h, inner, 20);
    xo_sha1_finish(&h, out);
    clear(block, sizeof(block));
    clear(inner, sizeof(inner));
}

/* ---- PBKDF2 (RFC 8018) ---- */

void xo_pbkdf2_sha1(const u8 *password, u32 password_bytes, const u8 *salt, u32 salt_bytes,
                    u32 rounds, u8 *out, u32 out_bytes) {
    for (u32 block = 1, done = 0; done < out_bytes; ++block) {
        u8 number[4] = {(u8)(block >> 24), (u8)(block >> 16), (u8)(block >> 8), (u8)block};
        u8 u[20], sum[20];
        xo_hmac_sha1(password, password_bytes, salt, salt_bytes, number, 4, 0, 0, u);
        copy(sum, u, 20);
        for (u32 round = 1; round < rounds; ++round) {
            xo_hmac_sha1(password, password_bytes, u, 20, 0, 0, 0, 0, u);
            for (u32 i = 0; i < 20u; ++i) sum[i] ^= u[i];
        }
        for (u32 i = 0; i < 20u && done < out_bytes; ++i) out[done++] = sum[i];
        clear(u, sizeof(u));
        clear(sum, sizeof(sum));
    }
}

/* ---- IEEE 802.11 PRF ---- */

void xo_wpa_prf(const u8 *key, u32 key_bytes, const char *label, const u8 *data, u32 data_bytes,
                u8 *out, u32 out_bytes) {
    u8 input[64 + 1 + 128 + 1], digest[20];
    u32 n = 0;
    if (out_bytes > 80u) out_bytes = 80;
    if (data_bytes > 128u) data_bytes = 128;
    while (label && label[n] && n < 64u) {
        input[n] = (u8)label[n];
        ++n;
    }
    input[n++] = 0;
    copy(input + n, data, data_bytes);
    n += data_bytes;
    for (u32 counter = 0, done = 0; done < out_bytes; ++counter) {
        input[n] = (u8)counter;
        xo_hmac_sha1(key, key_bytes, input, n + 1u, 0, 0, 0, 0, digest);
        for (u32 i = 0; i < 20u && done < out_bytes; ++i) out[done++] = digest[i];
    }
    clear(input, sizeof(input));
    clear(digest, sizeof(digest));
}

/* ---- AES-128 (FIPS 197) ----
 * The substitution tables are computed from their definition (inverse in
 * the field, then the affine map) instead of being typed in. */

static u8 sbox[256], inverse_sbox[256];
static u32 tables_ready;

static u8 xtime(u8 x) { return (u8)((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }

static u8 multiply(u8 a, u8 b) {
    u8 product = 0;
    for (u32 i = 0; i < 8u; ++i) {
        if (b & 1u) product ^= a;
        a = xtime(a);
        b >>= 1;
    }
    return product;
}

static void build_tables(void) {
    if (tables_ready) return;
    for (u32 x = 0; x < 256u; ++x) {
        u8 inverse = 0;
        if (x) {                            /* x^254 is the inverse of x. */
            u8 power = (u8)x;
            inverse = 1;
            for (u32 bit = 0, exponent = 254; bit < 8u; ++bit, exponent >>= 1) {
                if (exponent & 1u) inverse = multiply(inverse, power);
                power = multiply(power, power);
            }
        }
        u8 s = inverse;
        for (u32 i = 1; i < 5u; ++i) s ^= (u8)((inverse << i) | (inverse >> (8u - i)));
        s ^= 0x63;
        sbox[x] = s;
        inverse_sbox[s] = (u8)x;
    }
    tables_ready = 1;
}

void xo_aes128_key(struct xo_aes128 *aes, const u8 key[16]) {
    build_tables();
    u8 *w = &aes->round_key[0][0];
    u8 constant = 1;
    copy(w, key, 16);
    for (u32 i = 16; i < 176u; i += 4) {
        u8 t[4] = {w[i - 4], w[i - 3], w[i - 2], w[i - 1]};
        if (i % 16u == 0) {
            u8 first = t[0];
            t[0] = (u8)(sbox[t[1]] ^ constant);
            t[1] = sbox[t[2]];
            t[2] = sbox[t[3]];
            t[3] = sbox[first];
            constant = xtime(constant);
        }
        for (u32 k = 0; k < 4u; ++k) w[i + k] = (u8)(w[i + k - 16] ^ t[k]);
    }
}

static void add_round_key(u8 s[16], const u8 k[16]) {
    for (u32 i = 0; i < 16u; ++i) s[i] ^= k[i];
}

void xo_aes128_encrypt(const struct xo_aes128 *aes, const u8 in[16], u8 out[16]) {
    u8 s[16], t[16];
    copy(s, in, 16);
    add_round_key(s, aes->round_key[0]);
    for (u32 round = 1; round <= 10u; ++round) {
        /* Substitute, then rotate row r left by r (bytes are stored by column). */
        for (u32 c = 0; c < 4u; ++c)
            for (u32 r = 0; r < 4u; ++r) t[c * 4 + r] = sbox[s[((c + r) % 4u) * 4 + r]];
        if (round < 10u) {
            for (u32 c = 0; c < 4u; ++c) {
                u8 *col = t + c * 4, a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                col[0] = (u8)(xtime(a0) ^ xtime(a1) ^ a1 ^ a2 ^ a3);
                col[1] = (u8)(a0 ^ xtime(a1) ^ xtime(a2) ^ a2 ^ a3);
                col[2] = (u8)(a0 ^ a1 ^ xtime(a2) ^ xtime(a3) ^ a3);
                col[3] = (u8)(xtime(a0) ^ a0 ^ a1 ^ a2 ^ xtime(a3));
            }
        }
        copy(s, t, 16);
        add_round_key(s, aes->round_key[round]);
    }
    copy(out, s, 16);
    clear(s, 16);
    clear(t, 16);
}

void xo_aes128_decrypt(const struct xo_aes128 *aes, const u8 in[16], u8 out[16]) {
    u8 s[16], t[16];
    copy(s, in, 16);
    add_round_key(s, aes->round_key[10]);
    for (u32 round = 10; round >= 1u; --round) {
        for (u32 c = 0; c < 4u; ++c)
            for (u32 r = 0; r < 4u; ++r) t[((c + r) % 4u) * 4 + r] = inverse_sbox[s[c * 4 + r]];
        add_round_key(t, aes->round_key[round - 1u]);
        if (round > 1u) {
            for (u32 c = 0; c < 4u; ++c) {
                u8 *col = t + c * 4, a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                col[0] = (u8)(multiply(a0, 14) ^ multiply(a1, 11) ^ multiply(a2, 13) ^ multiply(a3, 9));
                col[1] = (u8)(multiply(a0, 9) ^ multiply(a1, 14) ^ multiply(a2, 11) ^ multiply(a3, 13));
                col[2] = (u8)(multiply(a0, 13) ^ multiply(a1, 9) ^ multiply(a2, 14) ^ multiply(a3, 11));
                col[3] = (u8)(multiply(a0, 11) ^ multiply(a1, 13) ^ multiply(a2, 9) ^ multiply(a3, 14));
            }
        }
        copy(s, t, 16);
    }
    copy(out, s, 16);
    clear(s, 16);
    clear(t, 16);
}

/* ---- AES key wrap (RFC 3394) ---- */

u32 xo_aes_wrap(const u8 key[16], const u8 *plain, u32 bytes, u8 *out) {
    struct xo_aes128 aes;
    u8 block[16];
    if (!key || !plain || !out || bytes < 16u || bytes > 256u || bytes % 8u) return 0;
    u32 n = bytes / 8u;
    xo_aes128_key(&aes, key);
    for (u32 i = 0; i < 8u; ++i) out[i] = 0xa6;
    copy(out + 8, plain, bytes);
    for (u32 j = 0; j < 6u; ++j)
        for (u32 i = 1; i <= n; ++i) {
            u32 t = n * j + i;
            copy(block, out, 8);
            copy(block + 8, out + i * 8u, 8);
            xo_aes128_encrypt(&aes, block, block);
            copy(out, block, 8);
            out[7] ^= (u8)t;
            out[6] ^= (u8)(t >> 8);
            copy(out + i * 8u, block + 8, 8);
        }
    clear((u8 *)&aes, sizeof(aes));
    clear(block, sizeof(block));
    return 1;
}

u32 xo_aes_unwrap(const u8 key[16], const u8 *wrapped, u32 bytes, u8 *out) {
    struct xo_aes128 aes;
    u8 block[16], a[8];
    if (!key || !wrapped || !out || bytes < 16u || bytes > 256u || bytes % 8u) return 0;
    u32 n = bytes / 8u, wrong = 0;
    xo_aes128_key(&aes, key);
    copy(a, wrapped, 8);
    copy(out, wrapped + 8, bytes);
    for (u32 j = 6; j-- > 0u;)
        for (u32 i = n; i >= 1u; --i) {
            u32 t = n * j + i;
            copy(block, a, 8);
            block[7] ^= (u8)t;
            block[6] ^= (u8)(t >> 8);
            copy(block + 8, out + (i - 1u) * 8u, 8);
            xo_aes128_decrypt(&aes, block, block);
            copy(a, block, 8);
            copy(out + (i - 1u) * 8u, block + 8, 8);
        }
    for (u32 i = 0; i < 8u; ++i) wrong |= (u32)(a[i] ^ 0xa6);
    clear((u8 *)&aes, sizeof(aes));
    clear(block, sizeof(block));
    clear(a, sizeof(a));
    if (wrong) {
        clear(out, bytes);
        return 0;
    }
    return 1;
}

/* ---- Self-test against published results ---- */

static u32 differs(const u8 *a, const u8 *b, u32 bytes) {
    u32 wrong = 0;
    for (u32 i = 0; i < bytes; ++i) wrong |= (u32)(a[i] ^ b[i]);
    return wrong;
}

u32 xo_crypto_selftest(void) {
    u8 out[40];
    /* 1. FIPS 180: SHA-1 of "abc". */
    static const u8 abc[20] = {0xa9, 0x99, 0x3e, 0x36, 0x47, 0x06, 0x81, 0x6a, 0xba, 0x3e,
                               0x25, 0x71, 0x78, 0x50, 0xc2, 0x6c, 0x9c, 0xd0, 0xd8, 0x9d};
    struct xo_sha1 h;
    xo_sha1_start(&h);
    xo_sha1_add(&h, (const u8 *)"abc", 3);
    xo_sha1_finish(&h, out);
    if (differs(out, abc, 20)) return 1;
    /* 2. RFC 2202, case 2: HMAC-SHA1 with key "Jefe". */
    static const u8 jefe[20] = {0xef, 0xfc, 0xdf, 0x6a, 0xe5, 0xeb, 0x2f, 0xa2, 0xd2, 0x74,
                                0x16, 0xd5, 0xf1, 0x84, 0xdf, 0x9c, 0x25, 0x9a, 0x7c, 0x79};
    xo_hmac_sha1((const u8 *)"Jefe", 4, (const u8 *)"what do ya want ", 16, (const u8 *)"for nothing?", 12,
                 0, 0, out);
    if (differs(out, jefe, 20)) return 2;
    /* 3. RFC 6070: PBKDF2 of "password" with salt "salt", 2 rounds. */
    static const u8 derived[20] = {0xea, 0x6c, 0x01, 0x4d, 0xc7, 0x2d, 0x6f, 0x8c, 0xcd, 0x1e,
                                   0xd9, 0x2a, 0xce, 0x1d, 0x41, 0xf0, 0xd8, 0xde, 0x89, 0x57};
    xo_pbkdf2_sha1((const u8 *)"password", 8, (const u8 *)"salt", 4, 2, out, 20);
    if (differs(out, derived, 20)) return 3;
    /* 4 and 5. FIPS 197, appendix C.1: AES-128 both ways. */
    static const u8 key[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    static const u8 plain[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                                 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    static const u8 cipher[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
                                  0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
    struct xo_aes128 aes;
    xo_aes128_key(&aes, key);
    xo_aes128_encrypt(&aes, plain, out);
    if (differs(out, cipher, 16)) return 4;
    xo_aes128_decrypt(&aes, cipher, out);
    if (differs(out, plain, 16)) return 5;
    /* 6 and 7. RFC 3394, section 4.1: key wrap both ways. */
    static const u8 wrapped[24] = {0x1f, 0xa6, 0x8b, 0x0a, 0x81, 0x12, 0xb4, 0x47, 0xae, 0xf3, 0x4b, 0xd8,
                                   0xfb, 0x5a, 0x7b, 0x82, 0x9d, 0x3e, 0x86, 0x23, 0x71, 0xd2, 0xcf, 0xe5};
    if (!xo_aes_wrap(key, plain, 16, out) || differs(out, wrapped, 24)) return 6;
    if (!xo_aes_unwrap(key, wrapped, 16, out) || differs(out, plain, 16)) return 7;
    return 0;
}
