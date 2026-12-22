"""GC.XOA (GPL-2.0): the whole GameCube machine built for the PC, for the trials, as PS1.XOA's bench.

core(optimise='-O2', defines=(), name='banc') writes build/<name>.c (the doors below and a disc read from a
file), builds it with every src/*.c into build/<name>.dll with Zig, loads it with ctypes, types every door, and
returns the library. Inside: one machine (struct gc), its MEM1 (24 MiB) and ARAM (16 MiB), a picture kept for
m_row.

The doors. Every number is a 32-bit unsigned value unless said; "bytes" are Python bytes (c_char_p), "out" a
writable ctypes buffer (create_string_buffer, an array, byref).
  m_start()                          a new machine: MEM1 and ARAM zeroed, struct gc zeroed, gc_start with no disc
                                     (the file reader as disc_read, disc_bytes 0, no pads_read, no clock, a
                                     boot_wait that counts); then
                                     host calls allowed (cpu.hostcalls_on = 1). Its config is gc_start's: NTSC,
                                     language 0, time 0, a retail console.
  m_config(tv, force_tv, language, time_2000)   config's four fields, then gc_reset (host calls stay allowed)
  m_reset()                          gc_reset; cpu.hostcalls_on kept as it was
  m_put(physical, bytes, n), m_get(physical, out, n)    gc_write8 / gc_read8 for each byte (devices included)
  m_load(physical, bytes, n), m_save(physical, out, n)  straight into / out of MEM1 (outside: dropped, zeros)
  m_read(physical, size), m_write(physical, value, size)   gc_read8/16/32, gc_write8/16/32 (size 1, 2, 4)
  m_go(pc, msr)                      cpu.pc, cpu.msr, cpu.stopped = 0, gc_cpu_changed
  m_ipl()                            gc_boot_machine (what the IPL leaves)
  m_run(cycles)                      gc_cpu_run alone; returns cpu.stopped
  m_run_all(cycles)                  gc_run (devices too); returns cpu.stopped
  m_frame()                          gc_run_frame: to the next field; 0 when a host call stopped it
  m_continue()                       cpu.stopped = 0
  m_gpr(i), m_set_gpr(i, v)          r0-r31
  m_fpr(i, half) -> u64, m_set_fpr(i, half, u64)   an FPR's ps0 (half 0) or ps1 (half 1), as bits
  m_spr(n), m_set_spr(n, v)          spr[n & 1023], raw; the setter then calls gc_cpu_changed
  m_cpu(what), m_set_cpu(what, v)    0 pc, 1 msr, 2 cr, 3 xer, 4 lr, 5 ctr, 6 fpscr, 7 stopped, 8 hostcall,
                                     9 instructions, 10 cycles, 11 time base low, 12 high (gc_cpu_timebase),
                                     13 DEC (spr 22 after gc_cpu_timebase), 14 exceptions, 15 last_exception,
                                     16 last_exception_pc, 17 idle, 18 hostcalls_on, 19 dec_pending, 20-35 sr[0-15];
                                     the setter takes 0-8, 18 and 20-35, then calls gc_cpu_changed
  m_irq(level)                       machine.irq = level
  m_translate(ea, data)              gc_cpu_translate: the physical address, or 0xFFFFFFFF
  m_count(what)                      0 vi.fields, 1 vi.half_line, 2 vi.field, 3 irq, 4 pi.cause, 5 pi.mask,
                                     6 pi.fifo_wp, 7 wgp.bursts, 8 gx.bytes, 9 gx.commands, 10 gx.draws,
                                     11 gx.vertices, 12 gx.cp_loads, 13 gx.xf_loads, 14 gx.index_loads,
                                     15 gx.bp_loads, 16 gx.lists, 17 gx.nops, 18 gx.unknown, 19 gx.tokens,
                                     20 gx.finishes, 21 gx.copies, 22 gx.xfb_copies, 23 gx.token, 24 di.commands,
                                     25 di.reads, 26 di.bytes, 27 di.errors, 28 si.polls, 29 si.transfers,
                                     30 exi.transfers, 31 exi.rtc, 32 dsp.state, 33 dsp.csr, 34 dsp.from_dsp,
                                     35 dsp.to_dsp, 36 dsp.mails_in, 37 dsp.mails_out, 38 dsp.ucodes,
                                     39 dsp.ucode_crc, 40 dsp.ar_dmas, 41 dsp.ar_bytes, 42 dsp.ai_blocks,
                                     43 ai.made, 44 ai.samples, 45 unknown_reads, 46 unknown_writes,
                                     47 unknown_last, 48 efb_reads + efb_writes, 49 tty_total; else 0
  m_disc(path)                       a file as the disc (bytes path; None or b"": no disc): host.disc_bytes
                                     and host.self set; its size, or 0
  m_disc_timing(latency, per_kib)    di.latency, di.per_kib
  m_boot_disc(), m_boot_dol(bytes, n), m_dol_check(bytes, n)   gc_boot_disc, gc_boot_dol, gc_dol_check
  m_boot_info(i)                     struct gc_boot_info's words in order: 0 kind ... 15 exception_pc
  m_call(address, r3, r4, r5, most, result)   gc_boot_call (result: byref(c_uint32))
  m_picture(seven)                   gc_vi_picture into 7 words (top, bottom, stride, skip, width, height,
                                     interlaced); 1 or 0; the picture kept for m_row
  m_row(y, out)                      gc_vi_row of the kept picture, GC_RGB_WORD (0x00RRGGBB), width words
  m_sound(out, most)                 gc_ai_take (int16 pairs); m_sound_rate(): gc_ai_rate
  m_pad(port, plugged, buttons, sticks, triggers)   pads[port & 3]; sticks x | y << 8 | cx << 16 | cy << 24,
                                     triggers l | r << 8
  m_hostcalls(on); m_tty() -> bytes, m_tty_total()
  m_mem1(), m_aram(), m_lc()         pointers to the memories (POINTER(c_uint8))
  m_machine_bytes()                  sizeof(struct gc)
  m_gx(kind, i)                      0 bp[i & 255], 1 cpr[i & 255], 2 xf[i & 0x7FF], 3 xfr[i % 0x60], 4 cp[i & 0x3F],
                                     5 pe[i & 0x1F]
  m_gx_feed(bytes, n)                gc_gx_feed; m_vertex_bytes(vat): gc_gx_vertex_bytes
  m_sram(i)                          exi.sram[i & 63]; m_vi_field_cycles(): gc_vi_field_cycles
  m_spent(k)                         (diagnostic, the bench's own) machine.spent[k], 0 past GC_SPENT_N
  m_boot_waits()                     the times host.boot_wait was called since m_start (m_start gives the machine
                                     a boot_wait that only counts)

The Python helpers: gc_phys(address); GC_HC_END, GC_HC_RETURN, GC_HC_REPORT, GC_HC_PRINT; MSR_IPL;
load_program(lib, program); run_program(lib, program, entry=None, msr=0x2032, ipl=True, devices=False,
most=200000000); picture(lib); sound(lib, most=1 << 20); write_wav(path, rate, frames); disc_file(lib, data,
name='disque_essai.iso'); `printed`, the strings the programs printed (GC_HC_PRINT)."""
import ctypes
import subprocess
import sys
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
OUT = ROOT / "build"
OUT.mkdir(exist_ok=True)

GC_HC_END, GC_HC_RETURN, GC_HC_REPORT, GC_HC_PRINT = 0, 1, 2, 3
MSR_IPL = 0x2032                        # FP, IR, DR, RI: what the IPL leaves (gc.h, GC_BOOT_MSR)
printed = []                            # strings the programs printed with GC_HC_PRINT (run_program)

DOORS = r'''/* GC.XOA (GPL-2.0): the bench's doors into the machine (written by essais/banc.py; not changed by hand). */
#include <stdio.h>
#include <string.h>
#include "gc.h"
#define OUT __declspec(dllexport)

static struct gc machine;
static u8 mem1[GC_MEM1_BYTES], aram[GC_ARAM_BYTES];
static struct gc_picture kept;
static u32 kept_ok;
static FILE *disc;
static u32 disc_size;
static u32 boot_waits;                  /* the times gc_boot_disc called host.boot_wait (m_boot_waits) */

static void boot_wait(void *self) { (void)self; boot_waits++; }

/* The disc: a file of the PC (GameCube images are under 2 GiB), `self` being the file. */
static u32 disc_read(void *self, u32 offset, void *out, u32 bytes) {
    FILE *f = self;
    if (!f || f != disc || offset >= disc_size || offset >= 0x80000000u) return 0;
    if (bytes > disc_size - offset) bytes = disc_size - offset;
    if (fseek(f, (long)offset, SEEK_SET)) return 0;
    return (u32)fread(out, 1, bytes, f);
}

OUT void m_start(void) {
    struct gc_host host;
    memset(mem1, 0, sizeof(mem1));
    memset(aram, 0, sizeof(aram));
    memset(&machine, 0, sizeof(machine));
    memset(&host, 0, sizeof(host));
    if (disc) fclose(disc);
    disc = 0;
    disc_size = 0;
    kept_ok = 0;
    boot_waits = 0;
    host.disc_read = disc_read;
    host.boot_wait = boot_wait;
    gc_start(&machine, mem1, aram, &host);
    machine.cpu.hostcalls_on = 1;
}
OUT void m_config(u32 tv, u32 force_tv, u32 language, u32 time_2000) {
    machine.config.tv_mode = tv;
    machine.config.force_tv = force_tv;
    machine.config.language = language;
    machine.config.time_2000 = time_2000;
    gc_reset(&machine);
    machine.cpu.hostcalls_on = 1;
}
OUT void m_reset(void) {
    u32 on = machine.cpu.hostcalls_on;
    gc_reset(&machine);
    machine.cpu.hostcalls_on = on;
}
OUT void m_put(u32 physical, const u8 *bytes, u32 n) { for (u32 i = 0; i < n; ++i) gc_write8(&machine, physical + i, bytes[i]); }
OUT void m_get(u32 physical, u8 *out, u32 n) { for (u32 i = 0; i < n; ++i) out[i] = (u8)gc_read8(&machine, physical + i); }
OUT void m_load(u32 physical, const u8 *bytes, u32 n) {
    for (u32 i = 0; i < n; ++i)
        if (physical + i >= physical && physical + i < GC_MEM1_BYTES) mem1[physical + i] = bytes[i];
}
OUT void m_save(u32 physical, u8 *out, u32 n) {
    for (u32 i = 0; i < n; ++i)
        out[i] = physical + i >= physical && physical + i < GC_MEM1_BYTES ? mem1[physical + i] : 0;
}
OUT u32 m_read(u32 physical, u32 size) {
    return size == 1u ? gc_read8(&machine, physical) : size == 2u ? gc_read16(&machine, physical)
         : size == 4u ? gc_read32(&machine, physical) : 0u;
}
OUT void m_write(u32 physical, u32 value, u32 size) {
    if (size == 1u) gc_write8(&machine, physical, value);
    else if (size == 2u) gc_write16(&machine, physical, value);
    else if (size == 4u) gc_write32(&machine, physical, value);
}
OUT void m_go(u32 pc, u32 msr) {
    machine.cpu.pc = pc;
    machine.cpu.msr = msr;
    machine.cpu.stopped = 0;
    gc_cpu_changed(&machine);
}
OUT void m_ipl(void) { gc_boot_machine(&machine); }
OUT u32 m_run(u32 cycles) { gc_cpu_run(&machine, cycles); return machine.cpu.stopped; }
OUT u32 m_run_all(u32 cycles) { gc_run(&machine, cycles); return machine.cpu.stopped; }
OUT u32 m_frame(void) { return gc_run_frame(&machine); }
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
    if (what >= 20u && what <= 35u) return c->sr[what - 20u];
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
    default: return 0;
    }
}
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
    u32 physical = 0;
    return gc_cpu_translate(&machine, ea, data, &physical) ? physical : 0xFFFFFFFFu;
}
OUT u32 m_count(u32 what) {
    const struct gc *g = &machine;
    switch (what) {
    case 0: return g->vi.fields;
    case 1: return g->vi.half_line;
    case 2: return g->vi.field;
    case 3: return g->irq;
    case 4: return g->pi.cause;
    case 5: return g->pi.mask;
    case 6: return g->pi.fifo_wp;
    case 7: return g->wgp.bursts;
    case 8: return g->gx.bytes;
    case 9: return g->gx.commands;
    case 10: return g->gx.draws;
    case 11: return g->gx.vertices;
    case 12: return g->gx.cp_loads;
    case 13: return g->gx.xf_loads;
    case 14: return g->gx.index_loads;
    case 15: return g->gx.bp_loads;
    case 16: return g->gx.lists;
    case 17: return g->gx.nops;
    case 18: return g->gx.unknown;
    case 19: return g->gx.tokens;
    case 20: return g->gx.finishes;
    case 21: return g->gx.copies;
    case 22: return g->gx.xfb_copies;
    case 23: return g->gx.token;
    case 24: return g->di.commands;
    case 25: return g->di.reads;
    case 26: return g->di.bytes;
    case 27: return g->di.errors;
    case 28: return g->si.polls;
    case 29: return g->si.transfers;
    case 30: return g->exi.transfers;
    case 31: return g->exi.rtc;
    case 32: return g->dsp.state;
    case 33: return g->dsp.csr;
    case 34: return g->dsp.from_dsp;
    case 35: return g->dsp.to_dsp;
    case 36: return g->dsp.mails_in;
    case 37: return g->dsp.mails_out;
    case 38: return g->dsp.ucodes;
    case 39: return g->dsp.ucode_crc;
    case 40: return g->dsp.ar_dmas;
    case 41: return g->dsp.ar_bytes;
    case 42: return g->dsp.ai_blocks;
    case 43: return g->ai.made;
    case 44: return g->ai.samples;
    case 45: return g->unknown_reads;
    case 46: return g->unknown_writes;
    case 47: return g->unknown_last;
    case 48: return g->efb_reads + g->efb_writes;
    case 49: return g->tty_total;
    default: return 0;
    }
}
OUT u32 m_disc(const char *path) {
    if (disc) fclose(disc);
    disc = 0;
    disc_size = 0;
    if (path && path[0]) {
        disc = fopen(path, "rb");
        if (disc && !fseek(disc, 0, SEEK_END)) {
            long n = ftell(disc);
            if (n > 0) disc_size = (u32)n;
        }
        if (disc && !disc_size) {
            fclose(disc);
            disc = 0;
        }
    }
    machine.host.disc_read = disc_read;
    machine.host.disc_bytes = disc_size;
    machine.host.self = disc;
    return disc_size;
}
OUT void m_disc_timing(u32 latency, u32 per_kib) { machine.di.latency = latency; machine.di.per_kib = per_kib; }
OUT u32 m_boot_disc(void) { return gc_boot_disc(&machine); }
OUT u32 m_boot_dol(const u8 *bytes, u32 n) { return gc_boot_dol(&machine, bytes, n); }
OUT u32 m_dol_check(const u8 *bytes, u32 n) { return gc_dol_check(bytes, n); }
OUT u32 m_boot_info(u32 i) {
    const struct gc_boot_info *b = &machine.boot;
    const u32 words[16] = {b->kind, b->error, b->region, b->tv_mode, b->disc_crc, b->apploader_bytes,
                           b->apploader_calls, b->reads, b->read_bytes, b->entry, b->sections, b->image_bytes,
                           b->fst_at, b->fst_bytes, b->exception, b->exception_pc};
    return i < 16u ? words[i] : 0u;
}
OUT u32 m_call(u32 address, u32 r3, u32 r4, u32 r5, u32 most, u32 *result) {
    u32 dummy = 0;
    return gc_boot_call(&machine, address, r3, r4, r5, most, result ? result : &dummy);
}
OUT u32 m_picture(u32 *seven) {
    kept_ok = gc_vi_picture(&machine, &kept);
    if (seven) {
        seven[0] = kept_ok ? kept.top : 0;
        seven[1] = kept_ok ? kept.bottom : 0;
        seven[2] = kept_ok ? kept.stride : 0;
        seven[3] = kept_ok ? kept.skip : 0;
        seven[4] = kept_ok ? kept.width : 0;
        seven[5] = kept_ok ? kept.height : 0;
        seven[6] = kept_ok ? kept.interlaced : 0;
    }
    return kept_ok;
}
OUT void m_row(u32 y, u32 *out) {
    if (kept_ok && out && y < kept.height) gc_vi_row(&machine, &kept, y, out, GC_RGB_WORD);
}
OUT u32 m_sound(s16 *out, u32 most) { return out ? gc_ai_take(&machine, out, most) : 0u; }
OUT u32 m_sound_rate(void) { return gc_ai_rate(&machine); }
OUT void m_pad(u32 port, u32 plugged, u32 buttons, u32 sticks, u32 triggers) {
    struct gc_pad *p = &machine.pads[port & 3u];
    p->plugged = plugged;
    p->buttons = buttons;
    p->stick_x = (u8)sticks;
    p->stick_y = (u8)(sticks >> 8);
    p->c_x = (u8)(sticks >> 16);
    p->c_y = (u8)(sticks >> 24);
    p->l = (u8)triggers;
    p->r = (u8)(triggers >> 8);
}
OUT void m_hostcalls(u32 on) { machine.cpu.hostcalls_on = on; }
OUT const char *m_tty(void) { return machine.tty; }
OUT u32 m_tty_total(void) { return machine.tty_total; }
OUT u8 *m_mem1(void) { return mem1; }
OUT u8 *m_aram(void) { return aram; }
OUT u8 *m_lc(void) { return machine.lc; }
OUT u32 m_machine_bytes(void) { return (u32)sizeof(struct gc); }
OUT u32 m_gx(u32 kind, u32 i) {
    const struct gc_gx *x = &machine.gx;
    switch (kind) {
    case 0: return x->bp[i & 255u];
    case 1: return x->cpr[i & 255u];
    case 2: return x->xf[i & 0x7FFu];
    case 3: return x->xfr[i % 0x60u];
    case 4: return x->cp[i & 0x3Fu];
    case 5: return x->pe[i & 0x1Fu];
    default: return 0;
    }
}
OUT void m_gx_feed(const u8 *bytes, u32 n) { gc_gx_feed(&machine, bytes, n); }
OUT u32 m_vertex_bytes(u32 vat) { return gc_gx_vertex_bytes(&machine, vat); }
OUT u32 m_sram(u32 i) { return machine.exi.sram[i & 63u]; }
OUT u32 m_vi_field_cycles(void) { return gc_vi_field_cycles(&machine); }
OUT u32 m_spent(u32 k) { return k < GC_SPENT_N ? machine.spent[k] : 0u; }
OUT u32 m_boot_waits(void) { return boot_waits; }
'''

EXTRA = {}                              # diagnostics a trial may ask for (defines), C added after the doors


def _run(command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        sys.exit(" ".join(str(c) for c in command[:3]) + " ...\n" + r.stdout + r.stderr)
    return r


def _build(sources, optimise, defines, name):
    """The doors and `sources` as build/<name>.dll, loaded and typed."""
    (OUT / (name + ".c")).write_text(DOORS + "".join(EXTRA.get(d, "") for d in defines), encoding="utf-8")
    _run([ZIG, "cc", "-shared", optimise, "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-I", str(ROOT / "src"),
          *["-D" + d for d in defines], str(OUT / (name + ".c")), *[str(s) for s in sources],
          "-o", str(OUT / (name + ".dll"))])
    return _typed(ctypes.CDLL(str(OUT / (name + ".dll"))))


def _typed(lib):
    u32, u8p = ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint8)
    doors = {
        # name: (argument types, result type)
        "m_start": ([], None), "m_config": ([u32] * 4, None), "m_reset": ([], None),
        "m_put": ([u32, ctypes.c_char_p, u32], None), "m_get": ([u32, ctypes.c_void_p, u32], None),
        "m_load": ([u32, ctypes.c_char_p, u32], None), "m_save": ([u32, ctypes.c_void_p, u32], None),
        "m_read": ([u32, u32], u32), "m_write": ([u32, u32, u32], None), "m_go": ([u32, u32], None),
        "m_ipl": ([], None), "m_run": ([u32], u32), "m_run_all": ([u32], u32), "m_frame": ([], u32),
        "m_continue": ([], None), "m_gpr": ([u32], u32), "m_set_gpr": ([u32, u32], None),
        "m_fpr": ([u32, u32], ctypes.c_uint64), "m_set_fpr": ([u32, u32, ctypes.c_uint64], None),
        "m_spr": ([u32], u32), "m_set_spr": ([u32, u32], None), "m_cpu": ([u32], u32),
        "m_set_cpu": ([u32, u32], None), "m_irq": ([u32], None), "m_translate": ([u32, u32], u32),
        "m_count": ([u32], u32), "m_disc": ([ctypes.c_char_p], u32), "m_disc_timing": ([u32, u32], None),
        "m_boot_disc": ([], u32), "m_boot_dol": ([ctypes.c_char_p, u32], u32),
        "m_dol_check": ([ctypes.c_char_p, u32], u32), "m_boot_info": ([u32], u32),
        "m_call": ([u32, u32, u32, u32, u32, ctypes.POINTER(u32)], u32),
        "m_picture": ([ctypes.POINTER(u32)], u32), "m_row": ([u32, ctypes.POINTER(u32)], None),
        "m_sound": ([ctypes.POINTER(ctypes.c_int16), u32], u32), "m_sound_rate": ([], u32),
        "m_pad": ([u32] * 5, None), "m_hostcalls": ([u32], None), "m_tty": ([], ctypes.c_char_p),
        "m_tty_total": ([], u32), "m_mem1": ([], u8p), "m_aram": ([], u8p), "m_lc": ([], u8p),
        "m_machine_bytes": ([], u32), "m_gx": ([u32, u32], u32), "m_gx_feed": ([ctypes.c_char_p, u32], None),
        "m_vertex_bytes": ([u32], u32), "m_sram": ([u32], u32), "m_vi_field_cycles": ([], u32),
        "m_spent": ([u32], u32), "m_boot_waits": ([], u32),
    }
    for name, (arguments, result) in doors.items():
        door = getattr(lib, name)
        door.argtypes = arguments
        door.restype = result
    return lib


def core(optimise="-O2", defines=(), name="banc"):
    """The machine as a library (src/*.c and the doors), typed; `defines`: -D for the build, with EXTRA's C."""
    sources = sorted((ROOT / "src").glob("*.c"))
    return _build(sources, optimise, defines, name)


# ---------------------------------------------------------------- helpers
def gc_phys(address):
    """Where a cached or uncached address of the IPL's mapping points in physical memory (as gc.h)."""
    top = (address >> 28) & 15
    return address & 0x1FFFFFFF if top in (0x8, 0x9, 0xC, 0xD) else address & 0xFFFFFFFF


def load_program(lib, program):
    """A Program's bytes straight into MEM1 at its origin."""
    code = bytes(program.code)
    lib.m_load(gc_phys(program.origin), code, len(code))


def _string_at(lib, address):
    out = ctypes.create_string_buffer(256)
    lib.m_get(gc_phys(address), out, 256)
    raw = out.raw
    end = raw.find(b"\0")
    return raw[:end if end >= 0 else 256].decode("latin-1")


def run_program(lib, program, entry=None, msr=0x2032, ipl=True, devices=False, most=200000000):
    """A program run until a host call stops it (GC_HC_PRINT served on the way: its string, at r3, appended to
    `printed`): that host call's number, or None when `most` cycles ran out. With `ipl`, gc_boot_machine first;
    slices of 1 000 000 cycles (m_run, or m_run_all with the devices)."""
    if ipl:
        lib.m_ipl()
    load_program(lib, program)
    lib.m_go(program.entry if entry is None else entry, msr)
    spent = 0
    still = 0                           # slices in a row that did not move the clock (a broken machine)
    while spent < most:
        before = lib.m_cpu(10)
        slice_ = min(1000000, most - spent)
        stopped = lib.m_run_all(slice_) if devices else lib.m_run(slice_)
        moved = (lib.m_cpu(10) - before) & 0xFFFFFFFF
        spent += moved
        if stopped:
            number = lib.m_cpu(8)
            if number != GC_HC_PRINT:
                return number
            printed.append(_string_at(lib, lib.m_gpr(3)))
            lib.m_continue()
            still = 0
        elif moved == 0:
            still += 1
            if still >= 1000:
                return None
        else:
            still = 0
    return None


def picture(lib):
    """What the screen shows (m_picture, m_row) as a Pillow RGB image, or None."""
    from PIL import Image
    import numpy
    seven = (ctypes.c_uint32 * 7)()
    if not lib.m_picture(seven):
        return None
    width, height = seven[4], seven[5]
    if not width or not height:
        return None
    rows = numpy.zeros((height, width), dtype=numpy.uint32)
    row = (ctypes.c_uint32 * max(width, 1))()
    for y in range(height):
        lib.m_row(y, row)
        rows[y] = numpy.ctypeslib.as_array(row)[:width]
    rgb = numpy.stack([(rows >> 16) & 255, (rows >> 8) & 255, rows & 255], axis=-1).astype(numpy.uint8)
    return Image.fromarray(rgb, "RGB")


def sound(lib, most=1 << 20):
    """The sound made since the last call: (frames a second, numpy int16 array of (n, 2))."""
    import numpy
    chunk = 4096
    out = (ctypes.c_int16 * (2 * chunk))()
    parts = []
    total = 0
    while total < most:
        got = lib.m_sound(out, min(chunk, most - total))
        if not got:
            break
        parts.append(numpy.ctypeslib.as_array(out)[:2 * got].copy())
        total += got
    frames = numpy.concatenate(parts).reshape(-1, 2) if parts else numpy.zeros((0, 2), dtype=numpy.int16)
    return lib.m_sound_rate(), frames


def write_wav(path, rate, frames):
    """Frames (numpy int16, (n, 2)) as a 16-bit stereo WAV file."""
    import numpy
    data = numpy.asarray(frames, dtype="<i2").reshape(-1, 2)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(int(rate) or 32000)
        w.writeframes(data.tobytes())


def disc_file(lib, data, name="disque_essai.iso"):
    """`data` written as build/<name> and given to the machine as its disc; the file's path."""
    path = OUT / name
    path.write_bytes(bytes(data))
    lib.m_disc(str(path).encode())
    return path
