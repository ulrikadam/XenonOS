#include "film.h"
#include "paint.h"
#include "video.h"

/* See include/film.h. Pure: numbers and memory only. */

#define ONE 0x3f800000u                         /* 1.0 */
#define MINUS_ONE 0xbf800000u                   /* -1.0 */

void xo_film_fit(u32 width, u32 height, u32 screen_width, u32 screen_height, u32 *shown_width, u32 *shown_height) {
    *shown_width = *shown_height = 0;
    if (!width || !height || !screen_width || !screen_height || width > 4096u || height > 4096u
        || screen_width > 4096u || screen_height > 4096u)
        return;
    if (width * screen_height >= height * screen_width) {      /* As wide as the screen, or wider. */
        *shown_width = screen_width & ~1u;
        *shown_height = (height * screen_width / width) & ~1u;
    } else {
        *shown_height = screen_height & ~1u;
        *shown_width = (width * screen_height / height) & ~1u;
    }
}

/* As the interface's own square (chip_ui_corners in kernel/main.c): the same order of the corners, the
 * same numbers when the picture covers the whole screen. */
void xo_film_corners(u32 quad[48], u32 shown_width, u32 shown_height, u32 screen_width, u32 screen_height, u32 shift) {
    static const int xs[4] = {-1, -1, 1, 1}, ys[4] = {-1, 1, 1, -1};
    static const u32 us[4] = {0, 0, 1, 1}, vs[4] = {1, 0, 0, 1};
    for (u32 i = 0; i < 4u; ++i) {
        u32 *v = quad + i * 12u;
        v[0] = xo_paint_float(xs[i] * (int)shown_width - (shift ? 1 : 0), screen_width);
        v[1] = xo_paint_float(ys[i] * (int)shown_height + (shift ? 1 : 0), screen_height);
        v[2] = v[3] = v[4] = 0;
        v[5] = MINUS_ONE;
        v[6] = ONE;
        v[7] = v[8] = v[9] = 0;
        v[10] = us[i] ? ONE : 0;
        v[11] = vs[i] ? ONE : 0;
    }
}

void xo_film_place(u32 x, u32 y, u32 width, u32 height, u32 shown_width, u32 shown_height, u32 screen_width,
                   u32 screen_height, u32 *screen_x, u32 *screen_y) {
    *screen_x = *screen_y = 0;
    if (!width || !height || shown_width > screen_width || shown_height > screen_height) return;
    *screen_x = (screen_width - shown_width) / 2u + (2u * x + 1u) * shown_width / (2u * width);
    *screen_y = (screen_height - shown_height) / 2u + (2u * y + 1u) * shown_height / (2u * height);
}

u32 xo_film_block(u32 which, u32 width, u32 height, u32 *x, u32 *y) {
    static const u32 colours[3] = {0x2020e000u, 0x20e02000u, 0xe0202000u};     /* Red, green, blue. */
    which %= 3u;
    *x = which == 0u ? width / 8u : which == 1u ? width - width / 8u : width / 2u;
    *y = which == 2u ? height - height / 8u : height / 8u;
    return colours[which];
}

void xo_film_dot(u32 which, u32 width, u32 height, u32 *x, u32 *y) {
    which %= 3u;
    *x = which == 0u ? width / 4u + 5u : which == 1u ? width / 2u + 7u : width - width / 4u - 9u;
    *y = which == 1u ? height / 4u + 3u : height - height / 4u - 5u;
}

u32 xo_film_card_point(u32 x, u32 y, u32 width, u32 height) {
    if (x >= width || y >= height) return 0;
    if (!x || !y || x == width - 1u || y == height - 1u) return XO_FILM_WHITE;
    for (u32 k = 0; k < 3u; ++k) {
        u32 cx, cy, colour = xo_film_block(k, width, height, &cx, &cy);
        if (x + XO_FILM_BLOCK / 2u >= cx && x < cx + XO_FILM_BLOCK / 2u
            && y + XO_FILM_BLOCK / 2u >= cy && y < cy + XO_FILM_BLOCK / 2u)
            return colour;
        xo_film_dot(k, width, height, &cx, &cy);
        if (x == cx && y == cy) return XO_FILM_WHITE;
    }
    u32 red = width > 1u ? x * 255u / (width - 1u) : 0, green = height > 1u ? y * 255u / (height - 1u) : 0;
    return 0x60000000u | green << 16 | red << 8;
}

void xo_film_card(volatile u32 *picture, u32 width, u32 height, u32 pitch) {
    if (!picture || !width || !height || pitch < width || (pitch & 31u)) return;
    u32 rows = (height + 31u) & ~31u;
    for (u32 y = 0; y < rows; ++y)
        for (u32 x = 0; x < pitch; ++x) picture[xo_video_offset(x, y, pitch)] = xo_film_card_point(x, y, width, height);
}

void xo_film_bar(volatile u32 *picture, u32 width, u32 height, u32 pitch, u32 at, u32 on) {
    if (!picture || width < 4u * XO_FILM_BAR || height < 8u || pitch < width || (pitch & 31u)) return;
    if (at < 1u) at = 1u;                       /* Never over the white line all around. */
    if (at > width - 1u - XO_FILM_BAR) at = width - 1u - XO_FILM_BAR;
    for (u32 y = height * 3u / 8u; y < height * 5u / 8u; ++y)
        for (u32 x = at; x < at + XO_FILM_BAR; ++x)
            picture[xo_video_offset(x, y, pitch)] = on ? XO_FILM_WHITE : xo_film_card_point(x, y, width, height);
}
