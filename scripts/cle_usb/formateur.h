/* FAT32 formatter of the USB key tool: one MBR partition (type 0x0C) from 1 MiB, labelled XENONOS. */
#ifndef XENONOS_FORMATEUR_H
#define XENONOS_FORMATEUR_H

#include <stdint.h>
#include <windows.h>

enum {
    FMT_OK = 0,
    FMT_TOO_SMALL = 10,     /* fewer than 65525 clusters even with 512-byte clusters */
    FMT_TOO_BIG,            /* more than 2 TiB */
    FMT_NEED_ADMIN,         /* the volume cannot be opened for writing */
    FMT_NOT_USB,            /* the disk is not on USB, or not removable */
    FMT_SYSTEM,             /* the disk holds Windows */
    FMT_PARTS,              /* more than one partition or volume on the disk */
    FMT_SECTOR,             /* sectors are not 512 bytes */
    FMT_BUSY,               /* the volume cannot be locked (a program uses it) */
    FMT_IO,                 /* a write failed */
    FMT_ARGS                /* wrong arguments */
};

typedef struct {
    uint64_t disk_sectors;      /* the whole disk */
    uint32_t part_start;        /* first sector of the partition (2048) */
    uint32_t part_sectors;      /* its length, a whole number of MiB */
    uint32_t per_cluster;       /* sectors per cluster */
    uint32_t reserved;          /* reserved sectors, so that the data starts on a MiB */
    uint32_t fat_sectors;       /* sectors of one FAT (there are two) */
    uint32_t clusters;          /* data clusters */
} fat32_layout_t;

int fat32_layout(uint64_t disk_sectors, fat32_layout_t *layout);
int fat32_write(HANDLE disk, const fat32_layout_t *layout, uint32_t volume_id, DWORD *error);
int fat32_image(const wchar_t *path, uint64_t mib, fat32_layout_t *layout, DWORD *error);
int fat32_drive(wchar_t letter, fat32_layout_t *layout, uint32_t *disk_number, DWORD *error);
int fat32_disk_of(wchar_t letter, uint32_t *disk_number);

#endif
