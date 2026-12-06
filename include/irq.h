#ifndef XENONOS_IRQ_H
#define XENONOS_IRQ_H
#include "xenonos.h"
#include "ticker.h"

/* The timer interrupt (docs/EXCEPTIONS.md): the decisions and the counts,
 * kept apart from the processor registers so that the PC tests run them.
 * The processor side is arch/powerpc/cpu.S and xo_interrupt in
 * kernel/main.c.
 *
 * What runs inside an interrupt must touch nothing but the counters below
 * and the processor's own registers: no screen, no device, no memory that
 * the interrupted code may be in the middle of changing. The one exception
 * (M71, the user's decision): during the trial of the signal, the two
 * registers of the interrupt controller of the thread's own block, the
 * number waiting (read) and the end of a signal (0x74 written, as XeLL).
 */
#define XO_IRQ_HZ 100u                              /* The pace at first. */
#define XO_IRQ_PERIOD (XO_TIMEBASE_HZ / XO_IRQ_HZ)  /* Time-base ticks between two interrupts. */
#define XO_IRQ_HZ_MAIN_SLEEP 1000u                  /* When thread 0 sleeps between two turns of its loop. */
#define XO_IRQ_PAUSE_MARGIN 2000u                   /* 40 microseconds of time base. */
#define XO_IRQ_THREADS 8u                           /* Frames and stacks are sized for this many. */
#define XO_IRQ_FRAME_BYTES 512u
#define XO_IRQ_STACK_BYTES 4096u
#define XO_VECTOR_WAKE 0x100u               /* A sleeping thread woken: the "system reset" vector. */
#define XO_VECTOR_EXTERNAL 0x500u
#define XO_VECTOR_TIMER 0x900u

/* What an interrupt asks of the code that returns from it. */
enum { XO_IRQ_GO_ON, XO_IRQ_MASK };

/* The value to put back in the decrementer, from the one read in the
 * interrupt: a full period, less the time already gone by since zero. */
u32 xo_irq_reload(u32 decrementer_now);
/* Interrupts a second from now on, 10 to 2000; and the pace in force. */
void xo_irq_rate(u32 hz);
u32 xo_irq_hz(void);
/* 1 when a thread whose own timer interrupts it may stop until the next
 * interrupt: the decrementer must still be well above zero, so that its
 * passing zero happens while the thread sleeps and wakes it. */
u32 xo_irq_may_pause(u32 decrementer_now);
/* Notes one interrupt taken on `thread` at `vector`. The timer goes on;
 * anything else was not expected: the thread must come back with
 * interrupts masked (XO_IRQ_MASK), and the kernel is told through
 * xo_irq_stopped. */
u32 xo_irq_taken(u32 thread, u32 vector);
u32 xo_irq_ticks(u32 thread);
/* Notes that `thread` was woken from sleep; srr0 and srr1 are what the
 * processor recorded (low halves). The first ones are kept as they came,
 * to learn from. */
#define XO_WAKE_REASON 0x00380000u          /* The part of srr1 that says what woke the thread. */
#define XO_WAKE_TIMER 0x00180000u
#define XO_WAKE_EXTERNAL 0x00200000u
void xo_irq_woken(u32 thread, u32 srr0, u32 srr1);
u32 xo_irq_wakes(u32 thread);
/* srr1 of the last wake-up, and of the first one with its srr0. */
u32 xo_irq_wake_last(u32 thread);
u32 xo_irq_wake_first(u32 thread, u32 *srr0);
/* 0, or the vector of the unexpected interrupt that masked the thread. */
u32 xo_irq_stopped(u32 thread);
void xo_irq_reset(void);

/* An external interrupt (vector 0x500) while the trial of the signal is
 * on for `thread` (row 1 of the processor's table, step 1, M71; the user's
 * decision, docs/EXCEPTIONS.md). `number` is what the controller gave for
 * it (reading it takes it); `now` the low half of the time base. The
 * signal 0x78 is counted and noted, "none" (0x7C) only counted: both go
 * on, and the caller ends them in the controller. Anything else, or more
 * than XO_IRQ_SIGNAL_LIMIT of them, is not expected: as xo_irq_taken, the
 * thread comes back masked. Only the trial arms and disarms; arming
 * clears the counts. */
#define XO_IRQ_SIGNAL 0x78u                 /* The signal the trial sends. */
#define XO_IRQ_NOTHING 0x7cu                /* The controller's "none". */
#define XO_IRQ_SIGNAL_LIMIT 200u
void xo_irq_signal_arm(u32 thread, u32 on);
u32 xo_irq_signal_armed(u32 thread);
u32 xo_irq_external(u32 thread, u32 number, u32 now);
u32 xo_irq_signals(u32 thread);
u32 xo_irq_signal_none(u32 thread);
u32 xo_irq_signal_at(u32 thread);
/* The first number that was not expected during the trial (M72): 1 when
 * there was one, with the number and how many signals came before it. A
 * measure only: it decides nothing. */
u32 xo_irq_signal_odd(u32 thread, u32 *number, u32 *after);

/* The trial of the clock (row 1, step 3, M75): the same for the clock
 * (0x74) instead of the signal: counted, and when the first and the last
 * came; "none" and the odd number as for the signal. Arming clears both. */
#define XO_IRQ_CLOCK 0x74u
#define XO_IRQ_CLOCK_LIMIT 5000u
void xo_irq_clock_arm(u32 thread, u32 on);
u32 xo_irq_clock_armed(u32 thread);
u32 xo_irq_clocks(u32 thread);
u32 xo_irq_clock_first(u32 thread);
u32 xo_irq_clock_at(u32 thread);

/* The trial of the system controller (row 1, step 4, M76): the same for
 * its number (0x14), counted. The clock may be armed with it, to be
 * counted rather than taken as unexpected. Arming clears the count, "none"
 * and the odd number. */
#define XO_IRQ_SMC 0x14u
#define XO_IRQ_SMC_LIMIT 5000u
void xo_irq_smc_arm(u32 thread, u32 on);
u32 xo_irq_smc_armed(u32 thread);
u32 xo_irq_smcs(u32 thread);
/* The system controller served for as long as its switch is on (row 1,
 * step 5, M78): as armed, but without the limits of the trial, for its
 * number and for "none" (0x7C): the loop's own count by the second
 * replaces them. Serving arms and clears the counts; stopping disarms. */
void xo_irq_smc_serve(u32 thread, u32 on);
u32 xo_irq_smc_serving(u32 thread);

/* The trial of the hard disk (the next devices, step 3, M82): its number
 * (0x20) counted, as the system controller's in its trial; the clock may be
 * armed with it. Arming clears the count, "none" and the odd number. */
#define XO_IRQ_HDD 0x20u
#define XO_IRQ_HDD_LIMIT 1000u
void xo_irq_hdd_arm(u32 thread, u32 on);
u32 xo_irq_hdd_armed(u32 thread);
u32 xo_irq_hdds(u32 thread);
/* The hard disk joined to the continuous service (M84): counted without
 * the trial's limit (its requests come only from the kernel's own
 * commands). Unlike arming, this leaves "none" and the odd number alone:
 * the service is watching them. */
void xo_irq_hdd_serve(u32 thread, u32 on);
u32 xo_irq_hdd_serving(u32 thread);

/* The trial of the disc drive (M128, as the hard disk's of M82): its
 * number (0x24) counted, up to the limit; the clock may be armed with it.
 * Arming clears the count, "none" and the odd number. */
#define XO_IRQ_DVD 0x24u
#define XO_IRQ_DVD_LIMIT 1000u
void xo_irq_dvd_arm(u32 thread, u32 on);
u32 xo_irq_dvd_armed(u32 thread);
u32 xo_irq_dvds(u32 thread);

/* V1.9.0 (the user's decision of 5 December 2026: "on termine le CPU en 1
 * fois"): devices served by the continuous service of thread 0, besides
 * the system controller and the hard disk: the disc drive, the four USB
 * controllers, the wired network and the graphics chip (its screen's blank).
 * Their numbers are Linux's (arch/powerpc/platforms/xenon/interrupt.c).
 * While a number is served, each of its interrupts is counted and goes on:
 * the loop of thread 0 acknowledges the device and watches each of them by
 * the second. Serving clears its count. */
#define XO_IRQ_OHCI0 0x2cu
#define XO_IRQ_EHCI0 0x30u
#define XO_IRQ_OHCI1 0x34u
#define XO_IRQ_EHCI1 0x38u
#define XO_IRQ_ENET 0x4cu
#define XO_IRQ_GRAPHICS 0x58u
void xo_irq_device_serve(u32 thread, u32 number, u32 on);
u32 xo_irq_device_serving(u32 thread, u32 number);
u32 xo_irq_devices_served(u32 thread);      /* One bit a number, number / 4. */
u32 xo_irq_device_count(u32 thread, u32 number);

/* Measures only, none of them decides anything. On a thread that runs code
 * without rights: one interrupt taken there, the address it was taken at,
 * and whether the code is being left because of it. Since the last
 * xo_irq_user_reset: how many, how many of them left, the last address. */
void xo_irq_user(u32 thread, u32 at, u32 left);
u32 xo_irq_user_ticks(u32 thread);
u32 xo_irq_user_left(u32 thread);
u32 xo_irq_user_at(u32 thread);
void xo_irq_user_reset(u32 thread);         /* While that thread runs no such code. */

#endif
