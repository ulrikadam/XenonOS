#include "launcher.h"
#include "gfx.h"
#include "menu.h"

/* The graphical face of the main menu (docs/LANCEUR.md): a bar at the top,
 * a grid of tiles, a strip at the bottom. Drawing only: the choice itself
 * and what each entry does stay in kernel/menu.c, whose text menu is still
 * kept up to date underneath (it is what the PC reads over the network).
 *
 * Tiles are laid out column by column, three to a column, so that "down"
 * goes through the entries in the order of the text menu and "right" jumps
 * a column (three entries).
 */
#define ROWS XO_LAUNCHER_ROWS
#define COLUMNS ((XO_MENU_ITEMS + ROWS - 1u) / ROWS)

#define BACK 0x000b1026u
#define BAR 0x00141c3au
#define TILE 0x001e2a52u
#define CHOSEN 0x002f6fedu
#define EDGE 0x00ffffffu
#define ICON 0x009fb4e8u
#define LABEL 0x00d0d8f0u
#define NOTICE 0x00ffc857u
#define HINT 0x008090b0u

/* Same order as the text menu. Accents are ISO 8859-1 codes. */
static const char *const labels[XO_MENU_ITEMS] = {
    "Manette", "Informations", "Ecran d'erreur", "Cl\xe9 USB", "Disque", "Disque dur", "Son",
    "Module wifi", "R\xe9seaux wifi", "Clavier", "Oublier r\xe9seaux", "Coeurs", "Eteindre"
};

/* One byte per row, leftmost point in the high bit. */
static const u8 icons[XO_MENU_ITEMS][8] = {
    {0x00, 0x7e, 0xdb, 0xff, 0xff, 0xe7, 0xc3, 0x00},     /* Pad. */
    {0x18, 0x18, 0x00, 0x38, 0x18, 0x18, 0x3c, 0x00},     /* i */
    {0x18, 0x3c, 0x24, 0x66, 0x66, 0xff, 0xe7, 0xff},     /* Warning. */
    {0x3c, 0x24, 0x3c, 0x7e, 0x7e, 0x7e, 0x7e, 0x3c},     /* USB key. */
    {0x3c, 0x7e, 0xff, 0xe7, 0xe7, 0xff, 0x7e, 0x3c},     /* Disc. */
    {0x7e, 0x81, 0x81, 0x81, 0xff, 0x85, 0x81, 0x7e},     /* Hard disk. */
    {0x0f, 0x09, 0x09, 0x09, 0x79, 0xfb, 0x73, 0x00},     /* Note. */
    {0x5a, 0xff, 0x42, 0xdb, 0xdb, 0x42, 0xff, 0x5a},     /* Chip. */
    {0x7e, 0x81, 0x3c, 0x42, 0x18, 0x24, 0x18, 0x00},     /* Waves. */
    {0x00, 0xff, 0xab, 0xd5, 0xab, 0xbd, 0xff, 0x00},     /* Keyboard. */
    {0x3c, 0xff, 0x7e, 0x5a, 0x5a, 0x5a, 0x7e, 0x00},     /* Bin. */
    {0xdb, 0xdb, 0xdb, 0x00, 0xdb, 0xdb, 0xdb, 0x00},     /* Six threads. */
    {0x18, 0x5a, 0xdb, 0x99, 0x81, 0xc3, 0x7e, 0x3c}      /* Power. */
};

static struct {
    u32 width, height;                      /* 0: nothing drawn yet. */
    u32 selection;
    char status[XO_LAUNCHER_TEXT], notice[XO_LAUNCHER_TEXT];
} shown;

static struct {
    u32 scale, margin, gap, bar, strip, tile_width, tile_height, top;
} at;

static u32 length(const char *text) {
    u32 n = 0;
    while (text[n]) ++n;
    return n;
}

static u32 same(const char *a, const char *b) {
    for (u32 i = 0;; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
}

/* Copies what fits and reports whether it differs from what was shown. */
static u32 keep(char *to, const char *from) {
    char text[XO_LAUNCHER_TEXT];
    u32 n = 0;
    for (; from && from[n] && n < XO_LAUNCHER_TEXT - 1u; ++n) text[n] = from[n];
    text[n] = 0;
    if (same(to, text)) return 0;
    for (u32 i = 0; i <= n; ++i) to[i] = text[i];
    return 1;
}

static void layout(u32 width, u32 height) {
    at.scale = width >= 1920u ? 3u : width >= 1280u ? 2u : 1u;
    at.margin = width / 32u;
    at.gap = width / 64u;
    at.bar = XO_CELL_HEIGHT * at.scale * 3u;
    at.strip = XO_CELL_HEIGHT * at.scale * 4u;
    at.tile_width = (width - 2u * at.margin - (COLUMNS - 1u) * at.gap) / COLUMNS;
    at.top = at.bar + at.gap;
    at.tile_height = (height - at.strip - at.gap - at.top - (ROWS - 1u) * at.gap) / ROWS;
}

/* Text cut to the width it is given, so that nothing leaves its place. */
static void text(u32 x, u32 y, u32 room, u32 rgb, u32 background, const char *words) {
    char cut[XO_LAUNCHER_TEXT];
    u32 limit = room / (XO_CELL_WIDTH * at.scale), n = 0;
    for (; words[n] && n < limit && n < XO_LAUNCHER_TEXT - 1u; ++n) cut[n] = words[n];
    cut[n] = 0;
    xo_gfx_text(x, y, at.scale, rgb, background, cut);
}

static void tile(u32 index, u32 chosen) {
    u32 x = at.margin + (index / ROWS) * (at.tile_width + at.gap);
    u32 y = at.top + (index % ROWS) * (at.tile_height + at.gap);
    u32 inside = chosen ? CHOSEN : TILE, edge = 2u * at.scale;
    if (chosen) xo_gfx_fill(x, y, at.tile_width, at.tile_height, EDGE);
    xo_gfx_fill(x + (chosen ? edge : 0), y + (chosen ? edge : 0), at.tile_width - (chosen ? 2u * edge : 0),
                at.tile_height - (chosen ? 2u * edge : 0), inside);
    /* The icon: eight by eight points, each a square; runs of points on a
     * row are drawn in one piece. */
    u32 point = 5u * at.scale, letters = XO_CELL_HEIGHT * at.scale;
    u32 icon_y = y + (at.tile_height - 8u * point - letters - 2u * edge) / 2u;
    u32 icon_x = x + (at.tile_width - 8u * point) / 2u;
    for (u32 row = 0; row < 8u; ++row) {
        u32 bits = icons[index][row];
        for (u32 column = 0; column < 8u;) {
            if (!(bits & (0x80u >> column))) {
                ++column;
                continue;
            }
            u32 run = 1;
            while (column + run < 8u && (bits & (0x80u >> (column + run)))) ++run;
            xo_gfx_fill(icon_x + column * point, icon_y + row * point, run * point, point, chosen ? EDGE : ICON);
            column += run;
        }
    }
    u32 room = at.tile_width - 2u * edge, wide = length(labels[index]) * XO_CELL_WIDTH * at.scale;
    u32 label_x = wide < room ? x + (at.tile_width - wide) / 2u : x + edge;
    text(label_x, icon_y + 8u * point + 2u * edge, room, chosen ? EDGE : LABEL, inside, labels[index]);
}

static void bar(u32 width) {
    u32 y = (at.bar - XO_CELL_HEIGHT * at.scale) / 2u;
    xo_gfx_fill(0, 0, width, at.bar, BAR);
    text(at.margin, y, width / 2u - at.margin, EDGE, BAR, "XenonOS");
    u32 wide = length(shown.status) * XO_CELL_WIDTH * at.scale, room = width / 2u - at.margin;
    text(wide < room ? width - at.margin - wide : width / 2u, y, room, LABEL, BAR, shown.status);
}

static void strip(u32 width, u32 height) {
    u32 y = height - at.strip, line = XO_CELL_HEIGHT * at.scale;
    xo_gfx_fill(0, y, width, at.strip, BAR);
    text(at.margin, y + line / 2u, width - 2u * at.margin, NOTICE, BAR, shown.notice);
    text(at.margin, y + 2u * line + line / 2u, width - 2u * at.margin, HINT, BAR,
         "Croix : choisir     A : ouvrir");
}

u32 xo_launcher_show(u32 width, u32 height, u32 selection, const char *status, const char *notice) {
    if (!xo_gfx_active() || width < 320u || height < 240u || selection >= XO_MENU_ITEMS) return 0;
    if (shown.width != width || shown.height != height) {
        /* First time, or another image: everything. */
        layout(width, height);
        shown.width = width;
        shown.height = height;
        shown.selection = selection;
        keep(shown.status, status);
        keep(shown.notice, notice);
        xo_gfx_clear(BACK);
        bar(width);
        for (u32 i = 0; i < XO_MENU_ITEMS; ++i) tile(i, i == selection);
        strip(width, height);
        return 1;
    }
    u32 drawn = 0;
    if (selection != shown.selection) {
        tile(shown.selection, 0);
        tile(selection, 1);
        shown.selection = selection;
        drawn = 1;
    }
    if (keep(shown.status, status)) {
        bar(width);
        drawn = 1;
    }
    if (keep(shown.notice, notice)) {
        strip(width, height);
        drawn = 1;
    }
    return drawn;
}

void xo_launcher_panel(u32 width, u32 height, const char *line1, const char *line2,
                       const char *const *choices, u32 count, u32 chosen) {
    if (!xo_gfx_active() || width < 320u || height < 240u || !choices || !count) return;
    if (count > XO_PANEL_CHOICES) count = XO_PANEL_CHOICES;
    layout(width, height);
    u32 line = XO_CELL_HEIGHT * at.scale, edge = 2u * at.scale, pad = 2u * line;
    u32 box_width = width / 2u, box_height = (7u + 2u * count) * line + 2u * pad;
    if (box_height > height) box_height = height;
    u32 x = (width - box_width) / 2u, y = (height - box_height) / 2u, room = box_width - 2u * pad;
    xo_gfx_fill(x, y, box_width, box_height, EDGE);
    xo_gfx_fill(x + edge, y + edge, box_width - 2u * edge, box_height - 2u * edge, BAR);
    u32 row = y + pad;
    text(x + pad, row, room, EDGE, BAR, "XenonOS");
    row += 2u * line;
    if (line1) text(x + pad, row, room, LABEL, BAR, line1);
    row += line + line / 2u;
    if (line2) text(x + pad, row, room, LABEL, BAR, line2);
    row += 2u * line;
    for (u32 i = 0; i < count; ++i, row += 2u * line) {
        u32 back = i == chosen ? CHOSEN : TILE;
        xo_gfx_fill(x + pad, row, room, line + line / 2u, back);
        text(x + pad + line, row + line / 4u, room - line, i == chosen ? EDGE : LABEL, back, choices[i]);
    }
    text(x + pad, row + line / 2u, room, HINT, BAR, "A : valider     B : fermer");
}

void xo_launcher_forget(void) { shown.width = shown.height = 0; }
