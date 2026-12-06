#include "logo.h"
#include "console.h"

/* M122 (the user's decision, 5 December 2026, "Oui, écris M122"): the
 * start-up screen. The logo in the middle, a little above; under it a bar
 * that moves at each step of the start, and a word ("DEMARRAGE"; since
 * M123 the loader's "CHARGEMENT"). Drawing only,
 * through the screen's own addressing (xo_video_offset, xo_video_cell):
 * nothing else is touched. Words are blue, green, red, then zero. */
#define LILAC 0xffb0b900u           /* "54" and "XenonOS". */
#define TILE 0x3f181700u            /* The tile's inside, behind them: the logo's own colour. */
#define GREY 0xb0908000u            /* The word under the bar. */
#define TRACK 0x552f2a00u           /* The bar still to come. */
#define FILL 0xff7b8f00u            /* The bar done: the tile's edge. */
#define TEXT_SCALE 3u
#define LABEL_SCALE 2u

static void text(const struct xo_video_config *c, volatile u32 *fb, u32 x, u32 y, u32 scale, const char *s, u32 n,
                 u32 color, u32 background) {
    for (u32 i = 0; i < n; ++i) xo_video_cell(c, fb, x + i * XO_CELL_WIDTH * scale, y, scale, s[i], color, background);
}

static void rect(const struct xo_video_config *c, volatile u32 *fb, u32 x, u32 y, u32 w, u32 h, u32 color) {
    for (u32 py = y; py < y + h && py < c->height; ++py)
        for (u32 px = x; px < x + w && px < c->width; ++px) fb[xo_video_offset(px, py, c->pitch)] = color;
}

u32 xo_boot_screen(const struct xo_video_config *c, volatile u32 *fb, u32 done, u32 steps, u32 whole,
                   const char *label) {
    if (!c || !fb || c->width < 320u || c->height < 360u) return 1;
    u32 x = (c->width - XO_LOGO_SIZE) / 2u;
    u32 y = (c->height - XO_LOGO_SIZE) / 2u - c->height / 14u;
    u32 bar_x = (c->width - XO_BOOT_BAR_WIDTH) / 2u, bar_y = y + XO_LOGO_SIZE + 40u;
    if (!steps) steps = 1;
    if (done > steps) done = steps;
    if (whole) {
        xo_video_fill(c, fb, XO_BACKGROUND_NORMAL);
        /* The tile: runs of one colour, row after row. */
        u32 at = 0, total = XO_LOGO_SIZE * XO_LOGO_SIZE;
        for (u32 k = 0; k + 1u < xo_logo_run_bytes && at < total; k += 2u) {
            u32 n = xo_logo_runs[k] + 1u, index = xo_logo_runs[k + 1u];
            u32 color = index < xo_logo_colors ? xo_logo_palette[index] : XO_BACKGROUND_NORMAL;
            for (; n && at < total; --n, ++at)
                fb[xo_video_offset(x + at % XO_LOGO_SIZE, y + at / XO_LOGO_SIZE, c->pitch)] = color;
        }
        text(c, fb, x + 14u, y + 12u, TEXT_SCALE, "54", 2u, LILAC, TILE);
        text(c, fb, x + 45u, y + 177u, TEXT_SCALE, "XenonOS", 7u, LILAC, TILE);
        u32 n = 0;
        while (label && label[n] && n < XO_BOOT_LABEL_MOST) n++;
        text(c, fb, (c->width - n * XO_CELL_WIDTH * LABEL_SCALE) / 2u, bar_y + XO_BOOT_BAR_HEIGHT + 16u, LABEL_SCALE,
             label, n, GREY, XO_BACKGROUND_NORMAL);
    }
    u32 filled = XO_BOOT_BAR_WIDTH * done / steps;
    rect(c, fb, bar_x, bar_y, filled, XO_BOOT_BAR_HEIGHT, FILL);
    rect(c, fb, bar_x + filled, bar_y, XO_BOOT_BAR_WIDTH - filled, XO_BOOT_BAR_HEIGHT, TRACK);
    return 0;
}
