#ifndef XENONOS_WATCH_H
#define XENONOS_WATCH_H
#include "xenonos.h"
#include "screen.h"

/* V1.45.0 (the review of 10 December 2026, lot 2: the console says what happens to it).
 *
 * 1. Somebody watches the main loop. Its turns were counted and never looked at: a loop without end, or a
 *    device that kept the kernel waiting, froze the console without a trace. Now:
 *    - thread 1 (the guard: every turn of its own loop that finds no work, a thousand times a second when it
 *      sleeps) looks at the count of the main loop's turns. Still the same after XO_WATCH_SAY_MS, it asks
 *      where the main loop is;
 *    - thread 0's timer interrupt answers with the instruction it interrupted, where that one would go back to,
 *      and the callers it finds in the stack (the 32-bit PowerPC convention: a frame begins with the address
 *      of its caller's frame, whose second word is where the function goes back to). Read only, inside the
 *      kernel's own stack, every address checked;
 *    - when the loop turns again, it tells the journal how long it stood still and where (xo_watch_take);
 *    - after XO_WATCH_SHOW_MS without a turn, the guard is told to write it on the screen (XO_WATCH_SHOW,
 *      once a stall): the journal cannot leave while the main loop stands still.
 *    Each word is written by one thread only, whole, as in kernel/smp.c; the report of a stall is written by
 *    the guard only while the main loop has nothing left to read.
 *
 * 2. A fault of the kernel on a helper thread is kept (xo_watch_fault, by the thread that faulted) for the
 *    main loop to tell (xo_watch_fault_take): it drew its report on the screen, the main loop drew over it,
 *    and nothing was noted anywhere.
 *
 * Pure: the clock, the count of turns and the stack are given. */
#define XO_WATCH_TRACE 8u
#define XO_WATCH_SAY_MS 1000u
#define XO_WATCH_SHOW_MS 30000u
enum { XO_WATCH_NOTHING, XO_WATCH_SHOW };

struct xo_watch_report {
    u32 ms;                     /* How long the main loop did not turn (so far, for xo_watch_now). */
    u32 sampled;                /* 1: the timer said where; 0: it did not come (off, or interrupts masked). */
    u32 user;                   /* 1: in a program's own code (its instruction only). */
    u32 depth;                  /* Addresses in `trace`. */
    u32 trace[XO_WATCH_TRACE];  /* The instruction, where it would go back to, then its callers. */
    u32 shown;                  /* It was written on the screen. */
    u32 missed;                 /* Stalls that ended while an older one was still to be told. */
};

/* Thread 0, before the guard is set: nothing seen yet; `ticks_per_ms` of the clock given to the guard. */
void xo_watch_reset(u32 ticks_per_ms);
/* Thread 0: not watched while on (a program that runs on the kernel's own thread). */
void xo_watch_hold(u32 on);
/* The guard (thread 1): `turns` is the main loop's count, `ticks` a clock of 32 bits that wraps. */
u32 xo_watch_guard(u32 turns, u32 ticks);
/* Thread 0's timer interrupt: what it interrupted (`at`, where it would go back to, its stack pointer, whether
 * it was a program's own code). `stack` holds the bytes from address `bottom` up to `top`. */
void xo_watch_sample(u32 at, u32 back, u32 pointer, u32 user, const u8 *stack, u32 bottom, u32 top);
/* Thread 0's loop: a stall that ended, once. 1 when `out` is filled. */
u32 xo_watch_take(struct xo_watch_report *out);
/* The guard, for the screen: the stall going on. */
void xo_watch_now(struct xo_watch_report *out);

/* The thread that faulted, from its report's entry (not thread 0, which stops for good). */
void xo_watch_fault(const struct xo_crash_frame *frame);
/* Thread 0's loop: the oldest fault not told yet, and how many more came meanwhile (their frames were not
 * kept). 1 when `out` is filled; 2 when there was a fault whose frame was not kept (`out` is zeros); 0: none. */
u32 xo_watch_fault_take(struct xo_crash_frame *out, u32 *more);

#endif
