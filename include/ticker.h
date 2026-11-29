#ifndef XENONOS_TICKER_H
#define XENONOS_TICKER_H
#include "xenonos.h"

/* libxenon drivers/ppc/timebase.h: 3192000000 / 64 ticks per second. */
#define XO_TIMEBASE_HZ 49875000u
/* Identical consecutive readings before the time base is declared stopped;
 * also the fallback period, in main-loop iterations. */
#define XO_TICKER_STALL_LOOPS 4000000u

struct xo_ticker {
    u32 last_tick;      /* Time base value of the last counted second. */
    u32 previous;       /* Previous raw reading, to detect a stopped time base. */
    u32 stalled;        /* Consecutive identical readings, or fallback loops. */
    u32 count;          /* Seconds, or fallback periods when fallback != 0. */
    u32 fallback;       /* Sticky: 1 once the time base was seen stopped. */
};

void xo_ticker_init(struct xo_ticker *, u32 timebase_low);
/* Call at least once per 80 s of time base. Returns 1 when the display must
 * be refreshed (count advanced, or the fallback mode was just entered). */
u32 xo_ticker_step(struct xo_ticker *, u32 timebase_low);

#endif
