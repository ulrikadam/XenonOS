#ifndef XENONOS_GFX_H
#define XENONOS_GFX_H
#include "video.h"

/* Pixel graphics for programs, drawn straight into the inherited framebuffer.
 * Colours are 0x00RRGGBB. Every call is clipped to the visible image and is
 * ignored outside xo_gfx_begin / xo_gfx_stop. No hardware access here: the
 * caller publishes the range returned by xo_gfx_dirty.
 */
/* Returns 0 on success; the configuration must pass xo_video_check. */
u32 xo_gfx_begin(const struct xo_video_config *, volatile u32 *pixels, u32 capacity_bytes);
void xo_gfx_stop(void);
u32 xo_gfx_active(void);
void xo_gfx_clear(u32 rgb);
void xo_gfx_fill(u32 x, u32 y, u32 width, u32 height, u32 rgb);
/* Copies width x height pixels, row by row, from `rgb`. */
void xo_gfx_blit(u32 x, u32 y, u32 width, u32 height, const u32 *rgb);
/* Kernel font, 6 x 9 pixels per character times `scale` (1 to 8); every
 * pixel of each character cell is written. */
void xo_gfx_text(u32 x, u32 y, u32 scale, u32 rgb, u32 background, const char *text);
/* Returns 1 when pixels changed since the last call, with the byte range of
 * the framebuffer to publish (a multiple of 128 bytes), and forgets it. */
u32 xo_gfx_dirty(u32 *offset_bytes, u32 *bytes);
/* The whole image was changed from outside: all of it is to be published. */
void xo_gfx_touch_all(void);

#endif
