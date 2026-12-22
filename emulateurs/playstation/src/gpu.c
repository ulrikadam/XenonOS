/* PS1.XOA (GPL-2.0): the picture's chip (ps1.h), drawn by the processor.
 *
 * Its memory: 1024 by 512 points of 16 bits (red in the low five bits, then green, then blue; the top bit is the
 * "mask"). What is shown is a window of it; textures and their colour tables live in it too.
 *
 * Two ports. GP0 (0x1F801810) takes the drawing commands, a word at a time, the first one's top byte saying which:
 *   0x02 fills a rectangle; 0x20-0x3F triangles and four-sided shapes (bit 0 texture as it is, bit 1 half
 *   transparent, bit 2 textured, bit 3 four corners, bit 4 a colour a corner); 0x40-0x5F lines (bit 3: several
 *   points, ended by 0x5xxx5xxx); 0x60-0x7F rectangles (bits 3-4: any size, 1, 8 or 16); 0x80 copies within the
 *   memory; 0xA0 takes a picture from the processor; 0xC0 gives one back; 0xE1-0xE6 the settings (texture page,
 *   texture window, drawing area, drawing offset, mask).
 * GP1 (0x1F801814) takes the display's commands (reset, what part of the memory is shown, the picture's size).
 *
 * What a game can tell the drawing by, and is done here:
 * - a shape covers the points whose corner is inside it; those on its right and bottom edges are left out, so
 *   two shapes side by side never draw a point twice (the edges are walked exactly: 32 bits below the point);
 * - a shape wider than 1023 or taller than 511 is not drawn;
 * - a texture's point of value 0 is not drawn; its top bit says whether "half transparent" applies to it;
 * - a texture is lit by the colour: 128 leaves it as it is, 255 nearly doubles it;
 * - the four ways of mixing with what is behind: half of each, the sum, the difference, the sum of a quarter;
 * - the mask: points can be written with it set, and points that have it can be left alone;
 * - a 4 by 4 pattern (dither) softens the colours of shaded and lit shapes before they lose three bits.
 *
 * What is behind a point is read only when it must be (half transparency, the mask checked): the console's
 * processor waits a long time when it reads memory next to what it has just written, and a run of points read and
 * written one after the other did so at every point (measured on the console the 16 December 2026). */
#include "ps1.h"

struct vertex { s32 x, y, a[5]; };     /* a: red, green, blue, and the texture's u and v. */

#define FLAG_SHADED 1u
#define FLAG_TEXTURED 2u
#define FLAG_RAW 4u
#define FLAG_SEMI 8u
#define FLAG_DITHER 16u

static const s8 dither[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};

static inline s32 sign11(u32 v) { return (s32)(v << 21) >> 21; }
/* The line y is this state's to draw (struct ps1_gpu: band, bands). */
static inline u32 mine(const struct ps1_gpu *g, s32 y) { return !g->bands || (u32)y % g->bands == g->band; }

static inline u16 *point(struct ps1_gpu *g, u32 x, u32 y) { return g->vram + ((y & 511u) << 10) + (x & 1023u); }
static inline u32 colour15(u32 colour) { return ((colour >> 3) & 0x1fu) | ((colour >> 6) & 0x3e0u) | ((colour >> 9) & 0x7c00u); }

static void flush(struct ps1_gpu *g);

void ps1_gpu_reset(struct ps1 *p) {
    struct ps1_gpu *g = &p->gpu;
    if (g->defer) flush(g);
    g->status = 0x14802000u;
    g->read = g->fifo_used = g->fifo_need = g->poly = g->loading = g->storing = 0;
    g->draw_x1 = g->draw_y1 = g->draw_x2 = g->draw_y2 = g->offset_x = g->offset_y = 0;
    g->window_and_x = g->window_and_y = 0xffu;
    g->window_or_x = g->window_or_y = 0;
    g->e2 = g->e3 = g->e4 = g->e5 = g->flip_x = g->flip_y = g->mask_set = g->mask_check = 0;
    g->display_x = g->display_y = g->field = 0;
    g->range_h1 = 0x200u;
    g->range_h2 = 0xc00u;
    g->range_v1 = 0x10u;
    g->range_v2 = 0x100u;
    g->page_x = g->page_y = g->depth = g->clut = 0;
}

/* The colour of what is behind (b) and what comes (f), mixed the way the settings say. */
static inline u32 mix(u32 b, u32 f, u32 how) {
    u32 r, gr, bl;
    switch (how) {
    case 0: return (((b ^ f) & 0x7bdeu) >> 1) + (b & f & 0x7fffu);
    case 1:
        r = (b & 0x1fu) + (f & 0x1fu);
        gr = (b & 0x3e0u) + (f & 0x3e0u);
        bl = (b & 0x7c00u) + (f & 0x7c00u);
        return (r > 0x1fu ? 0x1fu : r) | (gr > 0x3e0u ? 0x3e0u : gr) | (bl > 0x7c00u ? 0x7c00u : bl);
    case 2:
        r = (b & 0x1fu) - (f & 0x1fu);
        gr = (b & 0x3e0u) - (f & 0x3e0u);
        bl = (b & 0x7c00u) - (f & 0x7c00u);
        return ((s32)r < 0 ? 0u : r) | ((s32)gr < 0 ? 0u : gr) | ((s32)bl < 0 ? 0u : bl);
    default:
        r = (b & 0x1fu) + ((f & 0x1fu) >> 2);
        gr = (b & 0x3e0u) + ((f >> 2) & 0xe0u);
        bl = (b & 0x7c00u) + ((f >> 2) & 0x1c00u);
        return (r > 0x1fu ? 0x1fu : r) | (gr > 0x3e0u ? 0x3e0u : gr) | (bl > 0x7c00u ? 0x7c00u : bl);
    }
}

/* A point of the texture at (u, v), through the texture window, the page and the colours' table. */
static inline u32 texel(const struct ps1_gpu *g, u32 u, u32 v) {
    const u16 *row;
    u32 word;
    u = (u & g->window_and_x) | g->window_or_x;
    v = (v & g->window_and_y) | g->window_or_y;
    row = g->vram + (((g->page_y + v) & 511u) << 10);
    if (g->depth == 0u) {
        word = row[(g->page_x + (u >> 2)) & 1023u];
        return g->vram[g->clut + ((word >> ((u & 3u) * 4u)) & 15u)];
    }
    if (g->depth == 1u) {
        word = row[(g->page_x + (u >> 1)) & 1023u];
        return g->vram[(g->clut + ((word >> ((u & 1u) * 8u)) & 255u)) & (PS1_VRAM_WORDS - 1u)];
    }
    return row[(g->page_x + u) & 1023u];
}

/* A texture's point lit by a colour (128: as it is). With the pattern, the sum is made on eight bits. */
static inline u32 lit(u32 t, u32 r, u32 gr, u32 b, s32 pattern, u32 patterned) {
    u32 tr = t & 31u, tg = (t >> 5) & 31u, tb = (t >> 10) & 31u;
    if (patterned) {
        s32 r8 = (s32)((tr * r) >> 4) + pattern, g8 = (s32)((tg * gr) >> 4) + pattern, b8 = (s32)((tb * b) >> 4) + pattern;
        r8 = r8 < 0 ? 0 : r8 > 255 ? 255 : r8;
        g8 = g8 < 0 ? 0 : g8 > 255 ? 255 : g8;
        b8 = b8 < 0 ? 0 : b8 > 255 ? 255 : b8;
        return (u32)(r8 >> 3) | ((u32)(g8 >> 3) << 5) | ((u32)(b8 >> 3) << 10);
    }
    tr = (tr * r) >> 7;
    tg = (tg * gr) >> 7;
    tb = (tb * b) >> 7;
    return (tr > 31u ? 31u : tr) | ((tg > 31u ? 31u : tg) << 5) | ((tb > 31u ? 31u : tb) << 10);
}

static inline u32 patterned8(s32 r, s32 gr, s32 b, s32 pattern) {
    r += pattern;
    gr += pattern;
    b += pattern;
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    gr = gr < 0 ? 0 : gr > 255 ? 255 : gr;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (u32)(r >> 3) | ((u32)(gr >> 3) << 5) | ((u32)(b >> 3) << 10);
}

/* The texture a shape names: its page (bits 0-3 across in 64s, bit 4 down in 256s, bits 7-8 the depth, bits 5-6
 * the way of mixing) goes to the status too; its colours' table (6 bits across in 16s, 9 bits down). */
static void texture(struct ps1_gpu *g, u32 page, u32 clut) {
    g->status = (g->status & ~0x1ffu) | (page & 0x1ffu);
    g->page_x = (page & 15u) * 64u;
    g->page_y = (page & 16u) * 16u;
    g->depth = (page >> 7) & 3u;
    if (g->depth == 3u) g->depth = 2u;
    g->clut = ((clut >> 6) & 0x1ffu) * 1024u + (clut & 0x3fu) * 16u;
}

/* a * 2^32 / b, rounded down, for 0 < b < 512 and a of at most 21 bits: an edge's step from a line to the next.
 * By 32-bit divisions only: the console's processor is used as a 32-bit one, where a 64-bit division is a long
 * routine. */
static s64 step_of(s32 a, s32 b) {
    s32 q = a / b, r = a % b;
    u32 high, low;
    if (r < 0) {
        q--;
        r += b;
    }
    high = ((u32)r << 16) / (u32)b;
    low = ((((u32)r << 16) % (u32)b) << 16) / (u32)b;
    return (s64)q * 4294967296LL + (s64)(((u64)high << 16) + low);
}

/* One run of points on line y, from xs to xe (not included). `a`: the five values at xs (red, green, blue, u, v;
 * 12 bits below the unit), `dx` their steps. */
static void span(struct ps1_gpu *g, s32 y, s32 xs, s32 xe, const u32 *a, const u32 *dx, u32 flags, u32 flat) {
    u16 *to = g->vram + ((u32)y << 10) + (u32)xs;
    u32 n = (u32)(xe - xs), set = g->mask_set, check = g->mask_check, how = (g->status >> 5) & 3u;
    const s8 *pattern = dither[y & 3];
    if (!(flags & (FLAG_TEXTURED | FLAG_SHADED))) {
        if (!(flags & FLAG_SEMI) && !check) {
            u16 word = (u16)(flat | set);
            for (u32 i = 0; i < n; ++i) to[i] = word;
        } else {
            for (u32 i = 0; i < n; ++i) {
                u32 back = to[i];
                if (back & check) continue;
                to[i] = (u16)(((flags & FLAG_SEMI) ? mix(back, flat, how) : flat) | set);
            }
        }
        return;
    }
    u32 r = a[0], gr = a[1], b = a[2], u = a[3], v = a[4];
    const u32 dr = dx[0], dg = dx[1], db = dx[2], du = dx[3], dv = dx[4];
    const s32 p0 = pattern[xs & 3], p1 = pattern[(xs + 1) & 3], p2 = pattern[(xs + 2) & 3], p3 = pattern[(xs + 3) & 3];
#define PATTERN(i) (((i) & 2u) ? (((i) & 1u) ? p3 : p2) : (((i) & 1u) ? p1 : p0))
    if (!(flags & FLAG_TEXTURED)) {
        if (!(flags & FLAG_SEMI) && !check) {           /* Written without a look behind. */
            if (flags & FLAG_DITHER) {
                for (u32 i = 0; i < n; ++i, r += dr, gr += dg, b += db)
                    to[i] = (u16)(patterned8((s32)((r >> 12) & 255u), (s32)((gr >> 12) & 255u), (s32)((b >> 12) & 255u), PATTERN(i)) | set);
            } else {
                for (u32 i = 0; i < n; ++i, r += dr, gr += dg, b += db)
                    to[i] = (u16)(((r >> 15) & 0x1fu) | ((gr >> 10) & 0x3e0u) | ((b >> 5) & 0x7c00u) | set);
            }
            return;
        }
        for (u32 i = 0; i < n; ++i, r += dr, gr += dg, b += db) {
            u32 back = to[i], colour;
            if (back & check) continue;
            if (flags & FLAG_DITHER) colour = patterned8((s32)((r >> 12) & 255u), (s32)((gr >> 12) & 255u), (s32)((b >> 12) & 255u), PATTERN(i));
            else colour = ((r >> 15) & 0x1fu) | ((gr >> 10) & 0x3e0u) | ((b >> 5) & 0x7c00u);
            to[i] = (u16)(((flags & FLAG_SEMI) ? mix(back, colour, how) : colour) | set);
        }
        return;
    }
    for (u32 i = 0; i < n; ++i, u += du, v += dv, r += dr, gr += dg, b += db) {
        u32 t, colour;
        if (check && (to[i] & check)) continue;
        t = texel(g, (u >> 12) & 255u, (v >> 12) & 255u);
        if (!t) continue;
        if (flags & FLAG_RAW) colour = t & 0x7fffu;
        else if (flags & FLAG_SHADED) colour = lit(t, (r >> 12) & 255u, (gr >> 12) & 255u, (b >> 12) & 255u, PATTERN(i), flags & FLAG_DITHER);
        else colour = lit(t, a[0] >> 12, a[1] >> 12, a[2] >> 12, PATTERN(i), flags & FLAG_DITHER);
        if ((flags & FLAG_SEMI) && (t & 0x8000u)) colour = mix(to[i], colour, how);
        to[i] = (u16)(colour | (t & 0x8000u) | set);
    }
#undef PATTERN
}

static void triangle(struct ps1_gpu *g, const struct vertex *v0, const struct vertex *v1, const struct vertex *v2, u32 flags) {
    const struct vertex *t;
    s32 least, most, y, first, last;
    s32 cross, gx[5] = {0, 0, 0, 0, 0}, gy[5] = {0, 0, 0, 0, 0};
    s64 step_long, step_01 = 0, step_12 = 0, x_long, x_short;
    u32 dx[5], a[5] = {0, 0, 0, 0, 0}, flat;
    if (v1->y < v0->y) { t = v0; v0 = v1; v1 = t; }
    if (v2->y < v1->y) {
        t = v1; v1 = v2; v2 = t;
        if (v1->y < v0->y) { t = v0; v0 = v1; v1 = t; }
    }
    least = v0->x < v1->x ? v0->x : v1->x;
    if (v2->x < least) least = v2->x;
    most = v0->x > v1->x ? v0->x : v1->x;
    if (v2->x > most) most = v2->x;
    if (most - least >= 1024 || v2->y - v0->y >= 512 || v0->y == v2->y) return;
    cross = (v1->x - v0->x) * (v2->y - v0->y) - (v2->x - v0->x) * (v1->y - v0->y);     /* 21 bits at most. */
    if (!cross) return;
    g->drawn++;
    if (flags & (FLAG_SHADED | FLAG_TEXTURED)) {        /* How each value changes a point across, and a line down. */
        const s32 *p0 = v0->a, *p1 = v1->a, *p2 = v2->a;
        for (u32 k = (flags & FLAG_SHADED) ? 0u : 3u; k < ((flags & FLAG_TEXTURED) ? 5u : 3u); ++k) {
            s32 d1 = p1[k] - p0[k], d2 = p2[k] - p0[k];     /* 8 bits by 10, twice: 20 bits, and 12 below the unit. */
            gx[k] = ((d1 * (v2->y - v0->y) - d2 * (v1->y - v0->y)) * 4096) / cross;
            gy[k] = ((d2 * (v1->x - v0->x) - d1 * (v2->x - v0->x)) * 4096) / cross;
        }
    }
    for (u32 k = 0; k < 5u; ++k) dx[k] = (u32)gx[k];
    flat = colour15((u32)v0->a[0] | ((u32)v0->a[1] << 8) | ((u32)v0->a[2] << 16));
    step_long = step_of(v2->x - v0->x, v2->y - v0->y);
    if (v1->y > v0->y) step_01 = step_of(v1->x - v0->x, v1->y - v0->y);
    if (v2->y > v1->y) step_12 = step_of(v2->x - v1->x, v2->y - v1->y);
    first = v0->y < g->draw_y1 ? g->draw_y1 : v0->y;
    last = v2->y - 1 > g->draw_y2 ? g->draw_y2 : v2->y - 1;
    while (first <= last && !mine(g, first)) ++first;   /* The first of this copy's lines. */
    for (y = first; y <= last; y += g->bands ? (s32)g->bands : 1) {
        s64 left, right;
        s32 xs, xe;
        x_long = (s64)v0->x * 4294967296LL + step_long * (y - v0->y);
        if (y < v1->y) x_short = (s64)v0->x * 4294967296LL + step_01 * (y - v0->y);
        else x_short = (s64)v1->x * 4294967296LL + step_12 * (y - v1->y);
        left = cross > 0 ? x_long : x_short;
        right = cross > 0 ? x_short : x_long;
        xs = (s32)((left + 0xffffffffLL) >> 32);
        xe = (s32)((right + 0xffffffffLL) >> 32);
        if (xs < g->draw_x1) xs = g->draw_x1;
        if (xe > g->draw_x2 + 1) xe = g->draw_x2 + 1;
        if (xs >= xe) continue;
        if (flags & (FLAG_SHADED | FLAG_TEXTURED)) {
            for (u32 k = 0; k < 5u; ++k)        /* Their low 32 bits are all that is read. */
                a[k] = (u32)v0->a[k] * 4096u + (u32)gx[k] * (u32)(xs - v0->x) + (u32)gy[k] * (u32)(y - v0->y) + 0x800u;
        }
        if ((flags & (FLAG_TEXTURED | FLAG_SHADED)) == FLAG_TEXTURED) {     /* Lit by one colour. */
            a[0] = (u32)v0->a[0] << 12;
            a[1] = (u32)v0->a[1] << 12;
            a[2] = (u32)v0->a[2] << 12;
        }
        span(g, y, xs, xe, a, dx, flags, flat);
    }
}

/* A point of a line or of a rectangle without texture. */
static inline void plot(struct ps1_gpu *g, s32 x, s32 y, u32 colour, u32 semi) {
    u16 *to;
    u32 back;
    if (x < g->draw_x1 || x > g->draw_x2 || y < g->draw_y1 || y > g->draw_y2 || !mine(g, y)) return;
    to = g->vram + ((u32)y << 10) + (u32)x;
    if (!semi && !g->mask_check) {
        *to = (u16)(colour | g->mask_set);
        return;
    }
    back = *to;
    if (back & g->mask_check) return;
    *to = (u16)((semi ? mix(back, colour, (g->status >> 5) & 3u) : colour) | g->mask_set);
}

static void line(struct ps1_gpu *g, u32 xy0, u32 c0, u32 xy1, u32 c1, u32 semi) {
    s32 x0 = sign11(xy0) + g->offset_x, y0 = sign11(xy0 >> 16) + g->offset_y;
    s32 x1 = sign11(xy1) + g->offset_x, y1 = sign11(xy1 >> 16) + g->offset_y;
    s32 dx = x1 - x0, dy = y1 - y0, wide = dx < 0 ? -dx : dx, tall = dy < 0 ? -dy : dy, steps = wide > tall ? wide : tall;
    s32 r = (s32)(c0 & 255u) << 12, gr = (s32)((c0 >> 8) & 255u) << 12, b = (s32)((c0 >> 16) & 255u) << 12;
    s32 dr = 0, dg = 0, db = 0;
    s32 x = x0 * 65536 + 0x8000, y = y0 * 65536 + 0x8000, sx = 0, sy = 0;
    u32 patterned = g->status & 0x200u;
    if (wide >= 1024 || tall >= 512) return;
    g->drawn++;
    if (steps) {
        sx = dx * 65536 / steps;
        sy = dy * 65536 / steps;
        dr = (((s32)(c1 & 255u) << 12) - r) / steps;
        dg = (((s32)((c1 >> 8) & 255u) << 12) - gr) / steps;
        db = (((s32)((c1 >> 16) & 255u) << 12) - b) / steps;
    }
    for (s32 i = 0; i <= steps; ++i) {
        s32 px = x >> 16, py = y >> 16;
        u32 colour = patterned ? patterned8(r >> 12, gr >> 12, b >> 12, dither[py & 3][px & 3])
                               : (u32)((r >> 15) & 0x1f) | (u32)((gr >> 10) & 0x3e0) | (u32)((b >> 5) & 0x7c00);
        plot(g, px, py, colour, semi);
        x += sx;
        y += sy;
        r += dr;
        gr += dg;
        b += db;
    }
}

static void polygon(struct ps1_gpu *g) {
    u32 op = g->fifo[0] >> 24, corners = (op & 8u) ? 4u : 3u, at = 1, colour = g->fifo[0], flags = 0, clut = 0, page = 0;
    struct vertex v[4];
    for (u32 k = 0; k < corners; ++k) {
        u32 xy;
        if ((op & 0x10u) && k) colour = g->fifo[at++];
        xy = g->fifo[at++];
        v[k].x = sign11(xy) + g->offset_x;
        v[k].y = sign11(xy >> 16) + g->offset_y;
        v[k].a[0] = (s32)(colour & 255u);
        v[k].a[1] = (s32)((colour >> 8) & 255u);
        v[k].a[2] = (s32)((colour >> 16) & 255u);
        v[k].a[3] = v[k].a[4] = 0;
        if (op & 4u) {
            u32 word = g->fifo[at++];
            v[k].a[3] = (s32)(word & 255u);
            v[k].a[4] = (s32)((word >> 8) & 255u);
            if (k == 0u) clut = word >> 16;
            if (k == 1u) page = word >> 16;
        }
    }
    if (op & 4u) {
        texture(g, page, clut);
        flags |= FLAG_TEXTURED;
        if (op & 1u) flags |= FLAG_RAW;
        else if (!(op & 0x10u) && (g->fifo[0] & 0xffffffu) == 0x808080u) flags |= FLAG_RAW;     /* Lit by "as it is". */
    }
    if (op & 0x10u) flags |= FLAG_SHADED;
    if (op & 2u) flags |= FLAG_SEMI;
    if ((g->status & 0x200u) && !(flags & FLAG_RAW) && (flags & (FLAG_SHADED | FLAG_TEXTURED))) flags |= FLAG_DITHER;
    if ((flags & FLAG_RAW) && (flags & FLAG_SHADED)) flags &= ~FLAG_SHADED;
    triangle(g, &v[0], &v[1], &v[2], flags);
    if (corners == 4u) triangle(g, &v[1], &v[2], &v[3], flags);
}

static void rectangle(struct ps1_gpu *g) {
    u32 op = g->fifo[0] >> 24, colour = g->fifo[0], at = 2, size = (op >> 3) & 3u, semi = op & 2u, how = (g->status >> 5) & 3u;
    s32 x = sign11(g->fifo[1]) + g->offset_x, y = sign11(g->fifo[1] >> 16) + g->offset_y, w, h;
    u32 u0 = 0, v0 = 0, flat = colour15(colour), raw = (op & 1u) || (colour & 0xffffffu) == 0x808080u;
    u32 r = colour & 255u, gr = (colour >> 8) & 255u, b = (colour >> 16) & 255u, check = g->mask_check, set = g->mask_set;
    if (op & 4u) {
        u32 word = g->fifo[at++];
        u0 = word & 255u;
        v0 = (word >> 8) & 255u;
        texture(g, g->status & 0x1ffu, word >> 16);
    }
    if (size == 0u) {
        w = (s32)(g->fifo[at] & 0x3ffu);
        h = (s32)((g->fifo[at] >> 16) & 0x1ffu);
    } else {
        w = h = size == 1u ? 1 : size == 2u ? 8 : 16;
    }
    g->drawn++;
    for (s32 j = 0; j < h; ++j) {
        s32 py = y + j;
        u32 v = g->flip_y ? v0 - (u32)j : v0 + (u32)j;
        if (py < g->draw_y1 || py > g->draw_y2 || !mine(g, py)) continue;
        for (s32 i = 0; i < w; ++i) {
            s32 px = x + i;
            u16 *to;
            u32 t, c;
            if (px < g->draw_x1 || px > g->draw_x2) continue;
            to = g->vram + ((u32)py << 10) + (u32)px;
            if (check && (*to & check)) continue;
            if (!(op & 4u)) {
                *to = (u16)((semi ? mix(*to, flat, how) : flat) | set);
                continue;
            }
            t = texel(g, (g->flip_x ? u0 - (u32)i : u0 + (u32)i) & 255u, v & 255u);
            if (!t) continue;
            c = raw ? t & 0x7fffu : lit(t, r, gr, b, 0, 0);
            if (semi && (t & 0x8000u)) c = mix(*to, c, how);
            *to = (u16)(c | (t & 0x8000u) | set);
        }
    }
}

static void fill(struct ps1_gpu *g) {
    u32 x = g->fifo[1] & 0x3f0u, y = (g->fifo[1] >> 16) & 0x1ffu;
    u32 w = ((g->fifo[2] & 0x3ffu) + 15u) & ~15u, h = (g->fifo[2] >> 16) & 0x1ffu;
    u16 colour = (u16)colour15(g->fifo[0]);
    for (u32 j = 0; j < h; ++j) {
        if (!mine(g, (s32)((y + j) & 511u))) continue;
        for (u32 i = 0; i < w; ++i) *point(g, x + i, y + j) = colour;
    }
    g->drawn++;
}

static void copy(struct ps1_gpu *g) {
    u32 sx = g->fifo[1] & 0x3ffu, sy = (g->fifo[1] >> 16) & 0x1ffu, dx = g->fifo[2] & 0x3ffu, dy = (g->fifo[2] >> 16) & 0x1ffu;
    u32 w = (((g->fifo[3] & 0xffffu) - 1u) & 0x3ffu) + 1u, h = ((((g->fifo[3] >> 16) & 0xffffu) - 1u) & 0x1ffu) + 1u;
    for (u32 j = 0; j < h; ++j) {
        for (u32 i = 0; i < w; ++i) {
            u16 *to = point(g, dx + i, dy + j);
            if (g->mask_check && (*to & g->mask_check)) continue;
            *to = (u16)(*point(g, sx + i, sy + j) | g->mask_set);
        }
    }
    g->drawn++;
}

static void image(struct ps1_gpu *g, u32 store) {
    g->image_x = g->fifo[1] & 0x3ffu;
    g->image_y = (g->fifo[1] >> 16) & 0x1ffu;
    g->image_w = (((g->fifo[2] & 0xffffu) - 1u) & 0x3ffu) + 1u;
    g->image_h = ((((g->fifo[2] >> 16) & 0xffffu) - 1u) & 0x1ffu) + 1u;
    g->image_col = g->image_row = 0;
    g->loading = !store;
    g->storing = store;
}

static void image_word(struct ps1_gpu *g, u32 word) {
    for (u32 k = 0; k < 2u && g->loading; ++k, word >>= 16) {
        u16 *to = point(g, g->image_x + g->image_col, g->image_y + g->image_row);
        if (mine(g, (s32)((g->image_y + g->image_row) & 511u)) && (!g->mask_check || !(*to & g->mask_check)))
            *to = (u16)((word & 0xffffu) | g->mask_set);
        if (++g->image_col == g->image_w) {
            g->image_col = 0;
            if (++g->image_row == g->image_h) g->loading = 0;
        }
    }
}

static u32 length(u32 op) {
    switch (op >> 5) {
    case 0: return op == 0x02u ? 3u : 1u;
    case 1: {
        u32 corners = (op & 8u) ? 4u : 3u;
        return 1u + corners + ((op & 4u) ? corners : 0u) + ((op & 0x10u) ? corners - 1u : 0u);
    }
    case 2: return (op & 0x10u) ? 4u : 3u;
    case 3: return 2u + ((op & 4u) ? 1u : 0u) + (((op >> 3) & 3u) == 0u ? 1u : 0u);
    case 4: return 4u;
    case 5: case 6: return 3u;
    default: return 1u;
    }
}

static void setting(struct ps1_gpu *g, u32 word) {
    switch (word >> 24) {
    case 0xe1:
        g->status = (g->status & ~0x87ffu) | (word & 0x7ffu) | ((word & 0x800u) << 4);
        g->flip_x = (word >> 12) & 1u;
        g->flip_y = (word >> 13) & 1u;
        break;
    case 0xe2: {
        u32 mx = (word & 31u) * 8u, my = ((word >> 5) & 31u) * 8u, ox = ((word >> 10) & 31u) * 8u, oy = ((word >> 15) & 31u) * 8u;
        g->e2 = word & 0xfffffu;
        g->window_and_x = ~mx & 0xffu;
        g->window_or_x = ox & mx;
        g->window_and_y = ~my & 0xffu;
        g->window_or_y = oy & my;
        break;
    }
    case 0xe3:
        g->e3 = word & 0xfffffu;
        g->draw_x1 = (s32)(word & 0x3ffu);
        g->draw_y1 = (s32)((word >> 10) & 0x1ffu);
        break;
    case 0xe4:
        g->e4 = word & 0xfffffu;
        g->draw_x2 = (s32)(word & 0x3ffu);
        g->draw_y2 = (s32)((word >> 10) & 0x1ffu);
        break;
    case 0xe5:
        g->e5 = word & 0x3fffffu;
        g->offset_x = sign11(word);
        g->offset_y = sign11(word >> 11);
        break;
    case 0xe6:
        g->status = (g->status & ~0x1800u) | ((word & 3u) << 11);
        g->mask_set = (word & 1u) ? 0x8000u : 0u;
        g->mask_check = (word & 2u) ? 0x8000u : 0u;
        break;
    default: break;
    }
}

static void gp0(struct ps1 *p, struct ps1_gpu *g, u32 word) {
    u32 op;
    if (g->loading) {
        image_word(g, word);
        return;
    }
    if (g->poly) {                                      /* More points of a line: a colour first when shaded. */
        if (!g->fifo_used && (word & 0xf000f000u) == 0x50005000u) {
            g->poly = 0;
            return;
        }
        g->fifo[g->fifo_used++] = word;
        if (g->fifo_used < g->poly) return;
        g->fifo_used = 0;
        if (g->poly == 2u) {
            line(g, g->poly_xy, g->poly_color, g->fifo[1], g->fifo[0], g->status & 0x80000000u);
            g->poly_color = g->fifo[0];
            g->poly_xy = g->fifo[1];
        } else {
            line(g, g->poly_xy, g->poly_color, g->fifo[0], g->poly_color, g->status & 0x80000000u);
            g->poly_xy = g->fifo[0];
        }
        return;
    }
    if (!g->fifo_used) g->fifo_need = length(word >> 24);
    g->fifo[g->fifo_used++] = word;
    if (g->fifo_used < g->fifo_need) return;
    g->fifo_used = 0;
    op = g->fifo[0] >> 24;
    switch (op >> 5) {
    case 0:
        if (op == 0x02u) fill(g);
        else if (op == 0x1fu && p) {
            g->status |= 0x01000000u;
            ps1_interrupt(p, PS1_IRQ_GPU);
        }
        break;
    case 1: polygon(g); break;
    case 2: {
        u32 semi = op & 2u;
        if (op & 0x10u) {
            line(g, g->fifo[1], g->fifo[0], g->fifo[3], g->fifo[2], semi);
            g->poly_color = g->fifo[2];
            g->poly_xy = g->fifo[3];
        } else {
            line(g, g->fifo[1], g->fifo[0], g->fifo[2], g->fifo[0], semi);
            g->poly_color = g->fifo[0];
            g->poly_xy = g->fifo[2];
        }
        if (op & 8u) {                                  /* Several points: the half transparency kept in a spare bit. */
            g->poly = (op & 0x10u) ? 2u : 1u;
            g->status = (g->status & 0x7fffffffu) | (semi ? 0x80000000u : 0u);
        }
        break;
    }
    case 3: rectangle(g); break;
    case 4: copy(g); break;
    case 5: image(g, 0); break;
    case 6: image(g, 1); break;
    default: setting(g, g->fifo[0]); break;
    }
}

/* ---- The picture drawn by several threads (struct ps1_gpu) ---- */

/* What the kept words may have drawn grows by this rectangle. */
static void dirty(struct ps1_gpu *g, s32 x1, s32 y1, s32 x2, s32 y2) {
    if (!g->dirty) {
        g->dirty_x1 = x1, g->dirty_y1 = y1, g->dirty_x2 = x2, g->dirty_y2 = y2;
        g->dirty = 1;
        return;
    }
    if (x1 < g->dirty_x1) g->dirty_x1 = x1;
    if (y1 < g->dirty_y1) g->dirty_y1 = y1;
    if (x2 > g->dirty_x2) g->dirty_x2 = x2;
    if (y2 > g->dirty_y2) g->dirty_y2 = y2;
}

static u32 crosses(const struct ps1_gpu *g, s32 x1, s32 y1, s32 x2, s32 y2) {
    return g->dirty && x1 <= g->dirty_x2 && x2 >= g->dirty_x1 && y1 <= g->dirty_y2 && y2 >= g->dirty_y1;
}

/* A texture's page and its colours' table read where kept words may draw: they must be drawn first. */
static u32 reads_dirty(const struct ps1_gpu *g, u32 page, u32 clut) {
    static const s32 wide[4] = {64, 128, 256, 256};
    u32 depth = (page >> 7) & 3u;
    s32 px = (s32)((page & 15u) * 64u), py = (s32)(((page >> 4) & 1u) * 256u);
    s32 cx = (s32)((clut & 63u) * 16u), cy = (s32)((clut >> 6) & 511u);
    if (crosses(g, px, py, px + wide[depth] - 1, py + 255)) return 1;
    return depth < 2u && crosses(g, cx, cy, cx + (depth ? 255 : 15), cy);
}

/* What is kept, drawn now; the host is asked even with nothing kept here: it may still hold words handed over
 * earlier and not yet drawn (PS1.XOA draws a picture while the next is computed), which must be drawn before the
 * picture's memory is read or written here. */
static void flush(struct ps1_gpu *g) {
    if (g->flush) g->flush(g->host);
    g->queued = 0;
    g->dirty = 0;
}

static void keep(struct ps1_gpu *g, const u32 *words, u32 count) {
    if (g->queued + count > g->queue_most) flush(g);
    for (u32 i = 0; i < count; ++i) g->queue[g->queued++] = words[i];
}

/* The machine's state, `defer` on: what draws is kept (and what it may draw), what reads or must see the picture
 * whole is done here once the kept words are drawn; the settings are kept and followed. */
static void deferred(struct ps1 *p, struct ps1_gpu *g, u32 word) {
    u32 op;
    if (g->loading) {                                   /* A picture from the processor: done here, every line. */
        image_word(g, word);
        return;
    }
    if (g->poly) {                                      /* More points of a line: kept, followed. */
        keep(g, &word, 1);
        if (!g->fifo_used && (word & 0xf000f000u) == 0x50005000u) {
            g->poly = 0;
            return;
        }
        g->fifo[g->fifo_used++] = word;
        if (g->fifo_used < g->poly) return;
        g->fifo_used = 0;
        g->drawn++;
        dirty(g, g->draw_x1, g->draw_y1, g->draw_x2, g->draw_y2);
        if (g->poly == 2u) {
            g->poly_color = g->fifo[0];
            g->poly_xy = g->fifo[1];
        } else {
            g->poly_xy = g->fifo[0];
        }
        return;
    }
    if (!g->fifo_used) g->fifo_need = length(word >> 24);
    g->fifo[g->fifo_used++] = word;
    if (g->fifo_used < g->fifo_need) return;
    g->fifo_used = 0;
    op = g->fifo[0] >> 24;
    switch (op >> 5) {
    case 0:
        if (op == 0x02u) {
            u32 x = g->fifo[1] & 0x3f0u, y = (g->fifo[1] >> 16) & 0x1ffu;
            u32 w = ((g->fifo[2] & 0x3ffu) + 15u) & ~15u, h = (g->fifo[2] >> 16) & 0x1ffu;
            keep(g, g->fifo, 3);
            g->drawn++;
            if (w && h) dirty(g, (s32)x, (s32)y, (s32)(x + w - 1u), (s32)(y + h - 1u));
            if (x + w > 1024u || y + h > 512u) dirty(g, 0, 0, 1023, 511);      /* Round the picture's edge. */
        } else if (op == 0x1fu) {
            g->status |= 0x01000000u;
            ps1_interrupt(p, PS1_IRQ_GPU);
        }
        break;
    case 1: {
        u32 count = length(op);
        if (op & 4u) {                                  /* Its texture: in the second word of the first and second corner. */
            u32 uv0 = 2u, uv1 = (op & 0x10u) ? 5u : 4u;
            if (reads_dirty(g, g->fifo[uv1] >> 16, g->fifo[uv0] >> 16)) flush(g);
        }
        keep(g, g->fifo, count);
        g->drawn++;
        dirty(g, g->draw_x1, g->draw_y1, g->draw_x2, g->draw_y2);
        break;
    }
    case 2:
        keep(g, g->fifo, length(op));
        g->drawn++;
        dirty(g, g->draw_x1, g->draw_y1, g->draw_x2, g->draw_y2);
        if (op & 0x10u) {
            g->poly_color = g->fifo[2];
            g->poly_xy = g->fifo[3];
        } else {
            g->poly_color = g->fifo[0];
            g->poly_xy = g->fifo[2];
        }
        if (op & 8u) {
            g->poly = (op & 0x10u) ? 2u : 1u;
            g->status = (g->status & 0x7fffffffu) | ((op & 2u) ? 0x80000000u : 0u);
        }
        break;
    case 3:
        if ((op & 4u) && reads_dirty(g, g->status & 0x1ffu, g->fifo[2] >> 16)) flush(g);
        keep(g, g->fifo, length(op));
        g->drawn++;
        dirty(g, g->draw_x1, g->draw_y1, g->draw_x2, g->draw_y2);
        break;
    case 4:                                             /* A copy inside the picture: everything drawn first. */
        flush(g);
        copy(g);
        break;
    case 5: flush(g); image(g, 0); break;
    case 6: flush(g); image(g, 1); break;
    default:
        setting(g, g->fifo[0]);
        keep(g, g->fifo, 1);
        break;
    }
}

void ps1_gpu_gp0(struct ps1 *p, u32 word) {
    if (p->gpu.defer) deferred(p, &p->gpu, word);
    else gp0(p, &p->gpu, word);
}

void ps1_gpu_flush(struct ps1 *p) { flush(&p->gpu); }

void ps1_gpu_replay(struct ps1_gpu *g, const u32 *words, u32 count) {
    for (u32 i = 0; i < count; ++i) gp0(0, g, words[i]);
}

void ps1_gpu_band(const struct ps1 *p, struct ps1_gpu *copy, u32 band, u32 bands) {
    *copy = p->gpu;
    copy->band = band;
    copy->bands = bands;
    copy->defer = 0;
    copy->queue = 0;
    copy->queued = copy->queue_most = copy->dirty = 0;
    copy->flush = 0;
    copy->host = 0;
    copy->fifo_used = copy->poly = copy->loading = copy->storing = 0;
}

void ps1_gpu_gp1(struct ps1 *p, u32 word) {
    struct ps1_gpu *g = &p->gpu;
    u32 command = (word >> 24) & 0x3fu, open_line = g->poly && !g->fifo_used;
    if (g->defer && command <= 1u) {                    /* A reset: what was kept drawn before; the copies told. */
        static const u32 settings[6] = {0xe1000000u, 0xe2000000u, 0xe3000000u, 0xe4000000u, 0xe5000000u, 0xe6000000u};
        static const u32 end_of_line = 0x55555555u;
        flush(g);
        if (command == 0u) keep(g, settings, 6);        /* The drawing's settings as a reset leaves them. */
        else if (open_line) keep(g, &end_of_line, 1);
    }
    switch (command) {
    case 0x00: ps1_gpu_reset(p); break;
    case 0x01: g->fifo_used = g->poly = g->loading = g->storing = 0; break;
    case 0x02: g->status &= ~0x01000000u; break;
    case 0x03: g->status = (g->status & ~0x00800000u) | ((word & 1u) << 23); break;
    case 0x04: g->status = (g->status & ~0x60000000u) | ((word & 3u) << 29); break;
    case 0x05:
        g->display_x = word & 0x3ffu;
        g->display_y = (word >> 10) & 0x1ffu;
        break;
    case 0x06:
        g->range_h1 = word & 0xfffu;
        g->range_h2 = (word >> 12) & 0xfffu;
        break;
    case 0x07:
        g->range_v1 = word & 0x3ffu;
        g->range_v2 = (word >> 10) & 0x3ffu;
        break;
    case 0x08:
        g->status = (g->status & ~0x007f4000u) | ((word & 0x3fu) << 17) | ((word & 0x40u) << 10) | ((word & 0x80u) << 7);
        ps1_soon(p);                                    /* The picture's clock may have changed. */
        break;
    default:
        if (((word >> 24) & 0x30u) == 0x10u) {          /* What a setting is. */
            switch (word & 7u) {
            case 2: g->read = g->e2; break;
            case 3: g->read = g->e3; break;
            case 4: g->read = g->e4; break;
            case 5: g->read = g->e5; break;
            case 7: g->read = 2; break;
            default: break;
            }
        }
        break;
    }
}

u32 ps1_gpu_read(struct ps1 *p) {
    struct ps1_gpu *g = &p->gpu;
    u32 word = 0;
    if (!g->storing) return g->read;
    for (u32 k = 0; k < 2u && g->storing; ++k) {
        word |= (u32)*point(g, g->image_x + g->image_col, g->image_y + g->image_row) << (16u * k);
        if (++g->image_col == g->image_w) {
            g->image_col = 0;
            if (++g->image_row == g->image_h) g->storing = 0;
        }
    }
    return word;
}

u32 ps1_gpu_status(struct ps1 *p) {
    struct ps1_gpu *g = &p->gpu;
    u32 s = (g->status & 0x7fffffffu) | 0x1c000000u, way = (g->status >> 29) & 3u;
    ps1_sync(p);
    if (way) s |= 0x02000000u;                          /* The transfer's request: ready. */
    if (g->status & 0x00400000u) {                      /* Interlaced: which lines; else odd and even scanlines. */
        if (g->field) s &= ~0x2000u;
        else s |= 0x2000u;
        if (!p->in_vblank && g->field) s |= 0x80000000u;
    } else {
        s |= 0x2000u;
        if (!p->in_vblank && (p->line & 1u)) s |= 0x80000000u;
    }
    return s;
}

void ps1_gpu_display(const struct ps1 *p, u32 *x, u32 *y, u32 *w, u32 *h, u32 *deep) {
    static const u32 widths[4] = {256u, 320u, 512u, 640u}, each[4] = {10u, 8u, 5u, 4u};
    const struct ps1_gpu *g = &p->gpu;
    u32 most = (g->status & 0x10000u) ? 368u : widths[(g->status >> 17) & 3u];
    u32 dot = (g->status & 0x10000u) ? 7u : each[(g->status >> 17) & 3u];
    u32 wide = g->range_h2 > g->range_h1 ? (((g->range_h2 - g->range_h1) / dot) + 2u) & ~3u : most;
    u32 tall = g->range_v2 > g->range_v1 ? g->range_v2 - g->range_v1 : 240u;
    if (!wide || wide > most) wide = most;
    if (tall > 288u) tall = 288u;
    if ((g->status & 0x00480000u) == 0x00480000u) tall *= 2u;      /* Interlaced, 480 lines. */
    *x = g->display_x;
    *y = g->display_y;
    *w = wide;
    *h = tall;
    *deep = (g->status >> 21) & 1u;
}
