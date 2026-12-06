#include "wide.h"

#define BLOCK_WORDS 32u                     /* 128 bytes. */

static u32 odd(const volatile void *at) { return ((__UINTPTR_TYPE__)at & 7u) != 0; }
static u32 sixteenth(const volatile void *at) { return (u32)((__UINTPTR_TYPE__)at & 15u); }

void xo_words_copy(volatile u32 *to, const u32 *from, u32 words, u32 wide) {
    if (wide == XO_WIDE_VECTOR && sixteenth(to) == sixteenth(from)) {      /* V1.9.0. */
        while (sixteenth(to) && words) {    /* Three words at most: then both are multiples of 16. */
            *to++ = *from++;
            --words;
        }
        u32 blocks = words / BLOCK_WORDS;
        if (blocks) xo_vmx_copy(to, from, blocks);
        to += blocks * BLOCK_WORDS;
        from += blocks * BLOCK_WORDS;
        words -= blocks * BLOCK_WORDS;
    } else if (wide && odd(to) == odd(from)) {
        if (odd(to) && words) {             /* One word, and both are multiples of 8. */
            *to++ = *from++;
            --words;
        }
        u32 blocks = words / BLOCK_WORDS;
        if (blocks) xo_wide_copy(to, from, blocks);
        to += blocks * BLOCK_WORDS;
        from += blocks * BLOCK_WORDS;
        words -= blocks * BLOCK_WORDS;
    }
    for (u32 i = 0; i < words; ++i) to[i] = from[i];
}

void xo_words_fill(volatile u32 *to, u32 words, u32 value, u32 wide) {
    if (wide == XO_WIDE_VECTOR) {                                           /* V1.9.0. */
        while (sixteenth(to) && words) {
            *to++ = value;
            --words;
        }
        u32 blocks = words / BLOCK_WORDS;
        if (blocks) xo_vmx_fill(to, blocks, value);
        to += blocks * BLOCK_WORDS;
        words -= blocks * BLOCK_WORDS;
    } else if (wide) {
        if (odd(to) && words) {
            *to++ = value;
            --words;
        }
        u32 blocks = words / BLOCK_WORDS;
        if (blocks) xo_wide_fill(to, blocks, value);
        to += blocks * BLOCK_WORDS;
        words -= blocks * BLOCK_WORDS;
    }
    for (u32 i = 0; i < words; ++i) to[i] = value;
}

u32 xo_words_not(const volatile u32 *at, u32 words, u32 value) {
    u32 count = 0;
    for (u32 i = 0; i < words; ++i) count += at[i] != value;
    return count;
}

#define SMALL_WORDS 100u
#define HALF (XO_WIDE_WORK / 2u)
#define GUARD_VALUE 0xa5c3960fu

static u32 pattern(u32 index) { return (index + 1u) * 0x9e3779b1u; }

u32 xo_wide_check(volatile u32 *work, u32 way) {
    volatile u32 *from = work, *to = work + HALF;
    u32 wrong = 0;
    for (u32 i = 0; i < HALF; ++i) from[i] = pattern(i);
    for (u32 words = 0; words <= SMALL_WORDS; ++words) {
        for (u32 start = 0; start < 4u; ++start) {
            for (u32 source = 0; source < 4u; ++source) {
                xo_words_fill(to, HALF, GUARD_VALUE, 0);
                xo_words_copy(to + start, (const u32 *)from + source, words, way);
                for (u32 i = 0; i < HALF; ++i) {
                    u32 inside = i >= start && i - start < words;
                    wrong += to[i] != (inside ? pattern(i - start + source) : GUARD_VALUE);
                }
            }
            xo_words_fill(to, HALF, GUARD_VALUE, 0);
            xo_words_fill(to + start, words, pattern(words), way);
            for (u32 i = 0; i < HALF; ++i) {
                u32 inside = i >= start && i - start < words;
                wrong += to[i] != (inside ? pattern(words) : GUARD_VALUE);
            }
        }
    }
    for (u32 i = 0; i < HALF; ++i) wrong += from[i] != pattern(i);      /* What was read did not change. */
    return wrong;
}

u32 xo_wide_better(const u32 *old_ticks, const u32 *new_ticks, u32 count) {
    u32 faster = 0;
    for (u32 i = 0; i < count; ++i) {
        u32 old = old_ticks[i], now = new_ticks[i];
        if (!old || !now) return 0;                 /* A clock that does not move proves nothing. */
        if (now > old && now - old > old / 50u) return 0;
        if (now < old && old - now >= old / 20u && old >= 20u) faster = 1;
    }
    return faster;
}
