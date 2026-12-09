/* VIDEO.XOA's pictures (V1.19.0): a decoded picture of the film (Y, U and
 * V planes, as FFmpeg gives them) turned into the screen's points and
 * brought to the size it is shown at, in one pass: the brightness by
 * bilinear interpolation, the colour from the nearest sample. Integers
 * only, from tables made once per picture size and kind: the work is cut
 * into bands, done at the same time by the program's tasks (which may call
 * no service and use no floating point here) and by the program itself. */
#include "video.h"
#include <stdlib.h>
#include <string.h>

/* The colours: 8.8 fixed point contributions, then a clipping table. */
static int32_t lum[256], rouge_v[256], vert_u[256], vert_v[256], bleu_u[256];
static uint8_t borne[1024];                    /* Index value + 384: -384..639 -> 0..255. */
static int matrice = -1;                        /* What the tables were made for. */

static void tables(int pleine, int bt709) {
    int which = pleine * 2 + bt709;
    if (which == matrice) return;
    matrice = which;
    /* (Kr, Kb): BT.601 (0.299, 0.114) or BT.709 (0.2126, 0.0722), as 1/65536. */
    long long kr = bt709 ? 13933 : 19595, kb = bt709 ? 4732 : 7471, kg = 65536 - kr - kb;
    long long ys = pleine ? 65536 : 76309;      /* 255/219 */
    long long cs = pleine ? 65536 : 74711;      /* 255/224 */
    const long long un = 65536LL * 65536LL;      /* The two 1/65536 factors together. */
    for (int i = 0; i < 256; ++i) {
        long long y = pleine ? i : i - 16, c = i - 128;
        long long cr = c * cs * 2 * (65536 - kr), cb = c * cs * 2 * (65536 - kb);   /* As 1/65536^2. */
        lum[i] = (int32_t)(y * ys * 256 / 65536);
        rouge_v[i] = (int32_t)(cr * 256 / un);
        bleu_u[i] = (int32_t)(cb * 256 / un);
        vert_u[i] = (int32_t)(-(cb * kb / kg) * 256 / un);
        vert_v[i] = (int32_t)(-(cr * kr / kg) * 256 / un);
    }
    for (int i = 0; i < 1024; ++i) borne[i] = (uint8_t)(i < 384 ? 0 : i > 384 + 255 ? 255 : i - 384);
}

/* Where each point of the picture shown comes from: 24.8 fixed point. */
static int32_t *colonnes, *lignes;
static int plan_largeur, plan_hauteur, plan_x, plan_y, plan_w, plan_h, exacte;

/* V1.23.1 (the user's "les vidéos doivent être très fluides"): the fast way, for the pictures nearly every
 * film has (4:2:0, 8 bits). Two rows at a time, with the row of colour they share, through couleur.c's
 * vectors. A picture shown at another size is first made a 4:2:0 picture of the size shown, row by row, in
 * a small work room of the band's own: each row of the film brought to the width shown once (kept while
 * the next rows need it), two of them mixed by quarters for a row shown, the colour taken from the nearest
 * sample for each pair of points. */
struct colonne { uint16_t x0, x1, f; };          /* A point shown: between x0 and x1 of the film, f/256 of x1. */
struct etabli {                                 /* One band's work room; every row a multiple of 32 bytes long. */
    int large_ligne[3], large_tour, couleur_ligne;
    uint8_t *large[3];                          /* Rows of the film at the width shown. */
    uint8_t *y[2], *u, *v;                      /* The two rows to turn into points, and their colour. */
    uint8_t *points[2];                         /* Where they go when the screen's row cannot take them itself. */
};
static struct colonne *largeurs;
static uint16_t *couleurs;                      /* For each pair of points shown: its sample of colour. */
static struct etabli etablis[IMAGE_BANDES];
static uint8_t *etablis_place;
static int vectoriel_voulu = 1, rapide;

void image_oublie(void) {                       /* At the program's start: its memory is new. */
    colonnes = lignes = 0;
    largeurs = 0;
    couleurs = 0;
    etablis_place = 0;
    rapide = 0;
    matrice = -1;
    plan_largeur = plan_hauteur = plan_w = plan_h = 0;
    couleur_prepare();
}

void image_vectoriel(int oui) { vectoriel_voulu = oui != 0; }
int image_rapide(void) { return rapide; }

/* The fast way's tables and work rooms, for the plan just noted; 0 when there is no memory for them. */
static int rapide_prepare(const struct image_source *s) {
    int large = (plan_w + 31) & ~31, moitie = large / 2;
    size_t un = (size_t)large * 5u + (size_t)moitie * 2u + (size_t)large * 8u;
    void *place = 0;
    free(largeurs);
    free(couleurs);
    free(etablis_place);
    largeurs = malloc((size_t)plan_w * sizeof(*largeurs));
    couleurs = malloc((size_t)(plan_w / 2) * sizeof(*couleurs));
    etablis_place = posix_memalign(&place, 32, un * IMAGE_BANDES) ? 0 : place;
    if (!largeurs || !couleurs || !etablis_place) {
        free(largeurs);
        free(couleurs);
        free(etablis_place);
        largeurs = 0;
        couleurs = 0;
        etablis_place = 0;
        return 0;
    }
    memset(etablis_place, 0, un * IMAGE_BANDES);
    int couleur_large = (s->largeur + 1) / 2;
    for (int i = 0; i < plan_w; ++i) {
        int x0 = colonnes[i] >> 8;
        largeurs[i].x0 = (uint16_t)x0;
        largeurs[i].x1 = (uint16_t)(x0 + 1 < s->largeur ? x0 + 1 : x0);
        largeurs[i].f = (uint16_t)(colonnes[i] & 255);
    }
    for (int i = 0; i < plan_w / 2; ++i) {
        int c = (colonnes[2 * i] >> 8) >> 1;
        couleurs[i] = (uint16_t)(c < couleur_large ? c : couleur_large - 1);
    }
    for (int k = 0; k < IMAGE_BANDES; ++k) {
        uint8_t *p = etablis_place + un * (size_t)k;
        struct etabli *e = &etablis[k];
        for (int i = 0; i < 3; ++i, p += large) e->large[i] = p;
        for (int i = 0; i < 2; ++i, p += large) e->y[i] = p;
        e->u = p;
        e->v = p + moitie;
        p += large;
        for (int i = 0; i < 2; ++i, p += (size_t)large * 4u) e->points[i] = p;
    }
    return 1;
}

int image_prepare(const struct image_source *s, int x, int y, int w, int h) {
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || s->largeur <= 0 || s->hauteur <= 0) return 0;
    tables(s->pleine, s->bt709);
    int veut = vectoriel_voulu && couleur_sure() && s->bits == 8 && s->sorte == IMAGE_420 && !(w & 1) && !(h & 1)
               && s->largeur <= 4096 && s->pas[0] > 0 && s->pas[1] > 0 && s->pas[2] > 0;
    if (colonnes && plan_largeur == s->largeur && plan_hauteur == s->hauteur && plan_w == w && plan_h == h) {
        plan_x = x;
        plan_y = y;
        if (veut && !largeurs) veut = rapide_prepare(s);
        rapide = veut;
        return 1;
    }
    rapide = 0;
    free(colonnes);
    free(lignes);
    colonnes = malloc((size_t)w * sizeof(int32_t));
    lignes = malloc((size_t)h * sizeof(int32_t));
    if (!colonnes || !lignes) {
        free(colonnes);
        free(lignes);
        colonnes = lignes = 0;
        return 0;
    }
    for (int i = 0; i < w; ++i) {               /* The centre of each point shown, in the picture's points. */
        long long at = ((2LL * i + 1) * s->largeur * 256 / (2LL * w)) - 128;
        if (at < 0) at = 0;
        if (at > (long long)(s->largeur - 1) * 256) at = (long long)(s->largeur - 1) * 256;
        colonnes[i] = (int32_t)at;
    }
    for (int i = 0; i < h; ++i) {
        long long at = ((2LL * i + 1) * s->hauteur * 256 / (2LL * h)) - 128;
        if (at < 0) at = 0;
        if (at > (long long)(s->hauteur - 1) * 256) at = (long long)(s->hauteur - 1) * 256;
        lignes[i] = (int32_t)at;
    }
    plan_largeur = s->largeur;
    plan_hauteur = s->hauteur;
    plan_x = x;
    plan_y = y;
    plan_w = w;
    plan_h = h;
    exacte = w == s->largeur && h == s->hauteur;
    free(largeurs);                             /* The fast way's tables are this plan's only. */
    free(couleurs);
    free(etablis_place);
    largeurs = 0;
    couleurs = 0;
    etablis_place = 0;
    rapide = veut && rapide_prepare(s);
    return 1;
}

/* ---- the fast way (V1.23.1) ---- */
/* The row `ligne` of the film's brightness at the width shown: from the work room if it is there, else
 * made in the place of the row kept longest, never in `garde` (the other row of the mixture). */
static int ligne_large(struct etabli *e, const struct image_source *s, int ligne, int garde) {
    for (int i = 0; i < 3; ++i)
        if (e->large_ligne[i] == ligne) return i;
    int i = e->large_tour;
    if (i == garde) i = (i + 1) % 3;
    e->large_tour = (i + 1) % 3;
    const uint8_t *l = s->plan[0] + (ptrdiff_t)ligne * s->pas[0];
    uint8_t *out = e->large[i];
    for (int c = 0; c < plan_w; ++c) {
        unsigned a = l[largeurs[c].x0], b = l[largeurs[c].x1], f = largeurs[c].f;
        out[c] = (uint8_t)((a * (256u - f) + b * f + 128u) >> 8);
    }
    e->large_ligne[i] = ligne;
    return i;
}

/* V1.25.0 (the video by the graphics chip): two rows of points, `row` (even) and the next, written where
 * the chip reads them: the screen's layout (include/xo_app.h, film_show), tiles of 32 x 32 points in which
 * four points of a row are four words in a row, followed by the four below them, and each word holds blue,
 * green, red and zero from its first byte (the canvas keeps zero, red, green, blue). Past the picture's
 * width, up to the next four: black. */
static void tuiles_paire(uint32_t *image, uint32_t pas, int row, const uint32_t *haut, const uint32_t *bas, int largeur) {
    uint32_t *rangee = image + (size_t)(row / 32) * pas * 32u + (size_t)((row & 31) / 2) * 64u;
    uint32_t retourne = (row & 8) ? 32u : 0u;
    for (int x = 0; x < largeur; x += 4) {
        uint32_t *o = rangee + (size_t)(x / 32) * 1024u + ((((uint32_t)x & 31u) / 4u * 8u) ^ retourne);
        if (x + 4 <= largeur) {
            o[0] = __builtin_bswap32(haut[x] & 0xffffffu);
            o[1] = __builtin_bswap32(haut[x + 1] & 0xffffffu);
            o[2] = __builtin_bswap32(haut[x + 2] & 0xffffffu);
            o[3] = __builtin_bswap32(haut[x + 3] & 0xffffffu);
            o[4] = __builtin_bswap32(bas[x] & 0xffffffu);
            o[5] = __builtin_bswap32(bas[x + 1] & 0xffffffu);
            o[6] = __builtin_bswap32(bas[x + 2] & 0xffffffu);
            o[7] = __builtin_bswap32(bas[x + 3] & 0xffffffu);
            continue;
        }
        for (int k = 0; k < 4; ++k) {
            o[k] = x + k < largeur ? __builtin_bswap32(haut[x + k] & 0xffffffu) : 0;
            o[4 + k] = x + k < largeur ? __builtin_bswap32(bas[x + k] & 0xffffffu) : 0;
        }
    }
}

static void bande_rapide(const struct image_bande *b, struct etabli *e) {
    const struct image_source *s = b->source;
    const int large = (plan_w + 31) & ~31;
    /* Rows of the film read as they are: when each starts on a multiple of 16 and holds 32 points more
     * than it needs at most (the vectors read whole groups; what is past the picture is never shown). */
    int droit = exacte && s->pas[0] >= large && s->pas[1] >= large / 2 && s->pas[2] >= large / 2
                && !(((uintptr_t)s->plan[0] | (uintptr_t)s->plan[1] | (uintptr_t)s->plan[2]
                      | (uintptr_t)s->pas[0] | (uintptr_t)s->pas[1] | (uintptr_t)s->pas[2]) & 15u);
    int which = (s->pleine ? 2 : 0) + (s->bt709 ? 1 : 0);
    for (int i = 0; i < 3; ++i) e->large_ligne[i] = -1;        /* Another picture: nothing kept is its. */
    e->couleur_ligne = -1;
    e->large_tour = 0;
    for (int row = b->premiere & ~1; row + 1 < b->derniere; row += 2) {
        uint32_t *out0 = b->points + (size_t)(plan_y + row) * b->pas + plan_x, *out1 = out0 + b->pas;
        const uint8_t *y0, *y1, *u, *v;
        if (droit) {
            y0 = s->plan[0] + (ptrdiff_t)row * s->pas[0];
            y1 = y0 + s->pas[0];
            u = s->plan[1] + (ptrdiff_t)(row / 2) * s->pas[1];
            v = s->plan[2] + (ptrdiff_t)(row / 2) * s->pas[2];
        } else if (exacte) {
            memcpy(e->y[0], s->plan[0] + (ptrdiff_t)row * s->pas[0], (size_t)plan_w);
            memcpy(e->y[1], s->plan[0] + (ptrdiff_t)(row + 1) * s->pas[0], (size_t)plan_w);
            memcpy(e->u, s->plan[1] + (ptrdiff_t)(row / 2) * s->pas[1], (size_t)plan_w / 2u);
            memcpy(e->v, s->plan[2] + (ptrdiff_t)(row / 2) * s->pas[2], (size_t)plan_w / 2u);
            y0 = e->y[0]; y1 = e->y[1]; u = e->u; v = e->v;
        } else {
            for (int k = 0; k < 2; ++k) {
                int sy = lignes[row + k], haut = sy >> 8, bas = haut + 1 < s->hauteur ? haut + 1 : haut;
                int quart = ((sy & 255) + 32) >> 6;                 /* 0 to 4 quarters of the row below. */
                int a = ligne_large(e, s, haut, -1);
                int c = quart ? ligne_large(e, s, bas, a) : a;
                couleur_melange(e->y[k], e->large[a], e->large[c], quart, large);
            }
            int cy = (lignes[row] >> 8) >> 1;
            if (cy != e->couleur_ligne) {
                const uint8_t *lu = s->plan[1] + (ptrdiff_t)cy * s->pas[1], *lv = s->plan[2] + (ptrdiff_t)cy * s->pas[2];
                for (int i = 0; i < plan_w / 2; ++i) {
                    e->u[i] = lu[couleurs[i]];
                    e->v[i] = lv[couleurs[i]];
                }
                e->couleur_ligne = cy;
            }
            y0 = e->y[0]; y1 = e->y[1]; u = e->u; v = e->v;
        }
        if (b->tuiles) {                        /* V1.25.0: through the band's own two rows, then where the chip reads. */
            couleur_paire(which, y0, y1, u, v, (uint32_t *)(void *)e->points[0], (uint32_t *)(void *)e->points[1], large);
            tuiles_paire(b->points, b->pas, row, (const uint32_t *)(void *)e->points[0],
                         (const uint32_t *)(void *)e->points[1], plan_w);
        } else if (large == plan_w && !(((uintptr_t)out0 | (uintptr_t)out1) & 15u)) {
            couleur_paire(which, y0, y1, u, v, out0, out1, large);
        } else {
            couleur_paire(which, y0, y1, u, v, (uint32_t *)(void *)e->points[0], (uint32_t *)(void *)e->points[1], large);
            memcpy(out0, e->points[0], (size_t)plan_w * 4u);
            memcpy(out1, e->points[1], (size_t)plan_w * 4u);
        }
    }
}

static inline uint32_t point(int luma, int u, int v) {
    int l = lum[luma];
    int r = borne[((l + rouge_v[v]) >> 8) + 384];
    int g = borne[((l + vert_u[u] + vert_v[v]) >> 8) + 384];
    int b = borne[((l + bleu_u[u]) >> 8) + 384];
    return (uint32_t)(r << 16 | g << 8 | b);
}

/* One sample of a plane, 8 or 10 bits (10: native 16-bit words, made 8). */
static inline int echantillon(const struct image_source *s, int plan, int x, int y) {
    const uint8_t *ligne = s->plan[plan] + (ptrdiff_t)y * s->pas[plan];
    if (s->bits > 8) return ((const uint16_t *)(const void *)ligne)[x] >> (s->bits - 8);
    return ligne[x];
}

uint32_t image_bande(void *argument) {
    const struct image_bande *b = argument;
    const struct image_source *s = b->source;
    if (rapide && b->numero >= 0 && b->numero < IMAGE_BANDES) {        /* V1.23.1: the vectors' way. */
        bande_rapide(b, &etablis[b->numero]);
        return 0;
    }
    int dx = s->sorte == IMAGE_444 || s->sorte == IMAGE_GRIS ? 0 : 1;   /* Colour: half as wide... */
    int dy = s->sorte == IMAGE_420 ? 1 : 0;                              /* ... and half as high. */
    for (int row = b->premiere; row < b->derniere; ++row) {
        uint32_t *out = b->points + (size_t)(plan_y + row) * b->pas + plan_x;
        int sy = lignes[row], y0 = sy >> 8, fy = sy & 255, y1 = y0 + 1 < s->hauteur ? y0 + 1 : y0;
        int cy = y0 >> dy;
        if (s->bits == 8 && exacte) {          /* Same size: no interpolation. */
            const uint8_t *py = s->plan[0] + (ptrdiff_t)row * s->pas[0];
            const uint8_t *pu = s->sorte == IMAGE_GRIS ? 0 : s->plan[1] + (ptrdiff_t)cy * s->pas[1];
            const uint8_t *pv = s->sorte == IMAGE_GRIS ? 0 : s->plan[2] + (ptrdiff_t)cy * s->pas[2];
            for (int col = 0; col < plan_w; ++col) {
                int c = col >> dx;
                out[col] = point(py[col], pu ? pu[c] : 128, pv ? pv[c] : 128);
            }
            continue;
        }
        if (s->bits == 8) {
            const uint8_t *l0 = s->plan[0] + (ptrdiff_t)y0 * s->pas[0], *l1 = s->plan[0] + (ptrdiff_t)y1 * s->pas[0];
            const uint8_t *pu = s->sorte == IMAGE_GRIS ? 0 : s->plan[1] + (ptrdiff_t)cy * s->pas[1];
            const uint8_t *pv = s->sorte == IMAGE_GRIS ? 0 : s->plan[2] + (ptrdiff_t)cy * s->pas[2];
            for (int col = 0; col < plan_w; ++col) {
                int sx = colonnes[col], x0 = sx >> 8, fx = sx & 255, x1 = x0 + 1 < s->largeur ? x0 + 1 : x0;
                int haut = l0[x0] * 256 + (l0[x1] - l0[x0]) * fx;
                int bas = l1[x0] * 256 + (l1[x1] - l1[x0]) * fx;
                int y = (haut * 256 + (bas - haut) * fy + 32768) >> 16;
                int c = x0 >> dx;
                out[col] = point(y, pu ? pu[c] : 128, pv ? pv[c] : 128);
            }
            continue;
        }
        for (int col = 0; col < plan_w; ++col) {   /* 10 bits: rarer, plainer. */
            int sx = colonnes[col], x0 = sx >> 8, fx = sx & 255, x1 = x0 + 1 < s->largeur ? x0 + 1 : x0;
            int a = echantillon(s, 0, x0, y0), bb = echantillon(s, 0, x1, y0);
            int c0 = echantillon(s, 0, x0, y1), d = echantillon(s, 0, x1, y1);
            int haut = a * 256 + (bb - a) * fx, bas = c0 * 256 + (d - c0) * fx;
            int y = (haut * 256 + (bas - haut) * fy + 32768) >> 16;
            int c = x0 >> dx;
            int u = s->sorte == IMAGE_GRIS ? 128 : echantillon(s, 1, c, cy);
            int v = s->sorte == IMAGE_GRIS ? 128 : echantillon(s, 2, c, cy);
            out[col] = point(y, u, v);
        }
    }
    return 0;
}

/* The rectangle the picture is shown in, kept within the screen and its
 * proportions (width x aspect of each point): centred, black around. */
void image_place(int largeur, int hauteur, int aspect_num, int aspect_den, int ecran_w, int ecran_h,
                 int *x, int *y, int *w, int *h) {
    long long vue_w = largeur, vue_h = hauteur;
    if (aspect_num > 0 && aspect_den > 0) vue_w = vue_w * aspect_num / aspect_den;
    if (vue_w <= 0) vue_w = largeur;
    long long fit_w = ecran_w, fit_h = vue_h * ecran_w / vue_w;
    if (fit_h > ecran_h) {
        fit_h = ecran_h;
        fit_w = vue_w * ecran_h / vue_h;
    }
    fit_w &= ~1LL;
    fit_h &= ~1LL;
    if (fit_w < 2) fit_w = 2;
    if (fit_h < 2) fit_h = 2;
    *w = (int)fit_w;
    *h = (int)fit_h;
    *x = (ecran_w - *w) / 2;
    *y = (ecran_h - *h) / 2;
}
