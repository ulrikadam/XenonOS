#ifndef XENONOS_FATX_H
#define XENONOS_FATX_H
#include "fat.h"

/* Reader for the file system of the Xbox 360 hard disk (FATX, "XTAF").
 * One volume at a time. No write path. */

/* Where the data partition of a retail Xbox 360 hard disk starts: byte
 * 0x130EB0000, as listed on the Free60 wiki. It runs to the end of the
 * disk. The disk has no partition table: this number is the only clue,
 * and the four letters "XTAF" found there are the only confirmation. */
#define XO_FATX_DATA_SECTOR 0x00987580u

/* Looks for a FATX volume in `sectors` sectors starting at sector `first`
 * and, on success (XO_FAT_OK), prepares `volume` for xo_fat_list and
 * xo_fat_read. Other codes: XO_FAT_READ_ERROR, XO_FAT_NO_PARTITION (the
 * letters are not there), XO_FAT_BAD_GEOMETRY. */
u32 xo_fatx_mount(struct xo_fat *volume, xo_sector_read read, u32 first, u32 sectors);
u32 xo_fatx_clusters(void);
/* The four bytes found where the letters were expected, for the log. */
u32 xo_fatx_found(u32 index);

#endif
