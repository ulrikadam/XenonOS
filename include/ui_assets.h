#ifndef XENONOS_UI_ASSETS_H
#define XENONOS_UI_ASSETS_H
#include "xenonos.h"

/* M124: the interface's letters and pictograms (scripts/make_ui_assets.py,
 * kernel/ui_assets.c, generated). Coverage in 16 levels, two pixels a byte,
 * high nibble first, each row padded to a whole byte. */
struct xo_font {
    u32 width, height;          /* Every glyph's box: drawn one point before the pen. */
    u32 baseline;               /* From the box's top. */
    const u8 *glyphs;           /* Each drawing's ink only, its rows padded to a whole byte. */
    const u8 *advance;          /* How far each moves the pen. */
    const u8 *slot;             /* V1.23.5: each sign's drawing (signs drawn alike share one). */
    const u8 *box;              /* V1.23.6: for each drawing, its ink in the box: left, top, width, height. */
    const u32 *offset;          /* V1.23.6: for each drawing, where its rows start in glyphs. */
};
struct xo_icons {
    u32 size, count;
    const u8 *data;             /* Each pictogram's ink only, its rows padded to a whole byte. */
    const u8 *slot;             /* M125: each pictogram's number at this size; 255: not at this size. */
    const u8 *box;              /* V1.23.6: for each, its ink in the square: left, top, width, height. */
    const u32 *offset;          /* V1.23.6: for each, where its rows start in data. */
};
extern const struct xo_font xo_font_small, xo_font_body, xo_font_title, xo_font_display;
extern const struct xo_icons xo_icons_big, xo_icons_small, xo_icons_tiny, xo_icons_arc;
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
    XO_ICON_MOUSE,
    XO_ICON_SUN,
    XO_ICON_PARTLY,
    XO_ICON_CLOUD,
    XO_ICON_RAIN,
    XO_ICON_SNOW,
    XO_ICON_STORM,
    XO_ICON_FOG,
    XO_ICON_COUNT
};

#endif
