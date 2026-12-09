#ifndef XENONOS_PICTURE_H
#define XENONOS_PICTURE_H
#include "xenonos.h"

/* Compressed pictures, decoded from a file held in memory into words of
 * 0x00RRGGBB, top row first (docs/IMAGES.md). Pure calculation: the caller
 * supplies every buffer. A file is untrusted: see kernel/png.c. */
#define XO_PICTURE_MAX_SIDE 8192u

enum {
    XO_PICTURE_OK, XO_PICTURE_BAD_ARGUMENT, XO_PICTURE_NOT_THIS, XO_PICTURE_UNSUPPORTED,
    XO_PICTURE_BAD_FILE, XO_PICTURE_TOO_LARGE
};

/* "Deflate" decompression (RFC 1951): `in` is the compressed stream alone,
 * without wrapping. Fails rather than write past `capacity`. */
u32 xo_inflate(const u8 *in, u32 in_bytes, u8 *out, u32 capacity, u32 *produced);

/* PNG. `work` is scratch memory: the compressed data and the rows before
 * unfiltering must fit in it (about the size of the file plus five bytes a
 * pixel is always enough). */
u32 xo_png_is(const u8 *file, u32 bytes);
u32 xo_png_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u8 *work, u32 work_bytes,
                  u32 *width, u32 *height);
/* V1.33.0 (the section Jeux's logos): while this is set, a point's top byte says how transparent it is (0: not
 * at all, 255: not there), from an alpha channel (its colour then left as it is, not darkened) or a palette's
 * transparency (tRNS). Clear: transparency drawn on black, as before. */
extern u32 xo_png_transparency;

/* JPEG, baseline only (the kind cameras make): grey or colour, with the
 * usual reductions of colour detail. Progressive files are refused. */
u32 xo_jpeg_is(const u8 *file, u32 bytes);
u32 xo_jpeg_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u32 *width, u32 *height);

/* 1 when the name ends like a PNG or JPEG picture (.PNG .JPG .JPEG .JPE). */
u32 xo_picture_is(const char *name);
/* Either kind, told by the content of the file. */
u32 xo_picture_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u8 *work, u32 work_bytes,
                      u32 *width, u32 *height);
/* How a picture is fitted to the screen: enlarged `grow` times (1 to 4)
 * or reduced `shrink` times, whole numbers only. */
void xo_picture_fit(u32 width, u32 height, u32 screen_width, u32 screen_height, u32 *grow, u32 *shrink);
/* Draws a decoded picture in the middle of the image being drawn (gfx.h).
 * A reduced picture is averaged, not just sampled. */
#define XO_PICTURE_SCREEN_MAX 1920u
u32 xo_picture_show(const u32 *pixels, u32 width, u32 height, u32 screen_width, u32 screen_height);

#endif
