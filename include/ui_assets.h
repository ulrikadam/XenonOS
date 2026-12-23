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
extern const struct xo_font xo_font_small, xo_font_body;
extern const struct xo_icons xo_icons_tiny;
/* V1.85.0: in APP\INTERFACE.DAT (kernel/ui_file.c); the body letters and the tiny pictograms until then. */
extern struct xo_font xo_font_title, xo_font_display;
extern struct xo_icons xo_icons_big, xo_icons_small, xo_icons_arc;
/* V1.85.0: the start-up screen's name ("XenonOS") in the kernel, at both sizes (kernel/bootanim.c). */
extern const struct xo_font xo_font_word_title, xo_font_word_display;
extern const short xo_sine[1024];      /* sin(2 pi i / 1024) x 16384. */

/* V1.85.0: where each moved font (font 1: a, b, c its width, height, baseline; at: glyphs, advance, slot,
 * box, offset) or set of pictograms (font 0: a, b its size and count; at: data, slot, box, offset) is in
 * APP\INTERFACE.DAT, and how many bytes or u32 each holds (count), the file's length and SHA-256 known too. */
struct xo_ui_place {
    u32 font;
    void *target;
    u32 a, b, c;
    u32 at[5];
    u32 count[5];
};
extern const struct xo_ui_place xo_ui_places[];
extern const u32 xo_ui_place_count, xo_ui_file_bytes;
extern const u8 xo_ui_file_sha256[32];
/* kernel/ui_file.c: the file read whole, in memory kept for good (4-byte aligned): 1 when it is the one this
 * kernel was built with, its letters and pictograms then in use; 0 and nothing changed otherwise. */
u32 xo_ui_assets_take(u8 *file, u32 bytes);
u32 xo_ui_assets_taken(void);

/* V1.86.0 (the user's "Changer toutes les petites images par de vraies"): the real objects of the cards
 * (scripts/make_objets.py), in APP\INTERFACE.DAT too. Each box: x | y << 8 | w << 16 | h << 24, the
 * object's ink in its square (XO_UI_CARD_SIZE on the cards, XO_UI_TILE_SIZE on the Arc's tiles, drawn for
 * a tile XO_UI_TILE_HEIGHT high). A card's points: R, G, B with no plastic, D what the plastic adds for
 * 128 of each colour, A; a tile's: R, G, B, A, made words as xo_paint_picture takes them once taken. */
#define XO_UI_CARD_SIZE 96u
#define XO_UI_TILE_SIZE 124u
#define XO_UI_TILE_HEIGHT 128u
struct xo_ui_object {
    u32 icon, card_at, card_box, tile_at, tile_box;
};
extern const struct xo_ui_object xo_ui_objects[];
extern const u32 xo_ui_object_count, xo_ui_card_words;
/* Memory for the cards' pictures in a theme's colour (xo_ui_card_words words, kept for good). */
void xo_ui_objects_room(u32 *room, u32 words);
/* The card's picture of `icon` with its plastic `accent` (0x00RRGGBB), its box in *box; 0 when there is
 * none (no file, no room, not a card's pictogram). Made again when the accent changes. */
const u32 *xo_ui_card_object(u32 icon, u32 accent, u32 *box);
/* The tile's picture of `icon` (the Arc), its box in *box (box may be 0); 0 when there is none. */
const u32 *xo_ui_tile_object(u32 icon, u32 *box);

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
