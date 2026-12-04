#ifndef XENONOS_H
#define XENONOS_H

typedef unsigned char u8;
typedef unsigned int u32;
_Static_assert(sizeof(u32) == 4, "32-bit words required");

void *xo_fill(void *dst, u8 value, u32 count);
/* Source and destination must not overlap. */
void *xo_copy(void *dst, const void *src, u32 count);
u32 xo_checksum(const void *src, u32 count);
u32 xo_selftest(void);

/* Watching memory that nothing should use: how many words are not zero;
 * fill it with a pattern that differs from word to word; how many words
 * no longer hold it. The caller sees to the processor's cache. */
u32 xo_watch_dirty(const volatile u32 *at, u32 words);
void xo_watch_mark(volatile u32 *at, u32 words);
u32 xo_watch_changed(const volatile u32 *at, u32 words);

struct xo_mailbox {
    u32 magic;          /* 0x58454e4f = XENO */
    u32 version;
    u32 stage;          /* 1=C, 2=tested, 3=display flushed, 0xfe=video rejected */
    u32 dtb_physical;   /* Saved only: not dereferenced by milestone 0. */
    u32 elf_entry;
    u32 pir;
    u32 msr_low;
    u32 selftest_error;
    u32 heartbeat;
    u32 video_error;
    u32 video_base;
    u32 video_width;
    u32 video_height;
    u32 ticks;          /* Version 3: seconds, or loop periods in fallback. */
    u32 ticks_fallback; /* 1 when the time base was seen stopped. */
};
extern volatile struct xo_mailbox xenonos_mailbox;

/* How many programs can be open at once (docs/PROTECTION.md, step 7): one
 * for each core that is not the kernel's. They are numbered from 0. */
#define XO_PROGRAMS 2u

#endif
