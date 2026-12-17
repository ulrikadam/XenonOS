#include "lang.h"

/* V1.51.0: see include/lang.h. A file stays where the caller read it: its lines are cut there ('=' and each line's
 * end become zeros) and each French text is found by its hash in `slot` (where it begins + 1; 0: free). V1.51.2
 * (the user's "Oui, ajoute-les": English behind the other languages, and sentences with holes): two tables, the
 * language chosen and English behind it; the texts with a '*' are kept apart, tried when nothing else fits. */
#define RING 4u                         /* Rooms for the texts made with numbers, pieces or holes. */
#define STARS 32u
#define NONE 0xffffffffu
#define NUMBERS 4u
struct table {
    char *text;
    u32 *slot;
    u32 slots, count, stars;
    u32 star[STARS];                    /* Where each text with a '*' begins + 1. */
};
static struct {
    struct table main, back;
    u32 turn, sets;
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

static u32 table_set(struct table *t, u8 *file, u32 bytes, u32 *slots, u32 slot_count) {
    t->text = 0;
    t->slot = 0;
    t->slots = t->count = t->stars = 0;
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
            if (key[0] != '@' && t->count < slot_count / 2u) {        /* "@nom": the menu's (kernel/main.c). */
                u32 n = eq - at, mask = slot_count - 1u, h = hash(key, n) & mask, same = 0, holes = 0;
                for (; slots[h]; h = (h + 1u) & mask) {
                    const char *k = (const char *)file + slots[h] - 1u;
                    u32 i = 0;
                    while (i < n && k[i] == key[i]) i++;
                    if (i == n && !k[n]) {                  /* Given twice: the first stays. */
                        same = 1;
                        break;
                    }
                }
                for (u32 i = 0; i < n; ++i) holes += key[i] == '*';
                if (!same) {
                    slots[h] = at + 1u;
                    t->count++;
                    if (holes == 1u && t->stars < STARS) t->star[t->stars++] = at + 1u;
                }
            }
        }
        at = end + 1u;
    }
    if (!t->count) return 0;
    t->text = (char *)file;
    t->slot = slots;
    t->slots = slot_count;
    return t->count;
}

u32 xo_lang_set(u8 *file, u32 bytes, u32 *slots, u32 slot_count) {
    lang.sets++;
    table_set(&lang.back, 0, 0, 0, 0);          /* English behind it: given again, after (xo_lang_set_back). */
    return table_set(&lang.main, file, bytes, slots, slot_count);
}

u32 xo_lang_set_back(u8 *file, u32 bytes, u32 *slots, u32 slot_count) {
    lang.sets++;
    return lang.main.text ? table_set(&lang.back, file, bytes, slots, slot_count) : 0u;
}

u32 xo_lang_sets(void) { return lang.sets; }

static const char *find_in(const struct table *t, const char *s, u32 n) {
    if (!t->text) return 0;
    u32 mask = t->slots - 1u, h = hash(s, n) & mask;
    for (u32 tries = 0; tries < t->slots && t->slot[h]; ++tries, h = (h + 1u) & mask) {
        const char *k = t->text + t->slot[h] - 1u;
        u32 i = 0;
        while (i < n && k[i] == s[i]) i++;
        if (i == n && !k[n]) return k + n + 1u;
    }
    return 0;
}

/* The language chosen's, else English's. */
static const char *find(const char *s, u32 n) {
    const char *said = find_in(&lang.main, s, n);
    return said ? said : find_in(&lang.back, s, n);
}

static u32 digit(char c) { return c >= '0' && c <= '9'; }

/* A number of s[j, n): its end. */
static u32 number_end(const char *s, u32 j, u32 n) {
    while (j < n && (digit(s[j]) || ((s[j] == ',' || s[j] == '.' || s[j] == ':') && j + 1u < n && digit(s[j + 1u])))) j++;
    return j;
}

/* The piece s[0, n) translated into out from `at` (its numbers taken out, then put back in their order); the
 * new end, or NONE when no file has it. */
static u32 piece(const char *s, u32 n, char *out, u32 room, u32 at) {
    char key[XO_LANG_LINE];
    u32 k = 0, from[NUMBERS], to[NUMBERS], numbers = 0;
    const char *said = find(s, n);
    if (!said) {
        for (u32 i = 0; i < n && k + 1u < sizeof(key);) {
            if (digit(s[i]) && numbers < NUMBERS) {
                from[numbers] = i;
                i = number_end(s, i, n);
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

/* The pattern p[0, pn) read along s[0, n) from its start, a '#' taking a number (its place kept, + base): how far
 * it went, or NONE where they differ. */
static u32 forward(const char *p, u32 pn, const char *s, u32 n, u32 *from, u32 *to, u32 *numbers, u32 base) {
    u32 j = 0;
    for (u32 i = 0; i < pn; ++i) {
        if (p[i] != '#') {
            if (j >= n || p[i] != s[j]) return NONE;
            j++;
        } else {
            if (j >= n || !digit(s[j]) || *numbers >= NUMBERS) return NONE;
            from[*numbers] = base + j;
            j = number_end(s, j, n);
            to[(*numbers)++] = base + j;
        }
    }
    return j;
}

/* V1.51.2: s[0, n) by a text with a hole ("Taille : *", "Absent de la cl\xe9 : *", "« * » : #
 * jeux sur #"): its beginning and its end as they are, the hole one sign at least, the most precise text kept; the
 * hole as it is (a name), or translated when it begins with a number a file has ("12 Ko"). The new end, or NONE. */
static u32 holed(const char *s, u32 n, char *out, u32 room, u32 at) {
    const char *best = 0;
    u32 best_n = 0, from[NUMBERS], to[NUMBERS], numbers = 0, hole = 0, hole_end = 0;
    for (u32 w = 0; w < 2u && !best; ++w) {
        const struct table *t = w ? &lang.back : &lang.main;
        for (u32 k = 0; t->text && k < t->stars; ++k) {
            const char *key = t->text + t->star[k] - 1u;
            u32 kn = length(key), star = 0, f[NUMBERS], e[NUMBERS], got = 0;
            while (key[star] != '*') star++;
            if (kn <= best_n) continue;
            u32 a = forward(key, star, s, n, f, e, &got, 0);
            if (a == NONE || a >= n) continue;
            for (u32 b = a + 1u; b <= n; ++b) {
                u32 kept = got;
                if (forward(key + star + 1u, kn - star - 1u, s + b, n - b, f, e, &got, b) == n - b) {
                    best = key;
                    best_n = kn;
                    hole = a;
                    hole_end = b;
                    numbers = got;
                    for (u32 i = 0; i < got; ++i) {
                        from[i] = f[i];
                        to[i] = e[i];
                    }
                    break;
                }
                got = kept;
            }
        }
    }
    if (!best) return NONE;
    u32 used = 0;
    for (const char *said = best + best_n + 1u; *said && at + 1u < room; ++said) {
        if (*said == '#' && used < numbers) {
            for (u32 d = from[used]; d < to[used] && at + 1u < room; ++d) out[at++] = s[d];
            used++;
        } else if (*said == '*') {             /* A size said in the language ("12 Ko"); a name never. */
            u32 made = digit(s[hole]) ? piece(s + hole, hole_end - hole, out, room, at) : NONE;
            if (made != NONE) at = made;
            else for (u32 d = hole; d < hole_end && at + 1u < room; ++d) out[at++] = s[d];
        } else {
            out[at++] = *said;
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

const char *xo_lang(const char *french) {
    if (!lang.main.text || !french || !letters(french)) return french;
    u32 n = length(french), at = 0, any = 0;
    const char *said = find(french, n);
    if (said) return said;
    char *out = lang.ring[lang.turn++ % RING];
    /* Piece by piece between its "·" ("5 jeux · page 2 sur 26"), each without the spaces around it: those no file
     * has stay as they are. */
    for (u32 i = 0; i < n && n < XO_LANG_LINE;) {
        u32 end = i, a = i, b;
        while (end < n && (u8)french[end] != 0xb7u) end++;
        b = end;
        while (a < b && french[a] == ' ') a++;
        while (b > a && french[b - 1u] == ' ') b--;
        for (u32 d = i; d < a && at + 1u < XO_LANG_LINE; ++d) out[at++] = french[d];
        u32 made = b > a ? piece(french + a, b - a, out, XO_LANG_LINE, at) : NONE;
        if (made == NONE && b > a) made = holed(french + a, b - a, out, XO_LANG_LINE, at);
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
