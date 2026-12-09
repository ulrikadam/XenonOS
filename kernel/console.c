#include "console.h"

/* Text console over the inherited framebuffer. Hardware independent: it only
 * writes pixels through xo_video_cell, inside a configuration that passed
 * xo_video_check. Not reentrant; the crash screen restarts it with init.
 */
static const u32 palette[XO_COLOR_COUNT] = {
    0xffffff00u, 0xe5c94b00u, 0x80d98000u, 0x5050ff00u, 0x40b0ff00u, 0xb0a09000u
};

static struct {
    struct xo_video_config video;
    volatile u32 *pixels;
    u32 ready, dirty;
    u32 cols, rows, scale, left, top;
    u32 col, row, color, background;
    u32 page;               /* Between home and clear_below: lines are blanked. */
    u32 hold;               /* Cells are recorded but not drawn. */
    u8 text[XO_CONSOLE_MAX_ROWS][XO_CONSOLE_MAX_COLS];
    u8 attr[XO_CONSOLE_MAX_ROWS][XO_CONSOLE_MAX_COLS];
} con;

static void (*tap)(char);

void xo_console_tap(void (*function)(char)) { tap = function; }

static void draw(u32 row, u32 col) {
    if (con.hold) return;
    xo_video_cell(&con.video, con.pixels,
                  con.left + col * XO_CELL_WIDTH * con.scale,
                  con.top + row * XO_CELL_HEIGHT * con.scale, con.scale,
                  (char)con.text[row][col], palette[con.attr[row][col]],
                  con.background);
    con.dirty = 1;
}

static void set(u32 row, u32 col, u8 ch, u8 attr) {
    if (con.text[row][col] == ch && (ch == ' ' || con.attr[row][col] == attr)) return;
    con.text[row][col] = ch;
    con.attr[row][col] = attr;
    draw(row, col);
}

u32 xo_console_init(const struct xo_video_config *c, volatile u32 *pixels,
                    u32 capacity_bytes, u32 background) {
    con.ready = 0;
    if (!pixels || xo_video_check(c, capacity_bytes)) return 1;
    con.video.base = c->base;
    con.video.width = c->width;
    con.video.height = c->height;
    con.video.pitch = c->pitch;
    con.video.bytes = c->bytes;
    con.pixels = pixels;
    con.scale = c->width >= 1280 ? 3u : c->width >= 640 ? 2u : 1u;
    /* Keep 5 % on each side free: televisions may crop the image edges. */
    u32 cols = (c->width * 9u / 10u) / (XO_CELL_WIDTH * con.scale);
    u32 rows = (c->height * 9u / 10u) / (XO_CELL_HEIGHT * con.scale);
    if (cols > XO_CONSOLE_MAX_COLS) cols = XO_CONSOLE_MAX_COLS;
    if (rows > XO_CONSOLE_MAX_ROWS) rows = XO_CONSOLE_MAX_ROWS;
    if (cols < 20 || rows < 4) return 2;
    con.cols = cols;
    con.rows = rows - 1u;                   /* Last row: status line. */
    con.left = (c->width - cols * XO_CELL_WIDTH * con.scale) / 2u;
    con.top = (c->height - rows * XO_CELL_HEIGHT * con.scale) / 2u;
    con.col = con.row = 0;
    con.color = XO_WHITE;
    con.page = con.hold = 0;
    con.background = background;
    for (u32 r = 0; r < XO_CONSOLE_MAX_ROWS; ++r)
        for (u32 k = 0; k < XO_CONSOLE_MAX_COLS; ++k) {
            con.text[r][k] = ' ';
            con.attr[r][k] = XO_WHITE;
        }
    xo_video_fill(&con.video, pixels, background);
    con.dirty = 1;
    con.ready = 1;
    return 0;
}

u32 xo_console_cols(void) { return con.ready ? con.cols : 0; }
u32 xo_console_rows(void) { return con.ready ? con.rows : 0; }

void xo_console_color(u32 index) {
    con.color = index < XO_COLOR_COUNT ? index : XO_WHITE;
}

void xo_console_hold(u32 on) {
    if (!con.ready || !con.hold == !on) return;
    con.hold = on ? 1u : 0u;
    if (on) return;
    xo_video_fill(&con.video, con.pixels, con.background);
    for (u32 r = 0; r <= con.rows; ++r)             /* Status row included. */
        for (u32 k = 0; k < con.cols; ++k)
            if (con.text[r][k] != ' ') draw(r, k);
    con.dirty = 1;
}

/* M125: how many pages were started; a page's drawn description holds while
 * this stays (include/view.h). */
static u32 generation;
u32 xo_console_generation(void) { return generation; }

void xo_console_home(void) {
    generation++;
    con.col = con.row = 0;
    con.color = XO_WHITE;
    con.page = 1;
}

void xo_console_goto(u32 row, u32 col) {
    if (!con.ready || row >= con.rows || col >= con.cols) return;
    con.row = row;
    con.col = col;
    con.page = 0;
    if (tap) tap('\r');                 /* A text rewritten in place is not a log line. */
}

void xo_console_clear_below(void) {
    if (!con.ready) return;
    for (u32 r = con.row; r < con.rows; ++r)
        for (u32 k = r == con.row ? con.col : 0; k < con.cols; ++k) set(r, k, ' ', XO_WHITE);
    con.page = 0;
}

static void newline(void) {
    /* While a page is being drawn, the end of each line loses its old text. */
    if (con.page)
        for (u32 k = con.col; k < con.cols; ++k) set(con.row, k, ' ', XO_WHITE);
    con.col = 0;
    if (con.row + 1u < con.rows) {
        con.row++;
        return;
    }
    /* Scroll: only cells whose contents change are redrawn. */
    for (u32 r = 0; r + 1u < con.rows; ++r)
        for (u32 k = 0; k < con.cols; ++k)
            set(r, k, con.text[r + 1u][k], con.attr[r + 1u][k]);
    for (u32 k = 0; k < con.cols; ++k) set(con.rows - 1u, k, ' ', XO_WHITE);
}

void xo_console_putc(char ch) {
    if (tap && !con.page) tap(ch);      /* Even without a display. */
    if (!con.ready) return;
    if (ch == '\n') {
        newline();
        return;
    }
    if (con.col >= con.cols) newline();
    if (!xo_video_printable((u8)ch)) ch = '?';
    set(con.row, con.col++, (u8)ch, (u8)con.color);
}

void xo_console_puts(const char *text) {
    if (!text) return;
    while (*text) xo_console_putc(*text++);
}

/* V1.23.4: a text of a program without rights: `most` bytes at most, whatever it holds by now. */
void xo_console_puts_most(const char *text, u32 most) {
    if (!text) return;
    for (u32 i = 0; i < most && text[i]; ++i) xo_console_putc(text[i]);
}

void xo_console_hex(u32 value) {
    for (u32 shift = 32; shift;) {
        shift -= 4;
        xo_console_putc("0123456789ABCDEF"[(value >> shift) & 15u]);
    }
}

void xo_console_dec(u32 value) {
    char digits[10];
    u32 count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (count) xo_console_putc(digits[--count]);
}

void xo_console_status(const char *text, u32 index) {
    if (!con.ready || !text) return;
    if (index >= XO_COLOR_COUNT) index = XO_WHITE;
    u32 end = 0;
    for (u32 k = 0; k < con.cols; ++k) {
        char ch = ' ';
        if (!end) {
            if (text[k]) ch = text[k];
            else end = 1;
        }
        if (!xo_video_printable((u8)ch)) ch = '?';
        set(con.rows, k, (u8)ch, (u8)index);
    }
}

void xo_console_keep(struct xo_console_kept *out) {
    for (u32 r = 0; r < XO_CONSOLE_MAX_ROWS; ++r)
        for (u32 k = 0; k < XO_CONSOLE_MAX_COLS; ++k) {
            out->text[r][k] = con.text[r][k];
            out->attr[r][k] = con.attr[r][k];
        }
    out->col = con.col;
    out->row = con.row;
    out->color = con.color;
}

void xo_console_bring(const struct xo_console_kept *in) {
    if (!con.ready) return;
    /* Only the cells on the screen are drawn; nothing ever lies beyond them. */
    for (u32 r = 0; r < con.rows; ++r)
        for (u32 k = 0; k < con.cols; ++k)
            set(r, k, in->text[r][k], in->attr[r][k] < XO_COLOR_COUNT ? in->attr[r][k] : (u8)XO_WHITE);
    con.col = in->col < con.cols ? in->col : 0;
    con.row = in->row < con.rows ? in->row : 0;
    con.color = in->color < XO_COLOR_COUNT ? in->color : XO_WHITE;
    con.page = 0;
}

u32 xo_console_peek(u32 row, u32 col) {
    if (!con.ready || row > con.rows || col >= con.cols) return 0;
    return con.text[row][col] | ((u32)con.attr[row][col] << 8);
}

u32 xo_console_take_dirty(void) {
    u32 dirty = con.dirty;
    con.dirty = 0;
    return dirty;
}

u32 xo_console_place(u32 *left, u32 *top, u32 *scale) {
    if (!con.ready || !left || !top || !scale) return 0;
    *left = con.left;
    *top = con.top;
    *scale = con.scale;
    return 1;
}
