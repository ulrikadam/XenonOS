/* V1.76.0: the pictures of the cards of the interface "Arc" (include/art.h), drawn in shapes by the kernel itself.
 *
 * A picture is laid out on a sheet of 200 by 128 (the card of the draft), in eighths of its points, whatever the
 * picture's own size. Every shape is filled row by row: four lines a row say where the shape is (from where to
 * where, to the 256th of a point), what they cover is added up for each point, and the point takes the colour by
 * as much. Whole numbers only: no floating point in the kernel. */
#include "art.h"
#include "ui_assets.h"

#define DARK 0x05060du
#define WHITE 0xffffffu

struct art {
    u32 *at;                    /* width x height words, 0x00RRGGBB while it is drawn. */
    int w, h;
    u32 high, low, seed;
    int lean;                   /* How much the gradient leans to the right: 0 to 128 of 256. */
};

/* The next number of the picture's own sequence: 24 bits. */
static u32 turn(struct art *a) {
    a->seed = a->seed * 1664525u + 1013904223u;
    return a->seed >> 8;
}

static int between(struct art *a, int from, int to) { return from + (int)(turn(a) % (u32)(to - from + 1)); }

/* From the sheet's eighths to the picture's 256ths of a point. Lengths go as widths do: a circle stays round. */
static int px(const struct art *a, int v8) { return v8 * a->w * 32 / 200; }
static int py(const struct art *a, int v8) { return v8 * a->h / 4; }

static u32 root(u32 v) {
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

static u32 mixed(u32 from, u32 to, u32 part) {      /* part: 0 (from) to 256 (to). */
    u32 keep = 256u - part;
    return ((((from & 0xff00ffu) * keep + (to & 0xff00ffu) * part) >> 8) & 0xff00ffu)
         | ((((from & 0x00ff00u) * keep + (to & 0x00ff00u) * part) >> 8) & 0x00ff00u);
}

static void blend(u32 *p, u32 rgb, u32 part) { *p = mixed(*p, rgb, part > 256u ? 256u : part); }

/* The gradient's colour at a point of the picture. */
static u32 ground(const struct art *a, int col, int row) {
    u32 all = ((u32)(a->w * a->h) * (u32)(256 + a->lean)) >> 8;
    u32 t = ((u32)row * 256u * (u32)a->w + (u32)col * (u32)a->lean * (u32)a->h) / (all ? all : 1u);
    return mixed(a->high, a->low, t > 256u ? 256u : t);
}

/* One of a row's four lines covers from x0 to x1 (256ths): a quarter of each point it crosses, by as much. */
static void span(unsigned short *cover, int width, int x0, int x1) {
    if (x0 < 0) x0 = 0;
    if (x1 > width * 256) x1 = width * 256;
    if (x1 <= x0) return;
    int i0 = x0 >> 8, i1 = (x1 - 1) >> 8;
    if (i0 == i1) {
        cover[i0] = (unsigned short)(cover[i0] + (((x1 - x0) * 64) >> 8));
        return;
    }
    cover[i0] = (unsigned short)(cover[i0] + (((256 - (x0 & 255)) * 64) >> 8));
    for (int i = i0 + 1; i < i1; ++i) cover[i] = (unsigned short)(cover[i] + 64);
    cover[i1] = (unsigned short)(cover[i1] + (((((x1 - 1) & 255) + 1) * 64) >> 8));
}

/* A shape: where it is on the line at `y` (256ths): x[0] to x[1], and x[2] to x[3] when it is there twice. */
typedef u32 spans_of(const int *shape, int y, int *x);

static void fill(struct art *a, int top, int bottom, spans_of *of, const int *shape, u32 rgb, u32 alpha) {
    unsigned short cover[XO_ART_WIDEST];
    int from = top >> 8, to = (bottom + 255) >> 8;
    if (from < 0) from = 0;
    if (to > a->h) to = a->h;
    for (int row = from; row < to; ++row) {
        int x[4];
        for (int i = 0; i < a->w; ++i) cover[i] = 0;
        for (int s = 0; s < 4; ++s) {
            u32 n = of(shape, row * 256 + 32 + 64 * s, x);
            for (u32 k = 0; k < n; ++k) span(cover, a->w, x[2u * k], x[2u * k + 1u]);
        }
        u32 *line = a->at + row * a->w;
        for (int i = 0; i < a->w; ++i)
            if (cover[i]) blend(line + i, rgb, ((cover[i] > 256u ? 256u : cover[i]) * alpha) >> 8);
    }
}

static u32 disc_spans(const int *s, int y, int *x) {            /* Centre, centre, radius. */
    int dy = y < s[1] ? s[1] - y : y - s[1];
    if (dy >= s[2]) return 0;
    int half = (int)root((u32)(s[2] * s[2] - dy * dy));
    x[0] = s[0] - half;
    x[1] = s[0] + half;
    return 1;
}

static u32 ring_spans(const int *s, int y, int *x) {            /* Centre, centre, outer radius, inner radius. */
    int dy = y < s[1] ? s[1] - y : y - s[1];
    if (dy >= s[2]) return 0;
    int outer = (int)root((u32)(s[2] * s[2] - dy * dy));
    x[0] = s[0] - outer;
    if (dy >= s[3]) {
        x[1] = s[0] + outer;
        return 1;
    }
    int inner = (int)root((u32)(s[3] * s[3] - dy * dy));
    x[1] = s[0] - inner;
    x[2] = s[0] + inner;
    x[3] = s[0] + outer;
    return 2;
}

static u32 box_spans(const int *s, int y, int *x) {             /* Left, top, right, bottom, corners' radius. */
    if (y < s[1] || y >= s[3]) return 0;
    int inset = 0, r = s[4], d = y - s[1] < s[3] - y ? y - s[1] : s[3] - y;
    if (d < r) inset = r - (int)root((u32)(r * r - (r - d) * (r - d)));
    x[0] = s[0] + inset;
    x[1] = s[2] - inset;
    return x[1] > x[0];
}

static u32 slant_spans(const int *s, int y, int *x) {           /* Top, bottom; left and right there, and there. */
    int t = (y - s[0]) >> 2, all = (s[1] - s[0]) >> 2;
    if (y < s[0] || y >= s[1] || all <= 0) return 0;
    x[0] = s[2] + (s[4] - s[2]) * t / all;
    x[1] = s[3] + (s[5] - s[3]) * t / all;
    return x[1] > x[0];
}

static u32 diamond_spans(const int *s, int y, int *x) {         /* Centre, centre, half its width, half its height. */
    int dy = y < s[1] ? s[1] - y : y - s[1], all = s[3] >> 2;
    if (dy >= s[3] || all <= 0) return 0;
    int half = s[2] * ((s[3] - dy) >> 2) / all;
    x[0] = s[0] - half;
    x[1] = s[0] + half;
    return half > 0;
}

/* ---- the shapes, in the sheet's eighths ---- */
static void disc(struct art *a, int cx, int cy, int r, u32 rgb, u32 alpha) {
    int s[3] = {px(a, cx), py(a, cy), px(a, r)};
    fill(a, s[1] - s[2], s[1] + s[2], disc_spans, s, rgb, alpha);
}

static void ring(struct art *a, int cx, int cy, int r, int wide, u32 rgb, u32 alpha) {
    int half = px(a, wide) / 2, s[4] = {px(a, cx), py(a, cy), px(a, r) + half, px(a, r) - half};
    if (s[3] < 0) s[3] = 0;
    fill(a, s[1] - s[2], s[1] + s[2], ring_spans, s, rgb, alpha);
}

static void box(struct art *a, int x, int y, int w, int h, int r, u32 rgb, u32 alpha) {
    int s[5] = {px(a, x), py(a, y), px(a, x + w), py(a, y + h), px(a, r)};
    if (2 * s[4] > s[2] - s[0]) s[4] = (s[2] - s[0]) / 2;
    if (2 * s[4] > s[3] - s[1]) s[4] = (s[3] - s[1]) / 2;
    fill(a, s[1], s[3], box_spans, s, rgb, alpha);
}

static void slant(struct art *a, int y0, int y1, int left0, int right0, int left1, int right1, u32 rgb, u32 alpha) {
    int s[6] = {py(a, y0), py(a, y1), px(a, left0), px(a, right0), px(a, left1), px(a, right1)};
    fill(a, s[0], s[1], slant_spans, s, rgb, alpha);
}

static void diamond(struct art *a, int cx, int cy, int half_w, int half_h, u32 rgb, u32 alpha) {
    int s[4] = {px(a, cx), py(a, cy), px(a, half_w), py(a, half_h)};
    fill(a, s[1] - s[3], s[1] + s[3], diamond_spans, s, rgb, alpha);
}

/* A line going down from (x0, y0) to (x1, y1), `wide` across. */
static void line(struct art *a, int x0, int y0, int x1, int y1, int wide, u32 rgb, u32 alpha) {
    int dx = px(a, x1) - px(a, x0), dy = py(a, y1) - py(a, y0);
    if (dy < 16) return;
    if (dx < 0) dx = -dx;
    u32 length = root((u32)((dx >> 4) * (dx >> 4) + (dy >> 4) * (dy >> 4)));
    int half = (int)((u32)px(a, wide) / 2u * length / (u32)(dy >> 4));          /* Across a row: wider when it leans. */
    int s[6] = {py(a, y0), py(a, y1), px(a, x0) - half, px(a, x0) + half, px(a, x1) - half, px(a, x1) + half};
    fill(a, s[0], s[1], slant_spans, s, rgb, alpha);
}

/* Everything under a line of `n` heights, one every `step` from `from`: each column's two halves ask the line. */
static void below(struct art *a, const int *ys, int n, int step, int from, u32 rgb, u32 alpha) {
    for (int i = 0; i < a->w; ++i) {
        int top[2];
        for (int s = 0; s < 2; ++s) {
            int u = (4 * i + 2 * s + 1) * 400 / a->w - from, k = u / step;
            if (u < 0) k = u = 0;
            if (k > n - 2) {
                k = n - 2;
                u = (n - 1) * step;
            }
            top[s] = py(a, ys[k] + (ys[k + 1] - ys[k]) * (u - k * step) / step);
        }
        int first = (top[0] < top[1] ? top[0] : top[1]) >> 8;
        for (int row = first < 0 ? 0 : first; row < a->h; ++row) {
            int covered = 0;
            for (int s = 0; s < 2; ++s) {
                int in = (row + 1) * 256 - top[s];
                covered += in <= 0 ? 0 : in >= 256 ? 256 : in;
            }
            if (covered) blend(a->at + row * a->w + i, rgb, ((u32)covered / 2u * alpha) >> 8);
        }
    }
}

/* An ellipse's line, turned by `angle` (1024 a turn). A point near it asks its sixteen parts whether they lie
 * between the ellipse made half the line larger and the one made as much smaller; the others are passed by.
 * In 32 bits (the kernel has no wider numbers): a point's place as 1024ths of each radius, by the radius's inverse. */
static u32 inverse(int radius) { return radius >= 16 ? 4194304u / (u32)radius : 0u; }      /* 0: no such ellipse. */

static u32 within(int x, int y, int co, int si, u32 inv_x, u32 inv_y) {
    int ax = (x * co + y * si) / 16384, ay = (y * co - x * si) / 16384;
    if (ax < 0) ax = -ax;
    if (ay < 0) ay = -ay;
    if (ax > 4095 || ay > 4095) return 0;
    u32 u = ((u32)ax * inv_x) >> 12, v = ((u32)ay * inv_y) >> 12;
    return u <= 2048u && v <= 2048u && u * u + v * v <= 1048576u;
}

static void orbit(struct art *a, int cx8, int cy8, int rx8, int ry8, int wide8, int angle, u32 rgb, u32 alpha) {
    int cx = px(a, cx8) >> 5, cy = py(a, cy8) >> 5;                     /* Eighths of a point of the picture. */
    int rx = px(a, rx8) >> 5, ry = px(a, ry8) >> 5, half = px(a, wide8) >> 6;
    if (half < 2) half = 2;
    int co = xo_sine[(u32)(angle + 256) & 1023u], si = xo_sine[(u32)angle & 1023u];
    int reach = (rx > ry ? rx : ry) + half + 16;
    int col0 = (cx - reach) / 8, col1 = (cx + reach) / 8 + 1, row0 = (cy - reach) / 8, row1 = (cy + reach) / 8 + 1;
    u32 out_x = inverse(rx + half), out_y = inverse(ry + half), in_x = inverse(rx - half), in_y = inverse(ry - half);
    u32 near_x = inverse(rx + half + 8), near_y = inverse(ry + half + 8);       /* A point further out or in: passed by. */
    u32 far_x = inverse(rx - half - 8), far_y = inverse(ry - half - 8);
    if (!out_x || !out_y) return;
    if (col0 < 0) col0 = 0;
    if (row0 < 0) row0 = 0;
    if (col1 > a->w) col1 = a->w;
    if (row1 > a->h) row1 = a->h;
    for (int row = row0; row < row1; ++row) {
        for (int col = col0; col < col1; ++col) {
            int x = col * 8 + 4 - cx, y = row * 8 + 4 - cy;
            if (!within(x, y, co, si, near_x, near_y) || (far_x && far_y && within(x, y, co, si, far_x, far_y))) continue;
            u32 hits = 0;
            for (int q = 0; q < 16; ++q) {
                int qx = x - 3 + 2 * (q & 3), qy = y - 3 + 2 * (q >> 2);
                if (within(qx, qy, co, si, out_x, out_y) && !(in_x && in_y && within(qx, qy, co, si, in_x, in_y))) hits++;
            }
            if (hits) blend(a->at + row * a->w + col, rgb, (hits * 16u * alpha) >> 8);
        }
    }
}

/* ---- the twelve motifs ---- */
static void sun(struct art *a) {
    int cx = between(a, 560, 1040), cy = 496, r = between(a, 240, 320);
    disc(a, cx, cy, r, WHITE, 230);
    for (int i = 0; i < 5; ++i) {                       /* The ground's colour through it, in lines growing thicker. */
        int y = cy + r * (1 + 4 * i) / 20;
        box(a, cx - r - 16, y, 2 * r + 32, 16 + 52 * i / 5, 0, ground(a, px(a, cx) >> 8, py(a, y) >> 8), 256);
    }
    box(a, 0, 736, 1600, 288, 0, DARK, 141);
    for (int i = -5; i <= 5; ++i) line(a, 800 + 48 * i, 736, 800 + 352 * i, 1024, 8, WHITE, 90);
    for (int i = 1; i < 4; ++i) box(a, 0, 732 + 29 * i * i, 1600, 8, 0, WHITE, 77);
}

static void road(struct art *a) {
    box(a, 0, 560, 1600, 464, 0, DARK, 128);
    slant(a, 560, 1024, 752, 848, 80, 1520, DARK, 154);
    for (int i = 0; i < 5; ++i)
        box(a, 792 - 24 * i / 5, 576 + 448 * i * i / 25, 16 + 48 * i / 5, 24 + 96 * i / 5, 0, WHITE, 218);
    disc(a, between(a, 400, 1200), 368, 160, WHITE, 218);
}

static void robot(struct art *a) {
    box(a, 784, 160, 32, 120, 0, WHITE, 256);
    disc(a, 800, 136, 48, WHITE, 256);
    box(a, 496, 272, 608, 496, 144, WHITE, 243);
    disc(a, 672, 496, 64, a->low, 256);
    disc(a, 928, 496, 64, a->low, 256);
    disc(a, 696, 472, 20, WHITE, 256);
    disc(a, 952, 472, 20, WHITE, 256);
    box(a, 704, 640, 192, 40, 20, a->low, 256);
}

static void mountains(struct art *a) {
    int ys[11];
    int cx = between(a, 320, 1280), cy = between(a, 208, 352);
    disc(a, cx, cy, between(a, 72, 120), WHITE, 218);
    for (int k = 0; k < 3; ++k) {
        for (int i = 0; i <= 10; ++i) ys[i] = 496 + 160 * k + between(a, -128, 112) - (i & 1 ? 0 : 80);
        below(a, ys, 11, 160, 0, DARK, 72u + 56u * (u32)k);
    }
}

static void waves(struct art *a) {
    int ys[38];
    disc(a, between(a, 960, 1360), 272, 128, WHITE, 205);
    for (int k = 0; k < 5; ++k) {
        int phase = between(a, 0, 978), period = 704 + 151 * k;
        for (int i = 0; i < 38; ++i)
            ys[i] = 432 + 120 * k + xo_sine[(u32)(48 * i * 1024 / period + phase) & 1023u] * (56 - 8 * k) / 16384;
        below(a, ys, 38, 48, -80, k & 1 ? WHITE : DARK, k & 1 ? 41u : 77u);
    }
}

static void city(struct art *a) {
    disc(a, between(a, 240, 1360), 240, 96, WHITE, 218);
    for (int x = 0; x < 1600;) {
        int wide = between(a, 96, 192), high = between(a, 208, 624);
        box(a, x, 1024 - high, wide - 16, high, 0, DARK, 184);
        for (int y = 1024 - high + 40; y < 1024 - 48; y += 64) {
            u32 lit = turn(a) % 100u, right = turn(a) & 1u;
            if (lit > 45u) box(a, x + 24 + (right ? 48 : 0), y, 24, 28, 0, 0xffe9a8u, 230);
        }
        x += wide;
    }
}

static void orbits(struct art *a) {
    int cx = between(a, 640, 960), cy = between(a, 448, 560);
    for (int k = 1; k <= 4; ++k)
        orbit(a, cx, cy, 192 * k, 72 * k, 8, 1024 - between(a, 40, 68), WHITE, 141u - 23u * (u32)k);
    disc(a, cx, cy, 104, WHITE, 256);
    disc(a, cx + 416, cy - 176, 40, WHITE, 230);
    disc(a, cx - 560, cy + 160, 28, WHITE, 205);
}

static void crystal(struct art *a) {
    for (int i = 0; i < 16; ++i) {
        int x = between(a, 0, 1600), y = between(a, 0, 1024), s = between(a, 144, 368);
        u32 white = turn(a) & 1u, alpha = (u32)between(a, 20, 66);
        diamond(a, x, y, s * 3 / 5, s, white ? WHITE : DARK, alpha);
    }
    diamond(a, 800, 512, 224, 336, WHITE, 230);
    box(a, 794, 176, 12, 672, 0, a->low, 256);
    box(a, 576, 506, 448, 12, 0, a->low, 256);
}

static void record(struct art *a) {
    for (int k = 0; k < 9; ++k) ring(a, 800, 512, 112 + 40 * k, k % 3 ? 8 : 20, DARK, 128u - 8u * (u32)k);
    disc(a, 800, 512, 96, WHITE, 243);
    disc(a, 800, 512, 20, a->low, 256);
}

static void sound(struct art *a) {
    int phase = between(a, 0, 98);
    for (int i = 0; i < 26; ++i) {
        int s = xo_sine[(u32)(i * 114 + phase) & 1023u], far = i < 13 ? 13 - i : i - 13;
        if (s < 0) s = -s;
        int high = 80 + (s * 560 / 16384) * (20 - far) / 20;
        box(a, 96 + 56 * i, 512 - high / 2, 32, high, 16, WHITE, 225);
    }
}

static void globe(struct art *a) {
    disc(a, 800, 512, 336, DARK, 90);
    ring(a, 800, 512, 336, 13, WHITE, 205);
    orbit(a, 800, 512, 136, 336, 13, 0, WHITE, 205);
    orbit(a, 800, 512, 256, 336, 13, 0, WHITE, 205);
    box(a, 464, 506, 672, 13, 0, WHITE, 205);
    box(a, 504, 346, 592, 13, 0, WHITE, 205);
    box(a, 504, 666, 592, 13, 0, WHITE, 205);
}

static void sheet(struct art *a) {
    box(a, 512, 160, 576, 720, 64, WHITE, 243);
    for (int i = 0; i < 6; ++i) box(a, 592, 272 + 96 * i, between(a, 224, 416), 32, 16, a->low, 205);
}

/* V1.86.0 (the user's "Changer toutes les petites images par de vraies", choice B): a card's real object, in dark
 * plastic, standing to the right of its tile, the tile's colour lighter behind it. Its picture (kernel/ui_file.c)
 * is made for a tile XO_UI_TILE_HEIGHT high; it is enlarged or reduced to this one's height, point by point
 * between its four nearest points, their colours weighed by how much each covers. */
static void glow_behind(struct art *a) {
    int cx = a->w * 256 - 70 * 256 * a->h / (int)XO_UI_TILE_HEIGHT, cy = 50 * 256 * a->h / (int)XO_UI_TILE_HEIGHT;
    int r = 70 * a->h / (int)XO_UI_TILE_HEIGHT;
    u32 light = mixed(a->high, WHITE, 70u);
    if (r <= 0) return;
    for (int row = 0; row < a->h; ++row)
        for (int col = 0; col < a->w; ++col) {
            int dx = (col * 256 + 128 - cx) / 16, dy = (row * 256 + 128 - cy) / 16;
            u32 d = root((u32)(dx * dx + dy * dy)), rr = (u32)r * 16u;
            if (d >= rr) continue;
            u32 near = 256u - d * 256u / rr;
            blend(a->at + row * a->w + col, light, near * near * 90u >> 16);
        }
}

static void object_over(struct art *a, const u32 *obj, u32 box) {
    int bx = (int)(box & 255u), by = (int)(box >> 8 & 255u), bw = (int)(box >> 16 & 255u), bh = (int)(box >> 24);
    int s = a->h * 256 / (int)XO_UI_TILE_HEIGHT;            /* The scale, in 256ths. */
    if (s <= 0 || !bw || !bh) return;
    int side = (int)XO_UI_TILE_SIZE * s;                    /* The object's square, in 256ths of a point. */
    int ox = a->w * 256 - 6 * s - side, oy = (a->h * 256 - side) / 2 - 4 * s;
    int x0 = (ox + bx * s) >> 8, x1 = (ox + (bx + bw) * s + 255) >> 8, y0 = (oy + by * s) >> 8, y1 = (oy + (by + bh) * s + 255) >> 8;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > a->w) x1 = a->w;
    if (y1 > a->h) y1 = a->h;
    for (int row = y0; row < y1; ++row) {
        int sy = (row * 256 + 128 - oy) * 256 / s - 128 - by * 256;      /* Under 2^25: no 64-bit division. */
        int iy = sy >> 8, fy = sy & 255;
        for (int col = x0; col < x1; ++col) {
            int sx = (col * 256 + 128 - ox) * 256 / s - 128 - bx * 256;
            int ix = sx >> 8, fx = sx & 255;
            u32 cover = 0, red = 0, green = 0, blue = 0;
            for (int k = 0; k < 4; ++k) {
                int qx = ix + (k & 1), qy = iy + (k >> 1);
                if (qx < 0 || qy < 0 || qx >= bw || qy >= bh) continue;
                u32 word = obj[qy * bw + qx], here = 255u - (word >> 24);
                u32 weight = (u32)((k & 1) ? fx : 256 - fx) * (u32)((k >> 1) ? fy : 256 - fy) >> 8;
                u32 part = here * weight;                   /* Up to 255 x 256. */
                cover += part;
                red += (word >> 16 & 255u) * (part >> 8);
                green += (word >> 8 & 255u) * (part >> 8);
                blue += (word & 255u) * (part >> 8);
            }
            if (cover < 256u) continue;
            u32 c8 = cover >> 8, rgb = (red / c8 > 255u ? 255u : red / c8) << 16 | (green / c8 > 255u ? 255u : green / c8) << 8
                                         | (blue / c8 > 255u ? 255u : blue / c8);
            blend(a->at + row * a->w + col, rgb, cover / 255u);
        }
    }
}

void xo_art_draw(u32 *points, u32 width, u32 height, u32 motif, u32 high, u32 low, u32 seed, u32 radius) {
    static void (*const motifs[XO_ART_MOTIFS])(struct art *) = {sun, road, robot, mountains, waves, city, orbits, crystal,
                                                                 record, sound, globe, sheet};
    struct art a;
    if (!points || !width || !height || width > XO_ART_WIDEST || height > XO_ART_WIDEST) return;
    a.at = points;
    a.w = (int)width;
    a.h = (int)height;
    a.high = high & 0xffffffu;
    a.low = low & 0xffffffu;
    a.seed = seed * 2654435761u + 7u;
    a.lean = (int)(turn(&a) % 129u);
    for (int row = 0; row < a.h; ++row)
        for (int col = 0; col < a.w; ++col) points[row * a.w + col] = ground(&a, col, row);
    u32 box = 0;                                        /* V1.86.0: XO_ART_MOTIFS + a pictogram: its real object. */
    const u32 *object = motif >= XO_ART_MOTIFS ? xo_ui_tile_object(motif - XO_ART_MOTIFS, &box) : 0;
    if (object) glow_behind(&a);
    else motifs[motif < XO_ART_MOTIFS ? motif : XO_ART_CRYSTAL](&a);
    /* The bottom darker, for the words written there. */
    for (int row = a.h * 30 / 100; row < a.h; ++row) {
        u32 part = 230u * (u32)(row - a.h * 30 / 100) / (u32)(a.h - a.h * 30 / 100);
        for (int col = 0; col < a.w; ++col) blend(points + row * a.w + col, DARK, part);
    }
    if (object) object_over(&a, object, box);
    /* The corners rounded: a word's top byte says how transparent the point is. */
    int r = (int)radius;
    if (2 * r > a.w) r = a.w / 2;
    if (2 * r > a.h) r = a.h / 2;
    for (int row = 0; row < r; ++row) {
        for (int col = 0; col < r; ++col) {
            u32 in = 0;
            for (int q = 0; q < 16; ++q) {
                int dx = (r - col) * 8 - 1 - 2 * (q & 3), dy = (r - row) * 8 - 1 - 2 * (q >> 2);     /* Eighths of a point. */
                if (dx * dx + dy * dy <= 64 * r * r) in++;
            }
            u32 clear = (255u - in * 255u / 16u) << 24;
            points[row * a.w + col] |= clear;
            points[row * a.w + (a.w - 1 - col)] |= clear;
            points[(a.h - 1 - row) * a.w + col] |= clear;
            points[(a.h - 1 - row) * a.w + (a.w - 1 - col)] |= clear;
        }
    }
}
