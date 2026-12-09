#include "fatx.h"

/* Reader for FATX ("XTAF"), the file system of the Xbox 360 hard disk, as
 * described on the Free60 wiki and in aerosoul94's notes (docs/DISQUE-DUR.md
 * gives the references). All numbers on the disk are stored high byte
 * first. Read only: there is no write path, here or in kernel/hdd.c.
 *
 * Everything read is untrusted and checked against the size of the
 * partition before use. A chain of clusters is followed for at most as
 * many steps as the partition has clusters, so a loop on the disk cannot
 * hang the kernel.
 *
 * The volume is offered through xo_fat_list and xo_fat_read, like a disc.
 */
#define SECTOR 512u
#define HEADER_SECTORS 8u                   /* 0x1000 bytes before the cluster table. */
#define ENTRY 64u
#define ENTRIES_LIMIT 4096u                 /* The most a folder may hold. */

static struct {
    xo_sector_read read;
    u32 first, sectors;                     /* The partition, in sectors of the disk. */
    u32 per_cluster, root, wide;            /* wide: table entries of 4 bytes, else 2. */
    u32 data, clusters;                     /* First sector of cluster 1; number of clusters. */
    u32 table_cached, data_cached;          /* Partition sector held in each buffer; 0 = none. */
    u8 table[SECTOR], block[SECTOR];
    u8 found[4];                            /* What stood where the letters were expected. */
    /* V1.23.5 (the review of 7 December 2026; seen on the console: a film on the hard disk took 6 to 11 ms
     * a picture to read, 27 000 commands a minute): whole sectors of a file by runs, straight where they
     * go (xo_fatx_runs), and the place the last read of a file stopped at kept (its first cluster, how
     * many clusters in, which cluster that is), so that the next read does not walk its chain again from
     * the start. Forgotten at each mount and whenever the disk is written (xo_fatx_forget). */
    xo_fatx_read_many many;
    u32 kept_first, kept_index, kept_cluster;
} x;

static u32 be32(const u8 *p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

/* One sector of the partition, by its number inside the partition. */
static const u8 *sector(u32 number, u8 *buffer, u32 *cached) {
    if (number >= x.sectors) return 0;
    if (*cached != number || !number) {
        *cached = 0;
        if (x.read(x.first + number, buffer)) return 0;
        *cached = number;
    }
    return buffer;
}

static u32 valid(u32 cluster) { return cluster >= 1u && cluster <= x.clusters; }

/* The cluster after `cluster` in its chain: 0 at the end of the chain,
 * 0xffffffff when the table cannot be read or makes no sense. */
static u32 next(u32 cluster) {
    u32 size = x.wide ? 4u : 2u, at = cluster * size;
    const u8 *data = sector(HEADER_SECTORS + at / SECTOR, x.table, &x.table_cached);
    if (!data) return 0xffffffffu;
    u32 value = x.wide ? be32(data + at % SECTOR)
                       : ((u32)data[at % SECTOR] << 8) | data[at % SECTOR + 1u];
    if (value >= (x.wide ? 0xfffffff0u : 0xfff0u)) return 0;      /* Last of the chain. */
    return valid(value) ? value : 0xffffffffu;
}

static u32 list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max,
                u32 *count, u32 *more) {
    (void)fs;
    u32 cluster = directory ? directory : x.root, seen = 0, examined = 0;
    if (!valid(cluster)) return XO_FAT_BAD_CHAIN;
    for (u32 steps = 0; cluster; ++steps) {
        if (steps > x.clusters) return XO_FAT_BAD_CHAIN;            /* A loop. */
        for (u32 s = 0; s < x.per_cluster; ++s) {
            const u8 *data = sector(x.data + (cluster - 1u) * x.per_cluster + s, x.block, &x.data_cached);
            if (!data) return XO_FAT_READ_ERROR;
            for (u32 at = 0; at < SECTOR; at += ENTRY) {
                const u8 *p = data + at;
                u32 length = p[0];
                if (length == 0xffu || length == 0u) return XO_FAT_OK;      /* End of the folder. */
                if (++examined > ENTRIES_LIMIT) return XO_FAT_BAD_CHAIN;
                if (length == 0xe5u) continue;                              /* Deleted. */
                if (length > 42u) return XO_FAT_BAD_CHAIN;
                u32 folder = (p[1] & 0x10u) != 0, place = be32(p + 0x2c), size = be32(p + 0x30);
                if (place && !valid(place)) return XO_FAT_BAD_CHAIN;
                if (seen++ < skip) continue;
                if (*count >= max) {
                    *more = 1;
                    return XO_FAT_OK;
                }
                struct xo_fat_entry *entry = &out[(*count)++];
                for (u32 i = 0; i < length; ++i)
                    entry->name[i] = (p[2u + i] >= 0x20u && p[2u + i] <= 0x7eu) ? (char)p[2u + i] : '?';
                entry->name[length] = 0;
                entry->directory = folder;
                entry->size = folder ? 0 : size;
                entry->cluster = place;
                entry->attributes = p[1] | 0x01u;       /* Read-only, as everything here. */
            }
        }
        cluster = next(cluster);
        if (cluster == 0xffffffffu) return XO_FAT_BAD_CHAIN;
    }
    return XO_FAT_OK;
}

static u32 file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    (void)fs;
    if (offset >= size) return XO_FAT_OK;
    if (bytes > size - offset) bytes = size - offset;
    if (!valid(first)) return XO_FAT_BAD_CHAIN;
    u32 cluster = first, cluster_bytes = x.per_cluster * SECTOR, position = offset, index = 0;
    /* V1.23.5: from where the last read of this file stopped, when that is not past what is asked. */
    if (x.kept_first == first && valid(x.kept_cluster) && x.kept_index <= offset / cluster_bytes) {
        cluster = x.kept_cluster;
        index = x.kept_index;
        position = offset - index * cluster_bytes;
    }
    for (u32 steps = 0; position >= cluster_bytes; ++steps) {       /* To the cluster of `offset`. */
        cluster = next(cluster);
        if (!cluster || cluster == 0xffffffffu || steps > x.clusters) return XO_FAT_BAD_CHAIN;
        position -= cluster_bytes;
        ++index;
    }
    for (u32 steps = 0; *done < bytes; ++steps) {
        if (steps > x.clusters) return XO_FAT_BAD_CHAIN;
        x.kept_first = first;                   /* Where this read is: the next one starts from here. */
        x.kept_index = index;
        x.kept_cluster = cluster;
        while (position < cluster_bytes && *done < bytes) {
            /* V1.23.5: whole sectors, as many as the cluster and the request hold (32 at most, the
             * driver's run), by one command, straight into the caller's memory. */
            u32 whole = (bytes - *done) / SECTOR, left = (cluster_bytes - position) / SECTOR;
            if (x.many && !(position % SECTOR) && whole) {
                u32 run = whole < left ? whole : left, number = x.data + (cluster - 1u) * x.per_cluster + position / SECTOR;
                if (run > 32u) run = 32u;
                if (number >= x.sectors || run > x.sectors - number) return XO_FAT_READ_ERROR;
                if (x.many(x.first + number, run, out + *done)) return XO_FAT_READ_ERROR;
                *done += run * SECTOR;
                position += run * SECTOR;
                continue;
            }
            const u8 *data = sector(x.data + (cluster - 1u) * x.per_cluster + position / SECTOR,
                                    x.block, &x.data_cached);
            if (!data) return XO_FAT_READ_ERROR;
            u32 at = position % SECTOR, take = SECTOR - at;
            if (take > bytes - *done) take = bytes - *done;
            for (u32 i = 0; i < take; ++i) out[*done + i] = data[at + i];
            *done += take;
            position += take;
        }
        if (*done >= bytes) break;
        cluster = next(cluster);
        if (!cluster || cluster == 0xffffffffu) return XO_FAT_BAD_CHAIN;    /* Shorter than its size. */
        position = 0;
        ++index;
    }
    return XO_FAT_OK;
}

u32 xo_fatx_mount(struct xo_fat *volume, xo_sector_read read, u32 first, u32 sectors) {
    if (!volume) return XO_FAT_READ_ERROR;
    for (u32 i = 0; i < sizeof(*volume); ++i) ((u8 *)volume)[i] = 0;
    for (u32 i = 0; i < 4u; ++i) x.found[i] = 0;
    if (!read || sectors < 64u) return XO_FAT_READ_ERROR;
    x.read = read;
    x.first = first;
    x.sectors = sectors;
    x.table_cached = x.data_cached = 0;
    x.many = 0;                             /* V1.23.5: said again after each mount (xo_fatx_runs). */
    x.kept_first = x.kept_index = x.kept_cluster = 0;
    u8 header[SECTOR];
    if (read(first, header)) return XO_FAT_READ_ERROR;
    for (u32 i = 0; i < 4u; ++i) x.found[i] = header[i];
    if (header[0] != 'X' || header[1] != 'T' || header[2] != 'A' || header[3] != 'F') return XO_FAT_NO_PARTITION;
    u32 per_cluster = be32(header + 8), root = be32(header + 12);
    /* A cluster is 4 to 64 KiB: 8 to 128 sectors, a power of two. */
    if (per_cluster < 8u || per_cluster > 128u || (per_cluster & (per_cluster - 1u))) return XO_FAT_BAD_GEOMETRY;
    u32 most = sectors / per_cluster + 1u;
    u32 wide = most >= 0xfff0u;
    if (most > 0x3fffffffu) return XO_FAT_BAD_GEOMETRY;
    /* Size of the table, rounded up to 0x1000 bytes, counted in sectors. */
    u32 table = (most * (wide ? 4u : 2u) + 0xfffu) / 0x1000u * 8u;
    if (table >= sectors - HEADER_SECTORS) return XO_FAT_BAD_GEOMETRY;
    x.per_cluster = per_cluster;
    x.wide = wide;
    x.data = HEADER_SECTORS + table;
    x.clusters = (sectors - x.data) / per_cluster;
    x.root = root;
    if (!x.clusters || !valid(root)) return XO_FAT_BAD_GEOMETRY;
    volume->list = list;
    volume->file = file;
    volume->mounted = 1;
    return XO_FAT_OK;
}

/* V1.23.5: how to read several sectors by one command (0: one at a time, as before); and nothing kept of
 * the last file read (the disk was written: its chains may have changed). */
void xo_fatx_runs(xo_fatx_read_many many) { x.many = many; }
void xo_fatx_forget(void) { x.kept_first = x.kept_index = x.kept_cluster = 0; }

u32 xo_fatx_clusters(void) { return x.clusters; }
u32 xo_fatx_found(u32 index) { return index < 4u ? x.found[index] : 0; }
