#ifndef XENONOS_STACK_H
#define XENONOS_STACK_H
#include "xenonos.h"

/* V1.42.0 (the review of 10 December 2026): the stack of the kernel's own thread, watched. It was 16 KiB, with
 * the kernel's variables right under it and nothing to tell when it reached them: the deepest way down counted
 * in the built kernel came to about 15 KiB. It is now 64 KiB (arch/powerpc/kernel.ld) and:
 * - a mark is written in its lowest XO_STACK_MARK_WORDS words at power-on and looked at every turn of the main
 *   loop: once it is no longer whole, the stack went all the way down, the variables under it are not to be
 *   trusted, and the kernel says so (the screen, the journal);
 * - what it never used stays zero (cleared at power-on, below the frame of the caller), so that the lowest
 *   word ever written tells how deep it went: said in the journal as it grows.
 * Pure: the bounds are given; kernel/main.c gives the linker's. Words of 4 bytes, the stack's own alignment. */
#define XO_STACK_MARK_WORDS 16u
/* The mark written at `bottom`, and zeros from there up to `below` (a place under the caller's own frame). */
void xo_stack_prepare(u32 *bottom, u32 *below);
/* 1 while the mark at `bottom` is whole. */
u32 xo_stack_marked(const u32 *bottom);
/* The bytes from the lowest word ever written (above the mark) to `top`. */
u32 xo_stack_used(const u32 *bottom, const u32 *top);

#endif
