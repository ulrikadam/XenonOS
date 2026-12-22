/* GC.XOA (GPL-2.0): a stand-in for the processor and the boot (essais/appareils only, never in src/), so that the
 * memory-and-devices part can be tried alone: a processor that does nothing but let time pass (as the real one
 * does on "b ." thanks to its idle skip), and boot functions that do nothing. */
#include "gc.h"

void gc_cpu_reset(struct gc *g) {
    u32 on = g->cpu.hostcalls_on;
    __builtin_memset(&g->cpu, 0, sizeof(g->cpu));
    g->cpu.msr = GC_MSR_IP;
    g->cpu.pc = 0xFFF00100u;
    g->cpu.spr[GC_SPR_PVR] = GC_PVR_GEKKO;
    g->cpu.hostcalls_on = on;
}

void gc_cpu_changed(struct gc *g) { (void)g; }

void gc_cpu_run(struct gc *g, u32 cycles) {
    if (g->cpu.stopped) return;
    g->cpu.end = g->cpu.cycles + cycles;
    g->cpu.idle += cycles;
    g->cpu.cycles = g->cpu.end;         /* a branch to itself: the time passes at once */
}

void gc_cpu_exception(struct gc *g, u32 code) { (void)g; (void)code; }

u32 gc_cpu_translate(struct gc *g, u32 address, u32 data, u32 *physical) {
    (void)g;
    (void)data;
    *physical = gc_phys(address);
    return 1;
}

u64 gc_cpu_timebase(struct gc *g) { return g->cpu.tb; }

void gc_boot_machine(struct gc *g) { (void)g; }

u32 gc_boot_disc(struct gc *g) { (void)g; return GC_BOOT_NO_DISC; }

u32 gc_boot_dol(struct gc *g, const u8 *dol, u32 bytes) {
    (void)g;
    (void)dol;
    (void)bytes;
    return GC_BOOT_DOL_HEADER;
}

u32 gc_dol_check(const u8 *dol, u32 bytes) {
    (void)dol;
    (void)bytes;
    return 0;
}

u32 gc_boot_call(struct gc *g, u32 address, u32 r3, u32 r4, u32 r5, u32 most, u32 *result) {
    (void)g;
    (void)address;
    (void)r3;
    (void)r4;
    (void)r5;
    (void)most;
    *result = 0;
    return GC_BOOT_APPLOADER_FAULT;
}
