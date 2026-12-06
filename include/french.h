#ifndef XENONOS_FRENCH_H
#define XENONOS_FRENCH_H
#include "xenonos.h"

/* M125: a line of the text screen (capitals, no accents) as French is
 * written, in Latin-1, for the drawing only (kernel/french.c). `sentence`:
 * 1 when the line starts a sentence (its first letter is then a capital).
 * Returns 1 when the line ends a sentence, for the next one. */
u32 xo_french_line(const char *in, char *out, u32 size, u32 sentence);
u32 xo_french_known(void);              /* Words in the table. */

#endif
