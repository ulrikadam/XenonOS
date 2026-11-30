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

#define ALIVE 0x600d0000u

/* One cache line (128 bytes) per thread: a thread writing its slot never
 * slows the others down. `job`, `argument` and `wanted` are written by
 * thread 0 only, the rest by the slot's own thread only. */
struct slot {
    volatile u32 alive, beats, wanted, done, result, jobs, ticks;
    xo_smp_job volatile job;
    void *volatile argument;
} __attribute__((aligned(128)));
_Static_assert(sizeof(struct slot) == 128, "one cache line per thread");

static struct slot slots[XO_SMP_THREADS];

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
    return present(thread) && slots[thread].wanted == slots[thread].done;
}

void xo_smp_step(u32 thread) {
    if (thread == 0 || thread >= XO_SMP_THREADS) return;
    struct slot *slot = &slots[thread];
    slot->beats++;
    u32 wanted = slot->wanted;
    if (wanted == slot->done) {
        /* Nothing asked: rest, and look again. */
        if (resting) {
            low();
            pause();
        } else {
            normal();
        }
        return;
    }
    normal();
    xo_smp_job job = slot->job;
    u32 start = clock();
    slot->result = job ? job(slot->argument) : 0;
    slot->ticks = clock() - start;
    slot->jobs++;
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
        if (present(t) && !idle(t)) mask |= 1u << t;
    return mask;
}

u32 xo_smp_beats(u32 thread) {
    return thread < XO_SMP_THREADS ? slots[thread].beats : 0;
}

u32 xo_smp_jobs(u32 thread) {
    return thread < XO_SMP_THREADS ? slots[thread].jobs : 0;
}

u32 xo_smp_last_ms(u32 thread) {
    return thread < XO_SMP_THREADS ? slots[thread].ticks / (XO_TIMEBASE_HZ / 1000u) : 0;
}

u32 xo_smp_run_on(u32 thread, xo_smp_job job, void *argument) {
    if (!job || !idle(thread)) return 0;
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
        if (!idle(t)) continue;
        u32 neighbour = t ^ 1u;
        u32 cost = neighbour == 0 ? 2u : (present(neighbour) && !idle(neighbour)) ? 1u : 0u;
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
static struct {
    volatile u32 wanted, done, stop, call, answer;
    volatile u32 values[XO_SMP_ASK_VALUES];
} ask __attribute__((aligned(128)));
static void (*ask_server)(void);

void xo_smp_ask_hook(void (*server)(void)) { ask_server = server; }

u32 xo_smp_ask(u32 call, const u32 values[XO_SMP_ASK_VALUES], u32 *answer) {
    if (ask.stop) return 0;
    ask.call = call;
    for (u32 i = 0; i < XO_SMP_ASK_VALUES; ++i) ask.values[i] = values[i];
    barrier();
    ask.wanted = ask.wanted + 1u;
    barrier();
#ifndef __powerpc__
    if (ask_server) ask_server();           /* The PC plays thread 0's turn. */
    if (ask.done != ask.wanted) return 0;   /* Nobody answered: do not hang the test. */
#endif
    while (ask.done != ask.wanted) {
        if (ask.stop) return 0;
        if (resting) pause();               /* Thread 0 is working for us: leave it the room. */
    }
    *answer = ask.answer;
    return 1;
}

u32 xo_smp_asked(u32 *call, u32 values[XO_SMP_ASK_VALUES]) {
    if (ask.done == ask.wanted || ask.stop) return 0;
    *call = ask.call;
    for (u32 i = 0; i < XO_SMP_ASK_VALUES; ++i) values[i] = ask.values[i];
    return 1;
}

void xo_smp_answer(u32 answer) {
    if (ask.done == ask.wanted) return;
    ask.answer = answer;
    barrier();
    ask.done = ask.wanted;
    barrier();
}

void xo_smp_ask_stop(u32 stop) {
    if (!stop) ask.done = ask.wanted;       /* Nobody is asking any more. */
    ask.stop = stop != 0;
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
