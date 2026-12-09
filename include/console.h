#ifndef XENONOS_CONSOLE_H
#define XENONOS_CONSOLE_H
#include "video.h"

#define XO_CONSOLE_MAX_COLS 128u
#define XO_CONSOLE_MAX_ROWS 64u

/* Palette indexes for xo_console_color and xo_console_status. */
enum { XO_WHITE, XO_TITLE, XO_GREEN, XO_RED, XO_AMBER, XO_GREY, XO_COLOR_COUNT };

#define XO_BACKGROUND_NORMAL 0x28181000u   /* Dark blue (BGRA byte order). */
#define XO_BACKGROUND_CRASH  0x10105000u   /* Dark red. */

/* Clears the screen and starts an empty console. Returns 0 on success; on
 * failure nothing is written and every other call is ignored. May be called
 * again (crash screen): the previous contents are discarded. */
u32 xo_console_init(const struct xo_video_config *, volatile u32 *pixels,
                    u32 capacity_bytes, u32 background);
u32 xo_console_cols(void);
u32 xo_console_rows(void);              /* Scrolling rows; the status row is extra. */
void xo_console_color(u32 palette_index);
/* Full-screen pages: go back to the first cell, print the page, then blank
 * whatever is left of the previous contents. Unchanged cells are not redrawn. */
/* Every character of ordinary (scrolling) text is also given to `tap`, with
 * '\r' when the cursor is moved: this is how the log reaches the network.
 * Full-screen pages and the status row are not tapped. 0 removes the tap. */
void xo_console_tap(void (*tap)(char));
/* While held, text is recorded but not drawn (a program owns the pixels).
 * Releasing the hold repaints the whole screen from the recorded text. */
void xo_console_hold(u32 on);
void xo_console_home(void);
/* M125: counts the pages started with xo_console_home (include/view.h). */
u32 xo_console_generation(void);
/* Moves the cursor inside the scrolling area; ignored when out of range. */
void xo_console_goto(u32 row, u32 col);
void xo_console_clear_below(void);
void xo_console_putc(char);             /* '\n' starts a new line; long lines wrap. */
void xo_console_puts(const char *);
void xo_console_puts_most(const char *, u32 most);      /* V1.23.4: a program's text, no further than checked. */
void xo_console_hex(u32 value);         /* Always 8 digits. */
void xo_console_dec(u32 value);
/* Fixed last row, outside the scrolling area; truncated to the width. */
void xo_console_status(const char *text, u32 palette_index);
/* A page put aside whole, and back (a program that waits behind another,
 * docs/PROTECTION.md, step 7): every cell, the cursor and the colour. */
struct xo_console_kept {
    u8 text[XO_CONSOLE_MAX_ROWS][XO_CONSOLE_MAX_COLS];
    u8 attr[XO_CONSOLE_MAX_ROWS][XO_CONSOLE_MAX_COLS];
    u32 col, row, color;
};
void xo_console_keep(struct xo_console_kept *out);
/* The status row stays as it is now. Cells put back are drawn again, unless
 * the console is held. */
void xo_console_bring(const struct xo_console_kept *in);
/* Character | palette index << 8 of a scrolling cell; row == rows: status. */
u32 xo_console_peek(u32 row, u32 col);
/* Returns 1 once after pixels changed: the caller must flush the framebuffer. */
u32 xo_console_take_dirty(void);
/* Where the characters are on the image: the corner of the first one and
 * how many times the 6 x 9 cell is enlarged. Returns 0 before init. */
u32 xo_console_place(u32 *left, u32 *top, u32 *scale);

#endif
