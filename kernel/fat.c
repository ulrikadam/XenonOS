#include "fat.h"

/* Read-only FAT32, written from the Microsoft FAT specification (2000).
 * Every value read from the disk is checked before it is used as a sector
 * number or a length: a damaged or hostile volume must not make the kernel
 * read outside the volume or loop forever.
 */
static u32 le16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 le32(const u8 *p) { return le16(p) | (le16(p + 2) << 16); }

static u32 load(struct xo_fat *fs, u32 lba, u8 *buffer, u32 *cached) {
    if (*cached == lba && lba) return XO_FAT_OK;
    *cached = 0;
    if (fs->read(lba, buffer)) return XO_FAT_READ_ERROR;
    *cached = lba;
    return XO_FAT_OK;
}

/* Returns 0 when the sector is not a boot sector this driver can use. */
static u32 parse_boot(struct xo_fat *fs, const u8 *b, u32 lba, u32 *problem) {
    if (b[510] != 0x55 || b[511] != 0xaa) return 0;
    if (b[0] != 0xeb && b[0] != 0xe9) return 0;
    u32 per_cluster = b[13], reserved = le16(b + 14), fats = b[16];
    if (le16(b + 11) != XO_SECTOR_BYTES || !reserved || fats < 1 || fats > 2) return 0;
    if (!per_cluster || (per_cluster & (per_cluster - 1u))) return 0;
    /* FAT12/16 have a fixed root directory or a 16-bit FAT size. */
    u32 fat_sectors = le32(b + 36), total = le32(b + 32);
    if (le16(b + 17) || le16(b + 22) || !fat_sectors) { *problem = XO_FAT_NOT_FAT32; return 0; }
    u32 system = reserved + fats * fat_sectors;
    if (fat_sectors > 0x00400000u || system < reserved || total <= system) {
        *problem = XO_FAT_BAD_GEOMETRY;
        return 0;
    }
    u32 clusters = (total - system) / per_cluster;
    /* The FAT must be large enough to describe every cluster. */
    if (!clusters || clusters + 2u > fat_sectors * (XO_SECTOR_BYTES / 4u)
        || lba + total < lba) {
        *problem = XO_FAT_BAD_GEOMETRY;
        return 0;
    }
    u32 root = le32(b + 44);
    if (root < 2u || root >= clusters + 2u) { *problem = XO_FAT_BAD_GEOMETRY; return 0; }
    fs->fat_lba = lba + reserved;
    fs->data_lba = lba + system;
    fs->sectors_per_cluster = per_cluster;
    fs->cluster_count = clusters;
    fs->root_cluster = root;
    return 1;
}

u32 xo_fat_mount(struct xo_fat *fs, xo_sector_read read) {
    if (!fs || !read) return XO_FAT_READ_ERROR;
    fs->read = read;
    fs->mounted = fs->fat_cached = fs->data_cached = 0;
    fs->read_run = 0;
    fs->walk_first = fs->walk_index = fs->walk_cluster = 0;
#ifndef XO_IN_LOADER
    fs->list_valid = 0;
#endif
    u8 *b = fs->data_sector;
    u32 problem = XO_FAT_NO_PARTITION;
    if (read(0, b)) return XO_FAT_READ_ERROR;
    if (parse_boot(fs, b, 0, &problem)) { fs->mounted = 1; return XO_FAT_OK; }
    if (problem != XO_FAT_NO_PARTITION) return problem;
    if (b[510] != 0x55 || b[511] != 0xaa) return XO_FAT_NO_PARTITION;
    u32 start[4], kind[4];
    for (u32 i = 0; i < 4u; ++i) {              /* The buffer is reused below. */
        kind[i] = b[446 + i * 16 + 4];
        start[i] = le32(b + 446 + i * 16 + 8);
    }
    for (u32 i = 0; i < 4u; ++i) {
        if ((kind[i] != 0x0bu && kind[i] != 0x0cu) || !start[i]) continue;
        if (read(start[i], b)) return XO_FAT_READ_ERROR;
        problem = XO_FAT_NOT_FAT32;
        if (parse_boot(fs, b, start[i], &problem)) { fs->mounted = 1; return XO_FAT_OK; }
        return problem;
    }
    return XO_FAT_NO_PARTITION;
}

static u32 valid(const struct xo_fat *fs, u32 cluster) {
    return cluster >= 2u && cluster < fs->cluster_count + 2u;
}

/* *next receives the following cluster, or 0 at the end of the chain. */
static u32 follow(struct xo_fat *fs, u32 cluster, u32 *next) {
    u32 error = load(fs, fs->fat_lba + cluster / (XO_SECTOR_BYTES / 4u),
                     fs->fat_sector, &fs->fat_cached);
    if (error) return error;
    u32 value = le32(fs->fat_sector + (cluster % (XO_SECTOR_BYTES / 4u)) * 4u) & 0x0fffffffu;
    if (value >= 0x0ffffff8u) { *next = 0; return XO_FAT_OK; }
    if (!valid(fs, value)) return XO_FAT_BAD_CHAIN;     /* Free, bad or out of range. */
    *next = value;
    return XO_FAT_OK;
}

static u32 cluster_sector(struct xo_fat *fs, u32 cluster, u32 index, const u8 **sector) {
    u32 error = load(fs, fs->data_lba + (cluster - 2u) * fs->sectors_per_cluster + index,
                     fs->data_sector, &fs->data_cached);
    *sector = fs->data_sector;
    return error;
}

static char printable(u32 code) {
    return (code >= 0x20u && code <= 0x7eu) ? (char)code : '?';
}

static u32 short_checksum(const u8 *name) {
    u32 sum = 0;
    for (u32 i = 0; i < 11u; ++i) sum = (((sum & 1u) << 7) + (sum >> 1) + name[i]) & 0xffu;
    return sum;
}

static void short_name(const u8 *e, char *out) {
    u32 n = 0;
    for (u32 i = 0; i < 8u && e[i] != ' '; ++i)
        out[n++] = printable(i == 0 && e[0] == 0x05 ? 0xe5u : e[i]);
    if (e[8] != ' ') {
        out[n++] = '.';
        for (u32 i = 8; i < 11u && e[i] != ' '; ++i) out[n++] = printable(e[i]);
    }
    out[n] = 0;
}

u32 xo_fat_list(struct xo_fat *fs, u32 directory, u32 skip,
                struct xo_fat_entry *out, u32 max, u32 *count, u32 *more) {
    static const u8 places[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    if (count) *count = 0;
    if (more) *more = 0;
    if (!fs || !fs->mounted || !count || !more || (max && !out)) return XO_FAT_READ_ERROR;
    if (fs->list) return fs->list(fs, directory, skip, out, max, count, more);
    u32 cluster = directory ? directory : fs->root_cluster;
    if (!valid(fs, cluster)) return XO_FAT_BAD_CHAIN;
    char longname[XO_FAT_NAME_BYTES];
    u32 long_sum = 0, long_next = 0;        /* long_next: sequence expected next; 0 = none. */
    u32 seen = 0, first_s = 0, first_offset = 0, guard = 0;
    /* FAT limits a folder to 65536 entries (2 MiB): a chain longer than that
     * is a loop or damage, and is refused instead of being followed forever. */
    u32 limit = (65536u * 32u) / (fs->sectors_per_cluster * XO_SECTOR_BYTES) + 1u;
#ifndef XO_IN_LOADER
    /* V1.27.1: on from where the last listing of this folder stopped, when this one starts there or later. */
    u32 first = cluster;
    if (fs->list_valid && fs->list_first == first && skip >= fs->list_seen && valid(fs, fs->list_cluster)
        && fs->list_index < fs->sectors_per_cluster && fs->list_offset < XO_SECTOR_BYTES && fs->list_guard < limit) {
        cluster = fs->list_cluster;
        first_s = fs->list_index;
        first_offset = fs->list_offset;
        seen = fs->list_seen;
        guard = fs->list_guard;
        long_sum = fs->list_long_sum;
        long_next = fs->list_long_next;
        for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) longname[i] = fs->list_long[i];
        longname[XO_FAT_NAME_BYTES - 1u] = 0;
    }
    fs->list_valid = 0;
#endif
    for (; guard < limit; ++guard, first_s = 0) {
        for (u32 s = first_s; s < fs->sectors_per_cluster; ++s, first_offset = 0) {
            const u8 *sector;
            u32 error = cluster_sector(fs, cluster, s, &sector);
            if (error) return error;
            for (u32 offset = first_offset; offset < XO_SECTOR_BYTES; offset += 32u) {
                const u8 *e = sector + offset;
                if (e[0] == 0x00) return XO_FAT_OK;                 /* End of folder. */
                if (e[0] == 0xe5) { long_next = 0; continue; }       /* Deleted. */
                if ((e[11] & 0x3fu) == 0x0fu) {                      /* Long-name piece. */
                    u32 sequence = e[0] & 0x1fu;
                    if (e[0] & 0x40u) {
                        for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) longname[i] = 0;
                        long_sum = e[13];
                        long_next = sequence;
                    }
                    if (!sequence || sequence != long_next || e[13] != long_sum) {
                        long_next = 0;
                        continue;
                    }
                    for (u32 i = 0; i < 13u; ++i) {
                        u32 at = (sequence - 1u) * 13u + i;
                        u32 code = le16(e + places[i]);
                        if (code == 0 || code == 0xffffu || at >= XO_FAT_NAME_BYTES - 1u) continue;
                        longname[at] = printable(code);
                    }
                    long_next = sequence - 1u;
                    /* 0 now means "complete"; remember that with a marker. */
                    if (!long_next) long_next = 0x100u;
                    continue;
                }
                u32 has_long = long_next == 0x100u && short_checksum(e) == long_sum && longname[0];
                long_next = 0;
                if (e[11] & 0x08u) continue;                         /* Volume label. */
                if (e[0] == '.') continue;                           /* "." and "..". */
                if (seen++ < skip) continue;
                if (*count >= max) {
                    *more = 1;
#ifndef XO_IN_LOADER
                    /* This entry, not given: the next listing starts at it, its long name as it was read. */
                    fs->list_valid = 1;
                    fs->list_first = first;
                    fs->list_cluster = cluster;
                    fs->list_index = s;
                    fs->list_offset = offset;
                    fs->list_seen = seen - 1u;
                    fs->list_guard = guard;
                    fs->list_long_sum = long_sum;
                    fs->list_long_next = has_long ? 0x100u : 0u;
                    for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) fs->list_long[i] = longname[i];
#endif
                    return XO_FAT_OK;
                }
                struct xo_fat_entry *entry = &out[(*count)++];
                if (has_long) {
                    for (u32 i = 0; i < XO_FAT_NAME_BYTES; ++i) entry->name[i] = longname[i];
                    entry->name[XO_FAT_NAME_BYTES - 1u] = 0;
                } else {
                    short_name(e, entry->name);
                }
                entry->directory = (e[11] & 0x10u) ? 1u : 0u;
                entry->size = entry->directory ? 0 : le32(e + 28);
                entry->cluster = (le16(e + 20) << 16) | le16(e + 26);
                entry->attributes = e[11];
            }
        }
        u32 next;
        u32 error = follow(fs, cluster, &next);
        if (error) return error;
        if (!next) return XO_FAT_OK;
        cluster = next;
    }
    return XO_FAT_BAD_CHAIN;
}

u32 xo_fat_file_sector(struct xo_fat *fs, u32 cluster, u32 *lba) {
    if (!fs || !fs->mounted || fs->list || !lba || !valid(fs, cluster)) return XO_FAT_BAD_CHAIN;
    *lba = fs->data_lba + (cluster - 2u) * fs->sectors_per_cluster;
    return XO_FAT_OK;
}

#ifndef XO_IN_LOADER                   /* M130: the kernel's only; the loader stays as it is. */
u32 xo_fat_next_cluster(struct xo_fat *fs, u32 cluster, u32 *next) {
    if (!fs || !fs->mounted || fs->list || !next || !valid(fs, cluster)) return XO_FAT_BAD_CHAIN;
    return follow(fs, cluster, next);
}
#endif

void xo_fat_forget(struct xo_fat *fs) {
    if (fs) fs->data_cached = fs->walk_cluster = 0;
#ifndef XO_IN_LOADER
    if (fs) fs->list_valid = fs->fat_cached = 0;    /* V1.27.1: a folder may have changed; V1.31.0: the table too. */
#endif
}

void xo_fat_fast(struct xo_fat *fs, xo_sector_run run) {
    if (fs) fs->read_run = run;
}

u32 xo_fat_read(struct xo_fat *fs, u32 cluster, u32 size, u32 offset,
                u8 *out, u32 bytes, u32 *done) {
    if (done) *done = 0;
    if (!fs || !fs->mounted || !out || !done) return XO_FAT_READ_ERROR;
    if (fs->file) return fs->file(fs, cluster, size, offset, out, bytes, done);
    if (offset >= size) return XO_FAT_OK;
    if (bytes > size - offset) bytes = size - offset;
    if (!bytes) return XO_FAT_OK;
    if (!valid(fs, cluster)) return XO_FAT_BAD_CHAIN;
    u32 cluster_bytes = fs->sectors_per_cluster * XO_SECTOR_BYTES;
    /* The cluster holding `offset`: from where the last read of this file
     * stopped when that is not further on, else from the start. */
    u32 first = cluster, wanted = offset / cluster_bytes, index = 0;
    if (fs->walk_cluster && fs->walk_first == first && fs->walk_index <= wanted && valid(fs, fs->walk_cluster)) {
        cluster = fs->walk_cluster;
        index = fs->walk_index;
    }
    fs->walk_cluster = 0;
    for (; index < wanted; ++index) {
        u32 next;
        u32 error = follow(fs, cluster, &next);
        if (error) return error;
        if (!next || index > fs->cluster_count) return XO_FAT_BAD_CHAIN;
        cluster = next;
    }
    offset %= cluster_bytes;
    while (*done < bytes) {
        u32 start = offset % XO_SECTOR_BYTES, left = bytes - *done;
        if (fs->read_run && !start && left >= XO_SECTOR_BYTES) {
            /* Whole sectors: several with one request, straight to the
             * caller, over the following clusters while they are next to
             * each other on the volume. */
            u32 count = fs->sectors_per_cluster - offset / XO_SECTOR_BYTES, want = left / XO_SECTOR_BYTES;
            u32 lba = fs->data_lba + (cluster - 2u) * fs->sectors_per_cluster + offset / XO_SECTOR_BYTES;
            if (want > XO_FAT_RUN) want = XO_FAT_RUN;
            for (u32 last = cluster; count < want;) {
                u32 next;
                u32 error = follow(fs, last, &next);
                if (error) return error;
                if (next != last + 1u) break;
                last = next;
                count += fs->sectors_per_cluster;
            }
            if (count > want) count = want;
            if (fs->read_run(lba, count, out + *done)) return XO_FAT_READ_ERROR;
            *done += count * XO_SECTOR_BYTES;
            offset += count * XO_SECTOR_BYTES;
        } else {
            const u8 *sector;
            u32 error = cluster_sector(fs, cluster, offset / XO_SECTOR_BYTES, &sector);
            if (error) return error;
            u32 chunk = XO_SECTOR_BYTES - start;
            if (chunk > left) chunk = left;
            for (u32 i = 0; i < chunk; ++i) out[*done + i] = sector[start + i];
            *done += chunk;
            offset += chunk;
        }
        while (*done < bytes && offset >= cluster_bytes) {
            u32 next;
            u32 error = follow(fs, cluster, &next);
            if (error) return error;
            if (!next || ++index > fs->cluster_count) return XO_FAT_BAD_CHAIN;
            cluster = next;
            offset -= cluster_bytes;
        }
    }
    fs->walk_first = first;                     /* Remembered for the read that follows. */
    fs->walk_index = index;
    fs->walk_cluster = cluster;
    return XO_FAT_OK;
}
