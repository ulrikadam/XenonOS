#include "shell.h"
#include "lang.h"
#include "theme.h"
#include "ui_assets.h"
#include "paint.h"
#include "menu.h"
#include "console.h"
#include "view.h"
#include "french.h"
#include "keyboard.h"
#include "art.h"

/* M124 (the user's decision, 5 December 2026, "Oui, écris M124"): the
 * interface's faces. Sizes are those of a 1280 x 720 image, scaled to the
 * image's height; the letters and pictograms come at fixed sizes (smaller
 * ones below 720 lines). Every change the user makes moves (sections slide
 * in, the chosen card grows, a page fades in) unless `motion` is off.
 *
 * M125 (V1.0.0, "oui ok pour M125"): "pour tous les écrans secondaires ...
 * refaire le design intérieur, ça doit être vraiment comme un système propre
 * et fini". Every page now has the status bar, a heading with its
 * pictogram, a window with its content, and its buttons drawn in their
 * colours at the bottom. The content comes from the page's description
 * (include/view.h) or, for a page without one, from its text screen: its
 * words written back in French (kernel/french.c), its lines of buttons
 * drawn as buttons, its list as a list, a short question as a dialog, and
 * anything else (the Workshop's measures) in columns as on the text screen.
 * Drawing only. */
/* V1.52.0: the theme's (kernel/theme.c; Classique: these colours as they were). */
#define WHITE xo_theme_colour(XO_THEME_TEXT)
#define BRIGHT xo_theme_colour(XO_THEME_BRIGHT)
#define GREY xo_theme_colour(XO_THEME_DIM)
#define DARK xo_theme_colour(XO_THEME_DARK)
#define CARD xo_theme_colour(XO_THEME_CARD)
#define EDGE xo_theme_colour(XO_THEME_EDGE)
#define PILL xo_theme_colour(XO_THEME_PILL)
#define PANEL xo_theme_colour(XO_THEME_PANEL)
#define AMBER 0xffa640u
#define RED 0xff6b6bu
#define GREEN 0x7fe08au
#define GOLD 0xffc857u
#define NO_ICON 0xffffffffu

/* The interface's colours (Réglages, Couleur): the accent, its light form,
 * a chosen card, a chosen row. */
struct palette {
    u32 accent, light, card_on, chosen;
};
static const struct palette palettes[XO_MENU_ACCENTS] = {
    {0x8f7bffu, 0xb9b0ffu, 0x2f286eu, 0x4c3fc2u},       /* Violet, M124's. */
    {0x4f8bffu, 0xa9c6ffu, 0x1e3566u, 0x2f6fedu},       /* Bleu. */
    {0x3fcf8eu, 0xa6efcbu, 0x174a36u, 0x1f9461u},       /* Vert. */
    {0xff9f43u, 0xffd2a6u, 0x5a3416u, 0xc8691bu},       /* Orange. */
    {0xff6faeu, 0xffbdd9u, 0x5a1f3cu, 0xc93f80u},       /* Rose. */
};

/* Console palette index (white, title, green, red, amber, grey) to colour. */
static u32 ink(u32 colour) {
    return colour == 1u ? GOLD : colour == 2u ? GREEN : colour == 3u ? RED : colour == 4u ? AMBER : colour == 5u ? GREY : WHITE;
}

static u32 drawn_ms;                                    /* V1.54.1: the time of the face being drawn. */

/* V1.52.0: a theme's accent, else Réglages' colour; the section's, when the theme gives it (its light form, its
 * chosen card and row made from it, unless the theme gives them too). Classique: Réglages' colour as before. */
static struct palette themed;
static const struct palette *colours(void) {
    u32 a = xo_menu_accent(), s = xo_menu_section();
    const struct palette *base = &palettes[a < XO_MENU_ACCENTS ? a : 0u];
    u32 own = xo_theme_given(XO_THEME_ACCENT), section = s < 7u && xo_theme_given(XO_THEME_SECTION + s);
    if (!own && !section) return base;
    themed = *base;
    if (own) themed.accent = xo_theme_colour(XO_THEME_ACCENT);
    if (section) themed.accent = xo_theme_colour(XO_THEME_SECTION + s);
    u32 back = xo_theme_colour(XO_THEME_BOTTOM);
    themed.light = xo_theme_given(XO_THEME_ACCENT_LIGHT) && !section ? xo_theme_colour(XO_THEME_ACCENT_LIGHT)
                                                                       : xo_paint_mix(themed.accent, 0xffffffu, 110u);
    themed.card_on = xo_theme_given(XO_THEME_CARD_ON) && !section ? xo_theme_colour(XO_THEME_CARD_ON)
                                                                    : xo_paint_mix(back, themed.accent, 80u);
    themed.chosen = xo_theme_given(XO_THEME_CHOSEN) && !section ? xo_theme_colour(XO_THEME_CHOSEN)
                                                                  : xo_paint_mix(back, themed.accent, 140u);
    return &themed;
}

u32 xo_shell_accent(u32 which) { return palettes[which < XO_MENU_ACCENTS ? which : 0u].accent; }

static struct {
    u32 started, start_ms;                  /* The fade from the dark. */
    u32 section, slide_from, slide_ms, slide_dir;
    u32 selection, grow_ms, tile;                  /* V1.33.0: tile: the page's tile chosen. */
    u32 face, page_ms, page_title;
    u32 note_ms, note_icon, note_on;        /* The little note at the bottom. */
    char note[80];
    u32 notice;                             /* The last message below the menu, seen (its sum). */
} shell;

/* V1.66.0: the chosen card apart (include/shell.h). */
static struct {
    u32 on, valid, section, index;
    int x, y, size;
    /* V1.67.0: a page's chosen row too: the list as it was laid (its left, its width, its first row's top, a
     * row's height, the small letters or not). */
    u32 row, small;
    int list_x, list_w, list_y, row_h;
    u32 tile;                               /* V1.68.0: a tile of the home in tiles: `size` wide, `tall` high. */
    int tall;
} apart;

/* V1.14.0: what the last face drew where, for a mouse's click (xo_shell_hit). */
#define HITS 48u
static struct {
    u32 count;
    struct {
        int x, y, w, h;
        u32 kind, index, chosen;
    } hit[HITS];
} hits;
static u32 hits_width, hits_height;         /* V1.77.0: the size of the image the last face was drawn on. */

static void hit_add(int x, int y, int w, int h, u32 kind, u32 index, u32 chosen) {
    if (hits.count >= HITS || w <= 0 || h <= 0) return;
    hits.hit[hits.count].x = x;
    hits.hit[hits.count].y = y;
    hits.hit[hits.count].w = w;
    hits.hit[hits.count].h = h;
    hits.hit[hits.count].kind = kind;
    hits.hit[hits.count].index = index;
    hits.hit[hits.count].chosen = chosen;
    hits.count++;
}

u32 xo_shell_hit(int x, int y, u32 *kind, u32 *index, u32 *chosen) {
    for (u32 i = hits.count; i-- > 0;) {                     /* The last drawn is on top. */
        if (x < hits.hit[i].x || y < hits.hit[i].y || x >= hits.hit[i].x + hits.hit[i].w || y >= hits.hit[i].y + hits.hit[i].h)
            continue;
        if (kind) *kind = hits.hit[i].kind;
        if (index) *index = hits.hit[i].index;
        if (chosen) *chosen = hits.hit[i].chosen;
        /* V1.66.0: the face is not drawn again when the chosen card changes: which one it is, as it is now. */
        if (chosen && apart.on && hits.hit[i].kind == XO_SHELL_HIT_CARD) *chosen = xo_menu_selection();
        if (chosen && apart.on && hits.hit[i].kind == XO_SHELL_HIT_ROW) xo_shell_page_rest(chosen);     /* V1.67.0. */
        return 1;
    }
    return 0;
}

void xo_shell_reset(void) {
    hits.count = 0;
    shell.started = 0;
    shell.note_on = 0;
    shell.notice = 0;
}

/* 0..256 along a change that started at `since`, eased (fast, then slow). */
static u32 eased(u32 now, u32 since, u32 length, u32 motion) {
    if (!motion || now - since >= length) return 256u;
    u32 t = (now - since) * 256u / length;
    u32 back = 256u - t;
    return 256u - back * back * back / 65536u;
}

static int scaled(const struct xo_canvas *c, int v) { return v * (int)c->height / 720; }
static u32 faded(u32 alpha, u32 part) { return (alpha * part) >> 8; }

struct fonts {
    const struct xo_font *title, *body, *small;
    const struct xo_icons *icons, *marks, *tiny;
};

static void pick_fonts(const struct xo_canvas *c, struct fonts *f) {
    if (c->height >= 720u) {
        f->title = &xo_font_title;
        f->body = &xo_font_body;
        f->small = &xo_font_small;
        f->icons = &xo_icons_big;
        f->marks = &xo_icons_small;
    } else {
        f->title = &xo_font_body;
        f->body = &xo_font_small;
        f->small = &xo_font_small;
        f->icons = &xo_icons_small;
        f->marks = &xo_icons_tiny;
    }
    f->tiny = &xo_icons_tiny;
}

static u32 length_of(const char *text) {
    u32 n = 0;
    while (text && text[n]) n++;
    return n;
}

static void copy(char *out, u32 room, const char *text) {
    u32 n = 0;
    while (text && text[n] && n + 1u < room) {
        out[n] = text[n];
        n++;
    }
    out[n] = 0;
}

/* `value` in decimal at out[n]; the new length. */
static u32 put_number(char *out, u32 room, u32 n, u32 value) {
    char digits[11];
    u32 at = 10;
    digits[at] = 0;
    do {
        digits[--at] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (digits[at] && n + 1u < room) out[n++] = digits[at++];
    out[n] = 0;
    return n;
}

static u32 put_text(char *out, u32 room, u32 n, const char *text) {
    while (text && *text && n + 1u < room) out[n++] = *text++;
    out[n] = 0;
    return n;
}

/* The text cut to fit `room` points, with a "." when cut. */
static void fit(char *out, u32 size, const char *text, const struct xo_font *f, u32 room) {
    u32 n = 0;
    out[0] = 0;
    while (text && text[n] && n + 1u < size) {
        out[n] = text[n];
        out[n + 1u] = 0;
        if (xo_text_width(f, out) > room) {
            out[n] = 0;
            break;
        }
        n++;
    }
    if (text && text[n] && n) out[n - 1u] = '.';
}

/* ---- the buttons, in their colours ---- */
static const u32 button_ink[4] = {0x5dc21eu, 0xe0453au, 0x2f7ed8u, 0xf2c014u};   /* A, B, X, Y. */
static const char *const button_name[XO_BUTTONS] = {"A", "B", "X", "Y", "LB", "RB", "START", "BACK", "", "GUIDE"};

/* One button at (x, y), as high as the small letters and a little more;
 * returns its width. */
static int glyph(struct xo_canvas *c, const struct fonts *f, int x, int y, u32 button, u32 alpha) {
    int h = (int)f->small->height + scaled(c, 6);
    if (button <= XO_BUTTON_Y) {
        xo_paint_disc(c, x * 16 + h * 8, y * 16 + h * 8, h * 8, button_ink[button], alpha);
        const char *name = button_name[button];
        xo_paint_text(c, f->small, x + (h - (int)xo_text_width(f->small, name)) / 2 + 1, y + (h - (int)f->small->height) / 2,
                      name, button == XO_BUTTON_Y ? 0x2a2100u : BRIGHT, alpha);
        return h;
    }
    if (button == XO_BUTTON_CROSS) {
        int third = h / 3;
        xo_paint_round(c, x, y + third, h, h - 2 * third, scaled(c, 2), WHITE, faded(alpha, 210u));
        xo_paint_round(c, x + third, y, h - 2 * third, h, scaled(c, 2), WHITE, faded(alpha, 210u));
        return h;
    }
    const char *name = button < XO_BUTTONS ? button_name[button] : "?";
    int w = (int)xo_text_width(f->small, name) + scaled(c, 14);
    xo_paint_round(c, x, y, w, h, h / 2, PILL, faded(alpha, 240u));
    xo_paint_frame(c, x, y, w, h, h / 2, 1, 0x48507fu, alpha);
    xo_paint_text(c, f->small, x + scaled(c, 7), y + (h - (int)f->small->height) / 2, name, WHITE, alpha);
    return w;
}

/* Buttons with what they do: a mask of XO_BUTTON_* bits, then the words. */
struct key {
    u32 buttons;
    char label[48];
};

/* V1.51.0: a line of the text screen as it is drawn: in French (kernel/french.c), then in the chosen language. */
static __attribute__((noinline, minsize)) u32 drawn_line(const char *in, char *out, u32 size, u32 sentence) {
    u32 said = xo_french_line(in, out, size, sentence);
    const char *text = xo_lang(out);           /* The file's, or a room of kernel/lang.c: never `out` but itself. */
    if (text != out) {
        u32 n = 0;
        for (; text[n] && n + 1u < size; ++n) out[n] = text[n];
        out[n] = 0;
    }
    return said;
}

static int keys_line(struct xo_canvas *c, const struct fonts *f, int x, int y, const struct key *k, u32 count, u32 alpha) {
    int h = (int)f->small->height + scaled(c, 6);
    for (u32 i = 0; i < count; ++i) {
        int from = x;
        for (u32 b = 0; b < XO_BUTTONS; ++b)
            if (k[i].buttons & (1u << b)) x += glyph(c, f, x, y, b, alpha) + scaled(c, 4);
        x += scaled(c, 6);
        x += (int)xo_paint_text(c, f->small, x, y + (h - (int)f->small->height) / 2, xo_lang(k[i].label), WHITE,
                                faded(alpha, 225u));
        /* V1.14.0: one button of its own (not the cross, not the guide): clicked, it is pressed. */
        for (u32 b = XO_BUTTON_A; b <= XO_BUTTON_BACK; ++b)
            if (k[i].buttons == 1u << b) hit_add(from - scaled(c, 4), y - scaled(c, 4), x - from + scaled(c, 8), h + scaled(c, 8),
                                                 XO_SHELL_HIT_KEY, b, 0);
        x += scaled(c, 26);
    }
    return x;
}

static void hint_bar(struct xo_canvas *c, const struct fonts *f, const struct key *k, u32 count, u32 alpha) {
    keys_line(c, f, scaled(c, 64), (int)c->height - scaled(c, 58), k, count, alpha);
}

/* ---- the status bar ---- */
/* A pictogram and its words, right to left from *right. */
static void item(struct xo_canvas *c, const struct fonts *f, int *right, int y, int tall, u32 icon, const char *text, u32 rgb,
                 u32 alpha) {
    int w = (int)xo_text_width(f->small, text);
    *right -= w;
    xo_paint_text(c, f->small, *right, y + (tall - (int)f->small->height) / 2, text, rgb, alpha);
    if (icon != NO_ICON) {
        *right -= (int)f->tiny->size + scaled(c, 4);
        xo_paint_icon(c, f->tiny, icon, *right, y + (tall - (int)f->tiny->size) / 2, GREY, alpha);
    }
    *right -= scaled(c, 22);
}

static void arc_strip(struct xo_canvas *c, int x, int y, int w, int h, u32 alpha);       /* V1.75.0, below. */
static void status_bar(struct xo_canvas *c, const struct fonts *f, const struct xo_shell_status *s, u32 alpha) {
    const struct palette *p = colours();
    int edge = scaled(c, xo_theme_value(XO_THEME_LAYOUT) == 3u ? 96 : 64);      /* V1.76.0: the arc's margins, its draft's. */
    int x = edge, y = scaled(c, 28), tile = scaled(c, 36);
    if (xo_theme_value(XO_THEME_LAYOUT) == 3u) {         /* V1.75.0, the arc: xenon's lines for a mark, the name alone. */
        arc_strip(c, x, y + scaled(c, 9), scaled(c, 62), scaled(c, 18), alpha);
        xo_paint_text(c, f->body, x + scaled(c, 78), y + (tile - (int)f->body->height) / 2, "XenonOS", WHITE, alpha);
    } else {
        xo_paint_round(c, x, y, tile, tile, scaled(c, 8), CARD, alpha);
        xo_paint_frame(c, x, y, tile, tile, scaled(c, 8), scaled(c, 2) ? scaled(c, 2) : 1, p->accent, alpha);
        xo_paint_text(c, f->small, x + (tile - (int)xo_text_width(f->small, "Xe")) / 2, y + (tile - (int)f->small->height) / 2,
                      "Xe", BRIGHT, alpha);
        xo_paint_text(c, f->body, x + tile + scaled(c, 14), y + (tile - (int)f->body->height) / 2, "XenonOS", WHITE, alpha);
        xo_paint_text(c, f->small, x + tile + scaled(c, 14) + (int)xo_text_width(f->body, "XenonOS "),
                      y + (tile - (int)f->small->height) / 2 + scaled(c, 3), s->version, GREY, alpha);
    }
    int right = (int)c->width - edge;
    if (s->clock[0]) {
        right -= (int)xo_text_width(f->body, s->clock);
        xo_paint_text(c, f->body, right, y + (tile - (int)f->body->height) / 2, s->clock, WHITE, alpha);
        right -= scaled(c, 12);
    }
    if (s->date[0]) item(c, f, &right, y, tile, NO_ICON, s->date, GREY, alpha);
    char text[16];
    if (s->sky && s->sky <= 8u) {                       /* V1.78.0: the weather where the user said: the sky, the degrees. */
        static const u8 skies[8] = {XO_ICON_SUN, XO_ICON_MOON, XO_ICON_PARTLY, XO_ICON_CLOUD, XO_ICON_FOG, XO_ICON_RAIN,
                                    XO_ICON_SNOW, XO_ICON_STORM};
        int whole = s->outside >= 0 ? (s->outside + 5) / 10 : -((5 - s->outside) / 10);
        u32 n = whole < 0 ? put_text(text, sizeof(text), 0, "-") : 0u;
        n = put_number(text, sizeof(text), n, (u32)(whole < 0 ? -whole : whole));
        put_text(text, sizeof(text), n, s->fahrenheit ? " \xb0" "F" : " \xb0" "C");
        right -= (int)xo_text_width(f->small, text);
        xo_paint_text(c, f->small, right, y + (tile - (int)f->small->height) / 2, text, WHITE, alpha);
        right -= (int)f->tiny->size + scaled(c, 5);
        xo_paint_icon(c, f->tiny, skies[s->sky - 1u], right, y + (tile - (int)f->tiny->size) / 2, p->light, alpha);
        right -= scaled(c, 22);
    }
    right -= scaled(c, 4);
    right -= (int)f->tiny->size;
    /* V1.56.0: being joined (2): blinking, half a second lit, half a second dim. */
    u32 lit = s->wifi == 1u || (s->wifi == 2u && (drawn_ms / 500u) % 2u == 0u);
    xo_paint_icon(c, f->tiny, XO_ICON_WIFI, right, y + (tile - (int)f->tiny->size) / 2, lit ? p->light : 0x3a3f66u, alpha);
    right -= scaled(c, 22);
    /* V1.78.0: the console's measures, unless Réglages says the bar goes without (a console too hot is still said). */
    if (s->degrees && (!s->bare || s->degrees >= 80u)) {
        u32 n = put_number(text, sizeof(text), 0, s->degrees > 199u ? 199u : s->degrees);
        n = put_text(text, sizeof(text), n, " \xb0" "C");
        item(c, f, &right, y, tile, XO_ICON_THERMOMETER, text, s->degrees >= 80u ? AMBER : WHITE, alpha);
    }
    if (s->load <= 100u && !s->bare) {
        u32 n = put_number(text, sizeof(text), 0, s->load);
        put_text(text, sizeof(text), n, " %");
        item(c, f, &right, y, tile, XO_ICON_CPU, text, WHITE, alpha);
    }
    if (s->memory <= 100u && !s->bare) {
        u32 n = put_number(text, sizeof(text), 0, s->memory);
        put_text(text, sizeof(text), n, " %");
        item(c, f, &right, y, tile, XO_ICON_MEMORY, text, WHITE, alpha);
    }
    /* V1.34.0: what is plugged in: the pads (how many), a mouse, a keyboard. */
    if (s->pads) {
        put_number(text, sizeof(text), 0, s->pads > 4u ? 4u : s->pads);
        item(c, f, &right, y, tile, XO_ICON_GAMEPAD, text, WHITE, alpha);
    }
    if (s->mouse) {
        right -= (int)f->tiny->size;
        xo_paint_icon(c, f->tiny, XO_ICON_MOUSE, right, y + (tile - (int)f->tiny->size) / 2, GREY, alpha);
        right -= scaled(c, 18);
    }
    if (s->keyboard) {
        right -= (int)f->tiny->size;
        xo_paint_icon(c, f->tiny, XO_ICON_KEYBOARD, right, y + (tile - (int)f->tiny->size) / 2, GREY, alpha);
        right -= scaled(c, 18);
    }
}

/* ---- the sections ---- */
/* The tabs: LB, the seven sections' names, RB; the current one marked, the
 * mark sliding from the previous one. */
static int pill_width(const struct xo_canvas *c, const struct fonts *f, const char *text) {
    return (int)xo_text_width(f->small, text) + scaled(c, 20);
}

static void pill(struct xo_canvas *c, const struct fonts *f, int x, int y, const char *text, u32 alpha) {
    int w = pill_width(c, f, text), h = (int)f->small->height + scaled(c, 8);
    xo_paint_round(c, x, y, w, h, h / 2, PILL, faded(alpha, 230u));
    xo_paint_text(c, f->small, x + scaled(c, 10), y + scaled(c, 4), text, WHITE, alpha);
}

static void tabs(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 alpha) {
    const struct palette *p = colours();
    int y = scaled(c, 92), gap = scaled(c, 22);
    int lb = scaled(c, 64), rb = (int)c->width - scaled(c, 64) - pill_width(c, f, "RB");
    pill(c, f, lb, y, "LB", alpha);
    pill(c, f, rb, y, "RB", alpha);
    int total = 0;
    for (u32 s = 0; s < XO_MENU_SECTIONS; ++s) total += (int)xo_text_width(f->small, xo_lang(xo_menu_section_label(s))) + (s ? gap : 0);
    int x0 = (int)c->width / 2 - total / 2, at[XO_MENU_SECTIONS], width[XO_MENU_SECTIONS];
    for (u32 s = 0, x = (u32)x0; s < XO_MENU_SECTIONS; ++s) {
        at[s] = (int)x;
        width[s] = (int)xo_text_width(f->small, xo_lang(xo_menu_section_label(s)));
        x += (u32)(width[s] + gap);
    }
    u32 e = eased(now, shell.slide_ms, XO_SHELL_SLIDE_MS, motion);
    u32 from = shell.slide_from < XO_MENU_SECTIONS ? shell.slide_from : shell.section;
    int mx = at[from] + (at[shell.section] - at[from]) * (int)e / 256, mw = width[from] + (width[shell.section] - width[from]) * (int)e / 256;
    int pad = scaled(c, 10), h = (int)f->small->height + scaled(c, 8);
    xo_paint_round(c, mx - pad, y, mw + 2 * pad, h, h / 2, p->accent, faded(alpha, 70u));
    xo_paint_fill(c, mx, y + h - scaled(c, 3), mw, scaled(c, 3) ? scaled(c, 3) : 1, p->accent, alpha);
    for (u32 s = 0; s < XO_MENU_SECTIONS; ++s) {
        xo_paint_text(c, f->small, at[s], y + scaled(c, 4), xo_lang(xo_menu_section_label(s)), s == shell.section ? BRIGHT : GREY,
                      alpha);
        hit_add(at[s] - pad, y, width[s] + 2 * pad, h, XO_SHELL_HIT_TAB, s, 0);
    }
}

/* V1.53.0 (the user's "écris-les", the drafts A and D): a card's plate as its theme wants it: its shadow, the halo
 * of the chosen one, the plate (glass: less solid, a light edge on top), its frame. Classique: as before. */

/* V1.54.1: the halo's strength, breathing (2.4 s a breath) when the theme's animation is "vive". */
static u32 halo_now(void) {
    u32 halo = xo_theme_value(XO_THEME_HALO);
    if (xo_theme_value(XO_THEME_MOTION) < 2u || !halo) return halo;
    int s = xo_sine[(drawn_ms * 1024u / 2400u) & 1023u];
    return halo * (u32)(192 + s * 64 / 16384) / 256u;
}

/* A rectangle's halo: three rings, the nearest the brightest, 9 points of 720 wide at most (with the growth, inside
 * the gap between two cards: the user's "icône qui dépasse"). */
static void halo_of(struct xo_canvas *c, int x, int y, int w, int h, int r, u32 rgb, u32 alpha) {
    u32 halo = halo_now();
    for (int i = 3; halo && i >= 1; --i) {
        int e = scaled(c, 3) * i;
        xo_paint_round(c, x - e, y - e, w + 2 * e, h + 2 * e, r + e, rgb, faded(alpha, halo * (u32)(4 - i) / 9u));
    }
}

/* V1.69.0, frosted glass ("verre_depoli=oui" and a picture): a plate whole on the face is the picture blurred, its
 * colour over it at three fifths of its strength (the picture is seen, the words stay readable). */
static u32 frost_on;
static void glass(struct xo_canvas *c, int x, int y, int w, int h, int r, u32 rgb, u32 strength, u32 alpha) {
    if (frost_on) xo_paint_round(c, x, y, w, h, r, rgb | XO_PAINT_GLASS(strength * 3u / 5u), alpha);
    else xo_paint_round(c, x, y, w, h, r, rgb, faded(alpha, strength));
}

static void plate(struct xo_canvas *c, int x, int y, int w, int r, u32 chosen, const struct palette *p, u32 alpha) {
    u32 shadow = xo_theme_value(XO_THEME_SHADOW), solid = xo_theme_value(XO_THEME_GLASS);
    if (shadow) xo_paint_round(c, x + scaled(c, 3), y + scaled(c, 8), w, w, r, 0x000000u, faded(alpha, shadow * 3u / 4u));
    if (chosen) halo_of(c, x, y, w, w, r, p->accent, alpha);
    glass(c, x, y, w, w, r, chosen ? p->card_on : CARD, chosen ? (solid > 200u ? solid : 235u) : solid, alpha);
    if (xo_theme_value_given(XO_THEME_GLASS))      /* Glass: a light line inside its top edge, away from the frame. */
        xo_paint_fill(c, x + r, y + scaled(c, 6), w - 2 * r, scaled(c, 1) ? scaled(c, 1) : 1, 0xffffffu, faded(alpha, 40u));
    xo_paint_frame(c, x, y, w, w, r, chosen ? scaled(c, 3) : scaled(c, 2), chosen ? p->accent : EDGE, alpha);
}

/* V1.53.0: the disc behind a pictogram, when the theme wants it. */
static void icon_pill(struct xo_canvas *c, int x, int y, int icon, const struct palette *p, u32 alpha) {
    u32 strength = xo_theme_value(XO_THEME_PILLS);
    int pad = scaled(c, 6);                     /* V1.54.1: a rounded square, kept clear of the words below it. */
    if (strength) xo_paint_round(c, x - pad, y - pad, icon + 2 * pad, icon + 2 * pad, (icon + 2 * pad) / 3, p->accent,
                                 faded(alpha, strength));
}

/* V1.54.1: what the pills push down: the pictogram up a little, the words down, inside the card. */
static int pill_room(const struct xo_canvas *c) { return xo_theme_value(XO_THEME_PILLS) ? scaled(c, 6) : 0; }

/* V1.54.1: card `i` coming in after a change of section ("animation": the cards one after the other, from below):
 * how far below it still is; its alpha in *a. */
static int arriving(const struct xo_canvas *c, u32 now, u32 i, u32 motion, u32 *a) {
    if (!xo_theme_value(XO_THEME_MOTION) || !motion) return 0;
    u32 e = eased(now - (i < 12u ? i : 12u) * 45u, shell.slide_ms, XO_SHELL_SLIDE_MS + 120u, motion);
    *a = faded(*a, e > 255u ? 255u : e);
    return scaled(c, 36) * (int)(256u - (e > 256u ? 256u : e)) / 256;
}

/* V1.53.0: how much the chosen card grows (Classique: 8 points of 720p). */
static int grown(const struct xo_canvas *c, u32 chosen, u32 grow) {
    return chosen ? scaled(c, (int)xo_theme_value(XO_THEME_GROW)) * (int)grow / 256 : 0;
}

/* V1.53.0: a title, in spaced capitals when the theme wants it. */
static void title_text(struct xo_canvas *c, const struct xo_font *font, int x, int y, const char *text, u32 rgb, u32 alpha) {
    if (!xo_theme_value(XO_THEME_CAPITALS)) {
        xo_paint_text(c, font, x, y, text, rgb, alpha);
        return;
    }
    for (u32 i = 0; text[i]; ++i) {
        u8 l = (u8)text[i];
        char one[2] = {(char)((l >= 'a' && l <= 'z') || (l >= 0xe0u && l != 0xf7u && l != 0xffu) ? l - 32u : l), 0};
        x += (int)xo_paint_text(c, font, x, y, one, rgb, alpha) + scaled(c, 5);
    }
}

/* V1.86.0 (the user's "Changer toutes les petites images par de vraies", 23 December 2026): a card's real object
 * (kernel/ui_file.c), its plastic in the theme's colour, where its pictogram would be; 0 when there is none (no
 * APP\INTERFACE.DAT, a pictogram without one, or a size other than the cards' own). */
static u32 real_object(struct xo_canvas *c, const struct fonts *f, u32 icon, int x, int y, u32 alpha) {
    u32 box = 0;
    const u32 *picture = f->icons == &xo_icons_big ? xo_ui_card_object(icon, colours()->accent, &box) : 0;
    if (!picture) return 0;
    xo_paint_picture(c, x + (int)(box & 255u), y + (int)(box >> 8 & 255u), box >> 16 & 255u, box >> 24, picture, alpha);
    return 1;
}

static void card(struct xo_canvas *c, const struct fonts *f, int x, int y, int size, u32 section, u32 entry, u32 chosen,
                 u32 grow, u32 alpha) {
    const struct palette *p = colours();
    int g = grown(c, chosen, grow);
    int r = scaled(c, 18);
    plate(c, x - g, y - g, size + 2 * g, r, chosen, p, alpha);
    u32 ink_alpha = xo_menu_entry_ready(section, entry) ? alpha : faded(alpha, 110u);   /* Greyed: not there. */
    int icon = (int)f->icons->size;
    u32 lw = 0, lh = 0;
    const u32 *logo = xo_menu_entry_logo(section, entry, &lw, &lh);             /* V1.33.0: a logo.png of the key. */
    if (logo && (lw > (u32)size || lh > (u32)size)) logo = 0;
    if (logo) icon = (int)lh;
    int top = y + (size - icon - (int)f->body->height - (int)f->small->height) / 2 - (logo ? 0 : pill_room(c));
    const u8 *own = xo_menu_entry_picture(section, entry, f->icons->size);       /* V1.22.0: a program's own. */
    if (!logo) icon_pill(c, x + (size - icon) / 2, top, icon, p, ink_alpha);
    if (logo) xo_paint_picture(c, x + (size - (int)lw) / 2, top, lw, lh, logo, ink_alpha);
    else if (own) xo_paint_mask(c, x + (size - icon) / 2, top, (u32)icon, (u32)icon, own, ((u32)icon + 1u) / 2u,
                                chosen ? BRIGHT : p->light, ink_alpha);
    else if (!real_object(c, f, xo_menu_entry_icon(section, entry), x + (size - icon) / 2, top, ink_alpha))
        xo_paint_icon(c, f->icons, xo_menu_entry_icon(section, entry), x + (size - icon) / 2, top, chosen ? BRIGHT : p->light, ink_alpha);
    char text[40];
    const struct xo_font *font = f->body;
    const char *label = xo_lang(xo_menu_entry_label(section, entry));
    if (xo_text_width(font, label) > (u32)(size - scaled(c, 16))) font = f->small;
    fit(text, sizeof(text), label, font, (u32)(size - scaled(c, 16)));
    int ty = top + icon + scaled(c, 8) + (logo ? 0 : 2 * pill_room(c));
    xo_paint_text(c, font, x + (size - (int)xo_text_width(font, text)) / 2, ty, text, chosen ? BRIGHT : WHITE, ink_alpha);
    const char *detail = xo_lang(xo_menu_entry_detail(section, entry));
    if (detail) {
        fit(text, sizeof(text), detail, f->small, (u32)(size - scaled(c, 16)));
        xo_paint_text(c, f->small, x + (size - (int)xo_text_width(f->small, text)) / 2, ty + (int)font->height, text, GREY, alpha);
    }
}

/* V1.33.0 (the user's "je préfère des tuiles"): a tile of a platform's page, as a section's card is drawn: its
 * logo, else a game's pictogram, else the pad's. */
static void tile(struct xo_canvas *c, const struct fonts *f, int x, int y, int size, u32 at, u32 chosen, u32 grow, u32 alpha) {
    const struct palette *p = colours();
    int g = grown(c, chosen, grow), r = scaled(c, 18);
    plate(c, x - g, y - g, size + 2 * g, r, chosen, p, alpha);
    int icon = (int)f->icons->size;
    u32 lw = 0, lh = 0;
    const u32 *logo = xo_menu_page_logo(at, &lw, &lh);
    if (logo && (lw > (u32)size || lh > (u32)size)) logo = 0;
    if (logo) icon = (int)lh;
    int top = y + (size - icon - (int)f->body->height - (int)f->small->height) / 2 - (logo ? 0 : pill_room(c));
    const u8 *own = xo_menu_page_picture(at, f->icons->size);
    if (!logo) icon_pill(c, x + (size - icon) / 2, top, icon, p, alpha);
    if (logo) xo_paint_picture(c, x + (size - (int)lw) / 2, top, lw, lh, logo, alpha);
    else if (own) xo_paint_mask(c, x + (size - icon) / 2, top, (u32)icon, (u32)icon, own, ((u32)icon + 1u) / 2u,
                                chosen ? BRIGHT : p->light, alpha);
    else if (!real_object(c, f, XO_ICON_GAMEPAD, x + (size - icon) / 2, top, alpha))
        xo_paint_icon(c, f->icons, XO_ICON_GAMEPAD, x + (size - icon) / 2, top, chosen ? BRIGHT : p->light, alpha);
    char text[40];
    const struct xo_font *font = f->body;
    const char *label = xo_lang(xo_menu_page_label(at));
    if (xo_text_width(font, label) > (u32)(size - scaled(c, 16))) font = f->small;
    fit(text, sizeof(text), label, font, (u32)(size - scaled(c, 16)));
    int ty = top + icon + scaled(c, 8) + (logo ? 0 : 2 * pill_room(c));
    xo_paint_text(c, font, x + (size - (int)xo_text_width(font, text)) / 2, ty, text, chosen ? BRIGHT : WHITE, alpha);
    const char *detail = xo_lang(xo_menu_page_detail(at));
    if (detail && detail[0]) {
        fit(text, sizeof(text), detail, f->small, (u32)(size - scaled(c, 16)));
        xo_paint_text(c, f->small, x + (size - (int)xo_text_width(f->small, text)) / 2, ty + (int)font->height, text, GREY, alpha);
    }
}

static void tiles_face(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 alpha) {
    u32 count = xo_menu_page_count(), chosen = xo_menu_page_row();
    if (chosen != shell.tile) {
        shell.tile = chosen;
        shell.grow_ms = now;
    }
    title_text(c, f->title, scaled(c, 64), scaled(c, 150), xo_lang(xo_menu_page_heading()), WHITE, alpha);
    if (!count) {
        xo_paint_text(c, f->body, scaled(c, 64), scaled(c, 240), xo_lang("Aucune console avec des jeux."), GREY, alpha);
    } else {
        u32 rows = 1, per_row = 1;
        xo_menu_grid(count, 1, &rows, &per_row);                /* V1.51.1: as the cross goes. */
        int size = rows == 1u ? scaled(c, 196) : rows == 2u ? scaled(c, 160) : scaled(c, 120);
        int gap = rows == 3u ? scaled(c, 18) : scaled(c, 24);
        int area_top = scaled(c, 226), area_h = (int)c->height - scaled(c, 84) - area_top;
        int y0 = area_top + (area_h - (int)rows * size - ((int)rows - 1) * gap) / 2;
        u32 grow = eased(now, shell.grow_ms, XO_SHELL_GROW_MS, motion);
        for (u32 pass = 0; pass < 2u; ++pass)                  /* The chosen one last: it may grow over the others. */
            for (u32 i = 0; i < count; ++i) {
                if ((i == chosen) != (pass == 1u)) continue;
                u32 row = i / per_row, col = i % per_row;
                u32 in_row = row + 1u < rows ? per_row : count - row * per_row;
                int total = (int)in_row * size + ((int)in_row - 1) * gap;
                int x = ((int)c->width - total) / 2 + (int)col * (size + gap), y = y0 + (int)row * (size + gap);
                u32 ai = alpha;
                int dy = arriving(c, now, i, motion, &ai);  /* V1.54.1. */
                tile(c, f, x, y + dy, size, i, i == chosen, i == chosen ? grow : 0u, ai);
                if (!pass || i == chosen) hit_add(x, y, size, size, XO_SHELL_HIT_CARD, i, chosen);
            }
    }
    static const struct key keys[3] = {{1u << XO_BUTTON_CROSS, "Choisir"}, {1u << XO_BUTTON_A, "Ouvrir"},
                                       {1u << XO_BUTTON_B, "Retour"}};
    hint_bar(c, f, keys, 3u, alpha);
}

/* ---- V1.54.0 (the user's "écris-les", the drafts B and C): Accueil laid out by the theme ---- */
static const struct xo_shell_status *home_status;      /* The face's, for the tiles' live words. */

/* Section `s`'s colour: the theme's, else the accent. */
static u32 section_colour(u32 s) {
    return s < 7u && xo_theme_given(XO_THEME_SECTION + s) ? xo_theme_colour(XO_THEME_SECTION + s) : colours()->accent;
}

static u32 put_number_text(char *out, u32 n, u32 value) {
    char digits[10];
    u32 k = 0;
    do digits[k++] = (char)('0' + value % 10u); while ((value /= 10u) && k < sizeof(digits));
    while (k) out[n++] = digits[--k];
    out[n] = 0;
    return n;
}

/* B, Vitrine: the last game in large, "Reprendre" as a button, the other cards in a row below. */
static void home_vitrine(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 a, int shift) {
    u32 count = xo_menu_entries(0), selection = xo_menu_selection(), resume = xo_menu_resume_shown();
    u32 games = section_colour(2), grow = eased(now, shell.grow_ms, XO_SHELL_GROW_MS, motion);
    int x0 = scaled(c, 64) + shift, room = (int)c->width - 2 * scaled(c, 64);
    char text[96];
    if (resume) {
        /* V1.54.1: its "cover" on the right: the console's logo (or a pad), its name, in Jeux' colour. */
        int pw = scaled(c, 360), ph = scaled(c, 230), px = (int)c->width - scaled(c, 64) - pw + shift, py = scaled(c, 150);
        int r = scaled(c, 20);
        room -= pw + scaled(c, 32);
        if (xo_theme_value(XO_THEME_SHADOW))
            xo_paint_round(c, px + scaled(c, 3), py + scaled(c, 8), pw, ph, r, 0x000000u, faded(a, xo_theme_value(XO_THEME_SHADOW) * 3u / 4u));
        xo_paint_round(c, px, py, pw, ph, r, xo_paint_mix(CARD, games, 70u), faded(a, 230u));
        xo_paint_frame(c, px, py, pw, ph, r, scaled(c, 2) ? scaled(c, 2) : 1, games, faded(a, 200u));
        u32 lw = 0, lh = 0;
        const u32 *logo = xo_menu_resume_logo(&lw, &lh);
        int inner = ph - (int)f->body->height - scaled(c, 30);
        if (logo && (int)lw <= pw && (int)lh <= inner) {
            xo_paint_picture(c, px + (pw - (int)lw) / 2, py + (inner - (int)lh) / 2 + scaled(c, 8), lw, lh, logo, a);
        } else {
            int big = (int)f->icons->size;
            xo_paint_icon(c, f->icons, XO_ICON_GAMEPAD, px + (pw - big) / 2, py + (inner - big) / 2 + scaled(c, 8), BRIGHT, a);
        }
        char named[48];
        fit(named, sizeof(named), xo_menu_resume_console(), f->body, (u32)(pw - scaled(c, 32)));
        xo_paint_text(c, f->body, px + (pw - (int)xo_text_width(f->body, named)) / 2, py + ph - (int)f->body->height - scaled(c, 18),
                      named, WHITE, a);
        u32 n = 0;
        const char *said = xo_lang("Partie en cours");
        while (said[n] && n + 4u < sizeof(text)) { text[n] = said[n]; n++; }
        const char *console = xo_menu_resume_console();
        if (console[0]) {
            text[n++] = ' ';
            text[n++] = (char)0xb7;
            text[n++] = ' ';
            for (u32 k = 0; console[k] && n + 1u < sizeof(text); ++k) text[n++] = console[k];
        }
        text[n] = 0;
        xo_paint_text(c, f->small, x0, scaled(c, 150), text, games, a);
        fit(text, sizeof(text), xo_menu_entry_detail(0, 0), f->title, (u32)room);
        title_text(c, f->title, x0, scaled(c, 178), text, WHITE, a);
        xo_paint_text(c, f->body, x0, scaled(c, 178) + (int)f->title->height + scaled(c, 8),
                      xo_lang("Reprendre l\xe0 o\xf9 vous en \xe9tiez."), GREY, a);
        /* V1.54.1 (the user's "icône qui dépasse"): a button of the words' height, its small pictogram inside. */
        int icon = (int)f->marks->size, bh = (int)f->body->height + scaled(c, 22), by = scaled(c, 300);
        int bw = scaled(c, 24) + icon + scaled(c, 12) + (int)xo_text_width(f->body, xo_lang("Reprendre")) + scaled(c, 28);
        u32 on = selection == 0u;
        int g = on ? scaled(c, 3) * (int)grow / 256 : 0;
        if (on) halo_of(c, x0 - g, by - g, bw + 2 * g, bh + 2 * g, (bh + 2 * g) / 2, games, a);
        xo_paint_round(c, x0 - g, by - g, bw + 2 * g, bh + 2 * g, (bh + 2 * g) / 2, on ? games : CARD, faded(a, on ? 240u : 210u));
        xo_paint_frame(c, x0 - g, by - g, bw + 2 * g, bh + 2 * g, (bh + 2 * g) / 2, scaled(c, 2) ? scaled(c, 2) : 1, games, a);
        xo_paint_icon(c, f->marks, XO_ICON_PLAY, x0 + scaled(c, 24), by + (bh - icon) / 2, on ? DARK : games, a);
        xo_paint_text(c, f->body, x0 + scaled(c, 24) + icon + scaled(c, 12), by + (bh - (int)f->body->height) / 2,
                      xo_lang("Reprendre"), on ? DARK : BRIGHT, a);
        hit_add(x0, by, bw, bh, XO_SHELL_HIT_CARD, 0, selection);
    } else {
        title_text(c, f->title, x0, scaled(c, 150), xo_lang(xo_menu_section_label(0)), WHITE, a);
        xo_paint_text(c, f->body, x0, scaled(c, 150) + (int)f->title->height + scaled(c, 10),
                      xo_lang("Aucune partie pour l'instant."), WHITE, a);
        xo_paint_text(c, f->small, x0, scaled(c, 150) + (int)f->title->height + (int)f->body->height + scaled(c, 16),
                      xo_lang("Choisissez un jeu dans l'onglet Jeux."), GREY, a);
    }
    u32 first = resume, in_row = count > first ? count - first : 0u;
    if (!in_row) return;
    int size = scaled(c, 150), gap = scaled(c, 26);
    int total = (int)in_row * size + ((int)in_row - 1) * gap;
    int y = (int)c->height - scaled(c, 84) - size - scaled(c, 58);
    for (u32 pass = 0; pass < 2u; ++pass)
        for (u32 i = first; i < count; ++i) {
            if ((i == selection) != (pass == 1u)) continue;
            int x = ((int)c->width - total) / 2 + (int)(i - first) * (size + gap) + shift;
            u32 ai = a;
            int dy = arriving(c, now, i, motion, &ai);  /* V1.54.1. */
            /* Its reflection: the plate again, fading downwards, under it. */
            for (int k = 0; k < 3; ++k)
                xo_paint_round(c, x + scaled(c, 6), y + dy + size + scaled(c, 10) + k * size / 12, size - scaled(c, 12), size / 12,
                               scaled(c, 6), i == selection ? section_colour(0) : CARD, faded(ai, 46u - 14u * (u32)k));
            card(c, f, x, y + dy, size, 0, i, i == selection, i == selection ? grow : 0u, ai);
            if (!pass) hit_add(x, y, size, size, XO_SHELL_HIT_CARD, i, selection);
        }
}

/* C, Tuiles vivantes: the greeting and the clock, then the cards as tiles of their sections' colours, each saying
 * what is going on (the last game, the key, the programs, the Wi-Fi, the system); rows as the cross goes. */
static void home_tile(struct xo_canvas *c, const struct fonts *f, int x, int y, int w, int h, u32 entry, u32 chosen, u32 grow,
                      u32 a) {
    const struct xo_shell_status *s = home_status;
    u32 icon = xo_menu_entry_icon(0, entry), ready = xo_menu_entry_ready(0, entry);
    u32 section = icon == XO_ICON_PLAY ? 2u : icon == XO_ICON_USB ? 4u : icon == XO_ICON_PROGRAMS ? 1u
                : icon == XO_ICON_WIFI ? 5u : icon == XO_ICON_CPU ? 6u : 0u;
    u32 tint = section_colour(section), halo = xo_theme_value(XO_THEME_HALO);
    int g = chosen ? scaled(c, (int)xo_theme_value(XO_THEME_GROW)) * (int)grow / 256 / 2 : 0, r = scaled(c, 16);
    x -= g; y -= g; w += 2 * g; h += 2 * g;
    (void)halo;
    if (xo_theme_value(XO_THEME_SHADOW))
        xo_paint_round(c, x + scaled(c, 3), y + scaled(c, 8), w, h, r, 0x000000u, faded(a, xo_theme_value(XO_THEME_SHADOW) * 3u / 4u));
    if (chosen) halo_of(c, x, y, w, h, r, tint, a);
    glass(c, x, y, w, h, r, xo_paint_mix(CARD, tint, chosen ? 96u : 44u), xo_theme_value(XO_THEME_GLASS), a);
    xo_paint_fill(c, x, y + r, scaled(c, 4), h - 2 * r, tint, a);
    xo_paint_frame(c, x, y, w, h, r, chosen ? scaled(c, 3) : scaled(c, 1) ? scaled(c, 1) : 1, chosen ? tint : EDGE, a);
    int pad = scaled(c, 20), ty = y + pad;
    char big[96], small[96];
    const char *head = xo_lang(xo_menu_entry_label(0, entry)), *line1 = big, *line2 = small;
    big[0] = small[0] = 0;
    u32 n = 0;
    switch (icon) {
    case XO_ICON_PLAY:
        head = xo_lang("Jeux \xb7 dernier jou\xe9");
        line1 = xo_menu_entry_detail(0, entry);
        line2 = xo_menu_resume_console();
        break;
    case XO_ICON_USB:
        line1 = xo_lang(ready ? "Branch\xe9" "e" : "Absente");
        line2 = xo_lang("Ses fichiers");
        break;
    case XO_ICON_PROGRAMS:
        put_number_text(big, 0, xo_menu_entries(1) ? xo_menu_entries(1) - 1u : 0u);
        line2 = xo_lang("sur la cl\xe9");
        break;
    case XO_ICON_WIFI:
        line1 = xo_lang(s && s->wifi == 1u ? "Connect\xe9" : "Non connect\xe9");
        line2 = xo_lang("Les r\xe9seaux");
        break;
    case XO_ICON_CPU:
        if (s && s->degrees) {
            n = put_number_text(big, 0, s->degrees);
            big[n++] = ' '; big[n++] = (char)0xb0; big[n++] = 'C'; big[n] = 0;
        }
        if (s && s->load != 0xffu) {
            if (n) { big[n++] = ' '; big[n++] = (char)0xb7; big[n++] = ' '; }
            n = put_number_text(big, n, s->load);
            big[n++] = ' '; big[n++] = '%'; big[n] = 0;
        }
        line2 = xo_lang(xo_menu_entry_label(0, entry));
        head = xo_lang("Syst\xe8me");
        break;
    default:
        line1 = xo_lang("\xc0 bient\xf4t");
        line2 = xo_lang("La console");
        break;
    }
    char cut[96];
    /* V1.54.1 (the user's "icône qui dépasse"): the small pictogram, inside the tile's corner. */
    int mark = (int)f->marks->size;
    /* V1.71.0 (the user's "100 % fini"): the tile's name has the tile's width but for that small pictogram (the room
     * kept was a large one's: "Programmes" came out "Progra."). */
    fit(cut, sizeof(cut), head, f->small, (u32)(w - 2 * pad - mark - scaled(c, 8)));
    xo_paint_text(c, f->small, x + pad, ty, cut, tint, a);
    xo_paint_icon(c, f->marks, icon, x + w - pad - mark, ty + ((int)f->small->height - mark) / 2, tint, faded(a, 200u));
    if (icon == XO_ICON_CPU && s && s->load != 0xffu) {        /* Two gauges: the heat (of 90 °C), the load. */
        int gw = w - 2 * pad, gy = ty + (int)f->small->height + scaled(c, 14), gh = scaled(c, 5) ? scaled(c, 5) : 1;
        u32 heat = s->degrees > 90u ? 90u : s->degrees, load = s->load > 100u ? 100u : s->load;
        xo_paint_round(c, x + pad, gy, gw, gh, gh / 2, EDGE, a);
        xo_paint_round(c, x + pad, gy, gw * (int)heat / 90 > gh ? gw * (int)heat / 90 : gh, gh, gh / 2, heat > 75u ? AMBER : tint, a);
        xo_paint_round(c, x + pad, gy + gh * 3, gw, gh, gh / 2, EDGE, a);
        xo_paint_round(c, x + pad, gy + gh * 3, gw * (int)load / 100 > gh ? gw * (int)load / 100 : gh, gh, gh / 2, tint, a);
    }
    if (icon == XO_ICON_PLAY) {                                 /* "Reprendre", at the bottom right, as a button. */
        const char *go = xo_lang("Reprendre");
        int bh = (int)f->small->height + scaled(c, 12), bw = (int)xo_text_width(f->small, go) + mark + scaled(c, 30);
        int bx = x + w - pad - bw, by = y + h - pad - bh;
        xo_paint_round(c, bx, by, bw, bh, bh / 2, tint, faded(a, chosen ? 240u : 150u));
        xo_paint_icon(c, f->marks, XO_ICON_PLAY, bx + scaled(c, 10), by + (bh - mark) / 2, DARK, a);
        xo_paint_text(c, f->small, bx + scaled(c, 16) + mark, by + (bh - (int)f->small->height) / 2, go, DARK, a);
    }
    const struct xo_font *font = h >= scaled(c, 200) ? f->title : f->body;
    int room = w - 2 * pad - (icon == XO_ICON_PLAY ? scaled(c, 170) : 0);
    /* V1.71.0: the largest letters its words fit in, before any is cut ("54 °C · 12 %" came out "54 °C · 12."). */
    if (font == f->title && (int)xo_text_width(font, line1) > room) font = f->body;
    if (font == f->body && (int)xo_text_width(font, line1) > room) font = f->small;
    fit(cut, sizeof(cut), line1, font, (u32)room);
    int by = y + h - pad - (int)f->small->height - scaled(c, 4) - (int)font->height;
    xo_paint_text(c, font, x + pad, by, cut, chosen ? BRIGHT : WHITE, ready ? a : faded(a, 140u));
    fit(cut, sizeof(cut), line2, f->small, (u32)(w - 2 * pad - (icon == XO_ICON_PLAY ? scaled(c, 170) : 0)));
    xo_paint_text(c, f->small, x + pad, y + h - pad - (int)f->small->height, cut, GREY, a);
}

/* V1.68.0: where tile `wanted` of the home in tiles is at rest, as home_tiles lays them. 0: no such tile. */
static u32 tile_place(const struct xo_canvas *c, u32 wanted, int *tx, int *ty, int *tw, int *th) {
    u32 count = xo_menu_entries(0), rows = 1, per_row = 1;
    if (wanted >= count) return 0;
    xo_menu_grid(count, 0, &rows, &per_row);
    int x0 = scaled(c, 64), gap = scaled(c, 18), top = scaled(c, 226), bottom = (int)c->height - scaled(c, 92);
    int h = ((bottom - top) - ((int)rows - 1) * gap) / (int)rows;
    if (rows == 1u && h > scaled(c, 230)) {
        top += (h - scaled(c, 230)) / 2;
        h = scaled(c, 230);
    }
    int room = (int)c->width - 2 * x0;
    u32 row = wanted / per_row, from = row * per_row, to = from + per_row < count ? from + per_row : count, weight = 0;
    for (u32 i = from; i < to; ++i) weight += xo_menu_entry_icon(0, i) == XO_ICON_PLAY ? 2u : 1u;
    int x = x0, width_left = room - ((int)(to - from) - 1) * gap;
    for (u32 i = from; i < to; ++i) {
        int w = width_left * (int)(xo_menu_entry_icon(0, i) == XO_ICON_PLAY ? 2u : 1u) / (int)weight;
        if (i == wanted) {
            *tx = x;
            *ty = top + (int)row * (h + gap);
            *tw = w;
            *th = h;
            return 1;
        }
        x += w + gap;
    }
    return 0;
}

static void home_tiles(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 a, int shift) {
    const struct xo_shell_status *s = home_status;
    u32 count = xo_menu_entries(0), selection = xo_menu_selection(), rows = 1, per_row = 1;
    u32 grow = eased(now, shell.grow_ms, XO_SHELL_GROW_MS, motion);
    int x0 = scaled(c, 64);
    u32 evening = s && s->clock[0] && ((s->clock[0] == '1' && s->clock[1] >= '8') || s->clock[0] == '2'
                                       || (s->clock[0] == '0' && s->clock[1] < '5'));
    title_text(c, f->title, x0 + shift, scaled(c, 142), xo_lang(evening ? "Bonsoir" : "Bonjour"), WHITE, a);
    if (s && s->date[0]) xo_paint_text(c, f->small, x0 + shift, scaled(c, 142) + (int)f->title->height + scaled(c, 2), s->date, GREY, a);
    if (s && s->clock[0]) {
        int w = (int)xo_text_width(f->title, s->clock);
        xo_paint_text(c, f->title, (int)c->width - x0 - w + shift, scaled(c, 142), s->clock, BRIGHT, a);
    }
    if (!count) return;
    xo_menu_grid(count, 0, &rows, &per_row);
    int gap = scaled(c, 18), top = scaled(c, 226), bottom = (int)c->height - scaled(c, 92);
    int h = ((bottom - top) - ((int)rows - 1) * gap) / (int)rows;
    if (rows == 1u && h > scaled(c, 230)) {
        top += (h - scaled(c, 230)) / 2;
        h = scaled(c, 230);
    }
    int room = (int)c->width - 2 * x0;
    for (u32 pass = 0; pass < 2u; ++pass)
        for (u32 row = 0; row < rows; ++row) {
            u32 from = row * per_row, to = from + per_row < count ? from + per_row : count, weight = 0;
            for (u32 i = from; i < to; ++i) weight += xo_menu_entry_icon(0, i) == XO_ICON_PLAY ? 2u : 1u;
            int x = x0 + shift, width_left = room - ((int)(to - from) - 1) * gap;
            for (u32 i = from; i < to; ++i) {
                u32 wt = xo_menu_entry_icon(0, i) == XO_ICON_PLAY ? 2u : 1u;
                int w = width_left * (int)wt / (int)weight;
                int y = top + (int)row * (h + gap);
                if ((i == selection) == (pass == 1u)) {
                    u32 ai = a;
                    int dy = arriving(c, now, i, motion, &ai);  /* V1.54.1. */
                    u32 chosen = i == selection && !apart.on;   /* V1.68.0: apart, as any other tile. */
                    home_tile(c, f, x, y + dy, w, h, i, chosen, chosen ? grow : 0u, ai);
                    if (i == selection && apart.on) {
                        apart.valid = !shift && !dy && ai >= 254u;
                        apart.row = 0;
                        apart.tile = 1;
                        apart.section = 0;
                        apart.index = i;
                        apart.x = x;
                        apart.y = y;
                        apart.size = w;
                        apart.tall = h;
                    }
                    if (!pass) hit_add(x, y, w, h, XO_SHELL_HIT_CARD, i, selection);
                }
                x += w + gap;
            }
        }
}

/* V1.74.0 (16 December 2026, the user's "c'est exactement cette interface que je veux" of the draft "Arc",
 * outputs/interface-arc): "disposition=arc". Every section of the menu is a disc on an arc, the edge of a world the
 * theme's picture shows (its top at 548 of 720, its radius 1400); the arc goes round, the chosen section at its
 * top, larger, in its own colour, its name under it. Above: the place in the round ("2 / 7"), the section's name,
 * the lines of xenon's light (the interface's mark), what the section is for, and its entries as cards.
 * V1.75.0 (the user's "tu as encore énormément de travail pour que ça ressemble à ce que tu m'as montré"): the
 * cards are little posters (a light going from the section's colour to the dark, their pictogram large and faint
 * behind, their name at the bottom); the discs may be the chip's own objects (xo_shell_arc: the face then leaves
 * them out, kernel/main.c lays xo_shell_arc_disc's pictures where xo_shell_arc_place says, and turns them); the
 * world's light is a picture too (xo_shell_arc_light), that the chip lays in the section's colour. */
#define ARC_APEX 548
#define ARC_RADIUS 1400
#define ARC_STEP 1748                           /* 9.6 degrees between two sections, in 65536ths of a turn. */
#define ARC_DISC 64                             /* The chosen section's disc: its radius. */
static const u8 arc_icons[XO_MENU_SECTIONS] = {XO_ICON_HOME, XO_ICON_PROGRAMS, XO_ICON_GAMEPAD, XO_ICON_PLAY, XO_ICON_FOLDER,
                                              XO_ICON_SETTINGS, XO_ICON_CPU};
/* What each section is for, under its name (Latin-1; said in every language, langues/). */
static const char *const arc_says[XO_MENU_SECTIONS] = {
    "L'essentiel, \xe0 port\xe9" "e de main.", "Les programmes de la cl\xe9.", "Vos consoles et vos parties.",
    "Musique, films et images.", "La cl\xe9, le disque, le r\xe9seau.", "L'\xe9" "cran, le son, le r\xe9seau, les th\xe8mes.",
    "La console et son \xe9tat."};
/* Xenon's brightest lines from blue to red: where each is along the strip (thousandths), and its colour. */
const u32 xo_xenon_lines[XO_XENON_LINES][2] = {{19, 0x0046ffu}, {26, 0x0051ffu}, {48, 0x0071ffu}, {63, 0x0084ffu}, {81, 0x009cffu}, {104, 0x00b7ffu}, {130, 0x00d5ffu}, {144, 0x00e6ffu}, {174, 0x00ffeau}, {311, 0x5aff00u}, {330, 0x6cff00u}, {356, 0x85ff00u}, {563, 0xffc800u}, {593, 0xffad00u}, {641, 0xff7e00u}, {689, 0xff4b00u}, {748, 0xff0000u}, {896, 0xff0000u}, {989, 0xee0000u}};
static u32 arc_chip;                            /* V1.75.0: the chip lays the discs. */

void xo_shell_arc(u32 on) { arc_chip = on != 0u; }

/* `radius` times the sine of an angle in 65536ths of a turn: the table's 1024 steps, and between them. */
static int arc_sine(int angle, int radius) {
    u32 a = (u32)angle & 0xffffu, i = a >> 6;
    int s0 = xo_sine[i & 1023u], s1 = xo_sine[(i + 1u) & 1023u];
    return (s0 + (s1 - s0) * (int)(a & 63u) / 64) * radius / 16384;
}

/* Where a disc `u` 256ths of a place from the arc's top is, on an image of that size: its middle and its radius in
 * sixteenths of a point, how much of it is seen (0 to 255), how much it is the chosen one (0 to 256). 0: not seen. */
u32 xo_shell_arc_place(u32 width, u32 height, int u, int *x16, int *y16, int *radius16, u32 *seen, u32 *lit) {
    int far = u < 0 ? -u : u, angle = u * ARC_STEP / 256, r16 = ARC_RADIUS * 16 * (int)height / 720;
    if (far > 3 * 256 + 128) return 0;
    int near = far < 256 ? 256 - far : 0;        /* 256 at the top, 0 from the next place on. */
    int radius = far <= 256 ? ARC_DISC * 16 - (ARC_DISC - 38) * 16 * far / 256 : far <= 512 ? 38 * 16 - 8 * 16 * (far - 256) / 256
                                                                                           : 30 * 16 - 4 * 16 * (far - 512) / 256;
    *radius16 = radius * (int)height / 720;
    *x16 = (int)width * 8 + arc_sine(angle, r16);
    *y16 = ARC_APEX * 16 * (int)height / 720 + r16 - arc_sine(angle + 16384, r16) - (4 * 16 + 30 * 16 * near / 256) * (int)height / 720;
    *seen = far <= 512 ? 255u - (u32)far * 60u / 512u : far >= 896 ? 0u : 195u - (u32)(far - 512) * 195u / 384u;
    *lit = (u32)near;
    return *seen != 0u;
}

static void arc_strip(struct xo_canvas *c, int x, int y, int w, int h, u32 alpha) {
    int thick = scaled(c, 3) ? scaled(c, 3) : 1;
    for (u32 i = 0; i < XO_XENON_LINES; ++i) xo_paint_fill(c, x + w * (int)xo_xenon_lines[i][0] / 1000, y, thick, h, xo_xenon_lines[i][1], alpha);
}

/* A disc of a section's, whole points (fast: each image of a turn) or between two points (`fine`: a picture the
 * chip will enlarge). */
static void arc_round(struct xo_canvas *c, int x16, int y16, int r16, u32 rgb, u32 alpha, u32 fine) {
    if (fine) {
        xo_paint_disc(c, x16, y16, r16, rgb, alpha);
        return;
    }
    int r = r16 / 16;
    xo_paint_round(c, x16 / 16 - r, y16 / 16 - r, 2 * r, 2 * r, r, rgb, alpha);
}

/* One section's disc: `lit` 0 as any section, 256 as the chosen one (its light around it, its own colour, its
 * pictogram bright). Every size comes from its radius: it is drawn on the face and on pictures of their own. */
static void arc_disc(struct xo_canvas *c, u32 s, int x16, int y16, int radius16, u32 lit, u32 alpha, u32 fine) {
    u32 accent = section_colour(s), light = xo_paint_mix(accent, 0xffffffu, 110u);
    u32 body = xo_paint_mix(CARD, xo_paint_mix(xo_theme_colour(XO_THEME_BOTTOM), accent, 150u), lit);
    int ring = radius16 / 32 < 16 ? 16 : radius16 / 32;
    for (int k = 3; k >= 1 && lit; --k)                  /* Its light, at the top. */
        arc_round(c, x16, y16, radius16 + radius16 * 5 * k / 64, accent, faded(alpha, lit * (u32)(4 - k) * 22u / 256u), fine);
    arc_round(c, x16, y16, radius16, xo_paint_mix(EDGE, light, lit), alpha, fine);
    arc_round(c, x16, y16, radius16 - ring, body, faded(alpha, 215u + lit * 40u / 256u), fine);
    if (lit)                                            /* Lit from above. */
        arc_round(c, x16, y16 - radius16 / 5, radius16 * 3 / 4, light, faded(alpha, lit * 16u / 256u), fine);
    const struct xo_icons *set = radius16 >= 52 * 16 ? &xo_icons_arc : radius16 >= 34 * 16 ? &xo_icons_small : &xo_icons_tiny;
    xo_paint_icon(c, set, arc_icons[s < XO_MENU_SECTIONS ? s : 0u], x16 / 16 - (int)set->size / 2, y16 / 16 - (int)set->size / 2,
                  xo_paint_mix(WHITE, BRIGHT, lit), faded(alpha, 200u + lit * 55u / 256u));
}

/* V1.75.0: a section's disc alone, in the middle of a picture of its own (160 points a side for a disc of 64): as
 * any section, or as the chosen one. The chip lays it, at the size the arc gives it. */
void xo_shell_arc_disc(struct xo_canvas *c, u32 section, u32 chosen) {
    if (!c) return;
    arc_disc(c, section, (int)c->width * 8, (int)c->height * 8, (int)c->width * 16 * ARC_DISC / 160, chosen ? 256u : 0u, 255u, 1);
}

/* V1.75.0: the world's light, white: `width` x `height` points for the whole image (a quarter of its size is
 * enough: the chip enlarges it), each the layer's kind of word (the light, weighed: four times the same byte), at
 * xo_video_offset's places. Bright along the arc, strongest at its top, fading upwards; a little under the edge. */
void xo_shell_arc_light(u32 *points, u32 width, u32 height, u32 pitch) {
    static unsigned short fall[160];                    /* 65535 e^(-k/16). */
    if (!points || !width || !height) return;
    if (!fall[0])
        for (u32 k = 0, v = 65535u; k < 160u; ++k, v = v * 61565u >> 16) fall[k] = (unsigned short)v;
    for (u32 ty = 0; ty < height; ++ty) {
        int y = (int)((2u * ty + 1u) * 360u / height) - (ARC_APEX + ARC_RADIUS);
        for (u32 tx = 0; tx < width; ++tx) {
            int x = (int)((2u * tx + 1u) * 640u / width) - 640;
            u32 square = (u32)(x * x + y * y) * 256u, root = 0;
            for (u32 bit = 1u << 15; bit; bit >>= 1)
                if ((root | bit) * (root | bit) <= square) root |= bit;
            int d16 = (int)root - ARC_RADIUS * 16;      /* Above the edge: positive, in sixteenths. */
            u32 side = (u32)(x * x) / 13283u, near = 22937u + (42598u * (side < 160u ? fall[side] : 0u) >> 16), value;
            if (d16 >= 0) {
                u32 a = (u32)d16 / 9u, b = (u32)d16 / 46u, e = (u32)d16 / 150u;
                value = (58982u * (a < 160u ? fall[a] : 0u) >> 16) + (40632u * (b < 160u ? fall[b] : 0u) >> 16)
                        + (27525u * (e < 160u ? fall[e] : 0u) >> 16);        /* Each alone: their sum is past 32 bits. */
            } else {
                u32 m = (u32)(-d16) / 26u;
                value = 32768u * (m < 160u ? fall[m] : 0u) >> 16;
            }
            if (value > 65535u) value = 65535u;
            value = (value * near >> 16) >> 8;
            points[xo_video_offset(tx, ty, pitch)] = value * 0x01010101u;
        }
    }
}

/* A card: a little poster. A light from the section's colour (each card its own shade of it) down to the dark, the
 * entry's pictogram large and faint at its right, small and clear at its top left, its name at the bottom. */
/* ---- V1.76.0 (the user's "ok ça tourne bien", then the rest of the draft): the arc's cards are pictures ----
 * Each card is one of kernel/art.c's twelve motifs between two colours, its name and what is said of it written at
 * its bottom; five of them across, the row sliding under the chosen one when the section has more; Accueil begins
 * with the games played last ("Reprendre"). The pictures are made once and kept (the kernel lends the memory:
 * xo_shell_art_room), one a face at most: a card not made yet is its two colours, plain, and the face moves until
 * all are made. */
#define ART_KEPT 48u
#define ARC_LEFT 96                             /* The draft's margins. */
#define ARC_CARD_W 200
#define ARC_CARD_H 128
#define ARC_GAP 22
#define ARC_ROW 5u                              /* Cards across. */
#define ARC_ROW_MS 220u                         /* The row sliding to the chosen card. */
static struct {
    u32 *room;                                  /* Lent by the kernel; none: the cards stay plain. */
    u32 words, most, place;                     /* Its size in words; how many places it holds; a place's words. */
    u32 w, h, radius;                           /* A card's size and corners (the pictures made ahead). */
    u32 face;                                   /* The faces drawn, counted: a picture laid on this one is not given away. */
    u32 made_now, wanted, made;                 /* One made for this face; some left to make; made since power-on. */
    u32 all_now;                                /* The first face of all: every card's picture at once (the menu may
                                                 * then be drawn only when it changes: the Wi-Fi being joined). */
    struct {
        u32 used, face, motif, high, low, seed, w, h;
    } kept[ART_KEPT];
} art;
static struct {
    u32 known, section, from, to, ms;           /* Where the row is, in 256ths of a card; where it goes, since when. */
} arc_row;
/* V1.77.0: the card or the tile the last face drew chosen: where it is and what its picture is made of (the launch
 * grows that picture over the screen); and the launch's own face, while a program is being started. */
static struct {
    u32 valid, motif, high, low, seed;
    int x, y, w, h;
} launched;
static struct {
    char name[64], detail[48];
} launching;

void xo_shell_art_room(u32 *room, u32 words) {
    art.room = room;
    art.words = room ? words : 0u;
    art.w = art.h = art.most = art.place = art.wanted = 0;
}

/* The places are a card's size on this image (xo_shell_face says it): a picture as large or smaller fits one. */
static void art_places(u32 words) {
    if (words == art.place || !words) return;
    art.place = words;
    art.most = art.words / words < ART_KEPT ? art.words / words : ART_KEPT;
    for (u32 k = 0; k < ART_KEPT; ++k) art.kept[k].used = 0;
}

u32 xo_shell_art_made(void) { return art.made; }

/* A card's picture, or 0 while it is not made. `make` 1 (a face being drawn): one is made a face, in a free place
 * or the place of the one unused for the longest; `make` 2 (xo_shell_art_ahead): in a free place only. */
static const u32 *art_of(u32 w, u32 h, u32 motif, u32 high, u32 low, u32 seed, u32 radius, u32 make) {
    if (!art.room || !w || !h || w > XO_ART_WIDEST || h > XO_ART_WIDEST || w * h > art.place) return 0;
    u32 spare = art.most, oldest = art.most;
    for (u32 k = 0; k < art.most; ++k) {
        if (!art.kept[k].used) {
            if (spare == art.most) spare = k;
        } else if (art.kept[k].motif == motif && art.kept[k].high == high && art.kept[k].low == low && art.kept[k].seed == seed
                   && art.kept[k].w == w && art.kept[k].h == h) {
            if (make != 2u) art.kept[k].face = art.face;
            return art.room + k * art.place;
        } else if (art.kept[k].face != art.face
                   && (oldest == art.most || art.face - art.kept[k].face > art.face - art.kept[oldest].face)) {
            oldest = k;
        }
    }
    u32 at = spare < art.most ? spare : make == 1u ? oldest : art.most;
    if (at >= art.most || !make) return 0;
    if (art.made_now && !(art.all_now && make == 1u)) {
        art.wanted++;
        return 0;
    }
    xo_art_draw(art.room + at * art.place, w, h, motif, high, low, seed, radius);
    art.kept[at].w = w;
    art.kept[at].h = h;
    art.kept[at].used = 1;
    art.kept[at].face = art.face;
    art.kept[at].motif = motif;
    art.kept[at].high = high;
    art.kept[at].low = low;
    art.kept[at].seed = seed;
    art.made_now = 1;
    art.made++;
    return art.room + at * art.place;
}

static u32 text_sum(const char *text) {
    u32 sum = 0x811c9dc5u;
    for (u32 i = 0; text && text[i]; ++i) sum = (sum ^ (u8)text[i]) * 0x01000193u;
    return sum;
}

/* The motif of a card that says what it is by its pictogram. */
static const u8 art_by_icon[XO_ICON_COUNT] = {
    [XO_ICON_HOME] = XO_ART_SUN,          [XO_ICON_GAMEPAD] = XO_ART_ROBOT,      [XO_ICON_MUSIC] = XO_ART_SOUND,
    [XO_ICON_IMAGE] = XO_ART_MOUNTAINS,   [XO_ICON_DISC] = XO_ART_RECORD,        [XO_ICON_FOLDER] = XO_ART_SHEET,
    [XO_ICON_USB] = XO_ART_CRYSTAL,       [XO_ICON_HARDDISK] = XO_ART_CITY,      [XO_ICON_WIFI] = XO_ART_WAVES,
    [XO_ICON_CABLE] = XO_ART_ORBITS,      [XO_ICON_GLOBE] = XO_ART_GLOBE,        [XO_ICON_DESKTOP] = XO_ART_CITY,
    [XO_ICON_SETTINGS] = XO_ART_ORBITS,   [XO_ICON_SPARKLES] = XO_ART_CRYSTAL,   [XO_ICON_VOLUME] = XO_ART_SOUND,
    [XO_ICON_KEYBOARD] = XO_ART_CITY,     [XO_ICON_TOOL] = XO_ART_ORBITS,        [XO_ICON_CPU] = XO_ART_CITY,
    [XO_ICON_THERMOMETER] = XO_ART_SUN,   [XO_ICON_MEMORY] = XO_ART_CITY,        [XO_ICON_INFO] = XO_ART_SHEET,
    [XO_ICON_POWER] = XO_ART_SUN,         [XO_ICON_PROGRAMS] = XO_ART_ORBITS,    [XO_ICON_PLAY] = XO_ART_ROAD,
    [XO_ICON_FORGET] = XO_ART_WAVES,      [XO_ICON_ALERT] = XO_ART_SUN,          [XO_ICON_NETWORK] = XO_ART_ORBITS,
    [XO_ICON_VIDEO] = XO_ART_ROAD,        [XO_ICON_PALETTE] = XO_ART_WAVES,      [XO_ICON_MOON] = XO_ART_MOUNTAINS,
    [XO_ICON_FILE] = XO_ART_SHEET,        [XO_ICON_TEXT] = XO_ART_SHEET,         [XO_ICON_LOCK] = XO_ART_CRYSTAL,
    [XO_ICON_QUESTION] = XO_ART_SHEET,    [XO_ICON_CHECK] = XO_ART_SHEET,        [XO_ICON_LINK] = XO_ART_GLOBE,
    [XO_ICON_PAUSE] = XO_ART_SOUND,       [XO_ICON_NEXT] = XO_ART_SOUND,         [XO_ICON_PREVIOUS] = XO_ART_SOUND,
    [XO_ICON_MOUSE] = XO_ART_ROBOT,
};
/* The colours of a card that is a game or a program: its name picks them, and its motif. */
#define ART_PAIRS 12u
static const u32 art_pairs[ART_PAIRS][2] = {
    {0xff5f6du, 0x3a1c71u}, {0xf7971eu, 0x5b247au}, {0x11998eu, 0x1c2a5eu}, {0xf2994au, 0x4a1942u}, {0x00c6ffu, 0x0b2a6fu},
    {0x7f00ffu, 0x16003bu}, {0xff512fu, 0x3b0d54u}, {0x43cea2u, 0x185a9du}, {0xf5af19u, 0x3d1e6du}, {0x56ccf2u, 0x2f1a6bu},
    {0xff6ec4u, 0x3b1a78u}, {0xf9d423u, 0xa01a58u}};

/* A colour's hue turned by `turn` (1536 a whole turn), as bright and as vivid as it was: a section's cards are
 * its colour and the two beside it. */
static u32 hue_turned(u32 rgb, int turn) {
    int r = (int)((rgb >> 16) & 255u), g = (int)((rgb >> 8) & 255u), b = (int)(rgb & 255u);
    int most = r > g ? (r > b ? r : b) : (g > b ? g : b), least = r < g ? (r < b ? r : b) : (g < b ? g : b), c = most - least, hue;
    if (!c) return rgb;
    if (most == r) hue = (g - b) * 256 / c + 1536;
    else if (most == g) hue = (b - r) * 256 / c + 512;
    else hue = (r - g) * 256 / c + 1024;
    hue = ((hue + turn) % 1536 + 1536) % 1536;
    int within = hue % 512 - 256, x = c * (256 - (within < 0 ? -within : within)) / 256, sixth = hue / 256;
    int red = sixth == 0 || sixth == 5 ? c : sixth == 1 || sixth == 4 ? x : 0;
    int green = sixth == 1 || sixth == 2 ? c : sixth == 0 || sixth == 3 ? x : 0;
    int blue = sixth == 3 || sixth == 4 ? c : sixth == 2 || sixth == 5 ? x : 0;
    return ((u32)(red + least) << 16) | ((u32)(green + least) << 8) | (u32)(blue + least);
}

/* A game's name up to its first mark ("Name (Europe)": "Name"). */
static void plain_name(char *out, u32 room, const char *name) {
    u32 n = 0;
    for (; name && name[n] && n + 1u < room && !(n && name[n] == ' ' && (name[n + 1u] == '(' || name[n + 1u] == '[')); ++n)
        out[n] = name[n];
    out[n] = 0;
}

/* What a card of the arc shows: its name, what is said under it, its picture. */
struct arc_look {
    const char *label, *detail;
    u32 motif, high, low, seed, recent;
    u32 part;                                   /* V1.77.0: how far it was left, in thousandths (0: not said). */
    char named[64];
};

static void arc_look_of(u32 section, u32 entry, struct arc_look *l) {
    u32 recents = section == XO_MENU_SECTION_HOME ? xo_menu_recents() : 0u, icon = xo_menu_entry_icon(section, entry);
    u32 accent = section < 7u && xo_theme_given(XO_THEME_SECTION + section) ? xo_theme_colour(XO_THEME_SECTION + section)
                                                                             : colours()->accent;
    l->recent = entry < recents;
    l->part = l->recent ? xo_menu_recent_part(entry) : 0u;
    if (l->recent) {                                    /* A game played: its name up to its first mark, its console; */
        plain_name(l->named, sizeof(l->named), xo_menu_recent_label(entry));     /* V1.77.0: a film, a sound: what it is. */
        l->label = l->named;
        l->detail = xo_lang(xo_menu_recent_console(entry));
    } else {
        l->label = xo_lang(xo_menu_entry_label(section, entry));
        l->detail = xo_lang(xo_menu_entry_detail(section, entry));
    }
    if (l->detail && !l->detail[0]) l->detail = 0;
    l->seed = text_sum(l->label);
    if (l->recent || section == XO_MENU_SECTION_GAMES || section == XO_MENU_SECTION_PROGRAMS) {
        const u32 *pair = art_pairs[(l->seed >> 8) % ART_PAIRS];
        u32 own = l->recent || section == XO_MENU_SECTION_GAMES;        /* A game: its own colours; a program: the section's too. */
        l->motif = (l->seed >> 16) % XO_ART_MOTIFS;
        if (l->recent && xo_menu_recent_kind(entry) == 2u) {            /* V1.77.0, a film: a landscape, a road, a sky. */
            static const u8 scenes[6] = {XO_ART_ROAD, XO_ART_MOUNTAINS, XO_ART_SUN, XO_ART_CITY, XO_ART_ORBITS, XO_ART_WAVES};
            l->motif = scenes[(l->seed >> 16) % 6u];
        } else if (l->recent && xo_menu_recent_kind(entry) == 3u) {     /* A sound: its bars, or a record. */
            l->motif = (l->seed >> 16) & 1u ? XO_ART_SOUND : XO_ART_RECORD;
        }
        l->high = own ? pair[0] : xo_paint_mix(accent, pair[0], 96u);
        l->low = own ? pair[1] : xo_paint_mix(xo_theme_colour(XO_THEME_BOTTOM), hue_turned(l->high, -170), 120u);
    } else {                                            /* The section's colour, the one before it, the one after. */
        l->motif = icon < XO_ICON_COUNT ? art_by_icon[icon] : XO_ART_SHEET;
        if (icon < XO_ICON_COUNT && xo_ui_tile_object(icon, 0)) l->motif = XO_ART_MOTIFS + icon;     /* V1.86.0. */
        l->high = xo_paint_mix(hue_turned(accent, entry % 3u == 1u ? -120 : entry % 3u == 2u ? 110 : 0), 0xffffffu, entry & 1u ? 40u : 0u);
        l->low = xo_paint_mix(xo_theme_colour(XO_THEME_BOTTOM), hue_turned(l->high, -170), 120u);
    }
}

/* V1.76.0: small capitals set apart, for what names a place or a row. */
static void spaced_text(struct xo_canvas *c, const struct xo_font *font, int x, int y, const char *text, u32 rgb, u32 alpha) {
    for (u32 i = 0; text && text[i]; ++i) {
        u8 l = (u8)text[i];
        char one[2] = {(char)((l >= 'a' && l <= 'z') || (l >= 0xe0u && l != 0xf7u && l != 0xffu) ? l - 32u : l), 0};
        x += (int)xo_paint_text(c, font, x, y, one, rgb, alpha) + scaled(c, 3);
    }
}

static void arc_card(struct xo_canvas *c, const struct fonts *f, int x, int y, int w, int h, u32 section, u32 entry, u32 chosen,
                     const struct xo_font *font, u32 alpha) {
    const struct palette *p = colours();
    struct arc_look l;
    int r = scaled(c, 18), mark = (int)f->marks->size;
    u32 shadow = xo_theme_value(XO_THEME_SHADOW), ready = xo_menu_entry_ready(section, entry);
    u32 ink_alpha = ready ? alpha : faded(alpha, 110u);
    arc_look_of(section, entry, &l);
    if (chosen) y -= scaled(c, 6);                      /* The chosen card: raised, lit, framed. */
    if (shadow) xo_paint_round(c, x + scaled(c, 3), y + scaled(c, 7), w, h, r, 0x000000u, faded(alpha, shadow * 3u / 4u));
    if (chosen) halo_of(c, x, y, w, h, r, p->accent, alpha);
    art.w = (u32)w;                                     /* What xo_shell_art_ahead makes. */
    art.h = (u32)h;
    art.radius = (u32)r;
    if (chosen) {                                       /* V1.77.0: what a launch starts from. */
        launched.valid = 1;
        launched.motif = l.motif;
        launched.high = l.high;
        launched.low = l.low;
        launched.seed = l.seed;
        launched.x = x;
        launched.y = y;
        launched.w = w;
        launched.h = h;
    }
    const u32 *picture = art_of((u32)w, (u32)h, l.motif, l.high, l.low, l.seed, (u32)r, 1u);
    if (picture) {
        xo_paint_picture(c, x, y, (u32)w, (u32)h, picture, ready ? alpha : faded(alpha, 150u));
    } else {                                            /* Not made yet (or no memory lent): its two colours. */
        xo_paint_round(c, x, y, w, h, r, xo_paint_mix(l.low, 0x05060du, 150u), alpha);
        xo_paint_round(c, x, y, w, 2 * r, r, l.high, alpha);
        for (int k = 0, bands = 16, from = y + r, rows = h - 2 * r; k < bands; ++k)
            xo_paint_fill(c, x, from + rows * k / bands, w, rows * (k + 1) / bands - rows * k / bands,
                          xo_paint_mix(l.high, xo_paint_mix(l.low, 0x05060du, 150u), (u32)(k * 256 / bands)), alpha);
    }
    /* A console's logo when it has one, a program's own pictogram: over the picture, at its top. */
    u32 lw = 0, lh = 0;
    const u32 *logo = l.recent ? xo_menu_recent_logo(entry, &lw, &lh) : xo_menu_entry_logo(section, entry, &lw, &lh);
    const u8 *own = l.recent ? 0 : xo_menu_entry_picture(section, entry, (u32)mark);
    if (logo && ((int)lw > w - scaled(c, 16) || (int)lh > h - (int)f->small->height - scaled(c, 18))) logo = 0;
    if (logo) {
        xo_paint_picture(c, x + (w - (int)lw) / 2, y + scaled(c, 8), lw, lh, logo, ink_alpha);
    } else if (own) {
        xo_paint_round(c, x + scaled(c, 8), y + scaled(c, 8), mark + scaled(c, 8), mark + scaled(c, 8), scaled(c, 10), 0x05060du, faded(alpha, 110u));
        xo_paint_mask(c, x + scaled(c, 12), y + scaled(c, 12), (u32)mark, (u32)mark, own, ((u32)mark + 1u) / 2u, 0xffffffu, ink_alpha);
    } else if (!picture) {
        xo_paint_icon(c, f->marks, xo_menu_entry_icon(section, entry), x + scaled(c, 12), y + scaled(c, 10), 0xffffffu, ink_alpha);
    }
    char text[48];
    int room = w - scaled(c, 28), ty = y + h - scaled(c, l.part ? 13 : 9) - (int)font->height - (l.detail ? (int)f->small->height - scaled(c, 3) : 0);
    fit(text, sizeof(text), l.label, font, (u32)room - 1u);
    xo_paint_text(c, font, x + scaled(c, 14), ty, text, 0xffffffu, ink_alpha);
    xo_paint_text(c, font, x + scaled(c, 14) + 1, ty, text, 0xffffffu, ink_alpha);         /* Once more beside itself: heavier. */
    if (l.detail) {
        fit(text, sizeof(text), l.detail, f->small, (u32)room);
        xo_paint_text(c, f->small, x + scaled(c, 14), ty + (int)font->height - scaled(c, 3), text, 0xffffffu, faded(ink_alpha, 184u));
    }
    if (l.part) {                                       /* V1.77.0: how far it was left: a line along its bottom. */
        int line_x = x + scaled(c, 14), line_w = w - scaled(c, 28), thick = scaled(c, 3) ? scaled(c, 3) : 1;
        xo_paint_round(c, line_x, y + h - scaled(c, 7), line_w, thick, thick / 2, 0xffffffu, faded(ink_alpha, 60u));
        xo_paint_round(c, line_x, y + h - scaled(c, 7), line_w * (int)l.part / 1000, thick, thick / 2, p->light, ink_alpha);
    }
    xo_paint_frame(c, x, y, w, h, r, chosen ? scaled(c, 3) : scaled(c, 1) ? scaled(c, 1) : 1, chosen ? p->light : 0xffffffu,
                   chosen ? alpha : faded(alpha, 46u));
}

/* Where the row is now, in 256ths of a card. */
static int arc_row_at(u32 now, u32 motion) {
    u32 e = eased(now, arc_row.ms, ARC_ROW_MS, motion);
    return (int)arc_row.from + ((int)arc_row.to - (int)arc_row.from) * (int)e / 256;
}

/* V1.76.0: a picture made ahead, while nothing moves, for a card of any section the arc may turn to: 1 when one
 * was made (the kernel asks again at the next image), 0 when none is left to make or there is no room for more. */
u32 xo_shell_art_ahead(void) {
    u32 before = art.made;
    if (!art.room || !art.w || xo_theme_value(XO_THEME_LAYOUT) != 3u) return 0;
    art.made_now = 0;
    for (u32 s = 0; s < XO_MENU_SECTIONS && art.made == before; ++s) {
        u32 count = xo_menu_entries(s);
        for (u32 i = 0; i < count && i <= ARC_ROW && art.made == before; ++i) {
            struct arc_look l;
            arc_look_of(s, i, &l);
            art_of(art.w, art.h, l.motif, l.high, l.low, l.seed, art.radius, 2u);
        }
    }
    art.made_now = 0;
    return art.made != before;
}

static void arc_face(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 alpha) {
    u32 section = shell.section, selection = shell.selection;
    u32 e = eased(now, shell.slide_ms, XO_SHELL_SLIDE_MS, motion);
    int left = scaled(c, ARC_LEFT), shift = (shell.slide_dir ? 1 : -1) * scaled(c, 120) * (int)(256u - e) / 256;
    u32 a = faded(alpha, 64u + e * 3u / 4u);
    const struct xo_font *display = c->height >= 720u ? &xo_font_display : f->title;
    /* Where the section is in the round, in small capitals; its name, large and light; what it is for; xenon's
     * lines. */
    char place[48];
    u32 n = put_text(place, sizeof(place), 0, xo_lang(xo_menu_section_label(XO_MENU_SECTION_HOME)));
    n = put_text(place, sizeof(place), n, " \xb7 ");
    n = put_number(place, sizeof(place), n, section + 1u);
    n = put_text(place, sizeof(place), n, " / ");
    put_number(place, sizeof(place), n, XO_MENU_SECTIONS);
    spaced_text(c, f->small, left, scaled(c, 84), place, GREY, a);
    int title_y = scaled(c, 104), told_y = title_y + (int)display->height + scaled(c, 2);
    xo_paint_text(c, display, left - scaled(c, 4) + shift, title_y, xo_lang(xo_menu_section_label(section)), WHITE, a);
    xo_paint_text(c, f->body, left + shift, told_y, xo_lang(arc_says[section < XO_MENU_SECTIONS ? section : 0u]), GREY, a);
    arc_strip(c, left + shift, told_y + (int)f->body->height + scaled(c, 8), scaled(c, 230), scaled(c, 9), faded(a, 235u));
    /* The section's entries: one row of pictures, five across; it slides to keep the chosen one among them. */
    u32 count = xo_menu_entries(section), recents = section == XO_MENU_SECTION_HOME ? xo_menu_recents() : 0u;
    if (count) {
        int w = scaled(c, ARC_CARD_W), h = scaled(c, ARC_CARD_H), gap = scaled(c, ARC_GAP), y0 = scaled(c, 298);
        u32 first = count <= ARC_ROW || selection < 2u ? 0u : selection - 2u > count - ARC_ROW ? count - ARC_ROW : selection - 2u;
        if (!arc_row.known || arc_row.section != section) {
            arc_row.known = 1;
            arc_row.section = section;
            arc_row.from = arc_row.to = first * 256u;
            arc_row.ms = now - ARC_ROW_MS;
        } else if (first * 256u != arc_row.to) {
            arc_row.from = (u32)arc_row_at(now, motion);
            arc_row.to = first * 256u;
            arc_row.ms = now;
        }
        int at = arc_row_at(now, motion);
        const struct xo_font *font = f->small;          /* The names in the small letters, made heavier: the draft's. */
        if (recents)
            spaced_text(c, f->small, left + shift - at * (w + gap) / 256, scaled(c, 262), xo_lang("Reprendre"), GREY, a);
        for (u32 pass = 0; pass < 2u; ++pass) {         /* The chosen card last, over its neighbours. */
            for (u32 i = 0; i < count; ++i) {
                int x = left + shift + ((int)i * 256 - at) * (w + gap) / 256;
                if ((i == selection) != pass || x + w <= 0 || x >= (int)c->width) continue;
                u32 ai = a, shown = x >= left - gap && x + w <= (int)c->width - left + gap;
                int dy = arriving(c, now, i > first ? i - first : 0u, motion, &ai);
                if (!shown) ai = faded(ai, 96u);         /* Past the five: the row goes on that way. */
                arc_card(c, f, x, y0 + dy, w, h, section, i, pass, font, ai);
                if (shown && (!pass || !dy)) hit_add(x, y0, w, h, XO_SHELL_HIT_CARD, i, selection);
            }
        }
    }
    /* The sections on the arc. While it turns, each is on its way from its place before. The chip may lay them
     * itself (xo_shell_arc): they are then left out here, but for where a mouse finds them. */
    int turning = (int)(256u - e) * (shell.slide_dir ? 1 : -1);
    for (u32 pass = 0; pass < 2u; ++pass) {             /* The one at the top last, over its neighbours. */
        for (u32 s = 0; s < XO_MENU_SECTIONS; ++s) {
            int d = (int)((s + XO_MENU_SECTIONS + 3u - section) % XO_MENU_SECTIONS) - 3, x16, y16, radius;
            u32 seen, lit;
            if ((d == 0) != pass || !xo_shell_arc_place(c->width, c->height, d * 256 + (arc_chip ? 0 : turning), &x16, &y16, &radius, &seen, &lit))
                continue;
            if (!arc_chip) arc_disc(c, s, x16, y16, radius, lit, faded(alpha, seen), 0);
            hit_add((x16 - radius) / 16, (y16 - radius) / 16, radius / 8, radius / 8, XO_SHELL_HIT_TAB, s, 0);
            if (!d) {
                const char *name = xo_lang(xo_menu_section_label(s));
                xo_paint_text(c, f->body, x16 / 16 - (int)xo_text_width(f->body, name) / 2, (y16 + radius) / 16 + scaled(c, 10), name, BRIGHT,
                              faded(alpha, e > 255u ? 255u : e));
            }
        }
    }
    static const struct key keys[2] = {{(1u << XO_BUTTON_LB) | (1u << XO_BUTTON_RB), "Sections"}, {1u << XO_BUTTON_A, "Ouvrir"}};
    static const struct key again[2] = {{(1u << XO_BUTTON_LB) | (1u << XO_BUTTON_RB), "Sections"}, {1u << XO_BUTTON_A, "Reprendre"}};
    keys_line(c, f, left, (int)c->height - scaled(c, 58), selection < recents ? again : keys, 2u, alpha);
}

static void sections_face(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 alpha) {
    u32 section = xo_menu_section(), selection = xo_menu_selection();
    if (section != shell.section) {
        shell.slide_from = shell.section;
        shell.slide_dir = (section == (shell.section + 1u) % XO_MENU_SECTIONS) ? 1u : 0u;
        shell.section = section;
        shell.slide_ms = now;
        shell.grow_ms = now;
    }
    if (selection != shell.selection) {
        shell.selection = selection;
        if (!apart.on) shell.grow_ms = now;     /* V1.66.0: apart, the chip grows it. */
    }
    apart.valid = 0;
    if (xo_theme_value(XO_THEME_LAYOUT) == 3u) {         /* V1.74.0: the arc, for every section. */
        arc_face(c, f, now, motion, alpha);
        return;
    }
    tabs(c, f, now, motion, alpha);
    /* The section's title and cards slide in from the side they come from. */
    u32 e = eased(now, shell.slide_ms, XO_SHELL_SLIDE_MS, motion);
    int shift = scaled(c, 120) * (int)(256u - e) / 256 * (shell.slide_dir ? 1 : -1);
    u32 a = faded(alpha, 64u + e * 3u / 4u);
    u32 layout = xo_theme_value(XO_THEME_LAYOUT);
    if (section == XO_MENU_SECTION_HOME && layout) {             /* V1.54.0: B or C. */
        if (layout == 1u) home_vitrine(c, f, now, motion, a, shift);
        else home_tiles(c, f, now, motion, a, shift);
        static const struct key home_keys[2] = {{(1u << XO_BUTTON_LB) | (1u << XO_BUTTON_RB), "Sections"},
                                                {1u << XO_BUTTON_A, "Ouvrir"}};
        hint_bar(c, f, home_keys, 2u, alpha);
        return;
    }
    title_text(c, f->title, scaled(c, 64) + shift, scaled(c, 150), xo_lang(xo_menu_section_label(section)), WHITE, a);
    u32 count = xo_menu_entries(section);
    if (!count) return;
    int size = count <= 5u ? scaled(c, 196) : scaled(c, 160), gap = count <= 5u ? scaled(c, 28) : scaled(c, 24);
    u32 per_row = 1, grid_rows = 1;
    xo_menu_grid(count, 0, &grid_rows, &per_row);               /* V1.51.1: as the cross goes. */
    int rows = (int)grid_rows;
    int area_top = scaled(c, 226), area_h = (int)c->height - scaled(c, 84) - area_top;
    int y0 = area_top + (area_h - rows * size - (rows - 1) * gap) / 2;
    u32 grow = eased(now, shell.grow_ms, XO_SHELL_GROW_MS, motion);
    for (u32 i = 0; i < count; ++i) {
        u32 row = i / per_row, in_row = row ? count - per_row : per_row, col = i % per_row;
        int total = (int)in_row * size + ((int)in_row - 1) * gap;
        int x = ((int)c->width - total) / 2 + (int)col * (size + gap) + shift;
        int y = y0 + (int)row * (size + gap);
        u32 ai = a;
        int dy = arriving(c, now, i, motion, &ai);      /* V1.54.1. */
        if (i != selection) card(c, f, x, y + dy, size, section, i, 0, 0, ai);
        hit_add(x, y, size, size, XO_SHELL_HIT_CARD, i, selection);
    }
    if (selection < count) {                    /* The chosen card last: it may grow over its neighbours. */
        u32 row = selection / per_row, in_row = row ? count - per_row : per_row, col = selection % per_row;
        int total = (int)in_row * size + ((int)in_row - 1) * gap;
        u32 ai = a;
        int dy = arriving(c, now, selection, motion, &ai);
        int cx = ((int)c->width - total) / 2 + (int)col * (size + gap) + shift, cy = y0 + (int)row * (size + gap) + dy;
        if (apart.on) {
            /* V1.66.0: as any other card; where it is kept, once everything is at rest. */
            card(c, f, cx, cy, size, section, selection, 0, 0, ai);
            apart.valid = !shift && !dy && ai >= 254u && alpha == 255u;
            apart.row = apart.tile = 0;
            apart.section = section;
            apart.index = selection;
            apart.x = cx;
            apart.y = cy;
            apart.size = size;
        } else {
            card(c, f, cx, cy, size, section, selection, 1, grow, ai);
        }
    }
    static const struct key keys[2] = {{(1u << XO_BUTTON_LB) | (1u << XO_BUTTON_RB), "Sections"}, {1u << XO_BUTTON_A, "Ouvrir"}};
    hint_bar(c, f, keys, 2u, alpha);
}

/* ---- the pages: a page's text screen, read ---- */
#define RUNS 128u
#define RUN_BYTES 100u
enum { LAYOUT_COLUMNS, LAYOUT_DIALOG, LAYOUT_LIST };
struct run {
    u32 row, col, colour;
    char text[RUN_BYTES];
};
static struct {
    u32 sum, layout, alert, rows_used;
    char title[80];
    u32 runs;
    struct run run[RUNS];
    u32 keys;
    struct key key[XO_VIEW_KEYS];
    struct xo_view view;                    /* A list or a dialog, described as a page would. */
} page;

/* One row of the text screen, its trailing blanks cut; the colour of each cell. */
static u32 read_row(u32 row, char *text, u8 *colour, u32 room) {
    u32 cols = xo_console_cols(), end = 0;
    if (cols + 1u > room) cols = room - 1u;
    for (u32 k = 0; k < cols; ++k) {
        u32 cell = xo_console_peek(row, k);
        text[k] = (char)(cell & 0xffu);
        if (!text[k]) text[k] = ' ';
        colour[k] = (u8)((cell >> 8) & 0xffu);
        if (text[k] != ' ') end = k + 1u;
    }
    text[end] = 0;
    return end;
}

static u32 tone_of(u32 colour) {
    return colour == XO_AMBER || colour == XO_RED ? XO_TONE_ALERT : colour == XO_GREEN ? XO_TONE_GOOD
         : colour == XO_GREY ? XO_TONE_DIM : colour == XO_TITLE ? XO_TONE_STRONG : XO_TONE_NORMAL;
}

/* The buttons a word names, or 0; 1 for a word that only joins two. */
static u32 button_word(const char *w, u32 n) {
    static const struct { const char *word; u32 buttons; } names[] = {
        {"A", 1u << XO_BUTTON_A}, {"B", 1u << XO_BUTTON_B}, {"X", 1u << XO_BUTTON_X}, {"Y", 1u << XO_BUTTON_Y},
        {"LB", 1u << XO_BUTTON_LB}, {"RB", 1u << XO_BUTTON_RB}, {"START", 1u << XO_BUTTON_START},
        {"BACK", 1u << XO_BUTTON_BACK}, {"GUIDE", 1u << XO_BUTTON_GUIDE}, {"CROIX", 1u << XO_BUTTON_CROSS},
        {"HAUT", 1u << XO_BUTTON_CROSS}, {"BAS", 1u << XO_BUTTON_CROSS}, {"GAUCHE", 1u << XO_BUTTON_CROSS},
        {"DROITE", 1u << XO_BUTTON_CROSS}, {"ET", 1u << 31}, {"OU", 1u << 31}, {"ENSEMBLE", 1u << 31},
    };
    for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        u32 k = 0;
        while (k < n && names[i].word[k] == w[k]) k++;
        if (k == n && !names[i].word[k]) return names[i].buttons;
    }
    return 0;
}

/* A line of buttons ("A : OUVRIR     B : RETOUR"): its keys, 1; else 0. */
static u32 parse_keys(const char *line, struct key *out, u32 *count) {
    u32 i = 0, found = 0, any = 0, made = *count;
    while (line[i] == ' ') i++;
    if (!line[i]) return 0;
    struct key k[XO_VIEW_KEYS];
    u32 n = 0;
    while (line[i]) {
        /* A piece: up to two spaces in a row. */
        u32 start = i, end = i;
        while (line[end] && !(line[end] == ' ' && line[end + 1u] == ' ')) end++;
        u32 colon = start;
        while (colon + 2u < end && !(line[colon] == ' ' && line[colon + 1u] == ':' && line[colon + 2u] == ' ')) colon++;
        u32 buttons = 0;
        if (colon + 2u < end) {
            for (u32 w = start; w < colon;) {
                while (w < colon && (line[w] == ' ' || line[w] == ',')) w++;
                u32 we = w;
                while (we < colon && line[we] != ' ' && line[we] != ',') we++;
                if (we > w) {
                    u32 b = button_word(line + w, we - w);
                    if (!b) return 0;
                    buttons |= b;
                }
                w = we;
            }
            buttons &= ~(1u << 31);
            if (!buttons) return 0;
            any = 1;
            start = colon + 3u;
        } else if (line[start] != '(') {
            return 0;
        }
        if (n < XO_VIEW_KEYS) {
            char words[64];
            u32 w = 0;
            for (u32 p = start; p < end && w + 1u < sizeof(words); ++p) words[w++] = line[p];
            words[w] = 0;
            k[n].buttons = buttons;
            xo_french_line(words, k[n].label, sizeof(k[n].label), 1);
            n++;
        }
        found = 1;
        i = end;
        while (line[i] == ' ') i++;
    }
    if (!found || !any) return 0;                   /* "(DOSSIER VIDE)" alone is no line of buttons. */
    for (u32 j = 0; j < n && made < XO_VIEW_KEYS; ++j) {
        out[made].buttons = k[j].buttons;
        copy(out[made].label, sizeof(out[made].label), k[j].label);
        made++;
    }
    *count = made;
    return found;
}

static u32 screen_sum(void) {
    u32 sum = 2166136261u;
    for (u32 r = 0; r < xo_console_rows(); ++r)
        for (u32 k = 0; k < xo_console_cols(); ++k) sum = (sum ^ xo_console_peek(r, k)) * 16777619u;
    return sum;
}

/* The text screen's page, read once whenever it changes. */
static void read_page(void) {
    u32 sum = screen_sum() + xo_lang_sets() * 0x9e3779b9u;      /* V1.51.0: another language, read again. */
    if (sum == page.sum) return;
    page.sum = sum;
    page.runs = page.keys = page.alert = page.rows_used = 0;
    page.view.rows = page.view.lines = page.view.keys = page.view.gauges = 0;
    page.view.place[0] = page.view.empty[0] = 0;
    char text[XO_CONSOLE_MAX_COLS + 1u];
    u8 colour[XO_CONSOLE_MAX_COLS + 1u];
    u32 rows = xo_console_rows();
    if (rows > XO_CONSOLE_MAX_ROWS) rows = XO_CONSOLE_MAX_ROWS;
    read_row(0, text, colour, sizeof(text));
    u32 at = 0;
    while (text[at] == ' ') at++;
    drawn_line(text + at, page.title, sizeof(page.title), 1);
    /* Which rows are lines of buttons, which is chosen ("> "), which hold columns. */
    u32 keyed[XO_CONSOLE_MAX_ROWS], chosen = 0xffffffffu, tabular = 0, body = 0, indented = 0;
    for (u32 r = 0; r < XO_CONSOLE_MAX_ROWS; ++r) keyed[r] = 0;
    for (u32 r = 1; r < rows; ++r) {
        u32 end = read_row(r, text, colour, sizeof(text));
        if (!end) continue;
        if (parse_keys(text, page.key, &page.keys)) {
            keyed[r] = 1;
            continue;
        }
        body++;
        page.rows_used = r;
        if (text[0] == '>' && text[1] == ' ' && chosen == 0xffffffffu) chosen = r;
        if (text[0] == ' ' && text[1] == ' ' && text[2] != ' ') indented++;
        u32 first = 0;
        while (text[first] == ' ') first++;
        for (u32 k = first; k + 1u < end; ++k)
            if (text[k] == ' ' && text[k + 1u] == ' ') tabular = 1;     /* Columns: not a sentence. */
        if (first > 2u) tabular = 1;
        for (u32 k = 0; k < end; ++k)
            if (colour[k] == XO_AMBER || colour[k] == XO_RED) page.alert = 1;
    }
    (void)indented;
    /* A question: A and B, or B to cancel; a few sentences, no columns. */
    u32 has_a = 0, has_b = 0, cancel = 0;
    for (u32 i = 0; i < page.keys; ++i) {
        if (page.key[i].buttons & (1u << XO_BUTTON_A)) has_a = 1;
        if (page.key[i].buttons & (1u << XO_BUTTON_B)) {
            has_b = 1;
            if (page.key[i].label[0] == 'A' && page.key[i].label[1] == 'n') cancel = 1;     /* "Annuler". */
        }
    }
    page.layout = chosen != 0xffffffffu ? LAYOUT_LIST
                : (!tabular && body && body <= 10u && ((has_a && has_b) || cancel)) ? LAYOUT_DIALOG : LAYOUT_COLUMNS;
    struct xo_view *v = &page.view;
    copy(v->title, sizeof(v->title), page.title);
    if (page.layout == LAYOUT_LIST) {
        /* The block of rows around the chosen one; the lines before it, a
         * subtitle; after it, notes. */
        u32 top = chosen, bottom = chosen;
        while (top > 1u) {
            read_row(top - 1u, text, colour, sizeof(text));
            if (keyed[top - 1u] || !((text[0] == ' ' && text[1] == ' ' && text[2] && text[2] != ' ') || (text[0] == '>' && text[1] == ' ')))
                break;
            top--;
        }
        while (bottom + 1u < rows) {
            read_row(bottom + 1u, text, colour, sizeof(text));
            if (keyed[bottom + 1u] || !((text[0] == ' ' && text[1] == ' ' && text[2] && text[2] != ' ') || (text[0] == '>' && text[1] == ' ')))
                break;
            bottom++;
        }
        u32 sentence = 1;
        for (u32 r = 1; r < rows; ++r) {
            u32 end = read_row(r, text, colour, sizeof(text));
            if (!end || keyed[r]) continue;
            if (r >= top && r <= bottom) {
                if (v->rows < XO_VIEW_ROWS) {
                    struct xo_view_row *row = &v->row[v->rows++];
                    row->icon = NO_ICON;
                    row->flags = text[0] == '>' ? XO_VIEW_CHOSEN : 0u;
                    row->detail[0] = 0;
                    drawn_line(text + 2, row->label, sizeof(row->label), 1);
                }
            } else if (r < top && !v->place[0]) {
                u32 first = 0;
                while (text[first] == ' ') first++;
                drawn_line(text + first, v->place, sizeof(v->place), 1);
            } else if (v->lines < XO_VIEW_LINES) {
                u32 first = 0;
                while (text[first] == ' ') first++;
                v->line[v->lines].tone = tone_of(colour[first]);
                sentence = drawn_line(text + first, v->line[v->lines].text, XO_VIEW_LINE_BYTES, 1);
                v->lines++;
            }
        }
        (void)sentence;
        return;
    }
    if (page.layout == LAYOUT_DIALOG) {
        /* Rows joined into sentences; an empty row parts them. */
        u32 sentence = 1, open = 0;
        for (u32 r = 1; r <= page.rows_used && r < rows; ++r) {
            u32 end = read_row(r, text, colour, sizeof(text));
            if (keyed[r]) continue;
            if (!end) {
                open = 0;
                continue;
            }
            u32 first = 0;
            while (text[first] == ' ') first++;
            char said[XO_VIEW_LINE_BYTES];
            sentence = drawn_line(text + first, said, sizeof(said), sentence || !open);
            if (open && v->lines) {
                struct xo_view_line *l = &v->line[v->lines - 1u];
                u32 n = length_of(l->text);
                if (n + 1u + length_of(said) + 1u <= XO_VIEW_LINE_BYTES) {
                    l->text[n] = ' ';
                    copy(l->text + n + 1u, XO_VIEW_LINE_BYTES - n - 1u, said);
                    continue;
                }
            }
            if (v->lines < XO_VIEW_LINES) {
                v->line[v->lines].tone = tone_of(colour[first]);
                copy(v->line[v->lines].text, XO_VIEW_LINE_BYTES, said);
                v->lines++;
                open = 1;
            }
        }
        return;
    }
    /* Columns: each piece of text where the text screen has it. */
    for (u32 r = 1; r < rows; ++r) {
        u32 end = read_row(r, text, colour, sizeof(text));
        if (!end || keyed[r]) continue;
        for (u32 k = 0; k < end && page.runs < RUNS;) {
            while (k < end && text[k] == ' ') k++;
            if (k >= end) break;
            u32 start = k;
            while (k < end && !(text[k] == ' ' && (k + 1u >= end || text[k + 1u] == ' '))) k++;
            char piece[RUN_BYTES];
            u32 n = 0;
            for (u32 p = start; p < k && n + 1u < sizeof(piece); ++p) piece[n++] = text[p];
            piece[n] = 0;
            struct run *run = &page.run[page.runs++];
            run->row = r;
            run->col = start;
            run->colour = colour[start];
            drawn_line(piece, run->text, RUN_BYTES, 1);
        }
    }
}

/* How the page without a description was last read: 0 in columns, 1 a
 * question, 2 a list (for the tests). */
u32 xo_shell_page_layout(void) {
    read_page();
    return page.layout;
}

/* ---- the pages: drawing ---- */
static u32 tone_ink(u32 tone) {
    return tone == XO_TONE_ALERT ? AMBER : tone == XO_TONE_GOOD ? GREEN : tone == XO_TONE_DIM ? GREY
         : tone == XO_TONE_STRONG ? GOLD : WHITE;
}

/* The heading: the page's pictogram in its tile, its title, a line under it. */
static int heading(struct xo_canvas *c, const struct fonts *f, u32 icon, const char *title, const char *place, u32 alpha) {
    const struct palette *p = colours();
    int x = scaled(c, 64), y = scaled(c, 84), tile = scaled(c, 52);
    xo_paint_round(c, x, y, tile, tile, scaled(c, 14), p->card_on, faded(alpha, 235u));
    xo_paint_frame(c, x, y, tile, tile, scaled(c, 14), scaled(c, 2) ? scaled(c, 2) : 1, p->accent, alpha);
    const struct xo_icons *set = f->marks;
    xo_paint_icon(c, set, icon < XO_ICON_COUNT ? icon : XO_ICON_INFO, x + (tile - (int)set->size) / 2, y + (tile - (int)set->size) / 2,
                  BRIGHT, alpha);
    char text[80];
    int room = (int)c->width - scaled(c, 64) - (x + tile + scaled(c, 18));
    fit(text, sizeof(text), title, f->title, room > 0 ? (u32)room : 1u);
    xo_paint_text(c, f->title, x + tile + scaled(c, 18), y + (tile - (int)f->title->height) / 2, text, WHITE, alpha);
    int bottom = y + tile + scaled(c, 14);
    if (place && place[0]) {
        char under[112];
        fit(under, sizeof(under), place, f->small, (u32)((int)c->width - 2 * scaled(c, 64)));
        xo_paint_text(c, f->small, x, bottom, under, GREY, alpha);
        bottom += (int)f->small->height + scaled(c, 8);
    } else {
        bottom += scaled(c, 4);
    }
    return bottom;
}

static void panel(struct xo_canvas *c, int x, int y, int w, int h, u32 alpha) {
    glass(c, x, y, w, h, scaled(c, 20), PANEL, frost_on ? 255u : 215u, alpha);
    xo_paint_frame(c, x, y, w, h, scaled(c, 20), scaled(c, 2) ? scaled(c, 2) : 1, EDGE, alpha);
}

static void scroll_mark(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int h, u32 alpha) {
    const struct palette *p = colours();
    if (v->total > v->rows && v->total) {
        int track = h - scaled(c, 24), tx = x + w - scaled(c, 14), ty = y + scaled(c, 12);
        int thumb = track * (int)v->rows / (int)v->total, pos = track * (int)v->first / (int)v->total;
        if (thumb < scaled(c, 16)) thumb = scaled(c, 16);
        if (pos + thumb > track) pos = track - thumb;
        xo_paint_round(c, tx, ty, scaled(c, 5), track, scaled(c, 2), EDGE, alpha);
        xo_paint_round(c, tx, ty + pos, scaled(c, 5), thumb, scaled(c, 2), p->accent, alpha);
        return;
    }
    if (!v->first && !v->more) return;
    char text[64];
    u32 n = put_text(text, sizeof(text), 0, "\xc9l\xe9ments ");
    n = put_number(text, sizeof(text), n, v->first + 1u);
    n = put_text(text, sizeof(text), n, " \xe0 ");
    n = put_number(text, sizeof(text), n, v->first + v->rows);
    if (v->more) put_text(text, sizeof(text), n, " \xb7 la suite plus bas");
    const char *said = xo_lang(text);
    xo_paint_text(c, f->small, x + w - scaled(c, 20) - (int)xo_text_width(f->small, said), y + h - scaled(c, 12) - (int)f->small->height,
                  said, GREY, alpha);
}

/* One row of a list, chosen or not (V1.67.0: on its own, for the chosen row laid apart by the chip). */
static void row_draw(struct xo_canvas *c, const struct fonts *f, const struct palette *p, const struct xo_view_row *row, int x, int ry,
                     int w, int rh, const struct xo_font *font, u32 chosen, u32 alpha) {
    if (chosen) {
        xo_paint_round(c, x + scaled(c, 10), ry, w - scaled(c, 20), rh - scaled(c, 2), scaled(c, 10), p->chosen, faded(alpha, 215u));
        xo_paint_frame(c, x + scaled(c, 10), ry, w - scaled(c, 20), rh - scaled(c, 2), scaled(c, 10), 1, p->light, faded(alpha, 160u));
    }
    u32 a = (row->flags & XO_VIEW_DIM) ? faded(alpha, 120u) : alpha;
    int tx = x + scaled(c, 26);
    if (row->icon < XO_ICON_COUNT) {
        int size = (int)f->tiny->size;
        xo_paint_icon(c, f->tiny, row->icon, tx, ry + (rh - size) / 2, chosen ? BRIGHT : p->light, a);
        tx += size + scaled(c, 14);
    }
    int detail_w = row->detail[0] ? (int)xo_text_width(f->small, row->detail) + scaled(c, 24) : 0;
    char text[72];
    int space = x + w - scaled(c, 26) - detail_w - tx;
    fit(text, sizeof(text), row->label, font, space > 0 ? (u32)space : 1u);
    xo_paint_text(c, font, tx, ry + (rh - (int)font->height) / 2, text, chosen ? BRIGHT : WHITE, a);
    if (row->detail[0])
        xo_paint_text(c, f->small, x + w - scaled(c, 30) - (int)xo_text_width(f->small, row->detail),
                      ry + (rh - (int)f->small->height) / 2, row->detail, chosen ? BRIGHT : GREY, a);
}

static void list_rows(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int h, u32 alpha) {
    const struct palette *p = colours();
    if (!v->rows) {
        const char *empty = v->empty[0] ? v->empty : xo_lang("Rien ici");
        xo_paint_text(c, f->body, x + (w - (int)xo_text_width(f->body, empty)) / 2, y + (h - (int)f->body->height) / 2, empty, GREY,
                      alpha);
        return;
    }
    int room = h - scaled(c, 24) - ((v->first || v->more) && !v->total ? (int)f->small->height + scaled(c, 8) : 0);
    int rh = scaled(c, 52);
    const struct xo_font *font = f->body;
    if ((int)v->rows * rh > room) {
        rh = room / (int)v->rows;
        if (rh < (int)f->body->height + scaled(c, 4)) font = f->small;
    }
    u32 picked = 0xffffffffu;
    for (u32 i = 0; i < v->rows; ++i)
        if (v->row[i].flags & XO_VIEW_CHOSEN) picked = i;
    for (u32 i = 0; i < v->rows; ++i) {
        const struct xo_view_row *row = &v->row[i];
        int ry = y + scaled(c, 12) + (int)i * rh;
        u32 chosen = (row->flags & XO_VIEW_CHOSEN) != 0;
        hit_add(x + scaled(c, 10), ry, w - scaled(c, 20), rh - scaled(c, 2), XO_SHELL_HIT_ROW, i, picked);
        row_draw(c, f, p, row, x, ry, w, rh, font, chosen && !apart.on, alpha);
        if (chosen && apart.on) {
            /* V1.67.0: as any other row; where it is kept, once the page is whole. */
            apart.valid = alpha == 255u;
            apart.row = 1;
            apart.tile = 0;
            apart.index = i;
            apart.small = font == f->small;
            apart.list_x = x;
            apart.list_w = w;
            apart.list_y = y + scaled(c, 12);
            apart.row_h = rh;
            apart.x = x + scaled(c, 10);
            apart.y = ry;
            apart.size = w - scaled(c, 20);
        }
    }
    scroll_mark(c, f, v, x, y, w, h, alpha);
}

/* V1.27.0: a game's picture beside its list or its text. The room, as wide as the list leaves (its share
 * below), 4 by 3, and never more than at 720 lines the room's own measures. */
#define SIDE_SHARE 57                           /* The list's part of the panel, in hundredths. */
static void picture_room(int screen_w, int screen_h, int *w, int *h) {
    int s = screen_h > 0 ? screen_h : 720, panel = screen_w - 2 * (64 * s / 720);
    int room = panel - panel * SIDE_SHARE / 100 - 2 * (22 * s / 720);
    if (room > 452 * s / 720) room = 452 * s / 720;
    if (room < 16) room = 16;
    *w = room;
    *h = room * 3 / 4 > 320 * s / 720 ? 320 * s / 720 : room * 3 / 4;
}

void xo_shell_picture_room(u32 screen_width, u32 screen_height, u32 *width, u32 *height) {
    int w = 0, h = 0;
    picture_room((int)screen_width, (int)screen_height, &w, &h);
    *width = (u32)w;
    *height = (u32)h;
}

/* The picture in its frame at (x, y), the room's size; what is waited for, or that there is none. */
static void picture_box(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, u32 alpha) {
    const struct palette *p = colours();
    int w = 0, h = 0;
    picture_room((int)c->width, (int)c->height, &w, &h);
    xo_paint_round(c, x, y, w, h, scaled(c, 14), DARK, faded(alpha, 190u));
    if (v->picture_state == XO_VIEW_PICTURE_SHOWN && v->picture && (int)v->picture_width <= w && (int)v->picture_height <= h) {
        int px = x + (w - (int)v->picture_width) / 2, py = y + (h - (int)v->picture_height) / 2;
        xo_paint_picture(c, px, py, v->picture_width, v->picture_height, v->picture, alpha);
        xo_paint_frame(c, px, py, (int)v->picture_width, (int)v->picture_height, 0, 1, EDGE, faded(alpha, 200u));
        return;
    }
    xo_paint_frame(c, x, y, w, h, scaled(c, 14), 1, EDGE, alpha);
    const char *said = xo_lang(v->picture_state == XO_VIEW_PICTURE_WAITING ? "Image en chargement..." : "Pas d'image");
    int icon = (int)f->icons->size, top = y + (h - icon - (int)f->small->height - scaled(c, 8)) / 2;
    xo_paint_icon(c, f->icons, XO_ICON_GAMEPAD, x + (w - icon) / 2, top, p->light, faded(alpha, 70u));
    xo_paint_text(c, f->small, x + (w - (int)xo_text_width(f->small, said)) / 2, top + icon + scaled(c, 8), said, GREY,
                  faded(alpha, 200u));
}

/* Words cut into lines `width` points wide; returns how many. V1.50.0: the text is `text`, or (text 0) a view's
 * lines [first, end) taken as one, a space between two (a game's summary), read where they are. One room for
 * the lines cut, used by one page drawing at a time (V1.50.0: it was three, one each). */
#define WRAPPED 20u
static char wrapped[WRAPPED][XO_VIEW_LINE_BYTES];
struct flow {
    const char *text;
    const struct xo_view *v;
    u32 first, end;
};

static char flow_at(const struct flow *s, u32 at) {
    if (s->text) return s->text[at];
    for (u32 i = s->first; i < s->end; ++i) {
        const char *t = s->v->line[i].text;
        u32 n = 0;
        while (t[n]) n++;
        if (at < n) return t[at];
        if (at == n) return i + 1u < s->end ? ' ' : 0;
        at -= n + 1u;
    }
    return 0;
}

static u32 wrap_flow(const struct flow *s, const struct xo_font *f, int width, char out[][XO_VIEW_LINE_BYTES], u32 most) {
    u32 lines = 0, i = 0;
    while (flow_at(s, i) && lines < most) {
        while (flow_at(s, i) == ' ') i++;
        if (!flow_at(s, i)) break;
        u32 n = 0, last_space = 0, last_i = 0;
        char *line = out[lines];
        line[0] = 0;
        for (char ch = flow_at(s, i); ch; ch = flow_at(s, i)) {
            if (n + 1u >= XO_VIEW_LINE_BYTES) {         /* V1.50.0: the line's room full (wide in 1080p): */
                if (last_space && ch != ' ') {          /* back to its last space, as for the width. */
                    line[last_space] = 0;
                    i = last_i;
                }
                break;
            }
            line[n] = ch;
            line[n + 1u] = 0;
            if ((int)xo_text_width(f, line) > width && n) {
                line[n] = 0;
                if (last_space && ch != ' ') {
                    line[last_space] = 0;
                    i = last_i;
                }
                break;
            }
            if (ch == ' ') {
                last_space = n;
                last_i = i + 1u;
            }
            n++;
            i++;
        }
        lines++;
    }
    return lines;
}

static u32 wrap(const char *text, const struct xo_font *f, int width, char out[][XO_VIEW_LINE_BYTES], u32 most) {
    const struct flow s = {text, 0, 0, 0};
    return wrap_flow(&s, f, width, out, most);
}

static void text_lines(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int h, u32 alpha) {
    const struct xo_font *font = f->body;
    if ((int)v->lines * ((int)f->body->height + scaled(c, 2)) > h - scaled(c, 32)) font = f->small;
    int lh = (int)font->height + scaled(c, 2);
    for (u32 i = 0; i < v->lines; ++i) {
        int ly = y + scaled(c, 16) + (int)i * lh;
        if (ly + lh > y + h) break;
        char text[XO_VIEW_LINE_BYTES];
        fit(text, sizeof(text), v->line[i].text, font, (u32)(w - scaled(c, 48)));
        xo_paint_text(c, font, x + scaled(c, 24), ly, text, tone_ink(v->line[i].tone), alpha);
    }
}

/* V1.27.0: a list with its chosen one's picture on the right, and its lines under the picture. */
static void list_beside(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int h, u32 alpha) {
    int lw = w * SIDE_SHARE / 100, pad = scaled(c, 22), pw = 0, ph = 0;
    picture_room((int)c->width, (int)c->height, &pw, &ph);
    list_rows(c, f, v, x, y, lw, h, alpha);
    xo_paint_fill(c, x + lw, y + scaled(c, 16), 1, h - scaled(c, 32), EDGE, alpha);
    int bx = x + lw + (w - lw - pw) / 2, by = y + pad;
    picture_box(c, f, v, bx, by, alpha);
    int ly = by + ph + scaled(c, 14), lh = (int)f->small->height + scaled(c, 3);
    for (u32 i = 0; i < v->lines; ++i) {
        u32 made = wrap(v->line[i].text, f->small, pw, wrapped, 3u);
        for (u32 k = 0; k < made && ly + lh <= y + h - scaled(c, 8); ++k, ly += lh)
            xo_paint_text(c, f->small, bx, ly, wrapped[k], tone_ink(v->line[i].tone), alpha);
    }
}

/* V1.50.0: under a game's picture (x, y, the picture's width), the console it comes from: a band with its logo,
 * else the pad's pictogram, its name, and a favourite's mark on the right; nothing below `bottom`. */
static __attribute__((minsize)) void badge_band(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int bottom,
                       u32 alpha) {
    const struct palette *p = colours();
    if (!v->badge[0]) return;
    int bh = (int)f->body->height + scaled(c, 20), room = bottom - y, gap = scaled(c, 14);
    u32 logo = v->badge_logo && (int)v->badge_width + 2 * gap < w;
    if (logo && (int)v->badge_height + scaled(c, 10) > bh) bh = (int)v->badge_height + scaled(c, 10);
    if (bh > room) {                                    /* No room for the logo: the name alone. */
        logo = 0;
        bh = (int)f->body->height + scaled(c, 20);
        if (bh > room) return;
    }
    xo_paint_round(c, x, y, w, bh, scaled(c, 12), p->card_on, faded(alpha, 170u));
    xo_paint_frame(c, x, y, w, bh, scaled(c, 12), 1, EDGE, alpha);
    int at = x + gap;
    if (logo) {
        xo_paint_picture(c, at, y + (bh - (int)v->badge_height) / 2, v->badge_width, v->badge_height, v->badge_logo, alpha);
        at += (int)v->badge_width + gap;
    } else {
        int size = (int)f->tiny->size;
        xo_paint_icon(c, f->tiny, XO_ICON_GAMEPAD, at, y + (bh - size) / 2, p->light, alpha);
        at += size + scaled(c, 12);
    }
    int mark_w = 0;
    if (v->badge_favorite) {                            /* A favourite: its mark on the right. */
        const char *said = xo_lang("Favori");
        int size = (int)f->tiny->size;
        mark_w = size + scaled(c, 8) + (int)xo_text_width(f->small, said);
        int mx = x + w - gap - mark_w;
        xo_paint_icon(c, f->tiny, XO_ICON_SPARKLES, mx, y + (bh - size) / 2, GOLD, alpha);
        xo_paint_text(c, f->small, mx + size + scaled(c, 8), y + (bh - (int)f->small->height) / 2, said, GOLD, alpha);
        mark_w += scaled(c, 12);
    }
    char text[XO_VIEW_LINE_BYTES];
    int space = x + w - gap - mark_w - at;
    fit(text, sizeof(text), v->badge, f->body, space > 0 ? (u32)space : 1u);
    xo_paint_text(c, f->body, at, y + (bh - (int)f->body->height) / 2, text, WHITE, alpha);
}

/* V1.27.0: a text with its picture on the left, the text wrapped to the room left on the right. V1.50.0 (the
 * user's "améliore l'affichage des fiches ROM, et affiche de quelle console elles viennent"): under the picture
 * the console it comes from (badge_band); on the right the rows, the game's facts, as a table (each fact's name,
 * then its value); then the lines: those of one tone that follow each other make one paragraph, cut with "..."
 * where the room ends; the last lines that say something (a note, a saved game) are kept at the bottom. */
static __attribute__((minsize)) void text_beside(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int h, u32 alpha) {
    int pad = scaled(c, 22), pw = 0, ph = 0;
    picture_room((int)c->width, (int)c->height, &pw, &ph);
    picture_box(c, f, v, x + pad, y + pad, alpha);
    badge_band(c, f, v, x + pad, y + pad + ph + scaled(c, 14), pw, y + h - scaled(c, 14), alpha);
    int tx = x + pad + pw + scaled(c, 28), tw = x + w - pad - tx, ty = y + pad, bottom = y + h - scaled(c, 12);
    /* The facts. */
    int name_w = 0, rh = (int)f->body->height + scaled(c, 8);
    for (u32 i = 0; i < v->rows; ++i) {
        int nw = (int)xo_text_width(f->small, v->row[i].detail);
        if (nw > name_w) name_w = nw;
    }
    name_w += scaled(c, 22);
    if (name_w > tw / 2) name_w = tw / 2;
    for (u32 i = 0; i < v->rows && ty + rh <= bottom; ++i, ty += rh) {
        char text[XO_VIEW_LINE_BYTES];
        fit(text, sizeof(text), v->row[i].detail, f->small, (u32)(name_w - scaled(c, 8)));
        xo_paint_text(c, f->small, tx, ty + (rh - (int)f->small->height) / 2, text, GREY, alpha);
        fit(text, sizeof(text), v->row[i].label, f->body, (u32)(tw - name_w > 1 ? tw - name_w : 1));
        xo_paint_text(c, f->body, tx + name_w, ty + (rh - (int)f->body->height) / 2, text, WHITE, alpha);
        xo_paint_fill(c, tx, ty + rh - 1, tw, 1, EDGE, alpha);
    }
    if (v->rows) ty += scaled(c, 14);
    /* The last lines that say something, at the bottom: from `last` on. */
    u32 last = v->lines;
    while (last && (!v->line[last - 1u].text[0] || (v->line[last - 1u].tone != XO_TONE_NORMAL
                                                    && v->line[last - 1u].tone != XO_TONE_DIM))) last--;
    int foot = bottom, flh = (int)f->body->height + scaled(c, 2);
    for (u32 i = v->lines; i > last; --i)
        if (v->line[i - 1u].text[0]) foot -= flh * (int)wrap(v->line[i - 1u].text, f->body, tw, wrapped, 2u);
    int fy = foot;
    for (u32 i = last; i < v->lines; ++i) {
        if (!v->line[i].text[0]) continue;
        u32 made = wrap(v->line[i].text, f->body, tw, wrapped, 2u);
        for (u32 k = 0; k < made && fy + flh <= bottom; ++k, fy += flh)
            xo_paint_text(c, f->body, tx, fy, wrapped[k], tone_ink(v->line[i].tone), alpha);
    }
    if (foot < bottom) foot -= scaled(c, 10);           /* A little room above them. */
    /* The paragraphs above them. */
    for (u32 i = 0; i < last && ty < foot;) {
        const struct xo_font *font = v->line[i].tone == XO_TONE_STRONG || v->line[i].tone == XO_TONE_ALERT ? f->body : f->small;
        int lh = (int)font->height + scaled(c, 3);
        if (!v->line[i].text[0]) {
            ty += lh / 2;
            ++i;
            continue;
        }
        u32 end = i, tone = v->line[i].tone;
        while (end < last && v->line[end].text[0] && v->line[end].tone == tone) end++;
        const struct flow s = {0, v, i, end};
        u32 room = (u32)((foot - ty) / lh), ask = room + 1u < WRAPPED ? room + 1u : WRAPPED;
        u32 made = wrap_flow(&s, font, tw, wrapped, ask), fits = made > room ? room : made;
        i = end;
        if (made > fits && fits) {                      /* Cut: "..." at the end of the last line shown. */
            char *cut = wrapped[fits - 1u];
            u32 k = 0;
            while (cut[k]) k++;
            for (;;) {
                if (k + 4u > XO_VIEW_LINE_BYTES) k = XO_VIEW_LINE_BYTES - 4u;
                cut[k] = '.';
                cut[k + 1u] = '.';
                cut[k + 2u] = '.';
                cut[k + 3u] = 0;
                if ((int)xo_text_width(font, cut) <= tw || !k) break;
                --k;
                while (k && cut[k - 1u] != ' ') --k;      /* Back to a word's end. */
                while (k && cut[k - 1u] == ' ') --k;
            }
        }
        for (u32 k = 0; k < fits; ++k, ty += lh) xo_paint_text(c, font, tx, ty, wrapped[k], tone_ink(tone), alpha);
        if (made > fits) break;
    }
}

static void info(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int h, u32 alpha) {
    const struct palette *p = colours();
    int at = y + scaled(c, 14), rh = (int)f->body->height + scaled(c, 8);
    for (u32 i = 0; i < v->rows && at + rh <= y + h; ++i, at += rh) {
        const struct xo_view_row *row = &v->row[i];
        int tx = x + scaled(c, 26);
        if (row->icon < XO_ICON_COUNT) {
            xo_paint_icon(c, f->tiny, row->icon, tx, at + (rh - (int)f->tiny->size) / 2, p->light, alpha);
            tx += (int)f->tiny->size + scaled(c, 12);
        }
        xo_paint_text(c, f->small, tx, at + (rh - (int)f->small->height) / 2, row->label, GREY, alpha);
        char text[40];
        fit(text, sizeof(text), row->detail, f->body, (u32)(w / 2));
        xo_paint_text(c, f->body, x + w - scaled(c, 28) - (int)xo_text_width(f->body, text), at + (rh - (int)f->body->height) / 2, text,
                      WHITE, alpha);
        if (i + 1u < v->rows) xo_paint_fill(c, x + scaled(c, 24), at + rh - 1, w - scaled(c, 48), 1, EDGE, alpha);
    }
    at += scaled(c, 10);
    for (u32 i = 0; i < v->gauges && at + rh <= y + h; ++i, at += rh) {
        const struct xo_view_gauge *g = &v->gauge[i];
        xo_paint_text(c, f->small, x + scaled(c, 26), at + (rh - (int)f->small->height) / 2, g->label, GREY, alpha);
        int bx = x + scaled(c, 300), bw = w - scaled(c, 300) - scaled(c, 170), bh = scaled(c, 12), by = at + (rh - bh) / 2;
        xo_paint_round(c, bx, by, bw, bh, bh / 2, EDGE, alpha);
        u32 most = g->most ? g->most : 1u, value = g->value > most ? most : g->value;
        int fill_w = (int)((u32)bw * value / most);
        if (fill_w > 0) xo_paint_round(c, bx, by, fill_w < bh ? bh : fill_w, bh, bh / 2, g->alert ? AMBER : p->accent, alpha);
        xo_paint_text(c, f->body, x + w - scaled(c, 28) - (int)xo_text_width(f->body, g->text), at + (rh - (int)f->body->height) / 2,
                      g->text, WHITE, alpha);
    }
    for (u32 i = 0; i < v->lines && at + (int)f->small->height <= y + h; ++i, at += (int)f->small->height + scaled(c, 4))
        xo_paint_text(c, f->small, x + scaled(c, 26), at, v->line[i].text, tone_ink(v->line[i].tone), alpha);
}

/* A question: a window in the middle, its pictogram, its title, its
 * sentences, its buttons. */
static void dialog(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, const struct key *keys, u32 count, u32 alert,
                   u32 alpha) {
    const struct palette *p = colours();
    xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, DARK, faded(alpha, 120u));
    int w = scaled(c, 820), pad = scaled(c, 34);
    if (w > (int)c->width - scaled(c, 80)) w = (int)c->width - scaled(c, 80);
    static u32 tones[WRAPPED];
    u32 n = 0;
    for (u32 i = 0; i < v->lines && n < WRAPPED; ++i) {
        u32 made = wrap(v->line[i].text, f->body, w - 2 * pad, &wrapped[n], WRAPPED - n);
        for (u32 k = 0; k < made; ++k) tones[n + k] = v->line[i].tone;
        n += made;
        if (n < WRAPPED && i + 1u < v->lines) {
            wrapped[n][0] = 0;                    /* A breath between two sentences. */
            tones[n++] = 0;
        }
    }
    int lh = (int)f->body->height + scaled(c, 2), head = scaled(c, 64);
    int keys_h = count ? (int)f->small->height + scaled(c, 6) + scaled(c, 26) : 0;
    int h = pad + head + scaled(c, 14) + (int)n * lh + keys_h + pad;
    if (h > (int)c->height - scaled(c, 120)) h = (int)c->height - scaled(c, 120);
    int x = ((int)c->width - w) / 2, y = ((int)c->height - h) / 2 + scaled(c, 20);
    xo_paint_round(c, x, y, w, h, scaled(c, 24), PANEL, faded(alpha, 245u));
    xo_paint_frame(c, x, y, w, h, scaled(c, 24), scaled(c, 2) ? scaled(c, 2) : 1, alert ? AMBER : p->accent, faded(alpha, 210u));
    int disc = scaled(c, 56);
    xo_paint_disc(c, (x + pad) * 16 + disc * 8, (y + pad) * 16 + disc * 8, disc * 8, alert ? AMBER : p->accent, faded(alpha, 230u));
    u32 icon = v->icon < XO_ICON_COUNT ? v->icon : alert ? XO_ICON_ALERT : XO_ICON_QUESTION;
    xo_paint_icon(c, f->marks, icon, x + pad + (disc - (int)f->marks->size) / 2, y + pad + (disc - (int)f->marks->size) / 2,
                  alert ? 0x2a1600u : BRIGHT, alpha);
    char text[80];
    const struct xo_font *title_font = xo_text_width(f->title, v->title) <= (u32)(w - 2 * pad - disc - scaled(c, 18)) ? f->title : f->body;
    fit(text, sizeof(text), v->title, title_font, (u32)(w - 2 * pad - disc - scaled(c, 18)));
    xo_paint_text(c, title_font, x + pad + disc + scaled(c, 18), y + pad + (disc - (int)title_font->height) / 2, text, WHITE, alpha);
    int ly = y + pad + head + scaled(c, 14);
    for (u32 i = 0; i < n && ly + lh <= y + h - keys_h - pad / 2; ++i, ly += lh)
        xo_paint_text(c, f->body, x + pad, ly, wrapped[i], tone_ink(tones[i]), alpha);
    if (count) keys_line(c, f, x + pad, y + h - pad - (int)f->small->height - scaled(c, 6), keys, count, alpha);
}

static void columns(struct xo_canvas *c, const struct fonts *f, int x, int y, int w, int h, u32 alpha) {
    u32 cols = xo_console_cols();
    if (!cols || !page.rows_used) return;
    int cw = (w - scaled(c, 48)) / (int)cols;
    int rh = (h - scaled(c, 24)) / (int)page.rows_used;
    const struct xo_font *font = rh >= (int)f->body->height + scaled(c, 2) ? f->body : f->small;
    if (rh > (int)font->height + scaled(c, 10)) rh = (int)font->height + scaled(c, 10);
    for (u32 i = 0; i < page.runs; ++i) {
        const struct run *run = &page.run[i];
        int ry = y + scaled(c, 12) + (int)(run->row - 1u) * rh;
        if (ry + (int)font->height > y + h) continue;
        u32 colour = run->colour < XO_COLOR_COUNT ? run->colour : XO_WHITE;
        xo_paint_text(c, font, x + scaled(c, 24) + (int)run->col * cw, ry, run->text, ink(colour), alpha);
    }
}

/* The keyboard on the screen: the text typed in its field, the keys. */
static void keyboard_face(struct xo_canvas *c, const struct fonts *f, u32 alpha) {
    const struct palette *p = colours();
    struct xo_keyboard_look k;
    xo_keyboard_look(&k);
    char title[80];
    drawn_line(k.title, title, sizeof(title), 1);
    int top = heading(c, f, XO_ICON_KEYBOARD, title, 0, alpha);
    int x = scaled(c, 64), w = (int)c->width - 2 * scaled(c, 64), bottom = (int)c->height - scaled(c, 84);
    panel(c, x, top, w, bottom - top, alpha);
    /* The field, and the end of the text when it is longer than the field. */
    u8 typed[XO_KEYBOARD_MAX + 1u];
    u32 n = xo_keyboard_text(typed, XO_KEYBOARD_MAX);
    typed[n] = 0;
    int fx = x + scaled(c, 30), fy = top + scaled(c, 24), fw = w - scaled(c, 60), fh = (int)f->body->height + scaled(c, 22);
    xo_paint_round(c, fx, fy, fw, fh, scaled(c, 12), 0x080a1eu, faded(alpha, 240u));
    xo_paint_frame(c, fx, fy, fw, fh, scaled(c, 12), scaled(c, 2) ? scaled(c, 2) : 1, p->accent, alpha);
    u32 skip = 0;
    while (skip < n && (int)xo_text_width(f->body, (const char *)typed + skip) > fw - scaled(c, 40)) skip++;
    if (k.cursor < skip) skip = k.cursor;                   /* V1.8.0: the cursor stays in sight. */
    xo_paint_text(c, f->body, fx + scaled(c, 16), fy + scaled(c, 11), (const char *)typed + skip, BRIGHT, alpha);
    u8 before = k.cursor <= n ? typed[k.cursor] : 0;
    if (k.cursor <= n) typed[k.cursor] = 0;                  /* The width up to the cursor. */
    int end = fx + scaled(c, 16) + (int)xo_text_width(f->body, (const char *)typed + skip);
    if (k.cursor <= n) typed[k.cursor] = before;
    xo_paint_fill(c, end + scaled(c, 1), fy + scaled(c, 10), scaled(c, 3), (int)f->body->height, p->light, alpha);
    for (u32 i = 0; i <= XO_KEYBOARD_MAX; ++i) ((volatile u8 *)typed)[i] = 0;
    char said[80];
    u32 m = put_number(said, sizeof(said), 0, k.length);
    m = put_text(said, sizeof(said), m, k.length > 1u ? " caract\xe8res" : " caract\xe8re");
    if (k.refused) {
        m = put_text(said, sizeof(said), m, k.refused == 1u ? "  \xb7  il en faut au moins " : "  \xb7  pas plus de ");
        put_number(said, sizeof(said), m, k.refused == 1u ? k.minimum : XO_KEYBOARD_MAX);
    }
    xo_paint_text(c, f->small, fx, fy + fh + scaled(c, 8), xo_lang(said), k.refused ? AMBER : GREY, alpha);
    /* The keys. */
    int key = scaled(c, 58), gap = scaled(c, 8), grid = 13 * key + 12 * gap;
    int gx = x + (w - grid) / 2, gy = fy + fh + (int)f->small->height + scaled(c, 26);
    for (u32 r = 0; r < 3u; ++r) {
        for (u32 col = 0; col < 13u; ++col) {
            char ch = k.rows[r] ? k.rows[r][col] : ' ';
            u32 filler = k.page == 2u && r == 2u && col >= 4u;
            int kx = gx + (int)col * (key + gap), ky = gy + (int)r * (key + gap);
            u32 here = r == k.row && col == k.column;
            if (filler && !here) continue;
            xo_paint_round(c, kx, ky, key, key, scaled(c, 10), here ? p->chosen : CARD, faded(alpha, here ? 240u : 210u));
            xo_paint_frame(c, kx, ky, key, key, scaled(c, 10), 1, here ? p->light : EDGE, alpha);
            char label[8] = {ch, 0};
            const struct xo_font *font = f->body;
            if (ch == ' ' && !filler) {
                label[0] = 'e';
                label[1] = 's';
                label[2] = 'p';
                label[3] = '.';
                label[4] = 0;
                font = f->small;
            }
            if (!filler)
                xo_paint_text(c, font, kx + (key - (int)xo_text_width(font, label)) / 2, ky + (key - (int)font->height) / 2, label,
                              here ? BRIGHT : WHITE, alpha);
        }
    }
    char line[96];
    char name[40];
    drawn_line(k.page_name, name, sizeof(name), 1);
    u32 q = put_text(line, sizeof(line), 0, name);
    q = put_text(line, sizeof(line), q, "   \xb7   clavier USB : ");
    put_text(line, sizeof(line), q, k.layout_name ? k.layout_name : "");
    xo_paint_text(c, f->small, gx, gy + 3 * (key + gap) + scaled(c, 6), xo_lang(line), GREY, alpha);
    static const struct key keys[7] = {
        {1u << XO_BUTTON_CROSS, "Choisir"}, {1u << XO_BUTTON_A, "Ajouter"}, {1u << XO_BUTTON_X, "Effacer"},
        {1u << XO_BUTTON_Y, "Signes"}, {(1u << XO_BUTTON_LB) | (1u << XO_BUTTON_RB), "Curseur"},
        {1u << XO_BUTTON_START, "Valider"}, {1u << XO_BUTTON_B, "Annuler"},
    };
    hint_bar(c, f, keys, 7u, alpha);
}

/* ---- V1.77.0 (the draft "Arc": "les pages en grille avec leurs onglets"): a list as tiles, its tabs beside it ----
 * The layout "arc" shows a list that may be tiles (a console's games: kernel/menu.c says so, xo_view_grid) this
 * way: after its section's disc, its name in the large light letters and what is said of it; down the left its tabs
 * (the lists one goes to from here: the one shown marked, the one the cursor is on framed); and its tiles, four
 * across: a picture drawn from the name (kernel/art.c, the one its card has on the home), the name under it and
 * what is said of it. Nothing of a page's usual frame: no window, no rows. */
#define GRID_LEFT 96
#define GRID_TABS_W 236
#define GRID_TAB_H 54
#define GRID_X 376
#define GRID_Y 172
#define GRID_W 190
#define GRID_H 102
#define GRID_STEP_X 208
#define GRID_STEP_Y 158

/* V1.78.0 (the user's "les sous-menus"): every page of the layout "arc" begins the same way: its section's disc,
 * its name in the large light letters, and what is said of it: on the same line when it is short (a list's count),
 * under the name when it is a sentence. Where the page's content starts. */
static int arc_heading(struct xo_canvas *c, const struct fonts *f, u32 icon, const char *title, const char *place, u32 alpha) {
    const struct palette *p = colours();
    const struct xo_font *display = c->height >= 720u ? &xo_font_display : f->title;
    char text[112];
    int left = scaled(c, GRID_LEFT), thin = scaled(c, 1) ? scaled(c, 1) : 1;
    int disc = scaled(c, 28), dx = left + disc, dy = scaled(c, 116), mark = (int)f->marks->size;
    xo_paint_round(c, dx - disc, dy - disc, 2 * disc, 2 * disc, disc, p->accent, faded(alpha, 215u));
    xo_paint_frame(c, dx - disc, dy - disc, 2 * disc, 2 * disc, disc, 2 * thin, p->light, faded(alpha, 190u));
    xo_paint_icon(c, f->marks, icon < XO_ICON_COUNT ? icon : XO_ICON_INFO, dx - mark / 2, dy - mark / 2, 0xffffffu, alpha);
    int tx = left + 2 * disc + scaled(c, 20), room = (int)c->width - left - tx;
    u32 said = place && place[0] ? xo_text_width(f->small, place) + (u32)scaled(c, 22) : 0u;
    u32 beside = said && xo_text_width(display, title) + said <= (u32)room;      /* Short: on the name's line. */
    const struct xo_font *big = xo_text_width(display, title) <= (u32)room ? display : f->title;
    fit(text, sizeof(text), title, big, (u32)room);
    int ty = dy - (int)big->baseline + (int)big->baseline * 36 / 100;           /* Its capitals about the disc's middle. */
    int tw = (int)xo_paint_text(c, big, tx, ty, text, WHITE, alpha);
    if (beside) {
        xo_paint_text(c, f->small, tx + tw + scaled(c, 22), ty + (int)big->baseline - (int)f->small->baseline, place, GREY, alpha);
    } else if (said) {
        fit(text, sizeof(text), place, f->small, (u32)((int)c->width - 2 * left));
        xo_paint_text(c, f->small, left, scaled(c, 154), text, GREY, alpha);
        return scaled(c, 186);
    }
    return scaled(c, 172);
}

/* The tabs down the left of a page of the layout "arc": the lists one goes to from this one, the one shown marked,
 * the one the cursor is on framed. 1 when the cursor is among them. */
static u32 tabs_column(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int top, u32 alpha) {
    const struct palette *p = colours();
    char text[80];
    int left = scaled(c, GRID_LEFT), thin = scaled(c, 1) ? scaled(c, 1) : 1;
    int tab_y = top + scaled(c, 6), tab_h = scaled(c, GRID_TAB_H), tab_w = scaled(c, GRID_TABS_W);
    u32 among = 0;
    for (u32 i = 0; i < v->tabs; ++i) {
        const struct xo_view_row *t = &v->tab[i];
        int y = tab_y + (int)i * tab_h, h = tab_h - scaled(c, 6), wide = t->detail[0] ? (int)xo_text_width(f->small, t->detail) : 0;
        int text_y = y + (h - (int)f->small->height) / 2;
        u32 shown = t->flags & XO_VIEW_CHOSEN, pointed = t->flags & XO_VIEW_POINTED;
        if (pointed) among = 1;
        if (shown) {
            xo_paint_round(c, left, y, tab_w, h, scaled(c, 12), 0xffffffu, faded(alpha, 24u));
            xo_paint_round(c, left, y + scaled(c, 9), scaled(c, 4), h - scaled(c, 18), scaled(c, 2), p->accent, alpha);
        }
        if (pointed) xo_paint_frame(c, left, y, tab_w, h, scaled(c, 12), 2 * thin, p->light, alpha);
        fit(text, sizeof(text), t->label, f->small, (u32)(tab_w - scaled(c, 40) - wide));
        xo_paint_text(c, f->small, left + scaled(c, 16), text_y, text, shown || pointed ? WHITE : GREY, alpha);
        if (shown) xo_paint_text(c, f->small, left + scaled(c, 16) + 1, text_y, text, WHITE, alpha);     /* Heavier. */
        if (wide) xo_paint_text(c, f->small, left + tab_w - scaled(c, 14) - wide, text_y, t->detail, GREY, faded(alpha, 200u));
    }
    return among;
}

static void grid_page(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, const struct key *keys, u32 count, u32 alpha) {
    const struct palette *p = colours();
    char text[80];
    int left = scaled(c, GRID_LEFT), thin = scaled(c, 1) ? scaled(c, 1) : 1;
    int top = arc_heading(c, f, v->icon, v->title, v->place, alpha);
    u32 among = tabs_column(c, f, v, top, alpha);
    /* The tiles. */
    int gw = scaled(c, GRID_W), gh = scaled(c, GRID_H), r = scaled(c, 14);
    u32 across = v->grid ? v->grid : 1u, chosen_at = 0xffffffffu, shadow = xo_theme_value(XO_THEME_SHADOW);
    for (u32 i = 0; i < v->rows; ++i)
        if (v->row[i].flags & XO_VIEW_CHOSEN) chosen_at = i;
    for (u32 pass = 0; pass < 2u; ++pass) {             /* The chosen one last. */
        for (u32 i = 0; i < v->rows; ++i) {
            const struct xo_view_row *row = &v->row[i];
            u32 chosen = i == chosen_at;
            if (chosen != pass) continue;
            char name[64];
            plain_name(name, sizeof(name), row->label);
            u32 seed = text_sum(name);
            const u32 *pair = art_pairs[(seed >> 8) % ART_PAIRS];
            int x = scaled(c, GRID_X) + (int)(i % across) * scaled(c, GRID_STEP_X);
            int y = top + (int)(i / across) * scaled(c, GRID_STEP_Y), py = y - (chosen && !among ? scaled(c, 4) : 0);
            /* V1.80.0: the row's own picture (a game's) when there is one, of the tile's very size. */
            const u32 *own = v->tile[i] && gw == (int)XO_VIEW_TILE_W && gh == (int)XO_VIEW_TILE_H ? v->tile[i] : 0;
            const u32 *picture = own ? own : art_of((u32)gw, (u32)gh, (seed >> 16) % XO_ART_MOTIFS, pair[0], pair[1], seed, (u32)r, 1u);
            if (chosen) {                               /* What a launch starts from. */
                launched.valid = 1;
                launched.motif = (seed >> 16) % XO_ART_MOTIFS;
                launched.high = pair[0];
                launched.low = pair[1];
                launched.seed = seed;
                launched.x = x;
                launched.y = py;
                launched.w = gw;
                launched.h = gh;
            }
            if (shadow) xo_paint_round(c, x + scaled(c, 2), py + scaled(c, 6), gw, gh, r, 0x000000u, faded(alpha, shadow * 3u / 4u));
            if (chosen && !among) halo_of(c, x, py, gw, gh, r, p->accent, alpha);
            if (picture) {
                xo_paint_picture(c, x, py, (u32)gw, (u32)gh, picture, alpha);
            } else {                                    /* Not made yet: its two colours. */
                xo_paint_round(c, x, py, gw, gh, r, pair[1], alpha);
                xo_paint_round(c, x, py, gw, gh / 2, r, xo_paint_mix(pair[0], pair[1], 90u), alpha);
            }
            if (row->icon == XO_ICON_SPARKLES) {        /* A favourite: its mark in the corner. */
                int tiny = (int)f->tiny->size, mx = x + gw - tiny - scaled(c, 10), my = py + scaled(c, 8);
                xo_paint_round(c, mx - scaled(c, 4), my - scaled(c, 4), tiny + scaled(c, 8), tiny + scaled(c, 8), (tiny + scaled(c, 8)) / 2,
                               0x05060du, faded(alpha, 150u));
                xo_paint_icon(c, f->tiny, XO_ICON_SPARKLES, mx, my, GOLD, alpha);
            }
            xo_paint_frame(c, x, py, gw, gh, r, chosen && !among ? scaled(c, 3) : chosen ? 2 * thin : thin,
                           chosen ? p->light : 0xffffffu, chosen ? alpha : faded(alpha, 46u));
            int ny = y + gh + scaled(c, 8);
            fit(text, sizeof(text), name, f->small, (u32)gw - 1u);
            xo_paint_text(c, f->small, x + scaled(c, 2), ny, text, chosen ? WHITE : BRIGHT, alpha);
            xo_paint_text(c, f->small, x + scaled(c, 2) + 1, ny, text, chosen ? WHITE : BRIGHT, alpha);
            if (row->detail[0]) {
                fit(text, sizeof(text), row->detail, f->small, (u32)gw);
                xo_paint_text(c, f->small, x + scaled(c, 2), ny + (int)f->small->height - scaled(c, 3), text, GREY, faded(alpha, 210u));
            }
            hit_add(x, y, gw, gh + scaled(c, 46), XO_SHELL_HIT_TILE, i, chosen_at);
        }
    }
    if (!v->rows && v->empty[0]) {
        int ex = scaled(c, GRID_X), ew = (int)c->width - left - ex;
        fit(text, sizeof(text), v->empty, f->body, (u32)ew);
        xo_paint_text(c, f->body, ex + (ew - (int)xo_text_width(f->body, text)) / 2, scaled(c, 360), text, GREY, alpha);
    }
    keys_line(c, f, left, (int)c->height - scaled(c, 58), keys, count, alpha);
}

/* ---- V1.77.0: the launch (include/shell.h) ---- */
void xo_shell_launch_from(const char *name, u32 *words, u32 width, u32 height, int *x, int *y, u32 *shown_w, u32 *shown_h) {
    char plain[64];
    plain_name(plain, sizeof(plain), name ? name : "");
    u32 seed = text_sum(plain);
    const u32 *pair = art_pairs[(seed >> 8) % ART_PAIRS];
    if (launched.valid) {
        xo_art_draw(words, width, height, launched.motif, launched.high, launched.low, launched.seed, 0);
        *x = launched.x;
        *y = launched.y;
        *shown_w = (u32)launched.w;
        *shown_h = (u32)launched.h;
    } else {                                            /* No card on that face: from the middle, the name's own picture. */
        xo_art_draw(words, width, height, (seed >> 16) % XO_ART_MOTIFS, pair[0], pair[1], seed, 0);
        *x = (int)(hits_width / 2u) - (int)width / 2;
        *y = (int)(hits_height / 2u) - (int)height / 2;
        *shown_w = width;
        *shown_h = height;
    }
}

void xo_shell_launching(const char *name, const char *detail) {
    plain_name(launching.name, sizeof(launching.name), name ? name : "");
    copy(launching.detail, sizeof(launching.detail), detail && detail[0] ? xo_lang(detail) : "");      /* In the chosen language. */
}

/* The launch's face: over the picture grown to the whole screen (the kernel's), the name, what is said of it, and
 * xenon's lines; the bottom darkened under them. */
static void launch_face(struct xo_canvas *c, const struct fonts *f) {
    const struct xo_font *display = c->height >= 720u ? &xo_font_display : f->title;
    char text[64];
    int top = scaled(c, 400), rows = (int)c->height - top, middle = (int)c->width / 2;
    for (int k = 0, bands = 32; k < bands; ++k)
        xo_paint_fill(c, 0, top + rows * k / bands, (int)c->width, rows * (k + 1) / bands - rows * k / bands, 0x05060du, (u32)(k * 190 / bands));
    fit(text, sizeof(text), launching.name, display, c->width - 2u * (u32)scaled(c, 96));
    int y = scaled(c, 492);
    xo_paint_text(c, display, middle - (int)xo_text_width(display, text) / 2, y, text, 0xffffffu, 255u);
    y += (int)display->height + scaled(c, 2);
    if (launching.detail[0]) {
        int wide = -scaled(c, 3);
        for (u32 i = 0; launching.detail[i]; ++i) {
            u8 l = (u8)launching.detail[i];
            char one[2] = {(char)((l >= 'a' && l <= 'z') || (l >= 0xe0u && l != 0xf7u && l != 0xffu) ? l - 32u : l), 0};
            wide += (int)xo_text_width(f->small, one) + scaled(c, 3);
        }
        spaced_text(c, f->small, middle - wide / 2, y, launching.detail, 0xffffffu, 190u);
    }
    arc_strip(c, middle - scaled(c, 115), scaled(c, 632), scaled(c, 230), scaled(c, 14), 255u);
}

static void page_face(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 alpha) {
    /* A new page (its title changed): it fades in. */
    u32 title = 0;
    for (u32 k = 0; k < xo_console_cols(); ++k) title = title * 31u + (xo_console_peek(0, k) & 0xffu);
    if (title != shell.page_title) {
        shell.page_title = title;
        shell.page_ms = now;
    }
    u32 a = faded(alpha, eased(now, shell.page_ms, 180u, motion));
    u32 screen = xo_menu_screen();
    if (xo_menu_typing()) {                             /* V1.34.0: a text asked too. */
        keyboard_face(c, f, a);
        return;
    }
    if (screen == XO_MENU_PLATFORM) {                  /* V1.33.0: in tiles. */
        tiles_face(c, f, now, motion, a);
        return;
    }
    const struct xo_view *v = xo_view_now();
    read_page();
    struct key keys[XO_VIEW_KEYS];
    u32 count = 0;
    if (v) {
        for (u32 i = 0; i < v->keys; ++i) {
            keys[count].buttons = (v->key[i].button & XO_VIEW_BUTTONS) ? v->key[i].button & ~XO_VIEW_BUTTONS   /* V1.34.0. */
                                                                       : 1u << v->key[i].button;
            copy(keys[count].label, sizeof(keys[count].label), v->key[i].label);
            count++;
        }
    } else {
        for (u32 i = 0; i < page.keys; ++i) {
            keys[count].buttons = page.key[i].buttons;
            copy(keys[count].label, sizeof(keys[count].label), page.key[i].label);
            count++;
        }
    }
    if ((v && v->kind == XO_VIEW_DIALOG) || (!v && page.layout == LAYOUT_DIALOG)) {
        const struct xo_view *d = v ? v : &page.view;
        if (!v) page.view.icon = NO_ICON;
        dialog(c, f, d, keys, count, v ? 0u : page.alert, a);
        return;
    }
    if (v && v->kind == XO_VIEW_LIST && v->grid && xo_theme_value(XO_THEME_LAYOUT) == 3u) {     /* V1.77.0: as tiles. */
        grid_page(c, f, v, keys, count, a);
        return;
    }
    const struct xo_view *d = v ? v : &page.view;
    u32 arc = xo_theme_value(XO_THEME_LAYOUT) == 3u;    /* V1.78.0: the arc's own pages (its "sous-menus"). */
    int edge = scaled(c, arc ? GRID_LEFT : 64);
    int top = arc ? arc_heading(c, f, v ? v->icon : NO_ICON, v ? v->title : page.title, d->place, a)
                  : heading(c, f, v ? v->icon : NO_ICON, v ? v->title : page.title, d->place, a);
    int x = edge, w = (int)c->width - 2 * edge, bottom = (int)c->height - scaled(c, 84);
    /* From one sub-menu to the next (LB, RB) the tabs stay where they are, whether the words under the name are
     * beside it or below. */
    if (arc && v && v->tabs && top < scaled(c, 186)) top = scaled(c, 186);
    if (arc && v && v->tabs) {                          /* Its tabs down the left, its content beside them. */
        tabs_column(c, f, v, top, a);
        x = scaled(c, GRID_X) - scaled(c, 12);
        w = (int)c->width - edge - x;
    }
    if (arc) {                                          /* A sheet barely there: the world shows through. */
        xo_paint_round(c, x, top, w, bottom - top, scaled(c, 20), 0x0a0d1cu, faded(a, 120u));
        xo_paint_frame(c, x, top, w, bottom - top, scaled(c, 20), scaled(c, 1) ? scaled(c, 1) : 1, 0xffffffu, faded(a, 26u));
    } else {
        panel(c, x, top, w, bottom - top, a);
    }
    if (v && v->kind == XO_VIEW_TEXT && v->picture_state) {      /* V1.27.0. */
        text_beside(c, f, v, x, top, w, bottom - top, a);
    } else if (v && v->kind == XO_VIEW_LIST && v->picture_state) {
        list_beside(c, f, v, x, top, w, bottom - top, a);
    } else if (v && v->kind == XO_VIEW_TEXT) {
        text_lines(c, f, v, x, top, w, bottom - top, a);
    } else if (v && v->kind == XO_VIEW_INFO) {
        info(c, f, v, x, top, w, bottom - top, a);
    } else if ((v && v->kind == XO_VIEW_LIST) || (!v && page.layout == LAYOUT_LIST)) {
        int below = 0;
        if (d->lines) below = (int)d->lines * ((int)f->small->height + scaled(c, 4)) + scaled(c, 10);
        list_rows(c, f, d, x, top, w, bottom - top - below, a);
        for (u32 i = 0; i < d->lines; ++i)
            xo_paint_text(c, f->small, x + scaled(c, 26), bottom - below + (int)i * ((int)f->small->height + scaled(c, 4)),
                          d->line[i].text, tone_ink(d->line[i].tone), a);
    } else {
        columns(c, f, x, top, w, bottom - top, a);
    }
    if (arc) keys_line(c, f, edge, (int)c->height - scaled(c, 58), keys, count, a);
    else hint_bar(c, f, keys, count, a);
}

/* ---- the little note ---- */
void xo_shell_note(const char *text, u32 icon, u32 now_ms) {
    xo_lang_copy(shell.note, sizeof(shell.note), text);       /* V1.51.0: in the chosen language. */
    shell.note_icon = icon < XO_ICON_COUNT ? icon : XO_ICON_INFO;
    shell.note_ms = now_ms;
    shell.note_on = 1;
}

static void note(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 alpha) {
    if (!shell.note_on || !shell.note[0]) return;
    u32 age = now - shell.note_ms;
    if (age >= XO_SHELL_NOTE_MS) {
        shell.note_on = 0;
        return;
    }
    const struct palette *p = colours();
    u32 in = eased(now, shell.note_ms, 220u, motion);
    u32 out = age + 400u > XO_SHELL_NOTE_MS && motion ? (XO_SHELL_NOTE_MS - age) * 256u / 400u : 256u;
    u32 a = faded(alpha, in < out ? in : out);
    int h = (int)f->small->height + scaled(c, 18), icon = (int)f->tiny->size;
    int w = (int)xo_text_width(f->small, shell.note) + icon + scaled(c, 44);
    int x = (int)c->width - scaled(c, 64) - w + scaled(c, 40) * (int)(256u - in) / 256, y = (int)c->height - scaled(c, 64) - scaled(c, 2);
    xo_paint_round(c, x, y, w, h, h / 2, PANEL, faded(a, 240u));
    xo_paint_frame(c, x, y, w, h, h / 2, scaled(c, 2) ? scaled(c, 2) : 1, p->accent, a);
    xo_paint_icon(c, f->tiny, shell.note_icon, x + scaled(c, 14), y + (h - icon) / 2, p->light, a);
    xo_paint_text(c, f->small, x + scaled(c, 14) + icon + scaled(c, 10), y + (h - (int)f->small->height) / 2, shell.note, WHITE, a);
}

u32 xo_shell_moving(u32 now, u32 motion) {
    if (!motion) return 0;
    if (!shell.started) return 1;
    u32 age = now - shell.note_ms;
    u32 coming = xo_theme_value(XO_THEME_MOTION) ? 12u * 45u + 120u : 0u;     /* V1.54.1. */
    if (xo_theme_value(XO_THEME_MOTION) >= 2u && xo_theme_value(XO_THEME_HALO)) return 1;   /* A halo breathing. */
    return now - shell.start_ms < XO_SHELL_FADE_MS || now - shell.slide_ms < XO_SHELL_SLIDE_MS + coming
        || now - shell.grow_ms < XO_SHELL_GROW_MS
        || (xo_theme_value(XO_THEME_LAYOUT) == 3u && (now - arc_row.ms < ARC_ROW_MS || art.wanted))      /* V1.76.0. */
        || now - shell.page_ms < 180u || (shell.note_on && (age < 220u || (age + 400u > XO_SHELL_NOTE_MS && age < XO_SHELL_NOTE_MS)));
}

void xo_shell_settle(u32 now_ms) {
    if (!shell.started) return;
    shell.slide_ms = shell.grow_ms = shell.page_ms = now_ms - 2000u;
    shell.slide_from = shell.section;
}

/* ---- V1.14.0: a mouse's pointer ----
 * V1.14.1 (the user: "elle est mal dessinée"): the classic arrow, 12 by 19
 * points, its outline dark (B) and its inside white (W), drawn row by row
 * in runs. */
static const char *const arrow[19] = {
    "B", "BB", "BWB", "BWWB", "BWWWB", "BWWWWB", "BWWWWWB", "BWWWWWWB", "BWWWWWWWB", "BWWWWWWWWB",
    "BWWWWWWWWWB", "BWWWWWWBBBBB", "BWWWBWWB", "BWWBBWWB", "BWB  BWWB", "BB   BWWB", "B     BWWB", "      BWWB",
    "       BB",
};

static void pointer(struct xo_canvas *c, int x, int y) {
    int s = scaled(c, 1) > 0 ? scaled(c, 1) : 1;
    for (int r = 0; r < 19; ++r) {
        const char *row = arrow[r];
        for (int k = 0; row[k];) {
            int from = k;
            char tone = row[k];
            while (row[k] == tone) ++k;
            if (tone == 'B' || tone == 'W')
                xo_paint_fill(c, x + from * s, y + r * s, (k - from) * s, s, tone == 'B' ? DARK : BRIGHT, 255u);
        }
    }
}

void xo_shell_apart(u32 on) {
    apart.on = on != 0u;
    if (!on) apart.valid = 0;
}

u32 xo_shell_apart_card(int *x, int *y, int *size, int *tall, int *grow) {
    if (!apart.on || !apart.valid) return 0;
    *x = apart.x;
    *y = apart.y;
    *size = apart.size;
    *tall = apart.tile ? apart.tall : apart.row ? apart.row_h : apart.size;
    /* V1.67.0: a row does not grow; V1.68.0: a tile grows half as much, as home_tile draws it. */
    *grow = apart.row ? 0 : apart.tile ? (int)xo_theme_value(XO_THEME_GROW) / 2 : (int)xo_theme_value(XO_THEME_GROW);
    return 1;
}

/* V1.67.0: the list a page shows, when it is one whose chosen row may be laid apart: 0 otherwise. */
static const struct xo_view *list_now(void) {
    if (xo_menu_typing() || xo_menu_screen() == XO_MENU_PLATFORM || xo_menu_screen() == XO_MENU_MAIN) return 0;
    const struct xo_view *v = xo_view_now();
    if (!v) read_page();
    if (v ? v->kind != XO_VIEW_LIST : page.layout != LAYOUT_LIST) return 0;
    return v ? v : &page.view;
}

/* V1.67.0: what a page's list shows but for which of its rows is chosen, as a sum (never 0), and that row
 * (0xffffffff: none); 0 when the page is not such a list. The same sum: only the chosen row changed. */
u32 xo_shell_page_rest(u32 *chosen) {
    const struct xo_view *d = list_now();
    if (chosen) *chosen = 0xffffffffu;
    if (!d) return 0;
    u32 sum = 0x811c9dc5u;
#define REST_WORD(w) sum = (sum ^ (u32)(w)) * 0x01000193u
#define REST_TEXT(s) do { for (const char *q = (s); *q; ++q) REST_WORD((u8)*q); REST_WORD(0x100u); } while (0)
    REST_WORD(d->kind);
    REST_WORD(d->icon);
    REST_TEXT(d->title);
    REST_TEXT(d->place);
    REST_WORD(d->rows);
    REST_WORD(d->first);
    REST_WORD(d->total);
    REST_WORD(d->more);
    for (u32 i = 0; i < d->rows && i < XO_VIEW_ROWS; ++i) {
        REST_WORD(d->row[i].icon);
        REST_WORD(d->row[i].flags & ~(u32)XO_VIEW_CHOSEN);
        REST_TEXT(d->row[i].label);
        REST_TEXT(d->row[i].detail);
        if (chosen && (d->row[i].flags & XO_VIEW_CHOSEN)) *chosen = i;
    }
    REST_WORD(d->lines);
    for (u32 i = 0; i < d->lines && i < XO_VIEW_LINES; ++i) {
        REST_WORD(d->line[i].tone);
        REST_TEXT(d->line[i].text);
    }
    REST_WORD(d->picture_state);
    REST_WORD((u32)(__UINTPTR_TYPE__)d->picture);
    REST_TEXT(d->empty);
#undef REST_WORD
#undef REST_TEXT
    return sum ? sum : 1u;
}

/* Where card `i` of a section is at rest, as sections_face lays its cards. 0: the section has no such card, or
 * is not laid in cards (the home's other dispositions). */
static u32 card_place(const struct xo_canvas *c, u32 section, u32 i, int *x, int *y, int *side) {
    u32 count = xo_menu_entries(section);
    if (i >= count || (section == XO_MENU_SECTION_HOME && xo_theme_value(XO_THEME_LAYOUT))) return 0;
    int size = count <= 5u ? scaled(c, 196) : scaled(c, 160), gap = count <= 5u ? scaled(c, 28) : scaled(c, 24);
    u32 per_row = 1, grid_rows = 1;
    xo_menu_grid(count, 0, &grid_rows, &per_row);
    int rows = (int)grid_rows;
    int area_top = scaled(c, 226), area_h = (int)c->height - scaled(c, 84) - area_top;
    int y0 = area_top + (area_h - rows * size - (rows - 1) * gap) / 2;
    u32 row = i / per_row, in_row = row ? count - per_row : per_row, col = i % per_row;
    int total = (int)in_row * size + ((int)in_row - 1) * gap;
    *x = ((int)c->width - total) / 2 + (int)col * (size + gap);
    *y = y0 + (int)row * (size + gap);
    *side = size;
    return 1;
}

/* The card chosen now (the face may have been drawn for another one of the same section), alone. */
void xo_shell_chosen(struct xo_canvas *c) {
    struct fonts f;
    if (!c || !apart.valid) return;
    if (apart.row) {                            /* V1.67.0: the row chosen now, where the list was laid. */
        const struct xo_view *d = list_now();
        u32 i = 0;
        while (d && i < d->rows && !(d->row[i].flags & XO_VIEW_CHOSEN)) i++;
        if (!d || i >= d->rows) {
            apart.valid = 0;
            return;
        }
        pick_fonts(c, &f);
        apart.index = i;
        apart.y = apart.list_y + (int)i * apart.row_h;
        row_draw(c, &f, colours(), &d->row[i], apart.list_x, apart.y, apart.list_w, apart.row_h, apart.small ? f.small : f.body, 1, 255u);
        return;
    }
    if (apart.tile) {                           /* V1.68.0: the tile chosen now. */
        u32 chosen = xo_menu_selection();
        if (xo_menu_section() != 0u || !tile_place(c, chosen, &apart.x, &apart.y, &apart.size, &apart.tall)) {
            apart.valid = 0;
            return;
        }
        apart.index = chosen;
        pick_fonts(c, &f);
        home_tile(c, &f, apart.x, apart.y, apart.size, apart.tall, chosen, 1, 256u, 255u);
        return;
    }
    u32 section = xo_menu_section(), selection = xo_menu_selection();
    if (section != apart.section || !card_place(c, section, selection, &apart.x, &apart.y, &apart.size)) {
        apart.valid = 0;
        return;
    }
    apart.index = selection;
    pick_fonts(c, &f);
    card(c, &f, apart.x, apart.y, apart.size, apart.section, apart.index, 1, 256u, 255u);
}

void xo_shell_pointer(struct xo_canvas *c, int x, int y) {
    if (c) pointer(c, x, y);
}

/* ---- rest, and goodbye ---- */
static void rested(struct xo_canvas *c, const struct fonts *f, const struct xo_shell_status *s) {
    if (!s->rest) return;
    u32 r = s->rest > 256u ? 256u : s->rest;
    xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, DARK, r * 215u / 256u);
    if (r < 128u) return;
    u32 a = (r - 128u) * 2u > 255u ? 255u : (r - 128u) * 2u;
    if (s->clock[0]) {
        int w = (int)xo_text_width(f->title, s->clock);
        xo_paint_text(c, f->title, ((int)c->width - w) / 2, (int)c->height / 2 - (int)f->title->height, s->clock, WHITE, faded(a, 200u));
    }
    if (s->date[0])
        xo_paint_text(c, f->small, ((int)c->width - (int)xo_text_width(f->small, s->date)) / 2, (int)c->height / 2 + scaled(c, 8), s->date,
                      GREY, faded(a, 200u));
}

/* ---- V1.18.0: the guide button's panel (include/shell.h) ---- */
/* V1.78.0 (the user's "le bouton guide", the draft's panel): in the layout "arc" the guide's panel is a sheet down
 * the right of the image: the hour and the day; what is open, on a card with its picture (kernel/art.c, the one its
 * name gives); the choices; and the console itself: its temperature, its memory, its processor, each a line that
 * fills. The choices and what they do are the kernel's, as before. */
static void panel_gauge(struct xo_canvas *c, const struct fonts *f, int x, int y, int w, const char *label, const char *value, u32 part,
                        u32 rgb) {
    int bar = scaled(c, 150), thick = scaled(c, 4) ? scaled(c, 4) : 1, by = y + ((int)f->small->height - thick) / 2;
    xo_paint_text(c, f->small, x, y, xo_lang(label), 0xffffffu, 235u);
    xo_paint_text(c, f->small, x + w - bar - scaled(c, 10) - (int)xo_text_width(f->small, value), y, value, 0xffffffu, 235u);
    xo_paint_round(c, x + w - bar, by, bar, thick, thick / 2, 0xffffffu, 36u);
    xo_paint_round(c, x + w - bar, by, bar * (int)(part > 256u ? 256u : part) / 256, thick, thick / 2, rgb, 255u);
}

static void arc_panel(struct xo_canvas *c, const struct fonts *f, const struct xo_shell_status *s, const struct xo_shell_panel *p) {
    static const struct key keys[3] = {{1u << XO_BUTTON_A, "Valider"}, {1u << XO_BUTTON_B, "Fermer"}, {1u << XO_BUTTON_CROSS, "Choisir"}};
    const struct palette *pal = colours();
    char text[80], plain[64];
    u32 count = p->count < XO_SHELL_PANEL_CHOICES ? p->count : XO_SHELL_PANEL_CHOICES;
    int w = scaled(c, 408), x = (int)c->width - w, pad = scaled(c, 30), inner = w - 2 * pad, thin = scaled(c, 1) ? scaled(c, 1) : 1;
    xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, 0x05060du, 110u);
    xo_paint_fill(c, x, 0, w, (int)c->height, 0x0b0e1du, 246u);
    xo_paint_fill(c, x, 0, thin, (int)c->height, 0xffffffu, 34u);
    xo_paint_fill(c, x + thin, 0, scaled(c, 12), (int)c->height, pal->accent, 22u);        /* Its edge's light. */
    /* The disc of what is open; XenonOS and the day; the hour. */
    int disc = scaled(c, 28), dx = x + pad + disc, dy = scaled(c, 60), mark = (int)f->marks->size, lx = x + pad + 2 * disc + scaled(c, 14);
    xo_paint_round(c, dx - disc, dy - disc, 2 * disc, 2 * disc, disc, pal->accent, 215u);
    xo_paint_frame(c, dx - disc, dy - disc, 2 * disc, 2 * disc, disc, 2 * thin, pal->light, 190u);
    xo_paint_icon(c, f->marks, p->icon < XO_ICON_COUNT ? p->icon : XO_ICON_PROGRAMS, dx - mark / 2, dy - mark / 2, 0xffffffu, 255u);
    xo_paint_text(c, f->body, lx, dy - (int)f->body->height + scaled(c, 4), "XenonOS", 0xffffffu, 255u);
    xo_paint_text(c, f->body, lx + 1, dy - (int)f->body->height + scaled(c, 4), "XenonOS", 0xffffffu, 255u);
    if (s->date[0]) xo_paint_text(c, f->small, lx, dy + scaled(c, 4), s->date, 0xffffffu, 170u);
    if (s->clock[0])
        xo_paint_text(c, f->title, x + w - pad - (int)xo_text_width(f->title, s->clock), dy - (int)f->title->height / 2, s->clock,
                      0xffffffu, 255u);
    /* What is open: its picture, its name, what is said of it. */
    int y = scaled(c, 108);
    spaced_text(c, f->small, x + pad, y, xo_lang("En cours"), 0xffffffu, 150u);
    y += (int)f->small->height + scaled(c, 6);
    int card_h = scaled(c, 78), pw = scaled(c, 96), ph = scaled(c, 54), r = scaled(c, 16);
    xo_paint_round(c, x + pad, y, inner, card_h, r, 0xffffffu, 16u);
    xo_paint_frame(c, x + pad, y, inner, card_h, r, thin, 0xffffffu, 34u);
    plain_name(plain, sizeof(plain), p->name);
    u32 seed = text_sum(plain);
    const u32 *pair = art_pairs[(seed >> 8) % ART_PAIRS];
    art.made_now = 0;                           /* Not a face: its one picture is made the first time it is shown. */
    const u32 *picture = art_of((u32)pw, (u32)ph, (seed >> 16) % XO_ART_MOTIFS, pair[0], pair[1], seed, (u32)scaled(c, 10), 1u);
    if (picture) xo_paint_picture(c, x + pad + scaled(c, 12), y + (card_h - ph) / 2, (u32)pw, (u32)ph, picture, 255u);
    else xo_paint_round(c, x + pad + scaled(c, 12), y + (card_h - ph) / 2, pw, ph, scaled(c, 10), pair[1], 255u);
    int tx = x + pad + scaled(c, 12) + pw + scaled(c, 14), room = x + w - pad - scaled(c, 12) - tx;
    int both = 2 * (int)f->small->height - scaled(c, 2), ty = y + (card_h - both) / 2;
    fit(text, sizeof(text), xo_lang(plain), f->small, room > 1 ? (u32)room - 1u : 1u);
    xo_paint_text(c, f->small, tx, ty, text, 0xffffffu, 255u);
    xo_paint_text(c, f->small, tx + 1, ty, text, 0xffffffu, 255u);
    fit(text, sizeof(text), xo_lang(p->label), f->small, room > 0 ? (u32)room : 1u);
    xo_paint_text(c, f->small, tx, ty + (int)f->small->height - scaled(c, 2), text, 0xffffffu, 180u);
    /* The choices. */
    y += card_h + scaled(c, 16);
    int rh = scaled(c, 44), size = (int)f->tiny->size;
    for (u32 i = 0; i < count; ++i, y += rh) {
        u32 on = i == p->chosen, red = i == p->danger;
        int row_h = rh - scaled(c, 4);
        if (on) {
            xo_paint_round(c, x + pad - scaled(c, 8), y, inner + scaled(c, 16), row_h, scaled(c, 12), pal->chosen, 235u);
            xo_paint_frame(c, x + pad - scaled(c, 8), y, inner + scaled(c, 16), row_h, scaled(c, 12), thin, pal->light, 200u);
        }
        u32 icon = p->icons[i] < XO_ICON_COUNT ? p->icons[i] : XO_ICON_PLAY;
        xo_paint_icon(c, f->tiny, icon, x + pad + scaled(c, 4), y + (row_h - size) / 2, on ? 0xffffffu : red ? RED : pal->light, 255u);
        int cx = x + pad + scaled(c, 4) + size + scaled(c, 14), space = x + w - pad - cx;
        fit(text, sizeof(text), xo_lang(p->choices[i] ? p->choices[i] : ""), f->body, space > 0 ? (u32)space : 1u);
        xo_paint_text(c, f->body, cx, y + (row_h - (int)f->body->height) / 2, text, 0xffffffu, on ? 255u : 225u);
    }
    /* The console itself. */
    int keys_y = (int)c->height - scaled(c, 58), step = (int)f->small->height + scaled(c, 8);
    int gy = keys_y - scaled(c, 20) - 3 * step - (int)f->small->height - scaled(c, 6);
    if (gy >= y + scaled(c, 4)) {                       /* Six choices leave it its room; more would not. */
        spaced_text(c, f->small, x + pad, gy, xo_lang("La console"), 0xffffffu, 150u);
        gy += (int)f->small->height + scaled(c, 6);
        u32 n = put_number(text, sizeof(text), 0, s->degrees > 199u ? 199u : s->degrees);
        put_text(text, sizeof(text), n, " \xb0" "C");
        panel_gauge(c, f, x + pad, gy, inner, "Temp\xe9rature", s->degrees ? text : "-", s->degrees * 256u / 100u,
                    s->degrees >= 80u ? AMBER : pal->light);
        n = put_number(text, sizeof(text), 0, s->memory > 100u ? 0u : s->memory);
        put_text(text, sizeof(text), n, " %");
        panel_gauge(c, f, x + pad, gy + step, inner, "M\xe9moire", s->memory > 100u ? "-" : text, s->memory > 100u ? 0u : s->memory * 256u / 100u,
                    pal->light);
        n = put_number(text, sizeof(text), 0, s->load > 100u ? 0u : s->load);
        put_text(text, sizeof(text), n, " %");
        panel_gauge(c, f, x + pad, gy + 2 * step, inner, "Processeur", s->load > 100u ? "-" : text, s->load > 100u ? 0u : s->load * 256u / 100u,
                    pal->light);
    }
    keys_line(c, f, x + pad, keys_y, keys, 3, 255u);
}

void xo_shell_panel(struct xo_canvas *c, const struct xo_shell_status *s, const struct xo_shell_panel *p) {
    static const struct key keys[3] = {{1u << XO_BUTTON_A, "Valider"}, {1u << XO_BUTTON_B, "Fermer"},
                                       {1u << XO_BUTTON_CROSS, "Choisir"}};
    const struct palette *pal = colours();
    struct fonts f;
    char text[80];
    if (!c || !s || !p) return;
    pick_fonts(c, &f);
    u32 count = p->count < XO_SHELL_PANEL_CHOICES ? p->count : XO_SHELL_PANEL_CHOICES;
    u32 sheet = xo_theme_value(XO_THEME_LAYOUT) == 3u;   /* V1.75.0, the arc: a sheet down the right side of the image. */
    if (sheet) {                                        /* V1.78.0: its own drawing. */
        arc_panel(c, &f, s, p);
        return;
    }
    xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, DARK, sheet ? 120u : 150u);
    int w = scaled(c, 660), pad = scaled(c, 30), tile = scaled(c, 36), disc = scaled(c, 56), rh = scaled(c, 46);
    int keys_h = (int)f.small->height + scaled(c, 6), line = scaled(c, 2) ? scaled(c, 2) : 1;
    int h = pad + tile + scaled(c, 20) + disc + scaled(c, 18) + (int)count * rh + scaled(c, 16) + keys_h + pad;
    if (w > (int)c->width - scaled(c, 40)) w = (int)c->width - scaled(c, 40);
    int x = ((int)c->width - w) / 2, y = ((int)c->height - h) / 2;
    if (sheet) {
        w = scaled(c, 440);
        h = (int)c->height;
        x = (int)c->width - w;
        y = 0;
        xo_paint_fill(c, x, 0, w, h, PANEL, 244u);
        xo_paint_fill(c, x, 0, line, h, pal->accent, 230u);
        xo_paint_fill(c, x + line, 0, scaled(c, 10), h, pal->accent, 26u);       /* Its edge's light. */
    } else {
        xo_paint_round(c, x, y, w, h, scaled(c, 24), PANEL, 252u);
        xo_paint_frame(c, x, y, w, h, scaled(c, 24), line, pal->accent, 210u);
    }
    /* XenonOS on the left; the time, the Wi-Fi and the temperature on the right. */
    int top = y + pad;
    if (sheet) {
        arc_strip(c, x + pad, top + scaled(c, 9), scaled(c, 62), scaled(c, 18), 255u);
        xo_paint_text(c, f.body, x + pad + scaled(c, 78), top + (tile - (int)f.body->height) / 2, "XenonOS", WHITE, 255u);
    } else {
        xo_paint_round(c, x + pad, top, tile, tile, scaled(c, 8), CARD, 255u);
        xo_paint_frame(c, x + pad, top, tile, tile, scaled(c, 8), line, pal->accent, 255u);
        xo_paint_text(c, f.small, x + pad + (tile - (int)xo_text_width(f.small, "Xe")) / 2, top + (tile - (int)f.small->height) / 2,
                      "Xe", BRIGHT, 255u);
        xo_paint_text(c, f.body, x + pad + tile + scaled(c, 12), top + (tile - (int)f.body->height) / 2, "XenonOS", WHITE, 255u);
    }
    int right = x + w - pad;
    if (s->clock[0]) {
        right -= (int)xo_text_width(f.body, s->clock);
        xo_paint_text(c, f.body, right, top + (tile - (int)f.body->height) / 2, s->clock, WHITE, 255u);
        right -= scaled(c, 16);
    }
    right -= (int)f.tiny->size;
    xo_paint_icon(c, f.tiny, XO_ICON_WIFI, right, top + (tile - (int)f.tiny->size) / 2, s->wifi == 1u ? pal->light : 0x3a3f66u, 255u);
    right -= scaled(c, 22);
    if (s->degrees && !sheet) {                         /* (The sheet is narrow: the top bar says it.) */
        u32 n = put_number(text, sizeof(text), 0, s->degrees > 199u ? 199u : s->degrees);
        put_text(text, sizeof(text), n, " \xb0" "C");
        item(c, &f, &right, top, tile, XO_ICON_THERMOMETER, text, s->degrees >= 80u ? AMBER : WHITE, 255u);
    }
    /* What is open. */
    int ny = top + tile + scaled(c, sheet ? 34 : 20), music = p->icon == XO_ICON_MUSIC;
    xo_paint_disc(c, (x + pad) * 16 + disc * 8, ny * 16 + disc * 8, disc * 8, pal->card_on, 255u);
    xo_paint_icon(c, f.marks, p->icon < XO_ICON_COUNT ? p->icon : XO_ICON_PROGRAMS, x + pad + (disc - (int)f.marks->size) / 2,
                  ny + (disc - (int)f.marks->size) / 2, music ? GREEN : pal->light, 255u);
    int lx = x + pad + disc + scaled(c, 16), room = x + w - pad - lx;
    int both = (int)f.small->height + scaled(c, 2) + (int)f.body->height, ly = ny + (disc - both) / 2;
    fit(text, sizeof(text), xo_lang(p->label), f.small, room > 0 ? (u32)room : 1u);        /* V1.51.0: said. */
    xo_paint_text(c, f.small, lx, ly, text, music ? GREEN : GREY, 255u);
    fit(text, sizeof(text), xo_lang(p->name), f.body, room > 0 ? (u32)room : 1u);
    xo_paint_text(c, f.body, lx, ly + (int)f.small->height + scaled(c, 2), text, WHITE, 255u);
    /* The choices. */
    int ry = ny + disc + scaled(c, 18), size = (int)f.tiny->size, inner = rh - scaled(c, 4);
    for (u32 i = 0; i < count; ++i, ry += rh) {
        u32 on = i == p->chosen, red = i == p->danger;
        if (on) {
            xo_paint_round(c, x + pad - scaled(c, 10), ry, w - 2 * pad + scaled(c, 20), inner, scaled(c, 10), pal->chosen, 230u);
            xo_paint_frame(c, x + pad - scaled(c, 10), ry, w - 2 * pad + scaled(c, 20), inner, scaled(c, 10), 1, pal->light, 160u);
        }
        u32 icon = p->icons[i] < XO_ICON_COUNT ? p->icons[i] : XO_ICON_PLAY;
        xo_paint_icon(c, f.tiny, icon, x + pad + scaled(c, 6), ry + (inner - size) / 2, on ? BRIGHT : red ? RED : pal->light, 255u);
        int tx = x + pad + scaled(c, 6) + size + scaled(c, 16), space = x + w - pad - tx;
        fit(text, sizeof(text), xo_lang(p->choices[i] ? p->choices[i] : ""), f.body, space > 0 ? (u32)space : 1u);
        xo_paint_text(c, f.body, tx, ry + (inner - (int)f.body->height) / 2, text, on ? BRIGHT : WHITE, 255u);
    }
    keys_line(c, &f, x + pad, y + h - pad - keys_h, keys, 3, 255u);
}

void xo_shell_goodbye(struct xo_canvas *c, u32 t) {
    /* V1.81.0: only the fade, to the dark the farewell's animation is drawn on (kernel/bootanim.c). */
    if (t > 256u) t = 256u;
    xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, 0x000000u, t >= 256u ? 255u : t);
}

/* Until V1.80.1: the fade to the theme's dark, the tile "Xe" and "À bientôt". */
__attribute__((unused)) static void goodbye_before(struct xo_canvas *c, u32 t) {
    struct fonts f;
    pick_fonts(c, &f);
    const struct palette *p = colours();
    if (t > 256u) t = 256u;
    xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, DARK, t >= 256u ? 255u : t);
    u32 a = t < 128u ? t * 2u : (256u - t) * 2u;
    if (a > 255u) a = 255u;
    int tile = scaled(c, 120), x = ((int)c->width - tile) / 2, y = ((int)c->height - tile) / 2 - scaled(c, 20);
    xo_paint_round(c, x, y, tile, tile, scaled(c, 24), CARD, a);
    xo_paint_frame(c, x, y, tile, tile, scaled(c, 24), scaled(c, 3), p->accent, a);
    xo_paint_text(c, f.title, x + (tile - (int)xo_text_width(f.title, "Xe")) / 2, y + (tile - (int)f.title->height) / 2, "Xe", BRIGHT, a);
    const char *bye = xo_lang("\xc0 bient\xf4t");
    xo_paint_text(c, f.body, ((int)c->width - (int)xo_text_width(f.body, bye)) / 2, y + tile + scaled(c, 24), bye, WHITE, a);
}

void xo_shell_face(struct xo_canvas *c, u32 now_ms, u32 face, const struct xo_shell_status *s, u32 motion) {
    struct fonts f;
    pick_fonts(c, &f);
    hits.count = 0;                         /* V1.14.0: what this face draws, from nothing. */
    art.face++;                             /* V1.76.0: the cards' pictures laid on this face, one made for it at most; */
    art.made_now = art.wanted = 0;
    art.all_now = !shell.started;           /* the first face of all makes every one it shows. */
    art_places((u32)(scaled(c, ARC_CARD_W) * scaled(c, ARC_CARD_H)));
    hits_width = c->width;                  /* V1.77.0: the image's size, for a launch from its middle. */
    hits_height = c->height;
    if (launching.name[0]) {                /* A program is being started: the launch's face, nothing of the menu. */
        launch_face(c, &f);
        return;
    }
    launched.valid = 0;                       /* Said again by the card or the tile drawn chosen. */
    frost_on = xo_paint_frost(xo_theme_value(XO_THEME_FROST));  /* V1.69.0. */
    apart.valid = apart.row = apart.tile = 0;   /* V1.66.0: said again by a section's cards, a page's rows, the tiles. */
    home_status = s;                        /* V1.54.0: the tiles' live words. */
    drawn_ms = now_ms;
    if (!shell.started) {
        shell.started = 1;
        shell.start_ms = now_ms;
        shell.section = xo_menu_section();
        shell.slide_from = shell.section;
        shell.selection = xo_menu_selection();
        shell.slide_ms = shell.grow_ms = shell.page_ms = now_ms - 1000u;
        shell.note_ms = now_ms - XO_SHELL_NOTE_MS;
    }
    if (face != shell.face) {
        shell.face = face;
        shell.page_ms = now_ms;
        shell.page_title = 0xffffffffu;         /* A page coming in fades in. */
        if (face == XO_SHELL_SECTIONS) shell.slide_ms = now_ms - 1000u;
    }
    /* A new message below the main menu: a note. */
    u32 sum = 0;
    for (u32 k = 0; s->notice[k]; ++k) sum = sum * 31u + (u8)s->notice[k] + 1u;
    if (sum && sum != shell.notice) {
        char said[80];
        drawn_line(s->notice, said, sizeof(said), 1);
        xo_shell_note(said, XO_ICON_INFO, now_ms);
    }
    shell.notice = sum;
    u32 alpha = eased(now_ms, shell.start_ms, XO_SHELL_FADE_MS, motion);
    alpha = alpha >= 256u ? 255u : alpha;
    status_bar(c, &f, s, alpha);
    if (face == XO_SHELL_SECTIONS) sections_face(c, &f, now_ms, motion, alpha);
    else page_face(c, &f, now_ms, motion, alpha);
    note(c, &f, now_ms, motion, alpha);
    rested(c, &f, s);
    if (alpha < 255u) xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, DARK, (255u - alpha) * 3u / 4u);
    if (s->pointer && !s->rest) pointer(c, (int)s->pointer_x, (int)s->pointer_y);
}
