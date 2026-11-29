#include "pad.h"

static u32 input(const u8 *r, struct xo_pad_state *s) {
    s->buttons = r[2] | ((u32)r[3] << 8);
    s->buttons &= ~0x0800u;                 /* Bit 3 of byte 3 is unused. */
    s->lt = r[4];
    s->rt = r[5];
    s->lx = r[6] | ((u32)r[7] << 8);
    s->ly = r[8] | ((u32)r[9] << 8);
    s->rx = r[10] | ((u32)r[11] << 8);
    s->ry = r[12] | ((u32)r[13] << 8);
    return XO_PAD_INPUT;
}

u32 xo_pad_decode(const u8 *p, u32 length, u32 wireless, struct xo_pad_state *s) {
    if (!p || !s) return XO_PAD_IGNORED;
    if (!wireless) {
        /* Type 0, declared length 0x14; other types are LED or rumble echoes. */
        if (length < 14 || p[0] != 0x00 || p[1] != 0x14) return XO_PAD_IGNORED;
        s->connected = 1;
        return input(p, s);
    }
    if (length >= 2 && p[0] == 0x08) {      /* Link report from the receiver. */
        s->connected = (p[1] & 0x80u) ? 1u : 0u;
        if (!s->connected) {
            s->buttons = s->lt = s->rt = 0;
            s->lx = s->ly = s->rx = s->ry = 0;
        }
        return XO_PAD_LINK;
    }
    if (length >= 18 && p[0] == 0x00 && (p[1] & 1u) && p[5] == 0x13) {
        s->connected = 1;
        return input(p + 4, s);
    }
    return XO_PAD_IGNORED;
}
