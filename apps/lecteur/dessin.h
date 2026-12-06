/* LECTEUR.XOA's drawing (V1.16.0, dessin.c): its own image in its memory,
 * 0x00RRGGBB points, drawn with soft edges and the interface's letters, then
 * given to the kernel by pieces (gfx_blit) and shown (gfx_present). */
#ifndef LECTEUR_DESSIN_H
#define LECTEUR_DESSIN_H
#include "police.h"

/* The image and the background under everything (both width x height). */
struct toile {
    u32 *points, *fond;
    u32 width, height;
    u32 grand;                                  /* 1 in 1080p: the larger letters and pictograms. */
};
extern struct toile toile;

/* Distances of the 720p design, in this image's points (x 1.5 in 1080p). */
int px(int design);
const struct police *police(u32 which);
const struct pictos *picto_set(u32 which);

/* The background: from `haut` at the top to `bas` at the bottom, with a soft
 * glow of `lueur` around (gx, gy); then the image is the background. */
void dessin_fond(u32 haut, u32 bas, u32 lueur, int gx, int gy, int rayon);
/* Puts the background back in a rectangle. */
void dessin_efface(int x, int y, int w, int h);
void dessin_rect(int x, int y, int w, int h, u32 rgb, u32 alpha);
/* A rectangle with rounded corners of radius r, edges smoothed. */
void dessin_arrondi(int x, int y, int w, int h, int r, u32 rgb, u32 alpha);
void dessin_disque(int cx, int cy, int r, u32 rgb, u32 alpha);
/* A line of text: x at the pen, y at the top of the line. Returns its width. */
u32 dessin_largeur(const struct police *p, const char *texte);
u32 dessin_texte(const struct police *p, int x, int y, const char *texte, u32 rgb, u32 alpha);
/* The text cut with "..." to fit `largeur` points; the width drawn. */
u32 dessin_texte_coupe(const struct police *p, int x, int y, const char *texte, u32 largeur, u32 rgb, u32 alpha);
void dessin_picto(const struct pictos *set, u32 picto, int x, int y, u32 rgb, u32 alpha);
/* A picture of sw x sh points reduced (or enlarged) into a w x h box, each
 * point the average of those it covers, the corners rounded by r. */
void dessin_image(const u32 *image, u32 sw, u32 sh, int x, int y, int w, int h, int r);
u32 dessin_melange(u32 a, u32 b, u32 t256);    /* From a (0) to b (256). */

/* Gives a rectangle of the image to the kernel; dessin_montre shows what was
 * given. Through the kernel's gfx_blit and gfx_present, which main.c puts
 * here (xo_app.h is main.c's alone: it brings the program's requests). */
extern void (*dessin_blit)(u32 x, u32 y, u32 w, u32 h, const u32 *rgb);
extern void (*dessin_present)(void);
void dessin_envoie(int x, int y, int w, int h);
void dessin_montre(void);

#ifndef __powerpc__
/* The PC's tests: the texts on the image (each line "x y text"). */
u32 lecteur_test_textes(char *out, u32 bytes);
#endif

#endif
