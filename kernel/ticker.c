#include "ticker.h"

/* Pure logic, no hardware access: the caller supplies the low 32 bits of the
 * time base. Unsigned subtraction keeps the comparison valid across the
 * 32-bit wrap (about 86 s at XO_TIMEBASE_HZ).
 */
void xo_ticker_init(struct xo_ticker *t, u32 timebase_low) {
    t->last_tick = timebase_low;
    t->previous = timebase_low;
    t->stalled = 0;
    t->count = 0;
    t->fallback = 0;
}

u32 xo_ticker_step(struct xo_ticker *t, u32 timebase_low) {
    if (t->fallback) {
        if (++t->stalled < XO_TICKER_STALL_LOOPS) return 0;
        t->stalled = 0;
        t->count++;
        return 1;
    }
    if (timebase_low == t->previous) {
        if (++t->stalled < XO_TICKER_STALL_LOOPS) return 0;
        /* Never guess a duration: switch to a visibly different unit. */
        t->stalled = 0;
        t->fallback = 1;
        return 1;
    }
    t->previous = timebase_low;
    t->stalled = 0;
    u32 elapsed = timebase_low - t->last_tick;
    /* A reading "before" the last tick (glitch) must not start a burst. */
    if (elapsed < XO_TIMEBASE_HZ || elapsed >= 0x80000000u) return 0;
    t->last_tick += XO_TIMEBASE_HZ;
    t->count++;
    return 1;
}

#ifdef _WIN32
/* PC test harness only: repeat one reading without millions of FFI calls. */
u32 xo_ticker_run_stalled(struct xo_ticker *t, u32 timebase_low, u32 steps) {
    u32 refreshes = 0;
    for (u32 i = 0; i < steps; ++i) refreshes += xo_ticker_step(t, timebase_low);
    return refreshes;
}
#endif
