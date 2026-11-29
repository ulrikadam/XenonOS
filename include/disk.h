#ifndef XENONOS_DISK_H
#define XENONOS_DISK_H
#include "fat.h"

#define XO_DISK_NO_KEY 100u

/* The FAT32 volume of the attached USB key, mounted on first use and again
 * whenever the key changes. Returns 0 when there is none; *problem then
 * holds XO_DISK_NO_KEY or an XO_FAT_* code. */
struct xo_fat *xo_disk_volume(u32 *problem);
/* Writes one sector of the mounted volume, for kernel/save.c only. Refused
 * (non-zero) unless the sector lies in the volume's data area: the boot
 * sector, the partition table and the FAT can never be reached. */
u32 xo_disk_write(u32 lba, const u8 *data);

#endif
