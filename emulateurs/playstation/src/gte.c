/* PS1.XOA (GPL-2.0): the geometry engine, the processor's coprocessor 2 (ps1.h).
 *
 * Fixed-point sums for 3D: a point turned and moved by a matrix and brought to the screen (RTPS, RTPT), the light
 * a corner gets (NCS and its kin), a colour drawn towards the far colour with depth, the side a triangle faces
 * (NCLIP), the average depth of its corners (AVSZ3, AVSZ4), and a few general sums.
 *
 * Its data registers: three points V0-V2, the colour RGBC, the depth for the ordering table OTZ, the working
 * values IR0-IR3, the last three screen points SXY0-SXY2 and four depths SZ0-SZ3, the last three colours, the wide
 * sums MAC0-MAC3, a colour packed in 15 bits (IRGB, ORGB), and a count of leading bits (LZCS, LZCR).
 * Its settings: the rotation matrix and the move, the light matrix, the background colour, the light colours'
 * matrix, the far colour, the screen's centre (OFX, OFY), the distance to the screen (H), the depth's slope and
 * start (DQA, DQB), the average's factors (ZSF3, ZSF4), and FLAG: what overflowed in the last command.
 *
 * A command's word: bit 19 the sums lose 12 bits (sf), bit 10 the working values stay at 0 or more (lm), bits
 * 0-5 the command; for MVMVA, bits 17-18 the matrix, 15-16 the vector, 13-14 the move.
 * The sums are checked as the real chip checks them: 44 bits for MAC1-3 (after each product), 32 for MAC0. */
#include "ps1.h"

static u8 unr[0x101];                   /* The division's table. */

void ps1_gte_start(void) {
    for (u32 i = 0; i < 0x101u; ++i) {
        s32 v = (s32)((0x40000u / (i + 0x100u) + 1u) / 2u) - 0x101;
        unr[i] = (u8)(v < 0 ? 0 : v);
    }
}

#define D(n) c->cop2d[n]
#define C(n) c->cop2c[n]
#define IR0 ((s32)D(8))
#define IR1 ((s32)D(9))
#define IR2 ((s32)D(10))
#define IR3 ((s32)D(11))
#define MAC0 D(24)
#define MAC1 D(25)
#define MAC2 D(26)
#define MAC3 D(27)

static inline s32 element(const struct ps1_cpu *c, u32 base, u32 k) {      /* A matrix's value k, 0 to 8. */
    return (s16)(c->cop2c[base + (k >> 1)] >> ((k & 1u) * 16u));
}

/* A sum for MAC n (1 to 3): flagged past 44 bits, and kept to them. */
static inline s64 wide(struct ps1_cpu *c, u32 n, s64 v) {
    if (v > 0x7ffffffffffLL) c->gte_flag |= 0x80000000u >> n;
    else if (v < -0x80000000000LL) c->gte_flag |= 0x10000000u >> n;
    return (s64)((u64)v << 20) >> 20;
}

/* A working value n (1 to 3): kept within 16 bits (from 0 when `lm`). */
static inline s32 work(struct ps1_cpu *c, u32 n, s32 v, u32 lm) {
    s32 least = lm ? 0 : -0x8000;
    if (v > 0x7fff) { c->gte_flag |= 0x02000000u >> n; return 0x7fff; }
    if (v < least) { c->gte_flag |= 0x02000000u >> n; return least; }
    return v;
}

static inline u32 colour8(struct ps1_cpu *c, u32 n, s32 v) {       /* n: 0 red, 1 green, 2 blue. */
    if (v > 255) { c->gte_flag |= 0x00200000u >> n; return 255u; }
    if (v < 0) { c->gte_flag |= 0x00200000u >> n; return 0u; }
    return (u32)v;
}

static inline u32 depth16(struct ps1_cpu *c, s64 v) {
    if (v > 0xffff) { c->gte_flag |= 0x00040000u; return 0xffffu; }
    if (v < 0) { c->gte_flag |= 0x00040000u; return 0u; }
    return (u32)v;
}

static inline s64 sum0(struct ps1_cpu *c, s64 v) {                 /* MAC0: flagged past 32 bits. */
    if (v > 0x7fffffffLL) c->gte_flag |= 0x00010000u;
    else if (v < -0x80000000LL) c->gte_flag |= 0x00008000u;
    return v;
}

static inline s32 screen(struct ps1_cpu *c, u32 n, s64 v) {        /* n: 0 across, 1 down. */
    if (v > 0x3ff) { c->gte_flag |= 0x00004000u >> n; return 0x3ff; }
    if (v < -0x400) { c->gte_flag |= 0x00004000u >> n; return -0x400; }
    return (s32)v;
}

static void set_mac_ir(struct ps1_cpu *c, s64 m1, s64 m2, s64 m3, u32 sf, u32 lm) {
    MAC1 = (u32)(s32)(wide(c, 1, m1) >> sf);
    MAC2 = (u32)(s32)(wide(c, 2, m2) >> sf);
    MAC3 = (u32)(s32)(wide(c, 3, m3) >> sf);
    D(9) = (u32)work(c, 1, (s32)MAC1, lm);
    D(10) = (u32)work(c, 2, (s32)MAC2, lm);
    D(11) = (u32)work(c, 3, (s32)MAC3, lm);
}

/* A matrix (at `base` in the settings) times a vector, plus a move (three settings from `move`, or none). */
static void matrix(struct ps1_cpu *c, u32 base, s32 move, s32 x, s32 y, s32 z, u32 sf, u32 lm) {
    s64 m[3];
    for (u32 r = 0; r < 3u; ++r) {
        s64 v = move >= 0 ? (s64)(s32)C((u32)move + r) * 4096 : 0;
        v = wide(c, r + 1u, v + (s64)element(c, base, r * 3u) * x);
        v = wide(c, r + 1u, v + (s64)element(c, base, r * 3u + 1u) * y);
        m[r] = wide(c, r + 1u, v + (s64)element(c, base, r * 3u + 2u) * z);
    }
    set_mac_ir(c, m[0], m[1], m[2], sf, lm);
}

static void push_colour(struct ps1_cpu *c) {
    D(20) = D(21);
    D(21) = D(22);
    D(22) = colour8(c, 0, (s32)MAC1 >> 4) | (colour8(c, 1, (s32)MAC2 >> 4) << 8) | (colour8(c, 2, (s32)MAC3 >> 4) << 16) | (D(6) & 0xff000000u);
}

/* The division of the screen's distance by a depth, as the chip does it (a table and two refinements). */
static u32 divide(struct ps1_cpu *c, u32 h, u32 sz) {
    u32 shift = 0, n, d, u;
    if (sz * 2u <= h) {
        c->gte_flag |= 0x00020000u;
        return 0x1ffffu;
    }
    while (!((sz << shift) & 0x8000u)) shift++;
    n = h << shift;
    d = sz << shift;
    u = (u32)unr[(d - 0x7fc0u) >> 7] + 0x101u;
    d = (0x2000080u - d * u) >> 8;
    d = (0x0000080u + d * u) >> 8;
    n = (u32)(((u64)n * d + 0x8000u) >> 16);
    return n > 0x1ffffu ? 0x1ffffu : n;
}

/* A point turned, moved and brought to the screen. */
static void rtp(struct ps1_cpu *c, u32 which, u32 sf, u32 lm) {
    s32 x = (s16)D(which * 2u), y = (s16)(D(which * 2u) >> 16), z = (s16)D(which * 2u + 1u);
    s64 m[3], sx, sy, dq;
    u32 q;
    s32 deep;
    for (u32 r = 0; r < 3u; ++r) {
        s64 v = (s64)(s32)C(5u + r) * 4096;
        v = wide(c, r + 1u, v + (s64)element(c, 0, r * 3u) * x);
        v = wide(c, r + 1u, v + (s64)element(c, 0, r * 3u + 1u) * y);
        m[r] = wide(c, r + 1u, v + (s64)element(c, 0, r * 3u + 2u) * z);
    }
    MAC1 = (u32)(s32)(m[0] >> sf);
    MAC2 = (u32)(s32)(m[1] >> sf);
    MAC3 = (u32)(s32)(m[2] >> sf);
    D(9) = (u32)work(c, 1, (s32)MAC1, lm);
    D(10) = (u32)work(c, 2, (s32)MAC2, lm);
    /* The third working value: flagged by the depth itself (the sum less 12 bits), whatever sf says. */
    deep = (s32)(m[2] >> 12);
    if (deep > 0x7fff || deep < -0x8000) c->gte_flag |= 0x00400000u;
    D(11) = (u32)((s32)MAC3 > 0x7fff ? 0x7fff : (s32)MAC3 < (lm ? 0 : -0x8000) ? (lm ? 0 : -0x8000) : (s32)MAC3);
    D(16) = D(17);
    D(17) = D(18);
    D(18) = D(19);
    D(19) = depth16(c, m[2] >> 12);
    q = divide(c, C(26) & 0xffffu, D(19));
    sx = sum0(c, (s64)q * IR1 + (s64)(s32)C(24));
    sy = sum0(c, (s64)q * IR2 + (s64)(s32)C(25));
    D(12) = D(13);
    D(13) = D(14);
    D(14) = ((u32)screen(c, 0, sx >> 16) & 0xffffu) | ((u32)screen(c, 1, sy >> 16) << 16);
    dq = sum0(c, (s64)q * (s16)C(27) + (s64)(s32)C(28));
    MAC0 = (u32)(s32)dq;
    dq >>= 12;
    if (dq > 0x1000) { c->gte_flag |= 0x00001000u; dq = 0x1000; }
    else if (dq < 0) { c->gte_flag |= 0x00001000u; dq = 0; }
    D(8) = (u32)dq;
}

/* The colour (three sums, not yet shifted) drawn towards the far colour by IR0. */
static void towards_far(struct ps1_cpu *c, s64 m1, s64 m2, s64 m3, u32 sf, u32 lm) {
    set_mac_ir(c, (s64)(s32)C(21) * 4096 - m1, (s64)(s32)C(22) * 4096 - m2, (s64)(s32)C(23) * 4096 - m3, sf, 0);
    set_mac_ir(c, (s64)IR1 * IR0 + m1, (s64)IR2 * IR0 + m2, (s64)IR3 * IR0 + m3, sf, lm);
}

/* The light a corner gets: 0 the light alone (NCS), 1 times the colour (NCCS), 2 and drawn to the far colour (NCDS). */
static void light(struct ps1_cpu *c, u32 which, u32 kind, u32 sf, u32 lm) {
    s32 x = (s16)D(which * 2u), y = (s16)(D(which * 2u) >> 16), z = (s16)D(which * 2u + 1u);
    s32 r = (s32)(D(6) & 255u), g = (s32)((D(6) >> 8) & 255u), b = (s32)((D(6) >> 16) & 255u);
    matrix(c, 8, -1, x, y, z, sf, lm);
    matrix(c, 16, 13, IR1, IR2, IR3, sf, lm);
    if (kind == 1u) set_mac_ir(c, (s64)(r * IR1) * 16, (s64)(g * IR2) * 16, (s64)(b * IR3) * 16, sf, lm);
    else if (kind == 2u) towards_far(c, (s64)(r * IR1) * 16, (s64)(g * IR2) * 16, (s64)(b * IR3) * 16, sf, lm);
    push_colour(c);
}

void ps1_gte_command(struct ps1_cpu *c, u32 ins) {
    u32 sf = (ins & 0x80000u) ? 12u : 0u, lm = (ins >> 10) & 1u;
    s32 r = (s32)(D(6) & 255u), g = (s32)((D(6) >> 8) & 255u), b = (s32)((D(6) >> 16) & 255u);
    c->gte_flag = 0;
    c->gte_commands++;
    switch (ins & 63u) {
    case 0x01: rtp(c, 0, sf, lm); break;                                               /* RTPS */
    case 0x30: rtp(c, 0, sf, lm); rtp(c, 1, sf, lm); rtp(c, 2, sf, lm); break;         /* RTPT */
    case 0x06: {                                                                        /* NCLIP */
        s64 x0 = (s16)D(12), y0 = (s16)(D(12) >> 16), x1 = (s16)D(13), y1 = (s16)(D(13) >> 16), x2 = (s16)D(14), y2 = (s16)(D(14) >> 16);
        MAC0 = (u32)(s32)sum0(c, x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1);
        break;
    }
    case 0x0c: {                                                                        /* OP */
        s32 d1 = element(c, 0, 0), d2 = element(c, 0, 4), d3 = element(c, 0, 8), i1 = IR1, i2 = IR2, i3 = IR3;
        set_mac_ir(c, (s64)i3 * d2 - (s64)i2 * d3, (s64)i1 * d3 - (s64)i3 * d1, (s64)i2 * d1 - (s64)i1 * d2, sf, lm);
        break;
    }
    case 0x10: towards_far(c, (s64)r << 16, (s64)g << 16, (s64)b << 16, sf, lm); push_colour(c); break;        /* DPCS */
    case 0x2a:                                                                          /* DPCT */
        for (u32 n = 0; n < 3u; ++n) {
            u32 first = D(20);
            towards_far(c, (s64)(first & 255u) << 16, (s64)((first >> 8) & 255u) << 16, (s64)((first >> 16) & 255u) << 16, sf, lm);
            push_colour(c);
        }
        break;
    case 0x11: towards_far(c, (s64)IR1 * 4096, (s64)IR2 * 4096, (s64)IR3 * 4096, sf, lm); push_colour(c); break;  /* INTPL */
    case 0x12: {                                                                        /* MVMVA */
        static const u32 bases[3] = {0u, 8u, 16u};
        static const s32 moves[4] = {5, 13, 21, -1};
        u32 mx = (ins >> 17) & 3u, vx = (ins >> 15) & 3u, tx = (ins >> 13) & 3u;
        s32 x = vx == 3u ? IR1 : (s16)D(vx * 2u), y = vx == 3u ? IR2 : (s16)(D(vx * 2u) >> 16), z = vx == 3u ? IR3 : (s16)D(vx * 2u + 1u);
        s32 e[9];
        s64 m[3];
        if (mx == 3u) {                                 /* No such matrix: what the chip uses then. */
            e[0] = -(r << 4); e[1] = r << 4; e[2] = IR0;
            e[3] = e[4] = e[5] = element(c, 0, 2);
            e[6] = e[7] = e[8] = element(c, 0, 4);
        } else {
            for (u32 k = 0; k < 9u; ++k) e[k] = element(c, bases[mx], k);
        }
        for (u32 n = 0; n < 3u; ++n) {
            s64 v = moves[tx] >= 0 ? (s64)(s32)C((u32)moves[tx] + n) * 4096 : 0;
            if (tx == 2u) {                             /* The far colour as the move: only its first product is flagged, */
                s64 lost = wide(c, n + 1u, v + (s64)e[n * 3u] * x);     /* and the result leaves both out. */
                (void)work(c, n + 1u, (s32)(lost >> sf), 0);
                v = wide(c, n + 1u, (s64)e[n * 3u + 1u] * y);
            } else {
                v = wide(c, n + 1u, v + (s64)e[n * 3u] * x);
                v = wide(c, n + 1u, v + (s64)e[n * 3u + 1u] * y);
            }
            m[n] = wide(c, n + 1u, v + (s64)e[n * 3u + 2u] * z);
        }
        set_mac_ir(c, m[0], m[1], m[2], sf, lm);
        break;
    }
    case 0x13: light(c, 0, 2, sf, lm); break;                                           /* NCDS */
    case 0x16: light(c, 0, 2, sf, lm); light(c, 1, 2, sf, lm); light(c, 2, 2, sf, lm); break;      /* NCDT */
    case 0x1b: light(c, 0, 1, sf, lm); break;                                           /* NCCS */
    case 0x3f: light(c, 0, 1, sf, lm); light(c, 1, 1, sf, lm); light(c, 2, 1, sf, lm); break;      /* NCCT */
    case 0x1e: light(c, 0, 0, sf, lm); break;                                           /* NCS */
    case 0x20: light(c, 0, 0, sf, lm); light(c, 1, 0, sf, lm); light(c, 2, 0, sf, lm); break;      /* NCT */
    case 0x14:                                                                          /* CDP */
        matrix(c, 16, 13, IR1, IR2, IR3, sf, lm);
        towards_far(c, (s64)(r * IR1) * 16, (s64)(g * IR2) * 16, (s64)(b * IR3) * 16, sf, lm);
        push_colour(c);
        break;
    case 0x1c:                                                                          /* CC */
        matrix(c, 16, 13, IR1, IR2, IR3, sf, lm);
        set_mac_ir(c, (s64)(r * IR1) * 16, (s64)(g * IR2) * 16, (s64)(b * IR3) * 16, sf, lm);
        push_colour(c);
        break;
    case 0x29:                                                                          /* DCPL */
        towards_far(c, (s64)(r * IR1) * 16, (s64)(g * IR2) * 16, (s64)(b * IR3) * 16, sf, lm);
        push_colour(c);
        break;
    case 0x28: set_mac_ir(c, (s64)IR1 * IR1, (s64)IR2 * IR2, (s64)IR3 * IR3, sf, lm); break;       /* SQR */
    case 0x2d: {                                                                        /* AVSZ3 */
        s64 v = sum0(c, (s64)(s16)C(29) * (s64)(D(17) + D(18) + D(19)));
        MAC0 = (u32)(s32)v;
        D(7) = depth16(c, v >> 12);
        break;
    }
    case 0x2e: {                                                                        /* AVSZ4 */
        s64 v = sum0(c, (s64)(s16)C(30) * (s64)(D(16) + D(17) + D(18) + D(19)));
        MAC0 = (u32)(s32)v;
        D(7) = depth16(c, v >> 12);
        break;
    }
    case 0x3d: set_mac_ir(c, (s64)IR1 * IR0, (s64)IR2 * IR0, (s64)IR3 * IR0, sf, lm); push_colour(c); break;   /* GPF */
    case 0x3e:                                                                          /* GPL */
        set_mac_ir(c, (s64)IR1 * IR0 + (s64)(s32)MAC1 * (1 << sf), (s64)IR2 * IR0 + (s64)(s32)MAC2 * (1 << sf),
                   (s64)IR3 * IR0 + (s64)(s32)MAC3 * (1 << sf), sf, lm);
        push_colour(c);
        break;
    default: break;
    }
    if (c->gte_flag & 0x7f87e000u) c->gte_flag |= 0x80000000u;
    C(31) = c->gte_flag;
}

u32 ps1_gte_data(struct ps1_cpu *c, u32 reg) {
    switch (reg) {
    case 15: return D(14);                              /* The screen points' entry: the last one. */
    case 28: case 29: {                                 /* The working values as a 15-bit colour. */
        s32 r = IR1 >> 7, g = IR2 >> 7, b = IR3 >> 7;
        r = r < 0 ? 0 : r > 31 ? 31 : r;
        g = g < 0 ? 0 : g > 31 ? 31 : g;
        b = b < 0 ? 0 : b > 31 ? 31 : b;
        return (u32)r | ((u32)g << 5) | ((u32)b << 10);
    }
    case 31: {                                          /* The leading bits of register 30 that are alike. */
        u32 v = D(30), n = 0;
        if (v & 0x80000000u) v = ~v;
        while (n < 32u && !(v & (0x80000000u >> n))) n++;
        return n;
    }
    default: return D(reg);
    }
}

void ps1_gte_set_data(struct ps1_cpu *c, u32 reg, u32 value) {
    switch (reg) {
    case 1: case 3: case 5: case 8: case 9: case 10: case 11: D(reg) = (u32)(s32)(s16)value; break;
    case 7: case 16: case 17: case 18: case 19: D(reg) = value & 0xffffu; break;
    case 15:                                            /* A screen point pushed in. */
        D(12) = D(13);
        D(13) = D(14);
        D(14) = value;
        break;
    case 28:
        D(28) = value & 0x7fffu;
        D(9) = (value & 31u) << 7;
        D(10) = ((value >> 5) & 31u) << 7;
        D(11) = ((value >> 10) & 31u) << 7;
        break;
    case 29: case 31: break;                            /* Read only. */
    default: D(reg) = value; break;
    }
}

u32 ps1_gte_control(struct ps1_cpu *c, u32 reg) {
    return C(reg);
}

void ps1_gte_set_control(struct ps1_cpu *c, u32 reg, u32 value) {
    switch (reg) {
    case 4: case 12: case 20: case 26: case 27: case 29: case 30: C(reg) = (u32)(s32)(s16)value; break;
    case 31:
        value &= 0x7ffff000u;
        if (value & 0x7f87e000u) value |= 0x80000000u;
        C(31) = c->gte_flag = value;
        break;
    default: C(reg) = value; break;
    }
}
