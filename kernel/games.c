#include "games.h"
#include "pad.h"
#include "picture.h"

/* See include/games.h. Pure: the key through `struct xo_fat`, memory it is given; every file untrusted. */

/* ---- names ---- */
static u32 upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }

/* Latin-1's letters 0xC0 to 0xFF without their accents, upper case. */
static const char unaccented[65] = "AAAAAAACEEEEIIIIDNOOOOOXOUUUUYTSAAAAAAACEEEEIIIIDNOOOOO/OUUUUYTY";

static u32 folded(u8 c) {
    if (c >= 0xc0u) return (u8)unaccented[c - 0xc0u];
    return upper(c);
}

static u32 same_any_case(const char *a, const char *b) {
    u32 k = 0;
    for (; a[k] && b[k]; ++k)
        if (upper((u8)a[k]) != upper((u8)b[k])) return 0;
    return !a[k] && !b[k];
}

static u32 ends_with(const char *name, const char *end) {
    u32 n = 0, e = 0;
    while (name[n]) ++n;
    while (end[e]) ++e;
    return e && n > e && same_any_case(name + n - e, end);
}

static const struct xo_console_kind kinds[] = {
    {"NES", "NES", {".nes", 0, 0, 0}, "XNES.XOA"},
    {"SNES", "Super Nintendo", {".sfc", ".smc", 0, 0}, "XSNES.XOA"},       /* V1.32.0. */
    {"N64", "Nintendo 64", {".n64", ".z64", ".v64", 0}, "N64.XOA"},       /* V1.48.0. */
    {"GB", "Game Boy", {".gb", 0, 0, 0}, "GB.XOA"},                        /* V1.49.3. */
    {"GBC", "Game Boy Color", {".gbc", ".gb", 0, 0}, "GB.XOA"},            /* V1.49.3. */
    /* V1.84.0, the user's "commence l'emulateur xbox 1gen et game cube" (18 December 2026): their first steps,
     * GC.XOA (a disc image, or a homebrew .dol) and XBOX.XOA (an XISO image). */
    {"GAMECUBE", "GameCube", {".iso", ".gcm", ".dol", ".rvz"}, "GC.XOA"},
    {"WII", "Wii", {".iso", ".wbfs", ".rvz", 0}, 0},
    {"WIIU", "Wii U", {".wud", ".wux", ".rpx", 0}, 0},
    {"MASTERSYSTEM", "Master System", {".sms", 0, 0, 0}, "SMS.XOA"},     /* V1.49.1. */
    {"MEGADRIVE", "Mega Drive", {".md", ".gen", ".smd", ".bin"}, "MD.XOA"},  /* V1.49.2. */
    {"SATURN", "Saturn", {".cue", ".chd", ".iso", 0}, 0},
    {"DREAMCAST", "Dreamcast", {".gdi", ".cdi", ".chd", 0}, 0},
    /* V1.73.0, the user's "dans l'onglet Jeux il n'y a pas PlayStation": PS1.XOA, and the disc images it reads (a
     * .cue names other files, which a program cannot open; .chd and .pbp are packed). */
    {"PS1", "PlayStation", {".bin", ".img", ".iso", 0}, "PS1.XOA"},
    {"PS2", "PlayStation 2", {".iso", ".chd", 0, 0}, 0},
    {"XBOX ORIGINAL", "Xbox", {".iso", ".xiso", 0, 0}, "XBOX.XOA"},          /* V1.84.0. */
    {"XBOX360", "Xbox 360", {".iso", ".xex", 0, 0}, 0},
};

const struct xo_console_kind *xo_games_kind(const char *folder) {
    for (u32 i = 0; folder && i < sizeof(kinds) / sizeof(kinds[0]); ++i)
        if (same_any_case(folder, kinds[i].folder)) return &kinds[i];
    return 0;
}

u32 xo_games_is_zip(const char *name) { return name && ends_with(name, ".zip"); }

u32 xo_games_is_game(const struct xo_console_kind *kind, const char *name) {
    if (!name || !name[0] || name[0] == '.') return 0;
    if (xo_games_is_zip(name)) return 1;
    for (u32 i = 0; kind && i < XO_GAMES_EXTENSIONS; ++i)
        if (kind->extension[i] && ends_with(name, kind->extension[i])) return 1;
    return 0;
}

static void copy_name(char *out, const char *in) {
    u32 k = 0;
    for (; k + 1u < XO_FAT_NAME_BYTES && in[k]; ++k) out[k] = in[k];
    out[k] = 0;
}

/* ---- the consoles ---- */
#define PAGE 16u
#define LIST_MOST 8192u                         /* Entries of one folder looked at, at most. */

static u32 count_games(struct xo_fat *fs, u32 folder, const struct xo_console_kind *kind) {
    struct xo_fat_entry page[PAGE];
    u32 games = 0;
    for (u32 skip = 0, more = 1; more && skip < LIST_MOST && games < XO_GAMES_MOST;) {
        u32 got = 0;
        if (xo_fat_list(fs, folder, skip, page, PAGE, &got, &more) || !got) break;
        for (u32 i = 0; i < got; ++i)
            if (!page[i].directory && page[i].size && xo_games_is_game(kind, page[i].name)) ++games;
        skip += got;
    }
    return games < XO_GAMES_MOST ? games : XO_GAMES_MOST;
}

static u32 add_console(struct xo_fat *fs, const struct xo_fat_entry *dir, const char *maker, struct xo_console *out,
                       u32 count, u32 most) {
    if (count >= most) return count;
    const struct xo_console_kind *kind = xo_games_kind(dir->name);
    u32 games = count_games(fs, dir->cluster, kind);
    if (!games) return count;
    out[count].kind = kind;
    copy_name(out[count].folder, dir->name);
    copy_name(out[count].maker, maker);
    out[count].cluster = dir->cluster;
    out[count].games = games;
    return count + 1u;
}

u32 xo_games_consoles(struct xo_fat *fs, u32 emulator, struct xo_console *out, u32 most) {
    struct xo_fat_entry makers[PAGE], consoles[PAGE];
    u32 count = 0;
    if (!fs || !out || !emulator) return 0;
    if (most > XO_GAMES_CONSOLES) most = XO_GAMES_CONSOLES;
    for (u32 skip = 0, more = 1; more && skip < 256u && count < most;) {
        u32 got = 0;
        if (xo_fat_list(fs, emulator, skip, makers, PAGE, &got, &more) || !got) break;
        for (u32 i = 0; i < got && count < most; ++i) {
            if (!makers[i].directory || makers[i].name[0] == '.') continue;
            count = add_console(fs, &makers[i], "", out, count, most);     /* A console straight in Emulator. */
            for (u32 at = 0, inside = 1; inside && at < 256u && count < most;) {
                u32 held = 0;
                if (xo_fat_list(fs, makers[i].cluster, at, consoles, PAGE, &held, &inside) || !held) break;
                for (u32 k = 0; k < held && count < most; ++k)
                    if (consoles[k].directory && consoles[k].name[0] != '.')
                        count = add_console(fs, &consoles[k], makers[i].name, out, count, most);
                at += held;
            }
        }
        skip += got;
    }
    return count;
}

/* ---- the games of a console ---- */
void xo_games_title(const char *file, char *out, u32 room) {
    u32 n = 0, end = 0, depth = 0, k = 0, space = 0;
    if (!out || !room) return;
    out[0] = 0;
    if (!file) return;
    while (file[n]) ++n;
    end = n;
    for (u32 i = n; i > 1u; --i)
        if (file[i - 1u] == '.') {
            end = i - 1u;                       /* No extension. */
            break;
        }
    for (u32 i = 0; i < end && k + 1u < room; ++i) {
        char c = file[i];
        if (c == '(' || c == '[') { ++depth; continue; }
        if ((c == ')' || c == ']') && depth) { --depth; continue; }
        if (depth) continue;
        if (c == ' ' || c == '_') {
            space = k > 0;
            continue;
        }
        if (space && k + 2u < room) out[k++] = ' ';
        space = 0;
        out[k++] = c;
    }
    out[k] = 0;
    if (!k)                                     /* Nothing but brackets: the name as it is. */
        for (; k + 1u < room && k < end; ++k) out[k] = file[k], out[k + 1u] = 0;
}

u32 xo_games_list(struct xo_fat *fs, u32 folder, const struct xo_console_kind *kind, struct xo_game *out, u32 most) {
    struct xo_fat_entry page[PAGE];
    u32 count = 0;
    if (!fs || !out) return 0;
    if (most > XO_GAMES_MOST) most = XO_GAMES_MOST;
    for (u32 skip = 0, more = 1; more && skip < LIST_MOST && count < most;) {
        u32 got = 0;
        if (xo_fat_list(fs, folder, skip, page, PAGE, &got, &more) || !got) break;
        for (u32 i = 0; i < got && count < most; ++i) {
            if (page[i].directory || !page[i].size || !xo_games_is_game(kind, page[i].name)) continue;
            struct xo_game *g = &out[count++];
            copy_name(g->file, page[i].name);
            xo_games_title(g->file, g->label, XO_GAMES_LABEL);
            g->cluster = page[i].cluster;
            g->size = page[i].size;
            g->card = 0;
        }
        skip += got;
    }
    return count;
}

static int compare(const struct xo_game *a, const struct xo_game *b) {
    for (u32 k = 0;; ++k) {
        u32 x = folded((u8)a->label[k]), y = folded((u8)b->label[k]);
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
}

static unsigned short order[XO_GAMES_MOST], spare[XO_GAMES_MOST];

void xo_games_sort(struct xo_game *games, u32 count) {
    if (!games || count < 2u) return;
    if (count > XO_GAMES_MOST) count = XO_GAMES_MOST;
    for (u32 i = 0; i < count; ++i) order[i] = (unsigned short)i;
    for (u32 width = 1; width < count; width *= 2u) {          /* Merging: the same labels keep their order. */
        for (u32 lo = 0; lo < count; lo += 2u * width) {
            u32 mid = lo + width < count ? lo + width : count, hi = lo + 2u * width < count ? lo + 2u * width : count;
            u32 a = lo, b = mid, k = lo;
            while (a < mid && b < hi) spare[k++] = compare(&games[order[b]], &games[order[a]]) < 0 ? order[b++] : order[a++];
            while (a < mid) spare[k++] = order[a++];
            while (b < hi) spare[k++] = order[b++];
        }
        for (u32 i = 0; i < count; ++i) order[i] = spare[i];
    }
    /* games[i] takes what was at order[i]: each cycle once, through one spare game. */
    for (u32 i = 0; i < count; ++i) spare[i] = 0;
    for (u32 i = 0; i < count; ++i) {
        if (spare[i] || order[i] == i) continue;
        struct xo_game held = games[i];
        u32 at = i;
        while (order[at] != i) {
            games[at] = games[order[at]];
            spare[at] = 1;
            at = order[at];
        }
        games[at] = held;
        spare[at] = 1;
    }
}

void xo_games_plain(const char *latin1, char *out, u32 room) {
    u32 k = 0;
    if (!out || !room) return;
    for (; latin1 && latin1[k] && k + 1u < room; ++k) {
        u32 c = folded((u8)latin1[k]);
        out[k] = c >= 0x20u && c <= 0x7eu ? (char)c : '?';
    }
    out[k] = 0;
}

/* V1.34.0: the search. */
u32 xo_games_match(const char *label, const char *query) {
    char name[64], words[64];
    if (!label || !query) return 0;
    xo_games_plain(label, name, sizeof(name));
    xo_games_plain(query, words, sizeof(words));
    for (u32 at = 0; words[at];) {
        while (words[at] == ' ') ++at;
        u32 length = 0;
        while (words[at + length] && words[at + length] != ' ') ++length;
        if (!length) break;
        u32 found = 0;
        for (u32 from = 0; !found && name[from]; ++from) {
            u32 k = 0;
            while (k < length && name[from + k] == words[at + k]) ++k;
            found = k == length;
        }
        if (!found) return 0;
        at += length;
    }
    return 1;
}

/* ---- the cards ---- */
static const char *const fields[XO_CARD_FIELDS] = {"path", "name", "desc", "image", "releasedate", "genre", "players",
                                                   "developer", "publisher"};

static u32 at_text(const u8 *x, u32 bytes, u32 at, const char *text) {
    for (u32 k = 0; text[k]; ++k)
        if (at + k >= bytes || x[at + k] != (u8)text[k]) return 0;
    return 1;
}

static u32 find(const u8 *x, u32 from, u32 end, const char *text) {
    for (u32 at = from; at < end; ++at)
        if (x[at] == (u8)text[0] && at_text(x, end, at, text)) return at;
    return end;
}

static u32 letter(u8 c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

u32 xo_cards_index(const u8 *xml, u32 bytes, struct xo_card *out, u32 most) {
    u32 count = 0;
    if (!xml || !out) return 0;
    for (u32 at = 0; at < bytes && count < most;) {
        u32 start = find(xml, at, bytes, "<game");
        if (start >= bytes) break;
        u32 after = start + 5u;
        if (after >= bytes || letter(xml[after])) {     /* <gameList>, not a game. */
            at = after;
            continue;
        }
        u32 open_end = find(xml, after, bytes, ">");
        if (open_end >= bytes) break;
        if (xml[open_end - 1u] == '/') {               /* <game/>: nothing in it. */
            at = open_end + 1u;
            continue;
        }
        u32 end = find(xml, open_end, bytes, "</game>");
        struct xo_card *card = &out[count];
        for (u32 f = 0; f < XO_CARD_FIELDS; ++f) card->at[f] = card->length[f] = 0;
        for (u32 p = open_end + 1u; p < end;) {
            u32 tag = find(xml, p, end, "<");
            if (tag + 1u >= end) break;
            u32 name = tag + 1u, n = 0;
            while (name + n < end && (letter(xml[name + n]) || xml[name + n] == '_')) ++n;
            u32 close = find(xml, name, end, ">");
            if (!n || close >= end) {
                p = tag + 1u;
                continue;
            }
            p = close + 1u;
            if (xml[close - 1u] == '/') continue;                    /* <image/>: none. */
            for (u32 f = 0; f < XO_CARD_FIELDS; ++f) {
                u32 len = 0;
                while (fields[f][len]) ++len;
                if (len != n || !at_text(xml, end, name, fields[f]) || card->length[f]) continue;
                char closing[16] = "</";
                for (u32 k = 0; k < len; ++k) closing[2u + k] = fields[f][k];
                closing[2u + len] = '>';
                closing[3u + len] = 0;
                u32 stop = find(xml, p, end, closing);
                if (stop >= end) break;
                card->at[f] = p;
                card->length[f] = stop - p;
                p = stop + len + 3u;
                break;
            }
        }
        count += card->length[XO_CARD_PATH] != 0;
        at = end + 7u;
    }
    return count;
}

/* One code from `x` at *at (an entity, a UTF-8 sequence, a byte); 0xffffffff when nothing is left. */
static u32 next_code(const u8 *x, u32 end, u32 *at) {
    if (*at >= end) return 0xffffffffu;
    u8 c = x[*at];
    if (c == '&') {
        u32 semi = *at + 1u;
        while (semi < end && semi < *at + 12u && x[semi] != ';') ++semi;
        if (semi < end && x[semi] == ';') {
            u32 s = *at + 1u, len = semi - s, code = 0xffffffffu;
            if (len == 3u && at_text(x, end, s, "amp")) code = '&';
            else if (len == 2u && at_text(x, end, s, "lt")) code = '<';
            else if (len == 2u && at_text(x, end, s, "gt")) code = '>';
            else if (len == 4u && at_text(x, end, s, "quot")) code = '"';
            else if (len == 4u && at_text(x, end, s, "apos")) code = '\'';
            else if (len >= 2u && x[s] == '#') {
                u32 hex = x[s + 1u] == 'x' || x[s + 1u] == 'X', v = 0, digits = 0;
                for (u32 k = s + 1u + hex; k < semi; ++k, ++digits) {
                    u8 d = x[k];
                    u32 value = d >= '0' && d <= '9' ? d - '0' : hex && (d | 32u) >= 'a' && (d | 32u) <= 'f' ? (d | 32u) - 'a' + 10u : 99u;
                    if (value > (hex ? 15u : 9u) || v > 0x10ffffu) { digits = 0; break; }
                    v = v * (hex ? 16u : 10u) + value;
                }
                if (digits) code = v;
            }
            if (code != 0xffffffffu) {
                *at = semi + 1u;
                return code;
            }
        }
        *at += 1u;
        return '&';
    }
    u32 need = c < 0x80u ? 0 : (c & 0xe0u) == 0xc0u ? 1u : (c & 0xf0u) == 0xe0u ? 2u : (c & 0xf8u) == 0xf0u ? 3u : 99u;
    if (need == 99u || *at + need >= end + (need ? 0u : 1u)) {
        *at += 1u;
        return need ? 0xfffdu : c;
    }
    u32 code = need ? c & (0x3fu >> need) : c;
    for (u32 k = 1; k <= need; ++k) {
        u8 more = x[*at + k];
        if ((more & 0xc0u) != 0x80u) {
            *at += 1u;
            return 0xfffdu;
        }
        code = (code << 6) | (more & 0x3fu);
    }
    *at += 1u + need;
    return code;
}

static u32 put_text(char *out, u32 room, u32 k, const char *text) {
    for (u32 i = 0; text[i] && k + 1u < room; ++i) out[k++] = text[i];
    return k;
}

/* Latin-1 for the interface; with `as_key`, as the key writes a long name ('?' past ASCII, two for a code
 * past 0xffff). */
static u32 decode(const u8 *x, u32 end, u32 at, char *out, u32 room, u32 as_key) {
    u32 k = 0;
    if (!out || !room) return 0;
    for (u32 code; k + 1u < room && (code = next_code(x, end, &at)) != 0xffffffffu;) {
        if (as_key) {
            if (code >= 0x20u && code <= 0x7eu) out[k++] = (char)code;
            else k = put_text(out, room, k, code > 0xffffu ? "??" : "?");
            continue;
        }
        if (code == '\r') continue;
        if (code == '\t') code = ' ';
        if ((code < 0x20u && code != '\n') || (code >= 0x7fu && code < 0xa0u)) continue;
        if (code <= 0xffu) out[k++] = (char)code;
        else if (code == 0x2018u || code == 0x2019u || code == 0x201au || code == 0x2032u) out[k++] = '\'';
        else if (code == 0x201cu || code == 0x201du || code == 0x201eu || code == 0x2033u) out[k++] = '"';
        else if (code == 0x2013u || code == 0x2014u || code == 0x2212u) out[k++] = '-';
        else if (code == 0x2026u) k = put_text(out, room, k, "...");
        else if (code == 0x0152u) k = put_text(out, room, k, "OE");
        else if (code == 0x0153u) k = put_text(out, room, k, "oe");
        else if (code == 0x20acu) k = put_text(out, room, k, "EUR");
        else if (code == 0x2122u) k = put_text(out, room, k, "TM");
        else out[k++] = '?';
    }
    out[k] = 0;
    return k;
}

static u32 field_ok(u32 bytes, const struct xo_card *card, u32 field) {
    return card && field < XO_CARD_FIELDS && card->length[field] && card->at[field] <= bytes
           && card->length[field] <= bytes - card->at[field];
}

u32 xo_cards_text(const u8 *xml, u32 bytes, const struct xo_card *card, u32 field, char *out, u32 room) {
    if (out && room) out[0] = 0;
    if (!xml || !field_ok(bytes, card, field)) return 0;
    return decode(xml, card->at[field] + card->length[field], card->at[field], out, room, 0);
}

u32 xo_cards_match(const u8 *xml, u32 bytes, const struct xo_card *cards, u32 count, struct xo_game *games,
                   u32 games_count) {
    char path[512], *base;
    u32 matched = 0;
    if (!xml || !cards || !games) return 0;
    for (u32 c = 0; c < count; ++c) {
        if (!field_ok(bytes, &cards[c], XO_CARD_PATH)) continue;
        decode(xml, cards[c].at[XO_CARD_PATH] + cards[c].length[XO_CARD_PATH], cards[c].at[XO_CARD_PATH], path,
               sizeof(path), 1);
        base = path;
        for (u32 k = 0; path[k]; ++k)
            if (path[k] == '/' || path[k] == '\\') base = path + k + 1;
        if (!base[0]) continue;
        for (u32 k = 0; base[k]; ++k)
            if (k + 1u >= XO_FAT_NAME_BYTES) {   /* As the key cuts a long name. */
                base[k] = 0;
                break;
            }
        for (u32 g = 0; g < games_count; ++g) {
            if (games[g].card || !same_any_case(games[g].file, base)) continue;
            games[g].card = c + 1u;
            char name[XO_GAMES_LABEL];
            if (xo_cards_text(xml, bytes, &cards[c], XO_CARD_NAME, name, sizeof(name))) {
                u32 k = 0;
                for (; name[k]; ++k) games[g].label[k] = name[k] == '\n' ? ' ' : name[k];
                games[g].label[k] = 0;
            }
            ++matched;
            break;
        }
    }
    return matched;
}

u32 xo_cards_image(const u8 *xml, u32 bytes, const struct xo_card *card, char parts[][XO_FAT_NAME_BYTES], u32 most) {
    char path[512];
    u32 count = 0;
    if (!xml || !parts || !field_ok(bytes, card, XO_CARD_IMAGE)) return 0;
    decode(xml, card->at[XO_CARD_IMAGE] + card->length[XO_CARD_IMAGE], card->at[XO_CARD_IMAGE], path, sizeof(path), 1);
    for (u32 k = 0; path[k];) {
        u32 start = k;
        while (path[k] && path[k] != '/' && path[k] != '\\') ++k;
        u32 length = k - start;
        if (path[k]) ++k;
        if (!length || (length == 1u && path[start] == '.')) continue;
        if (length == 2u && path[start] == '.' && path[start + 1u] == '.') return 0;      /* Never above. */
        if (count >= most) return 0;
        u32 n = 0;
        for (; n < length && n + 1u < XO_FAT_NAME_BYTES; ++n) parts[count][n] = path[start + n];  /* As the key cuts. */
        parts[count][n] = 0;
        ++count;
    }
    return count;
}

/* ---- V1.27.0: a game's picture, at the size it is shown ---- */
void xo_games_fit(u32 width, u32 height, u32 room_w, u32 room_h, u32 *out_w, u32 *out_h) {
    *out_w = *out_h = 0;
    if (!width || !height || !room_w || !room_h || width > 8192u || height > 8192u || room_w > 8192u || room_h > 8192u) return;
    if (width <= room_w && height <= room_h) {
        u32 times = 1;
        while (width * (times + 1u) <= room_w && height * (times + 1u) <= room_h) ++times;
        *out_w = width * times;
        *out_h = height * times;
        return;
    }
    u32 w = room_w, h = height * room_w / width;
    if (h > room_h) {
        h = room_h;
        w = width * room_h / height;
    }
    *out_w = w ? w : 1u;
    *out_h = h ? h : 1u;
}

u32 xo_games_scale(const u32 *from, u32 width, u32 height, u32 *out, u32 out_w, u32 out_h) {
    if (!from || !out || !width || !height || !out_w || !out_h || width > 4096u || height > 4096u || out_w > 4096u
        || out_h > 4096u || width * height > (4u << 20)) return 0;
    for (u32 y = 0; y < out_h; ++y) {
        u32 y0 = y * height / out_h, y1 = (y + 1u) * height / out_h;
        if (y1 <= y0) y1 = y0 + 1u;
        for (u32 x = 0; x < out_w; ++x) {
            u32 x0 = x * width / out_w, x1 = (x + 1u) * width / out_w;
            if (x1 <= x0) x1 = x0 + 1u;
            u32 r = 0, g = 0, b = 0, n = (x1 - x0) * (y1 - y0);
            for (u32 sy = y0; sy < y1; ++sy) {
                const u32 *row = from + sy * width;
                for (u32 sx = x0; sx < x1; ++sx) {
                    r += row[sx] >> 16 & 0xffu;
                    g += row[sx] >> 8 & 0xffu;
                    b += row[sx] & 0xffu;
                }
            }
            out[y * out_w + x] = (r + n / 2u) / n << 16 | (g + n / 2u) / n << 8 | (b + n / 2u) / n;
        }
    }
    return 1;
}

u32 xo_games_cover(const u32 *from, u32 width, u32 height, u32 *out, u32 out_w, u32 out_h, u32 radius) {
    if (!from || !out || !width || !height || !out_w || !out_h || width > 4096u || height > 4096u || out_w > 1024u
        || out_h > 1024u || width * height > (4u << 20))
        return 0;
    /* The part of it kept: as wide as the tile's shape allows, in its middle. */
    u32 left = 0, top = 0, w = width, h = height;
    if (width * out_h > height * out_w) {
        w = height * out_w / out_h;
        left = (width - w) / 2u;
    } else {
        h = width * out_h / out_w;
        top = (height - h) / 2u;
    }
    if (!w) w = 1;
    if (!h) h = 1;
    for (u32 y = 0; y < out_h; ++y) {
        u32 y0 = y * h / out_h, y1 = (y + 1u) * h / out_h;
        if (y1 <= y0) y1 = y0 + 1u;
        for (u32 x = 0; x < out_w; ++x) {
            u32 x0 = x * w / out_w, x1 = (x + 1u) * w / out_w;
            if (x1 <= x0) x1 = x0 + 1u;
            u32 r = 0, g = 0, b = 0, n = (x1 - x0) * (y1 - y0);
            for (u32 sy = y0; sy < y1; ++sy) {
                const u32 *row = from + (top + sy) * width + left;
                for (u32 sx = x0; sx < x1; ++sx) {
                    r += row[sx] >> 16 & 0xffu;
                    g += row[sx] >> 8 & 0xffu;
                    b += row[sx] & 0xffu;
                }
            }
            out[y * out_w + x] = (r + n / 2u) / n << 16 | (g + n / 2u) / n << 8 | (b + n / 2u) / n;
        }
    }
    /* The corners rounded as the drawn pictures' (kernel/art.c): sixteen samples a point. */
    u32 rr = radius;
    if (2u * rr > out_w) rr = out_w / 2u;
    if (2u * rr > out_h) rr = out_h / 2u;
    for (u32 row = 0; row < rr; ++row) {
        for (u32 col = 0; col < rr; ++col) {
            u32 in = 0;
            for (u32 q = 0; q < 16u; ++q) {
                int dx = (int)(rr - col) * 8 - 1 - 2 * (int)(q & 3u), dy = (int)(rr - row) * 8 - 1 - 2 * (int)(q >> 2);
                if (dx * dx + dy * dy <= 64 * (int)(rr * rr)) in++;
            }
            u32 clear = (255u - in * 255u / 16u) << 24;
            out[row * out_w + col] |= clear;
            out[row * out_w + (out_w - 1u - col)] |= clear;
            out[(out_h - 1u - row) * out_w + col] |= clear;
            out[(out_h - 1u - row) * out_w + (out_w - 1u - col)] |= clear;
        }
    }
    return 1;
}

u32 xo_games_scale_clear(const u32 *from, u32 width, u32 height, u32 *out, u32 out_w, u32 out_h) {
    if (!from || !out || !width || !height || !out_w || !out_h || width > 4096u || height > 4096u || out_w > 4096u
        || out_h > 4096u || width * height > (4u << 20)) return 0;
    for (u32 y = 0; y < out_h; ++y) {
        u32 y0 = y * height / out_h, y1 = (y + 1u) * height / out_h;
        if (y1 <= y0) y1 = y0 + 1u;
        for (u32 x = 0; x < out_w; ++x) {
            u32 x0 = x * width / out_w, x1 = (x + 1u) * width / out_w;
            if (x1 <= x0) x1 = x0 + 1u;
            u32 r = 0, g = 0, b = 0, seen = 0, n = (x1 - x0) * (y1 - y0);
            for (u32 sy = y0; sy < y1; ++sy) {
                const u32 *row = from + sy * width;
                for (u32 sx = x0; sx < x1; ++sx) {
                    u32 w = 255u - (row[sx] >> 24);
                    r += (row[sx] >> 16 & 0xffu) * w;
                    g += (row[sx] >> 8 & 0xffu) * w;
                    b += (row[sx] & 0xffu) * w;
                    seen += w;
                }
            }
            u32 clear = 255u - (seen + n / 2u) / n;
            out[y * out_w + x] = !seen ? 0xff000000u
                                 : clear << 24 | (r + seen / 2u) / seen << 16 | (g + seen / 2u) / seen << 8 | (b + seen / 2u) / seen;
        }
    }
    return 1;
}

u32 xo_games_wrap(const char *text, u32 width, u32 *start, u32 *length, u32 most, u32 *cut) {
    u32 lines = 0, at = 0;
    if (cut) *cut = 0;
    if (!text || !width || !start || !length) return 0;
    while (text[at]) {
        if (lines >= most) {
            if (cut) *cut = 1;
            break;
        }
        if (text[at] == '\n') {                 /* A paragraph's end: an empty line, once. */
            ++at;
            if (lines && length[lines - 1u]) {
                start[lines] = at;
                length[lines++] = 0;
            }
            continue;
        }
        while (text[at] == ' ') ++at;
        if (!text[at] || text[at] == '\n') continue;
        u32 n = 0, space = 0;
        while (text[at + n] && text[at + n] != '\n' && n < width) {
            if (text[at + n] == ' ') space = n;
            ++n;
        }
        if (n == width && text[at + n] && text[at + n] != ' ' && text[at + n] != '\n' && space) n = space;
        start[lines] = at;
        length[lines] = n;
        while (length[lines] && text[at + length[lines] - 1u] == ' ') --length[lines];
        ++lines;
        at += n;
    }
    while (lines && !length[lines - 1u]) --lines;
    return lines;
}

/* ---- a game in its .zip ---- */
static u32 le16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 le32(const u8 *p) { return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

static u32 crc_table[256], crc_ready;

u32 xo_crc32(const u8 *data, u32 bytes) {
    if (!crc_ready) {
        for (u32 n = 0; n < 256u; ++n) {
            u32 c = n;
            for (u32 k = 0; k < 8u; ++k) c = c & 1u ? 0xedb88320u ^ (c >> 1) : c >> 1;
            crc_table[n] = c;
        }
        crc_ready = 1;
    }
    u32 c = 0xffffffffu;
    for (u32 i = 0; data && i < bytes; ++i) c = crc_table[(c ^ data[i]) & 0xffu] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

u32 xo_zip_find(const u8 *zip, u32 bytes, const struct xo_console_kind *kind, struct xo_zip_member *out) {
    if (!zip || !out || bytes < 22u) return XO_ZIP_NOT_ZIP;
    u32 eocd = bytes;
    for (u32 back = 22u; back <= bytes && back <= 22u + 65535u; ++back)
        if (le32(zip + bytes - back) == 0x06054b50u) {
            eocd = bytes - back;
            break;
        }
    if (eocd >= bytes) return XO_ZIP_NOT_ZIP;
    u32 entries = le16(zip + eocd + 10u), size = le32(zip + eocd + 12u), at = le32(zip + eocd + 16u);
    if (at > eocd || size > eocd - at) return XO_ZIP_BAD;
    u32 end = at + size;
    for (u32 e = 0; e < entries; ++e) {
        if (at > end || end - at < 46u || le32(zip + at) != 0x02014b50u) return XO_ZIP_BAD;
        const u8 *c = zip + at;
        u32 flags = le16(c + 8u), method = le16(c + 10u), crc = le32(c + 16u), packed = le32(c + 20u);
        u32 unpacked = le32(c + 24u), name_len = le16(c + 28u), extra = le16(c + 30u), comment = le16(c + 32u);
        u32 local = le32(c + 42u);
        if (name_len > end - at - 46u || extra + comment > end - at - 46u - name_len) return XO_ZIP_BAD;
        char name[XO_FAT_NAME_BYTES];
        u32 k = 0;
        for (; k < name_len && k + 1u < sizeof(name); ++k) name[k] = (char)c[46u + k];
        name[k] = 0;
        /* The name's end, whole, for its extension (a name cut here would lose it). */
        char tail[8];
        u32 t = 0, from = name_len > 7u ? name_len - 7u : 0;
        for (; from + t < name_len; ++t) tail[t] = (char)c[46u + from + t];
        tail[t] = 0;
        at += 46u + name_len + extra + comment;
        if (!name_len || c[46u + name_len - 1u] == '/' || xo_games_is_zip(tail)) continue;
        u32 wanted = 0;
        for (u32 x = 0; kind && x < XO_GAMES_EXTENSIONS; ++x)
            if (kind->extension[x] && ends_with(tail, kind->extension[x])) wanted = 1;
        if (!wanted) continue;
        if (flags & 1u) return XO_ZIP_UNSUPPORTED;                     /* Locked. */
        if (packed == 0xffffffffu || unpacked == 0xffffffffu || local == 0xffffffffu) return XO_ZIP_UNSUPPORTED;
        if (method != 0u && method != 8u) return XO_ZIP_UNSUPPORTED;
        if (local > eocd || eocd - local < 30u || le32(zip + local) != 0x04034b50u) return XO_ZIP_BAD;
        u32 data = local + 30u + le16(zip + local + 26u) + le16(zip + local + 28u);
        if (data > eocd || packed > eocd - data) return XO_ZIP_BAD;
        if (method == 0u && packed != unpacked) return XO_ZIP_BAD;
        out->method = method;
        out->at = data;
        out->packed = packed;
        out->size = unpacked;
        out->crc = crc;
        for (u32 i = 0; i <= k; ++i) out->name[i] = name[i];
        return XO_ZIP_OK;
    }
    return XO_ZIP_NONE;
}

u32 xo_zip_extract(const u8 *zip, u32 bytes, const struct xo_zip_member *m, u8 *out, u32 room) {
    if (!zip || !m || !out || m->at > bytes || m->packed > bytes - m->at) return XO_ZIP_BAD;
    if (m->size > room) return XO_ZIP_TOO_LARGE;
    if (m->method == 0u) {
        if (m->packed != m->size) return XO_ZIP_BAD;
        for (u32 i = 0; i < m->size; ++i) out[i] = zip[m->at + i];
    } else if (m->method == 8u) {
        u32 made = 0;
        if (xo_inflate(zip + m->at, m->packed, out, m->size, &made) != XO_PICTURE_OK || made != m->size) return XO_ZIP_BAD;
    } else {
        return XO_ZIP_UNSUPPORTED;
    }
    return xo_crc32(out, m->size) == m->crc ? XO_ZIP_OK : XO_ZIP_CRC;
}

/* ---- V1.32.0: the favourites ---- */
static u32 field_good(const u8 *t, u32 length, u32 room, u32 may_be_empty) {
    if ((!length && !may_be_empty) || length + 1u > room) return 0;
    for (u32 i = 0; i < length; ++i)
        if (t[i] < 0x20u || t[i] == 0x7fu || t[i] == '|') return 0;
    return 1;
}

static void field_copy(char *out, const u8 *t, u32 length) {
    for (u32 i = 0; i < length; ++i) out[i] = (char)t[i];
    out[length] = 0;
}

u32 xo_favorites_read(const u8 *text, u32 bytes, struct xo_favorite *out, u32 most) {
    u32 count = 0, at = 0;
    if (!text || !out) return 0;
    if (most > XO_FAVORITES_MOST) most = XO_FAVORITES_MOST;
    while (at < bytes && count < most) {
        u32 end = at;
        while (end < bytes && text[end] != '\n') ++end;
        u32 stop = end > at && text[end - 1u] == '\r' ? end - 1u : end;
        u32 bar1 = at, bar2;
        while (bar1 < stop && text[bar1] != '|') ++bar1;
        bar2 = bar1 + 1u;
        while (bar2 < stop && text[bar2] != '|') ++bar2;
        if (bar1 < stop && bar2 < stop && field_good(text + at, bar1 - at, XO_FAVORITE_PLACE, 0)
            && field_good(text + bar1 + 1u, bar2 - bar1 - 1u, XO_FAT_NAME_BYTES, 0)
            && field_good(text + bar2 + 1u, stop - bar2 - 1u, XO_GAMES_LABEL, 1)) {
            field_copy(out[count].place, text + at, bar1 - at);
            field_copy(out[count].file, text + bar1 + 1u, bar2 - bar1 - 1u);
            field_copy(out[count].label, text + bar2 + 1u, stop - bar2 - 1u);
            count++;
        }
        at = end + 1u;
    }
    return count;
}

static u32 field_put(u8 *out, u32 n, u32 room, const char *text) {
    for (u32 i = 0; text[i]; ++i) {
        if (n >= room) return room + 1u;
        out[n++] = (u8)text[i];
    }
    return n;
}

u32 xo_favorites_write(const struct xo_favorite *list, u32 count, u8 *out, u32 room) {
    u32 n = 0;
    if (!out || (!list && count)) return 0;
    for (u32 k = 0; k < count && n <= room; ++k) {
        n = field_put(out, n, room, list[k].place);
        n = field_put(out, n, room, "|");
        n = field_put(out, n, room, list[k].file);
        n = field_put(out, n, room, "|");
        n = field_put(out, n, room, list[k].label);
        n = field_put(out, n, room, "\r\n");
    }
    return n <= room ? n : 0u;
}

/* ---- V1.77.0: what was played last (include/games.h) ---- */
static u32 number_read(const u8 *t, u32 length, u32 *value) {
    u32 v = 0;
    if (!length || length > 10u) return 0;
    for (u32 i = 0; i < length; ++i) {
        if (t[i] < '0' || t[i] > '9' || v > 429496729u || (v == 429496729u && t[i] > '5')) return 0;
        v = v * 10u + (u32)(t[i] - '0');
    }
    *value = v;
    return 1;
}

u32 xo_recents_read(const u8 *text, u32 bytes, struct xo_recent *out, u32 most) {
    u32 count = 0, at = 0;
    if (!text || !out) return 0;
    while (at < bytes && count < most) {
        u32 end = at, bars = 0, bar[4];
        while (end < bytes && text[end] != '\n') ++end;
        u32 stop = end > at && text[end - 1u] == '\r' ? end - 1u : end;
        for (u32 i = at; i < stop; ++i)
            if (text[i] == '|') {
                if (bars < 4u) bar[bars] = i;
                bars++;
            }
        struct xo_recent *r = &out[count];
        u32 kind = stop > at + 1u && text[at + 1u] == '|' ? text[at] : 0u;
        if (kind == 'J' && bars == 3u && field_good(text + bar[0] + 1u, bar[1] - bar[0] - 1u, XO_FAVORITE_PLACE, 0)
            && field_good(text + bar[1] + 1u, bar[2] - bar[1] - 1u, XO_FAT_NAME_BYTES, 0)
            && field_good(text + bar[2] + 1u, stop - bar[2] - 1u, XO_GAMES_LABEL, 1)) {
            r->kind = XO_RECENT_GAME;
            r->source = r->size = 0;
            field_copy(r->place, text + bar[0] + 1u, bar[1] - bar[0] - 1u);
            field_copy(r->file, text + bar[1] + 1u, bar[2] - bar[1] - 1u);
            field_copy(r->label, text + bar[2] + 1u, stop - bar[2] - 1u);
            count++;
        } else if ((kind == 'F' || kind == 'M') && bars == 4u && number_read(text + bar[0] + 1u, bar[1] - bar[0] - 1u, &r->source)
                   && r->source <= 3u && r->source != 1u && number_read(text + bar[1] + 1u, bar[2] - bar[1] - 1u, &r->size)
                   && field_good(text + bar[2] + 1u, bar[3] - bar[2] - 1u, XO_FAVORITE_PLACE, 1)
                   && field_good(text + bar[3] + 1u, stop - bar[3] - 1u, XO_FAT_NAME_BYTES, 0)) {
            r->kind = kind == 'F' ? XO_RECENT_FILM : XO_RECENT_MUSIC;
            field_copy(r->place, text + bar[2] + 1u, bar[3] - bar[2] - 1u);
            field_copy(r->file, text + bar[3] + 1u, stop - bar[3] - 1u);
            r->label[0] = 0;
            count++;
        }
        at = end + 1u;
    }
    return count;
}

static u32 number_put(u8 *out, u32 n, u32 room, u32 value) {
    char digits[11];
    u32 d = 0;
    do {
        digits[d++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (d) {
        if (n >= room) return room + 1u;
        out[n++] = (u8)digits[--d];
    }
    return n;
}

u32 xo_recents_write(const struct xo_recent *list, u32 count, u8 *out, u32 room) {
    u32 n = 0;
    if (!out || (!list && count)) return 0;
    for (u32 k = 0; k < count && n <= room; ++k) {
        const struct xo_recent *r = &list[k];
        if (r->kind == XO_RECENT_GAME) {
            n = field_put(out, n, room, "J|");
            n = field_put(out, n, room, r->place);
            n = field_put(out, n, room, "|");
            n = field_put(out, n, room, r->file);
            n = field_put(out, n, room, "|");
            n = field_put(out, n, room, r->label);
        } else if (r->kind == XO_RECENT_FILM || r->kind == XO_RECENT_MUSIC) {
            n = field_put(out, n, room, r->kind == XO_RECENT_FILM ? "F|" : "M|");
            if (n <= room) n = number_put(out, n, room, r->source);
            n = field_put(out, n, room, "|");
            if (n <= room) n = number_put(out, n, room, r->size);
            n = field_put(out, n, room, "|");
            n = field_put(out, n, room, r->place);
            n = field_put(out, n, room, "|");
            n = field_put(out, n, room, r->file);
        } else {
            continue;
        }
        n = field_put(out, n, room, "\r\n");
    }
    return n <= room ? n : 0u;
}

static u32 text_same(const char *a, const char *b) {
    u32 i = 0;
    while (a[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

u32 xo_recents_note(struct xo_recent *list, u32 count, u32 most, const struct xo_recent *fresh) {
    u32 at = 0;
    if (!list || !fresh || !most) return 0xffffffffu;
    if (count > most) count = most;
    while (at < count && !(list[at].kind == fresh->kind && list[at].source == fresh->source && text_same(list[at].place, fresh->place)
                           && text_same(list[at].file, fresh->file)))
        at++;
    if (!at && count) {                                 /* The head already; a film's size may have been unknown. */
        list[0].size = fresh->size;
        return 0xffffffffu;
    }
    if (at == count) {
        if (count < most) count++;
        else at = most - 1u;                            /* Full: the last one leaves. */
    }
    for (u32 k = at; k > 0; --k)
        for (u32 i = 0; i < sizeof(struct xo_recent); ++i) ((u8 *)&list[k])[i] = ((const u8 *)&list[k - 1u])[i];
    for (u32 i = 0; i < sizeof(struct xo_recent); ++i) ((u8 *)&list[0])[i] = ((const u8 *)fresh)[i];
    return count;
}

u32 xo_film_part(const u8 *save, u32 bytes, const char *name, u32 size) {
    u32 sum = 2166136261u;
    if (!save || !name || bytes < 8u) return 0;
    for (u32 i = 0; name[i]; ++i) {                     /* FNV-1a, the case aside: the player's own sum. */
        u32 c = (u8)name[i];
        if (c >= 'a' && c <= 'z') c -= 32u;
        sum = (sum ^ c) * 16777619u;
    }
#define WORD(at) (((u32)save[at] << 24) | ((u32)save[(at) + 1u] << 16) | ((u32)save[(at) + 2u] << 8) | save[(at) + 3u])
    u32 films = WORD(4u);
    if (WORD(0u) != 0x58565231u || films > 30u) return 0;
    for (u32 k = 0; k < films && 8u + (k + 1u) * 16u <= bytes; ++k) {
        u32 at = 8u + k * 16u, left = WORD(at + 8u), length = WORD(at + 12u);
        if (WORD(at) != sum || WORD(at + 4u) != size) continue;
        if (!length || left >= length || length > 4000000u) return 0;          /* Forty-six days: not a film. */
        return left * 1000u / length;
    }
#undef WORD
    return 0;
}

void xo_games_save_name(const char *file, const char *ending, char *out, u32 room) {
    u32 n = 0, dot = 0, length = 0, e = 0;
    if (!out || !room) return;
    while (file && file[length]) ++length;
    while (ending && ending[e]) ++e;
    for (u32 i = 0; i < length; ++i)
        if (file[i] == '.') dot = i;
    if (!dot) dot = length;
    u32 most = room > e + 1u ? room - e - 1u : 0u;
    if (most > 48u) most = 48u;
    for (u32 i = 0; i < dot && n < most; ++i) {
        u32 c = (u8)file[i];
        u32 fine = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-'
                   || c == '_' || c == '.' || c == '(' || c == ')' || c == '[' || c == ']' || c == '\'' || c == '!'
                   || c == ',' || c == '&' || c == '+';
        out[n++] = fine ? (char)c : '_';
    }
    while (n && (out[n - 1u] == ' ' || out[n - 1u] == '.')) --n;
    while (n && (out[0] == ' ' || out[0] == '.')) {
        for (u32 i = 1; i < n; ++i) out[i - 1u] = out[i];
        --n;
    }
    if (!n) {
        static const char nameless[] = "jeu";
        for (; nameless[n] && n < most; ++n) out[n] = nameless[n];
    }
    for (u32 i = 0; i < e && n + 1u < room; ++i) out[n++] = ending[i];
    out[n] = 0;
}

/* ---- V1.83.0: a PlayStation disc's number (include/games.h) ---- */
static u32 is_digit(u32 c) { return c >= '0' && c <= '9'; }
static u32 is_letter(u32 c) { c = upper(c); return c >= 'A' && c <= 'Z'; }

static u32 number_of(const char *name, u32 n, char *out, u32 room) {
    u32 k = 0;
    if (!n || n > 32u || room < 33u) return 0;
    if (n == 11u && is_letter((u8)name[0]) && is_letter((u8)name[1]) && is_letter((u8)name[2]) && is_letter((u8)name[3])
        && name[4] == '_' && is_digit((u8)name[5]) && is_digit((u8)name[6]) && is_digit((u8)name[7]) && name[8] == '.'
        && is_digit((u8)name[9]) && is_digit((u8)name[10])) {
        for (u32 i = 0; i < 4u; ++i) out[k++] = (char)upper((u8)name[i]);
        out[k++] = '-';
        for (u32 i = 5; i < 11u; ++i)
            if (i != 8u) out[k++] = name[i];
        out[k] = 0;
        return k;
    }
    for (u32 i = 0; i < n; ++i) {
        u32 c = (u8)name[i];
        if (is_letter(c) || is_digit(c) || c == '_' || c == '-') {
            out[k++] = (char)upper(c);
        } else if (c == '.') {
            out[k++] = '-';
        } else {
            out[0] = 0;
            return 0;
        }
    }
    out[k] = 0;
    return k;
}

u32 xo_games_disc_number(const char *text, u32 length, char *out, u32 room) {
    if (out && room) out[0] = 0;
    if (!text || !out) return 0;
    for (u32 i = 0; i < length;) {
        u32 at = i;
        while (at < length && (text[at] == ' ' || text[at] == '\t')) ++at;
        if (at + 4u <= length && upper((u8)text[at]) == 'B' && upper((u8)text[at + 1u]) == 'O'
            && upper((u8)text[at + 2u]) == 'O' && upper((u8)text[at + 3u]) == 'T') {
            at += 4u;
            while (at < length && (text[at] == ' ' || text[at] == '\t')) ++at;
            if (at < length && text[at] == '=') {
                u32 end, name;
                ++at;
                while (at < length && (text[at] == ' ' || text[at] == '\t')) ++at;
                for (end = at; end < length && text[end] && text[end] != ';' && text[end] != ' ' && text[end] != '\t'
                               && text[end] != '\r' && text[end] != '\n'; ++end) {}
                name = at;
                for (u32 k = at; k < end; ++k)
                    if (text[k] == '\\' || text[k] == ':' || text[k] == '/') name = k + 1u;
                return number_of(text + name, end - name, out, room);
            }
        }
        while (i < length && text[i] != '\n') ++i;      /* The next line. */
        ++i;
    }
    return 0;
}

/* ---- V1.72.0: Réglages › Émulateurs (include/games.h) ---- */
static const char *const source_text[XO_PADKEY_SOURCES] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "BACK", "START",
                                                        "STICK GAUCHE", "STICK DROIT"};
static const char *const source_label[XO_PADKEY_SOURCES] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Back", "Start",
                                                         "Stick gauche (clic)", "Stick droit (clic)"};
static const unsigned short source_bit[XO_PADKEY_SOURCES] = {XO_PAD_A, XO_PAD_B, XO_PAD_X, XO_PAD_Y, XO_PAD_LB, XO_PAD_RB, 0, 0,
                                               XO_PAD_BACK, XO_PAD_START, XO_PAD_LS, XO_PAD_RS};

/* Each emulator's own way, read in its sources (XNES 1.3 and XSNES 0.10's main.c `buttons`; N64.XOA's plugins.c
 * `getKeys`; GB.XOA, SMS.XOA and MD.XOA's main.c). An emulator that changes its way changes its lines here. The
 * order of the consoles is REGLAGES.SAV's: a new console at the end. */
static const struct xo_emu_console emus[] = {
    {"NES", 4, {{"A", "A", XO_PADKEY_A, XO_PADKEY_A, 0}, {"B", "B", XO_PADKEY_B, XO_PADKEY_B, XO_PAD_X},
                {"SELECT", "Select", XO_PADKEY_BACK, XO_PADKEY_BACK, 0}, {"START", "Start", XO_PADKEY_START, XO_PADKEY_START, 0}}},
    /* XSNES reads X for B, A for A, Y for Y and B for X; asked for at first: as the console's own pad is laid. */
    {"SNES", 8, {{"B", "B", XO_PADKEY_X, XO_PADKEY_A, 0}, {"A", "A", XO_PADKEY_A, XO_PADKEY_B, 0}, {"Y", "Y", XO_PADKEY_Y, XO_PADKEY_X, 0},
                 {"X", "X", XO_PADKEY_B, XO_PADKEY_Y, 0}, {"L", "L", XO_PADKEY_LB, XO_PADKEY_LB, 0}, {"R", "R", XO_PADKEY_RB, XO_PADKEY_RB, 0},
                 {"SELECT", "Select", XO_PADKEY_BACK, XO_PADKEY_BACK, 0}, {"START", "Start", XO_PADKEY_START, XO_PADKEY_START, 0}}},
    {"N64", 7, {{"A", "A", XO_PADKEY_A, XO_PADKEY_A, 0}, {"B", "B", XO_PADKEY_B, XO_PADKEY_B, XO_PAD_X}, {"Z", "Z", XO_PADKEY_LT, XO_PADKEY_LT, 0},
                {"L", "L", XO_PADKEY_LB, XO_PADKEY_LB, 0}, {"R", "R", XO_PADKEY_RB, XO_PADKEY_RB, XO_EMU_ALSO_RT},
                {"START", "Start", XO_PADKEY_START, XO_PADKEY_START, 0}, {"C HAUT", "C haut", XO_PADKEY_Y, XO_PADKEY_Y, 0}}},
    {"GB", 4, {{"A", "A", XO_PADKEY_B, XO_PADKEY_B, XO_PAD_Y}, {"B", "B", XO_PADKEY_A, XO_PADKEY_A, XO_PAD_X},
               {"SELECT", "Select", XO_PADKEY_BACK, XO_PADKEY_BACK, 0}, {"START", "Start", XO_PADKEY_START, XO_PADKEY_START, 0}}},
    {"GBC", 4, {{"A", "A", XO_PADKEY_B, XO_PADKEY_B, XO_PAD_Y}, {"B", "B", XO_PADKEY_A, XO_PADKEY_A, XO_PAD_X},
                {"SELECT", "Select", XO_PADKEY_BACK, XO_PADKEY_BACK, 0}, {"START", "Start", XO_PADKEY_START, XO_PADKEY_START, 0}}},
    {"MASTERSYSTEM", 3, {{"BOUTON 1", "Bouton 1", XO_PADKEY_A, XO_PADKEY_A, XO_PAD_X}, {"BOUTON 2", "Bouton 2", XO_PADKEY_B, XO_PADKEY_B, XO_PAD_Y},
                         {"PAUSE", "Pause", XO_PADKEY_START, XO_PADKEY_START, 0}}},
    {"MEGADRIVE", 8, {{"A", "A", XO_PADKEY_X, XO_PADKEY_X, 0}, {"B", "B", XO_PADKEY_A, XO_PADKEY_A, 0}, {"C", "C", XO_PADKEY_B, XO_PADKEY_B, 0},
                      {"X", "X", XO_PADKEY_LB, XO_PADKEY_LB, XO_EMU_ALSO_LT}, {"Y", "Y", XO_PADKEY_Y, XO_PADKEY_Y, 0},
                      {"Z", "Z", XO_PADKEY_RB, XO_PADKEY_RB, XO_EMU_ALSO_RT}, {"START", "Start", XO_PADKEY_START, XO_PADKEY_START, 0},
                      {"MODE", "Mode", XO_PADKEY_BACK, XO_PADKEY_BACK, 0}}},
};
#define EMUS (sizeof(emus) / sizeof(emus[0]))

u32 xo_emu_count(void) { return EMUS; }
const struct xo_emu_console *xo_emu_console(u32 index) { return index < EMUS ? &emus[index] : 0; }
const struct xo_console_kind *xo_emu_kind(u32 index) { return index < EMUS ? xo_games_kind(emus[index].folder) : 0; }

u32 xo_emu_of(const struct xo_console_kind *kind) {
    for (u32 i = 0; kind && i < EMUS; ++i)
        if (same_any_case(kind->folder, emus[i].folder)) return i + 1u;
    return 0;
}

const char *xo_emu_source_text(u32 source) { return source < XO_PADKEY_SOURCES ? source_text[source] : "?"; }
const char *xo_emu_source_label(u32 source) { return source < XO_PADKEY_SOURCES ? source_label[source] : "?"; }

void xo_emu_usual(u32 index, struct xo_emu_settings *s) {
    s->image = XO_EMU_IMAGE_OWN;
    s->smooth = XO_EMU_SMOOTH_OWN;
    for (u32 i = 0; i < XO_EMU_KEYS; ++i) s->key[i] = index < EMUS && i < emus[index].keys ? emus[index].key[i].usual : 0u;
}

u32 xo_emu_plain(u32 index, const struct xo_emu_settings *s) {
    for (u32 i = 0; index < EMUS && i < emus[index].keys; ++i)
        if (s->key[i] != emus[index].key[i].native) return 0;
    return 1;
}

u32 xo_emu_changed(u32 index, const struct xo_emu_settings *s) {
    if (s->image != XO_EMU_IMAGE_OWN || s->smooth != XO_EMU_SMOOTH_OWN) return 1;
    for (u32 i = 0; index < EMUS && i < emus[index].keys; ++i)
        if (s->key[i] != emus[index].key[i].usual) return 1;
    return 0;
}

static u32 held(const struct xo_pad_state *pad, u32 source) {
    if (source == XO_PADKEY_LT) return pad->lt > XO_EMU_TRIGGER;
    if (source == XO_PADKEY_RT) return pad->rt > XO_EMU_TRIGGER;
    return source < XO_PADKEY_SOURCES && (pad->buttons & source_bit[source]) != 0u;
}

void xo_emu_pad(u32 index, const struct xo_emu_settings *s, struct xo_pad_state *pad) {
    if (index >= EMUS || !s || !pad || xo_emu_plain(index, s)) return;
    const struct xo_emu_console *c = &emus[index];
    u32 taken = 0, left = 0, right = 0, buttons = 0, lt = 0, rt = 0;
    for (u32 i = 0; i < c->keys; ++i) {                 /* Every key a button reads or was given: no longer its own. */
        u32 native = c->key[i].native, chosen = s->key[i] < XO_PADKEY_SOURCES ? s->key[i] : native;
        taken |= source_bit[native] | (c->key[i].also & 0xffffu) | source_bit[chosen];
        left |= native == XO_PADKEY_LT || chosen == XO_PADKEY_LT || (c->key[i].also & XO_EMU_ALSO_LT);
        right |= native == XO_PADKEY_RT || chosen == XO_PADKEY_RT || (c->key[i].also & XO_EMU_ALSO_RT);
        if (!held(pad, chosen)) continue;
        if (native == XO_PADKEY_LT) lt = 255u;
        else if (native == XO_PADKEY_RT) rt = 255u;
        else buttons |= source_bit[native];
    }
    pad->buttons = (pad->buttons & ~taken) | buttons;
    if (left) pad->lt = lt;
    if (right) pad->rt = rt;
}

void xo_emu_picture(const struct xo_emu_settings *s, u32 width, u32 height, u32 screen_width, u32 screen_height,
                    u32 *shown_width, u32 *shown_height, u32 *sharp) {
    if (!s || !width || !height || !screen_width || !screen_height) return;
    if (s->image == XO_EMU_IMAGE_WHOLE) {
        u32 across = screen_width / width, down = screen_height / height, times = across < down ? across : down;
        if (!times) times = 1;
        *shown_width = width * times;
        *shown_height = height * times;
        if (s->smooth == XO_EMU_SMOOTH_OWN) *sharp = 1;             /* Whole points are shown as they are. */
    } else if (s->image == XO_EMU_IMAGE_4_3) {
        *shown_height = screen_height;
        *shown_width = screen_height * 4u / 3u;
    } else if (s->image == XO_EMU_IMAGE_FULL) {
        *shown_width = screen_width;
        *shown_height = screen_height;
    }
    if (*shown_width > screen_width) *shown_width = screen_width;
    if (*shown_height > screen_height) *shown_height = screen_height;
    if (s->smooth == XO_EMU_SMOOTH_NO) *sharp = 1;
    if (s->smooth == XO_EMU_SMOOTH_YES) *sharp = 0;
}

void xo_emu_pack(const struct xo_emu_settings *s, u8 *out) {
    out[0] = (u8)(0x80u | (s->image & 3u) | ((s->smooth & 3u) << 2));      /* 0x80: these bytes were written. */
    for (u32 i = 0; i < 4u; ++i) out[1u + i] = (u8)((s->key[2u * i] & 15u) | ((s->key[2u * i + 1u] & 15u) << 4));
}

void xo_emu_unpack(u32 index, const u8 *in, struct xo_emu_settings *s) {
    xo_emu_usual(index, s);
    if (index >= EMUS || !(in[0] & 0x80u)) return;
    if ((in[0] & 3u) < XO_EMU_IMAGES) s->image = in[0] & 3u;
    if (((in[0] >> 2) & 3u) < XO_EMU_SMOOTHS) s->smooth = (in[0] >> 2) & 3u;
    for (u32 i = 0; i < emus[index].keys; ++i) {
        u32 key = (in[1u + i / 2u] >> (4u * (i & 1u))) & 15u;
        if (key < XO_PADKEY_SOURCES) s->key[i] = (u8)key;
    }
}
