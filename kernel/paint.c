#include "paint.h"
#include "theme.h"

/* M124 (the user's decision, 5 December 2026, "Oui, écris M124"): the
 * interface's drawing. Integers only (the kernel is built without floating
 * point); the image is in the screen's layout, 32 x 32 tiles whose inner
 * order a table built once gives (as kernel/gfx.c does). */

u32 xo_paint_word(u32 rgb) {
    return ((rgb & 0xffu) << 24) | ((rgb & 0xff00u) << 8) | ((rgb & 0xff0000u) >> 8);
}

/* V1.70.0: the two blends on a colour's word already made (`src`), for the loops that lay one colour on many
 * points: the one reckoning, whoever asks. */
static inline u32 blend_made(u32 word, u32 src, u32 alpha) {
    if (alpha >= 255u) return src;
    if (!alpha) return word;
    u32 a = alpha + (alpha >> 7), b = 256u - a;
    u32 rb = ((((word >> 8) & 0x00ff00ffu) * b + ((src >> 8) & 0x00ff00ffu) * a) >> 8) & 0x00ff00ffu;
    u32 g = ((((word >> 8) & 0x0000ff00u) * b + ((src >> 8) & 0x0000ff00u) * a) >> 8) & 0x0000ff00u;
    return (rb | g) << 8;
}

static inline u32 blend_layer_made(u32 word, u32 src, u32 alpha) {     /* `src`: the colour's word, its weight whole. */
    if (alpha >= 255u) return src;
    if (!alpha) return word;
    u32 weight = alpha + (alpha >> 7), rest = 256u - weight;           /* As blend_made, on four bytes. */
    u32 high = ((((word >> 8) & 0x00ff00ffu) * rest + ((src >> 8) & 0x00ff00ffu) * weight) >> 8) & 0x00ff00ffu;
    u32 low = (((word & 0x00ff00ffu) * rest + (src & 0x00ff00ffu) * weight) >> 8) & 0x00ff00ffu;
    return (high << 8) | low;
}

/* dst blended towards rgb by alpha (0..255), on the image's words. */
u32 xo_paint_blend(u32 word, u32 rgb, u32 alpha) { return blend_made(word, xo_paint_word(rgb), alpha); }

u32 xo_paint_blend_layer(u32 word, u32 rgb, u32 alpha) { return blend_layer_made(word, xo_paint_word(rgb) | 0xffu, alpha); }

u32 xo_paint_mix(u32 rgb_a, u32 rgb_b, u32 t256) {
    if (t256 > 256u) t256 = 256u;
    u32 out = 0;
    for (u32 shift = 0; shift < 24u; shift += 8u) {
        u32 a = (rgb_a >> shift) & 0xffu, b = (rgb_b >> shift) & 0xffu;
        out |= ((a * (256u - t256) + b * t256) >> 8) << shift;
    }
    return out;
}

static unsigned short tile_place[1024];     /* V1.23.5: every canvas's (include/paint.h). */
static u32 tile_place_made;

u32 xo_canvas_begin(struct xo_canvas *c, const struct xo_video_config *v, volatile u32 *pixels) {
    if (!c || !v || !pixels || !v->width || !v->height || v->pitch < v->width || (v->pitch & 31u)) return 1;
    c->pixels = pixels;
    c->list = 0;
    c->layer = 0;
    c->width = v->width;
    c->height = v->height;
    c->tiles_per_row = v->pitch / 32u;
    /* V1.23.5: the one table, made once, by thread 0, before any band reads it (a point's place in its
     * tile is the same whatever the image: xo_video_offset's pitch only says which tile). */
    if (!tile_place_made) {
        for (u32 y = 0; y < 32u; ++y)
            for (u32 x = 0; x < 32u; ++x)
                tile_place[y * 32u + x] = (unsigned short)(xo_video_offset(x, y, v->pitch) & 1023u);
        tile_place_made = 1;
    }
    c->place = tile_place;
    xo_canvas_unclip(c);
    return 0;
}

enum { ORDER_FILL, ORDER_ROUND, ORDER_FRAME, ORDER_DISC, ORDER_MASK, ORDER_TEXT, ORDER_ICON, ORDER_CLIP, ORDER_UNCLIP,
       ORDER_PICTURE };

/* The next order of the list, or 0 when it is full (counted). */
static struct xo_paint_order *order(struct xo_canvas *c, u32 kind) {
    struct xo_paint_list *l = c->list;
    if (l->orders >= XO_PAINT_ORDERS) {
        l->lost++;
        return 0;
    }
    struct xo_paint_order *o = &l->order[l->orders++];
    o->kind = kind;
    o->x = o->y = o->w = o->h = o->r = o->t = 0;
    o->rgb = o->alpha = o->index = o->text = 0;
    o->data = 0;
    return o;
}

void xo_canvas_unclip(struct xo_canvas *c) {
    if (c->list) {
        order(c, ORDER_UNCLIP);
        return;
    }
    c->clip_x0 = c->clip_y0 = 0;
    c->clip_x1 = (int)c->width;
    c->clip_y1 = (int)c->height;
}

void xo_canvas_clip(struct xo_canvas *c, int x, int y, int w, int h) {
    if (c->list) {
        struct xo_paint_order *o = order(c, ORDER_CLIP);
        if (o) {
            o->x = x;
            o->y = y;
            o->w = w;
            o->h = h;
        }
        return;
    }
    c->clip_x0 = x < 0 ? 0 : x;
    c->clip_y0 = y < 0 ? 0 : y;
    c->clip_x1 = x + w > (int)c->width ? (int)c->width : x + w;
    c->clip_y1 = y + h > (int)c->height ? (int)c->height : y + h;
    if (c->clip_x1 < c->clip_x0) c->clip_x1 = c->clip_x0;
    if (c->clip_y1 < c->clip_y0) c->clip_y1 = c->clip_y0;
}

static volatile u32 *at(const struct xo_canvas *c, u32 x, u32 y) {
    return c->pixels + ((y >> 5) * c->tiles_per_row + (x >> 5)) * 1024u + c->place[((y & 31u) << 5) | (x & 31u)];
}

/* The part of [x, x + w) x [y, y + h) inside the clip; 0 when nothing. */
static u32 clipped(const struct xo_canvas *c, int *x, int *y, int *w, int *h) {
    int x0 = *x, y0 = *y, x1 = *x + *w, y1 = *y + *h;
    if (x0 < c->clip_x0) x0 = c->clip_x0;
    if (y0 < c->clip_y0) y0 = c->clip_y0;
    if (x1 > c->clip_x1) x1 = c->clip_x1;
    if (y1 > c->clip_y1) y1 = c->clip_y1;
    if (x1 <= x0 || y1 <= y0) return 0;
    *x = x0;
    *y = y0;
    *w = x1 - x0;
    *h = y1 - y0;
    return 1;
}

static void put(struct xo_canvas *c, int x, int y, u32 rgb, u32 alpha) {
    if (x < c->clip_x0 || y < c->clip_y0 || x >= c->clip_x1 || y >= c->clip_y1 || !alpha) return;
    volatile u32 *p = at(c, (u32)x, (u32)y);
    *p = c->layer ? xo_paint_blend_layer(*p, rgb, alpha) : xo_paint_blend(*p, rgb, alpha);
}

void xo_canvas_layer(struct xo_canvas *c, u32 on) { c->layer = on != 0; }

/* V1.70.0 (measured on the PC, work/mesure_textes.py: emptying the layer was half of a face's drawing, each point
 * found through its tile's table): a whole row of tiles is its tiles' words one after the other, set in a run.
 * The same words as before, no other. */
void xo_canvas_clear_rows(struct xo_canvas *c, u32 y0, u32 y1) {
    if (y1 > c->height) y1 = c->height;
    u32 whole = c->width >> 5;                              /* Whole tiles across. */
    for (u32 y = y0; y < y1;) {
        if (!(y & 31u) && y + 32u <= y1 && whole) {
            u32 *p = (u32 *)(c->pixels + (y >> 5) * c->tiles_per_row * 1024u);
            for (u32 n = whole * 128u; n; --n, p += 8) p[0] = p[1] = p[2] = p[3] = p[4] = p[5] = p[6] = p[7] = 0;
            for (u32 row = y; row < y + 32u; ++row)         /* What is left of a tile cut by the image's edge. */
                for (u32 x = whole * 32u; x < c->width; ++x) *at(c, x, row) = 0;
            y += 32u;
            continue;
        }
        for (u32 x = 0; x < c->width; ++x) *at(c, x, y) = 0;
        y++;
    }
}

/* A shape's order: where, how big, its colour. */
static void shape(struct xo_canvas *c, u32 kind, int x, int y, int w, int h, int r, int t, u32 rgb, u32 alpha) {
    struct xo_paint_order *o = order(c, kind);
    if (!o) return;
    o->x = x;
    o->y = y;
    o->w = w;
    o->h = h;
    o->r = r;
    o->t = t;
    o->rgb = rgb;
    o->alpha = alpha;
}

/* Rows [*y0, *y1) of a shape, cut to the clip; 0 when none is left. */
static u32 rows_in(const struct xo_canvas *c, int *y0, int *y1) {
    if (*y0 < c->clip_y0) *y0 = c->clip_y0;
    if (*y1 > c->clip_y1) *y1 = c->clip_y1;
    return *y1 > *y0;
}

void xo_paint_fill(struct xo_canvas *c, int x, int y, int w, int h, u32 rgb, u32 alpha) {
    if (c->list) {
        if (alpha) shape(c, ORDER_FILL, x, y, w, h, 0, 0, rgb, alpha);
        return;
    }
    if (!alpha || !clipped(c, &x, &y, &w, &h)) return;
    u32 layer = c->layer, word = layer ? xo_paint_word(rgb) | 0xffu : xo_paint_word(rgb);
    /* V1.70.0: the colour's word made once, the row's tiles and its table found once a row (the same points, the
     * same words as at() and the two blends gave). */
    for (int py = y; py < y + h; ++py) {
        const unsigned short *place = c->place + (((u32)py & 31u) << 5);
        volatile u32 *row = c->pixels + ((u32)py >> 5) * c->tiles_per_row * 1024u;
        if (alpha >= 255u) {
            for (int px = x; px < x + w; ++px) row[((u32)px >> 5) * 1024u + place[(u32)px & 31u]] = word;
        } else if (layer) {
            for (int px = x; px < x + w; ++px) {
                volatile u32 *p = row + ((u32)px >> 5) * 1024u + place[(u32)px & 31u];
                *p = blend_layer_made(*p, word, alpha);
            }
        } else {
            for (int px = x; px < x + w; ++px) {
                volatile u32 *p = row + ((u32)px >> 5) * 1024u + place[(u32)px & 31u];
                *p = blend_made(*p, word, alpha);
            }
        }
    }
}

static u32 isqrt(u32 v) {
    u32 r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* Coverage (0..256) of the point (px, py) by a disc of radius r (sixteenths)
 * centred at (cx, cy) (sixteenths): 1 point of smoothing at the edge. */
static u32 disc_cover(int px, int py, int cx16, int cy16, int r16) {
    int dx = px * 16 + 8 - cx16, dy = py * 16 + 8 - cy16;
    u32 d = isqrt((u32)(dx * dx + dy * dy));            /* Sixteenths. */
    int edge = r16 + 8 - (int)d;
    if (edge <= 0) return 0;
    if (edge >= 16) return 256u;
    return (u32)edge * 16u;
}

/* Coverage of a point by a rounded rectangle. */
static u32 round_cover(int px, int py, int x, int y, int w, int h, int r) {
    if (w <= 0 || h <= 0 || px < x || py < y || px >= x + w || py >= y + h) return 0;
    if (r <= 0) return 256u;
    int cx, cy;
    if (px < x + r) cx = x + r;
    else if (px >= x + w - r) cx = x + w - r;
    else return 256u;
    if (py < y + r) cy = y + r;
    else if (py >= y + h - r) cy = y + h - r;
    else return 256u;
    return disc_cover(px, py, cx * 16, cy * 16, r * 16);
}

/* ---- V1.69.0: frosted glass ----
 * The theme's picture as the image shows it (stretched to the image), kept small and blurred: FROST_W x FROST_H
 * colours, read between four of them. Made on the main thread before a face is drawn; only read while drawing. */
#define FROST_W 128u
#define FROST_H 72u
static struct {
    u32 on, made, sets;
    u8 rgb[FROST_W * FROST_H * 3u];                     /* Red, green, blue: three bytes a colour (the reserve). */
} frost;

static u32 frost_rgb_of(u32 word) { return ((word >> 24) & 0xffu) | ((word >> 8) & 0xff00u) | ((word << 8) & 0xff0000u); }

/* One line of `count` colours, `step` bytes apart: each with its two neighbours. */
static void frost_blur_line(u8 *line, u32 count, u32 step) {
    u8 was[FROST_W * 3u];
    for (u32 i = 0; i < count; ++i)
        for (u32 k = 0; k < 3u; ++k) was[i * 3u + k] = line[i * step + k];
    for (u32 i = 0; i < count; ++i) {
        u32 before = i ? i - 1u : 0u, after = i + 1u < count ? i + 1u : count - 1u;
        for (u32 k = 0; k < 3u; ++k)
            line[i * step + k] = (u8)(((u32)was[before * 3u + k] + was[i * 3u + k] + was[after * 3u + k] + 1u) / 3u);
    }
}

static void frost_make(const u32 *picture, u32 pw, u32 ph) {
    for (u32 gy = 0; gy < FROST_H; ++gy)                /* Each cell: 16 points of its part of the picture. */
        for (u32 gx = 0; gx < FROST_W; ++gx) {
            u32 r = 0, g = 0, b = 0;
            for (u32 k = 0; k < 16u; ++k) {
                u32 sx = ((gx * 4u + (k & 3u)) * pw + pw / 2u) / (FROST_W * 4u), sy = ((gy * 4u + (k >> 2)) * ph + ph / 2u) / (FROST_H * 4u);
                u32 rgb = frost_rgb_of(picture[(sy < ph ? sy : ph - 1u) * pw + (sx < pw ? sx : pw - 1u)]);
                r += rgb >> 16;
                g += (rgb >> 8) & 0xffu;
                b += rgb & 0xffu;
            }
            u8 *cell = frost.rgb + (gy * FROST_W + gx) * 3u;
            cell[0] = (u8)(r / 16u);
            cell[1] = (u8)(g / 16u);
            cell[2] = (u8)(b / 16u);
        }
    for (u32 pass = 0; pass < 2u; ++pass) {             /* Blurred: along the rows, down the columns, twice. */
        for (u32 gy = 0; gy < FROST_H; ++gy) frost_blur_line(frost.rgb + gy * FROST_W * 3u, FROST_W, 3u);
        for (u32 gx = 0; gx < FROST_W; ++gx) frost_blur_line(frost.rgb + gx * 3u, FROST_H, FROST_W * 3u);
    }
}

u32 xo_paint_frost(u32 on) {
    u32 pw = 0, ph = 0;
    const u32 *picture = xo_theme_picture_of(&pw, &ph);
    frost.on = 0;
    if (!on || !picture || !pw || !ph) return 0;
    if (!frost.made || frost.sets != xo_theme_sets()) {
        frost_make(picture, pw, ph);
        frost.sets = xo_theme_sets();
        frost.made = 1;
    }
    frost.on = 1;
    return 1;
}

/* The rounded rectangle as frosted glass: the blurred picture at each point, tinted, laid as much as `alpha` says.
 * V1.70.2 (the journal of the trial of V1.70.1: a face drawn again took 25 to 38 ms on the console, two images,
 * where each point of a plate read four colours of the blurred picture and weighed them: a score of products):
 * along a row the blurred picture goes from one of its columns to the next in a straight line. The two columns'
 * colours are worked out (between two rows, then tinted) when the row enters a cell, about every ten points, and
 * each point adds a step to three sums: no product, and nothing read of the image where the plate is whole. Within
 * a level of colour of the reckoning point by point. */
static void round_frost(struct xo_canvas *c, int x, int y, int w, int h, int radius, u32 rgb, u32 tint, u32 alpha) {
    int x0 = x, y0 = y, cw = w, ch = h;
    if (!clipped(c, &x0, &y0, &cw, &ch)) return;
    if (alpha > 255u) alpha = 255u;
    if (tint > 256u) tint = 256u;
    /* A point's place in the blurred picture: 22 bits under the cell (16 of the step, 6 of a cell's 64ths). */
    u32 step_x = (((FROST_W - 1u) * 64u) << 16) / (c->width > 1u ? c->width - 1u : 1u);
    u32 step_y = (((FROST_H - 1u) * 64u) << 16) / (c->height > 1u ? c->height - 1u : 1u);
    u32 layer = c->layer, keep = 256u - tint;
    u32 tinted[3] = {((rgb >> 16) & 0xffu) * tint, ((rgb >> 8) & 0xffu) * tint, (rgb & 0xffu) * tint};
    for (int py = y0; py < y0 + ch; ++py) {
        u32 fy = ((u32)py * step_y) >> 16, gy = fy >> 6, ty = fy & 63u;
        if (gy >= FROST_H - 1u) { gy = FROST_H - 2u; ty = 64u; }
        const u8 *above = frost.rgb + gy * FROST_W * 3u, *below = above + FROST_W * 3u;
        const unsigned short *place = c->place + (((u32)py & 31u) << 5);
        volatile u32 *row = c->pixels + ((u32)py >> 5) * c->tiles_per_row * 1024u;
        int corner_row = py < y + radius || py >= y + h - radius;
        u32 at_x = (u32)x0 * step_x, cell = 0xffffffffu, sum[3] = {0, 0, 0}, add[3] = {0, 0, 0};
        for (int px = x0; px < x0 + cw; ++px, at_x += step_x) {
            if ((at_x >> 22) != cell) {                 /* Another cell: its two columns, here. */
                cell = at_x >> 22;
                u32 left = cell < FROST_W - 1u ? cell : FROST_W - 1u, right = left + 1u < FROST_W ? left + 1u : left;
                u32 into = at_x - (cell << 22);
                for (u32 k = 0; k < 3u; ++k) {
                    u32 from = ((((above[left * 3u + k] * (64u - ty) + below[left * 3u + k] * ty) >> 6) * keep) + tinted[k]) >> 8;
                    u32 to = ((((above[right * 3u + k] * (64u - ty) + below[right * 3u + k] * ty) >> 6) * keep) + tinted[k]) >> 8;
                    sum[k] = (from << 22) + (to - from) * into;      /* Unsigned: a fall wraps, and comes back right. */
                    add[k] = (to - from) * step_x;
                }
            }
            u32 word = ((sum[2] >> 22) << 24) | ((sum[1] >> 22) << 16) | ((sum[0] >> 22) << 8);     /* xo_paint_word. */
            sum[0] += add[0];
            sum[1] += add[1];
            sum[2] += add[2];
            u32 k = corner_row && (px < x + radius || px >= x + w - radius) ? round_cover(px, py, x, y, w, h, radius) : 256u;
            if (!k) continue;
            volatile u32 *to = row + ((u32)px >> 5) * 1024u + place[(u32)px & 31u];
            u32 a = (alpha * k) >> 8;
            if (a >= 255u) *to = layer ? word | 0xffu : word;
            else *to = layer ? blend_layer_made(*to, word | 0xffu, a) : blend_made(*to, word, a);
        }
    }
}

void xo_paint_round(struct xo_canvas *c, int x, int y, int w, int h, int radius, u32 rgb, u32 alpha) {
    if (w <= 0 || h <= 0 || !alpha) return;
    if (c->list) {
        shape(c, ORDER_ROUND, x, y, w, h, radius, 0, rgb, alpha);
        return;
    }
    if (y >= c->clip_y1 || y + h <= c->clip_y0) return;
    if (radius * 2 > w) radius = w / 2;
    if (radius * 2 > h) radius = h / 2;
    if (rgb & XO_PAINT_FROST) {                         /* V1.69.0. */
        u32 tint = (rgb >> 25) * 2u;                    /* 0 to 254; in 256ths below. */
        rgb &= 0xffffffu;
        if (frost.on) {
            round_frost(c, x, y, w, h, radius < 0 ? 0 : radius, rgb, tint + (tint >> 6), alpha);
            return;
        }
    }
    if (radius <= 0) {
        xo_paint_fill(c, x, y, w, h, rgb, alpha);
        return;
    }
    xo_paint_fill(c, x + radius, y, w - 2 * radius, h, rgb, alpha);              /* The middle band. */
    xo_paint_fill(c, x, y + radius, radius, h - 2 * radius, rgb, alpha);         /* Left and right. */
    xo_paint_fill(c, x + w - radius, y + radius, radius, h - 2 * radius, rgb, alpha);
    int top_rows = y + radius > c->clip_y0 && y < c->clip_y1;                   /* Corners outside the clip: skipped. */
    int bottom_rows = y + h > c->clip_y0 && y + h - radius < c->clip_y1;
    for (int cy = 0; cy < radius && (top_rows || bottom_rows); ++cy)             /* The four corners. */
        for (int cx = 0; cx < radius; ++cx) {
            u32 k = disc_cover(cx, cy, radius * 16, radius * 16, radius * 16);
            if (!k) continue;
            u32 a = (alpha * k) >> 8;
            put(c, x + cx, y + cy, rgb, a);
            put(c, x + w - 1 - cx, y + cy, rgb, a);
            put(c, x + cx, y + h - 1 - cy, rgb, a);
            put(c, x + w - 1 - cx, y + h - 1 - cy, rgb, a);
        }
}

void xo_paint_frame(struct xo_canvas *c, int x, int y, int w, int h, int radius, int thickness, u32 rgb, u32 alpha) {
    if (w <= 0 || h <= 0 || thickness <= 0 || !alpha) return;
    if (c->list) {
        shape(c, ORDER_FRAME, x, y, w, h, radius, thickness, rgb, alpha);
        return;
    }
    if (radius * 2 > w) radius = w / 2;
    if (radius * 2 > h) radius = h / 2;
    int inner = radius > thickness ? radius - thickness : 0;
    int side = radius > thickness ? radius : thickness;
    int py0 = y, py1 = y + h;
    if (!rows_in(c, &py0, &py1)) return;
    /* V1.70.0: between its corners a frame is four bars, laid in runs: the top and the bottom (its thickness,
     * between the two sides), the left and the right (its thickness, between the corners' rows); only the
     * corners' points ask how much of them is covered. The same points, the same words as when every point of
     * the sides and of the top and bottom rows asked. A frame too narrow for that: as before. */
    int mid0 = x + side, mid1 = x + w - side;
    if (mid1 > mid0) {
        int ya = y + side > py0 ? y + side : py0, yb = y + h - side < py1 ? y + h - side : py1;
        if (yb > ya) {
            xo_paint_fill(c, x, ya, thickness, yb - ya, rgb, alpha);
            xo_paint_fill(c, x + w - thickness, ya, thickness, yb - ya, rgb, alpha);
        }
    }
    for (int py = py0; py < py1; ++py) {
        int full = py < y + side || py >= y + h - side;
        if (mid1 > mid0) {
            if (!full) continue;                        /* The two bars above. */
            if (py < y + thickness || py >= y + h - thickness) xo_paint_fill(c, mid0, py, mid1 - mid0, 1, rgb, alpha);
        }
        for (int px = x; px < x + w; ++px) {
            if ((!full || mid1 > mid0) && px == mid0 && mid1 > px) {
                px = mid1 - 1;                          /* The inside, skipped (and the run above). */
                continue;
            }
            u32 outer = round_cover(px, py, x, y, w, h, radius);
            u32 hole = round_cover(px, py, x + thickness, y + thickness, w - 2 * thickness, h - 2 * thickness, inner);
            if (outer > hole) put(c, px, py, rgb, (alpha * (outer - hole)) >> 8);
        }
    }
}

void xo_paint_disc(struct xo_canvas *c, int cx16, int cy16, int r16, u32 rgb, u32 alpha) {
    if (c->list) {
        shape(c, ORDER_DISC, cx16, cy16, 0, 0, r16, 0, rgb, alpha);
        return;
    }
    int x0 = (cx16 - r16) / 16 - 1, x1 = (cx16 + r16) / 16 + 1, y0 = (cy16 - r16) / 16 - 1, y1 = (cy16 + r16) / 16 + 1;
    int end = y1 + 1;
    if (!rows_in(c, &y0, &end)) return;
    y1 = end - 1;
    for (int py = y0; py <= y1; ++py)
        for (int px = x0; px <= x1; ++px) {
            u32 k = disc_cover(px, py, cx16, cy16, r16);
            if (k) put(c, px, py, rgb, (alpha * k) >> 8);
        }
}

void xo_paint_mask(struct xo_canvas *c, int x, int y, u32 w, u32 h, const u8 *levels, u32 row_bytes, u32 rgb, u32 alpha) {
    if (!levels || !alpha) return;
    if (c->list) {
        struct xo_paint_order *o = order(c, ORDER_MASK);
        if (o) {
            o->x = x;
            o->y = y;
            o->w = (int)w;
            o->h = (int)h;
            o->t = (int)row_bytes;
            o->rgb = rgb;
            o->alpha = alpha;
            o->data = levels;
        }
        return;
    }
    int first = y, last = y + (int)h;
    if (!rows_in(c, &first, &last) || x >= c->clip_x1 || x + (int)w <= c->clip_x0) return;
    u32 weight[16];                                 /* Each level's weight, worked out once. */
    for (u32 level = 0; level < 16u; ++level) weight[level] = (alpha * level * 17u) / 255u;
    for (int py = first; py < last; ++py) {
        const u8 *line = levels + (u32)(py - y) * row_bytes;
        for (u32 col = 0; col < w; ++col) {
            u32 level = (col & 1u) ? line[col >> 1] & 15u : line[col >> 1] >> 4;
            if (level) put(c, x + (int)col, py, rgb, weight[level]);
        }
    }
}

static u32 glyph_index(u8 code) {
    return code >= 32u && code < 127u ? code - 32u : code >= 160u ? code - 160u + 95u : '?' - 32u;
}

u32 xo_text_width(const struct xo_font *f, const char *text) {
    u32 w = 0;
    for (u32 n = 0; text && text[n]; ++n) w += f->advance[glyph_index((u8)text[n])];
    return w;
}

/* Each letter's box starts one point before the pen; the pen moves by its advance. */
u32 xo_paint_text(struct xo_canvas *c, const struct xo_font *f, int x, int y, const char *text, u32 rgb, u32 alpha) {
    if (c->list) {
        u32 n = 0;
        while (text && text[n]) n++;
        struct xo_paint_list *l = c->list;
        if (n && l->text_used + n + 1u <= XO_PAINT_TEXT_BYTES) {
            struct xo_paint_order *o = order(c, ORDER_TEXT);
            if (o) {
                o->x = x;
                o->y = y;
                o->rgb = rgb;
                o->alpha = alpha;
                o->data = f;
                o->text = l->text_used;
                for (u32 k = 0; k <= n; ++k) l->text[l->text_used + k] = text[k];
                l->text_used += n + 1u;
            }
        } else if (n) {
            l->lost++;
        }
        return xo_text_width(f, text);
    }
    if (y >= c->clip_y1 || y + (int)f->height <= c->clip_y0) return xo_text_width(f, text);
    u32 pen = 0;
    for (u32 n = 0; text && text[n]; ++n) {
        u32 index = glyph_index((u8)text[n]), drawing = f->slot[index];
        const u8 *box = f->box + drawing * 4u;          /* V1.23.6: the drawing's ink only (none: a space). */
        if (box[2] && box[3])
            xo_paint_mask(c, x + (int)pen - 1 + (int)box[0], y + (int)box[1], box[2], box[3], f->glyphs + f->offset[drawing],
                          ((u32)box[2] + 1u) / 2u, rgb, alpha);
        pen += f->advance[index];
    }
    return pen;
}

void xo_paint_icon(struct xo_canvas *c, const struct xo_icons *set, u32 icon, int x, int y, u32 rgb, u32 alpha) {
    if (icon >= set->count) return;
    if (c->list) {
        struct xo_paint_order *o = order(c, ORDER_ICON);
        if (o) {
            o->x = x;
            o->y = y;
            o->rgb = rgb;
            o->alpha = alpha;
            o->index = icon;
            o->data = set;
        }
        return;
    }
    u32 at = set->slot ? set->slot[icon] : icon;   /* M125: the big size has the cards' pictograms only. */
    if (at == 255u) return;
    const u8 *box = set->box + at * 4u;            /* V1.23.6: the pictogram's ink only. */
    if (box[2] && box[3])
        xo_paint_mask(c, x + (int)box[0], y + (int)box[1], box[2], box[3], set->data + set->offset[at],
                      ((u32)box[2] + 1u) / 2u, rgb, alpha);
}

/* V1.27.0: a picture, `w` x `h` words of 0x00RRGGBB, top row first, laid at (x, y). V1.33.0: a word's top byte,
 * when not 0, says how transparent that point is (255: not drawn), for the section Jeux's logos. */
void xo_paint_picture(struct xo_canvas *c, int x, int y, u32 w, u32 h, const u32 *points, u32 alpha) {
    if (!points || !w || !h || !alpha || w > 4096u || h > 4096u) return;
    if (c->list) {
        struct xo_paint_order *o = order(c, ORDER_PICTURE);
        if (o) {
            o->x = x;
            o->y = y;
            o->w = (int)w;
            o->h = (int)h;
            o->alpha = alpha;
            o->data = points;
        }
        return;
    }
    int px0 = x, py0 = y, pw = (int)w, ph = (int)h;
    if (!clipped(c, &px0, &py0, &pw, &ph)) return;
    for (int py = py0; py < py0 + ph; ++py) {
        const u32 *row = points + (u32)(py - y) * w;
        for (int px = px0; px < px0 + pw; ++px) {
            u32 rgb = row[px - x] & 0xffffffu, clear = row[px - x] >> 24, a = alpha;
            if (clear) {
                if (clear >= 255u) continue;
                a = alpha * (255u - clear) / 255u;
            }
            volatile u32 *p = at(c, (u32)px, (u32)py);
            *p = a >= 255u ? (c->layer ? xo_paint_word(rgb) | 0xffu : xo_paint_word(rgb))
               : c->layer ? xo_paint_blend_layer(*p, rgb, a) : xo_paint_blend(*p, rgb, a);
        }
    }
}

/* ---- M125: drawing by bands ---- */
void xo_paint_list_start(struct xo_canvas *c, struct xo_paint_list *list) {
    list->orders = list->text_used = list->lost = 0;
    c->list = list;
}

void xo_paint_list_stop(struct xo_canvas *c) { c->list = 0; }

void xo_canvas_band(struct xo_canvas *band, const struct xo_canvas *whole, u32 y0, u32 y1) {
    band->pixels = whole->pixels;
    band->width = whole->width;
    band->height = whole->height;
    band->tiles_per_row = whole->tiles_per_row;
    band->list = 0;
    band->layer = whole->layer;
    band->place = whole->place;
    if (y1 > whole->height) y1 = whole->height;
    if (y0 > y1) y0 = y1;
    band->clip_x0 = 0;
    band->clip_x1 = (int)whole->width;
    band->clip_y0 = (int)y0;
    band->clip_y1 = (int)y1;
}

u32 xo_paint_list_crosses(const struct xo_paint_list *l, int row) {
    if (!l) return 1;
    for (u32 i = 0; i < l->orders && i < XO_PAINT_ORDERS; ++i) {
        const struct xo_paint_order *o = &l->order[i];
        int top, bottom;
        switch (o->kind) {
        case ORDER_FILL: case ORDER_ROUND: case ORDER_FRAME: case ORDER_MASK: case ORDER_PICTURE:
            top = o->y;
            bottom = o->y + o->h;
            break;
        case ORDER_DISC:                        /* Its middle and its radius in sixteenths of a point. */
            top = (o->y - o->r) / 16 - 1;
            bottom = (o->y + o->r) / 16 + 2;
            break;
        case ORDER_TEXT:
            top = o->y - 1;
            bottom = o->y + (o->data ? (int)((const struct xo_font *)o->data)->height : 0) + 1;
            break;
        case ORDER_ICON:
            top = o->y;
            bottom = o->y + (o->data ? (int)((const struct xo_icons *)o->data)->size : 0);
            break;
        default: continue;                      /* A clip draws nothing. */
        }
        if (row >= top && row < bottom) return 1;
    }
    return l->lost != 0u;                       /* An order that did not fit: not known. */
}

void xo_paint_replay(struct xo_canvas *c, const struct xo_paint_list *l) { xo_paint_replay_timed(c, l, 0, 0); }

/* V1.70.2: the same, and with a clock the time of each order added to its kind's (include/paint.h). */
void xo_paint_replay_timed(struct xo_canvas *c, const struct xo_paint_list *l, u32 (*clock)(void), u32 *spent) {
    int bx0 = c->clip_x0, by0 = c->clip_y0, bx1 = c->clip_x1, by1 = c->clip_y1;
    c->list = 0;
    if (!spent) clock = 0;
    for (u32 i = 0; i < l->orders && i < XO_PAINT_ORDERS; ++i) {
        const struct xo_paint_order *o = &l->order[i];
        u32 from = clock ? clock() : 0u;
        switch (o->kind) {
        case ORDER_FILL: xo_paint_fill(c, o->x, o->y, o->w, o->h, o->rgb, o->alpha); break;
        case ORDER_ROUND: xo_paint_round(c, o->x, o->y, o->w, o->h, o->r, o->rgb, o->alpha); break;
        case ORDER_FRAME: xo_paint_frame(c, o->x, o->y, o->w, o->h, o->r, o->t, o->rgb, o->alpha); break;
        case ORDER_DISC: xo_paint_disc(c, o->x, o->y, o->r, o->rgb, o->alpha); break;
        case ORDER_MASK: xo_paint_mask(c, o->x, o->y, (u32)o->w, (u32)o->h, o->data, (u32)o->t, o->rgb, o->alpha); break;
        case ORDER_TEXT:
            if (o->text < XO_PAINT_TEXT_BYTES) xo_paint_text(c, o->data, o->x, o->y, l->text + o->text, o->rgb, o->alpha);
            break;
        case ORDER_ICON: xo_paint_icon(c, o->data, o->index, o->x, o->y, o->rgb, o->alpha); break;
        case ORDER_PICTURE: xo_paint_picture(c, o->x, o->y, (u32)o->w, (u32)o->h, o->data, o->alpha); break;
        case ORDER_CLIP: {
            /* The order's clip, inside the band's. */
            int x0 = o->x < 0 ? 0 : o->x, y0 = o->y < 0 ? 0 : o->y, x1 = o->x + o->w, y1 = o->y + o->h;
            c->clip_x0 = x0 > bx0 ? x0 : bx0;
            c->clip_y0 = y0 > by0 ? y0 : by0;
            c->clip_x1 = x1 < bx1 ? x1 : bx1;
            c->clip_y1 = y1 < by1 ? y1 : by1;
            if (c->clip_x1 < c->clip_x0) c->clip_x1 = c->clip_x0;
            if (c->clip_y1 < c->clip_y0) c->clip_y1 = c->clip_y0;
            break;
        }
        case ORDER_UNCLIP:
            c->clip_x0 = bx0;
            c->clip_y0 = by0;
            c->clip_x1 = bx1;
            c->clip_y1 = by1;
            break;
        default: break;
        }
        if (clock && o->kind <= ORDER_PICTURE)
            spent[o->kind == ORDER_ROUND && (o->rgb & XO_PAINT_FROST) && frost.on ? XO_PAINT_KIND_GLASS : o->kind] += clock() - from;
    }
    c->clip_x0 = bx0;
    c->clip_y0 = by0;
    c->clip_x1 = bx1;
    c->clip_y1 = by1;
}

void xo_paint_list_wipe(struct xo_paint_list *list) {
    volatile char *p = list->text;
    for (u32 i = 0; i < list->text_used && i < XO_PAINT_TEXT_BYTES; ++i) p[i] = 0;
    list->text_used = 0;
}

/* ---- the background ----
 * Sizes are those of the mock-up the user chose (640 x 360), scaled. */
static int sine(u32 phase) { return xo_sine[phase & 1023u]; }       /* x 16384 */

/* 1024ths of a turn after time_ms, at `speed` of them a second: no overflow
 * for 200 days and more. */
static u32 turns(u32 time_ms, u32 speed) {
    return (time_ms / 1000u) * speed + (time_ms % 1000u) * speed / 1000u;
}

/* sine x amplitude (of 360) as sixteenths of a point on an image `height` high. */
static int lift(int s, int amplitude, u32 height) {
    return (s * amplitude / 8) * (int)height / 46080;
}

/* A small number from an index: positions of the lights, always the same. */
static u32 scatter(u32 n) {
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    n ^= n >> 16;
    return n;
}

void xo_backdrop_prepare(struct xo_backdrop *b, u32 width, u32 height, u32 time_ms, u32 style) {
    static const u32 tints[XO_BACKDROP_LAYERS] = {0x4f5cffu, 0x8f7bffu, 0x36b8ffu};
    static const u32 alphas[XO_BACKDROP_LAYERS] = {41u, 36u, 26u};
    static const u32 aurora_tints[XO_BACKDROP_LAYERS] = {0x6e5affu, 0x36b8ffu, 0xa078ffu};
    if (width > XO_BACKDROP_WIDEST) width = XO_BACKDROP_WIDEST;
    b->width = width;
    b->height = height;
    if (xo_theme_value_given(XO_THEME_STYLE)) style = xo_theme_value(XO_THEME_STYLE);   /* V1.53.0: the theme's. */
    b->style = style < XO_BACKDROP_STYLES ? style : XO_BACKDROP_BOTH;
    b->time_ms = time_ms;
    b->top = xo_theme_colour(XO_THEME_TOP);              /* V1.52.0: the theme's (Classique: as before). */
    b->bottom = xo_theme_colour(XO_THEME_BOTTOM);
    /* Phases advance in 1024ths of a turn: speed in turns a second x 1024. */
    for (u32 k = 0; k < XO_BACKDROP_LAYERS; ++k) {
        b->tint[k] = xo_theme_given(XO_THEME_VEIL1 + k) ? xo_theme_colour(XO_THEME_VEIL1 + k)
                   : b->style == XO_BACKDROP_AURORA ? aurora_tints[k] : tints[k];
        b->alpha[k] = b->style == XO_BACKDROP_AURORA ? 30u - 5u * k : alphas[k];
    }
    static const u32 base[XO_BACKDROP_LAYERS] = {198u, 223u, 252u};          /* Crest, of 360. */
    static const u32 high[XO_BACKDROP_LAYERS] = {26u, 20u, 30u};             /* Height, of 360. */
    static const u32 speed[XO_BACKDROP_LAYERS] = {147u, 212u, 114u};        /* 1024ths of a turn a second. */
    for (u32 k = 0; k < XO_BACKDROP_LAYERS; ++k) {
        u32 t1 = turns(time_ms, speed[k]) + k * 163u, t2 = turns(time_ms, 98u);
        for (u32 x = 0; x < width; ++x) {
            u32 mock = x * 640u / width;                          /* x in the mock-up's points. */
            if (b->style == XO_BACKDROP_AURORA) {
                /* sin(X/120 + 0.5 t + 2k): a band's middle around 120 + 40k (of 360). */
                u32 phase = mock * 1024u / 754u + turns(time_ms, 81u) + k * 326u;
                int mid = (int)((120u + 40u * k) * 16u * height / 360u) + lift(sine(phase), 30, height);
                b->line[k][x] = mid;
            } else {
                u32 p1 = mock * 1024u / 565u + t1, p2 = mock * 1024u / 258u + 4096u - (t2 % 1024u);
                int crest = (int)(base[k] * 16u * height / 360u) + lift(sine(p1), (int)high[k], height)
                            + lift(sine(p2), 6, height);
                b->line[k][x] = crest;
            }
        }
    }
}

/* Rows [y0, y1): the gradient, then waves or bands. Touches those rows only. */
void xo_backdrop_rows(struct xo_canvas *c, const struct xo_backdrop *b, u32 y0, u32 y1) {
    u32 waves = b->style == XO_BACKDROP_BOTH || b->style == XO_BACKDROP_WAVES;
    u32 aurora = b->style == XO_BACKDROP_AURORA;
    if (y1 > c->height) y1 = c->height;
    u32 pw = 0, ph = 0;
    const u32 *picture = xo_theme_picture_of(&pw, &ph);
    for (u32 y = y0; y < y1; ++y) {
        if (picture) {                  /* V1.52.0: the theme's picture, stretched; no waves over it. */
            const u32 *row = picture + (b->height ? (y < b->height ? y * (ph < 4096u ? ph : 4096u) / b->height : ph - 1u) : 0u) * pw;
            for (u32 x = 0, step = c->width ? ((pw << 16) + c->width - 1u) / c->width : 0u, from = 0; x < c->width; ++x, from += step)
                *at(c, x, y) = row[(from >> 16) < pw ? from >> 16 : pw - 1u];
            continue;
        }
        u32 base = xo_paint_mix(b->top, b->bottom, b->height > 1u ? y * 256u / (b->height - 1u) : 0);
        u32 plain = xo_paint_word(base);
        /* Below each crest, a layer's tint: the 8 possible mixtures of this row. */
        u32 mixed[8];
        if (waves) {
            for (u32 m = 0; m < 8u; ++m) {
                u32 w = plain;
                for (u32 k = 0; k < XO_BACKDROP_LAYERS; ++k)
                    if (m & (1u << k)) w = xo_paint_blend(w, b->tint[k], b->alpha[k]);
                mixed[m] = w;
            }
        }
        int y16 = (int)y * 16 + 8;
        for (u32 x = 0; x < c->width; ++x) {
            u32 word = plain;
            if (waves && x < b->width) {
                u32 mask = 0, edge = 0;
                int edge_at = 0;
                for (u32 k = 0; k < XO_BACKDROP_LAYERS; ++k) {
                    int d = y16 - b->line[k][x];
                    if (d >= 8) mask |= 1u << k;
                    else if (d > -8) {
                        edge |= 1u << k;
                        edge_at = d + 8;                           /* 0..15: how far in. */
                    }
                }
                word = mixed[mask];
                if (edge) word = xo_paint_blend(word, b->tint[edge == 1u ? 0 : edge == 2u ? 1 : 2],
                                                (b->alpha[edge == 1u ? 0 : edge == 2u ? 1 : 2] * (u32)edge_at) / 16u);
            } else if (aurora && x < b->width) {
                for (u32 k = 0; k < XO_BACKDROP_LAYERS; ++k) {
                    int d = y16 - b->line[k][x];
                    if (d < 0) d = -d;
                    int half = (int)(20u * 16u * b->height / 360u);          /* 40 of 360 wide. */
                    if (d < half) word = xo_paint_blend(word, b->tint[k], b->alpha[k] * (u32)(half - d) / (u32)half);
                }
            }
            *at(c, x, y) = word;
        }
    }
}

void xo_backdrop_lights(struct xo_canvas *c, const struct xo_backdrop *b) {
    if (b->style != XO_BACKDROP_BOTH && b->style != XO_BACKDROP_LIGHTS) return;
    u32 w = b->width, h = b->height;
    for (u32 i = 0; i < XO_BACKDROP_LIGHTS_COUNT; ++i) {
        u32 r = scatter(i * 4u + 1u), s = scatter(i * 4u + 2u), q = scatter(i * 4u + 3u);
        u32 speed16 = 9u + s % 22u;                         /* 1/16 mock-up point a 1/60 s: 0.56..1.9. */
        u32 span16 = (360u + 8u) * 16u;                     /* In the mock-up's points, then scaled. */
        u32 risen = ((b->time_ms / 1000u) % span16) * speed16 * 60u + (b->time_ms % 1000u) * speed16 * 60u / 1000u;
        int y16 = ((int)((r % span16 + span16 - risen % span16) % span16) - 4 * 16) * (int)h / 360;
        u32 phase = q % 1024u + turns(b->time_ms, 163u);
        int x16 = (int)((r >> 8) % w) * 16 + sine(phase) * 4 * 16 / 16384 * (int)w / 640;
        int r16 = (int)((13u + q % 29u) * h / 360u);         /* 0.8..2.6 mock-up points. */
        u32 glow = 90u + (u32)((sine(phase * 2u + 256u) + 16384) * 90 / 32768);
        u32 veil = XO_THEME_VEIL1 + i % 3u;             /* V1.54.1: the theme's, when it gives them. */
        xo_paint_disc(c, x16, y16, r16 < 8 ? 8 : r16, xo_theme_given(veil) ? xo_theme_colour(veil) : 0xb9b0ffu, glow);
    }
}

/* V1.8.0: `num` / `den` as the bits of a float, for the chip's corners (the kernel has
 * no floating point); truncated, not rounded. */
u32 xo_paint_float(int num, u32 den) {
    if (!num || !den) return 0;
    u32 sign = num < 0 ? 0x80000000u : 0u, n = num < 0 ? (u32)-num : (u32)num, mantissa = 0;
    int e = 0;
    while (n >= 2u * den) {
        den <<= 1;
        ++e;
    }
    while (n < den) {
        n <<= 1;
        --e;
    }
    u32 rest = n - den;
    for (u32 i = 0; i < 23u; ++i) {
        rest <<= 1;
        mantissa <<= 1;
        if (rest >= den) {
            rest -= den;
            mantissa |= 1u;
        }
    }
    return sign | ((u32)(e + 127) << 23) | mantissa;
}
