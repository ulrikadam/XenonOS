/* NAVIGUE.XOA's pictures (V1.22.0, the user's "oui avec les images"): a
 * page's PNG or JPEG read by the kernel's own decoders (kernel/png.c,
 * kernel/jpeg.c, built with the program: sources.txt), then made to the
 * size the page gives it (or its own, in the page's points), never wider
 * than the page, each point the average of those it covers. Every byte
 * comes from the Internet: the size is read and bounded before anything
 * is taken. GIF, WebP, SVG, interlaced PNG and progressive JPEG are not
 * read: the page shows the picture's words instead. */
#include "navigue.h"
#include "picture.h"
#include <stdlib.h>
#include <string.h>

#define POINTS_MOST (2048u * 2048u)             /* A picture decoded: 16 MiB at most, and its work. */

static uint32_t grand(const u8 *o) { return (uint32_t)o[0] << 24 | (uint32_t)o[1] << 16 | (uint32_t)o[2] << 8 | o[3]; }

/* Its size, from its header: 1 when it is a PNG or a JPEG whose size is read. */
static int taille_de(const u8 *o, size_t n, uint32_t *w, uint32_t *h) {
    if (n >= 24 && !memcmp(o, "\x89PNG\r\n\x1a\n", 8) && !memcmp(o + 12, "IHDR", 4)) {
        *w = grand(o + 16);
        *h = grand(o + 20);
        return *w && *h;
    }
    if (n < 4 || o[0] != 0xffu || o[1] != 0xd8u) return 0;
    size_t at = 2;
    while (at + 4 <= n) {
        if (o[at] != 0xffu) return 0;
        u8 marque = o[at + 1];
        if (marque == 0xffu) { ++at; continue; }
        size_t longueur = (size_t)o[at + 2] << 8 | o[at + 3];
        if ((marque >= 0xc0u && marque <= 0xcfu && marque != 0xc4u && marque != 0xc8u && marque != 0xccu)) {
            if (at + 9 > n) return 0;
            *h = (uint32_t)o[at + 5] << 8 | o[at + 6];
            *w = (uint32_t)o[at + 7] << 8 | o[at + 8];
            return *w && *h;
        }
        if (longueur < 2) return 0;
        at += 2 + longueur;
    }
    return 0;
}

/* `src` (sw x sh) to `dst` (dw x dh): each point the average of the source's points it covers. */
static void reduit(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh) {
    for (int y = 0; y < dh; ++y) {
        int y0 = (int)((long long)y * sh / dh), y1 = (int)((long long)(y + 1) * sh / dh);
        if (y1 <= y0) y1 = y0 + 1;
        if (y1 > sh) y1 = sh;
        for (int x = 0; x < dw; ++x) {
            int x0 = (int)((long long)x * sw / dw), x1 = (int)((long long)(x + 1) * sw / dw);
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 > sw) x1 = sw;
            uint32_t r = 0, g = 0, b = 0, c = 0;
            /* At most 16 x 16 of the source a point: a big picture made small stays quick. */
            int py = (y1 - y0 + 15) / 16, px = (x1 - x0 + 15) / 16;
            for (int sy = y0; sy < y1; sy += py)
                for (int sx = x0; sx < x1; sx += px) {
                    uint32_t v = src[(size_t)sy * (size_t)sw + (size_t)sx];
                    r += v >> 16 & 0xffu;
                    g += v >> 8 & 0xffu;
                    b += v & 0xffu;
                    ++c;
                }
            dst[(size_t)y * (size_t)dw + (size_t)x] = c ? (r / c) << 16 | (g / c) << 8 | (b / c) : 0;
        }
    }
}

uint32_t *image_lit(const u8 *octets, size_t taille, int voulu_l, int voulu_h, int echelle, int place_l,
                    int *largeur, int *hauteur) {
    uint32_t w = 0, h = 0;
    if (!octets || taille > (16u << 20) || !taille_de(octets, taille, &w, &h) || w > XO_PICTURE_MAX_SIDE
        || h > XO_PICTURE_MAX_SIDE || (unsigned long long)w * h > POINTS_MOST)
        return 0;
    uint32_t *points = (uint32_t *)malloc((size_t)w * h * 4u);
    if (!points) return 0;
    u32 lu_w = 0, lu_h = 0, bon;
    if (xo_png_is(octets, (u32)taille)) {
        u32 travail = (u32)taille + 5u * w * h + 4096u;
        u8 *t = (u8 *)malloc(travail);
        bon = t && xo_png_decode(octets, (u32)taille, points, w * h, t, travail, &lu_w, &lu_h) == XO_PICTURE_OK;
        free(t);
    } else {
        bon = xo_jpeg_is(octets, (u32)taille)
              && xo_jpeg_decode(octets, (u32)taille, points, w * h, &lu_w, &lu_h) == XO_PICTURE_OK;
    }
    if (!bon || lu_w != w || lu_h != h) { free(points); return 0; }
    /* Its size on the page: the page's, or its own in the page's points; never wider than the page. */
    int dw = voulu_l > 0 ? voulu_l : (int)w * echelle / 2, dh = voulu_h > 0 ? voulu_h : (int)h * echelle / 2;
    if (voulu_l > 0 && voulu_h <= 0) dh = (int)((long long)h * dw / w);
    if (voulu_h > 0 && voulu_l <= 0) dw = (int)((long long)w * dh / h);
    if (dw > place_l) { dh = (int)((long long)dh * place_l / dw); dw = place_l; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    if (dw > 4096 || dh > 4096) { free(points); return 0; }
    if ((uint32_t)dw == w && (uint32_t)dh == h) {
        *largeur = dw;
        *hauteur = dh;
        return points;
    }
    uint32_t *fait = (uint32_t *)malloc((size_t)dw * (size_t)dh * 4u);
    if (fait) reduit(points, (int)w, (int)h, fait, dw, dh);
    free(points);
    if (!fait) return 0;
    *largeur = dw;
    *hauteur = dh;
    return fait;
}

static int valeur64(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

u8 *image_donnees(const char *adresse, size_t *taille) {
    const char *virgule = strchr(adresse, ',');
    if (!virgule || strncmp(adresse, "data:", 5)) return 0;
    const char *b = strstr(adresse, ";base64");
    if (!b || b > virgule) return 0;
    size_t n = strlen(virgule + 1);
    u8 *o = (u8 *)malloc(n / 4 * 3 + 4);
    if (!o) return 0;
    size_t k = 0;
    uint32_t tenu = 0;
    int bits = 0;
    for (const char *c = virgule + 1; *c && *c != '='; ++c) {
        int v = valeur64(*c);
        if (v < 0) { if (*c == ' ' || *c == '\n' || *c == '\r' || *c == '%') continue; free(o); return 0; }
        tenu = tenu << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) { bits -= 8; o[k++] = (u8)(tenu >> bits); }
    }
    *taille = k;
    return o;
}
