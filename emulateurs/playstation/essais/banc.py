"""PS1.XOA: the whole machine built for the PC, for the trials (essai_cpu.py, essai_gpu.py, essai_gte.py,
essai_bios.py). The core (src/*.c) and a few doors into it, as a library loaded with ctypes."""
import ctypes
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
OUT = ROOT / "build"
OUT.mkdir(exist_ok=True)

DOORS = r'''
#include <stdio.h>
#include <stdlib.h>
#include "ps1.h"
static struct ps1 machine;
static u8 ram[PS1_RAM_BYTES], bios[PS1_BIOS_BYTES], sound[PS1_SOUND_BYTES];
static u16 vram[PS1_VRAM_WORDS];
static FILE *disc;
static u32 disc_raw;                    /* 2352 bytes a sector in the file (else 2048: the data alone). */
#define OUT __declspec(dllexport)

static u32 disc_read(void *host, u32 lba, u8 *sector) {
    (void)host;
    if (!disc) return 0;
    if (disc_raw) {
        if (fseek(disc, (long)lba * 2352L, SEEK_SET)) return 0;
        return fread(sector, 1, 2352, disc) == 2352;
    }
    for (u32 i = 0; i < 2352u; ++i) sector[i] = 0;
    for (u32 i = 1; i < 11u; ++i) sector[i] = 0xff;     /* The sector's mark, its place, mode 2, form 1. */
    {
        u32 at = lba + 150u, m = at / 4500u, s = (at / 75u) % 60u, f = at % 75u;
        sector[12] = (u8)(((m / 10u) << 4) | (m % 10u));
        sector[13] = (u8)(((s / 10u) << 4) | (s % 10u));
        sector[14] = (u8)(((f / 10u) << 4) | (f % 10u));
        sector[15] = 2;
        sector[18] = sector[22] = 0x08;
    }
    if (fseek(disc, (long)lba * 2048L, SEEK_SET)) return 0;
    return fread(sector + 24, 1, 2048, disc) == 2048;
}

OUT void m_start(u32 trial) {
    for (u32 i = 0; i < PS1_RAM_BYTES; ++i) ram[i] = 0;
    for (u32 i = 0; i < PS1_VRAM_WORDS; ++i) vram[i] = 0;
    ps1_start(&machine, ram, bios, vram, sound);
    machine.post_stops = trial;
}
OUT void m_bios(const u8 *data, u32 n) { for (u32 i = 0; i < n && i < PS1_BIOS_BYTES; ++i) bios[i] = data[i]; }
OUT void m_reset(void) { ps1_reset(&machine); }
OUT u32 m_disc(const char *path, u32 raw, u32 sectors, u32 region) {
    if (disc) fclose(disc);
    disc = path ? fopen(path, "rb") : 0;
    disc_raw = raw;
    machine.disc.present = disc != 0;
    machine.disc.sectors = sectors;
    machine.disc.tracks = 1;
    machine.disc.track_start[1] = 0;
    machine.disc.region = (u8)region;
    machine.disc.read = disc_read;
    return disc != 0;
}
OUT void m_put(u32 address, const u8 *data, u32 n) { for (u32 i = 0; i < n; ++i) ps1_write8(&machine, address + i, data[i]); }
OUT void m_go(u32 pc, u32 gp, u32 sp) { ps1_cpu_start_at(&machine, pc, gp, sp); }
OUT u32 m_run(u32 cycles) { ps1_cpu_run(&machine, cycles); return machine.cpu.stopped; }
OUT u32 m_run_all(u32 cycles) { ps1_run(&machine, cycles); return machine.cpu.stopped; }
OUT u32 m_frame(void) { return ps1_run_frame(&machine); }
OUT void m_spin_off(u32 off) { machine.spin_off = off; }       /* 1: every waiting loop turned, as before. */
OUT u32 m_spun(u32 what) { return what ? machine.cpu.spun : machine.cpu.spins; }
OUT u32 m_spin_loop(u32 b, u32 t) { return ps1_spin_loop(&machine, b, t); }
OUT u32 m_spin_state(u32 what) { return what == 0 ? machine.cpu.spin_b : what == 1 ? machine.cpu.io_seen : machine.spin_off; }
OUT u32 m_exe(const u8 *file, u32 n) { return ps1_load_exe(&machine, file, n); }
OUT u32 m_reg(u32 i) { return machine.cpu.r[i]; }
OUT void m_set(u32 i, u32 v) { machine.cpu.r[i] = v; }
OUT u32 m_pc(void) { return machine.cpu.pc; }
OUT u32 m_cop0(u32 i) { return machine.cpu.cop0[i]; }
OUT u32 m_word(u32 address) { return ps1_read32(&machine, address); }
OUT u32 m_cycles(void) { return machine.cpu.cycles; }
OUT void m_interrupt(u32 line) { ps1_interrupt(&machine, line); }
OUT u32 m_unknown(void) { return machine.unknown_reads + machine.unknown_writes; }
OUT u32 m_unknown_last(void) { return machine.unknown_last; }
OUT const char *m_tty(void) { return machine.tty; }
OUT u32 m_tty_total(void) { return machine.tty_total; }
OUT const u16 *m_vram(void) { return vram; }
OUT const u8 *m_ram(void) { return ram; }
OUT void m_display(u32 *five) { ps1_gpu_display(&machine, five, five + 1, five + 2, five + 3, five + 4); }
OUT void m_gp0(u32 word) { ps1_gpu_gp0(&machine, word); }
OUT void m_gp1(u32 word) { ps1_gpu_gp1(&machine, word); }
OUT u32 m_gpuread(void) { return ps1_gpu_read(&machine); }
OUT u32 m_gpustat(void) { return ps1_gpu_status(&machine); }
OUT void m_buttons(u32 pad, u32 held) { machine.sio.buttons[pad & 1u] = held; }
OUT u32 m_sound(s16 *out, u32 most) { return ps1_spu_take(&machine, out, most); }      /* The sound made since. */
/* The translated processor (rec.c), run by the model of the console's processor (ppc_sim.c). */
static u8 *rec_memory;
OUT u32 m_rec(u32 megabytes) {
    if (!rec_memory) rec_memory = malloc(32u << 20);
    if (megabytes > 32u) megabytes = 32u;
    return ps1_rec_start(&machine, rec_memory, megabytes << 20);
}
OUT void m_rec_off(void) { machine.rec = 0; machine.code_words = 0; }
OUT u32 m_rec_run(u32 cycles) { ps1_rec_run(&machine, cycles); return machine.cpu.stopped; }
OUT void m_rec_counts(u32 *out) { ps1_rec_counts(&machine, out); }
u64 ppc_sim_executed(void);
OUT u64 m_sim_executed(void) { return ppc_sim_executed(); }
OUT void m_cop0_set(u32 i, u32 v) { machine.cpu.cop0[i & 31u] = v; }
/* The processor's state, for the comparisons: r0-r31, hi, lo, pc, next_pc, branch, load_reg, load_value, cycles,
 * SR, CAUSE, EPC, BADVADDR, then the geometry engine's 64 registers. */
OUT void m_cpu_state(u32 *out) {
    const struct ps1_cpu *c = &machine.cpu;
    for (u32 i = 0; i < 32u; ++i) out[i] = c->r[i];
    out[32] = c->hi; out[33] = c->lo; out[34] = c->pc; out[35] = c->next_pc; out[36] = c->branch;
    out[37] = c->load_reg; out[38] = c->load_value; out[39] = c->cycles;
    out[40] = c->cop0[COP0_SR]; out[41] = c->cop0[COP0_CAUSE]; out[42] = c->cop0[COP0_EPC]; out[43] = c->cop0[COP0_BADVADDR];
    for (u32 i = 0; i < 32u; ++i) { out[44u + i] = c->cop2d[i]; out[76u + i] = c->cop2c[i]; }
}
OUT const u8 *m_scratch(void) { return machine.scratch; }
/* Counts, for the trials: 0 frames, 1 shapes drawn, 2 geometry commands, 3 disc commands, 4 sectors read,
 * 5 interrupts asked, 6 interrupts let through, 7 the POST port, 8 the scanline. */
OUT u32 m_count(u32 what) {
    switch (what) {
    case 0: return machine.frame;
    case 1: return machine.gpu.drawn;
    case 2: return machine.cpu.gte_commands;
    case 3: return machine.cdrom.commands;
    case 4: return machine.cdrom.sectors_read;
    case 5: return machine.i_stat;
    case 6: return machine.i_mask;
    case 7: return machine.post;
    case 8: return machine.line;
    default: return 0;
    }
}
/* The picture drawn by several threads (port/PS1), on one thread here: `bands` copies replay what is kept, one
 * after the other (order 0), the last first (1), or a word each in turn (2), so that one depending on another shows. */
static struct ps1_gpu copies[8];
static u32 copies_n, flush_order, flushes;
static u32 queue_words[1u << 18];
/* Order 3, as PS1.XOA since its picture drawn while the next is computed: the picture's end hands its words over
 * (kept here) and goes on; they are drawn first at the next time something must be drawn (m_flush_wait at the end). */
static u32 kept_words[1u << 18], kept_n, at_end;
static void replay_kept(void) {
    for (u32 k = 0; k < copies_n; ++k) ps1_gpu_replay(&copies[k], kept_words, kept_n);
    kept_n = 0;
}
static void band_flush(void *host) {
    const struct ps1_gpu *g = &machine.gpu;
    (void)host;
    if (!g->queued && !kept_n) return;                  /* (Asked even with nothing kept: src/gpu.c, flush.) */
    flushes++;
    if (flush_order == 3u) {
        if (kept_n) replay_kept();
        if (at_end) {
            for (u32 i = 0; i < g->queued; ++i) kept_words[i] = g->queue[i];
            kept_n = g->queued;
            return;
        }
        for (u32 k = 0; k < copies_n; ++k) ps1_gpu_replay(&copies[k], g->queue, g->queued);
        return;
    }
    if (flush_order == 2u) {
        for (u32 i = 0; i < g->queued; ++i)
            for (u32 k = 0; k < copies_n; ++k) ps1_gpu_replay(&copies[k], g->queue + i, 1);
    } else {
        for (u32 n = 0; n < copies_n; ++n) {
            u32 k = flush_order == 1u ? copies_n - 1u - n : n;
            ps1_gpu_replay(&copies[k], g->queue, g->queued);
        }
    }
}
OUT void m_defer(u32 bands, u32 order) {
    copies_n = bands > 8u ? 8u : bands;
    flush_order = order;
    for (u32 k = 0; k < copies_n; ++k) ps1_gpu_band(&machine, &copies[k], k, copies_n);
    machine.gpu.queue = queue_words;
    machine.gpu.queue_most = sizeof(queue_words) / 4u;
    machine.gpu.queued = machine.gpu.dirty = 0;
    machine.gpu.flush = band_flush;
    machine.gpu.host = 0;
    machine.gpu.defer = 1;
}
OUT void m_flush(void) { ps1_gpu_flush(&machine); }
OUT void m_flush_end(void) { at_end = 1; ps1_gpu_flush(&machine); at_end = 0; }
OUT void m_flush_wait(void) { if (kept_n) replay_kept(); }
OUT void m_undefer(void) { machine.gpu.defer = 0; machine.gpu.queued = 0; machine.gpu.bands = 0; flushes = 0; kept_n = 0; }
OUT u32 m_flushes(void) { return flushes; }
OUT void m_gte_set(u32 control, u32 reg, u32 value) {
    if (control) ps1_gte_set_control(&machine.cpu, reg, value);
    else ps1_gte_set_data(&machine.cpu, reg, value);
}
OUT u32 m_gte_get(u32 control, u32 reg) { return control ? ps1_gte_control(&machine.cpu, reg) : ps1_gte_data(&machine.cpu, reg); }
OUT void m_gte(u32 command) { ps1_gte_command(&machine.cpu, command); }
/* The disc drive, for a trial that went wrong: 0-31 its last commands (oldest first), 32 the interrupt asked, 33 those let
 * through, 34 its state, 35 its mode, 36 answers waiting, 37 the head, 38 reading, 39 the command under way,
 * 40 where SetLoc said, 41-42 the data's size and how far it was read, 43 a sector not yet taken, 44 the wait for the
 * next sector, 45 the sectors read, 46 the XA sound sectors played. */
OUT u32 m_cd(u32 what) {
    const struct ps1_cdrom *d = &machine.cdrom;
    if (what < 32u) return d->commands > what ? d->trail[(d->commands > 32u ? d->commands + what : what) & 31u] : 0xffu;
    switch (what) {
    case 32: return d->irq_flag;
    case 33: return d->irq_enable;
    case 34: return d->stat;
    case 35: return d->mode;
    case 36: return d->queued;
    case 37: return d->head;
    case 38: return d->reading;
    case 40: return d->target;
    case 41: return d->data_size;
    case 42: return d->data_at;
    case 43: return d->sector_fresh;
    case 44: return d->read_wait;
    case 45: return d->sectors_read;
    case 46: return d->xa_sectors;
    default: return d->command;
    }
}
/* The memory card and the machine kept (sio.c, state.c; 18 December 2026). */
static u8 card_data[PS1_CARD_BYTES];
OUT u8 *m_card(u32 on) {
    if (on) ps1_card_format(card_data);
    machine.sio.card[0] = on ? card_data : 0;
    return card_data;
}
OUT u8 *m_card_now(void) { return card_data; }
OUT void m_sio_write(u32 address, u32 value) { ps1_sio_write(&machine, address, value); }
OUT u32 m_sio_read(u32 address) { return ps1_sio_read(&machine, address); }
OUT void m_sio_advance(u32 cycles) { ps1_sio_advance(&machine, cycles); }
/* 0 the exchange's step, 1 its device, 2 an acknowledgement to come, 3 the first card's flag, 4 sectors written. */
OUT u32 m_sio_state(u32 what) {
    const struct ps1_sio *s = &machine.sio;
    return what == 0 ? s->step : what == 1 ? s->device : what == 2 ? s->ack_wait : what == 3 ? s->card_flag[0] : s->written;
}
static u32 state_table[PS1_STATE_TABLE];
OUT u32 m_state_save(u8 *out, u32 room) { return ps1_state_save(&machine, out, room, state_table); }
OUT u32 m_state_load(const u8 *in, u32 bytes) { return ps1_state_load(&machine, in, bytes); }
OUT u32 m_pack(const u8 *in, u32 n, u8 *out, u32 room) { return ps1_pack(in, n, out, room, state_table); }
OUT u32 m_unpack(const u8 *in, u32 n, u8 *out, u32 room) { return ps1_unpack(in, n, out, room); }
OUT const u8 *m_sound_ram(void) { return sound; }
OUT u32 m_machine_bytes(void) { return (u32)sizeof(struct ps1); }
OUT void m_wipe(void) {                 /* Another machine: its three memories emptied (the BIOS stays). */
    for (u32 i = 0; i < PS1_RAM_BYTES; ++i) ram[i] = 0;
    for (u32 i = 0; i < PS1_VRAM_WORDS; ++i) vram[i] = 0;
    for (u32 i = 0; i < PS1_SOUND_BYTES; ++i) sound[i] = 0;
}
/* The film decoder (mdec.c, 18 December 2026): a word written or read where the processor would (its ports, the
 * transfers' registers), its transform alone, its counts, all it holds. */
OUT void m_poke32(u32 address, u32 value) { ps1_write32(&machine, address, value); }
OUT void m_mdec_write(u32 word) { ps1_write32(&machine, 0x1f801820u, word); }
OUT u32 m_mdec_read(void) { return ps1_read32(&machine, 0x1f801820u); }
OUT u32 m_mdec_status(void) { return ps1_read32(&machine, 0x1f801824u); }
OUT void m_mdec_control(u32 value) { ps1_write32(&machine, 0x1f801824u, value); }
OUT void m_mdec_idct(const s32 *in, s32 *out) { ps1_mdec_idct(&machine, in, out); }
/* 0 blocks decoded since the start, 1 where the last transfer in started, 2 its words, 3 the last command, 4 the
 * standard scale table recognised; (19 December 2026, the decoder at work) 5 a block begun, 6 the words in its FIFO
 * in, 7 the words waiting out, 8 the block being decoded, 9 the words taken of the first macroblock waiting, 10 its
 * transfers under way (bit 0: transfer 0, bit 1: transfer 1), 11 its parameter words still to come. Read from what it
 * holds, not through the ports (a port read marks the processor's loop: cpu.c). */
OUT u32 m_mdec_count(u32 what) {
    const struct ps1_mdec *m = &machine.mdec;
    switch (what) {
    case 0: return m->blocks;
    case 1: return m->in_from;
    case 2: return m->in_words;
    case 3: return m->command;
    case 4: return m->fast;
    case 5: return m->inside;
    case 6: return m->in_count;
    case 7: return m->out_count - m->taken;
    case 8: return m->block;
    case 10: return m->dma_on[0] | m->dma_on[1] << 1;
    case 11: return m->remaining;
    default: return m->taken;
    }
}
/* A port or the memory read or written as the processor would, a byte, a halfword or a word at a time. */
OUT void m_poke(u32 address, u32 value, u32 bytes) {
    if (bytes == 1u) ps1_write8(&machine, address, value);
    else if (bytes == 2u) ps1_write16(&machine, address, value);
    else ps1_write32(&machine, address, value);
}
OUT u32 m_peek(u32 address, u32 bytes) {
    return bytes == 1u ? ps1_read8(&machine, address) : bytes == 2u ? ps1_read16(&machine, address)
         : ps1_read32(&machine, address);
}
/* Its tables as kept: the two quantisation tables (128 bytes), then the scale table's 64 values (/ 8), low byte first. */
OUT void m_mdec_tables(u8 *out) {
    for (u32 i = 0; i < 128u; ++i) out[i] = machine.mdec.quant[i];
    for (u32 i = 0; i < 64u; ++i) put16(out + 128u + 2u * i, (u16)machine.mdec.scale[i]);
}
OUT const u8 *m_mdec_struct(void) { return (const u8 *)&machine.mdec; }
OUT u32 m_mdec_size(void) { return (u32)sizeof(machine.mdec); }
/* Its own rules, whatever a program did (essai_mdec.py, 19 December 2026): 0 when all hold, else a bit for each one
 * broken: 1 the FIFO in; 2 the words waiting, against the macroblocks they make; 4 those macroblocks (at most 128,
 * depths 0 to 3); 8 the block, the scale; 16 a table's place; 32 a value outside the columns marked; 64 the words taken
 * of the first macroblock; 128 the transfers (on 0 or 1, their address within the memory); 256 the parameters still
 * to come against the status' count; 512 what follows the decoder in the machine (the translator's pointers and a
 * setting the trial never sets: still 0). */
OUT u32 m_mdec_sane(void) {
    static const u32 size_of[4] = {8u, 16u, 192u, 128u};
    const struct ps1_mdec *m = &machine.mdec;
    u32 broken = 0, sum = 0;
    if (m->in_count > PS1_MDEC_IN || m->in_head >= PS1_MDEC_IN) broken |= 1u;
    for (u32 i = 0; i < m->kind_count && i < 256u; ++i) {
        u32 kind = m->kinds[(m->kind_head + i) & 255u];
        if (kind > 3u) broken |= 4u;
        sum += size_of[kind & 3u];
    }
    if (m->out_count > PS1_MDEC_OUT || m->out_head >= PS1_MDEC_OUT || sum != m->out_count) broken |= 2u;
    if (m->kind_count > PS1_MDEC_OUT / 8u || m->kind_head > 255u) broken |= 4u;
    if (m->block > 5u || m->q_scale > 63u) broken |= 8u;
    if (m->table_at > 128u) broken |= 16u;
    for (u32 i = 0; i < 64u; ++i) if (m->coef[i] && !((m->rows[i & 7u] >> (i >> 3)) & 1u)) broken |= 32u;
    for (u32 v = 0; v < 8u; ++v) for (u32 u = 0; u < 8u; ++u) if (((m->rows[v] >> u) & 1u) && !m->coef[v + 8u * u]) broken |= 32u;
    if (m->kind_count ? m->taken >= size_of[m->kinds[m->kind_head & 255u] & 3u] : (m->taken || m->out_count)) broken |= 64u;
    for (u32 n = 0; n < 2u; ++n) if (m->dma_on[n] > 1u || (m->dma_at[n] & ~0x1ffffcu)) broken |= 128u;
    if (m->remaining > 0xffffu || m->count > 0xffffu || (m->remaining && m->count != ((m->remaining - 1u) & 0xffffu)))
        broken |= 256u;
    if (machine.rec || machine.code_words || machine.spin_off) broken |= 512u;
    return broken;
}
/* Its speed: `n` words of compressed macroblocks at `from` in the memory, decoded `repeat` times as a game does
 * (transfer 1 started first, to `to`, then the command and transfer 0); the blocks decoded. */
OUT u32 m_mdec_bench(u32 command, u32 from, u32 n, u32 to, u32 repeat) {
    struct ps1 *p = &machine;
    u32 blocks = p->mdec.blocks;
    p->dma.dpcr |= 0x88u;
    for (u32 r = 0; r < repeat; ++r) {
        ps1_write32(p, 0x1f801088u, 0);                 /* (any transfer of the game's stopped first) */
        ps1_write32(p, 0x1f801098u, 0);
        ps1_write32(p, 0x1f801824u, 0x80000000u);
        ps1_write32(p, 0x1f801824u, 0x60000000u);
        ps1_write32(p, 0x1f801090u, to);
        ps1_write32(p, 0x1f801094u, (0x2000u << 16) | 32u);
        ps1_write32(p, 0x1f801098u, 0x01000200u);
        ps1_write32(p, 0x1f801820u, command);
        ps1_write32(p, 0x1f801080u, from);
        ps1_write32(p, 0x1f801084u, (n << 16) | 1u);
        ps1_write32(p, 0x1f801088u, 0x01000201u);
        ps1_write32(p, 0x1f801098u, 0);
    }
    return p->mdec.blocks - blocks;
}
'''


EXTRA = {
    "PS1_SPIN_DEBUG": "extern u32 ps1_spin_why[6];\nOUT u32 m_spin_why(u32 k) { return ps1_spin_why[k]; }\n","PS1_PROFILE": r'''
extern u32 ps1_profile[PS1_RAM_BYTES / 4u];
OUT u32 *m_profile(void) { return ps1_profile; }
extern u32 ps1_irq_counts[16], ps1_sound_reads[0x200], ps1_sound_writes[0x200];
OUT void m_profile_clear(void) {
    for (u32 i = 0; i < PS1_RAM_BYTES / 4u; ++i) ps1_profile[i] = 0;
    for (u32 i = 0; i < 16u; ++i) ps1_irq_counts[i] = 0;
    for (u32 i = 0; i < 0x200u; ++i) ps1_sound_reads[i] = ps1_sound_writes[i] = 0;
}
/* 0-15 interrupts by line, 0x100 + n the sound register n read, 0x400 + n written. */
OUT u32 m_profile_count(u32 what) {
    if (what < 16u) return ps1_irq_counts[what];
    if (what >= 0x100u && what < 0x300u) return ps1_sound_reads[what - 0x100u];
    if (what >= 0x400u && what < 0x600u) return ps1_sound_writes[what - 0x400u];
    return 0;
}
''', "PS1_TRACE_CD": r'''
extern u32 ps1_cd_trace[8192u * 4u], ps1_cd_traced;
OUT u32 *m_cd_trace(void) { return ps1_cd_trace; }
OUT u32 m_cd_traced(void) { return ps1_cd_traced; }
extern u32 ps1_spu_trace[4096u * 3u], ps1_spu_traced;
OUT u32 *m_spu_trace(void) { return ps1_spu_trace; }
OUT u32 m_spu_traced(void) { return ps1_spu_traced; }
'''}


def run(command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        sys.exit(" ".join(command[:3]) + " ...\n" + r.stderr)
    return r


def core(optimise="-O2", defines=(), name="banc", flags=()):
    """The machine as a library. Its doors take and give 32-bit numbers unless said here. `defines`: -D for the core
    (PS1_PROFILE: how many times each instruction ran, door m_profile), built then under its own `name`. `flags`: more
    for the compiler (essai_mdec.py: -fsanitize=undefined -fsanitize-trap=undefined, any undefined act stopping it),
    under its own `name` too."""
    (OUT / (name + ".c")).write_text(DOORS + "".join(EXTRA.get(d, "") for d in defines), encoding="utf-8")
    sources = sorted(str(p) for p in (ROOT / "src").glob("*.c"))
    run([ZIG, "cc", "-shared", optimise, "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", *flags, "-I",
         str(ROOT / "src"), *["-D" + d for d in defines], str(OUT / (name + ".c")), *sources, "-o",
         str(OUT / (name + ".dll"))])
    lib = ctypes.CDLL(str(OUT / (name + ".dll")))
    u32 = ctypes.c_uint32
    for name, args in {"m_start": 1, "m_reset": 0, "m_go": 3, "m_run": 1, "m_run_all": 1, "m_frame": 0, "m_reg": 1, "m_set": 2,
                       "m_pc": 0, "m_cop0": 1, "m_word": 1, "m_cycles": 0, "m_interrupt": 1, "m_unknown": 0, "m_unknown_last": 0,
                       "m_tty_total": 0, "m_gp0": 1, "m_gp1": 1, "m_gpuread": 0, "m_gpustat": 0, "m_buttons": 2, "m_count": 1,
                       "m_gte_set": 3, "m_gte_get": 2, "m_gte": 1, "m_cd": 1, "m_spun": 1, "m_spin_loop": 2, "m_spin_state": 1}.items():
        getattr(lib, name).argtypes = [u32] * args
        getattr(lib, name).restype = u32
    lib.m_bios.argtypes = [ctypes.c_char_p, u32]
    lib.m_put.argtypes = [u32, ctypes.c_char_p, u32]
    lib.m_exe.argtypes = [ctypes.c_char_p, u32]
    lib.m_exe.restype = u32
    lib.m_disc.argtypes = [ctypes.c_char_p, u32, u32, u32]
    lib.m_disc.restype = u32
    lib.m_tty.restype = ctypes.c_char_p
    lib.m_vram.restype = ctypes.POINTER(ctypes.c_uint16)
    lib.m_ram.restype = ctypes.POINTER(ctypes.c_uint8)
    lib.m_display.argtypes = [ctypes.POINTER(u32 * 5)]
    for name, args in {"m_rec": 1, "m_rec_run": 1, "m_cop0_set": 2}.items():
        getattr(lib, name).argtypes = [u32] * args
        getattr(lib, name).restype = u32
    lib.m_rec_off.restype = None
    lib.m_spin_off.argtypes = [u32]
    lib.m_spin_off.restype = None
    lib.m_rec_counts.argtypes = [ctypes.POINTER(u32 * 6)]
    lib.m_cpu_state.argtypes = [ctypes.POINTER(u32 * 108)]
    lib.m_sim_executed.restype = ctypes.c_uint64
    lib.m_scratch.restype = ctypes.POINTER(ctypes.c_uint8)
    # The memory card and the machine kept (18 December 2026).
    lib.m_card.argtypes = [u32]
    lib.m_card.restype = ctypes.POINTER(ctypes.c_uint8)
    lib.m_card_now.restype = ctypes.c_void_p
    lib.m_sio_write.argtypes = [u32, u32]
    lib.m_sio_write.restype = None
    lib.m_sio_advance.argtypes = [u32]
    lib.m_sio_advance.restype = None
    for name in ("m_sio_read", "m_sio_state"):
        getattr(lib, name).argtypes = [u32]
        getattr(lib, name).restype = u32
    for name, args in {"m_state_save": [ctypes.c_void_p, u32], "m_state_load": [ctypes.c_void_p, u32],
                       "m_pack": [ctypes.c_void_p, u32, ctypes.c_void_p, u32],
                       "m_unpack": [ctypes.c_void_p, u32, ctypes.c_void_p, u32]}.items():
        getattr(lib, name).argtypes = args
        getattr(lib, name).restype = u32
    lib.m_sound_ram.restype = ctypes.POINTER(ctypes.c_uint8)
    lib.m_machine_bytes.restype = u32
    lib.m_wipe.restype = None
    # The film decoder (18 December 2026).
    for name, args in {"m_poke32": 2, "m_mdec_write": 1, "m_mdec_control": 1, "m_poke": 3}.items():
        getattr(lib, name).argtypes = [u32] * args
        getattr(lib, name).restype = None
    lib.m_peek.argtypes = [u32, u32]
    lib.m_peek.restype = u32
    for name, args in {"m_mdec_read": 0, "m_mdec_status": 0, "m_mdec_count": 1, "m_mdec_size": 0, "m_mdec_bench": 5,
                       "m_mdec_sane": 0}.items():
        getattr(lib, name).argtypes = [u32] * args
        getattr(lib, name).restype = u32
    lib.m_mdec_idct.argtypes = [ctypes.POINTER(ctypes.c_int32 * 64), ctypes.POINTER(ctypes.c_int32 * 64)]
    lib.m_mdec_idct.restype = None
    lib.m_mdec_struct.restype = ctypes.c_void_p
    lib.m_mdec_tables.argtypes = [ctypes.c_void_p]
    lib.m_mdec_tables.restype = None
    return lib


def vram(lib):
    """The picture's memory as rows of 16-bit points (numpy, 512 by 1024)."""
    import numpy
    return numpy.ctypeslib.as_array(lib.m_vram(), shape=(512, 1024))


def picture(lib, whole=False):
    """What the screen shows (or the whole memory), as a Pillow image."""
    import numpy
    from PIL import Image
    v = vram(lib)
    five = (ctypes.c_uint32 * 5)()
    lib.m_display(ctypes.byref(five))
    x, y, w, h, deep = five
    if whole:
        x, y, w, h, deep = 0, 0, 1024, 512, 0
    rows = numpy.take(v, numpy.arange(y, y + h) % 512, axis=0)
    if deep:                                            # 24-bit: three bytes a point, a word and a half.
        raw = numpy.take(rows, numpy.arange(x, x + (w * 3 + 1) // 2) % 1024, axis=1).astype("<u2").tobytes()
        rgb = numpy.frombuffer(raw, dtype=numpy.uint8).reshape(h, -1)[:, :w * 3].reshape(h, w, 3)
        return Image.fromarray(rgb.copy(), "RGB")
    part = numpy.take(rows, numpy.arange(x, x + w) % 1024, axis=1)
    rgb = numpy.stack([(part & 31) << 3, ((part >> 5) & 31) << 3, ((part >> 10) & 31) << 3], axis=-1).astype(numpy.uint8)
    return Image.fromarray(rgb, "RGB")
