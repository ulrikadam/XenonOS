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
/* How many helper threads may be used at most (0: none, for comparisons). */
void xo_spread_limit(u32 helpers);
/* How many threads worked on the last block, the caller's included. */
u32 xo_spread_last(void);

#endif
