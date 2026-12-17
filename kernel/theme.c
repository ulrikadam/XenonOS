#include "theme.h"

/* V1.52.0: see include/theme.h and docs/THEMES.md. */
static const char *const keys[XO_THEME_COLOURS] = {
    "fond_haut", "fond_bas", "voile1", "voile2", "voile3", "texte", "texte_vif", "texte_doux",
    "sombre", "carte", "bord", "pastille", "panneau", "accent", "accent_clair", "carte_choisie", "ligne_choisie",
    "accueil", "programmes", "jeux", "multimedia", "fichiers", "reglages", "systeme",
};
/* Classique: the colours of kernel/shell.c and kernel/paint.c before V1.52.0. */
static const u32 classic[XO_THEME_COLOURS] = {
    0x0b1026u, 0x17143cu, 0x4f5cffu, 0x8f7bffu, 0x36b8ffu, 0xe8ecf8u, 0xffffffu, 0x8090b0u,
    0x05060du, 0x17183fu, 0x2a2f55u, 0x2a2f55u, 0x0e1230u, 0x8f7bffu, 0xb9b0ffu, 0x2f286eu, 0x4c3fc2u,
    0x8f7bffu, 0x8f7bffu, 0x8f7bffu, 0x8f7bffu, 0x8f7bffu, 0x8f7bffu, 0x8f7bffu,
};

/* V1.53.0: the relief. */
static const char *const value_keys[XO_THEME_VALUES] = {"halo", "ombre", "verre", "pastilles", "grossir", "titres", "fond_anime",
                                                        "disposition", "animation", "glissement", "fond_mouvement",
                                                        "verre_depoli"};
/* V1.54.1: the chosen card grows 12 points at most (16 met its neighbours, the user's "icône qui dépasse"). */
static const u32 value_classic[XO_THEME_VALUES] = {0u, 0u, 200u, 0u, 8u, 0u, 0u, 0u, 0u, 1u, 1u, 0u};
static const u32 value_most[XO_THEME_VALUES] = {255u, 255u, 255u, 255u, 12u, 1u, 4u, 3u, 2u, 2u, 1u, 1u};
static const char *const value_words[] = {"non", "oui", "normaux", "capitales", "les_deux", "vagues", "lumieres", "aurore", "fixe",
                                          "classique", "vitrine", "tuiles", "non", "douce", "vive", "non", "oui", "non", "lent", "fondu", "non", "oui",
                                          "arc"};                               /* V1.74.0. */
static const u8 word_value[] = {0, 110, 0, 1, 0, 1, 2, 3, 4, 0, 1, 2, 0, 1, 2, 0, 1, 0, 1, 2, 0, 1, 3};
static const u8 word_key[] = {XO_THEME_PILLS, XO_THEME_PILLS, XO_THEME_CAPITALS, XO_THEME_CAPITALS, XO_THEME_STYLE,
                              XO_THEME_STYLE, XO_THEME_STYLE, XO_THEME_STYLE, XO_THEME_STYLE, XO_THEME_LAYOUT,
                              XO_THEME_LAYOUT, XO_THEME_LAYOUT, XO_THEME_MOTION, XO_THEME_MOTION, XO_THEME_MOTION,
                              XO_THEME_SLIDE, XO_THEME_SLIDE, XO_THEME_DRIFT, XO_THEME_DRIFT,
                              XO_THEME_SLIDE, XO_THEME_FROST, XO_THEME_FROST, XO_THEME_LAYOUT};

static struct {
    struct xo_theme now;
    u32 sets, ready;
    const u32 *picture;
    u32 width, height;
} theme;

void xo_theme_classic(struct xo_theme *t) {
    t->given = 0;
    for (u32 k = 0; k < XO_THEME_COLOURS; ++k) t->colour[k] = classic[k];
    t->name[0] = 0;
    t->given_values = 0;
    for (u32 k = 0; k < XO_THEME_VALUES; ++k) t->value[k] = value_classic[k];
}

static u32 lower(u8 c) { return c >= 'A' && c <= 'Z' ? c + 32u : c; }

static u32 hex(u8 c) {
    c = (u8)lower(c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10u : 16u;
}

static u32 same_key(const u8 *file, u32 a, u32 b, const char *key) {
    u32 n = 0;
    while (key[n] && a + n < b && lower(file[a + n]) == (u8)key[n]) n++;
    return !key[n] && a + n == b;
}

/* V1.53.0: a value of the relief: a number, or a word its key knows; 1 when read. */
static u32 relief(const u8 *file, u32 ka, u32 kb, u32 va, u32 b, struct xo_theme *t) {
    u32 k = 0;
    while (k < XO_THEME_VALUES && !same_key(file, ka, kb, value_keys[k])) k++;
    if (k == XO_THEME_VALUES || va == b) return 0;
    u32 value = 0, ok = 1;
    if (file[va] >= '0' && file[va] <= '9') {
        for (u32 i = va; ok && i < b; ++i) {
            ok = file[i] >= '0' && file[i] <= '9' && value < 1000u;
            value = value * 10u + (file[i] - '0');
        }
        if (k == XO_THEME_CAPITALS || k == XO_THEME_STYLE || k == XO_THEME_LAYOUT || k == XO_THEME_MOTION
            || k == XO_THEME_SLIDE || k == XO_THEME_DRIFT || k == XO_THEME_FROST)
            ok = 0;
        if (ok && value > value_most[k]) value = value_most[k];
    } else {
        ok = 0;
        for (u32 w = 0; !ok && w < sizeof(word_key); ++w)
            if (word_key[w] == k && same_key(file, va, b, value_words[w])) {
                value = word_value[w];
                ok = 1;
            }
    }
    if (!ok) return 0;
    t->value[k] = value;
    t->given_values |= 1u << k;
    return 1;
}

u32 xo_theme_read(const u8 *file, u32 bytes, struct xo_theme *t) {
    u32 read = 0;
    xo_theme_classic(t);
    if (!file) return 0;
    for (u32 at = 0; at < bytes;) {
        u32 end = at, eq;
        while (end < bytes && file[end] != '\n') end++;
        u32 a = at, b = end;
        at = end + 1u;
        while (a < b && (file[a] == ' ' || file[a] == '\t')) a++;
        while (b > a && (file[b - 1u] == '\r' || file[b - 1u] == ' ' || file[b - 1u] == '\t')) b--;
        if (a == b || file[a] == ';') continue;
        for (eq = a; eq < b && file[eq] != '='; ++eq) {}
        if (eq == b) continue;
        u32 ka = a, kb = eq, va = eq + 1u;
        while (kb > ka && file[kb - 1u] == ' ') kb--;
        while (va < b && file[va] == ' ') va++;
        if (kb - ka == 3u && lower(file[ka]) == 'n' && lower(file[ka + 1u]) == 'o' && lower(file[ka + 2u]) == 'm') {
            u32 n = 0;
            for (u32 i = va; i < b && n + 1u < XO_THEME_NAME; ++i) t->name[n++] = file[i] >= 32u ? (char)file[i] : ' ';
            t->name[n] = 0;
            continue;
        }
        if (relief(file, ka, kb, va, b, t)) {
            read++;
            continue;
        }
        if (va < b && file[va] == '#') va++;
        u32 colour = 0, ok = b - va == 6u;
        for (u32 i = va; ok && i < b; ++i) {
            u32 d = hex(file[i]);
            ok = d < 16u;
            colour = colour << 4 | d;
        }
        for (u32 k = 0; ok && k < XO_THEME_COLOURS; ++k) {
            const char *key = keys[k];
            u32 n = 0;
            while (key[n] && ka + n < kb && lower(file[ka + n]) == (u8)key[n]) n++;
            if (key[n] || ka + n != kb) continue;
            if (!(t->given & (1u << k))) read++;
            t->colour[k] = colour;
            t->given |= 1u << k;
            break;
        }
    }
    return read;
}

void xo_theme_use(const struct xo_theme *t) {
    if (t) theme.now = *t;
    else xo_theme_classic(&theme.now);
    theme.ready = 1;
    theme.picture = 0;
    theme.width = theme.height = 0;
    theme.sets++;
}

u32 xo_theme_colour(u32 which) {
    if (which >= XO_THEME_COLOURS) return 0;
    return theme.ready ? theme.now.colour[which] : classic[which];
}

u32 xo_theme_given(u32 which) { return theme.ready && which < XO_THEME_COLOURS && (theme.now.given >> which & 1u); }

u32 xo_theme_sets(void) { return theme.sets; }

u32 xo_theme_value(u32 which) {
    if (which >= XO_THEME_VALUES) return 0;
    return theme.ready ? theme.now.value[which] : value_classic[which];
}

u32 xo_theme_value_given(u32 which) {
    return theme.ready && which < XO_THEME_VALUES && (theme.now.given_values >> which & 1u);
}

void xo_theme_picture(const u32 *words, u32 width, u32 height) {
    u32 ok = words && width && height;
    theme.picture = ok ? words : 0;
    theme.width = ok ? width : 0;
    theme.height = ok ? height : 0;
    theme.sets++;
}

const u32 *xo_theme_picture_of(u32 *width, u32 *height) {
    *width = theme.width;
    *height = theme.height;
    return theme.picture;
}
