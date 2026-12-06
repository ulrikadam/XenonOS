#ifndef XENONOS_WIDE_H
#define XENONOS_WIDE_H
#include "xenonos.h"

/* Copying and filling memory eight bytes at a time (docs/COEURS.md). The
 * kernel is 32-bit code, but the processor's registers are 64 bits wide
 * and its 64-bit loads and stores work in that mode too.
 *
 * arch/powerpc/wide.S: whole blocks of 128 bytes, at addresses that are
 * multiples of 8; nothing for no block. They only use registers a function
 * may change, and the interrupt entry keeps those whole (cpu.S). */
void xo_wide_copy(volatile u32 *to, const u32 *from, u32 blocks);
void xo_wide_fill(volatile u32 *to, u32 blocks, u32 value);

/* V1.9.0, arch/powerpc/vmx.S: the same, sixteen bytes at a time with the
 * vector unit, at addresses that are multiples of 16 (the 64-bit way on a
 * thread whose vector unit is off). */
void xo_vmx_copy(volatile u32 *to, const u32 *from, u32 blocks);
void xo_vmx_fill(volatile u32 *to, u32 blocks, u32 value);

/* The ways, for `wide` below. */
#define XO_WIDE_WORDS 0u
#define XO_WIDE_64 1u
#define XO_WIDE_VECTOR 2u

/* Any number of words, at any word: with `wide`, by whole blocks where the
 * addresses allow it and word by word for the rest; without, word by word,
 * as before. XO_WIDE_VECTOR when both addresses are alike to 16 bytes,
 * otherwise the 64-bit way. The two parts of a copy must not overlap. */
void xo_words_copy(volatile u32 *to, const u32 *from, u32 words, u32 wide);
void xo_words_fill(volatile u32 *to, u32 words, u32 value, u32 wide);
/* How many words do not hold `value`. */
u32 xo_words_not(const volatile u32 *at, u32 words, u32 value);

/* Tries a way (XO_WIDE_64 or XO_WIDE_VECTOR) on every small size and every
 * start of a block, and looks at the words around too. `work` is
 * XO_WIDE_WORK words, a multiple of 128 bytes. Returns the words found
 * wrong. */
#define XO_WIDE_WORK 512u
u32 xo_wide_check(volatile u32 *work, u32 way);

/* 1 when the new times are worth it: none is more than 2 % longer than the
 * old one, and one at least is 5 % shorter or better. */
u32 xo_wide_better(const u32 *old_ticks, const u32 *new_ticks, u32 count);

#endif
