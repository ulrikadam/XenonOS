/* GC.XOA (GPL-2.0): the bench's private stand-in for the machine, to build and try the doors alone. */
/* Never part of GC.XOA, never in src/: every function of gc.h, doing the least (MEM1 read and written as bytes,
 * the rest nothing), so that essais/banc.py's doors and port/GC/main.c can be built and run before the other
 * parts exist (essais/banc/essai_seul.py). */
#include "gc.h"

void gc_cpu_reset(struct gc *g) {
    struct gc_cpu *c = &g->cpu;
    u8 *p = (u8 *)c;
    for (u32 i = 0; i < (u32)sizeof(*c); ++i) p[i] = 0;
    c->msr = GC_MSR_IP;
    c->pc = 0xFFF00100u;
    c->spr[GC_SPR_PVR] = GC_PVR_GEKKO;
}
void gc_cpu_changed(struct gc *g) { (void)g; }
void gc_cpu_run(struct gc *g, u32 cycles) {
    if (g->cpu.stopped) return;
    g->cpu.cycles += cycles;
    g->cpu.instructions += cycles;
}
void gc_cpu_exception(struct gc *g, u32 code) { g->cpu.last_exception = code & GC_EXC_VECTOR; g->cpu.exceptions++; }
u32 gc_cpu_translate(struct gc *g, u32 address, u32 data, u32 *physical) {
    (void)g;
    (void)data;
    *physical = gc_phys(address);
    return 1;
}
u64 gc_cpu_timebase(struct gc *g) { return (u64)(g->cpu.cycles / GC_CYCLES_PER_TICK); }
u32 gc_cpu_fp(struct gc *g, u32 instruction) { (void)g; (void)instruction; return 0; }
u32 gc_cpu_load(struct gc *g, u32 address, u32 bytes, u64 *value) { (void)g; (void)address; (void)bytes; *value = 0; return 0; }
u32 gc_cpu_store(struct gc *g, u32 address, u32 bytes, u64 value) { (void)g; (void)address; (void)bytes; (void)value; return 0; }

u32 gc_read8(struct gc *g, u32 physical) { return physical < GC_MEM1_BYTES ? g->mem1[physical] : 0u; }
u32 gc_read16(struct gc *g, u32 physical) { return (gc_read8(g, physical) << 8) | gc_read8(g, physical + 1u); }
u32 gc_read32(struct gc *g, u32 physical) { return (gc_read16(g, physical) << 16) | gc_read16(g, physical + 2u); }
u64 gc_read64(struct gc *g, u32 physical) { return ((u64)gc_read32(g, physical) << 32) | gc_read32(g, physical + 4u); }
void gc_write8(struct gc *g, u32 physical, u32 value) { if (physical < GC_MEM1_BYTES) g->mem1[physical] = (u8)value; }
void gc_write16(struct gc *g, u32 physical, u32 value) { gc_write8(g, physical, value >> 8); gc_write8(g, physical + 1u, value); }
void gc_write32(struct gc *g, u32 physical, u32 value) { gc_write16(g, physical, value >> 16); gc_write16(g, physical + 2u, value); }
void gc_write64(struct gc *g, u32 physical, u64 value) { gc_write32(g, physical, (u32)(value >> 32)); gc_write32(g, physical + 4u, (u32)value); }
void gc_wgp_write(struct gc *g, u32 value, u32 bytes) { (void)g; (void)value; (void)bytes; }
void gc_wgp_reset(struct gc *g) { (void)g; }
u32 gc_wgp_pending(const struct gc *g) { (void)g; return 0; }

void gc_start(struct gc *g, u8 *mem1, u8 *aram, const struct gc_host *host) {
    g->mem1 = mem1;
    g->aram = aram;
    g->host = *host;
    gc_reset(g);
}
void gc_reset(struct gc *g) {
    gc_cpu_reset(g);
    if (!g->config.console_type) g->config.console_type = GC_CONSOLE_RETAIL;
    g->vi.fields = 0;
}
u32 gc_run_frame(struct gc *g) {
    if (g->cpu.stopped) return 0;
    g->cpu.cycles += gc_vi_field_cycles(g);
    g->cpu.instructions += 1000u;
    g->vi.fields++;
    return 1;
}
void gc_run(struct gc *g, u32 cycles) { gc_cpu_run(g, cycles); }
void gc_sync(struct gc *g) { (void)g; }
u32 gc_next(const struct gc *g) { (void)g; return 1; }
void gc_pi_set(struct gc *g, u32 bits, u32 on) { (void)g; (void)bits; (void)on; }
void gc_pi_reset(struct gc *g) { (void)g; }
u32 gc_pi_read32(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_pi_write32(struct gc *g, u32 offset, u32 value, u32 mask) { (void)g; (void)offset; (void)value; (void)mask; }
void gc_mi_reset(struct gc *g) { (void)g; }
u32 gc_mi_read16(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_mi_write16(struct gc *g, u32 offset, u32 value) { (void)g; (void)offset; (void)value; }
void gc_dsp_reset(struct gc *g) { (void)g; }
u32 gc_dsp_read16(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_dsp_write16(struct gc *g, u32 offset, u32 value) { (void)g; (void)offset; (void)value; }
void gc_dsp_advance(struct gc *g, u32 cycles) { (void)g; (void)cycles; }
u32 gc_dsp_next(const struct gc *g) { (void)g; return 0xFFFFFFFFu; }
void gc_ai_reset(struct gc *g) { (void)g; }
u32 gc_ai_read32(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_ai_write32(struct gc *g, u32 offset, u32 value, u32 mask) { (void)g; (void)offset; (void)value; (void)mask; }
void gc_ai_advance(struct gc *g, u32 cycles) { (void)g; (void)cycles; }
u32 gc_ai_next(const struct gc *g) { (void)g; return 0xFFFFFFFFu; }
u32 gc_ai_take(struct gc *g, s16 *out, u32 most) {      /* a quiet 440 Hz square, to see the sound go through */
    u32 n = most < 534u ? most : 534u;
    for (u32 i = 0; i < n; ++i) {
        s16 v = (s16)((((g->ai.made + i) * 440u / 16000u) & 1u) ? 2000 : -2000);
        out[2u * i] = v;
        out[2u * i + 1u] = v;
    }
    g->ai.made += n;
    return n;
}
u32 gc_ai_rate(const struct gc *g) { (void)g; return 32000u; }
void gc_di_reset(struct gc *g) { (void)g; }
u32 gc_di_read32(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_di_write32(struct gc *g, u32 offset, u32 value, u32 mask) { (void)g; (void)offset; (void)value; (void)mask; }
void gc_di_advance(struct gc *g, u32 cycles) { (void)g; (void)cycles; }
u32 gc_di_next(const struct gc *g) { (void)g; return 0xFFFFFFFFu; }
void gc_si_reset(struct gc *g) { (void)g; }
u32 gc_si_read32(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_si_write32(struct gc *g, u32 offset, u32 value, u32 mask) { (void)g; (void)offset; (void)value; (void)mask; }
void gc_si_advance(struct gc *g, u32 cycles) { (void)g; (void)cycles; }
u32 gc_si_next(const struct gc *g) { (void)g; return 0xFFFFFFFFu; }
void gc_si_field(struct gc *g) { (void)g; }
void gc_exi_reset(struct gc *g) { (void)g; }
u32 gc_exi_read32(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_exi_write32(struct gc *g, u32 offset, u32 value, u32 mask) { (void)g; (void)offset; (void)value; (void)mask; }
void gc_exi_advance(struct gc *g, u32 cycles) { (void)g; (void)cycles; }
u32 gc_exi_next(const struct gc *g) { (void)g; return 0xFFFFFFFFu; }
void gc_sram_sum(struct gc *g) { (void)g; }
void gc_gx_reset(struct gc *g) { (void)g; }
u32 gc_cp_read16(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_cp_write16(struct gc *g, u32 offset, u32 value) { (void)g; (void)offset; (void)value; }
u32 gc_pe_read16(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_pe_write16(struct gc *g, u32 offset, u32 value) { (void)g; (void)offset; (void)value; }
void gc_fifo_burst(struct gc *g, const u8 *burst) { (void)g; (void)burst; }
void gc_gx_feed(struct gc *g, const u8 *bytes, u32 n) { (void)bytes; g->gx.bytes += n; }
void gc_gx_list(struct gc *g, u32 physical, u32 bytes) { (void)g; (void)physical; (void)bytes; }
u32 gc_gx_vertex_bytes(const struct gc *g, u32 vat) { (void)g; return vat < 8u ? 16u : 0u; }

void gc_vi_reset(struct gc *g) { (void)g; }
u32 gc_vi_read16(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
void gc_vi_write16(struct gc *g, u32 offset, u32 value) { (void)g; (void)offset; (void)value; }
void gc_vi_advance(struct gc *g, u32 cycles) { (void)g; (void)cycles; }
u32 gc_vi_next(const struct gc *g) { (void)g; return 0xFFFFFFFFu; }
u32 gc_vi_field_cycles(const struct gc *g) { (void)g; return GC_CPU_HZ / 60u; }
/* A picture of 640 x 480 always: eight bars, as the demonstration draws them (to try GC.XOA's showing). */
u32 gc_vi_picture(const struct gc *g, struct gc_picture *p) {
    (void)g;
    p->top = 0x00C00000u;
    p->bottom = p->top + 1280u;
    p->stride = 2560u;
    p->skip = 0;
    p->width = 640u;
    p->height = 480u;
    p->interlaced = 1;
    return 1;
}
void gc_vi_row(const struct gc *g, const struct gc_picture *p, u32 y, u32 *out, u32 order) {
    static const u32 bars[8] = {0xBFBFBFu, 0xBFBF00u, 0x00BFBFu, 0x00BF00u, 0xBF00BFu, 0xBF0000u, 0x0000BFu, 0};
    (void)g;
    (void)y;
    for (u32 x = 0; x < p->width; ++x) {
        u32 c = bars[(x / 80u) & 7u], r = c >> 16, gr = (c >> 8) & 255u, b = c & 255u;
        if (order == GC_RGB_WORD) out[x] = c;
        else {
            u8 bytes[4] = {(u8)b, (u8)gr, (u8)r, 0};
            __builtin_memcpy(&out[x], bytes, 4);
        }
    }
}

void gc_boot_machine(struct gc *g) {
    for (u32 i = 0; i < (u32)sizeof(g->boot); ++i) ((u8 *)&g->boot)[i] = 0;
    g->cpu.msr = GC_BOOT_MSR;
}
u32 gc_boot_disc(struct gc *g) {
    if (!g->host.disc_bytes) return g->boot.error = GC_BOOT_NO_DISC;
    g->boot.kind = GC_KIND_DISC;
    return GC_BOOT_OK;
}
u32 gc_dol_check(const u8 *dol, u32 bytes) {
    u32 n = 0;
    if (bytes < GC_DOL_HEADER_BYTES) return 0;
    for (u32 i = 0; i < 18u; ++i) {
        u32 offset = gc_be32(dol + 4u * i), size = gc_be32(dol + 0x90u + 4u * i);
        if (!size) continue;
        if (offset > bytes || size > bytes - offset) return 0;
        n++;
    }
    return n;
}
u32 gc_boot_dol(struct gc *g, const u8 *dol, u32 bytes) {
    u32 n = gc_dol_check(dol, bytes);
    gc_boot_machine(g);
    if (!n) return g->boot.error = GC_BOOT_DOL_HEADER;
    g->boot.kind = GC_KIND_DOL;
    g->boot.sections = n;
    g->boot.entry = gc_be32(dol + 0xE0u);
    g->cpu.pc = g->boot.entry;
    return GC_BOOT_OK;
}
u32 gc_boot_call(struct gc *g, u32 address, u32 r3, u32 r4, u32 r5, u32 most, u32 *result) {
    (void)address;
    (void)r4;
    (void)r5;
    (void)most;
    (void)g;
    *result = r3;
    return GC_BOOT_OK;
}
