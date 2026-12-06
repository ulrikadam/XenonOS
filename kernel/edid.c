#include "edid.h"

/* Original XenonOS (V1.10.0), from the public standards: VESA E-EDID
 * (the 128-byte base block, its four 18-byte descriptors) and CEA-861 (the
 * extension block of tag 2, its data blocks, video codes 4, 5, 16, 19, 20,
 * 31 and 32). See include/edid.h. */

static u32 sum_right(const u8 *block) {
    u32 sum = 0;
    for (u32 i = 0; i < XO_EDID_BLOCK; ++i) sum += block[i];
    return (sum & 0xffu) == 0;
}

static u32 near(u32 value, u32 wanted) { return value + 1u >= wanted && value <= wanted + 1u; }

/* One detailed timing (18 bytes whose clock is not 0); `first`: the preferred one. */
static void timing(const u8 *d, u32 first, struct xo_edid_modes *out) {
    u32 clock = (u32)d[0] | (u32)d[1] << 8;     /* In 10 kHz. */
    u32 width = (u32)d[2] | ((u32)d[4] & 0xf0u) << 4, hblank = (u32)d[3] | ((u32)d[4] & 0x0fu) << 8;
    u32 lines = (u32)d[5] | ((u32)d[7] & 0xf0u) << 4, vblank = (u32)d[6] | ((u32)d[7] & 0x0fu) << 8;
    u32 interlaced = (d[17] & 0x80u) ? 1u : 0u;
    u32 total = (width + hblank) * (lines + vblank);
    u32 hz = total ? (clock * 10000u + total / 2u) / total : 0;   /* Per field when interlaced. */
    u32 height = interlaced ? lines * 2u : lines;
    out->timings++;
    if (first) {
        out->pref_width = width;
        out->pref_height = height;
        out->pref_hz = hz;
        out->pref_interlaced = interlaced;
    }
    if (width == 1920u && height == 1080u) {
        if (interlaced) out->i1080 = 1;
        else if (near(hz, 60u)) out->p1080_60 = 1;
        else if (near(hz, 50u)) out->p1080_50 = 1;
        else if (near(hz, 24u)) out->p1080_24 = 1;
    }
    if (width == 1280u && height == 720u && !interlaced) out->p720 = 1;
}

static void code(u32 vic, struct xo_edid_modes *out) {
    out->codes++;
    if (vic == 16u) out->p1080_60 = 1;
    if (vic == 31u) out->p1080_50 = 1;
    if (vic == 32u) out->p1080_24 = 1;
    if (vic == 5u || vic == 20u) out->i1080 = 1;
    if (vic == 4u || vic == 19u) out->p720 = 1;
}

/* A CEA-861 extension block, its sum already right. */
static void cea(const u8 *b, struct xo_edid_modes *out) {
    u32 end = b[2];                             /* Where its detailed timings start; 0: none, no data blocks. */
    if (end < 4u || end > XO_EDID_BLOCK - 1u) return;
    for (u32 at = 4u; at < end;) {              /* The data block collection. */
        u32 tag = b[at] >> 5, length = b[at] & 31u;
        if (at + 1u + length > end) break;      /* A block that would run past the collection. */
        if (tag == 2u)
            for (u32 i = 0; i < length; ++i) code(b[at + 1u + i] & 0x7fu, out);   /* Bit 7: "native". */
        at += 1u + length;
    }
    for (u32 at = end; at + 18u <= XO_EDID_BLOCK - 1u; at += 18u) {
        if (!b[at] && !b[at + 1u]) break;       /* The rest is padding. */
        timing(b + at, 0, out);
    }
}

u32 xo_edid_read(const u8 *data, u32 bytes, struct xo_edid_modes *out) {
    static const u8 header[8] = {0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00};
    if (!out) return XO_EDID_SHORT;
    out->blocks = out->digital = out->pref_width = out->pref_height = out->pref_hz = out->pref_interlaced = 0;
    out->max_mhz = out->p1080_60 = out->p1080_50 = out->p1080_24 = out->i1080 = out->p720 = 0;
    out->timings = out->codes = 0;
    if (!data || bytes < XO_EDID_BLOCK) return XO_EDID_SHORT;
    for (u32 i = 0; i < 8u; ++i)
        if (data[i] != header[i]) return XO_EDID_HEADER;
    if (!sum_right(data)) return XO_EDID_SUM;
    if (data[18] != 1u) return XO_EDID_VERSION;
    out->blocks = 1;
    out->digital = (data[20] & 0x80u) ? 1u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        const u8 *d = data + 54u + 18u * k;
        if (d[0] || d[1]) {
            timing(d, k == 0u, out);
        } else if (d[3] == 0xfdu) {             /* Range limits: the highest pixel clock, in 10 MHz. */
            out->max_mhz = (u32)d[9] * 10u;
        }
    }
    u32 extensions = data[126], room = bytes / XO_EDID_BLOCK - 1u;
    if (extensions > room) extensions = room;   /* Only what was read. */
    for (u32 k = 1; k <= extensions; ++k) {
        const u8 *b = data + XO_EDID_BLOCK * k;
        if (!sum_right(b)) continue;            /* A damaged block says nothing. */
        out->blocks++;
        if (b[0] == 0x02u) cea(b, out);
    }
    return XO_EDID_OK;
}
