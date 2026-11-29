#ifndef XENONOS_IMAGE_H
#define XENONOS_IMAGE_H
#include "fat.h"

/* BMP pictures read from the USB key: uncompressed 8-bit (palette), 24-bit
 * and 32-bit files, bottom-up or top-down, up to 4096 x 4096 pixels.
 * The file is untrusted data: every size and offset is checked before use.
 */
#define XO_IMAGE_MAX_SIDE 4096u

enum {
    XO_IMAGE_OK, XO_IMAGE_BAD_ARGUMENT, XO_IMAGE_NOT_BMP, XO_IMAGE_UNSUPPORTED,
    XO_IMAGE_BAD_FILE, XO_IMAGE_READ_ERROR, XO_IMAGE_TOO_LARGE, XO_IMAGE_CANCELLED
};

struct xo_image {
    struct xo_fat *fs;
    u32 cluster, size;                  /* The file. */
    u32 width, height, bits;
    u32 top_down, data_offset, stride, colors;
    u32 palette[256];                   /* 0x00RRGGBB, 8-bit files only. */
};

/* 1 when the name ends with ".BMP" (case ignored). */
u32 xo_image_is_bmp(const char *name);
/* Reads and checks the headers (and the palette). Returns an XO_IMAGE_* code. */
u32 xo_image_open(struct xo_fat *, const struct xo_fat_entry *file, struct xo_image *);
/* Converts pixels of one row (0 = top of the picture) to 0x00RRGGBB:
 * `count` pixels starting at `first`, taking one pixel every `step`. */
u32 xo_image_row(struct xo_image *, u32 row, u32 first, u32 count, u32 step, u32 *rgb);
/* Whole picture, top row first, into width * height words. Refuses pictures
 * larger than `capacity` pixels (XO_IMAGE_TOO_LARGE) without writing. */
u32 xo_image_load(struct xo_image *, u32 *rgb, u32 capacity);
/* Draws the picture centred with the graphics functions (xo_gfx_begin must
 * have been called): enlarged by a whole factor up to 4 when it fits,
 * reduced by a whole factor when it is too large. `progress` is called
 * every few rows; returning non-zero stops the drawing. */
u32 xo_image_show(struct xo_image *, u32 screen_width, u32 screen_height, u32 (*progress)(void));

#endif
