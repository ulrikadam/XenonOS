#include "keyboard.h"
#include "console.h"
#include "keymap.h"
#include "video.h"

/* See include/keyboard.h. The kernel's font has capitals only: small
 * letters are drawn in white and capitals in the title colour, both in the
 * grid and in the text being typed. */
#define COLUMNS 13u
#define ROWS 3u
#define PAGES 3u

static const char *const layout[PAGES][ROWS] = {
    {"abcdefghijklm", "nopqrstuvwxyz", "0123456789 .-"},
    {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "0123456789 .-"},
    {"!\"#$%&'()*+,/", ":;<=>?@[\\]^_`", "{|}~         "},
};
static const char *const page_name[PAGES] = {"MINUSCULES", "MAJUSCULES", "SIGNES"};

static struct {
    const char *title;
    u32 minimum, length, page, row, column, refused, accents;
    u32 cursor;                     /* V1.8.0 (the user's request): where typing and erasing happen. */
    volatile u8 text[XO_KEYBOARD_MAX];
} kb;

/* A character at the cursor; the rest moves right. */
static u32 insert(u8 ch) {
    if (kb.length >= XO_KEYBOARD_MAX) return 0;
    for (u32 i = kb.length; i > kb.cursor; --i) kb.text[i] = kb.text[i - 1u];
    kb.text[kb.cursor++] = ch;
    kb.length++;
    return 1;
}

/* The character before the cursor; the rest moves left. */
static void erase(void) {
    if (!kb.cursor) return;
    for (u32 i = kb.cursor; i < kb.length; ++i) kb.text[i - 1u] = kb.text[i];
    kb.text[--kb.length] = 0;
    kb.cursor--;
}

static u32 color_of(char ch) {
    u8 code = (u8)ch;
    return ((ch >= 'A' && ch <= 'Z') || (code >= 0xc0u && code <= 0xdeu)) ? XO_TITLE : XO_WHITE;
}

static void draw(void) {
    xo_console_home();
    xo_console_color(XO_TITLE);
    xo_console_puts(kb.title ? kb.title : "SAISIE");
    xo_console_puts("\n\n");
    /* The text, at most 63 characters on one 64-column line, and the cursor,
     * '<', where the next character goes (V1.8.0: anywhere in the text). */
    for (u32 i = 0; i <= kb.length; ++i) {
        if (i == kb.cursor && (kb.length < XO_KEYBOARD_MAX || kb.cursor < kb.length)) {
            xo_console_color(XO_GREY);
            xo_console_putc('<');
        }
        if (i == kb.length) break;
        xo_console_color(color_of((char)kb.text[i]));
        xo_console_putc(kb.text[i] == ' ' ? '_' : (char)kb.text[i]);
    }
    xo_console_color(XO_GREY);
    xo_console_putc('\n');
    xo_console_dec(kb.length);
    xo_console_puts(kb.length > 1u ? " CARACTERES" : " CARACTERE");
    if (kb.refused) {
        xo_console_color(XO_AMBER);
        xo_console_puts(kb.refused == 1u ? "   IL EN FAUT AU MOINS " : "   PAS PLUS DE ");
        xo_console_dec(kb.refused == 1u ? kb.minimum : XO_KEYBOARD_MAX);
    }
    xo_console_puts("\n\n");
    for (u32 r = 0; r < ROWS; ++r) {
        for (u32 c = 0; c < COLUMNS; ++c) {
            char ch = layout[kb.page][r][c];
            u32 here = r == kb.row && c == kb.column;
            xo_console_color(here ? XO_GREEN : XO_GREY);
            xo_console_putc(here ? '[' : ' ');
            xo_console_color(color_of(ch));
            xo_console_putc(ch == ' ' && c == 10u && kb.page < 2u ? '_' : ch);
            xo_console_color(here ? XO_GREEN : XO_GREY);
            xo_console_putc(here ? ']' : ' ');
        }
        xo_console_putc('\n');
    }
    xo_console_color(XO_GREY);
    xo_console_putc('\n');
    xo_console_puts(page_name[kb.page]);
    xo_console_puts("\nMINUSCULES EN BLANC, MAJUSCULES EN COULEUR, _ = ESPACE\n\n");
    xo_console_puts("CROIX : CHOISIR   A : AJOUTER   X : EFFACER   Y : AUTRES SIGNES\n");
    xo_console_puts("LB / RB : DEPLACER LE CURSEUR   START : VALIDER   B : ANNULER\n\n");
    xo_console_puts("CLAVIER USB : ");
    xo_console_puts(xo_keymap_name(xo_keymap_selected()));
    xo_console_puts("   (F2 OU BACK : CHANGER)\n");
    xo_console_color(XO_WHITE);
    xo_console_clear_below();
}

void xo_keyboard_open(const char *title, u32 minimum) {
    xo_keyboard_close();
    kb.title = title;
    kb.accents = 0;
    kb.minimum = minimum > XO_KEYBOARD_MAX ? XO_KEYBOARD_MAX : minimum;
    draw();
}

void xo_keyboard_close(void) {
    for (u32 i = 0; i < XO_KEYBOARD_MAX; ++i) kb.text[i] = 0;
    kb.length = kb.page = kb.row = kb.column = kb.refused = kb.cursor = 0;
}

u32 xo_keyboard_length(void) { return kb.length; }

void xo_keyboard_look(struct xo_keyboard_look *out) {
    if (!out) return;
    out->title = kb.title ? kb.title : "SAISIE";
    for (u32 r = 0; r < ROWS; ++r) out->rows[r] = layout[kb.page][r];
    out->page_name = page_name[kb.page];
    out->layout_name = xo_keymap_name(xo_keymap_selected());
    out->page = kb.page;
    out->row = kb.row;
    out->column = kb.column;
    out->length = kb.length;
    out->minimum = kb.minimum;
    out->refused = kb.refused;
    out->cursor = kb.cursor;
}

void xo_keyboard_preset(const char *text) {
    for (u32 i = 0; text && text[i] && kb.length < XO_KEYBOARD_MAX; ++i) {
        u32 c = (u8)text[i];
        if (c >= 0x20u && c <= 0x7eu && xo_video_printable(c)) kb.text[kb.length++] = (u8)c;
    }
    kb.cursor = kb.length;
    draw();
}
void xo_keyboard_accents(u32 allowed) { kb.accents = allowed != 0; }

u32 xo_keyboard_text(u8 *out, u32 capacity) {
    if (!out || capacity < kb.length) return 0;
    for (u32 i = 0; i < kb.length; ++i) out[i] = kb.text[i];
    return kb.length;
}

u32 xo_keyboard_input(u32 keys) {
    if (!keys) return XO_KEYBOARD_TYPING;
    if (keys & XO_KB_CANCEL) return XO_KEYBOARD_CANCELLED;
    kb.refused = 0;
    if (keys & XO_KB_LAYOUT) {
        xo_keymap_select((xo_keymap_selected() + 1u) % XO_KEYMAP_LAYOUTS);
    } else if (keys & XO_KB_DONE) {
        if (kb.length >= kb.minimum) return XO_KEYBOARD_DONE;
        kb.refused = 1;
    } else if (keys & XO_KB_UP) {
        kb.row = (kb.row + ROWS - 1u) % ROWS;
    } else if (keys & XO_KB_DOWN) {
        kb.row = (kb.row + 1u) % ROWS;
    } else if (keys & XO_KB_LEFT) {
        kb.column = (kb.column + COLUMNS - 1u) % COLUMNS;
    } else if (keys & XO_KB_RIGHT) {
        kb.column = (kb.column + 1u) % COLUMNS;
    } else if (keys & XO_KB_PAGE) {
        kb.page = (kb.page + 1u) % PAGES;
    } else if (keys & XO_KB_CURSOR_LEFT) {
        if (kb.cursor) kb.cursor--;
    } else if (keys & XO_KB_CURSOR_RIGHT) {
        if (kb.cursor < kb.length) kb.cursor++;
    } else if (keys & XO_KB_ERASE) {
        erase();
    } else if (keys & XO_KB_ADD) {
        char ch = layout[kb.page][kb.row][kb.column];
        /* The blanks that only fill the last row of signs add nothing. */
        u32 filler = kb.page == 2u && kb.row == 2u && kb.column >= 4u;
        if (filler) {
        } else if (!insert((u8)ch)) {
            kb.refused = 2;
        }
    }
    draw();
    return XO_KEYBOARD_TYPING;
}

u32 xo_keyboard_type(u32 character) {
    if (character < 0x20u || character > 0xffu || !xo_video_printable(character)) return XO_KEYBOARD_TYPING;
    if (character > 0x7eu && !kb.accents) return XO_KEYBOARD_TYPING;
    kb.refused = 0;
    if (!insert((u8)character)) kb.refused = 2;
    draw();
    return XO_KEYBOARD_TYPING;
}
