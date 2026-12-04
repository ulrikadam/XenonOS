#include "keymap.h"

/* From a key of a USB keyboard to a character.
 *
 * A keyboard does not say which letter a key bears, only where the key is
 * (its "usage" number, defined for a US keyboard). Each table below gives,
 * for the places where a country's keyboard differs from the US one, what
 * it prints there: alone, with Shift, and with AltGr. Characters are ISO
 * 8859-1 codes; 1 to 5 stand for the "dead" accent keys, which print
 * nothing until the next letter. Pure calculation, written from the
 * engravings of the keyboards; the euro sign has no ISO 8859-1 code and is
 * left out.
 */
struct key { u8 usage, plain, shift, altgr; };
enum { GRAVE = 1, ACUTE, CIRCUMFLEX, TILDE, DIAERESIS };

/* AZERTY: A and Q, Z and W exchanged, M beside L. */
#define AZERTY {0x04, 'q', 'Q', 0}, {0x14, 'a', 'A', 0}, {0x1a, 'z', 'Z', 0}, {0x1d, 'w', 'W', 0}, \
               {0x33, 'm', 'M', 0}, {0x10, ',', '?', 0}, {0x36, ';', '.', 0}, {0x37, ':', '/', 0}

static const struct key france[] = {
    {0x35, 0xb2, 0, 0},
    {0x1e, '&', '1', 0}, {0x1f, 0xe9, '2', '~'}, {0x20, '"', '3', '#'}, {0x21, '\'', '4', '{'},
    {0x22, '(', '5', '['}, {0x23, '-', '6', '|'}, {0x24, 0xe8, '7', '`'}, {0x25, '_', '8', '\\'},
    {0x26, 0xe7, '9', '^'}, {0x27, 0xe0, '0', '@'}, {0x2d, ')', 0xb0, ']'}, {0x2e, '=', '+', '}'},
    AZERTY,
    {0x2f, CIRCUMFLEX, DIAERESIS, 0}, {0x30, '$', 0xa3, 0xa4}, {0x31, '*', 0xb5, 0}, {0x32, '*', 0xb5, 0},
    {0x34, 0xf9, '%', 0}, {0x38, '!', 0xa7, 0}, {0x64, '<', '>', 0}, {0, 0, 0, 0}
};

static const struct key belgium[] = {
    {0x35, 0xb2, 0xb3, 0},
    {0x1e, '&', '1', '|'}, {0x1f, 0xe9, '2', '@'}, {0x20, '"', '3', '#'}, {0x21, '\'', '4', 0},
    {0x22, '(', '5', 0}, {0x23, 0xa7, '6', '^'}, {0x24, 0xe8, '7', 0}, {0x25, '!', '8', 0},
    {0x26, 0xe7, '9', '{'}, {0x27, 0xe0, '0', '}'}, {0x2d, ')', 0xb0, 0}, {0x2e, '-', '_', 0},
    AZERTY,
    {0x2f, CIRCUMFLEX, DIAERESIS, '['}, {0x30, '$', '*', ']'}, {0x31, 0xb5, 0xa3, '`'}, {0x32, 0xb5, 0xa3, '`'},
    {0x34, 0xf9, '%', ACUTE}, {0x38, '=', '+', '~'}, {0x64, '<', '>', '\\'}, {0, 0, 0, 0}
};

#define QWERTY_SIGNS {0x1e, '1', '!', 0}, {0x21, '4', '$', 0}, {0x22, '5', '%', 0}, {0x23, '6', '^', 0}, \
                     {0x24, '7', '&', 0}, {0x25, '8', '*', 0}, {0x26, '9', '(', 0}, {0x27, '0', ')', 0}, \
                     {0x2d, '-', '_', 0}, {0x2e, '=', '+', 0}, {0x2f, '[', '{', 0}, {0x30, ']', '}', 0}, \
                     {0x33, ';', ':', 0}, {0x36, ',', '<', 0}, {0x37, '.', '>', 0}, {0x38, '/', '?', 0}, \
                     {0x64, '\\', '|', 0}

static const struct key united_states[] = {
    QWERTY_SIGNS, {0x1f, '2', '@', 0}, {0x20, '3', '#', 0}, {0x31, '\\', '|', 0}, {0x32, '\\', '|', 0},
    {0x34, '\'', '"', 0}, {0x35, '`', '~', 0}, {0, 0, 0, 0}
};

static const struct key united_kingdom[] = {
    QWERTY_SIGNS, {0x1f, '2', '"', 0}, {0x20, '3', 0xa3, 0}, {0x31, '#', '~', 0}, {0x32, '#', '~', 0},
    {0x34, '\'', '@', 0}, {0x35, '`', 0xac, 0xa6}, {0, 0, 0, 0}
};

/* Germany, Spain, Italy: the same signs on the digits and around M. */
#define EUROPE_SIGNS {0x1e, '1', '!', 0}, {0x22, '5', '%', 0}, {0x36, ',', ';', 0}, {0x37, '.', ':', 0}, \
                     {0x38, '-', '_', 0}

static const struct key germany[] = {
    {0x1c, 'z', 'Z', 0}, {0x1d, 'y', 'Y', 0}, {0x14, 'q', 'Q', '@'}, {0x10, 'm', 'M', 0xb5},
    {0x35, CIRCUMFLEX, 0xb0, 0}, {0x1f, '2', '"', 0xb2}, {0x20, '3', 0xa7, 0xb3}, {0x21, '4', '$', 0},
    {0x23, '6', '&', 0}, {0x24, '7', '/', '{'}, {0x25, '8', '(', '['}, {0x26, '9', ')', ']'},
    {0x27, '0', '=', '}'}, {0x2d, 0xdf, '?', '\\'}, {0x2e, ACUTE, GRAVE, 0}, {0x2f, 0xfc, 0xdc, 0},
    {0x30, '+', '*', '~'}, {0x31, '#', '\'', 0}, {0x32, '#', '\'', 0}, {0x33, 0xf6, 0xd6, 0},
    {0x34, 0xe4, 0xc4, 0}, {0x64, '<', '>', '|'}, EUROPE_SIGNS, {0, 0, 0, 0}
};

static const struct key spain[] = {
    {0x35, 0xba, 0xaa, '\\'}, {0x1e, '1', '!', '|'}, {0x1f, '2', '"', '@'},
    {0x20, '3', 0xb7, '#'}, {0x21, '4', '$', '~'}, {0x23, '6', '&', 0xac}, {0x24, '7', '/', 0},
    {0x25, '8', '(', 0}, {0x26, '9', ')', 0}, {0x27, '0', '=', 0}, {0x2d, '\'', '?', 0},
    {0x2e, 0xa1, 0xbf, 0}, {0x2f, GRAVE, CIRCUMFLEX, '['}, {0x30, '+', '*', ']'}, {0x31, 0xe7, 0xc7, '}'},
    {0x32, 0xe7, 0xc7, '}'}, {0x33, 0xf1, 0xd1, 0}, {0x34, ACUTE, DIAERESIS, '{'}, {0x64, '<', '>', 0},
    EUROPE_SIGNS, {0, 0, 0, 0}
};

static const struct key italy[] = {
    {0x35, '\\', '|', 0}, {0x1f, '2', '"', 0}, {0x20, '3', 0xa3, 0}, {0x21, '4', '$', 0},
    {0x23, '6', '&', 0}, {0x24, '7', '/', '{'}, {0x25, '8', '(', 0}, {0x26, '9', ')', 0},
    {0x27, '0', '=', '}'}, {0x2d, '\'', '?', '`'}, {0x2e, 0xec, '^', '~'}, {0x2f, 0xe8, 0xe9, '['},
    {0x30, '+', '*', ']'}, {0x31, 0xf9, 0xa7, 0}, {0x32, 0xf9, 0xa7, 0}, {0x33, 0xf2, 0xe7, '@'},
    {0x34, 0xe0, 0xb0, '#'}, {0x64, '<', '>', 0}, EUROPE_SIGNS, {0, 0, 0, 0}
};

/* The same on every keyboard. */
static const struct key everywhere[] = {
    {0x2c, ' ', ' ', 0},
    {0x54, '/', '/', 0}, {0x55, '*', '*', 0}, {0x56, '-', '-', 0}, {0x57, '+', '+', 0},
    {0x59, '1', '1', 0}, {0x5a, '2', '2', 0}, {0x5b, '3', '3', 0}, {0x5c, '4', '4', 0},
    {0x5d, '5', '5', 0}, {0x5e, '6', '6', 0}, {0x5f, '7', '7', 0}, {0x60, '8', '8', 0},
    {0x61, '9', '9', 0}, {0x62, '0', '0', 0}, {0x63, '.', '.', 0}, {0, 0, 0, 0}
};

static const struct { const struct key *keys; const char *name; } layouts[XO_KEYMAP_LAYOUTS] = {
    {france, "AZERTY FRANCE"}, {belgium, "AZERTY BELGIQUE"}, {united_states, "QWERTY ETATS-UNIS"},
    {united_kingdom, "QWERTY ROYAUME-UNI"}, {germany, "QWERTZ ALLEMAGNE"}, {spain, "QWERTY ESPAGNE"},
    {italy, "QWERTY ITALIE"}
};
static u32 selected;

void xo_keymap_select(u32 layout) { selected = layout < XO_KEYMAP_LAYOUTS ? layout : 0; }
u32 xo_keymap_selected(void) { return selected; }
const char *xo_keymap_name(u32 layout) { return layouts[layout < XO_KEYMAP_LAYOUTS ? layout : 0].name; }

static const struct key *find(const struct key *table, u32 usage) {
    for (; table->usage; ++table)
        if (table->usage == usage) return table;
    return 0;
}

u32 xo_keymap(u32 usage, u32 modifiers, u32 caps_lock) {
    u32 shift = (modifiers & 0x22u) != 0;
    /* AltGr is the right Alt key; Ctrl with the left Alt does the same. */
    u32 altgr = (modifiers & 0x40u) || ((modifiers & 0x11u) && (modifiers & 0x04u));
    switch (usage) {
    case 0x28: case 0x58: return XO_KEY_ENTER;
    case 0x29: return XO_KEY_ESCAPE;
    case 0x2a: return XO_KEY_BACKSPACE;
    case 0x3b: return XO_KEY_LAYOUT;
    case 0x4f: return XO_KEY_RIGHT;
    case 0x50: return XO_KEY_LEFT;
    case 0x51: return XO_KEY_DOWN_ARROW;
    case 0x52: return XO_KEY_UP_ARROW;
    default: break;
    }
    if (!usage || usage > 0xffu) return 0;
    const struct key *key = find(layouts[selected].keys, usage);
    if (!key) key = find(everywhere, usage);
    if (key) {
        u32 letter = key->shift && key->shift + 0x20u == key->plain;     /* A small letter and its capital. */
        u32 code = altgr ? key->altgr : (shift != (letter && caps_lock)) ? key->shift : key->plain;
        return (code >= GRAVE && code <= DIAERESIS) ? XO_KEY_DEAD + code : code;
    }
    /* The other letters are where a US keyboard has them: usage 4 is A. */
    if (usage >= 0x04u && usage <= 0x1du && !altgr)
        return (shift != (caps_lock != 0) ? 'A' : 'a') + (usage - 0x04u);
    return 0;
}

/* ISO 8859-1 keeps the accented forms of a letter side by side, in the
 * order grave, acute, circumflex, tilde, diaeresis; E, I and U have no
 * tilde, so their diaeresis comes fourth. */
u32 xo_keymap_compose(u32 dead, u32 character) {
    u32 accent = dead - XO_KEY_DEAD;
    if (accent < GRAVE || accent > DIAERESIS) return 0;
    if (character == ' ') return accent == GRAVE ? '`' : accent == ACUTE ? 0xb4u : accent == CIRCUMFLEX ? '^'
                               : accent == TILDE ? '~' : 0xa8u;
    u32 small = character >= 'a' && character <= 'z', letter = small ? character - 0x20u : character;
    u32 first = 0, full = 0;
    switch (letter) {
    case 'A': first = 0xc0; full = 1; break;
    case 'E': first = 0xc8; break;
    case 'I': first = 0xcc; break;
    case 'O': first = 0xd2; full = 1; break;
    case 'U': first = 0xd9; break;
    case 'N': return accent == TILDE ? (small ? 0xf1u : 0xd1u) : 0;
    case 'Y': return accent == ACUTE ? (small ? 0xfdu : 0xddu) : (accent == DIAERESIS && small) ? 0xffu : 0;
    default: return 0;
    }
    if (!full && accent == TILDE) return 0;
    u32 place = (!full && accent == DIAERESIS) ? 3u : accent - GRAVE;
    return first + place + (small ? 0x20u : 0u);
}

u32 xo_keymap_type(u32 *pending, u32 key, u32 *out) {
    if (!pending || !out) return 0;
    if (key >= XO_KEY_DEAD) {
        /* The same accent twice gives the accent itself. */
        u32 twice = *pending == key;
        if (twice) out[0] = xo_keymap_compose(key, ' ');
        *pending = twice ? 0 : key;
        return twice;
    }
    if (!key || key >= 0x100u) return 0;        /* Not a character: the accent waits. */
    u32 dead = *pending;
    *pending = 0;
    if (!dead) {
        out[0] = key;
        return 1;
    }
    out[0] = xo_keymap_compose(dead, key);
    if (out[0]) return 1;
    out[0] = xo_keymap_compose(dead, ' ');      /* No such letter: the accent, then the key. */
    out[1] = key;
    return 2;
}

u32 xo_key_repeat(struct xo_key_repeat *r, u32 held, u32 now_ms) {
    if (!r) return 0;
    if (!held || held != r->usage) {
        r->usage = held;
        r->next_ms = now_ms + XO_KEY_REPEAT_DELAY_MS;
        return 0;
    }
    if ((int)(now_ms - r->next_ms) < 0) return 0;
    r->next_ms = now_ms + XO_KEY_REPEAT_PERIOD_MS;
    return 1;
}
