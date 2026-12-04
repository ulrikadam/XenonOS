#include "cdaudio.h"

/* An audio CD holds 44 100 stereo frames a second; the console plays
 * 48 000. For 160 frames played, 147 are read from the disc: each frame
 * played sits between two frames of the disc and is drawn on the straight
 * line that joins them. Pure calculation: no device is touched here.
 */
#define READ_STEP 147u
#define PLAY_STEP 160u

void xo_cda_start(struct xo_cda *c) {
    for (u32 i = 0; i < sizeof(*c); ++i) ((u8 *)c)[i] = 0;
    c->used = XO_CDA_SECTOR_FRAMES;         /* Nothing to read yet: a sector is wanted. */
}

static int sample(const u8 *p) {
    int value = (int)(p[0] | ((u32)p[1] << 8));
    return value >= 32768 ? value - 65536 : value;
}

u32 xo_cda_feed(struct xo_cda *c, const u8 *sector) {
    if (!c || !sector || c->used < XO_CDA_SECTOR_FRAMES) return 1;     /* The last one is not finished. */
    for (u32 i = 0; i < XO_CDA_SECTOR_BYTES; ++i) c->sector[i] = sector[i];
    c->used = 0;
    c->fed = 1;
    return 0;
}

u32 xo_cda_granule(struct xo_cda *c, u8 *out) {
    if (!c || !out || !c->fed) return 0;
    while (c->filled < XO_CDA_GRANULE_FRAMES) {
        /* The frame after the one kept in `before`. */
        if (c->used >= XO_CDA_SECTOR_FRAMES) return 0;                 /* More of the disc is needed. */
        const u8 *next = c->sector + c->used * 4u;
        for (u32 side = 0; side < 2u; ++side) {
            int a = c->before[side], b = sample(next + side * 2u);
            int value = a + (b - a) * (int)c->phase / (int)PLAY_STEP;
            u8 *p = c->pending + c->filled * 4u + side * 2u;
            p[0] = (u8)value;
            p[1] = (u8)((u32)value >> 8);
        }
        c->filled++;
        c->phase += READ_STEP;
        if (c->phase >= PLAY_STEP) {            /* Past `next`: it becomes the frame before. */
            c->phase -= PLAY_STEP;
            c->before[0] = sample(next);
            c->before[1] = sample(next + 2);
            c->used++;
        }
    }
    for (u32 i = 0; i < XO_CDA_GRANULE_FRAMES * 4u; ++i) out[i] = c->pending[i];
    c->filled = 0;
    return 1;
}

void xo_cda_volume(u8 *block, u32 tenths) {
    if (!block || tenths >= 10u) return;
    for (u32 i = 0; i < XO_CDA_GRANULE_FRAMES * 4u; i += 2u) {
        int value = sample(block + i) * (int)tenths / 10;
        block[i] = (u8)value;
        block[i + 1u] = (u8)((u32)value >> 8);
    }
}
