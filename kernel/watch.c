#include "watch.h"

/* See include/watch.h. Shared between hardware threads as in kernel/smp.c: an aligned word is written whole,
 * by one thread only, and `sync` orders one thread's stores as the others see them. */
#ifdef __powerpc__
#define barrier() __asm__ volatile("sync" ::: "memory")
#else
#define barrier() ((void)0)
#endif

static struct {
    /* Written by the guard (thread 1) only. */
    volatile u32 started, seen, last_ticks, rest, clock_ms, since_ms, stalling, shown, asked, ended, missed;
    volatile u32 report_ms, report_sampled, report_user, report_depth, report_shown, report_missed;
    volatile u32 report_trace[XO_WATCH_TRACE];
    /* Written by thread 0's timer interrupt only. */
    volatile u32 answered, user, depth, trace[XO_WATCH_TRACE];
    /* Written by thread 0's loop only. */
    volatile u32 taken, held, per_ms;
} w;

static struct {
    volatile u32 count, kept;                   /* Written by the threads that fault. `kept`: the fault whose */
    volatile u32 words[sizeof(struct xo_crash_frame) / 4u];     /* frame is in `words` (its number, from 1). */
    volatile u32 taken;                         /* Written by thread 0's loop. */
} faults;

void xo_watch_reset(u32 ticks_per_ms) {
    w.started = w.stalling = w.shown = w.missed = w.held = 0;
    w.taken = w.ended;                          /* Nothing old is told. */
    w.answered = w.asked;
    barrier();
    w.per_ms = ticks_per_ms;
    barrier();
}

void xo_watch_hold(u32 on) {
    w.held = on != 0;
    barrier();
}

/* The stall that just ended, for the main loop. Not while it still has one to read: counted then. */
static void finish(u32 ms) {
    if (w.ended != w.taken) {
        w.missed = w.missed + 1u;
        return;
    }
    u32 sampled = w.answered == w.asked;        /* The timer answered this very question. */
    w.report_ms = ms;
    w.report_sampled = sampled;
    w.report_user = sampled ? w.user : 0u;
    w.report_depth = sampled ? w.depth : 0u;
    for (u32 i = 0; i < XO_WATCH_TRACE; ++i) w.report_trace[i] = sampled && i < w.depth ? w.trace[i] : 0u;
    w.report_shown = w.shown;
    w.report_missed = w.missed;
    w.missed = 0;
    barrier();
    w.ended = w.ended + 1u;
    barrier();
}

u32 xo_watch_guard(u32 turns, u32 ticks) {
    u32 per_ms = w.per_ms;
    if (!per_ms) return XO_WATCH_NOTHING;
    if (!w.started) {
        w.started = 1;
        w.seen = turns;
        w.last_ticks = ticks;
        w.rest = w.clock_ms = w.since_ms = 0;
        return XO_WATCH_NOTHING;
    }
    u32 rest = w.rest + (ticks - w.last_ticks);         /* Its own clock, in milliseconds: it never wraps short. */
    w.last_ticks = ticks;
    w.clock_ms = w.clock_ms + rest / per_ms;
    w.rest = rest % per_ms;
    if (w.held) {                                       /* Not watched: nothing counts from before. */
        w.seen = turns;
        w.since_ms = w.clock_ms;
        w.stalling = w.shown = 0;
        return XO_WATCH_NOTHING;
    }
    if (turns != w.seen) {
        if (w.stalling) finish(w.clock_ms - w.since_ms);
        w.seen = turns;
        w.since_ms = w.clock_ms;
        w.stalling = w.shown = 0;
        return XO_WATCH_NOTHING;
    }
    u32 ms = w.clock_ms - w.since_ms;
    if (ms >= XO_WATCH_SAY_MS && !w.stalling) {
        w.stalling = 1;
        barrier();
        w.asked = w.asked + 1u;                         /* The timer of thread 0 is asked where it is. */
        barrier();
    }
    if (ms >= XO_WATCH_SHOW_MS && !w.shown) {
        w.shown = 1;
        return XO_WATCH_SHOW;
    }
    return XO_WATCH_NOTHING;
}

static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

void xo_watch_sample(u32 at, u32 back, u32 pointer, u32 user, const u8 *stack, u32 bottom, u32 top) {
    u32 asked = w.asked;
    if (asked == w.answered) return;                    /* Nobody asks: nothing is read. */
    u32 depth = 0;
    w.trace[depth++] = at;
    if (!user) {
        w.trace[depth++] = back;
        /* The callers. Every frame must lie whole in the stack given, above the one before it, on a word:
         * anything else (another stack, a pointer used for something else) ends the list. */
        u32 frame = pointer;
        for (u32 hops = 0; stack && top >= bottom + 8u && hops < 64u && depth < XO_WATCH_TRACE; ++hops) {
            if ((frame & 3u) || frame < bottom || frame > top - 8u) break;
            u32 next = be32(stack + (frame - bottom));
            if (next <= frame || (next & 3u) || next > top - 8u) break;
            u32 to = be32(stack + (next - bottom) + 4u);
            if (to && to != w.trace[depth - 1u]) w.trace[depth++] = to;
            frame = next;
        }
    }
    w.user = user != 0;
    w.depth = depth;
    barrier();
    w.answered = asked;
    barrier();
}

u32 xo_watch_take(struct xo_watch_report *out) {
    if (!out || w.ended == w.taken) return 0;
    out->ms = w.report_ms;
    out->sampled = w.report_sampled;
    out->user = w.report_user;
    out->depth = w.report_depth < XO_WATCH_TRACE ? w.report_depth : XO_WATCH_TRACE;
    for (u32 i = 0; i < XO_WATCH_TRACE; ++i) out->trace[i] = w.report_trace[i];
    out->shown = w.report_shown;
    out->missed = w.report_missed;
    barrier();
    w.taken = w.ended;
    barrier();
    return 1;
}

void xo_watch_now(struct xo_watch_report *out) {
    if (!out) return;
    u32 sampled = w.answered == w.asked && w.stalling;
    out->ms = w.clock_ms - w.since_ms;
    out->sampled = sampled;
    out->user = sampled ? w.user : 0u;
    out->depth = sampled ? (w.depth < XO_WATCH_TRACE ? w.depth : XO_WATCH_TRACE) : 0u;
    for (u32 i = 0; i < XO_WATCH_TRACE; ++i) out->trace[i] = sampled && i < out->depth ? w.trace[i] : 0u;
    out->shown = w.shown;
    out->missed = w.missed;
}

_Static_assert(sizeof(struct xo_crash_frame) % 4u == 0, "a frame of whole words");

void xo_watch_fault(const struct xo_crash_frame *frame) {
    if (!frame) return;
    if (faults.count == faults.taken) {                 /* The first one not told yet: its frame is kept. */
        const volatile u32 *from = (const volatile u32 *)(const void *)frame;
        for (u32 i = 0; i < sizeof(struct xo_crash_frame) / 4u; ++i) faults.words[i] = from[i];
        faults.kept = faults.count + 1u;
    }
    barrier();
    faults.count = faults.count + 1u;
    barrier();
}

u32 xo_watch_fault_take(struct xo_crash_frame *out, u32 *more) {
    u32 count = faults.count;
    if (!out || count == faults.taken) return 0;
    u32 kept = faults.kept == faults.taken + 1u;        /* Its frame was kept: nothing older was waiting. */
    volatile u32 *to = (volatile u32 *)(void *)out;
    for (u32 i = 0; i < sizeof(struct xo_crash_frame) / 4u; ++i) to[i] = kept ? faults.words[i] : 0u;
    if (more) *more = count - faults.taken - 1u;
    barrier();
    faults.taken = count;
    barrier();
    return kept ? 1u : 2u;
}
