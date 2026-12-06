/* LECTEUR.XOA's letters and pictograms (scripts/make_lecteur_assets.py,
 * generated). Coverage in 16 levels, two points a byte, high nibble first,
 * each row padded to a whole byte. */
#ifndef LECTEUR_POLICE_H
#define LECTEUR_POLICE_H
#include "xenonos.h"

/* Latin-1 32..126 then 160..255: each letter's ink is `largeur` points wide
 * and `height` high, starting `gauche` points after the pen (before it when
 * negative); the pen then moves by `avance`. */
struct police {
    u32 height, baseline;
    const u8 *avance;
    const signed char *gauche;
    const u8 *largeur;
    const u32 *place;
    const u8 *lettres;
};
/* Square pictograms of `size` points; place 0xffffffff: not in this set. */
struct pictos {
    u32 size;
    const u32 *place;
    const u8 *dessins;
};
/* petit, texte, grand, for 720p then 1080p. */
enum { POLICE_PETIT, POLICE_TEXTE, POLICE_GRAND, POLICES };
extern const struct police polices[6];
/* petits, moyens, grands, for 720p then 1080p. */
enum { PICTOS_PETITS, PICTOS_MOYENS, PICTOS_GRANDS, PICTOS };
extern const struct pictos pictos[6];
enum { PICTO_NOTE, PICTO_VOLUME, PICTO_PLAY, PICTO_PAUSE, PICTO_BACK, PICTO_FORWARD, PICTO_LEFT, PICTO_RIGHT, PICTO_UP, PICTO_DOWN };

#endif
