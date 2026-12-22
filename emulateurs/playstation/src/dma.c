/* PS1.XOA (GPL-2.0): the transfers between the memory and the devices (ps1.h).
 *
 * Seven channels at 0x1F801080 + 16 n: the address (MADR), the count (BCR), the control (CHCR). 0 and 1: the film
 * decoder, in and out; 2: the picture's chip; 3: the disc drive; 4: the sound chip; 5: the expansion port; 6: the
 * clearing of an ordering table. 0x1F8010F0: which channels are let run; 0x1F8010F4: their interrupts.
 *
 * CHCR: bit 0 from the memory, bit 1 the address goes down, bits 9-10 the way it is paced (0 all at once, 1 by
 * blocks as the device asks, 2 a linked list for the picture's chip), bit 24 busy, bit 28 start. A transfer is done
 * whole the moment it is started: the processor never sees it under way. But for the film decoder's (mdec.c, since
 * 18 December 2026): those go as far as the decoder lets them at once, and the rest when it can (busy meanwhile);
 * by blocks, their address and count, written meanwhile, are where they go on from (ps1_mdec_dma_set). */
#include "ps1.h"

void ps1_dma_reset(struct ps1 *p) {
    for (u32 n = 0; n < 7u; ++n) p->dma.channel[n].madr = p->dma.channel[n].bcr = p->dma.channel[n].chcr = 0;
    p->dma.dpcr = 0x07654321u;
    p->dma.dicr = 0;
}

/* The interrupts' register: its top bit says one is asked and let through; interrupt 3 when it rises. */
static void flags(struct ps1 *p, u32 dicr) {
    u32 was = p->dma.dicr & 0x80000000u;
    dicr &= 0x7fffffffu;
    if ((dicr & 0x8000u) || ((dicr & 0x800000u) && ((dicr >> 16) & (dicr >> 24) & 0x7fu))) dicr |= 0x80000000u;
    p->dma.dicr = dicr;
    if (!was && (dicr & 0x80000000u)) ps1_interrupt(p, PS1_IRQ_DMA);
}

static void run(struct ps1 *p, u32 n) {
    u32 chcr = p->dma.channel[n].chcr, bcr = p->dma.channel[n].bcr, pace = (chcr >> 9) & 3u;
    u32 at = p->dma.channel[n].madr & 0x1ffffcu, step = (chcr & 2u) ? 0xfffffffcu : 4u;
    u32 words = pace == 1u ? (bcr & 0xffffu) * (bcr >> 16) : ((bcr & 0xffffu) ? (bcr & 0xffffu) : 0x10000u);
    u8 *ram = p->ram;
    switch (n) {
    case 6:                                             /* An ordering table: each entry points to the one below. */
        for (u32 i = 0; i < words; ++i) {
            put32(ram + at, i + 1u == words ? 0x00ffffffu : (at - 4u) & 0x1fffffu);
            PS1_WROTE(p, at);
            at = (at - 4u) & 0x1ffffcu;
        }
        break;
    case 2:
        if (pace == 2u) {                               /* A list: a count and the next entry, then that many words. */
            for (u32 guard = 0; guard < 0x80000u; ++guard) {
                u32 head = le32(ram + at), count = head >> 24;
                for (u32 i = 1; i <= count; ++i) ps1_gpu_gp0(p, le32(ram + ((at + 4u * i) & 0x1ffffcu)));
                if (head & 0x800000u) break;
                at = head & 0x1ffffcu;
            }
            p->dma.channel[n].madr = 0x00ffffffu;
        } else {
            for (u32 i = 0; i < words; ++i) {
                if (chcr & 1u) ps1_gpu_gp0(p, le32(ram + at));
                else {
                    put32(ram + at, ps1_gpu_read(p));
                    PS1_WROTE(p, at);
                }
                at = (at + step) & 0x1ffffcu;
            }
            if (pace == 1u) p->dma.channel[n].madr = at;
        }
        break;
    case 3:                                             /* The sector being taken, into the memory. */
        for (u32 i = 0; i < words; ++i) {
            u32 word = ps1_cdrom_data(p);
            word |= ps1_cdrom_data(p) << 8;
            word |= ps1_cdrom_data(p) << 16;
            word |= ps1_cdrom_data(p) << 24;
            put32(ram + at, word);
            PS1_WROTE(p, at);
            at = (at + step) & 0x1ffffcu;
        }
        break;
    case 4:                                             /* The sound chip's memory. */
        for (u32 i = 0; i < words; ++i) {
            ps1_spu_transfer(p, ram + at, chcr & 1u);
            if (!(chcr & 1u)) PS1_WROTE(p, at);
            at = (at + step) & 0x1ffffcu;
        }
        if (pace == 1u) p->dma.channel[n].madr = at;
        break;
    default: break;
    }
    ps1_dma_end(p, n);
}

void ps1_dma_end(struct ps1 *p, u32 n) {
    u32 chcr = p->dma.channel[n].chcr;
    p->dma.channel[n].chcr = chcr & ~0x11000000u;
    if (((chcr >> 9) & 3u) == 1u) p->dma.channel[n].bcr &= 0xffffu;
    if (p->dma.dicr & (0x10000u << n)) flags(p, p->dma.dicr | (0x1000000u << n));
}

static void start(struct ps1 *p, u32 n) {
    u32 chcr = p->dma.channel[n].chcr;
    if (n < 2u && !(chcr & 0x01000000u)) p->mdec.dma_on[n] = 0;        /* The film decoder's, stopped. */
    if (!(chcr & 0x01000000u) || !(p->dma.dpcr & (8u << (n * 4u)))) return;
    if (((chcr >> 9) & 3u) == 0u && !(chcr & 0x10000000u)) return;      /* All at once: waits for its start bit. */
    if (n < 2u) ps1_mdec_dma(p, n);                     /* The film decoder's: as far as it can (mdec.c). */
    else run(p, n);
}

u32 ps1_dma_read(struct ps1 *p, u32 address) {
    u32 n = ((address >> 4) & 0xfu) - 8u;
    if (n < 7u) {
        switch (address & 0xcu) {
        case 0x0: return p->dma.channel[n].madr;
        case 0x4: return p->dma.channel[n].bcr;
        case 0x8: return p->dma.channel[n].chcr;
        default: return 0;
        }
    }
    if ((address & 0xfcu) == 0xf0u) return p->dma.dpcr;
    if ((address & 0xfcu) == 0xf4u) return p->dma.dicr;
    return 0;
}

void ps1_dma_write(struct ps1 *p, u32 address, u32 value, u32 mask) {
    u32 n = ((address >> 4) & 0xfu) - 8u;
    if (n < 7u) {
        u32 *reg = (address & 0xcu) == 0x0u ? &p->dma.channel[n].madr : (address & 0xcu) == 0x4u ? &p->dma.channel[n].bcr
                 : (address & 0xcu) == 0x8u ? &p->dma.channel[n].chcr : 0;
        if (!reg) return;
        *reg = (*reg & ~mask) | (value & mask);
        if (reg == &p->dma.channel[n].madr) *reg &= 0x00ffffffu;
        if (reg == &p->dma.channel[n].chcr) {
            if (n == 6u) *reg = (*reg & 0x51000000u) | 2u;        /* The table's clearing: always downwards. */
            start(p, n);
        } else if (n < 2u) {
            ps1_mdec_dma_set(p, n, address & 0xcu);     /* The film decoder's, under way: from what was written. */
        }
        return;
    }
    if ((address & 0xfcu) == 0xf0u) {
        p->dma.dpcr = (p->dma.dpcr & ~mask) | (value & mask);
        for (u32 i = 0; i < 7u; ++i) start(p, i);
    } else if ((address & 0xfcu) == 0xf4u) {
        u32 dicr = p->dma.dicr, kept = 0x00ff803fu & mask;
        dicr = (dicr & ~kept) | (value & kept);
        dicr &= ~(value & mask & 0x7f000000u);          /* A 1 written to a flag puts it out. */
        flags(p, dicr);
    }
}
