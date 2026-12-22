/* PS1.XOA (GPL-2.0): the pads' and memory cards' port (ps1.h).
 *
 * 0x1F801040 a byte out and a byte in; 0x1F801044 the state (bit 0 ready to send, 1 a byte to read, 2 sent, 7 the
 * device's acknowledgement, 9 an interrupt asked); 0x1F801048 the mode; 0x1F80104A the control (bit 1 a device is
 * chosen, bit 4 put the interrupt out, bit 6 reset, bit 12 an interrupt at the acknowledgement, bit 13 the second
 * socket); 0x1F80104E the speed.
 *
 * A pad's exchange, a byte each way at a time, each but the last acknowledged (interrupt 7):
 *   0x01 -> nothing, 0x42 -> 0x41 (a digital pad), 0 -> 0x5A, 0 -> eight buttons, 0 -> eight buttons (0: held).
 * A memory card's (since 18 December 2026, the user's "il faut créer le système de carte mémoire"), chosen by 0x81
 * (it answers nothing), then a command, as the documents of the machine (psx-spx, "Memory Card Read/Write
 * Commands") describe it; the bytes it answers, each acknowledged but the last:
 *   'R' (read)  -> FLAG, 5A, 5D; the sector's high byte -> 00, its low -> the high; 5C, 5D, high, low, its 128
 *                 bytes, the checksum, 47 ('G').
 *   'W' (write) -> FLAG, 5A, 5D; high -> 00, low -> high; its 128 bytes and the checksum -> each the byte before;
 *                 5C, 5D, then 47 (written), 4E (the checksum wrong: not written) or FF (no such sector).
 *   'S' (its kind) -> FLAG, 5A, 5D, 5C, 5D, 04, 00, 00, 80.
 * The checksum: the sector's two bytes and its 128 bytes, exclusive-or'ed. A sector past 0x3FF read: FF FF where its
 * number comes back, and nothing more. FLAG: bit 3 until the first sector written since the machine started. A
 * sector is written once its exchange came whole (one left half-way changes nothing). */
#include "ps1.h"

#define ACK_CYCLES 1088u                /* A byte's time at the usual speed. */
#define FRESH 0x08u                     /* FLAG: nothing written since the machine started. */

void ps1_sio_reset(struct ps1 *p) {
    struct ps1_sio *s = &p->sio;
    s->mode = s->ctrl = s->baud = s->rx_ready = s->step = s->device = s->ack_wait = 0;
    s->stat = 0;
    s->rx = 0xffu;
    s->command = s->sector = s->previous = s->sum = 0;
    s->card_flag[0] = s->card_flag[1] = FRESH;          /* The cards themselves (card[]) stay. */
}

/* The machine's own formatting (psx-spx, "Memory Card Data Format"): the first block holds the card's own sectors:
 * its first says "MC"; the 15 after it are the places of the 15 blocks, all free (0xA0, no next block: 0xFFFF);
 * the 20 after them list the broken sectors (none: 0xFFFFFFFF, then 0xFFFF); each of those ends with its other 127
 * bytes exclusive-or'ed; its last sector is the first again. The rest is 0. */
void ps1_card_format(u8 *card) {
    for (u32 i = 0; i < PS1_CARD_BYTES; ++i) card[i] = 0;
    card[0] = 'M';
    card[1] = 'C';
    for (u32 f = 1; f < 16u; ++f) {
        u8 *d = card + f * PS1_CARD_SECTOR;
        d[0] = 0xa0u;
        d[8] = d[9] = 0xffu;
    }
    for (u32 f = 16; f < 36u; ++f) {
        u8 *d = card + f * PS1_CARD_SECTOR;
        d[0] = d[1] = d[2] = d[3] = 0xffu;
        d[8] = d[9] = 0xffu;
    }
    for (u32 f = 0; f < 36u; ++f) {
        u8 *d = card + f * PS1_CARD_SECTOR, x = 0;
        for (u32 i = 0; i + 1u < PS1_CARD_SECTOR; ++i) x ^= d[i];
        d[PS1_CARD_SECTOR - 1u] = x;
    }
    for (u32 i = 0; i < PS1_CARD_SECTOR; ++i) card[63u * PS1_CARD_SECTOR + i] = card[i];
}

void ps1_sio_advance(struct ps1 *p, u32 cycles) {
    struct ps1_sio *s = &p->sio;
    if (!s->ack_wait) return;
    if (s->ack_wait > cycles) {
        s->ack_wait -= cycles;
        return;
    }
    s->ack_wait = 0;
    s->stat |= 0x200u;                                  /* The device acknowledged. */
    if (s->ctrl & 0x1000u) ps1_interrupt(p, PS1_IRQ_PAD);
}

u32 ps1_sio_next(const struct ps1 *p) {
    return p->sio.ack_wait ? p->sio.ack_wait : 0xffffffffu;
}

u32 ps1_sio_read(struct ps1 *p, u32 address) {
    struct ps1_sio *s = &p->sio;
    ps1_sync(p);
    switch (address & 0xeu) {
    case 0x0: s->rx_ready = 0; return s->rx;
    case 0x4: return 0x05u | (s->rx_ready ? 2u : 0u) | (s->stat & 0x200u);
    case 0x8: return s->mode;
    case 0xa: return s->ctrl;
    case 0xe: return s->baud;
    default: return 0;
    }
}

/* A memory card's answer to `out`, at the exchange's step (1: the command); *ack: 0 when the exchange ends there. */
static u32 card_byte(struct ps1_sio *s, u32 socket, u32 out, u32 *ack) {
    static const u8 kind[6] = {0x5cu, 0x5du, 0x04u, 0x00u, 0x00u, 0x80u};
    u8 *card = s->card[socket];
    u32 step = s->step, bad = s->sector > 0x3ffu, in;
    *ack = 1;
    if (step == 1u) {
        s->command = out;
        if (out != 'R' && out != 'W' && out != 'S') *ack = 0;
        return s->card_flag[socket];
    }
    if (step == 2u) return 0x5au;
    if (step == 3u) return 0x5du;
    if (s->command == 'S') {
        if (step >= 9u) *ack = 0;
        return step - 4u < sizeof(kind) ? kind[step - 4u] : 0xffu;
    }
    if (step == 4u) {                                   /* The sector's high byte. */
        s->sector = out << 8;
        s->previous = out;
        return 0x00u;
    }
    if (step == 5u) {                                   /* Its low byte. */
        in = s->previous;
        s->sector |= out;
        s->previous = out;
        s->sum = (s->sector >> 8) ^ (s->sector & 0xffu);
        return in;
    }
    if (s->command == 'R') {
        if (step == 6u) return 0x5cu;
        if (step == 7u) return 0x5du;
        if (step == 8u) return bad ? 0xffu : s->sector >> 8;
        if (step == 9u) {
            if (bad) *ack = 0;
            return bad ? 0xffu : s->sector & 0xffu;
        }
        if (step < 10u + PS1_CARD_SECTOR) {
            in = card[s->sector * PS1_CARD_SECTOR + (step - 10u)];
            s->sum ^= in;
            return in;
        }
        if (step == 10u + PS1_CARD_SECTOR) return s->sum & 0xffu;
        *ack = 0;
        return 0x47u;
    }
    /* 'W' */
    if (step < 6u + PS1_CARD_SECTOR) {                  /* Its bytes, each answered by the one before. */
        in = s->previous;
        s->incoming[step - 6u] = (u8)out;
        s->sum ^= out;
        s->previous = out;
        return in;
    }
    if (step == 6u + PS1_CARD_SECTOR) {                 /* The checksum: 0 left when it is the right one. */
        in = s->previous;
        s->sum ^= out;
        return in;
    }
    if (step == 7u + PS1_CARD_SECTOR) return 0x5cu;
    if (step == 8u + PS1_CARD_SECTOR) return 0x5du;
    *ack = 0;
    if (bad) return 0xffu;
    if (s->sum & 0xffu) return 0x4eu;
    for (u32 i = 0; i < PS1_CARD_SECTOR; ++i) card[s->sector * PS1_CARD_SECTOR + i] = s->incoming[i];
    s->card_flag[socket] &= ~FRESH;
    s->written++;
    return 0x47u;
}

static void exchange(struct ps1 *p, u32 out) {
    struct ps1_sio *s = &p->sio;
    u32 socket = (s->ctrl >> 13) & 1u, in = 0xffu, ack = 0;
    if (!(s->ctrl & 2u)) {
        s->rx = 0xffu;
        s->rx_ready = 1;
        return;
    }
    if (s->step == 0u) {
        if (out == 0x01u && s->plugged[socket]) {
            s->device = 1;
            s->step = 1;
            ack = 1;
        } else if (out == 0x81u && s->card[socket]) {
            s->device = 2;
            s->step = 1;
            ack = 1;
        }
    } else if (s->device == 1u) {
        u32 held = ~s->buttons[socket];
        switch (s->step) {
        case 1: in = 0x41u; ack = out == 0x42u; break;
        case 2: in = 0x5au; ack = 1; break;
        case 3: in = held & 0xffu; ack = 1; break;
        default: in = (held >> 8) & 0xffu; break;
        }
        s->step = ack ? s->step + 1u : 0u;
        if (!ack) s->device = 0;
    } else if (s->device == 2u) {
        in = card_byte(s, socket, out, &ack);
        s->step = ack ? s->step + 1u : 0u;
        if (!ack) s->device = 0;
    }
    s->rx = in;
    s->rx_ready = 1;
    if (ack) {
        s->ack_wait = ACK_CYCLES;
        ps1_soon(p);
    }
}

void ps1_sio_write(struct ps1 *p, u32 address, u32 value) {
    struct ps1_sio *s = &p->sio;
    ps1_sync(p);
    switch (address & 0xeu) {
    case 0x0: exchange(p, value & 0xffu); break;
    case 0x8: s->mode = value & 0xffffu; break;
    case 0xa:
        s->ctrl = value & 0xffafu;
        if (value & 0x10u) s->stat &= ~0x200u;          /* The interrupt put out. */
        if (value & 0x40u) {                            /* Reset. */
            s->mode = s->ctrl = s->baud = s->step = s->device = s->ack_wait = 0;
            s->stat = 0;
        }
        if (!(s->ctrl & 2u)) s->step = s->device = 0;   /* No device chosen: the exchange is over. */
        break;
    case 0xe: s->baud = value & 0xffffu; break;
    default: break;
    }
}
