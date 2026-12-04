#include "picture.h"

/* JPEG pictures (ITU T.81), baseline only: 8 bits, Huffman coding, one
 * scan holding all the components. That is what cameras and most programs
 * write; "progressive" files are refused with XO_PICTURE_UNSUPPORTED.
 *
 * Untrusted data, as in kernel/png.c: every table index taken from the
 * file is bounded, the reader of bits gives zeros past the end of the file
 * and reports it, and pixels are only ever written inside the picture.
 *
 * The inverse transform is the classic integer one (Loeffler, Ligtenberg
 * and Moschytz, 13 bits of fraction), so results match the usual decoders
 * closely. Colour detail stored at half resolution is simply repeated.
 */
struct table {
    u8 count[17];
    u8 symbol[256];
    u32 present;
};

struct part {
    u32 across, down;                       /* Blocks of this component in one unit, 1 or 2 each way. */
    u32 quant, dc, ac;                      /* Which tables it uses. */
    int previous;                           /* Its last DC value. */
    u8 points[256];                         /* Its samples for the current unit, 16 x 16 at most. */
};

static struct {
    const u8 *in;
    u32 size, at;
    u32 hold, count, failed, marker;
    unsigned short quant[4][64];
    u32 quant_present[4];
    struct table code[2][4];                /* [0] DC, [1] AC. */
    struct part part[3];
    u32 parts, width, height, restart;
} j;

static const u8 zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21,
    28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61,
    54, 47, 55, 62, 63
};

static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }

/* Bits, high bit first. Inside a scan a byte FF is followed by 00; FF with
 * anything else is a marker and ends the data. */
static u32 bit(void) {
    if (!j.count) {
        u32 byte = 0;
        if (j.marker || j.at >= j.size) {
            j.failed = 1;                   /* Nothing left: zeros. */
        } else {
            byte = j.in[j.at++];
            if (byte == 0xffu) {
                u32 next = j.at < j.size ? j.in[j.at] : 0xd9u;
                if (next == 0u) {
                    j.at++;
                } else {
                    j.marker = next;
                    j.failed = 1;
                    byte = 0;
                }
            }
        }
        j.hold = byte;
        j.count = 8;
    }
    j.count--;
    return (j.hold >> j.count) & 1u;
}

static u32 symbol(const struct table *t) {
    u32 code = 0, first = 0, index = 0;
    for (u32 length = 1; length <= 16u; ++length) {
        code |= bit();
        u32 count = t->count[length];
        if (code - first < count) return t->symbol[(index + (code - first)) & 255u];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    j.failed = 1;
    return 0;
}

/* `size` bits as a signed number, the way JPEG stores differences. */
static int number(u32 size) {
    u32 value = 0;
    if (!size) return 0;
    for (u32 i = 0; i < size; ++i) value = (value << 1) | bit();
    return value < (1u << (size - 1u)) ? (int)value - (int)((1u << size) - 1u) : (int)value;
}

#define F_0_298 2446
#define F_0_390 3196
#define F_0_541 4433
#define F_0_765 6270
#define F_0_899 7373
#define F_1_175 9633
#define F_1_501 12299
#define F_1_847 15137
#define F_1_961 16069
#define F_2_053 16819
#define F_2_562 20995
#define F_3_072 25172

/* Eight values spaced `step` apart, transformed in place. */
static void pass(int *d, u32 step, int shift) {
    int z2 = d[2 * step], z3 = d[6 * step];
    int z1 = (z2 + z3) * F_0_541;
    int t2 = z1 - z3 * F_1_847, t3 = z1 + z2 * F_0_765;
    int t0 = (d[0] + d[4 * step]) * 8192, t1 = (d[0] - d[4 * step]) * 8192;
    int a = t0 + t3, b = t1 + t2, c = t1 - t2, e = t0 - t3;
    t0 = d[7 * step];
    t1 = d[5 * step];
    t2 = d[3 * step];
    t3 = d[step];
    z1 = t0 + t3;
    z2 = t1 + t2;
    z3 = t0 + t2;
    int z4 = t1 + t3, z5 = (z3 + z4) * F_1_175;
    t0 *= F_0_298;
    t1 *= F_2_053;
    t2 *= F_3_072;
    t3 *= F_1_501;
    z1 *= -F_0_899;
    z2 *= -F_2_562;
    z3 = z3 * -F_1_961 + z5;
    z4 = z4 * -F_0_390 + z5;
    t0 += z1 + z3;
    t1 += z2 + z4;
    t2 += z2 + z3;
    t3 += z1 + z4;
    int round = 1 << (shift - 1);
    d[0] = (a + t3 + round) >> shift;
    d[7 * step] = (a - t3 + round) >> shift;
    d[step] = (b + t2 + round) >> shift;
    d[6 * step] = (b - t2 + round) >> shift;
    d[2 * step] = (c + t1 + round) >> shift;
    d[5 * step] = (c - t1 + round) >> shift;
    d[3 * step] = (e + t0 + round) >> shift;
    d[4 * step] = (e - t0 + round) >> shift;
}

/* One block of a component into its `points`, at block (bx, by) of the unit. */
static void block(struct part *p, u32 bx, u32 by) {
    int value[64];
    for (u32 i = 0; i < 64u; ++i) value[i] = 0;
    const unsigned short *q = j.quant[p->quant];
    p->previous += number(symbol(&j.code[0][p->dc]) & 15u);
    value[0] = p->previous * (int)q[0];
    for (u32 k = 1; k < 64u; ++k) {
        u32 pair = symbol(&j.code[1][p->ac]), run = pair >> 4, size = pair & 15u;
        if (!size) {
            if (run != 15u) break;          /* End of the block. */
            k += 15u;
            continue;
        }
        k += run;
        if (k > 63u) {
            j.failed = 1;
            break;
        }
        value[zigzag[k]] = number(size) * (int)q[k];
    }
    for (u32 column = 0; column < 8u; ++column) pass(value + column, 8, 11);
    for (u32 row = 0; row < 8u; ++row) pass(value + row * 8u, 1, 18);
    u32 wide = p->across * 8u;
    for (u32 y = 0; y < 8u; ++y)
        for (u32 x = 0; x < 8u; ++x) {
            int v = value[y * 8u + x] + 128;
            p->points[(by * 8u + y) * wide + bx * 8u + x] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
}

static u32 clamp(int v) { return v < 0 ? 0u : v > 255 ? 255u : (u32)v; }

static u32 scan(u32 *pixels) {
    u32 most_across = 1, most_down = 1;
    for (u32 i = 0; i < j.parts; ++i) {
        if (j.part[i].across > most_across) most_across = j.part[i].across;
        if (j.part[i].down > most_down) most_down = j.part[i].down;
        j.part[i].previous = 0;
    }
    u32 unit_w = most_across * 8u, unit_h = most_down * 8u;
    u32 units_x = (j.width + unit_w - 1u) / unit_w, units_y = (j.height + unit_h - 1u) / unit_h;
    u32 until_restart = j.restart;
    j.hold = j.count = j.failed = j.marker = 0;
    for (u32 uy = 0; uy < units_y; ++uy) {
        for (u32 ux = 0; ux < units_x; ++ux) {
            if (j.restart && !until_restart) {
                /* A restart marker: the bits start afresh after it. */
                if (!j.marker && j.at + 1u < j.size && j.in[j.at] == 0xffu) j.marker = j.in[++j.at], j.at++;
                else if (j.marker) j.at++;
                if ((j.marker & 0xf8u) != 0xd0u) return XO_PICTURE_BAD_FILE;
                j.hold = j.count = j.marker = j.failed = 0;
                for (u32 i = 0; i < j.parts; ++i) j.part[i].previous = 0;
                until_restart = j.restart;
            }
            for (u32 i = 0; i < j.parts; ++i)
                for (u32 by = 0; by < j.part[i].down; ++by)
                    for (u32 bx = 0; bx < j.part[i].across; ++bx) block(&j.part[i], bx, by);
            if (j.failed && !j.marker) return XO_PICTURE_BAD_FILE;
            if (j.failed && (uy + 1u < units_y || ux + 1u < units_x) && (j.marker & 0xf8u) != 0xd0u)
                return XO_PICTURE_BAD_FILE;                         /* The data stopped early. */
            if (j.restart) until_restart--;
            for (u32 y = 0; y < unit_h; ++y) {
                u32 py = uy * unit_h + y;
                if (py >= j.height) break;
                for (u32 x = 0; x < unit_w; ++x) {
                    u32 px = ux * unit_w + x;
                    if (px >= j.width) break;
                    int value[3] = {0, 128, 128};
                    for (u32 i = 0; i < j.parts; ++i) {
                        const struct part *p = &j.part[i];
                        u32 sx = x * p->across / most_across, sy = y * p->down / most_down;
                        value[i] = p->points[sy * p->across * 8u + sx];
                    }
                    int cb = value[1] - 128, cr = value[2] - 128;
                    u32 r = clamp(value[0] + ((91881 * cr + 32768) >> 16));
                    u32 g = clamp(value[0] - ((22554 * cb + 46802 * cr + 32768) >> 16));
                    u32 b = clamp(value[0] + ((116130 * cb + 32768) >> 16));
                    pixels[py * j.width + px] = (r << 16) | (g << 8) | b;
                }
            }
        }
    }
    return XO_PICTURE_OK;
}

u32 xo_jpeg_is(const u8 *file, u32 bytes) {
    return file && bytes >= 4u && file[0] == 0xffu && file[1] == 0xd8u && file[2] == 0xffu;
}

u32 xo_jpeg_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u32 *width, u32 *height) {
    if (!file || !pixels || !width || !height) return XO_PICTURE_BAD_ARGUMENT;
    if (!xo_jpeg_is(file, bytes)) return XO_PICTURE_NOT_THIS;
    j.in = file;
    j.size = bytes;
    j.parts = j.width = j.height = j.restart = 0;
    for (u32 i = 0; i < 4u; ++i) j.quant_present[i] = j.code[0][i].present = j.code[1][i].present = 0;
    for (u32 at = 2; at + 4u <= bytes;) {
        if (file[at] != 0xffu) return XO_PICTURE_BAD_FILE;
        u32 marker = file[at + 1u];
        if (marker == 0xffu) {              /* Padding. */
            at++;
            continue;
        }
        u32 length = be16(file + at + 2u);
        if (length < 2u || length > bytes - at - 2u) return XO_PICTURE_BAD_FILE;
        const u8 *data = file + at + 4u;
        u32 left = length - 2u;
        if (marker == 0xdbu) {              /* Quantisation tables. */
            while (left >= 65u) {
                if (data[0] >> 4) return XO_PICTURE_UNSUPPORTED;    /* 16-bit tables. */
                u32 which = data[0] & 3u;
                for (u32 i = 0; i < 64u; ++i) j.quant[which][i] = data[1u + i];
                j.quant_present[which] = 1;
                data += 65;
                left -= 65u;
            }
        } else if (marker == 0xc4u) {       /* Huffman tables. */
            while (left >= 17u) {
                u32 kind = data[0] >> 4, which = data[0] & 15u, total = 0;
                if (kind > 1u || which > 3u) return XO_PICTURE_BAD_FILE;
                struct table *t = &j.code[kind][which];
                t->count[0] = 0;
                for (u32 i = 1; i <= 16u; ++i) total += t->count[i] = data[i];
                if (total > 256u || total > left - 17u) return XO_PICTURE_BAD_FILE;
                for (u32 i = 0; i < total; ++i) t->symbol[i] = data[17u + i];
                t->present = 1;
                data += 17u + total;
                left -= 17u + total;
            }
        } else if (marker == 0xc0u || marker == 0xc1u) {            /* The picture's shape. */
            if (left < 6u || data[0] != 8u) return XO_PICTURE_UNSUPPORTED;
            j.height = be16(data + 1);
            j.width = be16(data + 3);
            j.parts = data[5];
            if (j.parts != 1u && j.parts != 3u) return XO_PICTURE_UNSUPPORTED;
            if (left < 6u + j.parts * 3u) return XO_PICTURE_BAD_FILE;
            if (!j.width || !j.height) return XO_PICTURE_BAD_FILE;
            if (j.width > XO_PICTURE_MAX_SIDE || j.height > XO_PICTURE_MAX_SIDE || j.width > capacity / j.height)
                return XO_PICTURE_TOO_LARGE;
            for (u32 i = 0; i < j.parts; ++i) {
                j.part[i].across = data[7u + i * 3u] >> 4;
                j.part[i].down = data[7u + i * 3u] & 15u;
                j.part[i].quant = data[8u + i * 3u] & 3u;
                if (j.part[i].across < 1u || j.part[i].across > 2u || j.part[i].down < 1u || j.part[i].down > 2u)
                    return XO_PICTURE_UNSUPPORTED;
            }
        } else if (marker == 0xc2u || (marker >= 0xc3u && marker <= 0xcfu && marker != 0xc8u && marker != 0xccu)) {
            return XO_PICTURE_UNSUPPORTED;                          /* Progressive, lossless, arithmetic. */
        } else if (marker == 0xddu) {
            if (left < 2u) return XO_PICTURE_BAD_FILE;
            j.restart = be16(data);
        } else if (marker == 0xdau) {       /* The scan: everything must be known by now. */
            if (!j.parts || left < 1u + j.parts * 2u || data[0] != j.parts) return XO_PICTURE_UNSUPPORTED;
            for (u32 i = 0; i < j.parts; ++i) {
                struct part *p = &j.part[i];
                p->dc = data[2u + i * 2u] >> 4;
                p->ac = data[2u + i * 2u] & 15u;
                if (p->dc > 3u || p->ac > 3u || !j.code[0][p->dc].present || !j.code[1][p->ac].present
                    || !j.quant_present[p->quant])
                    return XO_PICTURE_BAD_FILE;
            }
            j.at = at + 2u + length;
            u32 code = scan(pixels);
            if (code) return code;
            *width = j.width;
            *height = j.height;
            return XO_PICTURE_OK;
        } else if (marker == 0xd9u) {
            break;
        }
        at += 2u + length;
    }
    return XO_PICTURE_BAD_FILE;                 /* No picture data found. */
}
