#ifndef XENONOS_XE_INNER_H
#define XENONOS_XE_INNER_H
#include "xenonos.h"

/* What kernel/xe_edram.c and kernel/xe_draw.c need from kernel/xe.c: the
 * chip's registers, the commands being written, and libxenon's
 * Xe_pDebugSync. Nothing else may use them. */
u32 xo_xe_read(u32 reg);
void xo_xe_write(u32 reg, u32 value);
void xo_xe_put(u32 word);
u32 xo_xe_position(void);               /* Words written so far in the command buffer (libxenon's rb_secondary_wptr). */
u32 xo_xe_round_trip(void);             /* 0 when the number came back. */
/* How many times the processor was started from nothing: what a later step
 * did on an earlier start does not count for this one. */
u32 xo_xe_starts(void);

#endif
