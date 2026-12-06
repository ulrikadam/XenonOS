#include "zones.h"

/* The memory map and the distributor (docs/MEMOIRE.md). Accounts only:
 * nothing here reads or writes the memory it describes. */

static struct xo_zone zones[XO_ZONE_MAX];
static u32 zone_count;

void xo_zones_reset(void) { zone_count = 0; }

u32 xo_zones_declare(u32 base, u32 bytes, u32 kind, const char *name) {
    if (!bytes) return 1;
    if (bytes > XO_MEMORY_BYTES || base > XO_MEMORY_BYTES - bytes) return 2;
    u32 place = zone_count;
    for (u32 i = 0; i < zone_count; ++i) {
        if (base < zones[i].base + zones[i].bytes && zones[i].base < base + bytes) return 3;
        if (place == zone_count && base < zones[i].base) place = i;
    }
    if (zone_count >= XO_ZONE_MAX) return 4;
    /* Kept by rising address. Field by field: the kernel has no memcpy. */
    for (u32 i = zone_count; i > place; --i) {
        zones[i].base = zones[i - 1].base;
        zones[i].bytes = zones[i - 1].bytes;
        zones[i].kind = zones[i - 1].kind;
        zones[i].name = zones[i - 1].name;
    }
    zones[place].base = base;
    zones[place].bytes = bytes;
    zones[place].kind = kind;
    zones[place].name = name;
    zone_count++;
    return 0;
}

u32 xo_zones_count(void) { return zone_count; }

const struct xo_zone *xo_zones_at(u32 index) { return index < zone_count ? &zones[index] : 0; }

u32 xo_zones_unclaimed(void) {
    u32 claimed = 0;
    for (u32 i = 0; i < zone_count; ++i) claimed += zones[i].bytes;
    return XO_MEMORY_BYTES - claimed;           /* Zones never overlap: the sum cannot exceed the memory. */
}

u32 xo_zones_inside(u32 base, u32 bytes, u32 kind) {
    if (!bytes || bytes > XO_MEMORY_BYTES || base > XO_MEMORY_BYTES - bytes) return 0;
    for (u32 i = 0; i < zone_count; ++i)
        if (zones[i].kind == kind && bytes <= zones[i].bytes && base >= zones[i].base
            && base - zones[i].base <= zones[i].bytes - bytes)
            return 1;
    return 0;
}

/* ---- the distributor ----
 * One byte a block says who holds it (0: nobody); the length of a piece is
 * kept at its first block. */
static u8 owner_of[XO_HEAP_BLOCKS];
static unsigned short length_at[XO_HEAP_BLOCKS];
static u32 heap_open, taken_blocks, peak_blocks, piece_count;

_Static_assert(XO_HEAP_BLOCKS <= 0xffffu, "a piece's length is kept on 16 bits");
_Static_assert(!(XO_HEAP_BASE % XO_BLOCK_BYTES) && !(XO_HEAP_END % XO_BLOCK_BYTES), "whole blocks");

void xo_heap_reset(void) {
    for (u32 i = 0; i < XO_HEAP_BLOCKS; ++i) {
        owner_of[i] = 0;
        length_at[i] = 0;
    }
    heap_open = taken_blocks = peak_blocks = piece_count = 0;
}

void xo_heap_open(u32 open) { heap_open = open ? 1u : 0u; }
u32 xo_heap_is_open(void) { return heap_open; }

void *xo_heap_take_above(u32 bytes, u32 owner, u32 lowest) {
    if (!heap_open || !bytes || !owner || owner > 0xffu) return 0;
    if (lowest < XO_HEAP_BASE) lowest = XO_HEAP_BASE;
    if (lowest >= XO_HEAP_END || bytes > XO_HEAP_END - lowest) return 0;
    u32 wanted = (bytes + XO_BLOCK_BYTES - 1u) / XO_BLOCK_BYTES, run = 0;
    for (u32 i = (lowest - XO_HEAP_BASE + XO_BLOCK_BYTES - 1u) / XO_BLOCK_BYTES; i < XO_HEAP_BLOCKS;) {
        if (owner_of[i]) {
            i += length_at[i] ? length_at[i] : 1u;      /* Over the whole piece at once. */
            run = 0;
            continue;
        }
        ++run;
        ++i;
        if (run < wanted) continue;
        u32 first = i - wanted;
        for (u32 k = first; k < i; ++k) owner_of[k] = (u8)owner;
        length_at[first] = (unsigned short)wanted;
        taken_blocks += wanted;
        if (taken_blocks > peak_blocks) peak_blocks = taken_blocks;
        piece_count++;
        return (void *)(__UINTPTR_TYPE__)(XO_HEAP_BASE + first * XO_BLOCK_BYTES);
    }
    return 0;
}

void *xo_heap_take(u32 bytes, u32 owner) { return xo_heap_take_above(bytes, owner, XO_HEAP_BASE); }

/* The block a piece starts at, or XO_HEAP_BLOCKS when nothing taken starts there. */
static u32 piece_at(const void *base) {
    __UINTPTR_TYPE__ address = (__UINTPTR_TYPE__)base;
    if (address < XO_HEAP_BASE || address >= XO_HEAP_END || (address % XO_BLOCK_BYTES)) return XO_HEAP_BLOCKS;
    u32 index = (u32)(address - XO_HEAP_BASE) / XO_BLOCK_BYTES;
    return length_at[index] ? index : XO_HEAP_BLOCKS;
}

static void release(u32 first) {
    u32 length = length_at[first];
    for (u32 k = first; k < first + length; ++k) owner_of[k] = 0;
    length_at[first] = 0;
    taken_blocks -= length;
    piece_count--;
}

u32 xo_heap_give(const void *base) {
    u32 first = piece_at(base);
    if (first == XO_HEAP_BLOCKS) return 1;
    release(first);
    return 0;
}

u32 xo_heap_give_all(u32 owner) {
    u32 given = 0;
    for (u32 i = 0; i < XO_HEAP_BLOCKS;) {
        u32 length = length_at[i];
        if (!length) {
            ++i;
            continue;
        }
        if (owner_of[i] == owner) {
            release(i);
            given++;
        }
        i += length;
    }
    return given;
}

u32 xo_heap_size(const void *base) {
    u32 first = piece_at(base);
    return first == XO_HEAP_BLOCKS ? 0 : (u32)length_at[first] * XO_BLOCK_BYTES;
}

u32 xo_heap_owner(const void *base) {
    u32 first = piece_at(base);
    return first == XO_HEAP_BLOCKS ? 0 : owner_of[first];
}

u32 xo_heap_span_taken(u32 base, u32 bytes) {
    if (!bytes) return 0;
    u32 end = bytes > 0xffffffffu - base ? 0xffffffffu : base + bytes;
    if (end <= XO_HEAP_BASE || base >= XO_HEAP_END) return 0;
    u32 from = base > XO_HEAP_BASE ? (base - XO_HEAP_BASE) / XO_BLOCK_BYTES : 0;
    u32 to = end >= XO_HEAP_END ? XO_HEAP_BLOCKS : (end - XO_HEAP_BASE + XO_BLOCK_BYTES - 1u) / XO_BLOCK_BYTES;
    for (u32 i = from; i < to; ++i)
        if (owner_of[i]) return 1;
    return 0;
}

void xo_heap_state(struct xo_heap_state *out) {
    if (!out) return;
    u32 largest = 0, run = 0;
    for (u32 i = 0; i < XO_HEAP_BLOCKS; ++i) {
        run = owner_of[i] ? 0 : run + 1u;
        if (run > largest) largest = run;
    }
    out->total = XO_HEAP_END - XO_HEAP_BASE;
    out->taken = taken_blocks * XO_BLOCK_BYTES;
    out->largest = largest * XO_BLOCK_BYTES;
    out->peak = peak_blocks * XO_BLOCK_BYTES;
    out->pieces = piece_count;
}
