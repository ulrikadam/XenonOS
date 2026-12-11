#include "stack.h"

/* See include/stack.h. The accesses are volatile: real reads and writes of the memory, one word at a time, never
 * folded into a call the kernel does not have. */
#define MARK 0x50494c45u                        /* "PILE". */

void xo_stack_prepare(u32 *bottom, u32 *below) {
    volatile u32 *p = bottom;
    if (!bottom || !below) return;
    for (u32 i = 0; i < XO_STACK_MARK_WORDS; ++i) p[i] = MARK ^ i;
    for (p = bottom + XO_STACK_MARK_WORDS; p < (volatile u32 *)below; ++p) *p = 0;
}

u32 xo_stack_marked(const u32 *bottom) {
    const volatile u32 *p = bottom;
    if (!bottom) return 0;
    for (u32 i = 0; i < XO_STACK_MARK_WORDS; ++i)
        if (p[i] != (MARK ^ i)) return 0;
    return 1;
}

u32 xo_stack_used(const u32 *bottom, const u32 *top) {
    const volatile u32 *p = bottom, *end = top;
    if (!bottom || !top || top < bottom + XO_STACK_MARK_WORDS) return 0;
    p += XO_STACK_MARK_WORDS;
    while (p < end && !*p) ++p;
    return (u32)(end - p) * 4u;
}
