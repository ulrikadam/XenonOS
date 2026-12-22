/* PS1.XOA (GPL-2.0): the film decoder, the MDEC (ps1.h), since 18 December 2026 (the user's "continue le travail sur
 * l'émulateur PS1 (la vidéo etc)"). Written here from the chip's description (psx-spx, "Macroblock Decoder"): its own
 * code.
 *
 * Two ports. 0x1F801820 written: a command, then its parameters (usually given by transfer 0); read: the decoded words
 * (usually taken by transfer 1). 0x1F801824 read: the status; written: bit 31 starts the chip again (any command
 * dropped, status 80040000h), bits 30 and 29 let transfers 0 (in) and 1 (out) run.
 *
 * The commands (a word's bits 31-29; bits 28-25 of every one are shown by the status' bits 26-23): 1 decode: bits
 * 28-27 the depth (0 4 bits, 1 8 bits, 2 24 bits, 3 15 bits), 26 signed, 25 bit 15 of a 15-bit point, 15-0 how many
 * parameter words follow (the compressed macroblocks, two halfwords a word, the low one first); 2 the quantisation
 * tables (64 bytes for the luminance, then with bit 0 64 more for the colour, in the data's zigzag order); 3 the
 * scale table (64 signed halfwords with a 14-bit fraction, of which the chip uses the upper 13 bits); 0 and 4 to 7 do
 * nothing (their bits 15-0 shown as they are, no parameter). The status' bits 15-0: the parameter words still to
 * come, less one (FFFFh: none), 0 after a reset. Its bits 18-16: the block being decoded (4 Cr, 5 Cb, 0 to 3 Y1 to
 * Y4; in monochrome 4); but while decoded words wait to be taken, the block they are taken from ("the current output
 * block number": 0 to 3 Y1 to Y4, in monochrome 4).
 *
 * A block: FE00h before its first halfword is padding; the first holds the quantisation scale (bits 15-10) and the
 * DC value (9-0, signed), times the table's first byte; each next halfword skips a count of zero values (15-10) and
 * gives an AC value (9-0, signed), times the table's byte for its place and the scale, in eighths rounded (+4, then
 * down); FE00h ends the block (its count of zeros goes past the 64th value). Each value kept within -400h..3FFh and put
 * at its place by the zigzag (scale 0: values doubled, put in their own order). Then the inverse transform: twice, a
 * pass of sums of eight products by the scale table (its values / 8), rounded (below, idct: 3 more bits kept between
 * the two passes than the description's guess, which strays up to 1.4 from the true transform).
 *
 * A colour macroblock (24 or 15 bits): Cr, Cb (8 by 8 each, for the whole 16 by 16), then Y1 to Y4 (top left, top
 * right, bottom left, bottom right); R = Y + 1.402 Cr, G = Y - 0.3437 Cb - 0.7143 Cr, B = Y + 1.772 Cb, each kept
 * within -128..127, then 128 added unless the output is signed; 24 bits: R, G, B, a byte each, point after point;
 * 15 bits: each colour's upper 5 bits (red lowest), bit 15 as the command says. Transfer 1 takes its 16 rows of 16
 * points, top first; the processor reading the port takes its four 8 by 8 blocks one after the other, as the chip
 * gives them. A monochrome block (4 or 8 bits): one Y block, its values within 9 bits (signed), then within
 * -128..127 (+128 unless signed), 8 by 8 points (4 bits: a value's upper four), the first in the lowest bits.
 *
 * Integers only (the console's program has no floating point): the colour's factors in 14-bit fractions.
 *
 * Time: the chip decodes the moment its words come, as long as what it made has room (PS1_MDEC_OUT words); then it
 * waits, and so does its FIFO in, and transfer 0 with it (busy, its words left kept), until what was made is taken.
 * Transfer 1 takes what is made at once, and waits (busy) for what is not made yet: each goes on when the other, the
 * processor or a new command lets it (pump). A transfer's end raises its flag as dma.c does for the others. Its words:
 * the count register's, each count 1 to FFFFh and 0 meaning 10000h (the blocks' size and their number too). By
 * blocks, its address and count registers are where it is and what is left: written by the program while it is
 * under way, it goes on from what was written (ps1_mdec_dma_set). */
#include "ps1.h"

#define IN_MASK (PS1_MDEC_IN - 1u)
#define OUT_MASK (PS1_MDEC_OUT - 1u)
#define KINDS_MASK 255u

/* A macroblock's words, by depth: one 8 by 8 block of 4 or 8 bits; 16 by 16 points of 24 or 15 bits. */
static const u32 words_of[4] = {8u, 16u, 192u, 128u};

/* Where each value of a block goes (its place: across + 8 down), in the order the data gives them (the zigzag). */
static const u8 place_of[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

/* The colour's factors, in 14-bit fractions: 1.402, 0.3437, 0.7143, 1.772. */
#define CR_R 22970
#define CB_G 5631
#define CR_G 11703
#define CB_B 29032

static s32 signed10(u32 h) { return (s32)((h & 0x3ffu) ^ 0x200u) - 0x200; }
static s32 within(s32 v, s32 low, s32 high) { return v < low ? low : v > high ? high : v; }

/* A transfer's words, as its count register asks (psx-spx, the transfers: "BC/BS/BA can be in range 0001h..FFFFh (or
 * 0=10000h)"): by blocks (`pace` 1), their size times their number, kept within 32 bits (10000h times 10000h is one
 * more); else its count. */
static u32 words_asked(u32 bcr, u32 pace) {
    u32 size = bcr & 0xffffu, blocks = bcr >> 16;
    if (!size) size = 0x10000u;
    if (pace != 1u) return size;
    if (!blocks) blocks = 0x10000u;
    return size == 0x10000u && blocks == 0x10000u ? 0xffffffffu : size * blocks;
}

/* The scale table the games give (the description's "standard" one: 2 c(z) cos((2x + 1) z pi / 16), 14 bits of
 * fraction, rounded down; row z, column x). */
static const u16 standard[64] = {
    0x5a82, 0x5a82, 0x5a82, 0x5a82, 0x5a82, 0x5a82, 0x5a82, 0x5a82,
    0x7d8a, 0x6a6d, 0x471c, 0x18f8, 0xe707, 0xb8e3, 0x9592, 0x8275,
    0x7641, 0x30fb, 0xcf04, 0x89be, 0x89be, 0xcf04, 0x30fb, 0x7641,
    0x6a6d, 0xe707, 0x8275, 0xb8e3, 0x471c, 0x7d8a, 0x18f8, 0x9592,
    0x5a82, 0xa57d, 0xa57d, 0x5a82, 0x5a82, 0xa57d, 0xa57d, 0x5a82,
    0x471c, 0x8275, 0x18f8, 0x6a6d, 0x9592, 0xe707, 0x7d8a, 0xb8e3,
    0x30fb, 0x89be, 0x7641, 0xcf04, 0xcf04, 0x7641, 0x89be, 0x30fb,
    0x18f8, 0xb8e3, 0x6a6d, 0x8275, 0x7d8a, 0x9592, 0x471c, 0xe707};

static u32 is_standard(const s16 *scale) {
    for (u32 i = 0; i < 64u; ++i) if (scale[i] != (s16)((s32)(s16)standard[i] >> 3)) return 0;
    return 1;
}

/* With that table (its values / 8 kept: 2896; 4017, 3405, 2275, 799; 3784, 1567; each negative one the complement of
 * a positive, ~c = -c - 1), the eight sums sum[x] = in[0] t[0][x] + ... + in[7] t[7][x] of one pass, exactly, with 22
 * products instead of 64: an even row z gives the same t at x and 7 - x, an odd one its complement, so sum[7 - x] =
 * E[x] - O[x] - (in[1] + in[3] + in[5] + in[7]) where sum[x] = E[x] + O[x]; and within the even rows again, between x
 * and 3 - x. */
static void fast8(const s32 *in, s32 *sum) {
    const s32 a0 = 2896 * (in[0] + in[4]), a1 = 2896 * (in[0] - in[4]) - in[4];
    const s32 b0 = 3784 * in[2] + 1567 * in[6], b1 = 1567 * in[2] - 3784 * in[6] - in[6];
    const s32 even26 = in[2] + in[6], odd = in[1] + in[3] + in[5] + in[7];
    const s32 e0 = a0 + b0, e1 = a1 + b1, e2 = a1 - b1 - even26, e3 = a0 - b0 - even26;
    const s32 o0 = 4017 * in[1] + 3405 * in[3] + 2275 * in[5] + 799 * in[7];
    const s32 o1 = 3405 * in[1] - 799 * in[3] - 4017 * in[5] - 2275 * in[7] - (in[3] + in[5] + in[7]);
    const s32 o2 = 2275 * in[1] - 4017 * in[3] + 799 * in[5] + 3405 * in[7] - in[3];
    const s32 o3 = 799 * in[1] - 2275 * in[3] + 3405 * in[5] - 4017 * in[7] - (in[3] + in[7]);
    sum[0] = e0 + o0;
    sum[1] = e1 + o1;
    sum[2] = e2 + o2;
    sum[3] = e3 + o3;
    sum[4] = e3 - o3 - odd;
    sum[5] = e2 - o2 - odd;
    sum[6] = e1 - o1 - odd;
    sum[7] = e0 - o0 - odd;
}

/* The inverse transform, as the chip's description gives it: out[x + 8 y] = the sum over z of in[y + 8 z] times
 * scale[x + 8 z] (the scale: the table's values / 8, 13 bits of fraction), rounded as (sum + 0FFFh) >> 13; twice, the
 * second pass from the first's results. The description calls its rounding a guess ("or so?"): rounded to whole
 * numbers between the passes, it strays up to 1.4 from the true transform on a film's blocks (essais/essai_mdec.py);
 * here the first pass keeps 3 more bits ((sum + 1FFh) >> 10) and the second takes them off ((sum + 7FFFh) >> 16):
 * 0.75 at most. `coef` holds the values at v + 8 u (v the frequency across, u down); `rows`, for each column v, a bit
 * for each row u with a value. Each sum is made eight at a time (for x = 0 to 7: a value times a row of the table),
 * only from the values that are not 0, and only for the columns up to the last with one (those past it give 0 in both
 * passes): the same sums, fewer products. With the standard table (`fast`), a column of three values or more, and
 * the second pass when more than three columns have values, are summed by fast8: the very same sums again. Sums stay
 * within 31 bits: 8 x 1024 x 4096 (2^25), then 8 x 32768 x 4096 (2^30). */
static void idct(const s16 *scale, u32 fast, const s16 *coef, const u8 *rows, s32 *out) {
    s32 mid[64];                                        /* mid[x + 8 v]: column v's first pass, x down. */
    u32 last = 8;
    for (u32 v = 0; v < 8u; ++v) if (rows[v]) last = v;
    if (last == 8u) {
        for (u32 i = 0; i < 64u; ++i) out[i] = 0;
        return;
    }
    for (u32 v = 0; v <= last; ++v) {
        s32 acc[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        u32 r = rows[v], many = r & (r - 1u);
        if (fast && (many & (many - 1u))) {             /* Three values or more. */
            s32 col[8];
            for (u32 u = 0; u < 8u; ++u) col[u] = coef[v + 8u * u];
            fast8(col, acc);
        } else {
            for (u32 u = 0; r; ++u, r >>= 1) {
                if (r & 1u) {
                    const s32 c = coef[v + 8u * u];
                    const s16 *s = scale + 8u * u;
                    for (u32 x = 0; x < 8u; ++x) acc[x] += c * s[x];
                }
            }
        }
        for (u32 x = 0; x < 8u; ++x) mid[x + 8u * v] = (acc[x] + 0x1ff) >> 10;
    }
    if (fast && last >= 3u) {
        for (u32 y = 0; y < 8u; ++y) {
            s32 row[8], sum[8];
            for (u32 v = 0; v < 8u; ++v) row[v] = v <= last ? mid[y + 8u * v] : 0;
            fast8(row, sum);
            for (u32 x = 0; x < 8u; ++x) out[x + 8u * y] = (sum[x] + 0x7fff) >> 16;
        }
        return;
    }
    for (u32 y = 0; y < 8u; ++y) {
        s32 acc[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        for (u32 v = 0; v <= last; ++v) {
            const s32 a = mid[y + 8u * v];
            const s16 *s = scale + 8u * v;
            for (u32 x = 0; x < 8u; ++x) acc[x] += a * s[x];
        }
        for (u32 x = 0; x < 8u; ++x) out[x + 8u * y] = (acc[x] + 0x7fff) >> 16;
    }
}

void ps1_mdec_idct(const struct ps1 *p, const s32 *in, s32 *out) {
    s16 coef[64];
    u8 rows[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    for (u32 i = 0; i < 64u; ++i) {
        coef[i] = (s16)within(in[i], -0x400, 0x3ff);
        if (coef[i]) rows[i & 7u] |= (u8)(1u << (i >> 3));
    }
    idct(p->mdec.scale, p->mdec.fast, coef, rows, out);
}

/* The block's values put back to 0 (only where there are some). */
static void clear_block(struct ps1_mdec *m) {
    for (u32 v = 0; v < 8u; ++v) {
        for (u32 u = 0; m->rows[v] && u < 8u; ++u) m->coef[v + 8u * u] = 0;
        m->rows[v] = 0;
    }
}

/* The decoder ready for a macroblock's first block, and its block's values cleared. */
static void decoder_start(struct ps1_mdec *m) {
    clear_block(m);
    m->block = 4;
    m->k = m->q_scale = m->inside = 0;
}

void ps1_mdec_reset(struct ps1 *p) {
    u8 *bytes = (u8 *)&p->mdec;
    for (u32 i = 0; i < sizeof(p->mdec); ++i) bytes[i] = 0;
    p->mdec.block = 4;
}

/* A byte of a point: v + 128 kept within 0..255 without a test (below 0: its sign clears it; above 255: the sign of
 * 255 - t sets all its bits), then as given: 128 more than -128..127, or (with `flip` 80h, signed) the same less 128,
 * in its byte. */
static u32 byte_of(s32 v, u32 flip) {
    s32 t = v + 128;
    t &= ~(t >> 31);
    t |= (255 - t) >> 31;
    return ((u32)t & 0xffu) ^ flip;
}

/* A macroblock made: its words counted as waiting, its depth kept for the one that takes them. */
static void made(struct ps1_mdec *m, u32 depth) {
    m->out_count += words_of[depth];
    m->kinds[(m->kind_head + m->kind_count) & KINDS_MASK] = (u8)depth;
    m->kind_count++;
}

/* A monochrome block's points, as its words (one block a macroblock). */
static void mono(struct ps1_mdec *m, const s32 *points, u32 depth) {
    u32 base = m->out_head + m->out_count, flip = (m->command & 0x04000000u) ? 0x80u : 0u, bytes[64];
    for (u32 i = 0; i < 64u; ++i) {
        s32 y = (s32)(((u32)points[i] & 0x1ffu) ^ 0x100u) - 0x100;      /* Within 9 bits, signed; then 8. */
        bytes[i] = byte_of(y, flip);
    }
    for (u32 w = 0; w < words_of[depth]; ++w) {
        u32 word = 0;
        if (depth) for (u32 b = 0; b < 4u; ++b) word |= bytes[w * 4u + b] << (b * 8u);
        else for (u32 b = 0; b < 8u; ++b) word |= (bytes[w * 8u + b] >> 4) << (b * 4u);
        m->out[(base + w) & OUT_MASK] = word;
    }
    made(m, depth);
}

/* Cr and Cb decoded: what each of their 64 points adds to red, green and blue (each for 2 by 2 points). */
static void chroma(struct ps1_mdec *m, const s32 *cb) {
    for (u32 i = 0; i < 64u; ++i) {
        s32 r = m->cr[i], b = cb[i];
        m->add_r[i] = (s16)((CR_R * r + 8192) >> 14);
        m->add_g[i] = (s16)((-CB_G * b - CR_G * r + 8192) >> 14);
        m->add_b[i] = (s16)((CB_B * b + 8192) >> 14);
    }
}

/* A Y block's 8 by 8 points in colour, written in its quarter q of the macroblock being made (0 top left, 1 top
 * right, 2 bottom left, 3 bottom right), in the order transfer 1 gives them: rows of 16 points. */
static void quarter(struct ps1_mdec *m, const s32 *points, u32 q, u32 depth) {
    u32 base = m->out_head + m->out_count, xx = (q & 1u) * 8u, yy = (q >> 1) * 8u;
    u32 top = (m->command & 0x02000000u) ? 0x8000u : 0u, flip = (m->command & 0x04000000u) ? 0x80u : 0u;
    for (u32 y = 0; y < 8u; ++y) {
        u32 r[8], g[8], b[8];
        const u32 row = ((y + yy) >> 1) * 8u + (xx >> 1);
        for (u32 x = 0; x < 8u; ++x) {
            s32 l = points[x + 8u * y];
            u32 c = row + (x >> 1);
            r[x] = byte_of(l + m->add_r[c], flip);
            g[x] = byte_of(l + m->add_g[c], flip);
            b[x] = byte_of(l + m->add_b[c], flip);
        }
        if (depth == 2u) {                              /* 24 bits: 8 points are 24 bytes, 6 words. */
            u32 at = base + (y + yy) * 12u + (xx ? 6u : 0u), bytes[24];
            for (u32 x = 0; x < 8u; ++x) {
                bytes[x * 3u] = r[x];
                bytes[x * 3u + 1u] = g[x];
                bytes[x * 3u + 2u] = b[x];
            }
            for (u32 j = 0; j < 6u; ++j)
                m->out[(at + j) & OUT_MASK] = bytes[j * 4u] | bytes[j * 4u + 1u] << 8 | bytes[j * 4u + 2u] << 16
                                            | bytes[j * 4u + 3u] << 24;
        } else {                                        /* 15 bits: 8 points are 4 words. */
            u32 at = base + (y + yy) * 8u + (xx ? 4u : 0u);
            for (u32 j = 0; j < 4u; ++j) {
                u32 lo = (r[2u * j] >> 3) | (g[2u * j] >> 3) << 5 | (b[2u * j] >> 3) << 10 | top;
                u32 hi = (r[2u * j + 1u] >> 3) | (g[2u * j + 1u] >> 3) << 5 | (b[2u * j + 1u] >> 3) << 10 | top;
                m->out[(at + j) & OUT_MASK] = lo | hi << 16;
            }
        }
    }
}

/* A block's values all come: transformed, then kept (Cr), mixed (Cb), or made into points (Y). */
static void block_done(struct ps1_mdec *m) {
    s32 points[64];
    u32 depth = (m->command >> 27) & 3u;
    idct(m->scale, m->fast, m->coef, m->rows, points);
    clear_block(m);
    m->inside = 0;
    m->blocks++;
    if (depth < 2u) {
        mono(m, points, depth);
        return;
    }
    if (m->block == 4u) {
        for (u32 i = 0; i < 64u; ++i) m->cr[i] = (s16)points[i];       /* Within 16 bits (above). */
        m->block = 5;
    } else if (m->block == 5u) {
        chroma(m, points);
        m->block = 0;
    } else {
        quarter(m, points, m->block, depth);
        if (m->block == 3u) {
            made(m, depth);
            m->block = 4;
        } else {
            m->block++;
        }
    }
}

/* A halfword of a decode command's parameters. */
static void halfword(struct ps1_mdec *m, u32 h) {
    const u8 *table = ((m->command >> 27) & 2u) && m->block >= 4u ? m->quant + 64 : m->quant;
    u32 place;
    s32 v;
    if (!m->inside) {
        if (h == 0xfe00u) return;                       /* Padding before a block. */
        m->inside = 1;
        m->k = 0;
        m->q_scale = h >> 10;
        v = m->q_scale ? signed10(h) * (s32)table[0] : signed10(h) * 2;
        place = 0;
    } else {
        m->k += (h >> 10) + 1u;
        if (m->k > 63u) {                               /* Past the 64th value: the block is whole (FE00h does it). */
            block_done(m);
            return;
        }
        if (m->q_scale) {
            v = (signed10(h) * (s32)table[m->k] * (s32)m->q_scale + 4) >> 3;
            place = place_of[m->k];
        } else {
            v = signed10(h) * 2;
            place = m->k;
        }
    }
    v = within(v, -0x400, 0x3ff);
    m->coef[place] = (s16)v;
    if (v) m->rows[place & 7u] |= (u8)(1u << (place >> 3));
}

static void command(struct ps1_mdec *m, u32 word) {
    m->command = word;
    switch (word >> 29) {
    case 1:
        m->remaining = word & 0xffffu;
        m->count = (m->remaining - 1u) & 0xffffu;
        decoder_start(m);
        break;
    case 2:
        m->remaining = (word & 1u) ? 32u : 16u;
        m->count = m->remaining - 1u;
        m->table_at = 0;
        break;
    case 3:
        m->remaining = 32u;
        m->count = 31u;
        m->table_at = 0;
        m->fast = 0;                                    /* (until the whole table is known: below) */
        break;
    default:                                            /* Nothing done, no parameter. */
        m->remaining = 0;
        m->count = word & 0xffffu;
        break;
    }
}

/* A word taken by the decoder when it can: a command, a table's, or a macroblock's while what is made has room for one
 * more (a word ends one block at most, so one macroblock at most). 0: it waits, the word not taken. */
static u32 accept(struct ps1_mdec *m, u32 word) {
    u32 kind = m->command >> 29;
    if (!m->remaining) {
        command(m, word);
        return 1;
    }
    if (kind == 1u) {
        if (m->out_count + words_of[(m->command >> 27) & 3u] > PS1_MDEC_OUT) return 0;
        halfword(m, word & 0xffffu);
        halfword(m, word >> 16);
    } else if (kind == 2u) {
        for (u32 b = 0; b < 4u; ++b) if (m->table_at < 128u) m->quant[m->table_at++] = (u8)(word >> (b * 8u));
    } else {                                            /* 3: the chip keeps the upper 13 bits of each value. */
        for (u32 h = 0; h < 2u; ++h)
            if (m->table_at < 64u) m->scale[m->table_at++] = (s16)((s32)(s16)(u16)(word >> (h * 16u)) >> 3);
        if (m->remaining == 1u) m->fast = is_standard(m->scale);        /* Its last word. */
    }
    m->remaining--;
    m->count = (m->count - 1u) & 0xffffu;
    return 1;
}

/* The words that came, taken as far as the decoder can. */
static void work(struct ps1_mdec *m) {
    while (m->in_count && accept(m, m->in[m->in_head])) {
        m->in_head = (m->in_head + 1u) & IN_MASK;
        m->in_count--;
    }
}

/* Where the processor's i-th word of a colour macroblock is among the rows of points: the chip gives the four 8 by 8
 * blocks one after the other (`each` words a row of a block: 6 for 24 bits, 4 for 15). */
static u32 by_blocks(u32 depth, u32 i) {
    u32 each = depth == 2u ? 6u : 4u, b = i / (8u * each), r = (i % (8u * each)) / each, j = i % each;
    return ((b >> 1) * 8u + r) * 2u * each + (b & 1u) * each + j;
}

/* `n` more words taken from the first macroblock made (at most what is left of it): once all are, it goes. */
static void taken(struct ps1_mdec *m, u32 n) {
    u32 size = words_of[m->kinds[m->kind_head]];
    m->taken += n;
    if (m->taken >= size) {
        m->out_head = (m->out_head + size) & OUT_MASK;
        m->out_count -= size;
        m->taken = 0;
        m->kind_head = (m->kind_head + 1u) & KINDS_MASK;
        m->kind_count--;
    }
}

/* The processor's next decoded word (a colour macroblock by its 8 by 8 blocks); 0 when there is none. */
static u32 take(struct ps1_mdec *m) {
    u32 depth, word;
    if (m->out_count == m->taken) return 0;
    depth = m->kinds[m->kind_head];
    word = m->out[(m->out_head + (depth < 2u ? m->taken : by_blocks(depth, m->taken))) & OUT_MASK];
    taken(m, 1);
    return word;
}

static u32 give(struct ps1_mdec *m, u32 word) {
    if (m->in_count >= PS1_MDEC_IN) return 0;           /* Full: the word is lost (the processor should wait). */
    m->in[(m->in_head + m->in_count) & IN_MASK] = word;
    m->in_count++;
    return 1;
}

/* Transfers 0 and 1 moved as far as the decoder lets them, each in turn, until neither can; then those whose words
 * are all moved end (dma.c). At most the main memory's words each way at a time, whatever the counts asked. A word in
 * goes straight to the decoder when none waits before it; out, what is left of the first macroblock made at once. */
static void pump_now(struct ps1 *p) {
    struct ps1_mdec *m = &p->mdec;
    u32 budget = PS1_RAM_BYTES / 4u;
    for (;;) {
        u32 moved = 0;
        work(m);
        if (m->dma_on[1] && (m->control & 0x20000000u) && (p->dma.dpcr & 0x80u)) {
            u32 step = (p->dma.channel[1].chcr & 2u) ? 0xfffffffcu : 4u;
            while (m->dma_left[1] && m->out_count != m->taken && budget) {
                u32 n = words_of[m->kinds[m->kind_head]] - m->taken, from = m->out_head + m->taken, at = m->dma_at[1];
                if (n > m->dma_left[1]) n = m->dma_left[1];
                if (n > budget) n = budget;
                for (u32 i = 0; i < n; ++i) {
                    put32(p->ram + at, m->out[(from + i) & OUT_MASK]);
                    PS1_WROTE(p, at);
                    at = (at + step) & 0x1ffffcu;
                }
                m->dma_at[1] = at;
                m->dma_left[1] -= n;
                budget -= n;
                taken(m, n);
                moved = 1;
            }
        }
        if (m->dma_on[0] && (m->control & 0x40000000u) && (p->dma.dpcr & 0x8u)) {
            u32 step = (p->dma.channel[0].chcr & 2u) ? 0xfffffffcu : 4u;
            while (m->dma_left[0] && budget) {
                u32 at = m->dma_at[0], word = le32(p->ram + at);
                if ((m->in_count || !accept(m, word)) && !give(m, word)) break;    /* The FIFO full: it waits. */
                m->dma_at[0] = (at + step) & 0x1ffffcu;
                m->dma_left[0]--;
                budget--;
                moved = 1;
            }
        }
        if (!moved) break;
    }
    for (u32 n = 0; n < 2u; ++n) {
        u32 size = p->dma.channel[n].bcr & 0xffffu, left = m->dma_left[n];
        if (!m->dma_on[n]) continue;
        if (((p->dma.channel[n].chcr >> 9) & 3u) == 1u) {        /* By blocks: where it is, the blocks left (one */
            p->dma.channel[n].madr = m->dma_at[n];               /* begun counted whole; 10000h of them shown as 0). */
            p->dma.channel[n].bcr = size | (left ? 1u + (left - 1u) / (size ? size : 0x10000u) : 0u) << 16;
        }
        if (!left) {
            m->dma_on[n] = 0;
            ps1_dma_end(p, n);
        }
    }
}

static void pump(struct ps1 *p) { PS1_TIMED(PS1_SPENT_MDEC, pump_now(p)); }

void ps1_mdec_dma(struct ps1 *p, u32 n) {
    struct ps1_mdec *m = &p->mdec;
    if (n > 1u) return;
    if (!m->dma_on[n]) {
        m->dma_on[n] = 1;
        m->dma_left[n] = words_asked(p->dma.channel[n].bcr, (p->dma.channel[n].chcr >> 9) & 3u);
        m->dma_at[n] = p->dma.channel[n].madr & 0x1ffffcu;
        if (!n) {
            m->in_from = m->dma_at[0];
            m->in_words = m->dma_left[0];
        }
    }
    pump(p);
}

/* Transfer n's address (`reg` 0) or count (`reg` 4) written by the program while it is under way by blocks: those
 * registers are where it is and what is left (psx-spx: the chip updates them as it goes, and goes on from them), so
 * it goes on from what was written (only that register: the words of a block begun stay counted). All at once (pace
 * 0), the chip neither updates nor reads them again: nothing changes. */
void ps1_mdec_dma_set(struct ps1 *p, u32 n, u32 reg) {
    struct ps1_mdec *m = &p->mdec;
    if (n > 1u || !m->dma_on[n] || ((p->dma.channel[n].chcr >> 9) & 3u) != 1u) return;
    if (reg == 0u) {
        m->dma_at[n] = p->dma.channel[n].madr & 0x1ffffcu;
        if (!n) m->in_from = m->dma_at[0];
    } else if (reg == 4u) {
        m->dma_left[n] = words_asked(p->dma.channel[n].bcr, 1u);
        if (!n) m->in_words = m->dma_left[0];
    }
}

u32 ps1_mdec_read(struct ps1 *p) {
    u32 word = take(&p->mdec);
    pump(p);
    return word;
}

void ps1_mdec_write(struct ps1 *p, u32 word) {
    give(&p->mdec, word);
    pump(p);
}

void ps1_mdec_control(struct ps1 *p, u32 value) {
    struct ps1_mdec *m = &p->mdec;
    if (value & 0x80000000u) {                          /* Started again: the command and its words dropped. */
        m->command = m->remaining = m->count = 0;
        m->in_head = m->in_count = 0;
        m->out_head = m->out_count = m->taken = 0;
        m->kind_head = m->kind_count = 0;
        decoder_start(m);
    }
    m->control = value & 0x60000000u;
    pump(p);
}

u32 ps1_mdec_status(const struct ps1 *p) {
    const struct ps1_mdec *m = &p->mdec;
    u32 waiting = m->out_count - m->taken, block = m->block, s;
    if (waiting) {                      /* Words to take: the block they come from (Y1 to Y4: 0 to 3; monochrome 4). */
        u32 depth = m->kinds[m->kind_head & KINDS_MASK];
        block = depth < 2u ? 4u : m->taken / (depth == 2u ? 48u : 32u);
    }
    s = ((m->command >> 25) & 15u) << 23 | (block & 7u) << 16 | (m->count & 0xffffu);
    if (!waiting) s |= 0x80000000u;                                                     /* Nothing to take. */
    if (m->in_count >= PS1_MDEC_IN || (m->remaining && m->in_count >= m->remaining)) s |= 0x40000000u;
    if (m->remaining) s |= 0x20000000u;                                                 /* Busy. */
    if ((m->control & 0x40000000u) && m->remaining > m->in_count && m->in_count < PS1_MDEC_IN) s |= 0x10000000u;
    if ((m->control & 0x20000000u) && waiting) s |= 0x08000000u;
    return s;
}
