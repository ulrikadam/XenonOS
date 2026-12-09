/* libxo: the canvas, what is drawn on it, the letters, the pictures, and how it reaches the screen (xo.h). */
#define XO_APP_LIBRARY 1                       /* One of libxo's own files (xo_app.h). */
#include "xo.h"

extern const u8 xo_font[224][8];

static struct {
    u32 open, width, height, sharp;
    u32 *pixels;
    /* Smaller than the screen, from version 15: the chip enlarges it (film_show), from one of two copies in
     * its own layout (tiles of 32 x 32 points), each in its turn. */
    u32 chip, pitch, rows, turn;
    u32 *tiles[2];
    u32 shown_width, shown_height, left, top;
} canvas;

u32 xo_width(void) { return canvas.width; }
u32 xo_height(void) { return canvas.height; }
u32 *xo_pixels(void) { return canvas.pixels; }

/* Where the canvas is on the screen: a point of the screen as a point of the canvas (the mouse). */
void xo_canvas_map(int *x, int *y) {
    if (!canvas.open || !canvas.shown_width || !canvas.shown_height) return;
    /* No 64-bit division on the console (its compiler has no library for it): screens are small enough. */
    *x = (*x - (int)canvas.left) * (int)canvas.width / (int)canvas.shown_width;
    *y = (*y - (int)canvas.top) * (int)canvas.height / (int)canvas.shown_height;
}

u32 xo_canvas_open(u32 width, u32 height, u32 sharp) {
    u32 sw = xo->width, sh = xo->height;
    if (canvas.open) xo_canvas_close();
    if (!width || !height) {
        width = sw;
        height = sh;
    }
    canvas.pixels = (u32 *)xo_alloc(width * height * 4u);
    if (!canvas.pixels) return 0;
    canvas.width = width;
    canvas.height = height;
    canvas.sharp = sharp != 0;
    canvas.chip = 0;
    canvas.turn = 0;
    /* Its place on the screen: as large as it fits, the same shape. */
    if (width < sw || height < sh) {
        if (canvas.sharp) {
            u32 k = sw / width < sh / height ? sw / width : sh / height;
            if (!k) k = 1;
            canvas.shown_width = width * k;
            canvas.shown_height = height * k;
        } else if (sw * height <= sh * width) {
            canvas.shown_width = sw;
            canvas.shown_height = height * sw / width;
        } else {
            canvas.shown_height = sh;
            canvas.shown_width = width * sh / height;
        }
        if (xo->version >= 15u && width >= 16u && height >= 16u && width <= 1920u && height <= 1088u) {
            canvas.pitch = (width + 31u) & ~31u;
            canvas.rows = (height + 31u) & ~31u;
            canvas.tiles[0] = (u32 *)xo_alloc(canvas.pitch * canvas.rows * 4u);
            canvas.tiles[1] = canvas.tiles[0] ? (u32 *)xo_alloc(canvas.pitch * canvas.rows * 4u) : 0;
            canvas.chip = canvas.tiles[1] != 0;
            if (!canvas.chip) xo_free(canvas.tiles[0]);
        }
    } else {
        canvas.shown_width = width;
        canvas.shown_height = height;
    }
    if (canvas.shown_width > sw) canvas.shown_width = sw;
    if (canvas.shown_height > sh) canvas.shown_height = sh;
    canvas.left = (sw - canvas.shown_width) / 2u;
    canvas.top = (sh - canvas.shown_height) / 2u;
    canvas.open = 1;
    xo->gfx_start(XO_BLACK);
    return 1;
}

void xo_canvas_close(void) {
    if (!canvas.open) return;
    xo->gfx_end();
    xo_free(canvas.pixels);
    if (canvas.chip) {
        xo_free(canvas.tiles[0]);
        xo_free(canvas.tiles[1]);
    }
    memset(&canvas, 0, sizeof(canvas));
}

/* The chip's layout (xo_app.h, film_show): the word of point (x, y), blue, green, red, zero in memory. */
static void to_tiles(u32 *out) {
    for (u32 y = 0; y < canvas.height; ++y) {
        const u32 *row = canvas.pixels + y * canvas.width;
        u32 base = (y / 32u) * canvas.pitch * 32u, ylocal = (y & 1u) * 4u + ((y & 31u) / 2u) * 64u,
            flip = (y & 8u) * 4u;
        for (u32 x = 0; x < canvas.width; ++x) {
            u32 c = row[x];
            u32 at = base + (x / 32u) * 1024u + (((x & 3u) + ((x & 31u) / 4u) * 8u + ylocal) ^ flip);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
            out[at] = (c << 24) | ((c & 0xff00u) << 8) | ((c >> 8) & 0xff00u);
#else
            out[at] = c & 0x00ffffffu;
#endif
        }
    }
}

void xo_show(void) {
    if (!canvas.open) return;
    if (canvas.chip) {
        u32 *picture = canvas.tiles[canvas.turn];
        to_tiles(picture);
        if (xo->film_show(picture, canvas.width, canvas.height, canvas.pitch,
                          canvas.shown_width | (canvas.sharp ? XO_FILM_SHARP : 0u), canvas.shown_height)) {
            canvas.turn ^= 1u;                  /* The other copy next time: the chip still reads this one. */
            return;
        }
        if (canvas.sharp && xo->film_show(picture, canvas.width, canvas.height, canvas.pitch,
                                          canvas.shown_width, canvas.shown_height)) {
            canvas.sharp = 0;                   /* A kernel before V1.26.1: smoothed, then. */
            canvas.turn ^= 1u;
            return;
        }
        canvas.chip = 0;                        /* No chip here: the processor copies it, as below. */
        xo_free(canvas.tiles[0]);
        xo_free(canvas.tiles[1]);
        canvas.shown_width = canvas.width < xo->width ? canvas.width : xo->width;
        canvas.shown_height = canvas.height < xo->height ? canvas.height : xo->height;
        canvas.left = (xo->width - canvas.shown_width) / 2u;
        canvas.top = (xo->height - canvas.shown_height) / 2u;
    }
    if (canvas.width <= xo->width && canvas.height <= xo->height) {
        xo->gfx_blit(canvas.left, canvas.top, canvas.width, canvas.height, canvas.pixels);
    } else {                                    /* Larger than the screen: its top left part, row by row. */
        for (u32 y = 0; y < xo->height; ++y) xo->gfx_blit(0, y, xo->width, 1, canvas.pixels + y * canvas.width);
    }
    xo->gfx_present();
}

/* ---- What is drawn ---- */
void xo_clear(u32 color) {
    for (u32 i = 0; i < canvas.width * canvas.height; ++i) canvas.pixels[i] = color;
}

void xo_pixel(int x, int y, u32 color) {
    if (x >= 0 && y >= 0 && (u32)x < canvas.width && (u32)y < canvas.height) canvas.pixels[(u32)y * canvas.width + (u32)x] = color;
}

u32 xo_get_pixel(int x, int y) {
    if (x >= 0 && y >= 0 && (u32)x < canvas.width && (u32)y < canvas.height) return canvas.pixels[(u32)y * canvas.width + (u32)x];
    return 0;
}

void xo_fill_rect(int x, int y, int w, int h, u32 color) {
    int x0 = xo_max(x, 0), y0 = xo_max(y, 0), x1 = xo_min(x + w, (int)canvas.width), y1 = xo_min(y + h, (int)canvas.height);
    for (int j = y0; j < y1; ++j) {
        u32 *row = canvas.pixels + (u32)j * canvas.width;
        for (int i = x0; i < x1; ++i) row[i] = color;
    }
}

void xo_rect(int x, int y, int w, int h, u32 color) {
    if (w <= 0 || h <= 0) return;
    xo_fill_rect(x, y, w, 1, color);
    xo_fill_rect(x, y + h - 1, w, 1, color);
    xo_fill_rect(x, y + 1, 1, h - 2, color);
    xo_fill_rect(x + w - 1, y + 1, 1, h - 2, color);
}

void xo_line(int x0, int y0, int x1, int y1, u32 color) {
    int dx = xo_abs(x1 - x0), dy = -xo_abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (u32 guard = 0; guard < 100000u; ++guard) {          /* Bresenham. */
        xo_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void xo_circle(int cx, int cy, int radius, u32 color) {
    int x = radius, y = 0, err = 1 - radius;
    if (radius < 0) return;
    while (x >= y) {                            /* The midpoint circle, eight points at a time. */
        xo_pixel(cx + x, cy + y, color);
        xo_pixel(cx - x, cy + y, color);
        xo_pixel(cx + x, cy - y, color);
        xo_pixel(cx - x, cy - y, color);
        xo_pixel(cx + y, cy + x, color);
        xo_pixel(cx - y, cy + x, color);
        xo_pixel(cx + y, cy - x, color);
        xo_pixel(cx - y, cy - x, color);
        ++y;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            --x;
            err += 2 * (y - x) + 1;
        }
    }
}

void xo_fill_circle(int cx, int cy, int radius, u32 color) {
    if (radius < 0) return;
    for (int dy = -radius; dy <= radius; ++dy) {
        int half = (int)xo_isqrt((u32)(radius * radius - dy * dy));
        xo_fill_rect(cx - half, cy + dy, 2 * half + 1, 1, color);
    }
}

void xo_fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, u32 color) {
    int t;
    /* Sorted top to bottom, then each row filled between its two edges. */
    if (y1 < y0) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y2 < y0) { t = y0; y0 = y2; y2 = t; t = x0; x0 = x2; x2 = t; }
    if (y2 < y1) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y2 == y0) {
        int a = xo_min(x0, xo_min(x1, x2)), b = xo_max(x0, xo_max(x1, x2));
        xo_fill_rect(a, y0, b - a + 1, 1, color);
        return;
    }
    for (int y = xo_max(y0, 0); y <= y2 && y < (int)canvas.height; ++y) {
        int xa = x0 + (x2 - x0) * (y - y0) / (y2 - y0);
        int xb = y < y1 ? x0 + (x1 - x0) * (y - y0) / (y1 - y0)
                        : (y2 == y1 ? x1 : x1 + (x2 - x1) * (y - y1) / (y2 - y1));
        if (xa > xb) { t = xa; xa = xb; xb = t; }
        xo_fill_rect(xa, y, xb - xa + 1, 1, color);
    }
}

u32 xo_blend(u32 a, u32 b, u32 amount) {
    if (amount > 255u) amount = 255u;
    u32 keep = 255u - amount;
    u32 rb = ((a & 0xff00ffu) * keep + (b & 0xff00ffu) * amount) >> 8;
    u32 g = ((a & 0x00ff00u) * keep + (b & 0x00ff00u) * amount) >> 8;
    return (rb & 0xff00ffu) | (g & 0x00ff00u);
}

/* ---- The kernel's letters ---- */
u32 xo_text(int x, int y, u32 scale, u32 color, const char *text) {
    int left = x, widest = 0, s = (int)(scale ? scale : 1u);
    for (u32 i = 0; text && text[i]; ++i) {
        u32 c = (u8)text[i];
        if (c == '\n') {
            widest = xo_max(widest, x - left);
            x = left;
            y += (int)XO_CHAR_HEIGHT * s;
            continue;
        }
        if (c < 32u) c = '?';
        const u8 *rows = xo_font[c - 32u];
        for (u32 r = 0; r < 8u; ++r)            /* Rows 1 to 8 of the cell; its row 0 and column 5 stay empty. */
            for (u32 col = 0; col < 5u; ++col)
                if (rows[r] & (16u >> col)) xo_fill_rect(x + (int)col * s, y + (int)(r + 1u) * s, s, s, color);
        x += (int)XO_CHAR_WIDTH * s;
    }
    return (u32)xo_max(widest, x - left);
}

u32 xo_textf(int x, int y, u32 scale, u32 color, const char *format, ...) {
    char text[256];
    __builtin_va_list args;
    __builtin_va_start(args, format);
    xo_vformat(text, sizeof(text), format, args);
    __builtin_va_end(args);
    return xo_text(x, y, scale, color, text);
}

u32 xo_text_width(const char *text, u32 scale) {
    u32 widest = 0, n = 0;
    for (u32 i = 0; text && text[i]; ++i) {
        if (text[i] == '\n') {
            widest = n > widest ? n : widest;
            n = 0;
        } else {
            ++n;
        }
    }
    widest = n > widest ? n : widest;
    return widest * XO_CHAR_WIDTH * (scale ? scale : 1u);
}

/* ---- Pictures ---- */
static u32 little32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

u32 xo_image_load(struct xo_image *image, const char *name) {
    u8 head[26];
    memset(image, 0, sizeof(*image));
    if (xo->file_read(name, 0, head, sizeof(head)) != sizeof(head) || head[0] != 'B' || head[1] != 'M') return 0;
    int w = (int)little32(head + 18), h = (int)little32(head + 22);
    if (h < 0) h = -h;                          /* Top row first. */
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return 0;
    u32 count = (u32)w * (u32)h;
    image->pixels = (u32 *)xo_alloc(count * 4u);
    if (!image->pixels) return 0;
    if (!xo->image_load(name, image->pixels, count, &image->width, &image->height)) {
        xo_image_free(image);
        return 0;
    }
    return 1;
}

void xo_image_free(struct xo_image *image) {
    xo_free(image->pixels);
    memset(image, 0, sizeof(*image));
}

void xo_draw_image_part(const struct xo_image *image, int sx, int sy, int w, int h, int x, int y,
                        u32 transparent) {
    if (!image->pixels) return;
    for (int j = 0; j < h; ++j) {
        int iy = sy + j, cy = y + j;
        if (iy < 0 || iy >= (int)image->height || cy < 0 || cy >= (int)canvas.height) continue;
        const u32 *from = image->pixels + (u32)iy * image->width;
        u32 *to = canvas.pixels + (u32)cy * canvas.width;
        for (int i = 0; i < w; ++i) {
            int ix = sx + i, cx = x + i;
            if (ix < 0 || ix >= (int)image->width || cx < 0 || cx >= (int)canvas.width) continue;
            u32 c = from[ix];
            if (c != transparent) to[cx] = c;
        }
    }
}

void xo_draw_image(const struct xo_image *image, int x, int y) {
    xo_draw_image_part(image, 0, 0, (int)image->width, (int)image->height, x, y, XO_NONE);
}

void xo_draw_image_scaled(const struct xo_image *image, int x, int y, int w, int h) {
    if (!image->pixels || w <= 0 || h <= 0) return;
    for (int j = 0; j < h; ++j) {
        u32 iy = (u32)j * image->height / (u32)h;
        for (int i = 0; i < w; ++i) xo_pixel(x + i, y + j, image->pixels[iy * image->width + (u32)i * image->width / (u32)w]);
    }
}
