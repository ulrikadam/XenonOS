#ifndef XENONOS_SHELL_H
#define XENONOS_SHELL_H
#include "paint.h"

/* M124: the interface (kernel/shell.c, docs/INTERFACE.md): the sections of
 * the main menu as cards, and every other page, over the animated
 * background the caller has drawn first. Drawing only: what the buttons do
 * is kernel/menu.c's, and the text screen underneath stays what the PC
 * reads. M125 (V1.0.0): every page in a window of its own (its description,
 * include/view.h, or its text screen written back in French), the buttons
 * drawn in their colours, a status bar with the date, the processor's load
 * and the memory in use, little notes that come and go (xo_shell_note), the
 * interface's colour, and the rest (the screen dimmed, a clock). */
struct xo_shell_status {
    char clock[8];                  /* "21:30", or empty. */
    char version[12];               /* "V1.0.0". */
    char date[24];                  /* "sam. 5 d\xe9" "c.", or empty (Latin-1). */
    u32 wifi, degrees;              /* Wi-Fi connected; the processor's temperature (0: not known). */
    u32 load, memory;               /* Percent; 0xff: not known. */
    u32 rest;                       /* 0 awake .. 256 fully rested (dimmed, the clock alone). */
    char notice[80];                /* The last message below the main menu, or empty: shown as a note. */
    u32 pointer, pointer_x, pointer_y;  /* V1.14.0: a mouse's pointer, and where (the canvas's points). */
    u32 keyboard, mouse, pads;          /* V1.34.0: a USB keyboard, a mouse, how many pads (0 to 4). */
};
enum { XO_SHELL_SECTIONS, XO_SHELL_PAGE };
#define XO_SHELL_SLIDE_MS 260u
#define XO_SHELL_GROW_MS 150u
#define XO_SHELL_FADE_MS 400u
#define XO_SHELL_NOTE_MS 3500u

/* Everything starts again: the next image fades in from the dark. */
void xo_shell_reset(void);
/* One image's face. `motion` 0: no movement, every change at once. */
void xo_shell_face(struct xo_canvas *c, u32 now_ms, u32 face, const struct xo_shell_status *s, u32 motion);
/* A little note at the bottom of the screen for a few seconds (Latin-1,
 * French as written), with a pictogram (XO_ICON_*). */
void xo_shell_note(const char *text, u32 icon, u32 now_ms);
/* 1 while something moves (a slide, a fade, a note): the caller draws
 * every image of the screen then, fewer otherwise. */
u32 xo_shell_moving(u32 now_ms, u32 motion);
/* The interface's colours (kernel/menu.c's XO_MENU_ACCENTS): the accent,
 * its light form. */
u32 xo_shell_accent(u32 which);
/* The last image going dark before the console switches off (`t` 0..256),
 * the logo's tile in its middle. */
void xo_shell_goodbye(struct xo_canvas *c, u32 t);
/* The text screen's page read as the drawing reads it, without a
 * description: 0 in columns, 1 a question, 2 a list (for the tests). */
u32 xo_shell_page_layout(void);
/* V1.27.0: the room a page's picture has beside its list or its text, on a screen of that size: a picture
 * given at most that big is shown whole, at its own size. */
void xo_shell_picture_room(u32 screen_width, u32 screen_height, u32 *width, u32 *height);
/* V1.14.0 (M144): what the last face drew at a point, for a mouse's click:
 * a section's name (its number), a card (its number in the section), a
 * row of a list (its number, and the chosen row's: 0xffffffff for none),
 * a button of the bottom bar (XO_BUTTON_*). 0 when nothing is there. */
enum { XO_SHELL_HIT_TAB = 1, XO_SHELL_HIT_CARD, XO_SHELL_HIT_ROW, XO_SHELL_HIT_KEY };
u32 xo_shell_hit(int x, int y, u32 *kind, u32 *index, u32 *chosen);

/* V1.18.0 (M150, the user's "il faut refaire tout le menu du bouton guide,
 * il a encore l'ancienne interface"): the guide button's panel, over the
 * image as it is (a program's, or the menu's), dimmed: a card in the
 * dialogs' style, XenonOS and the status (time, Wi-Fi, temperature), what
 * is open (a pictogram, a line above its name), one row a choice with its
 * pictogram (the chosen one in the accent's colours, the one that stops in
 * red), the buttons' help. Latin-1 texts, French as written. */
#define XO_SHELL_PANEL_CHOICES 6u
struct xo_shell_panel {
    u32 icon;                                   /* What is open: XO_ICON_MUSIC, XO_ICON_PROGRAMS. */
    char label[48];                             /* "En lecture \xb7 3 / 12", "Programme ouvert \xb7 fil 2". */
    char name[64];                              /* The song's or the program's name. */
    const char *choices[XO_SHELL_PANEL_CHOICES];
    u32 icons[XO_SHELL_PANEL_CHOICES];          /* One pictogram a choice. */
    u32 count, chosen, danger;                  /* The chosen row; the one in red (count: none). */
};
void xo_shell_panel(struct xo_canvas *c, const struct xo_shell_status *s, const struct xo_shell_panel *p);

#endif
