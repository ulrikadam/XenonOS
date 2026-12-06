/* LECTEUR.XOA's drawing (V1.16.0): see dessin.h. Everything is clipped to
 * the image; nothing here asks the kernel anything but through the two
 * pointers main.c gives it (dessin_blit, dessin_present). */
#include "dessin.h"
#include <math.h>
#include <string.h>

struct toile toile;
void (*dessin_blit)(u32 x, u32 y, u32 w, u32 h, const u32 *rgb);
void (*dessin_present)(void);

int px(int design) { return toile.grand ? design * 3 / 2 : design; }
const struct police *police(u32 which) { return &polices[which + (toile.grand ? POLICES : 0u)]; }
const struct pictos *picto_set(u32 which) { return &pictos[which + (toile.grand ? PICTOS : 0u)]; }

static u32 channel(u32 a, u32 b, u32 t, u32 shift) {
    u32 x = (a >> shift) & 255u, y = (b >> shift) & 255u;
    return ((x * (256u - t) + y * t) >> 8) << shift;
}

u32 dessin_melange(u32 a, u32 b, u32 t256) {
    if (t256 > 256u) t256 = 256u;
    return channel(a, b, t256, 16) | channel(a, b, t256, 8) | channel(a, b, t256, 0);
}

static u32 blend(u32 under, u32 rgb, u32 alpha) {           /* alpha: 0 to 255. */
    if (alpha >= 255u) return rgb;
    if (!alpha) return under;
    return dessin_melange(under, rgb, alpha + (alpha >> 7));
}

/* The part of a rectangle inside the image: 0 when nothing is. */
static u32 clip(int *x, int *y, int *w, int *h) {
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*w <= 0 || *h <= 0 || *x >= (int)toile.width || *y >= (int)toile.height) return 0;
    if (*x + *w > (int)toile.width) *w = (int)toile.width - *x;
    if (*y + *h > (int)toile.height) *h = (int)toile.height - *y;
    return 1;
}

static void put(int x, int y, u32 rgb, u32 alpha) {
    if (x < 0 || y < 0 || x >= (int)toile.width || y >= (int)toile.height || !alpha) return;
    u32 *p = toile.points + (u32)y * toile.width + (u32)x;
    *p = blend(*p, rgb, alpha);
}

/* ---- the texts on the image, for the PC's tests only ---- */
#ifndef __powerpc__
#define SEEN 160u
static struct { int x, y, w, h; char text[100]; } seen[SEEN];

static void seen_text(int x, int y, int w, int h, const char *text) {
    u32 free_place = SEEN;
    for (u32 i = 0; i < SEEN; ++i) {
        if (seen[i].text[0] && seen[i].x == x && seen[i].y == y) free_place = i;
        else if (!seen[i].text[0] && free_place == SEEN) free_place = i;
    }
    if (free_place == SEEN) return;
    seen[free_place].x = x;
    seen[free_place].y = y;
    seen[free_place].w = w;
    seen[free_place].h = h;
    u32 n = 0;
    for (; text[n] && n + 1u < sizeof(seen[0].text); ++n) seen[free_place].text[n] = text[n];
    seen[free_place].text[n] = 0;
}

static void seen_erased(int x, int y, int w, int h) {
    for (u32 i = 0; i < SEEN; ++i)
        if (seen[i].text[0] && seen[i].x >= x && seen[i].y >= y && seen[i].x < x + w && seen[i].y < y + h)
            seen[i].text[0] = 0;
}

static u32 put_number(char *out, u32 n, int value) {
    char digits[12];
    u32 count = 0, negative = value < 0;
    u32 v = negative ? (u32)(-value) : (u32)value;
    do { digits[count++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    if (negative) out[n++] = '-';
    while (count) out[n++] = digits[--count];
    return n;
}

u32 lecteur_test_textes(char *out, u32 bytes) {
    u32 n = 0;
    for (u32 i = 0; i < SEEN; ++i) {
        if (!seen[i].text[0]) continue;
        if (n + 140u > bytes) break;
        n = put_number(out, n, seen[i].x);
        out[n++] = ' ';
        n = put_number(out, n, seen[i].y);
        out[n++] = ' ';
        for (const char *t = seen[i].text; *t;) out[n++] = *t++;
        out[n++] = '\n';
    }
    if (n < bytes) out[n] = 0;
    return n;
}
#endif

/* ---- the background ---- */
void dessin_fond(u32 haut, u32 bas, u32 lueur, int gx, int gy, int rayon) {
    u32 w = toile.width, h = toile.height;
    double r2 = (double)rayon * rayon;
    for (u32 y = 0; y < h; ++y) {
        u32 row = dessin_melange(haut, bas, y * 256u / (h ? h : 1u));
        u32 *line = toile.fond + y * w;
        double dy2 = ((double)y - gy) * ((double)y - gy);
        for (u32 x = 0; x < w; ++x) {
            double d2 = ((double)x - gx) * ((double)x - gx) + dy2;
            if (d2 >= r2) {
                line[x] = row;
                continue;
            }
            double t = 1.0 - d2 / r2;                   /* Soft: the square of what is left. */
            line[x] = dessin_melange(row, lueur, (u32)(t * t * 70.0));
        }
    }
    memcpy(toile.points, toile.fond, w * h * 4u);
#ifndef __powerpc__
    memset(seen, 0, sizeof(seen));
#endif
}

void dessin_efface(int x, int y, int w, int h) {
#ifndef __powerpc__
    seen_erased(x, y, w, h);
#endif
    if (!clip(&x, &y, &w, &h)) return;
    for (int row = 0; row < h; ++row) {
        u32 at = (u32)(y + row) * toile.width + (u32)x;
        memcpy(toile.points + at, toile.fond + at, (u32)w * 4u);
    }
}

void dessin_rect(int x, int y, int w, int h, u32 rgb, u32 alpha) {
    if (!clip(&x, &y, &w, &h)) return;
    for (int row = 0; row < h; ++row) {
        u32 *p = toile.points + (u32)(y + row) * toile.width + (u32)x;
        for (int col = 0; col < w; ++col) p[col] = blend(p[col], rgb, alpha);
    }
}

/* How much of the point (px, py) a circle of radius r around (cx, cy) covers, 0 to 255. */
static u32 inside(double px_, double py_, double cx, double cy, double r) {
    double d = sqrt((px_ - cx) * (px_ - cx) + (py_ - cy) * (py_ - cy));
    double c = r + 0.5 - d;
    return c >= 1.0 ? 255u : c <= 0.0 ? 0u : (u32)(c * 255.0);
}

void dessin_arrondi(int x, int y, int w, int h, int r, u32 rgb, u32 alpha) {
    if (w <= 0 || h <= 0) return;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int row = 0; row < h; ++row) {
        int py = y + row;
        if (py < 0 || py >= (int)toile.height) continue;
        for (int col = 0; col < w; ++col) {
            int ppx = x + col;
            if (ppx < 0 || ppx >= (int)toile.width) continue;
            u32 a = alpha;
            int cx = col < r ? r : col >= w - r ? w - r : -1, cy = row < r ? r : row >= h - r ? h - r : -1;
            if (cx >= 0 && cy >= 0) a = alpha * inside(col + 0.5, row + 0.5, cx, cy, r) / 255u;
            put(ppx, py, rgb, a);
        }
    }
}

void dessin_disque(int cx, int cy, int r, u32 rgb, u32 alpha) {
    for (int y = cy - r - 1; y <= cy + r + 1; ++y)
        for (int x = cx - r - 1; x <= cx + r + 1; ++x)
            put(x, y, rgb, alpha * inside(x + 0.5, y + 0.5, cx, cy, r) / 255u);
}

/* ---- letters ---- */
static u32 glyph(u32 code) {
    if (code >= 32u && code <= 126u) return code - 32u;
    if (code >= 160u && code <= 255u) return code - 160u + 95u;
    return '?' - 32u;
}

u32 dessin_largeur(const struct police *p, const char *texte) {
    u32 w = 0;
    for (; *texte; ++texte) w += p->avance[glyph((u8)*texte)];
    return w;
}

u32 dessin_texte(const struct police *p, int x, int y, const char *texte, u32 rgb, u32 alpha) {
    int pen = x;
#ifndef __powerpc__
    seen_text(x, y, (int)dessin_largeur(p, texte), (int)p->height, texte);
#endif
    for (; *texte; ++texte) {
        u32 g = glyph((u8)*texte), wide = p->largeur[g], row_bytes = (wide + 1u) / 2u;
        const u8 *ink = p->lettres + p->place[g];
        int left = pen + p->gauche[g];
        for (u32 row = 0; wide && row < p->height; ++row) {
            int py = y + (int)row;
            if (py < 0 || py >= (int)toile.height) continue;
            for (u32 col = 0; col < wide; ++col) {
                u32 level = (ink[row * row_bytes + col / 2u] >> ((col & 1u) ? 0 : 4)) & 15u;
                if (level) put(left + (int)col, py, rgb, alpha * level * 17u / 255u);
            }
        }
        pen += p->avance[g];
    }
    return (u32)(pen - x);
}

u32 dessin_texte_coupe(const struct police *p, int x, int y, const char *texte, u32 largeur, u32 rgb, u32 alpha) {
    char cut[256];
    u32 n = 0, dots = dessin_largeur(p, "..."), w = 0;
    if (dessin_largeur(p, texte) <= largeur) return dessin_texte(p, x, y, texte, rgb, alpha);
    while (texte[n] && n + 4u < sizeof(cut)) {
        u32 next = w + p->avance[glyph((u8)texte[n])];
        if (next + dots > largeur) break;
        cut[n] = texte[n];
        w = next;
        ++n;
    }
    while (n && cut[n - 1u] == ' ') --n;
    cut[n] = cut[n + 1u] = cut[n + 2u] = '.';
    cut[n + 3u] = 0;
    return dessin_texte(p, x, y, cut, rgb, alpha);
}

void dessin_picto(const struct pictos *set, u32 picto, int x, int y, u32 rgb, u32 alpha) {
    if (set->place[picto] == 0xffffffffu) return;
    const u8 *ink = set->dessins + set->place[picto];
    u32 row_bytes = (set->size + 1u) / 2u;
    for (u32 row = 0; row < set->size; ++row)
        for (u32 col = 0; col < set->size; ++col) {
            u32 level = (ink[row * row_bytes + col / 2u] >> ((col & 1u) ? 0 : 4)) & 15u;
            if (level) put(x + (int)col, y + (int)row, rgb, alpha * level * 17u / 255u);
        }
}

/* ---- pictures ---- */
static u32 average(const u32 *image, u32 sw, u32 x0, u32 x1, u32 y0, u32 y1) {
    u32 r = 0, g = 0, b = 0, n = 0;
    for (u32 y = y0; y < y1; ++y)
        for (u32 x = x0; x < x1; ++x) {
            u32 c = image[y * sw + x];
            r += (c >> 16) & 255u;
            g += (c >> 8) & 255u;
            b += c & 255u;
            ++n;
        }
    if (!n) return 0;
    return (r / n) << 16 | (g / n) << 8 | b / n;
}

void dessin_image(const u32 *image, u32 sw, u32 sh, int x, int y, int w, int h, int r) {
    if (!image || !sw || !sh || w <= 0 || h <= 0) return;
    for (int row = 0; row < h; ++row) {
        u32 y0 = (u32)((unsigned long long)row * sh / (u32)h), y1 = (u32)((unsigned long long)(row + 1) * sh / (u32)h);
        if (y1 <= y0) y1 = y0 + 1u;
        if (y1 > sh) y1 = sh;
        for (int col = 0; col < w; ++col) {
            u32 x0 = (u32)((unsigned long long)col * sw / (u32)w), x1 = (u32)((unsigned long long)(col + 1) * sw / (u32)w);
            if (x1 <= x0) x1 = x0 + 1u;
            if (x1 > sw) x1 = sw;
            u32 a = 255u;
            int cx = col < r ? r : col >= w - r ? w - r : -1, cy = row < r ? r : row >= h - r ? h - r : -1;
            if (cx >= 0 && cy >= 0) a = inside(col + 0.5, row + 0.5, cx, cy, r);
            put(x + col, y + row, average(image, sw, x0, x1, y0, y1), a);
        }
    }
}

/* ---- to the screen ---- */
#define BAND_POINTS (1920u * 48u)
static u32 band[BAND_POINTS];

void dessin_envoie(int x, int y, int w, int h) {
    if (!dessin_blit || !clip(&x, &y, &w, &h)) return;
    if (x == 0 && (u32)w == toile.width) {          /* Whole rows: straight from the image. */
        dessin_blit(0, (u32)y, (u32)w, (u32)h, toile.points + (u32)y * toile.width);
        return;
    }
    u32 rows = BAND_POINTS / (u32)w;
    for (int done = 0; done < h;) {
        u32 n = (u32)(h - done) < rows ? (u32)(h - done) : rows;
        for (u32 row = 0; row < n; ++row)
            memcpy(band + row * (u32)w, toile.points + (u32)(y + done + (int)row) * toile.width + (u32)x, (u32)w * 4u);
        dessin_blit((u32)x, (u32)(y + done), (u32)w, n, band);
        done += (int)n;
    }
}

void dessin_montre(void) {
    if (dessin_present) dessin_present();
}
