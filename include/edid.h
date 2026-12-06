#ifndef XENONOS_EDID_H
#define XENONOS_EDID_H
#include "xenonos.h"

/* V1.10.0: what a television says it can show, from its EDID (the public
 * VESA E-EDID 1.3/1.4 and CEA-861 standards), as libxenon reads it at
 * power-on (kernel/xenos_init.c, xenos_get_edid). Untrusted data: every
 * length and every block's sum is checked. Nothing that names the set
 * (maker, model, serial number, name) is kept or returned. */
#define XO_EDID_BLOCK 128u
#define XO_EDID_OK 0u
#define XO_EDID_SHORT 1u                        /* Less than one block. */
#define XO_EDID_HEADER 2u                       /* Not an EDID. */
#define XO_EDID_SUM 3u                          /* The first block's sum is wrong. */
#define XO_EDID_VERSION 4u                      /* Not version 1. */

struct xo_edid_modes {
    u32 blocks;                                 /* Blocks read whose sum is right, the first one included. */
    u32 digital;                                /* 1: a digital input (HDMI, DVI). */
    u32 pref_width, pref_height, pref_hz, pref_interlaced;     /* The first detailed timing (the preferred one). */
    u32 max_mhz;                                /* The set's highest pixel clock, from its range limits (0: not said). */
    u32 p1080_60, p1080_50, p1080_24, i1080, p720;              /* 1 when a detailed timing or a CEA code says so. */
    u32 timings, codes;                         /* Detailed timings and CEA video codes read. */
};

/* Reads `bytes` bytes at `data` (the first block, then its extensions).
 * XO_EDID_OK, or the code of what is wrong; `out` is cleared first. */
u32 xo_edid_read(const u8 *data, u32 bytes, struct xo_edid_modes *out);

#endif
