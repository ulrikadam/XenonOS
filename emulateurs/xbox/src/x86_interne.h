/* XBOX.XOA (GPL-2.0): what the processor's three files (x86.c, x87.c, sse.c) share, and nobody else. */
#ifndef X86_INTERNE_H
#define X86_INTERNE_H
#include "xbox.h"

#define X86_INLINE static inline __attribute__((always_inline))

/* x->sys.counts[]: the processor's counters, for the journal. */
enum {
    X86_COUNT_FPU_UNMASKED,     /* x87 exceptions the guest had unmasked: handled as masked (no #MF in this step) */
    X86_COUNT_SSE_UNMASKED,     /* the same for SSE (no #XM) */
    X86_COUNT_DESCRIPTOR,       /* LGDT LIDT LLDT LTR LMSW: no effect */
    X86_COUNT_CONTROL,          /* MOV to CRn or DRn, CLTS, INVD, WBINVD, INVLPG: no effect */
    X86_COUNT_PORT_IN,          /* IN and INS (each turn) */
    X86_COUNT_PORT_OUT,         /* OUT and OUTS */
    X86_COUNT_MSR_WRITE,        /* WRMSR */
    X86_COUNT_CPUID,
    X86_COUNT_FAULT             /* exceptions reported (x86_run returned XBOX_STOP_FAULT) */
};

/* x->sys.own[]: the processor's own words. */
enum {
    X86_OWN_X87_UNSUPPORTED     /* the x87 instruction under way read an unsupported encoding: its result the indefinite,
                                 * whatever NaN the other operand is (x87.c) */
};

/* An x87, MMX or SSE instruction as x86_run decoded it. */
struct x86_insn {
    u32 op;                     /* x87: its first byte, D8-DF; MMX and SSE: the byte after 0F */
    u32 modrm;
    u32 ea;                     /* the memory operand's linear address (when modrm < 0xC0) */
    u32 imm;                    /* the imm8 that follows (PSHUFW, the shifts by an immediate, CMPPS, PINSRW...) */
    u32 o16, a16;               /* the 66 and 67 prefixes */
    u32 rep;                    /* 0, 0xF2 or 0xF3: the last of them */
    u32 sbase;                  /* the base of the segment the instruction names (MASKMOVQ's DS:EDI) */
    u32 eip;                    /* the instruction's address */
};

/* x87_execute (x87.c) and sse_execute (sse.c) run with x->cpu whole (EIP on the instruction, EFLAGS whole) and
 * x->cycles counting the instructions before it; x86_run takes EFLAGS and the time again after them. They read and
 * write the guest's memory through xbox_read* and xbox_write*. They return 0, or 1 + the vector of an exception they
 * raise (#UD, #GP(0)); a page fault is left in x->fault.pending. */
u32 x87_execute(struct xbox *x, const struct x86_insn *in);
u32 sse_execute(struct xbox *x, const struct x86_insn *in);

/* x87.c's helpers that sse.c uses too. */
void x87_mmx_enter(struct x86 *c);                  /* an MMX instruction: TOP 0, every register valid */
u64 x87_mmx_get(const struct x86 *c, u32 i);        /* MM i */
void x87_mmx_set(struct x86 *c, u32 i, u64 v);      /* MM i written (R i: its exponent 0xFFFF) */
double x87_sqrt(double d);                          /* correctly rounded, for d > 0 finite (others: the caller's) */
/* An integral double (already rounded) to a 32-bit integer: 1 and *out when it fits, 0 otherwise (NaN too). */
u32 x87_int32(double d, s32 *out);
/* d rounded to an integral double by RC (0 to nearest even, 1 down, 2 up, 3 toward zero); NaN and infinities as they
 * are; the sign of a zero result is d's. */
double x87_round(double d, u32 rc);

/* The bits of a double or a float, and back (the same on both byte orders: a value's bits, not its bytes). */
X86_INLINE u64 x86_dbits(double d) { u64 v; __builtin_memcpy(&v, &d, 8); return v; }
X86_INLINE double x86_dval(u64 v) { double d; __builtin_memcpy(&d, &v, 8); return d; }
X86_INLINE u32 x86_fbits(float f) { u32 v; __builtin_memcpy(&v, &f, 4); return v; }
X86_INLINE float x86_fval(u32 v) { float f; __builtin_memcpy(&f, &v, 4); return f; }

#endif
