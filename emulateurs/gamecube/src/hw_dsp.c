/* GC.XOA (GPL-2.0): the DSP interface (mailboxes, a high-level stand-in for the DSP, ARAM and sound DMAs) and the AI.
 *
 * The DSP itself runs no code here. Its stand-in answers what the SDK's OS and DSP library wait for:
 *   - once started (CSR's HALT cleared after a reset), the ROM's first mail GC_DSP_ROM_READY, 10 000 cycles later;
 *   - in the ROM, mail pairs (a GC_DSP_BOOT_* command, then its value) describe a task; START boots it: the code's
 *     bytes in MEM1 are summed (gc_crc32, to tell microcodes apart later), and GC_DSP_TASK_INIT comes 100 000
 *     cycles later with the DSP interrupt;
 *   - a task's mails are taken and counted, never answered in this step (AX and the others come later).
 * A mail to the DSP is taken 1 000 cycles after its low half is written (not while the DSP is halted); a mail from
 * the DSP waits in a queue of 8 and the next one shows 500 cycles after the processor took the one before.
 *
 * ARAM DMA (0x20 to 0x2A): bytes copied at once, the transfer busy for 100 + 6 cycles a byte (the ARAM's 81 MB/s),
 * then ARINT. The ARAM's address keeps 26 bits (a space of 64 MiB that wraps; the SDK writes 10 bits in its high
 * half) of which only the first 16 MiB hold memory, as on a console without an expansion: read there, the space
 * gives zeros, written, it keeps nothing (the SDK's ARInit writes and reads back at 16 MiB to learn the ARAM's size,
 * so a mirror would make it believe in an expansion). The MEM1 side is cut at MEM1's end.
 *
 * AI DMA (0x30 to 0x3A): a block of 32-byte pieces read from MEM1, a piece each 8 frames of the DMA's rate (AICR
 * bit 6: 32 kHz, else 48 kHz); AIDINT when a block is latched (the program then gives the next). A frame is two
 * big-endian 16-bit samples, the first for the right channel and the second for the left; the host takes them,
 * left then right, from g->ai.out (gc_ai_take).
 *
 * The AI (0xCC006C00): AICR, the volume, the sample counter of the disc's streamed sound (counting at the
 * streaming rate while PSTAT is set, interrupting at AIIT), nothing streamed yet. */
#include "gc.h"

#define ROM_START 10000u                /* cycles from the DSP's start to its first mail */
#define TASK_START 100000u              /* from START to the task's first mail */
#define MAIL_TAKEN 1000u                /* from a mail written to the DSP to the DSP taking it */
#define MAIL_NEXT 500u                  /* from a mail taken by the processor to the next one shown */
#define DSP_INTS (GC_DSP_AIDINT | GC_DSP_ARINT | GC_DSP_DSPINT)
#define DSP_KEPT (GC_DSP_HALT | GC_DSP_AIDINTMSK | GC_DSP_ARINTMSK | GC_DSP_DSPINTMSK | GC_DSP_INIT)
#define AI_PLAY 0x8000u                 /* 0x36: the AI DMA plays */
#define AI_BLOCKS 0x7FFFu               /* 0x36: its length in 32-byte pieces */
#define MM_MASK 0x03FFFFE0u             /* a main memory address of the DMAs */
#define ARAM_ADDRESS 0x03FFFFE0u        /* the ARAM address the DMA keeps: 26 bits, 32-byte steps */
#define ARAM_SPACE 0x04000000u          /* where it wraps; only its first GC_ARAM_BYTES hold memory */

/* AICR (0xCC006C00). */
#define AICR_PSTAT 0x01u                /* the streamed sound plays: the sample counter runs */
#define AICR_AFR 0x02u                  /* its rate: 1 = 48 kHz, 0 = 32 kHz */
#define AICR_INTMSK 0x04u
#define AICR_INT 0x08u                  /* a 1 written clears it */
#define AICR_INTVLD 0x10u               /* 1: no interrupt at AIIT */
#define AICR_SCRESET 0x20u              /* a 1 written: the counter back to 0 */
#define AICR_DMA_32K 0x40u              /* the AI DMA's rate: 1 = 32 kHz, 0 = 48 kHz */

static u32 running(const struct gc_dsp *d) { return d->state != GC_DSP_STOPPED; }

static void dsp_line(struct gc *g) {
    u32 c = g->dsp.csr;
    gc_pi_set(g, GC_INT_DSP, (c & (c >> 1) & DSP_INTS) != 0u);
}

/* A mail the DSP will post `delay` cycles from now (after those queued before it), with its interrupt or not. */
static void dsp_later(struct gc *g, u32 mail, u32 interrupt, u32 delay) {
    struct gc_dsp *d = &g->dsp;
    if (d->queued >= GC_DSP_MAILS) return;
    if (!d->queued) d->queue_wait = delay;
    if (interrupt) d->queue_interrupt |= 1u << d->queued;
    else d->queue_interrupt &= ~(1u << d->queued);
    d->queue[d->queued++] = mail;
    gc_soon(g);
}

/* The oldest queued mail into the mailbox the processor reads. */
static void dsp_post(struct gc *g) {
    struct gc_dsp *d = &g->dsp;
    u32 mail = d->queue[0], interrupt = d->queue_interrupt & 1u;
    for (u32 i = 1; i < d->queued && i < GC_DSP_MAILS; ++i) d->queue[i - 1u] = d->queue[i];
    d->queued--;
    d->queue_interrupt >>= 1;
    d->from_dsp = mail | GC_MAIL_FULL;
    d->mails_out++;
    if (interrupt) {
        d->csr |= GC_DSP_DSPINT;
        dsp_line(g);
    }
}

/* START: the task the boot mails described begins. */
static void dsp_task(struct gc *g) {
    struct gc_dsp *d = &g->dsp;
    u32 at = gc_phys(d->iram_mram), n = 0;
    if (at < GC_MEM1_BYTES) {
        n = GC_MEM1_BYTES - at;
        if (n > d->iram_length) n = d->iram_length;
        if (n > 0x10000u) n = 0x10000u;
    }
    d->ucode_bytes = n;
    d->ucode_crc = n ? gc_crc32(0, g->mem1 + at, n) : 0u;
    d->ucodes++;
    d->state = GC_DSP_TASK;
    dsp_later(g, GC_DSP_TASK_INIT, 1, TASK_START);
}

/* The DSP takes mail m (its top bit, the mailbox's "full", already cleared). */
static void dsp_take(struct gc *g, u32 m) {
    struct gc_dsp *d = &g->dsp;
    u32 command = d->boot_command;
    if (d->state != GC_DSP_ROM) return;                 /* a task's mails: counted, not answered yet */
    if (!command) {
        u32 c = m | 0x80000000u;
        if ((m & 0x7FFF0000u) == 0x00F30000u &&
            (c == GC_DSP_BOOT_IRAM_MRAM || c == GC_DSP_BOOT_IRAM_ADDR || c == GC_DSP_BOOT_IRAM_LENGTH ||
             c == GC_DSP_BOOT_DRAM_MRAM || c == GC_DSP_BOOT_START))
            d->boot_command = c;
        return;                                         /* any other mail in the ROM: ignored */
    }
    d->boot_command = 0;
    switch (command) {
    case GC_DSP_BOOT_IRAM_MRAM: d->iram_mram = m; break;
    case GC_DSP_BOOT_IRAM_ADDR: d->iram_addr = m; break;
    case GC_DSP_BOOT_IRAM_LENGTH: d->iram_length = m; break;
    case GC_DSP_BOOT_DRAM_MRAM: d->dram_mram = m; break;
    default:
        d->start = m;
        dsp_task(g);
        break;
    }
}

static void mail_in(struct gc *g) {
    struct gc_dsp *d = &g->dsp;
    u32 m = d->to_dsp & ~GC_MAIL_FULL;
    d->to_dsp = m;
    d->to_dsp_wait = 0;
    d->mails_in++;
    dsp_take(g, m);
}

/* ---- ARAM DMA ---- */

/* The transfer, at once: MEM1 [mm, mm + n) (the count, cut at MEM1's end: 24 MiB at most, so the ARAM's space wraps
 * once at most) to or from the ARAM's space from `ar`, piece by piece: the 16 MiB fitted, then the empty rest of the
 * 64 MiB (zeros toward MEM1, nothing kept from it). Every piece is a multiple of 32 bytes. */
static void aram_start(struct gc *g) {
    struct gc_dsp *d = &g->dsp;
    u32 length = d->ar_count & 0x7FFFFFE0u, mm = d->ar_mm & MM_MASK, ar = d->ar_aram & ARAM_ADDRESS, n = length;
    u32 to_mem1 = d->ar_count & 0x80000000u;
    if (mm >= GC_MEM1_BYTES) n = 0;
    else if (n > GC_MEM1_BYTES - mm) n = GC_MEM1_BYTES - mm;
    while (n) {
        u32 room = ar < GC_ARAM_BYTES ? GC_ARAM_BYTES - ar : ARAM_SPACE - ar, piece = n < room ? n : room;
        if (ar < GC_ARAM_BYTES) {
            if (to_mem1) __builtin_memcpy(g->mem1 + mm, g->aram + ar, piece);
            else __builtin_memcpy(g->aram + ar, g->mem1 + mm, piece);
        } else if (to_mem1) {
            __builtin_memset(g->mem1 + mm, 0, piece);
        }
        mm += piece;
        ar = (ar + piece) & (ARAM_SPACE - 1u);
        n -= piece;
    }
    d->ar_dmas++;
    d->ar_bytes += length;
    d->csr |= GC_DSP_DMA_BUSY;
    d->ar_wait = 100u + 6u * (length > 0x02000000u ? 0x02000000u : length);
    gc_soon(g);
}

static void aram_end(struct gc *g) {
    struct gc_dsp *d = &g->dsp;
    u32 length = d->ar_count & 0x7FFFFFE0u;
    d->csr &= ~GC_DSP_DMA_BUSY;
    d->ar_wait = 0;
    d->ar_mm = (d->ar_mm + length) & MM_MASK;
    d->ar_aram = (d->ar_aram + length) & ARAM_ADDRESS;
    d->ar_count &= 0x80000000u;
    d->csr |= GC_DSP_ARINT;
    dsp_line(g);
}

/* ---- AI DMA ---- */

static u32 piece_cycles(const struct gc *g) {         /* 8 frames: 8 x 486 MHz / the rate */
    return (g->ai.control & AICR_DMA_32K) ? 121500u : 81000u;
}

static u32 sound_on(const struct gc_dsp *d) { return (d->ai_control & AI_PLAY) && d->ai_left; }

static s16 sample(u32 v) { return (s16)(v >= 0x8000u ? (s32)v - 0x10000 : (s32)v); }

/* A block latched from the registers as they are: AIDINT (a length of 0 plays nothing). */
static void sound_latch(struct gc *g) {
    struct gc_dsp *d = &g->dsp;
    u32 length = d->ai_control & AI_BLOCKS;
    if (!length) {
        d->ai_left = 0;
        return;
    }
    d->ai_at = d->ai_start & MM_MASK;
    d->ai_left = length;
    d->ai_blocks++;
    d->csr |= GC_DSP_AIDINT;
    dsp_line(g);
}

/* A 32-byte piece played: its 8 frames to the host's ring (the oldest dropped when it is full). */
static void sound_piece(struct gc *g) {
    struct gc_dsp *d = &g->dsp;
    struct gc_ai *a = &g->ai;
    u32 piece = piece_cycles(g);
    const u8 *p = gc_mem1(g, d->ai_at, 32);
    d->ai_units = d->ai_units >= piece ? d->ai_units - piece : 0u;
    for (u32 f = 0; f < 8u; ++f) {
        u32 at = (a->made & (GC_AI_OUT - 1u)) * 2u;
        a->out[at] = p ? sample(gc_be16(p + 4u * f + 2u)) : 0;      /* left: the frame's second sample */
        a->out[at + 1u] = p ? sample(gc_be16(p + 4u * f)) : 0;      /* right: its first */
        a->made++;
    }
    if (a->made - a->taken > GC_AI_OUT) a->taken = a->made - GC_AI_OUT;
    d->ai_at = (d->ai_at + 32u) & MM_MASK;
    if (d->ai_left) d->ai_left--;
    if (!d->ai_left && (d->ai_control & AI_PLAY)) sound_latch(g);
}

/* ---- time ---- */

void gc_dsp_advance(struct gc *g, u32 cycles) {
    struct gc_dsp *d = &g->dsp;
    for (u32 guard = 0; guard < 100000u; ++guard) {
        u32 take = (d->to_dsp & GC_MAIL_FULL) && running(d);
        u32 post = d->queued && running(d) && !(d->from_dsp & GC_MAIL_FULL);
        u32 dma = (d->csr & GC_DSP_DMA_BUSY) != 0u;
        u32 sound = sound_on(d), piece = piece_cycles(g), step = cycles, due = 0;
        if (take && d->to_dsp_wait < step) step = d->to_dsp_wait;
        if (post && d->queue_wait < step) step = d->queue_wait;
        if (dma && d->ar_wait < step) step = d->ar_wait;
        if (sound) {
            u32 t = d->ai_units < piece ? piece - d->ai_units : 0u;
            if (t < step) step = t;
        }
        /* `step` cycles pass for everything that counts */
        if (d->to_dsp & GC_MAIL_FULL) d->to_dsp_wait = d->to_dsp_wait > step ? d->to_dsp_wait - step : 0u;
        if (d->queued && running(d)) d->queue_wait = d->queue_wait > step ? d->queue_wait - step : 0u;
        if (dma) d->ar_wait = d->ar_wait > step ? d->ar_wait - step : 0u;
        if (sound) d->ai_units += step;
        cycles -= step;
        /* then what is due now, in a fixed order */
        if (take && !d->to_dsp_wait) {
            mail_in(g);
            due = 1;
        }
        if (dma && !d->ar_wait) {
            aram_end(g);
            due = 1;
        }
        if (sound && d->ai_units >= piece) {
            sound_piece(g);
            due = 1;
        }
        if (d->queued && running(d) && !(d->from_dsp & GC_MAIL_FULL) && !d->queue_wait) {
            dsp_post(g);
            due = 1;
        }
        if (!cycles && !due) break;
    }
}

u32 gc_dsp_next(const struct gc *g) {
    const struct gc_dsp *d = &g->dsp;
    u32 best = 0xFFFFFFFFu;
    if ((d->to_dsp & GC_MAIL_FULL) && running(d) && d->to_dsp_wait < best) best = d->to_dsp_wait;
    if (d->queued && running(d) && !(d->from_dsp & GC_MAIL_FULL) && d->queue_wait < best) best = d->queue_wait;
    if ((d->csr & GC_DSP_DMA_BUSY) && d->ar_wait < best) best = d->ar_wait;
    if (sound_on(d)) {
        u32 piece = piece_cycles(g), t = d->ai_units < piece ? piece - d->ai_units : 0u;
        if (t < best) best = t;
    }
    return best;
}

/* ---- the registers (0xCC005000) ---- */

void gc_dsp_reset(struct gc *g) {
    __builtin_memset(&g->dsp, 0, sizeof(g->dsp));
    g->dsp.csr = GC_DSP_HALT;
    g->dsp.state = GC_DSP_STOPPED;
    g->dsp.ar_mode = 1;
    dsp_line(g);
}

static void csr_write(struct gc *g, u32 value) {
    struct gc_dsp *d = &g->dsp;
    u32 c = d->csr;
    c &= ~(value & DSP_INTS);                           /* AIDINT, ARINT, DSPINT: a 1 clears */
    c = (c & ~DSP_KEPT) | (value & DSP_KEPT);           /* HALT, the three masks, INIT: kept */
    c &= ~(u32)(GC_DSP_RES | GC_DSP_PIINT | GC_DSP_INIT_CODE);       /* read 0; DMA busy stays as it is */
    d->csr = (u16)c;
    if (value & GC_DSP_PIINT) d->pokes++;
    if (value & GC_DSP_RES) {                           /* the DSP reset: stopped, nothing kept for it */
        d->state = GC_DSP_STOPPED;
        d->queued = d->queue_wait = d->queue_interrupt = 0;
        d->to_dsp = d->to_dsp_wait = d->from_dsp = 0;
        d->boot_command = 0;
    }
    if (c & GC_DSP_HALT) d->state = GC_DSP_STOPPED;    /* the mails queued stay */
    else if (d->state == GC_DSP_STOPPED) {
        d->state = GC_DSP_ROM;                          /* its ROM runs: its first mail, no interrupt */
        dsp_later(g, GC_DSP_ROM_READY, 0, ROM_START);
    }
    dsp_line(g);
    gc_soon(g);
}

static void sound_control(struct gc *g, u32 value) {
    struct gc_dsp *d = &g->dsp;
    u32 was = d->ai_control & AI_PLAY;
    d->ai_control = value;
    if (!(value & AI_PLAY)) d->ai_units = 0;            /* stops at once */
    else if (!was) {
        d->ai_units = 0;
        sound_latch(g);                                 /* play from 0 to 1: the block latched, AIDINT */
    }
    gc_soon(g);
}

u32 gc_dsp_read16(struct gc *g, u32 offset) {
    struct gc_dsp *d = &g->dsp;
    u32 v;
    switch (offset & 0x7Eu) {
    case 0x00: return d->to_dsp >> 16;                  /* bit 15: still full */
    case 0x02: return d->to_dsp & 0xFFFFu;
    case 0x04: return d->from_dsp >> 16;                /* bit 15: a mail is there */
    case 0x06:
        v = d->from_dsp & 0xFFFFu;
        if (d->from_dsp & GC_MAIL_FULL) {               /* read: taken; the next one shows a little later */
            d->from_dsp &= ~GC_MAIL_FULL;
            if (d->queued) {
                if (d->queue_wait < MAIL_NEXT) d->queue_wait = MAIL_NEXT;
                gc_soon(g);
            }
        }
        return v;
    case 0x0A: return d->csr;
    case 0x12: return d->ar_size;
    case 0x16: return d->ar_mode | 1u;                  /* bit 0: the ARAM is ready, always */
    case 0x1A: return d->ar_refresh;
    case 0x20: return d->ar_mm >> 16;
    case 0x22: return d->ar_mm & 0xFFFFu;
    case 0x24: return d->ar_aram >> 16;
    case 0x26: return d->ar_aram & 0xFFFFu;
    case 0x28: return d->ar_count >> 16;
    case 0x2A: return d->ar_count & 0xFFFFu;
    case 0x30: return d->ai_start >> 16;
    case 0x32: return d->ai_start & 0xFFFFu;
    case 0x36: return d->ai_control & 0xFFFFu;
    case 0x3A: return d->ai_left & 0xFFFFu;
    default: return d->reg[(offset & 0x7Eu) >> 1];
    }
}

void gc_dsp_write16(struct gc *g, u32 offset, u32 value) {
    struct gc_dsp *d = &g->dsp;
    offset &= 0x7Eu;
    value &= 0xFFFFu;
    d->reg[offset >> 1] = (u16)value;
    switch (offset) {
    case 0x02:                                          /* the mail's low half: it is sent */
        d->to_dsp = (((u32)d->reg[0] << 16) | value) | GC_MAIL_FULL;
        d->to_dsp_wait = MAIL_TAKEN;
        gc_soon(g);
        break;
    case 0x0A: csr_write(g, value); break;
    case 0x12: d->ar_size = (u16)value; break;
    case 0x16: d->ar_mode = (u16)value; break;
    case 0x1A: d->ar_refresh = (u16)value; break;
    case 0x20: d->ar_mm = ((value << 16) | (d->ar_mm & 0xFFFFu)) & MM_MASK; break;
    case 0x22: d->ar_mm = ((d->ar_mm & 0xFFFF0000u) | value) & MM_MASK; break;
    case 0x24: d->ar_aram = ((value << 16) | (d->ar_aram & 0xFFFFu)) & ARAM_ADDRESS; break;
    case 0x26: d->ar_aram = ((d->ar_aram & 0xFFFF0000u) | value) & ARAM_ADDRESS; break;
    case 0x28: d->ar_count = (value << 16) | (d->ar_count & 0xFFFFu); break;
    case 0x2A:                                          /* the count's low half: the transfer starts */
        d->ar_count = (d->ar_count & 0xFFFF0000u) | value;
        aram_start(g);
        break;
    case 0x30: d->ai_start = ((value << 16) | (d->ai_start & 0xFFFFu)) & MM_MASK; break;
    case 0x32: d->ai_start = ((d->ai_start & 0xFFFF0000u) | value) & MM_MASK; break;
    case 0x36: sound_control(g, value); break;
    default: break;                                     /* 0x04, 0x06, 0x3A and the others: kept in reg[] only */
    }
}

/* ---------------------------------------------------------------- the AI (0xCC006C00) */

static void ai_line(struct gc *g) {
    u32 c = g->ai.control;
    gc_pi_set(g, GC_INT_AI, (c & AICR_INT) && (c & AICR_INTMSK));
}

/* Half-cycles a streamed sample takes: 486 MHz / 48 kHz = 10125 cycles, / 32 kHz = 15187.5. */
static u32 half_cycles(const struct gc *g) { return (g->ai.control & AICR_AFR) ? 20250u : 30375u; }

void gc_ai_reset(struct gc *g) {
    __builtin_memset(&g->ai, 0, sizeof(g->ai));
    ai_line(g);
}

u32 gc_ai_read32(struct gc *g, u32 offset) {
    const struct gc_ai *a = &g->ai;
    switch (offset & 0x0Cu) {
    case 0x00: return a->control;
    case 0x04: return a->volume;
    case 0x08: return a->samples;
    default: return a->interrupt_at;
    }
}

void gc_ai_write32(struct gc *g, u32 offset, u32 value, u32 mask) {
    struct gc_ai *a = &g->ai;
    u32 v = value & mask, keep;
    switch (offset & 0x0Cu) {
    case 0x00:
        keep = mask & ~(AICR_INT | AICR_SCRESET);
        a->control &= ~(v & AICR_INT);                  /* AIINT: a 1 clears */
        a->control = (a->control & ~keep) | (value & keep);
        if (v & AICR_SCRESET) a->samples = a->units = 0;
        ai_line(g);
        gc_soon(g);
        break;
    case 0x04: a->volume = (a->volume & ~mask) | v; break;
    case 0x08: break;                                   /* the counter: read only */
    default:
        a->interrupt_at = (a->interrupt_at & ~mask) | v;
        gc_soon(g);
        break;
    }
}

void gc_ai_advance(struct gc *g, u32 cycles) {
    struct gc_ai *a = &g->ai;
    u32 per = half_cycles(g);
    if (!(a->control & AICR_PSTAT)) return;
    while (cycles) {
        u32 chunk = cycles > 0x40000000u ? 0x40000000u : cycles, n;
        cycles -= chunk;
        a->units += chunk * 2u;
        n = a->units / per;
        a->units -= n * per;
        if (n) {
            u32 before = a->samples;
            a->samples += n;
            if (!(a->control & AICR_INTVLD) && a->interrupt_at - before - 1u < n) a->control |= AICR_INT;
        }
    }
    ai_line(g);
}

u32 gc_ai_next(const struct gc *g) {
    const struct gc_ai *a = &g->ai;
    u32 per = half_cycles(g), distance, need;
    if (!(a->control & AICR_PSTAT) || (a->control & (AICR_INTVLD | AICR_INT))) return 0xFFFFFFFFu;
    distance = a->interrupt_at - a->samples;
    if (!distance) return 0xFFFFFFFFu;                  /* reached already: next time round, 2^32 samples on */
    if (distance > 65536u) distance = 65536u;           /* far: a visit on the way */
    need = distance * per;                              /* half-cycles */
    return need <= a->units ? 1u : (need - a->units + 1u) / 2u;
}

u32 gc_ai_take(struct gc *g, s16 *out, u32 most) {
    struct gc_ai *a = &g->ai;
    u32 n = a->made - a->taken;
    if (n > GC_AI_OUT) {
        a->taken = a->made - GC_AI_OUT;
        n = GC_AI_OUT;
    }
    if (n > most) n = most;
    for (u32 i = 0; i < n; ++i) {
        u32 at = ((a->taken + i) & (GC_AI_OUT - 1u)) * 2u;
        out[2u * i] = a->out[at];
        out[2u * i + 1u] = a->out[at + 1u];
    }
    a->taken += n;
    return n;
}

u32 gc_ai_rate(const struct gc *g) { return (g->ai.control & AICR_DMA_32K) ? 32000u : 48000u; }
