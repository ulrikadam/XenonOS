/* XBOX.XOA (GPL-2.0): the processor, an Intel Pentium III interpreted: decoding, the integer and system instructions.
 *
 * The first Xbox runs its games at CPL 0, in 32-bit flat protected mode with paging: every instruction is allowed,
 * CS DS ES SS have base 0, FS and GS the bases kept in x->cpu (fs_base: the thread's KPCR). One processor.
 *
 * x86_run decodes each instruction from the guest's memory every time it runs it (no cache of decoded instructions:
 * code that writes itself just works) and does it at once. What changes at every instruction stays in the host's
 * registers (struct run below, a local whose address goes only to inline helpers): where the processor is, how many
 * instructions ran, the code page's host pointer, and the arithmetic flags, kept as the last operation that set them
 * and worked out only when something reads them. The console's processor waits dozens of cycles when it reads back a
 * value it has just written to memory: those values reach x->cpu only before another part is called (a device's
 * page, a port, the kernel) and at the end. The eight registers live in x->cpu.r.
 *
 * Undefined flags (Intel's manual leaves them so), as chosen here: MUL and IMUL set SF ZF PF from the result's low
 * half and clear AF; AND OR XOR TEST clear AF; the shifts clear AF and set OF as for a count of 1; BT BTS BTR BTC
 * leave OF SF AF PF; DIV and IDIV leave every flag; BSF and BSR leave CF OF SF AF PF; AAA AAS set SF ZF PF from AL and
 * clear OF; DAA DAS clear OF; AAM AAD clear OF AF CF. SHLD and SHRD of 16 bits by more than 16 shift through the 32
 * bits of both operands. POPF, POPFD and IRET write CF PF AF ZF SF TF IF DF OF IOPL NT AC ID (RF, VM, VIF, VIP stay 0).
 * The trap flag raises #DB after the next instruction (reported as a trap: EIP after it). */
#include "x86_interne.h"

/* ---------------------------------------------------------------- the flags, worked out when read
 * The last instruction that set the arithmetic flags is kept as what it was (LZ_*), its operands and its result.
 * Values are kept with their sign in bit 31: an 8-bit value shifted left by 24, a 16-bit one by 16 (`sh`, in bits
 * 4-8 of op), so that the carry, the overflow, the zero and the sign read the same at every size; the parity and the
 * adjust flag look at the value's own low byte. INC, DEC and the shifts keep CF in fl. */
enum { LZ_NONE, LZ_ADD, LZ_ADC, LZ_SUB, LZ_SBB, LZ_LOGIC, LZ_INC, LZ_DEC, LZ_SHL, LZ_SHR, LZ_SAR, LZ_MUL };
#define ARITH (X86_CF | X86_PF | X86_AF | X86_ZF | X86_SF | X86_OF)
#define LZ(kind, sh) ((u32)(kind) | ((u32)(sh) << 4))
#define LIKELY(c) __builtin_expect(!!(c), 1)
#define UNLIKELY(c) __builtin_expect(!!(c), 0)

/* 1 when the byte v has an even number of ones (PF). */
static inline u32 parity_even(u32 v) {
    v &= 0xFFu;
    v ^= v >> 4;
    return ((0x6996u >> (v & 15u)) & 1u) ^ 1u;
}

/* The whole EFLAGS from the kept operation and the other flags (fl). */
static u32 flags_of(u32 op, u32 res, u32 a, u32 b, u32 fl) {
    u32 sh = op >> 4, cf, of, af = 0;
    switch (op & 15u) {
    case LZ_NONE: return fl;
    case LZ_ADD: cf = res < a; of = ((a ^ res) & (b ^ res)) >> 31; af = ((a ^ b ^ res) >> sh) & X86_AF; break;
    case LZ_ADC: cf = res <= a; of = ((a ^ res) & (b ^ res)) >> 31; af = ((a ^ b ^ res) >> sh) & X86_AF; break;
    case LZ_SUB: cf = a < b; of = ((a ^ b) & (a ^ res)) >> 31; af = ((a ^ b ^ res) >> sh) & X86_AF; break;
    case LZ_SBB: cf = a <= b; of = ((a ^ b) & (a ^ res)) >> 31; af = ((a ^ b ^ res) >> sh) & X86_AF; break;
    case LZ_INC: cf = fl & 1u; of = ((a ^ res) & (b ^ res)) >> 31; af = ((a ^ b ^ res) >> sh) & X86_AF; break;
    case LZ_DEC: cf = fl & 1u; of = ((a ^ b) & (a ^ res)) >> 31; af = ((a ^ b ^ res) >> sh) & X86_AF; break;
    case LZ_SHL: cf = fl & 1u; of = (res >> 31) ^ cf; break;
    case LZ_SHR: cf = fl & 1u; of = a >> 31; break;
    case LZ_SAR: cf = fl & 1u; of = 0; break;
    case LZ_MUL: cf = of = a; break;
    default: cf = of = 0; break;                                    /* LZ_LOGIC */
    }
    return (fl & ~ARITH) | cf | (parity_even(res >> sh) << 2) | af | ((u32)(res == 0u) << 6) | ((res >> 31) << 7) |
           (of << 11);
}

/* ---------------------------------------------------------------- the run's own state (host registers) */
struct run {
    u32 op, res, a, b, fl;      /* the flags: the last operation that set them (LZ_*), and all the others in fl */
    u32 eip;                    /* the next instruction */
    u32 start;                  /* the instruction under way (its first byte, prefixes included) */
    u32 done;                   /* instructions run in this run */
    u32 slow;                   /* another part was called during this instruction: look at x->fault and x->stop */
    u64 c0;                     /* x->cycles when done was 0 */
};

X86_INLINE u32 eflags_now(const struct run *R) { return flags_of(R->op, R->res, R->a, R->b, R->fl); }
X86_INLINE void materialize(struct run *R) {
    R->fl = eflags_now(R);
    R->op = LZ_NONE;
}
X86_INLINE u32 cf_of(const struct run *R) {
    switch (R->op & 15u) {
    case LZ_ADD: return R->res < R->a;
    case LZ_ADC: return R->res <= R->a;
    case LZ_SUB: return R->a < R->b;
    case LZ_SBB: return R->a <= R->b;
    case LZ_LOGIC: return 0;
    case LZ_MUL: return R->a;
    default: return R->fl & 1u;
    }
}
X86_INLINE u32 zf_of(const struct run *R) { return (R->op & 15u) != LZ_NONE ? R->res == 0u : (R->fl >> 6) & 1u; }

/* Condition cc (the low nibble of Jcc, SETcc, CMOVcc): 1 when it holds. A compare and a logic operation are read
 * without working out the flags. */
X86_INLINE u32 cond(const struct run *R, u32 cc) {
    u32 k = R->op & 15u, t, f;
    switch (cc >> 1) {
    case 1: t = k == LZ_SUB ? R->a < R->b : cf_of(R); break;                              /* B */
    case 2: t = zf_of(R); break;                                                          /* Z */
    case 3:                                                                               /* BE */
        if (k == LZ_SUB) t = R->a <= R->b;
        else if (k == LZ_LOGIC) t = R->res == 0u;
        else t = (eflags_now(R) & (X86_CF | X86_ZF)) != 0u;
        break;
    case 4: t = k != LZ_NONE ? R->res >> 31 : (R->fl >> 7) & 1u; break;                   /* S */
    case 6:                                                                               /* L */
        if (k == LZ_SUB) t = (s32)R->a < (s32)R->b;
        else if (k == LZ_LOGIC) t = R->res >> 31;
        else { f = eflags_now(R); t = ((f >> 7) ^ (f >> 11)) & 1u; }
        break;
    case 7:                                                                               /* LE */
        if (k == LZ_SUB) t = (s32)R->a <= (s32)R->b;
        else if (k == LZ_LOGIC) t = (s32)R->res <= 0;
        else { f = eflags_now(R); t = ((f >> 6) | ((f >> 7) ^ (f >> 11))) & 1u; }
        break;
    case 0: t = (eflags_now(R) >> 11) & 1u; break;                                        /* O */
    default: t = (eflags_now(R) >> 2) & 1u; break;                                        /* P */
    }
    return t ^ (cc & 1u);
}

/* Before another part is called: x->cpu whole (EIP on the instruction), the time counted. After it: the flags and the
 * time taken again from the machine (it may have changed them), and a look at x->fault and x->stop to come. */
X86_INLINE void sync_out(struct xbox *x, const struct run *R) {
    x->cpu.eip = R->start;
    x->cpu.eflags = eflags_now(R) | 2u;
    x->cycles = R->c0 + R->done;
}
X86_INLINE void sync_in(struct xbox *x, struct run *R) {
    R->fl = x->cpu.eflags | 2u;
    R->op = LZ_NONE;
    R->c0 = x->cycles - R->done;
    R->slow = 1;
}

/* ---------------------------------------------------------------- the guest's memory */
X86_INLINE u32 rd_slow(struct xbox *x, struct run *R, u32 va, u32 n) {
    u32 v;
    sync_out(x, R);
    v = mem_read(x, va, n);
    sync_in(x, R);
    return v;
}
X86_INLINE void wr_slow(struct xbox *x, struct run *R, u32 va, u32 n, u32 v) {
    sync_out(x, R);
    mem_write(x, va, n, v);
    sync_in(x, R);
}
X86_INLINE u32 rd8(struct xbox *x, struct run *R, u32 va) {
    u32 e = x->pages[va >> 12];
    if (LIKELY((e & XBOX_PTE_READ_FAST) == XBOX_PTE_READ_FAST)) return x->ram[(e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)];
    return rd_slow(x, R, va, 1u);
}
X86_INLINE u32 rd16(struct xbox *x, struct run *R, u32 va) {
    u32 e = x->pages[va >> 12];
    if (LIKELY((e & XBOX_PTE_READ_FAST) == XBOX_PTE_READ_FAST && (va & 0xFFFu) <= 0xFFEu))
        return le16(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)));
    return rd_slow(x, R, va, 2u);
}
X86_INLINE u32 rd32(struct xbox *x, struct run *R, u32 va) {
    u32 e = x->pages[va >> 12];
    if (LIKELY((e & XBOX_PTE_READ_FAST) == XBOX_PTE_READ_FAST && (va & 0xFFFu) <= 0xFFCu))
        return le32(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)));
    return rd_slow(x, R, va, 4u);
}
X86_INLINE void wr8(struct xbox *x, struct run *R, u32 va, u32 v) {
    u32 e = x->pages[va >> 12];
    if (LIKELY((e & XBOX_PTE_WRITE_MASK) == XBOX_PTE_WRITE_FAST)) x->ram[(e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)] = (u8)v;
    else wr_slow(x, R, va, 1u, v & 0xFFu);
}
X86_INLINE void wr16(struct xbox *x, struct run *R, u32 va, u32 v) {
    u32 e = x->pages[va >> 12];
    if (LIKELY((e & XBOX_PTE_WRITE_MASK) == XBOX_PTE_WRITE_FAST && (va & 0xFFFu) <= 0xFFEu))
        put16(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)), (u16)v);
    else wr_slow(x, R, va, 2u, v & 0xFFFFu);
}
X86_INLINE void wr32(struct xbox *x, struct run *R, u32 va, u32 v) {
    u32 e = x->pages[va >> 12];
    if (LIKELY((e & XBOX_PTE_WRITE_MASK) == XBOX_PTE_WRITE_FAST && (va & 0xFFFu) <= 0xFFCu))
        put32(x->ram + ((e & XBOX_PTE_RAM_FRAME) | (va & 0xFFFu)), v);
    else wr_slow(x, R, va, 4u, v);
}
X86_INLINE u32 rdsz(struct xbox *x, struct run *R, u32 va, u32 sz) {
    return sz == 4u ? rd32(x, R, va) : sz == 2u ? rd16(x, R, va) : rd8(x, R, va);
}
X86_INLINE void wrsz(struct xbox *x, struct run *R, u32 va, u32 sz, u32 v) {
    if (sz == 4u) wr32(x, R, va, v);
    else if (sz == 2u) wr16(x, R, va, v);
    else wr8(x, R, va, v);
}

/* The stack (always ESP: the Xbox's stack segment is 32 bits). The value is written before ESP moves. */
X86_INLINE void push(struct xbox *x, struct run *R, u32 sz, u32 v) {
    u32 sp = x->cpu.r[X86_ESP] - sz;
    if (sz == 4u) wr32(x, R, sp, v);
    else wr16(x, R, sp, v);
    if (!(R->slow && x->fault.pending)) x->cpu.r[X86_ESP] = sp;
}
X86_INLINE u32 pop(struct xbox *x, struct run *R, u32 sz) {
    u32 sp = x->cpu.r[X86_ESP], v = sz == 4u ? rd32(x, R, sp) : rd16(x, R, sp);
    if (!(R->slow && x->fault.pending)) x->cpu.r[X86_ESP] = sp + sz;
    return v;
}

/* ---------------------------------------------------------------- the registers by size (1, 2, 4 bytes) */
X86_INLINE u32 get_reg(const struct x86 *c, u32 i, u32 sz) {
    if (sz == 4u) return c->r[i];
    if (sz == 2u) return c->r[i] & 0xFFFFu;
    return (i < 4u ? c->r[i] : c->r[i - 4u] >> 8) & 0xFFu;                 /* AL CL DL BL AH CH DH BH */
}
X86_INLINE void set_reg(struct x86 *c, u32 i, u32 sz, u32 v) {
    if (sz == 4u) c->r[i] = v;
    else if (sz == 2u) c->r[i] = (c->r[i] & 0xFFFF0000u) | (v & 0xFFFFu);
    else if (i < 4u) c->r[i] = (c->r[i] & 0xFFFFFF00u) | (v & 0xFFu);
    else c->r[i - 4u] = (c->r[i - 4u] & 0xFFFF00FFu) | ((v & 0xFFu) << 8);
}

/* ---------------------------------------------------------------- the ModRM operand's address
 * p: the byte after ModRM (the SIB, the displacement). Returns the linear address (the segment's base added). */
X86_INLINE u32 ea_of(const struct x86 *c, const u8 **pp, u32 m, u32 a16, u32 sbase) {
    const u8 *p = *pp;
    u32 mod = m >> 6, rm = m & 7u, a;
    if (!a16) {
        if (rm == 4u) {
            u32 s = *p++, base = s & 7u, idx = (s >> 3) & 7u;
            if (base == 5u && mod == 0u) {
                a = le32(p);
                p += 4;
            } else {
                a = c->r[base];
            }
            if (idx != 4u) a += c->r[idx] << (s >> 6);
        } else if (rm == 5u && mod == 0u) {
            a = le32(p);
            p += 4;
        } else {
            a = c->r[rm];
        }
        if (mod == 1u) a += (u32)(s32)(s8)*p++;
        else if (mod == 2u) {
            a += le32(p);
            p += 4;
        }
    } else {                                                        /* 16-bit addressing (67) */
        if (mod == 0u && rm == 6u) {
            a = le16(p);
            p += 2;
        } else {
            static const u8 base1[8] = {X86_EBX, X86_EBX, X86_EBP, X86_EBP, X86_ESI, X86_EDI, X86_EBP, X86_EBX};
            static const u8 base2[8] = {X86_ESI, X86_EDI, X86_ESI, X86_EDI, 8, 8, 8, 8};
            a = c->r[base1[rm]];
            if (base2[rm] < 8u) a += c->r[base2[rm]];
            if (mod == 1u) a += (u32)(s32)(s8)*p++;
            else if (mod == 2u) {
                a += le16(p);
                p += 2;
            }
        }
        a &= 0xFFFFu;
    }
    *pp = p;
    return a + sbase;
}

/* ---------------------------------------------------------------- arithmetic */

/* ADD OR ADC SBB AND SUB XOR CMP (op 0-7) on values kept with their sign in bit 31 (shifted by sh); returns the
 * result, kept so. */
X86_INLINE u32 alu(struct run *R, u32 op, u32 a, u32 b, u32 sh) {
    u32 r, k;
    switch (op) {
    case 0: r = a + b; k = LZ_ADD; break;
    case 1: r = a | b; k = LZ_LOGIC; break;
    case 2:
        if (cf_of(R)) { r = a + b + (1u << sh); k = LZ_ADC; }
        else { r = a + b; k = LZ_ADD; }
        break;
    case 3:
        if (cf_of(R)) { r = a - b - (1u << sh); k = LZ_SBB; }
        else { r = a - b; k = LZ_SUB; }
        break;
    case 4: r = a & b; k = LZ_LOGIC; break;
    case 6: r = a ^ b; k = LZ_LOGIC; break;
    default: r = a - b; k = LZ_SUB; break;                          /* SUB, CMP */
    }
    R->op = LZ(k, sh);
    R->res = r;
    R->a = a;
    R->b = b;
    return r;
}
/* The same on plain values of sz bytes: returns the plain result. */
X86_INLINE u32 alu_sz(struct run *R, u32 op, u32 a, u32 b, u32 sz) {
    u32 sh = 32u - 8u * sz;
    return alu(R, op, a << sh, b << sh, sh) >> sh;
}
X86_INLINE u32 incdec(struct run *R, u32 v, u32 sz, u32 dec) {
    u32 sh = 32u - 8u * sz, a = v << sh, b = 1u << sh, r;
    R->fl = (R->fl & ~X86_CF) | cf_of(R);
    r = dec ? a - b : a + b;
    R->op = LZ(dec ? LZ_DEC : LZ_INC, sh);
    R->res = r;
    R->a = a;
    R->b = b;
    return r >> sh;
}
/* CF and OF set, the other flags as they are (the rotations). */
X86_INLINE void set_cf_of(struct run *R, u32 cf, u32 of) {
    R->fl = (eflags_now(R) & ~(X86_CF | X86_OF)) | cf | (of << 11);
    R->op = LZ_NONE;
}
/* A shift's flags: CF given, the result r and (for SHR's overflow) a, both kept shifted. */
X86_INLINE void set_shift(struct run *R, u32 kind, u32 cf, u32 r, u32 a, u32 sh) {
    R->fl = (R->fl & ~X86_CF) | cf;
    R->op = LZ(kind, sh);
    R->res = r;
    R->a = a;
    R->b = 0;
}

/* Group 2: ROL ROR RCL RCR SHL SHR SAL SAR (op 0-7) of v (sz bytes) by count (masked to 5 bits already). */
X86_INLINE u32 shift(struct run *R, u32 op, u32 v, u32 count, u32 sz) {
    u32 bits = sz * 8u, sh = 32u - bits, mask = sz == 4u ? 0xFFFFFFFFu : (1u << bits) - 1u, r, cf, of, n;
    if (!count) return v;
    switch (op) {
    case 0:                                                         /* ROL */
        n = count & (bits - 1u);
        r = n ? ((v << n) | (v >> (bits - n))) & mask : v;
        cf = r & 1u;
        set_cf_of(R, cf, ((r >> (bits - 1u)) ^ cf) & 1u);
        return r;
    case 1:                                                         /* ROR */
        n = count & (bits - 1u);
        r = n ? ((v >> n) | (v << (bits - n))) & mask : v;
        cf = (r >> (bits - 1u)) & 1u;
        set_cf_of(R, cf, ((r >> (bits - 1u)) ^ (r >> (bits - 2u))) & 1u);
        return r;
    case 2:                                                         /* RCL: a rotation of bits + 1 through CF */
        n = sz == 4u ? count : count % (bits + 1u);
        cf = cf_of(R);
        r = v;
        while (n--) {
            u32 t = (r >> (bits - 1u)) & 1u;
            r = ((r << 1) | cf) & mask;
            cf = t;
        }
        set_cf_of(R, cf, ((r >> (bits - 1u)) ^ cf) & 1u);
        return r;
    case 3:                                                         /* RCR */
        n = sz == 4u ? count : count % (bits + 1u);
        cf = cf_of(R);
        of = ((v >> (bits - 1u)) ^ cf) & 1u;                        /* (before the rotation) */
        r = v;
        while (n--) {
            u32 t = r & 1u;
            r = (r >> 1) | (cf << (bits - 1u));
            cf = t;
        }
        set_cf_of(R, cf, of);
        return r;
    case 5:                                                         /* SHR */
        r = count < bits ? v >> count : 0u;
        cf = count <= bits ? (v >> (count - 1u)) & 1u : 0u;
        set_shift(R, LZ_SHR, cf, r << sh, v << sh, sh);
        return r;
    case 7: {                                                       /* SAR */
        s32 sv = (s32)(v << sh) >> sh;
        r = (u32)(sv >> count) & mask;
        cf = (u32)(sv >> (count - 1u)) & 1u;
        set_shift(R, LZ_SAR, cf, r << sh, v << sh, sh);
        return r;
    }
    default:                                                        /* SHL, SAL */
        r = count < bits ? (v << count) & mask : 0u;
        cf = count <= bits ? (v >> (bits - count)) & 1u : 0u;
        set_shift(R, LZ_SHL, cf, r << sh, v << sh, sh);
        return r;
    }
}

/* SHLD (right 0) and SHRD (right 1) of d by count with the bits of s (sz 2 or 4). */
X86_INLINE u32 shxd(struct run *R, u32 d, u32 s, u32 count, u32 sz, u32 right) {
    u32 r, cf;
    count &= 31u;
    if (!count) return d;
    if (sz == 4u) {
        if (!right) {
            r = (d << count) | (count ? s >> (32u - count) : 0u);
            cf = (d >> (32u - count)) & 1u;
            set_shift(R, LZ_SHL, cf, r, d, 0);
        } else {
            r = (d >> count) | (s << (32u - count));
            cf = (d >> (count - 1u)) & 1u;
            set_shift(R, LZ_SHR, cf, r, r ^ d, 0);                  /* OF: the sign changed */
        }
        return r;
    }
    if (!right) {
        u32 w = (d << 16) | (s & 0xFFFFu);
        r = (w << count) >> 16;
        cf = (w >> (32u - count)) & 1u;
        set_shift(R, LZ_SHL, cf, r << 16, d << 16, 16);
    } else {
        u32 w = (s << 16) | (d & 0xFFFFu);
        r = (w >> count) & 0xFFFFu;
        cf = (w >> (count - 1u)) & 1u;
        set_shift(R, LZ_SHR, cf, r << 16, (r ^ d) << 16, 16);
    }
    return r & 0xFFFFu;
}

/* ---------------------------------------------------------------- the instruction's length
 * Used where an instruction is not read whole from one RAM page (the bytes beyond are fetched only as far as it goes:
 * a byte of a missing page it does not need raises nothing), and to refuse one longer than 15 bytes. `have` bytes of b
 * are known. Returns its length; or, when a byte it needs to know it is not known, that byte's index + 1 (more than
 * have); 16 when it is longer than 15 bytes. */
static const u8 one_modrm[32] = {     /* bit i of byte i/8: the one-byte opcode i has a ModRM byte */
    0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0A, 0x00, 0x00,
    0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF3, 0x00, 0x0F, 0xFF, 0x00, 0x00, 0xC0, 0xC0};
static const u8 two_modrm[32] = {     /* the same for 0F xx */
    0x0F, 0x20, 0xFF, 0xFF, 0x0F, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0xFF,
    0x00, 0x00, 0xFF, 0xFF, 0x38, 0xF8, 0xFF, 0xFE, 0xFF, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static u32 x86_length(const u8 *b, u32 have) {
    u32 i = 0, o16 = 0, a16 = 0, op, two = 0, imm = 0, m;
    for (;;) {
        if (i >= 15u) return 16u;
        if (i >= have) return i + 1u;
        op = b[i++];
        if (op == 0x66u) o16 = 1;
        else if (op == 0x67u) a16 = 1;
        else if (!(op == 0xF0u || op == 0xF2u || op == 0xF3u || op == 0x26u || op == 0x2Eu || op == 0x36u ||
                   op == 0x3Eu || op == 0x64u || op == 0x65u))
            break;
    }
    if (op == 0x0Fu) {
        if (i >= 15u) return 16u;
        if (i >= have) return i + 1u;
        op = b[i++];
        two = 1;
    }
    if (!two) {
        if ((op >= 0x04u && op <= 0x3Du && ((op & 7u) == 4u)) || op == 0x6Au || op == 0x6Bu || (op >= 0x70u && op <= 0x7Fu) ||
            op == 0x80u || op == 0x82u || op == 0x83u || op == 0xA8u || (op >= 0xB0u && op <= 0xB7u) || op == 0xC0u ||
            op == 0xC1u || op == 0xC6u || op == 0xCDu || op == 0xD4u || op == 0xD5u || (op >= 0xE0u && op <= 0xE7u) ||
            op == 0xEBu)
            imm = 1;
        else if ((op >= 0x05u && op <= 0x3Du && ((op & 7u) == 5u)) || op == 0x68u || op == 0x69u || op == 0x81u ||
                 op == 0xA9u || (op >= 0xB8u && op <= 0xBFu) || op == 0xC7u || op == 0xE8u || op == 0xE9u)
            imm = o16 ? 2u : 4u;
        else if (op == 0xC2u || op == 0xCAu) imm = 2;
        else if (op == 0xC8u) imm = 3;
        else if (op == 0x9Au || op == 0xEAu) imm = o16 ? 4u : 6u;
        else if (op >= 0xA0u && op <= 0xA3u) imm = a16 ? 2u : 4u;
    } else {
        if ((op >= 0x70u && op <= 0x73u) || op == 0xA4u || op == 0xACu || op == 0xBAu || op == 0xC2u ||
            (op >= 0xC4u && op <= 0xC6u))
            imm = 1;
        else if (op >= 0x80u && op <= 0x8Fu) imm = o16 ? 2u : 4u;
    }
    if (((two ? two_modrm : one_modrm)[op >> 3] >> (op & 7u)) & 1u) {
        if (i >= 15u) return 16u;
        if (i >= have) return i + 1u;
        m = b[i++];
        if (!two && op == 0xFEu && m == 0x38u) imm = 2;            /* the kernel's trap: FE 38 lo hi */
        if (!two && (op == 0xF6u || op == 0xF7u) && ((m >> 3) & 7u) < 2u) imm = op == 0xF6u ? 1u : (o16 ? 2u : 4u);
        if (m < 0xC0u) {
            u32 mod = m >> 6, rm = m & 7u;
            if (a16) {
                if (mod == 0u && rm == 6u) i += 2;
                else if (mod == 1u) i += 1;
                else if (mod == 2u) i += 2;
            } else {
                if (rm == 4u) {
                    if (i >= 15u) return 16u;
                    if (i >= have) return i + 1u;
                    if (mod == 0u && (b[i] & 7u) == 5u) i += 4;
                    i++;
                }
                if (mod == 0u && rm == 5u) i += 4;
                else if (mod == 1u) i += 1;
                else if (mod == 2u) i += 4;
            }
        }
    }
    i += imm;
    return i > 15u ? 16u : i;
}

/* The bytes of an instruction that does not lie whole in the rest of a present RAM page: those of present RAM pages
 * first, then, through xbox_read8, those it needs beyond. Returns 1 (buf holds them), 0 when one of them faults
 * (x->fault.pending: the caller says it was a fetch), 2 when the instruction is longer than 15 bytes. */
static u32 fetch_slow(struct xbox *x, u32 at, u8 buf[16]) {
    u32 have = 0, len;
    for (u32 i = 0; i < 16u; ++i) buf[i] = 0;
    while (have < 15u) {
        const u8 *h = mem_host(x, at + have, 0);
        u32 n;
        if (!h) break;
        n = 0x1000u - ((at + have) & 0xFFFu);
        while (n-- && have < 15u) buf[have++] = *h++;
    }
    for (;;) {
        len = x86_length(buf, have);
        if (len > 15u) return 2;
        if (len <= have) return 1;
        buf[have] = (u8)xbox_read8(x, at + have);
        if (x->fault.pending) return 0;
        have++;
    }
}

/* Whether LOCK may come before the instruction at p (the bytes after the F0): a memory destination of ADD ADC AND BTC
 * BTR BTS CMPXCHG CMPXCHG8B DEC INC NEG NOT OR SBB SUB XOR XADD XCHG. */
static u32 lock_valid(const u8 *p, const u8 *end) {
    u32 op, m, reg;
    while (p < end && (*p == 0x66u || *p == 0x67u || *p == 0xF0u || *p == 0xF2u || *p == 0xF3u || *p == 0x26u ||
                       *p == 0x2Eu || *p == 0x36u || *p == 0x3Eu || *p == 0x64u || *p == 0x65u))
        p++;
    if (p + 2 >= end) return 0;
    op = *p++;
    if (op == 0x0Fu) op = 0x100u | *p++;
    m = *p;
    reg = (m >> 3) & 7u;
    if (m >= 0xC0u) return 0;
    switch (op) {
    case 0x00: case 0x01: case 0x08: case 0x09: case 0x10: case 0x11: case 0x18: case 0x19:
    case 0x20: case 0x21: case 0x28: case 0x29: case 0x30: case 0x31: case 0x86: case 0x87:
    case 0x1AB: case 0x1B3: case 0x1BB: case 0x1B0: case 0x1B1: case 0x1C0: case 0x1C1:
        return 1;
    case 0x80: case 0x81: case 0x82: case 0x83: return reg != 7u;
    case 0xF6: case 0xF7: return reg == 2u || reg == 3u;
    case 0xFE: case 0xFF: return reg <= 1u;
    case 0x1BA: return reg >= 5u;
    case 0x1C7: return reg == 1u;
    default: return 0;
    }
}

/* ---------------------------------------------------------------- the system's instructions */

/* CPUID: a Pentium III "Coppermine", family 6 model 8 stepping 10 (the Xbox's). */
static void cpuid(struct x86 *c) {
    u32 leaf = c->r[X86_EAX];
    if (leaf == 0u) {
        c->r[X86_EAX] = 2;
        c->r[X86_EBX] = 0x756E6547u;                                /* "Genu" */
        c->r[X86_EDX] = 0x49656E69u;                                /* "ineI" */
        c->r[X86_ECX] = 0x6C65746Eu;                                /* "ntel" */
    } else if (leaf == 1u) {
        c->r[X86_EAX] = 0x0000068Au;
        c->r[X86_EBX] = 0;
        c->r[X86_ECX] = 0;
        c->r[X86_EDX] = 0x0383F9FFu;    /* FPU VME DE PSE TSC MSR PAE MCE CX8 SEP MTRR PGE MCA CMOV PAT PSE36 MMX FXSR SSE */
    } else {                                                        /* 2, and past the last leaf: leaf 2's */
        c->r[X86_EAX] = 0x03020101u;
        c->r[X86_EBX] = 0;
        c->r[X86_ECX] = 0;
        c->r[X86_EDX] = 0x0C040841u;
    }
}

/* WRMSR's values, kept (32 of them: the oldest given up when full); RDMSR reads them back (0 when never written). */
static void msr_write(struct x86_system *s, u32 index, u32 lo, u32 hi) {
    u32 n = s->msrs < X86_MSRS ? s->msrs : X86_MSRS, slot;
    for (u32 i = 0; i < n; ++i)
        if (s->msr_index[i] == index) {
            s->msr_low[i] = lo;
            s->msr_high[i] = hi;
            return;
        }
    slot = s->msrs & (X86_MSRS - 1u);                               /* filled in order: then the oldest */
    s->msr_index[slot] = index;
    s->msr_low[slot] = lo;
    s->msr_high[slot] = hi;
    s->msrs = s->msrs + 1u < 0x80000000u ? s->msrs + 1u : X86_MSRS + (s->msrs & (X86_MSRS - 1u)) + 1u;
}
static u32 msr_read(const struct x86_system *s, u32 index, u32 *hi) {
    u32 n = s->msrs < X86_MSRS ? s->msrs : X86_MSRS;
    for (u32 i = 0; i < n; ++i)
        if (s->msr_index[i] == index) {
            *hi = s->msr_high[i];
            return s->msr_low[i];
        }
    *hi = 0;
    return 0;
}

/* ---------------------------------------------------------------- the state */

void x86_thread_state(struct x86 *c, u32 eip, u32 esp, u32 fs_base) {
    u8 *bytes = (u8 *)c;
    for (u32 i = 0; i < (u32)sizeof(*c); ++i) bytes[i] = 0;
    c->eip = eip;
    c->r[X86_ESP] = esp;
    c->eflags = 0x00000202u;
    c->sreg[X86_CS] = 0x08;
    c->sreg[X86_SS] = c->sreg[X86_DS] = c->sreg[X86_ES] = 0x10;
    c->sreg[X86_FS] = 0x20;
    c->sreg[X86_GS] = 0;
    c->fs_base = fs_base;
    c->fcw = 0x027Fu;
    c->fsw = 0;
    c->fpu_empty = 0xFFu;
    c->raw_live = 0;
    c->mxcsr = 0x1F80u;
}

void x86_reset(struct xbox *x) {
    u8 *bytes = (u8 *)&x->sys;
    for (u32 i = 0; i < (u32)sizeof(x->sys); ++i) bytes[i] = 0;
    x->sys.cr0 = 0x80010033u;
    x->sys.cr4 = 0x00000610u;
    x->sys.cr3 = 0;
    x86_thread_state(&x->cpu, 0, 0, 0);
}

/* ---------------------------------------------------------------- the segment descriptors (LAR LSL VERR VERW)
 * The flat descriptors this machine's threads use (x86_thread_state), seen from CPL 0 (the Xbox runs its games in
 * ring 0): 0x08 code (execute and read), 0x10 data (DS ES SS), 0x20 the thread's KPCR (FS: data, one page). Any other
 * selector names nothing here (the null ones, the LDT's, an RPL above the descriptor's level, the others): ZF 0. The
 * descriptor's second double word as LAR gives it (its type, DPL, P, AVL, D/B, G and the limit's bits 19-16), and the
 * limit in bytes; 0 for none. */
static u32 descriptor(u32 selector, u32 *limit) {
    switch (selector & 0xFFFFu) {
    case 0x08: *limit = 0xFFFFFFFFu; return 0x00CF9B00u;
    case 0x10: *limit = 0xFFFFFFFFu; return 0x00CF9300u;
    case 0x20: *limit = 0x00000FFFu; return 0x00409300u;
    default: *limit = 0; return 0;
    }
}

/* ---------------------------------------------------------------- the run */

#ifdef XBOX_TRACE
#define TRAIL(t) (x->sys.trail[x->sys.trail_at++ & (X86_TRAIL - 1u)] = (t))
#else
#define TRAIL(t) ((void)0)
#endif

#define FAULT(v) do { vec = (v); code = 0; goto fault; } while (0)
#define FAULTED (UNLIKELY(R.slow && x->fault.pending))
#define UD() FAULT(X86_UD)
#define REG ((m >> 3) & 7u)
#define RM (m & 7u)
#define ISREG (m >= 0xC0u)
#define EA() (ea = ea_of(c, &p, m, a16, sbase))
#define NEXT() (R.start + (u32)(p - p0))
#define VSZ (o16 ? 2u : 4u)
#define GET_E(sz) (ISREG ? get_reg(c, RM, (sz)) : rdsz(x, &R, ea, (sz)))
#define SET_E(sz, v) do { if (ISREG) set_reg(c, RM, (sz), (v)); else wrsz(x, &R, ea, (sz), (v)); } while (0)
#define JUMP(t) do { u32 to_ = (t); R.eip = o16 ? to_ & 0xFFFFu : to_; TRAIL(R.eip); goto next; } while (0)
#define PREFIX() do { if (++npfx > 4u && !lenok) { if (x86_length(p0, 15u) > 15u) FAULT(X86_GP); lenok = 1; } \
                      goto decode; } while (0)
#define CALL_UNIT(fn) do { u32 r_; sync_out(x, &R); r_ = fn(x, &in); sync_in(x, &R); if (r_) FAULT(r_ - 1u); } while (0)
/* The same for a register form that reaches neither the memory nor EFLAGS: nothing to write back nor take again. */
#define CALL_UNIT_QUIET(fn) do { u32 r_ = fn(x, &in); if (r_) FAULT(r_ - 1u); } while (0)

u32 x86_run(struct xbox *x, u32 most) {
    struct x86 *c = &x->cpu;
    struct run R;
    struct x86_insn in;
    const u8 *cp = 0, *p = 0, *p0 = 0;
    u8 buf[16];
    u32 cpage = 0, cgen = 0, climit = 0, ret = XBOX_STOP_DONE, vec = 0, code = 0, trap = 0;

    x->fault.pending = 0;
    R.fl = c->eflags | 2u;
    R.op = LZ_NONE;
    R.res = R.a = R.b = 0;
    R.eip = R.start = c->eip;
    R.done = 0;
    R.slow = 0;
    R.c0 = x->cycles;
    if (x->stop) {
        ret = x->stop;
        x->stop = 0;
        goto out;
    }

    while (R.done < most) {
        u32 b, m = 0, ea = 0, o16 = 0, a16 = 0, rep = 0, sbase = 0, npfx = 0, lenok = 0;
        R.start = R.eip;
        trap = R.fl & X86_TF;
        {                                                           /* the instruction's bytes */
            u32 off = R.start - cpage;
            if (LIKELY(off < climit && cgen == x->mem.generation)) {
                p0 = cp + off;                                      /* 15 bytes there at least: no check while decoding */
            } else {
                if ((R.start ^ cpage) > 0xFFFu || cgen != x->mem.generation || !cp) {
                    cpage = R.start & ~0xFFFu;
                    cgen = x->mem.generation;
                    cp = mem_host(x, cpage, 0);
                    climit = cp ? 0x1000u - 14u : 0u;
                    off = R.start - cpage;
                }
                if (off < climit) {
                    p0 = cp + off;
                } else {
                    u32 got;
                    sync_out(x, &R);
                    got = fetch_slow(x, R.start, buf);
                    sync_in(x, &R);
                    R.slow = 0;
                    if (!got) {
                        x->fault.code |= 0x10u;                     /* an instruction fetch */
                        goto pagefault;
                    }
                    if (got == 2u) FAULT(X86_GP);
                    if (x->stop) {
                        ret = x->stop;
                        x->stop = 0;
                        goto out;
                    }
                    p0 = buf;
                }
            }
        }
        p = p0;
    decode:
        b = *p++;
        switch (b) {
        /* ---- prefixes */
        case 0x66: o16 = 1; PREFIX();
        case 0x67: a16 = 1; PREFIX();
        case 0xF2: case 0xF3: rep = b; PREFIX();
        case 0xF0:
            if (!lock_valid(p, p0 + 15)) UD();
            PREFIX();
        case 0x26: case 0x2E: case 0x36: case 0x3E: sbase = 0; PREFIX();
        case 0x64: sbase = c->fs_base; PREFIX();
        case 0x65: sbase = c->gs_base; PREFIX();

        /* ---- ADD OR ADC SBB AND SUB XOR CMP: Eb,Gb  Ev,Gv  Gb,Eb  Gv,Ev */
        case 0x00: case 0x01: case 0x02: case 0x03: case 0x08: case 0x09: case 0x0A: case 0x0B:
        case 0x10: case 0x11: case 0x12: case 0x13: case 0x18: case 0x19: case 0x1A: case 0x1B:
        case 0x20: case 0x21: case 0x22: case 0x23: case 0x28: case 0x29: case 0x2A: case 0x2B:
        case 0x30: case 0x31: case 0x32: case 0x33: case 0x38: case 0x39: case 0x3A: case 0x3B: {
            u32 op = b >> 3, sz = (b & 1u) ? VSZ : 1u, g, e, r;
            m = *p++;
            if (sz == 4u && ISREG) {                                /* the usual case: two 32-bit registers */
                if (b & 2u) {
                    r = alu(&R, op, c->r[REG], c->r[RM], 0);
                    if (op != 7u) c->r[REG] = r;
                } else {
                    r = alu(&R, op, c->r[RM], c->r[REG], 0);
                    if (op != 7u) c->r[RM] = r;
                }
                break;
            }
            if (!ISREG) EA();
            g = get_reg(c, REG, sz);
            e = GET_E(sz);
            if (FAULTED) break;
            if (b & 2u) {
                r = alu_sz(&R, op, g, e, sz);
                if (op != 7u) set_reg(c, REG, sz, r);
            } else {
                r = alu_sz(&R, op, e, g, sz);
                if (op != 7u) SET_E(sz, r);
            }
            break;
        }
        /* ---- AL,Ib  eAX,Iv */
        case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C: {
            u32 r = alu_sz(&R, b >> 3, c->r[X86_EAX] & 0xFFu, *p++, 1);
            if ((b >> 3) != 7u) set_reg(c, X86_EAX, 1, r);
            break;
        }
        case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D: {
            u32 imm, r;
            if (o16) {
                imm = le16(p);
                p += 2;
                r = alu_sz(&R, b >> 3, c->r[X86_EAX] & 0xFFFFu, imm, 2);
                if ((b >> 3) != 7u) set_reg(c, X86_EAX, 2, r);
            } else {
                imm = le32(p);
                p += 4;
                r = alu(&R, b >> 3, c->r[X86_EAX], imm, 0);
                if ((b >> 3) != 7u) c->r[X86_EAX] = r;
            }
            break;
        }
        /* ---- PUSH and POP of the segment registers */
        case 0x06: push(x, &R, VSZ, c->sreg[X86_ES] & 0xFFFFu); break;
        case 0x0E: push(x, &R, VSZ, c->sreg[X86_CS] & 0xFFFFu); break;
        case 0x16: push(x, &R, VSZ, c->sreg[X86_SS] & 0xFFFFu); break;
        case 0x1E: push(x, &R, VSZ, c->sreg[X86_DS] & 0xFFFFu); break;
        case 0x07: case 0x17: case 0x1F: {
            u32 v = pop(x, &R, VSZ);
            if (FAULTED) break;
            c->sreg[b == 0x07u ? X86_ES : b == 0x17u ? X86_SS : X86_DS] = v & 0xFFFFu;
            break;
        }

        /* ---- DAA DAS AAA AAS (Intel's pseudo-code) */
        case 0x27: case 0x2F: {
            u32 al = c->r[X86_EAX] & 0xFFu, old_al = al, f = eflags_now(&R), old_cf = f & 1u, cf = 0, af = 0;
            if ((al & 0x0Fu) > 9u || (f & X86_AF)) {
                if (b == 0x27u) { cf = old_cf | ((al + 6u) >> 8); al = (al + 6u) & 0xFFu; }
                else { cf = old_cf | (al < 6u); al = (al - 6u) & 0xFFu; }
                af = X86_AF;
            }
            if (old_al > 0x99u || old_cf) {
                al = b == 0x27u ? (al + 0x60u) & 0xFFu : (al - 0x60u) & 0xFFu;
                cf = 1;
            } else if (b == 0x27u) {
                cf = 0;
            }
            set_reg(c, X86_EAX, 1, al);
            R.fl = (f & ~ARITH) | cf | (parity_even(al) << 2) | af | ((u32)(al == 0u) << 6) | (al & 0x80u);
            R.op = LZ_NONE;
            break;
        }
        case 0x37: case 0x3F: {
            u32 ax = c->r[X86_EAX] & 0xFFFFu, f = eflags_now(&R), cf = 0, af = 0, al;
            if ((ax & 0x0Fu) > 9u || (f & X86_AF)) {
                if (b == 0x37u) ax = ax + 0x106u;
                else ax = ((ax - 6u) & 0xFFu) | ((((ax >> 8) - 1u - ((ax & 0xFFu) < 6u)) & 0xFFu) << 8);
                cf = 1;
                af = X86_AF;
            }
            ax = (ax & 0xFF00u) | (ax & 0x0Fu);
            set_reg(c, X86_EAX, 2, ax);
            al = ax & 0xFFu;
            R.fl = (f & ~ARITH) | cf | (parity_even(al) << 2) | af | ((u32)(al == 0u) << 6) | (al & 0x80u);
            R.op = LZ_NONE;
            break;
        }

        /* ---- INC DEC r */
        case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
        case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: {
            u32 i = b & 7u;
            if (o16) set_reg(c, i, 2, incdec(&R, c->r[i] & 0xFFFFu, 2, b >= 0x48u));
            else c->r[i] = incdec(&R, c->r[i], 4, b >= 0x48u);
            break;
        }
        /* ---- PUSH POP r */
        case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
            if (o16) push(x, &R, 2, c->r[b & 7u] & 0xFFFFu);
            else push(x, &R, 4, c->r[b & 7u]);
            break;
        case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
            {
                u32 v = pop(x, &R, VSZ);
                if (FAULTED) break;
                set_reg(c, b & 7u, VSZ, v);
            }
            break;
        case 0x60: {                                                /* PUSHA */
            u32 sz = VSZ, sp = c->r[X86_ESP], v[8];
            for (u32 i = 0; i < 8u; ++i) v[i] = i == X86_ESP ? sp : c->r[i];
            for (u32 i = 0; i < 8u; ++i) {
                sp -= sz;
                wrsz(x, &R, sp, sz, sz == 2u ? v[i] & 0xFFFFu : v[i]);
            }
            c->r[X86_ESP] = sp;
            break;
        }
        case 0x61: {                                                /* POPA */
            u32 sz = VSZ, sp = c->r[X86_ESP], v[8];
            for (u32 i = 8u; i-- > 0u;) {
                v[i] = rdsz(x, &R, sp, sz);
                sp += sz;
            }
            if (FAULTED) break;
            for (u32 i = 0; i < 8u; ++i)
                if (i != X86_ESP) set_reg(c, i, sz, v[i]);
            c->r[X86_ESP] = sp;
            break;
        }
        case 0x62: {                                                /* BOUND */
            m = *p++;
            if (ISREG) UD();
            EA();
            if (o16) {
                s32 i = (s16)get_reg(c, REG, 2), lo = (s16)rd16(x, &R, ea), hi = (s16)rd16(x, &R, ea + 2u);
                if FAULTED break;
                if (i < lo || i > hi) FAULT(X86_BR);
            } else {
                s32 i = (s32)c->r[REG], lo = (s32)rd32(x, &R, ea), hi = (s32)rd32(x, &R, ea + 4u);
                if FAULTED break;
                if (i < lo || i > hi) FAULT(X86_BR);
            }
            break;
        }
        case 0x63: {                                                /* ARPL Ew, Gw: the selector's RPL raised */
            u32 e, g;
            m = *p++;
            if (!ISREG) EA();
            e = GET_E(2u);
            if FAULTED break;
            g = c->r[REG] & 3u;
            if ((e & 3u) < g) {
                SET_E(2u, (e & ~3u) | g);
                if FAULTED break;
                materialize(&R);
                R.fl |= X86_ZF;
            } else {
                materialize(&R);
                R.fl &= ~X86_ZF;
            }
            break;
        }

        case 0x68:
            if (o16) { push(x, &R, 2, le16(p)); p += 2; }
            else { push(x, &R, 4, le32(p)); p += 4; }
            break;
        case 0x6A: {
            u32 v = (u32)(s32)(s8)*p++;
            push(x, &R, VSZ, o16 ? v & 0xFFFFu : v);
            break;
        }
        case 0x69: case 0x6B: {                                     /* IMUL Gv, Ev, Iz/Ib */
            u32 sz = VSZ, e, imm, r, ovf;
            m = *p++;
            if (!ISREG) EA();
            if (b == 0x6Bu) imm = (u32)(s32)(s8)*p++;
            else if (o16) { imm = (u32)(s32)(s16)le16(p); p += 2; }
            else { imm = le32(p); p += 4; }
            e = GET_E(sz);
            if (FAULTED) break;
            if (sz == 4u) {
                s64 prod = (s64)(s32)e * (s64)(s32)imm;
                r = (u32)prod;
                ovf = prod != (s64)(s32)r;
                c->r[REG] = r;
                R.res = r;
                R.op = LZ(LZ_MUL, 0);
            } else {
                s32 prod = (s32)(s16)e * (s32)(s16)imm;
                r = (u32)prod & 0xFFFFu;
                ovf = prod != (s32)(s16)r;
                set_reg(c, REG, 2, r);
                R.res = r << 16;
                R.op = LZ(LZ_MUL, 16);
            }
            R.a = ovf;
            break;
        }

        /* ---- INS OUTS MOVS CMPS STOS LODS SCAS */
        case 0x6C: case 0x6D: case 0x6E: case 0x6F:
        case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF: {
            u32 sz = (b & 1u) ? VSZ : 1u, step = (R.fl & X86_DF) ? 0u - sz : sz, compare = b == 0xA6u || b == 0xA7u ||
                b == 0xAEu || b == 0xAFu, count, turns = 0;
            u32 amask = a16 ? 0xFFFFu : 0xFFFFFFFFu;
            if (rep) {
                count = c->r[X86_ECX] & amask;
                if (!count) break;
            } else {
                count = 1;
            }
            for (;;) {
                u32 si = c->r[X86_ESI], di = c->r[X86_EDI], v, w;
                /* REP MOVS and STOS inside one page of RAM: as many turns as the pages, the count and the run allow
                 * at once, through host pointers, one element after the other (overlaps as the processor does). */
                if (rep && (b == 0xA4u || b == 0xA5u || b == 0xAAu || b == 0xABu) && count > 1u && R.done + 1u < most) {
                    u32 left = count, room = most - R.done, n, k, da = di & amask, doff = da & 0xFFFu;
                    u8 *dpage = mem_host(x, da & ~0xFFFu, 1);
                    const u8 *spage = 0;
                    u32 soff = 0;
                    if (left > room) left = room;
                    /* the elements that lie whole in the page (and, with 67, before the 16-bit offset wraps) */
                    n = 0;
                    if (dpage && doff + sz <= 0x1000u) {
                        n = step == sz ? (0x1000u - doff) / sz : doff / sz + 1u;
                        if (a16) {
                            u32 lim16 = step == sz ? (0x10000u - da) / sz : da / sz + 1u;
                            if (n > lim16) n = lim16;
                        }
                    }
                    if (n > left) n = left;
                    if (n > 1u && b <= 0xA5u) {
                        u32 sa = sbase + (si & amask), lim;
                        soff = sa & 0xFFFu;
                        spage = mem_host(x, sa & ~0xFFFu, 0);
                        if (!spage || soff + sz > 0x1000u) n = 0;
                        else {
                            lim = step == sz ? (0x1000u - soff) / sz : soff / sz + 1u;
                            if (a16) {
                                u32 lim16 = step == sz ? (0x10000u - (si & 0xFFFFu)) / sz : (si & 0xFFFFu) / sz + 1u;
                                if (lim > lim16) lim = lim16;
                            }
                            if (n > lim) n = lim;
                        }
                    }
                    if (n > 1u) {
                        if (b <= 0xA5u) {
                            for (k = 0; k < n; ++k) {                /* each element read whole, then written */
                                if (sz == 4u) put32(dpage + doff, le32(spage + soff));
                                else if (sz == 2u) put16(dpage + doff, le16(spage + soff));
                                else dpage[doff] = spage[soff];
                                doff += step;
                                soff += step;
                            }
                            si = (si & ~amask) | ((si + n * step) & amask);
                        } else {
                            u32 acc = c->r[X86_EAX];
                            for (k = 0; k < n; ++k) {
                                if (sz == 4u) put32(dpage + doff, acc);
                                else if (sz == 2u) put16(dpage + doff, (u16)acc);
                                else dpage[doff] = (u8)acc;
                                doff += step;
                            }
                        }
                        {
                            di = (di & ~amask) | ((di + n * step) & amask);
                            c->r[X86_ESI] = si;
                            c->r[X86_EDI] = di;
                            count -= n;
                            c->r[X86_ECX] = (c->r[X86_ECX] & ~amask) | count;
                            R.done += n;
                            turns += n;
                            if (!count) break;
                            if (R.done >= most) goto rep_budget;
                            continue;
                        }
                    }
                }
                switch (b) {
                case 0xA4: case 0xA5:
                    v = rdsz(x, &R, sbase + (si & amask), sz);
                    wrsz(x, &R, di & amask, sz, v);
                    si += step;
                    di += step;
                    break;
                case 0xA6: case 0xA7:
                    v = rdsz(x, &R, sbase + (si & amask), sz);
                    w = rdsz(x, &R, di & amask, sz);
                    if (FAULTED) goto pagefault;
                    alu_sz(&R, 7, v, w, sz);
                    si += step;
                    di += step;
                    break;
                case 0xAA: case 0xAB:
                    wrsz(x, &R, di & amask, sz, get_reg(c, X86_EAX, sz));
                    di += step;
                    break;
                case 0xAC: case 0xAD:
                    v = rdsz(x, &R, sbase + (si & amask), sz);
                    if (!FAULTED) set_reg(c, X86_EAX, sz, v);
                    si += step;
                    break;
                case 0xAE: case 0xAF:
                    w = rdsz(x, &R, di & amask, sz);
                    if (FAULTED) goto pagefault;
                    alu_sz(&R, 7, get_reg(c, X86_EAX, sz), w, sz);
                    di += step;
                    break;
                case 0x6C: case 0x6D:
                    sync_out(x, &R);
                    v = mem_port_read(x, c->r[X86_EDX] & 0xFFFFu, sz);
                    sync_in(x, &R);
                    x->sys.counts[X86_COUNT_PORT_IN]++;
                    wrsz(x, &R, di & amask, sz, v);
                    di += step;
                    break;
                default:
                    v = rdsz(x, &R, sbase + (si & amask), sz);
                    if (!FAULTED) {
                        sync_out(x, &R);
                        mem_port_write(x, c->r[X86_EDX] & 0xFFFFu, sz, v);
                        sync_in(x, &R);
                        x->sys.counts[X86_COUNT_PORT_OUT]++;
                    }
                    si += step;
                    break;
                }
                if FAULTED goto pagefault;     /* this turn undone: the registers as before it */
                c->r[X86_ESI] = (c->r[X86_ESI] & ~amask) | (si & amask);
                c->r[X86_EDI] = (c->r[X86_EDI] & ~amask) | (di & amask);
                if (!rep) break;
                count--;
                c->r[X86_ECX] = (c->r[X86_ECX] & ~amask) | count;
                R.done++;
                turns++;
                if (!count) break;
                if (compare && (zf_of(&R) != (rep == 0xF3u))) break;
                if (R.done >= most) goto rep_budget;
                if (R.slow && x->stop) goto rep_budget;
            }
            if (rep && turns) {
                R.eip = NEXT();
                goto counted;
            }
            break;
        rep_budget:                                                 /* the run's end in the middle: EIP stays on it */
            R.eip = R.start;
            if (R.slow) {
                R.slow = 0;
                if (x->stop) {
                    ret = x->stop;
                    x->stop = 0;
                }
            }
            goto out;
        }

        /* ---- Jcc rel8 */
        case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
        case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
            u32 d = (u32)(s32)(s8)*p++;
            if (cond(&R, b & 15u)) JUMP(NEXT() + d);
            break;
        }

        /* ---- group 1: Eb,Ib  Ev,Iz  Eb,Ib  Ev,Ib */
        case 0x80: case 0x81: case 0x82: case 0x83: {
            u32 sz = (b & 1u) ? VSZ : 1u, op, imm, e, r;
            m = *p++;
            op = REG;
            if (!ISREG) EA();
            if (b == 0x81u) {
                if (o16) { imm = le16(p); p += 2; }
                else { imm = le32(p); p += 4; }
            } else {
                imm = (u32)(s32)(s8)*p++;
                if (sz == 2u) imm &= 0xFFFFu;
                else if (sz == 1u) imm &= 0xFFu;
            }
            if (sz == 4u && ISREG) {
                r = alu(&R, op, c->r[RM], imm, 0);
                if (op != 7u) c->r[RM] = r;
                break;
            }
            e = GET_E(sz);
            if (FAULTED) break;
            r = alu_sz(&R, op, e, imm, sz);
            if (op != 7u) SET_E(sz, r);
            break;
        }
        case 0x84: case 0x85: {                                     /* TEST */
            u32 sz = (b & 1u) ? VSZ : 1u, e;
            m = *p++;
            if (!ISREG) EA();
            e = GET_E(sz);
            if (FAULTED) break;
            alu_sz(&R, 4, e, get_reg(c, REG, sz), sz);
            break;
        }
        case 0x86: case 0x87: {                                     /* XCHG */
            u32 sz = (b & 1u) ? VSZ : 1u, e, g;
            m = *p++;
            if (!ISREG) EA();
            e = GET_E(sz);
            if (FAULTED) break;
            g = get_reg(c, REG, sz);
            SET_E(sz, g);
            if (!FAULTED) set_reg(c, REG, sz, e);
            break;
        }
        /* ---- MOV */
        case 0x88: m = *p++; if (!ISREG) EA(); SET_E(1u, get_reg(c, REG, 1)); break;
        case 0x89:
            m = *p++;
            if (!o16) {
                if (ISREG) c->r[RM] = c->r[REG];
                else { EA(); wr32(x, &R, ea, c->r[REG]); }
            } else {
                if (!ISREG) EA();
                SET_E(2u, c->r[REG] & 0xFFFFu);
            }
            break;
        case 0x8A: { u32 e; m = *p++; if (!ISREG) EA(); e = GET_E(1u); if (FAULTED) break; set_reg(c, REG, 1, e); break; }
        case 0x8B:
            m = *p++;
            if (!o16) {
                if (ISREG) c->r[REG] = c->r[RM];
                else { u32 v; EA(); v = rd32(x, &R, ea); if (FAULTED) break; c->r[REG] = v; }
            } else {
                u32 e;
                if (!ISREG) EA();
                e = GET_E(2u);
                if (FAULTED) break;
                set_reg(c, REG, 2, e);
            }
            break;
        case 0x8C:                                                  /* MOV Ew, Sreg */
            m = *p++;
            if (REG >= 6u) UD();
            if (ISREG) {
                if (o16) set_reg(c, RM, 2, c->sreg[REG]);
                else c->r[RM] = c->sreg[REG] & 0xFFFFu;
            } else {
                EA();
                wr16(x, &R, ea, c->sreg[REG]);
            }
            break;
        case 0x8D:                                                  /* LEA: the offset, no segment */
            m = *p++;
            if (ISREG) UD();
            ea = ea_of(c, &p, m, a16, 0);
            if (o16) set_reg(c, REG, 2, ea);
            else c->r[REG] = ea;
            break;
        case 0x8E: {                                                /* MOV Sreg, Ew: the selector only */
            u32 v;
            m = *p++;
            if (REG == X86_CS || REG >= 6u) UD();
            if (!ISREG) EA();
            v = GET_E(2u);
            if (!FAULTED) c->sreg[REG] = v & 0xFFFFu;
            break;
        }
        case 0x8F: {                                                /* POP Ev: the address after ESP moved */
            u32 v;
            m = *p++;
            if (REG != 0u) UD();
            v = pop(x, &R, VSZ);
            if FAULTED break;
            if (!ISREG) EA();
            SET_E(VSZ, v);
            break;
        }
        case 0x90:                                                  /* NOP, PAUSE */
            break;
        case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: {
            u32 i = b & 7u, t = c->r[i];
            if (o16) {
                set_reg(c, i, 2, c->r[X86_EAX]);
                set_reg(c, X86_EAX, 2, t);
            } else {
                c->r[i] = c->r[X86_EAX];
                c->r[X86_EAX] = t;
            }
            break;
        }
        case 0x98:
            if (o16) set_reg(c, X86_EAX, 2, (u32)(s32)(s8)c->r[X86_EAX]);
            else c->r[X86_EAX] = (u32)(s32)(s16)c->r[X86_EAX];
            break;
        case 0x99:
            if (o16) set_reg(c, X86_EDX, 2, (c->r[X86_EAX] & 0x8000u) ? 0xFFFFu : 0u);
            else c->r[X86_EDX] = (c->r[X86_EAX] & 0x80000000u) ? 0xFFFFFFFFu : 0u;
            break;
        case 0x9A: {                                                /* CALL ptr16:16/32 */
            u32 off, sel, next;
            if (o16) { off = le16(p); p += 2; }
            else { off = le32(p); p += 4; }
            sel = le16(p);
            p += 2;
            next = NEXT();
            push(x, &R, VSZ, c->sreg[X86_CS] & 0xFFFFu);
            push(x, &R, VSZ, o16 ? next & 0xFFFFu : next);
            if FAULTED break;
            c->sreg[X86_CS] = sel;
            R.eip = off;
            TRAIL(off);
            goto next;
        }
        case 0x9B:                                                  /* FWAIT: no x87 exception is ever pending */
            break;
        case 0x9C: {                                                /* PUSHF */
            u32 f = eflags_now(&R) & ~(X86_RF | 0x00020000u);
            push(x, &R, VSZ, o16 ? f & 0xFFFFu : f);
            break;
        }
        case 0x9D: {                                                /* POPF */
            u32 mask = o16 ? 0x7FD5u : 0x00247FD5u, v = pop(x, &R, VSZ);
            if FAULTED break;
            R.fl = (eflags_now(&R) & ~mask) | (v & mask) | 2u;
            R.op = LZ_NONE;
            break;
        }
        case 0x9E: {                                                /* SAHF */
            u32 ah = (c->r[X86_EAX] >> 8) & 0xFFu, mask = X86_SF | X86_ZF | X86_AF | X86_PF | X86_CF;
            R.fl = (eflags_now(&R) & ~mask) | (ah & mask);
            R.op = LZ_NONE;
            break;
        }
        case 0x9F:                                                  /* LAHF */
            set_reg(c, 4, 1, (eflags_now(&R) & 0xD5u) | 2u);
            break;
        case 0xA0: case 0xA1: case 0xA2: case 0xA3: {               /* MOV with moffs */
            u32 sz = (b & 1u) ? VSZ : 1u, a, v;
            if (a16) { a = le16(p); p += 2; }
            else { a = le32(p); p += 4; }
            a += sbase;
            if (b <= 0xA1u) {
                v = rdsz(x, &R, a, sz);
                if (!FAULTED) set_reg(c, X86_EAX, sz, v);
            } else {
                wrsz(x, &R, a, sz, get_reg(c, X86_EAX, sz));
            }
            break;
        }
        case 0xA8: alu_sz(&R, 4, c->r[X86_EAX] & 0xFFu, *p++, 1); break;
        case 0xA9:
            if (o16) { alu_sz(&R, 4, c->r[X86_EAX] & 0xFFFFu, le16(p), 2); p += 2; }
            else { alu(&R, 4, c->r[X86_EAX], le32(p), 0); p += 4; }
            break;
        case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
            set_reg(c, b & 7u, 1, *p++);
            break;
        case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
            if (o16) { set_reg(c, b & 7u, 2, le16(p)); p += 2; }
            else { c->r[b & 7u] = le32(p); p += 4; }
            break;

        /* ---- group 2: the shifts and rotations */
        case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
            u32 sz = (b & 1u) ? VSZ : 1u, count, e, r;
            m = *p++;
            if (!ISREG) EA();
            if (b <= 0xC1u) count = *p++;
            else if (b <= 0xD1u) count = 1;
            else count = c->r[X86_ECX];
            count &= 31u;
            e = GET_E(sz);
            if FAULTED break;
            if (!count) break;
            r = shift(&R, REG, e, count, sz);
            SET_E(sz, r);
            break;
        }
        case 0xC2: case 0xC3: {                                     /* RET (imm16) */
            u32 n = 0, to;
            if (b == 0xC2u) { n = le16(p); p += 2; }
            to = pop(x, &R, VSZ);
            if FAULTED break;
            c->r[X86_ESP] += n;
            JUMP(to);
        }
        case 0xC4: case 0xC5: {                                     /* LES LDS */
            u32 off, sel;
            m = *p++;
            if (ISREG) UD();
            EA();
            off = rdsz(x, &R, ea, VSZ);
            sel = rd16(x, &R, ea + VSZ);
            if FAULTED break;
            set_reg(c, REG, VSZ, off);
            c->sreg[b == 0xC4u ? X86_ES : X86_DS] = sel;
            break;
        }
        case 0xC6: case 0xC7: {                                     /* MOV Eb,Ib  Ev,Iz */
            u32 sz = (b & 1u) ? VSZ : 1u, imm;
            m = *p++;
            if (REG != 0u) UD();
            if (!ISREG) EA();
            if (sz == 1u) imm = *p++;
            else if (sz == 2u) { imm = le16(p); p += 2; }
            else { imm = le32(p); p += 4; }
            SET_E(sz, imm);
            break;
        }
        case 0xC8: {                                                /* ENTER imm16, imm8 */
            u32 size = le16(p), level = p[2] & 31u, sz = VSZ, frame, bp = c->r[X86_EBP];
            p += 3;
            push(x, &R, sz, sz == 2u ? bp & 0xFFFFu : bp);
            frame = c->r[X86_ESP];
            for (u32 i = 1; i < level; ++i) {
                bp -= sz;
                push(x, &R, sz, rdsz(x, &R, bp, sz));
            }
            if (level) push(x, &R, sz, sz == 2u ? frame & 0xFFFFu : frame);
            if FAULTED break;
            if (sz == 2u) set_reg(c, X86_EBP, 2, frame);
            else c->r[X86_EBP] = frame;
            c->r[X86_ESP] -= size;
            break;
        }
        case 0xC9: {                                                /* LEAVE */
            u32 v, sp = c->r[X86_ESP];
            c->r[X86_ESP] = c->r[X86_EBP];
            v = pop(x, &R, VSZ);
            if FAULTED { c->r[X86_ESP] = sp; break; }
            set_reg(c, X86_EBP, VSZ, v);
            break;
        }
        case 0xCA: case 0xCB: {                                     /* far RET (imm16) */
            u32 n = 0, to, sel;
            if (b == 0xCAu) { n = le16(p); p += 2; }
            to = pop(x, &R, VSZ);
            sel = pop(x, &R, VSZ);
            if FAULTED break;
            c->sreg[X86_CS] = sel & 0xFFFFu;
            c->r[X86_ESP] += n;
            JUMP(to);
        }
        case 0xCC:                                                  /* INT3 */
            R.eip = NEXT();
            R.done++;
            ret = XBOX_STOP_INT3;
            goto out;
        case 0xCD: {                                                /* INT n (a trap) */
            u32 n = *p++;
            R.eip = NEXT();
            R.done++;
            if (n == 3u) {
                ret = XBOX_STOP_INT3;
                goto out;
            }
            vec = n;
            goto trapped;
        }
        case 0xCE:                                                  /* INTO */
            if (cond(&R, 0)) {
                R.eip = NEXT();
                R.done++;
                vec = X86_OF_TRAP;
                goto trapped;
            }
            break;
        case 0xCF: {                                                /* IRET at the same privilege */
            u32 sz = VSZ, to, sel, f, mask = o16 ? 0x7FD5u : 0x00247FD5u;
            to = pop(x, &R, sz);
            sel = pop(x, &R, sz);
            f = pop(x, &R, sz);
            if FAULTED break;
            c->sreg[X86_CS] = sel & 0xFFFFu;
            R.fl = (eflags_now(&R) & ~mask) | (f & mask) | 2u;
            R.op = LZ_NONE;
            JUMP(to);
        }
        case 0xD4: {                                                /* AAM */
            u32 base = *p++, al = c->r[X86_EAX] & 0xFFu, f;
            if (!base) FAULT(X86_DE);
            set_reg(c, X86_EAX, 2, ((al / base) << 8) | (al % base));
            al = al % base;
            f = eflags_now(&R) & ~ARITH;
            R.fl = f | (parity_even(al) << 2) | ((u32)(al == 0u) << 6) | (al & 0x80u);
            R.op = LZ_NONE;
            break;
        }
        case 0xD5: {                                                /* AAD */
            u32 base = *p++, ax = c->r[X86_EAX], al = ((ax & 0xFFu) + ((ax >> 8) & 0xFFu) * base) & 0xFFu, f;
            set_reg(c, X86_EAX, 2, al);
            f = eflags_now(&R) & ~ARITH;
            R.fl = f | (parity_even(al) << 2) | ((u32)(al == 0u) << 6) | (al & 0x80u);
            R.op = LZ_NONE;
            break;
        }
        case 0xD6:                                                  /* SALC */
            set_reg(c, X86_EAX, 1, cf_of(&R) ? 0xFFu : 0u);
            break;
        case 0xD7: {                                                /* XLAT */
            u32 a = a16 ? (c->r[X86_EBX] + (c->r[X86_EAX] & 0xFFu)) & 0xFFFFu : c->r[X86_EBX] + (c->r[X86_EAX] & 0xFFu);
            u32 v = rd8(x, &R, sbase + a);
            if (!FAULTED) set_reg(c, X86_EAX, 1, v);
            break;
        }
        case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
            m = *p++;
            if (!ISREG) EA();
            in.op = b;
            in.modrm = m;
            in.ea = ea;
            in.imm = 0;
            in.o16 = o16;
            in.a16 = a16;
            in.rep = rep;
            in.sbase = sbase;
            in.eip = R.start;
            if (!ISREG || ((b == 0xDAu || b == 0xDBu) && REG < 4u) || ((b == 0xDBu || b == 0xDFu) && (REG == 5u || REG == 6u)))
                CALL_UNIT(x87_execute);                             /* memory, FCMOVcc, FCOMI: EFLAGS and all */
            else
                CALL_UNIT_QUIET(x87_execute);
            break;

        /* ---- LOOP LOOPE LOOPNE JECXZ */
        case 0xE0: case 0xE1: case 0xE2: case 0xE3: {
            u32 d = (u32)(s32)(s8)*p++, n, taken;
            if (b == 0xE3u) {
                taken = (a16 ? c->r[X86_ECX] & 0xFFFFu : c->r[X86_ECX]) == 0u;
            } else {
                if (a16) {
                    n = (c->r[X86_ECX] - 1u) & 0xFFFFu;
                    set_reg(c, X86_ECX, 2, n);
                } else {
                    n = c->r[X86_ECX] - 1u;
                    c->r[X86_ECX] = n;
                }
                taken = n != 0u;
                if (b == 0xE1u) taken = taken && zf_of(&R);
                else if (b == 0xE0u) taken = taken && !zf_of(&R);
            }
            if (taken) JUMP(NEXT() + d);
            break;
        }
        /* ---- IN OUT */
        case 0xE4: case 0xE5: case 0xEC: case 0xED: {
            u32 sz = (b & 1u) ? VSZ : 1u, port = b <= 0xE5u ? *p++ : c->r[X86_EDX] & 0xFFFFu, v;
            sync_out(x, &R);
            v = mem_port_read(x, port, sz);
            sync_in(x, &R);
            x->sys.counts[X86_COUNT_PORT_IN]++;
            set_reg(c, X86_EAX, sz, v);
            break;
        }
        case 0xE6: case 0xE7: case 0xEE: case 0xEF: {
            u32 sz = (b & 1u) ? VSZ : 1u, port = b <= 0xE7u ? *p++ : c->r[X86_EDX] & 0xFFFFu;
            sync_out(x, &R);
            mem_port_write(x, port, sz, get_reg(c, X86_EAX, sz));
            sync_in(x, &R);
            x->sys.counts[X86_COUNT_PORT_OUT]++;
            break;
        }
        /* ---- CALL JMP */
        case 0xE8: {
            u32 d, next;
            if (o16) { d = (u32)(s32)(s16)le16(p); p += 2; }
            else { d = le32(p); p += 4; }
            next = NEXT();
            push(x, &R, VSZ, o16 ? next & 0xFFFFu : next);
            if FAULTED break;
            JUMP(next + d);
        }
        case 0xE9: {
            u32 d;
            if (o16) { d = (u32)(s32)(s16)le16(p); p += 2; }
            else { d = le32(p); p += 4; }
            JUMP(NEXT() + d);
        }
        case 0xEA: {                                                /* JMP ptr16:16/32 */
            u32 off, sel;
            if (o16) { off = le16(p); p += 2; }
            else { off = le32(p); p += 4; }
            sel = le16(p);
            p += 2;
            c->sreg[X86_CS] = sel;
            R.eip = off;
            TRAIL(off);
            goto next;
        }
        case 0xEB: {
            u32 d = (u32)(s32)(s8)*p++;
            JUMP(NEXT() + d);
        }
        case 0xF1:                                                  /* ICEBP: #DB, as a trap */
            R.eip = NEXT();
            R.done++;
            vec = X86_DB;
            goto trapped;
        case 0xF4:                                                  /* HLT */
            R.eip = NEXT();
            R.done++;
            ret = XBOX_STOP_HALT;
            goto out;
        case 0xF5: materialize(&R); R.fl ^= X86_CF; break;          /* CMC */
        /* ---- group 3: TEST NOT NEG MUL IMUL DIV IDIV */
        case 0xF6: case 0xF7: {
            u32 sz = (b & 1u) ? VSZ : 1u, e, r;
            m = *p++;
            if (!ISREG) EA();
            switch (REG) {
            case 0: case 1: {
                u32 imm;
                if (sz == 1u) imm = *p++;
                else if (sz == 2u) { imm = le16(p); p += 2; }
                else { imm = le32(p); p += 4; }
                e = GET_E(sz);
                if (FAULTED) break;
                alu_sz(&R, 4, e, imm, sz);
                break;
            }
            case 2:
                e = GET_E(sz);
                if (FAULTED) break;
                SET_E(sz, ~e);
                break;
            case 3:
                e = GET_E(sz);
                if FAULTED break;
                r = alu_sz(&R, 5, 0, e, sz);
                SET_E(sz, r);
                break;
            case 4: case 5: {                                       /* MUL IMUL */
                u32 ovf, lo;
                e = GET_E(sz);
                if FAULTED break;
                if (sz == 1u) {
                    u32 al = c->r[X86_EAX] & 0xFFu, ax;
                    if (REG == 4u) { ax = al * e; ovf = (ax >> 8) != 0u; }
                    else { s32 v = (s32)(s8)al * (s32)(s8)e; ax = (u32)v & 0xFFFFu; ovf = v != (s32)(s8)v; }
                    set_reg(c, X86_EAX, 2, ax);
                    lo = (ax & 0xFFu) << 24;
                    R.op = LZ(LZ_MUL, 24);
                } else if (sz == 2u) {
                    u32 ax = c->r[X86_EAX] & 0xFFFFu, v;
                    if (REG == 4u) { v = ax * e; ovf = (v >> 16) != 0u; }
                    else { s32 sv = (s32)(s16)ax * (s32)(s16)e; v = (u32)sv; ovf = sv != (s32)(s16)sv; }
                    set_reg(c, X86_EAX, 2, v);
                    set_reg(c, X86_EDX, 2, v >> 16);
                    lo = (v & 0xFFFFu) << 16;
                    R.op = LZ(LZ_MUL, 16);
                } else {
                    if (REG == 4u) {
                        u64 v = (u64)c->r[X86_EAX] * (u64)e;
                        c->r[X86_EAX] = (u32)v;
                        c->r[X86_EDX] = (u32)(v >> 32);
                        ovf = (u32)(v >> 32) != 0u;
                    } else {
                        s64 v = (s64)(s32)c->r[X86_EAX] * (s64)(s32)e;
                        c->r[X86_EAX] = (u32)v;
                        c->r[X86_EDX] = (u32)((u64)v >> 32);
                        ovf = v != (s64)(s32)(u32)v;
                    }
                    lo = c->r[X86_EAX];
                    R.op = LZ(LZ_MUL, 0);
                }
                R.res = lo;
                R.a = ovf;
                break;
            }
            case 6: {                                               /* DIV */
                e = GET_E(sz);
                if FAULTED break;
                if (!e) FAULT(X86_DE);
                if (sz == 1u) {
                    u32 n = c->r[X86_EAX] & 0xFFFFu, q = n / e;
                    if (q > 0xFFu) FAULT(X86_DE);
                    set_reg(c, X86_EAX, 2, ((n % e) << 8) | q);
                } else if (sz == 2u) {
                    u32 n = ((c->r[X86_EDX] & 0xFFFFu) << 16) | (c->r[X86_EAX] & 0xFFFFu), q = n / e;
                    if (q > 0xFFFFu) FAULT(X86_DE);
                    set_reg(c, X86_EAX, 2, q);
                    set_reg(c, X86_EDX, 2, n % e);
                } else {
                    u32 hi = c->r[X86_EDX], lo = c->r[X86_EAX], q, rem;
                    if (hi >= e) FAULT(X86_DE);
                    if (!hi) { q = lo / e; rem = lo % e; }
                    else q = (u32)xbox_udiv64(((u64)hi << 32) | lo, e, &rem);
                    c->r[X86_EAX] = q;
                    c->r[X86_EDX] = rem;
                }
                break;
            }
            default: {                                              /* IDIV */
                e = GET_E(sz);
                if FAULTED break;
                if (!e) FAULT(X86_DE);
                if (sz == 1u) {
                    s32 n = (s16)c->r[X86_EAX], d = (s8)e, q = n / d;
                    if (q > 127 || q < -128) FAULT(X86_DE);
                    set_reg(c, X86_EAX, 2, (((u32)(n % d) & 0xFFu) << 8) | ((u32)q & 0xFFu));
                } else if (sz == 2u) {
                    s32 n = (s32)(((c->r[X86_EDX] & 0xFFFFu) << 16) | (c->r[X86_EAX] & 0xFFFFu)), d = (s16)e, q;
                    if (n == (s32)0x80000000u && d == -1) FAULT(X86_DE);
                    q = n / d;
                    if (q > 32767 || q < -32768) FAULT(X86_DE);
                    set_reg(c, X86_EAX, 2, (u32)q);
                    set_reg(c, X86_EDX, 2, (u32)(n % d));
                } else {
                    u32 hi = c->r[X86_EDX], lo = c->r[X86_EAX], nn = hi >> 31, nd = e >> 31, ud = nd ? 0u - e : e, rem, q;
                    u64 un = ((u64)hi << 32) | lo, uq;
                    if (nn) un = 0u - un;
                    if (un >> 32) uq = xbox_udiv64(un, ud, &rem);
                    else { uq = (u32)un / ud; rem = (u32)un % ud; }
                    if (nn ^ nd) {
                        if (uq > 0x80000000u) FAULT(X86_DE);
                        q = 0u - (u32)uq;
                    } else {
                        if (uq > 0x7FFFFFFFu) FAULT(X86_DE);
                        q = (u32)uq;
                    }
                    c->r[X86_EAX] = q;
                    c->r[X86_EDX] = nn ? 0u - rem : rem;
                }
                break;
            }
            }
            break;
        }
        case 0xF8: materialize(&R); R.fl &= ~X86_CF; break;         /* CLC */
        case 0xF9: materialize(&R); R.fl |= X86_CF; break;          /* STC */
        case 0xFA: R.fl &= ~X86_IF; break;                          /* CLI */
        case 0xFB: R.fl |= X86_IF; break;                           /* STI */
        case 0xFC: R.fl &= ~X86_DF; break;                          /* CLD */
        case 0xFD: R.fl |= X86_DF; break;                           /* STD */
        case 0xFE: {                                                /* group 4: INC DEC Eb; the kernel's trap */
            u32 e;
            m = *p++;
            if (m == 0x38u) {                                       /* FE 38 lo hi */
                u32 number = le16(p), v;
                p += 2;
                R.eip = NEXT();
                R.done++;
                c->eip = R.eip;
                c->eflags = eflags_now(&R) | 2u;
                x->cycles = R.c0 + R.done;
                v = kernel_call(x, number);
                R.eip = c->eip;
                R.fl = c->eflags | 2u;
                R.op = LZ_NONE;
                R.c0 = x->cycles - R.done;
                if (v) {
                    ret = v;
                    x->stop = 0;
                    goto out;
                }
                if (x->stop) {
                    ret = x->stop;
                    x->stop = 0;
                    goto out;
                }
                continue;
            }
            if (REG > 1u) UD();
            if (!ISREG) EA();
            e = GET_E(1u);
            if FAULTED break;
            SET_E(1u, incdec(&R, e, 1, REG));
            break;
        }
        case 0xFF: {                                                /* group 5 */
            u32 sz = VSZ, e;
            m = *p++;
            if (!ISREG) EA();
            switch (REG) {
            case 0: case 1:
                e = GET_E(sz);
                if FAULTED break;
                SET_E(sz, incdec(&R, e, sz, REG));
                break;
            case 2: {                                               /* CALL Ev */
                u32 next;
                e = GET_E(sz);
                if (FAULTED) break;
                next = NEXT();
                push(x, &R, sz, o16 ? next & 0xFFFFu : next);
                if FAULTED break;
                JUMP(e);
            }
            case 3: case 5: {                                       /* CALL, JMP m16:16/32 */
                u32 off, sel, next;
                if (ISREG) UD();
                off = rdsz(x, &R, ea, sz);
                sel = rd16(x, &R, ea + sz);
                if FAULTED break;
                if (REG == 3u) {
                    next = NEXT();
                    push(x, &R, sz, c->sreg[X86_CS] & 0xFFFFu);
                    push(x, &R, sz, o16 ? next & 0xFFFFu : next);
                    if FAULTED break;
                }
                c->sreg[X86_CS] = sel;
                R.eip = off;
                TRAIL(off);
                goto next;
            }
            case 4:                                                 /* JMP Ev */
                e = GET_E(sz);
                if FAULTED break;
                JUMP(e);
            case 6:                                                 /* PUSH Ev */
                e = GET_E(sz);
                if FAULTED break;
                push(x, &R, sz, e);
                break;
            default: UD();
            }
            break;
        }

        /* ---- the two-byte opcodes */
        case 0x0F:
            b = *p++;
            switch (b) {
            case 0x00:                                              /* SLDT STR LLDT LTR VERR VERW */
                m = *p++;
                if (REG > 5u) UD();
                if (!ISREG) EA();
                if (REG < 2u) {
                    if (ISREG && !o16) c->r[RM] = 0;
                    else SET_E(2u, 0u);
                } else if (REG < 4u) {
                    (void)GET_E(2u);
                    x->sys.counts[X86_COUNT_DESCRIPTOR]++;
                } else {                                            /* ZF 1: readable (VERR), writable (VERW) */
                    u32 limit, rights, sel = GET_E(2u), ok;
                    if FAULTED break;
                    rights = descriptor(sel, &limit);
                    if (!rights) ok = 0;
                    else if (REG == 4u) ok = !(rights & 0x800u) || (rights & 0x200u);   /* data, or readable code */
                    else ok = (rights & 0xA00u) == 0x200u;                              /* writable data */
                    materialize(&R);
                    R.fl = ok ? R.fl | X86_ZF : R.fl & ~X86_ZF;
                }
                break;
            case 0x02: case 0x03: {                                 /* LAR LSL Gv, Ew */
                u32 limit, rights, sel;
                m = *p++;
                if (!ISREG) EA();
                sel = ISREG ? c->r[RM] & 0xFFFFu : rd16(x, &R, ea);
                if FAULTED break;
                rights = descriptor(sel, &limit);
                materialize(&R);
                if (!rights) {                                      /* names nothing: ZF 0, the register unchanged */
                    R.fl &= ~X86_ZF;
                    break;
                }
                R.fl |= X86_ZF;
                if (b == 0x02u) set_reg(c, REG, VSZ, rights & (o16 ? 0xFF00u : 0x00FFFF00u));
                else set_reg(c, REG, VSZ, o16 ? limit & 0xFFFFu : limit);
                break;
            }
            case 0x01:
                m = *p++;
                if (ISREG) {
                    if (REG == 4u) {                                /* SMSW r */
                        if (o16) set_reg(c, RM, 2, x->sys.cr0);
                        else c->r[RM] = x->sys.cr0 & 0xFFFFu;
                    } else if (REG == 6u) {                         /* LMSW r */
                        x->sys.counts[X86_COUNT_DESCRIPTOR]++;
                    } else {
                        UD();
                    }
                    break;
                }
                EA();
                switch (REG) {
                case 0: case 1:                                     /* SGDT SIDT */
                    wr16(x, &R, ea, 0x03FFu);
                    wr32(x, &R, ea + 2u, o16 ? 0x0000F000u : 0x8000F000u);
                    break;
                case 2: case 3:                                     /* LGDT LIDT */
                    (void)rd16(x, &R, ea);
                    (void)rd32(x, &R, ea + 2u);
                    x->sys.counts[X86_COUNT_DESCRIPTOR]++;
                    break;
                case 4: wr16(x, &R, ea, x->sys.cr0); break;         /* SMSW m16 */
                case 6: (void)rd16(x, &R, ea); x->sys.counts[X86_COUNT_DESCRIPTOR]++; break;   /* LMSW m16 */
                case 7: x->sys.counts[X86_COUNT_CONTROL]++; break;  /* INVLPG */
                default: UD();
                }
                break;
            case 0x06: case 0x08: case 0x09:                        /* CLTS INVD WBINVD */
                x->sys.counts[X86_COUNT_CONTROL]++;
                break;
            case 0x0B: UD();                                        /* UD2 */
            case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
                m = *p++;                                           /* PREFETCH, the hinted NOPs: nothing read */
                if (!ISREG) EA();
                break;
            case 0x20: case 0x22: {                                 /* MOV r32, CRn and back */
                u32 *cr;
                m = *p++;
                switch (REG) {
                case 0: cr = &x->sys.cr0; break;
                case 2: cr = &x->sys.cr2; break;
                case 3: cr = &x->sys.cr3; break;
                case 4: cr = &x->sys.cr4; break;
                default: UD();
                }
                if (b == 0x20u) c->r[RM] = *cr;
                else {
                    *cr = c->r[RM];
                    x->sys.counts[X86_COUNT_CONTROL]++;
                }
                break;
            }
            case 0x21: case 0x23:                                   /* MOV r32, DRn and back */
                m = *p++;
                if (b == 0x21u) c->r[RM] = x->sys.dr[REG];
                else {
                    x->sys.dr[REG] = c->r[RM];
                    x->sys.counts[X86_COUNT_CONTROL]++;
                }
                break;
            case 0x30:                                              /* WRMSR */
                msr_write(&x->sys, c->r[X86_ECX], c->r[X86_EAX], c->r[X86_EDX]);
                x->sys.counts[X86_COUNT_MSR_WRITE]++;
                break;
            case 0x31: {                                            /* RDTSC: the machine's time, this one counted */
                u64 t = R.c0 + R.done + 1u;
                c->r[X86_EAX] = (u32)t;
                c->r[X86_EDX] = (u32)(t >> 32);
                break;
            }
            case 0x32:                                              /* RDMSR */
                if (c->r[X86_ECX] == 0x10u) {
                    u64 t = R.c0 + R.done + 1u;
                    c->r[X86_EAX] = (u32)t;
                    c->r[X86_EDX] = (u32)(t >> 32);
                } else {
                    u32 hi;
                    c->r[X86_EAX] = msr_read(&x->sys, c->r[X86_ECX], &hi);
                    c->r[X86_EDX] = hi;
                }
                break;
            case 0x33: c->r[X86_EAX] = c->r[X86_EDX] = 0; break;    /* RDPMC */
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
            case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: {   /* CMOVcc */
                u32 e;
                m = *p++;
                if (!ISREG) EA();
                e = GET_E(VSZ);
                if FAULTED break;
                if (cond(&R, b & 15u)) set_reg(c, REG, VSZ, e);
                break;
            }
            case 0x80: case 0x81: case 0x82: case 0x83: case 0x84: case 0x85: case 0x86: case 0x87:
            case 0x88: case 0x89: case 0x8A: case 0x8B: case 0x8C: case 0x8D: case 0x8E: case 0x8F: {   /* Jcc rel */
                u32 d;
                if (o16) { d = (u32)(s32)(s16)le16(p); p += 2; }
                else { d = le32(p); p += 4; }
                if (cond(&R, b & 15u)) JUMP(NEXT() + d);
                break;
            }
            case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
            case 0x98: case 0x99: case 0x9A: case 0x9B: case 0x9C: case 0x9D: case 0x9E: case 0x9F:     /* SETcc */
                m = *p++;
                if (!ISREG) EA();
                SET_E(1u, cond(&R, b & 15u));
                break;
            case 0xA0: push(x, &R, VSZ, c->sreg[X86_FS] & 0xFFFFu); break;
            case 0xA8: push(x, &R, VSZ, c->sreg[X86_GS] & 0xFFFFu); break;
            case 0xA1: case 0xA9: {
                u32 v = pop(x, &R, VSZ);
                if (FAULTED) break;
                c->sreg[b == 0xA1u ? X86_FS : X86_GS] = v & 0xFFFFu;
                break;
            }
            case 0xA2: cpuid(c); x->sys.counts[X86_COUNT_CPUID]++; break;
            case 0xA3: case 0xAB: case 0xB3: case 0xBB: case 0xBA: {    /* BT BTS BTR BTC */
                u32 sz = VSZ, bits = sz * 8u, op, off, e, bit, cf;
                m = *p++;
                if (b == 0xBAu) {
                    if (REG < 4u) UD();
                    op = REG & 3u;
                    if (!ISREG) EA();
                    off = *p++;
                } else {
                    op = (b >> 3) & 3u;                             /* A3 0, AB 1, B3 2, BB 3 */
                    off = get_reg(c, REG, sz);
                    if (!ISREG) {
                        EA();
                        if (sz == 4u) ea += (u32)((s32)off >> 5) << 2;
                        else ea += (u32)((s32)(s16)off >> 4) << 1;
                    }
                }
                bit = off & (bits - 1u);
                e = GET_E(sz);
                if FAULTED break;
                cf = (e >> bit) & 1u;
                materialize(&R);
                R.fl = (R.fl & ~X86_CF) | cf;
                if (op == 1u) SET_E(sz, e | (1u << bit));
                else if (op == 2u) SET_E(sz, e & ~(1u << bit));
                else if (op == 3u) SET_E(sz, e ^ (1u << bit));
                break;
            }
            case 0xA4: case 0xA5: case 0xAC: case 0xAD: {           /* SHLD SHRD */
                u32 sz = VSZ, count, e, r;
                m = *p++;
                if (!ISREG) EA();
                count = (b & 1u) ? c->r[X86_ECX] : *p++;
                e = GET_E(sz);
                if FAULTED break;
                if (!(count & 31u)) break;
                r = shxd(&R, e, get_reg(c, REG, sz), count, sz, b >= 0xACu);
                SET_E(sz, r);
                break;
            }
            case 0xAF: {                                            /* IMUL Gv, Ev */
                u32 e, r, ovf;
                m = *p++;
                if (!ISREG) EA();
                e = GET_E(VSZ);
                if FAULTED break;
                if (!o16) {
                    s64 prod = (s64)(s32)c->r[REG] * (s64)(s32)e;
                    r = (u32)prod;
                    ovf = prod != (s64)(s32)r;
                    c->r[REG] = r;
                    R.res = r;
                    R.op = LZ(LZ_MUL, 0);
                } else {
                    s32 prod = (s32)(s16)c->r[REG] * (s32)(s16)e;
                    r = (u32)prod & 0xFFFFu;
                    ovf = prod != (s32)(s16)r;
                    set_reg(c, REG, 2, r);
                    R.res = r << 16;
                    R.op = LZ(LZ_MUL, 16);
                }
                R.a = ovf;
                break;
            }
            case 0xB0: case 0xB1: {                                 /* CMPXCHG */
                u32 sz = (b & 1u) ? VSZ : 1u, e, acc;
                m = *p++;
                if (!ISREG) EA();
                e = GET_E(sz);
                if FAULTED break;
                acc = get_reg(c, X86_EAX, sz);
                alu_sz(&R, 7, acc, e, sz);
                if (acc == e) SET_E(sz, get_reg(c, REG, sz));
                else {
                    if (!ISREG) wrsz(x, &R, ea, sz, e);
                    set_reg(c, X86_EAX, sz, e);
                }
                break;
            }
            case 0xB2: case 0xB4: case 0xB5: {                      /* LSS LFS LGS */
                u32 off, sel;
                m = *p++;
                if (ISREG) UD();
                EA();
                off = rdsz(x, &R, ea, VSZ);
                sel = rd16(x, &R, ea + VSZ);
                if FAULTED break;
                set_reg(c, REG, VSZ, off);
                c->sreg[b == 0xB2u ? X86_SS : b == 0xB4u ? X86_FS : X86_GS] = sel;
                break;
            }
            case 0xB6: case 0xB7: case 0xBE: case 0xBF: {           /* MOVZX MOVSX */
                u32 ssz = (b & 1u) ? 2u : 1u, e;
                m = *p++;
                if (!ISREG) EA();
                e = GET_E(ssz);
                if FAULTED break;
                if (b >= 0xBEu) e = ssz == 1u ? (u32)(s32)(s8)e : (u32)(s32)(s16)e;
                set_reg(c, REG, VSZ, e);
                break;
            }
            case 0xBC: case 0xBD: {                                 /* BSF BSR */
                u32 sz = VSZ, e;
                m = *p++;
                if (!ISREG) EA();
                e = GET_E(sz);
                if FAULTED break;
                materialize(&R);
                if (!e) R.fl |= X86_ZF;
                else {
                    R.fl &= ~X86_ZF;
                    set_reg(c, REG, sz, b == 0xBCu ? (u32)__builtin_ctz(e) : 31u - (u32)__builtin_clz(e));
                }
                break;
            }
            case 0xC0: case 0xC1: {                                 /* XADD */
                u32 sz = (b & 1u) ? VSZ : 1u, e, g, r;
                m = *p++;
                if (!ISREG) EA();
                e = GET_E(sz);
                if FAULTED break;
                g = get_reg(c, REG, sz);
                r = alu_sz(&R, 0, e, g, sz);
                set_reg(c, REG, sz, e);
                SET_E(sz, r);
                break;
            }
            case 0xC7: {                                            /* CMPXCHG8B */
                u32 lo, hi;
                m = *p++;
                if (REG != 1u || ISREG) UD();
                EA();
                lo = rd32(x, &R, ea);
                hi = rd32(x, &R, ea + 4u);
                if FAULTED break;
                materialize(&R);
                if (lo == c->r[X86_EAX] && hi == c->r[X86_EDX]) {
                    R.fl |= X86_ZF;
                    wr32(x, &R, ea, c->r[X86_EBX]);
                    wr32(x, &R, ea + 4u, c->r[X86_ECX]);
                } else {
                    R.fl &= ~X86_ZF;
                    wr32(x, &R, ea, lo);
                    wr32(x, &R, ea + 4u, hi);
                    c->r[X86_EAX] = lo;
                    c->r[X86_EDX] = hi;
                }
                break;
            }
            case 0xC8: case 0xC9: case 0xCA: case 0xCB: case 0xCC: case 0xCD: case 0xCE: case 0xCF:   /* BSWAP */
                if (o16) set_reg(c, b & 7u, 2, 0);
                else c->r[b & 7u] = __builtin_bswap32(c->r[b & 7u]);
                break;
            case 0xAE:                                              /* FXSAVE FXRSTOR LDMXCSR STMXCSR SFENCE */
                m = *p++;
                if (ISREG) {
                    if (m >= 0xF8u && !o16 && !rep) break;           /* SFENCE */
                    UD();                                           /* LFENCE MFENCE (SSE2) and the rest */
                }
                if (REG > 3u) UD();                                 /* CLFLUSH (SSE2) and the rest */
                EA();
                goto sse;
            /* MMX and SSE */
            case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
            case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F:
            case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
            case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
            case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67:
            case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F:
            case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
            case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F:
            case 0xC2: case 0xC3: case 0xC4: case 0xC5: case 0xC6:
            case 0xD0: case 0xD1: case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6: case 0xD7:
            case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
            case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE4: case 0xE5: case 0xE6: case 0xE7:
            case 0xE8: case 0xE9: case 0xEA: case 0xEB: case 0xEC: case 0xED: case 0xEE: case 0xEF:
            case 0xF0: case 0xF1: case 0xF2: case 0xF3: case 0xF4: case 0xF5: case 0xF6: case 0xF7:
            case 0xF8: case 0xF9: case 0xFA: case 0xFB: case 0xFC: case 0xFD: case 0xFE: case 0xFF:
                if (b == 0x77u) {                                   /* EMMS */
                    m = 0xC0u;
                } else {
                    m = *p++;
                    if (!ISREG) EA();
                }
            sse:
                in.op = b;
                in.modrm = m;
                in.ea = ea;
                in.imm = (b >= 0x70u && b <= 0x73u) || b == 0xC2u || (b >= 0xC4u && b <= 0xC6u) ? *p++ : 0u;
                in.o16 = o16;
                in.a16 = a16;
                in.rep = rep;
                in.sbase = sbase;
                in.eip = R.start;
                if (!ISREG || b == 0x2Eu || b == 0x2Fu || b == 0xF7u)
                    CALL_UNIT(sse_execute);                         /* memory, COMISS, MASKMOVQ */
                else
                    CALL_UNIT_QUIET(sse_execute);
                break;
            default:                                                /* 0F 0D (3DNow!), SYSENTER... */
                UD();
            }
            break;
        default:
            UD();
        }
        R.eip = NEXT();
    next:
        R.done++;
    counted:
        if (UNLIKELY(R.slow)) {
            R.slow = 0;
            if (x->fault.pending) {                                 /* the instruction did not happen: not counted */
                R.done--;
                goto pagefault;
            }
            if (x->stop) {
                ret = x->stop;
                x->stop = 0;
                goto out;
            }
        }
        if (UNLIKELY(trap)) {
            vec = X86_DB;
            goto trapped;
        }
    }
    goto out;

pagefault:                                                          /* mem.c said which, where; the instruction's EIP */
    x->fault.eip = R.start;
    R.eip = R.start;
    ret = XBOX_STOP_FAULT;
    x->sys.counts[X86_COUNT_FAULT]++;
    goto out;
fault:                                                              /* a fault: EIP on the instruction, not counted */
    x->fault.vector = vec;
    x->fault.code = code;
    x->fault.address = 0;
    x->fault.eip = R.start;
    R.eip = R.start;
    ret = XBOX_STOP_FAULT;
    x->sys.counts[X86_COUNT_FAULT]++;
    goto out;
trapped:                                                            /* a trap: the instruction done, EIP after it */
    x->fault.vector = vec;
    x->fault.code = 0;
    x->fault.address = 0;
    x->fault.eip = R.start;
    ret = XBOX_STOP_FAULT;
    x->sys.counts[X86_COUNT_FAULT]++;
out:
    c->eip = R.eip;
    c->eflags = eflags_now(&R) | 2u;
    x->executed = R.done;
    x->cycles = R.c0 + R.done;
    return ret;
}
