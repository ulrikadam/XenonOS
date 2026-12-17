#include "logo.h"

/* V1.81.0 (the user's "il faut aussi changer l'écran de démarrage du chargeur (xenon.elf)", 16 December 2026): the
 * small loader's screen is the beginning of the kernel's own animation (kernel/bootanim.c): the dark, and xenon's
 * filament, a line of light that grows from the middle as the loading goes on. Whole, it is the kernel's image at
 * its 620th millisecond (the same glows, the same line): the loader then leaves its mark (XO_BOOT_MARK_BASE,
 * loader/loader.c) and the kernel's animation goes on from that very image, the lines rising from it, then the
 * name. No word, no logo: nothing to read, nothing that jumps.
 *
 * Until V1.80.1 (M122, M123): the tile of xenon (element 54), "CHARGEMENT" and a bar of four steps.
 *
 * Drawing only, through the screen's own addressing (xo_video_offset): nothing else is touched. Words are blue,
 * green, red, then zero. Whole numbers only. */
#define BOX 520                     /* As kernel/bootanim.c: xenon's lines' box, the filament's whole length. */
#define GLOWS 6u

static int scaled(const struct xo_video_config *c, int v) { return v * (int)c->height / 720; }

/* kernel/bootanim.c's filament: each glow its half-height, its colour (0xRRGGBB) and its light, then the line. */
static const u32 glow[GLOWS][3] = {{30, 0x785affu, 12}, {22, 0x8266ffu, 16}, {15, 0x8c96ffu, 24}, {9, 0xa9b4ffu, 36},
                                   {5, 0xcfd8ffu, 56}, {3, 0xe8ecffu, 90}};

/* `rgb` laid over the point with `alpha` (0 to 255). */
static void blend(volatile u32 *at, u32 rgb, u32 alpha) {
    u32 w = *at, a = alpha + (alpha >> 7), b = 256u - a;
    u32 blue = ((w >> 24 & 0xffu) * b + (rgb & 0xffu) * a) >> 8;
    u32 green = ((w >> 16 & 0xffu) * b + (rgb >> 8 & 0xffu) * a) >> 8;
    u32 red = ((w >> 8 & 0xffu) * b + (rgb >> 16 & 0xffu) * a) >> 8;
    *at = blue << 24 | green << 16 | red << 8;
}

/* A glow: a bar of half-height r with round ends, from x0 to x1 (its ends' middles), around row cy; each point by
 * how much of it is inside (sixteen samples), times `alpha`. */
static void capsule(const struct xo_video_config *c, volatile u32 *fb, int x0, int x1, int cy, int r, u32 rgb, u32 alpha) {
    for (int y = cy - r; y < cy + r; ++y) {
        if (y < 0 || y >= (int)c->height) continue;
        for (int x = x0 - r; x < x1 + r; ++x) {
            if (x < 0 || x >= (int)c->width) continue;
            u32 in = 0;
            for (u32 q = 0; q < 16u; ++q) {             /* Sixteenths of a point: 8 * position + 1, 3, 5, 7. */
                int sx = 8 * x + 1 + 2 * (int)(q & 3u), sy = 8 * y + 1 + 2 * (int)(q >> 2);
                int ex = sx < 8 * x0 ? 8 * x0 : sx > 8 * x1 ? 8 * x1 : sx;     /* Nearest point of the middle line. */
                int dx = sx - ex, dy = sy - 8 * cy;
                if (dx * dx + dy * dy <= 64 * r * r) in++;
            }
            if (in) blend(&fb[xo_video_offset((u32)x, (u32)y, c->pitch)], rgb, alpha * in / 16u);
        }
    }
}

u32 xo_boot_screen(const struct xo_video_config *c, volatile u32 *fb, u32 done, u32 steps, u32 whole,
                   const char *label) {
    (void)label;                                    /* Nothing written since V1.81.0. */
    if (!c || !fb || c->width < 640u || c->height < 400u) return 1;
    if (!steps) steps = 1;
    if (done > steps) done = steps;
    int cx = (int)(c->width / 2u), cy = (int)(c->height / 2u), full = scaled(c, BOX), most = scaled(c, (int)glow[0][0]);
    int w = full * (int)done / (int)steps, thick = scaled(c, 2) ? scaled(c, 2) : 1;
    if (whole) {
        xo_video_fill(c, fb, 0);                    /* The dark, everywhere. */
    } else {                                        /* The filament's band only, dark again: nothing laid twice. */
        for (int y = cy - most - 1; y <= cy + most; ++y)
            for (int x = cx - full / 2 - most - 1; x <= cx + full / 2 + most; ++x)
                if (x >= 0 && y >= 0 && x < (int)c->width && y < (int)c->height) fb[xo_video_offset((u32)x, (u32)y, c->pitch)] = 0;
    }
    if (w < 2) return 0;
    for (u32 i = 0; i < GLOWS; ++i) {
        int r = scaled(c, (int)glow[i][0]);
        capsule(c, fb, cx - w / 2, cx - w / 2 + w, cy, r, glow[i][1], glow[i][2]);
    }
    for (int y = cy - thick / 2; y < cy - thick / 2 + thick; ++y)          /* The line itself, white. */
        for (int x = cx - w / 2; x < cx - w / 2 + w; ++x) fb[xo_video_offset((u32)x, (u32)y, c->pitch)] = 0xffffff00u;
    return 0;
}
