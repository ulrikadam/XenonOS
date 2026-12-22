/* PS1.XOA (GPL-2.0): the whole machine: its time, its interrupts, its three timers (ps1.h).
 *
 * Time is the processor's count of cycles (two an instruction, 33.8688 million a second on the real machine). The
 * devices are not stepped at every instruction: each says how long until it has something to do, the processor
 * runs until the nearest of those moments, and the devices are then brought up to date (ps1_sync). A device read
 * in between is brought up to date first; one whose schedule changes ends the processor's run (ps1_soon).
 *
 * The picture: 263 scanlines of 3413 video cycles (NTSC) or 314 of 3406 (PAL); a video cycle is 7/11 of the
 * processor's, so lines are counted in elevenths of a cycle. The vertical blank begins after line 240 (288), asks
 * for interrupt 0 and ends the frame.
 *
 * The timers (0x1F801100, 0x1F801110, 0x1F801120): each counts the processor's clock, or the picture's dots
 * (timer 0), the scanlines (timer 1), an eighth of the clock (timer 2); asks for its interrupt at its target or at
 * 0xFFFF, once or every time; starts again from 0 after the target or after 0xFFFF. */
#include "ps1.h"

void ps1_interrupt_lines(struct ps1 *p) {
    if (p->i_stat & p->i_mask) p->cpu.cop0[COP0_CAUSE] |= 0x400u;
    else p->cpu.cop0[COP0_CAUSE] &= ~0x400u;
}

#ifdef PS1_PROFILE
u32 ps1_irq_counts[16];                 /* For the trials on the PC only: interrupts asked, by line. */
#endif
void ps1_interrupt(struct ps1 *p, u32 line) {
#ifdef PS1_PROFILE
    ps1_irq_counts[line & 15u]++;
#endif
    p->i_stat |= 1u << line;
    ps1_interrupt_lines(p);
}

void ps1_tty(struct ps1 *p, u32 character) {
    if (p->tty_used + 1u >= sizeof(p->tty)) {           /* Full: the older half goes. */
        u32 half = sizeof(p->tty) / 2u;
        for (u32 i = 0; i + half < p->tty_used; ++i) p->tty[i] = p->tty[i + half];
        p->tty_used -= half;
    }
    p->tty[p->tty_used++] = (char)character;
    p->tty[p->tty_used] = 0;
    p->tty_total++;
}

/* ---- The timers ---- */

static void timer_ask(struct ps1 *p, u32 n) {
    struct ps1_timer *t = &p->timer[n];
    if (!(t->mode & 0x40u) && t->fired) return;         /* Once only, and done. */
    t->fired = 1;
    if (t->mode & 0x80u) {                              /* Its bit 10 toggles: asks when it falls. */
        t->mode ^= 0x400u;
        if (t->mode & 0x400u) return;
    }
    ps1_interrupt(p, PS1_IRQ_TIMER0 + n);
}

static void timer_count(struct ps1 *p, u32 n, u32 ticks) {
    struct ps1_timer *t = &p->timer[n];
    u32 value = t->value & 0xffffu, target = t->target & 0xffffu;
    while (ticks) {
        if (((t->mode & 8u) && value == target) || value == 0xffffu) {
            value = 0;
            ticks--;
        } else {
            u32 stop = value < target ? target : 0xffffu, far = stop - value;
            if (far > ticks) {
                value += ticks;
                break;
            }
            value = stop;
            ticks -= far;
        }
        if (value == target) {
            t->mode |= 0x800u;
            if (t->mode & 0x10u) timer_ask(p, n);
        }
        if (value == 0xffffu) {
            t->mode |= 0x1000u;
            if (t->mode & 0x20u) timer_ask(p, n);
        }
    }
    t->value = value;
}

static u32 dots(const struct ps1 *p) {                  /* Video cycles for a dot, by the picture's width. */
    static const u32 by_width[4] = {10u, 8u, 5u, 4u};
    return (p->gpu.status & 0x10000u) ? 7u : by_width[(p->gpu.status >> 17) & 3u];
}

static void timers_advance(struct ps1 *p, u32 cycles) {
    struct ps1_timer *t = p->timer;
    if (!t[0].held) {
        if (t[0].mode & 0x100u) {
            u32 each = 7u * dots(p), units = t[0].fraction + cycles * 11u;
            t[0].fraction = units % each;
            timer_count(p, 0, units / each);
        } else {
            timer_count(p, 0, cycles);
        }
    }
    if (!t[1].held && !(t[1].mode & 0x100u)) timer_count(p, 1, cycles);
    if (!t[2].held) {
        if (t[2].mode & 0x200u) {
            u32 units = t[2].fraction + cycles;
            t[2].fraction = units & 7u;
            timer_count(p, 2, units >> 3);
        } else {
            timer_count(p, 2, cycles);
        }
    }
}

/* The cycles until a timer may ask for its interrupt (never later than it will). */
static u32 timers_next(const struct ps1 *p) {
    u32 best = 0xffffffffu;
    for (u32 n = 0; n < 3u; ++n) {
        const struct ps1_timer *t = &p->timer[n];
        if (t->held || !(t->mode & 0x30u) || (!(t->mode & 0x40u) && t->fired)) continue;
        if (n == 1u && (t->mode & 0x100u)) continue;    /* Counts the scanlines: their end is a moment already. */
        u32 value = t->value & 0xffffu, target = t->target & 0xffffu;
        u32 ticks = value < target ? target - value : 0xffffu - value, cycles;
        if (!ticks) ticks = 1;
        if (n == 0u && (t->mode & 0x100u)) cycles = (ticks * 7u * dots(p) - t->fraction + 10u) / 11u;
        else if (n == 2u && (t->mode & 0x200u)) cycles = ticks * 8u - t->fraction;
        else cycles = ticks;
        if (cycles < best) best = cycles;
    }
    return best;
}

u32 ps1_timer_read(struct ps1 *p, u32 address) {
    struct ps1_timer *t = &p->timer[(address >> 4) & 3u];
    u32 value;
    if (((address >> 4) & 3u) == 3u) return 0;
    ps1_sync(p);
    switch (address & 0xcu) {
    case 0x0: return t->value & 0xffffu;
    case 0x4:
        value = t->mode;
        t->mode &= ~0x1800u;                            /* Its two "reached" bits are read once. */
        return value;
    case 0x8: return t->target & 0xffffu;
    default: return 0;
    }
}

void ps1_timer_write(struct ps1 *p, u32 address, u32 value) {
    u32 n = (address >> 4) & 3u;
    struct ps1_timer *t = &p->timer[n];
    if (n == 3u) return;
    ps1_sync(p);
    switch (address & 0xcu) {
    case 0x0: t->value = value & 0xffffu; break;
    case 0x4:
        t->mode = (value & 0x3ffu) | 0x400u;
        t->value = t->fraction = t->fired = t->held = 0;
        if (value & 1u) {                               /* Tied to the picture's blanks (timer 2: stopped or free). */
            u32 how = (value >> 1) & 3u;
            if (n == 2u) t->held = how == 0u || how == 3u;
            else if (how == 3u) t->held = 1;            /* Until the next blank. */
            else if (how == 2u && n == 1u) t->held = !p->in_vblank;
        }
        break;
    case 0x8: t->target = value & 0xffffu; break;
    default: break;
    }
    ps1_soon(p);
}

/* A scanline ended (the horizontal blank). */
static void timers_line(struct ps1 *p) {
    struct ps1_timer *t = p->timer;
    if (t[1].mode & 0x100u) {
        if (!t[1].held) timer_count(p, 1, 1);
    }
    if (t[0].mode & 1u) {
        u32 how = (t[0].mode >> 1) & 3u;
        if (how == 1u || how == 2u) t[0].value = 0;
        else if (how == 3u && t[0].held) { t[0].held = 0; t[0].mode &= ~1u; }
    }
}

static void timers_vblank(struct ps1 *p, u32 begins) {
    struct ps1_timer *t = &p->timer[1];
    u32 how = (t->mode >> 1) & 3u;
    if (!(t->mode & 1u)) return;
    if (begins) {
        if (how == 1u || how == 2u) t->value = 0;
        if (how == 0u) t->held = 1;
        else if (how == 2u) t->held = 0;
        else if (how == 3u && t->held) { t->held = 0; t->mode &= ~1u; }
    } else {
        if (how == 0u) t->held = 0;
        else if (how == 2u) t->held = 1;
    }
}

/* ---- Time ---- */

static void advance(struct ps1 *p, u32 cycles) {
    u32 pal = p->gpu.status & 0x100000u;
    u32 per_line = pal ? 3406u * 7u : 3413u * 7u, lines = pal ? 314u : 263u, blank = pal ? 288u : 240u;
    if (!cycles) return;
    timers_advance(p, cycles);
    PS1_TIMED(PS1_SPENT_SOUND, ps1_spu_advance(p, cycles));
    ps1_cdrom_advance(p, cycles);
    ps1_sio_advance(p, cycles);
    p->line_units += cycles * 11u;
    while (p->line_units >= per_line) {
        p->line_units -= per_line;
        timers_line(p);
        if (++p->line >= lines) {
            p->line = 0;
            p->in_vblank = 0;
            timers_vblank(p, 0);
        }
        if (p->line == blank) {
            p->in_vblank = 1;
            p->frame++;
            if (p->gpu.status & 0x400000u) p->gpu.field ^= 1u;      /* Interlaced: the other lines' turn. */
            else p->gpu.field = 0;
            ps1_interrupt(p, PS1_IRQ_VBLANK);
            timers_vblank(p, 1);
        }
    }
}

void ps1_sync(struct ps1 *p) {
    u32 now = p->cpu.cycles, passed = now - p->synced;
    p->synced = now;
    advance(p, passed);
}

static u32 next(const struct ps1 *p) {
    u32 per_line = (p->gpu.status & 0x100000u) ? 3406u * 7u : 3413u * 7u;
    u32 best = (per_line - p->line_units + 10u) / 11u, other = timers_next(p);
    if (other < best) best = other;
    other = ps1_cdrom_next(p);
    if (other < best) best = other;
    other = ps1_sio_next(p);
    if (other < best) best = other;
    return best < 2u ? 2u : best;
}

/* The processor until `cycles` have run: translated (rec.c) when it was started, else interpreted (cpu.c). */
static void processor(struct ps1 *p, u32 cycles) {
    if (p->rec) ps1_rec_run(p, cycles);
    else PS1_TIMED(PS1_SPENT_INTERP, ps1_cpu_run(p, cycles));
}

u32 (*ps1_clock)(void);
u32 ps1_spent[PS1_SPENT_N];

u32 ps1_run_frame(struct ps1 *p) {
    u32 frame = p->frame;
    while (p->frame == frame && !p->cpu.stopped) {
        processor(p, next(p));
        PS1_TIMED(PS1_SPENT_DEVICES, ps1_sync(p));
    }
    return !p->cpu.stopped;
}

void ps1_run(struct ps1 *p, u32 cycles) {
    u32 end = p->cpu.cycles + cycles;
    while ((s32)(end - p->cpu.cycles) > 0 && !p->cpu.stopped) {
        u32 step = next(p), left = end - p->cpu.cycles;
        processor(p, step < left ? step : left);
        ps1_sync(p);
    }
}

void ps1_reset(struct ps1 *p) {
    p->i_stat = p->i_mask = 0;
    p->line_units = p->line = p->in_vblank = 0;
    for (u32 n = 0; n < 3u; ++n) {
        p->timer[n].value = p->timer[n].target = p->timer[n].fraction = p->timer[n].fired = p->timer[n].held = 0;
        p->timer[n].mode = 0x400u;
    }
    ps1_cpu_reset(p);
    p->synced = p->cpu.cycles;
    ps1_dma_reset(p);
    ps1_gpu_reset(p);
    ps1_cdrom_reset(p);
    ps1_sio_reset(p);
    ps1_spu_reset(p);
    ps1_mdec_reset(p);
}

void ps1_start(struct ps1 *p, u8 *ram, u8 *bios, u16 *vram, u8 *sound) {
    ps1_bus_start(p, ram, bios);
    p->gpu.vram = vram;
    p->spu.ram = sound;
    p->sio.plugged[0] = 1;
    ps1_gte_start();
    ps1_reset(p);
}

/* A PS-EXE: "PS-X EXE", then where it starts (0x10), its global pointer (0x14), where its code goes (0x18) and how
 * long it is (0x1C), its stack (0x30, 0x34); the code from 0x800. */
u32 ps1_load_exe(struct ps1 *p, const u8 *file, u32 bytes) {
    static const char magic[8] = {'P', 'S', '-', 'X', ' ', 'E', 'X', 'E'};
    struct ps1_cpu *c = &p->cpu;
    u32 to, size, stack;
    if (bytes < 0x800u) return 0;
    for (u32 i = 0; i < 8u; ++i) if (file[i] != (u8)magic[i]) return 0;
    to = le32(file + 0x18);
    size = le32(file + 0x1c);
    if (size > bytes - 0x800u) size = bytes - 0x800u;
    for (u32 i = 0; i < size; ++i) p->ram[(to + i) & (PS1_RAM_BYTES - 1u)] = file[0x800u + i];
    c->pc = le32(file + 0x10);
    c->next_pc = c->pc + 4u;
    c->branch = c->slot = c->load_reg = c->load_value = 0;
    c->r[28] = le32(file + 0x14);
    stack = le32(file + 0x30);
    if (stack) c->r[29] = c->r[30] = stack + le32(file + 0x34);
    return 1;
}
