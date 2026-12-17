#ifndef XNES_REGION_H
#define XNES_REGION_H
#include "xenonos.h"
/* XNES 1.3: 1 when the game's file name says it is European ("(E)", "(Europe)", "(F)"...) and not also USA,
 * Japan or the world: it then runs at 50 pictures a second. */
u32 xnes_european(const char *name);
#endif
