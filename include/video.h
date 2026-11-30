#ifndef XENONOS_VIDEO_H
#define XENONOS_VIDEO_H
#include "xenonos.h"

/* Order shared with video_capture.S; raw native-endian GPU register values. */
struct xo_video_snapshot {
    u32 enable, control, base, pitch, offset_x, offset_y;
    u32 start_x, start_y, width, height;
};
struct xo_video_config {
    u32 base, width, height, pitch, bytes;
};
_Static_assert(sizeof(struct xo_video_snapshot) == 40, "assembly snapshot ABI");
extern struct xo_video_snapshot xenonos_video_snapshot;

/* Character cell, in font units: 5x7 glyph with one row above, and one
 * below that only the tails of small letters and the cedilla use. */
#define XO_CELL_WIDTH 6u
#define XO_CELL_HEIGHT 9u

/* Returns 0 only for the inherited libxenon mode this prototype understands. */
u32 xo_video_validate(const struct xo_video_snapshot *, struct xo_video_config *);
u32 xo_video_offset(u32 x, u32 y, u32 pitch);
/* 1 when the font has a drawing for this character code: ASCII from space
 * to tilde, and the accented letters and signs of French in ISO 8859-1. */
u32 xo_video_printable(u32 code);
/* Returns 0 when the configuration is genuine and fits capacity_bytes. */
u32 xo_video_check(const struct xo_video_config *, u32 capacity_bytes);
/* The three functions below require a configuration accepted by xo_video_check. */
void xo_video_fill(const struct xo_video_config *, volatile u32 *pixels, u32 color);
/* Opaque cell: every pixel of the 6x9 cell is written; clipped to the image. */
void xo_video_cell(const struct xo_video_config *, volatile u32 *pixels,
                   u32 x, u32 y, u32 scale, char ch, u32 color, u32 background);
void xo_flush_framebuffer(u32 base, u32 bytes);
#endif
