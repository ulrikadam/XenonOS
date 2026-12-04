#include "skin.h"
#include "console.h"
#include "gfx.h"

/* The text pages in the look of the launcher (docs/LANCEUR.md).
 *
 * Every page of the kernel is written as text on the console: the file
 * browser, the Wi-Fi pages, the keyboard, the tests, the text of a
 * program. Rather than rewrite each page, this module redraws the
 * console's characters, at the places the console gives them, with the
 * colours and bands of the launcher: a bar behind the two top rows (the
 * title), a strip behind the status row, a bright band behind the row
 * that starts with ">" (the choice). Drawing only: the text and what the
 * buttons do are untouched, and the text screen stays what the PC reads.
 *
 * Only the rows that changed since the last call are redrawn.
 */
#define BACK 0x000b1026u
#define BAR 0x00141c3au
#define CHOSEN 0x002f6fedu
#define EDGE 0x00ffffffu

/* Console palette index (white, title, green, red, amber, grey) to colour. */
static const u32 ink[XO_COLOR_COUNT] = {
    0x00e8ecf8u, 0x00ffc857u, 0x007fe08au, 0x00ff6b6bu, 0x00ffa640u, 0x008090b0u
};

static struct {
    u32 width, height;                      /* 0: nothing drawn yet. */
    unsigned short cell[XO_CONSOLE_MAX_ROWS][XO_CONSOLE_MAX_COLS];
} shown;

void xo_skin_forget(void) { shown.width = shown.height = 0; }

u32 xo_skin_show(u32 width, u32 height) {
    u32 left = 0, top = 0, scale = 0;
    u32 rows = xo_console_rows(), cols = xo_console_cols();
    if (!xo_gfx_active() || !rows || !cols || !xo_console_place(&left, &top, &scale)) return 0;
    u32 line = XO_CELL_HEIGHT * scale, wide = XO_CELL_WIDTH * scale, all = 0, drawn = 0;
    if (left + cols * wide > width || top + (rows + 1u) * line > height) return 0;
    if (shown.width != width || shown.height != height) {
        shown.width = width;
        shown.height = height;
        all = 1;
        xo_gfx_clear(BACK);
        xo_gfx_fill(0, 0, width, top + 2u * line, BAR);
        xo_gfx_fill(0, top + rows * line, width, height - (top + rows * line), BAR);
    }
    for (u32 row = 0; row <= rows; ++row) {             /* The status row is row `rows`. */
        u32 changed = all;
        for (u32 column = 0; column < cols; ++column) {
            u32 now = xo_console_peek(row, column) & 0xffffu;
            if (shown.cell[row][column] != now) {
                shown.cell[row][column] = (unsigned short)now;
                changed = 1;
            }
        }
        if (!changed) continue;
        drawn = 1;
        u32 edge = row < 2u || row == rows;             /* On the bar or on the strip. */
        u32 choice = !edge && (shown.cell[row][0] & 0xffu) == '>' && (shown.cell[row][1] & 0xffu) == ' ';
        u32 y = top + row * line, ground = edge ? BAR : choice ? CHOSEN : BACK;
        xo_gfx_fill(0, y, width, line, edge ? BAR : BACK);
        if (choice) xo_gfx_fill(left >= wide ? left - wide : 0, y, (cols + 2u) * wide, line, CHOSEN);
        for (u32 column = 0; column < cols; ++column) {
            u32 code = shown.cell[row][column] & 0xffu, colour = (shown.cell[row][column] >> 8) & 0xffu;
            if (code == ' ') continue;
            char text[2] = {(char)code, 0};
            u32 rgb = (choice || row == 0u) ? EDGE : ink[colour < XO_COLOR_COUNT ? colour : 0];
            xo_gfx_text(left + column * wide, y, scale, rgb, ground, text);
        }
    }
    return drawn;
}
