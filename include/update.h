#ifndef XENONOS_UPDATE_H
#define XENONOS_UPDATE_H
#include "xenonos.h"

/* V1.87.0 (the user's "pouvoir mettre à jour XenonOS via internet", 23 December 2026; docs/MISE-A-JOUR.md):
 * the update package (scripts/maj.py writes it), given by a program in parts, checked and installed by the
 * kernel (kernel/update.c). The program only fetches it; the kernel takes it only when its list is signed by the
 * project's key and every file matches the list; it writes only NOYAU.ELF (the old one kept as
 * NOYAU-ANCIEN.ELF) and files under XENONOS, never a save, never xenon.elf nor the start-up chain. */
#define XO_UPDATE_MOST (64u << 20)              /* A package's bytes at most. */
#define XO_UPDATE_PART_MOST 65536u              /* A part's. */
#define XO_UPDATE_FILES_MOST 4096u
enum {
    XO_UPDATE_OK, XO_UPDATE_BAD, XO_UPDATE_SIGNATURE, XO_UPDATE_NOT_NEWER, XO_UPDATE_INCOMPLETE,
    XO_UPDATE_DAMAGED, XO_UPDATE_WRITE, XO_UPDATE_MEMORY
};
/* xo_update_check's answers. */
enum { XO_UPDATE_NONE, XO_UPDATE_NEWER, XO_UPDATE_SAME, XO_UPDATE_OLDER };

/* A package of `bytes` to come (the memory taken; 0 when too large or none is left). */
u32 xo_update_begin(u32 bytes);
/* Its bytes from `offset` (the next ones, in order), XO_UPDATE_PART_MOST at most: 1 when taken. */
u32 xo_update_part(u32 offset, const u8 *data, u32 bytes);
/* Once its list and signature are there: XO_UPDATE_NONE when they are not, or not signed by the project's key;
 * else whether its version is newer than this kernel's, its version in `version` (`capacity` bytes, ended by 0)
 * and the whole package's bytes in *total. */
u32 xo_update_check(char *version, u32 capacity, u32 *total);
/* The whole package checked again, every file against the list, then written: an XO_UPDATE_* code; the files
 * written in *files. */
u32 xo_update_install(u32 stamp, u32 *files);
/* The memory given back. */
void xo_update_forget(void);

#endif
