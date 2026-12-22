/* XBOX.XOA (GPL-2.0): the disc's file system, XDVDFS (an "XISO"), read through the host.
 *
 * The volume descriptor (sector 32 of the partition) gives the root directory's table. A table is a binary tree of
 * entries ordered by their names compared without case (xbox.h describes the layout); its entries never cross a
 * sector, 0xFF fills the rest of a sector. Everything on the disc is untrusted: an entry is used only when its bytes
 * and its name lie inside its table and inside one sector, a search makes at most one step for each entry the table
 * can hold, a listing moves on by four bytes at least at every turn, and a directory's table is at most 64 MiB.
 * Directory sectors are kept in a small cache (x->disc.cache, the least recently used one goes first); files are read
 * straight from the host, at most 1 MiB a call. */
#include "xbox.h"
#include "mem_interne.h"

#define SECTOR XBOX_XISO_SECTOR
#define SECTOR_MASK (XBOX_XISO_SECTOR - 1u)
#define ENTRY_HEAD 14u                          /* left, right, sector, size, attributes, name length */
#define DIR_MOST (64u << 20)                    /* a directory's table may not be longer */
#define READ_MOST (1u << 20)                    /* the host is asked at most this much at once */
#define PATH_MOST 4096u                         /* a path is looked at up to this many characters */
#define EMPTY 0xFFFFu
#define NO_SECTOR 0xFFFFFFFFFFFFFFFFull

static const u64 partition_at[XBOX_XISO_PARTITIONS] = XBOX_XISO_PARTITION_AT;
static const u8 media_magic[20] = {'M', 'I', 'C', 'R', 'O', 'S', 'O', 'F', 'T', '*',
                                   'X', 'B', 'O', 'X', '*', 'M', 'E', 'D', 'I', 'A'};

/* The host's image: up to `bytes` from `offset`. Counted (x->disc.reads, failures when fewer came, bytes_read). */
static u32 disc_read(struct xbox *x, u64 offset, void *out, u32 bytes) {
    u32 got;
    if (!x->host.disc_read || x->host.disc_bytes == 0u || bytes == 0u) return 0;
    got = x->host.disc_read(x->host.self, offset, out, bytes);
    if (got > bytes) got = bytes;
    x->disc.reads++;
    if (got < bytes) x->disc.failures++;
    x->disc.bytes_read += got;
    return got;
}

static void cache_touch(struct xbox_disc *d, u32 k) {
    for (u32 i = 0; i < XBOX_DISC_CACHE; ++i)
        if (d->cache_age[i] != 0xFFFFFFFFu) d->cache_age[i]++;
    d->cache_age[k] = 0;
}

/* The directory sector at image offset `at`: its 2048 bytes (those past the image's end read as 0xFF), from the cache
 * or read into it; 0 when it cannot be read. */
static const u8 *dir_sector(struct xbox *x, u64 at) {
    struct xbox_disc *d = &x->disc;
    u32 victim = 0, n, got;
    for (u32 i = 0; i < XBOX_DISC_CACHE; ++i)
        if (d->cache_at[i] == at) {
            cache_touch(d, i);
            return d->cache[i];
        }
    for (u32 i = 0; i < XBOX_DISC_CACHE; ++i) {
        if (d->cache_at[i] == NO_SECTOR) {
            victim = i;
            break;
        }
        if (d->cache_age[i] > d->cache_age[victim]) victim = i;
    }
    if (at >= x->host.disc_bytes) return 0;
    n = x->host.disc_bytes - at < SECTOR ? (u32)(x->host.disc_bytes - at) : SECTOR;
    d->cache_at[victim] = NO_SECTOR;
    got = disc_read(x, at, d->cache[victim], n);
    if (got != n) return 0;
    for (u32 i = n; i < SECTOR; ++i) d->cache[victim][i] = 0xFFu;
    d->cache_at[victim] = at;
    cache_touch(d, victim);
    return d->cache[victim];
}

static u32 is_table(const struct xbox_dirent *dir) {
    return (dir->attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY) && dir->bytes <= DIR_MOST;
}

/* The 14 bytes of the entry at byte `off` of the table `dir` (inside the table and inside one sector), 0 when they are
 * not there. The pointer is into the cache: good until the next read of a directory sector. */
static const u8 *dir_entry(struct xbox *x, const struct xbox_dirent *dir, u32 off) {
    const u8 *s;
    if (off >= dir->bytes || dir->bytes - off < ENTRY_HEAD || (off & SECTOR_MASK) > SECTOR - ENTRY_HEAD) return 0;
    s = dir_sector(x, x->disc.base + ((u64)dir->sector << 11) + (off & ~SECTOR_MASK));
    return s ? s + (off & SECTOR_MASK) : 0;
}

/* 1 when the name of the entry at `off` (its length `n`) lies inside the table and inside the entry's sector. */
static u32 name_fits(const struct xbox_dirent *dir, u32 off, u32 n) {
    return n <= dir->bytes - off - ENTRY_HEAD && n <= SECTOR - ENTRY_HEAD - (off & SECTOR_MASK);
}

static u32 upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }

/* The order of XDVDFS trees: names compared byte by byte as unsigned, 'a'-'z' as 'A'-'Z', a prefix first. */
static s32 name_order(const u8 *a, u32 n, const u8 *b, u32 m) {
    u32 k = n < m ? n : m;
    for (u32 i = 0; i < k; ++i) {
        u32 ca = upper(a[i]), cb = upper(b[i]);
        if (ca != cb) return ca < cb ? -1 : 1;
    }
    return n < m ? -1 : n > m ? 1 : 0;
}

static void entry_out(struct xbox_dirent *out, const u8 *p) {
    u32 n = p[13];
    if (n > XBOX_NAME_MOST) n = XBOX_NAME_MOST;
    out->sector = le32(p + 4);
    out->bytes = le32(p + 8);
    out->attributes = p[12];
    out->name_bytes = n;
    for (u32 i = 0; i < n; ++i) out->name[i] = (char)p[ENTRY_HEAD + i];
    out->name[n] = 0;
}

/* The entry called `name` (n bytes) in the directory `dir`: 1 and *out when there is one. */
static u32 dir_search(struct xbox *x, const struct xbox_dirent *dir, const u8 *name, u32 n, struct xbox_dirent *out) {
    u32 off = 0, steps;
    if (!is_table(dir) || dir->bytes < ENTRY_HEAD) return 0;
    steps = dir->bytes / 16u + 1u;              /* an entry takes 16 bytes at least: no path is longer */
    while (steps--) {
        const u8 *p = dir_entry(x, dir, off);
        u32 left, right, length, next;
        s32 order;
        if (!p) return 0;
        left = le16(p);
        right = le16(p + 2);
        length = p[13];
        if (left == EMPTY || length == 0u || !name_fits(dir, off, length)) return 0;
        order = name_order(name, n, p + ENTRY_HEAD, length);
        if (order == 0) {
            entry_out(out, p);
            return 1;
        }
        next = order < 0 ? left : right;
        if (next == 0u || next * 4u == off) return 0;
        off = next * 4u;
    }
    return 0;
}

u32 xiso_open(struct xbox *x) {
    struct xbox_disc *d = &x->disc;
    u8 *s = x->bounce;
    d->found = 0;
    d->partition = 0;
    d->base = 0;
    {
        u8 *r = (u8 *)&d->root;
        for (u32 i = 0; i < (u32)sizeof(d->root); ++i) r[i] = 0;
    }
    for (u32 i = 0; i < XBOX_DISC_CACHE; ++i) {
        d->cache_at[i] = NO_SECTOR;
        d->cache_age[i] = 0;
    }
    if (!x->host.disc_read || x->host.disc_bytes == 0u) return 0;
    for (u32 k = 0; k < XBOX_XISO_PARTITIONS; ++k) {
        u64 base = partition_at[k], root_at;
        u32 sector, size, same = 1;
        if (x->host.disc_bytes < base + 33u * (u64)SECTOR) continue;
        if (disc_read(x, base + XBOX_XISO_VOLUME_SECTOR * (u64)SECTOR, s, SECTOR) != SECTOR) continue;
        for (u32 i = 0; i < 20u; ++i)
            if (s[i] != media_magic[i] || s[0x7ECu + i] != media_magic[i]) same = 0;
        if (!same) continue;
        sector = le32(s + 20);
        size = le32(s + 24);
        root_at = base + ((u64)sector << 11);
        if (size == 0u || size > DIR_MOST || root_at > x->host.disc_bytes || size > x->host.disc_bytes - root_at) continue;
        d->found = 1;
        d->partition = k;
        d->base = base;
        d->root.sector = sector;
        d->root.bytes = size;
        d->root.attributes = XBOX_FILE_ATTRIBUTE_DIRECTORY;
        d->root.name_bytes = 0;
        d->root.name[0] = 0;
        return 1;
    }
    return 0;
}

u32 xiso_find(struct xbox *x, const struct xbox_dirent *from, const char *path, struct xbox_dirent *out) {
    struct xbox_dirent here, next;
    u32 i = 0;
    if (!x->disc.found || !path) return 0;
    here = from ? *from : x->disc.root;
    for (;;) {
        u32 start, n;
        while (i < PATH_MOST && (path[i] == '\\' || path[i] == '/')) i++;
        if (i >= PATH_MOST) return 0;
        if (path[i] == 0) break;
        start = i;
        while (i < PATH_MOST && path[i] != 0 && path[i] != '\\' && path[i] != '/') i++;
        if (i >= PATH_MOST) return 0;
        n = i - start;
        if (n == 1u && path[start] == '.') continue;
        if (n == 2u && path[start] == '.' && path[start + 1u] == '.') return 0;
        if (n > XBOX_NAME_MOST || !(here.attributes & XBOX_FILE_ATTRIBUTE_DIRECTORY)) return 0;
        if (!dir_search(x, &here, (const u8 *)path + start, n, &next)) return 0;
        here = next;
    }
    *out = here;
    return 1;
}

u32 xiso_list(struct xbox *x, const struct xbox_dirent *dir, u32 *cursor, struct xbox_dirent *out) {
    u32 off = (*cursor + 3u) & ~3u, steps;
    if (!x->disc.found || !is_table(dir) || *cursor > dir->bytes) {
        if (x->disc.found && is_table(dir)) *cursor = dir->bytes;
        return 0;
    }
    steps = dir->bytes / 4u + 2u;               /* every turn moves on by 4 bytes at least */
    while (steps--) {
        const u8 *p;
        u32 length;
        if (off >= dir->bytes || dir->bytes - off < ENTRY_HEAD) break;
        if ((off & SECTOR_MASK) > SECTOR - ENTRY_HEAD) {
            off = (off | SECTOR_MASK) + 1u;
            continue;
        }
        p = dir_entry(x, dir, off);
        if (!p) break;
        if (le16(p) == EMPTY) {                 /* the rest of this sector is filling */
            off = (off | SECTOR_MASK) + 1u;
            continue;
        }
        length = p[13];
        if (length == 0u) {
            off += 16u;
            continue;
        }
        if (!name_fits(dir, off, length)) break;
        entry_out(out, p);
        *cursor = off + ((ENTRY_HEAD + length + 3u) & ~3u);
        return 1;
    }
    *cursor = dir->bytes;
    return 0;
}

u32 xiso_read(struct xbox *x, const struct xbox_dirent *file, u32 offset, void *out, u32 bytes) {
    u8 *o = (u8 *)out;
    u64 at;
    u32 done = 0;
    if (!x->disc.found || offset >= file->bytes) return 0;
    if (bytes > file->bytes - offset) bytes = file->bytes - offset;
    at = x->disc.base + ((u64)file->sector << 11) + offset;
    while (done < bytes) {
        u32 chunk = bytes - done > READ_MOST ? READ_MOST : bytes - done, got;
        got = disc_read(x, at + done, o + done, chunk);
        done += got;
        if (got < chunk) break;
    }
    return done;
}

u32 xiso_read_guest(struct xbox *x, const struct xbox_dirent *file, u32 offset, u32 va, u32 bytes) {
    u32 done = 0;
    if (!x->disc.found || offset >= file->bytes) return 0;
    if (bytes > file->bytes - offset) bytes = file->bytes - offset;
    while (done < bytes) {
        u32 chunk = bytes - done > XBOX_BOUNCE_BYTES ? XBOX_BOUNCE_BYTES : bytes - done, got, put;
        u32 e = x->pages[(va + done) >> 12];
        if ((e & (XBOX_PTE_PRESENT | XBOX_PTE_RAM | XBOX_PTE_WRITE)) != (XBOX_PTE_PRESENT | XBOX_PTE_RAM | XBOX_PTE_WRITE))
            break;                              /* (no disc read for a page that would refuse it) */
        got = xiso_read(x, file, offset + done, x->bounce, chunk);
        put = memi_put_count(x, va + done, x->bounce, got);
        done += put;
        if (put < got || got < chunk) break;
    }
    return done;
}
