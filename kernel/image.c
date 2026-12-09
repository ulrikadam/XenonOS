#include "image.h"
#include "gfx.h"

/* BMP reader, written from the Windows bitmap file format description.
 * Only the plain layouts are accepted; anything else is reported as
 * unsupported rather than guessed at.
 */
static u32 le16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 le32(const u8 *p) { return le16(p) | (le16(p + 2) << 16); }

/* One row of converted pixels (also used enlarged), and the stored row it is made from. V1.31.0 (room for the
 * key's writer): the same 16 KiB for both, each pixel converted in the order that never overwrites a byte not yet
 * read (xo_image_row). */
static u32 line[XO_IMAGE_MAX_SIDE];
#define raw ((u8 *)line)

u32 xo_image_is_bmp(const char *name) {
    u32 length = 0;
    if (!name) return 0;
    while (name[length]) ++length;
    if (length <= 4u || name[length - 4u] != '.') return 0;
    const char *e = name + length - 3u;
    return (e[0] == 'B' || e[0] == 'b') && (e[1] == 'M' || e[1] == 'm') && (e[2] == 'P' || e[2] == 'p');
}

static u32 fetch(struct xo_image *image, u32 offset, u8 *out, u32 bytes) {
    u32 done = 0;
    if (xo_fat_read(image->fs, image->cluster, image->size, offset, out, bytes, &done)
        || done != bytes) return XO_IMAGE_READ_ERROR;
    return XO_IMAGE_OK;
}

u32 xo_image_open(struct xo_fat *fs, const struct xo_fat_entry *file, struct xo_image *image) {
    u8 head[70];                        /* File header, info header, colour masks. */
    if (!fs || !file || !image || file->directory) return XO_IMAGE_BAD_ARGUMENT;
    image->fs = fs;
    image->cluster = file->cluster;
    image->size = file->size;
    image->width = image->height = 0;
    if (file->size < 54u) return XO_IMAGE_NOT_BMP;
    u32 have = file->size < sizeof(head) ? file->size : (u32)sizeof(head);
    if (fetch(image, 0, head, have)) return XO_IMAGE_READ_ERROR;
    if (head[0] != 'B' || head[1] != 'M') return XO_IMAGE_NOT_BMP;
    u32 info = le32(head + 14), data = le32(head + 10);
    if (info < 40u || info > 124u) return XO_IMAGE_UNSUPPORTED;      /* Old or unknown header. */
    u32 width = le32(head + 18), height = le32(head + 22);
    u32 top_down = height >> 31;
    if (top_down) height = 0u - height;
    u32 bits = le16(head + 28), compression = le32(head + 30);
    if (le16(head + 26) != 1u) return XO_IMAGE_BAD_FILE;
    if (!width || !height || width > XO_IMAGE_MAX_SIDE || height > XO_IMAGE_MAX_SIDE)
        return (width >> 31 || !width || !height) ? XO_IMAGE_BAD_FILE : XO_IMAGE_TOO_LARGE;
    if (bits != 8u && bits != 24u && bits != 32u) return XO_IMAGE_UNSUPPORTED;
    if (compression == 3u && bits == 32u) {
        /* Explicit colour masks: only the usual blue-green-red order. */
        if (have < 66u || le32(head + 54) != 0x00ff0000u || le32(head + 58) != 0x0000ff00u
            || le32(head + 62) != 0x000000ffu) return XO_IMAGE_UNSUPPORTED;
    } else if (compression != 0u) {
        return XO_IMAGE_UNSUPPORTED;                                 /* RLE, JPEG, PNG... */
    }
    u32 colors = 0, after = 14u + info;
    if (bits == 8u) {
        colors = le32(head + 46);
        if (!colors || colors > 256u) colors = 256;
        if (after > file->size || colors * 4u > file->size - after) return XO_IMAGE_BAD_FILE;
        for (u32 i = 0; i < colors; i += 16u) {
            u8 entries[64];
            u32 chunk = colors - i < 16u ? colors - i : 16u;
            if (fetch(image, after + i * 4u, entries, chunk * 4u)) return XO_IMAGE_READ_ERROR;
            for (u32 k = 0; k < chunk; ++k)
                image->palette[i + k] = entries[k * 4u] | ((u32)entries[k * 4u + 1u] << 8)
                                        | ((u32)entries[k * 4u + 2u] << 16);
        }
        after += colors * 4u;
    }
    /* Rows are padded to four bytes; the pixel data must lie inside the file. */
    u32 stride = ((width * bits + 31u) / 32u) * 4u;
    if (data < after || data > file->size || stride * height > file->size - data)
        return XO_IMAGE_BAD_FILE;
    image->width = width;
    image->height = height;
    image->bits = bits;
    image->top_down = top_down;
    image->data_offset = data;
    image->stride = stride;
    image->colors = colors;
    return XO_IMAGE_OK;
}

u32 xo_image_row(struct xo_image *image, u32 row, u32 first, u32 count, u32 step, u32 *rgb) {
    if (!image || !rgb || !image->width || !step || row >= image->height) return XO_IMAGE_BAD_ARGUMENT;
    if (!count) return XO_IMAGE_OK;
    if (first >= image->width || (count - 1u) > (image->width - 1u - first) / step)
        return XO_IMAGE_BAD_ARGUMENT;
    u32 bytes = image->bits / 8u;
    u32 last = first + (count - 1u) * step;
    u32 stored = image->top_down ? row : image->height - 1u - row;
    /* Only the bytes between the first and last wanted pixels are read. */
    u32 error = fetch(image, image->data_offset + stored * image->stride + first * bytes,
                      raw, (last - first + 1u) * bytes);
    if (error) return error;
    /* Into the same memory (xo_image_show): pixel i is written over bytes 4i to 4i + 3 and read from i * step *
     * bytes on: when a stored pixel takes 4 bytes or more, from the first (each read lies at or after what was
     * written); with fewer, from the last (each read lies before what was written). */
    u32 backwards = (const u8 *)rgb == raw && step * bytes < 4u;
    for (u32 k = 0; k < count; ++k) {
        u32 i = backwards ? count - 1u - k : k;
        const u8 *p = raw + i * step * bytes;
        u32 pixel = bytes == 1u ? (p[0] < image->colors ? image->palette[p[0]] : 0)
                                : p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16);
        rgb[i] = pixel;
    }
    return XO_IMAGE_OK;
}

u32 xo_image_load(struct xo_image *image, u32 *rgb, u32 capacity) {
    if (!image || !rgb || !image->width) return XO_IMAGE_BAD_ARGUMENT;
    if (image->width * image->height > capacity) return XO_IMAGE_TOO_LARGE;
    /* Rows are fetched in the order they are stored: the file is read forward. */
    for (u32 i = 0; i < image->height; ++i) {
        u32 row = image->top_down ? i : image->height - 1u - i;
        u32 error = xo_image_row(image, row, 0, image->width, 1, rgb + row * image->width);
        if (error) return error;
    }
    return XO_IMAGE_OK;
}

u32 xo_image_show(struct xo_image *image, u32 screen_width, u32 screen_height, u32 (*progress)(void)) {
    if (!image || !image->width || !screen_width || !screen_height
        || screen_width > XO_IMAGE_MAX_SIDE) return XO_IMAGE_BAD_ARGUMENT;
    /* Whole factors only: enlarge (up to 4) when it fits, else reduce. */
    u32 grow = 1, shrink = 1;
    while (grow < 4u && image->width * (grow + 1u) <= screen_width
           && image->height * (grow + 1u) <= screen_height) ++grow;
    while ((image->width + shrink - 1u) / shrink > screen_width
           || (image->height + shrink - 1u) / shrink > screen_height) ++shrink;
    u32 columns = (image->width + shrink - 1u) / shrink;     /* Pixels taken per row. */
    u32 rows = (image->height + shrink - 1u) / shrink;
    u32 left = (screen_width - columns * grow) / 2u, top = (screen_height - rows * grow) / 2u;
    for (u32 i = 0; i < rows; ++i) {
        /* Stored order, so the file is read forward: bottom row first for
         * the usual bottom-up files. */
        u32 r = image->top_down ? i : rows - 1u - i;
        u32 error = xo_image_row(image, r * shrink, 0, columns, shrink, line);
        if (error) return error;
        if (grow > 1u)                                       /* Widen in place, from the end. */
            for (u32 x = columns; x-- > 0u;)
                for (u32 k = 0; k < grow; ++k) line[x * grow + k] = line[x];
        for (u32 k = 0; k < grow; ++k)
            xo_gfx_blit(left, top + r * grow + k, columns * grow, 1, line);
        if ((i & 7u) == 7u && progress && progress()) return XO_IMAGE_CANCELLED;
    }
    if (progress) progress();
    return XO_IMAGE_OK;
}
