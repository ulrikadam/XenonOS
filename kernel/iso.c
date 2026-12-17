#include "iso.h"

/* ISO 9660 reader (ECMA-119), with the Joliet names (16-bit characters)
 * when the disc has them. Read only, like the discs themselves.
 *
 * Everything on a disc is untrusted: each length is checked against the
 * sector it sits in and against the size of the disc before it is used.
 *
 * The volume is offered through the same two calls as the USB key
 * (xo_fat_list, xo_fat_read): a folder or a file is named by the number of
 * its first sector, where the key uses a cluster number.
 */
#define SECTOR XO_ISO_SECTOR_BYTES
#define FOLDER_LIMIT 0x100000u              /* 1 MiB of entries: more is taken as damage. */

static struct {
    xo_iso_read read;
    xo_iso_run run;                         /* Whole sectors of a file, by runs (M98); 0: one at a time. */
    u32 sectors;                            /* Size of the disc. */
    u32 root, root_bytes;
    u32 wide;                               /* 1: names are Joliet, two bytes a character. */
    u32 cached;                             /* Sector in `data`; 0 = none (sector 0 is never read). */
    u32 playstation;                        /* V1.82.0: its system's name is "PLAYSTATION". */
    u8 data[SECTOR];
} iso;

static u32 le32(const u8 *p) {
    return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static const u8 *sector(u32 number) {
    if (!number || number >= iso.sectors) return 0;
    if (iso.cached != number) {
        iso.cached = 0;
        if (iso.read(number, iso.data)) return 0;
        iso.cached = number;
    }
    return iso.data;
}

/* A folder record at `p`, with `room` bytes left in its sector. Returns its
 * length, or 0 when it is not a believable record. */
static u32 record(const u8 *p, u32 room) {
    u32 length = p[0];
    if (length < 34u || length > room || 33u + p[32] > length) return 0;
    return length;
}

/* Copies a name, dropping the version (";1") and a trailing dot. */
static void name_of(const u8 *p, char *out) {
    u32 bytes = p[32], n = 0;
    const u8 *text = p + 33;
    if (iso.wide) {
        for (u32 i = 0; i + 1u < bytes && n < XO_FAT_NAME_BYTES - 1u; i += 2u) {
            u32 code = ((u32)text[i] << 8) | text[i + 1u];
            if (code == ';') break;
            out[n++] = (code >= 0x20u && code <= 0xffu && code != 0x7fu) ? (char)code : '?';
        }
    } else {
        for (u32 i = 0; i < bytes && n < XO_FAT_NAME_BYTES - 1u; ++i) {
            if (text[i] == ';') break;
            out[n++] = (text[i] >= 0x20u && text[i] <= 0x7eu) ? (char)text[i] : '?';
        }
    }
    if (n && out[n - 1u] == '.') --n;
    out[n] = 0;
}

static u32 list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max,
                u32 *count, u32 *more) {
    (void)fs;
    u32 first = directory ? directory : iso.root, bytes = iso.root_bytes;
    if (directory && directory != iso.root) {
        /* A folder starts with a record describing itself, size included. */
        const u8 *self = sector(first);
        if (!self || !record(self, SECTOR) || self[32] != 1u || self[33] != 0u || le32(self + 2) != first)
            return XO_FAT_BAD_CHAIN;
        bytes = le32(self + 10);
    }
    if (!bytes || bytes > FOLDER_LIMIT || (bytes + SECTOR - 1u) / SECTOR > iso.sectors - first)
        return XO_FAT_BAD_CHAIN;
    u32 seen = 0;
    for (u32 offset = 0; offset < bytes;) {
        const u8 *data = sector(first + offset / SECTOR);
        if (!data) return XO_FAT_READ_ERROR;
        u32 at = offset % SECTOR;
        const u8 *p = data + at;
        if (!p[0]) {                        /* The rest of this sector is empty. */
            offset += SECTOR - at;
            continue;
        }
        u32 length = record(p, SECTOR - at);
        if (!length) return XO_FAT_BAD_CHAIN;
        offset += length;
        /* Skipped: the folder itself and its parent (names 0 and 1), and
         * files cut in several pieces, which this reader does not follow. */
        if ((p[32] == 1u && p[33] <= 1u) || (p[25] & 0x80u)) continue;
        u32 folder = (p[25] & 2u) != 0, place = le32(p + 2), size = le32(p + 10);
        if (place >= iso.sectors || (!folder && size && (size + SECTOR - 1u) / SECTOR > iso.sectors - place))
            return XO_FAT_BAD_CHAIN;
        if (seen++ < skip) continue;
        if (*count >= max) {
            *more = 1;
            return XO_FAT_OK;
        }
        struct xo_fat_entry *entry = &out[(*count)++];
        name_of(p, entry->name);
        entry->directory = folder;
        entry->size = folder ? 0 : size;
        entry->cluster = (folder || size) ? place : 0;
        entry->attributes = 0x01;           /* Read-only, as everything here. */
    }
    return XO_FAT_OK;
}

static u32 file(struct xo_fat *fs, u32 first, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    (void)fs;
    if (offset >= size) return XO_FAT_OK;
    if (bytes > size - offset) bytes = size - offset;
    if (!first || first >= iso.sectors || (size + SECTOR - 1u) / SECTOR > iso.sectors - first)
        return XO_FAT_BAD_CHAIN;
    while (*done < bytes) {
        u32 position = offset + *done, at = position % SECTOR, whole = (bytes - *done) / SECTOR;
        if (iso.run && !at && whole >= 2u) {        /* Whole sectors straight into `out` (M98). */
            u32 count = whole < XO_ISO_RUN ? whole : XO_ISO_RUN;
            if (iso.run(first + position / SECTOR, count, out + *done)) return XO_FAT_READ_ERROR;
            *done += count * SECTOR;
            continue;
        }
        const u8 *data = sector(first + position / SECTOR);
        if (!data) return XO_FAT_READ_ERROR;
        u32 take = SECTOR - at;
        if (take > bytes - *done) take = bytes - *done;
        for (u32 i = 0; i < take; ++i) out[*done + i] = data[at + i];
        *done += take;
    }
    return XO_FAT_OK;
}

static u32 is(const u8 *data, u32 type) {
    return data[0] == type && data[1] == 'C' && data[2] == 'D' && data[3] == '0' && data[4] == '0'
        && data[5] == '1' && data[6] == 1u;
}

u32 xo_iso_mount(struct xo_fat *volume, xo_iso_read read) {
    iso.run = 0;                            /* Given again after a mount (M98). */
    iso.playstation = 0;
    if (!volume) return XO_FAT_READ_ERROR;
    for (u32 i = 0; i < sizeof(*volume); ++i) ((u8 *)volume)[i] = 0;
    if (!read) return XO_FAT_READ_ERROR;
    iso.read = read;
    iso.cached = 0;
    iso.sectors = 32;                       /* Enough to reach the descriptors. */
    u32 found = 0, sectors = 0, root = 0, root_bytes = 0, wide = 0;
    /* Descriptors follow each other from sector 16 to a terminator (255). */
    for (u32 number = 16; number < 32u; ++number) {
        const u8 *data = sector(number);
        if (!data) return XO_FAT_READ_ERROR;
        if (is(data, 255)) break;
        /* Joliet: a supplementary descriptor announcing 16-bit characters. */
        u32 joliet = is(data, 2) && data[88] == 0x25u && data[89] == 0x2fu
                  && (data[90] == 0x40u || data[90] == 0x43u || data[90] == 0x45u);
        if (!is(data, 1) && !joliet) continue;
        if (found && !joliet) continue;     /* The first primary one, then Joliet if any. */
        if (!joliet) {                      /* V1.82.0: a PlayStation's disc says so in its system's name. */
            static const char sony[] = "PLAYSTATION";
            u32 same = 1;
            for (u32 k = 0; k + 1u < sizeof(sony); ++k) same &= data[8u + k] == (u8)sony[k];
            iso.playstation = same;
        }
        if ((data[128] | ((u32)data[129] << 8)) != SECTOR) return XO_FAT_BAD_GEOMETRY;
        const u8 *p = data + 156;           /* The record of the root folder. */
        if (!record(p, 34) || !(p[25] & 2u)) return XO_FAT_BAD_GEOMETRY;
        sectors = le32(data + 80);
        root = le32(p + 2);
        root_bytes = le32(p + 10);
        wide = joliet;
        found = 1;
    }
    if (!found) return XO_FAT_NO_PARTITION;
    if (sectors < 18u || root < 18u || root >= sectors) return XO_FAT_BAD_GEOMETRY;
    iso.sectors = sectors;
    iso.root = root;
    iso.root_bytes = root_bytes;
    iso.wide = wide;
    iso.cached = 0;
    volume->list = list;
    volume->file = file;
    volume->mounted = 1;
    return XO_FAT_OK;
}

void xo_iso_fast(xo_iso_run run) { iso.run = run; }

u32 xo_iso_sectors(void) { return iso.sectors; }
u32 xo_iso_wide(void) { return iso.wide; }

u32 xo_iso_playstation(void) { return iso.playstation; }
