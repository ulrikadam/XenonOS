/* PS1.XOA (GPL-2.0): the pads' and memory cards' port (ps1.h).
 *
 * 0x1F801040 a byte out and a byte in; 0x1F801044 the state (bit 0 ready to send, 1 a byte to read, 2 sent, 7 the
 * device's acknowledgement, 9 an interrupt asked); 0x1F801048 the mode; 0x1F80104A the control (bit 1 a device is
 * chosen, bit 4 put the interrupt out, bit 6 reset, bit 12 an interrupt at the acknowledgement, bit 13 the second
 * socket); 0x1F80104E the speed.
 *
 * A pad's exchange, a byte each way at a time, each but the last acknowledged (interrupt 7):
 *   0x01 -> nothing, 0x42 -> 0x41 (a digital pad), 0 -> 0x5A, 0 -> eight buttons, 0 -> eight buttons (0: held).
 * A memory card would be chosen by 0x81: there is none yet, so nothing acknowledges. */
#include "ps1.h"

#define ACK_CYCLES 1088u                /* A byte's time at the usual speed. */

void ps1_sio_reset(struct ps1 *p) {
    struct ps1_sio *s = &p->sio;
    s->mode = s->ctrl = s->baud = s->rx_ready = s->step = s->device = s->ack_wait = 0;
    s->stat = 0;
    s->rx = 0xffu;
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
