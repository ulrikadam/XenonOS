/* XBOX.XOA (GPL-2.0): the processor's x87 unit, the MMX registers it shares, and the FXSAVE image. */
#pragma STDC FP_CONTRACT OFF
/*
 * The eight registers are doubles: 53 bits of the 80-bit format's 64. With the precision control at 53 bits (what the
 * Xbox's runtime sets, FCW 0x027F) every arithmetic result is the processor's; at 24 bits every result is rounded to
 * 24 bits (the processor's for float operands); at 64 bits the results are those of 53 bits (an approximation).
 * Arithmetic rounds to nearest whatever RC says; FIST, FISTP, FRNDINT and FBSTP honour RC. Values overflow and
 * underflow at the double's limits, not the 80-bit format's. Loads of 80-bit values round to 53 bits; FLD1 and the
 * other constants, FILD m64 beyond 2^53 and FBLD beyond 2^53 are rounded to 53 bits too. An 80-bit image a double
 * cannot carry (exponent 0xFFFF, as MMX writes it; an unnormal, a pseudo-infinity, a pseudo-NaN) loaded by FLD m80,
 * FRSTOR or FXRSTOR is kept whole, as the processor keeps it: no exception at the load, the moves (FLD ST(i), FXCH,
 * FST ST(i), FCMOVcc, FSTP m80, FNSAVE, FXSAVE) copy it, FCHS and FABS change its sign bit, FXAM classes it; an
 * operation that reads it raises IE (unsupported) and takes the indefinite.
 * Every exception takes its masked response (#MF is never raised): an exception the guest unmasked is counted in
 * x->sys.counts[X86_COUNT_FPU_UNMASKED]. IE and ZE are exact; DE OE UE best effort. PE and C1 (1: the result was
 * rounded up, away from zero) are exact for FADD FSUB FMUL FDIV (and their forms), FSQRT, FRNDINT, FST m32, FIST,
 * FISTP and FBSTP: the error of each rounding is computed exactly (TwoSum, Dekker's product, the remainder of the
 * division and of the root), as the processor would at 53 and 24 bits (at 64 bits: those of 53, an approximation);
 * the stores to m64 and m80 are exact here (C1 0). The transcendental functions leave PE as it was and C1 0. Once PE
 * is set (sticky: nearly always, in a game), an operation's C1 is worked out only when the status word is read
 * (FNSTSW, FNSTENV, FNSAVE, FXSAVE: x87_fsw), from the operands kept in c1_op: the error costs nothing otherwise.
 * An unsupported operand read gives the indefinite even beside a NaN (x->sys.own[X86_OWN_X87_UNSUPPORTED]). A memory
 * form that faults leaves the status word as it was.
 * NaNs follow the x87's rules, written here: an SNaN operand raises IE and is quieted; of two NaNs the one with the
 * larger significand (an SNaN and a QNaN: the QNaN); an invalid operation gives the real indefinite (-QNaN 0xC000...).
 * The transcendental functions (FSIN FCOS FSINCOS FPTAN FPATAN F2XM1 FYL2X FYL2XP1) are written here: the argument of
 * the trigonometric ones reduced by pi/2 (a three-part pi/2 below 2^20, then exactly from 256 bits of 2/pi up to
 * 2^63), then polynomials: relative error under 4e-16 (measured). The processor itself reduces with a 66-bit pi: for
 * large arguments near a multiple of pi its results and these differ (these are the true values).
 */
#include "x86_interne.h"

#define SIGN64 0x8000000000000000ull
#define EXP64 0x7FF0000000000000ull
#define FRAC64 0x000FFFFFFFFFFFFFull
#define QUIET64 0x0008000000000000ull
#define INDEFINITE 0xFFF8000000000000ull

/* FSW */
#define FS_IE 0x0001u
#define FS_DE 0x0002u
#define FS_ZE 0x0004u
#define FS_OE 0x0008u
#define FS_UE 0x0010u
#define FS_PE 0x0020u
#define FS_SF 0x0040u
#define FS_C0 0x0100u
#define FS_C1 0x0200u
#define FS_C2 0x0400u
#define FS_C3 0x4000u

/* ---------------------------------------------------------------- numbers as bits */
static inline u32 is_nan(u64 v) { return (v & ~SIGN64) > EXP64; }
static inline u32 is_snan(u64 v) { return is_nan(v) && !(v & QUIET64); }
static inline u32 is_inf(u64 v) { return (v & ~SIGN64) == EXP64; }
static inline u32 is_zero(u64 v) { return (v & ~SIGN64) == 0u; }
static inline u32 is_finite(u64 v) { return (v & EXP64) != EXP64; }
static inline u32 clz64(u64 v) {                                    /* v not 0 */
    u32 hi = (u32)(v >> 32);
    return hi ? (u32)__builtin_clz(hi) : 32u + (u32)__builtin_clz((u32)v);
}
static inline double dneg(double d) { return x86_dval(x86_dbits(d) ^ SIGN64); }
static inline double dabs(double d) { return x86_dval(x86_dbits(d) & ~SIGN64); }
static inline double with_sign(double d, u64 sign) { return x86_dval((x86_dbits(d) & ~SIGN64) | (sign & SIGN64)); }

/* d (finite, not 0) as m * 2^e, m of 53 bits. */
static void split(u64 v, u64 *m, s32 *e) {
    u32 be = (u32)(v >> 52) & 0x7FFu;
    if (be) {
        *m = (v & FRAC64) | (1ull << 52);
        *e = (s32)be - 1075;
    } else {
        u32 k = clz64(v & FRAC64) - 11u;
        *m = (v & FRAC64) << k;
        *e = -1074 - (s32)k;
    }
}

/* m * 2^(E - 63), m's bit 63 set, rounded to the nearest double (even on a tie); *flags gets OE UE PE. */
static double make_double(u32 s, s32 E, u64 m, u32 *flags) {
    s32 be = E + 1023;
    u64 q, out;
    if (be >= 2047) {
        *flags |= FS_OE | FS_PE;
        return x86_dval(((u64)s << 63) | EXP64);
    }
    if (be >= 1 || 12 - be < 64) {
        u32 shift = be >= 1 ? 11u : (u32)(12 - be);
        u64 rem = m & ((1ull << shift) - 1u), half = 1ull << (shift - 1u);
        q = m >> shift;
        if (rem > half || (rem == half && (q & 1u))) q++;
        if (rem) *flags |= FS_PE;
        if (be >= 1) out = ((u64)(be - 1) << 52) + q;
        else {
            out = q;
            if (rem) *flags |= FS_UE;
        }
    } else {                                                        /* below half the smallest denormal, or at it */
        out = (12 - be == 64 && m > SIGN64) ? 1u : 0u;
        *flags |= FS_UE | FS_PE;
    }
    if (out >= EXP64) *flags |= FS_OE | FS_PE;
    return x86_dval(out | ((u64)s << 63));
}

/* d rounded to `keep` significant bits (to nearest even), its exponent as it is (PC = 24 bits). */
static double round_bits(double d, u32 keep) {
    u64 v = x86_dbits(d), sign = v & SIGN64, mag = v & ~SIGN64, low, half, unit;
    u32 sig, drop;
    if (!mag || mag >= EXP64) return d;
    sig = mag >> 52 ? 53u : 64u - clz64(mag);                       /* significant bits it has */
    if (sig <= keep) return d;
    drop = sig - keep;
    unit = 1ull << drop;
    half = unit >> 1;
    low = mag & (unit - 1u);
    mag -= low;
    if (low > half || (low == half && (mag & unit))) mag += unit;
    return x86_dval(sign | mag);
}

/* ---------------------------------------------------------------- the exact error of a rounding (PE, C1)
 * (FP_CONTRACT is off: no multiply-add is fused, every operation below is rounded once, as written.) */

/* v * 2^k (v finite; every step's result a normal double or 0, so nothing is rounded on the way). */
static double scale2(double v, s32 k) {
    while (k > 1000) {
        v *= x86_dval((u64)(1023 + 1000) << 52);
        k -= 1000;
    }
    while (k < -1000) {
        v *= x86_dval((u64)(1023 - 1000) << 52);
        k += 1000;
    }
    return v * x86_dval((u64)(1023 + k) << 52);
}
/* 1: v is a normal double whose exponent lies from -e to e: Dekker's steps on it (and on a second one so) are exact
 * without bringing it near 1 first (no overflow in the split, no product's error below the denormals). */
static inline u32 moderate(u64 v, u32 e) {
    u32 be = (u32)(v >> 52) & 0x7FFu;
    return be >= 1023u - e && be <= 1023u + e;
}
/* v (finite, not 0) as unit * 2^*e, 1 <= |unit| < 2, its sign kept. */
static double unit_of(double v, s32 *e) {
    u64 b = x86_dbits(v), m;
    s32 k;
    split(b, &m, &k);                                               /* |v| = m * 2^k, m of 53 bits */
    *e = k + 52;
    return x86_dval((b & SIGN64) | 0x3FF0000000000000ull | (m & FRAC64));
}
/* Dekker's product: a * b - p exactly, p = a * b rounded (|a|, |b| below 4: no overflow, no underflow). Each operand
 * cut in two halves of 26 bits (Veltkamp), whose products are exact. */
static void halves(double v, double *hi, double *lo) {
    double t = v * 134217729.0;                                     /* 2^27 + 1 */
    *hi = t - (t - v);
    *lo = v - *hi;
}
static double product_error(double a, double b, double p) {
    double ah, al, bh, bl;
    halves(a, &ah, &al);
    halves(b, &bh, &bl);
    return al * bl - (((p - ah * bh) - al * bh) - ah * bl);
}
/* Of the sign of a / b - q (q = a / b rounded; a, b near 1): the remainder a - q * b, exact (a - q * b is a double
 * and a - ph is exact, ph being near a). */
static double quotient_error(double a, double b, double q) {
    double ph = q * b, rem = (a - ph) - product_error(q, b, ph);
    return b < 0.0 ? dneg(rem) : rem;
}
/* Of the sign of sqrt(d) - r (r = sqrt(d) rounded; d from 1 to 4): d - r * r. */
static double root_error(double d, double r) {
    double ph = r * r;
    return (d - ph) - product_error(r, r, ph);
}
/* A rounding's direction: 1 when r is above the exact result, -1 below, 0 equal. The exact result is (h + l) * 2^s,
 * h its rounding to 53 bits and l of the sign of what that rounding left (0: h is exact); r is what the instruction
 * gives: h * 2^s itself, or h rounded again (to 24 bits, to the double's denormals or 0), or an infinity (overflow).
 * When r is not h * 2^s, the two differ by a multiple of h's last bit, more than l: their order is the answer. */
static s32 direction(double r, double h, double l, s32 s) {
    u64 rv = x86_dbits(r);
    double rs;
    if (is_inf(rv)) return (rv & SIGN64) ? -1 : 1;
    rs = s ? scale2(r, -s) : r;
    if (rs != h) return rs > h ? 1 : -1;
    return l > 0.0 ? -1 : l < 0.0 ? 1 : 0;
}

/* ---------------------------------------------------------------- the 80-bit format */
static void x87_to80(double d, u8 out[10]) {
    u64 v = x86_dbits(d), f = v & FRAC64, m;
    u32 s = (u32)(v >> 63), e = (u32)(v >> 52) & 0x7FFu, se;
    if (e == 0x7FFu) {
        se = 0x7FFFu;
        m = SIGN64 | (f << 11);
    } else if (e == 0u) {
        if (!f) {
            se = 0;
            m = 0;
        } else {                                                    /* a double's denormal: a normal 80-bit number */
            u32 k = clz64(f);
            m = f << k;
            se = (u32)(16383 + (63 - 1074 - (s32)k));
        }
    } else {
        se = e - 1023u + 16383u;
        m = SIGN64 | (f << 11);
    }
    put64(out, m);
    put16(out + 8, (u16)(se | (s << 15)));
}

/* An 80-bit value as a double: rounded to nearest; NaNs keep their top bits; pseudo-NaN, pseudo-infinity and unnormal
 * encodings give the indefinite and IE in *flags. */
static double from80(u32 se, u64 m, u32 *flags) {
    u32 s = (se >> 15) & 1u, e = se & 0x7FFFu;
    if (e == 0x7FFFu) {
        u64 f52;
        if (!(m >> 63)) {
            *flags |= FS_IE;
            return x86_dval(INDEFINITE);
        }
        if (!(m << 1)) return x86_dval(((u64)s << 63) | EXP64);
        f52 = (m >> 11) & FRAC64;
        if (!f52) f52 = 1;                                          /* a NaN whose bits were all below: still a NaN */
        return x86_dval(((u64)s << 63) | EXP64 | f52);
    }
    if (e == 0u) {
        if (m) *flags |= FS_UE | FS_PE | FS_DE;                     /* far below the double's range */
        return x86_dval((u64)s << 63);
    }
    if (!(m >> 63)) {
        *flags |= FS_IE;
        return x86_dval(INDEFINITE);
    }
    return make_double(s, (s32)e - 16383, m, flags);
}

/* 1: an 80-bit image a register keeps whole (exponent 0xFFFF, as MMX writes it; an unsupported encoding, an exponent
 * not 0 without the integer bit: unnormal, pseudo-infinity, pseudo-NaN). */
static inline u32 kept_whole(u32 se, u64 m) { return (se & 0xFFFFu) == 0xFFFFu || ((se & 0x7FFFu) && !(m >> 63)); }

/* The 64-bit significand of a double's 80-bit form (what MMX reads of an x87 register). */
static u64 significand(double d) {
    u8 b[10];
    x87_to80(d, b);
    return le64(b);
}

/* ---------------------------------------------------------------- integers */
double x87_round(double d, u32 rc) {
    u64 v = x86_dbits(d), s = v & SIGN64;
    double a = x86_dval(v & ~SIGN64), r;
    const double big = 4503599627370496.0;                          /* 2^52: from there every double is whole */
    if (!(a < big)) return d;                                       /* whole, infinite or NaN */
    r = (a + big) - big;                                            /* to nearest, even on a tie */
    switch (rc & 3u) {
    case 1:                                                         /* down */
        if (s) { if (r < a) r += 1.0; }
        else if (r > a) r -= 1.0;
        break;
    case 2:                                                         /* up */
        if (s) { if (r > a) r -= 1.0; }
        else if (r < a) r += 1.0;
        break;
    case 3:                                                         /* toward zero */
        if (r > a) r -= 1.0;
        break;
    default:
        break;
    }
    return x86_dval(x86_dbits(r) | s);
}

u32 x87_int32(double d, s32 *out) {
    if (!(d >= -2147483648.0 && d <= 2147483647.0)) return 0;
    *out = (s32)d;
    return 1;
}

/* A whole double to a 64-bit integer: 1 when it fits. */
static u32 int64_of(double d, u64 *out) {
    double a, hi, lo;
    u32 h, l;
    u64 v;
    if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0)) return 0;
    a = dabs(d);
    if (a >= 9223372036854775808.0) {                               /* -2^63 alone: (s32)2^31 below would be */
        *out = SIGN64;                                              /* undefined (x86 gives INT_MIN, the     */
        return 1;                                                   /* console's PowerPC INT_MAX)            */
    }
    hi = x87_round(a * (1.0 / 4294967296.0), 1);                    /* < 2^31 */
    lo = a - hi * 4294967296.0;                                     /* exact, 0 to 2^32 - 1 */
    h = (u32)(s32)hi;
    l = lo >= 2147483648.0 ? (u32)(s32)(lo - 2147483648.0) + 0x80000000u : (u32)(s32)lo;
    v = ((u64)h << 32) | l;
    *out = (x86_dbits(d) & SIGN64) ? 0u - v : v;
    return 1;
}
/* A 64-bit integer to the nearest double. */
static double double_of_s64(u64 v) {
    s32 hi = (s32)(u32)(v >> 32);
    u32 lo = (u32)v;
    double l = lo >= 0x80000000u ? (double)(s32)(lo - 0x80000000u) + 2147483648.0 : (double)(s32)lo;
    return (double)hi * 4294967296.0 + l;
}

/* ---------------------------------------------------------------- square root, correctly rounded */
double x87_sqrt(double d) {
    u64 v = x86_dbits(d), m, rem = 0, root = 0, out;
    s32 e;
    u32 be = (u32)(v >> 52) & 0x7FFu, extra;
    if (be) {
        m = (v & FRAC64) | (1ull << 52);
        e = (s32)be - 1075;
    } else {
        u32 k = clz64(v & FRAC64) - 11u;
        m = (v & FRAC64) << k;
        e = -1074 - (s32)k;
    }
    /* d = m * 2^e, m of 53 bits; e made even, then sqrt(m * 2^56) = sqrt(m) * 2^28 computed bit by bit: 55 or 54
     * bits of root, the rest's remainder deciding the rounding. */
    if (e & 1) {
        m <<= 1;
        e -= 1;
    }
    {
        u32 bits = m >> 53 ? 54u : 53u;                             /* m's bits, made even below */
        u32 pairs = (bits + 1u) / 2u + 28u;                         /* bit pairs of m * 2^56 from the top */
        u32 total = 2u * pairs;                                     /* the radicand's width as pairs */
        for (u32 i = 0; i < pairs; ++i) {
            u32 at = total - 2u - 2u * i;                           /* the pair's low bit in m * 2^56 */
            u64 two = at >= 56u ? (m >> (at - 56u)) & 3u : 0u;
            u64 trial;
            rem = (rem << 2) | two;
            trial = (root << 2) | 1u;
            root <<= 1;
            if (rem >= trial) {
                rem -= trial;
                root |= 1u;
            }
        }
    }
    /* root = floor(sqrt(m * 2^56)), its value root * 2^(e/2 - 28); keep 53 bits. */
    extra = 64u - clz64(root) - 53u;
    {
        u64 low = root & ((1ull << extra) - 1u), half = extra ? 1ull << (extra - 1u) : 0u, q = root >> extra;
        if (extra && (low > half || (low == half && (rem || (q & 1u))))) q++;
        else if (!extra) { /* (never: root has 54 or 55 bits) */ }
        e = e / 2 - 28 + (s32)extra;
        if (q >> 53) {
            q >>= 1;
            e++;
        }
        /* value q * 2^e, q of 53 bits: always a normal double here */
        out = ((u64)(e + 1075) << 52) + (q & FRAC64);
    }
    return x86_dval(out);
}

/* ---------------------------------------------------------------- the stack */
static inline u32 top_of(const struct x86 *c) { return (c->fsw >> 11) & 7u; }
static inline void set_top(struct x86 *c, u32 t) { c->fsw = (c->fsw & ~0x3800u) | ((t & 7u) << 11); }
static inline u32 phys(const struct x86 *c, u32 i) { return (top_of(c) + i) & 7u; }
static inline u32 empty(const struct x86 *c, u32 i) { return (c->fpu_empty >> phys(c, i)) & 1u; }

/* Exception flags raised (masked: their response is the caller's); one the guest left unmasked counted. */
static void raise_x(struct xbox *x, u32 f) {
    x->cpu.fsw |= f;
    if (f & ~x->cpu.fcw & 0x3Fu) x->sys.counts[X86_COUNT_FPU_UNMASKED]++;
}
/* C1 written (a C1 left pending is then forgotten: c1_op). */
static inline void set_c1(struct x86 *c, u32 v) {
    c->c1_op = 0;
    c->fsw = (c->fsw & ~FS_C1) | (v ? FS_C1 : 0u);
}
static inline void set_cc(struct x86 *c, u32 c3, u32 c2, u32 c1, u32 c0) {
    c->c1_op = 0;
    c->fsw = (c->fsw & ~(FS_C3 | FS_C2 | FS_C1 | FS_C0)) | (c3 ? FS_C3 : 0u) | (c2 ? FS_C2 : 0u) | (c1 ? FS_C1 : 0u) |
             (c0 ? FS_C0 : 0u);
}
/* PE and C1 after a rounding of direction dir (direction()) that gave r: PE when it was not exact; C1 1 when r is
 * larger than the exact result in magnitude (rounded up), 0 otherwise. */
static void rounded(struct xbox *x, double r, s32 dir) {
    u64 rv = x86_dbits(r);
    if (dir) raise_x(x, FS_PE);
    set_c1(&x->cpu, dir && !is_zero(rv) && (dir > 0) == !(rv & SIGN64));
}

/* Physical register p as a double: an image kept whole is decoded now (an unsupported encoding: IE, the indefinite). */
static double reg_value(struct xbox *x, u32 p) {
    const struct x86 *c = &x->cpu;
    if ((c->raw_live >> p) & 1u) {
        u32 f = 0;
        double d = from80(c->raw_se[p], c->mm[p], &f);
        if (f & FS_IE) {
            raise_x(x, FS_IE);
            x->sys.own[X86_OWN_X87_UNSUPPORTED] = 1;
        }
        return d;
    }
    return c->st[p];
}
/* Physical register p made to hold the 80-bit image (se, m) whole (st[p] is not read while it is kept). */
static void raw_put(struct x86 *c, u32 p, u32 se, u64 m) {
    c->mm[p] = m;
    c->raw_se[p] = (u16)se;
    c->raw_live |= 1u << p;
}
/* Physical register dst made a copy of src, its value or its image (a move: nothing decoded, no exception); valid. */
static void reg_copy(struct x86 *c, u32 dst, u32 src) {
    c->st[dst] = c->st[src];
    c->mm[dst] = c->mm[src];
    c->raw_se[dst] = c->raw_se[src];
    c->raw_live = (c->raw_live & ~(1u << dst)) | (((c->raw_live >> src) & 1u) << dst);
    c->fpu_empty &= ~(1u << dst);
}
/* ST(i): 1 with its value; 0 when it is empty (a stack underflow: IE SF, C1 0). */
static u32 get(struct xbox *x, u32 i, double *out) {
    if (empty(&x->cpu, i)) {
        raise_x(x, FS_IE | FS_SF);
        set_c1(&x->cpu, 0);
        *out = x86_dval(INDEFINITE);
        return 0;
    }
    *out = reg_value(x, phys(&x->cpu, i));
    return 1;
}
static void put(struct x86 *c, u32 i, double v) {
    u32 p = phys(c, i);
    c->st[p] = v;
    c->fpu_empty &= ~(1u << p);
    c->raw_live &= ~(1u << p);
}
static void pop(struct x86 *c) {
    c->fpu_empty |= 1u << phys(c, 0);
    set_top(c, top_of(c) + 1u);
}
/* A push: onto a register not empty, a stack overflow (IE SF, C1 1) and the indefinite pushed. */
static void push(struct xbox *x, double v) {
    struct x86 *c = &x->cpu;
    u32 t = (top_of(c) - 1u) & 7u;
    if (!((c->fpu_empty >> t) & 1u)) {
        raise_x(x, FS_IE | FS_SF);
        set_c1(c, 1);
        v = x86_dval(INDEFINITE);
    } else {
        set_c1(c, 0);
    }
    set_top(c, t);
    put(c, 0, v);
}

/* ST(0) and ST(1) both read (each one's underflow raised): 1 when both are there. */
static u32 get2(struct xbox *x, double *a, double *b) {
    u32 ok0 = get(x, 0, a), ok1 = get(x, 1, b);
    return ok0 && ok1;
}

/* ---------------------------------------------------------------- arithmetic */

/* The result of an operation with a NaN operand (x87's rules; an unsupported operand read: the indefinite). */
static double nan_result(struct xbox *x, u64 a, u64 b) {
    u32 an = is_nan(a), bn = is_nan(b);
    if ((an && is_snan(a)) || (bn && is_snan(b))) raise_x(x, FS_IE);
    if (x->sys.own[X86_OWN_X87_UNSUPPORTED]) return x86_dval(INDEFINITE);
    if (an && bn) {
        u32 as = is_snan(a), bs = is_snan(b);
        u64 am = a & FRAC64, bm = b & FRAC64;
        if (as != bs) return x86_dval((as ? b : a) | QUIET64);      /* an SNaN and a QNaN: the QNaN */
        if (am != bm) return x86_dval((am > bm ? a : b) | QUIET64); /* the larger significand */
        return x86_dval(((a & SIGN64) ? b : a) | QUIET64);          /* the same: the positive one */
    }
    return x86_dval((an ? a : b) | QUIET64);
}
static inline double quiet(struct xbox *x, u64 a) {                 /* one NaN operand */
    if (is_snan(a)) raise_x(x, FS_IE);
    return x86_dval(a | QUIET64);
}
static double invalid(struct xbox *x) {
    raise_x(x, FS_IE);
    return x86_dval(INDEFINITE);
}

/* The precision control's rounding of a result. */
static double precision(const struct x86 *c, double r) {
    return ((c->fcw >> 8) & 3u) == 0u ? round_bits(r, 24) : r;
}

/* The direction of an operation's rounding (direction()): k as arith's (0 d + s, 1 d * s, 4 d - s, 5 s - d, 6 d / s,
 * 7 s / d) or 8 the square root of d; d and s finite and not 0 (d above 0 for the root), r the result given (finite).
 * The exact result as (hh + l) * 2^sc, hh its rounding to 53 bits (TwoSum; Dekker's product; the division's and the
 * root's remainders), the operands first brought near 1 when their exponents are far out. */
static s32 rounding_of(u32 k, double d, double s, double r) {
    double hh, l;
    s32 sc = 0;
    switch (k) {
    case 0: case 4: case 5: {                                       /* TwoSum (Knuth): the sum's error, exact */
        double a = k == 5u ? s : d, b = k == 0u ? s : k == 4u ? dneg(s) : dneg(d), h = a + b, bb = h - a;
        hh = h;                                                     /* (a + (-b) is a - b to the bit) */
        l = (a - (h - bb)) + (b - bb);
        break;
    }
    case 1:                                                         /* the product's error */
        if (moderate(x86_dbits(d), 480u) && moderate(x86_dbits(s), 480u)) {     /* (most often: no scaling) */
            hh = d * s;
            l = product_error(d, s, hh);
        } else {
            s32 ea, eb;
            double a1 = unit_of(d, &ea), b1 = unit_of(s, &eb);
            hh = a1 * b1;
            l = product_error(a1, b1, hh);
            sc = ea + eb;
        }
        break;
    case 8: {                                                       /* the root: d - h * h */
        double h = x87_sqrt(d), d1;
        u64 m;
        s32 e;
        if (moderate(x86_dbits(d), 960u)) {
            hh = h;
            l = root_error(d, h);
            break;
        }
        split(x86_dbits(d), &m, &e);                                /* d = m * 2^e, m of 53 bits */
        e += 52;
        d1 = x86_dval(0x3FF0000000000000ull | (m & FRAC64));        /* d = d1 * 2^e, d1 from 1 to 2 */
        if (e & 1) {
            d1 *= 2.0;                                              /* e even: d1 from 1 to 4 */
            e -= 1;
        }
        sc = e / 2;
        hh = scale2(h, -sc);
        l = root_error(d1, hh);
        break;
    }
    default: {                                                      /* the quotient's remainder */
        double n = k == 6u ? d : s, q = k == 6u ? s : d;
        if (moderate(x86_dbits(n), 480u) && moderate(x86_dbits(q), 480u)) {
            hh = n / q;
            l = quotient_error(n, q, hh);
        } else {
            s32 en, eq;
            double n1 = unit_of(n, &en), q1 = unit_of(q, &eq);
            hh = n1 / q1;
            l = quotient_error(n1, q1, hh);
            sc = en - eq;
        }
        break;
    }
    }
    return direction(r, hh, l, sc);
}

/* PE and C1 of a rounding (k as rounding_of's) that gave r (finite): at once when PE is still clear or r is a
 * denormal or 0 (then UE too when it was rounded); else C1 is left to be worked out when the status word is read
 * (x87_fsw), which costs nothing when it is not. */
static void rounding_flags(struct xbox *x, u32 k, double d, double s, double r) {
    struct x86 *c = &x->cpu;
    u64 rv = x86_dbits(r);
    s32 dir;
    if ((c->fsw & FS_PE) && ((rv >> 52) & 0x7FFu)) {
        set_c1(c, 0);
        c->c1_op = k + 1u;
        c->c1_a = d;
        c->c1_b = s;
        c->c1_r = r;
        return;
    }
    dir = rounding_of(k, d, s, r);
    rounded(x, r, dir);
    if (dir && !((rv >> 52) & 0x7FFu)) raise_x(x, FS_UE);           /* a denormal or 0, rounded: underflow */
}

/* k: 0 d + s, 1 d * s, 4 d - s, 5 s - d, 6 d / s, 7 s / d. C1 0, or 1 when the result was rounded up (away from
 * zero); PE when it was rounded; OE (an infinity from finite operands), UE (a denormal or 0 from a rounding). */
static double arith(struct xbox *x, u32 k, double d, double s) {
    u64 dv = x86_dbits(d), sv = x86_dbits(s), nv = 0, rv;
    double h, r, n, q;
    set_c1(&x->cpu, 0);
    if (is_nan(dv) || is_nan(sv)) return nan_result(x, dv, sv);
    switch (k) {
    case 0:
        if (is_inf(dv) && is_inf(sv) && ((dv ^ sv) & SIGN64)) return invalid(x);
        h = d + s;
        break;
    case 1:
        if ((is_inf(dv) && is_zero(sv)) || (is_zero(dv) && is_inf(sv))) return invalid(x);
        h = d * s;
        break;
    case 4: case 5:
        if (is_inf(dv) && is_inf(sv) && !((dv ^ sv) & SIGN64)) return invalid(x);
        h = k == 4u ? d - s : s - d;
        break;
    default:                                                        /* the divisions */
        n = k == 6u ? d : s;
        q = k == 6u ? s : d;
        nv = x86_dbits(n);
        rv = x86_dbits(q);
        if ((is_zero(nv) && is_zero(rv)) || (is_inf(nv) && is_inf(rv))) return invalid(x);
        if (is_zero(rv)) {                                          /* by zero: ZE, a signed infinity (no host division) */
            if (is_finite(nv)) raise_x(x, FS_ZE);
            return x86_dval(((nv ^ rv) & SIGN64) | EXP64);
        }
        h = n / q;
        break;
    }
    r = precision(&x->cpu, h);
    rv = x86_dbits(r);
    if (!is_finite(dv) || !is_finite(sv)) return r;                 /* with an infinity: exact */
    if (is_inf(rv)) {                                               /* overflow: rounded up, to an infinity */
        raise_x(x, FS_OE | FS_PE);
        set_c1(&x->cpu, 1);
        return r;
    }
    if ((k == 1u && (is_zero(dv) || is_zero(sv))) || (k >= 6u && is_zero(nv))) return r;   /* exact */
    rounding_flags(x, k, d, s, r);
    return r;
}

/* FSQRT of d (finite, above 0): its root by the precision control; PE and C1 (d - r * r, exact, says which way). */
static double square_root(struct xbox *x, double d) {
    double r = precision(&x->cpu, x87_sqrt(d));
    rounding_flags(x, 8, d, 0.0, r);
    return r;
}

/* The status word whole: the C1 of a rounding left pending worked out (x87_settle keeps it so). */
static u32 x87_fsw(const struct x86 *c) {
    u32 up;
    s32 dir;
    u64 rv;
    if (!c->c1_op) return c->fsw;
    dir = rounding_of(c->c1_op - 1u, c->c1_a, c->c1_b, c->c1_r);
    rv = x86_dbits(c->c1_r);
    up = dir && !is_zero(rv) && (dir > 0) == !(rv & SIGN64);
    return (c->fsw & ~FS_C1) | (up ? FS_C1 : 0u);
}
static void x87_settle(struct x86 *c) {
    c->fsw = x87_fsw(c);
    c->c1_op = 0;
}

/* a compared with b: 0 >, 1 <, 2 =, 3 unordered. `quiet`: IE on an SNaN only (FUCOM); else on any NaN. */
static u32 compare(struct xbox *x, double a, double b, u32 quiet_nan) {
    u64 av = x86_dbits(a), bv = x86_dbits(b);
    if (is_nan(av) || is_nan(bv)) {
        if (!quiet_nan || is_snan(av) || is_snan(bv)) raise_x(x, FS_IE);
        return 3;
    }
    if (a > b) return 0;
    if (a < b) return 1;
    return 2;
}
static void compare_cc(struct x86 *c, u32 r) {                      /* FCOM's C3 C2 C0 (C1 0) */
    static const u8 c3[4] = {0, 0, 1, 1}, c2[4] = {0, 0, 0, 1}, c0[4] = {0, 1, 0, 1};
    set_cc(c, c3[r], c2[r], 0, c0[r]);
}
static void compare_eflags(struct x86 *c, u32 r) {                  /* FCOMI's ZF PF CF (OF SF AF 0) */
    static const u8 zf[4] = {0, 0, 1, 1}, pf[4] = {0, 0, 0, 1}, cf[4] = {0, 1, 0, 1};
    c->eflags = (c->eflags & ~(X86_ZF | X86_PF | X86_CF | X86_OF | X86_SF | X86_AF)) | (zf[r] ? X86_ZF : 0u) |
                (pf[r] ? X86_PF : 0u) | (cf[r] ? X86_CF : 0u);
}

/* ---------------------------------------------------------------- the transcendental functions */
#define PIO2_HI 1.5707963267948966
#define PIO2_LO 6.123233995736766e-17
#define PI_HI 3.141592653589793
#define PI_LO 1.2246467991473532e-16
#define PIO4_HI 0.7853981633974483
#define PIO4_LO 3.061616997868383e-17
#define PI3O4_HI 2.356194490192345
#define PI3O4_LO 9.184850993605148e-17
#define LN2_HI 0.6931471805599453
#define LN2_LO 2.3190468138462996e-17
#define INV_LN2_HI 1.4426950408889634
#define INV_LN2_LO 2.0355273740931033e-17

/* sin and cos of r, |r| <= pi/4 (a little more allowed), by their series. */
static double sin_poly(double r) {
    double z = r * r;
    double p = -1.0 / 121645100408832000.0;
    p = 1.0 / 355687428096000.0 + z * p;
    p = -1.0 / 1307674368000.0 + z * p;
    p = 1.0 / 6227020800.0 + z * p;
    p = -1.0 / 39916800.0 + z * p;
    p = 1.0 / 362880.0 + z * p;
    p = -1.0 / 5040.0 + z * p;
    p = 1.0 / 120.0 + z * p;
    p = -1.0 / 6.0 + z * p;
    return r + r * (z * p);
}
static double cos_poly(double r) {
    double z = r * r;
    double p = 1.0 / 2432902008176640000.0;
    p = -1.0 / 6402373705728000.0 + z * p;
    p = 1.0 / 20922789888000.0 + z * p;
    p = -1.0 / 87178291200.0 + z * p;
    p = 1.0 / 479001600.0 + z * p;
    p = -1.0 / 3628800.0 + z * p;
    p = 1.0 / 40320.0 + z * p;
    p = -1.0 / 720.0 + z * p;
    p = 1.0 / 24.0 + z * p;
    {
        double hz = 0.5 * z, w = 1.0 - hz;                          /* 1 - z/2 with its rounding kept */
        return w + (((1.0 - w) - hz) + z * (z * p));
    }
}
/* 2/pi as a 256-bit fraction, its most significant word first. */
static const u32 two_over_pi[8] = {0xA2F9836Eu, 0x4E441529u, 0xFC2757D1u, 0xF534DDC0u, 0xDB629599u, 0x3C439041u,
                                   0xFE5163ABu, 0xDEBBC561u};
/* The 32 bits of the little-endian number p (n words) from bit `at` up (bits below 0 read as 0). */
static u32 bits32(const u32 *p, u32 n, s32 at) {
    u32 wi, sh, lo, hi;
    if (at < 0) return at <= -32 ? 0u : bits32(p, n, 0) << (u32)(-at);
    wi = (u32)at >> 5;
    sh = (u32)at & 31u;
    lo = wi < n ? p[wi] : 0u;
    hi = wi + 1u < n ? p[wi + 1u] : 0u;
    return sh ? (lo >> sh) | (hi << (32u - sh)) : lo;
}
/* |x| from 2^20 to 2^63 reduced by pi/2 exactly (Payne and Hanek): |x| * 2/pi from the 256 bits of 2/pi, its
 * integer part's low bits the quadrant, its fraction (to nearest: -1/2 to 1/2) times pi/2 the result. */
static double reduce_big(u64 v, u32 *quadrant) {
    u64 m, t, carry, n;
    s32 e, bp;
    u32 p[11], w[3], q, neg = 0, z;
    double f;
    split(v, &m, &e);                                               /* |x| = m * 2^e, e from -32 to 10 */
    for (u32 i = 0; i < 11u; ++i) p[i] = 0;
    for (u32 j = 0; j < 8u; ++j) {                                  /* p = m * (2/pi * 2^256) */
        u32 cw = two_over_pi[7u - j];
        t = (u64)(u32)m * cw + p[j];
        p[j] = (u32)t;
        carry = t >> 32;
        t = (u64)(u32)(m >> 32) * cw + p[j + 1u] + carry;
        p[j + 1u] = (u32)t;
        carry = t >> 32;
        for (u32 k = j + 2u; carry && k < 11u; ++k) {
            t = (u64)p[k] + carry;
            p[k] = (u32)t;
            carry = t >> 32;
        }
    }
    bp = 256 - e;                                                   /* the binary point's place in p */
    q = bits32(p, 11, bp) & 3u;
    w[0] = bits32(p, 11, bp - 32);                                  /* the fraction's 96 first bits */
    w[1] = bits32(p, 11, bp - 64);
    w[2] = bits32(p, 11, bp - 96);
    if (w[0] >> 31) {                                               /* 1/2 or more: to the next integer, negative */
        q = (q + 1u) & 3u;
        neg = 1;
        w[0] = ~w[0];
        w[1] = ~w[1];
        w[2] = ~w[2] + 1u;
        if (!w[2] && !++w[1]) w[0]++;
    }
    *quadrant = q;
    n = ((u64)w[0] << 32) | w[1];
    z = 0;
    if (!n) {
        n = (u64)w[2] << 32;
        z = 64;
        if (!n) return 0.0;
    }
    {
        u32 k = clz64(n);
        if (k) n = (n << k) | (z ? 0u : ((u64)w[2] << 32) >> (64u - k));
        z += k;
    }
    f = x86_dval(((u64)(1022u - z) << 52) | ((n >> 11) & FRAC64));   /* n * 2^(-64 - z), its top 53 bits */
    f = f * PIO2_HI + f * PIO2_LO;
    return neg ? dneg(f) : f;
}
/* x (finite, |x| < 2^63) reduced by pi/2: x = k * pi/2 + r; the quadrant k mod 4. Below 2^20 by a three-part pi/2
 * (Cody and Waite: each product exact), from there exactly (reduce_big). */
static double reduce(double x, u32 *quadrant) {
    const double P1 = 1.5707963267341256, P2 = 6.077100506303966e-11, P3 = 2.0222662487959506e-21;
    double k, r, k4;
    if (!(dabs(x) < 1048576.0)) {
        u64 v = x86_dbits(x);
        u32 q;
        r = reduce_big(v & ~SIGN64, &q);
        if (v & SIGN64) {
            r = dneg(r);
            q = (0u - q) & 3u;
        }
        *quadrant = q;
        return r;
    }
    k = x87_round(x * 0.6366197723675814, 0);
    r = ((x - k * P1) - k * P2) - k * P3;
    k4 = k - 4.0 * x87_round(k * 0.25, 1);                          /* k mod 4 (exact while k is whole) */
    *quadrant = (u32)(s32)k4 & 3u;
    return r;
}
static void sin_cos(double x, double *s, double *c) {
    u32 q;
    double r = reduce(x, &q), sr = sin_poly(r), cr = cos_poly(r);
    switch (q) {
    case 0: *s = sr; *c = cr; break;
    case 1: *s = cr; *c = dneg(sr); break;
    case 2: *s = dneg(sr); *c = dneg(cr); break;
    default: *s = dneg(cr); *c = sr; break;
    }
    if (is_zero(x86_dbits(x))) *s = x;                              /* sin(-0) = -0 */
}
static double tan_of(double x) {
    u32 q;
    double r = reduce(x, &q), sr = sin_poly(r), cr = cos_poly(r);
    if (is_zero(x86_dbits(x))) return x;
    return (q & 1u) ? dneg(cr) / sr : sr / cr;
}

/* atan(z) for 0 <= z <= 1: atan(c) + atan((z - c) / (1 + z c)) with c the nearest eighth. */
static double atan01(double z) {
    static const u64 bits_hi[9] = {0, 0x3FBFD5BA9AAC2F6Eull, 0x3FCF5B75F92C80DDull, 0x3FD6F61941E4DEF1ull,
                                   0x3FDDAC670561BB4Full, 0x3FE1E00BABDEFEB4ull, 0x3FE4978FA3269EE1ull,
                                   0x3FE700A7C5784634ull, 0x3FE921FB54442D18ull};
    static const u64 bits_lo[9] = {0, 0xBC4CD37686760C17ull, 0x3C68AB6E3CF7AFBDull, 0xBC7C63AAE6F6E918ull,
                                   0x3C7A2B7F222F65E2ull, 0xBC5928DF287A668Full, 0x3C72419A87F2A458ull,
                                   0xBC78C34D25AADEF6ull, 0x3C81A62633145C07ull};
    s32 k = (s32)x87_round(z * 8.0, 0);
    double cst = (double)k * 0.125, u = (z - cst) / (1.0 + z * cst), w = u * u, p;
    p = -1.0 / 19.0;
    p = 1.0 / 17.0 + w * p;
    p = -1.0 / 15.0 + w * p;
    p = 1.0 / 13.0 + w * p;
    p = -1.0 / 11.0 + w * p;
    p = 1.0 / 9.0 + w * p;
    p = -1.0 / 7.0 + w * p;
    p = 1.0 / 5.0 + w * p;
    p = -1.0 / 3.0 + w * p;
    return x86_dval(bits_hi[k]) + (x86_dval(bits_lo[k]) + (u + u * (w * p)));
}
/* FPATAN: atan2(y, x) with the processor's signs and quadrants. */
static double atan2_of(double y, double x) {
    u64 yv = x86_dbits(y), xv = x86_dbits(x), ys = yv & SIGN64;
    double ay = dabs(y), ax = dabs(x), r;
    if (is_zero(yv)) {
        if (xv & SIGN64) return with_sign(PI_HI, ys);               /* -0 and negatives: pi */
        return y;
    }
    if (is_inf(yv)) {
        if (is_inf(xv)) return with_sign((xv & SIGN64) ? PI3O4_HI : PIO4_HI, ys);
        return with_sign(PIO2_HI, ys);
    }
    if (is_zero(xv)) return with_sign(PIO2_HI, ys);
    if (is_inf(xv)) return (xv & SIGN64) ? with_sign(PI_HI, ys) : with_sign(0.0, ys);
    if (ay <= ax) {
        r = atan01(ay / ax);
        if (xv & SIGN64) r = PI_HI - (r - PI_LO);
    } else {
        r = atan01(ax / ay);
        if (xv & SIGN64) r = PIO2_HI + (r + PIO2_LO);
        else r = PIO2_HI - (r - PIO2_LO);
    }
    return with_sign(r, ys);
}

/* log2(1 + t) for small t given as 2 atanh(s) / ln 2, s = t / (2 + t). */
static double log2_series(double s) {
    double w = s * s, p = 1.0 / 23.0, l;
    p = 1.0 / 21.0 + w * p;
    p = 1.0 / 19.0 + w * p;
    p = 1.0 / 17.0 + w * p;
    p = 1.0 / 15.0 + w * p;
    p = 1.0 / 13.0 + w * p;
    p = 1.0 / 11.0 + w * p;
    p = 1.0 / 9.0 + w * p;
    p = 1.0 / 7.0 + w * p;
    p = 1.0 / 5.0 + w * p;
    p = 1.0 / 3.0 + w * p;
    l = 2.0 * s + 2.0 * s * (w * p);                                /* ln(1 + t) */
    return l * INV_LN2_HI + l * INV_LN2_LO;
}
/* log2(v), v finite and > 0. */
static double log2_of(double v) {
    u64 b = x86_dbits(v), f;
    s32 e;
    double m;
    u32 be = (u32)(b >> 52) & 0x7FFu;
    if (be) {
        e = (s32)be - 1023;
        f = b & FRAC64;
    } else {
        u32 k = clz64(b & FRAC64) - 11u;
        f = ((b & FRAC64) << k) & FRAC64;
        e = -1022 - (s32)k;
    }
    m = x86_dval(0x3FF0000000000000ull | f);                        /* [1, 2) */
    if (m > 1.4142135623730951) {
        m *= 0.5;
        e++;
    }
    return (double)e + log2_series((m - 1.0) / (m + 1.0));
}
/* 2^x - 1 for |x| <= 1 (beyond too, less precisely): e^t - 1 with t = x ln 2, by its series. */
static double exp2m1(double xv) {
    double t = xv * LN2_HI + xv * LN2_LO, p = 1.0 / 6402373705728000.0;   /* 1/18! */
    static const double inv[17] = {1.0 / 355687428096000.0, 1.0 / 20922789888000.0, 1.0 / 1307674368000.0,
                                   1.0 / 87178291200.0, 1.0 / 6227020800.0, 1.0 / 479001600.0, 1.0 / 39916800.0,
                                   1.0 / 3628800.0, 1.0 / 362880.0, 1.0 / 40320.0, 1.0 / 5040.0, 1.0 / 720.0,
                                   1.0 / 120.0, 1.0 / 24.0, 1.0 / 6.0, 1.0 / 2.0, 1.0};
    for (u32 i = 0; i < 17u; ++i) p = inv[i] + t * p;
    return t * p;
}

/* ---------------------------------------------------------------- FPREM, FPREM1 */
/* r * 2^e exactly (r < 2^54), with sign s. */
static double exact(u32 s, u64 r, s32 e) {
    u32 f = 0;
    if (!r) return x86_dval((u64)s << 63);
    {
        u32 k = clz64(r);
        return make_double(s, e + 63 - (s32)k, r << k, &f);
    }
}
static void fprem(struct xbox *x, u32 ieee) {
    struct x86 *c = &x->cpu;
    double a, b;
    u64 av, bv, ma, mb, r;
    s32 ea, eb, d;
    u32 q = 0, s;
    if (!get2(x, &a, &b)) {
        put(c, 0, x86_dval(INDEFINITE));
        return;
    }
    av = x86_dbits(a);
    bv = x86_dbits(b);
    if (is_nan(av) || is_nan(bv)) {
        put(c, 0, nan_result(x, av, bv));
        set_cc(c, 0, 0, 0, 0);
        return;
    }
    if (is_inf(av) || is_zero(bv)) {
        put(c, 0, invalid(x));
        set_cc(c, 0, 0, 0, 0);
        return;
    }
    if (is_zero(av) || is_inf(bv)) {                                /* a itself, the quotient 0 */
        set_cc(c, 0, 0, 0, 0);
        return;
    }
    s = (u32)(av >> 63);
    split(av, &ma, &ea);
    split(bv, &mb, &eb);
    d = ea - eb;
    if (d >= 64) {                                                  /* partly: by b * 2^(d - 63), C2 1 */
        u32 n = 63;
        r = ma;
        if (r >= mb) r -= mb;
        for (u32 i = 0; i < n; ++i) {
            r <<= 1;
            if (r >= mb) r -= mb;
        }
        put(c, 0, exact(s, r, eb + d - (s32)n));
        c->fsw |= FS_C2;
        return;
    }
    if (d < 0) {
        if (ieee && d == -1 && ma > mb) {                           /* |a| > |b| / 2: rounds to 1 */
            put(c, 0, exact(s ^ 1u, 2u * mb - ma, ea));
            q = 1;
        }
    } else {
        r = ma;
        if (r >= mb) {
            r -= mb;
            q = 1;
        }
        for (s32 i = 0; i < d; ++i) {
            r <<= 1;
            q <<= 1;
            if (r >= mb) {
                r -= mb;
                q |= 1u;
            }
            q &= 0xFFu;
        }
        if (ieee && (2u * r > mb || (2u * r == mb && (q & 1u)))) {
            q++;
            r = mb - r;
            s ^= 1u;
        }
        put(c, 0, exact(s, r, eb));
    }
    set_cc(c, (q >> 1) & 1u, 0, q & 1u, (q >> 2) & 1u);
}

/* ---------------------------------------------------------------- memory operands */
/* m32 and m64 operands as doubles, an SNaN kept signaling (an operation's NaN rules see it as one; FLD quiets it). */
static double load_m32(struct xbox *x, u32 ea) {
    u32 v = xbox_read32(x, ea), e = (v >> 23) & 0xFFu, f = v & 0x7FFFFFu;
    if (e == 0xFFu && f) return x86_dval(((u64)(v >> 31) << 63) | EXP64 | ((u64)f << 29));   /* a NaN: its bits */
    return (double)x86_fval(v);                                     /* exact */
}
static double load_m64(struct xbox *x, u32 ea) {
    return x86_dval((u64)xbox_read32(x, ea) | ((u64)xbox_read32(x, ea + 4u) << 32));
}
/* FLD's: an SNaN raises IE and is quieted. */
static double loaded(struct xbox *x, double d) {
    u64 v = x86_dbits(d);
    if (!is_snan(v)) return d;
    raise_x(x, FS_IE);
    return x86_dval(v | QUIET64);
}
/* One step of a float's bits toward +infinity (up) or -infinity. */
static u32 float_step(u32 b, u32 up) {
    if (!(b & 0x7FFFFFFFu)) return up ? 0x00000001u : 0x80000001u;      /* from a zero: the smallest denormal */
    if (!(b >> 31) == !!up) return b + 1u;                         /* away from zero */
    return b - 1u;                                                  /* toward zero */
}
/* d (not a NaN) rounded to single precision by RC: the float's bits. */
static u32 float_by_rc(double d, u32 rc) {
    u32 r = x86_fbits((float)d);                                    /* to nearest */
    double back = (double)x86_fval(r);
    if (back != d) {
        if (rc == 1u && back > d) r = float_step(r, 0);             /* down */
        else if (rc == 2u && back < d) r = float_step(r, 1);        /* up */
        else if (rc == 3u && dabs(back) > dabs(d)) r = float_step(r, (u32)(x86_dbits(d) >> 63));   /* toward zero */
    }
    return r;
}
/* FST m32: the double rounded to single precision by RC; PE and C1 by the rounding; OE when the result rounded with
 * an unbounded exponent reaches 2^128; UE when it is below 2^-126 (tiny after rounding, as the processor) and the
 * store was not exact. */
static u32 to_m32(struct xbox *x, double d) {
    u64 v = x86_dbits(d);
    u32 rc = (x->cpu.fcw >> 10) & 3u, r;
    double back;
    set_c1(&x->cpu, 0);
    if (is_nan(v)) {
        if (is_snan(v)) raise_x(x, FS_IE);
        return ((u32)(v >> 63) << 31) | 0x7FC00000u | (u32)((v & FRAC64) >> 29);
    }
    r = float_by_rc(d, rc);
    back = (double)x86_fval(r);
    if (is_finite(v) && (is_inf(x86_dbits(back)) || !(dabs(d) < x86_dval((u64)(1023 + 128) << 52))))
        raise_x(x, FS_OE | FS_PE);
    rounded(x, back, back > d ? 1 : back < d ? -1 : 0);
    if (back != d && dabs(d) < x86_dval((u64)(1023 - 126) << 52) &&            /* (2^200 x: an unbounded exponent) */
        dabs((double)x86_fval(float_by_rc(scale2(d, 200), rc))) < x86_dval((u64)(1023 + 74) << 52))
        raise_x(x, FS_UE);
    return r;
}
/* FST m64: exact here (the registers are doubles): C1 0. */
static u64 to_m64(struct xbox *x, double d) {
    u64 v = x86_dbits(d);
    set_c1(&x->cpu, 0);
    if (is_snan(v)) {
        raise_x(x, FS_IE);
        v |= QUIET64;
    }
    return v;
}

/* The full tag word (FNSTENV, FNSAVE): 00 valid, 01 zero, 10 special, 11 empty; by physical register. An image kept
 * whole is special (exponent 0xFFFF, or unsupported). */
static u32 tag_word(const struct x86 *c) {
    u32 t = 0;
    for (u32 p = 0; p < 8u; ++p) {
        u32 tag;
        if ((c->fpu_empty >> p) & 1u) tag = 3;
        else if ((c->raw_live >> p) & 1u) tag = 2;
        else {
            u64 v = x86_dbits(c->st[p]);
            tag = is_zero(v) ? 1u : is_finite(v) ? 0u : 2u;
        }
        t |= tag << (2u * p);
    }
    return t;
}
/* An x87 register's 80-bit form (physical p): its image when it is kept whole. */
static void reg80(const struct x86 *c, u32 p, u8 out[10]) {
    if ((c->raw_live >> p) & 1u) {
        put64(out, c->mm[p]);
        put16(out + 8, c->raw_se[p]);
    } else {
        x87_to80(c->st[p], out);
    }
}
/* FRSTOR's, FXRSTOR's: an 80-bit form into physical register p, kept whole when a double cannot carry it (no
 * exception: the processor raises none at a load). */
static void reg80_load(struct x86 *c, u32 p, const u8 in[10]) {
    u32 f = 0, se = le16(in + 8);
    u64 m = le64(in);
    if (kept_whole(se, m)) {
        raw_put(c, p, se, m);
        return;
    }
    c->mm[p] = m;
    c->st[p] = from80(se, m, &f);
    c->raw_live &= ~(1u << p);
}

static void env_store(struct xbox *x, u32 ea, u32 o16) {
    struct x86 *c = &x->cpu;
    u32 tw = tag_word(c);
    x87_settle(c);
    if (o16) {
        xbox_write16(x, ea, c->fcw);
        xbox_write16(x, ea + 2u, c->fsw);
        xbox_write16(x, ea + 4u, tw);
        xbox_write16(x, ea + 6u, c->fip);
        xbox_write16(x, ea + 8u, 0);
        xbox_write16(x, ea + 10u, c->fdp);
        xbox_write16(x, ea + 12u, 0);
    } else {
        xbox_write32(x, ea, 0xFFFF0000u | c->fcw);
        xbox_write32(x, ea + 4u, 0xFFFF0000u | c->fsw);
        xbox_write32(x, ea + 8u, 0xFFFF0000u | tw);
        xbox_write32(x, ea + 12u, c->fip);
        xbox_write32(x, ea + 16u, (c->fop & 0x7FFu) << 16);
        xbox_write32(x, ea + 20u, c->fdp);
        xbox_write32(x, ea + 24u, 0xFFFF0000u);
    }
}
static void env_load(struct xbox *x, u32 ea, u32 o16) {
    struct x86 *c = &x->cpu;
    u32 fcw, fsw, tw, fip, fop = 0, fdp;
    if (o16) {
        fcw = xbox_read16(x, ea);
        fsw = xbox_read16(x, ea + 2u);
        tw = xbox_read16(x, ea + 4u);
        fip = xbox_read16(x, ea + 6u);
        fdp = xbox_read16(x, ea + 10u);
    } else {
        fcw = xbox_read16(x, ea);
        fsw = xbox_read16(x, ea + 4u);
        tw = xbox_read16(x, ea + 8u);
        fip = xbox_read32(x, ea + 12u);
        fop = (xbox_read32(x, ea + 16u) >> 16) & 0x7FFu;
        fdp = xbox_read32(x, ea + 20u);
    }
    if (x->fault.pending) return;
    c->fcw = fcw;
    c->fsw = fsw;
    c->c1_op = 0;
    c->fip = fip;
    c->fop = fop;
    c->fdp = fdp;
    c->fpu_empty = 0;
    for (u32 p = 0; p < 8u; ++p)
        if (((tw >> (2u * p)) & 3u) == 3u) c->fpu_empty |= 1u << p;
}

static void fninit(struct x86 *c) {
    c->fcw = 0x037Fu;
    c->fsw = 0;
    c->c1_op = 0;
    c->fpu_empty = 0xFFu;
    c->fop = c->fip = c->fdp = 0;
}

/* FBLD: 18 BCD digits and a sign. */
static double load_bcd(struct xbox *x, u32 ea) {
    u64 v = 0;
    u32 sign = xbox_read8(x, ea + 9u) >> 7;
    for (u32 i = 9u; i-- > 0u;) {
        u32 byte = xbox_read8(x, ea + i);
        v = (v << 6) + (v << 5) + (v << 2);                         /* v * 100 */
        v += (byte >> 4) * 10u + (byte & 15u);
    }
    {
        double d = double_of_s64(v);
        return sign ? dneg(d) : d;
    }
}
/* FBSTP: ST(0) rounded by RC to 18 BCD digits (PE and C1 by the rounding); out of range or NaN: IE, C1 0 and the
 * BCD indefinite. */
static void store_bcd(struct xbox *x, u32 ea, double d) {
    u8 out[10];
    u64 v;
    double r = x87_round(d, (x->cpu.fcw >> 10) & 3u);
    for (u32 i = 0; i < 10u; ++i) out[i] = 0;
    if (!int64_of(r, &v) || !(dabs(r) < 1e18)) {
        raise_x(x, FS_IE);
        set_c1(&x->cpu, 0);
        out[7] = 0xC0u;
        out[8] = out[9] = 0xFFu;
    } else {
        u32 lo9, hi9, digit[18];
        if (x86_dbits(r) & SIGN64) v = 0u - v;
        hi9 = (u32)xbox_udiv64(v, 1000000000u, &lo9);
        for (u32 k = 0; k < 9u; ++k) {
            digit[k] = lo9 % 10u;
            lo9 /= 10u;
            digit[9u + k] = hi9 % 10u;
            hi9 /= 10u;
        }
        for (u32 i = 0; i < 9u; ++i) out[i] = (u8)(digit[2u * i] | (digit[2u * i + 1u] << 4));
        if (x86_dbits(r) & SIGN64) out[9] = 0x80u;
        rounded(x, r, r > d ? 1 : r < d ? -1 : 0);
    }
    for (u32 i = 0; i < 10u; ++i) xbox_write8(x, ea + i, out[i]);
}

/* FIST, FISTP: ST(0) rounded by RC to `bytes` (2, 4, 8) (PE and C1 by the rounding); out of range or NaN: IE, C1 0
 * and the integer indefinite. */
static void store_int(struct xbox *x, u32 ea, u32 bytes, double d) {
    double r = x87_round(d, (x->cpu.fcw >> 10) & 3u);
    u64 v;
    s32 w;
    u32 ok;
    if (bytes == 8u) ok = int64_of(r, &v);
    else {
        ok = x87_int32(r, &w);
        if (ok && bytes == 2u && (w < -32768 || w > 32767)) ok = 0;
        v = (u64)(s64)w;
    }
    if (!ok) {
        raise_x(x, FS_IE);
        set_c1(&x->cpu, 0);
        v = bytes == 8u ? SIGN64 : bytes == 4u ? 0x80000000u : 0x8000u;
    } else {
        rounded(x, r, r > d ? 1 : r < d ? -1 : 0);
    }
    if (bytes == 2u) xbox_write16(x, ea, (u32)v);
    else if (bytes == 4u) xbox_write32(x, ea, (u32)v);
    else {
        xbox_write32(x, ea, (u32)v);
        xbox_write32(x, ea + 4u, (u32)(v >> 32));
    }
}

/* ---------------------------------------------------------------- the instructions */

/* ST(dst) = ST(dst) op value (k as arith); ok_value 0: the value's register was empty (already signalled). */
static void op_with(struct xbox *x, u32 k, u32 dst, double value, u32 ok_value) {
    double d;
    u32 ok = get(x, dst, &d);
    if (!ok || !ok_value) {                                         /* an empty operand: the indefinite */
        put(&x->cpu, dst, x86_dval(INDEFINITE));
        return;
    }
    put(&x->cpu, dst, arith(x, k, d, value));                      /* (C1 set by arith) */
}

static u32 cond_of(u32 eflags, u32 which) {                         /* FCMOVcc: B E BE U */
    switch (which) {
    case 0: return eflags & X86_CF;
    case 1: return eflags & X86_ZF;
    case 2: return eflags & (X86_CF | X86_ZF);
    default: return eflags & X86_PF;
    }
}

static u32 x87_memory(struct xbox *x, const struct x86_insn *in, u32 op, u32 reg) {
    struct x86 *c = &x->cpu;
    u32 ea = in->ea;
    double v, d;
    switch (op) {
    case 0: case 2: case 4: case 6: {                               /* arithmetic with m32real, m32int, m64real, m16int */
        if (op == 0u) v = load_m32(x, ea);
        else if (op == 2u) v = (double)(s32)xbox_read32(x, ea);
        else if (op == 4u) v = load_m64(x, ea);
        else v = (double)(s32)(s16)xbox_read16(x, ea);
        if (x->fault.pending) return 0;
        if (reg == 2u || reg == 3u) {                               /* FCOM FCOMP FICOM FICOMP */
            if (!get(x, 0, &d)) set_cc(c, 1, 1, 0, 1);
            else compare_cc(c, compare(x, d, v, 0));
            if (reg == 3u) pop(c);
            return 0;
        }
        op_with(x, reg, 0, v, 1);
        return 0;
    }
    case 1:
        switch (reg) {
        case 0:                                                     /* FLD m32 */
            v = load_m32(x, ea);
            if (x->fault.pending) return 0;
            push(x, loaded(x, v));
            return 0;
        case 2: case 3: {                                           /* FST FSTP m32 */
            u32 ok = get(x, 0, &d), bitsv = to_m32(x, d);
            (void)ok;
            xbox_write32(x, ea, bitsv);
            if (x->fault.pending) return 0;
            if (reg == 3u) pop(c);
            return 0;
        }
        case 4: env_load(x, ea, in->o16); return 0;                 /* FLDENV */
        case 5: {                                                   /* FLDCW */
            u32 w = xbox_read16(x, ea);
            if (x->fault.pending) return 0;
            c->fcw = (w & 0x1F7Fu) | 0x0040u;
            return 0;
        }
        case 6:                                                     /* FNSTENV, then every exception masked */
            env_store(x, ea, in->o16);
            if (x->fault.pending) return 0;
            c->fcw |= 0x3Fu;
            return 0;
        case 7: xbox_write16(x, ea, c->fcw); return 0;              /* FNSTCW */
        default: return 1u + X86_UD;
        }
    case 3:
        switch (reg) {
        case 0:                                                     /* FILD m32 */
            v = (double)(s32)xbox_read32(x, ea);
            if (x->fault.pending) return 0;
            push(x, v);
            return 0;
        case 2: case 3:                                             /* FIST FISTP m32 */
            get(x, 0, &d);
            store_int(x, ea, 4, d);
            if (x->fault.pending) return 0;
            if (reg == 3u) pop(c);
            return 0;
        case 5: {                                                   /* FLD m80: no exception (as the processor) */
            u32 f = 0, se, t;
            u64 m;
            m = (u64)xbox_read32(x, ea) | ((u64)xbox_read32(x, ea + 4u) << 32);
            se = xbox_read16(x, ea + 8u);
            if (x->fault.pending) return 0;
            t = (top_of(c) - 1u) & 7u;
            if (kept_whole(se, m) && ((c->fpu_empty >> t) & 1u)) {  /* kept whole (a full stack: the indefinite) */
                push(x, 0.0);
                raw_put(c, t, se, m);
                return 0;
            }
            push(x, from80(se, m, &f));
            return 0;
        }
        case 7: {                                                   /* FSTP m80: the register's form, as it is */
            u8 b[10];
            if (!empty(c, 0)) {
                reg80(c, phys(c, 0), b);
            } else {
                get(x, 0, &d);                                      /* (an empty one: IE SF, the indefinite) */
                x87_to80(d, b);
            }
            set_c1(c, 0);
            for (u32 i = 0; i < 10u; ++i) xbox_write8(x, ea + i, b[i]);
            if (x->fault.pending) return 0;
            pop(c);
            return 0;
        }
        default: return 1u + X86_UD;                                /* FISTTP (SSE3) and the rest */
        }
    case 5:
        switch (reg) {
        case 0:                                                     /* FLD m64 */
            v = load_m64(x, ea);
            if (x->fault.pending) return 0;
            push(x, loaded(x, v));
            return 0;
        case 2: case 3: {                                           /* FST FSTP m64 */
            u64 bitsv;
            get(x, 0, &d);
            bitsv = to_m64(x, d);
            xbox_write32(x, ea, (u32)bitsv);
            xbox_write32(x, ea + 4u, (u32)(bitsv >> 32));
            if (x->fault.pending) return 0;
            if (reg == 3u) pop(c);
            return 0;
        }
        case 4: {                                                   /* FRSTOR */
            u32 size = in->o16 ? 14u : 28u;
            u8 regs[80];
            for (u32 i = 0; i < 80u; ++i) regs[i] = (u8)xbox_read8(x, ea + size + i);
            if (x->fault.pending) return 0;
            env_load(x, ea, in->o16);
            if (x->fault.pending) return 0;
            for (u32 i = 0; i < 8u; ++i) reg80_load(c, phys(c, i), regs + 10u * i);
            return 0;
        }
        case 6: {                                                   /* FNSAVE, then FNINIT */
            u32 size = in->o16 ? 14u : 28u;
            env_store(x, ea, in->o16);
            for (u32 i = 0; i < 8u; ++i) {
                u8 b[10];
                reg80(c, phys(c, i), b);
                for (u32 j = 0; j < 10u; ++j) xbox_write8(x, ea + size + 10u * i + j, b[j]);
            }
            if (x->fault.pending) return 0;
            fninit(c);
            return 0;
        }
        case 7: x87_settle(c); xbox_write16(x, ea, c->fsw); return 0;   /* FNSTSW m16 */
        default: return 1u + X86_UD;
        }
    default:                                                        /* DF */
        switch (reg) {
        case 0:                                                     /* FILD m16 */
            v = (double)(s32)(s16)xbox_read16(x, ea);
            if (x->fault.pending) return 0;
            push(x, v);
            return 0;
        case 2: case 3:                                             /* FIST FISTP m16 */
            get(x, 0, &d);
            store_int(x, ea, 2, d);
            if (x->fault.pending) return 0;
            if (reg == 3u) pop(c);
            return 0;
        case 4:                                                     /* FBLD */
            v = load_bcd(x, ea);
            if (x->fault.pending) return 0;
            push(x, v);
            return 0;
        case 5: {                                                   /* FILD m64 */
            u64 q = (u64)xbox_read32(x, ea) | ((u64)xbox_read32(x, ea + 4u) << 32);
            if (x->fault.pending) return 0;
            push(x, double_of_s64(q));
            return 0;
        }
        case 6:                                                     /* FBSTP */
            get(x, 0, &d);
            store_bcd(x, ea, d);
            if (x->fault.pending) return 0;
            pop(c);
            return 0;
        case 7:                                                     /* FISTP m64 */
            get(x, 0, &d);
            store_int(x, ea, 8, d);
            if (x->fault.pending) return 0;
            pop(c);
            return 0;
        default: return 1u + X86_UD;                                /* FISTTP (SSE3) */
        }
    }
}

/* A compare of ST(0) with ST(i) (FCOM family: eflags 0; FCOMI family: eflags 1), then pops. */
static void compare_regs(struct xbox *x, u32 i, u32 quiet_nan, u32 eflags, u32 pops) {
    struct x86 *c = &x->cpu;
    double a, b;
    u32 r = 3;
    u32 ok0 = get(x, 0, &a), oki = get(x, i, &b);
    if (ok0 && oki) r = compare(x, a, b, quiet_nan);
    if (eflags) {
        compare_eflags(c, r);
        set_c1(c, 0);
    } else {
        compare_cc(c, r);
    }
    while (pops--) pop(c);
}

/* The moves between registers: each copies a value or an image whole, decodes nothing (no IE for an unsupported
 * encoding, as the processor); an empty source is a stack underflow (IE SF, the indefinite); C1 0. */
static void load_reg(struct xbox *x, u32 i) {                       /* FLD ST(i) */
    struct x86 *c = &x->cpu;
    u32 src = phys(c, i), t = (top_of(c) - 1u) & 7u;
    double b;
    if (((c->fpu_empty >> src) & 1u) || !((c->fpu_empty >> t) & 1u)) {    /* underflow, or overflow (push's) */
        get(x, i, &b);
        push(x, b);
        return;
    }
    set_top(c, t);
    reg_copy(c, t, src);
    set_c1(c, 0);
}
static void exchange(struct xbox *x, u32 i) {                       /* FXCH and its aliases */
    struct x86 *c = &x->cpu;
    u32 p0 = phys(c, 0), pi = phys(c, i), e0 = (c->fpu_empty >> p0) & 1u, ei = (c->fpu_empty >> pi) & 1u;
    double keep_st = c->st[p0];
    u64 keep_mm = c->mm[p0];
    u32 keep_se = c->raw_se[p0], keep_raw = (c->raw_live >> p0) & 1u;
    if (e0 || ei) raise_x(x, FS_IE | FS_SF);
    if (ei) put(c, 0, x86_dval(INDEFINITE));
    else reg_copy(c, p0, pi);
    if (e0) {
        put(c, i, x86_dval(INDEFINITE));
    } else {
        c->st[pi] = keep_st;
        c->mm[pi] = keep_mm;
        c->raw_se[pi] = (u16)keep_se;
        c->raw_live = (c->raw_live & ~(1u << pi)) | (keep_raw << pi);
        c->fpu_empty &= ~(1u << pi);
    }
    set_c1(c, 0);
}
static void store_reg(struct xbox *x, u32 i) {                      /* FST ST(i) (FSTP pops after it) */
    struct x86 *c = &x->cpu;
    double a;
    if (empty(c, 0)) {
        get(x, 0, &a);
        put(c, i, a);
    } else {
        reg_copy(c, phys(c, i), phys(c, 0));
    }
    set_c1(c, 0);
}
/* FCHS (negate 1), FABS (0): the sign bit changed, of a value or of an image kept whole (nothing decoded); C1 0. */
static void sign_op(struct xbox *x, u32 negate) {
    struct x86 *c = &x->cpu;
    u32 p = phys(c, 0);
    double a;
    if (empty(c, 0)) {
        get(x, 0, &a);
        put(c, 0, a);
    } else if ((c->raw_live >> p) & 1u) {
        c->raw_se[p] = (u16)(negate ? c->raw_se[p] ^ 0x8000u : c->raw_se[p] & 0x7FFFu);
    } else {
        c->st[p] = negate ? dneg(c->st[p]) : dabs(c->st[p]);
    }
    set_c1(c, 0);
}
/* FXAM: ST(0)'s class from its 80-bit form (an empty register: its content's sign). */
static void examine(struct x86 *c) {
    u32 p = phys(c, 0), se, e, sign;
    u64 mm;
    if ((c->raw_live >> p) & 1u) {
        se = c->raw_se[p];
        mm = c->mm[p];
    } else {
        u8 b[10];
        x87_to80(c->st[p], b);
        mm = le64(b);
        se = le16(b + 8);
    }
    sign = (se >> 15) & 1u;
    e = se & 0x7FFFu;
    if ((c->fpu_empty >> p) & 1u) set_cc(c, 1, 0, sign, 1);         /* empty */
    else if (e && !(mm >> 63)) set_cc(c, 0, 0, sign, 0);            /* unsupported */
    else if (e == 0x7FFFu) set_cc(c, 0, !(mm << 1), sign, 1);       /* infinity, NaN */
    else if (!e) set_cc(c, 1, mm != 0u, sign, 0);                   /* zero, denormal */
    else set_cc(c, 0, 1, sign, 0);                                  /* normal (a double's denormal is one in 80 bits) */
}
/* FCMOVcc: ST(i) copied to ST(0) when `move` (no exception for its encoding); an empty one: IE SF, the indefinite. */
static void conditional_move(struct xbox *x, u32 i, u32 move) {
    struct x86 *c = &x->cpu;
    if (empty(c, 0) || empty(c, i)) {
        raise_x(x, FS_IE | FS_SF);
        set_c1(c, 0);
        put(c, 0, x86_dval(INDEFINITE));
    } else if (move) {
        reg_copy(c, phys(c, 0), phys(c, i));
    }
}

static u32 x87_register(struct xbox *x, u32 op, u32 reg, u32 i) {
    struct x86 *c = &x->cpu;
    double a, b;
    u32 m = 0xC0u | (reg << 3) | i;
    switch (op) {
    case 0:                                                         /* D8: ST(0) = ST(0) op ST(i) */
        if (reg == 2u || reg == 3u) {
            compare_regs(x, i, 0, 0, reg == 3u);
            return 0;
        }
        {
            u32 ok = get(x, i, &b);
            op_with(x, reg, 0, b, ok);
        }
        return 0;
    case 4: case 6:                                                 /* DC, DE: ST(i) = ST(i) op ST(0) (4 5, 6 7 swapped) */
        if (reg == 2u || reg == 3u) {                               /* FCOM2 FCOMP3 (DC); FCOMP5, FCOMPP (DE) */
            if (op == 6u && reg == 3u) {
                if (i != 1u) return 1u + X86_UD;
                compare_regs(x, 1, 0, 0, 2);
                return 0;
            }
            compare_regs(x, i, 0, 0, op == 6u || reg == 3u);
            return 0;
        }
        {
            u32 ok = get(x, 0, &a), k = reg >= 4u ? reg ^ 1u : reg;
            if (!ok) {
                put(c, i, x86_dval(INDEFINITE));
            } else {
                op_with(x, k, i, a, 1);
            }
            if (op == 6u) pop(c);
        }
        return 0;
    case 1:                                                         /* D9 */
        switch (reg) {
        case 0: load_reg(x, i); return 0;                           /* FLD ST(i) */
        case 1: exchange(x, i); return 0;                           /* FXCH */
        case 2:
            if (i == 0u) return 0;                                  /* FNOP */
            return 1u + X86_UD;
        case 3:                                                     /* FSTP1: as FSTP ST(i), but an empty ST(0) */
            if (!empty(c, 0)) reg_copy(c, phys(c, i), phys(c, 0));  /* is only popped (no check: what the PC does) */
            set_c1(c, 0);
            pop(c);
            return 0;
        case 4:
            switch (i) {
            case 0: sign_op(x, 1); return 0;                        /* FCHS */
            case 1: sign_op(x, 0); return 0;                        /* FABS */
            case 4:                                                 /* FTST */
                if (!get(x, 0, &a)) set_cc(c, 1, 1, 0, 1);
                else compare_cc(c, compare(x, a, 0.0, 0));
                return 0;
            case 5: examine(c); return 0;                           /* FXAM */
            default: return 1u + X86_UD;
            }
        case 5: {                                                   /* the constants */
            static const u64 k[7] = {0x3FF0000000000000ull, 0x400A934F0979A371ull, 0x3FF71547652B82FEull,
                                     0x400921FB54442D18ull, 0x3FD34413509F79FFull, 0x3FE62E42FEFA39EFull, 0};
            if (i == 7u) return 1u + X86_UD;
            push(x, x86_dval(k[i]));
            return 0;
        }
        case 6:
            switch (i) {
            case 0: {                                               /* F2XM1 */
                u64 v;
                if (!get(x, 0, &a)) { put(c, 0, a); return 0; }
                v = x86_dbits(a);
                if (is_nan(v)) a = quiet(x, v);
                else if (is_inf(v)) a = (v & SIGN64) ? -1.0 : a;
                else if (!is_zero(v)) a = exp2m1(a);
                put(c, 0, a);
                set_c1(c, 0);
                return 0;
            }
            case 1: {                                               /* FYL2X */
                u64 xv, yv;
                double l;
                if (!get2(x, &a, &b)) { pop(c); put(c, 0, x86_dval(INDEFINITE)); return 0; }
                xv = x86_dbits(a);
                yv = x86_dbits(b);
                if (is_nan(xv) || is_nan(yv)) l = nan_result(x, xv, yv);
                else if ((xv & SIGN64) && !is_zero(xv)) l = invalid(x);
                else {
                    if (is_zero(xv)) {
                        if (is_zero(yv)) { l = invalid(x); goto fyl2x_done; }
                        if (is_finite(yv)) raise_x(x, FS_ZE);
                        l = x86_dval(SIGN64 | EXP64);
                    } else if (is_inf(xv)) {
                        l = a;
                    } else {
                        l = log2_of(a);
                    }
                    if ((is_inf(x86_dbits(l)) && is_zero(yv)) || (is_zero(x86_dbits(l)) && is_inf(yv))) l = invalid(x);
                    else l = b * l;
                }
            fyl2x_done:
                pop(c);
                put(c, 0, l);
                set_c1(c, 0);
                return 0;
            }
            case 2: {                                               /* FPTAN: tan, then 1 pushed */
                u64 v;
                if (!get(x, 0, &a)) { put(c, 0, a); push(x, x86_dval(INDEFINITE)); return 0; }
                v = x86_dbits(a);
                c->fsw &= ~FS_C2;
                if (is_nan(v)) { put(c, 0, quiet(x, v)); push(x, x86_dval(x86_dbits(c->st[phys(c, 0)]))); return 0; }
                if (is_inf(v)) { put(c, 0, invalid(x)); push(x, x86_dval(INDEFINITE)); return 0; }
                if (!(dabs(a) < 9223372036854775808.0)) { c->fsw |= FS_C2; return 0; }
                put(c, 0, tan_of(a));
                push(x, 1.0);
                return 0;
            }
            case 3: {                                               /* FPATAN */
                u64 xv, yv;
                double r;
                if (!get2(x, &a, &b)) { pop(c); put(c, 0, x86_dval(INDEFINITE)); return 0; }
                xv = x86_dbits(a);
                yv = x86_dbits(b);
                r = (is_nan(xv) || is_nan(yv)) ? nan_result(x, yv, xv) : atan2_of(b, a);
                pop(c);
                put(c, 0, r);
                set_c1(c, 0);
                return 0;
            }
            case 4: {                                               /* FXTRACT */
                u64 v;
                double sig, ex;
                if (!get(x, 0, &a)) { put(c, 0, a); push(x, a); return 0; }
                v = x86_dbits(a);
                if (is_nan(v)) sig = ex = quiet(x, v);
                else if (is_inf(v)) { sig = a; ex = x86_dval(EXP64); }
                else if (is_zero(v)) {
                    raise_x(x, FS_ZE);
                    sig = a;
                    ex = x86_dval(SIGN64 | EXP64);
                } else {
                    u64 mm;
                    s32 e;
                    split(v, &mm, &e);
                    ex = (double)(e + 52);
                    sig = x86_dval((v & SIGN64) | 0x3FF0000000000000ull | (mm & FRAC64));
                }
                put(c, 0, ex);
                push(x, sig);
                return 0;
            }
            case 5: fprem(x, 1); return 0;                          /* FPREM1 */
            case 6: set_top(c, top_of(c) - 1u); set_c1(c, 0); return 0;   /* FDECSTP */
            default: set_top(c, top_of(c) + 1u); set_c1(c, 0); return 0;  /* FINCSTP */
            }
        default:                                                    /* D9 F8-FF */
            switch (i) {
            case 0: fprem(x, 0); return 0;                          /* FPREM */
            case 1: {                                               /* FYL2XP1 */
                u64 xv, yv;
                double l;
                if (!get2(x, &a, &b)) { pop(c); put(c, 0, x86_dval(INDEFINITE)); return 0; }
                xv = x86_dbits(a);
                yv = x86_dbits(b);
                if (is_nan(xv) || is_nan(yv)) l = nan_result(x, xv, yv);
                else if (!(a > -1.0) || is_inf(xv)) l = is_inf(xv) && !(xv & SIGN64) ? (is_zero(yv) ? invalid(x) : b * a)
                                                                                     : invalid(x);
                else {
                    l = is_zero(xv) ? a : log2_series(a / (2.0 + a));
                    if (is_zero(x86_dbits(l)) && is_inf(yv)) l = invalid(x);
                    else l = b * l;
                }
                pop(c);
                put(c, 0, l);
                set_c1(c, 0);
                return 0;
            }
            case 2: {                                               /* FSQRT */
                u64 v;
                if (!get(x, 0, &a)) { put(c, 0, a); return 0; }
                v = x86_dbits(a);
                set_c1(c, 0);
                if (is_nan(v)) a = quiet(x, v);
                else if ((v & SIGN64) && !is_zero(v)) a = invalid(x);
                else if (!is_zero(v) && !is_inf(v)) a = square_root(x, a);   /* (PE, C1) */
                put(c, 0, a);
                return 0;
            }
            case 3: {                                               /* FSINCOS: ST(0) sin, cos pushed */
                u64 v;
                double s, co;
                if (!get(x, 0, &a)) { put(c, 0, a); push(x, x86_dval(INDEFINITE)); return 0; }
                v = x86_dbits(a);
                c->fsw &= ~FS_C2;
                if (is_nan(v)) { a = quiet(x, v); put(c, 0, a); push(x, a); return 0; }
                if (is_inf(v)) { put(c, 0, invalid(x)); push(x, x86_dval(INDEFINITE)); return 0; }
                if (!(dabs(a) < 9223372036854775808.0)) { c->fsw |= FS_C2; return 0; }
                sin_cos(a, &s, &co);
                put(c, 0, s);
                push(x, co);
                return 0;
            }
            case 4:                                                 /* FRNDINT */
                if (!get(x, 0, &a)) { put(c, 0, a); return 0; }
                set_c1(c, 0);
                if (is_nan(x86_dbits(a))) a = quiet(x, x86_dbits(a));
                else {
                    double r = x87_round(a, (c->fcw >> 10) & 3u);
                    rounded(x, r, r > a ? 1 : r < a ? -1 : 0);
                    a = r;
                }
                put(c, 0, a);
                return 0;
            case 5: {                                               /* FSCALE */
                u64 av, sv;
                double r;
                if (!get2(x, &a, &b)) { put(c, 0, x86_dval(INDEFINITE)); return 0; }
                av = x86_dbits(a);
                sv = x86_dbits(b);
                if (is_nan(av) || is_nan(sv)) r = nan_result(x, av, sv);
                else if (is_inf(sv)) {
                    if (sv & SIGN64) r = is_inf(av) ? invalid(x) : with_sign(0.0, av);
                    else r = is_zero(av) ? invalid(x) : with_sign(x86_dval(EXP64), av);
                } else if (is_zero(av) || is_inf(av)) {
                    r = a;
                } else {
                    double t = x87_round(b, 3);
                    s32 n = dabs(t) > 100000.0 ? ((sv & SIGN64) ? -100000 : 100000) : (s32)t;
                    u64 mm;
                    s32 e;
                    u32 f = 0;
                    split(av, &mm, &e);
                    r = make_double((u32)(av >> 63), e + 52 + n, mm << 11, &f);   /* mm * 2^(e + n) */
                    if (f) raise_x(x, f);
                }
                put(c, 0, r);
                set_c1(c, 0);
                return 0;
            }
            default: {                                              /* FSIN FCOS */
                u64 v;
                double s, co;
                if (!get(x, 0, &a)) { put(c, 0, a); return 0; }
                v = x86_dbits(a);
                c->fsw &= ~FS_C2;
                if (is_nan(v)) { put(c, 0, quiet(x, v)); return 0; }
                if (is_inf(v)) { put(c, 0, invalid(x)); return 0; }
                if (!(dabs(a) < 9223372036854775808.0)) { c->fsw |= FS_C2; return 0; }
                sin_cos(a, &s, &co);
                put(c, 0, i == 6u ? s : co);
                set_c1(c, 0);
                return 0;
            }
            }
        }
    case 2:                                                         /* DA */
        if (reg < 4u) {                                             /* FCMOVB FCMOVE FCMOVBE FCMOVU */
            conditional_move(x, i, cond_of(c->eflags, reg) != 0u);
            return 0;
        }
        if (m == 0xE9u) {                                           /* FUCOMPP */
            compare_regs(x, 1, 1, 0, 2);
            return 0;
        }
        return 1u + X86_UD;
    case 3:                                                         /* DB */
        if (reg < 4u) {                                             /* FCMOVNB FCMOVNE FCMOVNBE FCMOVNU */
            conditional_move(x, i, cond_of(c->eflags, reg) == 0u);
            return 0;
        }
        if (reg == 4u) {
            switch (i) {
            case 0: case 1: case 4: return 0;                       /* FENI FDISI FSETPM: nothing on this one */
            case 2: c->fsw &= ~0x80FFu; return 0;                   /* FNCLEX */
            case 3: fninit(c); return 0;                            /* FNINIT */
            default: return 1u + X86_UD;
            }
        }
        if (reg == 5u || reg == 6u) {                               /* FUCOMI FCOMI */
            compare_regs(x, i, reg == 5u, 1, 0);
            return 0;
        }
        return 1u + X86_UD;
    case 5:                                                         /* DD */
        switch (reg) {
        case 0: c->fpu_empty |= 1u << phys(c, i); return 0;         /* FFREE */
        case 1: exchange(x, i); return 0;                           /* FXCH4 */
        case 2: case 3:                                             /* FST FSTP ST(i) */
            store_reg(x, i);
            if (reg == 3u) pop(c);
            return 0;
        case 4: case 5:                                             /* FUCOM FUCOMP */
            compare_regs(x, i, 1, 0, reg == 5u);
            return 0;
        default: return 1u + X86_UD;
        }
    default:                                                        /* DF */
        switch (reg) {
        case 0: c->fpu_empty |= 1u << phys(c, i); pop(c); return 0; /* FFREEP */
        case 1: exchange(x, i); return 0;                           /* FXCH7 */
        case 2: case 3:                                             /* FSTP8 FSTP9 */
            store_reg(x, i);
            pop(c);
            return 0;
        case 4:
            if (i == 0u) {                                          /* FNSTSW AX */
                x87_settle(c);
                x->cpu.r[X86_EAX] = (x->cpu.r[X86_EAX] & 0xFFFF0000u) | (c->fsw & 0xFFFFu);
                return 0;
            }
            return 1u + X86_UD;
        case 5: case 6:                                             /* FUCOMIP FCOMIP */
            compare_regs(x, i, reg == 5u, 1, 1);
            return 0;
        default: return 1u + X86_UD;
        }
    }
}

u32 x87_execute(struct xbox *x, const struct x86_insn *in) {
    struct x86 *c = &x->cpu;
    u32 op = in->op & 7u, m = in->modrm, reg = (m >> 3) & 7u, control;
    x->sys.own[X86_OWN_X87_UNSUPPORTED] = 0;
    /* the control instructions leave the last instruction's pointers alone */
    if (m < 0xC0u) control = (op == 1u && reg >= 4u) || (op == 5u && (reg == 4u || reg == 6u || reg == 7u));
    else control = (op == 3u && reg == 4u) || (op == 7u && reg == 4u);
    if (m < 0xC0u) {
        /* A memory operand that faults: the instruction did not happen, its status word and pointers as before. */
        u32 fsw = c->fsw, c1_op = c->c1_op, fop = c->fop, fip = c->fip, fdp = c->fdp, r;
        if (!control) {
            c->fop = ((op << 8) | m) & 0x7FFu;
            c->fip = in->eip;
            c->fdp = in->ea;
        }
        r = x87_memory(x, in, op, reg);
        if (x->fault.pending) {
            c->fsw = fsw;
            c->c1_op = c1_op;                                       /* (its operands kept: only stores fault) */
            c->fop = fop;
            c->fip = fip;
            c->fdp = fdp;
        }
        return r;
    }
    if (!control) {
        c->fop = ((op << 8) | m) & 0x7FFu;
        c->fip = in->eip;
    }
    return x87_register(x, op, reg, m & 7u);
}

/* ---------------------------------------------------------------- MMX's view of the registers */
void x87_mmx_enter(struct x86 *c) {
    c->fsw &= ~0x3800u;
    c->fpu_empty = 0;
}
u64 x87_mmx_get(const struct x86 *c, u32 i) {
    i &= 7u;
    if ((c->raw_live >> i) & 1u) return c->mm[i];
    return significand(c->st[i]);
}
void x87_mmx_set(struct x86 *c, u32 i, u64 v) {
    i &= 7u;
    raw_put(c, i, 0xFFFFu, v);
}

/* ---------------------------------------------------------------- the FXSAVE image */
void x86_fx_save(const struct x86 *c, u8 image[512]) {
    for (u32 i = 0; i < 512u; ++i) image[i] = 0;
    put16(image, (u16)c->fcw);
    put16(image + 2, (u16)x87_fsw(c));
    image[4] = (u8)(~c->fpu_empty & 0xFFu);
    put16(image + 6, (u16)(c->fop & 0x7FFu));
    put32(image + 8, c->fip);
    put32(image + 16, c->fdp);
    put32(image + 24, c->mxcsr);
    put32(image + 28, 0x0000FFBFu);
    for (u32 i = 0; i < 8u; ++i) reg80(c, (((c->fsw >> 11) & 7u) + i) & 7u, image + 32 + 16u * i);
    for (u32 i = 0; i < 8u; ++i)
        for (u32 j = 0; j < 4u; ++j) put32(image + 160 + 16u * i + 4u * j, c->xmm[i][j]);
}

void x86_fx_load(struct x86 *c, const u8 image[512]) {
    c->fcw = le16(image);
    c->fsw = le16(image + 2);
    c->c1_op = 0;
    c->fpu_empty = ~(u32)image[4] & 0xFFu;
    c->fop = le16(image + 6) & 0x7FFu;
    c->fip = le32(image + 8);
    c->fdp = le32(image + 16);
    c->mxcsr = le32(image + 24);
    for (u32 i = 0; i < 8u; ++i) reg80_load(c, (((c->fsw >> 11) & 7u) + i) & 7u, image + 32 + 16u * i);
    for (u32 i = 0; i < 8u; ++i)
        for (u32 j = 0; j < 4u; ++j) c->xmm[i][j] = le32(image + 160 + 16u * i + 4u * j);
}
