#ifndef XENONOS_APP_H
#define XENONOS_APP_H
#include "fat.h"
#include "xo_app.h"

enum {
    XO_APP_OK, XO_APP_BAD_ARGUMENT, XO_APP_NOT_PROGRAM, XO_APP_BAD_FORMAT,
    XO_APP_BAD_ADDRESS, XO_APP_BAD_HEADER, XO_APP_BAD_VERSION, XO_APP_READ_ERROR,
    XO_APP_NOT_ALONE        /* All rights, while another program is open: it only runs alone. */
};

/* Where a program's 4 MiB are in memory. The first one's are where they are
 * linked (XO_APP_BASE). The second one's are elsewhere, which only a
 * program without rights can do: translation shows it its memory at the
 * same addresses as the first one's. 0 for no such program. */
#define XO_APP_SECOND 0x01a00000u
u32 xo_app_base(u32 program);

/* Platform hooks. xo_app_memory returns where program memory at `address`
 * can be written: the address itself on the console, a buffer on the PC. */
u8 *xo_app_memory(u32 address, u32 bytes);
void xo_flush_code(u32 address, u32 bytes);

/* Checks a program file completely, then copies it into the program area.
 * Nothing is written anywhere unless every check passed, and never outside
 * the program's own area but its stack (XO_APP_STACK_BYTES, the last ones).
 * Returns an XO_APP_* code; on success *entry is the address of the
 * program's main function, as the program sees it. */
u32 xo_app_load(struct xo_fat *, const struct xo_fat_entry *file, u32 program, u32 *entry);
/* How many tasks the program loaded last there asks for: XO_TASKS_MOST at
 * most, 0 for one with all rights. */
u32 xo_app_tasks(u32 program);
/* Finds a file by name (ASCII, case ignored) in a folder. Returns 0 when found. */
u32 xo_app_find(struct xo_fat *, u32 directory_cluster, const char *name,
                struct xo_fat_entry *out);
/* 1 when the name ends with ".XOA", the extension of XenonOS programs. */
u32 xo_app_is_program(const char *name);

#endif
