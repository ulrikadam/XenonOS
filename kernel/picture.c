#include "picture.h"
#include "gfx.h"

/* What PNG and JPEG pictures share: telling them by name and by content,
 * and putting a decoded picture on the screen. */
static u32 ends_with(const char *name, const char *ending) {
    u32 length = 0, tail = 0;
    while (name[length]) ++length;
    while (ending[tail]) ++tail;
    if (length <= tail) return 0;
    for (u32 i = 0; i < tail; ++i) {
        char c = name[length - tail + i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != ending[i]) return 0;
    }
    return 1;
}

u32 xo_picture_is(const char *name) {
    if (!name) return 0;
    return ends_with(name, ".PNG") || ends_with(name, ".JPG") || ends_with(name, ".JPEG") || ends_with(name, ".JPE");
}

u32 xo_picture_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u8 *work, u32 work_bytes,
                      u32 *width, u32 *height) {
    /* The content decides, not the name: a JPEG called .PNG is still shown. */
    if (xo_png_is(file, bytes)) return xo_png_decode(file, bytes, pixels, capacity, work, work_bytes, width, height);
    if (xo_jpeg_is(file, bytes)) return xo_jpeg_decode(file, bytes, pixels, capacity, width, height);
    return file ? XO_PICTURE_NOT_THIS : XO_PICTURE_BAD_ARGUMENT;
}

void xo_picture_fit(u32 width, u32 height, u32 screen_width, u32 screen_height, u32 *grow, u32 *shrink) {
    u32 g = 1, s = 1;
    if (width && height && screen_width && screen_height) {
        while (g < 4u && width * (g + 1u) <= screen_width && height * (g + 1u) <= screen_height) ++g;
        while (width / s > screen_width || height / s > screen_height) ++s;
    }
    *grow = g;
    *shrink = s;
}

u32 xo_picture_show(const u32 *pixels, u32 width, u32 height, u32 screen_width, u32 screen_height) {
    static u32 line[XO_PICTURE_SCREEN_MAX];
    if (!pixels || !width || !height || !screen_width || !screen_height || screen_width > XO_PICTURE_SCREEN_MAX
        || width > XO_PICTURE_MAX_SIDE || height > XO_PICTURE_MAX_SIDE) return XO_PICTURE_BAD_ARGUMENT;
    /* Whole factors only: enlarged (up to 4) when it fits, else reduced,
     * each point of the screen being the average of a square of the picture. */
    u32 grow, shrink;
    xo_picture_fit(width, height, screen_width, screen_height, &grow, &shrink);
    u32 columns = width / shrink, rows = height / shrink;
    if (!columns) columns = 1;
    if (!rows) rows = 1;
    u32 left = (screen_width - columns * grow) / 2u, top = (screen_height - rows * grow) / 2u;
    for (u32 r = 0; r < rows; ++r) {
        for (u32 c = 0; c < columns; ++c) {
            if (shrink == 1u) {
                line[c * grow] = pixels[r * width + c];
            } else {
                u32 red = 0, green = 0, blue = 0, count = 0;
                for (u32 y = r * shrink; y < (r + 1u) * shrink && y < height; ++y)
                    for (u32 x = c * shrink; x < (c + 1u) * shrink && x < width; ++x) {
                        u32 p = pixels[y * width + x];
                        red += (p >> 16) & 255u;
                        green += (p >> 8) & 255u;
                        blue += p & 255u;
                        count++;
                    }
                line[c] = ((red / count) << 16) | ((green / count) << 8) | (blue / count);
            }
            for (u32 k = 1; k < grow; ++k) line[c * grow + k] = line[c * grow];
        }
        for (u32 k = 0; k < grow; ++k) xo_gfx_blit(left, top + r * grow + k, columns * grow, 1, line);
    }
    return XO_PICTURE_OK;
}
