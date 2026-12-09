/* CINEMA.XOA's colours (V1.23.1, the user's "les vidéos doivent être très fluides", 7 December 2026): two
 * rows of a 4:2:0 picture (8 bits) become the screen's points, thirty-two points at a time, in the
 * processor's vector unit. On the console the tables of image.c took some 110 processor cycles a point:
 * a 720p picture cost more than the time it stays on the screen.
 *
 * No multiplication: the Xenon's vector unit has none for integers (scripts/build.py, NO_VA and NO_VX,
 * refuses a program that holds one). Each factor is written in binary, nine digits from 2 down to 1/128,
 * and the value is added once for each digit set, shifted right by its place. The values carry seven more
 * bits (colour) or six (brightness) so that the shifts lose next to nothing.
 *
 * Written with the compiler's vectors, never with one processor's instructions: the very same lines run
 * on the PC, where the tests compare them, point for point, with couleur_reference (plain integers, the
 * same sums). The program compares both again on the console each time it starts (couleur_sure): were
 * they ever to differ there, image.c keeps its tables. Nothing here depends on the order of the bytes in
 * a word, save the four lines that put a point's bytes in the screen's order (ORDRE). */
#include "video.h"
#include <string.h>

typedef uint8_t u8x16 __attribute__((vector_size(16), may_alias));
typedef uint8_t u8x8 __attribute__((vector_size(8)));
typedef int16_t i16x8 __attribute__((vector_size(16)));

/* What the picture's kind sets, read from memory each time: the compiler must not know these numbers, or
 * it would turn the shifts and sums back into the multiplication the Xenon lacks. */
struct couleur_fond {
    i16x8 chroma;                               /* 128 << 7: the colour's zero. */
    i16x8 noir[2];                              /* 16 << 6 (limited range), 0 (full range). */
} couleur_fond;

#define BASSE(v) __builtin_shufflevector(v, v, 0, 1, 2, 3, 4, 5, 6, 7)
#define HAUTE(v) __builtin_shufflevector(v, v, 8, 9, 10, 11, 12, 13, 14, 15)
#define DOUBLE_BAS(v) __builtin_shufflevector(v, v, 0, 0, 1, 1, 2, 2, 3, 3)
#define DOUBLE_HAUT(v) __builtin_shufflevector(v, v, 4, 4, 5, 5, 6, 6, 7, 7)
#define UN_SUR_DEUX_BAS(a, b) __builtin_shufflevector(a, b, 0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23)
#define UN_SUR_DEUX_HAUT(a, b) __builtin_shufflevector(a, b, 8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31)
#define PAIRES_BAS(a, b) __builtin_shufflevector(a, b, 0, 1, 16, 17, 2, 3, 18, 19, 4, 5, 20, 21, 6, 7, 22, 23)
#define PAIRES_HAUT(a, b) __builtin_shufflevector(a, b, 8, 9, 24, 25, 10, 11, 26, 27, 12, 13, 28, 29, 14, 15, 30, 31)
#define TOUJOURS static inline __attribute__((always_inline))

TOUJOURS i16x8 large(u8x8 v) { return __builtin_convertvector(v, i16x8); }     /* 0 to 255, as they are. */
TOUJOURS i16x8 partout(int v) { return (i16x8){(int16_t)v, (int16_t)v, (int16_t)v, (int16_t)v,
                                               (int16_t)v, (int16_t)v, (int16_t)v, (int16_t)v}; }

/* `c` times n / 128, n known when this is compiled: only the digits set leave an instruction. */
TOUJOURS i16x8 fois(i16x8 c, const unsigned n) {
    i16x8 s = partout(0);
    if (n & 256u) s += c;
    if (n & 128u) s += c >> 1;
    if (n & 64u) s += c >> 2;
    if (n & 32u) s += c >> 3;
    if (n & 16u) s += c >> 4;
    if (n & 8u) s += c >> 5;
    if (n & 4u) s += c >> 6;
    if (n & 2u) s += c >> 7;
    if (n & 1u) s += c >> 8;
    return s;
}

/* Sixteen values kept within 0 to 255, as bytes. */
TOUJOURS u8x16 etroit(i16x8 a, i16x8 b) {
    a = __builtin_elementwise_min(__builtin_elementwise_max(a, partout(0)), partout(255));
    b = __builtin_elementwise_min(__builtin_elementwise_max(b, partout(0)), partout(255));
    u8x8 la = __builtin_convertvector(a, u8x8), lb = __builtin_convertvector(b, u8x8);
    return __builtin_shufflevector(la, lb, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
}

/* Sixteen points of one row: their brightness, the colour's three parts already made (each for two
 * points), to `out` (64 bytes, a multiple of 16). */
TOUJOURS void seize(const uint8_t *y, uint8_t *out, i16x8 r0, i16x8 r1, i16x8 g0, i16x8 g1, i16x8 b0, i16x8 b1,
                    i16x8 noir, const int limitee) {
    u8x16 yy = *(const u8x16 *)y;
    i16x8 la = (large(BASSE(yy)) << 6) - noir, lb = (large(HAUTE(yy)) << 6) - noir;
    if (limitee) {                              /* 255/219: 1 + 1/8 + 1/32 + 1/128. */
        la += (la >> 3) + (la >> 5) + (la >> 7);
        lb += (lb >> 3) + (lb >> 5) + (lb >> 7);
    }
    u8x16 r = etroit(__builtin_elementwise_add_sat(la, r0) >> 6, __builtin_elementwise_add_sat(lb, r1) >> 6);
    u8x16 g = etroit(__builtin_elementwise_add_sat(la, g0) >> 6, __builtin_elementwise_add_sat(lb, g1) >> 6);
    u8x16 b = etroit(__builtin_elementwise_add_sat(la, b0) >> 6, __builtin_elementwise_add_sat(lb, b1) >> 6);
    u8x16 rien = (u8x16){0};
    /* ORDRE: a point is the word 0x00RRGGBB (toile.c): its bytes in memory, first to last. */
#if HAVE_BIGENDIAN_VIDEO
    u8x16 p0 = rien, p1 = r, p2 = g, p3 = b;
#else
    u8x16 p0 = b, p1 = g, p2 = r, p3 = rien;
#endif
    u8x16 a01 = UN_SUR_DEUX_BAS(p0, p1), b01 = UN_SUR_DEUX_HAUT(p0, p1);
    u8x16 a23 = UN_SUR_DEUX_BAS(p2, p3), b23 = UN_SUR_DEUX_HAUT(p2, p3);
    u8x16 *o = (u8x16 *)out;
    o[0] = PAIRES_BAS(a01, a23);
    o[1] = PAIRES_HAUT(a01, a23);
    o[2] = PAIRES_BAS(b01, b23);
    o[3] = PAIRES_HAUT(b01, b23);
}

/* Two rows of `n` points (a multiple of 32) and the row of colour they share. */
TOUJOURS void deux_rangees(const uint8_t *y0, const uint8_t *y1, const uint8_t *u, const uint8_t *v, uint8_t *o0,
                           uint8_t *o1, int n, const unsigned rv, const unsigned gu, const unsigned gv,
                           const unsigned bu, const int limitee) {
    const i16x8 zero = couleur_fond.chroma, noir = couleur_fond.noir[limitee ? 0 : 1], demi = partout(32);
    for (int i = 0; i < n; i += 32) {
        u8x16 uu = *(const u8x16 *)(u + i / 2), vv = *(const u8x16 *)(v + i / 2);
        for (int moitie = 0; moitie < 2; ++moitie) {
            i16x8 cu = (large(moitie ? HAUTE(uu) : BASSE(uu)) << 7) - zero;
            i16x8 cv = (large(moitie ? HAUTE(vv) : BASSE(vv)) << 7) - zero;
            i16x8 r = fois(cv, rv) + demi;      /* Half of the last digit: the shift by 6 rounds. */
            i16x8 g = demi - (fois(cu, gu) + fois(cv, gv));
            i16x8 b = fois(cu, bu) + demi;
            i16x8 r0 = DOUBLE_BAS(r), r1 = DOUBLE_HAUT(r), g0 = DOUBLE_BAS(g), g1 = DOUBLE_HAUT(g);
            i16x8 b0 = DOUBLE_BAS(b), b1 = DOUBLE_HAUT(b);
            int at = i + moitie * 16;
            seize(y0 + at, o0 + at * 4, r0, r1, g0, g1, b0, b1, noir, limitee);
            seize(y1 + at, o1 + at * 4, r0, r1, g0, g1, b0, b1, noir, limitee);
        }
    }
}

/* The four kinds (image.c's `which`: full range * 2 + BT.709); each factor times 128, rounded:
 * R = Y' + rv V, G = Y' - gu U - gv V, B = Y' + bu U. */
static const unsigned facteurs[4][4] = {
    {204, 50, 104, 258},                        /* BT.601, limited: 1.596, 0.392, 0.813, 2.017. */
    {229, 27, 68, 270},                         /* BT.709, limited: 1.793, 0.213, 0.533, 2.112. */
    {179, 44, 91, 227},                         /* BT.601, full: 1.402, 0.344, 0.714, 1.772. */
    {202, 24, 60, 238},                         /* BT.709, full: 1.575, 0.187, 0.468, 1.856. */
};

#define SORTE(nom, rv, gu, gv, bu, limitee) \
    static void nom(const uint8_t *y0, const uint8_t *y1, const uint8_t *u, const uint8_t *v, uint8_t *o0, \
                    uint8_t *o1, int n) { \
        deux_rangees(y0, y1, u, v, o0, o1, n, rv, gu, gv, bu, limitee); \
    }
SORTE(sorte_601, 204, 50, 104, 258, 1)
SORTE(sorte_709, 229, 27, 68, 270, 1)
SORTE(sorte_601_pleine, 179, 44, 91, 227, 0)
SORTE(sorte_709_pleine, 202, 24, 60, 238, 0)
#undef SORTE

/* Rows y0 and y1 (`n` points each, a multiple of 32) with their row of colour (n / 2 samples each), to
 * o0 and o1 (4 n bytes each). Every address a multiple of 16. `which`: 0 to 3, as above. */
void couleur_paire(int which, const uint8_t *y0, const uint8_t *y1, const uint8_t *u, const uint8_t *v,
                   uint32_t *o0, uint32_t *o1, int n) {
    switch (which & 3) {
    case 0: sorte_601(y0, y1, u, v, (uint8_t *)o0, (uint8_t *)o1, n); break;
    case 1: sorte_709(y0, y1, u, v, (uint8_t *)o0, (uint8_t *)o1, n); break;
    case 2: sorte_601_pleine(y0, y1, u, v, (uint8_t *)o0, (uint8_t *)o1, n); break;
    default: sorte_709_pleine(y0, y1, u, v, (uint8_t *)o0, (uint8_t *)o1, n); break;
    }
}

/* ---- the same sums, one point at a time, in plain integers: what the vectors are compared with ---- */
static int fois_un(int c, unsigned n) {
    int s = 0;
    for (int place = 0; place < 9; ++place)
        if (n & (256u >> place)) s += c >> place;       /* c >> place rounds down, as the vectors' shift. */
    return s;
}

static int borne_un(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static int sature_un(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

uint32_t couleur_reference(int which, int y, int u, int v) {
    const unsigned *k = facteurs[which & 3];
    int limitee = !(which & 2);
    int cu = (u << 7) - (128 << 7), cv = (v << 7) - (128 << 7);
    int r = fois_un(cv, k[0]) + 32, g = 32 - (fois_un(cu, k[1]) + fois_un(cv, k[2])), b = fois_un(cu, k[3]) + 32;
    int l = (y << 6) - (limitee ? 16 << 6 : 0);
    if (limitee) l += (l >> 3) + (l >> 5) + (l >> 7);
    return (uint32_t)(borne_un(sature_un(l + r) >> 6) << 16 | borne_un(sature_un(l + g) >> 6) << 8
                      | borne_un(sature_un(l + b) >> 6));
}

/* ---- two rows of brightness mixed, for a picture shown at another size (image.c) ----
 * `quart` quarters of b, the rest of a (0 to 4); n a multiple of 16, every address too. The half-way
 * value of two bytes, rounded up, without a wider number: (a | b) - ((a ^ b) >> 1). */
TOUJOURS u8x16 milieu(u8x16 a, u8x16 b) { return (a | b) - ((a ^ b) >> 1); }

void couleur_melange(uint8_t *out, const uint8_t *a, const uint8_t *b, int quart, int n) {
    const u8x16 *pa = (const u8x16 *)a, *pb = (const u8x16 *)b;
    u8x16 *o = (u8x16 *)out;
    n /= 16;
    switch (quart) {
    case 0: for (int i = 0; i < n; ++i) o[i] = pa[i]; break;
    case 1: for (int i = 0; i < n; ++i) o[i] = milieu(pa[i], milieu(pa[i], pb[i])); break;
    case 2: for (int i = 0; i < n; ++i) o[i] = milieu(pa[i], pb[i]); break;
    case 3: for (int i = 0; i < n; ++i) o[i] = milieu(pb[i], milieu(pa[i], pb[i])); break;
    default: for (int i = 0; i < n; ++i) o[i] = pb[i]; break;
    }
}

int couleur_melange_reference(int a, int b, int quart) {
    int m = (a + b + 1) >> 1;
    return quart <= 0 ? a : quart == 1 ? (a + m + 1) >> 1 : quart == 2 ? m : quart == 3 ? (b + m + 1) >> 1 : b;
}

/* ---- at the program's start: the numbers kept from the compiler, then vectors and integers compared ----
 * 64 points of every brightness and colour the film may hold, the four kinds, the five mixtures. */
static int sure;

int couleur_sure(void) { return sure; }

void couleur_prepare(void) {
    static uint8_t essai[6 * 64 + 2 * 256 + 32] __attribute__((aligned(16)));
    uint8_t *y0 = essai, *y1 = essai + 64, *u = essai + 128, *v = essai + 192, *a = essai + 256, *b = essai + 320;
    uint32_t *o0 = (uint32_t *)(void *)(essai + 384), *o1 = (uint32_t *)(void *)(essai + 640);
    uint8_t *m = essai + 896;
    couleur_fond.chroma = partout(128 << 7);
    couleur_fond.noir[0] = partout(16 << 6);
    couleur_fond.noir[1] = partout(0);
    sure = 1;
    uint32_t graine = 0x1234567u;
    for (int tour = 0; tour < 40 && sure; ++tour) {
        for (int i = 0; i < 64; ++i) {
            graine = graine * 1664525u + 1013904223u;
            /* The first turns: the ends of every range; then anything. */
            y0[i] = (uint8_t)(tour == 0 ? i * 4 : tour == 1 ? 255 - i * 4 : graine >> 24);
            y1[i] = (uint8_t)(tour == 0 ? 255 - i : tour == 1 ? i : graine >> 16);
            u[i] = (uint8_t)(tour == 0 ? (i & 1 ? 255 : 0) : tour == 1 ? i * 8 : graine >> 8);
            v[i] = (uint8_t)(tour == 0 ? (i & 2 ? 255 : 0) : tour == 1 ? 255 - i * 8 : graine);
            a[i] = y0[i];
            b[i] = y1[i];
        }
        for (int which = 0; which < 4 && sure; ++which) {
            couleur_paire(which, y0, y1, u, v, o0, o1, 64);
            for (int i = 0; i < 64; ++i)
                if (o0[i] != couleur_reference(which, y0[i], u[i / 2], v[i / 2])
                    || o1[i] != couleur_reference(which, y1[i], u[i / 2], v[i / 2])) sure = 0;
        }
        for (int quart = 0; quart <= 4 && sure; ++quart) {
            couleur_melange(m, a, b, quart, 32);
            for (int i = 0; i < 32; ++i)
                if (m[i] != couleur_melange_reference(a[i], b[i], quart)) sure = 0;
        }
    }
}
