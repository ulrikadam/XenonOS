/* PS1.XOA (GPL-2.0): a model of the console's processor (PowerPC, 32 bits, big-endian), for the trials on the PC
 * only: the code rec.c makes is run here, instruction by instruction, so that it can be checked against the
 * interpreter picture by picture (essais/essai_rec.py). Written from the PowerPC architecture's description, only
 * the instructions rec.c makes; any other one stops the trial. Built on the PC only (not on the console).
 *
 * The code's addresses are the model's: each piece of the host's memory rec.c uses is given an address here
 * (ppc_sim_map), read either as the host's own words (the processor's state, the tables, the code, the stack) or
 * as bytes (the PlayStation's memory, read by lwbrx and the like as the console does). A call to a helper (bctrl
 * to an address ppc_sim_helper gave) runs the host's function; the registers a call may change are then spoiled,
 * so that code relying on them is caught; those it must keep (r1, r14-r31) are checked when the code returns. */
#if !defined(__powerpc__)
#include "ps1.h"
#include <stdio.h>
#include <stdlib.h>

#define MAGIC 0xfffffff0u                       /* The return address the trial's call gives: the end. */
#define HELPERS 0x7f000000u

enum { MAP_WORDS = 0, MAP_BYTES = 1 };
static struct region {
    u32 base, size, kind;
    u8 *host;
} regions[16];
static u32 regions_n, next_base = 0x10000000u;
static u32 (*helpers[64])(u32, u32);
static u32 helpers_n;
static u32 stack[16384];
static u64 executed;

static void stop(const char *why, u32 a, u32 b) {
    fprintf(stderr, "ppc_sim: %s %08x %08x\n", why, a, b);
    abort();
}

static void add_region(void *x, u32 bytes, u32 kind);

/* The stack is the first zone, always. */
static void ready(void) { if (!regions_n) add_region(stack, sizeof(stack), MAP_WORDS); }

void ppc_sim_map(void *x, u32 bytes, u32 kind) {
    ready();
    add_region(x, bytes, kind);
}

static void add_region(void *x, u32 bytes, u32 kind) {
    for (u32 i = 0; i < regions_n; ++i)
        if (regions[i].host == (u8 *)x) {               /* Given again (a new start): the same address. */
            regions[i].size = bytes;
            regions[i].kind = kind;
            return;
        }
    if (regions_n == 16u) stop("trop de zones", bytes, 0);
    regions[regions_n].base = next_base;
    regions[regions_n].size = bytes;
    regions[regions_n].kind = kind;
    regions[regions_n].host = (u8 *)x;
    regions_n++;
    next_base += (bytes + 0x01ffffffu) & ~0x00ffffffu;
}

u32 ppc_sim_address(const void *x) {
    const u8 *h = (const u8 *)x;
    ready();
    for (u32 i = 0; i < regions_n; ++i)
        if (h >= regions[i].host && h < regions[i].host + regions[i].size) return regions[i].base + (u32)(h - regions[i].host);
    stop("adresse de l'hote inconnue", 0, 0);
    return 0;
}

u32 ppc_sim_helper(u32 (*f)(u32, u32)) {
    for (u32 i = 0; i < helpers_n; ++i) if (helpers[i] == f) return HELPERS + 4u * i;
    if (helpers_n == 64u) stop("trop d'aides", 0, 0);
    helpers[helpers_n] = f;
    return HELPERS + 4u * helpers_n++;
}

static struct region *find(u32 a, u32 bytes) {
    for (u32 i = 0; i < regions_n; ++i)
        if (a - regions[i].base < regions[i].size && a - regions[i].base + bytes <= regions[i].size) return &regions[i];
    stop("adresse hors des zones", a, bytes);
    return 0;
}

/* lwz, stw: a word in the processor's order (on a words zone, the host's own word). */
static u32 load_word(u32 a) {
    struct region *r = find(a, 4);
    u8 *h = r->host + (a - r->base);
    if (a & 3u) stop("mot non aligne", a, 0);
    if (r->kind == MAP_WORDS) return *(u32 *)h;
    return ((u32)h[0] << 24) | ((u32)h[1] << 16) | ((u32)h[2] << 8) | h[3];
}
static void store_word(u32 a, u32 v) {
    struct region *r = find(a, 4);
    u8 *h = r->host + (a - r->base);
    if (a & 3u) stop("mot non aligne", a, 0);
    if (r->kind == MAP_WORDS) { *(u32 *)h = v; return; }
    h[0] = (u8)(v >> 24); h[1] = (u8)(v >> 16); h[2] = (u8)(v >> 8); h[3] = (u8)v;
}
/* lbz, stb, lwbrx and the like: bytes only (the PlayStation's memory, the pages). */
static u8 *bytes_at(u32 a, u32 n) {
    struct region *r = find(a, n);
    if (r->kind != MAP_BYTES) stop("octets dans une zone de mots", a, n);
    return r->host + (a - r->base);
}

static u32 gpr[32], cr, ca, lr, ctr, pc;

static void set_cr(u32 field, u32 bits) { cr = (cr & ~(0xf0000000u >> (4u * field))) | ((bits & 15u) << (28u - 4u * field)); }
static void compare(u32 field, u32 lt, u32 gt) { set_cr(field, lt ? 8u : gt ? 4u : 2u); }
static void record(u32 v) { compare(0, (s32)v < 0, (s32)v > 0); }
static u32 cr_bit(u32 bi) { return (cr >> (31u - bi)) & 1u; }
static u32 mask(u32 mb, u32 me) {
    u32 a = 0xffffffffu >> mb, b = me == 31u ? 0xffffffffu : ~(0xffffffffu >> (me + 1u));
    return mb <= me ? (a & b) : (a | b);
}
static u32 rotl(u32 v, u32 n) { return n ? (v << n) | (v >> (32u - n)) : v; }

static void step(void) {
    u32 w = load_word(pc), op = w >> 26, d = (w >> 21) & 31u, a = (w >> 16) & 31u, b = (w >> 11) & 31u;
    u32 imm = w & 0xffffu, simm = (u32)(s32)(s16)imm, va = a ? gpr[a] : 0u, next = pc + 4u;
    executed++;
    switch (op) {
    case 14: gpr[d] = va + simm; break;                                 /* addi */
    case 15: gpr[d] = va + (imm << 16); break;                          /* addis */
    case 24: gpr[a] = gpr[d] | imm; break;                              /* ori */
    case 25: gpr[a] = gpr[d] | (imm << 16); break;                      /* oris */
    case 26: gpr[a] = gpr[d] ^ imm; break;                              /* xori */
    case 27: gpr[a] = gpr[d] ^ (imm << 16); break;                      /* xoris */
    case 28: gpr[a] = gpr[d] & imm; record(gpr[a]); break;              /* andi. */
    case 29: gpr[a] = gpr[d] & (imm << 16); record(gpr[a]); break;      /* andis. */
    case 32: gpr[d] = load_word(va + simm); break;                      /* lwz */
    case 36: store_word(va + simm, gpr[d]); break;                      /* stw */
    case 37: { u32 at = gpr[a] + simm; store_word(at, gpr[d]); gpr[a] = at; break; }    /* stwu */
    case 46: for (u32 r = d, at = va + simm; r < 32u; ++r, at += 4u) gpr[r] = load_word(at); break;   /* lmw */
    case 47: for (u32 r = d, at = va + simm; r < 32u; ++r, at += 4u) store_word(at, gpr[r]); break;   /* stmw */
    case 11:                                                            /* cmpwi */
        if (w & 0x00600000u) stop("cmpi, champ", w, pc);
        compare((w >> 23) & 7u, (s32)gpr[a] < (s32)simm, (s32)gpr[a] > (s32)simm);
        break;
    case 10:                                                            /* cmplwi */
        if (w & 0x00600000u) stop("cmpli, champ", w, pc);
        compare((w >> 23) & 7u, gpr[a] < imm, gpr[a] > imm);
        break;
    case 21: {                                                          /* rlwinm */
        u32 sh = b, mb = (w >> 6) & 31u, me = (w >> 1) & 31u;
        gpr[a] = rotl(gpr[d], sh) & mask(mb, me);
        if (w & 1u) record(gpr[a]);
        break;
    }
    case 18: {                                                          /* b, bl */
        u32 off = w & 0x03fffffcu;
        if (w & 2u) stop("b avec AA", w, pc);
        if (off & 0x02000000u) off |= 0xfc000000u;
        if (w & 1u) lr = pc + 4u;
        next = pc + off;
        break;
    }
    case 16: {                                                          /* bc */
        u32 bo = d, bi = a, off = (u32)(s32)(s16)(w & 0xfffcu);
        if ((w & 3u) || !(bo & 4u)) stop("bc non pris en charge", w, pc);
        if ((bo & 16u) || cr_bit(bi) == ((bo >> 3) & 1u)) next = pc + off;
        break;
    }
    case 19: {
        u32 xo = (w >> 1) & 0x3ffu, lk = w & 1u;
        if (d != 20u) stop("bclr/bcctr conditionnel", w, pc);
        if (xo == 16u) {                                                /* blr */
            if (lk) stop("blrl", w, pc);
            next = lr;
        } else if (xo == 528u) {                                        /* bctr, bctrl */
            if (lk && ctr - HELPERS < 4u * helpers_n) {
                u32 k = (ctr - HELPERS) / 4u;
                gpr[3] = helpers[k](gpr[3], gpr[4]);
                gpr[0] = 0x0badf00du;                                   /* What a call may change: spoiled. */
                for (u32 r = 4; r <= 12u; ++r) gpr[r] = 0xdead0000u + r;
                cr = (cr & 0x00fff000u) | 0xa5000a5au;                  /* cr0, cr1, cr5-cr7 */
                ca = 1;
                ctr = 0xdeadc7c7u;
                lr = next;
                break;
            }
            if (lk) lr = next;
            next = ctr;
        } else {
            stop("op 19 inconnu", w, pc);
        }
        break;
    }
    case 31: {
        u32 xo = (w >> 1) & 0x3ffu, rc = w & 1u, vs = gpr[d], vb = gpr[b], r = 0, write = 1, to = a;
        switch (xo) {
        case 0: write = 0; if (w & 0x00600000u) stop("cmp, champ", w, pc); compare(d >> 2, (s32)gpr[a] < (s32)vb, (s32)gpr[a] > (s32)vb); break;
        case 32: write = 0; if (w & 0x00600000u) stop("cmpl, champ", w, pc); compare(d >> 2, gpr[a] < vb, gpr[a] > vb); break;
        case 266: to = d; r = gpr[a] + vb; break;                       /* add */
        case 40: to = d; r = vb - gpr[a]; break;                        /* subf */
        case 8: to = d; r = vb - gpr[a]; ca = vb >= gpr[a]; break;      /* subfc */
        case 136: {                                                     /* subfe */
            u64 sum = (u64)(~gpr[a]) + vb + ca;
            to = d; r = (u32)sum; ca = (u32)(sum >> 32) & 1u;
            break;
        }
        case 104: to = d; r = 0u - gpr[a]; break;                       /* neg */
        case 235: to = d; r = gpr[a] * vb; break;                       /* mullw */
        case 75: to = d; r = (u32)((u64)((s64)(s32)gpr[a] * (s64)(s32)vb) >> 32); break;   /* mulhw */
        case 11: to = d; r = (u32)(((u64)gpr[a] * vb) >> 32); break;    /* mulhwu */
        case 491:                                                       /* divw */
            to = d;
            if (!vb || (gpr[a] == 0x80000000u && vb == 0xffffffffu)) stop("divw indefini", gpr[a], vb);
            r = (u32)((s32)gpr[a] / (s32)vb);
            break;
        case 459: to = d; if (!vb) stop("divwu par 0", gpr[a], pc); r = gpr[a] / vb; break;
        case 28: r = vs & vb; break;                                    /* and */
        case 60: r = vs & ~vb; break;                                   /* andc */
        case 444: r = vs | vb; break;                                   /* or */
        case 316: r = vs ^ vb; break;                                   /* xor */
        case 124: r = ~(vs | vb); break;                                /* nor */
        case 24: r = (vb & 32u) ? 0u : vs << (vb & 31u); break;         /* slw */
        case 536: r = (vb & 32u) ? 0u : vs >> (vb & 31u); break;        /* srw */
        case 792: {                                                     /* sraw */
            u32 n = vb & 63u;
            if (n > 31u) { r = (s32)vs < 0 ? 0xffffffffu : 0u; ca = (s32)vs < 0; }
            else { r = (u32)((s32)vs >> n); ca = (s32)vs < 0 && n && (vs & ((1u << n) - 1u)); }
            break;
        }
        case 824: r = (u32)((s32)vs >> b); ca = (s32)vs < 0 && b && (vs & ((1u << b) - 1u)); break;   /* srawi */
        case 954: r = (u32)(s32)(s8)vs; break;                          /* extsb */
        case 922: r = (u32)(s32)(s16)vs; break;                         /* extsh */
        case 23: to = d; r = load_word(va + vb); break;                 /* lwzx */
        case 87: to = d; r = *bytes_at(va + vb, 1); break;              /* lbzx */
        case 215: write = 0; *bytes_at(va + vb, 1) = (u8)vs; break;     /* stbx */
        case 534: { const u8 *h = bytes_at(va + vb, 4); to = d; r = h[0] | ((u32)h[1] << 8) | ((u32)h[2] << 16) | ((u32)h[3] << 24); break; }
        case 790: { const u8 *h = bytes_at(va + vb, 2); to = d; r = h[0] | ((u32)h[1] << 8); break; }    /* lhbrx */
        case 662: { u8 *h = bytes_at(va + vb, 4); write = 0; h[0] = (u8)vs; h[1] = (u8)(vs >> 8); h[2] = (u8)(vs >> 16); h[3] = (u8)(vs >> 24); break; }
        case 918: { u8 *h = bytes_at(va + vb, 2); write = 0; h[0] = (u8)vs; h[1] = (u8)(vs >> 8); break; }  /* sthbrx */
        case 339: {                                                     /* mfspr: mflr */
            u32 spr = ((w >> 16) & 31u) | (((w >> 11) & 31u) << 5);
            if (spr != 8u) stop("mfspr", w, pc);
            to = d; r = lr;
            break;
        }
        case 467: {                                                     /* mtspr: mtlr, mtctr */
            u32 spr = ((w >> 16) & 31u) | (((w >> 11) & 31u) << 5);
            write = 0;
            if (spr == 8u) lr = vs;
            else if (spr == 9u) ctr = vs;
            else stop("mtspr", w, pc);
            break;
        }
        default: stop("op 31 inconnu", w, pc);
        }
        if (write) {
            gpr[to] = r;
            if (rc) record(r);
        }
        break;
    }
    default: stop("instruction inconnue", w, pc);
    }
    pc = next;
}

void ppc_sim_run(u32 entry) {
    u32 kept[32], top;
    top = ppc_sim_address(stack) + (u32)sizeof(stack) - 64u;
    for (u32 r = 0; r < 32u; ++r) gpr[r] = 0x5a5a0000u + r * 0x111u;
    gpr[1] = top;
    for (u32 r = 0; r < 32u; ++r) kept[r] = gpr[r];
    lr = MAGIC;
    pc = entry;
    for (u64 guard = 0; pc != MAGIC; ++guard) {
        if (guard > 200000000u) stop("trop long, pc", pc, load_word(pc));
        step();
    }
    if (gpr[1] != top) stop("r1 change", gpr[1], top);
    for (u32 r = 14; r < 32u; ++r) if (gpr[r] != kept[r]) stop("registre non garde", r, gpr[r]);
}

u64 ppc_sim_executed(void) { return executed; }
#endif
