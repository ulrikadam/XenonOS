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
static void band_flush(void *host) {
    const struct ps1_gpu *g = &machine.gpu;
    (void)host;
    flushes++;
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
OUT void m_undefer(void) { machine.gpu.defer = 0; machine.gpu.queued = 0; machine.gpu.bands = 0; flushes = 0; }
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
'''


EXTRA = {"PS1_PROFILE": r'''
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


def core(optimise="-O2", defines=(), name="banc"):
    """The machine as a library. Its doors take and give 32-bit numbers unless said here. `defines`: -D for the core
    (PS1_PROFILE: how many times each instruction ran, door m_profile), built then under its own `name`."""
    (OUT / (name + ".c")).write_text(DOORS + "".join(EXTRA.get(d, "") for d in defines), encoding="utf-8")
    sources = sorted(str(p) for p in (ROOT / "src").glob("*.c"))
    run([ZIG, "cc", "-shared", optimise, "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-I", str(ROOT / "src"),
         *["-D" + d for d in defines], str(OUT / (name + ".c")), *sources, "-o", str(OUT / (name + ".dll"))])
    lib = ctypes.CDLL(str(OUT / (name + ".dll")))
    u32 = ctypes.c_uint32
    for name, args in {"m_start": 1, "m_reset": 0, "m_go": 3, "m_run": 1, "m_run_all": 1, "m_frame": 0, "m_reg": 1, "m_set": 2,
                       "m_pc": 0, "m_cop0": 1, "m_word": 1, "m_cycles": 0, "m_interrupt": 1, "m_unknown": 0, "m_unknown_last": 0,
                       "m_tty_total": 0, "m_gp0": 1, "m_gp1": 1, "m_gpuread": 0, "m_gpustat": 0, "m_buttons": 2, "m_count": 1,
                       "m_gte_set": 3, "m_gte_get": 2, "m_gte": 1, "m_cd": 1}.items():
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
