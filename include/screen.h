#ifndef XENONOS_SCREEN_H
#define XENONOS_SCREEN_H
#include "console.h"
#include "pad.h"

/* Filled by arch/powerpc/vectors.S; offsets are part of the assembly ABI. */
struct xo_crash_frame {
    u32 vector;             /*  0: first exception vector taken */
    u32 pir;                /*  4 */
    u32 srr0_high, srr0;    /*  8: address of the faulting instruction */
    u32 srr1_high, srr1;    /* 16: machine state at the fault */
    u32 dar_high, dar;      /* 24: data address (data faults only) */
    u32 dsisr;              /* 32 */
    u32 lr, ctr, r1;        /* 36, 40, 44 */
    u32 r3, r4, r0;         /* 48, 52, 56 */
    u32 nesting;            /* 60: 1 = first exception; more = fault in handler */
    u32 last_vector;        /* 64 */
};
_Static_assert(__builtin_offsetof(struct xo_crash_frame, srr0_high) == 8, "vectors.S ABI");
_Static_assert(__builtin_offsetof(struct xo_crash_frame, dsisr) == 32, "vectors.S ABI");
_Static_assert(__builtin_offsetof(struct xo_crash_frame, r1) == 44, "vectors.S ABI");
_Static_assert(__builtin_offsetof(struct xo_crash_frame, nesting) == 60, "vectors.S ABI");
_Static_assert(sizeof(struct xo_crash_frame) == 68, "vectors.S ABI");

/* Text only: all three write through the console and never touch hardware. */
void xo_screen_boot(u32 selftest_error, const struct xo_video_config *, u32 msr, u32 pir);
/* V1.5.1: while set, the red screen hides R0, R3, R4 and CTR (the backup). */
extern volatile u32 xo_screen_hide_registers;
/* pad may be 0: no pad attached. */
void xo_screen_status(u32 count, u32 fallback, const struct xo_pad_state *pad);
/* One console line naming the buttons held, for example "MANETTE : A HAUT". */
void xo_screen_pad_buttons(u32 buttons);
/* Restarts the console on a red background. Returns xo_console_init's result. */
u32 xo_screen_crash(const struct xo_crash_frame *, const struct xo_video_config *,
                    volatile u32 *pixels, u32 capacity_bytes);

#endif
