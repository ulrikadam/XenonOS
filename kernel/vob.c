/* V1.40.0: a DVD-Video's films (include/vob.h). The folder is read 16 entries at a time, 1024 at most; nothing is
 * taken from the disc's index files (IFO): a film is its title set's pieces, in the order of their names. */
#include "vob.h"

#define VOB_LIST 16u
#define VOB_LIST_MOST 1024u

static u32 vob_upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }
static u32 vob_digit(u32 c) { return c >= '0' && c <= '9'; }

static u32 vob_same(const char *name, const char *text) {
    u32 i = 0;
    for (; text[i]; ++i)
        if (vob_upper((u8)name[i]) != (u8)text[i]) return 0;
    return !name[i];
}

u32 xo_vob_name(const char *name, u32 *set, u32 *part) {
    if (!name) return 0;
    for (u32 i = 0; i < 12u; ++i)
        if (!name[i]) return 0;
    if (name[12] || vob_upper((u8)name[0]) != 'V' || vob_upper((u8)name[1]) != 'T' || vob_upper((u8)name[2]) != 'S'
        || name[3] != '_' || !vob_digit((u8)name[4]) || !vob_digit((u8)name[5]) || name[6] != '_' || !vob_digit((u8)name[7])
        || name[8] != '.' || vob_upper((u8)name[9]) != 'V' || vob_upper((u8)name[10]) != 'O' || vob_upper((u8)name[11]) != 'B')
        return 0;
    u32 s = (u32)(name[4] - '0') * 10u + (u32)(name[5] - '0');
    if (!s) return 0;
    if (set) *set = s;
    if (part) *part = (u32)(name[7] - '0');
    return 1;
}

u32 xo_vob_dvd_folder(const char *name) { return name && vob_same(name, "VIDEO_TS"); }

static struct xo_fat_entry vob_seen[VOB_LIST];

u32 xo_vob_gather(struct xo_fat *fs, u32 within, u32 set, u32 part, struct xo_vob *out) {
    u32 found = 0;                              /* A bit for each piece vob_seen, from `part` on. */
    if (!out) return 0;
    out->parts = out->low = out->high = 0;
    if (!fs || !set || set > XO_VOB_SETS || part > 9u || !part) return 0;
    for (u32 skip = 0; skip < VOB_LIST_MOST; skip += VOB_LIST) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, within, skip, vob_seen, VOB_LIST, &count, &more)) return 0;
        for (u32 i = 0; i < count; ++i) {
            u32 s = 0, p = 0;
            if (vob_seen[i].directory || !xo_vob_name(vob_seen[i].name, &s, &p) || s != set || p < part) continue;
            u32 k = p - part;
            if (k >= XO_VOB_PARTS || (found & (1u << k))) continue;
            found |= 1u << k;
            out->cluster[k] = vob_seen[i].cluster;
            out->size[k] = vob_seen[i].size;
        }
        if (!more) break;
    }
    while (out->parts < XO_VOB_PARTS && (found & (1u << out->parts)) && out->size[out->parts]) {
        u32 before = out->low;
        out->low += out->size[out->parts];
        if (out->low < before) out->high += 1u;
        out->parts += 1u;
    }
    return out->parts != 0;
}

u32 xo_vob_main(struct xo_fat *fs, u32 within) {
    static u32 sectors[XO_VOB_SETS + 1u];       /* Each set's film, in sectors of 2 KiB. */
    u32 best = 0;
    if (!fs) return 0;
    for (u32 s = 0; s <= XO_VOB_SETS; ++s) sectors[s] = 0;
    for (u32 skip = 0; skip < VOB_LIST_MOST; skip += VOB_LIST) {
        u32 count = 0, more = 0;
        if (xo_fat_list(fs, within, skip, vob_seen, VOB_LIST, &count, &more)) return 0;
        for (u32 i = 0; i < count; ++i) {
            u32 s = 0, p = 0;
            if (!vob_seen[i].directory && xo_vob_name(vob_seen[i].name, &s, &p) && p) sectors[s] += (vob_seen[i].size + 2047u) >> 11;
        }
        if (!more) break;
    }
    for (u32 s = 1; s <= XO_VOB_SETS; ++s)
        if (sectors[s] > sectors[best]) best = s;
    return best;
}

u32 xo_vob_read(struct xo_fat *fs, const struct xo_vob *v, u32 low, u32 high, u8 *out, u32 bytes, u32 *done) {
    u32 k = 0;
    if (done) *done = 0;
    if (!fs || !v || !out || !done) return XO_FAT_READ_ERROR;
    while (k < v->parts && (high || low >= v->size[k])) {   /* The piece holding (low, high). */
        if (low < v->size[k]) high -= 1u;
        low -= v->size[k];
        ++k;
    }
    while (bytes && k < v->parts) {
        u32 n = v->size[k] - low < bytes ? v->size[k] - low : bytes, got = 0;
        u32 error = xo_fat_read(fs, v->cluster[k], v->size[k], low, out, n, &got);
        if (error) return error;
        *done += got;
        if (got < n) break;
        out += got;
        bytes -= got;
        low = 0;
        ++k;
    }
    return XO_FAT_OK;
}

/* ISO/IEC 13818-1: a pack header (00 00 01 BA, MPEG-2's), then its packets; the first one of a picture (E0-EF),
 * an MPEG sound (C0-DF) or the DVD's private stream 1 (BD: AC-3, LPCM, DTS, subtitles) says in its header's
 * first flags whether it is scrambled (PES_scrambling_control, two bits: CSS sets them). */
u32 xo_vob_pack(const u8 *p) {
    if (!p || p[0] || p[1] || p[2] != 1u || p[3] != 0xbau || (p[4] & 0xc0u) != 0x40u) return XO_VOB_NOT_A_PACK;
    u32 at = 14u + (p[13] & 7u);
    while (at + 9u <= 2048u) {
        if (p[at] || p[at + 1u] || p[at + 2u] != 1u) return XO_VOB_NO_PACKET;
        u32 id = p[at + 3u], length = ((u32)p[at + 4u] << 8) | p[at + 5u];
        if ((id >= 0xe0u && id <= 0xefu) || (id >= 0xc0u && id <= 0xdfu) || id == 0xbdu) {
            if ((p[at + 6u] & 0xc0u) != 0x80u) return XO_VOB_NO_PACKET;
            return (p[at + 6u] & 0x30u) ? XO_VOB_SCRAMBLED : XO_VOB_CLEAR;
        }
        if (id < 0xb9u) return XO_VOB_NO_PACKET;
        at += 6u + length;                      /* The system header, padding, the navigation's packets. */
    }
    return XO_VOB_NO_PACKET;
}
