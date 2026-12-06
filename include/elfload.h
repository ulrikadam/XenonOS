#ifndef XENONOS_ELFLOAD_H
#define XENONOS_ELFLOAD_H
#include "xenonos.h"

/* M118: XenonOS's own small loader (loader/, docs/DEMARRAGE-SANS-XELL.md)
 * checks the kernel's file against the kernel's contract (docs/BOOT.md)
 * and puts its segments where XeLL would. Pure: the file is read and the
 * memory reached through the caller's hooks (the PC tests give their own). */
enum {
    XO_ELF_OK,
    XO_ELF_SHORT,       /* Not enough of the file to judge it. */
    XO_ELF_SIZE,        /* The file too large, or a segment beyond its end. */
    XO_ELF_NOT_ELF,
    XO_ELF_KIND,        /* Not a 32-bit big-endian PowerPC executable. */
    XO_ELF_ENTRY,       /* Not entered at 0x00100000, or not in executable bytes. */
    XO_ELF_HEADERS,     /* Program headers absent, odd or too many. */
    XO_ELF_PLACE,       /* A segment outside the kernel's window, overlapping, or not where it is read. */
    XO_ELF_READ,        /* The file could not be read whole. */
    XO_ELF_MARK,        /* No "_arg" mark at the entry + 4: not XenonOS. */
};

#define XO_ELF_SEGMENTS_MOST 4u

struct xo_elf_segment {
    u32 address, offset, file, memory;
};

struct xo_elf_plan {
    u32 count, entry;
    struct xo_elf_segment segment[XO_ELF_SEGMENTS_MOST];
};

/* Bytes actually read at `offset` (fewer: the file ended or failed). */
typedef u32 (*xo_elf_read)(void *context, u32 offset, u8 *out, u32 bytes);
/* Where `bytes` from physical `address` live; 0: refused. */
typedef u8 *(*xo_elf_place)(u32 address, u32 bytes);

/* Checks everything about the file from its first `head_bytes` bytes (the
 * ELF header and the program headers must be in them) and its size. */
u32 xo_elf_plan(const u8 *head, u32 head_bytes, u32 file_bytes, struct xo_elf_plan *plan);
/* Checks the mark first (from the file), then copies each segment and
 * zeroes what the file does not hold. */
u32 xo_elf_load(const struct xo_elf_plan *plan, xo_elf_read read, void *context, xo_elf_place place);

#endif
