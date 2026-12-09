#include "picture.h"

/* PNG pictures (ISO/IEC 15948) and the "deflate" decompression they use
 * (RFC 1951, inside the zlib wrapping of RFC 1950), written for XenonOS.
 *
 * A picture file is untrusted data, and from M40 on it may come from the
 * network: every length is checked against the buffer it reads or writes
 * before use, no table is indexed by a value taken from the file without a
 * bound, and nothing is trusted because an earlier field said so. The
 * checksums of the file are not verified: they protect against accidents,
 * not against a file made on purpose.
 *
 * Supported: 8 bits per sample (16 are read, the fine half dropped), grey, grey + alpha, colour, colour + alpha,
 * palette (1, 2, 4 or 8 bits per pixel), not interlaced. Transparency is
 * drawn on black.
 */

/* ---- inflate ---- */

struct bits {
    const u8 *in;
    u32 size, at;
    u32 hold, count;
    u32 failed;
};

static u32 take(struct bits *b, u32 count) {
    while (b->count < count) {
        if (b->at >= b->size) {
            b->failed = 1;
            return 0;
        }
        b->hold |= (u32)b->in[b->at++] << b->count;
        b->count += 8u;
    }
    u32 value = b->hold & ((1u << count) - 1u);
    b->hold >>= count;
    b->count -= count;
    return value;
}

/* A Huffman code as the standard defines it: how many codes of each
 * length, then the symbols in order of code. */
struct code {
    unsigned short count[16];
    unsigned short symbol[288];
};

/* Returns 0 when the lengths describe a usable code. */
static u32 build(struct code *c, const u8 *lengths, u32 symbols) {
    unsigned short offset[16];
    for (u32 i = 0; i < 16u; ++i) c->count[i] = 0;
    for (u32 i = 0; i < symbols; ++i) c->count[lengths[i] & 15u]++;
    c->count[0] = 0;
    int left = 1;
    for (u32 i = 1; i < 16u; ++i) {
        left = left * 2 - (int)c->count[i];
        if (left < 0) return 1;                 /* More codes than a length allows. */
    }
    offset[1] = 0;
    for (u32 i = 1; i < 15u; ++i) offset[i + 1u] = (unsigned short)(offset[i] + c->count[i]);
    for (u32 i = 0; i < symbols; ++i)
        if (lengths[i] & 15u) c->symbol[offset[lengths[i] & 15u]++] = (unsigned short)i;
    return 0;
}

/* One symbol; 0xffff when the bits match no code. */
static u32 decode(struct bits *b, const struct code *c) {
    u32 code = 0, first = 0, index = 0;
    for (u32 length = 1; length < 16u; ++length) {
        code |= take(b, 1);
        if (b->failed) return 0xffffu;
        u32 count = c->count[length];
        if (code < first + count) return c->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return 0xffffu;
}

static const unsigned short length_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
};
static const u8 length_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};
static const unsigned short distance_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
    4097, 6145, 8193, 12289, 16385, 24577
};
static const u8 distance_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
};

static struct code literals, distances;         /* Not reentrant: thread 0 only. */

u32 xo_inflate(const u8 *in, u32 in_bytes, u8 *out, u32 capacity, u32 *produced) {
    struct bits b = {in, in_bytes, 0, 0, 0, 0};
    u32 made = 0, last = 0;
    if (produced) *produced = 0;
    if (!in || !out || !produced) return XO_PICTURE_BAD_ARGUMENT;
    while (!last) {
        last = take(&b, 1);
        u32 kind = take(&b, 2);
        if (b.failed) return XO_PICTURE_BAD_FILE;
        if (kind == 0u) {                       /* Stored as it is. */
            b.hold = b.count = 0;
            if (b.at + 4u > b.size) return XO_PICTURE_BAD_FILE;
            u32 length = in[b.at] | ((u32)in[b.at + 1u] << 8);
            u32 check = in[b.at + 2u] | ((u32)in[b.at + 3u] << 8);
            b.at += 4u;
            if ((length ^ check) != 0xffffu || length > b.size - b.at) return XO_PICTURE_BAD_FILE;
            if (length > capacity - made) return XO_PICTURE_TOO_LARGE;
            for (u32 i = 0; i < length; ++i) out[made++] = in[b.at++];
            continue;
        }
        if (kind == 3u) return XO_PICTURE_BAD_FILE;
        if (kind == 1u) {                       /* The fixed codes of the standard. */
            u8 lengths[288];
            for (u32 i = 0; i < 288u; ++i) lengths[i] = i < 144u ? 8 : i < 256u ? 9 : i < 280u ? 7 : 8;
            build(&literals, lengths, 288);
            for (u32 i = 0; i < 30u; ++i) lengths[i] = 5;
            build(&distances, lengths, 30);
        } else {                                /* Codes described in the file. */
            static const u8 order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            u8 lengths[320];
            u32 many = take(&b, 5) + 257u, far = take(&b, 5) + 1u, meta = take(&b, 4) + 4u;
            if (b.failed || many > 286u || far > 30u) return XO_PICTURE_BAD_FILE;
            for (u32 i = 0; i < 19u; ++i) lengths[i] = 0;
            for (u32 i = 0; i < meta; ++i) lengths[order[i]] = (u8)take(&b, 3);
            if (b.failed || build(&literals, lengths, 19)) return XO_PICTURE_BAD_FILE;
            for (u32 i = 0; i < many + far;) {
                u32 symbol = decode(&b, &literals), repeat = 0, value = 0;
                if (symbol > 18u) return XO_PICTURE_BAD_FILE;
                if (symbol < 16u) {
                    lengths[i++] = (u8)symbol;
                    continue;
                }
                if (symbol == 16u) {
                    if (!i) return XO_PICTURE_BAD_FILE;
                    value = lengths[i - 1u];
                    repeat = 3u + take(&b, 2);
                } else if (symbol == 17u) {
                    repeat = 3u + take(&b, 3);
                } else {
                    repeat = 11u + take(&b, 7);
                }
                if (b.failed || repeat > many + far - i) return XO_PICTURE_BAD_FILE;
                while (repeat--) lengths[i++] = (u8)value;
            }
            if (!lengths[256]) return XO_PICTURE_BAD_FILE;         /* No way to end the block. */
            if (build(&literals, lengths, many) || build(&distances, lengths + many, far))
                return XO_PICTURE_BAD_FILE;
        }
        for (;;) {
            u32 symbol = decode(&b, &literals);
            if (symbol == 256u) break;
            if (symbol < 256u) {
                if (made >= capacity) return XO_PICTURE_TOO_LARGE;
                out[made++] = (u8)symbol;
                continue;
            }
            if (symbol > 285u) return XO_PICTURE_BAD_FILE;
            u32 length = length_base[symbol - 257u] + take(&b, length_extra[symbol - 257u]);
            u32 far = decode(&b, &distances);
            if (far > 29u) return XO_PICTURE_BAD_FILE;
            u32 distance = distance_base[far] + take(&b, distance_extra[far]);
            if (b.failed || distance > made) return XO_PICTURE_BAD_FILE;    /* Before the start. */
            if (length > capacity - made) return XO_PICTURE_TOO_LARGE;
            for (u32 i = 0; i < length; ++i, ++made) out[made] = out[made - distance];
        }
    }
    *produced = made;
    return XO_PICTURE_OK;
}

/* ---- PNG ---- */

static u32 be32(const u8 *p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static u32 is(const u8 *p, const char *name) {
    return p[0] == (u8)name[0] && p[1] == (u8)name[1] && p[2] == (u8)name[2] && p[3] == (u8)name[3];
}

u32 xo_png_is(const u8 *file, u32 bytes) {
    static const u8 mark[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    if (!file || bytes < 8u) return 0;
    for (u32 i = 0; i < 8u; ++i) if (file[i] != mark[i]) return 0;
    return 1;
}

u32 xo_png_transparency;

u32 xo_png_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u8 *work, u32 work_bytes,
                  u32 *width, u32 *height) {
    static u32 palette[256];
    static u8 clear[256];                       /* V1.33.0: each palette entry's transparency (tRNS). */
    for (u32 i = 0; i < 256u; ++i) clear[i] = 0;
    if (!file || !pixels || !work || !width || !height) return XO_PICTURE_BAD_ARGUMENT;
    if (!xo_png_is(file, bytes)) return XO_PICTURE_NOT_THIS;
    u32 w = 0, h = 0, depth = 0, kind = 0, colours = 0, packed = 0, seen = 0;
    /* The compressed data may come in several pieces: they are joined at
     * the start of `work`, and decompressed into the rest of it. */
    for (u32 at = 8; at + 12u <= bytes;) {
        u32 length = be32(file + at);
        const u8 *name = file + at + 4u, *data = file + at + 8u;
        if (length > bytes - at - 12u) return XO_PICTURE_BAD_FILE;
        if (is(name, "IHDR")) {
            if (seen || length < 13u) return XO_PICTURE_BAD_FILE;
            w = be32(data);
            h = be32(data + 4);
            depth = data[8];
            kind = data[9];
            if (!w || !h || w > XO_PICTURE_MAX_SIDE || h > XO_PICTURE_MAX_SIDE) return XO_PICTURE_TOO_LARGE;
            if (data[10] || data[11]) return XO_PICTURE_BAD_FILE;
            if (data[12]) return XO_PICTURE_UNSUPPORTED;           /* Interlaced. */
            u32 few = depth == 1u || depth == 2u || depth == 4u;
            u32 fine = kind == 3u ? (few || depth == 8u)
                     : kind == 0u ? (few || depth == 8u || depth == 16u)
                     : ((depth == 8u || depth == 16u) && (kind == 2u || kind == 4u || kind == 6u));
            if (!fine) return XO_PICTURE_UNSUPPORTED;
            seen = 1;
        } else if (!seen) {
            return XO_PICTURE_BAD_FILE;
        } else if (is(name, "PLTE")) {
            colours = length / 3u;
            if (colours > 256u) colours = 256;
            for (u32 i = 0; i < colours; ++i)
                palette[i] = ((u32)data[i * 3u] << 16) | ((u32)data[i * 3u + 1u] << 8) | data[i * 3u + 2u];
        } else if (is(name, "tRNS") && kind == 3u) {
            for (u32 i = 0; i < length && i < 256u; ++i) clear[i] = (u8)(255u - data[i]);
        } else if (is(name, "IDAT")) {
            if (length > work_bytes - packed) return XO_PICTURE_TOO_LARGE;
            for (u32 i = 0; i < length; ++i) work[packed + i] = data[i];
            packed += length;
        } else if (is(name, "IEND")) {
            break;
        }
        at += 12u + length;
    }
    if (!seen || packed < 6u) return XO_PICTURE_BAD_FILE;
    if (w > capacity / h) return XO_PICTURE_TOO_LARGE;
    u32 samples = kind == 2u ? 3u : kind == 4u ? 2u : kind == 6u ? 4u : 1u;
    u32 wide = depth == 16u ? 2u : 1u;                      /* Bytes per sample; only the first is kept. */
    u32 step = samples * wide;                              /* Bytes from a pixel to the one before. */
    u32 row = depth < 8u ? (w * depth + 7u) / 8u : w * step;
    u32 need = (row + 1u) * h, got = 0;
    if (need > work_bytes - packed) return XO_PICTURE_TOO_LARGE;
    /* zlib: two bytes of header; "deflate", no preset dictionary. */
    if ((work[0] & 15u) != 8u || (work[1] & 0x20u)) return XO_PICTURE_BAD_FILE;
    u8 *lines = work + packed;
    u32 code = xo_inflate(work + 2, packed - 2u, lines, need, &got);
    if (code) return code;
    if (got != need) return XO_PICTURE_BAD_FILE;
    for (u32 y = 0; y < h; ++y) {
        u8 *line = lines + y * (row + 1u) + 1u;
        const u8 *above = y ? line - (row + 1u) : 0;
        u32 filter = line[-1];
        if (filter > 4u) return XO_PICTURE_BAD_FILE;
        for (u32 i = 0; i < row; ++i) {
            u32 a = i >= step ? line[i - step] : 0, b = above ? above[i] : 0;
            u32 c = (above && i >= step) ? above[i - step] : 0, add = 0;
            if (filter == 1u) add = a;
            else if (filter == 2u) add = b;
            else if (filter == 3u) add = (a + b) / 2u;
            else if (filter == 4u) {
                int p = (int)a + (int)b - (int)c;
                int pa = p > (int)a ? p - (int)a : (int)a - p;
                int pb = p > (int)b ? p - (int)b : (int)b - p;
                int pc = p > (int)c ? p - (int)c : (int)c - p;
                add = (pa <= pb && pa <= pc) ? a : pb <= pc ? b : c;
            }
            line[i] = (u8)(line[i] + add);
        }
        u32 *out = pixels + y * w;
        for (u32 x = 0; x < w; ++x) {
            if (kind == 3u || kind == 0u) {
                u32 index = depth >= 8u ? line[x * wide]
                          : (line[x * depth / 8u] >> (8u - depth - (x * depth) % 8u)) & ((1u << depth) - 1u);
                if (kind == 3u) out[x] = index < colours ? palette[index] | (xo_png_transparency ? (u32)clear[index] << 24 : 0u) : 0;
                else out[x] = (depth >= 8u ? index : index * 255u / ((1u << depth) - 1u)) * 0x010101u;
            } else if (kind == 4u && xo_png_transparency) {
                out[x] = (u32)line[x * step] * 0x010101u | (255u - (u32)line[x * step + wide]) << 24;
            } else if (kind == 4u) {
                out[x] = (((u32)line[x * step] * line[x * step + wide] + 127u) / 255u) * 0x010101u;
            } else {
                u32 r = line[x * step], g = line[x * step + wide], bl = line[x * step + 2u * wide];
                if (kind == 6u && xo_png_transparency) {
                    out[x] = (r << 16) | (g << 8) | bl | (255u - (u32)line[x * step + 3u * wide]) << 24;
                    continue;
                }
                if (kind == 6u) {
                    u32 alpha = line[x * step + 3u * wide];
                    r = (r * alpha + 127u) / 255u;
                    g = (g * alpha + 127u) / 255u;
                    bl = (bl * alpha + 127u) / 255u;
                }
                out[x] = (r << 16) | (g << 8) | bl;
            }
        }
    }
    *width = w;
    *height = h;
    return XO_PICTURE_OK;
}
