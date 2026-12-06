#include "elfload.h"

/* M118 (the user's decision, 4 December 2026, "Oui, écris M118"): the
 * kernel's file judged and put in place by XenonOS's own small loader, as
 * XeLL would put it (docs/BOOT.md, scripts/verify_elf.py): a 32-bit
 * big-endian PowerPC executable entered at 0x00100000, whose loaded
 * segments lie inside the kernel's window [0x00100000, 0x00400000), where
 * they are read, without overlapping, within the file; the entry in an
 * executable segment's bytes; the kernel's own mark "_arg" at entry + 4.
 * Every check is made before the first byte is written. */
#define PT_LOAD 1u
#define PF_X 1u
#define WINDOW_START 0x00100000u
#define WINDOW_END 0x00400000u
#define FILE_MOST (4u * 1024u * 1024u)
#define HEADERS_MOST 16u
#define MARK 0x5f617267u                /* "_arg", arch/powerpc/start.S. */

static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

u32 xo_elf_plan(const u8 *head, u32 head_bytes, u32 file_bytes, struct xo_elf_plan *plan) {
    if (!plan) return XO_ELF_SHORT;
    plan->count = plan->entry = 0;
    if (!head || head_bytes < 52u || head_bytes > file_bytes) return XO_ELF_SHORT;
    if (file_bytes > FILE_MOST) return XO_ELF_SIZE;
    if (head[0] != 0x7fu || head[1] != 'E' || head[2] != 'L' || head[3] != 'F') return XO_ELF_NOT_ELF;
    if (head[4] != 1u || head[5] != 2u || head[6] != 1u) return XO_ELF_KIND;   /* 32 bits, big-endian, version 1. */
    if (be16(head + 16) != 2u || be16(head + 18) != 20u) return XO_ELF_KIND;   /* An executable, PowerPC. */
    u32 entry = be32(head + 24), table = be32(head + 28), size = be16(head + 42), number = be16(head + 44);
    if (entry != WINDOW_START) return XO_ELF_ENTRY;
    if (size != 32u || !number || number > HEADERS_MOST) return XO_ELF_HEADERS;
    if (table > head_bytes || number * 32u > head_bytes - table) return XO_ELF_HEADERS;
    u32 count = 0, entered = 0;
    for (u32 i = 0; i < number; ++i) {
        const u8 *h = head + table + i * 32u;
        if (be32(h) != PT_LOAD) continue;
        u32 offset = be32(h + 4), address = be32(h + 8), physical = be32(h + 12);
        u32 file = be32(h + 16), memory = be32(h + 20), flags = be32(h + 24);
        if (count == XO_ELF_SEGMENTS_MOST) return XO_ELF_HEADERS;
        if (address != physical || file > memory) return XO_ELF_PLACE;
        if (address < WINDOW_START || address > WINDOW_END || memory > WINDOW_END - address) return XO_ELF_PLACE;
        if (offset > file_bytes || file > file_bytes - offset) return XO_ELF_SIZE;
        for (u32 j = 0; j < count; ++j) {
            const struct xo_elf_segment *s = &plan->segment[j];
            if (address < s->address + s->memory && s->address < address + memory) return XO_ELF_PLACE;
        }
        if ((flags & PF_X) && entry >= address && entry - address + 8u <= file) entered = 1;
        plan->segment[count].address = address;
        plan->segment[count].offset = offset;
        plan->segment[count].file = file;
        plan->segment[count].memory = memory;
        count++;
    }
    if (!count) return XO_ELF_HEADERS;
    if (!entered) return XO_ELF_ENTRY;
    plan->count = count;
    plan->entry = entry;
    return XO_ELF_OK;
}

u32 xo_elf_load(const struct xo_elf_plan *plan, xo_elf_read read, void *context, xo_elf_place place) {
    u8 first[8];
    if (!plan || !plan->count || !read || !place) return XO_ELF_SHORT;
    /* The mark, read from the file before anything is written. */
    u32 at = 0, found = 0;
    for (u32 i = 0; i < plan->count && !found; ++i) {
        const struct xo_elf_segment *s = &plan->segment[i];
        if (plan->entry >= s->address && plan->entry - s->address + 8u <= s->file) {
            at = s->offset + (plan->entry - s->address);
            found = 1;
        }
    }
    if (!found || read(context, at, first, 8u) != 8u) return XO_ELF_READ;
    if (be32(first + 4) != MARK) return XO_ELF_MARK;
    for (u32 i = 0; i < plan->count; ++i) {
        const struct xo_elf_segment *s = &plan->segment[i];
        u8 *to = place(s->address, s->memory);
        if (!to) return XO_ELF_PLACE;
        if (read(context, s->offset, to, s->file) != s->file) return XO_ELF_READ;
        for (u32 k = s->file; k < s->memory; ++k) to[k] = 0;
    }
    return XO_ELF_OK;
}
