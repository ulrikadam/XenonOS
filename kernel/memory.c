#include "xenonos.h"

/* Byte accesses are intentional: no alignment exceptions in the early kernel.
 * Keep these calls real so the boot self-test cannot be folded to a constant.
 */
__attribute__((noinline)) void *xo_fill(void *dst, u8 value, u32 count) {
    volatile u8 *p = dst;
    for (u32 i = 0; i < count; ++i) p[i] = value;
    return dst;
}

__attribute__((noinline)) void *xo_copy(void *dst, const void *src, u32 count) {
    volatile u8 *d = dst;
    const volatile u8 *s = src;
    for (u32 i = 0; i < count; ++i) d[i] = s[i];
    return dst;
}

__attribute__((noinline)) u32 xo_checksum(const void *src, u32 count) {
    const volatile u8 *s = src;
    u32 hash = 2166136261u;
    for (u32 i = 0; i < count; ++i) hash = (hash ^ s[i]) * 16777619u;
    return hash;
}

u32 xo_selftest(void) {
    u8 data[32];
    const u8 reference[5] = {'h', 'e', 'l', 'l', 'o'};
    xo_fill(data, 0xa5, sizeof(data));
    xo_copy(data + 8, reference, sizeof(reference));
    for (u32 i = 0; i < sizeof(data); ++i) {
        u8 expected = (i >= 8 && i < 13) ? reference[i - 8] : 0xa5;
        if (data[i] != expected) return 1;
    }
    if (xo_checksum(data + 8, 5) != 0x4f9f2cabu) return 2;
    if (xo_checksum(data, 0) != 2166136261u) return 3;
    return 0;
}

static u32 mark_of(u32 index) { return (index * 0x9e3779b1u) ^ 0x5aa5c33cu; }

u32 xo_watch_dirty(const volatile u32 *at, u32 words) {
    u32 count = 0;
    for (u32 i = 0; i < words; ++i) count += at[i] != 0;
    return count;
}

void xo_watch_mark(volatile u32 *at, u32 words) {
    for (u32 i = 0; i < words; ++i) at[i] = mark_of(i);
}

u32 xo_watch_changed(const volatile u32 *at, u32 words) {
    u32 count = 0;
    for (u32 i = 0; i < words; ++i) count += at[i] != mark_of(i);
    return count;
}
