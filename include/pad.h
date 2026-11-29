#ifndef XENONOS_PAD_H
#define XENONOS_PAD_H
#include "xenonos.h"

/* Button bits: byte 2 of the wired report in bits 0-7, byte 3 in bits 8-15. */
#define XO_PAD_UP     0x0001u
#define XO_PAD_DOWN   0x0002u
#define XO_PAD_LEFT   0x0004u
#define XO_PAD_RIGHT  0x0008u
#define XO_PAD_START  0x0010u
#define XO_PAD_BACK   0x0020u
#define XO_PAD_LS     0x0040u
#define XO_PAD_RS     0x0080u
#define XO_PAD_LB     0x0100u
#define XO_PAD_RB     0x0200u
#define XO_PAD_GUIDE  0x0400u
#define XO_PAD_A      0x1000u
#define XO_PAD_B      0x2000u
#define XO_PAD_X      0x4000u
#define XO_PAD_Y      0x8000u

struct xo_pad_state {
    u32 connected;          /* Wireless: a pad is linked to the receiver. */
    u32 buttons;
    u32 lt, rt;             /* Triggers, 0-255. */
    u32 lx, ly, rx, ry;     /* Sticks, raw 16-bit two's complement. */
};

#define XO_PAD_IGNORED 0u
#define XO_PAD_INPUT   1u   /* Buttons, triggers and sticks were updated. */
#define XO_PAD_LINK    2u   /* Wireless: 'connected' was updated. */

/* Decodes one interrupt packet. Pure function: no hardware access.
 * Wired: 20-byte report 00 14 ... Wireless: receiver packets, where the same
 * report starts at byte 4 (layout checked against libxenon usbctrl.c). */
u32 xo_pad_decode(const u8 *packet, u32 length, u32 wireless, struct xo_pad_state *state);

#endif
