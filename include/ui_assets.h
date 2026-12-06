#ifndef XENONOS_UI_ASSETS_H
#define XENONOS_UI_ASSETS_H
#include "xenonos.h"

/* M124: the interface's letters and pictograms (scripts/make_ui_assets.py,
 * kernel/ui_assets.c, generated). Coverage in 16 levels, two pixels a byte,
 * high nibble first, each row padded to a whole byte. */
struct xo_font {
    u32 width, height;          /* Every glyph's box: drawn one point before the pen. */
    u32 baseline;               /* From the box's top. */
    u32 glyph_bytes;
    const u8 *glyphs;           /* Latin-1 32..126 then 160..255. */
    const u8 *advance;          /* How far each moves the pen. */
};
struct xo_icons {
    u32 size, count, icon_bytes;
    const u8 *data;
    const u8 *slot;             /* M125: each pictogram's place in data; 255: not at this size. */
};
extern const struct xo_font xo_font_small, xo_font_body, xo_font_title;
extern const struct xo_icons xo_icons_big, xo_icons_small, xo_icons_tiny;
extern const short xo_sine[1024];      /* sin(2 pi i / 1024) x 16384. */

enum {
    XO_ICON_HOME,
    XO_ICON_GAMEPAD,
    XO_ICON_MUSIC,
    XO_ICON_IMAGE,
    XO_ICON_DISC,
    XO_ICON_FOLDER,
    XO_ICON_USB,
    XO_ICON_HARDDISK,
    XO_ICON_WIFI,
    XO_ICON_CABLE,
    XO_ICON_GLOBE,
    XO_ICON_DESKTOP,
    XO_ICON_SETTINGS,
    XO_ICON_SPARKLES,
    XO_ICON_VOLUME,
    XO_ICON_KEYBOARD,
    XO_ICON_TOOL,
    XO_ICON_CPU,
    XO_ICON_THERMOMETER,
    XO_ICON_MEMORY,
    XO_ICON_INFO,
    XO_ICON_POWER,
    XO_ICON_PROGRAMS,
    XO_ICON_PLAY,
    XO_ICON_FORGET,
    XO_ICON_ALERT,
    XO_ICON_NETWORK,
    XO_ICON_VIDEO,
    XO_ICON_PALETTE,
    XO_ICON_MOON,
    XO_ICON_FILE,
    XO_ICON_TEXT,
    XO_ICON_LOCK,
    XO_ICON_QUESTION,
    XO_ICON_CHECK,
    XO_ICON_LINK,
    XO_ICON_PAUSE,
    XO_ICON_NEXT,
    XO_ICON_PREVIOUS,
    XO_ICON_COUNT
};

#endif
