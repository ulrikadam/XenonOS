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
};

/* A new description for the page the text screen now shows. */
void xo_view_begin(u32 kind, u32 icon, const char *title);
void xo_view_place(const char *text);
void xo_view_row(u32 icon, const char *label, const char *detail, u32 flags);
void xo_view_scroll(u32 first, u32 total, u32 more);
void xo_view_line(const char *text, u32 tone);
void xo_view_gauge(const char *label, u32 value, u32 most, const char *text, u32 alert);
void xo_view_key(u32 button, const char *label);
void xo_view_empty(const char *text);
/* The buttons of a line of the text screen ("A : OUVRIR     B : RETOUR"),
 * their words in French. Pieces that are not a button and its words are
 * left out. */
void xo_view_keys_text(const char *line);
/* The description, or 0 when the text screen no longer shows its page. */
const struct xo_view *xo_view_now(void);
/* Forgotten at once, every text in it wiped. */
void xo_view_drop(void);

#endif
