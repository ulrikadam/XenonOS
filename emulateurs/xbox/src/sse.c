/* XBOX.XOA (GPL-2.0): the processor's MMX and SSE units, the Pentium III's set. */
#pragma STDC FP_CONTRACT OFF
/*
 * MMX: its registers are the x87's (x87.c: x87_mmx_get, x87_mmx_set): every instruction that touches one sets TOP 0
 * and every tag valid. SSE: eight registers of four single-precision numbers, kept as their bits (x->cpu.xmm).
 * IEEE single precision with the processor's rules written here: an SNaN operand raises IE and is quieted; of two NaN
 * operands the first source's (the destination's), else the second's; an invalid operation gives the default NaN
 * 0xFFC00000; MAXPS and MINPS give the second operand when either is a NaN or both are zeros. FZ (MXCSR bit 15): a
 * denormal result becomes a zero of its sign, UE and PE raised. Arithmetic rounds to nearest whatever MXCSR.RC says;
 * the conversions honour RC. IE and ZE are exact, DE OE UE PE best effort. Every exception takes its masked response
 * (#XM is never raised): one the guest unmasked is counted (x->sys.counts[X86_COUNT_SSE_UNMASKED]). RCPPS and RSQRTPS
 * give the exact quotient rounded to single precision (the processor's approximation is within 1.5 x 2^-12 of it).
 * Prefixes: F3 selects the scalar forms the Pentium III has; 66, F2 and F3 elsewhere select SSE2 and later forms,
 * which it lacks: #UD.
 */
#include "x86_interne.h"

#define F_SIGN 0x80000000u
#define F_EXP 0x7F800000u
#define F_FRAC 0x007FFFFFu
#define F_QUIET 0x00400000u
#define F_DEFAULT_NAN 0xFFC00000u

/* MXCSR's flags */
#define M_IE 0x01u
#define M_DE 0x02u
#define M_ZE 0x04u
#define M_OE 0x08u
#define M_UE 0x10u
#define M_PE 0x20u
#define M_FZ 0x8000u
#define MXCSR_MASK 0x0000FFBFu

static inline u32 f_nan(u32 v) { return (v & ~F_SIGN) > F_EXP; }
static inline u32 f_snan(u32 v) { return f_nan(v) && !(v & F_QUIET); }
static inline u32 f_inf(u32 v) { return (v & ~F_SIGN) == F_EXP; }
static inline u32 f_zero(u32 v) { return !(v & ~F_SIGN); }
static inline u32 f_denormal(u32 v) { return !(v & F_EXP) && (v & F_FRAC); }
static inline u32 f_finite(u32 v) { return (v & F_EXP) != F_EXP; }
/* A zero or a normal number: nothing for the rules to do. */
static inline u32 f_plain(u32 v) { return !(v & ~F_SIGN) || ((v >> 23) & 0xFFu) - 1u < 254u; }

/* The flags raised in MXCSR; one the guest left unmasked counted. */
static void raise_m(struct xbox *x, u32 f) {
    x->cpu.mxcsr |= f;
    if (f & ~(x->cpu.mxcsr >> 7) & 0x3Fu) x->sys.counts[X86_COUNT_SSE_UNMASKED]++;
}

/* ---------------------------------------------------------------- single precision */

/* A result: FZ makes a denormal a zero of its sign; OE and UE best effort. */
static u32 result(struct xbox *x, u32 r, u32 a, u32 b) {
    if (f_denormal(r)) {
        if (x->cpu.mxcsr & M_FZ) {
            raise_m(x, M_UE | M_PE);
            return r & F_SIGN;
        }
        raise_m(x, M_UE);
    } else if (f_inf(r) && f_finite(a) && f_finite(b)) {
        raise_m(x, M_OE | M_PE);
    }
    return r;
}
static u32 nan_pick(struct xbox *x, u32 a, u32 b) {
    if (f_snan(a) || f_snan(b)) raise_m(x, M_IE);
    return (f_nan(a) ? a : b) | F_QUIET;
}
static u32 invalid_m(struct xbox *x) {
    raise_m(x, M_IE);
    return F_DEFAULT_NAN;
}

/* op: 0x58 ADD, 0x59 MUL, 0x5C SUB, 0x5D MIN, 0x5E DIV, 0x5F MAX, 0x51 SQRT, 0x52 RSQRT, 0x53 RCP; a the
 * destination's lane (the first source), b the second source's. */
static u32 lane_op(struct xbox *x, u32 op, u32 a, u32 b) {
    float fa = x86_fval(a), fb = x86_fval(b);
    switch (op) {
    case 0x51:                                                      /* SQRT */
        if (f_nan(b)) {
            if (f_snan(b)) raise_m(x, M_IE);
            return b | F_QUIET;
        }
        if (f_zero(b)) return b;
        if (b & F_SIGN) return invalid_m(x);
        if (f_inf(b)) return b;
        if (f_denormal(b)) raise_m(x, M_DE);
        return x86_fbits((float)x87_sqrt((double)fb));
    case 0x52:                                                      /* RSQRT */
        if (f_nan(b)) return b | F_QUIET;
        if (f_zero(b) || f_denormal(b)) return (b & F_SIGN) | F_EXP;
        if (b & F_SIGN) return F_DEFAULT_NAN;
        if (f_inf(b)) return 0;
        return x86_fbits((float)(1.0 / x87_sqrt((double)fb)));
    case 0x53: {                                                    /* RCP */
        u32 r;
        if (f_nan(b)) return b | F_QUIET;
        if (f_zero(b) || f_denormal(b)) return (b & F_SIGN) | F_EXP;
        if (f_inf(b)) return b & F_SIGN;
        r = x86_fbits((float)(1.0 / (double)fb));
        if (f_denormal(r)) r &= F_SIGN;                             /* tiny results are flushed */
        return r;
    }
    case 0x5D: case 0x5F:                                           /* MIN MAX: the second when unordered or both 0 */
        if (f_nan(a) || f_nan(b)) {
            raise_m(x, M_IE);
            return b;
        }
        if (f_denormal(a) || f_denormal(b)) raise_m(x, M_DE);
        if (op == 0x5Du) return fa < fb ? a : b;
        return fa > fb ? a : b;
    default:
        break;
    }
    if (f_nan(a) || f_nan(b)) return nan_pick(x, a, b);
    if (f_denormal(a) || f_denormal(b)) raise_m(x, M_DE);
    switch (op) {
    case 0x58:
        if (f_inf(a) && f_inf(b) && ((a ^ b) & F_SIGN)) return invalid_m(x);
        return result(x, x86_fbits(fa + fb), a, b);
    case 0x5C:
        if (f_inf(a) && f_inf(b) && !((a ^ b) & F_SIGN)) return invalid_m(x);
        return result(x, x86_fbits(fa - fb), a, b);
    case 0x59:
        if ((f_inf(a) && f_zero(b)) || (f_zero(a) && f_inf(b))) return invalid_m(x);
        return result(x, x86_fbits(fa * fb), a, b);
    default:                                                        /* 0x5E DIV */
        if ((f_zero(a) && f_zero(b)) || (f_inf(a) && f_inf(b))) return invalid_m(x);
        if (f_zero(b)) {
            if (f_finite(a)) raise_m(x, M_ZE);
            return ((a ^ b) & F_SIGN) | F_EXP;
        }
        return result(x, x86_fbits(fa / fb), a, b);
    }
}

/* CMPPS's predicate p (0-7) of a and b: all ones or zeros. */
static u32 lane_cmp(struct xbox *x, u32 p, u32 a, u32 b) {
    u32 un = f_nan(a) || f_nan(b), t;
    float fa = x86_fval(a), fb = x86_fval(b);
    if (un) {
        if (p == 1u || p == 2u || p == 5u || p == 6u || f_snan(a) || f_snan(b)) raise_m(x, M_IE);
    } else if (f_denormal(a) || f_denormal(b)) {
        raise_m(x, M_DE);
    }
    switch (p & 7u) {
    case 0: t = !un && fa == fb; break;
    case 1: t = !un && fa < fb; break;
    case 2: t = !un && fa <= fb; break;
    case 3: t = un; break;
    case 4: t = un || fa != fb; break;
    case 5: t = un || !(fa < fb); break;
    case 6: t = un || !(fa <= fb); break;
    default: t = !un; break;
    }
    return t ? 0xFFFFFFFFu : 0u;
}

/* A whole double (|d| < 2^31) to single precision by RC (exact when it fits in 24 bits). */
static u32 float_rc(struct xbox *x, double d, u32 rc) {
    u64 v = x86_dbits(d), mag = v & 0x7FFFFFFFFFFFFFFFull, low;
    u32 drop = 29;                                                  /* 53 - 24 bits */
    if (!mag) return (u32)(v >> 32) & F_SIGN;
    low = mag & ((1ull << drop) - 1u);
    if (low) {
        u64 half = 1ull << (drop - 1u), up;
        raise_m(x, M_PE);
        mag -= low;
        switch (rc & 3u) {
        case 0: up = low > half || (low == half && ((mag >> drop) & 1u)); break;
        case 1: up = (v >> 63) != 0u; break;                        /* down: away from zero when negative */
        case 2: up = (v >> 63) == 0u; break;                        /* up */
        default: up = 0; break;
        }
        if (up) mag += 1ull << drop;
    }
    return x86_fbits((float)x86_dval((v & 0x8000000000000000ull) | mag));
}
/* A float to a 32-bit integer by RC (rc 3: truncated); NaN or out of range: 0x80000000 and IE. */
static u32 int_of(struct xbox *x, u32 f, u32 rc) {
    double r;
    s32 out;
    if (f_nan(f)) {
        raise_m(x, M_IE);
        return 0x80000000u;
    }
    r = x87_round((double)x86_fval(f), rc);
    if (!x87_int32(r, &out)) {
        raise_m(x, M_IE);
        return 0x80000000u;
    }
    if (r != (double)x86_fval(f)) raise_m(x, M_PE);
    return (u32)out;
}

/* ---------------------------------------------------------------- operands */
static u64 read64(struct xbox *x, u32 ea) { return (u64)xbox_read32(x, ea) | ((u64)xbox_read32(x, ea + 4u) << 32); }
static void write64(struct xbox *x, u32 ea, u64 v) {
    xbox_write32(x, ea, (u32)v);
    xbox_write32(x, ea + 4u, (u32)(v >> 32));
}
/* The 128-bit source (register or memory; `aligned`: a memory operand must be on 16 bytes). 0, or 1 + #GP. */
static u32 xmm_src(struct xbox *x, const struct x86_insn *in, u32 out[4], u32 aligned) {
    if (in->modrm >= 0xC0u) {
        for (u32 j = 0; j < 4u; ++j) out[j] = x->cpu.xmm[in->modrm & 7u][j];
        return 0;
    }
    if (aligned && (in->ea & 15u)) return 1u + X86_GP;
    for (u32 j = 0; j < 4u; ++j) out[j] = xbox_read32(x, in->ea + 4u * j);
    return 0;
}
static u32 xmm_src32(struct xbox *x, const struct x86_insn *in) {
    return in->modrm >= 0xC0u ? x->cpu.xmm[in->modrm & 7u][0] : xbox_read32(x, in->ea);
}

/* ---------------------------------------------------------------- packed integers on 64 bits */
enum { P_ADD, P_ADDS, P_ADDUS, P_SUB, P_SUBS, P_SUBUS, P_EQ, P_GT, P_MINU, P_MAXU, P_MINS, P_MAXS, P_AVG, P_MULL,
       P_MULH, P_MULHU };

static u32 sat_s(s32 v, u32 bits) {
    s32 hi = (s32)((1u << (bits - 1u)) - 1u), lo = -hi - 1;
    return (u32)(v > hi ? hi : v < lo ? lo : v);
}
static u32 sat_u(s32 v, u32 bits) {
    s32 hi = (s32)((1u << bits) - 1u);
    return (u32)(v > hi ? hi : v < 0 ? 0 : v);
}
/* Each lane of `bits` (8, 16, 32) of a and b through op. */
static u64 lanes(u64 a, u64 b, u32 bits, u32 op) {
    u64 r = 0, mask = bits == 32u ? 0xFFFFFFFFull : (1ull << bits) - 1u;
    u32 sh = 32u - bits;
    for (u32 i = 0; i < 64u; i += bits) {
        u32 ua = (u32)((a >> i) & mask), ub = (u32)((b >> i) & mask), v;
        s32 sa = (s32)(ua << sh) >> sh, sb = (s32)(ub << sh) >> sh;
        switch (op) {
        case P_ADD: v = ua + ub; break;
        case P_ADDS: v = sat_s(sa + sb, bits); break;
        case P_ADDUS: v = sat_u((s32)(ua + ub), bits); break;
        case P_SUB: v = ua - ub; break;
        case P_SUBS: v = sat_s(sa - sb, bits); break;
        case P_SUBUS: v = sat_u((s32)ua - (s32)ub, bits); break;
        case P_EQ: v = ua == ub ? 0xFFFFFFFFu : 0u; break;
        case P_GT: v = sa > sb ? 0xFFFFFFFFu : 0u; break;
        case P_MINU: v = ua < ub ? ua : ub; break;
        case P_MAXU: v = ua > ub ? ua : ub; break;
        case P_MINS: v = sa < sb ? ua : ub; break;
        case P_MAXS: v = sa > sb ? ua : ub; break;
        case P_AVG: v = (ua + ub + 1u) >> 1; break;
        case P_MULL: v = (u32)(sa * sb); break;
        case P_MULH: v = (u32)(sa * sb) >> 16; break;
        default: v = (ua * ub) >> 16; break;                        /* P_MULHU */
        }
        r |= ((u64)v & mask) << i;
    }
    return r;
}
/* PSLL PSRL PSRA (kind 0 1 2) of lanes of `bits` by count (from 64 bits: beyond the lane, 0 or the sign). */
static u64 shift_lanes(u64 v, u64 count, u32 bits, u32 kind) {
    u64 r = 0, mask = bits == 64u ? ~0ull : (1ull << bits) - 1u;
    u32 n;
    if (count >= bits) {
        if (kind != 2u) return 0;
        n = bits - 1u;
    } else {
        n = (u32)count;
    }
    if (bits == 64u) return kind == 0u ? v << n : v >> n;
    for (u32 i = 0; i < 64u; i += bits) {
        u64 lane = (v >> i) & mask, s;
        if (kind == 0u) s = lane << n;
        else if (kind == 1u) s = lane >> n;
        else {
            u32 sh = 32u - bits;
            s = (u64)(u32)((s32)((u32)lane << sh) >> (sh + n));
        }
        r |= (s & mask) << i;
    }
    return r;
}
/* PACKSSWB (words to signed bytes), PACKUSWB (words to unsigned bytes), PACKSSDW (dwords to signed words). */
static u64 pack(u64 d, u64 s, u32 kind) {
    u64 r = 0;
    if (kind == 2u) {
        for (u32 i = 0; i < 4u; ++i) {
            s32 v = (s32)(u32)(((i < 2u ? d : s) >> (32u * (i & 1u))) & 0xFFFFFFFFu);
            r |= (u64)(sat_s(v, 16) & 0xFFFFu) << (16u * i);
        }
        return r;
    }
    for (u32 i = 0; i < 8u; ++i) {
        s32 v = (s16)(u16)(((i < 4u ? d : s) >> (16u * (i & 3u))) & 0xFFFFu);
        r |= (u64)((kind ? sat_u(v, 8) : sat_s(v, 8)) & 0xFFu) << (8u * i);
    }
    return r;
}
/* PUNPCKL* (high 0) and PUNPCKH* (high 1) of lanes of `bits`. */
static u64 unpack(u64 d, u64 s, u32 bits, u32 high) {
    u64 r = 0, mask = bits == 32u ? 0xFFFFFFFFull : (1ull << bits) - 1u;
    u32 n = 32u / bits, base = high ? n : 0u;
    for (u32 i = 0; i < n; ++i) {
        r |= ((d >> (bits * (base + i))) & mask) << (2u * bits * i);
        r |= ((s >> (bits * (base + i))) & mask) << (2u * bits * i + bits);
    }
    return r;
}

/* ---------------------------------------------------------------- MMX */
static u32 mmx(struct xbox *x, const struct x86_insn *in) {
    struct x86 *c = &x->cpu;
    u32 op = in->op, m = in->modrm, reg = (m >> 3) & 7u, rm = m & 7u, isreg = m >= 0xC0u;
    u64 d, s = 0, r;
    if (in->o16 || in->rep) return 1u + X86_UD;                     /* the SSE2 and SSE3 forms */
    switch (op) {
    case 0x77:                                                      /* EMMS: every register empty */
        c->fpu_empty = 0xFFu;
        return 0;
    case 0x6E: {                                                    /* MOVD mm, r/m32 */
        u32 v = isreg ? c->r[rm] : xbox_read32(x, in->ea);
        if (x->fault.pending) return 0;
        x87_mmx_enter(c);
        x87_mmx_set(c, reg, v);
        return 0;
    }
    case 0x7E:                                                      /* MOVD r/m32, mm */
        x87_mmx_enter(c);
        if (isreg) c->r[rm] = (u32)x87_mmx_get(c, reg);
        else xbox_write32(x, in->ea, (u32)x87_mmx_get(c, reg));
        return 0;
    case 0x7F: case 0xE7:                                           /* MOVQ mm/m64, mm; MOVNTQ m64, mm */
        if (op == 0xE7u && isreg) return 1u + X86_UD;
        x87_mmx_enter(c);
        if (isreg) x87_mmx_set(c, rm, x87_mmx_get(c, reg));
        else write64(x, in->ea, x87_mmx_get(c, reg));
        return 0;
    case 0xC5:                                                      /* PEXTRW r32, mm, imm8 */
        if (!isreg) return 1u + X86_UD;
        x87_mmx_enter(c);
        c->r[reg] = (u32)(x87_mmx_get(c, rm) >> (16u * (in->imm & 3u))) & 0xFFFFu;
        return 0;
    case 0xC4: {                                                    /* PINSRW mm, r32/m16, imm8 */
        u32 w = isreg ? c->r[rm] & 0xFFFFu : xbox_read16(x, in->ea), at = 16u * (in->imm & 3u);
        if (x->fault.pending) return 0;
        x87_mmx_enter(c);
        d = x87_mmx_get(c, reg);
        x87_mmx_set(c, reg, (d & ~(0xFFFFull << at)) | ((u64)w << at));
        return 0;
    }
    case 0xD7: {                                                    /* PMOVMSKB r32, mm */
        u32 mask = 0;
        if (!isreg) return 1u + X86_UD;
        x87_mmx_enter(c);
        s = x87_mmx_get(c, rm);
        for (u32 i = 0; i < 8u; ++i) mask |= (u32)((s >> (8u * i + 7u)) & 1u) << i;
        c->r[reg] = mask;
        return 0;
    }
    case 0xF7: {                                                    /* MASKMOVQ mm, mm: the bytes chosen to DS:EDI */
        u32 at = in->a16 ? c->r[X86_EDI] & 0xFFFFu : c->r[X86_EDI];
        if (!isreg) return 1u + X86_UD;
        x87_mmx_enter(c);
        d = x87_mmx_get(c, reg);
        s = x87_mmx_get(c, rm);
        for (u32 i = 0; i < 8u; ++i)
            if ((s >> (8u * i + 7u)) & 1u) {
                u32 a = in->a16 ? (at + i) & 0xFFFFu : at + i;
                xbox_write8(x, in->sbase + a, (u32)(d >> (8u * i)) & 0xFFu);
                if (x->fault.pending) return 0;
            }
        return 0;
    }
    case 0x71: case 0x72: case 0x73: {                              /* the shifts by an immediate */
        u32 bits = op == 0x71u ? 16u : op == 0x72u ? 32u : 64u, kind;
        if (!isreg) return 1u + X86_UD;
        if (reg == 2u) kind = 1;
        else if (reg == 6u) kind = 0;
        else if (reg == 4u && bits != 64u) kind = 2;
        else return 1u + X86_UD;
        x87_mmx_enter(c);
        x87_mmx_set(c, rm, shift_lanes(x87_mmx_get(c, rm), in->imm, bits, kind));
        return 0;
    }
    default:
        break;
    }
    /* the rest: MM(reg) = MM(reg) op MM/m64 (the low unpacks read 32 bits of memory) */
    switch (op) {
    case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67:
    case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6F: case 0x70: case 0x74: case 0x75: case 0x76:
    case 0xD1: case 0xD2: case 0xD3: case 0xD5: case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD:
    case 0xDE: case 0xDF: case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE4: case 0xE5: case 0xE8: case 0xE9:
    case 0xEA: case 0xEB: case 0xEC: case 0xED: case 0xEE: case 0xEF: case 0xF1: case 0xF2: case 0xF3: case 0xF5:
    case 0xF6: case 0xF8: case 0xF9: case 0xFA: case 0xFC: case 0xFD: case 0xFE:
        break;
    default:
        return 1u + X86_UD;                                         /* 6C 6D D0 D4 D6 E6 F0 F4 FB FF 78-7D: SSE2 on */
    }
    if (isreg) s = x87_mmx_get(c, rm);
    else if (op >= 0x60u && op <= 0x62u) s = xbox_read32(x, in->ea);
    else s = read64(x, in->ea);
    if (x->fault.pending) return 0;
    x87_mmx_enter(c);
    d = x87_mmx_get(c, reg);
    switch (op) {
    case 0x60: r = unpack(d, s, 8, 0); break;
    case 0x61: r = unpack(d, s, 16, 0); break;
    case 0x62: r = unpack(d, s, 32, 0); break;
    case 0x63: r = pack(d, s, 0); break;
    case 0x64: r = lanes(d, s, 8, P_GT); break;
    case 0x65: r = lanes(d, s, 16, P_GT); break;
    case 0x66: r = lanes(d, s, 32, P_GT); break;
    case 0x67: r = pack(d, s, 1); break;
    case 0x68: r = unpack(d, s, 8, 1); break;
    case 0x69: r = unpack(d, s, 16, 1); break;
    case 0x6A: r = unpack(d, s, 32, 1); break;
    case 0x6B: r = pack(d, s, 2); break;
    case 0x6F: r = s; break;                                        /* MOVQ mm, mm/m64 */
    case 0x70:                                                      /* PSHUFW */
        r = 0;
        for (u32 i = 0; i < 4u; ++i) r |= ((s >> (16u * ((in->imm >> (2u * i)) & 3u))) & 0xFFFFu) << (16u * i);
        break;
    case 0x74: r = lanes(d, s, 8, P_EQ); break;
    case 0x75: r = lanes(d, s, 16, P_EQ); break;
    case 0x76: r = lanes(d, s, 32, P_EQ); break;
    case 0xD1: r = shift_lanes(d, s, 16, 1); break;
    case 0xD2: r = shift_lanes(d, s, 32, 1); break;
    case 0xD3: r = shift_lanes(d, s, 64, 1); break;
    case 0xD5: r = lanes(d, s, 16, P_MULL); break;
    case 0xD8: r = lanes(d, s, 8, P_SUBUS); break;
    case 0xD9: r = lanes(d, s, 16, P_SUBUS); break;
    case 0xDA: r = lanes(d, s, 8, P_MINU); break;
    case 0xDB: r = d & s; break;
    case 0xDC: r = lanes(d, s, 8, P_ADDUS); break;
    case 0xDD: r = lanes(d, s, 16, P_ADDUS); break;
    case 0xDE: r = lanes(d, s, 8, P_MAXU); break;
    case 0xDF: r = ~d & s; break;
    case 0xE0: r = lanes(d, s, 8, P_AVG); break;
    case 0xE1: r = shift_lanes(d, s, 16, 2); break;
    case 0xE2: r = shift_lanes(d, s, 32, 2); break;
    case 0xE3: r = lanes(d, s, 16, P_AVG); break;
    case 0xE4: r = lanes(d, s, 16, P_MULHU); break;
    case 0xE5: r = lanes(d, s, 16, P_MULH); break;
    case 0xE8: r = lanes(d, s, 8, P_SUBS); break;
    case 0xE9: r = lanes(d, s, 16, P_SUBS); break;
    case 0xEA: r = lanes(d, s, 16, P_MINS); break;
    case 0xEB: r = d | s; break;
    case 0xEC: r = lanes(d, s, 8, P_ADDS); break;
    case 0xED: r = lanes(d, s, 16, P_ADDS); break;
    case 0xEE: r = lanes(d, s, 16, P_MAXS); break;
    case 0xEF: r = d ^ s; break;
    case 0xF1: r = shift_lanes(d, s, 16, 0); break;
    case 0xF2: r = shift_lanes(d, s, 32, 0); break;
    case 0xF3: r = shift_lanes(d, s, 64, 0); break;
    case 0xF5: {                                                    /* PMADDWD */
        r = 0;
        for (u32 i = 0; i < 2u; ++i) {
            s32 a0 = (s16)(u16)(d >> (32u * i)), a1 = (s16)(u16)(d >> (32u * i + 16u));
            s32 b0 = (s16)(u16)(s >> (32u * i)), b1 = (s16)(u16)(s >> (32u * i + 16u));
            u32 sum = (u32)(a0 * b0) + (u32)(a1 * b1);
            r |= (u64)sum << (32u * i);
        }
        break;
    }
    case 0xF6: {                                                    /* PSADBW */
        u32 sum = 0;
        for (u32 i = 0; i < 8u; ++i) {
            u32 a = (u32)(d >> (8u * i)) & 0xFFu, b = (u32)(s >> (8u * i)) & 0xFFu;
            sum += a > b ? a - b : b - a;
        }
        r = sum;
        break;
    }
    case 0xF8: r = lanes(d, s, 8, P_SUB); break;
    case 0xF9: r = lanes(d, s, 16, P_SUB); break;
    case 0xFA: r = lanes(d, s, 32, P_SUB); break;
    case 0xFC: r = lanes(d, s, 8, P_ADD); break;
    case 0xFD: r = lanes(d, s, 16, P_ADD); break;
    default: r = lanes(d, s, 32, P_ADD); break;                     /* 0xFE PADDD */
    }
    x87_mmx_set(c, reg, r);
    return 0;
}

/* ---------------------------------------------------------------- SSE */
static u32 sse(struct xbox *x, const struct x86_insn *in) {
    struct x86 *c = &x->cpu;
    u32 op = in->op, m = in->modrm, reg = (m >> 3) & 7u, rm = m & 7u, isreg = m >= 0xC0u, ss = in->rep == 0xF3u;
    u32 *dst = c->xmm[reg], src[4], v;
    if (in->o16 || in->rep == 0xF2u) return 1u + X86_UD;            /* the SSE2 and SSE3 forms */
    if (ss) {                                                       /* the scalar forms the Pentium III has */
        switch (op) {
        case 0x10: case 0x11: case 0x2A: case 0x2C: case 0x2D: case 0x51: case 0x52: case 0x53:
        case 0x58: case 0x59: case 0x5C: case 0x5D: case 0x5E: case 0x5F: case 0xC2:
            break;
        default:
            return 1u + X86_UD;
        }
    }
    switch (op) {
    case 0x10:                                                      /* MOVUPS, MOVSS xmm, xmm/m */
        if (ss) {
            if (isreg) dst[0] = c->xmm[rm][0];
            else {
                v = xbox_read32(x, in->ea);
                if (x->fault.pending) return 0;
                dst[0] = v;
                dst[1] = dst[2] = dst[3] = 0;
            }
            return 0;
        }
        /* fall into MOVAPS without the alignment */
        xmm_src(x, in, src, 0);
        if (x->fault.pending) return 0;
        for (u32 j = 0; j < 4u; ++j) dst[j] = src[j];
        return 0;
    case 0x28: {                                                    /* MOVAPS xmm, xmm/m128 */
        u32 f = xmm_src(x, in, src, 1);
        if (f) return f;
        if (x->fault.pending) return 0;
        for (u32 j = 0; j < 4u; ++j) dst[j] = src[j];
        return 0;
    }
    case 0x11: case 0x29: case 0x2B:                                /* MOVUPS MOVSS MOVAPS MOVNTPS stores */
        if (isreg) {
            if (op == 0x2Bu) return 1u + X86_UD;
            if (ss) c->xmm[rm][0] = dst[0];
            else for (u32 j = 0; j < 4u; ++j) c->xmm[rm][j] = dst[j];
            return 0;
        }
        if (ss) {
            xbox_write32(x, in->ea, dst[0]);
            return 0;
        }
        if (op != 0x11u && (in->ea & 15u)) return 1u + X86_GP;
        for (u32 j = 0; j < 4u; ++j) xbox_write32(x, in->ea + 4u * j, dst[j]);
        return 0;
    case 0x12:                                                      /* MOVLPS xmm, m64; MOVHLPS */
        if (isreg) {
            dst[0] = c->xmm[rm][2];
            dst[1] = c->xmm[rm][3];
        } else {
            u32 lo = xbox_read32(x, in->ea), hi = xbox_read32(x, in->ea + 4u);
            if (x->fault.pending) return 0;
            dst[0] = lo;
            dst[1] = hi;
        }
        return 0;
    case 0x16:                                                      /* MOVHPS xmm, m64; MOVLHPS */
        if (isreg) {
            dst[2] = c->xmm[rm][0];
            dst[3] = c->xmm[rm][1];
        } else {
            u32 lo = xbox_read32(x, in->ea), hi = xbox_read32(x, in->ea + 4u);
            if (x->fault.pending) return 0;
            dst[2] = lo;
            dst[3] = hi;
        }
        return 0;
    case 0x13: case 0x17:                                           /* MOVLPS MOVHPS m64, xmm */
        if (isreg) return 1u + X86_UD;
        xbox_write32(x, in->ea, dst[op == 0x13u ? 0 : 2]);
        xbox_write32(x, in->ea + 4u, dst[op == 0x13u ? 1 : 3]);
        return 0;
    case 0x14: case 0x15: {                                         /* UNPCKLPS UNPCKHPS */
        u32 f = xmm_src(x, in, src, 1), base = op == 0x15u ? 2u : 0u, a0, a1;
        if (f) return f;
        if (x->fault.pending) return 0;
        a0 = dst[base];
        a1 = dst[base + 1u];
        dst[0] = a0;
        dst[1] = src[base];
        dst[2] = a1;
        dst[3] = src[base + 1u];
        return 0;
    }
    case 0x2A:                                                      /* CVTPI2PS xmm, mm/m64; CVTSI2SS xmm, r/m32 */
        if (ss) {
            v = isreg ? c->r[rm] : xbox_read32(x, in->ea);
            if (x->fault.pending) return 0;
            dst[0] = float_rc(x, (double)(s32)v, (c->mxcsr >> 13) & 3u);
        } else {
            u64 q = isreg ? 0 : read64(x, in->ea);
            if (x->fault.pending) return 0;
            x87_mmx_enter(c);
            if (isreg) q = x87_mmx_get(c, rm);
            dst[0] = float_rc(x, (double)(s32)(u32)q, (c->mxcsr >> 13) & 3u);
            dst[1] = float_rc(x, (double)(s32)(u32)(q >> 32), (c->mxcsr >> 13) & 3u);
        }
        return 0;
    case 0x2C: case 0x2D: {                                         /* CVTT(S/P)S2(SI/PI), CVT(S/P)S2(SI/PI) */
        u32 rc = op == 0x2Cu ? 3u : (c->mxcsr >> 13) & 3u;
        if (ss) {
            v = xmm_src32(x, in);
            if (x->fault.pending) return 0;
            c->r[reg] = int_of(x, v, rc);
        } else {
            u32 lo, hi;
            if (isreg) {
                lo = c->xmm[rm][0];
                hi = c->xmm[rm][1];
            } else {
                lo = xbox_read32(x, in->ea);
                hi = xbox_read32(x, in->ea + 4u);
                if (x->fault.pending) return 0;
            }
            lo = int_of(x, lo, rc);
            hi = int_of(x, hi, rc);
            x87_mmx_enter(c);
            x87_mmx_set(c, reg, ((u64)hi << 32) | lo);
        }
        return 0;
    }
    case 0x2E: case 0x2F: {                                         /* UCOMISS COMISS */
        u32 a = dst[0], b = xmm_src32(x, in), un, f;
        if (x->fault.pending) return 0;
        un = f_nan(a) || f_nan(b);
        if (un) {
            if (op == 0x2Fu || f_snan(a) || f_snan(b)) raise_m(x, M_IE);
            f = X86_ZF | X86_PF | X86_CF;
        } else {
            float fa = x86_fval(a), fb = x86_fval(b);
            if (f_denormal(a) || f_denormal(b)) raise_m(x, M_DE);
            f = fa > fb ? 0u : fa < fb ? X86_CF : X86_ZF;
        }
        c->eflags = (c->eflags & ~(X86_ZF | X86_PF | X86_CF | X86_OF | X86_SF | X86_AF)) | f;
        return 0;
    }
    case 0x50:                                                      /* MOVMSKPS r32, xmm */
        if (!isreg) return 1u + X86_UD;
        c->r[reg] = (c->xmm[rm][0] >> 31) | ((c->xmm[rm][1] >> 31) << 1) | ((c->xmm[rm][2] >> 31) << 2) |
                    ((c->xmm[rm][3] >> 31) << 3);
        return 0;
    case 0x51: case 0x52: case 0x53: case 0x58: case 0x59: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        if (ss) {
            v = xmm_src32(x, in);
            if (x->fault.pending) return 0;
            dst[0] = lane_op(x, op, dst[0], v);
        } else {
            u32 f = xmm_src(x, in, src, 1), out[4], plain = 1;
            if (f) return f;
            if (x->fault.pending) return 0;
            if (op == 0x58u || op == 0x59u || op == 0x5Cu || op == 0x5Eu) {     /* the usual case, whole */
                for (u32 j = 0; j < 4u; ++j)
                    plain &= f_plain(dst[j]) & f_plain(src[j]) & (op != 0x5Eu || (src[j] & ~F_SIGN) != 0u);
                if (plain) {
                    for (u32 j = 0; j < 4u; ++j) {
                        float a = x86_fval(dst[j]), b = x86_fval(src[j]);
                        out[j] = x86_fbits(op == 0x58u ? a + b : op == 0x59u ? a * b : op == 0x5Cu ? a - b : a / b);
                        plain &= f_plain(out[j]);
                    }
                    if (plain) {
                        for (u32 j = 0; j < 4u; ++j) dst[j] = out[j];
                        return 0;
                    }
                }
            }
            for (u32 j = 0; j < 4u; ++j) out[j] = lane_op(x, op, dst[j], src[j]);
            for (u32 j = 0; j < 4u; ++j) dst[j] = out[j];
        }
        return 0;
    case 0x54: case 0x55: case 0x56: case 0x57: {                   /* ANDPS ANDNPS ORPS XORPS */
        u32 f = xmm_src(x, in, src, 1);
        if (f) return f;
        if (x->fault.pending) return 0;
        for (u32 j = 0; j < 4u; ++j)
            dst[j] = op == 0x54u ? dst[j] & src[j] : op == 0x55u ? ~dst[j] & src[j] : op == 0x56u ? dst[j] | src[j]
                                                                                                    : dst[j] ^ src[j];
        return 0;
    }
    case 0xC2:                                                      /* CMPPS CMPSS */
        if (ss) {
            v = xmm_src32(x, in);
            if (x->fault.pending) return 0;
            dst[0] = lane_cmp(x, in->imm & 7u, dst[0], v);
        } else {
            u32 f = xmm_src(x, in, src, 1), out[4];
            if (f) return f;
            if (x->fault.pending) return 0;
            for (u32 j = 0; j < 4u; ++j) out[j] = lane_cmp(x, in->imm & 7u, dst[j], src[j]);
            for (u32 j = 0; j < 4u; ++j) dst[j] = out[j];
        }
        return 0;
    case 0xC6: {                                                    /* SHUFPS */
        u32 f = xmm_src(x, in, src, 1), out[4], imm = in->imm;
        if (f) return f;
        if (x->fault.pending) return 0;
        out[0] = dst[imm & 3u];
        out[1] = dst[(imm >> 2) & 3u];
        out[2] = src[(imm >> 4) & 3u];
        out[3] = src[(imm >> 6) & 3u];
        for (u32 j = 0; j < 4u; ++j) dst[j] = out[j];
        return 0;
    }
    default:                                                        /* 5A 5B (SSE2) and the rest */
        return 1u + X86_UD;
    }
}

/* ---------------------------------------------------------------- 0F AE: FXSAVE FXRSTOR LDMXCSR STMXCSR */
static u32 state(struct xbox *x, const struct x86_insn *in) {
    struct x86 *c = &x->cpu;
    u32 reg = (in->modrm >> 3) & 7u, ea = in->ea;
    if (in->rep || in->modrm >= 0xC0u) return 1u + X86_UD;
    switch (reg) {
    case 0: {                                                       /* FXSAVE m512 (the bytes it defines: 0-287) */
        u8 image[512];
        if (ea & 15u) return 1u + X86_GP;
        x86_fx_save(c, image);
        for (u32 i = 0; i < 288u; i += 4u) {
            xbox_write32(x, ea + i, le32(image + i));
            if (x->fault.pending) return 0;
        }
        return 0;
    }
    case 1: {                                                       /* FXRSTOR m512 */
        u8 image[512];
        if (ea & 15u) return 1u + X86_GP;
        for (u32 i = 0; i < 512u; ++i) image[i] = 0;
        for (u32 i = 0; i < 288u; i += 4u) put32(image + i, xbox_read32(x, ea + i));
        if (x->fault.pending) return 0;
        if (le32(image + 24) & ~MXCSR_MASK) return 1u + X86_GP;
        x86_fx_load(c, image);
        return 0;
    }
    case 2: {                                                       /* LDMXCSR m32 */
        u32 v = xbox_read32(x, ea);
        if (x->fault.pending) return 0;
        if (v & ~MXCSR_MASK) return 1u + X86_GP;
        c->mxcsr = v;
        return 0;
    }
    default:                                                        /* STMXCSR m32 */
        xbox_write32(x, ea, c->mxcsr);
        return 0;
    }
}

u32 sse_execute(struct xbox *x, const struct x86_insn *in) {
    u32 op = in->op;
    if (op == 0xAEu) return state(x, in);
    if ((op >= 0x10u && op <= 0x17u) || (op >= 0x28u && op <= 0x2Fu) || (op >= 0x50u && op <= 0x5Fu) || op == 0xC2u ||
        op == 0xC6u)
        return sse(x, in);
    if ((op >= 0x60u && op <= 0x7Fu) || op == 0xC4u || op == 0xC5u || op >= 0xD0u) return mmx(x, in);
    return 1u + X86_UD;                                             /* C3 MOVNTI (SSE2) and the rest */
}
