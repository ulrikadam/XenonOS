/* XBOX.XOA (GPL-2.0): what mem.c, xbe.c and xiso.c share among themselves (and their own trials' doors), nobody else.
 *
 * x->mem.own[] as mem.c uses it, the NV2A's identity, and the two functions the loaders need from the memory beyond
 * xbox.h: the XBE's reservation marked as an image, and a copy into the guest's memory that says how far it went. */
#ifndef MEM_INTERNE_H
#define MEM_INTERNE_H

#include "xbox.h"

/* x->mem.own[] */
#define MEMI_OWN_HINT 0u            /* the physical page a user commit tries first (they go bottom up from there) */
#define MEMI_OWN_VBLANK 1u          /* x->video.vblank when PCRTC_INTR's bit 0 was last written 1 (cleared) */
#define MEMI_OWN_CELLS 2u           /* the devices' cells in use */
#define MEMI_OWN_EVICTED 3u         /* cells taken back from another register (the store's neighbourhood was full) */

/* What XBOX_NV2A_PMC_BOOT_0 reads until the guest writes it: the NV2A's identity. Not found in xboxdevwiki's NV2A
 * pages (18 December 2026): the value the design gave, unchecked. */
#define MEMI_NV2A_IDENTITY 0x02A000A1u

/* The protection codes of the page table's XBOX_PTE_PROTECT bits (mem.c's own): code 0 is PAGE_READWRITE (also what
 * the fixed windows' entries hold), the others below. */
#define MEMI_CODE_READWRITE 0u
#define MEMI_CODE_NOACCESS 1u

/* The reservation that starts at `base` (made by mem_virtual_alloc) becomes the XBE's image (XBOX_REGION_IMAGE: its
 * pages are then counted as the image's, NtQueryVirtualMemory says MEM_IMAGE). 1 when done. */
u32 memi_mark_image(struct xbox *x, u32 base);

/* As mem_put, but returns how many bytes were put: all of them, or those before the first page that refused. */
u32 memi_put_count(struct xbox *x, u32 va, const void *in, u32 bytes);

#endif
