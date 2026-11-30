#include "gfx.h"
#include "spread.h"

/* The framebuffer is made of 32 x 32 pixel tiles; inside a tile the pixels
 * are stored in a scrambled order (see xo_video_offset). Two consequences
 * used here: a whole tile of one colour is 1024 consecutive words, whatever
 * the order, and the position of a pixel inside its tile does not depend on
 * the tile, so it is looked up in a table built once.
 */
static struct {
    struct xo_video_config video;
    volatile u32 *pixels;
    u32 active;
    u32 tiles_per_row;
    u32 dirty_first, dirty_last;        /* Tile rows; first > last = nothing. */
    unsigned short place[1024];         /* (y & 31) * 32 + (x & 31) -> word in tile. */
} g;

static u32 word(u32 rgb) {
    /* Bytes in memory are B, G, R, 0. */
    return ((rgb & 0xffu) << 24) | ((rgb & 0xff00u) << 8) | ((rgb & 0xff0000u) >> 8);
}

static void touch(u32 y, u32 height) {
    u32 first = y / 32u, last = (y + height - 1u) / 32u;
    if (g.dirty_first > g.dirty_last) {
        g.dirty_first = first;
        g.dirty_last = last;
        return;
    }
    if (first < g.dirty_first) g.dirty_first = first;
    if (last > g.dirty_last) g.dirty_last = last;
}

/* Clips a rectangle to the image. Returns 0 when nothing is left. */
static u32 clip(u32 x, u32 y, u32 *width, u32 *height) {
    if (!g.active || x >= g.video.width || y >= g.video.height || !*width || !*height) return 0;
    if (*width > g.video.width - x) *width = g.video.width - x;
    if (*height > g.video.height - y) *height = g.video.height - y;
    return 1;
}

u32 xo_gfx_begin(const struct xo_video_config *c, volatile u32 *pixels, u32 capacity_bytes) {
    g.active = 0;
    if (!pixels || xo_video_check(c, capacity_bytes)) return 1;
    g.video.base = c->base;
    g.video.width = c->width;
    g.video.height = c->height;
    g.video.pitch = c->pitch;
    g.video.bytes = c->bytes;
    g.pixels = pixels;
    g.tiles_per_row = c->pitch / 32u;
    for (u32 y = 0; y < 32u; ++y)
        for (u32 x = 0; x < 32u; ++x)
            g.place[y * 32u + x] = (unsigned short)(xo_video_offset(x, y, c->pitch) & 1023u);
    g.dirty_first = 1;
    g.dirty_last = 0;
    g.active = 1;
    return 0;
}

void xo_gfx_stop(void) { g.active = 0; }
u32 xo_gfx_active(void) { return g.active; }

void xo_gfx_fill(u32 x, u32 y, u32 width, u32 height, u32 rgb) {
    if (!clip(x, y, &width, &height)) return;
    u32 color = word(rgb), right = x + width, bottom = y + height;
    for (u32 ty = y / 32u; ty * 32u < bottom; ++ty) {
        u32 top = ty * 32u < y ? y : ty * 32u;
        u32 end = (ty + 1u) * 32u < bottom ? (ty + 1u) * 32u : bottom;
        for (u32 tx = x / 32u; tx * 32u < right; ++tx) {
            u32 left = tx * 32u < x ? x : tx * 32u;
            u32 stop = (tx + 1u) * 32u < right ? (tx + 1u) * 32u : right;
            volatile u32 *tile = g.pixels + (ty * g.tiles_per_row + tx) * 1024u;
            if (stop - left == 32u && end - top == 32u) {
                for (u32 i = 0; i < 1024u; ++i) tile[i] = color;        /* Whole tile. */
                continue;
            }
            for (u32 py = top; py < end; ++py)
                for (u32 px = left; px < stop; ++px)
                    tile[g.place[(py & 31u) * 32u + (px & 31u)]] = color;
        }
    }
    touch(y, height);
}

void xo_gfx_clear(u32 rgb) {
    if (!g.active) return;
    /* Rows below the image up to the tile boundary are cleared too: they are
     * part of the reservation and are never displayed. */
    xo_spread_fill(g.pixels, g.video.bytes / 4u, word(rgb));    /* Shared between free threads. */
    g.dirty_first = 0;
    g.dirty_last = (g.video.height - 1u) / 32u;
}

void xo_gfx_blit(u32 x, u32 y, u32 width, u32 height, const u32 *rgb) {
    u32 source_width = width;
    if (!rgb || !clip(x, y, &width, &height)) return;
    for (u32 row = 0; row < height; ++row) {
        u32 py = y + row;
        volatile u32 *line = g.pixels + (py / 32u) * g.tiles_per_row * 1024u;
        const u32 *source = rgb + row * source_width;
        for (u32 column = 0; column < width; ++column) {
            u32 px = x + column;
            line[(px / 32u) * 1024u + g.place[(py & 31u) * 32u + (px & 31u)]] = word(source[column]);
        }
    }
    touch(y, height);
}

void xo_gfx_text(u32 x, u32 y, u32 scale, u32 rgb, u32 background, const char *text) {
    if (!g.active || !text || !scale || scale > 8u || y >= g.video.height) return;
    u32 start = x;
    for (; *text && x < g.video.width; ++text) {
        /* xo_video_cell clips each pixel to the image by itself. */
        xo_video_cell(&g.video, g.pixels, x, y, scale, *text, word(rgb), word(background));
        x += XO_CELL_WIDTH * scale;
    }
    if (x == start) return;
    u32 height = XO_CELL_HEIGHT * scale;
    if (height > g.video.height - y) height = g.video.height - y;
    touch(y, height);
}

u32 xo_gfx_dirty(u32 *offset_bytes, u32 *bytes) {
    if (!g.active || g.dirty_first > g.dirty_last || !offset_bytes || !bytes) return 0;
    u32 row_bytes = g.tiles_per_row * 1024u * 4u;
    *offset_bytes = g.dirty_first * row_bytes;
    *bytes = (g.dirty_last - g.dirty_first + 1u) * row_bytes;
    g.dirty_first = 1;
    g.dirty_last = 0;
    return 1;
}

void xo_gfx_touch_all(void) {
    if (!g.active) return;
    g.dirty_first = 0;
    g.dirty_last = (g.video.height - 1u) / 32u;
}
