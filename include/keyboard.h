#ifndef XENONOS_KEYBOARD_H
#define XENONOS_KEYBOARD_H
#include "xenonos.h"

/* A keyboard drawn on the screen and driven with the pad, to type a short
 * text of printable ASCII characters: the Wi-Fi password (docs/WIFI.md).
 * The text is shown while it is typed, on this screen only: the page is not
 * copied to the network log, and the kernel refuses to send a private
 * screen to the PC (kernel/main.c). Only text and decisions here: no
 * hardware.
 */
#define XO_KEYBOARD_MAX 63u             /* The longest WPA2 passphrase. */
#define XO_KB_UP 0x001u
#define XO_KB_DOWN 0x002u
#define XO_KB_LEFT 0x004u
#define XO_KB_RIGHT 0x008u
#define XO_KB_ADD 0x010u                /* Adds the selected character. */
#define XO_KB_ERASE 0x020u              /* Removes the last one. */
#define XO_KB_PAGE 0x040u               /* Small letters, capitals, signs. */
#define XO_KB_DONE 0x080u
#define XO_KB_CANCEL 0x100u
#define XO_KB_LAYOUT 0x200u              /* The next USB keyboard layout. */

enum { XO_KEYBOARD_TYPING, XO_KEYBOARD_DONE, XO_KEYBOARD_CANCELLED };

/* Draws the keyboard, empty. `minimum` characters are needed to finish. */
void xo_keyboard_open(const char *title, u32 minimum);
/* One or several XO_KB_ keys newly pressed. Returns XO_KEYBOARD_... */
u32 xo_keyboard_input(u32 keys);
/* A character typed on a USB keyboard: added as if chosen on the screen.
 * Anything but printable ASCII is ignored, unless accents were allowed:
 * then every character the font draws is taken. Returns XO_KEYBOARD_TYPING. */
u32 xo_keyboard_type(u32 character);
/* Accented letters allowed or not; xo_keyboard_open forbids them (a Wi-Fi
 * password has none). */
void xo_keyboard_accents(u32 allowed);
/* Copies the text (not zero-terminated) and returns its length; 0 when
 * `out` is null or too small. */
u32 xo_keyboard_text(u8 *out, u32 capacity);
u32 xo_keyboard_length(void);
/* Erases the text from kernel memory. The screen is the caller's to redraw. */
void xo_keyboard_close(void);

#endif
