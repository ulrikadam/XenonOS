#include "lang.h"

/* V1.51.0: see include/lang.h. The file stays where the caller read it: its lines are cut there ('=' and each
 * line's end become zeros) and each French text is found by its hash in `slot` (where it begins + 1; 0: free). */
#define RING 4u                         /* Rooms for the texts made with numbers or pieces. */
static struct {
    char *text;
    u32 *slot;
    u32 slots, count, turn, sets;
    char ring[RING][XO_LANG_LINE];
} lang;

void (*xo_lang_missed)(const char *french);

static u32 hash(const char *s, u32 n) {
    u32 h = 0x811c9dc5u;
    for (u32 i = 0; i < n; ++i) h = (h ^ (u8)s[i]) * 0x01000193u;
    return h;
}

static u32 length(const char *s) {
    u32 n = 0;
    while (s[n]) n++;
    return n;
}

u32 xo_lang_set(u8 *file, u32 bytes, u32 *slots, u32 slot_count) {
    lang.sets++;
    lang.text = 0;
    lang.slot = 0;
    lang.slots = lang.count = 0;
    if (!file || !bytes || !slots || slot_count < 16u || (slot_count & (slot_count - 1u))) return 0;
    for (u32 i = 0; i < slot_count; ++i) slots[i] = 0;
    file[bytes] = 0;
    for (u32 at = 0; at < bytes;) {
        u32 end = at, eq;
        while (end < bytes && file[end] != '\n') end++;
        u32 stop = end > at && file[end - 1u] == '\r' ? end - 1u : end;
        for (eq = at; eq < stop && file[eq] != '='; ++eq) {}
        file[stop] = 0;
        file[end] = 0;
        if (eq > at && eq + 1u < stop && file[at] != ';') {          /* A text, and its translation. */
            file[eq] = 0;
            const char *key = (const char *)file + at;
            if (key[0] != '@' && lang.count < slot_count / 2u) {      /* "@nom": the menu's (kernel/main.c). */
                u32 n = eq - at, mask = slot_count - 1u, h = hash(key, n) & mask, same = 0;
                for (; slots[h]; h = (h + 1u) & mask) {
                    const char *k = (const char *)file + slots[h] - 1u;
                    u32 i = 0;
                    while (i < n && k[i] == key[i]) i++;
                    if (i == n && !k[n]) {                  /* Given twice: the first stays. */
                        same = 1;
                        break;
                    }
                }
                if (!same) {
                    slots[h] = at + 1u;
                    lang.count++;
                }
            }
        }
        at = end + 1u;
    }
    if (!lang.count) return 0;
    lang.text = (char *)file;
    lang.slot = slots;
    lang.slots = slot_count;
    return lang.count;
}


u32 xo_lang_sets(void) { return lang.sets; }

static const char *find(const char *s, u32 n) {
    u32 mask = lang.slots - 1u, h = hash(s, n) & mask;
    for (u32 tries = 0; tries < lang.slots && lang.slot[h]; ++tries, h = (h + 1u) & mask) {
        const char *k = lang.text + lang.slot[h] - 1u;
        u32 i = 0;
        while (i < n && k[i] == s[i]) i++;
        if (i == n && !k[n]) return k + n + 1u;
    }
    return 0;
}

static u32 digit(char c) { return c >= '0' && c <= '9'; }

/* The piece s[0, n) translated into out from `at` (its numbers taken out, then put back in their order); the
 * new end, or 0xffffffff when the file does not have it. */
#define NONE 0xffffffffu
#define NUMBERS 4u
static u32 piece(const char *s, u32 n, char *out, u32 room, u32 at) {
    char key[XO_LANG_LINE];
    u32 k = 0, from[NUMBERS], to[NUMBERS], numbers = 0;
    const char *said = find(s, n);
    if (!said) {
        for (u32 i = 0; i < n && k + 1u < sizeof(key);) {
            if (digit(s[i]) && numbers < NUMBERS) {
                from[numbers] = i;
                while (i < n && (digit(s[i]) || ((s[i] == ',' || s[i] == '.' || s[i] == ':') && i + 1u < n && digit(s[i + 1u]))))
                    i++;
                to[numbers++] = i;
                key[k++] = '#';
            } else {
                key[k++] = s[i++];
            }
        }
        if (!numbers || k + 1u >= sizeof(key)) return NONE;
        key[k] = 0;
        said = find(key, k);
        if (!said) return NONE;
    }
    u32 used = 0;
    for (u32 i = 0; said[i] && at + 1u < room; ++i) {
        if (said[i] == '#' && used < numbers) {
            for (u32 d = from[used]; d < to[used] && at + 1u < room; ++d) out[at++] = s[d];
            used++;
        } else {
            out[at++] = said[i];
        }
    }
    out[at] = 0;
    return at;
}

static u32 letters(const char *s) {
    for (; *s; ++s) {
        u8 c = (u8)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0xc0u) return 1;
    }
    return 0;
}

/* s[0, n) as a whole (its numbers taken out), else by a beginning the file knows ("Absent de la cl\xe9 : *": the rest
 * kept as it is, a name), the longest one; the new end in out, or NONE. */
static u32 whole(const char *s, u32 n, char *out, u32 room, u32 at) {
    char key[XO_LANG_LINE];
    u32 made = piece(s, n, out, room, at);
    for (u32 k = n; made == NONE && k > 1u && n + 2u < sizeof(key); --k) {
        if (s[k - 1u] != ' ') continue;
        for (u32 i = 0; i < k; ++i) key[i] = s[i];
        key[k] = '*';
        const char *said = find(key, k + 1u);
        if (!said) continue;
        for (u32 i = 0; said[i] && at + 1u < room; ++i) {
            if (said[i] != '*') out[at++] = said[i];
            else for (u32 d = k; d < n && at + 1u < room; ++d) out[at++] = s[d];
        }
        out[at] = 0;
        made = at;
    }
    return made;
}

const char *xo_lang(const char *french) {
    if (!lang.text || !french || !letters(french)) return french;
    u32 n = length(french), at = 0, any = 0;
    const char *said = find(french, n);
    if (said) return said;
    char *out = lang.ring[lang.turn++ % RING];
    /* Piece by piece between its "·" ("5 jeux · page 2 sur 26"), each without the spaces around it: those the file
     * does not have stay as they are. */
    for (u32 i = 0; i < n && n < XO_LANG_LINE;) {
        u32 end = i, a = i, b;
        while (end < n && (u8)french[end] != 0xb7u) end++;
        b = end;
        while (a < b && french[a] == ' ') a++;
        while (b > a && french[b - 1u] == ' ') b--;
        for (u32 d = i; d < a && at + 1u < XO_LANG_LINE; ++d) out[at++] = french[d];
        u32 made = b > a ? whole(french + a, b - a, out, XO_LANG_LINE, at) : NONE;
        if (made != NONE) {
            any = 1;
            at = made;
        } else {
            for (u32 d = a; d < b && at + 1u < XO_LANG_LINE; ++d) out[at++] = french[d];
        }
        for (u32 d = b; d <= end && d < n && at + 1u < XO_LANG_LINE; ++d) out[at++] = french[d];    /* Spaces, its "·". */
        i = end + 1u;
    }
    out[at] = 0;
    if (any) return out;
    if (xo_lang_missed) xo_lang_missed(french);
    return french;
}

u32 xo_lang_copy(char *out, u32 room, const char *french) {
    const char *said = xo_lang(french);
    u32 n = 0;
    while (said && said[n] && n + 1u < room) {
        out[n] = said[n];
        n++;
    }
    if (room) out[n] = 0;
    return n;
}
