#ifndef XENONOS_ART_H
#define XENONOS_ART_H
#include "xenonos.h"

/* V1.76.0 (the interface "Arc", the user's "c'est exactement cette interface que je veux"): the pictures of its
 * cards, drawn by the kernel itself (kernel/art.c): a gradient between two colours and one of twelve motifs over
 * it, never twice the same (a seed moves its parts), the bottom darkened for the words written there, the corners
 * rounded. No file, no artwork of anyone: shapes only. */
enum {
    XO_ART_SUN,             /* A sun cut by lines, over a ground in perspective. */
    XO_ART_ROAD,            /* A road to the horizon. */
    XO_ART_ROBOT,           /* A robot's head. */
    XO_ART_MOUNTAINS,       /* Three ridges under a moon. */
    XO_ART_WAVES,           /* Five swells. */
    XO_ART_CITY,            /* Towers at night, their windows lit. */
    XO_ART_ORBITS,          /* A planet, its orbits. */
    XO_ART_CRYSTAL,         /* A crystal among others. */
    XO_ART_RECORD,          /* A record's grooves. */
    XO_ART_SOUND,           /* A sound's bars. */
    XO_ART_GLOBE,           /* A globe's lines. */
    XO_ART_SHEET,           /* A written sheet. */
    XO_ART_MOTIFS
};
#define XO_ART_WIDEST 512u      /* A picture's width at most. */

/* The picture: `width` x `height` words as xo_paint_picture takes them (0x00RRGGBB, a word's top byte how
 * transparent that point is: the rounded corners), from `high` at the top to `low` at the bottom. Nothing is
 * written when the picture is wider than XO_ART_WIDEST, or empty. V1.86.0: a motif XO_ART_MOTIFS + a pictogram
 * (include/ui_assets.h) is that card's real object (xo_ui_tile_object) over the gradient; a crystal without it. */
void xo_art_draw(u32 *points, u32 width, u32 height, u32 motif, u32 high, u32 low, u32 seed, u32 radius);

#endif
