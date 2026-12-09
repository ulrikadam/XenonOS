#include "udf.h"

/* UDF reader (ECMA-167 3rd edition, OSTA UDF 1.02 to 2.60), read only.
 * V1.7.0 (M136, the user's decision of 5 December 2026: "Les deux d'un
 * coup", after a data DVD that XenonOS could not read). Written from the
 * public standards; what Linux's udf driver checks is checked here too.
 *
 * The way in: the recognition sequence (sector 16, or 16 after the start of
 * the last session), an anchor (256, the session's 256, the last sector,
 * 256 before it, 512), the volume descriptors it points to (main, then
 * reserve), the partition maps (plain; virtual, through the allocation
 * table at the end of the disc; sparable; metadata), the file set, the root.
 * Files: file entries plain and extended, through indirect entries, their
 * allocation descriptors (short, long, extended, the data embedded in the
 * entry, continued in allocation extents), and folders' file identifiers.
 *
 * Every value read from the disc is checked before it is used: each tag
 * (its kind, checksum, version, place, and its CRC when the sector holds
 * what it covers), every length against the sector or the file, every count
 * against a fixed bound, every chain against a number of hops. Folders and
 * files are named by the place of their entry, ((map << 28) | block) + 1. */

#define SECTOR XO_ISO_SECTOR_BYTES
#define NONE 0xffffffffu
#define MAPS 4u
#define HOPS 32u                            /* Indirect entries, allocation extents, pointers: at most. */
#define SPARES 128u                         /* Packets moved elsewhere, kept in memory. */
#define BLOCK_BITS 0x0fffffffu

enum { PLAIN = XO_UDF_MAP_PLAIN, VIRTUAL, SPARABLE, METADATA };

/* A piece of a file: `length` bytes, its two top bits the kind (0: recorded;
 * 1 and 2: read as zeros), from `block` of partition map `part`. */
struct run {
    u32 part, block, length;
};

/* The entry of one file and the pieces of its data, kept until another
 * file takes their place. */
struct runs {
    u32 owner;                              /* The file they describe; 0: none. */
    u32 count, most;
    u32 type;                               /* The entry's file type: 4 a folder, 5 a file. */
    u32 size, big;                          /* Bytes; big: 4 GiB or more. */
    u32 embedded, part, block, offset;      /* Data inside the entry: its place, where in its sector. */
    struct run *run;
};

static struct run file_run[64], dir_run[32], vat_run[8], meta_run[16];
static struct runs file_runs = {.most = 64, .run = file_run};
static struct runs dir_runs = {.most = 32, .run = dir_run};
static struct runs vat_runs = {.most = 8, .run = vat_run};
static struct runs meta_runs = {.most = 16, .run = meta_run};

static struct {
    xo_iso_read read;
    xo_iso_run fast;
    u32 limit;                              /* Sectors of the disc; NONE when the drive did not say. */
    u32 unread;                             /* A read failed at the drive (not bad data). */
    u32 maps;
    struct {
        u32 kind, number, start, length;
        u32 base;                           /* Virtual, metadata: the plain map of the same partition. */
        u32 packet;                         /* Sparable: blocks a packet. */
        u32 old;                            /* Virtual: the table of UDF 1.50. */
    } map[MAPS];
    u32 root;
    u32 vat_header, vat_entries;
    u32 spares, spare_from[SPARES], spare_to[SPARES];
    u32 cached[2];                          /* Sector + 1 held in each buffer; 0: none. */
    u8 data[2][SECTOR];                     /* 0: descriptors and tables; 1: folders' and files' data. */
} udf;

static struct xo_udf_report report;

static u32 le16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 le32(const u8 *p) { return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

static const u8 *sector(u32 slot, u32 number) {
    if (number == NONE || number >= udf.limit) return 0;
    if (udf.cached[slot] != number + 1u) {
        udf.cached[slot] = 0;
        if (udf.read(number, udf.data[slot])) {
            udf.unread = 1;
            return 0;
        }
        udf.cached[slot] = number + 1u;
    }
    return udf.data[slot];
}

/* Nothing usable: the drive's fault, or the disc's. */
static u32 broken(void) { return udf.unread ? XO_FAT_READ_ERROR : XO_FAT_BAD_CHAIN; }

/* `text` at `p`, and nothing after it in a field of `room` bytes. */
static u32 same(const u8 *p, const char *text, u32 room) {
    u32 n = 0;
    for (; text[n]; ++n)
        if (n >= room || p[n] != (u8)text[n]) return 0;
    return n == room || p[n] == 0;
}

/* CRC-ITU-T (x^16 + x^12 + x^5 + 1, from 0), as ECMA-167 7.2.6. */
static u32 crc_itu(const u8 *p, u32 bytes) {
    u32 crc = 0;
    for (u32 i = 0; i < bytes; ++i) {
        crc ^= (u32)p[i] << 8;
        for (u32 bit = 0; bit < 8u; ++bit)
            crc = (crc & 0x8000u) ? (((crc << 1) ^ 0x1021u) & 0xffffu) : ((crc << 1) & 0xffffu);
    }
    return crc;
}

/* A descriptor's tag (ECMA-167 3/7.2): its kind, its checksum, its version. */
static u32 tag_ok(const u8 *p, u32 kind) {
    if (!p || le16(p) != kind) return 0;
    u32 sum = 0;
    for (u32 i = 0; i < 16u; ++i)
        if (i != 4u) sum += p[i];
    u32 version = le16(p + 2);
    return (sum & 0xffu) == p[4] && (version == 2u || version == 3u);
}

/* And where it says it lies; its CRC when the sector holds what it covers
 * (as Linux's udf_read_tagged). */
static u32 tagged(const u8 *p, u32 kind, u32 where) {
    if (!tag_ok(p, kind) || le32(p + 12) != where) return 0;
    u32 covered = le16(p + 10);
    return 16u + covered > SECTOR || crc_itu(p + 16, covered) == le16(p + 8);
}

static u32 pack(u32 part, u32 block) {
    return part < udf.maps && block < BLOCK_BITS ? ((part << 28) | block) + 1u : 0;
}

static u32 unpack(u32 code, u32 *part, u32 *block) {
    if (!code) return 0;
    *part = (code - 1u) >> 28;
    *block = (code - 1u) & BLOCK_BITS;
    return *part < udf.maps;
}

/* ---- where a block of a partition lies on the disc ---- */

static u32 content(struct runs *r, u32 slot, u32 offset, u8 *out, u32 bytes, u32 *done);

/* The allocation table's entry for virtual block `block`. */
static u32 vat_entry(u32 block) {
    u8 word[4];
    u32 got = 0;
    if (block >= udf.vat_entries) return NONE;
    if (content(&vat_runs, 0, udf.vat_header + block * 4u, word, 4u, &got) || got != 4u) return NONE;
    return le32(word);
}

/* Block `block` of the metadata partition, as a block of its own partition. */
static u32 meta_block(u32 block) {
    for (u32 i = 0; i < meta_runs.count; ++i) {
        u32 blocks = ((meta_run[i].length & 0x3fffffffu) + SECTOR - 1u) / SECTOR;
        if (block < blocks) {
            if (meta_run[i].length >> 30 || block > NONE - meta_run[i].block) return NONE;
            return meta_run[i].block + block;
        }
        block -= blocks;
    }
    return NONE;
}

/* The disc's sector for `block` of partition map `part`; NONE when it has none. */
static u32 place(u32 part, u32 block, u32 depth) {
    if (part >= udf.maps || depth > 1u) return NONE;
    u32 kind = udf.map[part].kind;
    if (kind == VIRTUAL || kind == METADATA) {
        u32 at = kind == VIRTUAL ? vat_entry(block) : meta_block(block);
        return at == NONE ? NONE : place(udf.map[part].base, at, depth + 1u);
    }
    if (block >= udf.map[part].length) return NONE;
    if (kind == SPARABLE) {
        u32 packet = block - block % udf.map[part].packet;
        for (u32 i = 0; i < udf.spares; ++i)
            if (udf.spare_from[i] == packet) return udf.spare_to[i] + (block - packet);
    }
    return udf.map[part].start + block;
}

/* ---- file entries and their pieces ---- */

/* The file entry at `block` of `part`, followed through indirect entries;
 * *part and *block then say where it was found. In buffer 0. */
static const u8 *entry(u32 *part, u32 *block) {
    for (u32 hop = 0; hop < HOPS; ++hop) {
        const u8 *p = sector(0, place(*part, *block, 0));
        if (tagged(p, 259u, *block)) {                  /* An indirect entry: the entry is elsewhere. */
            *part = le16(p + 44);
            *block = le32(p + 40);
            continue;
        }
        if (!tagged(p, 261u, *block) && !tagged(p, 266u, *block)) return 0;
        if (le16(p + 20) != 4096u) return p;
        /* Strategy 4096: a newer entry may follow, by an indirect entry in
         * the next block (as Linux's udf_read_inode). A look that fails is
         * no fault of the disc's. */
        u32 unread = udf.unread;
        const u8 *next = sector(0, place(*part, *block + 1u, 0));
        udf.unread = unread;
        if (tagged(next, 259u, *block + 1u)) {
            *part = le16(next + 44);
            *block = le32(next + 40);
            continue;
        }
        return sector(0, place(*part, *block, 0));     /* Read again: the look took its buffer. */
    }
    return 0;
}

/* Reads the entry of `code` and the pieces of its data into `r`. */
static u32 load(struct runs *r, u32 code) {
    if (code && r->owner == code) return XO_FAT_OK;
    r->owner = r->count = r->embedded = r->type = r->size = r->big = 0;
    u32 part = 0, block = 0;
    if (!unpack(code, &part, &block)) return XO_FAT_BAD_CHAIN;
    const u8 *p = entry(&part, &block);
    if (!p) return broken();
    u32 base = le16(p) == 266u ? 216u : 176u;
    u32 extra = le32(p + base - 8u), ads = le32(p + base - 4u);
    if (extra > SECTOR - base || ads > SECTOR - base - extra) return XO_FAT_BAD_CHAIN;
    r->type = p[27];
    r->size = le32(p + 56);
    r->big = le32(p + 60) != 0;
    u32 how = le16(p + 34) & 7u;
    if (how == 3u) {                                    /* The data inside the entry. */
        if (r->big || r->size > ads) return XO_FAT_BAD_CHAIN;
        r->embedded = 1;
        r->part = part;
        r->block = block;
        r->offset = base + extra;
        r->owner = code;
        return XO_FAT_OK;
    }
    if (how > 2u) return XO_FAT_BAD_CHAIN;
    u32 step = how == 0u ? 8u : how == 1u ? 16u : 20u, hops = 0;
    const u8 *list = p + base + extra;
    while (ads >= step) {
        u32 length = le32(list), bytes = length & 0x3fffffffu, at, in;
        if (!bytes) break;                              /* The end of the descriptors. */
        if (how == 0u) {
            at = le32(list + 4);
            in = part;                                  /* Short: the entry's own partition. */
        } else if (how == 1u) {
            at = le32(list + 4);
            in = le16(list + 8);
        } else {
            at = le32(list + 12);
            in = le16(list + 16);
        }
        if (length >> 30 == 3u) {                       /* They go on in an allocation extent. */
            if (++hops > HOPS) return XO_FAT_BAD_CHAIN;
            const u8 *more = sector(0, place(in, at, 0));
            if (!tagged(more, 258u, at)) return broken();
            ads = le32(more + 20);
            if (ads > SECTOR - 24u) return XO_FAT_BAD_CHAIN;
            list = more + 24;
            continue;
        }
        if (r->count >= r->most || in >= udf.maps) return XO_FAT_BAD_CHAIN;
        r->run[r->count].part = in;
        r->run[r->count].block = at;
        r->run[r->count].length = length;
        r->count++;
        list += step;
        ads -= step;
    }
    r->owner = code;
    return XO_FAT_OK;
}

/* `bytes` of the data `r` describes, from `offset`, into `out`, the sectors
 * through buffer `slot`; whole sectors straight into `out` by runs. */
static u32 content(struct runs *r, u32 slot, u32 offset, u8 *out, u32 bytes, u32 *done) {
    *done = 0;
    if (offset > r->size || bytes > r->size - offset) return XO_FAT_BAD_CHAIN;
    if (r->embedded) {
        const u8 *p = sector(0, place(r->part, r->block, 0));
        if (!p) return broken();
        for (u32 i = 0; i < bytes; ++i) out[i] = p[r->offset + offset + i];
        *done = bytes;
        return XO_FAT_OK;
    }
    u32 start = 0;                                      /* Where the current piece begins in the file. */
    for (u32 i = 0; i < r->count && *done < bytes; ++i) {
        u32 length = r->run[i].length & 0x3fffffffu;
        if (length > NONE - start) break;
        u32 end = start + length;
        while (*done < bytes && offset + *done < end) {
            u32 position = offset + *done, within = position - start, take = end - position;
            if (take > bytes - *done) take = bytes - *done;
            if (r->run[i].length >> 30) {               /* Not recorded: zeros. */
                for (u32 k = 0; k < take; ++k) out[*done + k] = 0;
                *done += take;
                continue;
            }
            u32 block = within / SECTOR, at = within % SECTOR;
            if (block > NONE - r->run[i].block) return XO_FAT_BAD_CHAIN;
            u32 first = place(r->run[i].part, r->run[i].block + block, 0);
            if (first == NONE) return broken();
            if (udf.fast && !at && take >= 2u * SECTOR) {
                u32 count = 1;
                while (count < XO_ISO_RUN && (count + 1u) * SECTOR <= take && block + count > block
                       && place(r->run[i].part, r->run[i].block + block + count, 0) == first + count)
                    ++count;
                if (count >= 2u && first < udf.limit && count <= udf.limit - first) {
                    if (udf.fast(first, count, out + *done)) return XO_FAT_READ_ERROR;
                    *done += count * SECTOR;
                    continue;
                }
            }
            const u8 *data = sector(slot, first);
            if (!data) return broken();
            if (take > SECTOR - at) take = SECTOR - at;
            for (u32 k = 0; k < take; ++k) out[*done + k] = data[at + k];
            *done += take;
        }
        start = end;
    }
    return *done < bytes ? XO_FAT_BAD_CHAIN : XO_FAT_OK;
}

/* ---- folders and files, for kernel/fat.c ---- */

/* A name in OSTA compressed Unicode: 8 bits (8, 254) or 16 bits (16, 255)
 * a character; what Latin-1 cannot say becomes '?'. */
static void name_of(const u8 *raw, u32 bytes, char *out) {
    u32 n = 0, wide = bytes && (raw[0] == 16u || raw[0] == 255u);
    if (bytes && (wide || raw[0] == 8u || raw[0] == 254u)) {
        for (u32 i = 1; i + wide < bytes && n < XO_FAT_NAME_BYTES - 1u; i += 1u + wide) {
            u32 code = wide ? ((u32)raw[i] << 8) | raw[i + 1u] : raw[i];
            out[n++] = (code >= 0x20u && code <= 0xffu && code != 0x7fu) ? (char)code : '?';
        }
    }
    if (!n) out[n++] = '?';
    out[n] = 0;
}

static u32 list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max, u32 *count,
                u32 *more) {
    (void)fs;
    udf.unread = 0;
    u32 code = load(&dir_runs, directory ? directory : udf.root);
    if (code) return code;
    if (dir_runs.type != 4u || dir_runs.big) return XO_FAT_BAD_CHAIN;
    /* V1.23.4 (the review of 7 December 2026): 1 MiB of entries at most, as an ISO 9660 folder
     * (kernel/iso.c): a disc made on purpose could keep the kernel reading for ever. */
    if (dir_runs.size > 0x100000u) return XO_FAT_BAD_CHAIN;
    u32 seen = 0, size = dir_runs.size;
    for (u32 offset = 0; size - offset >= 38u;) {
        u8 head[38], raw[256];
        u32 got = 0;
        code = content(&dir_runs, 1u, offset, head, 38u, &got);
        if (code) return code;
        if (!tag_ok(head, 257u)) return XO_FAT_BAD_CHAIN;
        u32 traits = head[18], name_bytes = head[19], use = le16(head + 36);
        u32 length = (38u + use + name_bytes + 3u) & ~3u, named = offset + 38u + use;
        if (38u + use + name_bytes > size - offset) return XO_FAT_BAD_CHAIN;
        offset += length < size - offset ? length : size - offset;
        if (traits & 0x0cu) continue;                   /* Deleted, or the parent folder. */
        u32 part = le16(head + 28), block = le32(head + 24), whose = pack(part, block);
        if (!whose) return XO_FAT_BAD_CHAIN;
        if (seen++ < skip) continue;
        if (*count >= max) {
            *more = 1;
            return XO_FAT_OK;
        }
        if (name_bytes) {
            code = content(&dir_runs, 1u, named, raw, name_bytes, &got);
            if (code) return code;
        }
        struct xo_fat_entry *e = &out[*count];
        name_of(raw, name_bytes, e->name);
        e->directory = (traits & 2u) != 0;
        e->size = 0;
        e->cluster = whose;
        e->attributes = 0x01;                           /* Read-only, as everything here. */
        if (!e->directory) {
            const u8 *p = entry(&part, &block);
            if (!p) return broken();
            if (le32(p + 60)) e->cluster = 0;           /* 4 GiB or more: shown empty, never read. */
            else e->size = le32(p + 56);
        }
        ++*count;
    }
    return XO_FAT_OK;
}

static u32 file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    (void)fs;
    udf.unread = 0;
    if (offset >= size) return XO_FAT_OK;
    if (bytes > size - offset) bytes = size - offset;
    u32 code = load(&file_runs, first);
    if (code) return code;
    if (file_runs.big || size > file_runs.size) return XO_FAT_BAD_CHAIN;
    return content(&file_runs, 1u, offset, out, bytes, done);
}

/* ---- the volume ---- */

/* The recognition sequence from `from` (ECMA-167 2/8.3): NSR02 or NSR03 needed. */
static u32 recognise(u32 from) {
    static const char names[7][6] = {"BEA01", "NSR02", "NSR03", "TEA01", "CD001", "BOOT2", "CDW02"};
    u32 found = 0;
    for (u32 i = 0; i < 32u; ++i) {
        const u8 *p = sector(0, from + i);
        if (!p) break;
        u32 which = 7u;
        for (u32 k = 0; k < 7u && which == 7u; ++k) {
            u32 alike = 1;
            for (u32 c = 0; c < 5u; ++c) alike &= p[1 + c] == (u8)names[k][c];
            if (alike) which = k;
        }
        if (which == 7u) break;
        found |= 1u << which;
        if (which == 3u) break;                         /* TEA01 closes it. */
    }
    report.recognised |= found;
    return (found & 6u) != 0;
}

/* What the volume descriptors say. */
struct found {
    u32 parts, number[MAPS], start[MAPS], length[MAPS];
    u32 logical, sequence, block, revision, set_block, set_part, map_bytes, map_count;
    u8 maps[256];
};

/* Walks one volume descriptor sequence; 1 when it named a partition and a logical volume. */
static u32 sequence(struct found *f, u32 at, u32 bytes) {
    u32 hops = 0, blocks = bytes / SECTOR;
    for (u32 i = 0; i < blocks && i < 64u;) {
        u32 where = at + i;
        const u8 *p = sector(0, where);
        if (!p || !tagged(p, le16(p), where)) break;
        u32 kind = le16(p);
        if (kind == 8u) break;                          /* The terminator. */
        if (kind == 3u) {                               /* A pointer to the sequence's next extent. */
            if (++hops > 8u) break;
            blocks = le32(p + 20) / SECTOR;
            at = le32(p + 24);
            i = 0;
            continue;
        }
        ++i;
        if (kind == 5u) {                               /* A partition. */
            u32 number = le16(p + 22), known = 0;
            for (u32 k = 0; k < f->parts; ++k) known |= f->number[k] == number;
            if (known || f->parts >= MAPS) continue;
            f->number[f->parts] = number;
            f->start[f->parts] = le32(p + 188);
            f->length[f->parts] = le32(p + 192);
            f->parts++;
        } else if (kind == 6u) {                        /* The logical volume: the newest one. */
            u32 number = le32(p + 16);
            if (f->logical && number < f->sequence) continue;
            f->logical = 1;
            f->sequence = number;
            f->block = le32(p + 212);
            f->revision = same(p + 217, "*OSTA UDF Compliant", 23u) ? le16(p + 240) : 0;
            f->set_block = le32(p + 252);
            f->set_part = le16(p + 256);
            f->map_bytes = le32(p + 264);
            f->map_count = le32(p + 268);
            for (u32 k = 0; k < sizeof(f->maps); ++k) f->maps[k] = p[440 + k];
        }
    }
    return f->logical && f->parts;
}

static u32 sparing(const u8 *m, u32 part) {
    u32 packet = le16(m + 40), tables = m[42];
    if (!packet || packet > 256u || !tables || tables > 4u) return 0;
    udf.map[part].packet = packet;
    for (u32 t = 0; t < tables; ++t) {
        u32 where = le32(m + 48 + 4u * t), kept = 0;
        const u8 *p = sector(0, where);
        if (!tagged(p, 0u, where) || !same(p + 17, "*UDF Sparing Table", 23u)) continue;
        u32 entries = le16(p + 48);
        if (56u + entries * 8u > SECTOR) continue;
        for (u32 e = 0; e < entries; ++e) {
            u32 from = le32(p + 56 + 8u * e), to = le32(p + 60 + 8u * e);
            if (from >= 0xfffffff0u) continue;          /* Free, or a bad packet: nothing moved there. */
            if (kept >= SPARES || from % packet || to >= udf.limit || packet > udf.limit - to) return 0;
            udf.spare_from[kept] = from;
            udf.spare_to[kept] = to;
            udf.spares = ++kept;
        }
        return 1;
    }
    return 0;
}

/* The virtual allocation table: its entry is the last block written, or
 * one of the three before it (as Linux's udf_find_vat_block). */
static u32 vat(u32 part, u32 last) {
    u32 base = udf.map[part].base, start = udf.map[base].start;
    for (u32 back = 0; back < 4u && last >= start + back; ++back) {
        u32 code = pack(base, last - back - start), ok = 1, got = 0;
        vat_runs.owner = 0;
        if (!code || load(&vat_runs, code) || vat_runs.big) continue;
        for (u32 i = 0; i < vat_runs.count; ++i) ok &= vat_runs.run[i].part == base;
        if (!ok || (vat_runs.embedded && vat_runs.part != base)) continue;
        u32 header = 0, size = vat_runs.size;
        if (!udf.map[part].old) {                       /* UDF 2.00 and after: a header first. */
            u8 head[2];
            if (vat_runs.type != 248u || content(&vat_runs, 0, 0, head, 2u, &got)) continue;
            header = le16(head);
            if (header < 152u || header > size) continue;
        } else {                                        /* UDF 1.50: a name and a number last. */
            u8 tail[24];
            if (size < 40u || content(&vat_runs, 0, size - 36u, tail, 24u, &got)) continue;
            if (!same(tail + 1, "*UDF Virtual Alloc Tbl", 23u)) continue;
            size -= 36u;
        }
        if ((size - header) / 4u == 0u) continue;
        udf.vat_header = header;
        udf.vat_entries = (size - header) / 4u;
        return 1;
    }
    return 0;
}

static u32 metadata(const u8 *m, u32 part) {
    u32 base = udf.map[part].base, where[2] = {le32(m + 40), le32(m + 44)};
    for (u32 k = 0; k < 2u; ++k) {                      /* The file, then its mirror. */
        u32 code = pack(base, where[k]), ok = 1;
        meta_runs.owner = 0;
        if (!code || load(&meta_runs, code) || meta_runs.embedded || meta_runs.big || meta_runs.type != 250u + k)
            continue;
        for (u32 i = 0; i < meta_runs.count; ++i) ok &= meta_runs.run[i].part == base;
        if (ok && meta_runs.count) return 1;
    }
    meta_runs.count = 0;
    return 0;
}

static u32 maps(const struct found *f, u32 last) {
    u32 at = 0, places[MAPS];
    if (!f->map_count || f->map_count > MAPS || f->map_bytes > sizeof(f->maps)) return XO_UDF_MAPS;
    for (u32 i = 0; i < f->map_count; ++i) {
        if (at + 2u > f->map_bytes) return XO_UDF_MAPS;
        const u8 *m = f->maps + at;
        u32 type = m[0], length = m[1], kind = 0, number = 0;
        if (length < 6u || length > f->map_bytes - at) return XO_UDF_MAPS;
        if (type == 1u && length == 6u) {
            kind = PLAIN;
            number = le16(m + 4);
        } else if (type == 2u && length == 64u) {
            number = le16(m + 38);
            kind = same(m + 5, "*UDF Virtual Partition", 23u)    ? VIRTUAL
                 : same(m + 5, "*UDF Sparable Partition", 23u) ? SPARABLE
                 : same(m + 5, "*UDF Metadata Partition", 23u) ? METADATA : 0u;
        }
        report.maps |= (kind ? kind : (u32)XO_UDF_MAP_OTHER) << (4u * i);
        if (!kind) return XO_UDF_MAPS;
        u32 k = 0;
        while (k < f->parts && f->number[k] != number) ++k;
        if (k == f->parts || f->start[k] >= udf.limit || f->length[k] > NONE - f->start[k]) return XO_UDF_MAPS;
        udf.map[i].kind = kind;
        udf.map[i].number = number;
        udf.map[i].start = f->start[k];
        udf.map[i].length = f->length[k];
        udf.map[i].base = i;
        udf.map[i].packet = 1;
        udf.map[i].old = kind == VIRTUAL && le16(m + 28) < 0x0200u;
        places[i] = at;
        at += length;
    }
    udf.maps = f->map_count;
    u32 kinds = 0;
    for (u32 i = 0; i < udf.maps; ++i) {
        u32 kind = udf.map[i].kind;
        if (kind != PLAIN && (kinds & (1u << kind))) return XO_UDF_MAPS;     /* One of each, at most. */
        kinds |= 1u << kind;
        if (kind != VIRTUAL && kind != METADATA) continue;
        u32 b = 0;
        while (b < udf.maps && !(udf.map[b].number == udf.map[i].number
                                 && (udf.map[b].kind == PLAIN || udf.map[b].kind == SPARABLE)))
            ++b;
        if (b == udf.maps) return XO_UDF_MAPS;
        udf.map[i].base = b;
    }
    for (u32 i = 0; i < udf.maps; ++i)
        if (udf.map[i].kind == SPARABLE && !sparing(f->maps + places[i], i)) return XO_UDF_SPARING;
    for (u32 i = 0; i < udf.maps; ++i)
        if (udf.map[i].kind == METADATA && !metadata(f->maps + places[i], i)) return XO_UDF_METADATA;
    for (u32 i = 0; i < udf.maps; ++i)
        if (udf.map[i].kind == VIRTUAL && (!last || !vat(i, last))) return XO_UDF_VAT;
    return 0;
}

static u32 refused(u32 stage, u32 code) {
    report.stage = stage;
    udf.maps = 0;
    return udf.unread ? XO_FAT_READ_ERROR : code;
}

u32 xo_udf_mount(struct xo_fat *volume, xo_iso_read read, u32 last, u32 session) {
    for (u32 i = 0; i < sizeof(report); ++i) ((u8 *)&report)[i] = 0;
    udf.fast = 0;
    udf.maps = udf.root = udf.spares = udf.vat_entries = udf.vat_header = udf.unread = 0;
    udf.cached[0] = udf.cached[1] = 0;
    file_runs.owner = dir_runs.owner = vat_runs.owner = meta_runs.owner = 0;
    meta_runs.count = 0;
    if (!volume) return XO_FAT_READ_ERROR;
    for (u32 i = 0; i < sizeof(*volume); ++i) ((u8 *)volume)[i] = 0;
    if (!read) return XO_FAT_READ_ERROR;
    udf.read = read;
    if (last == NONE) last = 0;
    udf.limit = last ? last + 1u : NONE;
    report.sectors = last ? last + 1u : 0;
    if (session >= NONE - 512u || (last && session > last)) session = 0;

    if (!recognise(16u) && !(session > 16u && recognise(session + 16u))) {
        udf.unread = 0;                         /* Not a UDF disc, whatever could not be read. */
        return refused(XO_UDF_RECOGNITION, XO_FAT_NO_PARTITION);
    }

    const u32 anchors[5] = {session ? session + 256u : NONE, 256u, last ? last : NONE,
                            last >= 256u ? last - 256u : NONE, 512u};
    const u8 *p = 0;
    for (u32 i = 0; i < 5u && !report.anchor; ++i) {
        p = sector(0, anchors[i]);
        if (tagged(p, 2u, anchors[i])) report.anchor = anchors[i];
    }
    if (!report.anchor) return refused(XO_UDF_ANCHOR, XO_FAT_BAD_GEOMETRY);
    u32 main_bytes = le32(p + 16), main_at = le32(p + 20), spare_bytes = le32(p + 24), spare_at = le32(p + 28);

    struct found f;
    for (u32 i = 0; i < sizeof(f); ++i) ((u8 *)&f)[i] = 0;
    if (!sequence(&f, main_at, main_bytes)) {
        for (u32 i = 0; i < sizeof(f); ++i) ((u8 *)&f)[i] = 0;
        if (!sequence(&f, spare_at, spare_bytes)) return refused(XO_UDF_VOLUME, XO_FAT_BAD_GEOMETRY);
    }
    report.revision = f.revision;
    if (f.block != SECTOR) return refused(XO_UDF_BLOCK, XO_FAT_BAD_GEOMETRY);
    u32 stage = maps(&f, last);
    if (stage) return refused(stage, XO_FAT_BAD_GEOMETRY);

    u32 set_part = f.set_part, set_block = f.set_block;
    p = sector(0, place(set_part, set_block, 0));
    if (!tagged(p, 256u, set_block)) return refused(XO_UDF_FILE_SET, XO_FAT_BAD_GEOMETRY);
    u32 root = pack(le16(p + 408), le32(p + 404));
    if (!root || load(&dir_runs, root) || dir_runs.type != 4u || dir_runs.big)
        return refused(XO_UDF_ROOT, XO_FAT_BAD_GEOMETRY);
    udf.root = root;
    report.stage = XO_UDF_MOUNTED;
    volume->list = list;
    volume->file = file;
    volume->mounted = 1;
    return XO_FAT_OK;
}

void xo_udf_fast(xo_iso_run run) { udf.fast = run; }

const struct xo_udf_report *xo_udf_report(void) { return &report; }

u32 xo_udf_place(u32 which, u32 *sector_at, u32 *count) {
    udf.unread = 0;
    if (!sector_at || !count || !udf.maps || load(&file_runs, which) || file_runs.embedded || !file_runs.count)
        return 1;
    const struct run *r = &file_run[0];
    if (r->length >> 30) return 1;
    u32 first = place(r->part, r->block, 0), blocks = ((r->length & 0x3fffffffu) + SECTOR - 1u) / SECTOR, n = 1;
    if (first == NONE) return 1;
    while (n < blocks && n < 65536u && r->block + n > r->block && place(r->part, r->block + n, 0) == first + n) ++n;
    *sector_at = first;
    *count = n;
    return 0;
}
