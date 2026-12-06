#include "hfs.h"

/* Reader for a Mac's discs, read only. V1.13.0 (M143, the user's request
 * of 6 December 2026: "les disques Mac (HFS) ne sont pas lus", after a DVD
 * of his that V1.8.0 named "FORMAT HFS (MAC)"). Written from Apple's public
 * descriptions: Inside Macintosh: Files (HFS and its B-trees), Inside
 * Macintosh: Devices (the partition map) and Technical Note TN1150 (HFS
 * Plus, HFSX, the HFS wrapper).
 *
 * The way in: sector 0 (an Apple partition map: its first Apple_HFS or
 * Apple_HFSX partition), the volume's header 1024 bytes in ("BD", "H+" or
 * "HX"), an HFS Plus volume inside an HFS wrapper, the header of the
 * extents overflow B-tree, the header of the catalog B-tree, the root
 * folder's thread. A folder is listed from the records that follow its
 * thread in the catalog (its children are keyed by its ID); a file is found
 * from its thread (HFS Plus always has one), else among the children of the
 * folders listed lately, else in the whole catalog (an HFS file seldom has a
 * thread). No name is ever compared: the catalog is searched by ID only.
 *
 * Every value read from the disc is checked before it is used: each node's
 * kind and table of records, every key and record against its node and its
 * kind, every block against the volume and its file, every count against a
 * fixed bound, every chain against a number of hops. What the Finder hides
 * is not listed: a name that starts with a dot or a zero (HFS Plus's
 * private folders, its journal) and what carries the Finder's "invisible". */

#define SECTOR XO_ISO_SECTOR_BYTES
#define UNIT 512u
#define NONE 0xffffffffu
#define NODE_MOST 8192u                     /* Apple's catalogs: 4 or 8 KiB a node; more is refused. */
#define PIECES 64u                          /* Pieces of one file; more is refused. */
#define DEPTH_MOST 16u
#define MAP_MOST 64u                        /* Entries of a partition map looked at. */
#define BLOCK_MOST (1024u * 1024u)
#define LATELY 8u                           /* Folders listed lately, kept to find a file in. */
#define RUN_BLOCKS 64u                      /* Blocks taken at once: keeps a piece's bytes below 4 GiB. */
#define ROOT_ID 2u
#define EXTENTS_ID 3u
#define CATALOG_ID 4u
#define INVISIBLE 0x4000u                   /* The Finder's flag. */
#define LEAF 0xffu
#define INDEX 0u
#define HEADER 1u
#define SIGN_HFS 0x4244u                    /* "BD" */
#define SIGN_PLUS 0x482bu                   /* "H+" */
#define SIGN_X 0x4858u                      /* "HX" */

struct piece {
    u32 start, count;                       /* Allocation blocks. */
};

/* The data fork of one file, its pieces in the order of the file. */
struct fork {
    u32 owner;                              /* The file's ID; 0: none. */
    u32 size;                               /* Bytes. */
    u32 blocks, count;
    struct piece piece[PIECES];
};

struct tree {
    struct fork *fork;
    u32 node, root, depth, nodes, max_key, variable, first;
};

static struct fork catalog_fork, extents_fork, file_fork;
static struct tree catalog = {.fork = &catalog_fork};
static struct tree overflow = {.fork = &extents_fork};

/* What is searched: a folder's children (catalog), or the piece of a fork
 * that starts at `start` (extents overflow). */
struct search {
    u32 id, fork, start;
};

static struct {
    xo_iso_read read;
    xo_iso_run fast;
    u32 limit;                              /* Sectors of the disc; NONE when the drive did not say. */
    u32 unread;                             /* A read failed at the drive (not bad data). */
    u32 plus;                               /* 1: HFS Plus or HFSX; 0: HFS. */
    u32 base;                               /* The 512-byte unit where allocation block 0 begins. */
    u32 per;                                /* 512-byte units an allocation block. */
    u32 block;                              /* Bytes an allocation block. */
    u32 total;                              /* Allocation blocks of the volume. */
    u32 mounted;
    u32 lately[LATELY], latest;             /* Folders listed lately; the latest's place. */
    u32 cached;                             /* Sector + 1 held in `data`; 0: none. */
    const struct tree *held;                /* The tree whose node `node` holds; its number + 1. */
    u32 held_number;
    u8 data[SECTOR];
    u8 node[NODE_MOST];
} hfs;

static struct xo_hfs_report report;

static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

static const u8 *sector(u32 number) {
    if (number == NONE || number >= hfs.limit) return 0;
    if (hfs.cached != number + 1u) {
        hfs.cached = 0;
        if (hfs.read(number, hfs.data)) {
            hfs.unread = 1;
            return 0;
        }
        hfs.cached = number + 1u;
    }
    return hfs.data;
}

/* 512 bytes of the disc, from the 512-byte unit `unit`. */
static const u8 *unit_at(u32 unit) {
    const u8 *p = sector(unit >> 2);
    return p ? p + (unit & 3u) * UNIT : 0;
}

/* Nothing usable: the drive's fault, or the disc's. */
static u32 broken(void) { return hfs.unread ? XO_FAT_READ_ERROR : XO_FAT_BAD_CHAIN; }

/* `text` at `p`, and nothing after it in a field of `room` bytes. */
static u32 same(const u8 *p, const char *text, u32 room) {
    u32 n = 0;
    for (; text[n]; ++n)
        if (n >= room || p[n] != (u8)text[n]) return 0;
    return n == room || p[n] == 0;
}

/* ---- forks ---- */

static u32 needed(u32 size) { return size / hfs.block + (size % hfs.block != 0); }

static void fork_clear(struct fork *f, u32 owner, u32 size) {
    f->owner = owner;
    f->size = size;
    f->blocks = f->count = 0;
}

/* One more piece; 1 when it cannot be the volume's or the fork's. */
static u32 add(struct fork *f, u32 start, u32 count) {
    if (f->count >= PIECES || start > hfs.total || count > hfs.total - start || count > NONE - f->blocks) return 1;
    f->piece[f->count].start = start;
    f->piece[f->count].count = count;
    f->count++;
    f->blocks += count;
    return 0;
}

/* The pieces a record holds: eight of 32 bits (HFS Plus), three of 16 (HFS); an empty one ends them. */
static u32 take_pieces(struct fork *f, const u8 *p) {
    for (u32 i = 0; i < (hfs.plus ? 8u : 3u); ++i) {
        u32 start = hfs.plus ? be32(p + 8u * i) : be16(p + 4u * i);
        u32 count = hfs.plus ? be32(p + 8u * i + 4u) : be16(p + 4u * i + 2u);
        if (!count) break;
        if (add(f, start, count)) return 1;
    }
    return 0;
}

/* Where allocation block `block` of the fork lies, and how many of its
 * blocks follow it there; 0 when the fork has no such block. */
static u32 piece_of(const struct fork *f, u32 block, u32 *physical, u32 *left) {
    u32 start = 0;
    for (u32 i = 0; i < f->count; ++i) {
        u32 count = f->piece[i].count;
        if (block - start < count) {
            *physical = f->piece[i].start + (block - start);
            *left = count - (block - start);
            return 1;
        }
        start += count;
    }
    return 0;
}

static u32 fork_read(const struct fork *f, u32 offset, u8 *out, u32 bytes, u32 *done) {
    *done = 0;
    if (offset > f->size || bytes > f->size - offset) return XO_FAT_BAD_CHAIN;
    while (*done < bytes) {
        u32 position = offset + *done, block = position / hfs.block, within = position % hfs.block;
        u32 physical = 0, left = 0;
        if (!piece_of(f, block, &physical, &left)) return XO_FAT_BAD_CHAIN;
        if (left > RUN_BLOCKS) left = RUN_BLOCKS;
        u32 unit = hfs.base + physical * hfs.per + within / UNIT, at = within % UNIT;
        u32 take = bytes - *done, room = left * hfs.block - within;
        if (take > room) take = room;
        if (hfs.fast && !(unit & 3u) && !at && take >= 2u * SECTOR) {
            u32 count = take / SECTOR, first = unit >> 2;
            if (count > XO_ISO_RUN) count = XO_ISO_RUN;
            if (first < hfs.limit && count <= hfs.limit - first) {
                if (hfs.fast(first, count, out + *done)) {
                    hfs.unread = 1;
                    return XO_FAT_READ_ERROR;
                }
                *done += count * SECTOR;
                continue;
            }
        }
        const u8 *data = sector(unit >> 2);
        if (!data) return broken();
        u32 inner = (unit & 3u) * UNIT + at, n = SECTOR - inner;
        if (n > take) n = take;
        for (u32 k = 0; k < n; ++k) out[*done + k] = data[inner + k];
        *done += n;
    }
    return XO_FAT_OK;
}

/* ---- B-trees ---- */

/* Node `number` of tree `t`, its kind and the size of its table checked. */
static const u8 *node_at(const struct tree *t, u32 number) {
    if (number >= t->nodes) return 0;
    if (hfs.held != t || hfs.held_number != number + 1u) {
        u32 done = 0;
        hfs.held = 0;
        if (fork_read(t->fork, number * t->node, hfs.node, t->node, &done)) return 0;
        hfs.held = t;
        hfs.held_number = number + 1u;
    }
    const u8 *n = hfs.node;
    if ((n[8] != LEAF && n[8] > 2u) || 2u * (be16(n + 10) + 1u) > t->node - 14u) return 0;
    return n;
}

/* Record `i` of a node, checked against the node's table of offsets. */
static const u8 *record(const struct tree *t, const u8 *n, u32 i, u32 *bytes) {
    u32 records = be16(n + 10);
    if (i >= records) return 0;
    u32 from = be16(n + t->node - 2u - 2u * i), to = be16(n + t->node - 4u - 2u * i);
    if (from < 14u || to <= from || to > t->node - 2u * (records + 1u)) return 0;
    *bytes = to - from;
    return n + from;
}

/* Where a record's data begins, after its key; NONE when the key does not fit. */
static u32 data_at(const struct tree *t, const u8 *r, u32 bytes, u32 index) {
    u32 at;
    if (hfs.plus) {
        if (bytes < 2u) return NONE;
        u32 length = be16(r);
        if (length > t->max_key) return NONE;
        at = 2u + (index && !t->variable ? t->max_key : length);
    } else {
        if (bytes < 1u) return NONE;
        at = (2u + r[0]) & ~1u;             /* The key's length byte, the key, to an even place. */
    }
    return at <= bytes ? at : NONE;
}

/* A catalog key: its parent folder's ID and its name; 0 when it does not fit. */
static u32 catalog_key(const u8 *r, u32 bytes, u32 *parent, const u8 **name, u32 *length) {
    if (hfs.plus) {
        if (bytes < 8u) return 0;
        u32 key = be16(r);
        if (key < 6u || key + 2u > bytes) return 0;
        *parent = be32(r + 2);
        *length = be16(r + 6);
        *name = r + 8;
        return *length <= 255u && 2u * *length + 6u <= key;
    }
    if (bytes < 7u) return 0;
    u32 key = r[0];
    if (key < 6u || key + 1u > bytes) return 0;
    *parent = be32(r + 2);
    *length = r[6];
    *name = r + 7;
    return *length <= 31u && *length + 6u <= key;
}

/* An extents overflow key: the file, the fork (0 data), the first block. */
static u32 extents_key(const u8 *r, u32 bytes, struct search *k) {
    if (hfs.plus) {
        if (bytes < 12u || be16(r) != 10u) return 0;
        k->fork = r[2];
        k->id = be32(r + 4);
        k->start = be32(r + 8);
        return 1;
    }
    if (bytes < 8u || r[0] != 7u) return 0;
    k->fork = r[1];
    k->id = be32(r + 2);
    k->start = be16(r + 6);
    return 1;
}

/* Apple's order of the extents overflow keys: the file, the fork, the block. */
static u32 extents_after(const struct search *k, const struct search *s) {
    if (k->id != s->id) return k->id > s->id;
    if (k->fork != s->fork) return k->fork > s->fork;
    return k->start > s->start;
}

/* From the root down to the leaf where `s` is, or would be: in each index
 * node, the child of the last key that does not come after it. A
 * catalog's search is for a folder's thread, keyed by its ID and no name. */
static u32 descend(const struct tree *t, u32 in_catalog, const struct search *s, u32 *leaf) {
    u32 number = t->root;
    for (u32 hop = 0; hop <= DEPTH_MOST; ++hop) {
        const u8 *n = node_at(t, number);
        if (!n) return broken();
        if (n[8] == LEAF) {
            *leaf = number;
            return XO_FAT_OK;
        }
        if (n[8] != INDEX) return XO_FAT_BAD_CHAIN;
        u32 records = be16(n + 10), child = NONE;
        for (u32 i = 0; i < records; ++i) {
            u32 bytes = 0;
            const u8 *r = record(t, n, i, &bytes);
            if (!r) return XO_FAT_BAD_CHAIN;
            u32 at = data_at(t, r, bytes, 1);
            if (at == NONE || bytes - at < 4u) return XO_FAT_BAD_CHAIN;
            if (i) {
                u32 after;
                if (in_catalog) {
                    u32 parent = 0, length = 0;
                    const u8 *name = 0;
                    if (!catalog_key(r, bytes, &parent, &name, &length)) return XO_FAT_BAD_CHAIN;
                    after = parent > s->id || (parent == s->id && length);
                } else {
                    struct search k;
                    if (!extents_key(r, bytes, &k)) return XO_FAT_BAD_CHAIN;
                    after = extents_after(&k, s);
                }
                if (after) break;
            }
            child = be32(r + at);
        }
        if (child == NONE) return XO_FAT_BAD_CHAIN;
        number = child;
    }
    return XO_FAT_BAD_CHAIN;
}

/* The first record of the catalog keyed by `parent` or a greater ID: its
 * leaf and its place there; *number is NONE when there is none. */
static u32 first_of(u32 parent, u32 *number, u32 *index) {
    struct search s = {parent, 0, 0};
    u32 leaf = 0, code = descend(&catalog, 1, &s, &leaf);
    *number = NONE;
    if (code) return code;
    for (u32 hop = 0; hop < 2u; ++hop) {        /* That leaf, or the first record of the next. */
        const u8 *n = node_at(&catalog, leaf);
        if (!n) return broken();
        if (n[8] != LEAF) return XO_FAT_BAD_CHAIN;
        for (u32 i = 0; i < be16(n + 10); ++i) {
            u32 bytes = 0, found = 0, length = 0;
            const u8 *name = 0, *r = record(&catalog, n, i, &bytes);
            if (!r || !catalog_key(r, bytes, &found, &name, &length)) return XO_FAT_BAD_CHAIN;
            if (found >= parent) {
                *number = leaf;
                *index = i;
                return XO_FAT_OK;
            }
        }
        leaf = be32(n);
        if (!leaf) break;
    }
    return XO_FAT_OK;
}

/* The rest of a fork's pieces, from the extents overflow B-tree. */
static u32 more(struct fork *f, u32 id, u32 need) {
    while (f->blocks < need) {
        if (!overflow.nodes || !overflow.depth || (!hfs.plus && f->blocks > 0xffffu)) return XO_FAT_BAD_CHAIN;
        struct search s = {id, 0, f->blocks};
        u32 leaf = 0, code = descend(&overflow, 0, &s, &leaf);
        if (code) return code;
        const u8 *n = node_at(&overflow, leaf);
        if (!n) return broken();
        u8 pieces[64];
        u32 found = 0, want = hfs.plus ? 64u : 12u;
        for (u32 i = 0; i < be16(n + 10) && !found; ++i) {
            u32 bytes = 0;
            struct search k;
            const u8 *r = record(&overflow, n, i, &bytes);
            if (!r || !extents_key(r, bytes, &k)) return XO_FAT_BAD_CHAIN;
            if (k.id != s.id || k.fork != s.fork || k.start != s.start) continue;
            u32 at = data_at(&overflow, r, bytes, 0);
            if (at == NONE || bytes - at < want) return XO_FAT_BAD_CHAIN;
            for (u32 b = 0; b < want; ++b) pieces[b] = r[at + b];
            found = 1;
        }
        u32 before = f->blocks;
        if (!found || take_pieces(f, pieces) || f->blocks == before) return XO_FAT_BAD_CHAIN;
    }
    return XO_FAT_OK;
}

/* A B-tree's header node, its numbers checked against its file. */
static u32 tree_open(struct tree *t) {
    u32 done = 0;
    t->nodes = 0;
    hfs.held = 0;
    if (t->fork->size < UNIT || fork_read(t->fork, 0, hfs.node, UNIT, &done)) return 1;
    const u8 *h = hfs.node;
    u32 size = be16(h + 32), nodes = be32(h + 36);
    if (h[8] != HEADER || be16(h + 10) < 3u || size < UNIT || size > NODE_MOST || (size & (size - 1u))
        || (!hfs.plus && size != UNIT))
        return 1;
    t->node = size;
    t->depth = be16(h + 14);
    t->root = be32(h + 16);
    t->first = be32(h + 24);
    t->max_key = be16(h + 34);
    t->variable = hfs.plus ? (be32(h + 52) & 4u) != 0 : 1u;
    if (!nodes || nodes > t->fork->size / size || t->depth > DEPTH_MOST || (t->depth && (!t->root || t->root >= nodes))
        || t->first >= nodes
        || (hfs.plus && (t->max_key < 6u || t->max_key > 516u)))
        return 1;
    t->nodes = nodes;
    return 0;
}

/* ---- folders and files, for kernel/fat.c ---- */

/* Latin-1's letters with a mark, as HFS Plus writes them (decomposed):
 * the mark, the capitals it goes on, what each becomes. */
static const struct {
    unsigned short mark;
    char letters[7];
    unsigned char made[6];
} marks[] = {
    {0x300, "AEIOU", {0xc0, 0xc8, 0xcc, 0xd2, 0xd9}},
    {0x301, "AEIOUY", {0xc1, 0xc9, 0xcd, 0xd3, 0xda, 0xdd}},
    {0x302, "AEIOU", {0xc2, 0xca, 0xce, 0xd4, 0xdb}},
    {0x303, "ANO", {0xc3, 0xd1, 0xd5}},
    {0x308, "AEIOU", {0xc4, 0xcb, 0xcf, 0xd6, 0xdc}},
    {0x30a, "A", {0xc5}},
    {0x327, "C", {0xc7}},
};

static u32 compose(u32 letter, u32 mark) {
    if (letter == 'y' && mark == 0x308u) return 0xffu;
    u32 small = letter >= 'a' && letter <= 'z', capital = small ? letter - 32u : letter;
    for (u32 m = 0; m < sizeof(marks) / sizeof(marks[0]); ++m) {
        if (marks[m].mark != mark) continue;
        for (u32 i = 0; marks[m].letters[i]; ++i)
            if ((u8)marks[m].letters[i] == capital) return marks[m].made[i] + (small ? 32u : 0u);
    }
    return 0;
}

/* HFS's names are in Mac OS Roman: its upper half in Latin-1, '?' where
 * Latin-1 has nothing near. */
static const u8 roman[128] = {
    0xc4, 0xc5, 0xc7, 0xc9, 0xd1, 0xd6, 0xdc, 0xe1, 0xe0, 0xe2, 0xe4, 0xe3, 0xe5, 0xe7, 0xe9, 0xe8,
    0xea, 0xeb, 0xed, 0xec, 0xee, 0xef, 0xf1, 0xf3, 0xf2, 0xf4, 0xf6, 0xf5, 0xfa, 0xf9, 0xfb, 0xfc,
    0x3f, 0xb0, 0xa2, 0xa3, 0xa7, 0x2e, 0xb6, 0xdf, 0xae, 0xa9, 0x3f, 0xb4, 0xa8, 0x3f, 0xc6, 0xd8,
    0x3f, 0xb1, 0x3f, 0x3f, 0xa5, 0xb5, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0xaa, 0xba, 0x3f, 0xe6, 0xf8,
    0xbf, 0xa1, 0xac, 0x3f, 0x3f, 0x3f, 0x3f, 0xab, 0xbb, 0x2e, 0xa0, 0xc0, 0xc3, 0xd5, 0x3f, 0x3f,
    0x2d, 0x2d, 0x22, 0x22, 0x27, 0x27, 0xf7, 0x3f, 0xff, 0x3f, 0x3f, 0x3f, 0x3c, 0x3e, 0x3f, 0x3f,
    0x3f, 0xb7, 0x2c, 0x22, 0x3f, 0xc2, 0xca, 0xc1, 0xcb, 0xc8, 0xcd, 0xce, 0xcf, 0xcc, 0xd3, 0xd4,
    0x3f, 0xd2, 0xda, 0xdb, 0xd9, 0x3f, 0x3f, 0x3f, 0xaf, 0x3f, 0x3f, 0x3f, 0xb8, 0x3f, 0x3f, 0x3f,
};

/* A name in Latin-1: from UTF-16 (HFS Plus, its marks put back on their
 * letters) or Mac OS Roman (HFS); what Latin-1 cannot say becomes '?'. */
static void name_of(const u8 *name, u32 length, char *out) {
    u32 n = 0;
    for (u32 i = 0; i < length && n < XO_FAT_NAME_BYTES - 1u; ++i) {
        u32 c = hfs.plus ? be16(name + 2u * i) : name[i];
        if (hfs.plus && c >= 0x300u && c <= 0x36fu) {
            u32 made = n ? compose((u8)out[n - 1u], c) : 0;
            if (made) out[n - 1u] = (char)made;
            continue;                       /* A mark without its Latin-1 letter: left out. */
        }
        if (!hfs.plus && c >= 0x80u) c = roman[c - 0x80u];
        out[n++] = c >= 0x20u && c <= 0xffu && c != 0x7fu && (c < 0x80u || c >= 0xa0u) ? (char)c : '?';
    }
    if (!n) out[n++] = '?';
    out[n] = 0;
}

/* What the Finder does not show. */
static u32 hidden(const u8 *name, u32 length, u32 flags) {
    if (flags & INVISIBLE) return 1;
    if (!length) return 0;
    u32 first = hfs.plus ? be16(name) : name[0];
    return first == '.' || first == 0u;
}

static u32 list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max, u32 *count,
                u32 *more_there) {
    (void)fs;
    hfs.unread = 0;
    u32 parent = directory ? directory : ROOT_ID, number = NONE, index = 0;
    u32 code = first_of(parent, &number, &index);
    if (code) return code;
    if (number == NONE) return XO_FAT_BAD_CHAIN;            /* Not even its thread. */
    if (hfs.lately[hfs.latest] != parent) {     /* Kept to find its files in later. */
        hfs.latest = (hfs.latest + 1u) % LATELY;
        hfs.lately[hfs.latest] = parent;
    }
    u32 seen = 0, threads = 0;
    for (u32 hop = 0; hop < catalog.nodes; ++hop) {
        const u8 *n = node_at(&catalog, number);
        if (!n) return broken();
        if (n[8] != LEAF) return XO_FAT_BAD_CHAIN;
        for (; index < be16(n + 10); ++index) {
            u32 bytes = 0, found = 0, length = 0;
            const u8 *name = 0, *r = record(&catalog, n, index, &bytes);
            if (!r || !catalog_key(r, bytes, &found, &name, &length)) return XO_FAT_BAD_CHAIN;
            if (found != parent) return found > parent ? XO_FAT_OK : XO_FAT_BAD_CHAIN;
            u32 at = data_at(&catalog, r, bytes, 0);
            if (at == NONE || bytes - at < 2u) return XO_FAT_BAD_CHAIN;
            const u8 *d = r + at;
            u32 left = bytes - at, type = hfs.plus ? be16(d) : d[0];
            if (type == 3u || type == 4u) {             /* The folder's own thread: one, and nameless. */
                if (length || ++threads > 1u) return XO_FAT_BAD_CHAIN;
                continue;
            }
            if (type != 1u && type != 2u) return XO_FAT_BAD_CHAIN;
            u32 folder = type == 1u, id, flags, size = 0;
            if (hfs.plus) {
                if (left < (folder ? 88u : 248u)) return XO_FAT_BAD_CHAIN;
                id = be32(d + 8);
                flags = be16(d + 56);
                if (!folder) size = be32(d + 88) ? NONE : be32(d + 92);
            } else {
                if (left < (folder ? 70u : 102u)) return XO_FAT_BAD_CHAIN;
                id = folder ? be32(d + 6) : be32(d + 20);
                flags = folder ? be16(d + 30) : be16(d + 12);
                if (!folder) size = be32(d + 26);
            }
            if (!id) return XO_FAT_BAD_CHAIN;
            if (hidden(name, length, flags)) continue;
            if (seen++ < skip) continue;
            if (*count >= max) {
                *more_there = 1;
                return XO_FAT_OK;
            }
            struct xo_fat_entry *e = &out[*count];
            name_of(name, length, e->name);
            e->directory = folder;
            e->size = size == NONE ? 0 : size;
            e->cluster = size == NONE ? 0 : id;         /* 4 GiB or more: shown empty, never read. */
            e->attributes = 0x01;                       /* Read-only, as everything here. */
            ++*count;
        }
        number = be32(n);
        index = 0;
        if (!number) return XO_FAT_OK;
    }
    return XO_FAT_BAD_CHAIN;
}

/* The record of file `id` among the children of `parent`, or in the whole
 * catalog when `parent` is 0: its size and its first pieces. MISSING when
 * it is not there. */
#define MISSING 100u
static u32 seek(u32 parent, u32 id, u8 *pieces, u32 *size) {
    u32 number = catalog.first, index = 0;
    if (parent) {
        u32 code = first_of(parent, &number, &index);
        if (code) return code;
    }
    for (u32 hop = 0; number && number != NONE && hop < catalog.nodes; ++hop) {
        const u8 *n = node_at(&catalog, number);
        if (!n) return broken();
        if (n[8] != LEAF) return XO_FAT_BAD_CHAIN;
        for (; index < be16(n + 10); ++index) {
            u32 bytes = 0, found = 0, length = 0;
            const u8 *name = 0, *r = record(&catalog, n, index, &bytes);
            if (!r || !catalog_key(r, bytes, &found, &name, &length)) return XO_FAT_BAD_CHAIN;
            if (parent && found != parent) return MISSING;     /* Not among them. */
            u32 at = data_at(&catalog, r, bytes, 0);
            if (at == NONE || bytes - at < 2u) return XO_FAT_BAD_CHAIN;
            const u8 *d = r + at;
            if ((hfs.plus ? be16(d) : d[0]) != 2u) continue;
            if (bytes - at < (hfs.plus ? 248u : 102u)) return XO_FAT_BAD_CHAIN;
            if ((hfs.plus ? be32(d + 8) : be32(d + 20)) != id) continue;
            if (hfs.plus && be32(d + 88)) return XO_FAT_BAD_CHAIN;     /* 4 GiB or more: never read. */
            *size = hfs.plus ? be32(d + 92) : be32(d + 26);
            const u8 *from = hfs.plus ? d + 104 : d + 74;
            for (u32 b = 0; b < (hfs.plus ? 64u : 12u); ++b) pieces[b] = from[b];
            return XO_FAT_OK;
        }
        number = be32(n);
        index = 0;
    }
    return MISSING;
}

/* The data fork of file `id`, kept until another file takes its place.
 * Its folder from its thread (HFS Plus always has one); else one of the
 * folders listed lately, the latest first (an HFS file seldom has a
 * thread); else the whole catalog, leaf after leaf. */
static u32 load(u32 id) {
    if (!id) return XO_FAT_BAD_CHAIN;
    if (file_fork.owner == id) return XO_FAT_OK;
    file_fork.owner = 0;
    u32 parent = 0, number = NONE, index = 0;
    u32 code = first_of(id, &number, &index);
    if (code) return code;
    if (number != NONE) {
        u32 bytes = 0, found = 0, length = 0;
        const u8 *name = 0, *n = node_at(&catalog, number), *r = n ? record(&catalog, n, index, &bytes) : 0;
        if (!r || !catalog_key(r, bytes, &found, &name, &length)) return broken();
        u32 at = data_at(&catalog, r, bytes, 0);
        if (found == id && !length && at != NONE && bytes - at >= (hfs.plus ? 8u : 14u)) {
            u32 type = hfs.plus ? be16(r + at) : r[at];
            if (type == 3u) return XO_FAT_BAD_CHAIN;    /* A folder. */
            if (type == 4u) parent = hfs.plus ? be32(r + at + 4u) : be32(r + at + 10u);
        }
    }
    u8 pieces[64];
    u32 size = 0;
    code = MISSING;
    if (parent) {
        code = seek(parent, id, pieces, &size);
    } else {
        for (u32 i = 0; i < LATELY && code == MISSING; ++i) {
            u32 folder = hfs.lately[(hfs.latest + LATELY - i) % LATELY];
            if (folder) code = seek(folder, id, pieces, &size);
        }
        if (code == MISSING) code = seek(0, id, pieces, &size);
    }
    if (code) return code == MISSING ? XO_FAT_BAD_CHAIN : code;
    fork_clear(&file_fork, 0, size);
    if (take_pieces(&file_fork, pieces)) return XO_FAT_BAD_CHAIN;
    code = more(&file_fork, id, needed(size));
    if (code) return code;
    file_fork.owner = id;
    return XO_FAT_OK;
}

static u32 file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    (void)fs;
    hfs.unread = 0;
    *done = 0;
    if (offset >= size) return XO_FAT_OK;
    if (bytes > size - offset) bytes = size - offset;
    u32 code = load(first);
    if (code) return code;
    if (size > file_fork.size) return XO_FAT_BAD_CHAIN;
    return fork_read(&file_fork, offset, out, bytes, done);
}

/* ---- the volume ---- */

/* The first Apple_HFS (or Apple_HFSX) partition of an Apple partition map,
 * in 512-byte units; NONE when there is none. The map's entries are `block`
 * bytes apart, as its first block says; then 512, as some discs have them. */
static u32 partition(u32 block) {
    const u32 sizes[2] = {block, UNIT};
    for (u32 s = 0; s < 2u; ++s) {
        u32 size = sizes[s];
        if (size < UNIT || size % UNIT || size > 16u * SECTOR || (s && size == block)) continue;
        u32 per = size / UNIT, entries = 1;
        for (u32 slot = 1; slot <= entries && slot <= MAP_MOST; ++slot) {
            const u8 *p = unit_at(slot * per);
            if (!p || p[0] != 'P' || p[1] != 'M') break;
            if (slot == 1u) entries = be32(p + 4);
            if (same(p + 48, "Apple_HFS", 32) || same(p + 48, "Apple_HFSX", 32)) {
                u32 first = be32(p + 8);
                return first <= (NONE - 4u) / per ? first * per : NONE;
            }
        }
    }
    return NONE;
}

static u32 refused(u32 stage, u32 code) {
    report.stage = stage;
    hfs.mounted = 0;
    return hfs.unread ? XO_FAT_READ_ERROR : code;
}

static u32 not_mac(u32 stage) {
    hfs.unread = 0;                             /* Not a Mac's disc, whatever could not be read. */
    return refused(stage, XO_FAT_NO_PARTITION);
}

u32 xo_hfs_mount(struct xo_fat *volume, xo_iso_read read, u32 last) {
    for (u32 i = 0; i < sizeof(report); ++i) ((u8 *)&report)[i] = 0;
    hfs.fast = 0;
    hfs.mounted = hfs.unread = hfs.cached = hfs.held_number = hfs.plus = hfs.latest = 0;
    for (u32 i = 0; i < LATELY; ++i) hfs.lately[i] = 0;
    hfs.held = 0;
    catalog_fork.owner = extents_fork.owner = file_fork.owner = 0;
    catalog.nodes = overflow.nodes = 0;
    if (!volume) return XO_FAT_READ_ERROR;
    for (u32 i = 0; i < sizeof(*volume); ++i) ((u8 *)volume)[i] = 0;
    if (!read) return XO_FAT_READ_ERROR;
    hfs.read = read;
    if (last == NONE) last = 0;
    hfs.limit = last ? last + 1u : NONE;

    u32 start = 0;
    const u8 *p = unit_at(0);
    if (p && p[0] == 'E' && p[1] == 'R') {      /* An Apple partition map. */
        report.mapped = 1;
        start = partition(be16(p + 2));
        if (start == NONE) return not_mac(XO_HFS_MAP);
    }
    report.start = start;
    p = unit_at(start + 2u);
    if (!p) return not_mac(XO_HFS_SIGNATURE);
    u8 head[UNIT];
    for (u32 i = 0; i < UNIT; ++i) head[i] = p[i];
    u32 sign = be16(head);
    if (sign != SIGN_HFS && sign != SIGN_PLUS && sign != SIGN_X) return not_mac(XO_HFS_SIGNATURE);

    if (sign == SIGN_HFS) {                     /* HFS, or the wrapper of an HFS Plus volume. */
        u32 size = be32(head + 20), first = be16(head + 28);
        report.kind = XO_HFS_KIND_HFS;
        report.block = size;
        if (!size || size % UNIT || size > BLOCK_MOST || start > NONE - 4u - first)
            return refused(XO_HFS_HEADER, XO_FAT_BAD_GEOMETRY);
        if (be16(head + 124) == SIGN_PLUS) {
            u32 at = be16(head + 126) * (size / UNIT);
            report.kind = XO_HFS_KIND_WRAPPED;
            if (start + first > NONE - 4u - at) return refused(XO_HFS_HEADER, XO_FAT_BAD_GEOMETRY);
            start += first + at;
            report.start = start;
            p = unit_at(start + 2u);
            if (!p) return refused(XO_HFS_HEADER, XO_FAT_BAD_GEOMETRY);
            for (u32 i = 0; i < UNIT; ++i) head[i] = p[i];
            if (be16(head) != SIGN_PLUS) return refused(XO_HFS_HEADER, XO_FAT_BAD_GEOMETRY);
            sign = SIGN_PLUS;
        } else {
            hfs.plus = 0;
            hfs.block = size;
            hfs.per = size / UNIT;
            hfs.base = start + first;
            hfs.total = be16(head + 18);
            report.files = be32(head + 84);
            report.folders = be32(head + 88);
            if (hfs.total > (NONE - hfs.base) / hfs.per) return refused(XO_HFS_HEADER, XO_FAT_BAD_GEOMETRY);
            fork_clear(&extents_fork, EXTENTS_ID, be32(head + 130));
            if (take_pieces(&extents_fork, head + 134)) return refused(XO_HFS_EXTENTS, XO_FAT_BAD_GEOMETRY);
            fork_clear(&catalog_fork, CATALOG_ID, be32(head + 146));
            if (take_pieces(&catalog_fork, head + 150)) return refused(XO_HFS_CATALOG, XO_FAT_BAD_GEOMETRY);
        }
    }
    if (sign != SIGN_HFS) {                     /* HFS Plus, HFSX. */
        u32 size = be32(head + 40), version = be16(head + 2);
        if (!report.kind) report.kind = sign == SIGN_X ? XO_HFS_KIND_X : XO_HFS_KIND_PLUS;
        report.block = size;
        if (version != (sign == SIGN_X ? 5u : 4u) || size < UNIT || size > BLOCK_MOST || (size & (size - 1u))
            || start > NONE - 4u)
            return refused(XO_HFS_HEADER, XO_FAT_BAD_GEOMETRY);
        hfs.plus = 1;
        hfs.block = size;
        hfs.per = size / UNIT;
        hfs.base = start;
        hfs.total = be32(head + 44);
        report.files = be32(head + 32);
        report.folders = be32(head + 36);
        if (hfs.total > (NONE - hfs.base) / hfs.per) return refused(XO_HFS_HEADER, XO_FAT_BAD_GEOMETRY);
        fork_clear(&extents_fork, EXTENTS_ID, be32(head + 196));
        if (be32(head + 192) || take_pieces(&extents_fork, head + 208)) return refused(XO_HFS_EXTENTS, XO_FAT_BAD_GEOMETRY);
        fork_clear(&catalog_fork, CATALOG_ID, be32(head + 276));
        if (be32(head + 272) || take_pieces(&catalog_fork, head + 288)) return refused(XO_HFS_CATALOG, XO_FAT_BAD_GEOMETRY);
    }

    if (extents_fork.blocks < needed(extents_fork.size) || (extents_fork.size && tree_open(&overflow)))
        return refused(XO_HFS_EXTENTS, XO_FAT_BAD_GEOMETRY);
    if (more(&catalog_fork, CATALOG_ID, needed(catalog_fork.size)) || tree_open(&catalog) || !catalog.depth)
        return refused(XO_HFS_CATALOG, XO_FAT_BAD_GEOMETRY);
    report.node = catalog.node;

    u32 number = NONE, index = 0, bytes = 0, found = 0, length = 0;
    const u8 *name = 0, *n = 0, *r = 0;
    if (first_of(ROOT_ID, &number, &index) || number == NONE || !(n = node_at(&catalog, number))
        || !(r = record(&catalog, n, index, &bytes)) || !catalog_key(r, bytes, &found, &name, &length)
        || found != ROOT_ID || length)
        return refused(XO_HFS_ROOT, XO_FAT_BAD_GEOMETRY);
    u32 at = data_at(&catalog, r, bytes, 0);
    if (at == NONE || bytes - at < 2u || (hfs.plus ? be16(r + at) : r[at]) != 3u)
        return refused(XO_HFS_ROOT, XO_FAT_BAD_GEOMETRY);
    hfs.mounted = 1;
    report.stage = XO_HFS_MOUNTED;
    volume->list = list;
    volume->file = file;
    volume->mounted = 1;
    return XO_FAT_OK;
}

void xo_hfs_fast(xo_iso_run run) { hfs.fast = run; }

const struct xo_hfs_report *xo_hfs_report(void) { return &report; }

u32 xo_hfs_place(u32 which, u32 *sector_at, u32 *count) {
    hfs.unread = 0;
    if (!sector_at || !count || !hfs.mounted || load(which) || !file_fork.count) return 1;
    u32 unit = hfs.base + file_fork.piece[0].start * hfs.per, blocks = file_fork.piece[0].count;
    if (unit & 3u) return 1;                    /* Not on a sector of the disc: not measured. */
    u32 sectors = blocks >= 262144u / hfs.per ? 65536u : blocks * hfs.per / 4u;
    if (!sectors) return 1;
    *sector_at = unit >> 2;
    *count = sectors;
    return 0;
}
