#ifndef XENONOS_ISO_H
#define XENONOS_ISO_H
#include "fat.h"

/* Reader for data discs (ISO 9660, Joliet names when present). One disc at
 * a time. No write path: discs cannot be written from here. */
#define XO_ISO_SECTOR_BYTES 2048u

/* Reads one 2048-byte sector; returns 0 on success. */
typedef u32 (*xo_iso_read)(u32 sector, u8 *out);
/* Reads `count` sectors in a row, 1 to XO_ISO_RUN (M98); 0 on success. */
typedef u32 (*xo_iso_run)(u32 sector, u32 count, u8 *out);
#define XO_ISO_RUN 16u

/* Looks for an ISO 9660 volume and, on success (XO_FAT_OK), prepares
 * `volume` so that xo_fat_list and xo_fat_read work on the disc: folders
 * and files are then named by their first sector instead of a cluster.
 * Other codes: XO_FAT_READ_ERROR, XO_FAT_NO_PARTITION (not an ISO 9660
 * disc), XO_FAT_BAD_GEOMETRY (unsupported or damaged). */
u32 xo_iso_mount(struct xo_fat *volume, xo_iso_read read);
/* After a mount: whole sectors of a file read by runs (M98); 0 to stop. */
void xo_iso_fast(xo_iso_run run);
/* V1.82.0: the volume mounted last is a PlayStation's disc (its primary descriptor's system: "PLAYSTATION"). */
u32 xo_iso_playstation(void);
u32 xo_iso_sectors(void);               /* Size of the mounted disc. */
u32 xo_iso_wide(void);                  /* 1 when its names are Joliet. */

#endif
