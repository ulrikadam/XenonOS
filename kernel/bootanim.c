#include "bootanim.h"
#include "paint.h"
#include "shell.h"
#include "ui_assets.h"
#include "lang.h"                       /* V1.81.0: the farewell's words, in the chosen language. */

/* V1.77.0: see include/bootanim.h. Every image is made whole from nothing: on a part of the image's size around
 * its middle (the stage: whole tiles of 32 points, so that it goes to the screen tile by tile), in the memory the
 * caller lends (anim->scratch), then copied; without that memory, drawn straight on the screen. Lengths are in
 * 720ths of the image's height. */
#define INK 0xffffffu
#define STAGE_W 640
#define STAGE_H 320
#define BOX 520                             /* Xenon's lines: the box they stand in. */
#define TALL 150                            /* Their height when they stand. */
#define STRIP 13                            /* And once they are the mark over the name. */

static int scaled(const struct xo_video_config *c, int v) { return v * (int)c->height / 720; }

/* 0 to 256 along [from, from + length) ms: fast, then slow. */
static u32 eased(u32 t, u32 from, u32 length) {
    if (t <= from) return 0;
    if (t - from >= length) return 256u;
    u32 back = 256u - (t - from) * 256u / length;
    return 256u - back * back * back / 65536u;
}

/* The same, at one pace. */
static u32 along(u32 t, u32 from, u32 length) {
    return t <= from ? 0u : t - from >= length ? 256u : (t - from) * 256u / length;
}

/* The filament: a line of light that grows from the middle, flares, and goes out as xenon's lines rise from it. */
static void filament(struct xo_canvas *k, const struct xo_video_config *c, int cx, int cy, u32 t) {
    static const u32 glow[6][3] = {{30, 0x785affu, 12}, {22, 0x8266ffu, 16}, {15, 0x8c96ffu, 24}, {9, 0xa9b4ffu, 36},
                                   {5, 0xcfd8ffu, 56}, {3, 0xe8ecffu, 90}};
    if (t >= 1260u) return;
    int w = scaled(c, BOX) * (int)eased(t, 0, 620u) / 256, thick = scaled(c, 2) ? scaled(c, 2) : 1;
    u32 seen = t < 74u ? t * 255u / 74u : 255u - along(t, 826u, 434u) * 255u / 256u;
    u32 flare = t < 640u ? 0u : t < 826u ? along(t, 640u, 186u) : 256u - along(t, 826u, 434u);
    if (w < 2 || !seen) return;
    for (u32 i = 0; i < 6u; ++i) {
        int r = scaled(c, (int)glow[i][0]);
        u32 alpha = glow[i][2] + glow[i][2] * flare * 3u / 512u;        /* Up to two and a half times as bright. */
        xo_paint_round(k, cx - w / 2 - r, cy - r, w + 2 * r, 2 * r, r, glow[i][1], (alpha > 255u ? 255u : alpha) * seen / 255u);
    }
    xo_paint_fill(k, cx - w / 2, cy - thick / 2, w, thick, INK, seen);
}

/* Xenon's lines: each rises from the middle, the nearest first; then all of them shrink to the mark over the name,
 * where each goes on shimmering at its own pace. */
static void lines(struct xo_canvas *k, const struct xo_video_config *c, int cx, int cy, u32 t) {
    if (t < 700u) return;
    int box = scaled(c, BOX), thick = scaled(c, 3) ? scaled(c, 3) : 1;
    u32 down = eased(t, 1650u, 640u);
    int all = scaled(c, TALL) - (scaled(c, TALL) - scaled(c, STRIP)) * (int)down / 256;
    int middle = cy - scaled(c, 33) * (int)down / 256;
    for (u32 i = 0; i < XO_XENON_LINES; ++i) {
        u32 far = i < 9u ? 9u - i : i - 9u, up = eased(t, 700u + far * 34u, 560u);
        int tall = all * (int)up / 256, x = cx - box / 2 + box * (int)xo_xenon_lines[i][0] / 1000;
        u32 alpha = up > 255u ? 255u : up;
        if (tall < 1) continue;
        if (t >= 2290u) alpha = (u32)(200 + xo_sine[(t * (5u + i % 4u) / 12u + i * 97u) & 1023u] * 55 / 16384);
        xo_paint_fill(k, x - thick, middle - tall / 2, 3 * thick, tall, xo_xenon_lines[i][1], alpha * 70u / 255u);
        xo_paint_fill(k, x, middle - tall / 2, thick, tall, xo_xenon_lines[i][1], alpha);
    }
}

/* The name, in the large light letters, its last two heavier; the letters come together as it appears. */
static void name(struct xo_canvas *k, const struct xo_video_config *c, int cx, int cy, u32 t) {
    static const char word[] = "XenonOS";
    /* V1.85.0: the name's own letters, in the kernel (the large ones are in APP\INTERFACE.DAT, read later). */
    const struct xo_font *f = c->height >= 720u ? &xo_font_word_display : &xo_font_word_title;
    u32 e = eased(t, 1750u, 900u), alpha = e > 255u ? 255u : e;
    if (!alpha) return;
    int gap = scaled(c, 43) - (scaled(c, 43) - scaled(c, 11)) * (int)e / 256, width = -gap;
    for (u32 i = 0; word[i]; ++i) {
        char one[2] = {word[i], 0};
        width += (int)xo_text_width(f, one) + gap;
    }
    int x = cx - width / 2, y = cy - scaled(c, 8);
    for (u32 i = 0; word[i]; ++i) {
        char one[2] = {word[i], 0};
        int w = (int)xo_paint_text(k, f, x, y, one, INK, alpha);
        if (i >= 5u) {                                  /* "OS": drawn again beside itself. */
            xo_paint_text(k, f, x + 1, y, one, INK, alpha);
            xo_paint_text(k, f, x + 2, y, one, INK, alpha);
        }
        x += w + gap;
    }
}

/* What the start-up is doing, in small letters set apart, and how far it is: a fine line, a light running along
 * what is done. The line reaches where the steps are without a jump. */
static void steps(struct xo_canvas *k, const struct xo_video_config *c, int cx, int cy, struct xo_boot_anim *a, u32 t) {
    u32 seen = eased(t, 2250u, 700u);
    u32 most = a->steps ? a->steps : 1u, done = a->done < most ? a->done : most, target = XO_BOOT_ANIM_BAR * 256u * done / most;
    u32 elapsed = a->started ? t - a->last_ms : 1000u;
    if (a->shown > target || target - a->shown < 256u) a->shown = target;      /* Less than a point: there. */
    else {                                                              /* A sixth of the way every 33 ms. */
        u32 step = (target - a->shown) * (elapsed > 200u ? 200u : elapsed) / 200u;
        a->shown += step > 64u ? step : 64u;
    }
    if (!seen) return;
    const char *label = a->label;
    int gap = scaled(c, 5), width = -gap, y = cy + scaled(c, 92);
    for (u32 i = 0; label && label[i] && i < XO_BOOT_ANIM_LABEL; ++i) {
        char one[2] = {label[i], 0};
        width += (int)xo_text_width(&xo_font_small, one) + gap;
    }
    int x = cx - width / 2;
    for (u32 i = 0; label && label[i] && i < XO_BOOT_ANIM_LABEL; ++i) {
        char one[2] = {label[i], 0};
        x += (int)xo_paint_text(k, &xo_font_small, x, y, one, INK, seen * 150u / 256u) + gap;
    }
    int bar = scaled(c, (int)XO_BOOT_ANIM_BAR), thick = scaled(c, 3) ? scaled(c, 3) : 1, by = cy + scaled(c, 132);
    int filled = bar * (int)(a->shown / 256u) / (int)XO_BOOT_ANIM_BAR, bx = cx - bar / 2;
    xo_paint_fill(k, bx, by, bar, thick, INK, seen * 40u / 256u);
    xo_paint_fill(k, bx, by, filled, thick, INK, seen * 235u / 256u);
    if (filled >= 8) {                                  /* The light: its middle the brightest, over what is done only. */
        int run = scaled(c, 36), at = (int)(t % 1600u) * (filled + run) / 1600 - run;
        for (int p = 0; p < run; ++p) {
            int px = at + p, edge = p < run / 2 ? p : run - 1 - p;
            if (px < 0 || px >= filled) continue;
            xo_paint_fill(k, bx + px, by - thick, 1, 3 * thick, 0xcfd8ffu, seen * (u32)(edge * 2 * 150 / run) / 256u);
        }
    }
}

/* V1.81.0: the farewell's words under the name, `alpha` of them (0: none). */
static void farewell_words(struct xo_canvas *k, const struct xo_video_config *c, int cx, int cy, u32 alpha) {
    const char *bye = xo_lang("\xc0 bient\xf4t");
    if (!alpha) return;
    int gap = scaled(c, 5), width = -gap, y = cy + scaled(c, 92);
    for (u32 i = 0; bye[i] && i < XO_BOOT_ANIM_LABEL; ++i) {
        char one[2] = {bye[i], 0};
        width += (int)xo_text_width(&xo_font_small, one) + gap;
    }
    int x = cx - width / 2;
    for (u32 i = 0; bye[i] && i < XO_BOOT_ANIM_LABEL; ++i) {
        char one[2] = {bye[i], 0};
        x += (int)xo_paint_text(k, &xo_font_small, x, y, one, INK, alpha) + gap;
    }
}

static u32 frame(const struct xo_video_config *c, volatile u32 *fb, struct xo_boot_anim *a, u32 time_ms, u32 whole, u32 bye);

u32 xo_boot_anim_frame(const struct xo_video_config *c, volatile u32 *fb, struct xo_boot_anim *a, u32 time_ms, u32 whole) {
    return frame(c, fb, a, time_ms, whole, 0);
}

/* The start-up's own times, backwards from just before its words and its line (2 240 ms), at one and a half times
 * their pace; the words of the farewell going in its first 700 ms. */
#define FAREWELL_FROM 2240u
u32 xo_boot_anim_farewell(const struct xo_video_config *c, volatile u32 *fb, struct xo_boot_anim *a, u32 ms) {
    u32 over = ms >= XO_BOOT_FAREWELL_MS;
    u32 t = over ? 0u : FAREWELL_FROM - FAREWELL_FROM * ms / XO_BOOT_FAREWELL_MS;
    u32 bye = ms >= 700u ? 0u : 180u - 180u * ms / 700u;
    if (!a) return 2;
    a->label = 0;
    a->steps = 0;
    if (frame(c, fb, a, t, !a->started, bye)) return 2;
    return over;
}

static u32 frame(const struct xo_video_config *c, volatile u32 *fb, struct xo_boot_anim *a, u32 time_ms, u32 whole, u32 bye) {
    if (!c || !fb || !a || c->width < 640u || c->height < 400u) return 1;
    /* The stage: around the image's middle, whole tiles of it. */
    u32 w = ((u32)scaled(c, STAGE_W) + 31u) & ~31u, h = ((u32)scaled(c, STAGE_H) + 31u) & ~31u;
    if (w > (c->width & ~31u)) w = c->width & ~31u;
    if (h > (c->height & ~31u)) h = c->height & ~31u;
    u32 x0 = ((c->width - w) / 2u) & ~31u, y0 = ((c->height - h) / 2u) & ~31u;
    struct xo_video_config part = *c;
    struct xo_canvas k;
    u32 apart = a->scratch && a->scratch_words >= w * h;
    int cx = (int)(c->width / 2u), cy = (int)(c->height / 2u);
    if (!a->started || whole) xo_video_fill(c, fb, 0);  /* The dark, everywhere. */
    if (apart) {
        part.width = part.pitch = w;
        part.height = h;
        part.bytes = w * h * 4u;
        if (xo_canvas_begin(&k, &part, (volatile u32 *)a->scratch)) return 1;
        xo_canvas_clear_rows(&k, 0, h);
        cx -= (int)x0;
        cy -= (int)y0;
    } else {
        if (xo_canvas_begin(&k, c, fb)) return 1;
        xo_canvas_clip(&k, (int)x0, (int)y0, (int)w, (int)h);
        xo_paint_fill(&k, (int)x0, (int)y0, (int)w, (int)h, 0x000000u, 255u);
    }
    filament(&k, c, cx, cy, time_ms);
    lines(&k, c, cx, cy, time_ms);
    name(&k, c, cx, cy, time_ms);
    steps(&k, c, cx, cy, a, time_ms);
    farewell_words(&k, c, cx, cy, bye);
    if (apart) {                                        /* To the screen, tile by tile: the same layout on both sides. */
        u32 across = w / 32u, down = h / 32u, screen = c->pitch / 32u;
        for (u32 ty = 0; ty < down; ++ty) {
            for (u32 tx = 0; tx < across; ++tx) {
                const u32 *from = a->scratch + (ty * across + tx) * 1024u;
                volatile u32 *to = fb + ((y0 / 32u + ty) * screen + x0 / 32u + tx) * 1024u;
                for (u32 i = 0; i < 1024u; ++i) to[i] = from[i];
            }
        }
    }
    a->last_ms = time_ms;
    a->started = 1;
    return 0;
}
