/* GC.XOA (GPL-2.0): the video interface: its timing and fields, its display interrupts, the picture (XFB) in colours.
 *
 * Time is counted in half-lines over a whole frame: the first field (field 0) is half-lines [0, odd), the second
 * [odd, odd + even). A half-line lasts HLW clocks of 13.5 MHz (36 processor cycles each; 18 when VICLK says
 * 54 MHz); odd and even come from VTR, VTO and VTE. Entering a half-line, each enabled display interrupt DIn whose
 * line (VCT) and half (HCT past HLW: the second half) match raises its INT bit; entering half-line 0 or `odd`
 * begins a field: fields++ (one host picture), the pads polled (gc_si_field). The VI keeps time and counts fields
 * even when it is off (DCR.ENB = 0), so gc_run_frame always comes back.
 *
 * The picture: the XFB in YUV 4:2:2 (Y0 U Y1 V for two points), each field's first line from TFBL and BFBL, its
 * lines STD x 32 bytes apart, WPL x 16 points read per line, XOF points left out; the colours by BT.601 in exact
 * integers (Y from 16 to 235). */
#include "gc.h"

#define REG(offset) ((offset) >> 1)
#define DI_INT 0x8000u                  /* a DIn's high half: its interrupt status */
#define DI_ENB 0x1000u                  /* and its enable */
#define NONE 0xFFFFFFFFu

static u32 half_width(const struct gc_vi *v) {       /* HLW, in 13.5 MHz clocks; 0 means NTSC's 429 */
    u32 w = v->reg[REG(0x06)] & 0x1FFu;
    return w ? w : 429u;
}

static u32 clock_cycles(const struct gc_vi *v) { return (v->reg[REG(0x6C)] & 1u) ? 18u : 36u; }

static u32 total(const struct gc_vi *v) { return v->half_lines_odd + v->half_lines_even; }

static u32 bounded(u32 n) { return n < 2u ? 2u : n > 2000u ? 2000u : n; }

static void timing(struct gc_vi *v) {
    u32 equ = v->reg[REG(0x00)] & 0xFu, acv = (v->reg[REG(0x00)] >> 4) & 0x3FFu;
    v->half_line_cycles = half_width(v) * clock_cycles(v);
    if (!acv) {
        v->half_lines_odd = v->half_lines_even = 525u;
        return;
    }
    v->half_lines_odd = bounded(3u * equ + (v->reg[REG(0x0E)] & 0x3FFu) + 2u * acv + (v->reg[REG(0x0C)] & 0x3FFu));
    v->half_lines_even = bounded(3u * equ + (v->reg[REG(0x12)] & 0x3FFu) + 2u * acv + (v->reg[REG(0x10)] & 0x3FFu));
}

static void vi_line(struct gc *g) {
    u32 on = 0;
    for (u32 n = 0; n < 4u; ++n) {
        u32 high = g->vi.reg[REG(0x30) + 2u * n];
        if ((high & DI_INT) && (high & DI_ENB)) on = 1;
    }
    gc_pi_set(g, GC_INT_VI, on);
}

/* The half-line where display interrupt n fires, or NONE (off, or on no line of this frame). */
static u32 target(const struct gc_vi *v, u32 n) {
    u32 high = v->reg[REG(0x30) + 2u * n], vct = high & 0x3FFu, hct = v->reg[REG(0x32) + 2u * n] & 0x3FFu, h;
    if (!(high & DI_ENB) || !vct) return NONE;
    h = 2u * (vct - 1u) + (hct > half_width(v) ? 1u : 0u);
    return h < total(v) ? h : NONE;
}

static void new_half_line(struct gc *g) {
    struct gc_vi *v = &g->vi;
    u32 h = v->half_line + 1u, raised = 0;
    if (h >= total(v)) h = 0;
    v->half_line = h;
    for (u32 n = 0; n < 4u; ++n) {
        u16 *high = &v->reg[REG(0x30) + 2u * n];
        if (!(*high & DI_INT) && target(v, n) == h) {
            *high = (u16)(*high | DI_INT);
            raised = 1;
        }
    }
    if (raised) vi_line(g);
    if (h == 0u || h == v->half_lines_odd) {
        v->field = h ? 1u : 0u;
        v->fields++;
        gc_si_field(g);
    }
}

/* The colour levels' table: an index i stands for the level i - 512 (see gc_vi_row), kept within 0 to 255. */
static void levels(struct gc_vi *v) {
    for (u32 i = 0; i < GC_VI_CLAMP; ++i) v->clamp[i] = (u8)(i < 512u ? 0u : i > 767u ? 255u : i - 512u);
}

void gc_vi_reset(struct gc *g) {
    __builtin_memset(&g->vi, 0, sizeof(g->vi));
    timing(&g->vi);
    levels(&g->vi);
    vi_line(g);
}

void gc_vi_advance(struct gc *g, u32 cycles) {
    struct gc_vi *v = &g->vi;
    while (cycles) {
        u32 room = v->units < v->half_line_cycles ? v->half_line_cycles - v->units : 0u;
        if (cycles < room) {
            v->units += cycles;
            return;
        }
        cycles -= room;
        v->units = 0;
        new_half_line(g);
    }
}

/* Cycles until half-line h is entered (at least one half-line ahead: h itself is entered again next frame). */
static u32 cycles_to(const struct gc_vi *v, u32 h) {
    u32 t = total(v), now = v->half_line, room, d;
    room = v->units < v->half_line_cycles ? v->half_line_cycles - v->units : 1u;
    if (now >= t) d = h + 1u;                           /* (the timing changed under it: 0 comes next) */
    else d = h > now ? h - now : t - now + h;
    return (d - 1u) * v->half_line_cycles + room;
}

u32 gc_vi_next(const struct gc *g) {
    const struct gc_vi *v = &g->vi;
    u32 best = cycles_to(v, 0), n;
    n = cycles_to(v, v->half_lines_odd);
    if (n < best) best = n;
    for (u32 k = 0; k < 4u; ++k) {
        u32 h = target(v, k);
        if (h == NONE || (v->reg[REG(0x30) + 2u * k] & DI_INT)) continue;
        n = cycles_to(v, h);
        if (n < best) best = n;
    }
    return best;
}

u32 gc_vi_field_cycles(const struct gc *g) {
    const struct gc_vi *v = &g->vi;
    return v->half_line_cycles * (v->field ? v->half_lines_even : v->half_lines_odd);
}

u32 gc_vi_read16(struct gc *g, u32 offset) {
    const struct gc_vi *v = &g->vi;
    offset &= 0x7Eu;
    switch (offset) {
    case 0x2C: return (1u + v->half_line / 2u) & 0xFFFFu;                  /* DPV: the line now */
    case 0x2E: {                                                            /* DPH: 13.5 MHz clocks into it */
        u32 into = (v->half_line & 1u) * v->half_line_cycles + v->units;
        return (1u + into / clock_cycles(v)) & 0xFFFFu;
    }
    case 0x6E: return 0;                                                    /* DTV: no component cable */
    default: return v->reg[offset >> 1];
    }
}

void gc_vi_write16(struct gc *g, u32 offset, u32 value) {
    struct gc_vi *v = &g->vi;
    offset &= 0x7Eu;
    value &= 0xFFFFu;
    switch (offset) {
    case 0x30: case 0x34: case 0x38: case 0x3C:        /* a DIn's high half: INT cleared by a 0, kept by a 1 */
        v->reg[offset >> 1] = (u16)((value & ~DI_INT) | ((value & DI_INT) ? (v->reg[offset >> 1] & DI_INT) : 0u));
        vi_line(g);
        gc_soon(g);
        break;
    case 0x32: case 0x36: case 0x3A: case 0x3E:
        v->reg[offset >> 1] = (u16)value;
        gc_soon(g);
        break;
    case 0x00: case 0x04: case 0x06: case 0x0C: case 0x0E: case 0x10: case 0x12: case 0x6C:
        v->reg[offset >> 1] = (u16)value;              /* VTR, HTR0, VTO, VTE, VICLK: the timing again */
        timing(v);
        gc_soon(g);
        break;
    default:
        v->reg[offset >> 1] = (u16)value;
        break;
    }
}

/* ---- the picture ---- */

static u32 frame_buffer(u32 value) {                   /* TFBL, BFBL: bit 28 POFF (the address in 32-byte units) */
    return (value & 0x10000000u) ? (value & 0xFFFFFFu) << 5 : value & 0xFFFFFFu;
}

static u32 inside(u32 base, u32 lines, u32 stride, u32 bytes) {           /* a field's lines wholly in MEM1 */
    u64 end = (u64)base + (u64)(lines - 1u) * stride + bytes;
    return end <= GC_MEM1_BYTES;
}

u32 gc_vi_picture(const struct gc *g, struct gc_picture *p) {
    const struct gc_vi *v = &g->vi;
    u32 dcr = v->reg[REG(0x02)], acv = (v->reg[REG(0x00)] >> 4) & 0x3FFu, conf = v->reg[REG(0x48)];
    u32 wpl = (conf >> 8) & 0x7Fu, top = ((u32)v->reg[REG(0x1C)] << 16) | v->reg[REG(0x1E)];
    u32 bottom = ((u32)v->reg[REG(0x24)] << 16) | v->reg[REG(0x26)], line_bytes;
    __builtin_memset(p, 0, sizeof(*p));
    if (!(dcr & 1u) || !wpl || !acv) return 0;
    p->interlaced = (dcr & 4u) ? 0u : 1u;
    p->top = frame_buffer(top);
    p->bottom = p->interlaced ? frame_buffer(bottom) : p->top;
    p->stride = (conf & 0xFFu) * 32u;
    p->skip = (top >> 24) & 0xFu;
    p->width = (wpl * 16u - p->skip) & ~1u;
    if (p->width > 720u) p->width = 720u;
    p->height = p->interlaced ? 2u * acv : acv;
    if (p->height > 576u) p->height = 576u;
    line_bytes = (p->skip + p->width) * 2u;
    if (!p->width) return 0;
    if (p->interlaced ? !inside(p->top, (p->height + 1u) / 2u, p->stride, line_bytes) ||
                        !inside(p->bottom, p->height / 2u, p->stride, line_bytes)
                      : !inside(p->top, p->height, p->stride, line_bytes))
        return 0;
    return 1;
}

/* The colours, without a branch for each point (the console's processor runs in order: a table lookup costs less
 * than the tests). A point's level for a channel is (298 (Y - 16) + its chroma term + 128) / 256 kept within 0 to
 * 255, the chroma terms of its pair being 409 e (red), -100 d - 208 e (green), 516 d (blue), d = U - 128,
 * e = V - 128. Each sum is made positive by BIAS (512 levels) and read in the table: the index lies between 235 and
 * 1046 for any Y, U and V (0 to 255), always inside it. */
#define BIAS (512 << 8)

static inline u32 luma_of(u32 y) { return (u32)(298 * ((s32)y - 16) + 128 + BIAS); }

/* Where each channel goes in the word, as `order` says (GC_RGB_CHIP: in memory B, G, R, 0). */
static void shifts_of(u32 order, u32 *rs, u32 *gs, u32 *bs) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    if (order == GC_RGB_CHIP) {
        *rs = 8u;
        *gs = 16u;
        *bs = 24u;
        return;
    }
#else
    (void)order;
#endif
    *rs = 16u;
    *gs = 8u;
    *bs = 0u;
}

void gc_vi_row(const struct gc *g, const struct gc_picture *p, u32 y, u32 *out, u32 order) {
    const u8 *level = g->vi.clamp;
    u32 base, first = p->skip, width = p->width, from, to, x = 0, rs, gs, bs;
    if (y >= p->height || !width) {
        for (u32 k = 0; k < width; ++k) out[k] = 0;
        return;
    }
    shifts_of(order, &rs, &gs, &bs);
    base = p->interlaced ? ((y & 1u) ? p->bottom : p->top) + (y >> 1) * p->stride : p->top + y * p->stride;
    from = base + (first & ~1u) * 2u;                   /* the pairs the points [first, first + width) use */
    to = base + ((first + width - 1u) & ~1u) * 2u + 4u;
#define POINT(c) (((u32)level[((c) + rv) >> 8] << rs) | ((u32)level[((c) + gv) >> 8] << gs) \
                  | ((u32)level[((c) + bv) >> 8] << bs))
    if (from < to && to <= GC_MEM1_BYTES) {             /* the whole line inside MEM1: pair by pair */
        const u8 *q = g->mem1 + from;
        if (first & 1u) {                               /* an odd first point: the second of its pair */
            s32 d = (s32)q[1] - 128, e = (s32)q[3] - 128;
            u32 rv = (u32)(409 * e), gv = (u32)(-100 * d - 208 * e), bv = (u32)(516 * d), c1 = luma_of(q[2]);
            out[x++] = POINT(c1);
            q += 4;
        }
        for (; x + 1u < width; x += 2u, q += 4) {
            s32 d = (s32)q[1] - 128, e = (s32)q[3] - 128;
            u32 rv = (u32)(409 * e), gv = (u32)(-100 * d - 208 * e), bv = (u32)(516 * d);
            u32 c0 = luma_of(q[0]), c1 = luma_of(q[2]);
            out[x] = POINT(c0);
            out[x + 1u] = POINT(c1);
        }
        if (x < width) {                                /* a last point alone */
            s32 d = (s32)q[1] - 128, e = (s32)q[3] - 128;
            u32 rv = (u32)(409 * e), gv = (u32)(-100 * d - 208 * e), bv = (u32)(516 * d), c0 = luma_of(q[0]);
            out[x] = POINT(c0);
        }
        return;
    }
    for (; x < width; ++x) {                            /* near the end of MEM1: point by point, 0 outside */
        u32 point = first + x, at = base + (point & ~1u) * 2u, rv, gv, bv, c;
        const u8 *q;
        s32 d, e;
        if (at >= GC_MEM1_BYTES || GC_MEM1_BYTES - at < 4u) {
            out[x] = 0;
            continue;
        }
        q = g->mem1 + at;
        d = (s32)q[1] - 128;
        e = (s32)q[3] - 128;
        rv = (u32)(409 * e);
        gv = (u32)(-100 * d - 208 * e);
        bv = (u32)(516 * d);
        c = luma_of(q[(point & 1u) * 2u]);
        out[x] = POINT(c);
    }
#undef POINT
}
