#ifndef XENONOS_FAT_H
#define XENONOS_FAT_H
#include "xenonos.h"

/* FAT32 reader. This module only reads: it has no write path. */
#define XO_SECTOR_BYTES 512u
#define XO_FAT_NAME_BYTES 64u

/* Reads one 512-byte sector; returns 0 on success. */
typedef u32 (*xo_sector_read)(u32 lba, u8 *out);
/* Reads `count` sectors in a row, 1 to XO_FAT_RUN; returns 0 on success. */
typedef u32 (*xo_sector_run)(u32 lba, u32 count, u8 *out);
#define XO_FAT_RUN 16u

enum {
    XO_FAT_OK, XO_FAT_READ_ERROR, XO_FAT_NO_PARTITION, XO_FAT_NOT_FAT32,
    XO_FAT_BAD_GEOMETRY, XO_FAT_BAD_CHAIN
};

struct xo_fat;
struct xo_fat_entry;
/* A volume that is not FAT32 (a disc, kernel/iso.c) supplies these two, and
 * xo_fat_list / xo_fat_read hand the work over to them. */
typedef u32 (*xo_volume_list)(struct xo_fat *, u32 directory, u32 skip, struct xo_fat_entry *out,
                              u32 max, u32 *count, u32 *more);
typedef u32 (*xo_volume_file)(struct xo_fat *, u32 first, u32 size, u32 offset, u8 *out, u32 bytes,
                              u32 *done);

struct xo_fat {
    xo_sector_read read;
    xo_volume_list list;                /* 0 on a FAT32 volume. */
    xo_volume_file file;
    u32 mounted;
    u32 fat_lba, data_lba, sectors_per_cluster, cluster_count, root_cluster;
    u32 fat_cached, data_cached;        /* LBA held in each buffer; 0 = none. */
    u8 fat_sector[XO_SECTOR_BYTES];
    u8 data_sector[XO_SECTOR_BYTES];
    xo_sector_run read_run;             /* 0: one sector at a time. */
    /* Where the last read stopped in a file's chain of clusters, so that
     * reading on does not walk the chain from its start again. */
    u32 walk_first, walk_index, walk_cluster;
#ifndef XO_IN_LOADER                    /* The small loader stays as it is. */
    /* V1.27.1 (the user's "elle s'affiche mais pas rapide"): where the last listing stopped, at the entry it
     * did not give, so that listing on reads the folder from there, not from its start again (a folder of
     * 376 pictures listed 16 at a time read its first sectors 24 times). */
    u32 list_valid, list_first, list_cluster, list_index, list_offset, list_seen, list_guard;
    u32 list_long_sum, list_long_next;
    char list_long[XO_FAT_NAME_BYTES];
#endif
};

struct xo_fat_entry {
    char name[XO_FAT_NAME_BYTES];       /* Long name when present, else 8.3. */
    u32 directory;                      /* 1 for a folder. */
    u32 size;                           /* Bytes; 0 for a folder. */
    u32 cluster;                        /* First cluster; 0 for an empty file. */
    u32 attributes;                     /* FAT attribute byte (0x01 = read-only). */
};

/* Finds a FAT32 volume: directly at sector 0, or in the first FAT32
 * partition of an MBR. Returns an XO_FAT_* code. */
u32 xo_fat_mount(struct xo_fat *, xo_sector_read read);
/* After a mount: lets whole sectors of a file be read several at a time,
 * straight into the caller's memory. */
void xo_fat_fast(struct xo_fat *, xo_sector_run run);
/* Lists a folder, skipping the first `skip` entries; "." and "..", deleted
 * entries and the volume label are never returned. Writes at most `max`
 * entries, stores their number in *count and sets *more when others follow.
 * directory_cluster 0 means the root folder. */
u32 xo_fat_list(struct xo_fat *, u32 directory_cluster, u32 skip,
                struct xo_fat_entry *out, u32 max, u32 *count, u32 *more);
/* Reads up to `bytes` of a file from `offset`; *done receives the count,
 * which stops at `size`. */
u32 xo_fat_read(struct xo_fat *, u32 first_cluster, u32 size, u32 offset,
                u8 *out, u32 bytes, u32 *done);
/* Sector number of the first sector of a file, checked to lie inside the
 * data area of the volume. Returns 0 on success. */
u32 xo_fat_file_sector(struct xo_fat *, u32 first_cluster, u32 *lba);
/* M130: the cluster after `cluster` in its file's chain (*next 0 at the
 * end), checked; for rewriting a file in place (kernel/backup.c). */
u32 xo_fat_next_cluster(struct xo_fat *, u32 cluster, u32 *next);
/* Drops the cached data sector, after something else changed the key. */
void xo_fat_forget(struct xo_fat *);

#endif
