/* GC.XOA (GPL-2.0): the processor's private bench (essais/gekko, never src/): mem.c's bus stood in for. */
/*
 * Built with src/gekko.c alone (essais/gekko/banc_seul.py), for essai_gekko.py while the real bench (banc.py with
 * every part) is not there. It gives the doors the plan promises for banc.py, with the same names and meanings,
 * and a few of its own (m_log*, m_soon, m_own, m_wgp) for what only a stand-in can show.
 *
 * The stand-in bus: MEM1; the locked cache; the gather pipe (0x0C008000-0x0C008FFF: writes counted toward bursts of
 * 32 bytes, reads 0); a page of registers (0x0C000000-0x0C00FFFF, the pipe excepted) that keeps what is written;
 * nothing elsewhere (reads 0). Every access that reaches it is logged (address, value, size, read or write), the
 * newest LOG kept; an access to the address given to m_soon calls gc_soon, as a device raising an interrupt does.
 * PC only: it uses the C library freely.
 */
#include <string.h>
#include "gc.h"

#define OUT __declspec(dllexport)
#define LOG 8192u

static struct gc machine;
static u8 memory[GC_MEM1_BYTES];
static u8 registers[0x10000];
static u32 log_at[LOG], log_kind[LOG];
static u64 log_value[LOG];
static u32 logged, wgp_bytes, wgp_bursts, soon_at = 0xFFFFFFFFu, unknown;

static void note(u32 at, u64 value, u32 size, u32 write) {
    u32 i = logged++ % LOG;
    log_at[i] = at;
    log_value[i] = value;
    log_kind[i] = size | (write ? 0x100u : 0u);
    if (at == soon_at) gc_soon(&machine);
}

static u64 bus_get(u32 p, u32 size) {
    u64 v = 0;
    for (u32 i = 0; i < size; ++i) {
        u32 a = p + i;
        u32 b = 0;
        if (a < GC_MEM1_BYTES) b = memory[a];
        else if (a - GC_LC_BASE < GC_LC_BYTES) b = machine.lc[a - GC_LC_BASE];
        else if (a - GC_WGP_BASE < 0x1000u) b = 0;
        else if (a - GC_HW_BASE < 0x10000u) b = registers[a - GC_HW_BASE];
        else unknown++;
        v = (v << 8) | b;
    }
    return v;
}

static void bus_put(u32 p, u32 size, u64 v) {
    if (p - GC_WGP_BASE < 0x1000u) {
        wgp_bytes += size;
        while (wgp_bytes >= 32u) {
            wgp_bytes -= 32u;
            wgp_bursts++;
        }
        return;
    }
    for (u32 i = 0; i < size; ++i) {
        u32 a = p + i;
        u8 b = (u8)(v >> (8u * (size - 1u - i)));
        if (a < GC_MEM1_BYTES) memory[a] = b;
        else if (a - GC_LC_BASE < GC_LC_BYTES) machine.lc[a - GC_LC_BASE] = b;
        else if (a - GC_HW_BASE < 0x10000u) registers[a - GC_HW_BASE] = b;
        else unknown++;
    }
}

u32 gc_read8(struct gc *g, u32 p) { u32 v = (u32)bus_get(p, 1); (void)g; note(p, v, 1, 0); return v; }
u32 gc_read16(struct gc *g, u32 p) { u32 v = (u32)bus_get(p, 2); (void)g; note(p, v, 2, 0); return v; }
u32 gc_read32(struct gc *g, u32 p) { u32 v = (u32)bus_get(p, 4); (void)g; note(p, v, 4, 0); return v; }
u64 gc_read64(struct gc *g, u32 p) { u64 v = bus_get(p, 8); (void)g; note(p, v, 8, 0); return v; }
void gc_write8(struct gc *g, u32 p, u32 v) { (void)g; bus_put(p, 1, v & 0xFFu); note(p, v & 0xFFu, 1, 1); }
void gc_write16(struct gc *g, u32 p, u32 v) { (void)g; bus_put(p, 2, v & 0xFFFFu); note(p, v & 0xFFFFu, 2, 1); }
void gc_write32(struct gc *g, u32 p, u32 v) { (void)g; bus_put(p, 4, v); note(p, v, 4, 1); }
void gc_write64(struct gc *g, u32 p, u64 v) { (void)g; bus_put(p, 8, v); note(p, v, 8, 1); }
void gc_wgp_write(struct gc *g, u32 value, u32 bytes) { (void)g; (void)value; bus_put(GC_WGP_BASE, bytes, 0); }
void gc_wgp_reset(struct gc *g) { (void)g; wgp_bytes = 0; }
u32 gc_wgp_pending(const struct gc *g) { (void)g; return wgp_bytes; }

/* ---------------------------------------------------------------- the doors of banc.py, as the plan says */
OUT void m_start(void) {
    memset(memory, 0, sizeof memory);
    memset(registers, 0, sizeof registers);
    memset(&machine, 0, sizeof machine);
    machine.mem1 = memory;
    logged = wgp_bytes = wgp_bursts = unknown = 0;
    soon_at = 0xFFFFFFFFu;
    gc_cpu_reset(&machine);
    machine.cpu.hostcalls_on = 1;
}

/* What gc_boot_machine leaves in the processor (boot.c), and its three rfi stubs. */
OUT void m_ipl(void) {
    struct gc_cpu *c = &machine.cpu;
    for (u32 n = GC_SPR_IBAT0U; n <= (u32)GC_SPR_DBAT3L; ++n) c->spr[n] = 0;
    c->spr[GC_SPR_IBAT0U] = c->spr[GC_SPR_DBAT0U] = 0x80001FFFu;
    c->spr[GC_SPR_IBAT0L] = c->spr[GC_SPR_DBAT0L] = 0x00000002u;
    c->spr[GC_SPR_DBAT1U] = 0xC0001FFFu;
    c->spr[GC_SPR_DBAT1L] = 0x0000002Au;
    c->spr[GC_SPR_HID0] = 0x0011C464u;
    c->spr[GC_SPR_HID2] = GC_HID2_LSQE | GC_HID2_WPE | GC_HID2_PSE;
    for (u32 i = 0; i < 8u; ++i) c->spr[GC_SPR_GQR0 + i] = 0;
    for (u32 i = 0; i < 16u; ++i) c->sr[i] = 0;
    c->msr = GC_BOOT_MSR;
    c->gpr[1] = GC_BOOT_STACK;
    c->stopped = 0;
    gc_put_be32(memory + 0x300, 0x4C000064u);
    gc_put_be32(memory + 0x800, 0x4C000064u);
    gc_put_be32(memory + 0xC00, 0x4C000064u);
    gc_cpu_changed(&machine);
}

OUT void m_load(u32 physical, const u8 *bytes, u32 n) {
    for (u32 i = 0; i < n; ++i)
        if (physical + i < GC_MEM1_BYTES) memory[physical + i] = bytes[i];
}
OUT void m_save(u32 physical, u8 *out, u32 n) {
    for (u32 i = 0; i < n; ++i) out[i] = physical + i < GC_MEM1_BYTES ? memory[physical + i] : 0;
}
OUT void m_put(u32 physical, const u8 *bytes, u32 n) { for (u32 i = 0; i < n; ++i) gc_write8(&machine, physical + i, bytes[i]); }
OUT void m_get(u32 physical, u8 *out, u32 n) { for (u32 i = 0; i < n; ++i) out[i] = (u8)gc_read8(&machine, physical + i); }
OUT u32 m_read(u32 physical, u32 size) {
    return size == 1u ? gc_read8(&machine, physical) : size == 2u ? gc_read16(&machine, physical) : gc_read32(&machine, physical);
}
OUT void m_write(u32 physical, u32 value, u32 size) {
    if (size == 1u) gc_write8(&machine, physical, value);
    else if (size == 2u) gc_write16(&machine, physical, value);
    else gc_write32(&machine, physical, value);
}
OUT void m_go(u32 pc, u32 msr) {
    machine.cpu.pc = pc;
    machine.cpu.msr = msr;
    machine.cpu.stopped = 0;
    gc_cpu_changed(&machine);
}
OUT u32 m_run(u32 cycles) { gc_cpu_run(&machine, cycles); return machine.cpu.stopped; }
OUT u32 m_run_all(u32 cycles) { gc_cpu_run(&machine, cycles); return machine.cpu.stopped; }
OUT void m_continue(void) { machine.cpu.stopped = 0; }
OUT u32 m_gpr(u32 i) { return machine.cpu.gpr[i & 31u]; }
OUT void m_set_gpr(u32 i, u32 v) { machine.cpu.gpr[i & 31u] = v; }
OUT u64 m_fpr(u32 i, u32 half) { return half ? machine.cpu.ps1[i & 31u].u : machine.cpu.ps0[i & 31u].u; }
OUT void m_set_fpr(u32 i, u32 half, u64 bits) {
    if (half) machine.cpu.ps1[i & 31u].u = bits;
    else machine.cpu.ps0[i & 31u].u = bits;
}
OUT u32 m_spr(u32 n) { return machine.cpu.spr[n & 1023u]; }
OUT void m_set_spr(u32 n, u32 v) { machine.cpu.spr[n & 1023u] = v; gc_cpu_changed(&machine); }
OUT u32 m_cpu(u32 what) {
    struct gc_cpu *c = &machine.cpu;
    switch (what) {
    case 0: return c->pc;
    case 1: return c->msr;
    case 2: return c->cr;
    case 3: return c->xer;
    case 4: return c->lr;
    case 5: return c->ctr;
    case 6: return c->fpscr;
    case 7: return c->stopped;
    case 8: return c->hostcall;
    case 9: return c->instructions;
    case 10: return c->cycles;
    case 11: return (u32)gc_cpu_timebase(&machine);
    case 12: return (u32)(gc_cpu_timebase(&machine) >> 32);
    case 13: gc_cpu_timebase(&machine); return c->spr[GC_SPR_DEC];
    case 14: return c->exceptions;
    case 15: return c->last_exception;
    case 16: return c->last_exception_pc;
    case 17: return c->idle;
    case 18: return c->hostcalls_on;
    case 19: return c->dec_pending;
    default: return what >= 20u && what < 36u ? c->sr[what - 20u] : 0u;
    }
}
/* As banc.py's: 0-8, 18 and 20-35 only, then gc_cpu_changed. */
OUT void m_set_cpu(u32 what, u32 v) {
    struct gc_cpu *c = &machine.cpu;
    if (what >= 20u && what <= 35u) c->sr[what - 20u] = v;
    else switch (what) {
    case 0: c->pc = v; break;
    case 1: c->msr = v; break;
    case 2: c->cr = v; break;
    case 3: c->xer = v; break;
    case 4: c->lr = v; break;
    case 5: c->ctr = v; break;
    case 6: c->fpscr = v; break;
    case 7: c->stopped = v; break;
    case 8: c->hostcall = v; break;
    case 18: c->hostcalls_on = v; break;
    default: return;
    }
    gc_cpu_changed(&machine);
}
OUT void m_irq(u32 level) { machine.irq = level; }
OUT u32 m_translate(u32 ea, u32 data) {
    u32 p;
    return gc_cpu_translate(&machine, ea, data, &p) ? p : 0xFFFFFFFFu;
}
OUT const char *m_tty(void) { return machine.tty; }

/* ---------------------------------------------------------------- this stand-in's own doors */
OUT u32 m_log_count(void) { return logged; }
OUT void m_log_clear(void) { logged = 0; }
/* The i-th access logged (0 the oldest kept): what 0 its address, 1 its value's low word, 2 its high word, 3 its
 * size | 0x100 for a write. */
OUT u32 m_log(u32 i, u32 what) {
    u32 k = (logged > LOG ? logged - LOG + i : i) % LOG;
    return what == 0u ? log_at[k] : what == 1u ? (u32)log_value[k] : what == 2u ? (u32)(log_value[k] >> 32) : log_kind[k];
}
OUT void m_soon(u32 physical) { soon_at = physical; }
OUT u32 m_own(u32 i) { return machine.cpu.own[i & 31u]; }
OUT u32 m_wgp(u32 what) { return what ? wgp_bursts : wgp_bytes; }
OUT u32 m_end(void) { return machine.cpu.end; }
OUT u32 m_lc_byte(u32 offset) { return machine.lc[offset & (GC_LC_BYTES - 1u)]; }
OUT void m_lc_set(u32 offset, u32 v) { machine.lc[offset & (GC_LC_BYTES - 1u)] = (u8)v; }
OUT void m_exception(u32 code) { gc_cpu_exception(&machine, code); }
OUT u32 m_unknown(void) { return unknown; }
