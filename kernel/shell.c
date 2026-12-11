#include "shell.h"
#include "lang.h"
#include "menu.h"
#include "console.h"
#include "view.h"
#include "french.h"
#include "keyboard.h"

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
#define WHITE 0xe8ecf8u
#define BRIGHT 0xffffffu
#define GREY 0x8090b0u
#define DARK 0x05060du
#define CARD 0x17183fu
#define EDGE 0x2a2f55u
#define PILL 0x2a2f55u
#define PANEL 0x0e1230u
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
static const u32 ink[XO_COLOR_COUNT] = {WHITE, GOLD, GREEN, RED, AMBER, GREY};

static const struct palette *colours(void) {
    u32 a = xo_menu_accent();
    return &palettes[a < XO_MENU_ACCENTS ? a : 0u];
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

/* V1.14.0: what the last face drew where, for a mouse's click (xo_shell_hit). */
#define HITS 48u
static struct {
    u32 count;
    struct {
        int x, y, w, h;
        u32 kind, index, chosen;
    } hit[HITS];
} hits;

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

static void status_bar(struct xo_canvas *c, const struct fonts *f, const struct xo_shell_status *s, u32 alpha) {
    const struct palette *p = colours();
    int x = scaled(c, 64), y = scaled(c, 28), tile = scaled(c, 36);
    xo_paint_round(c, x, y, tile, tile, scaled(c, 8), CARD, alpha);
    xo_paint_frame(c, x, y, tile, tile, scaled(c, 8), scaled(c, 2) ? scaled(c, 2) : 1, p->accent, alpha);
    xo_paint_text(c, f->small, x + (tile - (int)xo_text_width(f->small, "Xe")) / 2, y + (tile - (int)f->small->height) / 2,
                  "Xe", BRIGHT, alpha);
    xo_paint_text(c, f->body, x + tile + scaled(c, 14), y + (tile - (int)f->body->height) / 2, "XenonOS", WHITE, alpha);
    xo_paint_text(c, f->small, x + tile + scaled(c, 14) + (int)xo_text_width(f->body, "XenonOS "),
                  y + (tile - (int)f->small->height) / 2 + scaled(c, 3), s->version, GREY, alpha);
    int right = (int)c->width - scaled(c, 64);
    if (s->clock[0]) {
        right -= (int)xo_text_width(f->body, s->clock);
        xo_paint_text(c, f->body, right, y + (tile - (int)f->body->height) / 2, s->clock, WHITE, alpha);
        right -= scaled(c, 12);
    }
    if (s->date[0]) item(c, f, &right, y, tile, NO_ICON, s->date, GREY, alpha);
    right -= scaled(c, 4);
    right -= (int)f->tiny->size;
    xo_paint_icon(c, f->tiny, XO_ICON_WIFI, right, y + (tile - (int)f->tiny->size) / 2, s->wifi ? p->light : 0x3a3f66u, alpha);
    right -= scaled(c, 22);
    char text[16];
    if (s->degrees) {
        u32 n = put_number(text, sizeof(text), 0, s->degrees > 199u ? 199u : s->degrees);
        n = put_text(text, sizeof(text), n, " \xb0" "C");
        item(c, f, &right, y, tile, XO_ICON_THERMOMETER, text, s->degrees >= 80u ? AMBER : WHITE, alpha);
    }
    if (s->load <= 100u) {
        u32 n = put_number(text, sizeof(text), 0, s->load);
        put_text(text, sizeof(text), n, " %");
        item(c, f, &right, y, tile, XO_ICON_CPU, text, WHITE, alpha);
    }
    if (s->memory <= 100u) {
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

static void card(struct xo_canvas *c, const struct fonts *f, int x, int y, int size, u32 section, u32 entry, u32 chosen,
                 u32 grow, u32 alpha) {
    const struct palette *p = colours();
    int g = chosen ? scaled(c, 8) * (int)grow / 256 : 0;
    int r = scaled(c, 18);
    xo_paint_round(c, x - g, y - g, size + 2 * g, size + 2 * g, r, chosen ? p->card_on : CARD, faded(alpha, chosen ? 235u : 200u));
    xo_paint_frame(c, x - g, y - g, size + 2 * g, size + 2 * g, r, chosen ? scaled(c, 3) : scaled(c, 2), chosen ? p->accent : EDGE, alpha);
    u32 ink_alpha = xo_menu_entry_ready(section, entry) ? alpha : faded(alpha, 110u);   /* Greyed: not there. */
    int icon = (int)f->icons->size;
    u32 lw = 0, lh = 0;
    const u32 *logo = xo_menu_entry_logo(section, entry, &lw, &lh);             /* V1.33.0: a logo.png of the key. */
    if (logo && (lw > (u32)size || lh > (u32)size)) logo = 0;
    if (logo) icon = (int)lh;
    int top = y + (size - icon - (int)f->body->height - (int)f->small->height) / 2;
    const u8 *own = xo_menu_entry_picture(section, entry, f->icons->size);       /* V1.22.0: a program's own. */
    if (logo) xo_paint_picture(c, x + (size - (int)lw) / 2, top, lw, lh, logo, ink_alpha);
    else if (own) xo_paint_mask(c, x + (size - icon) / 2, top, (u32)icon, (u32)icon, own, ((u32)icon + 1u) / 2u,
                                chosen ? BRIGHT : p->light, ink_alpha);
    else xo_paint_icon(c, f->icons, xo_menu_entry_icon(section, entry), x + (size - icon) / 2, top, chosen ? BRIGHT : p->light, ink_alpha);
    char text[40];
    const struct xo_font *font = f->body;
    const char *label = xo_lang(xo_menu_entry_label(section, entry));
    if (xo_text_width(font, label) > (u32)(size - scaled(c, 16))) font = f->small;
    fit(text, sizeof(text), label, font, (u32)(size - scaled(c, 16)));
    int ty = top + icon + scaled(c, 8);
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
    int g = chosen ? scaled(c, 8) * (int)grow / 256 : 0, r = scaled(c, 18);
    xo_paint_round(c, x - g, y - g, size + 2 * g, size + 2 * g, r, chosen ? p->card_on : CARD, faded(alpha, chosen ? 235u : 200u));
    xo_paint_frame(c, x - g, y - g, size + 2 * g, size + 2 * g, r, chosen ? scaled(c, 3) : scaled(c, 2), chosen ? p->accent : EDGE, alpha);
    int icon = (int)f->icons->size;
    u32 lw = 0, lh = 0;
    const u32 *logo = xo_menu_page_logo(at, &lw, &lh);
    if (logo && (lw > (u32)size || lh > (u32)size)) logo = 0;
    if (logo) icon = (int)lh;
    int top = y + (size - icon - (int)f->body->height - (int)f->small->height) / 2;
    const u8 *own = xo_menu_page_picture(at, f->icons->size);
    if (logo) xo_paint_picture(c, x + (size - (int)lw) / 2, top, lw, lh, logo, alpha);
    else if (own) xo_paint_mask(c, x + (size - icon) / 2, top, (u32)icon, (u32)icon, own, ((u32)icon + 1u) / 2u,
                                chosen ? BRIGHT : p->light, alpha);
    else xo_paint_icon(c, f->icons, XO_ICON_GAMEPAD, x + (size - icon) / 2, top, chosen ? BRIGHT : p->light, alpha);
    char text[40];
    const struct xo_font *font = f->body;
    const char *label = xo_lang(xo_menu_page_label(at));
    if (xo_text_width(font, label) > (u32)(size - scaled(c, 16))) font = f->small;
    fit(text, sizeof(text), label, font, (u32)(size - scaled(c, 16)));
    int ty = top + icon + scaled(c, 8);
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
    xo_paint_text(c, f->title, scaled(c, 64), scaled(c, 150), xo_lang(xo_menu_page_heading()), WHITE, alpha);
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
                tile(c, f, x, y, size, i, i == chosen, i == chosen ? grow : 0u, alpha);
                if (!pass || i == chosen) hit_add(x, y, size, size, XO_SHELL_HIT_CARD, i, chosen);
            }
    }
    static const struct key keys[3] = {{1u << XO_BUTTON_CROSS, "Choisir"}, {1u << XO_BUTTON_A, "Ouvrir"},
                                       {1u << XO_BUTTON_B, "Retour"}};
    hint_bar(c, f, keys, 3u, alpha);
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
        shell.grow_ms = now;
    }
    tabs(c, f, now, motion, alpha);
    /* The section's title and cards slide in from the side they come from. */
    u32 e = eased(now, shell.slide_ms, XO_SHELL_SLIDE_MS, motion);
    int shift = scaled(c, 120) * (int)(256u - e) / 256 * (shell.slide_dir ? 1 : -1);
    u32 a = faded(alpha, 64u + e * 3u / 4u);
    xo_paint_text(c, f->title, scaled(c, 64) + shift, scaled(c, 150), xo_lang(xo_menu_section_label(section)), WHITE, a);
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
        if (i != selection) card(c, f, x, y, size, section, i, 0, 0, a);
        hit_add(x, y, size, size, XO_SHELL_HIT_CARD, i, selection);
    }
    if (selection < count) {                    /* The chosen card last: it may grow over its neighbours. */
        u32 row = selection / per_row, in_row = row ? count - per_row : per_row, col = selection % per_row;
        int total = (int)in_row * size + ((int)in_row - 1) * gap;
        card(c, f, ((int)c->width - total) / 2 + (int)col * (size + gap) + shift, y0 + (int)row * (size + gap), size, section,
             selection, 1, grow, a);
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
    xo_paint_round(c, x, y, w, h, scaled(c, 20), PANEL, faded(alpha, 215u));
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
        xo_paint_text(c, font, x + scaled(c, 24) + (int)run->col * cw, ry, run->text, ink[colour], alpha);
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
    const struct xo_view *d = v ? v : &page.view;
    int top = heading(c, f, v ? v->icon : NO_ICON, v ? v->title : page.title, d->place, a);
    int x = scaled(c, 64), w = (int)c->width - 2 * scaled(c, 64), bottom = (int)c->height - scaled(c, 84);
    panel(c, x, top, w, bottom - top, a);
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
    hint_bar(c, f, keys, count, a);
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
    return now - shell.start_ms < XO_SHELL_FADE_MS || now - shell.slide_ms < XO_SHELL_SLIDE_MS || now - shell.grow_ms < XO_SHELL_GROW_MS
        || now - shell.page_ms < 180u || (shell.note_on && (age < 220u || (age + 400u > XO_SHELL_NOTE_MS && age < XO_SHELL_NOTE_MS)));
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
void xo_shell_panel(struct xo_canvas *c, const struct xo_shell_status *s, const struct xo_shell_panel *p) {
    static const struct key keys[3] = {{1u << XO_BUTTON_A, "Valider"}, {1u << XO_BUTTON_B, "Fermer"},
                                       {1u << XO_BUTTON_CROSS, "Choisir"}};
    const struct palette *pal = colours();
    struct fonts f;
    char text[80];
    if (!c || !s || !p) return;
    pick_fonts(c, &f);
    u32 count = p->count < XO_SHELL_PANEL_CHOICES ? p->count : XO_SHELL_PANEL_CHOICES;
    xo_paint_fill(c, 0, 0, (int)c->width, (int)c->height, DARK, 150u);
    int w = scaled(c, 660), pad = scaled(c, 30), tile = scaled(c, 36), disc = scaled(c, 56), rh = scaled(c, 46);
    int keys_h = (int)f.small->height + scaled(c, 6), line = scaled(c, 2) ? scaled(c, 2) : 1;
    int h = pad + tile + scaled(c, 20) + disc + scaled(c, 18) + (int)count * rh + scaled(c, 16) + keys_h + pad;
    if (w > (int)c->width - scaled(c, 40)) w = (int)c->width - scaled(c, 40);
    int x = ((int)c->width - w) / 2, y = ((int)c->height - h) / 2;
    xo_paint_round(c, x, y, w, h, scaled(c, 24), PANEL, 252u);
    xo_paint_frame(c, x, y, w, h, scaled(c, 24), line, pal->accent, 210u);
    /* XenonOS on the left; the time, the Wi-Fi and the temperature on the right. */
    int top = y + pad;
    xo_paint_round(c, x + pad, top, tile, tile, scaled(c, 8), CARD, 255u);
    xo_paint_frame(c, x + pad, top, tile, tile, scaled(c, 8), line, pal->accent, 255u);
    xo_paint_text(c, f.small, x + pad + (tile - (int)xo_text_width(f.small, "Xe")) / 2, top + (tile - (int)f.small->height) / 2,
                  "Xe", BRIGHT, 255u);
    xo_paint_text(c, f.body, x + pad + tile + scaled(c, 12), top + (tile - (int)f.body->height) / 2, "XenonOS", WHITE, 255u);
    int right = x + w - pad;
    if (s->clock[0]) {
        right -= (int)xo_text_width(f.body, s->clock);
        xo_paint_text(c, f.body, right, top + (tile - (int)f.body->height) / 2, s->clock, WHITE, 255u);
        right -= scaled(c, 16);
    }
    right -= (int)f.tiny->size;
    xo_paint_icon(c, f.tiny, XO_ICON_WIFI, right, top + (tile - (int)f.tiny->size) / 2, s->wifi ? pal->light : 0x3a3f66u, 255u);
    right -= scaled(c, 22);
    if (s->degrees) {
        u32 n = put_number(text, sizeof(text), 0, s->degrees > 199u ? 199u : s->degrees);
        put_text(text, sizeof(text), n, " \xb0" "C");
        item(c, &f, &right, top, tile, XO_ICON_THERMOMETER, text, s->degrees >= 80u ? AMBER : WHITE, 255u);
    }
    /* What is open. */
    int ny = top + tile + scaled(c, 20), music = p->icon == XO_ICON_MUSIC;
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
