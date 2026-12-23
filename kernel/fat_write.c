#include "fat_write.h"

/* See include/fat_write.h. Written from Microsoft's FAT specification (2000): the boot sector's fields, the
 * table of 28-bit entries (their top 4 bits kept as they are), directory entries of 32 bytes, long names in
 * pieces of 13 UCS-2 characters before their short entry, with its checksum. Everything read from the key is
 * checked before it is used as a sector number or a length. Thread 0's stack is small (64 KiB): nothing here calls
 * itself, and the sectors live in static buffers (one operation at a time, thread 0 only). */

#define SECTOR 512u
#define EOC 0x0fffffffu
#define FREE 0u
#define DIR_LOOP 65536u                         /* A folder holds 65536 entries at most. */
#define SLOTS_MOST 21u                          /* 20 pieces of a long name (255 characters) and the short entry. */
#define TREE_DEPTH 8u
#define TREE_FOLDERS 256u
#define TREE_ENTRIES 16384u
#define TREE_FIRSTS 2048u                       /* V1.42.0: a folder's entries compared with each other. */

static struct {
    xo_fatw_read read;
    xo_fatw_write write;
    xo_fatw_read_many read_many;
    xo_fatw_write_many write_many;
    xo_fatw_sync sync;
    u32 dirty;                                  /* Written by runs, maybe still in the key's cache. */
    u32 open, start, total, fat_lba, fat_sectors, fats, data_lba, spc, clusters, root, fsinfo, hint;
    int taken;                                  /* Clusters taken (given back: fewer) since FSInfo was written. */
} v;

/* sec: the table and the entries being changed; back: the fence's reads; dir: a folder's sector being walked,
 * or a sector being made. */
static u8 sec[SECTOR], back[SECTOR], dir[SECTOR];
static const u8 blank[SECTOR];
static u32 fsinfo_read(void);

/* ---- little helpers ---- */
static u32 le16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 le32(const u8 *p) { return le16(p) | (le16(p + 2) << 16); }
static void put16(u8 *p, u32 x) { p[0] = (u8)x; p[1] = (u8)(x >> 8); }
static void put32(u8 *p, u32 x) { put16(p, x); put16(p + 2, x >> 16); }
static u32 upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }
static u32 length(const char *s) { u32 n = 0; while (s && s[n]) ++n; return n; }
static void copy_bytes(u8 *out, const u8 *in, u32 n) { for (u32 i = 0; i < n; ++i) out[i] = in[i]; }

static u32 same(const char *a, const char *b) {
    u32 k = 0;
    for (; a[k] && b[k]; ++k)
        if (upper((u8)a[k]) != upper((u8)b[k])) return 0;
    return !a[k] && !b[k];
}

static u32 ends_with_sav(const char *name) {
    u32 n = length(name);
    return n >= 4u && name[n - 4u] == '.' && upper((u8)name[n - 3u]) == 'S' && upper((u8)name[n - 2u]) == 'A'
           && upper((u8)name[n - 1u]) == 'V';
}

/* ---- what is never touched ---- */
static const char *const kept_root[] = {"XENON.ELF", "NOYAU.ELF", "FREEMYXE.INI", "BADUPDATEPAYLOAD", "CONTENT",
                                        "SYSTEM VOLUME INFORMATION"};

/* V1.87.0 (the user's "mettre à jour XenonOS via internet"): while a signed update's kernel is written
 * (xo_disk_key_new_kernel, kernel/disk.c), and only then, NOYAU.ELF at the top is not protected. */
static u32 kernel_open;
void xo_fatw_kernel_open(u32 open) { kernel_open = open != 0u; }

static u32 is_the_kernel(const char *path) {
    static const char kernel[] = "NOYAU.ELF";
    u32 i = 0, k = 0;
    while (path[i] == '/') ++i;
    for (; kernel[k]; ++k, ++i) {
        u32 c = (u8)path[i];
        if ((c >= 'a' && c <= 'z' ? c - 32u : c) != (u8)kernel[k]) return 0;
    }
    return !path[i];
}

/* The first name of `path` and the last: whether either is one that is never touched. */
u32 xo_fatw_protected(const char *path) {
    char first[XO_FATW_NAME], last[XO_FATW_NAME];
    u32 i = 0, n = 0;
    if (!path) return 1;
    if (kernel_open && is_the_kernel(path)) return 0;
    while (path[i] == '/') ++i;
    while (path[i] && path[i] != '/') {
        if (n + 1u >= XO_FATW_NAME) return 1;   /* Too long to be judged: refused. */
        first[n++] = path[i++];
    }
    first[n] = 0;
    for (u32 k = 0; k < sizeof(kept_root) / sizeof(kept_root[0]); ++k)
        if (same(first, kept_root[k])) return 1;
    u32 end = length(path);
    while (end && path[end - 1u] == '/') --end;
    u32 begin = end;
    while (begin && path[begin - 1u] != '/') --begin;
    if (end - begin >= XO_FATW_NAME) return 1;
    for (n = 0; begin + n < end; ++n) last[n] = path[begin + n];
    last[n] = 0;
    return ends_with_sav(last);
}

u32 xo_fatw_name_valid(const char *name) {
    u32 n = length(name);
    if (!n || n >= XO_FATW_NAME || name[n - 1u] == '.' || name[n - 1u] == ' ') return 0;
    for (u32 i = 0; i < n; ++i) {
        u32 c = (u8)name[i];
        if (c < 0x20u || c > 0x7eu || c == '"' || c == '*' || c == '/' || c == ':' || c == '<' || c == '>'
            || c == '?' || c == '\\' || c == '|')
            return 0;
    }
    return 1;
}

/* ---- the volume ---- */
static u32 valid(u32 cluster) { return cluster >= 2u && cluster < v.clusters + 2u; }
static u32 cluster_lba(u32 cluster) { return v.data_lba + (cluster - 2u) * v.spc; }

static u32 parse(const u8 *b, u32 lba, u32 sectors) {
    if (b[510] != 0x55u || b[511] != 0xaau || (b[0] != 0xebu && b[0] != 0xe9u)) return 0;
    u32 spc = b[13], reserved = le16(b + 14), fats = b[16], fat_sectors = le32(b + 36), total = le32(b + 32);
    if (le16(b + 11) != SECTOR || !spc || (spc & (spc - 1u)) || spc > 128u || !reserved || fats < 1u || fats > 2u)
        return 0;
    if (le16(b + 17) || le16(b + 22) || !fat_sectors || fat_sectors > 0x00400000u) return 0;    /* Not FAT32. */
    if (le16(b + 40) & 0x80u) return 0;         /* One table only in use: never written by this writer. */
    u32 system = reserved + fats * fat_sectors;
    if (total <= system || lba + total < lba || lba + total > sectors) return 0;
    u32 clusters = (total - system) / spc;
    if (clusters < 65525u || clusters + 2u > fat_sectors * (SECTOR / 4u)) return 0;
    u32 root = le32(b + 44);
    if (root < 2u || root >= clusters + 2u) return 0;
    v.start = lba;
    v.total = total;
    v.fat_lba = lba + reserved;
    v.fat_sectors = fat_sectors;
    v.fats = fats;
    v.data_lba = lba + system;
    v.spc = spc;
    v.clusters = clusters;
    v.root = root;
    u32 info = le16(b + 48);
    v.fsinfo = info && info < reserved ? lba + info : 0;
    return 1;
}

u32 xo_fatw_open(xo_fatw_read read, xo_fatw_write write, u32 sectors) {
    v.open = 0;
    v.read_many = 0;
    v.write_many = 0;
    v.sync = 0;
    v.dirty = 0;
    v.taken = 0;
    if (!read || !write || !sectors) return XO_FATXW_NO_PARTITION;
    v.read = read;
    v.write = write;
    if (read(0, sec)) return XO_FATXW_READ_ERROR;
    if (!parse(sec, 0, sectors)) {
        if (sec[510] != 0x55u || sec[511] != 0xaau) return XO_FATXW_NO_PARTITION;
        u32 start = 0;
        for (u32 i = 0; i < 4u && !start; ++i) {
            u32 kind = sec[446u + i * 16u + 4u];
            if (kind == 0x0bu || kind == 0x0cu) start = le32(sec + 446u + i * 16u + 8u);
        }
        if (!start || start >= sectors) return XO_FATXW_NO_PARTITION;
        if (read(start, sec)) return XO_FATXW_READ_ERROR;
        if (!parse(sec, start, sectors)) return XO_FATXW_BAD_GEOMETRY;
    }
    v.hint = 2;
    if (fsinfo_read() && le32(sec + 492) >= 2u && le32(sec + 492) < v.clusters + 2u) v.hint = le32(sec + 492);
    v.open = 1;
    return XO_FATXW_OK;
}

void xo_fatw_bulk(xo_fatw_read_many read_many, xo_fatw_write_many write_many, xo_fatw_sync sync) {
    v.read_many = read_many;
    v.write_many = write_many;
    v.sync = sync;
}

/* What the runs wrote, out of the key's cache (V1.31.1): before anything points at it. */
static u32 flush(void) {
    if (!v.dirty) return XO_FATXW_OK;
    v.dirty = 0;
    return v.sync && v.sync() ? XO_FATXW_WRITE_ERROR : XO_FATXW_OK;
}

u32 xo_fatw_cluster_bytes(void) { return v.open ? v.spc * SECTOR : 0u; }

/* ---- the fence: one sector, only bytes [lo, hi) may change, or (`map`, the table only) the 4-byte entries
 * whose bits are set; read again before, read back after. `cached` (V1.31.1, the table's sectors for a piece):
 * written by the run hook, left in the key's cache until flush() ---- */
static u32 fence(u32 lba, const u8 *data, u32 lo, u32 hi, const u32 *map, u32 cached) {
    u32 table = lba >= v.fat_lba && lba < v.fat_lba + v.fats * v.fat_sectors;
    u32 info = !map && v.fsinfo && lba == v.fsinfo && lo >= 488u && hi <= 496u;
    u32 area = !map && lba >= v.data_lba && lba < v.start + v.total;
    if (!(table || info || area) || lo > hi || hi > SECTOR) return XO_FATXW_FENCE;
    if (v.read(lba, back)) return XO_FATXW_READ_ERROR;
    for (u32 i = 0; i < SECTOR; ++i) {
        u32 may = map ? (map[i / 128u] >> (i / 4u % 32u)) & 1u : i >= lo && i < hi;
        if (!may && back[i] != data[i]) return XO_FATXW_FENCE;
    }
    if (cached && v.write_many) {
        if (v.write_many(lba, 1, data)) return XO_FATXW_WRITE_ERROR;
        v.dirty = 1;
    } else if (v.write(lba, data)) {
        return XO_FATXW_WRITE_ERROR;
    }
    if (v.read(lba, back)) return XO_FATXW_READ_ERROR;
    for (u32 i = 0; i < SECTOR; ++i)
        if (back[i] != data[i]) return XO_FATXW_WRITE_ERROR;
    return XO_FATXW_OK;
}

static u32 fenced(u32 lba, const u8 *data, u32 lo, u32 hi) { return fence(lba, data, lo, hi, 0, 0); }

/* ---- the table ---- */
static u32 fat_get(u32 cluster, u32 *value) {
    if (!valid(cluster)) return XO_FATXW_BAD_CHAIN;
    if (v.read(v.fat_lba + cluster / (SECTOR / 4u), sec)) return XO_FATXW_READ_ERROR;
    *value = le32(sec + (cluster % (SECTOR / 4u)) * 4u) & 0x0fffffffu;
    return XO_FATXW_OK;
}

/* Every copy of the table; the entry's top 4 bits as they are. */
static u32 fat_set(u32 cluster, u32 value) {
    if (!valid(cluster)) return XO_FATXW_BAD_CHAIN;
    u32 at = (cluster % (SECTOR / 4u)) * 4u;
    for (u32 copy = 0; copy < v.fats; ++copy) {
        u32 lba = v.fat_lba + copy * v.fat_sectors + cluster / (SECTOR / 4u);
        if (v.read(lba, sec)) return XO_FATXW_READ_ERROR;
        put32(sec + at, (le32(sec + at) & 0xf0000000u) | (value & 0x0fffffffu));
        u32 code = fenced(lba, sec, at, at + 4u);
        if (code) return code;
    }
    return XO_FATXW_OK;
}

/* FSInfo, when it is there and says something: its free count moved by what was taken, its next free cluster
 * where the next search starts. Once at the end of each operation; a hint only, never needed. */
static u32 fsinfo_read(void) {
    return v.fsinfo && !v.read(v.fsinfo, sec) && le32(sec) == 0x41615252u && le32(sec + 484) == 0x61417272u
           && le32(sec + 508) == 0xaa550000u;
}

static void settle(void) {
    int taken = v.taken;
    v.taken = 0;
    if (!v.open || !taken || !fsinfo_read()) return;                /* Nothing taken nor given back: untouched. */
    u32 free_count = le32(sec + 488);
    if (free_count != 0xffffffffu) {
        u32 after = free_count - (u32)taken;    /* Unsigned: what was given back adds. */
        free_count = (taken > 0 && free_count < (u32)taken) || after > v.clusters ? 0xffffffffu : after;
    }
    put32(sec + 488, free_count);
    put32(sec + 492, v.hint);
    fenced(v.fsinfo, sec, 488u, 496u);
}

/* A free cluster, from the last place one was found, each sector of the table read once (`scan`), the entry
 * read again just before it is taken; marked the end of a chain. */
static u8 scan[SECTOR];
static u32 take(u32 *out) {
    u32 value = 0, held = 0xffffffffu;
    for (u32 tried = 0; tried < v.clusters; ++tried) {
        u32 c = v.hint + tried;
        if (c >= v.clusters + 2u) c -= v.clusters;
        u32 lba = v.fat_lba + c / (SECTOR / 4u);
        if (lba != held) {
            if (v.read(lba, scan)) return XO_FATXW_READ_ERROR;
            held = lba;
        }
        if (le32(scan + (c % (SECTOR / 4u)) * 4u) & 0x0fffffffu) continue;
        u32 code = fat_get(c, &value);
        if (code) return code;
        if (value != FREE) continue;
        code = fat_set(c, EOC);
        if (code) return code;
        v.hint = c + 1u < v.clusters + 2u ? c + 1u : 2u;
        v.taken++;
        *out = c;
        return XO_FATXW_OK;
    }
    return XO_FATXW_NO_SPACE;
}

static u32 untake(u32 cluster) {
    u32 code = fat_set(cluster, FREE);
    if (!code) v.taken--;
    return code;
}

/* V1.31.1: `n` free clusters (XO_FATW_BATCH at most) from the last place one was found, each sector of the table
 * read once; nothing written yet. */
static u32 got[XO_FATW_BATCH], to[XO_FATW_BATCH + 1u], from[XO_FATW_BATCH + 1u], at_entry[XO_FATW_BATCH + 1u];
static u32 take_many(u32 n) {
    u32 held = 0xffffffffu, found = 0;
    for (u32 tried = 0; tried < v.clusters && found < n; ++tried) {
        u32 c = v.hint + tried;
        if (c >= v.clusters + 2u) c -= v.clusters;
        u32 lba = v.fat_lba + c / (SECTOR / 4u);
        if (lba != held) {
            if (v.read(lba, scan)) return XO_FATXW_READ_ERROR;
            held = lba;
        }
        if (!(le32(scan + (c % (SECTOR / 4u)) * 4u) & 0x0fffffffu)) got[found++] = c;
    }
    return found == n ? XO_FATXW_OK : XO_FATXW_NO_SPACE;
}

/* V1.31.1: `n` entries of the table at once: at_entry[i] becomes to[i], each read as from[i] just before (a
 * cluster taken meanwhile: refused); those of one sector together, every copy, each sector through the fence
 * by entry, left in the key's cache. `lenient`: an entry not as expected is left as it is (giving back). */
static u32 table_batch(u32 n, u32 lenient) {
    for (u32 i = 0; i < n;) {
        u32 s = at_entry[i] / (SECTOR / 4u), j = i;
        while (j < n && at_entry[j] / (SECTOR / 4u) == s) ++j;
        u32 map[4] = {0, 0, 0, 0};               /* The entries the first copy takes: the others take the same. */
        for (u32 copy = 0; copy < v.fats; copy++) {
            u32 lba = v.fat_lba + copy * v.fat_sectors + s;
            if (v.read(lba, sec)) return XO_FATXW_READ_ERROR;
            for (u32 k = i; k < j; ++k) {
                u32 e = at_entry[k] % (SECTOR / 4u), was = le32(sec + e * 4u);
                if (!valid(at_entry[k])) return XO_FATXW_BAD_CHAIN;
                if (copy == 0 && (was & 0x0fffffffu) != from[k]) {
                    if (!lenient) return XO_FATXW_CHANGED;
                    continue;
                }
                if (copy && !((map[e / 32u] >> (e % 32u)) & 1u)) continue;
                put32(sec + e * 4u, (was & 0xf0000000u) | (to[k] & 0x0fffffffu));
                map[e / 32u] |= 1u << (e % 32u);
            }
            u32 code = fence(lba, sec, 0, 0, map, 1);
            if (code) return code;
        }
        i = j;
    }
    return XO_FATXW_OK;
}

/* A chain: its clusters valid, no loop, their number. */
static u32 chain_count(u32 first, u32 *count) {
    u32 c = first, n = 0, next = 0;
    *count = 0;
    if (!first) return XO_FATXW_OK;
    while (1) {
        if (!valid(c) || ++n > v.clusters) return XO_FATXW_BAD_CHAIN;
        u32 code = fat_get(c, &next);
        if (code) return code;
        if (next >= 0x0ffffff8u) break;
        if (!valid(next)) return XO_FATXW_BAD_CHAIN;
        c = next;
    }
    *count = n;
    return XO_FATXW_OK;
}

/* A chain given back to the table. V1.47.0 (lot 5 of the review of 10 December 2026): by sectors of the table,
 * XO_FATW_BATCH clusters at a time, as they are taken since V1.31.1 (table_batch: each entry read again just
 * before, each sector through the fence by entry, every copy), then out of the key's cache. Until now one by
 * one: for each cluster the table's sector read, and for each copy read, written and read back, so that a
 * deleted file of a gibibyte stood the screen still for minutes. The chain is followed in the table's sectors
 * as they are before the batch is written: a cluster it comes back to (a loop) is left as it is found. Called
 * only when no file is being written by pieces: the batch's arrays are free. */
static u32 give_back(u32 first) {
    u32 c = first, given = 0;
    while (c) {
        u32 n = 0, held = 0xffffffffu;
        for (; c && n < XO_FATW_BATCH; ++n) {
            if (!valid(c) || ++given > v.clusters) return XO_FATXW_BAD_CHAIN;
            u32 lba = v.fat_lba + c / (SECTOR / 4u);
            if (lba != held) {
                if (v.read(lba, scan)) return XO_FATXW_READ_ERROR;
                held = lba;
            }
            u32 next = le32(scan + (c % (SECTOR / 4u)) * 4u) & 0x0fffffffu;
            at_entry[n] = c;
            from[n] = next;
            to[n] = FREE;
            c = next >= 0x0ffffff8u ? 0u : next;
        }
        u32 code = table_batch(n, 1);
        if (code) return code;
        v.taken -= (int)n;
        code = flush();
        if (code) return code;
    }
    return XO_FATXW_OK;
}

/* ---- folders: walking their entries ---- */
struct slot { u32 lba, off; };
struct found {
    u32 dir, cluster, size, attributes;
    u32 slots;                                  /* The long name's pieces, then the short entry, last. */
    struct slot slot[SLOTS_MOST];
    u8 entry[32];                               /* The short entry as it is. */
    char name[XO_FATW_NAME];
};

static u32 short_sum(const u8 *name) {
    u32 sum = 0;
    for (u32 i = 0; i < 11u; ++i) sum = (((sum & 1u) << 7) + (sum >> 1) + name[i]) & 0xffu;
    return sum;
}

/* The key's way of writing a name: ASCII, '?' past it (kernel/fat.c). */
static char printable(u32 code) { return (code >= 0x20u && code <= 0x7eu) ? (char)code : '?'; }

static void short_text(const u8 *e, char *out) {
    u32 n = 0;
    for (u32 i = 0; i < 8u && e[i] != ' '; ++i) out[n++] = printable(i == 0 && e[0] == 0x05u ? 0xe5u : e[i]);
    if (e[8] != ' ') {
        out[n++] = '.';
        for (u32 i = 8; i < 11u && e[i] != ' '; ++i) out[n++] = printable(e[i]);
    }
    out[n] = 0;
}

static const u8 places[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};

/* Each entry of the folder whose first cluster is `first` in turn, as kernel/fat.c reads them ("." and "..",
 * deleted entries and the volume's name left out): `visit` returns 1 to stop there. `visit` never walks. */
typedef u32 (*visit_fn)(struct found *f, void *context);
static u32 walk(u32 first, visit_fn visit, void *context) {
    static struct found f;
    static struct slot pending[SLOTS_MOST];
    static char longname[XO_FATW_NAME];
    u32 c = first, seen = 0, long_sum = 0, long_next = 0, pieces = 0;
    if (!valid(c)) return XO_FATXW_BAD_CHAIN;
    for (u32 hops = 0; hops <= v.clusters; ++hops) {
        for (u32 s = 0; s < v.spc; ++s) {
            u32 lba = cluster_lba(c) + s;
            if (v.read(lba, dir)) return XO_FATXW_READ_ERROR;
            for (u32 off = 0; off < SECTOR; off += 32u) {
                const u8 *e = dir + off;
                if (++seen > DIR_LOOP) return XO_FATXW_BAD_CHAIN;
                if (e[0] == 0x00u) return XO_FATXW_OK;
                if (e[0] == 0xe5u) {
                    long_next = pieces = 0;
                    continue;
                }
                if ((e[11] & 0x3fu) == 0x0fu) {
                    u32 sequence = e[0] & 0x1fu;
                    if (e[0] & 0x40u) {
                        for (u32 i = 0; i < XO_FATW_NAME; ++i) longname[i] = 0;
                        long_sum = e[13];
                        long_next = sequence;
                        pieces = 0;
                    }
                    if (!sequence || sequence != long_next || e[13] != long_sum || pieces >= SLOTS_MOST - 1u) {
                        long_next = pieces = 0;
                        continue;
                    }
                    for (u32 i = 0; i < 13u; ++i) {
                        u32 at = (sequence - 1u) * 13u + i, code = le16(e + places[i]);
                        if (code == 0 || code == 0xffffu || at >= XO_FATW_NAME - 1u) continue;
                        longname[at] = printable(code);
                    }
                    pending[pieces].lba = lba;
                    pending[pieces].off = off;
                    ++pieces;
                    long_next = sequence == 1u ? 0x100u : sequence - 1u;
                    continue;
                }
                u32 has_long = long_next == 0x100u && short_sum(e) == long_sum && longname[0];
                long_next = 0;
                if ((e[11] & 0x08u) || e[0] == '.') {
                    pieces = 0;
                    continue;
                }
                f.dir = first;
                f.attributes = e[11];
                f.cluster = (le16(e + 20) << 16) | le16(e + 26);
                f.size = le32(e + 28);
                f.slots = 0;
                if (has_long) {
                    for (u32 i = 0; i < pieces; ++i) f.slot[f.slots++] = pending[i];
                    for (u32 i = 0; i < XO_FATW_NAME; ++i) f.name[i] = longname[i];
                    f.name[XO_FATW_NAME - 1u] = 0;
                } else {
                    short_text(e, f.name);
                }
                pieces = 0;
                f.slot[f.slots].lba = lba;
                f.slot[f.slots].off = off;
                f.slots++;
                copy_bytes(f.entry, e, 32u);
                if (visit(&f, context)) return XO_FATXW_OK;
            }
        }
        u32 next = 0, code = fat_get(c, &next);
        if (code) return code;
        if (next >= 0x0ffffff8u) return XO_FATXW_OK;
        if (!valid(next)) return XO_FATXW_BAD_CHAIN;
        c = next;
    }
    return XO_FATXW_BAD_CHAIN;
}

static void keep(struct found *o, const struct found *f) {
    o->dir = f->dir;
    o->cluster = f->cluster;
    o->size = f->size;
    o->attributes = f->attributes;
    o->slots = f->slots;
    for (u32 i = 0; i < f->slots; ++i) {
        o->slot[i].lba = f->slot[i].lba;
        o->slot[i].off = f->slot[i].off;
    }
    copy_bytes(o->entry, f->entry, 32u);
    for (u32 i = 0; i < XO_FATW_NAME; ++i) o->name[i] = f->name[i];
}

/* The entry named `name` (any case) of a folder, kept in `out`; or its first entry (name 0). Two entries the
 * key's reader shows alike (letters past ASCII shown '?', names cut at 63, the case): the folder is read to its
 * end, and neither is ever taken for the other (refused). */
struct look { const char *name; struct found *out; u32 there; };
static u32 look_visit(struct found *f, void *context) {
    struct look *l = context;
    if (l->name && !same(f->name, l->name)) return 0;
    if (!l->there && l->out) keep(l->out, f);
    l->there++;
    return !l->name;
}

static u32 lookup(u32 folder, const char *name, struct found *out, u32 *there) {
    struct look l = {name, out, 0};
    u32 code = walk(folder, look_visit, &l);
    *there = l.there != 0;
    return !code && l.there > 1u ? XO_FATXW_BAD_NAME : code;
}

/* The folder of a path ("" or "/": the root), its first cluster. */
static u32 folder_of(const char *path, u32 *folder) {
    static struct found f;
    char name[XO_FATW_NAME];
    u32 c = v.root, i = 0;
    while (path && path[i]) {
        while (path[i] == '/') ++i;
        if (!path[i]) break;
        u32 n = 0;
        while (path[i] && path[i] != '/') {
            if (n + 1u >= XO_FATW_NAME) return XO_FATXW_BAD_NAME;
            name[n++] = path[i++];
        }
        name[n] = 0;
        u32 there = 0, code = lookup(c, name, &f, &there);
        if (code) return code;
        if (!there) return XO_FATXW_NOT_FOUND;
        if (!(f.attributes & 0x10u) || !valid(f.cluster)) return XO_FATXW_NOT_FOLDER;
        c = f.cluster;
    }
    *folder = c;
    return XO_FATXW_OK;
}

/* A path cut into its folder and its last name. */
static u32 split(const char *path, char *folder, char *name) {
    u32 end = length(path);
    if (!path || end >= XO_FATW_PATH) return XO_FATXW_BAD_NAME;
    while (end && path[end - 1u] == '/') --end;
    u32 begin = end;
    while (begin && path[begin - 1u] != '/') --begin;
    if (end == begin || end - begin >= XO_FATW_NAME) return XO_FATXW_BAD_NAME;
    for (u32 k = 0; k < begin; ++k) folder[k] = path[k];
    folder[begin] = 0;
    for (u32 k = begin; k < end; ++k) name[k - begin] = path[k];
    name[end - begin] = 0;
    return XO_FATXW_OK;
}

static u32 find(const char *path, struct found *out) {
    char folder[XO_FATW_PATH], name[XO_FATW_NAME];
    u32 at = 0, there = 0, code = split(path, folder, name);
    if (!code) code = folder_of(folder, &at);
    if (!code) code = lookup(at, name, out, &there);
    if (!code && !there) code = XO_FATXW_NOT_FOUND;
    return code;
}

/* ---- new entries: a short name, free places, the entries written ---- */
/* The short name of a long one: its letters and digits upper case, "~N", three of its extension. */
static void short_of(const char *name, u32 number, u8 *out) {
    u32 n = length(name), dot = n;
    for (u32 i = n; i-- > 0u;)
        if (name[i] == '.') {
            dot = i;
            break;
        }
    for (u32 i = 0; i < 11u; ++i) out[i] = ' ';
    char tag[8];
    u32 t = 0, d = 0;
    char digits[7];
    do {
        digits[d++] = (char)('0' + number % 10u);
        number /= 10u;
    } while (number && d < 6u);
    tag[t++] = '~';
    while (d) tag[t++] = digits[--d];
    u32 room = 8u - t, b = 0;
    for (u32 i = 0; i < dot && b < room; ++i) {
        u32 c = upper((u8)name[i]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') out[b++] = (u8)c;
    }
    if (!b) out[b++] = '_';
    for (u32 i = 0; i < t; ++i) out[b + i] = (u8)tag[i];
    u32 e = 0;
    for (u32 i = dot + 1u; i < n && e < 3u; ++i) {
        u32 c = upper((u8)name[i]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') out[8u + e++] = (u8)c;
    }
}

struct shorts { const u8 *candidate; u32 taken; };
static u32 shorts_visit(struct found *f, void *context) {
    struct shorts *s = context;
    for (u32 i = 0; i < 11u; ++i)
        if (f->entry[i] != s->candidate[i]) return 0;
    s->taken = 1;
    return 1;
}

/* A short name no entry of the folder has: `first_try` (a file moved) when free, else NAME~N. */
static u32 unique_short(u32 folder, const char *name, const u8 *first_try, u8 *out) {
    for (u32 number = 0; number < 100000u; ++number) {
        if (number) short_of(name, number, out);
        else if (first_try) copy_bytes(out, first_try, 11u);
        else continue;
        struct shorts s = {out, 0};
        u32 code = walk(folder, shorts_visit, &s);
        if (code) return code;
        if (!s.taken) return XO_FATXW_OK;
    }
    return XO_FATXW_EXISTS;
}

/* `count` free places in a row in the folder (a cleared cluster added at its end when there are none). */
static u32 free_run(u32 folder, u32 count, struct slot *out) {
    u32 c = folder, run = 0, last = folder;
    for (u32 hops = 0; hops <= v.clusters; ++hops) {
        for (u32 s = 0; s < v.spc; ++s) {
            u32 lba = cluster_lba(c) + s;
            if (v.read(lba, dir)) return XO_FATXW_READ_ERROR;
            for (u32 off = 0; off < SECTOR; off += 32u) {
                if (dir[off] == 0x00u || dir[off] == 0xe5u) {
                    out[run].lba = lba;
                    out[run].off = off;
                    if (++run == count) return XO_FATXW_OK;
                } else {
                    run = 0;
                }
            }
        }
        last = c;
        u32 next = 0, code = fat_get(c, &next);
        if (code) return code;
        if (next >= 0x0ffffff8u) break;
        if (!valid(next)) return XO_FATXW_BAD_CHAIN;
        c = next;
    }
    u32 added = 0, code = take(&added);
    if (code) return code;
    for (u32 s = 0; s < v.spc && !code; ++s) code = fenced(cluster_lba(added) + s, blank, 0u, SECTOR);
    if (!code) code = fat_set(last, added);
    if (code) {
        /* V1.42.0: given back only while the folder's chain still ends before it. A link that was written and
         * could not be read back would else lead the folder into a free cluster; kept, the folder is only one
         * cleared cluster longer. */
        u32 link = 0;
        if (!fat_get(last, &link) && link >= 0x0ffffff8u) untake(added);
        return code;
    }
    for (u32 s = 0; s < v.spc && run < count; ++s)
        for (u32 off = 0; off < SECTOR && run < count; off += 32u) {
            out[run].lba = cluster_lba(added) + s;
            out[run].off = off;
            ++run;
        }
    return run == count ? XO_FATXW_OK : XO_FATXW_FOLDER_FULL;
}

/* One entry written in its place (32 bytes). */
static u32 put_entry(const struct slot *p, const u8 *entry) {
    if (v.read(p->lba, sec)) return XO_FATXW_READ_ERROR;
    copy_bytes(sec + p->off, entry, 32u);
    return fenced(p->lba, sec, p->off, p->off + 32u);
}

/* A new entry in a folder: the long name's pieces first, the short entry (`model` but its name) last. The long
 * name is `name`'s or, for a file moved (`moved`), its own pieces as they are. */
static u32 add_entry(u32 folder, const char *name, const u8 *model, const struct found *moved) {
    static struct slot run[SLOTS_MOST];
    u8 short_name[11], e[32];
    u32 n = length(name), pieces = moved ? moved->slots - 1u : (n + 12u) / 13u;
    u32 code = unique_short(folder, name, moved ? moved->entry : 0, short_name);
    if (!code) code = free_run(folder, pieces + 1u, run);
    if (code) return code;
    u32 sum = short_sum(short_name);
    for (u32 k = 0; k < pieces; ++k) {
        if (moved) {
            if (v.read(moved->slot[k].lba, sec)) return XO_FATXW_READ_ERROR;
            copy_bytes(e, sec + moved->slot[k].off, 32u);
        } else {
            u32 number = pieces - k;            /* The last piece first. */
            for (u32 i = 0; i < 32u; ++i) e[i] = 0;
            e[0] = (u8)(number | (k == 0 ? 0x40u : 0u));
            e[11] = 0x0fu;
            for (u32 i = 0; i < 13u; ++i) {
                u32 at = (number - 1u) * 13u + i;
                put16(e + places[i], at < n ? (u8)name[at] : at == n ? 0u : 0xffffu);
            }
        }
        e[13] = (u8)sum;
        code = put_entry(&run[k], e);
        if (code) return code;
    }
    copy_bytes(e, model, 32u);
    copy_bytes(e, short_name, 11u);
    e[12] = 0;                                  /* The short name's case: the long name says it. */
    return put_entry(&run[pieces], e);
}

/* Every place of an entry marked deleted: its short entry first, then its long name's pieces. */
static u32 mark_deleted(const struct found *f) {
    for (u32 k = f->slots; k-- > 0u;) {
        if (v.read(f->slot[k].lba, sec)) return XO_FATXW_READ_ERROR;
        sec[f->slot[k].off] = 0xe5u;
        u32 code = fenced(f->slot[k].lba, sec, f->slot[k].off, f->slot[k].off + 1u);
        if (code) return code;
    }
    return XO_FATXW_OK;
}

/* V1.42.0: after a new entry's writing failed, whether it stands on the key all the same (a write that was
 * done and could not be read back). 1: it stands, as it was meant; 0: it is not there; 2: it cannot be said.
 * Until now its clusters were given back whatever the key held: an entry left on free clusters. */
static u32 entry_stands(u32 folder, const char *name, u32 cluster, u32 size) {
    static struct found f;
    u32 there = 0;
    if (lookup(folder, name, &f, &there)) return 2u;
    if (!there) return 0u;
    return f.cluster == cluster && f.size == size ? 1u : 2u;
}

/* V1.42.0: how many other live entries of its folder start on the same cluster as `f`: one after a rename, or
 * the replacing of a file (xo_fatw_replace), cut by the power between the new entry written and the old one
 * marked deleted. Both stand, on one chain; whichever is deleted first, the clusters stay the other's (the
 * hard disk's writer has done so since M96: kernel/fatx_write.c, references). Only the entry's own folder is
 * read: a move cut the same way leaves the two in different folders, and that one is not seen (docs). */
struct twin { u32 cluster, lba, off, count; };
static u32 twin_visit(struct found *f, void *context) {
    struct twin *t = context;
    const struct slot *own = &f->slot[f->slots - 1u];
    if (f->cluster == t->cluster && (own->lba != t->lba || own->off != t->off)) t->count++;
    return 0;
}

static u32 twins(const struct found *f, u32 *count) {
    struct twin t = {f->cluster, f->slot[f->slots - 1u].lba, f->slot[f->slots - 1u].off, 0};
    u32 code = walk(f->dir, twin_visit, &t);
    *count = t.count;
    return code;
}

static void model_entry(u8 *e, u32 attributes, u32 cluster, u32 size, u32 stamp) {
    for (u32 i = 0; i < 32u; ++i) e[i] = 0;
    e[11] = (u8)attributes;
    put16(e + 14, stamp);                       /* Created. */
    put16(e + 16, stamp >> 16);
    put16(e + 18, stamp >> 16);                 /* Read. */
    put16(e + 20, cluster >> 16);
    put16(e + 22, stamp);                       /* Written. */
    put16(e + 24, stamp >> 16);
    put16(e + 26, cluster);
    put32(e + 28, size);
}

/* The folder exists, is not one never touched, and holds no entry named `name`; a new name must be valid. */
static u32 room_for(const char *folder, const char *name, u32 new_name, u32 *at) {
    static struct found f;
    char whole[XO_FATW_PATH];
    u32 n = 0, there = 0;
    if (new_name && !xo_fatw_name_valid(name)) return XO_FATXW_BAD_NAME;
    for (u32 i = 0; folder[i]; ++i) {
        if (n + 2u >= XO_FATW_PATH) return XO_FATXW_BAD_NAME;
        whole[n++] = folder[i];
    }
    if (n && whole[n - 1u] != '/') whole[n++] = '/';
    for (u32 i = 0; name[i]; ++i) {
        if (n + 1u >= XO_FATW_PATH) return XO_FATXW_BAD_NAME;
        whole[n++] = name[i];
    }
    whole[n] = 0;
    if (xo_fatw_protected(folder) || xo_fatw_protected(whole)) return XO_FATXW_PROTECTED;
    u32 code = folder_of(folder, at);
    if (!code) code = lookup(*at, name, &f, &there);
    if (!code && there) code = XO_FATXW_EXISTS;
    return code;
}

/* ---- a folder and everything in it, one folder after the other (no walk inside a walk) ---- */
static struct {
    u32 files, entries, bytes_k, bad, at;
    u32 count;                                  /* Folders found, the top one first. */
    u32 cluster[TREE_FOLDERS + 1u];
    u8 depth[TREE_FOLDERS + 1u];
    /* V1.42.0: where the entries of the folder being read start, and whether two of one folder started alike
     * (or a folder had more entries than are kept): then each entry deleted looks for its twin (twins). */
    u32 twins, firsts, first[TREE_FIRSTS];
} tree;

static u32 tree_visit(struct found *f, void *context) {
    (void)context;
    u32 clusters = 0, bytes = v.spc * SECTOR, code;
    if (f->cluster) {                           /* V1.42.0. */
        if (tree.firsts < TREE_FIRSTS) tree.first[tree.firsts++] = f->cluster;
        else tree.twins = 1;
    }
    if (++tree.entries > TREE_ENTRIES) code = XO_FATXW_TOO_MANY;
    else if (ends_with_sav(f->name) || (f->attributes & 0x01u)) code = XO_FATXW_PROTECTED;
    else if (f->attributes & 0x10u) {
        code = XO_FATXW_OK;
        if (tree.count > TREE_FOLDERS || tree.depth[tree.at] + 1u > TREE_DEPTH) code = XO_FATXW_TOO_MANY;
        for (u32 i = 0; i < tree.count && !code; ++i)
            if (tree.cluster[i] == f->cluster) code = XO_FATXW_BAD_CHAIN;      /* A loop, or two entries at once. */
        if (!code) code = chain_count(f->cluster, &clusters);
        if (!code && !clusters) code = XO_FATXW_BAD_CHAIN;
        if (!code) {
            tree.cluster[tree.count] = f->cluster;
            tree.depth[tree.count++] = (u8)(tree.depth[tree.at] + 1u);
        }
    } else {
        code = chain_count(f->cluster, &clusters);
        if (!code && clusters != (f->size / bytes + (f->size % bytes != 0))) code = XO_FATXW_BAD_CHAIN;
        if (!code) {
            tree.files++;
            tree.bytes_k += f->size / 1024u + (f->size % 1024u != 0);
        }
    }
    tree.bad = code;
    return code != XO_FATXW_OK;
}

static u32 tree_check(u32 top) {
    tree.files = tree.entries = tree.bytes_k = tree.bad = tree.twins = 0;
    tree.count = 1;
    tree.cluster[0] = top;
    tree.depth[0] = 0;
    for (tree.at = 0; tree.at < tree.count; ++tree.at) {
        tree.firsts = 0;
        u32 code = walk(tree.cluster[tree.at], tree_visit, 0);
        if (!code) code = tree.bad;
        if (code) return code;
        for (u32 i = 1; i < tree.firsts && !tree.twins; ++i)
            for (u32 k = 0; k < i && !tree.twins; ++k)
                if (tree.first[k] == tree.first[i]) tree.twins = 1;
    }
    return XO_FATXW_OK;
}

/* ---- the operations ---- */
static u32 pieces_on;                           /* A file by pieces under way. */

static u32 may_write(void) { return !v.open ? XO_FATXW_NOT_OPEN : pieces_on ? XO_FATXW_BUSY : XO_FATXW_OK; }

static u32 make_folder(const char *path, u32 stamp) {
    char folder[XO_FATW_PATH], name[XO_FATW_NAME];
    u32 at = 0, made = 0;
    u32 code = split(path, folder, name);
    if (!code) code = room_for(folder, name, 1, &at);
    if (!code) code = take(&made);
    if (code) return code;
    /* Its cluster: "." and "..", the rest empty. */
    u8 e[32];
    for (u32 i = 0; i < SECTOR; ++i) dir[i] = 0;
    model_entry(e, 0x10u, made, 0, stamp);
    for (u32 i = 0; i < 11u; ++i) e[i] = ' ';
    e[0] = '.';
    copy_bytes(dir, e, 32u);
    model_entry(e, 0x10u, at == v.root ? 0u : at, 0, stamp);
    for (u32 i = 0; i < 11u; ++i) e[i] = ' ';
    e[0] = e[1] = '.';
    copy_bytes(dir + 32, e, 32u);
    for (u32 s = 0; s < v.spc && !code; ++s) code = fenced(cluster_lba(made) + s, s ? blank : dir, 0u, SECTOR);
    if (!code) {
        model_entry(e, 0x10u, made, 0, stamp);
        code = add_entry(at, name, e, 0);
        if (code) {                             /* V1.42.0: its entry may stand all the same. */
            u32 stands = entry_stands(at, name, made, 0);
            if (stands == 1u) return XO_FATXW_OK;
            if (stands == 2u) return code;      /* Not known: its cluster stays taken (lost at worst). */
        }
    }
    if (code) untake(made);
    return code;
}

u32 xo_fatw_folder(const char *path, u32 stamp) {
    u32 code = may_write();
    if (!code) code = make_folder(path, stamp);
    settle();
    return code;
}

/* `alone`: the survey of the tree found no two entries of one folder on one cluster (tree.twins): not looked
 * for again at each entry. */
static u32 delete_found(const struct found *f, u32 alone) {
    u32 clusters = 0, bytes = v.spc * SECTOR, code, there = 0, others = 0;
    if (f->attributes & 0x10u) {
        code = valid(f->cluster) ? lookup(f->cluster, 0, 0, &there) : XO_FATXW_BAD_CHAIN;
        if (!code && there) code = XO_FATXW_NOT_EMPTY;
        if (!code) code = chain_count(f->cluster, &clusters);
    } else {
        code = chain_count(f->cluster, &clusters);
        if (!code && clusters != (f->size / bytes + (f->size % bytes != 0))) code = XO_FATXW_BAD_CHAIN;
    }
    if (!code && f->cluster && !alone) code = twins(f, &others);        /* V1.42.0. */
    if (!code) code = mark_deleted(f);
    if (!code && f->cluster && !others) code = give_back(f->cluster);    /* Another one's too: they stay. */
    return code;
}

u32 xo_fatw_delete(const char *path) {
    static struct found f;
    u32 code = may_write();
    if (!code && xo_fatw_protected(path)) code = XO_FATXW_PROTECTED;
    if (!code) code = find(path, &f);
    if (!code && (f.attributes & 0x01u)) code = XO_FATXW_PROTECTED;     /* Read-only: the owner's word. */
    if (!code) code = delete_found(&f, 0);
    settle();
    return code;
}

u32 xo_fatw_move(const char *path, const char *folder) {
    static struct found f;
    u32 at = 0, code = may_write();
    if (!code && (!folder || xo_fatw_protected(path))) code = XO_FATXW_PROTECTED;
    if (!code) code = find(path, &f);
    if (!code && (f.attributes & 0x10u)) code = XO_FATXW_IS_FOLDER;
    if (!code && (f.attributes & 0x01u)) code = XO_FATXW_PROTECTED;
    if (!code) code = room_for(folder, f.name, 0, &at);
    if (!code && at == f.dir) code = XO_FATXW_EXISTS;
    if (!code) code = add_entry(at, f.name, f.entry, &f);
    if (!code) code = mark_deleted(&f);
    settle();
    return code;
}

u32 xo_fatw_rename(const char *path, const char *name) {
    static struct found f;
    char folder[XO_FATW_PATH], old[XO_FATW_NAME];
    u32 at = 0, code = may_write();
    if (!code && (!name || xo_fatw_protected(path))) code = XO_FATXW_PROTECTED;
    if (!code) code = split(path, folder, old);
    if (!code) code = find(path, &f);
    if (!code && (f.attributes & 0x01u)) code = XO_FATXW_PROTECTED;
    if (!code && (f.attributes & 0x10u)) code = valid(f.cluster) ? tree_check(f.cluster) : XO_FATXW_BAD_CHAIN;
    if (!code) code = find(path, &f);           /* The check walked other folders: found again. */
    if (!code) code = room_for(folder, name, 1, &at);
    if (!code) code = add_entry(at, name, f.entry, 0);
    if (!code) code = mark_deleted(&f);
    settle();
    return code;
}

static u32 survey(const char *path, struct found *top) {
    u32 code = !v.open ? XO_FATXW_NOT_OPEN : xo_fatw_protected(path) ? XO_FATXW_PROTECTED : find(path, top);
    if (!code && !(top->attributes & 0x10u)) code = XO_FATXW_NOT_FOLDER;
    if (!code && (top->attributes & 0x01u)) code = XO_FATXW_PROTECTED;
    if (!code && !valid(top->cluster)) code = XO_FATXW_BAD_CHAIN;
    if (!code) code = tree_check(top->cluster);
    return code;
}

u32 xo_fatw_survey(const char *path, u32 *files, u32 *folders, u32 *kilobytes) {
    static struct found top;
    u32 code = survey(path, &top);
    if (files) *files = code ? 0u : tree.files;
    if (folders) *folders = code ? 0u : tree.count - 1u;
    if (kilobytes) *kilobytes = code ? 0u : tree.bytes_k;
    return code;
}

/* One entry deleted at a time, the deepest first: from the top folder down to a file or an empty folder. */
static u32 delete_all(const char *path, xo_fatxw_tick tick, u32 *deleted) {
    static struct found top, f;
    u32 code = survey(path, &top);
    if (code) return code;
    code = find(path, &top);
    u32 total = tree.files + tree.count, done = 0;
    while (!code) {
        u32 at = top.cluster, there = 0, below = 0;
        for (u32 depth = 0; depth <= TREE_DEPTH; ++depth) {
            code = lookup(at, 0, &f, &there);
            if (code || !there || !(f.attributes & 0x10u)) break;
            code = valid(f.cluster) ? lookup(f.cluster, 0, 0, &below) : XO_FATXW_BAD_CHAIN;
            if (code || !below) break;          /* An empty folder: deleted itself. */
            at = f.cluster;
        }
        if (!code && ++done > total) code = XO_FATXW_BAD_CHAIN;     /* More than was counted. */
        if (!code) code = delete_found(there ? &f : &top, there && !tree.twins);     /* The top's twin: beside it. */
        if (code) break;
        if (deleted) *deleted = done;
        if (!there) break;                      /* The top folder itself: the last. */
        settle();
        if (tick && tick(done, total)) code = XO_FATXW_STOPPED;
    }
    return code;
}

u32 xo_fatw_delete_tree(const char *path, xo_fatxw_tick tick, u32 *deleted) {
    if (deleted) *deleted = 0;
    u32 code = may_write();
    if (!code) code = delete_all(path, tick, deleted);
    settle();
    return code;
}

/* ---- a file by pieces ---- */
static struct {
    u32 folder, first, last, size, stamp, failed;
    u32 kept;                                   /* V1.42.0: its entry may be on the key: nothing given back. */
    char name[XO_FATW_NAME];
} piece;

u32 xo_fatw_begin(const char *path, u32 stamp) {
    char folder[XO_FATW_PATH];
    u32 code = may_write();
    if (!code) code = split(path, folder, piece.name);
    if (!code) code = room_for(folder, piece.name, 1, &piece.folder);
    if (code) return code;
    piece.first = piece.last = piece.size = piece.failed = piece.kept = 0;
    piece.stamp = stamp;
    pieces_on = 1;
    return XO_FATXW_OK;
}

/* A sum of every byte, in two words (Fletcher's way): what was written and what was read back must agree. */
static void sums(const u8 *p, u32 n, u32 *a, u32 *b) {
    u32 x = 0, y = 0;
    for (u32 i = 0; i < n; ++i) {
        x += p[i] + 1u;
        y += x;
    }
    *a = x;
    *b = y;
}

/* The `n` clusters just taken (got[]), `bytes` of `data` then zeros: runs of up to XO_FATW_RUN sectors that
 * follow each other on the key, across clusters (V1.31.1), read back over `data` when the hooks are there and
 * the run is whole, else sector by sector through the fence. */
static u32 sector_of(u32 s) { return cluster_lba(got[s / v.spc]) + s % v.spc; }
static u32 fill_batch(u32 n, u8 *data, u32 bytes) {
    u32 code = XO_FATXW_OK, total = n * v.spc;
    for (u32 s = 0; s < total && !code;) {
        u32 lba = sector_of(s), start = s * SECTOR, count = 1;
        if (v.write_many && v.read_many && start + SECTOR <= bytes) {
            while (count < XO_FATW_RUN && s + count < total && start + (count + 1u) * SECTOR <= bytes
                   && sector_of(s + count) == lba + count)
                ++count;
            u32 a = 0, b = 0, a2 = 0, b2 = 0;
            sums(data + start, count * SECTOR, &a, &b);
            if (v.write_many(lba, count, data + start)) return XO_FATXW_WRITE_ERROR;
            v.dirty = 1;
            if (v.read_many(lba, count, data + start)) return XO_FATXW_READ_ERROR;
            sums(data + start, count * SECTOR, &a2, &b2);
            if (a != a2 || b != b2) return XO_FATXW_WRITE_ERROR;
            s += count;
            continue;
        }
        for (u32 i = 0; i < SECTOR; ++i) dir[i] = start + i < bytes ? data[start + i] : 0u;
        code = fenced(lba, dir, 0u, SECTOR);
        ++s;
    }
    return code;
}

u32 xo_fatw_append(u8 *data, u32 bytes) {
    u32 cluster_bytes = v.spc * SECTOR;
    if (!pieces_on) return XO_FATXW_NOT_OPEN;
    if (piece.failed || (piece.size % cluster_bytes) || (!data && bytes)) return XO_FATXW_BAD_CHUNK;
    if (bytes > 0xffffffffu - piece.size) return XO_FATXW_TOO_LARGE;
    for (u32 at = 0; at < bytes;) {
        u32 left = bytes - at, n = left / cluster_bytes + (left % cluster_bytes != 0);
        if (n > XO_FATW_BATCH) n = XO_FATW_BATCH;
        u32 chunk = n * cluster_bytes < left ? n * cluster_bytes : left, m = 0, code = take_many(n);
        /* The chain: the last cluster so far to the first new one, each new one to the next, the last an end. */
        if (!code && piece.last) {
            at_entry[m] = piece.last;
            from[m] = EOC;
            to[m++] = got[0];
        }
        for (u32 k = 0; k < n && !code; ++k) {
            at_entry[m] = got[k];
            from[m] = FREE;
            to[m++] = k + 1u < n ? got[k + 1u] : EOC;
        }
        if (!code) code = table_batch(m, 0);
        if (code) {                             /* Whatever this batch set, set back. */
            for (u32 k = 0; k < m; ++k) {
                u32 swap = to[k];
                to[k] = from[k];
                from[k] = swap;
            }
            table_batch(m, 1);
            piece.failed = 1;
            return code;
        }
        v.taken += (int)n;
        v.hint = got[n - 1u] + 1u < v.clusters + 2u ? got[n - 1u] + 1u : 2u;
        if (!piece.first) piece.first = got[0];
        piece.last = got[n - 1u];
        code = fill_batch(n, data + at, chunk);
        if (code) {
            piece.failed = 1;
            return code;
        }
        piece.size += chunk;
        at += chunk;
    }
    return XO_FATXW_OK;
}

u32 xo_fatw_end(void) {
    u8 e[32];
    if (!pieces_on) return XO_FATXW_NOT_OPEN;
    if (piece.failed) return XO_FATXW_BAD_CHUNK;
    model_entry(e, 0x20u, piece.size ? piece.first : 0u, piece.size, piece.stamp);
    u32 code = flush();                         /* V1.31.1: the clusters and the table on the key, then the entry. */
    if (!code) {
        code = add_entry(piece.folder, piece.name, e, 0);
        if (code) {                             /* V1.42.0: the entry may stand all the same. */
            u32 stands = entry_stands(piece.folder, piece.name, piece.size ? piece.first : 0u, piece.size);
            if (stands == 1u) code = XO_FATXW_OK;
            else if (stands == 2u) piece.kept = 1;
        }
    }
    if (code) return code;                      /* The caller abandons: the clusters come back. */
    pieces_on = 0;
    settle();
    return XO_FATXW_OK;
}

u32 xo_fatw_abandon(void) {
    if (!pieces_on) return XO_FATXW_NOT_OPEN;
    pieces_on = 0;
    u32 code = piece.first && !piece.kept ? give_back(piece.first) : XO_FATXW_OK;
    settle();
    return code;
}

/* ---- V1.42.0: a file written whole in place of the one before (a game's state, the favourites) ----
 * `fresh` (the file's name and ".new") is written first, the old file deleted, then `fresh` takes its name: cut
 * anywhere, a whole file stands under one of the two names (the kernel's readers look for both). Kept here,
 * out of kernel/disk.c, so that the tests cut the power at every write of the sequence itself. What is new:
 * - the time before was cut after the old file went and before the new one took its name: the new one is the
 *   only copy. It takes the name first; until now it was deleted first, and lost if this writing failed;
 * - the time before was cut inside the renaming: both names stand on one chain. Deleting `fresh` leaves the
 *   clusters to the file (delete_found); until now they were given back under it, and written over. */
u32 xo_fatw_replace(const char *path, const char *fresh, const char *name, u8 *data, u32 bytes, u32 stamp) {
    static struct found f;
    u32 code = may_write();
    if (!code && (!path || !fresh || !name || (!data && bytes))) code = XO_FATXW_BAD_NAME;
    if (!code && (xo_fatw_protected(path) || xo_fatw_protected(fresh))) code = XO_FATXW_PROTECTED;
    if (code) return code;
    code = find(path, &f);
    if (code == XO_FATXW_NOT_FOUND) {
        code = find(fresh, &f);
        if (!code) code = xo_fatw_rename(fresh, name);
        else if (code == XO_FATXW_NOT_FOUND) code = XO_FATXW_OK;
    }
    if (!code && (code = xo_fatw_delete(fresh)) == XO_FATXW_NOT_FOUND) code = XO_FATXW_OK;
    if (!code && !(code = xo_fatw_begin(fresh, stamp))) {
        if (bytes) code = xo_fatw_append(data, bytes);
        if (!code) code = xo_fatw_end();
        if (code) xo_fatw_abandon();
    }
    if (!code && (code = xo_fatw_delete(path)) == XO_FATXW_NOT_FOUND) code = XO_FATXW_OK;
    if (!code) code = xo_fatw_rename(fresh, name);
    return code;
}
