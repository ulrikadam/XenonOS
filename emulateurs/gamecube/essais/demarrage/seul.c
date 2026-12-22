/* GC.XOA (GPL-2.0): a private bench for src/boot.c before the devices exist: stand-ins for mem.c, hw.c and vi.c. */
/*
 * Never part of GC.XOA, never in src/. Built by essais/demarrage/seul.py with the real bench's doors (essais/banc.py),
 * src/boot.c and the real processor (src/gekko.c) while src/mem.c, hw.c or vi.c are not all written yet. Every
 * function of gc.h those files give, doing the least:
 *   - the bus is MEM1 alone (any other physical address reads 0, a write there is dropped), the gather pipe drops
 *     what it is given;
 *   - no device exists: nothing is ever advanced, no interrupt is ever raised; gc_run and gc_run_frame run the
 *     processor alone (a field: 486 000 000 / 60 cycles);
 *   - gc_start and gc_reset set what gc.h says (the memories, the host, NTSC, a retail console, gc_cpu_reset).
 * With SEUL_MINI (essai_demarrage.py --seul --mini), a small interpreter of a few dozen Gekko instructions stands in
 * for gekko.c too: the real meaning of the BATs (BEPI, BL, Vs/Vp, BRPN, PP), the exceptions DSI, ISI, program and
 * system call (SRR0, SRR1, the vector, counted), rfi and the host calls; a branch to itself makes time jump to the
 * run's end; no page table. */
#include "gc.h"

#define FIELD_CYCLES 8100000u

/* ---------------------------------------------------------------- the bus: MEM1 alone */
u32 gc_read8(struct gc *g, u32 physical) { const u8 *p = gc_mem1(g, physical, 1); return p ? p[0] : 0u; }
u32 gc_read16(struct gc *g, u32 physical) { const u8 *p = gc_mem1(g, physical, 2); return p ? gc_be16(p) : 0u; }
u32 gc_read32(struct gc *g, u32 physical) { const u8 *p = gc_mem1(g, physical, 4); return p ? gc_be32(p) : 0u; }
u64 gc_read64(struct gc *g, u32 physical) { return ((u64)gc_read32(g, physical) << 32) | gc_read32(g, physical + 4u); }
void gc_write8(struct gc *g, u32 physical, u32 value) { u8 *p = gc_mem1(g, physical, 1); if (p) p[0] = (u8)value; }
void gc_write16(struct gc *g, u32 physical, u32 value) { u8 *p = gc_mem1(g, physical, 2); if (p) gc_put_be16(p, value); }
void gc_write32(struct gc *g, u32 physical, u32 value) { u8 *p = gc_mem1(g, physical, 4); if (p) gc_put_be32(p, value); }
void gc_write64(struct gc *g, u32 physical, u64 value) {
    gc_write32(g, physical, (u32)(value >> 32));
    gc_write32(g, physical + 4u, (u32)value);
}
void gc_wgp_write(struct gc *g, u32 value, u32 bytes) { (void)g; (void)value; (void)bytes; }
void gc_wgp_reset(struct gc *g) { (void)g; }
u32 gc_wgp_pending(const struct gc *g) { (void)g; return 0; }

/* ---------------------------------------------------------------- the machine's time: the processor alone */
void gc_start(struct gc *g, u8 *mem1, u8 *aram, const struct gc_host *host) {
    g->mem1 = mem1;
    g->aram = aram;
    g->host = *host;
    g->config.tv_mode = GC_TV_NTSC;
    g->config.force_tv = 0;
    g->config.language = 0;
    g->config.time_2000 = 0;
    g->config.console_type = GC_CONSOLE_RETAIL;
    gc_reset(g);
}
void gc_reset(struct gc *g) {
    gc_cpu_reset(g);
    if (!g->config.console_type) g->config.console_type = GC_CONSOLE_RETAIL;
    g->irq = 0;
    g->synced = g->cpu.cycles;
}
u32 gc_run_frame(struct gc *g) {
    gc_cpu_run(g, FIELD_CYCLES);
    g->synced = g->cpu.cycles;
    return g->cpu.stopped ? 0u : 1u;
}
void gc_run(struct gc *g, u32 cycles) { gc_cpu_run(g, cycles); g->synced = g->cpu.cycles; }
void gc_sync(struct gc *g) { g->synced = g->cpu.cycles; }
u32 gc_next(const struct gc *g) { (void)g; return FIELD_CYCLES; }
void gc_pi_set(struct gc *g, u32 bits, u32 on) { (void)g; (void)bits; (void)on; }

/* ---------------------------------------------------------------- the devices: none */
#define NOTHING_READ(name) u32 name(struct gc *g, u32 offset) { (void)g; (void)offset; return 0; }
#define NOTHING_WRITE16(name) void name(struct gc *g, u32 offset, u32 value) { (void)g; (void)offset; (void)value; }
#define NOTHING_WRITE32(name) void name(struct gc *g, u32 offset, u32 value, u32 mask) { (void)g; (void)offset; (void)value; (void)mask; }
#define NOTHING_RESET(name) void name(struct gc *g) { (void)g; }
#define NOTHING_ADVANCE(name) void name(struct gc *g, u32 cycles) { (void)g; (void)cycles; }
#define NOTHING_NEXT(name) u32 name(const struct gc *g) { (void)g; return 0xFFFFFFFFu; }
NOTHING_RESET(gc_pi_reset) NOTHING_READ(gc_pi_read32) NOTHING_WRITE32(gc_pi_write32)
NOTHING_RESET(gc_mi_reset) NOTHING_READ(gc_mi_read16) NOTHING_WRITE16(gc_mi_write16)
NOTHING_RESET(gc_dsp_reset) NOTHING_READ(gc_dsp_read16) NOTHING_WRITE16(gc_dsp_write16)
NOTHING_ADVANCE(gc_dsp_advance) NOTHING_NEXT(gc_dsp_next)
NOTHING_RESET(gc_ai_reset) NOTHING_READ(gc_ai_read32) NOTHING_WRITE32(gc_ai_write32)
NOTHING_ADVANCE(gc_ai_advance) NOTHING_NEXT(gc_ai_next)
u32 gc_ai_take(struct gc *g, s16 *out, u32 most) { (void)g; (void)out; (void)most; return 0; }
u32 gc_ai_rate(const struct gc *g) { (void)g; return 32000u; }
NOTHING_RESET(gc_di_reset) NOTHING_READ(gc_di_read32) NOTHING_WRITE32(gc_di_write32)
NOTHING_ADVANCE(gc_di_advance) NOTHING_NEXT(gc_di_next)
NOTHING_RESET(gc_si_reset) NOTHING_READ(gc_si_read32) NOTHING_WRITE32(gc_si_write32)
NOTHING_ADVANCE(gc_si_advance) NOTHING_NEXT(gc_si_next) NOTHING_RESET(gc_si_field)
NOTHING_RESET(gc_exi_reset) NOTHING_READ(gc_exi_read32) NOTHING_WRITE32(gc_exi_write32)
NOTHING_ADVANCE(gc_exi_advance) NOTHING_NEXT(gc_exi_next) NOTHING_RESET(gc_sram_sum)
NOTHING_RESET(gc_gx_reset) NOTHING_READ(gc_cp_read16) NOTHING_WRITE16(gc_cp_write16)
NOTHING_READ(gc_pe_read16) NOTHING_WRITE16(gc_pe_write16)
void gc_fifo_burst(struct gc *g, const u8 *burst) { (void)g; (void)burst; }
void gc_gx_feed(struct gc *g, const u8 *bytes, u32 n) { (void)g; (void)bytes; (void)n; }
void gc_gx_list(struct gc *g, u32 physical, u32 bytes) { (void)g; (void)physical; (void)bytes; }
u32 gc_gx_vertex_bytes(const struct gc *g, u32 vat) { (void)g; (void)vat; return 0; }
NOTHING_RESET(gc_vi_reset) NOTHING_READ(gc_vi_read16) NOTHING_WRITE16(gc_vi_write16)
NOTHING_ADVANCE(gc_vi_advance) NOTHING_NEXT(gc_vi_next)
u32 gc_vi_field_cycles(const struct gc *g) { (void)g; return FIELD_CYCLES; }
u32 gc_vi_picture(const struct gc *g, struct gc_picture *p) { (void)g; (void)p; return 0; }
void gc_vi_row(const struct gc *g, const struct gc_picture *p, u32 y, u32 *out, u32 order) {
    (void)g; (void)p; (void)y; (void)out; (void)order;
}

#ifdef SEUL_MINI
/* ---------------------------------------------------------------- the small stand-in processor */
void gc_cpu_changed(struct gc *g) { (void)g; }

void gc_cpu_reset(struct gc *g) {
    struct gc_cpu *c = &g->cpu;
    u32 on = c->hostcalls_on;
    u8 *bytes = (u8 *)c;
    for (u32 i = 0; i < (u32)sizeof *c; ++i) bytes[i] = 0;
    c->hostcalls_on = on;
    c->msr = GC_MSR_IP;
    c->pc = 0xFFF00100u;
    c->spr[GC_SPR_PVR] = GC_PVR_GEKKO;
}

void gc_cpu_exception(struct gc *g, u32 code) {
    struct gc_cpu *c = &g->cpu;
    u32 vector = code & GC_EXC_VECTOR;
    c->spr[GC_SPR_SRR0] = c->pc;
    c->spr[GC_SPR_SRR1] = (c->msr & GC_MSR_SAVED) | (code & ~GC_EXC_VECTOR);
    c->msr &= GC_MSR_ME | GC_MSR_IP | GC_MSR_ILE;
    c->pc = (c->msr & GC_MSR_IP ? 0xFFF00000u : 0u) | vector;
    c->exceptions++;
    c->last_exception = vector;
    c->last_exception_pc = c->spr[GC_SPR_SRR0];
}

/* The BATs as the 750 reads them: 1 and *physical, or 0 (no BAT: this stand-in has no page table). */
static u32 bats(struct gc *g, u32 address, u32 data, u32 store, u32 *physical) {
    struct gc_cpu *c = &g->cpu;
    u32 first = data ? GC_SPR_DBAT0U : GC_SPR_IBAT0U;
    if (!(c->msr & (data ? GC_MSR_DR : GC_MSR_IR))) {
        *physical = address;
        return 1;
    }
    for (u32 i = 0; i < 4u; ++i) {
        u32 upper = c->spr[first + 2u * i], lower = c->spr[first + 2u * i + 1u];
        u32 valid = (c->msr & GC_MSR_PR) ? (upper & 1u) : (upper & 2u);
        u32 mask = 0xFFFE0000u & ~(((upper >> 2) & 0x7FFu) << 17);
        if (!valid || (address & mask) != (upper & mask)) continue;
        if ((lower & 3u) == 0 || (store && (lower & 1u))) return 0;     /* no access, or read only */
        *physical = (lower & mask) | (address & ~mask);
        return 1;
    }
    return 0;
}

u32 gc_cpu_translate(struct gc *g, u32 address, u32 data, u32 *physical) { return bats(g, address, data, 0, physical); }
u64 gc_cpu_timebase(struct gc *g) { return g->cpu.cycles / GC_CYCLES_PER_TICK; }
u32 gc_cpu_fp(struct gc *g, u32 instruction) { (void)g; (void)instruction; return GC_EXC_PROGRAM | GC_SRR1_ILLEGAL; }

u32 gc_cpu_load(struct gc *g, u32 address, u32 bytes, u64 *value) {
    u32 physical;
    if (!bats(g, address, 1, 0, &physical)) {
        g->cpu.spr[GC_SPR_DAR] = address;
        g->cpu.spr[GC_SPR_DSISR] = GC_DSISR_NOT_FOUND;
        return GC_EXC_DSI;
    }
    *value = bytes == 8u ? gc_read64(g, physical) : bytes == 4u ? gc_read32(g, physical)
           : bytes == 2u ? gc_read16(g, physical) : gc_read8(g, physical);
    return 0;
}

u32 gc_cpu_store(struct gc *g, u32 address, u32 bytes, u64 value) {
    u32 physical;
    if (!bats(g, address, 1, 1, &physical)) {
        g->cpu.spr[GC_SPR_DAR] = address;
        g->cpu.spr[GC_SPR_DSISR] = GC_DSISR_NOT_FOUND | GC_DSISR_STORE;
        return GC_EXC_DSI;
    }
    if (bytes == 8u) gc_write64(g, physical, value);
    else if (bytes == 4u) gc_write32(g, physical, (u32)value);
    else if (bytes == 2u) gc_write16(g, physical, (u32)value);
    else gc_write8(g, physical, (u32)value);
    return 0;
}

static void compare(struct gc_cpu *c, u32 field, u32 less, u32 more) {
    u32 v = (less ? 8u : more ? 4u : 2u) | ((c->xer >> 31) & 1u), shift = 28u - 4u * field;
    c->cr = (c->cr & ~(0xFu << shift)) | (v << shift);
}

static u32 branch_taken(struct gc_cpu *c, u32 bo, u32 bi) {
    u32 counter = 1, condition = 1;
    if (!(bo & 4u)) {
        c->ctr--;
        counter = (c->ctr != 0) ^ ((bo >> 1) & 1u);
    }
    if (!(bo & 16u)) condition = ((c->cr >> (31u - bi)) & 1u) == ((bo >> 3) & 1u);
    return counter && condition;
}

static u32 rotl(u32 v, u32 n) { n &= 31u; return n ? (v << n) | (v >> (32u - n)) : v; }

static u32 mask(u32 mb, u32 me) {
    u32 m = (0xFFFFFFFFu >> mb) & (0xFFFFFFFFu << (31u - me));
    return mb <= me ? m : (0xFFFFFFFFu >> mb) | (0xFFFFFFFFu << (31u - me));
}

static u32 *spr_at(struct gc_cpu *c, u32 n) {
    return n == GC_SPR_LR ? &c->lr : n == GC_SPR_CTR ? &c->ctr : n == GC_SPR_XER ? &c->xer : &c->spr[n & 1023u];
}

/* One instruction: 0, or the exception to take (its SRR0 the instruction, or the next one for sc). */
static u32 step(struct gc *g, u32 *next_out) {
    struct gc_cpu *c = &g->cpu;
    u32 pc = c->pc, physical, in, op, d, a, b, next = pc + 4u, ea, xo;
    u64 v = 0;
    c->cycles++;
    c->instructions++;
    if (!bats(g, pc, 0, 0, &physical)) return GC_EXC_ISI | GC_SRR1_NOT_FOUND;
    in = gc_read32(g, physical);
    op = in >> 26;
    d = (in >> 21) & 31u;
    a = (in >> 16) & 31u;
    b = (in >> 11) & 31u;
    xo = (in >> 1) & 1023u;
    ea = (a ? c->gpr[a] : 0u) + (u32)(s32)(s16)(in & 0xFFFFu);
    switch (op) {
    case 1:
        if (!c->hostcalls_on) return GC_EXC_PROGRAM | GC_SRR1_ILLEGAL;
        c->stopped = GC_STOP_HOSTCALL;
        c->hostcall = in & 0x03FFFFFFu;
        break;
    case 7: c->gpr[d] = c->gpr[a] * (u32)(s32)(s16)(in & 0xFFFFu); break;
    case 8: {                                           /* subfic */
        u32 imm = (u32)(s32)(s16)(in & 0xFFFFu);
        c->xer = (c->xer & ~0x20000000u) | (imm >= c->gpr[a] ? 0x20000000u : 0u);
        c->gpr[d] = imm - c->gpr[a];
        break;
    }
    case 10: compare(c, d >> 2, c->gpr[a] < (in & 0xFFFFu), c->gpr[a] > (in & 0xFFFFu)); break;
    case 11: compare(c, d >> 2, (s32)c->gpr[a] < (s16)(in & 0xFFFFu), (s32)c->gpr[a] > (s16)(in & 0xFFFFu)); break;
    case 12: case 13: {                                 /* addic, addic. */
        u32 sum = c->gpr[a] + (u32)(s32)(s16)(in & 0xFFFFu);
        c->xer = (c->xer & ~0x20000000u) | (sum < c->gpr[a] ? 0x20000000u : 0u);
        c->gpr[d] = sum;
        if (op == 13u) compare(c, 0, (s32)sum < 0, (s32)sum > 0);
        break;
    }
    case 14: c->gpr[d] = ea; break;
    case 15: c->gpr[d] = (a ? c->gpr[a] : 0u) + (in << 16); break;
    case 16:
        if (branch_taken(c, d, a)) next = ((in & 2u) ? 0u : pc) + (u32)(s32)(s16)(in & 0xFFFCu);
        if (in & 1u) c->lr = pc + 4u;
        break;
    case 17: *next_out = pc + 4u; return GC_EXC_SYSCALL;
    case 18:
        if (in == 0x48000000u) {                        /* b . : time jumps to the run's end */
            if ((s32)(c->end - c->cycles) > 0) {
                c->idle += c->end - c->cycles;
                c->cycles = c->end;
            }
            next = pc;
            break;
        }
        next = ((in & 2u) ? 0u : pc) + (((in & 0x03FFFFFCu) ^ 0x02000000u) - 0x02000000u);
        if (in & 1u) c->lr = pc + 4u;
        break;
    case 19:
        switch (xo) {
        case 16: {
            u32 to = c->lr;
            if (branch_taken(c, d, a)) next = to & ~3u;
            if (in & 1u) c->lr = pc + 4u;
            break;
        }
        case 528:
            if (branch_taken(c, d | 4u, a)) next = c->ctr & ~3u;
            if (in & 1u) c->lr = pc + 4u;
            break;
        case 50:
            c->msr = (c->msr & ~GC_MSR_SAVED) | (c->spr[GC_SPR_SRR1] & GC_MSR_SAVED);
            next = c->spr[GC_SPR_SRR0] & ~3u;
            break;
        case 150: break;                                /* isync */
        default: return GC_EXC_PROGRAM | GC_SRR1_ILLEGAL;
        }
        break;
    case 20: {                                          /* rlwimi */
        u32 m = mask((in >> 6) & 31u, (in >> 1) & 31u);
        c->gpr[a] = (rotl(c->gpr[d], b) & m) | (c->gpr[a] & ~m);
        break;
    }
    case 21: c->gpr[a] = rotl(c->gpr[d], b) & mask((in >> 6) & 31u, (in >> 1) & 31u); break;
    case 24: c->gpr[a] = c->gpr[d] | (in & 0xFFFFu); break;
    case 25: c->gpr[a] = c->gpr[d] | (in << 16); break;
    case 28:
        c->gpr[a] = c->gpr[d] & (in & 0xFFFFu);
        compare(c, 0, (s32)c->gpr[a] < 0, (s32)c->gpr[a] > 0);
        break;
    case 31:
        switch (xo) {
        case 0: compare(c, d >> 2, (s32)c->gpr[a] < (s32)c->gpr[b], (s32)c->gpr[a] > (s32)c->gpr[b]); break;
        case 32: compare(c, d >> 2, c->gpr[a] < c->gpr[b], c->gpr[a] > c->gpr[b]); break;
        case 40: c->gpr[d] = c->gpr[b] - c->gpr[a]; break;
        case 266: c->gpr[d] = c->gpr[a] + c->gpr[b]; break;
        case 235: c->gpr[d] = c->gpr[a] * c->gpr[b]; break;
        case 444: c->gpr[a] = c->gpr[d] | c->gpr[b]; break;
        case 28: c->gpr[a] = c->gpr[d] & c->gpr[b]; break;
        case 60: c->gpr[a] = c->gpr[d] & ~c->gpr[b]; break;
        case 124: c->gpr[a] = ~(c->gpr[d] | c->gpr[b]); break;
        case 316: c->gpr[a] = c->gpr[d] ^ c->gpr[b]; break;
        case 104: c->gpr[d] = 0u - c->gpr[a]; break;
        case 11: c->gpr[d] = (u32)(((u64)c->gpr[a] * c->gpr[b]) >> 32); break;
        case 459: c->gpr[d] = c->gpr[b] ? c->gpr[a] / c->gpr[b] : 0u; break;
        case 24: c->gpr[a] = (c->gpr[b] & 32u) ? 0u : c->gpr[d] << (c->gpr[b] & 31u); break;
        case 536: c->gpr[a] = (c->gpr[b] & 32u) ? 0u : c->gpr[d] >> (c->gpr[b] & 31u); break;
        case 824: c->gpr[a] = (u32)((s32)c->gpr[d] >> b); break;           /* srawi (CA not kept) */
        case 954: c->gpr[a] = (u32)(s32)(s8)c->gpr[d]; break;
        case 922: c->gpr[a] = (u32)(s32)(s16)c->gpr[d]; break;
        case 83: c->gpr[d] = c->msr; break;
        case 146: c->msr = c->gpr[d]; break;
        case 339: c->gpr[d] = *spr_at(c, a | (b << 5)); break;
        case 467: *spr_at(c, a | (b << 5)) = c->gpr[d]; break;
        case 598: case 86: case 54: case 982: break;    /* sync, dcbf, dcbst, icbi */
        case 23: case 87: case 279: {                   /* lwzx, lbzx, lhzx */
            u32 e = gc_cpu_load(g, (a ? c->gpr[a] : 0u) + c->gpr[b], xo == 23u ? 4u : xo == 87u ? 1u : 2u, &v);
            if (e) return e;
            c->gpr[d] = (u32)v;
            break;
        }
        case 151: case 215: case 407: {                 /* stwx, stbx, sthx */
            u32 e = gc_cpu_store(g, (a ? c->gpr[a] : 0u) + c->gpr[b], xo == 151u ? 4u : xo == 215u ? 1u : 2u, c->gpr[d]);
            if (e) return e;
            break;
        }
        default: return GC_EXC_PROGRAM | GC_SRR1_ILLEGAL;
        }
        break;
    case 32: case 33: case 34: case 35: case 40: case 41: {
        u32 e = gc_cpu_load(g, ea, op >= 40u ? 2u : op >= 34u ? 1u : 4u, &v);
        if (e) return e;
        c->gpr[d] = (u32)v;
        if (op & 1u) c->gpr[a] = ea;
        break;
    }
    case 36: case 37: case 38: case 39: case 44: case 45: {
        u32 e = gc_cpu_store(g, ea, op >= 44u ? 2u : op >= 38u ? 1u : 4u, c->gpr[d]);
        if (e) return e;
        if (op & 1u) c->gpr[a] = ea;
        break;
    }
    default:
        return GC_EXC_PROGRAM | GC_SRR1_ILLEGAL;
    }
    *next_out = next;
    return 0;
}

void gc_cpu_run(struct gc *g, u32 cycles) {
    struct gc_cpu *c = &g->cpu;
    if (c->stopped) return;
    c->end = c->cycles + cycles;
    while ((s32)(c->end - c->cycles) > 0 && !c->stopped) {
        u32 next = c->pc + 4u, e = step(g, &next);
        if (e) {
            if ((e & GC_EXC_VECTOR) == GC_EXC_SYSCALL) c->pc = next;
            gc_cpu_exception(g, e);
        } else {
            c->pc = next;
        }
    }
}
#endif
