#ifndef XENONOS_PAINT_H
#define XENONOS_PAINT_H
#include "xenonos.h"
#include "video.h"
#include "ui_assets.h"

/* M124: drawing for the interface (kernel/paint.c, docs/INTERFACE.md):
 * colours laid over the image with their transparency, rounded corners
 * smoothed, the letters and pictograms of kernel/ui_assets.c tinted, and
 * the animated background. Drawing only, in memory: an image in the
 * screen's layout (tiles of 32 x 32 points), never a device. Colours are
 * 0x00RRGGBB; transparency 0 (nothing) to 255 (opaque). Positions may lie
 * partly outside: what falls outside the image or the clip is not drawn. */
struct xo_paint_list;
struct xo_canvas {
    volatile u32 *pixels;
    u32 width, height, tiles_per_row;
    int clip_x0, clip_y0, clip_x1, clip_y1;     /* Drawing kept inside, end excluded. */
    struct xo_paint_list *list;                 /* M125: not 0, the orders are kept there instead. */
    /* (y & 31) * 32 + (x & 31) -> word in its tile. V1.23.5: one table for every canvas (it does not
     * depend on the image: only on where a point is in its tile); each canvas held its own 2 KiB before,
     * seventeen of them in the kernel's window, copied again for each band of each image. */
    const unsigned short *place;
    u32 layer;                                  /* V1.8.0: a transparent layer (xo_canvas_layer). */
};

/* V1.8.0: the canvas is a transparent layer for the chip to lay over a
 * background: every point keeps its transparency in its low byte, and its
 * colours already weighed by it ("premultiplied"); drawing on it lays each
 * shape over what is there the same way. The chip then lays the layer with
 * "one, one less its transparency", which gives what drawing straight on
 * the background gives. */
void xo_canvas_layer(struct xo_canvas *c, u32 on);
/* A shape of `rgb` and `alpha` (0..255) over a point of a layer. */
u32 xo_paint_blend_layer(u32 word, u32 rgb, u32 alpha);
/* Rows [y0, y1) of the canvas emptied: transparent on a layer, black otherwise. */
void xo_canvas_clear_rows(struct xo_canvas *c, u32 y0, u32 y1);
/* V1.8.0: num / den as the bits of a float (the chip's corners). */
u32 xo_paint_float(int num, u32 den);

/* 0 when the image can be drawn on (xo_video_check's rule), else 1. */
u32 xo_canvas_begin(struct xo_canvas *c, const struct xo_video_config *v, volatile u32 *pixels);
void xo_canvas_clip(struct xo_canvas *c, int x, int y, int w, int h);  /* Within the image only. */
void xo_canvas_unclip(struct xo_canvas *c);

/* ---- M125: drawing by bands ----
 * A canvas given a list keeps its drawing orders there (xo_paint_* and the
 * clip, xo_backdrop_lights included) instead of drawing; xo_paint_replay
 * then draws them, in the same order, on a band of rows (xo_canvas_band):
 * every point comes out as if drawn at once, and a band touches its own
 * rows only. A thread may replay its band while others replay theirs: the
 * list, the letters and the pictograms are only read. Orders that do not
 * fit are counted (lost), never drawn half. */
#define XO_PAINT_ORDERS 1024u
#define XO_PAINT_TEXT_BYTES 16384u
struct xo_paint_order {
    u32 kind;
    int x, y, w, h, r, t;
    u32 rgb, alpha, index, text;
    const void *data;
};
struct xo_paint_list {
    u32 orders, text_used, lost;
    struct xo_paint_order order[XO_PAINT_ORDERS];
    char text[XO_PAINT_TEXT_BYTES];
};
void xo_paint_list_start(struct xo_canvas *c, struct xo_paint_list *list);   /* Empty, and kept. */
void xo_paint_list_stop(struct xo_canvas *c);                                /* Drawing again. */
/* `band`: `whole`'s image, its rows [y0, y1) only, drawing. */
void xo_canvas_band(struct xo_canvas *band, const struct xo_canvas *whole, u32 y0, u32 y1);
void xo_paint_replay(struct xo_canvas *band, const struct xo_paint_list *list);
/* V1.70.2: the same; with a clock (any unit, wrapping) the time of each order is added to `spent` for its kind:
 * 0 a plain rectangle, 1 a rounded one, 2 a frame, 3 a disc, 4 a mask, 5 a text, 6 a pictogram, 7 and 8 the
 * clip, 9 a picture, 10 a rounded rectangle of frosted glass. `spent`: XO_PAINT_KINDS numbers, the caller's. */
#define XO_PAINT_KINDS 11u
#define XO_PAINT_KIND_GLASS 10u
void xo_paint_replay_timed(struct xo_canvas *band, const struct xo_paint_list *list, u32 (*clock)(void), u32 *spent);
/* V1.63.0: 1 when one of the list's orders may draw on row `row` (its height taken whole, its clip not looked
 * at: never 0 when something is drawn there). */
u32 xo_paint_list_crosses(const struct xo_paint_list *list, int row);
/* The texts the list holds, wiped (a page that showed what is typed). */
void xo_paint_list_wipe(struct xo_paint_list *list);
u32 xo_paint_word(u32 rgb);                     /* The image's word: blue, green, red, zero. */
u32 xo_paint_blend(u32 word, u32 rgb, u32 alpha);
u32 xo_paint_mix(u32 rgb_a, u32 rgb_b, u32 t256); /* From a (0) to b (256), as 0x00RRGGBB. */

void xo_paint_fill(struct xo_canvas *c, int x, int y, int w, int h, u32 rgb, u32 alpha);
/* A rounded rectangle, its corners smoothed; radius at most half the smaller side. */
void xo_paint_round(struct xo_canvas *c, int x, int y, int w, int h, int radius, u32 rgb, u32 alpha);
/* V1.69.0, frosted glass: with XO_PAINT_GLASS(tint) in `rgb`, a rounded rectangle is the theme's picture seen
 * blurred through it, tinted by the colour as much as `tint` says (0 to 255), and `alpha` is how much of that
 * replaces what was under it (255: all). xo_paint_frost(on): said before a face is drawn (the blurred picture is
 * made again when the theme's picture changed); returns whether there is one. Without one the mark is ignored
 * and the rectangle is as ever: the colour, as strong as `alpha`. */
#define XO_PAINT_FROST 0x01000000u
#define XO_PAINT_GLASS(tint) (XO_PAINT_FROST | ((((u32)(tint) > 255u ? 255u : (u32)(tint)) >> 1) << 25))
u32 xo_paint_frost(u32 on);
/* Its outline only, `thickness` points wide, inside the rectangle. */
void xo_paint_frame(struct xo_canvas *c, int x, int y, int w, int h, int radius, int thickness, u32 rgb, u32 alpha);
/* A disc, centre and radius in sixteenths of a point. */
void xo_paint_disc(struct xo_canvas *c, int cx16, int cy16, int r16, u32 rgb, u32 alpha);
/* Coverage in 16 levels (two a byte, high nibble first), tinted. */
void xo_paint_mask(struct xo_canvas *c, int x, int y, u32 w, u32 h, const u8 *levels, u32 row_bytes, u32 rgb, u32 alpha);
/* Latin-1 text on one line; returns its width. At most `most` characters. */
u32 xo_text_width(const struct xo_font *f, const char *text);
u32 xo_paint_text(struct xo_canvas *c, const struct xo_font *f, int x, int y, const char *text, u32 rgb, u32 alpha);
void xo_paint_icon(struct xo_canvas *c, const struct xo_icons *set, u32 icon, int x, int y, u32 rgb, u32 alpha);
/* V1.27.0: a picture of `w` x `h` words (0x00RRGGBB, top row first), at its own size. Kept by the list as
 * a pointer: the points must stay as they are until the image is drawn. */
void xo_paint_picture(struct xo_canvas *c, int x, int y, u32 w, u32 h, const u32 *points, u32 alpha);

/* The animated background: a gradient, and per style waves, rising lights
 * or bands of light. Prepared once per image by thread 0 (from the time
 * alone: the same time draws the same image), then drawn by rows, which
 * any thread may do for its own rows (xo_backdrop_rows touches nothing
 * but those rows of the image). */
enum { XO_BACKDROP_BOTH, XO_BACKDROP_WAVES, XO_BACKDROP_LIGHTS, XO_BACKDROP_AURORA, XO_BACKDROP_STILL, XO_BACKDROP_STYLES };
#define XO_BACKDROP_LAYERS 3u
#define XO_BACKDROP_WIDEST 1920u
#define XO_BACKDROP_LIGHTS_COUNT 46u
struct xo_backdrop {
    u32 width, height, style, time_ms;
    int line[XO_BACKDROP_LAYERS][XO_BACKDROP_WIDEST];  /* Per column: a wave's crest, or a band's middle (1/16 point). */
    u32 top, bottom;                                    /* The gradient's ends. */
    u32 tint[XO_BACKDROP_LAYERS], alpha[XO_BACKDROP_LAYERS];
};
void xo_backdrop_prepare(struct xo_backdrop *b, u32 width, u32 height, u32 time_ms, u32 style);
void xo_backdrop_rows(struct xo_canvas *c, const struct xo_backdrop *b, u32 y0, u32 y1);
void xo_backdrop_lights(struct xo_canvas *c, const struct xo_backdrop *b);

#endif
