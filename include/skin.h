#ifndef XENONOS_SKIN_H
#define XENONOS_SKIN_H
#include "xenonos.h"

/* The console's text drawn in the look of the launcher, through xo_gfx_*:
 * the caller opens the pixel image first and presents it afterwards. */

/* Redraws the rows of the text screen that changed since the last call
 * (all of them the first time). Returns 1 when something was drawn. */
u32 xo_skin_show(u32 width, u32 height);
/* The image was used for something else: the next call draws everything. */
void xo_skin_forget(void);

#endif
