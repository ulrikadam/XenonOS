#include "view.h"
#include "console.h"
#include "french.h"
#include "lang.h"

/* M125: see include/view.h. One description at a time, in static memory;
 * texts are copied, cut to their room, always ended by a zero. */
static struct xo_view view;

static void kept(char *out, u32 room, const char *text) {
    u32 n = 0;
    while (text && text[n] && n + 1u < room) {
        out[n] = text[n];
        n++;
    }
    out[n] = 0;
}

/* V1.51.0: every text of a description is drawn in the chosen language (kernel/lang.c), the French one when its
 * file does not have it; the keys' words are kept French here, said where they are drawn (kernel/shell.c). */
static void copy(char *out, u32 room, const char *french) { kept(out, room, xo_lang(french)); }

static void wipe(void) {
    volatile u8 *p = (volatile u8 *)&view;
    for (u32 i = 0; i < sizeof(view); ++i) p[i] = 0;
}

void xo_view_begin(u32 kind, u32 icon, const char *title) {
    wipe();
    view.kind = kind;
    view.icon = icon;
    view.generation = xo_console_generation();
    copy(view.title, sizeof(view.title), title);
}

void xo_view_place(const char *text) { copy(view.place, sizeof(view.place), text); }

/* V1.80.0: the last row's own picture (include/view.h). */
void xo_view_tile(const u32 *points) {
    if (view.rows) view.tile[view.rows - 1u] = points;
}

void xo_view_row(u32 icon, const char *label, const char *detail, u32 flags) {
    if (view.rows >= XO_VIEW_ROWS) return;
    struct xo_view_row *r = &view.row[view.rows++];
    r->icon = icon;
    r->flags = flags;
    copy(r->label, sizeof(r->label), label);
    copy(r->detail, sizeof(r->detail), detail);
}

void xo_view_grid(u32 across) { view.grid = across; }

void xo_view_tab(const char *label, const char *detail, u32 flags) {
    if (view.tabs >= XO_VIEW_TABS) return;
    struct xo_view_row *r = &view.tab[view.tabs++];
    r->icon = 0;
    r->flags = flags;
    copy(r->label, sizeof(r->label), label);
    copy(r->detail, sizeof(r->detail), detail);
}

void xo_view_scroll(u32 first, u32 total, u32 more) {
    view.first = first;
    view.total = total;
    view.more = more;
}

void xo_view_line(const char *text, u32 tone) {
    if (view.lines >= XO_VIEW_LINES) return;
    view.line[view.lines].tone = tone;
    copy(view.line[view.lines].text, XO_VIEW_LINE_BYTES, text);
    view.lines++;
}

void xo_view_gauge(const char *label, u32 value, u32 most, const char *text, u32 alert) {
    if (view.gauges >= XO_VIEW_GAUGES) return;
    struct xo_view_gauge *g = &view.gauge[view.gauges++];
    g->value = value;
    g->most = most;
    g->alert = alert;
    copy(g->label, sizeof(g->label), label);
    copy(g->text, sizeof(g->text), text);
}

void xo_view_key(u32 button, const char *label) {
    u32 several = (button & XO_VIEW_BUTTONS) != 0;     /* V1.34.0: a mask of buttons. */
    if (view.keys >= XO_VIEW_KEYS || (several ? !(button & ((1u << XO_BUTTONS) - 1u))
                                              || (button & ~XO_VIEW_BUTTONS) >> XO_BUTTONS : button >= XO_BUTTONS)) return;
    view.key[view.keys].button = button;
    kept(view.key[view.keys].label, sizeof(view.key[view.keys].label), label);
    view.keys++;
}

void xo_view_empty(const char *text) { copy(view.empty, sizeof(view.empty), text); }

void xo_view_picture(const u32 *points, u32 width, u32 height, u32 state) {
    u32 shown = state == XO_VIEW_PICTURE_SHOWN && points && width && height;
    view.picture = shown ? points : 0;
    view.picture_width = shown ? width : 0u;
    view.picture_height = shown ? height : 0u;
    view.picture_state = state == XO_VIEW_PICTURE_SHOWN && !shown ? XO_VIEW_PICTURE_MISSING
                         : state <= XO_VIEW_PICTURE_MISSING ? state : XO_VIEW_PICTURE_NONE;
}

void xo_view_badge(const u32 *logo, u32 width, u32 height, const char *text, u32 favorite) {
    u32 shown = logo && width && height;
    view.badge_logo = shown ? logo : 0;
    view.badge_width = shown ? width : 0u;
    view.badge_height = shown ? height : 0u;
    view.badge_favorite = favorite != 0;
    copy(view.badge, sizeof(view.badge), text);
}

static u32 button_of(const char *w, u32 n) {
    static const struct { const char *word; u32 button; } names[] = {
        {"A", XO_BUTTON_A}, {"B", XO_BUTTON_B}, {"X", XO_BUTTON_X}, {"Y", XO_BUTTON_Y}, {"LB", XO_BUTTON_LB},
        {"RB", XO_BUTTON_RB}, {"START", XO_BUTTON_START}, {"BACK", XO_BUTTON_BACK}, {"GUIDE", XO_BUTTON_GUIDE},
        {"CROIX", XO_BUTTON_CROSS}, {"HAUT", XO_BUTTON_CROSS}, {"BAS", XO_BUTTON_CROSS},
    };
    for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        u32 k = 0;
        while (k < n && names[i].word[k] == w[k]) k++;
        if (k == n && !names[i].word[k]) return names[i].button;
    }
    return XO_BUTTONS;
}

void xo_view_keys_text(const char *line) {
    u32 i = 0;
    while (line && line[i]) {
        while (line[i] == ' ') i++;
        u32 start = i, end = i;
        while (line[end] && !(line[end] == ' ' && line[end + 1u] == ' ')) end++;
        u32 colon = start;
        while (colon + 2u < end && !(line[colon] == ' ' && line[colon + 1u] == ':' && line[colon + 2u] == ' ')) colon++;
        if (colon + 2u < end) {
            u32 we = start;
            while (we < colon && line[we] != ' ' && line[we] != ',') we++;
            u32 button = button_of(line + start, we - start);
            if (button < XO_BUTTONS) {
                char words[64], said[32];
                u32 n = 0;
                for (u32 p = colon + 3u; p < end && n + 1u < sizeof(words); ++p) words[n++] = line[p];
                words[n] = 0;
                xo_french_line(words, said, sizeof(said), 1);
                xo_view_key(button, said);
            }
        }
        i = end;
    }
}

const struct xo_view *xo_view_now(void) {
    return view.kind != XO_VIEW_NONE && view.generation == xo_console_generation() ? &view : 0;
}

void xo_view_drop(void) { wipe(); }
