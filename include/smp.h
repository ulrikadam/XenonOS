#ifndef XENONOS_SMP_H
#define XENONOS_SMP_H
#include "xenonos.h"

/* The Xenon processor has three cores of two hardware threads each. Thread 0
 * runs the kernel; threads 1 to 5 take the jobs it hands out
 * (docs/COEURS.md).
 *
 * A job is a function run on another thread. It may use its own stack and
 * the memory its argument points to, and nothing else: no screen, no USB,
 * no network, no key, no kernel service that keeps state. Whoever hands a
 * job out must leave that memory alone until the job is finished. */
#define XO_SMP_THREADS 6u
#define XO_SMP_GATE 0x534d5021u             /* "SMP!" */

typedef u32 (*xo_smp_job)(void *argument);

/* Thread 0, once BSS is clear: lets the other threads leave start.S. */
void xo_smp_start(void);
/* Entered by start.S on threads 1 to 5, each on its own stack. Never returns
 * for a valid thread number. */
void xo_smp_entry(u32 thread);
/* The two halves of xo_smp_entry, apart so that the PC tests can play a
 * thread: announce it (0 for a number that is not 1..5), then one turn of
 * its loop. */
u32 xo_smp_arrive(u32 thread);
void xo_smp_step(u32 thread);

/* ---- Rest ----
 * A thread with nothing to do tells the processor so: it lowers its own
 * priority and lets instructions go by without doing anything (hint
 * instructions, which change no state). The thread still looks for work
 * all the time; nothing is put to sleep and nothing has to be woken. */
void xo_smp_rest_set(u32 on);
u32 xo_smp_rest_on(void);
/* Thread 0, when its turn of the main loop found nothing to do: about a
 * tenth of a millisecond of rest. */
void xo_smp_rest_main(void);
/* V1.9.0: thread 0 rests until events() differs from seen or limit ticks of
 * now() have passed (the "rest" switch is the caller's to check). */
u32 xo_smp_rest_main_until(u32 (*events)(void), u32 seen, u32 (*now)(void), u32 limit);

/* ---- Sleep (docs/COEURS.md) ----
 * Deeper than rest: a thread that has had nothing to do for half a second
 * stops altogether, and its own timer wakes it a thousand times a second
 * to look for work. A job given to a sleeping thread therefore starts
 * within a millisecond, and the thread then stays awake for the next half
 * second. Off unless switched on.
 *
 * `sleeper` runs on the thread that goes to sleep and returns when it is
 * awake again; on the console it stops the thread (arch/powerpc/cpu.S),
 * in the PC tests it is whatever the test supplies. A thread that does
 * not come back within a tenth of a second is counted lost and is given
 * no more work. */
typedef void (*xo_smp_sleeper)(u32 thread);
void xo_smp_sleep_set(u32 on, xo_smp_sleeper sleeper);
u32 xo_smp_sleep_on(void);
/* 1 while the thread is in its sleeping phase (asleep or just looking). */
u32 xo_smp_asleep(u32 thread);
/* Times the thread came back from sleep. */
u32 xo_smp_wakes(u32 thread);
/* Thread 0, now and then: notes the threads that no longer come back.
 * Returns the lost threads, bit n for thread n. */
u32 xo_smp_watch(void);
u32 xo_smp_lost(void);

/* Thread 1 shares its core with thread 0, and is the only one that can
 * wake it if it sleeps and does not come back: `guard` is called by
 * thread 1 at every turn of its loop that finds no work (a thousand times
 * a second when it sleeps). Null: no guard. */
typedef void (*xo_smp_guard)(void);
void xo_smp_guard_set(xo_smp_guard guard);

/* A short rest, for a job that waits for another thread: the core is left
 * to its other thread for a moment. */
void xo_smp_pause(void);

/* Bit n set: thread n has reached C. Bit 0 is always set. */
u32 xo_smp_alive(void);
/* Bit n set: thread n is working on a job. */
u32 xo_smp_busy(void);
/* Turns of its loop a thread has made; it moves while the thread lives. */
u32 xo_smp_beats(u32 thread);
/* Jobs a thread has finished, and how long its last one took. */
u32 xo_smp_jobs(u32 thread);
u32 xo_smp_last_ms(u32 thread);
/* M125: the thread's time on jobs since it started, in time-base ticks
 * (they wrap: differences only). */
u32 xo_smp_worked(u32 thread);

/* Hands a job to the best free thread: one whose core is otherwise idle if
 * there is one, the kernel's own core last, the least used among equals.
 * Returns the thread chosen, or 0 when none is free (the caller then does
 * the work itself, or asks again later). Called from thread 0 only. */
u32 xo_smp_run(xo_smp_job job, void *argument);
/* The same on a thread of the caller's choice; 0 if it is absent or busy. */
u32 xo_smp_run_on(u32 thread, xo_smp_job job, void *argument);
/* 1 and the job's result once thread's last job is finished. */
u32 xo_smp_done(u32 thread, u32 *result);
/* V1.23.8: `on`: from now on the thread takes no job (xo_smp_run passes it, xo_smp_run_on refuses it) and
 * counts as busy, working or not, so that the result of its last job stays until its owner has read it;
 * 0: free again. Thread 0 only. */
void xo_smp_hold(u32 thread, u32 on);
/* V1.45.0: the kernel's own code faulted on that thread, which stopped for good: counted with the lost ones
 * (xo_smp_lost): it takes no job, and counts as busy. Thread 0 only. */
void xo_smp_gone(u32 thread);
/* Waits for it, limit_ms at most. 0 when the time is up: the job may still
 * be running, and its memory must be left alone. */
u32 xo_smp_wait(u32 thread, u32 *result, u32 limit_ms);

/* ---- Requests from a job to thread 0 ----
 * A job cannot touch the screen or a device, but it can ask thread 0 to do
 * it: a call number and six values go one way, one value comes back. One
 * request at a time for each program that can be open, from its own
 * thread; the two never wait for each other. A program that does not exist
 * gets no answer. */
#define XO_SMP_ASK_VALUES 6u
/* On the job's thread: sends the request and waits for the answer. Returns
 * 0, without an answer, when thread 0 has asked the job to stop. */
u32 xo_smp_ask(u32 program, u32 call, const u32 values[XO_SMP_ASK_VALUES], u32 *answer);
/* On thread 0: 1 and the request when one is waiting. */
u32 xo_smp_asked(u32 program, u32 *call, u32 values[XO_SMP_ASK_VALUES]);
void xo_smp_answer(u32 program, u32 answer);
/* On thread 0: from now on (1) every xo_smp_ask returns 0; or back to
 * normal (0), which also drops a request left unanswered. */
void xo_smp_ask_stop(u32 program, u32 stop);
/* PC tests only: who plays thread 0 while xo_smp_ask waits. */
void xo_smp_ask_hook(void (*server)(void));

/* The test calculation: how many primes are below `limit`. */
u32 xo_smp_work(u32 limit);
/* Asks thread 1..5 for xo_smp_work(limit); 0 if it is absent or busy. */
u32 xo_smp_post(u32 thread, u32 limit);

#endif
