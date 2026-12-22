/* PS1.XOA (GPL-2.0): the PlayStation's memory and ports, as the processor reaches them (ps1.h).
 *
 * The processor's addresses come in three windows onto the same things: 0x00000000 (user), 0x80000000 (kernel) and
 * 0xA0000000 (kernel, uncached); their top three bits are dropped. Then: the main memory (2 MiB, seen four times),
 * expansion 1 (nothing plugged: ones), the scratchpad (1 KiB), the ports, expansion 2 (the POST port, a debug
 * port), the BIOS (512 KiB, read only). 0xFFFE0130 is the cache's control.
 *
 * The ports (0x1F801000): the memory's settings, the pads (0x40), the serial port (0x50), the interrupts (0x70,
 * 0x74), the transfers (0x80), the timers (0x100), the disc drive (0x800), the picture's chip (0x810), the film
 * decoder (0x820, mdec.c), the sound chip (0xC00, spu.c).
 *
 * While the status register's "isolate cache" bit is set (the BIOS does it to empty the cache), writes never
 * reach the memory: the processor core leaves them out (cpu.c). */
#include "ps1.h"

static const u32 window[8] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu,     /* KUSEG: as it is. */
                              0x7fffffffu,                                             /* KSEG0. */
                              0x1fffffffu,                                             /* KSEG1. */
                              0xffffffffu, 0xffffffffu};                               /* KSEG2: the cache's control. */

void ps1_bus_start(struct ps1 *p, u8 *ram, u8 *bios) {
    u8 *bytes = (u8 *)p;
    for (u32 i = 0; i < sizeof(*p); ++i) bytes[i] = 0;
    p->ram = ram;
    p->bios = bios;
    p->ram_size = 0x00000b88u;          /* What the BIOS writes there. */
}

static u32 kept(struct ps1 *p, u32 a, u32 bytes) {
    u32 at = a - 0x1f801000u;
    if (bytes == 1u) return p->io[at];
    if (bytes == 2u) return le16(p->io + (at & ~1u));
    return le32(p->io + (at & ~3u));
}

static u32 port_read(struct ps1 *p, u32 a, u32 bytes) {
    u32 shift = (a & 3u) * 8u, reg = a & ~3u, v;
    p->cpu.io_seen = 1;                         /* A loop that reads a port is never one that only waits (cpu.c). */
    if (a >= 0x1f801800u && a < 0x1f801804u) return ps1_cdrom_read(p, a);
    if (a >= 0x1f801c00u) {
        v = ps1_spu_read(p, a & ~1u);
        if (bytes == 4u) v |= ps1_spu_read(p, (a & ~1u) + 2u) << 16;
        return v >> ((a & 1u) * 8u);
    }
    if (a >= 0x1f801040u && a < 0x1f801050u) {
        v = ps1_sio_read(p, a & ~1u);
        if (bytes == 4u && (a & 0xeu) == 0x8u) v |= ps1_sio_read(p, a + 2u) << 16;
        return v >> ((a & 1u) * 8u);
    }
    if (reg >= 0x1f801080u && reg < 0x1f801100u) return ps1_dma_read(p, reg) >> shift;
    if (reg >= 0x1f801100u && reg < 0x1f801130u) return ps1_timer_read(p, reg) >> shift;
    switch (reg) {
    case 0x1f801070u: return p->i_stat >> shift;
    case 0x1f801074u: return p->i_mask >> shift;
    case 0x1f801060u: return p->ram_size >> shift;
    case 0x1f801810u: return ps1_gpu_read(p) >> shift;
    case 0x1f801814u: return ps1_gpu_status(p) >> shift;
    case 0x1f801820u: return ps1_mdec_read(p) >> shift;
    case 0x1f801824u: return ps1_mdec_status(p) >> shift;
    case 0x1f801054u: return 0x05u >> shift;            /* The serial port: ready, nothing received. */
    default: break;
    }
    if (a >= 0x1f801024u && !(a >= 0x1f801050u && a < 0x1f801060u)) {
        p->unknown_reads++;
        p->unknown_last = a;
    }
    return kept(p, a, bytes);
}

static void port_write(struct ps1 *p, u32 a, u32 value, u32 bytes) {
    u32 at = a - 0x1f801000u, shift = (a & 3u) * 8u, reg = a & ~3u;
    u32 mask = (bytes == 4u ? 0xffffffffu : bytes == 2u ? 0xffffu : 0xffu) << shift;
    if (a >= 0x1f801800u && a < 0x1f801804u) {
        ps1_cdrom_write(p, a, value);
        return;
    }
    if (a >= 0x1f801c00u) {
        ps1_spu_write(p, a & ~1u, value & 0xffffu);
        if (bytes == 4u) ps1_spu_write(p, (a & ~1u) + 2u, value >> 16);
        return;
    }
    if (a >= 0x1f801040u && a < 0x1f801050u) {
        ps1_sio_write(p, a & ~1u, value);
        if (bytes == 4u && (a & 0xeu) == 0x8u) ps1_sio_write(p, a + 2u, value >> 16);
        return;
    }
    if (reg >= 0x1f801080u && reg < 0x1f801100u) {
        ps1_dma_write(p, reg, value << shift, mask);
        return;
    }
    if (reg >= 0x1f801100u && reg < 0x1f801130u) {
        if (!(a & 3u)) ps1_timer_write(p, reg, value);
        return;
    }
    switch (reg) {
    case 0x1f801070u:                   /* Writing 0 to a bit acknowledges its interrupt. */
        p->i_stat &= (value << shift) | ~mask;
        ps1_interrupt_lines(p);
        return;
    case 0x1f801074u:
        p->i_mask = (p->i_mask & ~mask) | ((value << shift) & mask);
        ps1_interrupt_lines(p);
        return;
    case 0x1f801060u: p->ram_size = value; return;
    case 0x1f801810u: ps1_gpu_gp0(p, value); return;
    case 0x1f801814u: ps1_gpu_gp1(p, value); return;
    case 0x1f801820u: ps1_mdec_write(p, value << shift); return;
    case 0x1f801824u: ps1_mdec_control(p, value << shift); return;
    default: break;
    }
    if (a >= 0x1f801024u && !(a >= 0x1f801050u && a < 0x1f801060u)) {
        p->unknown_writes++;
        p->unknown_last = a;
    }
    if (bytes == 1u) p->io[at] = (u8)value;
    else if (bytes == 2u) put16(p->io + (at & ~1u), (u16)value);
    else put32(p->io + (at & ~3u), value);
}

/* Expansion 2: the POST port (a test's end), a debug port (a character written). */
static void expansion2_write(struct ps1 *p, u32 a, u32 value) {
    if (a == 0x1f802041u) {
        p->post = value & 0xffu;
        if (p->post_stops) p->cpu.stopped = 1;          /* A trial's end; the BIOS writes its steps here too. */
    } else if (a == 0x1f802080u) {
        ps1_tty(p, value & 0xffu);
    }
}

u32 ps1_read8(struct ps1 *p, u32 address) {
    u32 a = address & window[address >> 29];
    if (a < 0x00800000u) return p->ram[a & (PS1_RAM_BYTES - 1u)];
    if (a >= 0x1fc00000u && a < 0x1fc00000u + PS1_BIOS_BYTES) return p->bios[a - 0x1fc00000u];
    if (a >= 0x1f800000u && a < 0x1f800000u + PS1_SCRATCH_BYTES) return p->scratch[a - 0x1f800000u];
    if (a >= 0x1f801000u && a < 0x1f802000u) return port_read(p, a, 1) & 0xffu;
    if (address == 0xfffe0130u) return p->cache_control & 0xffu;
    return 0xffu;                       /* Expansion 1 and whatever is not there. */
}

u32 ps1_read16(struct ps1 *p, u32 address) {
    u32 a = address & window[address >> 29];
    if (a < 0x00800000u) return le16(p->ram + (a & (PS1_RAM_BYTES - 2u)));
    if (a >= 0x1fc00000u && a < 0x1fc00000u + PS1_BIOS_BYTES) return le16(p->bios + ((a - 0x1fc00000u) & ~1u));
    if (a >= 0x1f800000u && a < 0x1f800000u + PS1_SCRATCH_BYTES) return le16(p->scratch + ((a - 0x1f800000u) & ~1u));
    if (a >= 0x1f801000u && a < 0x1f802000u) return port_read(p, a, 2) & 0xffffu;
    if (address == 0xfffe0130u) return p->cache_control & 0xffffu;
    return 0xffffu;
}

u32 ps1_read32(struct ps1 *p, u32 address) {
    u32 a = address & window[address >> 29];
    if (a < 0x00800000u) return le32(p->ram + (a & (PS1_RAM_BYTES - 4u)));
    if (a >= 0x1fc00000u && a < 0x1fc00000u + PS1_BIOS_BYTES) return le32(p->bios + ((a - 0x1fc00000u) & ~3u));
    if (a >= 0x1f800000u && a < 0x1f800000u + PS1_SCRATCH_BYTES) return le32(p->scratch + ((a - 0x1f800000u) & ~3u));
    if (a >= 0x1f801000u && a < 0x1f802000u) return port_read(p, a, 4);
    if (address == 0xfffe0130u) return p->cache_control;
    return 0xffffffffu;
}

void ps1_write8(struct ps1 *p, u32 address, u32 value) {
    u32 a = address & window[address >> 29];
    if (a < 0x00800000u) {
        p->ram[a & (PS1_RAM_BYTES - 1u)] = (u8)value;
        PS1_WROTE(p, a);
    } else if (a >= 0x1f800000u && a < 0x1f800000u + PS1_SCRATCH_BYTES) p->scratch[a - 0x1f800000u] = (u8)value;
    else if (a >= 0x1f801000u && a < 0x1f802000u) port_write(p, a, value & 0xffu, 1);
    else if (a >= 0x1f802000u && a < 0x1f803000u) expansion2_write(p, a, value);
}

void ps1_write16(struct ps1 *p, u32 address, u32 value) {
    u32 a = address & window[address >> 29];
    if (a < 0x00800000u) {
        put16(p->ram + (a & (PS1_RAM_BYTES - 2u)), (u16)value);
        PS1_WROTE(p, a);
    } else if (a >= 0x1f800000u && a < 0x1f800000u + PS1_SCRATCH_BYTES) put16(p->scratch + ((a - 0x1f800000u) & ~1u), (u16)value);
    else if (a >= 0x1f801000u && a < 0x1f802000u) port_write(p, a, value & 0xffffu, 2);
    else if (a >= 0x1f802000u && a < 0x1f803000u) expansion2_write(p, a, value);
}

void ps1_write32(struct ps1 *p, u32 address, u32 value) {
    u32 a = address & window[address >> 29];
    if (a < 0x00800000u) {
        put32(p->ram + (a & (PS1_RAM_BYTES - 4u)), value);
        PS1_WROTE(p, a);
    } else if (a >= 0x1f800000u && a < 0x1f800000u + PS1_SCRATCH_BYTES) put32(p->scratch + ((a - 0x1f800000u) & ~3u), value);
    else if (a >= 0x1f801000u && a < 0x1f802000u) port_write(p, a, value, 4);
    else if (a >= 0x1f802000u && a < 0x1f803000u) expansion2_write(p, a, value);
    else if (address == 0xfffe0130u) p->cache_control = value;
}
