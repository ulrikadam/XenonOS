#ifndef XENONOS_FILM_H
#define XENONOS_FILM_H
#include "xenonos.h"

/* V1.24.0 (the user's "Oui commence", 8 December 2026: the video by the
 * graphics chip, step 1; docs/LECTEUR-VIDEO.md): a film's picture, of its
 * own size, enlarged and smoothed by the chip into the image shown, as the
 * interface's background has been since V1.8.0. Here only what is pure:
 * numbers and a picture in memory, in the screen's layout (tiles of 32 x 32
 * points, xo_video_offset); nothing is sent to any device from this file.
 * A picture's point is a word as the screen keeps it: blue in the highest
 * byte, then green, then red. */
#define XO_FILM_BLOCK 64u                   /* The side of the card's three plain squares. */
#define XO_FILM_BAR 8u                      /* The width of the bar that moves. */
#define XO_FILM_WHITE 0xffffff00u

/* The largest part of a screen with the picture's shape (square points),
 * centred, of even sides: its width and height (0 for no picture). */
void xo_film_fit(u32 width, u32 height, u32 screen_width, u32 screen_height, u32 *shown_width, u32 *shown_height);
/* The four corners of that part as the chip's example takes them (twelve
 * numbers each, as bit patterns), carrying the whole picture; `shift`: moved
 * by half a point left and up, as the interface's own square. */
void xo_film_corners(u32 quad[48], u32 shown_width, u32 shown_height, u32 screen_width, u32 screen_height, u32 shift);
/* Where the middle of the picture's point (x, y) lands on the screen. */
void xo_film_place(u32 x, u32 y, u32 width, u32 height, u32 shown_width, u32 shown_height, u32 screen_width,
                   u32 screen_height, u32 *screen_x, u32 *screen_y);

/* The trial's card: a white line all around, a gradient (red to the right,
 * green downwards), three plain squares (red top left, green top right,
 * blue bottom middle) and three white points alone. */
u32 xo_film_card_point(u32 x, u32 y, u32 width, u32 height);
/* Square `which` (0 to 2): its colour, and its middle. */
u32 xo_film_block(u32 which, u32 width, u32 height, u32 *x, u32 *y);
/* White point `which` (0 to 2): where it is. */
void xo_film_dot(u32 which, u32 width, u32 height, u32 *x, u32 *y);
/* The whole card in `picture` (`pitch` points a row, a multiple of 32; the
 * rows below the picture, up to the next 32, are black). */
void xo_film_card(volatile u32 *picture, u32 width, u32 height, u32 pitch);
/* The bar, XO_FILM_BAR wide from column `at`, over the middle quarter of
 * the rows: white (on), or the card again (off). */
void xo_film_bar(volatile u32 *picture, u32 width, u32 height, u32 pitch, u32 at, u32 on);

#endif
