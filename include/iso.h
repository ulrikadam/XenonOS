#ifndef XENONOS_ISO_H
#define XENONOS_ISO_H
#include "fat.h"

/* Reader for data discs (ISO 9660, Joliet names when present). One disc at
 * a time. No write path: discs cannot be written from here. */
#define XO_ISO_SECTOR_BYTES 2048u

/* Reads one 2048-byte sector; returns 0 on success. */
typedef u32 (*xo_iso_read)(u32 sector, u8 *out);

/* Looks for an ISO 9660 volume and, on success (XO_FAT_OK), prepares
 * `volume` so that xo_fat_list and xo_fat_read work on the disc: folders
 * and files are then named by their first sector instead of a cluster.
 * Other codes: XO_FAT_READ_ERROR, XO_FAT_NO_PARTITION (not an ISO 9660
 * disc), XO_FAT_BAD_GEOMETRY (unsupported or damaged). */
u32 xo_iso_mount(struct xo_fat *volume, xo_iso_read read);
u32 xo_iso_sectors(void);               /* Size of the mounted disc. */
u32 xo_iso_wide(void);                  /* 1 when its names are Joliet. */

#endif
