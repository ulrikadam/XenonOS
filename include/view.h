#ifndef XENONOS_VIEW_H
#define XENONOS_VIEW_H
#include "xenonos.h"
#include "ui_assets.h"

/* M125: a page described for the drawing (kernel/view.c, kernel/shell.c),
 * in French as it is written (Latin-1). A page writes its text screen first
 * (what the PC reads, what the tests and the remote trials look at), then
 * describes itself here; the description holds while the text screen shows
 * that page (xo_console_generation). A page without one is drawn from its
 * text screen, its words written back in French (kernel/french.c). Drawing
 * only: nothing here acts. */
enum { XO_VIEW_NONE, XO_VIEW_LIST, XO_VIEW_TEXT, XO_VIEW_DIALOG, XO_VIEW_INFO, XO_VIEW_KEYBOARD };
enum { XO_BUTTON_A, XO_BUTTON_B, XO_BUTTON_X, XO_BUTTON_Y, XO_BUTTON_LB, XO_BUTTON_RB, XO_BUTTON_START,
       XO_BUTTON_BACK, XO_BUTTON_CROSS, XO_BUTTON_GUIDE, XO_BUTTONS };
/* A line's look. */
enum { XO_TONE_NORMAL, XO_TONE_DIM, XO_TONE_ALERT, XO_TONE_GOOD, XO_TONE_STRONG };
#define XO_VIEW_ROWS 16u
#define XO_VIEW_LINES 24u
#define XO_VIEW_GAUGES 6u
#define XO_VIEW_KEYS 6u
#define XO_VIEW_LINE_BYTES 112u
#define XO_VIEW_CHOSEN 1u               /* A row's flags. */
#define XO_VIEW_DIM 2u
#define XO_VIEW_POINTED 4u              /* V1.77.0: a tab the cursor is on. */
#define XO_VIEW_TABS 8u                 /* V1.77.0: the tabs shown beside a list in tiles. */
/* V1.80.0: a tile's own picture (a game's), as the layout "arc" draws its tiles at 720 lines: these points,
 * 0x00RRGGBB, the corners' transparency in the top byte (kernel/games.c xo_games_cover). */
#define XO_VIEW_TILE_W 190u
#define XO_VIEW_TILE_H 102u
enum { XO_VIEW_PICTURE_NONE, XO_VIEW_PICTURE_WAITING, XO_VIEW_PICTURE_SHOWN, XO_VIEW_PICTURE_MISSING };

struct xo_view_row {
    u32 icon, flags;
    char label[64], detail[32];
};
struct xo_view_line {
    u32 tone;
    char text[XO_VIEW_LINE_BYTES];
};
struct xo_view_gauge {
    u32 value, most, alert;
    char label[40], text[32];
};
struct xo_view_key {
    u32 button;
    char label[32];
};
struct xo_view {
    u32 kind, generation, icon;
    char title[72], place[112];         /* The title; a path or a subtitle under it. */
    u32 rows, first, total, more;       /* A list: its rows, the first's number, how many in all (0: not known). */
    struct xo_view_row row[XO_VIEW_ROWS];
    u32 lines;
    struct xo_view_line line[XO_VIEW_LINES];
    u32 gauges;
    struct xo_view_gauge gauge[XO_VIEW_GAUGES];
    u32 keys;
    struct xo_view_key key[XO_VIEW_KEYS];
    char empty[64];                     /* What an empty list says. */
    /* V1.27.0: a picture beside the list or the text (a game's): its points (0x00RRGGBB, top row first),
     * its size, and its state (XO_VIEW_PICTURE_*; NONE: no room is kept for it). */
    const u32 *picture;
    u32 picture_width, picture_height, picture_state;
    /* V1.50.0 (the user's "améliore l'affichage des fiches ROM et pour les favoris aussi, et affiche de quelle
     * console elles viennent"): under a game's picture, the console it comes from: its logo (as the cards' logos:
     * 0x00RRGGBB, its clear part in the top byte; 0: none) and its name; whether the game is a favourite. Beside
     * the picture, a text's rows are the game's facts, drawn as a table: `detail` the fact's name ("Genre"),
     * `label` its value. */
    const u32 *badge_logo;
    u32 badge_width, badge_height, badge_favorite;
    char badge[XO_VIEW_LINE_BYTES];
    /* V1.77.0 (the draft "Arc", its pages "en grille avec leurs onglets"): a list that a layout may show as tiles,
     * `grid` across (0: rows only), and the tabs beside it: the lists one may go to from this one (a console's
     * games: the favourites and every console), the one shown XO_VIEW_CHOSEN, the one the cursor is on (when it is
     * among the tabs) XO_VIEW_POINTED; `detail`: how many it holds. */
    u32 grid, tabs;
    struct xo_view_row tab[XO_VIEW_TABS];
    /* V1.80.0 (the user's "dans les rom toutes les petites cards sont des images génériques"): a row's own picture,
     * XO_VIEW_TILE_W x XO_VIEW_TILE_H (0: the layout draws one from its name). */
    const u32 *tile[XO_VIEW_ROWS];
};

/* A new description for the page the text screen now shows. */
void xo_view_begin(u32 kind, u32 icon, const char *title);
void xo_view_place(const char *text);
void xo_view_row(u32 icon, const char *label, const char *detail, u32 flags);
void xo_view_scroll(u32 first, u32 total, u32 more);
void xo_view_grid(u32 across);                                  /* V1.77.0. */
void xo_view_tab(const char *label, const char *detail, u32 flags);
void xo_view_tile(const u32 *points);   /* V1.80.0: the last row's own picture. */
void xo_view_line(const char *text, u32 tone);
void xo_view_gauge(const char *label, u32 value, u32 most, const char *text, u32 alert);
void xo_view_key(u32 button, const char *label);
/* V1.34.0: a key of several buttons ("LB RB : Page"): XO_VIEW_BUTTONS and a mask of 1 << XO_BUTTON_*. */
#define XO_VIEW_BUTTONS 0x80000000u
void xo_view_empty(const char *text);
/* V1.27.0: the picture beside (its points must stay until the page changes; 0 with WAITING or MISSING). */
void xo_view_picture(const u32 *points, u32 width, u32 height, u32 state);
/* V1.50.0: under the picture, where the game comes from (the logo's points must stay until the page changes). */
void xo_view_badge(const u32 *logo, u32 width, u32 height, const char *text, u32 favorite);
/* The buttons of a line of the text screen ("A : OUVRIR     B : RETOUR"),
 * their words in French. Pieces that are not a button and its words are
 * left out. */
void xo_view_keys_text(const char *line);
/* The description, or 0 when the text screen no longer shows its page. */
const struct xo_view *xo_view_now(void);
/* Forgotten at once, every text in it wiped. */
void xo_view_drop(void);

#endif
