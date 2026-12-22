#include "smp.h"
#include "ticker.h"
#include "usb.h"

/* Shared memory between hardware threads: an aligned 32-bit word is written
 * whole, and `sync` orders the stores of one thread as seen by the others.
 * On the PC the tests run everything on one thread. */
#ifdef __powerpc__
#define barrier() __asm__ volatile("sync" ::: "memory")
static u32 clock(void) {
    u32 value;
    __asm__ volatile("mftb %0" : "=r"(value));
    return value;
}
/* Hints to the processor, written as instructions that do nothing: "or
 * r,r,r" keeps every register as it is. On this family of processors
 * r1/r2 lower and restore the priority of the thread, and r31 holds the
 * thread back for a few cycles, leaving the core to its other thread. */
#define low() __asm__ volatile("or 1,1,1")
#define normal() __asm__ volatile("or 2,2,2")
#define pause() __asm__ volatile("or 31,31,31\n or 31,31,31\n or 31,31,31\n or 31,31,31\n" \
                                 "or 31,31,31\n or 31,31,31\n or 31,31,31\n or 31,31,31")
#else
#define barrier() ((void)0)
static u32 clock(void) { return 0; }
#define low() ((void)0)
#define normal() ((void)0)
#define pause() ((void)0)
#endif

static volatile u32 resting, rests;

void xo_smp_rest_set(u32 on) {
    resting = on != 0;
    barrier();
}

u32 xo_smp_rest_on(void) { return resting; }

void xo_smp_rest_main(void) {
    if (!resting) return;
    low();
    for (u32 i = 0; i < 2000u; ++i) pause();
    normal();
    rests++;
}

/* V1.9.0: thread 0 at the lowest priority until a count moves (an
 * interrupt counted by kernel/irq.c) or the time is up; whether it moved. */
u32 xo_smp_rest_main_until(u32 (*events)(void), u32 seen, u32 (*now)(void), u32 limit) {
    u32 start = now(), moved = events() != seen;
    low();
    while (!moved && now() - start < limit) {
        pause();
        moved = events() != seen;
    }
    normal();
    rests++;
    return moved;
}

/* V1.82.5 (the user's "La vitesse d'abord", 18 December 2026): a thread that waits always leaves its core to the
 * other thread, whether thread 0's own rest (xo_smp_rest_set) is on or not; it was off since the page that set it
 * went (V1.35.0), and a program's task with nothing to do then waited turning as fast as it could on the core of
 * the program's own thread (the PlayStation's emulator computes there), taking that core from it. M35's hints only:
 * no thread ever sleeps here. */
void xo_smp_pause(void) {
    low();
    pause();
    normal();
}

#define ALIVE 0x600d0000u

/* One cache line (128 bytes) per thread: a thread writing its slot never
 * slows the others down. `job`, `argument` and `wanted` are written by
 * thread 0 only, the rest by the slot's own thread only. */
struct slot {
    volatile u32 alive, beats, wanted, done, result, jobs, ticks;
    volatile u32 worked;                        /* M125: time on jobs, in all (the load). */
    xo_smp_job volatile job;
    void *volatile argument;
    /* Sleep: all four written by the slot's own thread. */
    volatile u32 asleep, wakes, woke_at, idle_from;
} __attribute__((aligned(128)));
_Static_assert(sizeof(struct slot) == 128, "one cache line per thread");

static struct slot slots[XO_SMP_THREADS];

/* Sleep: written by thread 0 only. */
#define SLEEP_AFTER (XO_TIMEBASE_HZ / 2u)       /* Idle time before a thread sleeps. */
#define LOST_AFTER (XO_TIMEBASE_HZ / 10u)       /* A sleep is a millisecond: this long means gone. */
static volatile u32 deep, lost;
/* V1.23.8 (the review of 7 December 2026): the threads kept for their owner. A program's thread, once
 * the program had ended behind the menu, was free for any other job (a band of the interface, a share
 * of a copy), whose result then took the place of the program's: a fault went for a plain end. Held, a
 * thread takes no job and counts as busy until its owner lets it go; its last result stays to be read
 * (xo_smp_done). Written by thread 0 only. */
static volatile u32 held;
static xo_smp_sleeper volatile sleeper;
static xo_smp_guard volatile guard;
#ifndef __powerpc__
static u32 test_time;
void xo_smp_test_clock(u32 ticks) { test_time = ticks; }
/* Everything about sleep back to its first state, lost threads included. */
void xo_smp_test_awake(void) {
    deep = lost = held = 0;
    sleeper = 0;
    guard = 0;
    for (u32 t = 0; t < XO_SMP_THREADS; ++t)
        slots[t].asleep = slots[t].wakes = slots[t].woke_at = slots[t].idle_from = 0;
}
#define now() test_time
#else
#define now() clock()
#endif

/* In .data, not BSS: the waiting threads read it while thread 0 may still be
 * clearing BSS. The loader writes the zero. */
volatile u32 xo_smp_gate __attribute__((section(".data.smp_gate"))) = 0;

void xo_smp_start(void) {
    slots[0].alive = ALIVE;
    resting = 1;
    barrier();
    xo_smp_gate = XO_SMP_GATE;
    barrier();
}

static u32 present(u32 thread) {
    return thread != 0 && thread < XO_SMP_THREADS && slots[thread].alive == (ALIVE | thread);
}

static u32 idle(u32 thread) {
    return present(thread) && !((lost >> thread) & 1u) && slots[thread].wanted == slots[thread].done;
}

void xo_smp_sleep_set(u32 on, xo_smp_sleeper how) {
    if (on && !how) return;
    if (on) sleeper = how;
    barrier();
    deep = on != 0;
    barrier();
}

void xo_smp_guard_set(xo_smp_guard how) {
    guard = how;
    barrier();
}

u32 xo_smp_sleep_on(void) { return deep; }
u32 xo_smp_asleep(u32 thread) { return thread < XO_SMP_THREADS ? slots[thread].asleep : 0; }
u32 xo_smp_wakes(u32 thread) { return thread < XO_SMP_THREADS ? slots[thread].wakes : 0; }
u32 xo_smp_lost(void) { return lost; }

u32 xo_smp_watch(void) {
    u32 time = now();
    for (u32 t = 1; t < XO_SMP_THREADS; ++t) {
        if (!present(t) || ((lost >> t) & 1u)) continue;
        /* Read in this order: the thread writes the time before the mark. */
        u32 asleep = slots[t].asleep, woke_at = slots[t].woke_at;
        /* Signed: a thread that woke just after `time` was read is not late. */
        if (asleep && slots[t].asleep && (int)(time - woke_at) > (int)LOST_AFTER
            && (int)(time - slots[t].woke_at) > (int)LOST_AFTER)
            lost |= 1u << t;
    }
    return lost;
}

/* The thread's own side of sleep: called with nothing to do. */
static void maybe_sleep(u32 thread, struct slot *slot) {
    xo_smp_sleeper how = sleeper;
    if (!deep || !how) {
        slot->asleep = 0;
        slot->idle_from = now();
        return;
    }
    if (!slot->asleep) {
        if (now() - slot->idle_from < SLEEP_AFTER) return;
        slot->woke_at = now();
        barrier();
        slot->asleep = 1;
        barrier();
    }
    how(thread);
    slot->woke_at = now();
    slot->wakes++;
    barrier();
}

void xo_smp_step(u32 thread) {
    if (thread == 0 || thread >= XO_SMP_THREADS) return;
    struct slot *slot = &slots[thread];
    slot->beats++;
    u32 wanted = slot->wanted;
    if (wanted == slot->done) {
        /* Nothing asked: rest (V1.82.5: always, xo_smp_pause says why), sleep if that is allowed, and look again. */
        low();
        pause();
        if (thread == 1u) {
            xo_smp_guard watch = guard;
            if (watch) watch();
        }
        maybe_sleep(thread, slot);
        return;
    }
    normal();
    slot->asleep = 0;                           /* Work: awake for the next half second at least. */
    xo_smp_job job = slot->job;
    u32 start = clock();
    slot->result = job ? job(slot->argument) : 0;
    slot->ticks = clock() - start;
    slot->worked += slot->ticks;
    slot->jobs++;
    slot->idle_from = now();
    barrier();
    slot->done = wanted;
    barrier();
}

u32 xo_smp_arrive(u32 thread) {
    if (thread == 0 || thread >= XO_SMP_THREADS) return 0;
    slots[thread].alive = ALIVE | thread;
    barrier();
    return 1;
}

void xo_smp_entry(u32 thread) {
    if (!xo_smp_arrive(thread)) return;
    for (;;) xo_smp_step(thread);
}

u32 xo_smp_alive(void) {
    u32 mask = 1;
    for (u32 t = 1; t < XO_SMP_THREADS; ++t)
        if (present(t)) mask |= 1u << t;
    return mask;
}

u32 xo_smp_busy(void) {
    u32 mask = 0;
    for (u32 t = 1; t < XO_SMP_THREADS; ++t)
        if (present(t) && (!idle(t) || ((held >> t) & 1u))) mask |= 1u << t;
    return mask;
}

void xo_smp_hold(u32 thread, u32 on) {
    if (!thread || thread >= XO_SMP_THREADS) return;
    barrier();
    held = on ? held | (1u << thread) : held & ~(1u << thread);
    barrier();
}

void xo_smp_gone(u32 thread) {
    if (!thread || thread >= XO_SMP_THREADS) return;
    barrier();
    lost = lost | (1u << thread);
    barrier();
}

u32 xo_smp_beats(u32 thread) {
    return thread < XO_SMP_THREADS ? slots[thread].beats : 0;
}

u32 xo_smp_jobs(u32 thread) {
    return thread < XO_SMP_THREADS ? slots[thread].jobs : 0;
}

u32 xo_smp_worked(u32 thread) { return thread < XO_SMP_THREADS ? slots[thread].worked : 0; }

u32 xo_smp_last_ms(u32 thread) {
    return thread < XO_SMP_THREADS ? slots[thread].ticks / (XO_TIMEBASE_HZ / 1000u) : 0;
}

u32 xo_smp_run_on(u32 thread, xo_smp_job job, void *argument) {
    if (!job || !idle(thread) || ((held >> thread) & 1u)) return 0;
    struct slot *slot = &slots[thread];
    slot->job = job;
    slot->argument = argument;
    barrier();
    slot->wanted = slot->wanted + 1u;
    barrier();
    return thread;
}

/* Two threads of one core share it. The best place for a job is a free
 * thread whose neighbour is free too; the worst is thread 1, whose
 * neighbour is thread 0, the kernel itself. Among equals, the thread that
 * has worked least. */
u32 xo_smp_run(xo_smp_job job, void *argument) {
    u32 best = 0, best_cost = 0xffffffffu;
    for (u32 t = 1; t < XO_SMP_THREADS; ++t) {
        if (!idle(t) || ((held >> t) & 1u)) continue;
        u32 neighbour = t ^ 1u;
        u32 cost = neighbour == 0 ? 2u : (present(neighbour) && !idle(neighbour)) ? 1u : 0u;
        /* A sleeping thread starts a millisecond late: an awake one first. */
        cost |= slots[t].asleep ? 4u : 0u;
        cost = (cost << 24) | (slots[t].jobs > 0xffffffu ? 0xffffffu : slots[t].jobs);
        if (cost < best_cost) {
            best = t;
            best_cost = cost;
        }
    }
    return best ? xo_smp_run_on(best, job, argument) : 0;
}

u32 xo_smp_done(u32 thread, u32 *result) {
    if (!idle(thread)) return 0;
    *result = slots[thread].result;
    return 1;
}

u32 xo_smp_wait(u32 thread, u32 *result, u32 limit_ms) {
    for (u32 ms = 0;; ++ms) {
#ifndef __powerpc__
        xo_smp_step(thread);                /* The PC plays the thread's turn. */
#endif
        if (xo_smp_done(thread, result)) return 1;
        if (ms >= limit_ms) return 0;
        xo_delay_ms(1);
    }
}

/* ---- requests from a job to thread 0 ---- */

/* `wanted`, `call` and `values` are written by the asking thread only;
 * `done`, `answer` and `stop` by thread 0 only. */
static struct ask {
    volatile u32 wanted, done, stop, call, answer;
    volatile u32 values[XO_SMP_ASK_VALUES];
} __attribute__((aligned(128))) asks[XO_PROGRAMS];
static void (*ask_server)(void);

void xo_smp_ask_hook(void (*server)(void)) { ask_server = server; }

u32 xo_smp_ask(u32 program, u32 call, const u32 values[XO_SMP_ASK_VALUES], u32 *answer) {
    if (program >= XO_PROGRAMS) return 0;
    struct ask *ask = &asks[program];
    if (ask->stop) return 0;
    ask->call = call;
    for (u32 i = 0; i < XO_SMP_ASK_VALUES; ++i) ask->values[i] = values[i];
    barrier();
    ask->wanted = ask->wanted + 1u;
    barrier();
#ifndef __powerpc__
    if (ask_server) ask_server();           /* The PC plays thread 0's turn. */
    if (ask->done != ask->wanted) return 0; /* Nobody answered: do not hang the test. */
#endif
    while (ask->done != ask->wanted) {
        if (ask->stop) return 0;
        if (resting) pause();               /* Thread 0 is working for us: leave it the room. */
    }
    *answer = ask->answer;
    return 1;
}

u32 xo_smp_asked(u32 program, u32 *call, u32 values[XO_SMP_ASK_VALUES]) {
    if (program >= XO_PROGRAMS) return 0;
    struct ask *ask = &asks[program];
    if (ask->done == ask->wanted || ask->stop) return 0;
    *call = ask->call;
    for (u32 i = 0; i < XO_SMP_ASK_VALUES; ++i) values[i] = ask->values[i];
    return 1;
}

void xo_smp_answer(u32 program, u32 answer) {
    if (program >= XO_PROGRAMS) return;
    struct ask *ask = &asks[program];
    if (ask->done == ask->wanted) return;
    ask->answer = answer;
    barrier();
    ask->done = ask->wanted;
    barrier();
}

void xo_smp_ask_stop(u32 program, u32 stop) {
    if (program >= XO_PROGRAMS) return;
    struct ask *ask = &asks[program];
    if (!stop) ask->done = ask->wanted;     /* Nobody is asking any more. */
    ask->stop = stop != 0;
    barrier();
}

/* ---- the test calculation ---- */

u32 xo_smp_work(u32 limit) {
    u32 count = 0;
    for (u32 n = 2; n < limit; ++n) {
        u32 prime = 1;
        for (u32 d = 2; d <= n / d; ++d)
            if (n % d == 0) { prime = 0; break; }
        count += prime;
    }
    return count;
}

static u32 work_job(void *argument) {
    return xo_smp_work((u32)(__UINTPTR_TYPE__)argument);
}

u32 xo_smp_post(u32 thread, u32 limit) {
    return xo_smp_run_on(thread, work_job, (void *)(__UINTPTR_TYPE__)limit) != 0;
}
