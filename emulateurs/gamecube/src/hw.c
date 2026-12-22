/* GC.XOA (GPL-2.0): the machine's time, the processor interface (PI: interrupts, FIFO pointers) and the MI.
 *
 * Time. g->cpu.cycles is the clock: processor cycles, 486 million a second, one an interpreted instruction,
 * wrapping (compared as (s32)(a - b)). The devices are not stepped at every instruction, as in PS1.XOA: each one
 * says how long until it has something to do (gc_next: the nearest), the processor runs until then (gc_cpu_run),
 * then every device is brought up to the clock (gc_sync: each handles its own events in order inside the
 * interval). A device whose register the processor reaches is brought up to date first (mem.c calls gc_sync); a
 * device whose schedule changes, or that raises the interrupt line, ends the processor's run after the current
 * instruction (gc_soon), so that gc_next is asked again.
 *
 * The devices' files: hw.c (time, PI, MI), hw_dsp.c (DSP interface: mailboxes and a high-level stand-in for the
 * DSP, ARAM DMA, AI DMA and the sound kept for the host; AI), hw_io.c (DI, SI, EXI), hw_gx.c (CP, PE, the FIFO's
 * commands read and counted), vi.c (the video interface and the picture), mem.c (the bus, the gather pipe). They
 * share nothing but gc.h.
 *
 * g->hw_own[32], the words of these files that struct gc has no field for:
 *   [0] the DI command under way: DICMDBUF0 as it was when TSTART was written,
 *   [1] its DICMDBUF1, [2] its DICMDBUF2, [3] its DICR (bit 1: by DMA);
 *   [4] to [31] unused in this step (0).
 * The DI reads them at the end of the command's wait, so that a program writing the next command's registers
 * early does not change the one under way. */
#include "gc.h"

/* ---------------------------------------------------------------- the machine and its time */

void gc_start(struct gc *g, u8 *mem1, u8 *aram, const struct gc_host *host) {
    __builtin_memset(g, 0, sizeof(*g));
    g->mem1 = mem1;
    g->aram = aram;
    if (host) g->host = *host;
    g->config.tv_mode = GC_TV_NTSC;
    g->config.force_tv = 0;
    g->config.language = 0;
    g->config.time_2000 = 0;
    g->config.console_type = GC_CONSOLE_RETAIL;
    gc_reset(g);
}

void gc_reset(struct gc *g) {
    gc_cpu_reset(g);
    g->synced = g->cpu.cycles;
    g->irq = 0;
    __builtin_memset(&g->wgp, 0, sizeof(g->wgp));
    for (u32 i = 0; i < 32u; ++i) g->hw_own[i] = 0;
    gc_pi_reset(g);
    gc_mi_reset(g);
    gc_vi_reset(g);
    gc_dsp_reset(g);
    gc_ai_reset(g);
    gc_di_reset(g);
    gc_si_reset(g);
    gc_exi_reset(g);
    gc_gx_reset(g);
    if (!g->config.console_type) g->config.console_type = GC_CONSOLE_RETAIL;
}

void gc_sync(struct gc *g) {
    u32 passed = g->cpu.cycles - g->synced;
    g->synced = g->cpu.cycles;
    if (!passed || (s32)passed < 0) return;             /* nothing, or a clock set back from outside */
    gc_vi_advance(g, passed);
    gc_dsp_advance(g, passed);
    gc_ai_advance(g, passed);
    gc_di_advance(g, passed);
    gc_si_advance(g, passed);
    gc_exi_advance(g, passed);
}

u32 gc_next(const struct gc *g) {
    u32 best = gc_vi_next(g), n;
    n = gc_dsp_next(g);
    if (n < best) best = n;
    n = gc_ai_next(g);
    if (n < best) best = n;
    n = gc_di_next(g);
    if (n < best) best = n;
    n = gc_si_next(g);
    if (n < best) best = n;
    n = gc_exi_next(g);
    if (n < best) best = n;
    return best ? best : 1u;
}

/* The processor for `cycles`, then the devices; the host's clock spent in each when the host has one (the
 * commands read during the processor's stores are counted apart, as GX). */
static void step(struct gc *g, u32 cycles) {
    if (g->host.clock) {
        u32 t0 = gc_clock(g), gx = g->spent[GC_SPENT_GX], t1;
        gc_cpu_run(g, cycles);
        t1 = gc_clock(g);
        g->spent[GC_SPENT_CPU] += (t1 - t0) - (g->spent[GC_SPENT_GX] - gx);
        gc_sync(g);
        g->spent[GC_SPENT_DEVICES] += gc_clock(g) - t1;
    } else {
        gc_cpu_run(g, cycles);
        gc_sync(g);
    }
}

/* A processor whose run does not move the clock (it never should) may not hold the host forever. */
#define STUCK_MOST 64u

u32 gc_run_frame(struct gc *g) {
    u32 fields = g->vi.fields, stuck = 0;
    gc_sync(g);
    while (g->vi.fields == fields && !g->cpu.stopped) {
        u32 before = g->cpu.cycles;
        step(g, gc_next(g));
        if (g->cpu.cycles != before) stuck = 0;
        else if (++stuck >= STUCK_MOST) break;
    }
    return !g->cpu.stopped;
}

void gc_run(struct gc *g, u32 cycles) {
    u32 left = cycles, stuck = 0;
    gc_sync(g);
    while (left && !g->cpu.stopped) {
        u32 n = gc_next(g), before = g->cpu.cycles, ran;
        step(g, n < left ? n : left);
        ran = g->cpu.cycles - before;
        if (!ran) {
            if (++stuck >= STUCK_MOST) break;
            continue;
        }
        stuck = 0;
        left = ran >= left ? 0u : left - ran;
    }
}

/* ---------------------------------------------------------------- PI: the interrupts */

static void pi_line(struct gc *g) {
    u32 on = (g->pi.cause & g->pi.mask & 0xFFFFu) != 0u;
    if (on && !g->irq) gc_soon(g);
    g->irq = on;
}

void gc_pi_set(struct gc *g, u32 bits, u32 on) {
    if (on) g->pi.cause |= bits;
    else g->pi.cause &= ~bits;
    pi_line(g);
}

void gc_pi_reset(struct gc *g) {
    __builtin_memset(&g->pi, 0, sizeof(g->pi));
    pi_line(g);
}

/* The causes a write to INTSR clears (the devices' own bits follow their devices). */
#define PI_EDGES (GC_INT_ERROR | GC_INT_RSW | GC_INT_DEBUG | GC_INT_HSP)

u32 gc_pi_read32(struct gc *g, u32 offset) {
    struct gc_pi *p = &g->pi;
    switch (offset & 0x3Cu) {
    case 0x00: return p->cause | GC_INT_RESET_UP;       /* the reset button is never pressed */
    case 0x04: return p->mask;
    case 0x0C: return p->fifo_base;
    case 0x10: return p->fifo_end;
    case 0x14: return p->fifo_wp;                       /* its address, and GC_PI_FIFO_WRAP when it wrapped */
    case 0x2C: return GC_FLIPPER_REV;
    default: return p->reg[(offset & 0x3Cu) >> 2];
    }
}

void gc_pi_write32(struct gc *g, u32 offset, u32 value, u32 mask) {
    struct gc_pi *p = &g->pi;
    u32 at = (offset & 0x3Cu) >> 2, merged;
    if (at == (0x2Cu >> 2)) return;                     /* the chip's revision: read only */
    merged = (p->reg[at] & ~mask) | (value & mask);
    p->reg[at] = merged;
    switch (offset & 0x3Cu) {
    case 0x00:
        p->cause &= ~(value & mask & PI_EDGES);
        pi_line(g);
        break;
    case 0x04:
        p->mask = (p->mask & ~mask) | (value & mask);
        pi_line(g);
        break;
    case 0x0C: p->fifo_base = (p->fifo_base & ~mask) | (value & mask); break;
    case 0x10: p->fifo_end = (p->fifo_end & ~mask) | (value & mask); break;
    case 0x14: p->fifo_wp = (((p->fifo_wp & 0x03FFFFE0u) & ~mask) | (value & mask)) & 0x03FFFFE0u; break;
    case 0x24: p->resets++; break;                      /* kept and counted: nothing is reset */
    default: break;
    }
}

/* ---------------------------------------------------------------- MI: kept, never an interrupt */

void gc_mi_reset(struct gc *g) { __builtin_memset(&g->mi, 0, sizeof(g->mi)); }

u32 gc_mi_read16(struct gc *g, u32 offset) { return g->mi.reg[(offset & 0x7Eu) >> 1]; }

void gc_mi_write16(struct gc *g, u32 offset, u32 value) { g->mi.reg[(offset & 0x7Eu) >> 1] = (u16)value; }
