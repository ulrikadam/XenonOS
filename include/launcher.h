#ifndef XENONOS_LAUNCHER_H
#define XENONOS_LAUNCHER_H
#include "xenonos.h"

/* Graphical main menu (docs/LANCEUR.md). Drawing only, through xo_gfx_*:
 * the caller opens the pixel image first and presents it afterwards. */
#define XO_LAUNCHER_ROWS 3u             /* Tiles in a column. */
#define XO_LAUNCHER_TEXT 80u            /* Longest status or notice kept, with its end. */

/* Draws what changed since the last call: everything the first time, then
 * only the two tiles of a move, the bar when `status` changed, the strip
 * when `notice` changed. Returns 1 when something was drawn. Does nothing
 * (0) outside the pixel image or for a selection that does not exist. */
u32 xo_launcher_show(u32 width, u32 height, u32 selection, const char *status, const char *notice);
/* The system panel, drawn over whatever the image holds: a framed box in
 * the middle with a title, two lines of information and the choices, one
 * of them marked. `choices` is at most XO_PANEL_CHOICES texts. */
#define XO_PANEL_CHOICES 4u
void xo_launcher_panel(u32 width, u32 height, const char *line1, const char *line2,
                       const char *const *choices, u32 count, u32 chosen);

/* The image was used for something else: the next call draws everything. */
void xo_launcher_forget(void);

#endif
