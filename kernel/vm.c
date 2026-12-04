#include "vm.h"

/* Address translation, the part that is plain arithmetic (docs/PROTECTION.md).
 * The processor side is arch/powerpc/vm_entry.S. */

/* The first 512 MiB of addresses are the 512 MiB of memory, as without
 * translation, with libxenon's flags for ordinary memory. The devices are
 * where libxenon's own table has them, with its values and its flags
 * ("guarded"): the processor's own registers in segment 2, the settings
 * of the bus in segment 0xD, the devices of the bus in segment 0xE.
 * Nothing else: libxenon also maps the flash memory, which the kernel
 * never touches, and maps memory a second time higher up. */
const u32 xo_vm_table[XO_VM_SEGMENTS] = {
    [0x0] = (0x00000000u >> 10) | XO_VM_CACHED,
    [0x1] = (0x10000000u >> 10) | XO_VM_CACHED,
    [0x2] = 0x80000000u | XO_VM_GUARDED,                /* libxenon: (0x20000000000ULL >> 10) | VM_WIMG_GUARDED */
    [0xd] = (0xd0000000u >> 10) | XO_VM_GUARDED,
    [0xe] = (0xe0000000u >> 10) | XO_VM_GUARDED,
};

/* The table of each thread. Empty until set: nothing is reached. */
__attribute__((aligned(64))) u32 xo_vm_tables[XO_VM_THREADS][XO_VM_SEGMENTS];

void xo_vm_kernel_table(u32 thread) {
    if (thread >= XO_VM_THREADS) return;
    for (u32 i = 0; i < XO_VM_SEGMENTS; ++i) xo_vm_tables[thread][i] = xo_vm_table[i];
}

/* A program without rights: libxenon's user pages, in the first of the
 * segments where libxenon has them, and not one word more. No memory of
 * the kernel, no device. */
void xo_vm_user_table(u32 thread, u32 program) {
    if (thread >= XO_VM_THREADS) return;
    u32 there = program < XO_PROGRAMS;
    for (u32 i = 0; i < XO_VM_SEGMENTS; ++i) xo_vm_tables[thread][i] = 0;
    xo_vm_program[thread] = there ? program : 0;
    for (u32 i = XO_VM_USER_BASE >> 28; there && i < XO_VM_USER_END >> 28; ++i) xo_vm_tables[thread][i] = 0xffffffffu;
}

/* Which program each thread works for: the reload code (vm_libxenon.inc)
 * keeps the lowest bit of it and counts 16 KiB of table for each. */
volatile u32 xo_vm_program[XO_VM_THREADS];
u32 xo_vm_user_pages[XO_PROGRAMS][XO_VM_USER_PAGES];
_Static_assert(XO_PROGRAMS == 2u && sizeof(xo_vm_user_pages[0]) == 1u << 14, "as the reload code counts them");

static u32 user_range(u32 address, u32 bytes) {
    return !(address & (XO_VM_USER_PAGE - 1u)) && !(bytes & (XO_VM_USER_PAGE - 1u)) && bytes
        && address >= XO_VM_USER_BASE && address < XO_VM_USER_END && bytes <= XO_VM_USER_END - address;
}

/* 1 when another program has a page of [memory, memory + bytes). */
static u32 of_another(u32 program, u32 memory, u32 bytes) {
    for (u32 other = 0; other < XO_PROGRAMS; ++other) {
        if (other == program) continue;
        for (u32 page = 0; page < XO_VM_USER_PAGES; ++page) {
            u32 entry = xo_vm_user_pages[other][page];
            if (entry && (entry & 0xffff0000u) - memory < bytes) return 1;
        }
    }
    return 0;
}

u32 xo_vm_user_map(u32 program, u32 address, u32 memory, u32 bytes, u32 flags) {
    if (program >= XO_PROGRAMS) return 1;
    if (!user_range(address, bytes) || (memory & (XO_VM_USER_PAGE - 1u))) return 1;
    if (memory >= 0x20000000u || bytes > 0x20000000u - memory) return 1;        /* Memory only: never a device. */
    if (flags != XO_VM_CACHED && flags != (XO_VM_CACHED | XO_VM_READ_ONLY)) return 1;
    if (of_another(program, memory, bytes)) return 1;
    for (u32 page = (address - XO_VM_USER_BASE) / XO_VM_USER_PAGE; bytes; ++page) {
        xo_vm_user_pages[program][page] = memory | flags;
        memory += XO_VM_USER_PAGE;
        bytes -= XO_VM_USER_PAGE;
    }
    return 0;
}

u32 xo_vm_user_unmap(u32 program, u32 address, u32 bytes) {
    if (program >= XO_PROGRAMS || !user_range(address, bytes)) return 1;
    for (u32 page = (address - XO_VM_USER_BASE) / XO_VM_USER_PAGE; bytes; ++page, bytes -= XO_VM_USER_PAGE)
        xo_vm_user_pages[program][page] = 0;
    return 0;
}

void xo_vm_user_clear(u32 program) {
    if (program >= XO_PROGRAMS) return;
    for (u32 page = 0; page < XO_VM_USER_PAGES; ++page) xo_vm_user_pages[program][page] = 0;
}

/* libxenon's lines for a user page, one by one:
 *   the page's word               e = pages[(address >> 16) - 0x3000], 0 is a fault
 *   read only, and a store        (e & 3) == 3 and the store bit of DSISR: a fault
 *   PpeTlbIndex                   the hint, its bits 37 to 47 replaced by bits 12 to 22 of the address
 *   PpeTlbRpn                     e with its bits 14 and 15 cleared
 *   PpeTlbVpn                     the address moved down by 16, with 5
 */
u32 xo_vm_user_entry(u32 program, u32 address, u32 store, const u32 *hint, struct xo_vm_load *out) {
    if (program >= XO_PROGRAMS || address < XO_VM_USER_BASE || address >= XO_VM_USER_END) return 0;
    u32 entry = xo_vm_user_pages[program][(address - XO_VM_USER_BASE) / XO_VM_USER_PAGE];
    if (!entry) return 0;
    if ((entry & 3u) == 3u && store) return 0;
    out->index[0] = (hint[0] & ~(0x7ffu << 5)) | (((address >> 12) & 0x7ffu) << 5);
    out->index[1] = hint[1];
    out->rpn[0] = 0;
    out->rpn[1] = (entry & 0xffff0000u) | (entry & 0x3fffu);
    out->vpn[0] = 0;
    out->vpn[1] = (address >> 16) | 5u;
    return 1;
}

/* Scratch of the reload code, sixteen words for each thread: four
 * registers and the condition register (eight bytes each), the vector,
 * then four counts (arch/powerpc/vm_entry.S). Aligned for the 64-bit
 * stores. */
__attribute__((aligned(64))) u32 xo_vm_save[XO_VM_THREADS][16];
/* A program without rights on a thread: what arch/powerpc/vm_entry.S keeps
 * of both sides, 128 bytes for each thread. */
__attribute__((aligned(128))) u32 xo_user_frames[XO_VM_THREADS][32];

/* What xo_vm_enter found in the processor, for xo_vm_leave: four
 * doublewords for each thread. */
__attribute__((aligned(32))) u32 xo_vm_kept[XO_VM_THREADS][8];

/* libxenon's lines, one by one (the registers are 64 bits wide there; here
 * each is two words):
 *   the segment's word            e = table[address >> 28], 0 is a fault
 *   where the segment is          base = (e << 10) with its low 23 bits cleared
 *   its flags                     flags = e & 0x3fff
 *   the memory's address          phys = base | (address & 0x0fffffff)
 *   PpeTlbIndex                   the hint, its bits 37 to 47 cleared
 *   PpeTlbRpn                     phys rounded down to 64 KiB, with the flags
 *   PpeTlbVpn                     bits 23 to 31 of the address, moved down by 16, with 5
 *                                 ("valid, large")
 */
u32 xo_vm_entry(const u32 *table, u32 address, const u32 *hint, struct xo_vm_load *out) {
    u32 entry = table[address >> 28];
    if (!entry || entry == 0xffffffffu) return 0;       /* libxenon's -1: its "user pages", which the kernel has not. */
    u32 base_high = entry >> 22, base_low = (entry << 10) & 0xff800000u;
    u32 phys_low = base_low | (address & 0x0fffffffu);
    out->index[0] = hint[0] & ~(0x7ffu << 5);
    out->index[1] = hint[1];
    out->rpn[0] = base_high;
    out->rpn[1] = (phys_low & 0xffff0000u) | (entry & 0x3fffu);
    out->vpn[0] = 0;
    out->vpn[1] = ((address >> 16) & 0xff80u) | 5u;
    return 1;
}

u32 xo_vm_walk(void *argument) {
    const struct xo_vm_walk *walk = (const struct xo_vm_walk *)argument;
    u32 sum = 0x811c9dc5u;
    for (u32 i = 0; i < walk->places && i < XO_VM_PLACES; ++i)
        for (u32 j = 0; j < 4u; ++j) sum = (sum ^ walk->read[i][j]) * 0x01000193u;
    if (walk->scratch && walk->stride_words) {
        for (u32 at = 0; at < walk->scratch_words; at += walk->stride_words) walk->scratch[at] = sum + at;
        for (u32 at = 0; at < walk->scratch_words; at += walk->stride_words)
            sum = (sum ^ walk->scratch[at]) * 0x01000193u;
    }
    return sum;
}
