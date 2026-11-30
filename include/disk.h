#ifndef XENONOS_DISK_H
#define XENONOS_DISK_H
#include "fat.h"

#define XO_DISK_NO_KEY 100u
/* Problems of the disc drive (kernel/dvd.c); disc format problems are
 * 300 + an XO_FAT_* code. */
#define XO_DISK_NO_DRIVE 101u
#define XO_DISK_NO_DISC 102u
#define XO_DISK_DRIVE_ERROR 103u

/* The FAT32 volume of the attached USB key, mounted on first use and again
 * whenever the key changes. Returns 0 when there is none; *problem then
 * holds XO_DISK_NO_KEY or an XO_FAT_* code. */
struct xo_fat *xo_disk_volume(u32 *problem);
/* What the file browser and the programs it starts read from: the USB key
 * (0, the default) or the disc in the drive (1). Choosing the disc reads
 * it afresh the next time it is needed. Everything else in the kernel
 * (saved networks, saves) keeps using the key through xo_disk_volume. */
void xo_disk_select(u32 disc);
u32 xo_disk_on_disc(void);
struct xo_fat *xo_disk_current(u32 *problem);
/* 1 once after each attempt to read a disc, for the log. */
u32 xo_disk_disc_tried(void);
/* 0 when the last attempt mounted the disc, else its problem code. */
u32 xo_disk_disc_problem(void);

/* Writes one sector of the USB key's volume, for kernel/save.c only. Refused
 * (non-zero) unless the sector lies in the volume's data area: the boot
 * sector, the partition table and the FAT can never be reached. */
u32 xo_disk_write(u32 lba, const u8 *data);

#endif
