#ifndef XENONOS_SAVE_H
#define XENONOS_SAVE_H
#include "fat.h"

/* Saved data for programs: the ONLY thing the kernel ever writes to the key.
 *
 * A save file is created beforehand on the PC: exactly 512 bytes, either all
 * zeros or already holding a XenonOS save. The kernel rewrites the contents
 * of that single sector in place. It never creates, deletes, renames or
 * resizes a file, and never writes a directory entry, the FAT, the boot
 * sector or the partition table. See docs/SAUVEGARDE.md.
 */
#define XO_SAVE_FILE_BYTES 512u
#define XO_SAVE_MAX 496u                /* Payload: 512 minus a 16-byte header. */

enum {
    XO_SAVE_OK, XO_SAVE_BAD_ARGUMENT, XO_SAVE_ABSENT, XO_SAVE_WRONG_SIZE, XO_SAVE_READ_ONLY,
    XO_SAVE_FOREIGN,        /* 512 bytes, but neither empty nor a XenonOS save. */
    XO_SAVE_EMPTY,          /* Valid file, nothing saved in it yet. */
    XO_SAVE_TOO_LONG, XO_SAVE_IO_ERROR, XO_SAVE_VERIFY_FAILED
};

/* Writes one 512-byte sector; returns 0 on success. */
typedef u32 (*xo_sector_write)(u32 lba, const u8 *data);

/* "COMETE.XOA" -> "COMETE.SAV". Returns 0 on success (out holds 64 bytes). */
u32 xo_save_name(const char *program, char *out);
/* Copies the saved payload (at most `capacity` bytes) and stores its full
 * length in *length. */
u32 xo_save_read(struct xo_fat *, u32 directory_cluster, const char *name,
                 u8 *out, u32 capacity, u32 *length);
/* Replaces the saved payload, then reads the sector back and compares. */
u32 xo_save_write(struct xo_fat *, u32 directory_cluster, const char *name,
                  const u8 *data, u32 length, xo_sector_write write);

#endif
