/* GC.XOA (GPL-2.0): the disc drive (DI), the pads (SI) and the external interface (EXI: SRAM, clock, UART).
 *
 * DI (0xCC006000). A command (DICMDBUF0's top byte) starts when DICR's TSTART is written and ends `latency`
 * cycles later (more for each KiB a read moves): its effect then (the bytes copied, IMM), TSTART cleared, TCINT or
 * DEINT. Reads come from the host's disc (host.disc_read), every offset and length checked against the disc and
 * MEM1. hw_own[0-3] keep the command's registers from its start to its end (hw.c).
 *
 * SI (0xCC006400). At each field (gc_si_field, from vi.c) every channel the poll register enables is answered:
 * a plugged pad's buttons, sticks and triggers (the answer of analog mode 3), or "no answer". COMCSR transfers
 * answer the identify, poll and origin commands of a standard pad in the I/O buffer.
 *
 * EXI (0xCC006800, three channels of 0x14 bytes). Only channel 0's device 1 answers: the IPL's chip. Its first
 * four bytes written after it is selected are a command (bit 31: write; bits 6-29: an address); then the clock
 * (0x800000, seconds since 2000), the SRAM (0x800004, 64 bytes) or the UART (0x800400: text for g->tty). No
 * memory card, no font ROM: everything else reads 0. A channel's gc_exi_channel.has_command counts the command
 * bytes gathered since the device was selected (4: the command is known). */
#include "gc.h"

/* ---------------------------------------------------------------- DI */

#define DI_BRK 0x01u
#define DI_DEINT 0x04u
#define DI_TCINT 0x10u
#define DI_BRKINT 0x40u
#define DI_INTS (DI_DEINT | DI_TCINT | DI_BRKINT)
#define DI_MASKS 0x2Au                  /* DEINTMSK, TCINTMSK, BRKINTMSK */
#define DI_TSTART 0x01u
#define DI_DMA 0x02u
#define DI_ADDRESS 0x03FFFFE0u

static void di_line(struct gc *g) {
    u32 s = g->di.sr;
    gc_pi_set(g, GC_INT_DI, (s & (s << 1) & DI_INTS) != 0u);
}

void gc_di_reset(struct gc *g) {
    __builtin_memset(&g->di, 0, sizeof(g->di));
    g->di.latency = 486000u;            /* about 1 ms a command */
    g->di.per_kib = 162000u;            /* and 3 MB/s, the real drive's pace */
    for (u32 i = 0; i < 4u; ++i) g->hw_own[i] = 0;
    di_line(g);
}

static void di_start(struct gc *g) {
    struct gc_di *d = &g->di;
    u32 op = d->cmd[0] >> 24, kib = 0;
    u64 wait;
    d->trail[d->commands & 31u] = (u8)op;
    d->commands++;
    g->hw_own[0] = d->cmd[0];
    g->hw_own[1] = d->cmd[1];
    g->hw_own[2] = d->cmd[2];
    g->hw_own[3] = d->cr;
    if (op == GC_DI_READ && (d->cr & DI_DMA)) {
        u32 n = ((d->cmd[0] >> 16) & 0xFFu) == 0x40u ? 0x20u : d->cmd[2];
        if (n > d->length) n = d->length;
        kib = (n >> 10) + ((n & 1023u) != 0u);
    }
    wait = (u64)d->latency + (u64)d->per_kib * kib;
    d->wait = wait > 0x7FFFFFFFu ? 0x7FFFFFFFu : (u32)wait;
    if (!d->wait) d->wait = 1;
    d->cr |= DI_TSTART;
    gc_soon(g);
}

/* 0xA8: bytes of the disc to MAR (DMA) or its first 4 into IMM. 0 or an error code. */
static u32 di_read(struct gc *g, u32 c0, u32 c1, u32 c2, u32 dma) {
    struct gc_di *d = &g->di;
    u64 offset = (u64)c1 << 2;
    u32 want = c2;
    if (!g->host.disc_bytes || !g->host.disc_read) return GC_DI_ERR_NO_DISC;
    if (((c0 >> 16) & 0xFFu) == 0x40u) {               /* the disc's ID */
        offset = 0;
        want = 0x20u;
    }
    if (dma) {
        u32 n = want < d->length ? want : d->length;
        u8 *p = gc_mem1(g, d->mar, n);
        if (offset + n > g->host.disc_bytes || !p) return GC_DI_ERR_RANGE;
        if (n && g->host.disc_read(g->host.self, (u32)offset, p, n) != n) return GC_DI_ERR_RANGE;
        d->mar = (d->mar + n) & DI_ADDRESS;
        d->length = (d->length - n) & DI_ADDRESS;
        d->reads++;
        d->bytes += n;
        return 0;
    } else {
        u8 four[4];
        if (offset + 4u > g->host.disc_bytes) return GC_DI_ERR_RANGE;
        if (g->host.disc_read(g->host.self, (u32)offset, four, 4) != 4u) return GC_DI_ERR_RANGE;
        d->imm = gc_be32(four);
        d->reads++;
        d->bytes += 4;
        return 0;
    }
}

/* 0x12: the drive's identity, 0x20 bytes. */
static u32 di_inquiry(struct gc *g, u32 dma) {
    static const u8 answer[8] = {0x00, 0x00, 0x00, 0x02, 0x20, 0x02, 0x04, 0x02};
    struct gc_di *d = &g->di;
    u32 n;
    u8 *p;
    if (!dma) {
        d->imm = 0x00000002u;
        return 0;
    }
    n = d->length < 0x20u ? d->length : 0x20u;
    p = gc_mem1(g, d->mar, n);
    if (!p) return GC_DI_ERR_RANGE;
    for (u32 i = 0; i < n; ++i) p[i] = i < 8u ? answer[i] : 0u;
    d->mar = (d->mar + n) & DI_ADDRESS;
    d->length = (d->length - n) & DI_ADDRESS;
    return 0;
}

static void di_end(struct gc *g) {
    struct gc_di *d = &g->di;
    u32 c0 = g->hw_own[0], dma = g->hw_own[3] & DI_DMA, error = 0;
    d->wait = 0;
    d->cr &= ~DI_TSTART;
    switch (c0 >> 24) {
    case GC_DI_READ: error = di_read(g, c0, g->hw_own[1], g->hw_own[2], dma); break;
    case GC_DI_INQUIRY: error = di_inquiry(g, dma); break;
    case GC_DI_SEEK: case GC_DI_STREAM: case GC_DI_STOP: case GC_DI_AUDIO_CONFIG: break;
    case GC_DI_STREAM_STATUS: d->imm = 0; break;
    case GC_DI_ERROR:
        d->imm = d->error;
        d->error = 0;
        break;
    default: error = GC_DI_ERR_COMMAND; break;
    }
    if (error) {
        d->error = error;
        d->errors++;
        d->sr |= DI_DEINT;
    } else {
        d->sr |= DI_TCINT;
    }
    di_line(g);
}

u32 gc_di_read32(struct gc *g, u32 offset) {
    const struct gc_di *d = &g->di;
    switch (offset & 0x3Cu) {
    case 0x00: return d->sr;
    case 0x04: return (d->cvr & 6u) | (g->host.disc_bytes ? 0u : 1u);   /* bit 0: the cover is open */
    case 0x08: return d->cmd[0];
    case 0x0C: return d->cmd[1];
    case 0x10: return d->cmd[2];
    case 0x14: return d->mar;
    case 0x18: return d->length;
    case 0x1C: return d->cr;
    case 0x20: return d->imm;
    default: return 0;                                  /* 0x24 CFG and the rest */
    }
}

void gc_di_write32(struct gc *g, u32 offset, u32 value, u32 mask) {
    struct gc_di *d = &g->di;
    u32 v = value & mask;
    switch (offset & 0x3Cu) {
    case 0x00:
        d->sr &= ~(v & DI_INTS);                        /* the interrupts: a 1 clears */
        d->sr = ((d->sr & ~(mask & DI_MASKS)) | (v & DI_MASKS)) & (DI_INTS | DI_MASKS);
        if ((v & DI_BRK) && d->wait) {                  /* a break: the command under way is dropped */
            d->wait = 0;
            d->cr &= ~DI_TSTART;
            d->sr |= DI_BRKINT;
        }
        di_line(g);
        break;
    case 0x04:
        d->cvr &= ~(v & 4u);                            /* CVRINT (never set): a 1 clears */
        d->cvr = ((d->cvr & ~(mask & 2u)) | (v & 2u)) & 6u;
        break;
    case 0x08: d->cmd[0] = (d->cmd[0] & ~mask) | v; break;
    case 0x0C: d->cmd[1] = (d->cmd[1] & ~mask) | v; break;
    case 0x10: d->cmd[2] = (d->cmd[2] & ~mask) | v; break;
    case 0x14: d->mar = ((d->mar & ~mask) | v) & DI_ADDRESS; break;
    case 0x18: d->length = ((d->length & ~mask) | v) & DI_ADDRESS; break;
    case 0x1C:
        d->cr = ((d->cr & ~mask) | v) & 7u;
        if (d->wait) d->cr |= DI_TSTART;               /* one command at a time */
        else if (v & DI_TSTART) di_start(g);
        break;
    case 0x20: d->imm = (d->imm & ~mask) | v; break;
    default: break;
    }
}

void gc_di_advance(struct gc *g, u32 cycles) {
    struct gc_di *d = &g->di;
    if (!d->wait) return;
    if (d->wait > cycles) d->wait -= cycles;
    else di_end(g);
}

u32 gc_di_next(const struct gc *g) { return g->di.wait ? g->di.wait : 0xFFFFFFFFu; }

/* ---------------------------------------------------------------- SI */

#define SI_TCINT 0x80000000u
#define SI_TCINTMSK 0x40000000u
#define SI_COMERR 0x20000000u
#define SI_RDSTINT 0x10000000u
#define SI_RDSTINTMSK 0x08000000u
#define SI_KEPT (SI_TCINTMSK | SI_RDSTINTMSK | 0x007F0000u | 0x00007F00u | 0x00000006u)
#define SI_TSTART 0x00000001u
#define SI_RDST 0x20u                   /* SISR, a channel's bits (shifted by 24 - 8 x channel) */
#define SI_NOREP 0x08u
#define SI_ERRORS 0x0F0F0F0Fu           /* UNRUN, OVRUN, COLL, NOREP of every channel */

static u32 si_shift(u32 channel) { return 24u - 8u * (channel & 3u); }

static void si_line(struct gc *g) {
    struct gc_si *s = &g->si;
    u32 c;
    if (s->sr & 0x20202020u) s->comcsr |= SI_RDSTINT;  /* RDSTINT: some channel has an answer to read */
    else s->comcsr &= ~SI_RDSTINT;
    c = s->comcsr;
    gc_pi_set(g, GC_INT_SI, ((c & SI_TCINT) && (c & SI_TCINTMSK)) || ((c & SI_RDSTINT) && (c & SI_RDSTINTMSK)));
}

static u32 pad_high(const struct gc_pad *p) {
    return (((p->buttons & 0x1FFFu) | GC_PAD_USE_ORIGIN) << 16) | ((u32)p->stick_x << 8) | p->stick_y;
}

static u32 pad_low(const struct gc_pad *p) {
    return ((u32)p->c_x << 24) | ((u32)p->c_y << 16) | ((u32)p->l << 8) | p->r;
}

void gc_si_reset(struct gc *g) {
    __builtin_memset(&g->si, 0, sizeof(g->si));
    si_line(g);
}

void gc_si_field(struct gc *g) {
    struct gc_si *s = &g->si;
    u32 any = 0;
    if (g->host.pads_read) g->host.pads_read(g->host.self, g);
    for (u32 c = 0; c < 4u; ++c) {
        u32 shift = si_shift(c);
        if (!(s->poll & (0x80u >> c))) continue;
        any = 1;
        if (g->pads[c].plugged) {                       /* the answer to 0x400300 (analog mode 3) */
            s->in_hi[c] = pad_high(&g->pads[c]);
            s->in_lo[c] = pad_low(&g->pads[c]);
            s->sr &= ~(SI_NOREP << shift);
        } else {
            s->in_hi[c] = 0x80000000u;                  /* ERRSTAT: nothing answered */
            s->in_lo[c] = 0;
            s->sr |= SI_NOREP << shift;
        }
        s->sr |= SI_RDST << shift;
    }
    if (any) {
        s->polls++;
        si_line(g);
    }
}

static void si_transfer(struct gc *g) {
    struct gc_si *s = &g->si;
    u32 channel = (s->comcsr >> 1) & 3u, out = (s->comcsr >> 16) & 0x7Fu, in = (s->comcsr >> 8) & 0x7Fu, n = 0;
    const struct gc_pad *p = &g->pads[channel];
    u8 answer[10];
    if (!out) out = 128u;
    if (!in) in = 128u;
    s->comcsr &= ~SI_COMERR;
    if (p->plugged) {
        u32 high = pad_high(p), low = pad_low(p);
        switch (s->buffer[0]) {
        case 0x00: case 0xFF:                           /* identify: a standard pad */
            answer[0] = (u8)(GC_PAD_ID >> 16);
            answer[1] = (u8)(GC_PAD_ID >> 8);
            answer[2] = (u8)GC_PAD_ID;
            n = 3;
            break;
        case 0x40:                                      /* poll */
            gc_put_be32(answer, high);
            gc_put_be32(answer + 4, low);
            n = 8;
            break;
        case 0x41: case 0x42:                           /* origin, calibrate */
            answer[0] = (u8)(high >> 24);
            answer[1] = (u8)(high >> 16);
            answer[2] = p->stick_x;
            answer[3] = p->stick_y;
            answer[4] = p->c_x;
            answer[5] = p->c_y;
            answer[6] = p->l;
            answer[7] = p->r;
            answer[8] = answer[9] = 0;
            n = 10;
            break;
        default: break;                                 /* not a command of a pad: no answer */
        }
    }
    if (!n) {
        s->comcsr |= SI_COMERR;
        s->sr |= SI_NOREP << si_shift(channel);
    }
    for (u32 i = 0; i < n && i < in; ++i) s->buffer[i] = answer[i];
    s->comcsr |= SI_TSTART;
    s->wait = 10000u + 1000u * (out + in);
    s->transfers++;
    gc_soon(g);
}

u32 gc_si_read32(struct gc *g, u32 offset) {
    struct gc_si *s = &g->si;
    offset &= 0xFCu;
    if (offset < 0x30u) {
        u32 c = offset / 12u, v;
        switch (offset - 12u * c) {
        case 0: return s->out[c];
        case 4:                                         /* read: this channel's answer is taken */
            v = s->in_hi[c];
            s->sr &= ~(SI_RDST << si_shift(c));
            si_line(g);
            return v;
        default: return s->in_lo[c];
        }
    }
    switch (offset) {
    case 0x30: return s->poll;
    case 0x34: return s->comcsr;
    case 0x38: return s->sr;
    case 0x3C: return s->exilk;
    default: return offset >= 0x80u ? gc_be32(s->buffer + (offset - 0x80u)) : 0u;
    }
}

void gc_si_write32(struct gc *g, u32 offset, u32 value, u32 mask) {
    struct gc_si *s = &g->si;
    u32 v = value & mask;
    offset &= 0xFCu;
    if (offset < 0x30u) {
        u32 c = offset / 12u;
        if (offset == 12u * c) s->out[c] = (s->out[c] & ~mask) | v;
        return;                                         /* the answers: read only */
    }
    switch (offset) {
    case 0x30: s->poll = (s->poll & ~mask) | v; break;
    case 0x34:
        s->comcsr &= ~(v & SI_TCINT);                   /* TCINT: a 1 clears */
        s->comcsr = (s->comcsr & ~(mask & SI_KEPT)) | (v & SI_KEPT);
        if ((v & SI_TSTART) && !s->wait) si_transfer(g);
        si_line(g);
        break;
    case 0x38: s->sr &= ~(v & SI_ERRORS); break;       /* bit 31 (WR): nothing more to do */
    case 0x3C: s->exilk = (s->exilk & ~mask) | v; break;
    default:
        if (offset >= 0x80u)
            for (u32 k = 0; k < 4u; ++k)
                if ((mask >> (24u - 8u * k)) & 0xFFu) s->buffer[offset - 0x80u + k] = (u8)(value >> (24u - 8u * k));
        break;
    }
}

void gc_si_advance(struct gc *g, u32 cycles) {
    struct gc_si *s = &g->si;
    if (!s->wait) return;
    if (s->wait > cycles) {
        s->wait -= cycles;
        return;
    }
    s->wait = 0;
    s->comcsr &= ~SI_TSTART;
    s->comcsr |= SI_TCINT;
    si_line(g);
}

u32 gc_si_next(const struct gc *g) { return g->si.wait ? g->si.wait : 0xFFFFFFFFu; }

/* ---------------------------------------------------------------- EXI */

#define EXI_W1C 0x080Au                 /* EXIINT, TCINT, EXTINT: a 1 clears */
#define EXI_KEPT 0x27F5u                /* the masks, CLK, CS, ROMDIS */
#define EXI_TCINT 0x0008u
#define EXI_TSTART 0x01u
#define EXI_DMA 0x02u
#define EXI_NONE 3u                     /* no device selected */

static void exi_line(struct gc *g) {
    u32 on = 0;
    for (u32 n = 0; n < 3u; ++n) {
        u32 s = g->exi.ch[n].csr;
        if (s & (s >> 1) & 0x405u) on = 1;             /* (EXIINT, TCINT, EXTINT) and their masks */
    }
    gc_pi_set(g, GC_INT_EXI, on);
}

static u32 exi_device(u32 csr) {
    u32 cs = (csr >> 7) & 7u;
    return (cs & 1u) ? 0u : (cs & 2u) ? 1u : (cs & 4u) ? 2u : EXI_NONE;
}

/* A byte through the IPL's chip: `out` (when `writing`) gives, the answer comes back. */
static u32 ipl_byte(struct gc *g, struct gc_exi_channel *c, u32 out, u32 writing) {
    u32 address, at, in = 0, write;
    out &= 0xFFu;
    if (c->has_command < 4u) {
        if (writing) {
            c->command = (c->command << 8) | out;
            if (++c->has_command == 4u) c->offset = 0;
        }
        return 0;
    }
    address = (c->command >> 6) & 0xFFFFFFu;
    write = c->command >> 31;
    at = c->offset++;
    if (address >= 0x800000u && address < 0x800004u) {                 /* the clock, high byte first */
        u32 shift = 24u - 8u * ((address - 0x800000u + at) & 3u);
        if (!write) in = (g->exi.rtc >> shift) & 0xFFu;
        else if (writing) g->exi.rtc = (g->exi.rtc & ~(0xFFu << shift)) | (out << shift);
    } else if (address >= 0x800004u && address < 0x800044u) {          /* the SRAM, wrapping in 64 */
        u32 k = (address - 0x800004u + at) & 63u;
        if (!write) in = g->exi.sram[k];
        else if (writing) g->exi.sram[k] = (u8)out;
    } else if (address >= 0x800400u) {                                 /* the UART */
        if (write && writing && ((out >= 0x20u && out < 0x7Fu) || out == 0x0Au)) gc_tty(g, out);
    }
    return in;                                          /* the font ROM (below 0x200000) is not here: 0 */
}

static u32 exi_byte(struct gc *g, u32 n, u32 out, u32 writing) {
    struct gc_exi_channel *c = &g->exi.ch[n];
    if (n == 0u && c->selected == 1u) return ipl_byte(g, c, out, writing);
    return 0;                                           /* cards, SP1, AD16: absent */
}

static void exi_transfer(struct gc *g, u32 n) {
    struct gc_exi_channel *c = &g->exi.ch[n];
    u32 rw = (c->cr >> 2) & 3u, bytes;
    if (c->cr & EXI_DMA) {
        u32 at = c->mar & 0x03FFFFE0u, length = c->length & 0x03FFFFE0u;
        if (at >= GC_MEM1_BYTES) length = 0;
        else if (length > GC_MEM1_BYTES - at) length = GC_MEM1_BYTES - at;
        for (u32 i = 0; i < length; ++i) {
            if (rw == 1u) exi_byte(g, n, g->mem1[at + i], 1);
            else g->mem1[at + i] = (u8)exi_byte(g, n, 0, 0);
        }
        bytes = length;
    } else {
        u32 k = ((c->cr >> 4) & 3u) + 1u, in = 0;
        for (u32 i = 0; i < k; ++i) {
            u32 shift = 24u - 8u * i;
            in |= exi_byte(g, n, c->data >> shift, rw != 0u) << shift;
        }
        if (rw != 1u) c->data = in;                     /* a read, or a read and write: what came back */
        bytes = k;
    }
    c->wait = 100u + 50u * bytes;
    c->cr |= EXI_TSTART;
    g->exi.transfers++;
    gc_soon(g);
}

void gc_sram_sum(struct gc *g) {
    u8 *s = g->exi.sram;
    u32 c1 = 0, c2 = 0;
    for (u32 i = 0x0Cu; i < 0x14u; i += 2u) {
        u32 w = gc_be16(s + i);
        c1 += w;
        c2 += w ^ 0xFFFFu;
    }
    gc_put_be16(s, c1 & 0xFFFFu);
    gc_put_be16(s + 2, c2 & 0xFFFFu);
}

void gc_exi_reset(struct gc *g) {
    struct gc_exi *e = &g->exi;
    __builtin_memset(e, 0, sizeof(*e));
    for (u32 n = 0; n < 3u; ++n) e->ch[n].selected = EXI_NONE;
    e->sram[0x12] = (u8)(g->config.language <= 5u ? g->config.language : 0u);
    e->sram[0x13] = 0x2C;
    gc_sram_sum(g);
    e->rtc = g->config.time_2000;
    exi_line(g);
}

u32 gc_exi_read32(struct gc *g, u32 offset) {
    u32 n, reg;
    const struct gc_exi_channel *c;
    offset &= 0x3Cu;
    n = offset / 0x14u;
    if (n > 2u) return 0;
    reg = offset - 0x14u * n;
    c = &g->exi.ch[n];
    switch (reg) {
    case 0x00: return c->csr & 0x2FFFu;                 /* EXT (bit 12): no card */
    case 0x04: return c->mar;
    case 0x08: return c->length;
    case 0x0C: return c->cr;
    default: return c->data;
    }
}

void gc_exi_write32(struct gc *g, u32 offset, u32 value, u32 mask) {
    u32 n, reg, v = value & mask;
    struct gc_exi_channel *c;
    offset &= 0x3Cu;
    n = offset / 0x14u;
    if (n > 2u) return;
    reg = offset - 0x14u * n;
    c = &g->exi.ch[n];
    switch (reg) {
    case 0x00: {
        u32 was = c->selected;
        c->csr &= ~(v & EXI_W1C);
        c->csr = (c->csr & ~(mask & EXI_KEPT)) | (v & EXI_KEPT);
        c->selected = exi_device(c->csr);
        if (c->selected != was) c->command = c->has_command = c->offset = 0;     /* a new selection */
        exi_line(g);
        break;
    }
    case 0x04: c->mar = ((c->mar & ~mask) | v) & 0x03FFFFE0u; break;
    case 0x08: c->length = ((c->length & ~mask) | v) & 0x03FFFFE0u; break;
    case 0x0C:
        c->cr = ((c->cr & ~mask) | v) & 0x3Fu;
        if (c->wait) c->cr |= EXI_TSTART;              /* one transfer at a time */
        else if (v & EXI_TSTART) exi_transfer(g, n);
        else c->cr &= ~EXI_TSTART;
        break;
    default: c->data = (c->data & ~mask) | v; break;
    }
}

void gc_exi_advance(struct gc *g, u32 cycles) {
    struct gc_exi *e = &g->exi;
    u32 ended = 0;
    e->rtc += cycles / GC_CPU_HZ;
    e->rtc_units += cycles % GC_CPU_HZ;
    if (e->rtc_units >= GC_CPU_HZ) {
        e->rtc_units -= GC_CPU_HZ;
        e->rtc++;
    }
    for (u32 n = 0; n < 3u; ++n) {
        struct gc_exi_channel *c = &e->ch[n];
        if (!c->wait) continue;
        if (c->wait > cycles) {
            c->wait -= cycles;
            continue;
        }
        c->wait = 0;
        c->cr &= ~EXI_TSTART;
        c->csr |= EXI_TCINT;
        ended = 1;
    }
    if (ended) exi_line(g);
}

u32 gc_exi_next(const struct gc *g) {
    u32 best = 0xFFFFFFFFu;
    for (u32 n = 0; n < 3u; ++n)
        if (g->exi.ch[n].wait && g->exi.ch[n].wait < best) best = g->exi.ch[n].wait;
    return best;
}
