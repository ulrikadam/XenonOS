#include "spread.h"
#include "smp.h"
#include "wide.h"

/* Big memory jobs cut into parts, one part per processor thread.
 *
 * Thread 0 keeps the first part; the others go to helper threads that are
 * free at that moment. Thread 1 is never used: it shares its core with
 * thread 0, which is working too. Parts are cut on 128-byte boundaries, so
 * no two threads ever write the same cache line. A job reads and writes
 * only the memory of its own part.
 */
#define PARTS 5u                            /* Thread 0 and threads 2 to 5. */
#define SMALL 0x10000u                      /* Words: below 256 KiB, sharing costs more than it saves. */

struct part {
    volatile u32 *to;
    const u32 *from;                        /* 0: fill with `value`. */
    u32 words, value, wide;
};

static struct part parts[PARTS];
static u32 helpers_allowed = PARTS - 1u, last_parts = 1;
static u32 wide_copies, wide_fills;         /* Off until the kernel has checked them. */

static void run(const struct part *p) {
    if (p->from) xo_words_copy(p->to, p->from, p->words, p->wide);
    else xo_words_fill(p->to, p->words, p->value, p->wide);
}

static u32 part_job(void *argument) {
    run((const struct part *)argument);
    return 0;
}

void xo_spread_limit(u32 helpers) {
    helpers_allowed = helpers > PARTS - 1u ? PARTS - 1u : helpers;
}

void xo_spread_wide(u32 copies, u32 fills) {
    wide_copies = copies > XO_WIDE_VECTOR ? XO_WIDE_VECTOR : copies;       /* V1.9.0: the way itself is kept. */
    wide_fills = fills > XO_WIDE_VECTOR ? XO_WIDE_VECTOR : fills;
}

u32 xo_spread_wide_now(void) { return (wide_copies != 0) | (u32)(wide_fills != 0) << 1; }

u32 xo_spread_vector_now(void) {
    return (wide_copies == XO_WIDE_VECTOR) | (u32)(wide_fills == XO_WIDE_VECTOR) << 1;
}

u32 xo_spread_last(void) { return last_parts; }

static void spread(volatile u32 *to, const u32 *from, u32 words, u32 value) {
    u32 helper[PARTS - 1u], helpers = 0, wide = from ? wide_copies : wide_fills;
    if (words >= SMALL) {
        u32 busy = xo_smp_busy(), alive = xo_smp_alive();
        for (u32 t = 2; t < XO_SMP_THREADS && helpers < helpers_allowed; ++t)
            if ((alive >> t & 1u) && !(busy >> t & 1u)) helper[helpers++] = t;
    }
    /* Equal shares, rounded down to whole cache lines; thread 0 takes the
     * first share and whatever the rounding left over. */
    u32 share = (words / (helpers + 1u)) & ~31u, started = 0;
    if (!share) helpers = 0;
    u32 first = (words - helpers * share + 31u) & ~31u;     /* Thread 0's own share. */
    if (!helpers) first = words;
    for (u32 i = 0; i < helpers; ++i) {
        struct part *p = &parts[i + 1u];
        u32 offset = first + i * share;
        p->to = to + offset;
        p->from = from ? from + offset : 0;
        p->words = i + 1u < helpers ? share : words - offset;
        p->value = value;
        p->wide = wide;
        if (xo_smp_run_on(helper[i], part_job, p)) started |= 1u << i;
        else run(p);                        /* Taken meanwhile: done here. */
    }
    parts[0].to = to;
    parts[0].from = from;
    parts[0].words = first;
    parts[0].value = value;
    parts[0].wide = wide;
    run(&parts[0]);
    last_parts = 1;
    for (u32 i = 0; i < helpers; ++i) {
        u32 unused = 0;
        if (!(started >> i & 1u)) continue;
        last_parts++;
#ifdef __powerpc__
        /* A part takes a millisecond or two: watch for its end without the
         * one-millisecond steps of xo_smp_wait, which is kept for the case
         * where it does not come. */
        for (u32 spins = 0; spins < 4000000u && !xo_smp_done(helper[i], &unused); ++spins) {}
#endif
        /* A helper that does not answer: the same words are written again
         * here. Whatever it still writes later is the same data. */
        if (!xo_smp_wait(helper[i], &unused, 2000)) run(&parts[i + 1u]);
    }
}

void xo_spread_fill(volatile u32 *to, u32 words, u32 value) {
    if (to && words) spread(to, 0, words, value);
}

void xo_spread_copy(volatile u32 *to, const u32 *from, u32 words) {
    if (to && from && words) spread(to, from, words, 0);
}
