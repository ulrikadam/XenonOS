/* GC.XOA (GPL-2.0): the bus: physical addresses to MEM1, the locked cache, the devices' registers, the gather pipe.
 *
 * The processor translates its addresses (BATs, page table) and comes here with a physical one; it has written its
 * clock to g->cpu.cycles first. What answers:
 *   [0, 24 MiB)                    MEM1, the GameCube's bytes (high byte first), any width, unaligned allowed;
 *                                  bytes past its end read 0 and are dropped;
 *   0xE0000000 + 16 KiB            the locked half of the data cache (g->lc), the same way;
 *   0x08000000 to 0x0BFFFFFF       the EFB: none in this step (reads 0, writes dropped, counted);
 *   0x0C000000 to 0x0C006FFF       the devices' registers, each block with its own width:
 *       CP 0x0000, PE 0x1000, VI 0x2000, MI 0x4000, DSP 0x5000: 16-bit registers. A 16-bit access is one
 *       register; a 32-bit one is two, the lower address (the high half) first; an 8-bit read takes a byte of
 *       the register, an 8-bit write merges with the register's stored value.
 *       PI 0x3000, DI 0x6000, SI 0x6400, EXI 0x6800, AI 0x6C00: 32-bit registers. A 32-bit access is one
 *       register; a narrower read is cut out of it; a narrower write carries the mask of the bytes written.
 *     Every device is brought up to the processor's clock (gc_sync) before its register is reached.
 *   0x0C008000 to 0x0C008FFF       the gather pipe toward the graphics FIFO (writes only; reads 0);
 *   anything else (the IPL's ROM at 0xFFF00000 included): reads 0, writes dropped, counted in unknown_*.
 * Never an exception, never a host trap: every byte reached is inside a buffer of the machine. */
#include "gc.h"

enum { AT_NONE, AT_MEM1, AT_LC, AT_EFB, AT_WGP, AT_CP, AT_PE, AT_VI, AT_MI, AT_DSP, AT_PI, AT_DI, AT_SI, AT_EXI, AT_AI };

static u32 block_of(u32 a) {
    static const u8 page[6] = {AT_CP, AT_PE, AT_VI, AT_PI, AT_MI, AT_DSP};
    static const u8 quarter[4] = {AT_DI, AT_SI, AT_EXI, AT_AI};
    if (a < GC_MEM1_BYTES) return AT_MEM1;
    if (a - GC_LC_BASE < GC_LC_BYTES) return AT_LC;
    if (a - GC_EFB_BASE < GC_EFB_END - GC_EFB_BASE) return AT_EFB;
    if (a - GC_HW_BASE < 0x7000u) {
        u32 p = (a - GC_HW_BASE) >> 12;
        return p < 6u ? page[p] : quarter[((a - GC_HW_BASE) >> 10) & 3u];
    }
    if (a - GC_WGP_BASE < 0x1000u) return AT_WGP;
    return AT_NONE;
}

/* ---- The 16-bit blocks: CP, PE, VI, MI, DSP (offsets masked inside each block). ---- */

static u32 read16_at(struct gc *g, u32 at, u32 off) {
    switch (at) {
    case AT_CP: return gc_cp_read16(g, off & 0x7Eu) & 0xFFFFu;
    case AT_PE: return gc_pe_read16(g, off & 0x3Eu) & 0xFFFFu;
    case AT_VI: return gc_vi_read16(g, off & 0x7Eu) & 0xFFFFu;
    case AT_MI: return gc_mi_read16(g, off & 0x7Eu) & 0xFFFFu;
    default: return gc_dsp_read16(g, off & 0x7Eu) & 0xFFFFu;
    }
}

static void write16_at(struct gc *g, u32 at, u32 off, u32 value) {
    value &= 0xFFFFu;
    switch (at) {
    case AT_CP: gc_cp_write16(g, off & 0x7Eu, value); break;
    case AT_PE: gc_pe_write16(g, off & 0x3Eu, value); break;
    case AT_VI: gc_vi_write16(g, off & 0x7Eu, value); break;
    case AT_MI: gc_mi_write16(g, off & 0x7Eu, value); break;
    default: gc_dsp_write16(g, off & 0x7Eu, value); break;
    }
}

/* The register's stored value (as last written), for an 8-bit write to merge with: no read side effect. */
static u32 stored16(const struct gc *g, u32 at, u32 off) {
    switch (at) {
    case AT_CP: return g->gx.cp[(off & 0x7Eu) >> 1];
    case AT_PE: return g->gx.pe[(off & 0x3Eu) >> 1];
    case AT_VI: return g->vi.reg[(off & 0x7Eu) >> 1];
    case AT_MI: return g->mi.reg[(off & 0x7Eu) >> 1];
    default: return g->dsp.reg[(off & 0x7Eu) >> 1];
    }
}

/* ---- The 32-bit blocks: PI, DI, SI, EXI, AI. ---- */

static u32 read32_at(struct gc *g, u32 at, u32 off) {
    switch (at) {
    case AT_PI: return gc_pi_read32(g, off & 0x3Cu);
    case AT_DI: return gc_di_read32(g, off & 0x3Cu);
    case AT_SI: return gc_si_read32(g, off & 0xFCu);
    case AT_EXI: return gc_exi_read32(g, off & 0x3Cu);
    default: return gc_ai_read32(g, off & 0x0Cu);
    }
}

static void write32_at(struct gc *g, u32 at, u32 off, u32 value, u32 mask) {
    switch (at) {
    case AT_PI: gc_pi_write32(g, off & 0x3Cu, value, mask); break;
    case AT_DI: gc_di_write32(g, off & 0x3Cu, value, mask); break;
    case AT_SI: gc_si_write32(g, off & 0xFCu, value, mask); break;
    case AT_EXI: gc_exi_write32(g, off & 0x3Cu, value, mask); break;
    default: gc_ai_write32(g, off & 0x0Cu, value, mask); break;
    }
}

/* ---- Memory bytes one at a time (an access across the end of MEM1 or of the locked cache). ---- */

static u32 byte_at(const struct gc *g, u32 a) {
    if (a < GC_MEM1_BYTES) return g->mem1[a];
    if (a - GC_LC_BASE < GC_LC_BYTES) return g->lc[a - GC_LC_BASE];
    return 0;
}

static void byte_put(struct gc *g, u32 a, u32 value) {
    if (a < GC_MEM1_BYTES) g->mem1[a] = (u8)value;
    else if (a - GC_LC_BASE < GC_LC_BYTES) g->lc[a - GC_LC_BASE] = (u8)value;
}

static u32 slow_read(struct gc *g, u32 a, u32 size) {
    u32 at = block_of(a), off = a & 0xFFu, v = 0;
    switch (at) {
    case AT_MEM1:
    case AT_LC:
        if (at == AT_LC && a - GC_LC_BASE <= GC_LC_BYTES - size) {
            const u8 *p = g->lc + (a - GC_LC_BASE);
            return size == 4u ? gc_be32(p) : size == 2u ? gc_be16(p) : *p;
        }
        for (u32 i = 0; i < size; ++i) v = (v << 8) | byte_at(g, a + i);
        return v;
    case AT_EFB:
        g->efb_reads++;
        return 0;
    case AT_WGP:
        return 0;
    case AT_NONE:
        g->unknown_reads++;
        g->unknown_last = a;
        return 0;
    case AT_CP: case AT_PE: case AT_VI: case AT_MI: case AT_DSP:
        gc_sync(g);
        if (size == 2u) return read16_at(g, at, off);
        if (size == 4u) {
            v = read16_at(g, at, off);                  /* the high half first, then the next register */
            return (v << 16) | read16_at(g, at, off + 2u);
        }
        v = read16_at(g, at, off & ~1u);
        return (a & 1u) ? v & 0xFFu : v >> 8;
    default:
        gc_sync(g);
        v = read32_at(g, at, off & ~3u);
        if (size == 4u) return v;
        if (size == 2u) return (a & 2u) ? v & 0xFFFFu : v >> 16;
        return (v >> (24u - 8u * (a & 3u))) & 0xFFu;
    }
}

static void slow_write(struct gc *g, u32 a, u32 value, u32 size) {
    u32 at = block_of(a), off = a & 0xFFu;
    switch (at) {
    case AT_MEM1:
    case AT_LC:
        if (at == AT_LC && a - GC_LC_BASE <= GC_LC_BYTES - size) {
            u8 *p = g->lc + (a - GC_LC_BASE);
            if (size == 4u) gc_put_be32(p, value);
            else if (size == 2u) gc_put_be16(p, value);
            else *p = (u8)value;
            return;
        }
        for (u32 i = 0; i < size; ++i) byte_put(g, a + i, value >> (8u * (size - 1u - i)));
        return;
    case AT_EFB:
        g->efb_writes++;
        return;
    case AT_WGP:
        gc_wgp_write(g, value, size);
        return;
    case AT_NONE:
        g->unknown_writes++;
        g->unknown_last = a;
        return;
    case AT_CP: case AT_PE: case AT_VI: case AT_MI: case AT_DSP:
        gc_sync(g);
        if (size == 2u) write16_at(g, at, off, value);
        else if (size == 4u) {
            write16_at(g, at, off, value >> 16);        /* the high half first: the DSP's mail, the VI's pairs */
            write16_at(g, at, off + 2u, value);
        } else {
            u32 old = stored16(g, at, off & ~1u);
            value &= 0xFFu;
            write16_at(g, at, off & ~1u, (a & 1u) ? (old & 0xFF00u) | value : (old & 0x00FFu) | (value << 8));
        }
        return;
    default:
        gc_sync(g);
        if (size == 4u) write32_at(g, at, off & ~3u, value, 0xFFFFFFFFu);
        else if (size == 2u) {
            u32 shift = (a & 2u) ? 0u : 16u;
            write32_at(g, at, off & ~3u, (value & 0xFFFFu) << shift, 0xFFFFu << shift);
        } else {
            u32 shift = 24u - 8u * (a & 3u);
            write32_at(g, at, off & ~3u, (value & 0xFFu) << shift, 0xFFu << shift);
        }
        return;
    }
}

u32 gc_read8(struct gc *g, u32 physical) {
    if (physical < GC_MEM1_BYTES) return g->mem1[physical];
    return slow_read(g, physical, 1);
}

u32 gc_read16(struct gc *g, u32 physical) {
    if (physical <= GC_MEM1_BYTES - 2u) return gc_be16(g->mem1 + physical);
    return slow_read(g, physical, 2);
}

u32 gc_read32(struct gc *g, u32 physical) {
    if (physical <= GC_MEM1_BYTES - 4u) return gc_be32(g->mem1 + physical);
    return slow_read(g, physical, 4);
}

u64 gc_read64(struct gc *g, u32 physical) {
    u64 high = gc_read32(g, physical);
    return (high << 32) | gc_read32(g, physical + 4u);
}

void gc_write8(struct gc *g, u32 physical, u32 value) {
    if (physical < GC_MEM1_BYTES) g->mem1[physical] = (u8)value;
    else slow_write(g, physical, value, 1);
}

void gc_write16(struct gc *g, u32 physical, u32 value) {
    if (physical <= GC_MEM1_BYTES - 2u) gc_put_be16(g->mem1 + physical, value);
    else slow_write(g, physical, value, 2);
}

void gc_write32(struct gc *g, u32 physical, u32 value) {
    if (physical <= GC_MEM1_BYTES - 4u) gc_put_be32(g->mem1 + physical, value);
    else slow_write(g, physical, value, 4);
}

void gc_write64(struct gc *g, u32 physical, u64 value) {
    gc_write32(g, physical, (u32)(value >> 32));
    gc_write32(g, physical + 4u, (u32)value);
}

/* ---- The write-gather pipe: bytes high first, 32 of them make a burst into the graphics FIFO. ---- */

void gc_wgp_write(struct gc *g, u32 value, u32 bytes) {
    struct gc_wgp *w = &g->wgp;
    if (bytes > 4u) bytes = 4u;
    while (bytes) {
        bytes--;
        w->bytes[w->used & 31u] = (u8)(value >> (8u * bytes));
        if (++w->used >= 32u) {
            gc_fifo_burst(g, w->bytes);
            w->used = 0;
            w->bursts++;
        }
    }
}

void gc_wgp_reset(struct gc *g) { g->wgp.used = 0; }

u32 gc_wgp_pending(const struct gc *g) { return g->wgp.used; }
