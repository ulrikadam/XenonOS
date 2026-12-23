#ifndef XENONOS_HIDPAD_H
#define XENONOS_HIDPAD_H
#include "xenonos.h"
#include "pad.h"

/* V1.85.0 (the user's "Manettes d'abord", 23 December 2026): USB pads of other makers, read as the USB HID
 * standard describes them (Device Class Definition for HID 1.11: the report descriptor's items; HID Usage
 * Tables: Generic Desktop X, Y, Z, Rx, Ry, Rz, hat switch; Button 1 to 16; Simulation accelerator, brake).
 * Pure functions: no hardware. kernel/usb.c reads the descriptor and the reports, this file makes sense of
 * them. What does not fit (a field past the first 256 bytes of the descriptor, an array of usages) is left. */

#define XO_HIDPAD_BUTTONS 16u

struct xo_hidpad_field {
    u32 at, bits;               /* Its first bit in the report (after the report's number) and how many; 0: none. */
    int least, most;            /* Its logical range. */
};

struct xo_hidpad {
    u32 report;                 /* The report's number, 0 when the device does not number its reports. */
    u32 bytes;                  /* The report's length, its number included. */
    u32 sony;                   /* 1: vendor 054C (its buttons in the PlayStation order, the same as the others). */
    struct xo_hidpad_field button[XO_HIDPAD_BUTTONS];
    struct xo_hidpad_field x, y, z, rx, ry, rz, hat, accelerator, brake;
};

/* 1 when the descriptor (`bytes` of it, possibly cut short) describes a game pad or a joystick with at least
 * two axes or a hat and four buttons, `out` then filled. */
u32 xo_hidpad_parse(const u8 *descriptor, u32 bytes, u32 vendor, struct xo_hidpad *out);

/* One report into the Xbox 360 pad's state (its buttons, triggers 0 to 255, sticks -32768 to 32767, up
 * positive): XO_PAD_INPUT when it was this pad's report, XO_PAD_IGNORED otherwise. */
u32 xo_hidpad_decode(const struct xo_hidpad *pad, const u8 *report, u32 length, struct xo_pad_state *state);

#endif
