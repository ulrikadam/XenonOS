/* GC.XOA (GPL-2.0): the GameCube's processor, an IBM Gekko (a PowerPC 750CXe with paired singles), interpreted. */
/*
 * Written from the public documentation only: IBM's PowerPC 750CL user's manual (paired singles, quantized loads
 * and stores, the GQRs, HID2, the locked cache and its DMA), the PowerPC programming environments manual for
 * 32-bit processors (every other instruction, the exceptions, the BATs, the page table, floating point) and
 * YAGCD's chapter 3. The contract is gc.h; the plan emulateurs/gamecube/LISEZMOI.md.
 *
 * Time. One instruction is one cycle of the machine's clock (g->cpu.cycles, 486 million a second). The time base
 * and the decrementer move one tick every GC_CYCLES_PER_TICK cycles, kept up to date lazily (tb_bring): when they
 * are read or written, in gc_cpu_timebase and at the end of every run. A run never goes past the cycle where the
 * decrementer turns negative, so that its exception is taken there (at the start of the next run). A branch to
 * itself (b ., or bc "always" to itself) makes the time jump to the run's end, the devices' next event, instead of
 * turning.
 *
 * Speed. gc_cpu_run keeps the place (pc), the clock (now) and the run's end in local variables: the console's
 * processor waits a long time when it reads back what it has just stored (PS1.XOA's lesson). They are written to
 * g->cpu before anything that may reach a device (the bus, an exception, a host call) and at the end; the run's end
 * is read again after the bus, where a device may have brought it nearer (gc_soon). MEM1 is read and written
 * directly when the segment's map allows it; the instruction's page is remembered while the fetches stay in it.
 *
 * Memory. MEM1 and the locked cache are read and written here; anything else goes to the bus (mem.c, physical
 * addresses), with its exact size when aligned (the gather pipe needs the stores in order, at their size), byte by
 * byte otherwise. An access astride two 4 KiB pages (outside a whole-segment map) is translated page by page and
 * done byte by byte, both pages translated before anything is written. No alignment exception is ever raised.
 *
 * Floating point. C doubles; the fused instructions are each written as one C expression (clang fuses it on the
 * console and on the PC bench, whose processor has FMA), every other operation alone in its statement so that it is
 * never fused. The single-precision fused ones (fmadds, ps_madd and their kin) are rounded once, to single, as the
 * 750CL manual describes them: the host's fused result is a double, and when that double lies exactly halfway
 * between two singles the exact remainder (error-free transformations) says which way to go (fused_single). NaNs,
 * the default NaN, the conversions between singles and doubles in loads and stores, and the saturations are done
 * here on the bits, never left to the host. FPSCR[NI], the non-IEEE mode (750CL manual, tables 2-24 and 2-25): a
 * denormalized operand of an arithmetic instruction, a comparison or a select is taken as zero, and a result
 * denormalized before its rounding is a zero of its sign; "denormalized" is judged by the instruction's precision
 * (below 2^-126 for the single-precision instructions and the pairs, a double's denormal for the others), the 750's
 * own tag of each register's precision not being kept. Approximations (documented in LISEZMOI.md): FPRF, FR, FI,
 * OX, UX, XX are not updated by the arithmetic; arithmetic rounds to nearest whatever FPSCR[RN] says (only fctiw
 * follows RN); fres and frsqrte are more exact than the real chip's estimates; the 25-bit rounding of the
 * multiplier of single-precision products is not done.
 *
 * The derived words of struct gc_cpu that only this file reads:
 *  - map_d[s], map_i[s], s = an effective address >> 28: how data accesses (map_d) and fetches (map_i) of those
 *    256 MiB translate now. With the low bit MAP_READ (1) (and MAP_WRITE, 2), every address of the segment may be
 *    read (and written) as physical = effective + (value & 0xF0000000): translation off (+ 0), or one BAT of 256 MiB
 *    covering the segment (the IPL's, 0x80000000 and 0xC0000000), the lowest that matches, its PP allowing it.
 *    Without those bits, each access looks at the BATs and the page table (the slow way, which also raises the
 *    faults). Made again by gc_cpu_changed, mtspr of a BAT, and whenever MSR[IR], [DR] or [PR] change.
 *  - tlb[2n] and tlb[2n + 1], n = (effective address >> 12) & 127: what the page table answered for one 4 KiB page:
 *    the effective page | TLB_VALID (1) | TLB_WRITE (2: a store may use it at once, its PP allows it and the PTE's C
 *    bit is already set), then the physical page. Emptied by gc_cpu_changed, mtspr SDR1, mtsr, mtsrin, tlbie,
 *    tlbsync and any change of MSR[PR] (the protection key follows it); MSR[IR] and [DR] change nothing it holds.
 *  - own[0]: icbi run (the translator will need to know when code is said to have changed); own[1]: page-table
 *    walks; own[2]: data accesses taken the slow way; own[3]: locked-cache DMAs; own[4]: their 32-byte lines; the
 *    other words 0.
 */
#include "gc.h"

#define MAP_READ 1u
#define MAP_WRITE 2u
#define TLB_VALID 1u
#define TLB_WRITE 2u
#define TLB_PAGES 128u
#define NO_PAGE 0xFFFFFFFFu             /* the fetch's page remembered by gc_cpu_run: none (never a page's base) */

#define XER_SO 0x80000000u
#define XER_OV 0x40000000u
#define XER_CA 0x20000000u
#define XER_BITS 0xE000007Fu            /* what the 750 keeps of XER: SO, OV, CA, the byte count */

#define SR_T 0x80000000u                /* segment register: direct-store segment (not supported: not found) */
#define SR_KS 0x40000000u               /* protection key in supervisor state */
#define SR_KP 0x20000000u               /* protection key in problem state */
#define SR_N 0x10000000u                /* no-execute */
#define PTE_R 0x00000100u
#define PTE_C 0x00000080u

#define ILLEGAL (GC_EXC_PROGRAM | GC_SRR1_ILLEGAL)
#define PRIVILEGED (GC_EXC_PROGRAM | GC_SRR1_PRIVILEGED)

/* FPSCR bits. */
#define FPSCR_FX 0x80000000u
#define FPSCR_FEX 0x40000000u
#define FPSCR_VX 0x20000000u
#define FPSCR_ZX 0x04000000u
#define FPSCR_VXSNAN 0x01000000u
#define FPSCR_VXISI 0x00800000u
#define FPSCR_VXIDI 0x00400000u
#define FPSCR_VXZDZ 0x00200000u
#define FPSCR_VXIMZ 0x00100000u
#define FPSCR_VXVC 0x00080000u
#define FPSCR_FPCC 0x0000F000u
#define FPSCR_VXSQRT 0x00000200u
#define FPSCR_VXCVI 0x00000100u
#define FPSCR_NI 0x00000004u            /* non-IEEE mode: denormalized operands and results taken as zero */
#define FPSCR_VX_ALL 0x01F80700u        /* VXSNAN to VXVC, VXSOFT, VXSQRT, VXCVI: VX is their OR */
#define FPSCR_EXCEPTIONS 0x1FF80700u    /* OX, UX, ZX, XX and the VX bits: one going from 0 to 1 sets FX */
#define FPSCR_STICKY 0x9FF80700u        /* what mcrfs clears in the field it copies (FEX and VX follow) */

#define SIGN 0x8000000000000000ull
#define EXPONENT 0x7FF0000000000000ull
#define QUIET 0x0008000000000000ull
#define DEFAULT_NAN 0x7FF8000000000000ull
#define FROM_FPSCR 0xFFF8000000000000ull /* the high word mffs and fctiw leave */
#define NORMAL_DOUBLE 0x0010000000000000ull     /* the smallest normal double (2^-1022), as bits */
#define NORMAL_SINGLE 0x3810000000000000ull     /* the smallest normal single (2^-126), as a double's bits */

/* ================================================================ small helpers */
static inline u32 rotl(u32 v, u32 n) { n &= 31u; return (v << n) | (v >> ((32u - n) & 31u)); }

/* The mask of rlwinm and its kin: bits mb to me (bit 0 the highest), wrapping when mb > me. */
static inline u32 mask_of(u32 mb, u32 me) {
    u32 from = 0xFFFFFFFFu >> mb, to = 0xFFFFFFFFu << (31u - me);
    return mb <= me ? (from & to) : (from | to);
}

/* CR field n (0 the highest) set to v (4 bits). */
static inline u32 cr_set(u32 cr, u32 n, u32 v) {
    u32 shift = (7u - n) * 4u;
    return (cr & ~(0xFu << shift)) | (v << shift);
}

static inline u32 sprn(u32 ins) { return ((ins >> 16) & 31u) | (((ins >> 11) & 31u) << 5); }

/* The SPRs a program may reach in problem state: XER, LR, CTR, the time base's reading numbers, the user copies
 * of the performance monitor. */
static inline u32 user_spr(u32 n) {
    return n == GC_SPR_XER || n == GC_SPR_LR || n == GC_SPR_CTR || n == GC_SPR_TBL_READ || n == GC_SPR_TBU_READ
           || (n >= GC_SPR_UMMCR0 && n <= GC_SPR_USDA);
}

/* tw and twi: TO 16 less, 8 greater (signed), 4 equal, 2 less, 1 greater (unsigned). */
static inline u32 trap_if(u32 to, u32 a, u32 b) {
    return ((to & 16u) && (s32)a < (s32)b) || ((to & 8u) && (s32)a > (s32)b) || ((to & 4u) && a == b)
           || ((to & 2u) && a < b) || ((to & 1u) && a > b);
}

/* ================================================================ the time base and the decrementer */
/* tb and DEC brought up to the clock `now` (one tick each GC_CYCLES_PER_TICK cycles); the decrementer's exception
 * waits when DEC's top bit went from 0 to 1. */
static void tb_bring(struct gc_cpu *c, u32 now) {
    u32 total = c->tb_frac + (now - c->tb_at), ticks = total / GC_CYCLES_PER_TICK, dec = c->spr[GC_SPR_DEC];
    c->tb_frac = total - ticks * GC_CYCLES_PER_TICK;
    c->tb_at = now;
    if (!ticks) return;
    c->tb += ticks;
    c->spr[GC_SPR_DEC] = dec - ticks;
    if ((s32)dec >= 0 && ticks > dec) c->dec_pending = 1;
}

/* A run's end brought back to the cycle where DEC goes below 0 (tb_at must be `now`). */
static u32 dec_cap(const struct gc_cpu *c, u32 now, u32 end) {
    u32 dec = c->spr[GC_SPR_DEC], until;
    if ((s32)dec < 0 || dec > 0x15555553u || (s32)(end - now) <= 0) return end;   /* (dec + 1) x 12 fits in 32 bits */
    until = (dec + 1u) * GC_CYCLES_PER_TICK - c->tb_frac;
    return until < end - now ? now + until : end;
}

u64 gc_cpu_timebase(struct gc *g) {
    tb_bring(&g->cpu, g->cpu.cycles);
    return g->cpu.tb;
}

/* ================================================================ translation */
static void tlb_flush(struct gc_cpu *c) {
    for (u32 i = 0; i < 2u * TLB_PAGES; i += 2u) c->tlb[i] = 0;
}

/* The lowest usable BAT (instruction BATs from base GC_SPR_IBAT0U, data from GC_SPR_DBAT0U) that matches `ea`:
 * 1, *physical and its PP; else 0. */
static u32 bat_find(const struct gc_cpu *c, u32 ea, u32 base, u32 *physical, u32 *pp) {
    u32 pr = c->msr & GC_MSR_PR;
    for (u32 n = 0; n < 4u; ++n) {
        u32 upper = c->spr[base + 2u * n], lower = c->spr[base + 2u * n + 1u], bl = ((upper >> 2) & 0x7FFu) << 17;
        if (!(pr ? (upper & 1u) : (upper & 2u)) || ((ea ^ upper) & 0xFFFE0000u & ~bl)) continue;
        *physical = (lower & 0xFFFE0000u & ~bl) | (ea & (bl | 0x1FFFFu));
        *pp = lower & 3u;
        return 1;
    }
    return 0;
}

/* One segment's map (see the top of this file). A BAT only ever matches addresses of the segment its top four bits
 * name: the lowest usable one there decides, if it covers the whole segment; else the slow way. */
static u32 segment_map(const struct gc_cpu *c, u32 s, u32 base, u32 on) {
    u32 pr = c->msr & GC_MSR_PR;
    if (!(c->msr & on)) return MAP_READ | MAP_WRITE;
    for (u32 n = 0; n < 4u; ++n) {
        u32 upper = c->spr[base + 2u * n], lower = c->spr[base + 2u * n + 1u], pp = lower & 3u;
        if (!(pr ? (upper & 1u) : (upper & 2u)) || (upper >> 28) != s) continue;
        if (((upper >> 2) & 0x7FFu) != 0x7FFu) return 0;
        return ((lower & 0xF0000000u) - (s << 28)) | (pp == 2u ? MAP_READ | MAP_WRITE : pp ? MAP_READ : 0u);
    }
    return 0;
}

static void maps_rebuild(struct gc_cpu *c) {
    for (u32 s = 0; s < 16u; ++s) {
        c->map_d[s] = segment_map(c, s, GC_SPR_DBAT0U, GC_MSR_DR);
        c->map_i[s] = segment_map(c, s, GC_SPR_IBAT0U, GC_MSR_IR);
    }
}

/* MSR written: the maps follow IR, DR and PR; the page table's answers follow PR. */
static void set_msr(struct gc_cpu *c, u32 msr) {
    u32 changed = c->msr ^ msr;
    c->msr = msr;
    if (changed & GC_MSR_PR) tlb_flush(c);
    if (changed & (GC_MSR_IR | GC_MSR_DR | GC_MSR_PR)) maps_rebuild(c);
}

void gc_cpu_changed(struct gc *g) {
    tlb_flush(&g->cpu);
    maps_rebuild(&g->cpu);
}

/* The page table's entry for `ea` (segment registers, SDR1, the primary then the secondary hash): 1, its second
 * word and the entry's physical address (inside MEM1); else 0. A direct-store segment is not found. */
static u32 pte_find(struct gc *g, u32 ea, u32 *word1, u32 *at) {
    struct gc_cpu *c = &g->cpu;
    u32 sr = c->sr[ea >> 28], vsid = sr & 0xFFFFFFu, page = (ea >> 12) & 0xFFFFu, api = page >> 10;
    u32 hash = (vsid & 0x7FFFFu) ^ page, sdr1 = c->spr[GC_SPR_SDR1];
    c->own[1]++;
    if (sr & SR_T) return 0;
    for (u32 h = 0; h < 2u; ++h) {
        u32 hh = h ? ~hash : hash, want = 0x80000000u | (vsid << 7) | (h << 6) | api;
        u32 pteg = (sdr1 & 0xFFFF0000u) | ((((hh >> 10) & 0x1FFu) & (sdr1 & 0x1FFu)) << 16) | ((hh & 0x3FFu) << 6);
        for (u32 k = 0; k < 8u; ++k) {
            const u8 *p = gc_mem1(g, pteg + 8u * k, 8u);
            if (!p || gc_be32(p) != want) continue;
            *word1 = gc_be32(p + 4);
            *at = pteg + 8u * k;
            return 1;
        }
    }
    return 0;
}

/* What the protection key and PP allow: bit 0 read, bit 1 write. */
static inline u32 page_rights(const struct gc_cpu *c, u32 sr, u32 pp) {
    u32 key = (c->msr & GC_MSR_PR) ? (sr & SR_KP) : (sr & SR_KS);
    if (!key) return pp == 3u ? 1u : 3u;
    return pp == 0u ? 0u : pp == 2u ? 3u : 1u;
}

/* The page table for an access (fetch: `store` 0): 0 and *physical, R (and C for a store) set in the entry,
 * the answer kept in tlb[]; or 1 (not found) or 2 (protection). */
static u32 page_translate(struct gc *g, u32 ea, u32 store, u32 *physical) {
    struct gc_cpu *c = &g->cpu;
    u32 i = ((ea >> 12) & (TLB_PAGES - 1u)) * 2u, tag = c->tlb[i], w1, at, rights, now;
    if ((tag & TLB_VALID) && !((tag ^ ea) & 0xFFFFF000u) && (!store || (tag & TLB_WRITE))) {
        *physical = c->tlb[i + 1u] | (ea & 0xFFFu);
        return 0;
    }
    if (!pte_find(g, ea, &w1, &at)) return 1;
    rights = page_rights(c, c->sr[ea >> 28], w1 & 3u);
    if (!(rights & 1u) || (store && !(rights & 2u))) return 2;
    now = w1 | PTE_R | (store ? PTE_C : 0u);
    if (now != w1) gc_put_be32(g->mem1 + at + 4u, now);
    c->tlb[i] = (ea & 0xFFFFF000u) | TLB_VALID | (((rights & 2u) && (now & PTE_C)) ? TLB_WRITE : 0u);
    c->tlb[i + 1u] = now & 0xFFFFF000u;
    *physical = (now & 0xFFFFF000u) | (ea & 0xFFFu);
    return 0;
}

/* A DSI's registers: DAR the address, DSISR why. */
static u32 dsi(struct gc_cpu *c, u32 ea, u32 why) {
    c->spr[GC_SPR_DAR] = ea;
    c->spr[GC_SPR_DSISR] = why;
    return GC_EXC_DSI;
}

/* A data address translated for an access (`store` 1 for stores and dcbz): 0 and *physical, or the DSI's code. */
static u32 data_translate(struct gc *g, u32 ea, u32 store, u32 *physical) {
    struct gc_cpu *c = &g->cpu;
    u32 pp, st = store ? GC_DSISR_STORE : 0u, why;
    if (!(c->msr & GC_MSR_DR)) {
        *physical = ea;
        return 0;
    }
    if (bat_find(c, ea, GC_SPR_DBAT0U, physical, &pp)) {
        if (!pp || (store && pp != 2u)) return dsi(c, ea, GC_DSISR_PROTECTION | st);
        return 0;
    }
    why = page_translate(g, ea, store, physical);
    if (!why) return 0;
    return dsi(c, ea, (why == 1u ? GC_DSISR_NOT_FOUND : GC_DSISR_PROTECTION) | st);
}

u32 gc_cpu_translate(struct gc *g, u32 address, u32 data, u32 *physical) {
    struct gc_cpu *c = &g->cpu;
    u32 pp, w1, at;
    if (!(c->msr & (data ? GC_MSR_DR : GC_MSR_IR))) {
        *physical = address;
        return 1;
    }
    if (bat_find(c, address, data ? GC_SPR_DBAT0U : GC_SPR_IBAT0U, physical, &pp)) return 1;
    if (!data && (c->sr[address >> 28] & SR_N)) return 0;
    if (!pte_find(g, address, &w1, &at)) return 0;
    *physical = (w1 & 0xFFFFF000u) | (address & 0xFFFu);
    return 1;
}

/* ================================================================ the memories and the bus */
/* `size` bytes (1, 2, 4 or 8) at the physical address p, as one number (the first byte highest): MEM1 and the locked
 * cache here, the bus for anything else, by its own sizes when aligned (8 bytes: aligned on 4), else byte by byte
 * (also astride the end of a memory). */
static u64 phys_load(struct gc *g, u32 p, u32 size) {
    u64 v = 0;
    if (p < GC_MEM1_BYTES && size <= GC_MEM1_BYTES - p) {
        for (u32 i = 0; i < size; ++i) v = (v << 8) | g->mem1[p + i];
        return v;
    }
    if (p - GC_LC_BASE < GC_LC_BYTES && size <= GC_LC_BYTES - (p - GC_LC_BASE)) {
        for (u32 i = 0; i < size; ++i) v = (v << 8) | g->lc[p - GC_LC_BASE + i];
        return v;
    }
    if (!(p & (size == 8u ? 3u : size - 1u))) {
        switch (size) {
        case 1: return gc_read8(g, p) & 0xFFu;
        case 2: return gc_read16(g, p) & 0xFFFFu;
        case 4: return gc_read32(g, p);
        default: return gc_read64(g, p);
        }
    }
    for (u32 i = 0; i < size; ++i) v = (v << 8) | phys_load(g, p + i, 1u);
    return v;
}

static void phys_store(struct gc *g, u32 p, u32 size, u64 v) {
    if (p < GC_MEM1_BYTES && size <= GC_MEM1_BYTES - p) {
        for (u32 i = 0; i < size; ++i) g->mem1[p + i] = (u8)(v >> (8u * (size - 1u - i)));
        return;
    }
    if (p - GC_LC_BASE < GC_LC_BYTES && size <= GC_LC_BYTES - (p - GC_LC_BASE)) {
        for (u32 i = 0; i < size; ++i) g->lc[p - GC_LC_BASE + i] = (u8)(v >> (8u * (size - 1u - i)));
        return;
    }
    if (!(p & (size == 8u ? 3u : size - 1u))) {
        switch (size) {
        case 1: gc_write8(g, p, (u32)v & 0xFFu); return;
        case 2: gc_write16(g, p, (u32)v & 0xFFFFu); return;
        case 4: gc_write32(g, p, (u32)v); return;
        default: gc_write64(g, p, v); return;
        }
    }
    for (u32 i = 0; i < size; ++i) phys_store(g, p + i, 1u, (v >> (8u * (size - 1u - i))) & 0xFFu);
}

/* A data access the fast way could not do: `size` bytes (1, 2, 4 or 8) at the effective address ea. Loads give
 * *value, stores take it. 0, or the DSI's code (nothing written then). */
static u32 data_slow(struct gc *g, u32 ea, u32 size, u32 store, u64 *value) {
    struct gc_cpu *c = &g->cpu;
    u32 last = ea + size - 1u, m = c->map_d[ea >> 28], p0, p1, exc;
    u64 v = 0;
    c->own[2]++;
    if ((m & (store ? MAP_WRITE : MAP_READ)) && !((ea ^ last) & 0xF0000000u)) {
        p0 = ea + (m & 0xF0000000u);                    /* one map for it all: the memories' edges stay */
        if (store) phys_store(g, p0, size, *value);
        else *value = phys_load(g, p0, size);
        return 0;
    }
    exc = data_translate(g, ea, store, &p0);
    if (exc) return exc;
    if (!((ea ^ last) & 0xFFFFF000u)) {
        if (store) phys_store(g, p0, size, *value);
        else *value = phys_load(g, p0, size);
        return 0;
    }
    exc = data_translate(g, last & 0xFFFFF000u, store, &p1);     /* astride two pages: both translated first */
    if (exc) return exc;
    for (u32 i = 0; i < size; ++i) {
        u32 a = ea + i, p = (((a ^ ea) & 0xFFFFF000u) ? p1 : p0) & 0xFFFFF000u;
        p |= a & 0xFFFu;
        if (store) phys_store(g, p, 1u, (*value >> (8u * (size - 1u - i))) & 0xFFu);
        else v = (v << 8) | phys_load(g, p, 1u);
    }
    if (!store) *value = v;
    return 0;
}

/* dcbz and dcbz_l the slow way: the 32 bytes at ea (aligned) set to 0, translated as a store. */
static u32 zero_slow(struct gc *g, u32 ea) {
    u32 p, exc = data_translate(g, ea, 1u, &p);
    u8 *m;
    if (exc) return exc;
    m = gc_mem1(g, p, 32u);
    if (!m && p - GC_LC_BASE < GC_LC_BYTES && 32u <= GC_LC_BYTES - (p - GC_LC_BASE)) m = g->lc + (p - GC_LC_BASE);
    if (m) {
        __builtin_memset(m, 0, 32);
        return 0;
    }
    for (u32 i = 0; i < 32u; i += 4u) gc_write32(g, p + i, 0);
    return 0;
}

/* The instruction at pc (a multiple of 4) the slow way: 0 and *ins, or the ISI's code. When it lies in MEM1, *page
 * and *delta remember its 4 KiB page for the next fetches. */
static u32 fetch_slow(struct gc *g, u32 pc, u32 *ins, u32 *page, u32 *delta) {
    struct gc_cpu *c = &g->cpu;
    u32 m = c->map_i[pc >> 28], p, pp, why;
    if (m & MAP_READ) p = pc + (m & 0xF0000000u);
    else if (!(c->msr & GC_MSR_IR)) p = pc;
    else if (bat_find(c, pc, GC_SPR_IBAT0U, &p, &pp)) {
        if (!pp) return GC_EXC_ISI | GC_SRR1_PROTECTION;
    } else {
        if (c->sr[pc >> 28] & SR_N) return GC_EXC_ISI | GC_SRR1_NO_EXECUTE;
        why = page_translate(g, pc, 0u, &p);
        if (why) return GC_EXC_ISI | (why == 1u ? GC_SRR1_NOT_FOUND : GC_SRR1_PROTECTION);
    }
    if (p < GC_MEM1_BYTES) {
        *page = pc & 0xFFFFF000u;
        *delta = (p & 0xFFFFF000u) - *page;
        *ins = gc_be32(g->mem1 + p);
        return 0;
    }
    *ins = (u32)phys_load(g, p, 4u);
    return 0;
}

/* The locked cache's DMA (DMAL written with T): at once, both ways, 32-byte lines; the cache's offset wraps inside
 * its 16 KiB; lines whose memory side is not wholly in MEM1 are not copied. */
static void lc_dma(struct gc *g, u32 dmal) {
    struct gc_cpu *c = &g->cpu;
    u32 dmau = c->spr[GC_SPR_DMAU], mem = gc_phys(dmau & 0xFFFFFFE0u), lc = (dmal & 0xFFFFFFE0u) & (GC_LC_BYTES - 1u);
    u32 lines = ((dmau & 0x1Fu) << 2) | ((dmal >> 2) & 3u);
    if (!lines) lines = 128u;
    c->own[3]++;
    c->own[4] += lines;
    for (u32 i = 0; i < lines; ++i, mem += 32u, lc = (lc + 32u) & (GC_LC_BYTES - 1u)) {
        u8 *m = gc_mem1(g, mem, 32u);
        if (!m) continue;
        if (dmal & 0x10u) __builtin_memcpy(g->lc + lc, m, 32);
        else __builtin_memcpy(m, g->lc + lc, 32);
    }
}

/* ================================================================ exceptions */
void gc_cpu_exception(struct gc *g, u32 code) {
    struct gc_cpu *c = &g->cpu;
    u32 vector = code & GC_EXC_VECTOR, old = c->msr;
    c->spr[GC_SPR_SRR0] = c->pc;
    c->spr[GC_SPR_SRR1] = (old & GC_MSR_SAVED) | (code & ~GC_EXC_VECTOR);
    set_msr(c, old & (GC_MSR_ME | GC_MSR_IP | GC_MSR_ILE));
    c->pc = ((old & GC_MSR_IP) ? 0xFFF00000u : 0u) + vector;
    c->reserved = 0;
    c->exceptions++;
    c->last_exception = vector;
    c->last_exception_pc = c->spr[GC_SPR_SRR0];
}

/* The external interrupt, then the decrementer, taken now (before the instruction at c->pc) if MSR[EE] lets them
 * through: 1 if one was. */
static u32 interrupts(struct gc *g) {
    struct gc_cpu *c = &g->cpu;
    if (!(c->msr & GC_MSR_EE)) return 0;
    if (g->irq) {
        gc_cpu_exception(g, GC_EXC_EXTERNAL);
        return 1;
    }
    if (c->dec_pending) {
        c->dec_pending = 0;
        gc_cpu_exception(g, GC_EXC_DECREMENTER);
        return 1;
    }
    return 0;
}

void gc_cpu_reset(struct gc *g) {
    struct gc_cpu *c = &g->cpu;
    u32 hostcalls_on = c->hostcalls_on;
    u8 *bytes = (u8 *)c;
    for (u32 i = 0; i < (u32)sizeof *c; ++i) bytes[i] = 0;
    c->hostcalls_on = hostcalls_on;
    c->msr = GC_MSR_IP;
    c->pc = 0xFFF00100u;
    c->spr[GC_SPR_PVR] = GC_PVR_GEKKO;
    gc_cpu_changed(g);
}

/* ================================================================ floating point */
static inline u64 bits_of(double d) { union gc_double x; x.d = d; return x.u; }
static inline double double_of(u64 u) { union gc_double x; x.u = u; return x.d; }
static inline u32 is_nan(u64 u) { return (u & ~SIGN) > EXPONENT; }
static inline u32 is_snan(u64 u) { return is_nan(u) && !(u & QUIET); }
/* An infinity (x - x is a NaN only for one); never a NaN. */
static inline u32 is_inf(double x) { return x == x && x - x != 0.0; }
/* 2 to the power k (-1022 to 1023), from its bits. */
static inline double pow2(s32 k) { return double_of((u64)(u32)(1023 + k) << 52); }

/* A single (its bits) as the double of the same value, as lfs and the quantized loads do: exact, NaNs kept as they
 * are (a signaling one stays signaling), a denormal single made a normal double. */
static u64 single_to_double(u32 w) {
    u64 sign = (u64)(w & 0x80000000u) << 32;
    u32 e = (w >> 23) & 0xFFu, f = w & 0x7FFFFFu, de = 897u;
    if (e == 0xFFu) return sign | EXPONENT | ((u64)f << 29);
    if (e) return sign | ((u64)(e + 896u) << 52) | ((u64)f << 29);
    if (!f) return sign;
    while (!(f & 0x800000u)) {          /* at most 23 turns */
        f <<= 1;
        --de;
    }
    return sign | ((u64)de << 52) | ((u64)(f & 0x7FFFFFu) << 29);
}

/* A double (its bits) stored as a single, as stfs and the quantized stores do: the architecture's bits, no rounding
 * (WORD[0:1] = FRS[0:1], WORD[2:31] = FRS[5:34]); exponents 874 to 896 give a denormal single (truncated). */
static u32 double_to_single(u64 d) {
    u32 e = (u32)(d >> 52) & 0x7FFu;
    if (e > 896u || e < 874u || !(d & ~SIGN))
        return (u32)((d >> 32) & 0xC0000000u) | (u32)((d >> 29) & 0x3FFFFFFFu);
    return (u32)((d >> 32) & 0x80000000u) | (u32)((((d & 0x000FFFFFFFFFFFFFull) | 0x0010000000000000ull) >> 29) >> (897u - e));
}

/* FPSCR: VX is the OR of its bits; FEX stays 0 (the enables are ignored: never a floating-point program exception). */
static inline u32 fpscr_sum(u32 f) {
    f &= ~(FPSCR_VX | FPSCR_FEX);
    return (f & FPSCR_VX_ALL) ? f | FPSCR_VX : f;
}

/* Exception bits raised by an operation: sticky, FX when one goes from 0 to 1. */
static void fp_flag(struct gc_cpu *c, u32 bits) {
    u32 f = c->fpscr;
    if (bits & ~f & FPSCR_EXCEPTIONS) f |= FPSCR_FX;
    c->fpscr = fpscr_sum(f | bits);
}

/* An operation whose result was a NaN, with its operands frA, frB, frC (`used`: 1, 2, 4 for each): the first NaN
 * among them in that order, made quiet (VXSNAN if one is signaling); else the default NaN and `invalid`. */
static double f_nan(struct gc_cpu *c, double a, double b, double cc, u32 used, u32 invalid) {
    u64 x[3], r = 0;
    u32 snan = 0;
    x[0] = bits_of(a);
    x[1] = bits_of(b);
    x[2] = bits_of(cc);
    for (u32 i = 0; i < 3u; ++i) {
        if (!(used & (1u << i)) || !is_nan(x[i])) continue;
        if (is_snan(x[i])) snan = 1;
        if (!r) r = x[i] | QUIET;
    }
    if (snan) fp_flag(c, FPSCR_VXSNAN);
    if (!r) {
        r = DEFAULT_NAN;
        if (invalid) fp_flag(c, invalid);
    }
    return double_of(r);
}

/* Rounded to single precision (to nearest); a NaN keeps its sign and the top of its fraction. */
static inline double round_single(double x) {
    if (x != x) return double_of(bits_of(x) & 0xFFFFFFFFE0000000ull);
    return (double)(float)x;
}

/* FPSCR[NI]: a value (its bits) below `normal` (NORMAL_DOUBLE or NORMAL_SINGLE) in magnitude is a zero of its sign;
 * a zero stays itself, an infinity or a NaN is never below. */
static inline u64 ni_bits(u64 u, u64 normal) { return (u & ~SIGN) < normal ? (u & SIGN) : u; }
static inline double ni_value(u64 u, u64 normal) { return double_of(ni_bits(u, normal)); }

/* A single-precision result (the double the host computed, before its rounding to single): with FPSCR[NI] (`ni`),
 * below the smallest normal single it is a zero of its sign (750CL table 2-25: the test comes before the rounding);
 * then rounded to single. */
static inline double single_result(u32 ni, double r) {
    if (ni) r = ni_value(bits_of(r), NORMAL_SINGLE);
    return round_single(r);
}

static inline double f_add(struct gc_cpu *c, double a, double b) {
    double r = a + b;
    if (r != r) r = f_nan(c, a, b, 0.0, 3u, FPSCR_VXISI);
    return r;
}

static inline double f_sub(struct gc_cpu *c, double a, double b) {
    double r = a - b;
    if (r != r) r = f_nan(c, a, b, 0.0, 3u, FPSCR_VXISI);
    return r;
}

static inline double f_mul(struct gc_cpu *c, double a, double cc) {
    double r = a * cc;
    if (r != r) r = f_nan(c, a, 0.0, cc, 5u, FPSCR_VXIMZ);
    return r;
}

/* Division: x / 0 is made here (never on the host): an infinity, ZX for a finite x. */
static double f_div(struct gc_cpu *c, double a, double b) {
    double r;
    if (b == 0.0) {
        if (a != a) return f_nan(c, a, b, 0.0, 3u, 0u);
        if (a == 0.0) return f_nan(c, a, b, 0.0, 3u, FPSCR_VXZDZ);
        if (!is_inf(a)) fp_flag(c, FPSCR_ZX);
        return double_of(((bits_of(a) ^ bits_of(b)) & SIGN) | EXPONENT);
    }
    r = a / b;
    if (r != r) r = f_nan(c, a, b, 0.0, 3u, FPSCR_VXIDI);
    return r;
}

/* 0 x infinity in a fused operation (else its invalid result is infinity - infinity). */
static inline u32 f_imz(double a, double cc) { return (a == 0.0 && is_inf(cc)) || (is_inf(a) && cc == 0.0); }

/* The fused ones: each one C expression, fused by the compiler on both hosts. */
static inline double f_madd(struct gc_cpu *c, double a, double cc, double b) {
    double r = a * cc + b;
    if (r != r) r = f_nan(c, a, b, cc, 7u, f_imz(a, cc) ? FPSCR_VXIMZ : FPSCR_VXISI);
    return r;
}

static inline double f_msub(struct gc_cpu *c, double a, double cc, double b) {
    double r = a * cc - b;
    if (r != r) r = f_nan(c, a, b, cc, 7u, f_imz(a, cc) ? FPSCR_VXIMZ : FPSCR_VXISI);
    return r;
}

static inline double f_nmadd(struct gc_cpu *c, double a, double cc, double b) {
    double r = a * cc + b;
    if (r != r) return f_nan(c, a, b, cc, 7u, f_imz(a, cc) ? FPSCR_VXIMZ : FPSCR_VXISI);
    return -r;
}

static inline double f_nmsub(struct gc_cpu *c, double a, double cc, double b) {
    double r = a * cc - b;
    if (r != r) return f_nan(c, a, b, cc, 7u, f_imz(a, cc) ? FPSCR_VXIMZ : FPSCR_VXISI);
    return -r;
}

/* Whether a finite double (its bits) lies exactly halfway between two neighbouring singles (normal or denormal, or
 * the largest single and 2^128): the bits of its significand below a single's last one are a 1 then 0s. Below a
 * single's last bit there are 29 bits for a normal single (exponent 897 to 1150), 30 to 52 for a denormal one (874 to
 * 896), 53 at exponent 873 (2^-150: halfway between 0 and the smallest single); a tie always has its low 28 bits 0. */
static inline u32 single_tie(u64 u) {
    u32 e = (u32)(u >> 52) & 0x7FFu, k;
    u64 m;
    if ((u & 0x0FFFFFFFull) || e < 873u || e > 1150u) return 0;
    k = e >= 897u ? 29u : 926u - e;
    m = (u & 0x000FFFFFFFFFFFFFull) | 0x0010000000000000ull;
    return (m & ((1ull << k) - 1u)) == (1ull << (k - 1u));
}

/* The sign of a x cc + b - r, exactly (-1, 0 or 1), r being a x cc + b rounded to double by the host's fused operation
 * (finite): Boldo and Muller's ErrFma, every operation alone in its statement (never fused) but the product's
 * error, one C expression that the compiler fuses as it does f_madd's (the kit's flags make __builtin_fma a call to
 * a C library's fma); for two singles, the operands these instructions are for, the product is exact in double and
 * that error 0 anyway. Exact while a x cc is not tiny; when it is (below 2^-960), r can only be b (no double lies
 * within it of b), and the remainder is the product, of the operands' signs. */
static s32 fma_remainder(double a, double cc, double b, double r) {
    double u1 = a * cc, u2, alpha, b_kept, u2_kept, b_lost, u2_lost, z, beta, alpha_kept, u1_kept, u1_lost;
    double alpha_lost, beta_low, gamma_high, gamma, rest;
    if ((bits_of(u1) & ~SIGN) < 0x03F0000000000000ull) {         /* |a x cc| below 2^-960, or 0 */
        if (a == 0.0 || cc == 0.0) return 0;
        return ((bits_of(a) ^ bits_of(cc)) & SIGN) ? -1 : 1;
    }
    u2 = a * cc - u1;                                           /* fused: a x cc = u1 + u2 exactly */
    alpha = b + u2;                                             /* b + u2 = alpha + z exactly (TwoSum) */
    b_kept = alpha - u2;
    u2_kept = alpha - b_kept;
    b_lost = b - b_kept;
    u2_lost = u2 - u2_kept;
    z = b_lost + u2_lost;
    beta = u1 + alpha;                                          /* u1 + alpha = beta + beta_low exactly (TwoSum) */
    u1_kept = beta - alpha;
    alpha_kept = beta - u1_kept;
    u1_lost = u1 - u1_kept;
    alpha_lost = alpha - alpha_kept;
    beta_low = u1_lost + alpha_lost;
    gamma_high = beta - r;
    gamma = gamma_high + beta_low;
    rest = gamma + z;                                           /* the remainder rounded: of its sign, 0 only when 0 */
    return rest > 0.0 ? 1 : rest < 0.0 ? -1 : 0;
}

/* The single-precision fused operations (fmadds and its kin, ps_madd and its kin): a x cc + b (`sub`: - b) rounded
 * once, to single, as the 750CL manual describes them, then negated for the negative forms (`neg`; never a NaN). The
 * host's fused operation rounds to double first: that second rounding can only differ from a single one when the
 * double lies exactly halfway between two singles while the exact value does not; there the exact remainder moves the
 * double one step toward the exact value, and the rounding to single goes its way. The fast way stays in the
 * floating-point registers (the console's processor waits long when it reads as an integer what it has just stored
 * as a double): the double moved by 2^-40 of itself up and down rounds to one single both ways unless a midpoint lies
 * within that, and then the bits are looked at. With FPSCR[NI] (`ni`), a result below the smallest normal single
 * before its rounding is a zero of its sign. */
static double fused_single(struct gc_cpu *c, double a, double cc, double b, u32 sub, u32 neg, u32 ni) {
    double r = sub ? f_msub(c, a, cc, b) : f_madd(c, a, cc, b), up, down, s;
    if (r != r) return round_single(r);
    if (ni && r > -0x1p-126 && r < 0x1p-126) r = r * 0.0;
    up = r * (1.0 + 0x1p-40);
    down = r * (1.0 - 0x1p-40);
    s = (double)(float)up;
    if (s != (double)(float)down) {
        u64 u = bits_of(r);
        if (single_tie(u)) {
            s32 side = fma_remainder(a, cc, sub ? -b : b, r);
            if (side) u = (side > 0) == !(u & SIGN) ? u + 1u : u - 1u;
        }
        s = round_single(double_of(u));
    }
    return neg ? -s : s;
}

/* fres and ps_res before their rounding: 1 / x; +-0 gives +-infinity and ZX. */
static double f_res(struct gc_cpu *c, double b) {
    if (b != b) return f_nan(c, 0.0, b, 0.0, 2u, 0u);
    if (b == 0.0) {
        fp_flag(c, FPSCR_ZX);
        return double_of((bits_of(b) & SIGN) | EXPONENT);
    }
    return 1.0 / b;
}

/* 1 / sqrt(x) for a finite x > 0, by Newton's iterations (no libm): a first guess from the exponent, then six turns
 * of y = y (1.5 - 0.5 x y y), each operation alone (never fused). */
static double rsqrt(double x) {
    double scale = 1.0, y;
    s32 e, k;
    if (!(bits_of(x) >> 52)) {          /* a denormal: x 2^54, the result x 2^27 */
        x = x * 18014398509481984.0;
        scale = 134217728.0;
    }
    e = (s32)(bits_of(x) >> 52) - 1023; /* x = m 2^e, m in [1, 2) */
    k = (e - (e & 1)) / 2;
    y = pow2(-k);
    y = y * ((e & 1) ? 0.6 : 0.85);     /* within 20 % of 1 / sqrt(x) */
    for (u32 i = 0; i < 6u; ++i) {
        double xy = x * y;
        double h = xy * y;
        double half = 0.5 * h;
        double s = 1.5 - half;
        y = y * s;
    }
    return y * scale;
}

/* frsqrte and ps_rsqrte before rounding: x < 0 gives the default NaN and VXSQRT, +-0 +-infinity and ZX, +infinity +0. */
static double f_rsqrte(struct gc_cpu *c, double b) {
    if (b != b) return f_nan(c, 0.0, b, 0.0, 2u, 0u);
    if (b == 0.0) {
        fp_flag(c, FPSCR_ZX);
        return double_of((bits_of(b) & SIGN) | EXPONENT);
    }
    if (b < 0.0) {
        fp_flag(c, FPSCR_VXSQRT);
        return double_of(DEFAULT_NAN);
    }
    if (is_inf(b)) return 0.0;
    return rsqrt(b);
}

/* fctiw (mode = FPSCR[RN]: 0 nearest even, 1 toward 0, 2 toward +infinity, 3 toward -infinity) and fctiwz (1): a
 * signed 32-bit integer, saturated (VXCVI); a NaN gives 0x80000000 (VXCVI, and VXSNAN for a signaling one). */
static u32 f_ctiw(struct gc_cpu *c, double x, u32 mode) {
    s32 t;
    s64 r;
    double f;
    if (x != x) {
        fp_flag(c, FPSCR_VXCVI | (is_snan(bits_of(x)) ? FPSCR_VXSNAN : 0u));
        return 0x80000000u;
    }
    if (x >= 2147483648.0) {
        fp_flag(c, FPSCR_VXCVI);
        return 0x7FFFFFFFu;
    }
    if (x <= -2147483649.0) {
        fp_flag(c, FPSCR_VXCVI);
        return 0x80000000u;
    }
    t = (s32)x;                         /* truncated: in range here */
    f = x - (double)t;                  /* the fraction left, exact */
    r = t;
    switch (mode & 3u) {
    case 0:
        if (f > 0.5 || (f == 0.5 && (t & 1))) r += 1;
        else if (f < -0.5 || (f == -0.5 && (t & 1))) r -= 1;
        break;
    case 1: break;
    case 2: if (f > 0.0) r += 1; break;
    default: if (f < 0.0) r -= 1; break;
    }
    if (r > 2147483647LL) {
        fp_flag(c, FPSCR_VXCVI);
        return 0x7FFFFFFFu;
    }
    if (r < -2147483648LL) {
        fp_flag(c, FPSCR_VXCVI);
        return 0x80000000u;
    }
    return (u32)(s32)r;
}

/* fcmpu, fcmpo, ps_cmp*: 8 less, 4 greater, 2 equal, 1 unordered, also into FPSCR's FPCC; VXSNAN for a signaling
 * NaN, VXVC for any NaN in the ordered forms. */
static u32 f_compare(struct gc_cpu *c, double a, double b, u32 ordered) {
    u32 f;
    if (a != a || b != b) {
        u32 bits = ordered ? FPSCR_VXVC : 0u;
        if (is_snan(bits_of(a)) || is_snan(bits_of(b))) bits |= FPSCR_VXSNAN;
        if (bits) fp_flag(c, bits);
        f = 1u;
    } else {
        f = a < b ? 8u : a > b ? 4u : 2u;
    }
    c->fpscr = (c->fpscr & ~FPSCR_FPCC) | (f << 12);
    return f;
}

/* mtfsf, mtfsfi: FPSCR's fields in `mask` from v. FX changes only when field 0 is written, and then it is the
 * value's, never set by an exception bit going from 0 to 1 (750CL manual: "FPSCR[FX] is altered only if FM[0] = 1",
 * "only if crfD = 0"). FEX and VX are never written: they follow. */
static void fpscr_write(struct gc_cpu *c, u32 mask, u32 v) { c->fpscr = fpscr_sum((c->fpscr & ~mask) | (v & mask)); }

static inline void cr1_from_fpscr(struct gc_cpu *c) {
    c->cr = (c->cr & ~0x0F000000u) | ((c->fpscr >> 4) & 0x0F000000u);
}

/* The opcode-63 instructions in their extended (X-form) field. */
static u32 legal_63x(u32 xo) {
    switch (xo) {
    case 0: case 12: case 14: case 15: case 32: case 38: case 40: case 64: case 70: case 72: case 134: case 136:
    case 264: case 583: case 711:
        return 1;
    default:
        return 0;
    }
}
#define LEGAL_63A 0xF6B40000u           /* fdiv 18 fsub 20 fadd 21 fsel 23 fmul 25 frsqrte 26 fmsub 28 to fnmadd 31 */
#define LEGAL_59 0xF3340000u            /* fdivs 18 fsubs 20 fadds 21 fres 24 fmuls 25 fmsubs 28 to fnmadds 31 */
#define LEGAL_4A 0xF7B4FC00u            /* ps_sum0 10 to ps_madds1 15, ps_div 18, ps_sub 20, ps_add 21, ps_sel 23,
                                         * ps_res 24, ps_mul 25, ps_rsqrte 26, ps_msub 28 to ps_nmadd 31 */

/* Opcode 63: the double-precision instructions (they write ps0 only, but frsp) and the FPSCR's. 0, or an
 * exception to take. With FPSCR[NI], the arithmetic's, the comparisons' and fsel's operands below the smallest normal
 * double are zeros of their signs, and so are such results (the moves, fmr and its kin, copy bits as they are). The
 * fast way reads the registers as doubles; the bits are looked at only in non-IEEE mode. Never written inside
 * gc_cpu_run (noinline): the run's loop keeps its registers better. Measured on the PC bench (essai_vitesse.py,
 * millions of instructions a second, written inside / apart): integer loop 319-331 / 355-405, the C program
 * 282-288 / 313-360, floating point and pairs 170-174 / 163-170. */
static __attribute__((noinline)) u32 fp63(struct gc_cpu *c, u32 ins) {
    u32 d = (ins >> 21) & 31u, a = (ins >> 16) & 31u, b = (ins >> 11) & 31u, cc = (ins >> 6) & 31u;
    u32 ni = c->fpscr & FPSCR_NI;
    union gc_double *p0 = c->ps0;
    if ((ins >> 1) & 16u) {             /* A-form */
        u32 xo = (ins >> 1) & 31u;
        double fa, fb, fc, r;
        if (!((LEGAL_63A >> xo) & 1u)) return ILLEGAL;
        if (!(c->msr & GC_MSR_FP)) return GC_EXC_FPU;
        fa = p0[a].d;
        fb = p0[b].d;
        fc = p0[cc].d;
        if (ni) {
            fa = ni_value(p0[a].u, NORMAL_DOUBLE);
            fb = ni_value(p0[b].u, NORMAL_DOUBLE);
            fc = ni_value(p0[cc].u, NORMAL_DOUBLE);
        }
        switch (xo) {
        case 18: r = f_div(c, fa, fb); break;
        case 20: r = f_sub(c, fa, fb); break;
        case 21: r = f_add(c, fa, fb); break;
        case 23:                        /* fsel: a NaN gives frB */
            if (ni) p0[d].u = fa >= 0.0 ? ni_bits(p0[cc].u, NORMAL_DOUBLE) : ni_bits(p0[b].u, NORMAL_DOUBLE);
            else p0[d].u = fa >= 0.0 ? p0[cc].u : p0[b].u;
            goto rc;
        case 25: r = f_mul(c, fa, fc); break;
        case 26: r = f_rsqrte(c, fb); break;
        case 28: r = f_msub(c, fa, fc, fb); break;
        case 29: r = f_madd(c, fa, fc, fb); break;
        case 30: r = f_nmsub(c, fa, fc, fb); break;
        default: r = f_nmadd(c, fa, fc, fb); break;
        }
        p0[d].d = r;
        if (ni) p0[d].u = ni_bits(p0[d].u, NORMAL_DOUBLE);
    } else {
        u32 xo = (ins >> 1) & 0x3FFu, f;
        if (!legal_63x(xo)) return ILLEGAL;
        if (!(c->msr & GC_MSR_FP)) return GC_EXC_FPU;
        switch (xo) {
        case 0:                         /* fcmpu */
        case 32:                        /* fcmpo */
            if (ni) f = f_compare(c, ni_value(p0[a].u, NORMAL_DOUBLE), ni_value(p0[b].u, NORMAL_DOUBLE), xo == 32u);
            else f = f_compare(c, p0[a].d, p0[b].d, xo == 32u);
            c->cr = cr_set(c->cr, (ins >> 23) & 7u, f);
            return 0;
        case 12: {                      /* frsp: ps0 and ps1, as the Gekko's single-precision results */
            double x = ni ? ni_value(p0[b].u, NORMAL_DOUBLE) : p0[b].d;
            if (x != x) x = f_nan(c, 0.0, x, 0.0, 2u, 0u);
            x = single_result(ni, x);
            p0[d].d = x;
            c->ps1[d].d = x;
            break;
        }
        case 14:                        /* fctiw */
        case 15:                        /* fctiwz */
            p0[d].u = FROM_FPSCR | f_ctiw(c, ni ? ni_value(p0[b].u, NORMAL_DOUBLE) : p0[b].d,
                                          xo == 15u ? 1u : c->fpscr & 3u);
            break;
        case 38: {                      /* mtfsb1: FEX and VX cannot be set */
            u32 bit = 0x80000000u >> d;
            if (!(bit & (FPSCR_FEX | FPSCR_VX))) {
                if (bit & ~c->fpscr & FPSCR_EXCEPTIONS) c->fpscr |= FPSCR_FX;
                c->fpscr = fpscr_sum(c->fpscr | bit);
            }
            break;
        }
        case 40: p0[d].u = p0[b].u ^ SIGN; break;                     /* fneg */
        case 64: {                      /* mcrfs: a field into CR, its exception bits cleared */
            u32 shift = (7u - ((ins >> 18) & 7u)) * 4u;
            c->cr = cr_set(c->cr, (ins >> 23) & 7u, (c->fpscr >> shift) & 0xFu);
            c->fpscr = fpscr_sum(c->fpscr & ~((0xFu << shift) & FPSCR_STICKY));
            return 0;
        }
        case 70: {                      /* mtfsb0 */
            u32 bit = 0x80000000u >> d;
            if (!(bit & (FPSCR_FEX | FPSCR_VX))) c->fpscr = fpscr_sum(c->fpscr & ~bit);
            break;
        }
        case 72: p0[d].u = p0[b].u; break;                            /* fmr */
        case 134: {                     /* mtfsfi */
            u32 shift = (7u - ((ins >> 23) & 7u)) * 4u;
            fpscr_write(c, 0xFu << shift, ((ins >> 12) & 0xFu) << shift);
            break;
        }
        case 136: p0[d].u = p0[b].u | SIGN; break;                    /* fnabs */
        case 264: p0[d].u = p0[b].u & ~SIGN; break;                   /* fabs */
        case 583: p0[d].u = FROM_FPSCR | c->fpscr; break;             /* mffs */
        default: {                      /* mtfsf */
            u32 fm = (ins >> 17) & 0xFFu, mask = 0;
            for (u32 i = 0; i < 8u; ++i)
                if (fm & (0x80u >> i)) mask |= 0xF0000000u >> (4u * i);
            fpscr_write(c, mask, (u32)p0[b].u);
            break;
        }
        }
    }
rc:
    if (ins & 1u) cr1_from_fpscr(c);
    return 0;
}

/* Opcode 59: the single-precision instructions, rounded to single and written to ps0 and ps1; the fused ones rounded
 * once (fused_single). With FPSCR[NI], operands and results below the smallest normal single are zeros of their
 * signs. */
static u32 fp59(struct gc_cpu *c, u32 ins) {
    u32 d = (ins >> 21) & 31u, a = (ins >> 16) & 31u, b = (ins >> 11) & 31u, cc = (ins >> 6) & 31u;
    u32 xo = (ins >> 1) & 31u, ni = c->fpscr & FPSCR_NI;
    double fa, fb, fc, r;
    if (!((LEGAL_59 >> xo) & 1u)) return ILLEGAL;
    if (!(c->msr & GC_MSR_FP)) return GC_EXC_FPU;
    fa = c->ps0[a].d;
    fb = c->ps0[b].d;
    fc = c->ps0[cc].d;
    if (ni) {
        fa = ni_value(c->ps0[a].u, NORMAL_SINGLE);
        fb = ni_value(c->ps0[b].u, NORMAL_SINGLE);
        fc = ni_value(c->ps0[cc].u, NORMAL_SINGLE);
    }
    switch (xo) {
    case 18: r = f_div(c, fa, fb); break;
    case 20: r = f_sub(c, fa, fb); break;
    case 21: r = f_add(c, fa, fb); break;
    case 24: r = f_res(c, fb); break;
    case 25: r = f_mul(c, fa, fc); break;
    case 28: r = fused_single(c, fa, fc, fb, 1u, 0u, ni); goto rounded;     /* fmsubs */
    case 29: r = fused_single(c, fa, fc, fb, 0u, 0u, ni); goto rounded;     /* fmadds */
    case 30: r = fused_single(c, fa, fc, fb, 1u, 1u, ni); goto rounded;     /* fnmsubs */
    default: r = fused_single(c, fa, fc, fb, 0u, 1u, ni); goto rounded;     /* fnmadds */
    }
    r = single_result(ni, r);
rounded:
    c->ps0[d].d = r;
    c->ps1[d].d = r;
    if (ins & 1u) cr1_from_fpscr(c);
    return 0;
}

/* The paired-single instructions of opcode 4 that do not reach memory (all but psq_lx and its kin, and dcbz_l):
 * each slot computed in double and rounded to single, the fused ones once (fused_single). With FPSCR[NI], the
 * arithmetic's, the comparisons' and ps_sel's operands (the value ps_sum0 and ps_sum1 copy too) below the smallest
 * normal single are zeros of their signs, and so are such results; the moves and merges copy bits as they are.
 * 0, or an exception to take. */
static u32 ps4(struct gc_cpu *c, u32 ins) {
    u32 d = (ins >> 21) & 31u, a = (ins >> 16) & 31u, b = (ins >> 11) & 31u, cc = (ins >> 6) & 31u;
    u32 x5 = (ins >> 1) & 31u, x10 = (ins >> 1) & 0x3FFu, ni = c->fpscr & FPSCR_NI;
    union gc_double *p0 = c->ps0, *p1 = c->ps1;
    double a0, a1, b0, b1, c0, c1, r0, r1;
    u64 w0, w1;
    if (x5 == 0u || x5 == 8u || x5 == 16u) {
        switch (x10) {
        case 0: case 32: case 64: case 96: case 40: case 72: case 136: case 264: case 528: case 560: case 592: case 624:
            break;
        default:
            return ILLEGAL;
        }
        if (!(c->msr & GC_MSR_FP)) return GC_EXC_FPU;
        switch (x10) {
        case 0:                         /* ps_cmpu0 */
        case 32:                        /* ps_cmpo0 */
        case 64:                        /* ps_cmpu1 */
        case 96: {                      /* ps_cmpo1 */
            const union gc_double *half = x10 >= 64u ? p1 : p0;
            u32 ordered = x10 == 32u || x10 == 96u, f;
            if (ni) f = f_compare(c, ni_value(half[a].u, NORMAL_SINGLE), ni_value(half[b].u, NORMAL_SINGLE), ordered);
            else f = f_compare(c, half[a].d, half[b].d, ordered);
            c->cr = cr_set(c->cr, (ins >> 23) & 7u, f);
            return 0;
        }
        case 40: w0 = p0[b].u ^ SIGN; w1 = p1[b].u ^ SIGN; break;     /* ps_neg */
        case 72: w0 = p0[b].u; w1 = p1[b].u; break;                   /* ps_mr */
        case 136: w0 = p0[b].u | SIGN; w1 = p1[b].u | SIGN; break;    /* ps_nabs */
        case 264: w0 = p0[b].u & ~SIGN; w1 = p1[b].u & ~SIGN; break;  /* ps_abs */
        case 528: w0 = p0[a].u; w1 = p0[b].u; break;                  /* ps_merge00 */
        case 560: w0 = p0[a].u; w1 = p1[b].u; break;                  /* ps_merge01 */
        case 592: w0 = p1[a].u; w1 = p0[b].u; break;                  /* ps_merge10 */
        default: w0 = p1[a].u; w1 = p1[b].u; break;                   /* ps_merge11 */
        }
        p0[d].u = w0;
        p1[d].u = w1;
        goto rc;
    }
    if (!((LEGAL_4A >> x5) & 1u)) return ILLEGAL;
    if (!(c->msr & GC_MSR_FP)) return GC_EXC_FPU;
    a0 = p0[a].d;
    a1 = p1[a].d;
    b0 = p0[b].d;
    b1 = p1[b].d;
    c0 = p0[cc].d;
    c1 = p1[cc].d;
    if (ni) {
        a0 = ni_value(p0[a].u, NORMAL_SINGLE);
        a1 = ni_value(p1[a].u, NORMAL_SINGLE);
        b0 = ni_value(p0[b].u, NORMAL_SINGLE);
        b1 = ni_value(p1[b].u, NORMAL_SINGLE);
        c0 = ni_value(p0[cc].u, NORMAL_SINGLE);
        c1 = ni_value(p1[cc].u, NORMAL_SINGLE);
    }
    switch (x5) {
    case 10:                            /* ps_sum0: frC's ps1 copied as it is */
        w1 = ni ? ni_bits(p1[cc].u, NORMAL_SINGLE) : p1[cc].u;
        p0[d].d = single_result(ni, f_add(c, a0, b1));
        p1[d].u = w1;
        goto rc;
    case 11:                            /* ps_sum1 */
        w0 = ni ? ni_bits(p0[cc].u, NORMAL_SINGLE) : p0[cc].u;
        p1[d].d = single_result(ni, f_add(c, a0, b1));
        p0[d].u = w0;
        goto rc;
    case 12: r0 = f_mul(c, a0, c0); r1 = f_mul(c, a1, c0); break;                    /* ps_muls0 */
    case 13: r0 = f_mul(c, a0, c1); r1 = f_mul(c, a1, c1); break;                    /* ps_muls1 */
    case 14:                                                                         /* ps_madds0 */
        r0 = fused_single(c, a0, c0, b0, 0u, 0u, ni);
        r1 = fused_single(c, a1, c0, b1, 0u, 0u, ni);
        goto rounded;
    case 15:                                                                         /* ps_madds1 */
        r0 = fused_single(c, a0, c1, b0, 0u, 0u, ni);
        r1 = fused_single(c, a1, c1, b1, 0u, 0u, ni);
        goto rounded;
    case 18: r0 = f_div(c, a0, b0); r1 = f_div(c, a1, b1); break;                    /* ps_div */
    case 20: r0 = f_sub(c, a0, b0); r1 = f_sub(c, a1, b1); break;                    /* ps_sub */
    case 21: r0 = f_add(c, a0, b0); r1 = f_add(c, a1, b1); break;                    /* ps_add */
    case 23:                            /* ps_sel: a NaN gives frB */
        if (ni) {
            w0 = a0 >= 0.0 ? ni_bits(p0[cc].u, NORMAL_SINGLE) : ni_bits(p0[b].u, NORMAL_SINGLE);
            w1 = a1 >= 0.0 ? ni_bits(p1[cc].u, NORMAL_SINGLE) : ni_bits(p1[b].u, NORMAL_SINGLE);
        } else {
            w0 = a0 >= 0.0 ? p0[cc].u : p0[b].u;
            w1 = a1 >= 0.0 ? p1[cc].u : p1[b].u;
        }
        p0[d].u = w0;
        p1[d].u = w1;
        goto rc;
    case 24: r0 = f_res(c, b0); r1 = f_res(c, b1); break;                            /* ps_res */
    case 25: r0 = f_mul(c, a0, c0); r1 = f_mul(c, a1, c1); break;                    /* ps_mul */
    case 26: r0 = f_rsqrte(c, b0); r1 = f_rsqrte(c, b1); break;                      /* ps_rsqrte */
    case 28:                                                                         /* ps_msub */
        r0 = fused_single(c, a0, c0, b0, 1u, 0u, ni);
        r1 = fused_single(c, a1, c1, b1, 1u, 0u, ni);
        goto rounded;
    case 29:                                                                         /* ps_madd */
        r0 = fused_single(c, a0, c0, b0, 0u, 0u, ni);
        r1 = fused_single(c, a1, c1, b1, 0u, 0u, ni);
        goto rounded;
    case 30:                                                                         /* ps_nmsub */
        r0 = fused_single(c, a0, c0, b0, 1u, 1u, ni);
        r1 = fused_single(c, a1, c1, b1, 1u, 1u, ni);
        goto rounded;
    default:                                                                         /* ps_nmadd */
        r0 = fused_single(c, a0, c0, b0, 0u, 1u, ni);
        r1 = fused_single(c, a1, c1, b1, 0u, 1u, ni);
        goto rounded;
    }
    r0 = single_result(ni, r0);
    r1 = single_result(ni, r1);
rounded:
    p0[d].d = r0;
    p1[d].d = r1;
rc:
    if (ins & 1u) cr1_from_fpscr(c);
    return 0;
}

/* ================================================================ quantized loads and stores */
/* GQR's 6-bit scales, signed. */
static inline s32 scale_of(u32 v) { return (s32)((v & 0x3Fu) ^ 0x20u) - 32; }

/* The bytes of one value of a quantized type: 4 (float, and 1 to 3), 1 (u8, s8), 2 (u16, s16). */
static inline u32 q_size(u32 type) { return type < 4u ? 4u : (type & 1u) ? 2u : 1u; }

/* One value read as `type` (raw: its bytes), as a double's bits: a single converted, or the integer x 2^-scale. */
static u64 q_in(u32 type, u32 scale, u32 raw) {
    double v;
    if (type < 4u) return single_to_double(raw);
    switch (type) {
    case 4: v = (double)(s32)(raw & 0xFFu); break;
    case 5: v = (double)(s32)(raw & 0xFFFFu); break;
    case 6: v = (double)(s32)(s8)(u8)raw; break;
    default: v = (double)(s32)(s16)(u16)raw; break;
    }
    v = v * pow2(-scale_of(scale));
    return bits_of(v);
}

/* One value written as `type`: its bytes (in the low bits): a single's bits, or v x 2^scale truncated toward 0,
 * clamped to the type's range. An infinity or a NaN gives the end of the range on its sign's side, as an overflow
 * would (750CL manual, the quantization of paired-single stores: +Inf and a NaN whose sign bit is 0 give the
 * highest value, -Inf and a NaN whose sign bit is 1 the lowest). */
static u32 q_out(u32 type, u32 scale, u64 bits) {
    double v, low, high;
    s32 n;
    if (type < 4u) return double_to_single(bits);
    switch (type) {
    case 4: low = 0.0; high = 255.0; break;
    case 5: low = 0.0; high = 65535.0; break;
    case 6: low = -128.0; high = 127.0; break;
    default: low = -32768.0; high = 32767.0; break;
    }
    if (is_nan(bits)) {
        n = (bits & SIGN) ? (s32)low : (s32)high;
    } else {
        v = double_of(bits) * pow2(scale_of(scale));
        if (v >= high) n = (s32)high;
        else if (v <= low) n = (s32)low;
        else n = (s32)v;
    }
    return (u32)n & ((type & 1u) ? 0xFFFFu : 0xFFu);
}

/* ================================================================ the integer unit's helpers */
/* Opcode 31's extended codes made dense, for one jump table. */
enum {
    X_ILLEGAL = 0, X_CMP, X_TW, X_SUBFC, X_ADDC, X_MULHWU, X_MFCR, X_LWARX, X_LWZX, X_SLW, X_CNTLZW, X_AND, X_CMPL,
    X_SUBF, X_NOP, X_LWZUX, X_ANDC, X_MULHW, X_MFMSR, X_LBZX, X_NEG, X_LBZUX, X_NOR, X_SUBFE, X_ADDE, X_MTCRF,
    X_MTMSR, X_STWCX, X_STWX, X_STWUX, X_SUBFZE, X_ADDZE, X_MTSR, X_STBX, X_SUBFME, X_ADDME, X_MULLW, X_MTSRIN,
    X_STBUX, X_ADD, X_LHZX, X_EQV, X_TLBIE, X_ECIWX, X_LHZUX, X_XOR, X_MFSPR, X_LHAX, X_MFTB, X_LHAUX, X_STHX, X_ORC,
    X_STHUX, X_OR, X_DIVWU, X_MTSPR, X_DCBI, X_NAND, X_DIVW, X_MCRXR, X_LSWX, X_LWBRX, X_LFSX, X_SRW, X_TLBSYNC,
    X_LFSUX, X_MFSR, X_LSWI, X_LFDX, X_LFDUX, X_MFSRIN, X_STSWX, X_STWBRX, X_STFSX, X_STFSUX, X_STSWI, X_STFDX,
    X_STFDUX, X_LHBRX, X_SRAW, X_SRAWI, X_STHBRX, X_EXTSH, X_EXTSB, X_ICBI, X_STFIWX, X_DCBZ
};
/* The OE forms (xo + 512) of the XO-form arithmetic have their own entries. dcbst, dcbf, dcbt, dcbtst, sync,
 * eieio and ecowx do nothing here (X_NOP). */
static const u8 op31[1024] = {
    [0] = X_CMP, [4] = X_TW, [8] = X_SUBFC, [520] = X_SUBFC, [10] = X_ADDC, [522] = X_ADDC, [11] = X_MULHWU,
    [19] = X_MFCR, [20] = X_LWARX, [23] = X_LWZX, [24] = X_SLW, [26] = X_CNTLZW, [28] = X_AND, [32] = X_CMPL,
    [40] = X_SUBF, [552] = X_SUBF, [54] = X_NOP, [55] = X_LWZUX, [60] = X_ANDC, [75] = X_MULHW, [83] = X_MFMSR,
    [86] = X_NOP, [87] = X_LBZX, [104] = X_NEG, [616] = X_NEG, [119] = X_LBZUX, [124] = X_NOR, [136] = X_SUBFE,
    [648] = X_SUBFE, [138] = X_ADDE, [650] = X_ADDE, [144] = X_MTCRF, [146] = X_MTMSR, [150] = X_STWCX,
    [151] = X_STWX, [183] = X_STWUX, [200] = X_SUBFZE, [712] = X_SUBFZE, [202] = X_ADDZE, [714] = X_ADDZE,
    [210] = X_MTSR, [215] = X_STBX, [232] = X_SUBFME, [744] = X_SUBFME, [234] = X_ADDME, [746] = X_ADDME,
    [235] = X_MULLW, [747] = X_MULLW, [242] = X_MTSRIN, [246] = X_NOP, [247] = X_STBUX, [266] = X_ADD,
    [778] = X_ADD, [278] = X_NOP, [279] = X_LHZX, [284] = X_EQV, [306] = X_TLBIE, [310] = X_ECIWX, [311] = X_LHZUX,
    [316] = X_XOR, [339] = X_MFSPR, [343] = X_LHAX, [371] = X_MFTB, [375] = X_LHAUX, [407] = X_STHX, [412] = X_ORC,
    [438] = X_NOP, [439] = X_STHUX, [444] = X_OR, [459] = X_DIVWU, [971] = X_DIVWU, [467] = X_MTSPR, [470] = X_DCBI,
    [476] = X_NAND, [491] = X_DIVW, [1003] = X_DIVW, [512] = X_MCRXR, [533] = X_LSWX, [534] = X_LWBRX,
    [535] = X_LFSX, [536] = X_SRW, [566] = X_TLBSYNC, [567] = X_LFSUX, [595] = X_MFSR, [597] = X_LSWI,
    [598] = X_NOP, [599] = X_LFDX, [631] = X_LFDUX, [659] = X_MFSRIN, [661] = X_STSWX, [662] = X_STWBRX,
    [663] = X_STFSX, [695] = X_STFSUX, [725] = X_STSWI, [727] = X_STFDX, [759] = X_STFDUX, [790] = X_LHBRX,
    [792] = X_SRAW, [824] = X_SRAWI, [854] = X_NOP, [918] = X_STHBRX, [922] = X_EXTSH, [954] = X_EXTSB,
    [982] = X_ICBI, [983] = X_STFIWX, [1014] = X_DCBZ
};

/* The signed overflow of a + b (+ a carry in): the operands' signs equal, the result's not. */
#define OVF(a, b, s) ((~((a) ^ (b)) & ((a) ^ (s))) >> 31)

/* bc's condition, CTR decremented when BO says so. */
static inline u32 bc_ok(struct gc_cpu *c, u32 bo, u32 bi) {
    u32 ok = 1;
    if (!(bo & 4u)) {
        c->ctr -= 1u;
        ok = (c->ctr == 0u) == ((bo >> 1) & 1u);
    }
    if (!(bo & 16u)) ok &= ((c->cr >> (31u - bi)) & 1u) == ((bo >> 3) & 1u);
    return ok;
}

/* ================================================================ the run */
void gc_cpu_run(struct gc *g, u32 cycles) {
    struct gc_cpu *c = &g->cpu;
    u8 *const mem1 = g->mem1;
    u32 *const r = c->gpr;
    union gc_double *const p0 = c->ps0, *const p1 = c->ps1;
    u32 now, end, limit, pc, start, idle = 0, code_page = NO_PAGE, code_delta = 0, ins, exc = 0;
    if (c->stopped) return;
    now = c->cycles;
    tb_bring(c, now);
    limit = now + cycles;               /* the end asked for; `end` is it or nearer (DEC, a device's gc_soon) */
    end = dec_cap(c, now, limit);
    c->end = end;
    c->pc &= ~3u;
    interrupts(g);
    pc = c->pc;
    start = now;

/* State out before anything that may reach a device; the run's end back in after it. */
#define SLOW(call) do { c->pc = pc; c->cycles = now; exc = (call); end = c->end; if (exc) goto fault; } while (0)
#define RA0 (ra ? r[ra] : 0u)
#define FP_ON() do { if (!(c->msr & GC_MSR_FP)) { exc = GC_EXC_FPU; goto fault; } } while (0)
#define PRIV() do { if (c->msr & GC_MSR_PR) { exc = PRIVILEGED; goto fault; } } while (0)
#define CR0(v) (c->cr = (c->cr & 0x0FFFFFFFu) | ((s32)(v) < 0 ? 0x80000000u : (v) ? 0x40000000u : 0x20000000u) \
                        | ((c->xer >> 3) & 0x10000000u))
#define SET_CA(x) (c->xer = (x) ? (c->xer | XER_CA) : (c->xer & ~XER_CA))
#define SET_OV(x) (c->xer = (x) ? (c->xer | XER_OV | XER_SO) : (c->xer & ~XER_OV))
/* Loads and stores: MEM1 at once when the segment's map lets it, else the slow way (which may fault). */
#define LD(size, ea_, dst, fast) do { u32 a_ = (ea_), m_ = c->map_d[a_ >> 28], p_ = a_ + (m_ & 0xF0000000u); \
        if ((m_ & MAP_READ) && p_ <= GC_MEM1_BYTES - (size)) dst = fast; \
        else { u64 v_; SLOW(data_slow(g, a_, (size), 0u, &v_)); dst = v_; } } while (0)
#define LD8(ea, dst) LD(1u, ea, dst, mem1[p_])
#define LD16(ea, dst) LD(2u, ea, dst, gc_be16(mem1 + p_))
#define LD32(ea, dst) LD(4u, ea, dst, gc_be32(mem1 + p_))
#define LD64(ea, dst) LD(8u, ea, dst, gc_be64(mem1 + p_))
#define ST(size, ea_, val, fast) do { u32 a_ = (ea_), m_ = c->map_d[a_ >> 28], p_ = a_ + (m_ & 0xF0000000u); \
        u64 v_ = (val); \
        if ((m_ & MAP_WRITE) && p_ <= GC_MEM1_BYTES - (size)) fast; \
        else SLOW(data_slow(g, a_, (size), 1u, &v_)); } while (0)
#define ST8(ea, val) ST(1u, ea, val, mem1[p_] = (u8)v_)
#define ST16(ea, val) ST(2u, ea, val, gc_put_be16(mem1 + p_, (u32)v_))
#define ST32(ea, val) ST(4u, ea, val, gc_put_be32(mem1 + p_, (u32)v_))
#define ST64(ea, val) ST(8u, ea, val, gc_put_be64(mem1 + p_, v_))
#define ZERO32(ea_) do { u32 a_ = (ea_), m_ = c->map_d[a_ >> 28], p_ = a_ + (m_ & 0xF0000000u); \
        if ((m_ & MAP_WRITE) && p_ <= GC_MEM1_BYTES - 32u) __builtin_memset(mem1 + p_, 0, 32); \
        else SLOW(zero_slow(g, a_)); } while (0)
/* A branch to itself: the time jumps to the run's end (the devices' next event), counted in `idle`. */
#define IDLE() do { if ((s32)(end - now) > 1) { idle += end - now - 1u; now = end - 1u; } } while (0)
/* After rfi, mtmsr, mtspr DEC: an interrupt let through is taken before the next instruction (at pc). */
#define INTERRUPTS() do { c->pc = pc; c->cycles = now; if (interrupts(g)) { pc = c->pc; code_page = NO_PAGE; } } while (0)
/* Quantized load and store (psq_l, psq_lx...): frD (frS) `fr`, W, GQR number. */
#define PSQ_LOAD(ea_, fr, w_, i_) do { u32 q_ = c->spr[GC_SPR_GQR0 + (i_)], t_ = (q_ >> 16) & 7u, s_ = q_ >> 24; \
        u32 n_ = q_size(t_), x0_, x1_; u64 y_; \
        if (w_) { \
            if (n_ == 4u) LD32(ea_, x0_); else if (n_ == 2u) LD16(ea_, x0_); else LD8(ea_, x0_); \
            p0[fr].u = q_in(t_, s_, x0_); p1[fr].u = 0x3FF0000000000000ull; \
        } else { \
            if (n_ == 4u) { LD64(ea_, y_); x0_ = (u32)(y_ >> 32); x1_ = (u32)y_; } \
            else if (n_ == 2u) { LD32(ea_, x0_); x1_ = x0_ & 0xFFFFu; x0_ >>= 16; } \
            else { LD16(ea_, x0_); x1_ = x0_ & 0xFFu; x0_ >>= 8; } \
            p0[fr].u = q_in(t_, s_, x0_); p1[fr].u = q_in(t_, s_, x1_); \
        } } while (0)
#define PSQ_STORE(ea_, fr, w_, i_) do { u32 q_ = c->spr[GC_SPR_GQR0 + (i_)], t_ = q_ & 7u, s_ = q_ >> 8; \
        u32 n_ = q_size(t_), x0_ = q_out(t_, s_, p0[fr].u), x1_; \
        if (w_) { \
            if (n_ == 4u) ST32(ea_, x0_); else if (n_ == 2u) ST16(ea_, x0_); else ST8(ea_, x0_); \
        } else { \
            x1_ = q_out(t_, s_, p1[fr].u); \
            if (n_ == 4u) ST64(ea_, ((u64)x0_ << 32) | x1_); \
            else if (n_ == 2u) ST32(ea_, (x0_ << 16) | x1_); \
            else ST16(ea_, (x0_ << 8) | x1_); \
        } } while (0)

    while ((s32)(end - now) > 0) {
        u32 rd, ra, rb;
        if ((pc & 0xFFFFF000u) == code_page) {
            ins = gc_be32(mem1 + (pc + code_delta));
        } else {
            c->pc = pc;
            c->cycles = now;
            exc = fetch_slow(g, pc, &ins, &code_page, &code_delta);
            end = c->end;
            if (exc) goto fault;
        }
        rd = (ins >> 21) & 31u;
        ra = (ins >> 16) & 31u;
        rb = (ins >> 11) & 31u;
        switch (ins >> 26) {
        case 1:                         /* a host call (never a Gekko instruction) */
            if (!c->hostcalls_on) {
                exc = ILLEGAL;
                goto fault;
            }
            c->stopped = GC_STOP_HOSTCALL;
            c->hostcall = ins & 0x03FFFFFFu;
            pc += 4u;
            ++now;
            goto out;
        case 3:                         /* twi */
            if (trap_if(rd, r[ra], (u32)(s32)(s16)ins)) {
                exc = GC_EXC_PROGRAM | GC_SRR1_TRAP;
                goto fault;
            }
            break;
        case 4: {                       /* paired singles */
            u32 x6 = (ins >> 1) & 0x3Fu;
            if (x6 == 6u || x6 == 38u) {                /* psq_lx, psq_lux */
                u32 ea = (x6 == 38u ? r[ra] : RA0) + r[rb];
                FP_ON();
                PSQ_LOAD(ea, rd, (ins >> 10) & 1u, (ins >> 7) & 7u);
                if (x6 == 38u) r[ra] = ea;
            } else if (x6 == 7u || x6 == 39u) {         /* psq_stx, psq_stux */
                u32 ea = (x6 == 39u ? r[ra] : RA0) + r[rb];
                FP_ON();
                PSQ_STORE(ea, rd, (ins >> 10) & 1u, (ins >> 7) & 7u);
                if (x6 == 39u) r[ra] = ea;
            } else if (((ins >> 1) & 0x3FFu) == 1014u) { /* dcbz_l: the locked cache when the address is there */
                ZERO32((RA0 + r[rb]) & ~31u);
            } else {
                exc = ps4(c, ins);
                if (exc) goto fault;
            }
            break;
        }
        case 7:                         /* mulli */
            r[rd] = r[ra] * (u32)(s32)(s16)ins;
            break;
        case 8: {                       /* subfic */
            u64 s = (u64)(~r[ra]) + (u32)(s32)(s16)ins + 1u;
            r[rd] = (u32)s;
            SET_CA(s >> 32);
            break;
        }
        case 10: {                      /* cmpli */
            u32 a = r[ra], b = ins & 0xFFFFu;
            c->cr = cr_set(c->cr, rd >> 2, (a < b ? 8u : a > b ? 4u : 2u) | (c->xer >> 31));
            break;
        }
        case 11: {                      /* cmpi */
            s32 a = (s32)r[ra], b = (s16)ins;
            c->cr = cr_set(c->cr, rd >> 2, (a < b ? 8u : a > b ? 4u : 2u) | (c->xer >> 31));
            break;
        }
        case 12:                        /* addic */
        case 13: {                      /* addic. */
            u64 s = (u64)r[ra] + (u32)(s32)(s16)ins;
            r[rd] = (u32)s;
            SET_CA(s >> 32);
            if (ins & 0x04000000u) CR0(r[rd]);
            break;
        }
        case 14: r[rd] = RA0 + (u32)(s32)(s16)ins; break;               /* addi */
        case 15: r[rd] = RA0 + (ins << 16); break;                     /* addis */
        case 16: {                      /* bc */
            u32 target = (u32)(s32)(s16)(ins & 0xFFFCu) + ((ins & 2u) ? 0u : pc);
            if (ins & 1u) c->lr = pc + 4u;
            if (bc_ok(c, rd, ra)) {
                if ((ins & 0xFFFFu) == 0u && (rd & 0x14u) == 0x14u) IDLE();     /* bc always, to itself */
                pc = target;
            } else {
                pc += 4u;
            }
            goto next;
        }
        case 17:                        /* sc */
            if (!(ins & 2u)) {
                exc = ILLEGAL;
                goto fault;
            }
            pc += 4u;
            exc = GC_EXC_SYSCALL;
            goto fault;
        case 18: {                      /* b, ba, bl, bla */
            u32 li = ins & 0x03FFFFFCu;
            if (li & 0x02000000u) li |= 0xFC000000u;
            if (ins & 1u) c->lr = pc + 4u;
            if (ins == 0x48000000u) IDLE();             /* b . */
            pc = li + ((ins & 2u) ? 0u : pc);
            goto next;
        }
        case 19:
            switch ((ins >> 1) & 0x3FFu) {
            case 0:                     /* mcrf */
                c->cr = cr_set(c->cr, rd >> 2, (c->cr >> ((7u - (ra >> 2)) * 4u)) & 0xFu);
                break;
            case 16: {                  /* bclr */
                u32 target = c->lr & ~3u;
                if (ins & 1u) c->lr = pc + 4u;
                pc = bc_ok(c, rd, ra) ? target : pc + 4u;
                goto next;
            }
            case 528: {                 /* bcctr */
                u32 target = c->ctr & ~3u;
                if (ins & 1u) c->lr = pc + 4u;
                pc = bc_ok(c, rd, ra) ? target : pc + 4u;
                goto next;
            }
            case 50:                    /* rfi */
                PRIV();
                set_msr(c, (c->msr & ~GC_MSR_SAVED) | (c->spr[GC_SPR_SRR1] & GC_MSR_SAVED));
                pc = c->spr[GC_SPR_SRR0] & ~3u;
                code_page = NO_PAGE;
                INTERRUPTS();
                goto next;
            case 150: break;            /* isync */
            case 33: case 129: case 193: case 225: case 257: case 289: case 417: case 449: {
                u32 x = (c->cr >> (31u - ra)) & 1u, y = (c->cr >> (31u - rb)) & 1u, v;
                switch ((ins >> 1) & 0x3FFu) {
                case 33: v = ~(x | y); break;           /* crnor */
                case 129: v = x & ~y; break;            /* crandc */
                case 193: v = x ^ y; break;             /* crxor */
                case 225: v = ~(x & y); break;          /* crnand */
                case 257: v = x & y; break;             /* crand */
                case 289: v = ~(x ^ y); break;          /* creqv */
                case 417: v = x | ~y; break;            /* crorc */
                default: v = x | y; break;              /* cror */
                }
                c->cr = (c->cr & ~(0x80000000u >> rd)) | ((v & 1u) << (31u - rd));
                break;
            }
            default:
                exc = ILLEGAL;
                goto fault;
            }
            break;
        case 20: {                      /* rlwimi */
            u32 m = mask_of((ins >> 6) & 31u, (ins >> 1) & 31u);
            r[ra] = (rotl(r[rd], rb) & m) | (r[ra] & ~m);
            if (ins & 1u) CR0(r[ra]);
            break;
        }
        case 21:                        /* rlwinm */
            r[ra] = rotl(r[rd], rb) & mask_of((ins >> 6) & 31u, (ins >> 1) & 31u);
            if (ins & 1u) CR0(r[ra]);
            break;
        case 23:                        /* rlwnm */
            r[ra] = rotl(r[rd], r[rb]) & mask_of((ins >> 6) & 31u, (ins >> 1) & 31u);
            if (ins & 1u) CR0(r[ra]);
            break;
        case 24: r[ra] = r[rd] | (ins & 0xFFFFu); break;               /* ori */
        case 25: r[ra] = r[rd] | (ins << 16); break;                   /* oris */
        case 26: r[ra] = r[rd] ^ (ins & 0xFFFFu); break;               /* xori */
        case 27: r[ra] = r[rd] ^ (ins << 16); break;                   /* xoris */
        case 28: r[ra] = r[rd] & (ins & 0xFFFFu); CR0(r[ra]); break;   /* andi. */
        case 29: r[ra] = r[rd] & (ins << 16); CR0(r[ra]); break;       /* andis. */
        case 31: {
            u32 a = r[ra], b = r[rb], v, oe = ins & 0x400u, rc = ins & 1u;
            switch (op31[(ins >> 1) & 0x3FFu]) {
            case X_CMP:
                c->cr = cr_set(c->cr, rd >> 2, ((s32)a < (s32)b ? 8u : (s32)a > (s32)b ? 4u : 2u) | (c->xer >> 31));
                break;
            case X_CMPL:
                c->cr = cr_set(c->cr, rd >> 2, (a < b ? 8u : a > b ? 4u : 2u) | (c->xer >> 31));
                break;
            case X_TW:
                if (trap_if(rd, a, b)) {
                    exc = GC_EXC_PROGRAM | GC_SRR1_TRAP;
                    goto fault;
                }
                break;
            case X_ADD:
                v = a + b;
                if (oe) SET_OV(OVF(a, b, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_ADDC:
                v = a + b;
                SET_CA(v < a);
                if (oe) SET_OV(OVF(a, b, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_ADDE: {
                u64 s = (u64)a + b + ((c->xer >> 29) & 1u);
                v = (u32)s;
                SET_CA(s >> 32);
                if (oe) SET_OV(OVF(a, b, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_ADDME: {
                u64 s = (u64)a + ((c->xer >> 29) & 1u) + 0xFFFFFFFFu;
                v = (u32)s;
                SET_CA(s >> 32);
                if (oe) SET_OV(OVF(a, 0xFFFFFFFFu, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_ADDZE: {
                u64 s = (u64)a + ((c->xer >> 29) & 1u);
                v = (u32)s;
                SET_CA(s >> 32);
                if (oe) SET_OV(OVF(a, 0u, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_SUBF:
                v = b - a;
                if (oe) SET_OV(OVF(~a, b, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_SUBFC:
                v = b - a;
                SET_CA(b >= a);
                if (oe) SET_OV(OVF(~a, b, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_SUBFE: {
                u64 s = (u64)(~a) + b + ((c->xer >> 29) & 1u);
                v = (u32)s;
                SET_CA(s >> 32);
                if (oe) SET_OV(OVF(~a, b, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_SUBFME: {
                u64 s = (u64)(~a) + ((c->xer >> 29) & 1u) + 0xFFFFFFFFu;
                v = (u32)s;
                SET_CA(s >> 32);
                if (oe) SET_OV(OVF(~a, 0xFFFFFFFFu, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_SUBFZE: {
                u64 s = (u64)(~a) + ((c->xer >> 29) & 1u);
                v = (u32)s;
                SET_CA(s >> 32);
                if (oe) SET_OV(OVF(~a, 0u, v));
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_NEG:
                v = 0u - a;
                if (oe) SET_OV(a == 0x80000000u);
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_MULLW: {
                s64 m = (s64)(s32)a * (s64)(s32)b;
                v = (u32)m;
                if (oe) SET_OV(m != (s64)(s32)v);
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_MULHW:
                if (oe) {               /* no OE form */
                    exc = ILLEGAL;
                    goto fault;
                }
                v = (u32)((u64)((s64)(s32)a * (s64)(s32)b) >> 32);
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_MULHWU:
                if (oe) {
                    exc = ILLEGAL;
                    goto fault;
                }
                v = (u32)(((u64)a * b) >> 32);
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_DIVW: {              /* never a trap: by 0, or 0x80000000 / -1, gives 0 or -1 and OV */
                u32 bad = !b || (a == 0x80000000u && b == 0xFFFFFFFFu);
                v = bad ? ((s32)a < 0 ? 0xFFFFFFFFu : 0u) : (u32)((s32)a / (s32)b);
                if (oe) SET_OV(bad);
                r[rd] = v;
                if (rc) CR0(v);
                break;
            }
            case X_DIVWU:
                v = b ? a / b : 0u;
                if (oe) SET_OV(!b);
                r[rd] = v;
                if (rc) CR0(v);
                break;
            case X_AND: v = r[rd] & b; r[ra] = v; if (rc) CR0(v); break;
            case X_ANDC: v = r[rd] & ~b; r[ra] = v; if (rc) CR0(v); break;
            case X_OR: v = r[rd] | b; r[ra] = v; if (rc) CR0(v); break;
            case X_ORC: v = r[rd] | ~b; r[ra] = v; if (rc) CR0(v); break;
            case X_XOR: v = r[rd] ^ b; r[ra] = v; if (rc) CR0(v); break;
            case X_NAND: v = ~(r[rd] & b); r[ra] = v; if (rc) CR0(v); break;
            case X_NOR: v = ~(r[rd] | b); r[ra] = v; if (rc) CR0(v); break;
            case X_EQV: v = ~(r[rd] ^ b); r[ra] = v; if (rc) CR0(v); break;
            case X_EXTSB: v = (u32)(s32)(s8)(u8)r[rd]; r[ra] = v; if (rc) CR0(v); break;
            case X_EXTSH: v = (u32)(s32)(s16)(u16)r[rd]; r[ra] = v; if (rc) CR0(v); break;
            case X_CNTLZW: v = r[rd] ? (u32)__builtin_clz(r[rd]) : 32u; r[ra] = v; if (rc) CR0(v); break;
            case X_SLW: v = (b & 32u) ? 0u : r[rd] << (b & 31u); r[ra] = v; if (rc) CR0(v); break;
            case X_SRW: v = (b & 32u) ? 0u : r[rd] >> (b & 31u); r[ra] = v; if (rc) CR0(v); break;
            case X_SRAW:
            case X_SRAWI: {
                u32 s = r[rd], n = op31[(ins >> 1) & 0x3FFu] == X_SRAWI ? rb : b & 63u, neg = (s32)s < 0;
                if (n & 32u) {
                    v = neg ? 0xFFFFFFFFu : 0u;
                    SET_CA(neg);
                } else {
                    v = neg ? ~(~s >> n) : s >> n;
                    SET_CA(neg && (s & ((1u << n) - 1u)));
                }
                r[ra] = v;
                if (rc) CR0(v);
                break;
            }
            case X_MFCR: r[rd] = c->cr; break;
            case X_MTCRF: {
                u32 crm = (ins >> 12) & 0xFFu, m = 0;
                for (u32 i = 0; i < 8u; ++i)
                    if (crm & (0x80u >> i)) m |= 0xF0000000u >> (4u * i);
                c->cr = (c->cr & ~m) | (r[rd] & m);
                break;
            }
            case X_MCRXR:
                c->cr = cr_set(c->cr, rd >> 2, c->xer >> 28);
                c->xer &= ~0xF0000000u;
                break;
            case X_MFMSR: PRIV(); r[rd] = c->msr; break;
            case X_MTMSR:
                PRIV();
                set_msr(c, r[rd]);
                pc += 4u;
                code_page = NO_PAGE;
                INTERRUPTS();
                goto next;
            case X_MFSPR: {
                u32 n = sprn(ins);
                if ((c->msr & GC_MSR_PR) && !user_spr(n)) {
                    exc = PRIVILEGED;
                    goto fault;
                }
                switch (n) {
                case GC_SPR_XER: v = c->xer; break;
                case GC_SPR_LR: v = c->lr; break;
                case GC_SPR_CTR: v = c->ctr; break;
                case GC_SPR_DEC: tb_bring(c, now); v = c->spr[GC_SPR_DEC]; break;
                case GC_SPR_TBL_READ: case GC_SPR_TBL: tb_bring(c, now); v = (u32)c->tb; break;
                case GC_SPR_TBU_READ: case GC_SPR_TBU: tb_bring(c, now); v = (u32)(c->tb >> 32); break;
                case GC_SPR_HID0: v = c->spr[n] & ~0x00000C00u; break;             /* ICFI, DCFI read 0 */
                case GC_SPR_HID2: v = c->spr[n] & ~0x0F000000u; break;             /* the DMA queue is empty */
                case GC_SPR_L2CR: v = c->spr[n] & ~GC_L2CR_L2IP; break;
                case GC_SPR_WPAR: v = (c->spr[n] & 0xFFFFFFE0u) | (gc_wgp_pending(g) ? 1u : 0u); break;
                default: v = c->spr[n]; break;
                }
                r[rd] = v;
                break;
            }
            case X_MTSPR: {
                u32 n = sprn(ins);
                v = r[rd];
                if ((c->msr & GC_MSR_PR) && !user_spr(n)) {
                    exc = PRIVILEGED;
                    goto fault;
                }
                switch (n) {
                case GC_SPR_XER: c->xer = v & XER_BITS; break;
                case GC_SPR_LR: c->lr = v; break;
                case GC_SPR_CTR: c->ctr = v; break;
                case GC_SPR_DEC:        /* the time gone first (a 0-to-1 change of the top bit there raises it);
                                         * then the write, which raises it too when it changes the top bit from 0
                                         * to 1 (the architecture's rule for mtspr DEC): taken before the next
                                         * instruction when MSR[EE] allows, else as soon as it does; the run's end
                                         * again from the one asked for (a device's gc_soon would have ended the
                                         * run already) */
                    tb_bring(c, now);
                    if ((s32)c->spr[GC_SPR_DEC] >= 0 && (s32)v < 0) c->dec_pending = 1;
                    c->spr[GC_SPR_DEC] = v;
                    end = dec_cap(c, now, limit);
                    c->end = end;
                    pc += 4u;
                    INTERRUPTS();
                    goto next;
                case GC_SPR_TBL: tb_bring(c, now); c->tb = (c->tb & 0xFFFFFFFF00000000ull) | v; break;
                case GC_SPR_TBU: tb_bring(c, now); c->tb = (c->tb & 0xFFFFFFFFull) | ((u64)v << 32); break;
                case GC_SPR_PVR: break;
                case GC_SPR_SDR1: c->spr[n] = v; tlb_flush(c); code_page = NO_PAGE; break;
                case GC_SPR_WPAR:
                    c->pc = pc;
                    c->cycles = now;
                    gc_wgp_reset(g);
                    end = c->end;
                    c->spr[n] = v & 0xFFFFFFE0u;
                    break;
                case GC_SPR_DMAL:
                    if (v & 2u) lc_dma(g, v);
                    c->spr[n] = v & ~3u;
                    break;
                default:
                    c->spr[n] = v;
                    if (n >= GC_SPR_IBAT0U && n <= GC_SPR_DBAT3L) {
                        maps_rebuild(c);
                        code_page = NO_PAGE;
                    }
                    break;
                }
                break;
            }
            case X_MFTB: {
                u32 n = sprn(ins);
                if (n != GC_SPR_TBL_READ && n != GC_SPR_TBU_READ) {
                    exc = ILLEGAL;
                    goto fault;
                }
                tb_bring(c, now);
                r[rd] = n == GC_SPR_TBL_READ ? (u32)c->tb : (u32)(c->tb >> 32);
                break;
            }
            case X_MFSR: PRIV(); r[rd] = c->sr[ra & 15u]; break;
            case X_MFSRIN: PRIV(); r[rd] = c->sr[b >> 28]; break;
            case X_MTSR: PRIV(); c->sr[ra & 15u] = r[rd]; tlb_flush(c); code_page = NO_PAGE; break;
            case X_MTSRIN: PRIV(); c->sr[b >> 28] = r[rd]; tlb_flush(c); code_page = NO_PAGE; break;
            case X_TLBIE: PRIV(); tlb_flush(c); code_page = NO_PAGE; break;
            case X_TLBSYNC: PRIV(); tlb_flush(c); code_page = NO_PAGE; break;
            case X_DCBI: PRIV(); break;
            case X_ICBI: c->own[0]++; break;
            case X_NOP: break;
            case X_ECIWX: r[rd] = 0; break;
            case X_LWZX: LD32(RA0 + b, r[rd]); break;
            case X_LWZUX: { u32 ea = a + b; LD32(ea, r[rd]); r[ra] = ea; break; }
            case X_LBZX: LD8(RA0 + b, r[rd]); break;
            case X_LBZUX: { u32 ea = a + b; LD8(ea, r[rd]); r[ra] = ea; break; }
            case X_LHZX: LD16(RA0 + b, r[rd]); break;
            case X_LHZUX: { u32 ea = a + b; LD16(ea, r[rd]); r[ra] = ea; break; }
            case X_LHAX: LD16(RA0 + b, v); r[rd] = (u32)(s32)(s16)(u16)v; break;
            case X_LHAUX: { u32 ea = a + b; LD16(ea, v); r[rd] = (u32)(s32)(s16)(u16)v; r[ra] = ea; break; }
            case X_LWBRX: LD32(RA0 + b, v); r[rd] = __builtin_bswap32(v); break;
            case X_LHBRX: LD16(RA0 + b, v); r[rd] = ((v & 0xFFu) << 8) | (v >> 8); break;
            case X_STWX: ST32(RA0 + b, r[rd]); break;
            case X_STWUX: { u32 ea = a + b; ST32(ea, r[rd]); r[ra] = ea; break; }
            case X_STBX: ST8(RA0 + b, r[rd]); break;
            case X_STBUX: { u32 ea = a + b; ST8(ea, r[rd]); r[ra] = ea; break; }
            case X_STHX: ST16(RA0 + b, r[rd]); break;
            case X_STHUX: { u32 ea = a + b; ST16(ea, r[rd]); r[ra] = ea; break; }
            case X_STWBRX: ST32(RA0 + b, __builtin_bswap32(r[rd])); break;
            case X_STHBRX: ST16(RA0 + b, ((r[rd] & 0xFFu) << 8) | ((r[rd] >> 8) & 0xFFu)); break;
            case X_LWARX: {             /* the reservation: the 32-byte granule of the physical address */
                u32 ea = RA0 + b, p;
                SLOW(data_translate(g, ea, 0u, &p));
                LD32(ea, v);
                r[rd] = v;
                c->reserved = 1;
                c->reserve_at = p & ~31u;
                break;
            }
            case X_STWCX: {             /* stores and says EQ only while the reservation holds; always ends it */
                u32 ea = RA0 + b, p, ok;
                SLOW(data_translate(g, ea, 1u, &p));
                ok = c->reserved && c->reserve_at == (p & ~31u);
                c->reserved = 0;
                if (ok) ST32(ea, r[rd]);
                c->cr = (c->cr & 0x0FFFFFFFu) | (ok ? 0x20000000u : 0u) | ((c->xer >> 3) & 0x10000000u);
                break;
            }
            case X_LSWX:                /* the strings: bytes from the high end, registers from rD wrapping */
            case X_LSWI: {
                u32 x = op31[(ins >> 1) & 0x3FFu] == X_LSWI;
                u32 n = x ? (rb ? rb : 32u) : (c->xer & 0x7Fu), ea = x ? RA0 : RA0 + b, reg = rd, word = 0, byte;
                for (u32 i = 0; i < n; ++i) {
                    LD8(ea + i, byte);
                    word |= (byte & 0xFFu) << (24u - 8u * (i & 3u));
                    if ((i & 3u) == 3u || i == n - 1u) {
                        r[reg] = word;
                        reg = (reg + 1u) & 31u;
                        word = 0;
                    }
                }
                break;
            }
            case X_STSWX:
            case X_STSWI: {
                u32 x = op31[(ins >> 1) & 0x3FFu] == X_STSWI;
                u32 n = x ? (rb ? rb : 32u) : (c->xer & 0x7Fu), ea = x ? RA0 : RA0 + b, reg = rd;
                for (u32 i = 0; i < n; ++i) {
                    ST8(ea + i, r[reg] >> (24u - 8u * (i & 3u)));
                    if ((i & 3u) == 3u) reg = (reg + 1u) & 31u;
                }
                break;
            }
            case X_DCBZ: ZERO32((RA0 + b) & ~31u); break;
            case X_LFSX: { FP_ON(); LD32(RA0 + b, v); p0[rd].u = p1[rd].u = single_to_double(v); break; }
            case X_LFSUX: { u32 ea = a + b; FP_ON(); LD32(ea, v); p0[rd].u = p1[rd].u = single_to_double(v); r[ra] = ea; break; }
            case X_LFDX: { u64 y; FP_ON(); LD64(RA0 + b, y); p0[rd].u = y; break; }
            case X_LFDUX: { u32 ea = a + b; u64 y; FP_ON(); LD64(ea, y); p0[rd].u = y; r[ra] = ea; break; }
            case X_STFSX: FP_ON(); ST32(RA0 + b, double_to_single(p0[rd].u)); break;
            case X_STFSUX: { u32 ea = a + b; FP_ON(); ST32(ea, double_to_single(p0[rd].u)); r[ra] = ea; break; }
            case X_STFDX: FP_ON(); ST64(RA0 + b, p0[rd].u); break;
            case X_STFDUX: { u32 ea = a + b; FP_ON(); ST64(ea, p0[rd].u); r[ra] = ea; break; }
            case X_STFIWX: FP_ON(); ST32(RA0 + b, (u32)p0[rd].u); break;
            default:
                exc = ILLEGAL;
                goto fault;
            }
            break;
        }
        case 32: LD32(RA0 + (u32)(s32)(s16)ins, r[rd]); break;                   /* lwz */
        case 33: { u32 ea = r[ra] + (u32)(s32)(s16)ins; LD32(ea, r[rd]); r[ra] = ea; break; }   /* lwzu */
        case 34: LD8(RA0 + (u32)(s32)(s16)ins, r[rd]); break;                    /* lbz */
        case 35: { u32 ea = r[ra] + (u32)(s32)(s16)ins; LD8(ea, r[rd]); r[ra] = ea; break; }    /* lbzu */
        case 36: ST32(RA0 + (u32)(s32)(s16)ins, r[rd]); break;                   /* stw */
        case 37: { u32 ea = r[ra] + (u32)(s32)(s16)ins; ST32(ea, r[rd]); r[ra] = ea; break; }   /* stwu */
        case 38: ST8(RA0 + (u32)(s32)(s16)ins, r[rd]); break;                    /* stb */
        case 39: { u32 ea = r[ra] + (u32)(s32)(s16)ins; ST8(ea, r[rd]); r[ra] = ea; break; }    /* stbu */
        case 40: LD16(RA0 + (u32)(s32)(s16)ins, r[rd]); break;                   /* lhz */
        case 41: { u32 ea = r[ra] + (u32)(s32)(s16)ins; LD16(ea, r[rd]); r[ra] = ea; break; }   /* lhzu */
        case 42: {                                                               /* lha */
            u32 v;
            LD16(RA0 + (u32)(s32)(s16)ins, v);
            r[rd] = (u32)(s32)(s16)(u16)v;
            break;
        }
        case 43: {                                                               /* lhau */
            u32 ea = r[ra] + (u32)(s32)(s16)ins, v;
            LD16(ea, v);
            r[rd] = (u32)(s32)(s16)(u16)v;
            r[ra] = ea;
            break;
        }
        case 44: ST16(RA0 + (u32)(s32)(s16)ins, r[rd]); break;                   /* sth */
        case 45: { u32 ea = r[ra] + (u32)(s32)(s16)ins; ST16(ea, r[rd]); r[ra] = ea; break; }   /* sthu */
        case 46: {                                                               /* lmw */
            u32 ea = RA0 + (u32)(s32)(s16)ins;
            for (u32 k = rd; k < 32u; ++k, ea += 4u) LD32(ea, r[k]);
            break;
        }
        case 47: {                                                               /* stmw */
            u32 ea = RA0 + (u32)(s32)(s16)ins;
            for (u32 k = rd; k < 32u; ++k, ea += 4u) ST32(ea, r[k]);
            break;
        }
        case 48: {                                                               /* lfs: ps0 and ps1 */
            u32 v;
            FP_ON();
            LD32(RA0 + (u32)(s32)(s16)ins, v);
            p0[rd].u = p1[rd].u = single_to_double(v);
            break;
        }
        case 49: {                                                               /* lfsu */
            u32 ea = r[ra] + (u32)(s32)(s16)ins, v;
            FP_ON();
            LD32(ea, v);
            p0[rd].u = p1[rd].u = single_to_double(v);
            r[ra] = ea;
            break;
        }
        case 50: { u64 y; FP_ON(); LD64(RA0 + (u32)(s32)(s16)ins, y); p0[rd].u = y; break; }           /* lfd */
        case 51: {                                                               /* lfdu */
            u32 ea = r[ra] + (u32)(s32)(s16)ins;
            u64 y;
            FP_ON();
            LD64(ea, y);
            p0[rd].u = y;
            r[ra] = ea;
            break;
        }
        case 52: FP_ON(); ST32(RA0 + (u32)(s32)(s16)ins, double_to_single(p0[rd].u)); break;             /* stfs */
        case 53: {                                                               /* stfsu */
            u32 ea = r[ra] + (u32)(s32)(s16)ins;
            FP_ON();
            ST32(ea, double_to_single(p0[rd].u));
            r[ra] = ea;
            break;
        }
        case 54: FP_ON(); ST64(RA0 + (u32)(s32)(s16)ins, p0[rd].u); break;                               /* stfd */
        case 55: {                                                               /* stfdu */
            u32 ea = r[ra] + (u32)(s32)(s16)ins;
            FP_ON();
            ST64(ea, p0[rd].u);
            r[ra] = ea;
            break;
        }
        case 56:                                                                 /* psq_l */
        case 57: {                                                               /* psq_lu */
            u32 d12 = ins & 0xFFFu, ea;
            if (d12 & 0x800u) d12 |= 0xFFFFF000u;
            ea = ((ins >> 26) == 57u ? r[ra] : RA0) + d12;
            FP_ON();
            PSQ_LOAD(ea, rd, (ins >> 15) & 1u, (ins >> 12) & 7u);
            if ((ins >> 26) == 57u) r[ra] = ea;
            break;
        }
        case 60:                                                                 /* psq_st */
        case 61: {                                                               /* psq_stu */
            u32 d12 = ins & 0xFFFu, ea;
            if (d12 & 0x800u) d12 |= 0xFFFFF000u;
            ea = ((ins >> 26) == 61u ? r[ra] : RA0) + d12;
            FP_ON();
            PSQ_STORE(ea, rd, (ins >> 15) & 1u, (ins >> 12) & 7u);
            if ((ins >> 26) == 61u) r[ra] = ea;
            break;
        }
        case 59:
            exc = fp59(c, ins);
            if (exc) goto fault;
            break;
        case 63:
            exc = fp63(c, ins);
            if (exc) goto fault;
            break;
        default:
            exc = ILLEGAL;
            goto fault;
        }
        pc += 4u;
        goto next;
    fault:                              /* the exception `exc`, SRR0 = pc as it stands */
        c->pc = pc;
        c->cycles = now;
        gc_cpu_exception(g, exc);
        pc = c->pc;
        code_page = NO_PAGE;
    next:
        ++now;
    }
out:
    c->pc = pc;
    c->cycles = now;
    c->instructions += (now - start) - idle;
    c->idle += idle;
    tb_bring(c, now);
#undef SLOW
#undef RA0
#undef FP_ON
#undef PRIV
#undef CR0
#undef SET_CA
#undef SET_OV
#undef LD
#undef LD8
#undef LD16
#undef LD32
#undef LD64
#undef ST
#undef ST8
#undef ST16
#undef ST32
#undef ST64
#undef ZERO32
#undef IDLE
#undef INTERRUPTS
#undef PSQ_LOAD
#undef PSQ_STORE
}
