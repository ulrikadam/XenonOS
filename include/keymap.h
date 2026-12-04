#ifndef XENONOS_KEYMAP_H
#define XENONOS_KEYMAP_H
#include "xenonos.h"

/* Keys that are not characters. XO_KEY_LAYOUT is F2: the next layout. */
enum { XO_KEY_ENTER = 0x100, XO_KEY_ESCAPE, XO_KEY_BACKSPACE, XO_KEY_UP_ARROW, XO_KEY_DOWN_ARROW,
       XO_KEY_LEFT, XO_KEY_RIGHT, XO_KEY_LAYOUT };
/* "Dead" accent keys: XO_KEY_DEAD + 1 (grave), 2 (acute), 3 (circumflex),
 * 4 (tilde), 5 (diaeresis). They wait for the letter that follows. */
#define XO_KEY_DEAD 0x200u

/* The keyboards known (docs/USB.md): France, Belgium, United States,
 * United Kingdom, Germany, Spain, Italy. France when nothing was chosen;
 * the choice lasts until the console is switched off. */
#define XO_KEYMAP_LAYOUTS 7u
void xo_keymap_select(u32 layout);
u32 xo_keymap_selected(void);
const char *xo_keymap_name(u32 layout);

/* What a key gives on the chosen keyboard: a character code (ISO 8859-1),
 * one of the XO_KEY_* above, a dead accent, or 0 for a key that gives
 * nothing. `usage` is the key's number in a keyboard report; `modifiers`
 * its first byte (bits 1 and 5: Shift; bit 6: AltGr); caps_lock: 1 when
 * locked. */
u32 xo_keymap(u32 usage, u32 modifiers, u32 caps_lock);

/* The letter `character` under a dead accent, 0 when there is none; with a
 * space, the accent alone. */
u32 xo_keymap_compose(u32 dead, u32 character);
/* Follows the dead accents from one key to the next: `pending` is the
 * caller's memory of the accent waiting (0 at first), `key` what xo_keymap
 * gave. Returns how many characters to type, 0 to 2, put in `out`. */
u32 xo_keymap_type(u32 *pending, u32 key, u32 *out);

/* A key kept down types again: after 450 ms, then 11 times a second. */
#define XO_KEY_REPEAT_DELAY_MS 450u
#define XO_KEY_REPEAT_PERIOD_MS 90u
struct xo_key_repeat { u32 usage, next_ms; };
/* `held`: the key kept down, 0 for none. Returns 1 each time it is due. */
u32 xo_key_repeat(struct xo_key_repeat *, u32 held, u32 now_ms);

#endif
