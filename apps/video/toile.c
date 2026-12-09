/* VIDEO.XOA's drawing (V1.19.0): the screen's image in the program's own
 * memory (0x00RRGGBB points), where each picture of the film is converted
 * and the interface drawn over it with soft edges and the interface's
 * letters; main.c then gives the rows that changed to the kernel. As
 * apps/lecteur/dessin.c, of which it keeps the letters' and the corners'
 * ways. Everything is clipped to the image. */
#include "video.h"
#include <math.h>
#include <string.h>

struct toile toile;

static u32 channel(u32 a, u32 b, u32 t, u32 shift) {
    u32 x = (a >> shift) & 255u, y = (b >> shift) & 255u;
    return ((x * (256u - t) + y * t) >> 8) << shift;
}

u32 toile_melange(u32 a, u32 b, u32 t256) {
    if (t256 > 256u) t256 = 256u;
    return channel(a, b, t256, 16) | channel(a, b, t256, 8) | channel(a, b, t256, 0);
}

static u32 blend(u32 under, u32 rgb, u32 alpha) {           /* alpha: 0 to 255. */
    if (alpha >= 255u) return rgb;
    if (!alpha) return under;
    return toile_melange(under, rgb, alpha + (alpha >> 7));
}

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
#define SEEN 96u
static struct { int x, y; char text[100]; } seen[SEEN];

static void seen_text(int x, int y, const char *text) {
    u32 free_place = SEEN;
    for (u32 i = 0; i < SEEN; ++i) {
        if (seen[i].text[0] && seen[i].x == x && seen[i].y == y) { free_place = i; break; }
        if (!seen[i].text[0] && free_place == SEEN) free_place = i;
    }
    if (free_place == SEEN) return;
    seen[free_place].x = x;
    seen[free_place].y = y;
    u32 n = 0;
    for (; text[n] && n + 1u < sizeof(seen[0].text); ++n) seen[free_place].text[n] = text[n];
    seen[free_place].text[n] = 0;
}

void toile_oublie_textes(void) { memset(seen, 0, sizeof(seen)); }

u32 video_test_textes(char *out, u32 bytes) {
    u32 n = 0;
    for (u32 i = 0; i < SEEN; ++i) {
        if (!seen[i].text[0]) continue;
        if (n + 130u > bytes) break;
        for (const char *t = seen[i].text; *t;) out[n++] = *t++;
        out[n++] = '\n';
    }
    if (n < bytes) out[n] = 0;
    return n;
}
#else
void toile_oublie_textes(void) {}
#endif

void toile_rect(int x, int y, int w, int h, u32 rgb, u32 alpha) {
    if (!clip(&x, &y, &w, &h)) return;
    for (int row = 0; row < h; ++row) {
        u32 *p = toile.points + (u32)(y + row) * toile.width + (u32)x;
        if (alpha >= 255u) for (int col = 0; col < w; ++col) p[col] = rgb;
        else for (int col = 0; col < w; ++col) p[col] = blend(p[col], rgb, alpha);
    }
}

/* From `haut` (0 to 255) at the top to `bas` at the bottom: the bands over the film. */
void toile_degrade(int x, int y, int w, int h, u32 rgb, u32 haut, u32 bas) {
    int top = y, height = h;
    if (!clip(&x, &y, &w, &h)) return;
    for (int row = 0; row < h; ++row) {
        int at = y + row - top;
        u32 alpha = (u32)((int)haut + ((int)bas - (int)haut) * at / (height > 1 ? height - 1 : 1));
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

void toile_arrondi(int x, int y, int w, int h, int r, u32 rgb, u32 alpha) {
    if (w <= 0 || h <= 0) return;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int row = 0; row < h; ++row) {
        int py = y + row;
        if (py < 0 || py >= (int)toile.height) continue;
        int cy = row < r ? r : row >= h - r ? h - r : -1;
        for (int col = 0; col < w; ++col) {
            int ppx = x + col;
            if (ppx < 0 || ppx >= (int)toile.width) continue;
            u32 a = alpha;
            int cx = col < r ? r : col >= w - r ? w - r : -1;
            if (cx >= 0 && cy >= 0) a = alpha * inside(col + 0.5, row + 0.5, cx, cy, r) / 255u;
            put(ppx, py, rgb, a);
        }
    }
}

void toile_disque(int cx, int cy, int r, u32 rgb, u32 alpha) {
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

u32 toile_largeur(const struct police *p, const char *texte) {
    u32 w = 0;
    for (; *texte; ++texte) w += p->avance[glyph((u8)*texte)];
    return w;
}

u32 toile_texte(const struct police *p, int x, int y, const char *texte, u32 rgb, u32 alpha) {
    int pen = x;
#ifndef __powerpc__
    seen_text(x, y, texte);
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

u32 toile_texte_coupe(const struct police *p, int x, int y, const char *texte, u32 largeur, u32 rgb, u32 alpha) {
    char cut[256];
    u32 n = 0, dots = toile_largeur(p, "..."), w = 0;
    if (toile_largeur(p, texte) <= largeur) return toile_texte(p, x, y, texte, rgb, alpha);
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
    return toile_texte(p, x, y, cut, rgb, alpha);
}

void toile_picto(const struct pictos *set, u32 picto, int x, int y, u32 rgb, u32 alpha) {
    if (set->place[picto] == 0xffffffffu) return;
    const u8 *ink = set->dessins + set->place[picto];
    u32 row_bytes = (set->size + 1u) / 2u;
    for (u32 row = 0; row < set->size; ++row)
        for (u32 col = 0; col < set->size; ++col) {
            u32 level = (ink[row * row_bytes + col / 2u] >> ((col & 1u) ? 0 : 4)) & 15u;
            if (level) put(x + (int)col, y + (int)row, rgb, alpha * level * 17u / 255u);
        }
}
