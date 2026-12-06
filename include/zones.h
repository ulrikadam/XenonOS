#ifndef XENONOS_ZONES_H
#define XENONOS_ZONES_H
#include "xenonos.h"

/* Who owns which part of the memory, and a distributor for the part that
 * nothing owns (docs/MEMOIRE.md). One table, filled at start: a part of
 * the memory is never declared twice. The distributor hands out whole
 * blocks of 64 KiB and takes them back. Neither touches the memory
 * itself: they only keep accounts. Thread 0 only. */
#define XO_MEMORY_BYTES 0x20000000u     /* 512 MiB, by the model: nothing in the reference code measures it. */
#define XO_BLOCK_BYTES 0x00010000u
/* The kernel's window: its code, data and stacks, then a reserve that is
 * what remains (arch/powerpc/kernel.ld, scripts/verify_elf.py). */
#define XO_KERNEL_BASE 0x00100000u
#define XO_KERNEL_END 0x00400000u
/* What is handed out: since M126 (V1.1.0) every part of the memory that
 * no zone holds, 418 MiB (192 MiB until then: the pictures' 224 MiB and
 * 2 MiB without use were fixed zones). Since V1.10.0 (the user's request
 * of 6 December 2026, "on fait la mémoire") also the 32 MiB just below the
 * screen (0x1C000000 to 0x1E000000), never seen changed by top_watch in
 * any session since M126: 450 MiB. The 32 MiB from the screen up stay
 * left alone, looked at only. */
#define XO_HEAP_BASE 0x01e00000u
#define XO_HEAP_END 0x1e000000u
/* What programs borrow comes from above this: the part of the distributor
 * their pages can show (include/user.h, XO_USER_HEAP_SHIFT), 224 MiB. */
#define XO_LEND_BASE 0x10000000u
#define XO_HEAP_BLOCKS ((XO_HEAP_END - XO_HEAP_BASE) / XO_BLOCK_BYTES)
#define XO_ZONE_MAX 16u

enum { XO_ZONE_LOW, XO_ZONE_KERNEL, XO_ZONE_PROGRAMS, XO_ZONE_IMAGES, XO_ZONE_WORK, XO_ZONE_HEAP, XO_ZONE_KEPT };

struct xo_zone {
    u32 base, bytes, kind;
    const char *name;
};

void xo_zones_reset(void);
/* 0 when recorded. 1: empty. 2: beyond the memory. 3: overlaps a zone
 * already declared. 4: the table is full. */
u32 xo_zones_declare(u32 base, u32 bytes, u32 kind, const char *name);
u32 xo_zones_count(void);
const struct xo_zone *xo_zones_at(u32 index);   /* By rising address; 0 past the last. */
u32 xo_zones_unclaimed(void);                   /* Bytes of the memory that are in no zone. */
/* 1 when [base, base + bytes) lies inside one zone of that kind. */
u32 xo_zones_inside(u32 base, u32 bytes, u32 kind);

/* The distributor. Closed until xo_heap_open(1): nothing is handed out
 * before the start-up checks have passed. */
enum { XO_OWNER_KERNEL = 1, XO_OWNER_PROGRAM = 2, XO_OWNER_TRIAL = 3, XO_OWNER_SECOND = 4 };
/* Each program that can be open has its own pieces. */
#define XO_OWNER_OF(program) ((program) ? XO_OWNER_SECOND : XO_OWNER_PROGRAM)
void xo_heap_reset(void);                       /* Everything free, closed. */
void xo_heap_open(u32 open);
u32 xo_heap_is_open(void);
/* Rounded up to whole blocks, lowest address that fits. 0 when closed,
 * when `bytes` or `owner` is 0, or when nothing that large is left. */
void *xo_heap_take(u32 bytes, u32 owner);
/* M126: the same, the piece at `lowest` or above (XO_LEND_BASE for programs). */
void *xo_heap_take_above(u32 bytes, u32 owner, u32 lowest);
u32 xo_heap_give(const void *base);             /* 0 when given back; 1 when nothing taken starts there. */
u32 xo_heap_give_all(u32 owner);                /* Pieces given back. */
u32 xo_heap_size(const void *base);             /* Bytes of the piece that starts there, 0 otherwise. */
u32 xo_heap_owner(const void *base);            /* Who holds the piece that starts there, 0 otherwise. */
u32 xo_heap_span_taken(u32 base, u32 bytes);    /* 1 when any block of that span is taken. */

struct xo_heap_state {
    u32 total, taken, largest, peak;            /* Bytes: in all, handed out, largest free piece, most ever handed out. */
    u32 pieces;                                 /* Pieces handed out now. */
};
void xo_heap_state(struct xo_heap_state *out);

#endif
