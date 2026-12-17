#ifndef XENONOS_THEME_H
#define XENONOS_THEME_H
#include "xenonos.h"

/* V1.52.0 (the user's "les thèmes, ce serait pas mieux de les dissocier du noyau pour en créer autant que l'on
 * veut ?", then "Oui, commence"; docs/THEMES.md): a theme is a folder on the key, APP\Themes\<name>\, never code.
 * Its THEME.TXT gives colours by name ("carte=#17183F"), each one it leaves out staying Classique's (the interface
 * as it was, built in: the theme when none is chosen, or when a file cannot be read); FOND.JPG or FOND.PNG there,
 * if any, is drawn under the menu instead of the gradient. The drawing stays the kernel's: a theme only says its
 * colours and its picture. Pure calculation here; kernel/main.c reads the files. */
enum {
    XO_THEME_TOP, XO_THEME_BOTTOM,                      /* The background's gradient, top and bottom. */
    XO_THEME_VEIL1, XO_THEME_VEIL2, XO_THEME_VEIL3,     /* Its waves or bands of light. */
    XO_THEME_TEXT, XO_THEME_BRIGHT, XO_THEME_DIM,       /* Texts: usual, bright, quiet. */
    XO_THEME_DARK, XO_THEME_CARD, XO_THEME_EDGE, XO_THEME_PILL, XO_THEME_PANEL,
    XO_THEME_ACCENT, XO_THEME_ACCENT_LIGHT, XO_THEME_CARD_ON, XO_THEME_CHOSEN,  /* Else Réglages' colour. */
    XO_THEME_SECTION,                                   /* One per section of the menu, Accueil first: 7. */
    XO_THEME_COLOURS = XO_THEME_SECTION + 7
};
/* V1.53.0 (the user's "écris-les", the four drafts): the relief, numbers (0 to 255 unless said) or words. */
enum {
    XO_THEME_HALO,          /* "halo": the light around the chosen card (0: none). */
    XO_THEME_SHADOW,        /* "ombre": the shadow under the cards (0: none). */
    XO_THEME_GLASS,         /* "verre": how solid the cards are (Classique 200), with a light edge on top when given. */
    XO_THEME_PILLS,         /* "pastilles": a disc of the accent behind each pictogram ("oui"/"non", or 0 to 255). */
    XO_THEME_GROW,          /* "grossir": how much the chosen card grows, in points of 720p (Classique 8, 0 to 32). */
    XO_THEME_CAPITALS,      /* "titres": "capitales" (spaced capitals) or "normaux". */
    XO_THEME_STYLE,         /* "fond_anime": "les_deux", "vagues", "lumieres", "aurore", "fixe" (else Réglages'). */
    XO_THEME_LAYOUT,        /* V1.54.0, "disposition": Accueil "classique", "vitrine" (B) or "tuiles" (C); V1.74.0: "arc",
                             * every section laid on an arc (kernel/shell.c, arc_face). */
    XO_THEME_MOTION,        /* V1.54.1, "animation": "non", "douce" (the cards come in one after the other), "vive"
                             * (and the halo of the chosen card breathes). */
    XO_THEME_SLIDE,         /* V1.63.0, "glissement": "oui" (Classique: the chip slides the old content out and the
                             * new one in when the section or the page changes) or "non" (as before); V1.65.0:
                             * "fondu" (2): the old content fades where it is while the new one comes through. */
    XO_THEME_DRIFT,         /* V1.64.0, "fond_mouvement": "lent" (Classique: a theme's picture, laid by the chip, moves
                             * slowly) or "non". */
    XO_THEME_FROST,         /* V1.69.0, "verre_depoli": "oui": the cards, the tiles and the pages' panels let the theme's
                             * picture through, blurred (Classique: "non"; nothing without a picture). */
    XO_THEME_VALUES
};
#define XO_THEME_NAME 24u
#define XO_THEME_FILE_MOST (16u * 1024u)
struct xo_theme {
    u32 given;                                          /* A bit per colour the file gives. */
    u32 colour[XO_THEME_COLOURS];
    char name[XO_THEME_NAME];                           /* Its "nom=", Latin-1; empty: none. */
    u32 given_values;                                   /* V1.53.0: a bit per value of the relief given. */
    u32 value[XO_THEME_VALUES];
};

/* Classique's colours, none given. */
void xo_theme_classic(struct xo_theme *t);
/* A THEME.TXT read over Classique: the colours it gives ("#RRGGBB" or "RRGGBB"), its name; the colours read. Lines
 * "key=value", ";" a note, keys in any case; an unknown key or a value that is not a colour is left out. */
u32 xo_theme_read(const u8 *file, u32 bytes, struct xo_theme *t);
/* The theme drawn from now on (0: Classique), copied; its picture forgotten. */
void xo_theme_use(const struct xo_theme *t);
u32 xo_theme_colour(u32 which);
u32 xo_theme_given(u32 which);
u32 xo_theme_value(u32 which);                          /* V1.53.0: the relief's, Classique's when not given. */
u32 xo_theme_value_given(u32 which);
u32 xo_theme_sets(void);                                /* How many times it changed: what is drawn, again. */
/* The background's picture (the caller's memory, the image's words: xo_paint_word), drawn stretched to the
 * screen; 0: none. */
void xo_theme_picture(const u32 *words, u32 width, u32 height);
const u32 *xo_theme_picture_of(u32 *width, u32 *height);

#endif
