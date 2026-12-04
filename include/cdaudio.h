#ifndef XENONOS_CDAUDIO_H
#define XENONOS_CDAUDIO_H
#include "xenonos.h"

/* From the sound of an audio CD (44.1 kHz) to the sound the console plays
 * (48 kHz), both 16-bit stereo, low byte first. See docs/DISQUE.md. */
#define XO_CDA_SECTOR_BYTES 2352u       /* One sector of an audio CD: 588 frames. */
#define XO_CDA_SECTOR_FRAMES 588u
#define XO_CDA_GRANULE_FRAMES 512u      /* What the sound driver takes at a time. */

struct xo_cda {
    u8 sector[XO_CDA_SECTOR_BYTES];
    u8 pending[XO_CDA_GRANULE_FRAMES * 4u];
    u32 used;                           /* Frames of `sector` already passed. */
    u32 filled;                         /* Frames of `pending` already made. */
    u32 phase, fed;
    int before[2];                      /* Last frame passed, left and right. */
};

void xo_cda_start(struct xo_cda *);
/* Gives the next sector of the disc. Returns 1, taking nothing, while the
 * previous one is not used up. */
u32 xo_cda_feed(struct xo_cda *, const u8 *sector);
/* Makes the next 512 frames to play into `out` (2048 bytes) and returns 1;
 * returns 0, writing nothing, when another sector is needed first. */
u32 xo_cda_granule(struct xo_cda *, u8 *out);

/* Makes a block of 512 frames quieter: `tenths` from 0 (silence) to 10
 * (as recorded). */
void xo_cda_volume(u8 *block, u32 tenths);

#endif
