#ifndef XENONOS_SPREAD_H
#define XENONOS_SPREAD_H
#include "xenonos.h"

/* Filling or copying a large block of 32-bit words, shared between the
 * processor threads that are free (docs/COEURS.md). Called from thread 0
 * only; returns when every word is written. Small blocks, and any block
 * when no helper thread is free, are simply done by the caller's thread.
 * The two blocks of a copy must not overlap. */
void xo_spread_fill(volatile u32 *to, u32 words, u32 value);
void xo_spread_copy(volatile u32 *to, const u32 *from, u32 words);
/* Eight bytes at a time (include/wide.h) for the copies, for the fills:
 * both off until the kernel has checked that they are exact (copies_start
 * and copies_trial in kernel/main.c).
 * xo_spread_wide_now: 1 for the copies, 2 for the fills, added up. */
void xo_spread_wide(u32 copies, u32 fills);
u32 xo_spread_wide_now(void);
/* V1.9.0: the way of include/wide.h (XO_WIDE_64 or XO_WIDE_VECTOR) may be
 * given to xo_spread_wide; which ones take the vector unit, as above. */
u32 xo_spread_vector_now(void);
/* How many helper threads may be used at most (0: none, for comparisons). */
void xo_spread_limit(u32 helpers);
/* How many threads worked on the last block, the caller's included. */
u32 xo_spread_last(void);

#endif
