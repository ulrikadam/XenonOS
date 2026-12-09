/* NAVIGUE.XOA's addresses (RFC 3986, kept small): http and https only, a
 * name or a dotted address, a port, a path with its query; a link read
 * against the page it is on; what the user typed made an address, or a
 * search. */
#include "navigue.h"
#include <string.h>

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int starts(const char *t, const char *with) {
    for (; *with; ++t, ++with)
        if (lower((u8)*t) != *with) return 0;
    return 1;
}

/* The path with its "." and ".." taken out (RFC 3986, 5.2.4), into out (URL_CHEMIN bytes). */
static void tidy(const char *path, char *out) {
    char work[URL_CHEMIN];
    size_t n = 0, w = 0;
    const char *query = strchr(path, '?');
    size_t path_bytes = query ? (size_t)(query - path) : strlen(path);
    while (n < path_bytes && w + 1 < sizeof(work)) {
        const char *at = path + n;
        size_t left = path_bytes - n;
        if (left >= 3 && !memcmp(at, "/./", 3)) { n += 2; continue; }
        if (left == 2 && !memcmp(at, "/.", 2)) { work[w++] = '/'; n += 2; continue; }
        if ((left >= 4 && !memcmp(at, "/../", 4)) || (left == 3 && !memcmp(at, "/..", 3))) {
            while (w && work[w - 1] != '/') --w;        /* The last segment written, */
            if (w) --w;                                 /* and its slash. */
            if (left == 3) work[w++] = '/';
            n += 3;
            continue;
        }
        work[w++] = path[n++];
    }
    if (!w) work[w++] = '/';
    work[w] = 0;
    size_t q = query ? strlen(query) : 0;
    if (w + q >= URL_CHEMIN) q = URL_CHEMIN - 1 - w;
    memcpy(out, work, w);
    if (q) memcpy(out + w, query, q);
    out[w + q] = 0;
}

static int read_absolute(const char *t, struct url *out) {
    if (starts(t, "https://")) { out->https = 1; t += 8; }
    else if (starts(t, "http://")) { out->https = 0; t += 7; }
    else return 0;
    size_t h = 0;
    while (*t && *t != '/' && *t != '?' && *t != '#' && *t != ':') {
        if (h + 1 >= URL_HOTE) return 0;
        if (*t == '@') return 0;                 /* No user names in addresses. */
        out->hote[h++] = (char)lower((u8)*t++);
    }
    out->hote[h] = 0;
    if (!h) return 0;
    out->port = out->https ? 443u : 80u;
    if (*t == ':') {
        uint32_t p = 0;
        ++t;
        if (*t < '0' || *t > '9') return 0;
        while (*t >= '0' && *t <= '9') {
            p = p * 10u + (uint32_t)(*t++ - '0');
            if (p > 65535u) return 0;
        }
        if (!p) return 0;
        out->port = p;
    }
    char path[URL_CHEMIN];
    size_t n = 0;
    if (*t != '/') path[n++] = '/';
    while (*t && *t != '#' && n + 1 < sizeof(path)) path[n++] = *t++;
    path[n] = 0;
    tidy(path, out->chemin);
    return 1;
}

int url_lit(const char *texte, const struct url *base, struct url *out) {
    if (!texte || !out) return 0;
    while (*texte == ' ' || *texte == '\t' || *texte == '\n' || *texte == '\r') ++texte;
    char clean[URL_CHEMIN + URL_HOTE];
    size_t n = 0;
    for (const char *t = texte; *t && n + 1 < sizeof(clean); ++t)
        if (*t != '\n' && *t != '\r' && *t != '\t') clean[n++] = *t;
    while (n && clean[n - 1] == ' ') --n;
    clean[n] = 0;
    struct url u;
    memset(&u, 0, sizeof(u));
    if (read_absolute(clean, &u)) { *out = u; return 1; }
    if (!base || !base->hote[0]) return 0;
    /* Another scheme (mailto:, javascript:, ftp:...): not ours. */
    for (size_t i = 0; clean[i] && clean[i] != '/' && clean[i] != '?' && clean[i] != '#'; ++i)
        if (clean[i] == ':') return 0;
    u = *base;
    if (clean[0] == '/' && clean[1] == '/') {
        char whole[URL_CHEMIN + URL_HOTE + 8];
        strcpy(whole, base->https ? "https:" : "http:");
        strncat(whole, clean, sizeof(whole) - strlen(whole) - 1);
        if (!read_absolute(whole, &u)) return 0;
        *out = u;
        return 1;
    }
    if (!clean[0] || clean[0] == '#') { *out = u; return 1; }
    char path[URL_CHEMIN];
    if (clean[0] == '/') {
        strncpy(path, clean, sizeof(path) - 1);
        path[sizeof(path) - 1] = 0;
    } else if (clean[0] == '?') {
        size_t keep = strcspn(base->chemin, "?");
        if (keep >= sizeof(path)) keep = sizeof(path) - 1;
        memcpy(path, base->chemin, keep);
        path[keep] = 0;
        strncat(path, clean, sizeof(path) - strlen(path) - 1);
    } else {
        size_t keep = strcspn(base->chemin, "?");
        while (keep && base->chemin[keep - 1] != '/') --keep;
        if (keep >= sizeof(path)) keep = sizeof(path) - 1;
        memcpy(path, base->chemin, keep);
        path[keep] = 0;
        strncat(path, clean, sizeof(path) - strlen(path) - 1);
    }
    char *hash = strchr(path, '#');
    if (hash) *hash = 0;
    tidy(path, u.chemin);
    *out = u;
    return 1;
}

void url_texte(const struct url *u, char *out, size_t place) {
    if (!place) return;
    char port[12] = "";
    if (u->port != (u->https ? 443u : 80u)) {
        uint32_t p = u->port;
        char digits[8];
        int n = 0;
        do { digits[n++] = (char)('0' + p % 10u); p /= 10u; } while (p && n < 7);
        port[0] = ':';
        for (int i = 0; i < n; ++i) port[1 + i] = digits[n - 1 - i];
        port[1 + n] = 0;
    }
    size_t at = 0;
    const char *parts[] = {u->https ? "https://" : "http://", u->hote, port, u->chemin};
    for (size_t k = 0; k < 4; ++k)
        for (const char *t = parts[k]; *t && at + 1 < place; ++t) out[at++] = *t;
    out[at] = 0;
}

void url_tapee(const char *tape, char *out, size_t place) {
    static const char hex[] = "0123456789ABCDEF";
    while (*tape == ' ') ++tape;
    int has_space = strchr(tape, ' ') != 0, has_dot = strchr(tape, '.') != 0;
    if (starts(tape, "http://") || starts(tape, "https://")) {
        strncpy(out, tape, place - 1);
        out[place - 1] = 0;
        return;
    }
    if (!has_space && has_dot) {                 /* "example.com/page": https by default. */
        size_t n = 0;
        const char *scheme = "https://";
        for (; *scheme && n + 1 < place; ++scheme) out[n++] = *scheme;
        for (; *tape && n + 1 < place; ++tape) out[n++] = *tape;
        out[n] = 0;
        return;
    }
    /* Words: looked for with DuckDuckGo's light page. */
    const char *search = "https://lite.duckduckgo.com/lite/?q=";
    size_t n = 0;
    for (; *search && n + 1 < place; ++search) out[n++] = *search;
    for (; *tape && n + 4 < place; ++tape) {
        u8 c = (u8)*tape;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.')
            out[n++] = (char)c;
        else if (c == ' ')
            out[n++] = '+';
        else if (c < 0x80u) {
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 15u];
        } else if (n + 7 < place) {              /* Latin-1 typed, sent as UTF-8. */
            u8 a = (u8)(0xc0u | (c >> 6)), b = (u8)(0x80u | (c & 0x3fu));
            out[n++] = '%'; out[n++] = hex[a >> 4]; out[n++] = hex[a & 15u];
            out[n++] = '%'; out[n++] = hex[b >> 4]; out[n++] = hex[b & 15u];
        }
    }
    out[n] = 0;
}
