#include "fatx_write.h"

/* Writer for the folder XENONOS of the Xbox 360 hard disk (M87, PC only:
 * see include/fatx_write.h). The layout is the one kernel/fatx.c reads, as
 * the Free60 wiki and aerosoul94's notes describe it: a header of 0x1000
 * bytes ("XTAF", sectors per cluster at +8, the root's cluster at +12), the
 * table of clusters (2 or 4 bytes an entry, high byte first), then the
 * clusters, counted from 1. A folder is a run of entries of 64 bytes: name
 * length (0x00 or 0xff: the end of the folder, 0xe5: deleted), attributes
 * (0x10: a folder), 42 bytes of name, first cluster at +0x2c, size at
 * +0x30, three dates at +0x34, +0x38 and +0x3c.
 *
 * Order of the writes, so that a cut at any moment harms nothing but
 * clusters marked used and reached by nothing: the new clusters' contents
 * first, then their entries of the table, the folder's new entry last.
 *
 * Since M91 a file may also be written by pieces (xo_fatxw_begin, _append,
 * _end, _abandon): cluster after cluster, each taken free from a cursor
 * that only goes forward, its contents written, then marked the end of
 * the chain and linked from the one before; the entry, with the size,
 * last. Abandoned, every cluster it took is given back to the table. */
#define SECTOR 512u
#define HEADER_SECTORS 8u                   /* 0x1000 bytes before the table. */
#define ENTRY 64u
#define NAME_MOST 42u
#define ENTRIES_LIMIT 4096u                 /* As kernel/fatx.c: the most a folder may hold. */
#define DEPTH_MOST 8u
#define OWN_MOST 4096u                      /* Clusters one file may take in this step. */
#define FOLDER_BIT 0x10u
#define BAD 0xffffffffu

static const char home[] = "XENONOS";

static struct {
    xo_fatxw_read read;
    xo_fatxw_write write;
    xo_fatxw_read_many read_many;           /* Optional (M94): whole clusters at once. */
    xo_fatxw_write_many write_many;
    u32 open, first, sectors, per_cluster, root, wide, data, clusters;
    u32 own[OWN_MOST], owned;               /* Clusters taken by the operation under way, ascending. */
    u32 slot_set, slot_sector, slot_offset; /* The one entry of a folder it may fill. */
    u8 old[SECTOR], fresh[SECTOR], back[SECTOR];
} w;

/* The file written by pieces (M91): where its entry goes, and the clusters
 * it took, as runs, ascending (the cursor only goes forward). */
#define RUNS_MOST 1024u
static struct {
    u32 open, broken, short_seen;
    u32 parent, length, stamp, size, first, last, cursor;
    u32 slot_sector, slot_offset;
    u32 runs, run_first[RUNS_MOST], run_count[RUNS_MOST];
    u32 cached;                             /* Partition sector held in `table`; BAD: none. */
    char name[NAME_MOST];
    u8 table[SECTOR];
} st;

static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

static void set_be32(u8 *p, u32 value) {
    p[0] = (u8)(value >> 24);
    p[1] = (u8)(value >> 16);
    p[2] = (u8)(value >> 8);
    p[3] = (u8)value;
}

/* One sector, by its number inside the partition. */
static u32 get(u32 number, u8 *out) {
    if (number >= w.sectors) return 1;
    return w.read(w.first + number, out) != 0;
}

static u32 entry_bytes(void) { return w.wide ? 4u : 2u; }
static u32 table_sector(u32 cluster) { return HEADER_SECTORS + cluster * entry_bytes() / SECTOR; }
static u32 table_at(u32 cluster) { return cluster * entry_bytes() % SECTOR; }
static u32 last_mark(void) { return w.wide ? 0xffffffffu : 0xffffu; }
static u32 cluster_sector(u32 cluster) { return w.data + (cluster - 1u) * w.per_cluster; }

static u32 table_value(const u8 *data, u32 cluster) {
    const u8 *p = data + table_at(cluster);
    return w.wide ? be32(p) : ((u32)p[0] << 8) | p[1];
}

static void table_set(u8 *data, u32 cluster, u32 value) {
    u8 *p = data + table_at(cluster);
    if (w.wide) {
        set_be32(p, value);
    } else {
        p[0] = (u8)(value >> 8);
        p[1] = (u8)value;
    }
}

/* The cluster after `cluster`: 0 at the end of its chain, BAD when the
 * table cannot be read or makes no sense. */
static u32 next(u32 cluster) {
    if (get(table_sector(cluster), w.old)) return BAD;
    u32 value = table_value(w.old, cluster);
    if (value >= (w.wide ? 0xfffffff0u : 0xfff0u)) return 0;
    return value >= 1u && value <= w.clusters ? value : BAD;
}

static u32 owned(u32 cluster) {
    u32 low = 0, high = w.owned;
    while (low < high) {
        u32 middle = low + (high - low) / 2u;
        if (w.own[middle] == cluster) return 1;
        if (w.own[middle] < cluster) low = middle + 1u;
        else high = middle;
    }
    low = 0;
    high = st.runs;
    while (low < high) {                    /* The runs of the file written by pieces (M91). */
        u32 middle = low + (high - low) / 2u;
        if (cluster < st.run_first[middle]) high = middle;
        else if (cluster - st.run_first[middle] < st.run_count[middle]) return 1;
        else low = middle + 1u;
    }
    return 0;
}

/* The fence: may byte `at` of partition sector `number` change? Only in the
 * folder's one new entry, in a cluster taken now, or in the entry of the
 * table of such a cluster. Never in the header. */
static u32 allowed(u32 number, u32 at) {
    if (w.slot_set && number == w.slot_sector && at >= w.slot_offset && at < w.slot_offset + ENTRY) return 1;
    if (number >= w.data) return owned((number - w.data) / w.per_cluster + 1u);
    if (number >= HEADER_SECTORS) return owned(((number - HEADER_SECTORS) * SECTOR + at) / entry_bytes());
    return 0;
}

/* Every sector written goes through here: refused whole if one byte would
 * change outside the fence, read back after. */
static u32 put(u32 number, const u8 *data) {
    if (get(number, w.old)) return XO_FATXW_READ_ERROR;
    for (u32 i = 0; i < SECTOR; ++i)
        if (w.old[i] != data[i] && !allowed(number, i)) return XO_FATXW_FENCE;
    if (w.write(w.first + number, data)) return XO_FATXW_WRITE_ERROR;
    if (get(number, w.back)) return XO_FATXW_READ_ERROR;
    for (u32 i = 0; i < SECTOR; ++i)
        if (w.back[i] != data[i]) return XO_FATXW_WRITE_ERROR;      /* Not kept as written. */
    return XO_FATXW_OK;
}

/* A sector all inside a cluster taken now (M91): nothing in it is anyone
 * else's, so it is not read before; it is read back after. */
static u32 put_fresh(u32 number, const u8 *data) {
    if (number < w.data || !owned((number - w.data) / w.per_cluster + 1u)) return XO_FATXW_FENCE;
    if (w.write(w.first + number, data)) return XO_FATXW_WRITE_ERROR;
    if (get(number, w.back)) return XO_FATXW_READ_ERROR;
    for (u32 i = 0; i < SECTOR; ++i)
        if (w.back[i] != data[i]) return XO_FATXW_WRITE_ERROR;      /* Not kept as written (M91). */
    return XO_FATXW_OK;
}

/* A whole cluster taken now (M94), written by as few commands as the
 * caller's hooks allow, then read back and compared, CHECK_SECTORS at a
 * time. Every byte in it is the file's own. */
#define CHECK_SECTORS 32u
static u8 check[CHECK_SECTORS * SECTOR];

static u32 put_cluster(u32 c, const u8 *data) {
    u32 first = cluster_sector(c);
    if (!owned(c)) return XO_FATXW_FENCE;
    for (u32 s = 0; s < w.per_cluster; s += CHECK_SECTORS) {
        u32 n = w.per_cluster - s < CHECK_SECTORS ? w.per_cluster - s : CHECK_SECTORS;
        if (first + s + n > w.sectors) return XO_FATXW_FENCE;
        if (w.write_many(w.first + first + s, n, data + s * SECTOR)) return XO_FATXW_WRITE_ERROR;
        if (w.read_many(w.first + first + s, n, check)) return XO_FATXW_READ_ERROR;
        for (u32 i = 0; i < n * SECTOR; ++i)
            if (check[i] != data[s * SECTOR + i]) return XO_FATXW_WRITE_ERROR;  /* Not kept as written (M94). */
    }
    return XO_FATXW_OK;
}

static u32 lower(u32 c) { return c >= 'A' && c <= 'Z' ? c + 32u : c; }

static u32 same(const u8 *a, const char *b, u32 length) {
    for (u32 i = 0; i < length; ++i)
        if (lower(a[i]) != lower((u8)b[i])) return 0;
    return 1;
}

/* Letters, digits, space, - _ . ( ): never first a space or a dot, never
 * last a space or a dot. */
static u32 good_name(const char *name, u32 length) {
    if (!length || length > NAME_MOST) return 0;
    for (u32 i = 0; i < length; ++i) {
        u32 c = (u8)name[i];
        u32 fine = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
                   || c == ' ' || c == '-' || c == '_' || c == '.' || c == '(' || c == ')';
        if (!fine) return 0;
    }
    if (name[0] == ' ' || name[0] == '.' || name[length - 1u] == ' ' || name[length - 1u] == '.') return 0;
    return 1;
}

struct found { u32 here, folder, cluster, sector, offset, size; };     /* Where the entry stands (M96). */

/* Looks for `name` in a folder, and for the place a new entry would take:
 * the first deleted entry's (V1.47.0, lot 5 of the review of 10 December
 * 2026: it was never taken again, and a folder took 256 creations in its
 * whole life whatever was deleted since); else the first end of the folder,
 * if the place after it ends the folder too (or there is none). Never a
 * deleted entry of the partition's own folder (cluster 1), where the only
 * entry ever written is XENONOS itself: what others deleted there stays. */
static u32 scan(u32 folder, const char *name, u32 length, struct found *f) {
    u32 cluster = folder, examined = 0, end_seen = 0;
    u32 gone_set = 0, gone_sector = 0, gone_offset = 0;
    f->here = f->folder = f->cluster = f->sector = f->offset = f->size = 0;
    w.slot_set = 0;
    if (cluster < 1u || cluster > w.clusters) return XO_FATXW_BAD_CHAIN;
    for (u32 steps = 0; cluster; ++steps) {
        if (steps > w.clusters) return XO_FATXW_BAD_CHAIN;                 /* A loop. */
        for (u32 s = 0; s < w.per_cluster; ++s) {
            u32 number = cluster_sector(cluster) + s;
            if (get(number, w.fresh)) return XO_FATXW_READ_ERROR;
            for (u32 at = 0; at < SECTOR; at += ENTRY) {
                const u8 *p = w.fresh + at;
                u32 size = p[0];
                if (end_seen) {
                    if (size != 0u && size != 0xffu) return XO_FATXW_BAD_CHAIN;
                    if (gone_set) {             /* V1.47.0: a deleted entry's place first. */
                        w.slot_sector = gone_sector;
                        w.slot_offset = gone_offset;
                    }
                    return XO_FATXW_OK;
                }
                if (size == 0u || size == 0xffu) {
                    w.slot_set = 1;
                    w.slot_sector = number;
                    w.slot_offset = at;
                    end_seen = 1;
                    continue;
                }
                if (++examined > ENTRIES_LIMIT) return XO_FATXW_BAD_CHAIN;
                if (size == 0xe5u) {
                    if (!gone_set && folder != 1u) {
                        gone_set = 1;
                        gone_sector = number;
                        gone_offset = at;
                    }
                    continue;
                }
                if (size > NAME_MOST) return XO_FATXW_BAD_CHAIN;
                u32 place = be32(p + 0x2c);
                if (place > w.clusters) return XO_FATXW_BAD_CHAIN;
                if (size == length && same(p + 2, name, length)) {
                    f->here = 1;
                    f->folder = (p[1] & FOLDER_BIT) != 0;
                    f->cluster = place;
                    f->sector = number;
                    f->offset = at;
                    f->size = be32(p + 0x30);
                }
            }
        }
        cluster = next(cluster);
        if (cluster == BAD) return XO_FATXW_BAD_CHAIN;
    }
    if (gone_set) {                             /* V1.47.0: a full folder, or the last place: a deleted one's. */
        w.slot_set = 1;
        w.slot_sector = gone_sector;
        w.slot_offset = gone_offset;
    }
    return XO_FATXW_OK;
}

/* V1.47.0: the place found may be written: an end of the folder, or a deleted entry. */
static u32 vacant(u32 mark) { return mark == 0u || mark == 0xffu || mark == 0xe5u; }

/* `count` free clusters, the lowest first. */
static u32 take(u32 count) {
    u32 cached = BAD;
    w.owned = 0;
    for (u32 c = 1; c <= w.clusters && w.owned < count; ++c) {
        u32 number = table_sector(c);
        if (number != cached) {
            if (get(number, w.back)) return XO_FATXW_READ_ERROR;
            cached = number;
        }
        if (table_value(w.back, c) == 0u) w.own[w.owned++] = c;
    }
    return w.owned == count ? XO_FATXW_OK : XO_FATXW_NO_SPACE;
}

/* 1. The new clusters' contents: a folder's all ends (0xff), a file's
 * bytes then zeros. */
static u32 write_contents(u32 folder, const u8 *data, u32 size) {
    u32 code, cluster_bytes = w.per_cluster * SECTOR;
    for (u32 i = 0; i < w.owned; ++i) {
        for (u32 s = 0; s < w.per_cluster; ++s) {
            u32 from = i * cluster_bytes + s * SECTOR;
            for (u32 b = 0; b < SECTOR; ++b)
                w.fresh[b] = folder ? 0xffu : from + b < size ? data[from + b] : 0u;
            if ((code = put(cluster_sector(w.own[i]) + s, w.fresh)) != XO_FATXW_OK) return code;
        }
    }
    return XO_FATXW_OK;
}

/* 2. Their entries of the table, each read again just before: still free. */
static u32 write_table(void) {
    u32 code;
    for (u32 i = 0; i < w.owned;) {
        u32 number = table_sector(w.own[i]);
        if (get(number, w.fresh)) return XO_FATXW_READ_ERROR;
        for (; i < w.owned && table_sector(w.own[i]) == number; ++i) {
            if (table_value(w.fresh, w.own[i]) != 0u) return XO_FATXW_CHANGED;
            table_set(w.fresh, w.own[i], i + 1u < w.owned ? w.own[i + 1u] : last_mark());
        }
        if ((code = put(number, w.fresh)) != XO_FATXW_OK) return code;
    }
    return XO_FATXW_OK;
}

/* 3. The folder's new entry, in the place scan found. */
static u32 write_entry(const char *name, u32 length, u32 folder, u32 size, u32 stamp) {
    if (get(w.slot_sector, w.fresh)) return XO_FATXW_READ_ERROR;
    u8 *p = w.fresh + w.slot_offset;
    if (!vacant(p[0])) return XO_FATXW_CHANGED;
    p[0] = (u8)length;
    p[1] = folder ? FOLDER_BIT : 0u;
    for (u32 i = 0; i < NAME_MOST; ++i) p[2u + i] = i < length ? (u8)name[i] : 0xffu;
    set_be32(p + 0x2c, w.owned ? w.own[0] : 0u);
    set_be32(p + 0x30, folder ? 0u : size);
    set_be32(p + 0x34, stamp);              /* Made, */
    set_be32(p + 0x38, stamp);              /* written, */
    set_be32(p + 0x3c, stamp);              /* opened. */
    return put(w.slot_sector, w.fresh);
}

static u32 create(u32 parent, const char *name, u32 length, u32 folder, const u8 *data, u32 size, u32 stamp) {
    u32 code, cluster_bytes = w.per_cluster * SECTOR;
    u32 count = folder ? 1u : size / cluster_bytes + (size % cluster_bytes != 0u);
    if (count > OWN_MOST) return XO_FATXW_TOO_LARGE;
    w.owned = 0;
    if (count && (code = take(count)) != XO_FATXW_OK) return code;
    if ((code = write_contents(folder, data, size)) != XO_FATXW_OK) return code;
    if ((code = write_table()) != XO_FATXW_OK) return code;
    if ((code = write_entry(name, length, folder, size, stamp)) != XO_FATXW_OK) return code;
    /* 4. Found again where it was put. */
    struct found f;
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    if (!f.here || f.folder != folder || f.cluster != (w.owned ? w.own[0] : 0u)) return XO_FATXW_WRITE_ERROR;
    return XO_FATXW_OK;
}

/* The folder a path's last name goes in, and that name: always inside
 * XENONOS (both ways of writing, M91). */
static u32 resolve(const char *path, u32 folder, u32 *parent_out, const char **name_out, u32 *length_out) {
    const char *names[DEPTH_MOST];
    u32 lengths[DEPTH_MOST], depth = 0, code;
    for (const char *p = path; *p;) {
        if (*p == '/' || *p == '\\') {
            ++p;
            continue;
        }
        if (depth == DEPTH_MOST) return XO_FATXW_BAD_NAME;
        names[depth] = p;
        u32 length = 0;
        while (p[length] && p[length] != '/' && p[length] != '\\') ++length;
        if (!good_name(p, length)) return XO_FATXW_BAD_NAME;
        lengths[depth++] = length;
        p += length;
    }
    if (!depth) return XO_FATXW_BAD_NAME;
    /* Inside XENONOS, always. */
    if (lengths[0] != sizeof(home) - 1u || !same((const u8 *)home, names[0], lengths[0])) return XO_FATXW_OUTSIDE;
    if (depth == 1u && !folder) return XO_FATXW_OUTSIDE;            /* XENONOS itself is a folder. */
    if (depth == 1u) {
        names[0] = home;                                            /* Written as it is spelt here. */
    }
    struct found f;
    u32 parent = w.root;
    for (u32 i = 0; i + 1u < depth; ++i) {
        if ((code = scan(parent, names[i], lengths[i], &f)) != XO_FATXW_OK) return code;
        if (!f.here) return XO_FATXW_NOT_FOUND;
        if (!f.folder) return XO_FATXW_NOT_FOLDER;
        if (f.cluster < 1u || f.cluster > w.clusters) return XO_FATXW_BAD_CHAIN;
        parent = f.cluster;
    }
    *parent_out = parent;
    *name_out = names[depth - 1u];
    *length_out = lengths[depth - 1u];
    return XO_FATXW_OK;
}

static u32 make(const char *path, u32 folder, const u8 *data, u32 size, u32 stamp) {
    const char *name = 0;
    u32 parent = 0, length = 0, code;
    struct found f;
    if (!w.open) return XO_FATXW_NOT_OPEN;
    if (st.open) return XO_FATXW_BUSY;
    if (!path || (!folder && size && !data)) return XO_FATXW_BAD_NAME;
    if ((code = resolve(path, folder, &parent, &name, &length)) != XO_FATXW_OK) return code;
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    if (f.here) return XO_FATXW_EXISTS;
    if (!w.slot_set) return XO_FATXW_FOLDER_FULL;
    code = create(parent, name, length, folder, data, size, stamp);
    w.owned = 0;
    w.slot_set = 0;
    return code;
}

u32 xo_fatxw_open(xo_fatxw_read read, xo_fatxw_write write, u32 first, u32 sectors) {
    if (st.open) return XO_FATXW_BUSY;      /* A file by pieces is ended or abandoned first. */
    w.open = 0;
    w.read_many = 0;                        /* Given again after each opening (M94). */
    w.write_many = 0;
    w.owned = 0;
    w.slot_set = 0;
    if (!read || !write || sectors < 64u) return XO_FATXW_READ_ERROR;
    w.read = read;
    w.write = write;
    w.first = first;
    w.sectors = sectors;
    if (get(0, w.fresh)) return XO_FATXW_READ_ERROR;
    if (w.fresh[0] != 'X' || w.fresh[1] != 'T' || w.fresh[2] != 'A' || w.fresh[3] != 'F') return XO_FATXW_NO_PARTITION;
    u32 per_cluster = be32(w.fresh + 8), root = be32(w.fresh + 12);
    /* As kernel/fatx.c: a cluster is 8 to 128 sectors, a power of two. */
    if (per_cluster < 8u || per_cluster > 128u || (per_cluster & (per_cluster - 1u))) return XO_FATXW_BAD_GEOMETRY;
    u32 most = sectors / per_cluster + 1u;
    if (most > 0x3fffffffu) return XO_FATXW_BAD_GEOMETRY;
    w.wide = most >= 0xfff0u;
    u32 table = (most * (w.wide ? 4u : 2u) + 0xfffu) / 0x1000u * 8u;
    if (table >= sectors - HEADER_SECTORS) return XO_FATXW_BAD_GEOMETRY;
    w.per_cluster = per_cluster;
    w.data = HEADER_SECTORS + table;
    w.clusters = (sectors - w.data) / per_cluster;
    w.root = root;
    if (!w.clusters || root < 1u || root > w.clusters) return XO_FATXW_BAD_GEOMETRY;
    w.open = 1;
    return XO_FATXW_OK;
}

u32 xo_fatxw_folder(const char *path, u32 stamp) { return make(path, 1, 0, 0, stamp); }

u32 xo_fatxw_file(const char *path, const u8 *data, u32 size, u32 stamp) { return make(path, 0, data, size, stamp); }

/* ---- A file by pieces (M91) */

u32 xo_fatxw_cluster_bytes(void) { return w.open ? w.per_cluster * SECTOR : 0u; }

/* ---- Deleting and moving inside XENONOS (M96, the user's decision)
 *
 * Everything inside XENONOS is taken as XenonOS's own: only XenonOS writes
 * there. Never XENONOS itself, never anything outside it. */

/* The clusters of a chain: BAD_CHAIN if it has more than `most` (a loop
 * too), leaves the partition or cannot be read. */
static u32 chain_count(u32 first, u32 most, u32 *count) {
    u32 cached = BAD;
    *count = 0;
    for (u32 c = first; c;) {
        if (c < 1u || c > w.clusters || ++*count > most) return XO_FATXW_BAD_CHAIN;
        u32 number = table_sector(c);
        if (number != cached) {                 /* M110: one read for each sector of the table. */
            if (get(number, w.back)) return XO_FATXW_BAD_CHAIN;
            cached = number;
        }
        u32 value = table_value(w.back, c);
        if (value >= (w.wide ? 0xfffffff0u : 0xfff0u)) break;              /* Its end. */
        if (value < 1u || value > w.clusters) return XO_FATXW_BAD_CHAIN;   /* Free, or nowhere. */
        c = value;
    }
    return XO_FATXW_OK;
}

/* A folder with nothing alive in it (deleted entries only). */
static u32 empty(u32 folder) {
    u32 cluster = folder;
    for (u32 steps = 0; cluster; ++steps) {
        if (steps > w.clusters || cluster < 1u || cluster > w.clusters) return XO_FATXW_BAD_CHAIN;
        for (u32 s = 0; s < w.per_cluster; ++s) {
            if (get(cluster_sector(cluster) + s, w.fresh)) return XO_FATXW_READ_ERROR;
            for (u32 at = 0; at < SECTOR; at += ENTRY) {
                u32 size = w.fresh[at];
                if (size == 0u || size == 0xffu) return XO_FATXW_OK;
                if (size != 0xe5u) return XO_FATXW_NOT_EMPTY;
            }
        }
        cluster = next(cluster);
        if (cluster == BAD) return XO_FATXW_BAD_CHAIN;
    }
    return XO_FATXW_OK;
}

/* How many live entries of the XENONOS tree start at `first`: more than
 * one after a move cut by the power (M96). The tree is walked folder by
 * folder, FOLDERS_MOST of them at most. */
#define FOLDERS_MOST 256u
static u32 references(u32 top, u32 first, u32 *count) {
    static u32 folders[FOLDERS_MOST];
    u32 known = 1, examined = 0;
    folders[0] = top;
    *count = 0;
    for (u32 k = 0; k < known; ++k) {
        u32 cluster = folders[k], end = 0;
        for (u32 steps = 0; cluster && !end; ++steps) {
            if (steps > w.clusters || cluster < 1u || cluster > w.clusters) return XO_FATXW_BAD_CHAIN;
            for (u32 s = 0; s < w.per_cluster && !end; ++s) {
                if (get(cluster_sector(cluster) + s, w.fresh)) return XO_FATXW_READ_ERROR;
                for (u32 at = 0; at < SECTOR && !end; at += ENTRY) {
                    const u8 *p = w.fresh + at;
                    if (p[0] == 0u || p[0] == 0xffu) end = 1;
                    else if (p[0] != 0xe5u) {
                        u32 place = be32(p + 0x2c);
                        if (++examined > ENTRIES_LIMIT * 4u || p[0] > NAME_MOST || place > w.clusters)
                            return XO_FATXW_BAD_CHAIN;
                        if (place == first) ++*count;
                        if ((p[1] & FOLDER_BIT) && place) {
                            if (known == FOLDERS_MOST) return XO_FATXW_BAD_CHAIN;
                            folders[known++] = place;
                        }
                    }
                }
            }
            if (!end) {
                cluster = next(cluster);
                if (cluster == BAD) return XO_FATXW_BAD_CHAIN;
            }
        }
    }
    return XO_FATXW_OK;
}

/* The entry at `number`/`at` marked deleted: its first byte, nothing else. */
static u32 mark_deleted(u32 number, u32 at) {
    if (get(number, w.fresh)) return XO_FATXW_READ_ERROR;
    if (w.fresh[at] == 0u || w.fresh[at] == 0xffu || w.fresh[at] == 0xe5u || w.fresh[at] > NAME_MOST)
        return XO_FATXW_CHANGED;
    w.fresh[at] = 0xe5u;
    w.slot_set = 1;
    w.slot_sector = number;
    w.slot_offset = at;
    u32 code = put(number, w.fresh);
    w.slot_set = 0;
    return code;
}

/* A chain given back to the table, sector of the table by sector: each
 * entry must still be the chain's (the next cluster or the end). */
static u32 free_chain(u32 first) {
    u32 code, steps = 0;
    for (u32 c = first; c;) {
        u32 number = table_sector(c);
        if (get(number, w.fresh)) return XO_FATXW_READ_ERROR;
        w.owned = 0;
        while (c && table_sector(c) == number && w.owned < OWN_MOST) {
            if (++steps > w.clusters) return XO_FATXW_BAD_CHAIN;
            u32 value = table_value(w.fresh, c), following = 0;
            if (value < (w.wide ? 0xfffffff0u : 0xfff0u)) {
                if (value < 1u || value > w.clusters) return XO_FATXW_CHANGED;
                following = value;
            }
            u32 i = w.owned++;                          /* Kept ascending for the fence. */
            for (; i && w.own[i - 1u] > c; --i) w.own[i] = w.own[i - 1u];
            w.own[i] = c;
            table_set(w.fresh, c, 0u);
            c = following;
        }
        code = put(number, w.fresh);
        w.owned = 0;
        if (code != XO_FATXW_OK) return code;
    }
    return XO_FATXW_OK;
}

static u32 home_cluster(u32 *top) {
    struct found f;
    u32 code = scan(w.root, "XENONOS", 7u, &f);
    w.slot_set = 0;
    if (code != XO_FATXW_OK) return code;
    if (!f.here) return XO_FATXW_NOT_FOUND;
    if (!f.folder || f.cluster < 1u || f.cluster > w.clusters) return XO_FATXW_NOT_FOLDER;
    *top = f.cluster;
    return XO_FATXW_OK;
}

/* The entry `name` of the folder at cluster `parent`, a file or an empty
 * folder, deleted (M96; since M110 also each entry of a tree). */
static u32 delete_named(u32 parent, const char *name, u32 length) {
    u32 top = 0, count = 0, owners = 0, code;
    struct found f;
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!f.here) return XO_FATXW_NOT_FOUND;
    if (f.folder && !f.cluster) return XO_FATXW_BAD_CHAIN;
    if (f.folder && (code = empty(f.cluster)) != XO_FATXW_OK) return code;
    if (f.cluster) {
        u32 cluster_bytes = w.per_cluster * SECTOR;
        u32 most = f.folder ? w.clusters : f.size / cluster_bytes + (f.size % cluster_bytes != 0u);
        if ((code = chain_count(f.cluster, most, &count)) != XO_FATXW_OK) return code;
        if (!f.folder && count != most) return XO_FATXW_BAD_CHAIN;         /* Ends too soon. */
        if ((code = home_cluster(&top)) != XO_FATXW_OK) return code;
        if ((code = references(top, f.cluster, &owners)) != XO_FATXW_OK) return code;
    } else if (f.size) {
        return XO_FATXW_BAD_CHAIN;
    }
    /* 1. The entry, marked deleted, first: cut after it, clusters are only lost. */
    if ((code = mark_deleted(f.sector, f.offset)) != XO_FATXW_OK) return code;
    /* 2. Its clusters given back, unless another entry still starts there. */
    if (f.cluster && owners == 1u) code = free_chain(f.cluster);
    return code;
}

u32 xo_fatxw_delete(const char *path) {
    const char *name = 0;
    u32 parent = 0, length = 0, code;
    if (!w.open) return XO_FATXW_NOT_OPEN;
    if (st.open) return XO_FATXW_BUSY;
    if (!path) return XO_FATXW_BAD_NAME;
    if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* Never XENONOS itself. */
    return delete_named(parent, name, length);
}

/* ---- A folder and everything in it (M110, the user's decision)
 *
 * Read and checked whole first, nothing written if anything is wrong; then
 * one entry at a time, each as xo_fatxw_delete does it (marked, then given
 * back unless another entry starts on its chain): the first entry of the
 * folder, or of the first folder that is not empty below it; the folder
 * itself last. Stopped or cut between two, what is left is whole. */
#define TREE_DEPTH 8u                       /* Levels below the folder. */
#define TREE_FOLDERS 256u
#define TREE_ENTRIES 16384u

static struct {
    u32 cluster[TREE_FOLDERS], depth[TREE_FOLDERS];
} tree;

/* Every entry below the folder at `folder`: its name's length and place,
 * a file's chain as long as its size says, each folder seen once (no loop,
 * no two entries for one folder), TREE_DEPTH levels at most. */
static u32 survey(u32 folder, u32 *files, u32 *folders, u32 *kilobytes) {
    u32 known = 1, examined = 0, cluster_bytes = w.per_cluster * SECTOR, code;
    tree.cluster[0] = folder;
    tree.depth[0] = 0;
    *files = *folders = *kilobytes = 0;
    for (u32 k = 0; k < known; ++k) {
        u32 cluster = tree.cluster[k], end = 0;
        for (u32 steps = 0; cluster && !end; ++steps) {
            if (steps > w.clusters || cluster < 1u || cluster > w.clusters) return XO_FATXW_BAD_CHAIN;
            for (u32 s = 0; s < w.per_cluster && !end; ++s) {
                if (get(cluster_sector(cluster) + s, w.fresh)) return XO_FATXW_READ_ERROR;
                for (u32 at = 0; at < SECTOR && !end; at += ENTRY) {
                    const u8 *p = w.fresh + at;
                    if (p[0] == 0u || p[0] == 0xffu) {
                        end = 1;
                        continue;
                    }
                    if (p[0] == 0xe5u) continue;
                    if (++examined > TREE_ENTRIES) return XO_FATXW_TOO_MANY;
                    u32 place = be32(p + 0x2c), size = be32(p + 0x30), count = 0;
                    if (p[0] > NAME_MOST || place > w.clusters) return XO_FATXW_BAD_CHAIN;
                    if (p[1] & FOLDER_BIT) {
                        if (!place) return XO_FATXW_BAD_CHAIN;
                        for (u32 i = 0; i < known; ++i)
                            if (tree.cluster[i] == place) return XO_FATXW_BAD_CHAIN;   /* A loop. */
                        if (known == TREE_FOLDERS || tree.depth[k] + 1u >= TREE_DEPTH) return XO_FATXW_TOO_MANY;
                        tree.cluster[known] = place;
                        tree.depth[known++] = tree.depth[k] + 1u;
                        ++*folders;
                    } else {
                        u32 most = size / cluster_bytes + (size % cluster_bytes != 0u);
                        if (place && (code = chain_count(place, most, &count)) != XO_FATXW_OK) return code;
                        if (place ? count != most : size != 0u) return XO_FATXW_BAD_CHAIN;
                        ++*files;
                        *kilobytes += size / 1024u + (size % 1024u != 0u);
                    }
                }
            }
            if (!end) {
                cluster = next(cluster);
                if (cluster == BAD) return XO_FATXW_BAD_CHAIN;
            }
        }
    }
    return XO_FATXW_OK;
}

/* The first live entry of a folder: its name, whether it is a folder, its
 * first cluster; *length 0 when there is none. */
static u32 first_live(u32 folder, char *name, u32 *length, u32 *is_folder, u32 *place) {
    u32 cluster = folder;
    *length = 0;
    for (u32 steps = 0; cluster; ++steps) {
        if (steps > w.clusters || cluster < 1u || cluster > w.clusters) return XO_FATXW_BAD_CHAIN;
        for (u32 s = 0; s < w.per_cluster; ++s) {
            if (get(cluster_sector(cluster) + s, w.fresh)) return XO_FATXW_READ_ERROR;
            for (u32 at = 0; at < SECTOR; at += ENTRY) {
                const u8 *p = w.fresh + at;
                if (p[0] == 0u || p[0] == 0xffu) return XO_FATXW_OK;
                if (p[0] == 0xe5u) continue;
                if (p[0] > NAME_MOST) return XO_FATXW_BAD_CHAIN;
                *length = p[0];
                for (u32 i = 0; i < *length; ++i) name[i] = (char)p[2u + i];
                *is_folder = (p[1] & FOLDER_BIT) != 0;
                *place = be32(p + 0x2c);
                return XO_FATXW_OK;
            }
        }
        cluster = next(cluster);
        if (cluster == BAD) return XO_FATXW_BAD_CHAIN;
    }
    return XO_FATXW_OK;
}

u32 xo_fatxw_survey(const char *path, u32 *files, u32 *folders, u32 *kilobytes) {
    const char *name = 0;
    u32 parent = 0, length = 0, code;
    struct found f;
    if (!files || !folders || !kilobytes) return XO_FATXW_BAD_NAME;
    *files = *folders = *kilobytes = 0;
    if (!w.open) return XO_FATXW_NOT_OPEN;
    if (st.open) return XO_FATXW_BUSY;
    if (!path) return XO_FATXW_BAD_NAME;
    if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* Not XENONOS (M110). */
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!f.here) return XO_FATXW_NOT_FOUND;
    if (!f.folder) return XO_FATXW_NOT_FOLDER;
    if (!f.cluster) return XO_FATXW_BAD_CHAIN;
    return survey(f.cluster, files, folders, kilobytes);
}

u32 xo_fatxw_delete_tree(const char *path, xo_fatxw_tick tick, u32 *deleted) {
    const char *name = 0;
    u32 parent = 0, length = 0, files = 0, folders = 0, kilobytes = 0, done = 0, code;
    struct found f;
    if (deleted) *deleted = 0;
    if (!w.open) return XO_FATXW_NOT_OPEN;
    if (st.open) return XO_FATXW_BUSY;
    if (!path) return XO_FATXW_BAD_NAME;
    if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* XENONOS: never (M110). */
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!f.here) return XO_FATXW_NOT_FOUND;
    if (!f.folder) return XO_FATXW_NOT_FOLDER;
    if (!f.cluster) return XO_FATXW_BAD_CHAIN;
    /* 1. Everything below, read and checked: anything wrong, nothing written. */
    if ((code = survey(f.cluster, &files, &folders, &kilobytes)) != XO_FATXW_OK) return code;   /* First. */
    u32 total = files + folders + 1u;
    /* 2. One entry at a time, a file or an empty folder, going down through
     * the first folder that is not empty. */
    for (u32 rounds = 0; rounds < total; ++rounds) {
        char entry[NAME_MOST];
        u32 at = f.cluster, depth = 0, entry_length = 0, is_folder = 0, place = 0;
        for (;;) {
            if ((code = first_live(at, entry, &entry_length, &is_folder, &place)) != XO_FATXW_OK) return code;
            if (!entry_length || !is_folder) break;
            if ((code = empty(place)) == XO_FATXW_OK) break;                /* An empty folder: deleted itself. */
            if (code != XO_FATXW_NOT_EMPTY) return code;
            if (++depth >= TREE_DEPTH) return XO_FATXW_TOO_MANY;
            at = place;
        }
        if (!entry_length) break;                                           /* Nothing left below. */
        if ((code = delete_named(at, entry, entry_length)) != XO_FATXW_OK) return code;
        if (deleted) *deleted = ++done;
        if (tick && tick(done, total)) return XO_FATXW_STOPPED;            /* B, between two. */
    }
    /* 3. The folder, empty now, last. */
    code = delete_named(parent, name, length);
    if (code == XO_FATXW_OK) {
        if (deleted) *deleted = ++done;
        if (tick) tick(done, total);
    }
    return code;
}

u32 xo_fatxw_move(const char *path, const char *folder_path) {
    const char *name = 0, *folder_name = 0;
    u32 parent = 0, length = 0, folder_parent = 0, folder_length = 0, code;
    u8 entry[ENTRY];
    struct found f, d, there;
    if (!w.open) return XO_FATXW_NOT_OPEN;
    if (st.open) return XO_FATXW_BUSY;
    if (!path || !folder_path) return XO_FATXW_BAD_NAME;
    if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!f.here) return XO_FATXW_NOT_FOUND;
    if (f.folder) return XO_FATXW_IS_FOLDER;                /* Files only. */
    if ((code = resolve(folder_path, 1, &folder_parent, &folder_name, &folder_length)) != XO_FATXW_OK) return code;
    if ((code = scan(folder_parent, folder_name, folder_length, &d)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!d.here) return XO_FATXW_NOT_FOUND;
    if (!d.folder || d.cluster < 1u || d.cluster > w.clusters) return XO_FATXW_NOT_FOLDER;
    if ((code = scan(d.cluster, name, length, &there)) != XO_FATXW_OK) return code;
    if (there.here) return XO_FATXW_EXISTS;                 /* Its own folder too. */
    if (!w.slot_set) return XO_FATXW_FOLDER_FULL;
    u32 slot_sector = w.slot_sector, slot_offset = w.slot_offset;
    if (get(f.sector, w.fresh)) return XO_FATXW_READ_ERROR;
    for (u32 i = 0; i < ENTRY; ++i) entry[i] = w.fresh[f.offset + i];
    /* 1. The new entry, the same 64 bytes, in the folder it goes to. */
    if (get(slot_sector, w.fresh)) return XO_FATXW_READ_ERROR;
    if (!vacant(w.fresh[slot_offset])) return XO_FATXW_CHANGED;
    for (u32 i = 0; i < ENTRY; ++i) w.fresh[slot_offset + i] = entry[i];
    w.slot_set = 1;
    w.slot_sector = slot_sector;
    w.slot_offset = slot_offset;
    code = put(slot_sector, w.fresh);
    w.slot_set = 0;
    if (code != XO_FATXW_OK) return code;
    /* 2. The old one marked deleted. Cut between the two, both stand: the
     * file shows twice, and deleting one gives nothing back (references). */
    if ((code = mark_deleted(f.sector, f.offset)) != XO_FATXW_OK) return code;
    /* 3. Found again where it went, and no longer where it was. */
    if ((code = scan(d.cluster, name, length, &there)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!there.here || there.cluster != f.cluster) return XO_FATXW_WRITE_ERROR;
    if ((code = scan(parent, name, length, &there)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    return there.here ? XO_FATXW_WRITE_ERROR : XO_FATXW_OK;
}

/* ---- Renaming inside XENONOS (M109, the user's decision)
 *
 * The entry's length and name, in place: one sector written, nothing else
 * in it changes. Cut by the power, the entry has its old name or its new
 * one. Never XENONOS itself, never anything outside it. */
u32 xo_fatxw_rename(const char *path, const char *new_name) {
    const char *name = 0;
    u32 parent = 0, length = 0, fresh = 0, code;
    struct found f, other;
    if (!w.open) return XO_FATXW_NOT_OPEN;
    if (st.open) return XO_FATXW_BUSY;
    if (!path || !new_name) return XO_FATXW_BAD_NAME;
    while (new_name[fresh] && fresh <= NAME_MOST) ++fresh;
    if (!good_name(new_name, fresh)) return XO_FATXW_BAD_NAME;          /* Too long too, or a folder's path. */
    if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* XENONOS: never (M109). */
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!f.here) return XO_FATXW_NOT_FOUND;
    if ((code = scan(parent, new_name, fresh, &other)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    /* Another entry by that name (the case aside); the same one: its case changes. */
    if (other.here && (other.sector != f.sector || other.offset != f.offset)) return XO_FATXW_EXISTS;
    if (get(f.sector, w.fresh)) return XO_FATXW_READ_ERROR;
    u8 *p = w.fresh + f.offset;
    if (p[0] != length || !same(p + 2, name, length) || be32(p + 0x2c) != f.cluster) return XO_FATXW_CHANGED;
    u32 unchanged = p[0] == fresh;
    for (u32 i = 0; i < fresh && unchanged; ++i) unchanged = p[2u + i] == (u8)new_name[i];
    if (unchanged) return XO_FATXW_OK;                                  /* Nothing to write. */
    /* 1. Its length and its name, the rest of the 42 bytes 0xff: nothing else. */
    p[0] = (u8)fresh;
    for (u32 i = 0; i < NAME_MOST; ++i) p[2u + i] = i < fresh ? (u8)new_name[i] : 0xffu;
    w.slot_set = 1;
    w.slot_sector = f.sector;
    w.slot_offset = f.offset;
    code = put(f.sector, w.fresh);
    w.slot_set = 0;
    if (code != XO_FATXW_OK) return code;
    /* 2. Found again by its new name, the same entry and chain; no longer by the old one. */
    if ((code = scan(parent, new_name, fresh, &other)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    if (!other.here || other.sector != f.sector || other.offset != f.offset || other.cluster != f.cluster
        || other.folder != f.folder || other.size != f.size)
        return XO_FATXW_WRITE_ERROR;
    if (length == fresh && same((const u8 *)name, new_name, length)) return XO_FATXW_OK;   /* Its case only. */
    if ((code = scan(parent, name, length, &other)) != XO_FATXW_OK) return code;
    w.slot_set = 0;
    return other.here ? XO_FATXW_WRITE_ERROR : XO_FATXW_OK;
}

void xo_fatxw_bulk(xo_fatxw_read_many read_many, xo_fatxw_write_many write_many) {
    w.read_many = w.open ? read_many : 0;
    w.write_many = w.open ? write_many : 0;
}

u32 xo_fatxw_begin(const char *path, u32 stamp) {
    const char *name = 0;
    u32 parent = 0, length = 0, code;
    struct found f;
    if (!w.open) return XO_FATXW_NOT_OPEN;
    if (st.open) return XO_FATXW_BUSY;
    if (!path) return XO_FATXW_BAD_NAME;
    if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;
    if ((code = scan(parent, name, length, &f)) != XO_FATXW_OK) return code;
    if (f.here) return XO_FATXW_EXISTS;
    if (!w.slot_set) return XO_FATXW_FOLDER_FULL;
    st.slot_sector = w.slot_sector;
    st.slot_offset = w.slot_offset;
    w.slot_set = 0;                         /* Not written before _end. */
    for (u32 i = 0; i < length; ++i) st.name[i] = name[i];
    st.length = length;
    st.parent = parent;
    st.stamp = stamp;
    st.size = st.first = st.last = st.runs = st.broken = st.short_seen = 0;
    st.cursor = 1;
    st.cached = BAD;
    st.open = 1;
    return XO_FATXW_OK;
}

/* The next free cluster from the cursor, the table read as it goes. */
static u32 next_free(u32 *found) {
    for (u32 c = st.cursor; c <= w.clusters; ++c) {
        u32 number = table_sector(c);
        if (number != st.cached) {
            st.cached = BAD;
            if (get(number, st.table)) return XO_FATXW_READ_ERROR;
            st.cached = number;
        }
        if (table_value(st.table, c) == 0u) {
            *found = c;
            return XO_FATXW_OK;
        }
    }
    return XO_FATXW_NO_SPACE;
}

static u32 take_one(u32 c) {
    if (st.runs && c == st.run_first[st.runs - 1u] + st.run_count[st.runs - 1u]) {
        ++st.run_count[st.runs - 1u];
        return XO_FATXW_OK;
    }
    if (st.runs == RUNS_MOST) return XO_FATXW_SCATTERED;
    st.run_first[st.runs] = c;
    st.run_count[st.runs] = 1;
    ++st.runs;
    return XO_FATXW_OK;
}

/* `c` marked the end of the chain, and the cluster before it linked to it:
 * each entry read again just before (still free; still the end, ours). */
static u32 chain_to(u32 c) {
    u32 code, number = table_sector(c), before = st.last ? table_sector(st.last) : BAD;
    if (get(number, w.fresh)) return XO_FATXW_READ_ERROR;
    if (table_value(w.fresh, c) != 0u) return XO_FATXW_CHANGED;
    table_set(w.fresh, c, last_mark());
    if (before == number) {
        if (table_value(w.fresh, st.last) != last_mark()) return XO_FATXW_CHANGED;
        table_set(w.fresh, st.last, c);
    }
    st.cached = BAD;
    if ((code = put(number, w.fresh)) != XO_FATXW_OK) return code;
    if (st.last && before != number) {
        if (get(before, w.fresh)) return XO_FATXW_READ_ERROR;
        if (table_value(w.fresh, st.last) != last_mark()) return XO_FATXW_CHANGED;
        table_set(w.fresh, st.last, c);
        if ((code = put(before, w.fresh)) != XO_FATXW_OK) return code;
    }
    return XO_FATXW_OK;
}

u32 xo_fatxw_append(const u8 *data, u32 bytes) {
    u32 code, cluster_bytes = w.per_cluster * SECTOR;
    if (!st.open) return XO_FATXW_NOT_OPEN;
    if (st.broken) return XO_FATXW_BAD_CHUNK;
    if (!bytes) return XO_FATXW_OK;
    if (!data || st.short_seen) {           /* Only the last piece may end inside a cluster. */
        st.broken = 1;
        return XO_FATXW_BAD_CHUNK;
    }
    if (bytes > 0xffffffffu - st.size) {
        st.broken = 1;
        return XO_FATXW_TOO_LARGE;
    }
    for (u32 done = 0; done < bytes;) {
        u32 c = 0, part = bytes - done < cluster_bytes ? bytes - done : cluster_bytes;
        if (part < cluster_bytes) st.short_seen = 1;
        if ((code = next_free(&c)) != XO_FATXW_OK || (code = take_one(c)) != XO_FATXW_OK) {
            st.broken = 1;
            return code;
        }
        if (part == cluster_bytes && w.write_many && w.read_many) {         /* M94. */
            if ((code = put_cluster(c, data + done)) != XO_FATXW_OK) {
                st.broken = 1;
                return code;
            }
        }
        for (u32 s = 0; s < w.per_cluster && !(part == cluster_bytes && w.write_many && w.read_many); ++s) {
            for (u32 b = 0; b < SECTOR; ++b)
                w.fresh[b] = s * SECTOR + b < part ? data[done + s * SECTOR + b] : 0u;
            if ((code = put_fresh(cluster_sector(c) + s, w.fresh)) != XO_FATXW_OK) {
                st.broken = 1;
                return code;
            }
        }
        if ((code = chain_to(c)) != XO_FATXW_OK) {
            st.broken = 1;
            return code;
        }
        if (!st.first) st.first = c;
        st.last = c;
        st.cursor = c + 1u;
        st.size += part;
        done += part;
    }
    return XO_FATXW_OK;
}

u32 xo_fatxw_end(void) {
    u32 code;
    struct found f;
    if (!st.open) return XO_FATXW_NOT_OPEN;
    if (st.broken) return XO_FATXW_BAD_CHUNK;
    if (get(st.slot_sector, w.fresh)) return XO_FATXW_READ_ERROR;
    u8 *p = w.fresh + st.slot_offset;
    if (!vacant(p[0])) {
        st.broken = 1;
        return XO_FATXW_CHANGED;
    }
    p[0] = (u8)st.length;
    p[1] = 0u;
    for (u32 i = 0; i < NAME_MOST; ++i) p[2u + i] = i < st.length ? (u8)st.name[i] : 0xffu;
    set_be32(p + 0x2c, st.first);
    set_be32(p + 0x30, st.size);
    set_be32(p + 0x34, st.stamp);           /* Made, */
    set_be32(p + 0x38, st.stamp);           /* written, */
    set_be32(p + 0x3c, st.stamp);           /* opened. */
    w.slot_set = 1;
    w.slot_sector = st.slot_sector;
    w.slot_offset = st.slot_offset;
    code = put(st.slot_sector, w.fresh);
    w.slot_set = 0;
    if (code == XO_FATXW_OK) code = scan(st.parent, st.name, st.length, &f);
    w.slot_set = 0;
    if (code == XO_FATXW_OK && (!f.here || f.folder || f.cluster != st.first)) code = XO_FATXW_WRITE_ERROR;
    if (code != XO_FATXW_OK) {
        st.broken = 1;
        return code;
    }
    st.open = 0;
    st.runs = 0;
    return XO_FATXW_OK;
}

/* Every cluster the file took given back to the table, unless an entry
 * already stands in its place: then nothing is given back. */
static u32 give_back(void) {
    u32 code;
    if (get(st.slot_sector, w.fresh)) return XO_FATXW_READ_ERROR;
    if (!vacant(w.fresh[st.slot_offset])) return XO_FATXW_CHANGED;
    for (u32 r = 0; r < st.runs; ++r) {
        for (u32 k = 0; k < st.run_count[r];) {
            u32 number = table_sector(st.run_first[r] + k), changed = 0;
            if (get(number, w.fresh)) return XO_FATXW_READ_ERROR;
            for (; k < st.run_count[r] && table_sector(st.run_first[r] + k) == number; ++k) {
                u32 c = st.run_first[r] + k, value = table_value(w.fresh, c);
                if (!value) continue;                               /* Not marked yet. */
                if (value != last_mark() && !owned(value)) return XO_FATXW_CHANGED;
                table_set(w.fresh, c, 0u);
                changed = 1;
            }
            if (changed && (code = put(number, w.fresh)) != XO_FATXW_OK) return code;
        }
    }
    return XO_FATXW_OK;
}

u32 xo_fatxw_abandon(void) {
    if (!st.open) return XO_FATXW_OK;
    u32 code = give_back();
    st.open = 0;
    st.runs = 0;
    st.cached = BAD;
    return code;
}
