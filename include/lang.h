#ifndef XENONOS_LANG_H
#define XENONOS_LANG_H
#include "xenonos.h"

/* V1.51.0 (the user's "donne moi ton plan pour la traduction de tout l'OS dans d'autres langues", then "Oui,
 * commence"): the interface in another language. French stays the language of the code, of the text screen
 * (what the PC, the tests and the remote trials read) and of the journal; each French text DRAWN is looked for
 * in the chosen language's file (APP\Langues\EN.TXT on the key, Latin-1, docs/LANGUES.md) and drawn translated,
 * or as it is when the file does not have it: never a hole.
 *
 * The file: a line "French text=its translation"; "#" stands for a number in both ("# jeux=# games"); a line
 * starting with ";" is a note; "@nom=English" gives the language's own name, on the first line. A text that is not
 * found whole is tried with its numbers taken out, then piece by piece between its " · ", then (V1.51.2) by the
 * texts with one '*' anywhere, a hole for a name or a size ("Taille : *", "Lancer * ?"). */
#define XO_LANG_LINE 112u               /* The longest text translated (a view's line). */

/* The language: the file's bytes (the caller's memory, `bytes` + 1 at least: its lines are cut where they are and
 * a zero added) and its slots (a power of two, 16 or more, the caller's: twice its lines at least); 0 bytes: French
 * again. The number of texts it gives. */
u32 xo_lang_set(u8 *file, u32 bytes, u32 *slots, u32 slot_count);
u32 xo_lang_sets(void);                 /* How many times it was set: a page read before, read again. */
/* V1.51.2 (the user's "Oui, ajoute-les"): English behind the language chosen (its file read the same way, after
 * xo_lang_set, which forgets it): a text the language does not have is drawn in English, then in French. */
u32 xo_lang_set_back(u8 *file, u32 bytes, u32 *slots, u32 slot_count);
/* `french` translated (the file's text, or one of a few rooms of the module for a text with numbers or pieces:
 * use it before asking for another), or `french` itself. */
const char *xo_lang(const char *french);
/* The same, copied to `out` (always ended); its length. */
u32 xo_lang_copy(char *out, u32 room, const char *french);
/* For the tests: told each text drawn that the file does not have (0 on the console). */
extern void (*xo_lang_missed)(const char *french);

#endif
