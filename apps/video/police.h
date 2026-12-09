/* VIDEO.XOA's letters and pictograms (scripts/make_video_assets.py,
 * generated). Coverage in 16 levels, two points a byte, high nibble first,
 * each row padded to a whole byte. */
#ifndef VIDEO_POLICE_H
#define VIDEO_POLICE_H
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
enum { POLICE_PETIT, POLICE_TEXTE, POLICE_TITRE, POLICES };
extern const struct police polices[3];
enum { PICTOS_PETITS, PICTOS_GRANDS, PICTOS };
extern const struct pictos pictos[2];
enum { PICTO_PLAY, PICTO_PAUSE, PICTO_BACK, PICTO_FORWARD, PICTO_VIDEO };

#endif
