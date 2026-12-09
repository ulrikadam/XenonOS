/* NAVIGUE.XOA's pages laid out (V1.21.0): HTML read the forgiving way
 * (tags, attributes, entities, UTF-8 or Latin-1/Windows-1252), without
 * scripts or styles; its text set in lines of the screen's letters
 * (Latin-1: other characters are given their nearest, or '?'), headings
 * larger, links numbered. Every byte comes from the Internet: every length
 * is bounded.
 *
 * V1.22.0 (the user's "j'arrive bien sur google mais pas de mise en page",
 * then "oui avec les images"): what the page centres or puts on the right
 * (<center>, align, text-align written in the tag) is, line by line; what
 * it hides (hidden, display:none) is not shown; two links side by side get
 * a space; a line of nothing is not repeated; the attributes' text is read
 * as the page's text is; a form's fields, buttons and boxes can be chosen
 * and its hidden fields are kept, to be sent (main.c); the places of the
 * page (id, <a name>) are kept for its links "#..."; the pictures take
 * their place once their size is known (main.c reads them, images.c). */
#include "navigue.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define ARENA 65536u
#define MOT_MOST 400u
#define PROFONDEUR 8
#define PILE 96
#define PILE_CHERCHE 24                         /* How far down a closing tag looks for its opening. */
#define CIBLES_MOST 30000u                      /* A morceau's `lien` is a short. */
#define ANCRES_MOST 8192u
#define IMAGES_MOST 40u                         /* Pictures of a page that are fetched; others keep their text. */
#define TAG_MOST 8192u

enum { ALIGNE_GAUCHE, ALIGNE_CENTRE, ALIGNE_DROITE };
enum { MODE_LIEN, MODE_MONTRE };                /* An attribute: bytes to send, or text to show. */

struct bloc { struct bloc *suivant; size_t pris; char octets[ARENA]; };
/* An element opened and not closed yet: its name, how its text is aligned, whether it hides. */
struct ouvert { char nom[12]; u8 aligne, cache, bouton; };

static struct {
    struct document *d;
    struct bloc *blocs;
    int largeur, echelle;
    /* The line being made. */
    int x, ligne, ligne_vide, retrait, ligne_aligne;
    int espace;                                 /* A space is owed before the next word. */
    int saut;                                   /* Vertical room owed: 0 none, 1 a line, 2 a paragraph. */
    /* The style. */
    int titre, gras, gris, petit, pre, lien, cache, genre, aligne;
    int listes, numeros[PROFONDEUR], ordonnee[PROFONDEUR];
    /* What is open. */
    struct ouvert pile[PILE];
    int pile_n, formulaire;
    /* The pictures' sizes already known (main.c). */
    const struct taille_image *tailles;
    size_t tailles_n;
    /* The word being read. */
    char mot[MOT_MOST];
    size_t mot_n;
    int cp1252;
} L;

static const struct police *police_de(int style) {
    return &polices[style == STYLE_TITRE ? POLICE_TITRE : style == STYLE_PETIT ? POLICE_PETIT : POLICE_TEXTE];
}

static int avance(const struct police *p, u8 c) {
    u32 g = c >= 32u && c <= 126u ? c - 32u : c >= 160u ? c - 160u + 95u : '?' - 32u;
    return p->avance[g];
}

static int largeur_texte(const struct police *p, const char *t) {
    int w = 0;
    for (; *t; ++t) w += avance(p, (u8)*t);
    return w;
}

static int style_courant(void) { return L.titre ? STYLE_TITRE : L.petit ? STYLE_PETIT : STYLE_TEXTE; }

static char *garde_texte(const char *t, size_t n) {
    struct bloc *b = L.blocs;
    if (n + 1 > ARENA) n = ARENA - 1;
    if (!b || b->pris + n + 1 > ARENA) {
        b = (struct bloc *)malloc(sizeof(struct bloc));
        if (!b) return 0;
        b->suivant = L.blocs;
        b->pris = 0;
        L.blocs = b;
    }
    char *p = b->octets + b->pris;
    memcpy(p, t, n);
    p[n] = 0;
    b->pris += n + 1;
    return p;
}

static int grandit(void **tableau, size_t *place, size_t nombre, size_t taille) {
    if (nombre < *place) return 1;
    size_t plus = *place ? *place * 2 : 256;
    void *p = realloc(*tableau, plus * taille);
    if (!p) return 0;
    *tableau = p;
    *place = plus;
    return 1;
}

/* V1.22.0: the line ended, set where the page wants it: in the middle, or on the right. */
static void ferme_ligne(void) {
    struct document *d = L.d;
    if (!d->lignes_nombre || L.ligne_aligne == ALIGNE_GAUCHE) return;
    size_t i = d->nombre;
    int droite = 0;
    while (i && d->morceaux[i - 1].ligne == L.ligne) {
        --i;
        int r = d->morceaux[i].x + d->morceaux[i].largeur;
        if (r > droite) droite = r;
    }
    if (i == d->nombre || droite >= L.largeur) return;
    int decale = L.ligne_aligne == ALIGNE_CENTRE ? (L.largeur - droite) / 2 : L.largeur - droite;
    for (size_t j = i; j < d->nombre; ++j) d->morceaux[j].x += decale;
}

static void nouvelle_ligne(void) {
    struct document *d = L.d;
    ferme_ligne();
    if (!grandit((void **)&d->lignes, &d->lignes_place, d->lignes_nombre, sizeof(struct ligne_page))) return;
    int y = 0;
    if (d->lignes_nombre) y = d->lignes[d->lignes_nombre - 1].y + d->lignes[d->lignes_nombre - 1].hauteur;
    d->lignes[d->lignes_nombre].y = y;
    d->lignes[d->lignes_nombre].hauteur = (int)polices[POLICE_PETIT].height;
    L.ligne = (int)d->lignes_nombre++;
    L.x = L.retrait;
    L.ligne_vide = 1;
    L.ligne_aligne = L.aligne;
    L.espace = 0;
}

/* Owed room: lines ended, empty ones only as space between paragraphs. */
static void rattrape(void) {
    if (!L.saut) return;
    struct document *d = L.d;
    if (!L.ligne_vide) nouvelle_ligne();
    if (L.saut >= 2 && d->lignes_nombre >= 2) d->lignes[L.ligne].hauteur = (int)polices[POLICE_PETIT].height / 2 + 4;
    if (L.saut >= 2) nouvelle_ligne();
    L.saut = 0;
    L.x = L.retrait;
}

static void pause(int combien) {
    if (L.saut < combien) L.saut = combien;
    L.espace = 0;
}

/* Something is set on the line: the line takes the alignment of its first thing. */
static void premier_sur_la_ligne(void) {
    if (L.ligne_vide) L.ligne_aligne = L.aligne;
}

/* A run of text on the current line, joined to the last one when it has the same style. */
static void pose(const char *t, size_t n, int largeur) {
    struct document *d = L.d;
    int style = style_courant();
    const struct police *p = police_de(style);
    int haut = (int)p->height + (int)p->height / 4;
    if (L.genre == GENRE_BOUTON) haut += 8 * L.echelle / 2;
    premier_sur_la_ligne();
    if (d->lignes[L.ligne].hauteur < haut) d->lignes[L.ligne].hauteur = haut;
    if (d->nombre) {
        struct morceau *m = &d->morceaux[d->nombre - 1];
        if (m->ligne == L.ligne && m->genre == L.genre && m->style == style && m->gras == L.gras && m->gris == L.gris
            && m->lien == L.lien && m->x + m->largeur == L.x && strlen(m->texte) + n < 512) {
            size_t old = strlen(m->texte);
            char joint[1024];
            memcpy(joint, m->texte, old);
            memcpy(joint + old, t, n);
            char *k = garde_texte(joint, old + n);
            if (k) {
                m->texte = k;
                m->largeur += largeur;
                L.x += largeur;
                return;
            }
        }
    }
    if (!grandit((void **)&d->morceaux, &d->place, d->nombre, sizeof(struct morceau))) return;
    char *k = garde_texte(t, n);
    if (!k) return;
    struct morceau *m = &d->morceaux[d->nombre++];
    m->texte = k;
    m->x = L.x;
    m->ligne = L.ligne;
    m->largeur = largeur;
    m->style = (u8)style;
    m->gras = (u8)L.gras;
    m->gris = (u8)L.gris;
    m->genre = (u8)L.genre;
    m->lien = (short)L.lien;
    m->image = -1;
    m->hauteur = 0;
    L.x += largeur;
}

/* The space owed before something `large` wide, or the next line when it does not fit. */
static void place_pour(int large, const struct police *p) {
    int blanc = L.espace && !L.ligne_vide ? avance(p, ' ') : 0;
    if (!L.ligne_vide && L.x + blanc + large > L.largeur) {
        nouvelle_ligne();
        blanc = 0;
    }
    if (blanc) {                                /* The space between: of the link only inside one. */
        int lien = L.lien, genre = L.genre;
        const struct morceau *avant = L.d->nombre ? &L.d->morceaux[L.d->nombre - 1] : 0;
        if (!avant || avant->ligne != L.ligne || avant->lien != lien) { L.lien = -1; L.genre = GENRE_TEXTE; }
        pose(" ", 1, blanc);
        L.lien = lien;
        L.genre = genre;
    }
}

/* The word read so far, set on the line (on the next one when it does not fit; cut when no line holds it). */
static void mot_fini(void) {
    if (!L.mot_n) return;
    rattrape();
    if (L.ligne_vide && !L.pre) {               /* V1.22.0: no line of non-breaking spaces alone. */
        size_t k = 0;
        while (k < L.mot_n && (u8)L.mot[k] == 0xa0u) ++k;
        if (k == L.mot_n) { L.mot_n = 0; L.espace = 0; return; }
    }
    const struct police *p = police_de(style_courant());
    int large = 0;
    for (size_t i = 0; i < L.mot_n; ++i) large += avance(p, (u8)L.mot[i]);
    place_pour(large, p);
    size_t debut = 0;
    while (debut < L.mot_n) {
        size_t n = 0;
        int w = 0;
        while (debut + n < L.mot_n) {
            int a = avance(p, (u8)L.mot[debut + n]);
            if (n && L.x + w + a > L.largeur) break;
            w += a;
            ++n;
        }
        pose(L.mot + debut, n, w);
        debut += n;
        L.ligne_vide = 0;
        if (debut < L.mot_n) nouvelle_ligne();
    }
    L.mot_n = 0;
    L.espace = 0;
}

static void lettre(u8 c) {
    if (L.cache) return;
    if (c == ' ' || c == '\n' || c == '\t' || c == '\r') {
        if (L.pre && c == '\n') {
            mot_fini();
            rattrape();
            nouvelle_ligne();
            return;
        }
        if (L.pre && c == ' ') {
            mot_fini();
            rattrape();
            const struct police *p = police_de(style_courant());
            pose(" ", 1, avance(p, ' '));
            L.ligne_vide = 0;
            return;
        }
        mot_fini();
        L.espace = 1;
        return;
    }
    if (L.mot_n + 1 >= MOT_MOST) mot_fini();
    L.mot[L.mot_n++] = (char)c;
}

static void lettres(const char *t) { for (; *t; ++t) lettre((u8)*t); }

/* A character's nearest in Latin-1, in o (0 to 3 letters). */
static int proche(uint32_t c, char *o) {
    if (c < 0x20u) { o[0] = c == '\n' || c == '\t' ? (char)c : ' '; return 1; }
    if (c < 0x7fu || (c >= 0xa0u && c <= 0xffu)) { o[0] = (char)c; return 1; }
    const char *t;
    switch (c) {
    case 0x2018: case 0x2019: case 0x201a: case 0x2032: case 0x02bc: t = "'"; break;
    case 0x201c: case 0x201d: case 0x201e: case 0x2033: t = "\""; break;
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: t = "-"; break;
    case 0x2026: t = "..."; break;
    case 0x2022: case 0x25cf: case 0x2023: case 0x2043: t = "\xb7"; break;
    case 0x20ac: t = "EUR"; break;
    case 0x2122: t = "TM"; break;
    case 0x0152: t = "OE"; break;
    case 0x0153: t = "oe"; break;
    case 0x2190: t = "<-"; break;
    case 0x2192: t = "->"; break;
    case 0x2009: case 0x200a: case 0x2002: case 0x2003: case 0x2004: case 0x2005: case 0x2006: case 0x2007:
    case 0x2008: case 0x202f: case 0x205f: t = " "; break;
    case 0x200b: case 0x200c: case 0x200d: case 0xfeff: case 0x00ad: case 0x200e: case 0x200f: return 0;
    default: t = "?"; break;
    }
    int n = 0;
    for (; *t; ++t) o[n++] = *t;
    return n;
}

/* A character of the page: Latin-1 as it is, others their nearest. */
static void caractere(uint32_t c) {
    char t[4];
    int n = proche(c, t);
    for (int i = 0; i < n; ++i) lettre((u8)t[i]);
}

static const uint16_t windows_1252[32] = {
    0x20ac, 0x3f, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x3f, 0x17d, 0x3f,
    0x3f, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x3f, 0x17e, 0x178};

/* The next character at *i: UTF-8 when it is well formed, else a byte of Windows-1252. */
static uint32_t lis_caractere(const u8 *o, size_t n, size_t *i) {
    u8 c = o[*i];
    if (c < 0x80u) { ++*i; return c; }
    if (!L.cp1252) {
        int suite = c >= 0xf0u && c < 0xf5u ? 3 : c >= 0xe0u ? 2 : c >= 0xc2u && c < 0xe0u ? 1 : 0;
        if (suite && *i + (size_t)suite < n) {
            uint32_t v = c & (suite == 1 ? 0x1fu : suite == 2 ? 0x0fu : 0x07u);
            int bon = 1;
            for (int k = 1; k <= suite; ++k) {
                u8 b = o[*i + (size_t)k];
                if ((b & 0xc0u) != 0x80u) { bon = 0; break; }
                v = (v << 6) | (b & 0x3fu);
            }
            if (bon) { *i += (size_t)suite + 1; return v; }
        }
    }
    ++*i;
    return c >= 0x80u && c < 0xa0u ? windows_1252[c - 0x80u] : c;
}

static const struct { const char *nom; uint16_t code; } entites[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xa0}, {"copy", 0xa9},
    {"reg", 0xae}, {"deg", 0xb0}, {"laquo", 0xab}, {"raquo", 0xbb}, {"middot", 0xb7}, {"para", 0xb6}, {"sect", 0xa7},
    {"eacute", 0xe9}, {"egrave", 0xe8}, {"ecirc", 0xea}, {"euml", 0xeb}, {"agrave", 0xe0}, {"acirc", 0xe2},
    {"auml", 0xe4}, {"aacute", 0xe1}, {"ccedil", 0xe7}, {"icirc", 0xee}, {"iuml", 0xef}, {"iacute", 0xed},
    {"ocirc", 0xf4}, {"ouml", 0xf6}, {"oacute", 0xf3}, {"ugrave", 0xf9}, {"ucirc", 0xfb}, {"uuml", 0xfc},
    {"uacute", 0xfa}, {"ntilde", 0xf1}, {"szlig", 0xdf}, {"Eacute", 0xc9}, {"Egrave", 0xc8}, {"Ecirc", 0xca},
    {"Agrave", 0xc0}, {"Acirc", 0xc2}, {"Ccedil", 0xc7}, {"Ocirc", 0xd4}, {"Uuml", 0xdc}, {"Ouml", 0xd6},
    {"Auml", 0xc4}, {"times", 0xd7}, {"divide", 0xf7}, {"plusmn", 0xb1}, {"frac12", 0xbd}, {"pound", 0xa3},
    {"yen", 0xa5}, {"cent", 0xa2}, {"euro", 0x20ac}, {"hellip", 0x2026}, {"mdash", 0x2014}, {"ndash", 0x2013},
    {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201c}, {"rdquo", 0x201d}, {"bull", 0x2022},
    {"trade", 0x2122}, {"larr", 0x2190}, {"rarr", 0x2192}, {"shy", 0xad}, {"iexcl", 0xa1}, {"iquest", 0xbf},
    {"oelig", 0x153}, {"OElig", 0x152}, {"thinsp", 0x2009}, {"ensp", 0x2002}, {"emsp", 0x2003}, {"zwj", 0x200d},
    {"zwnj", 0x200c}, {"micro", 0xb5}, {"sup2", 0xb2}, {"sup3", 0xb3}, {"aring", 0xe5}, {"oslash", 0xf8},
    {"aelig", 0xe6}, {"yuml", 0xff}};

/* "&...;" at o[*i]: its character, or 0 when it is not one (the '&' is then a letter). */
static uint32_t entite(const u8 *o, size_t n, size_t *i) {
    size_t j = *i + 1;
    if (j < n && o[j] == '#') {
        uint32_t v = 0;
        int hexa = j + 1 < n && (o[j + 1] == 'x' || o[j + 1] == 'X'), chiffres = 0;
        j += hexa ? 2 : 1;
        for (; j < n && chiffres < 8; ++j, ++chiffres) {
            u8 c = o[j];
            if (c >= '0' && c <= '9') v = v * (hexa ? 16u : 10u) + (c - '0');
            else if (hexa && c >= 'a' && c <= 'f') v = v * 16u + (c - 'a' + 10u);
            else if (hexa && c >= 'A' && c <= 'F') v = v * 16u + (c - 'A' + 10u);
            else break;
        }
        if (!chiffres) return 0;
        if (j < n && o[j] == ';') ++j;
        *i = j;
        if (v >= 0x80u && v < 0xa0u) return windows_1252[v - 0x80u];
        return v && v < 0x110000u ? v : '?';
    }
    char nom[12];
    size_t k = 0;
    while (j < n && k + 1 < sizeof(nom) && ((o[j] >= 'a' && o[j] <= 'z') || (o[j] >= 'A' && o[j] <= 'Z') ||
                                           (o[j] >= '0' && o[j] <= '9')))
        nom[k++] = (char)o[j++];
    nom[k] = 0;
    for (size_t e = 0; k && e < sizeof(entites) / sizeof(entites[0]); ++e)
        if (!strcmp(nom, entites[e].nom)) {
            if (j < n && o[j] == ';') ++j;
            *i = j;
            return entites[e].code;
        }
    return 0;
}

/* ---- tags ---- */

static int est(const char *nom, const char *liste) {
    size_t n = strlen(nom);
    for (const char *p = liste; *p;) {
        const char *fin_ = strchr(p, ' ');
        size_t k = fin_ ? (size_t)(fin_ - p) : strlen(p);
        if (k == n && !memcmp(p, nom, n)) return 1;
        p += k;
        if (*p) ++p;
    }
    return 0;
}

#define CACHES "script style template svg select iframe object canvas math textarea"
#define BLOCS "p div section article header footer nav main aside form table ul ol dl dt dd blockquote figure " \
              "figcaption address center details summary fieldset legend menu h1 h2 h3 h4 h5 h6 pre hr"
/* Elements that never hold anything: never on the pile. */
#define VIDES "area base br col embed hr img input link meta param source track wbr"
/* Where the page's alignment is read (align, text-align). */
#define ALIGNABLES "p div section article header footer main aside center td th tr h1 h2 h3 h4 h5 h6 li dd " \
                   "blockquote figure figcaption caption address summary legend"

static int blanc(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

/* The tag's attributes, one at a time from *at: the name in lower case, the value as written (its quotes
 * off). 0 at the end. */
static int attribut_suivant(const char *tag, size_t n, size_t *at, char *nom, size_t nom_place,
                            const char **valeur, size_t *valeur_n) {
    size_t i = *at;
    for (;;) {
        while (i < n && (blanc(tag[i]) || tag[i] == '/')) ++i;
        if (i >= n) { *at = n; return 0; }
        size_t k = 0;
        while (i < n && !blanc(tag[i]) && tag[i] != '=' && tag[i] != '/') {
            if (k + 1 < nom_place) nom[k++] = (char)(tag[i] >= 'A' && tag[i] <= 'Z' ? tag[i] + 32 : tag[i]);
            ++i;
        }
        nom[k] = 0;
        size_t j = i;
        while (j < n && blanc(tag[j])) ++j;
        *valeur = tag + i;
        *valeur_n = 0;
        if (j < n && tag[j] == '=') {
            i = j + 1;
            while (i < n && blanc(tag[i])) ++i;
            if (i < n && (tag[i] == '"' || tag[i] == '\'')) {
                char q = tag[i++];
                size_t d = i;
                while (i < n && tag[i] != q) ++i;
                *valeur = tag + d;
                *valeur_n = i - d;
                if (i < n) ++i;
            } else {
                size_t d = i;
                while (i < n && !blanc(tag[i])) ++i;
                *valeur = tag + d;
                *valeur_n = i - d;
            }
        }
        *at = i;
        if (k) return 1;
    }
}

/* Where the attributes start: after the tag's name. */
static size_t apres_nom(const char *tag, size_t n) {
    size_t i = n && tag[0] == '/' ? 1u : 0u;
    while (i < n && !blanc(tag[i]) && tag[i] != '/') ++i;
    return i;
}

/* A character written in a value to send: the page's own way (UTF-8, else Latin-1). */
static size_t ecris_code(uint32_t c, char *out, size_t o, size_t place) {
    if (c < 0x80u || (!L.d->utf8 && c <= 0xffu)) {
        if (o + 1 < place) out[o++] = (char)c;
        return o;
    }
    if (!L.d->utf8) { if (o + 1 < place) out[o++] = '?'; return o; }
    u8 b[4];
    size_t k = c < 0x800u ? 2 : c < 0x10000u ? 3 : 4;
    if (k == 2) { b[0] = (u8)(0xc0u | c >> 6); b[1] = (u8)(0x80u | (c & 0x3fu)); }
    else if (k == 3) { b[0] = (u8)(0xe0u | c >> 12); b[1] = (u8)(0x80u | (c >> 6 & 0x3fu)); b[2] = (u8)(0x80u | (c & 0x3fu)); }
    else { b[0] = (u8)(0xf0u | c >> 18); b[1] = (u8)(0x80u | (c >> 12 & 0x3fu)); b[2] = (u8)(0x80u | (c >> 6 & 0x3fu));
           b[3] = (u8)(0x80u | (c & 0x3fu)); }
    if (o + k < place) { memcpy(out + o, b, k); o += k; }
    return o;
}

/* An attribute's value into out: MODE_LIEN its bytes with the entities read (to send, or an address),
 * MODE_MONTRE in Latin-1 for the screen. 1 when the tag has it (even without a value). */
static int attribut(const char *tag, size_t n, const char *nom, char *out, size_t place, int mode) {
    size_t at = apres_nom(tag, n), vn;
    char lu[24];
    const char *v;
    if (place) out[0] = 0;
    while (attribut_suivant(tag, n, &at, lu, sizeof(lu), &v, &vn)) {
        if (strcmp(lu, nom)) continue;
        size_t o = 0;
        for (size_t i = 0; i < vn;) {
            uint32_t c;
            if (v[i] == '&') {
                size_t j = i;
                c = entite((const u8 *)v, vn, &j);
                if (c) i = j;
                else { c = '&'; ++i; }
                if (mode == MODE_LIEN) { o = ecris_code(c, out, o, place); continue; }
            } else if (mode == MODE_LIEN) {
                if (o + 1 < place) out[o++] = v[i];
                ++i;
                continue;
            } else {
                c = lis_caractere((const u8 *)v, vn, &i);
            }
            char t[4];
            int k = proche(c == '\n' || c == '\t' || c == '\r' ? ' ' : c, t);
            for (int q = 0; q < k && o + 1 < place; ++q) out[o++] = t[q];
        }
        if (place) out[o < place ? o : place - 1] = 0;
        return 1;
    }
    return 0;
}

/* The tag's style attribute, in lower case and without spaces ("display:none;text-align:center"). */
static void style_de(const char *tag, size_t n, char *out, size_t place) {
    char brut[512];
    attribut(tag, n, "style", brut, sizeof(brut), MODE_LIEN);
    size_t o = 0;
    for (const char *s = brut; *s && o + 1 < place; ++s)
        if (!blanc(*s)) out[o++] = (char)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
    out[o] = 0;
}

/* A property of a style: its value's start, or 0 (not "max-width" for "width"). */
static const char *propriete(const char *style, const char *nom) {
    size_t k = strlen(nom);
    for (const char *s = style; (s = strstr(s, nom)) != 0; s += k)
        if ((s == style || s[-1] == ';' || s[-1] == '{') && s[k] == ':') return s + k + 1;
    return 0;
}

/* A size in CSS points: "272", "272px" (not "50%", not "10em"); 0 when not one. */
static int pixels(const char *v) {
    int n = 0, chiffres = 0;
    while (*v >= '0' && *v <= '9' && n < 100000) { n = n * 10 + (*v++ - '0'); ++chiffres; }
    if (!chiffres || *v == '%' || *v == '.' || (*v && *v != 'p' && *v != ';' && *v != '"' && *v != '\'')) return 0;
    return n;
}

static int cache_par(const char *tag, size_t n, const char *style) {
    char rien[4];
    if (attribut(tag, n, "hidden", rien, sizeof(rien), MODE_LIEN)) return 1;
    const char *d = propriete(style, "display"), *v = propriete(style, "visibility");
    return (d && !strncmp(d, "none", 4)) || (v && !strncmp(v, "hidden", 6));
}

static int aligne_de(const char *nom, const char *tag, size_t n, const char *style, int parent) {
    if (!strcmp(nom, "center")) return ALIGNE_CENTRE;
    if (!est(nom, ALIGNABLES)) return parent;
    char a[16];
    int dit = parent;
    if (attribut(tag, n, "align", a, sizeof(a), MODE_LIEN)) {
        if (!strcasecmp(a, "center") || !strcasecmp(a, "middle")) dit = ALIGNE_CENTRE;
        else if (!strcasecmp(a, "right")) dit = ALIGNE_DROITE;
        else if (!strcasecmp(a, "left") || !strcasecmp(a, "justify")) dit = ALIGNE_GAUCHE;
    }
    const char *t = propriete(style, "text-align");
    if (t) {
        if (!strncmp(t, "center", 6)) dit = ALIGNE_CENTRE;
        else if (!strncmp(t, "right", 5) || !strncmp(t, "end", 3)) dit = ALIGNE_DROITE;
        else if (!strncmp(t, "left", 4) || !strncmp(t, "start", 5) || !strncmp(t, "justify", 7)) dit = ALIGNE_GAUCHE;
    }
    return dit;
}

/* ---- what is open ---- */
static void empile(const char *nom, int aligne, int cache, int bouton) {
    if (L.pile_n >= PILE) return;
    struct ouvert *o = &L.pile[L.pile_n++];
    strncpy(o->nom, nom, sizeof(o->nom) - 1);
    o->nom[sizeof(o->nom) - 1] = 0;
    o->aligne = (u8)aligne;
    o->cache = (u8)cache;
    o->bouton = (u8)bouton;
    if (cache) ++L.cache;
    L.aligne = aligne;
}

/* Down to the element `nom` opened last, closed with everything opened since; 0 when it is not open. */
static int depile(const char *nom) {
    int i = L.pile_n - 1, fond = L.pile_n - PILE_CHERCHE;
    while (i >= 0 && i >= fond && strcmp(L.pile[i].nom, nom)) --i;
    if (i < 0 || i < fond) return 0;
    for (int j = L.pile_n - 1; j >= i; --j) {
        if (L.pile[j].bouton) {                 /* A button's text ends with it. */
            mot_fini();
            L.lien = -1;
            L.genre = GENRE_TEXTE;
        }
        if (L.pile[j].cache && L.cache) --L.cache;
    }
    L.pile_n = i;
    L.aligne = i ? L.pile[i - 1].aligne : ALIGNE_GAUCHE;
    return 1;
}

/* What an opening closes without saying so (a paragraph, an item, a cell). */
static void ferme_sans_le_dire(const char *nom) {
    if (!L.pile_n) return;
    const char *dessus = L.pile[L.pile_n - 1].nom;
    if ((est(nom, "p li dt dd option") && !strcmp(dessus, nom)) || (!strcmp(nom, "dt") && !strcmp(dessus, "dd"))
        || (!strcmp(nom, "dd") && !strcmp(dessus, "dt")))
        depile(dessus);
    else if (est(nom, "td th") && est(dessus, "td th"))
        depile(dessus);
    else if (!strcmp(nom, "tr"))
        for (int k = L.pile_n - 1; k >= 0 && k >= L.pile_n - 3; --k)
            if (!strcmp(L.pile[k].nom, "tr")) { depile("tr"); break; }
}

/* ---- what can be chosen ---- */
static int cible(int genre, const char *adresse, const char *nom, const char *valeur) {
    struct document *d = L.d;
    if (d->cibles_nombre >= CIBLES_MOST
        || !grandit((void **)&d->cibles, &d->cibles_place, d->cibles_nombre, sizeof(struct cible)))
        return -1;
    struct cible *c = &d->cibles[d->cibles_nombre];
    memset(c, 0, sizeof(*c));
    c->genre = (u8)genre;
    c->formulaire = (short)(genre == CIBLE_LIEN || genre == CIBLE_ANCRE ? -1 : L.formulaire);
    c->adresse = adresse ? garde_texte(adresse, strlen(adresse)) : 0;
    c->nom = nom ? garde_texte(nom, strlen(nom)) : 0;
    c->valeur = valeur ? garde_texte(valeur, strlen(valeur)) : 0;
    return (int)d->cibles_nombre++;
}

static void ancre(const char *nom) {
    struct document *d = L.d;
    if (!nom[0] || d->ancres_nombre >= ANCRES_MOST
        || !grandit((void **)&d->ancres, &d->ancres_place, d->ancres_nombre, sizeof(struct ancre)))
        return;
    d->ancres[d->ancres_nombre].nom = garde_texte(nom, strlen(nom));
    d->ancres[d->ancres_nombre].ligne = L.ligne;
    if (d->ancres[d->ancres_nombre].nom) ++d->ancres_nombre;
}

int document_ancre(const struct document *d, const char *nom) {
    for (size_t i = 0; d && nom && nom[0] && i < d->ancres_nombre; ++i)
        if (!strcmp(d->ancres[i].nom, nom)) return d->ancres[i].ligne;
    return -1;
}

/* A box on the line (a field, a button, a check box, a picture): `large` wide, `haut` high. */
static struct morceau *boite(int genre, int lien, const char *texte, int large, int haut, int gris) {
    mot_fini();
    rattrape();
    const struct police *p = police_de(style_courant());
    if (large > L.largeur - L.retrait) large = L.largeur - L.retrait;
    place_pour(large, p);
    struct document *d = L.d;
    if (!grandit((void **)&d->morceaux, &d->place, d->nombre, sizeof(struct morceau))) return 0;
    char *k = garde_texte(texte ? texte : "", texte ? strlen(texte) : 0);
    if (!k) return 0;
    premier_sur_la_ligne();
    struct morceau *m = &d->morceaux[d->nombre++];
    memset(m, 0, sizeof(*m));
    m->texte = k;
    m->x = L.x;
    m->ligne = L.ligne;
    m->largeur = large;
    m->style = (u8)style_courant();
    m->gris = (u8)gris;
    m->genre = (u8)genre;
    m->lien = (short)lien;
    m->image = -1;
    m->hauteur = (short)haut;
    if (d->lignes[L.ligne].hauteur < haut + 6) d->lignes[L.ligne].hauteur = haut + 6;
    L.x += large;
    L.ligne_vide = 0;
    L.espace = 0;
    return m;
}

/* A text in brackets, grey (a picture's words, a button that does nothing here). */
static void entre_crochets(const char *texte) {
    mot_fini();
    int gris = L.gris;
    L.gris = 1;
    lettre('[');
    for (const char *a = texte; *a; ++a) lettre((u8)*a);
    lettre(']');
    mot_fini();
    L.gris = gris;
    L.espace = 1;
}

static int fin_par(const char *adresse, const char *fin_) {
    size_t n = strcspn(adresse, "?#"), k = strlen(fin_);
    return n >= k && !strncasecmp(adresse + n - k, fin_, k);
}

/* <img>: a picture fetched later (main.c) and shown in its box once its size is known; meanwhile, and
 * when it cannot be shown, its words (alt). */
static void image(const char *tag, size_t n, const char *style) {
    static char src[TAG_MOST];
    char alt[200];
    attribut(tag, n, "alt", alt, sizeof(alt), MODE_MONTRE);
    if (!attribut(tag, n, "src", src, sizeof(src), MODE_LIEN) || !src[0] || !strncmp(src, "data:image/gif", 14)
        || !strncmp(src, "data:image/svg", 14))
        if (!attribut(tag, n, "data-src", src, sizeof(src), MODE_LIEN)) src[0] = 0;
    char v[32];
    int lw = attribut(tag, n, "width", v, sizeof(v), MODE_LIEN) ? pixels(v) : 0;
    int lh = attribut(tag, n, "height", v, sizeof(v), MODE_LIEN) ? pixels(v) : 0;
    const char *s = propriete(style, "width");
    if (s && pixels(s)) lw = pixels(s);
    s = propriete(style, "height");
    if (s && pixels(s)) lh = pixels(s);
    if ((attribut(tag, n, "width", v, sizeof(v), MODE_LIEN) && lw && lw <= 2)
        || (attribut(tag, n, "height", v, sizeof(v), MODE_LIEN) && lh && lh <= 2))
        return;                                 /* A point that counts visits: nothing to see. */
    struct document *d = L.d;
    int lisible = src[0] && !fin_par(src, ".svg") && !fin_par(src, ".gif") && !fin_par(src, ".webp")
                  && !fin_par(src, ".avif") && (strncmp(src, "data:", 5) || !strncmp(src, "data:image/png", 14)
                                                || !strncmp(src, "data:image/jp", 13));
    if (!lisible || d->images_nombre >= IMAGES_MOST
        || !grandit((void **)&d->images, &d->images_place, d->images_nombre, sizeof(struct image_page))) {
        if (alt[0]) entre_crochets(alt);
        return;
    }
    size_t k = d->images_nombre;
    struct image_page *ip = &d->images[k];
    ip->adresse = garde_texte(src, strlen(src));
    if (!ip->adresse) return;
    ip->largeur = lw * L.echelle / 2;
    ip->hauteur = lh * L.echelle / 2;
    ++d->images_nombre;
    int w = 0, h = 0;
    if (k < L.tailles_n && L.tailles[k].largeur < 0) { if (alt[0]) entre_crochets(alt); return; }
    if (k < L.tailles_n && L.tailles[k].largeur > 0) { w = L.tailles[k].largeur; h = L.tailles[k].hauteur; }
    else if (ip->largeur > 0 && ip->hauteur > 0) { w = ip->largeur; h = ip->hauteur; }
    if (w <= 0 || h <= 0) { if (alt[0]) entre_crochets(alt); return; }
    int place = L.largeur - L.retrait;
    if (w > place) { h = (int)((long long)h * place / w); w = place; }
    if (h < 1) h = 1;
    struct morceau *m = boite(GENRE_IMAGE, L.lien, alt, w, h, 1);
    if (m) m->image = (short)k;
}

/* <input>: a field, a button, a box; hidden ones are kept for the form. */
static void champ(const char *tag, size_t n) {
    char genre[16], nom[256], valeur[1024], montre[200];
    if (!attribut(tag, n, "type", genre, sizeof(genre), MODE_LIEN) || !genre[0]) strcpy(genre, "text");
    for (char *g = genre; *g; ++g) if (*g >= 'A' && *g <= 'Z') *g = (char)(*g + 32);
    attribut(tag, n, "name", nom, sizeof(nom), MODE_LIEN);
    int a_valeur = attribut(tag, n, "value", valeur, sizeof(valeur), MODE_LIEN);
    const struct police *p = police_de(style_courant());
    int pad = 10 * L.echelle / 2, haut = (int)p->height + 8 * L.echelle / 2;
    if (!strcmp(genre, "hidden")) {
        if (L.formulaire >= 0 && nom[0]) cible(CIBLE_CACHEE, 0, nom, valeur);
        return;
    }
    if (!strcmp(genre, "submit") || !strcmp(genre, "image")) {
        attribut(tag, n, !strcmp(genre, "image") ? "alt" : "value", montre, sizeof(montre), MODE_MONTRE);
        if (!montre[0]) strcpy(montre, "Envoyer");
        if (L.formulaire < 0) { entre_crochets(montre); return; }
        int c = cible(CIBLE_BOUTON, 0, nom[0] ? nom : 0, a_valeur ? valeur : 0);
        boite(GENRE_BOUTON, c, montre, largeur_texte(p, montre) + 2 * pad, haut, 0);
        L.espace = 1;                           /* Two buttons side by side stay apart. */
        return;
    }
    if (!strcmp(genre, "button") || !strcmp(genre, "reset") || !strcmp(genre, "file")) {
        attribut(tag, n, "value", montre, sizeof(montre), MODE_MONTRE);
        if (montre[0]) entre_crochets(montre);
        return;
    }
    if (!strcmp(genre, "checkbox") || !strcmp(genre, "radio")) {
        if (L.formulaire < 0) return;           /* Outside a form: a page's own trick, not a choice. */
        char rien[4];
        int c = cible(CIBLE_CASE, 0, nom, a_valeur ? valeur : "on");
        if (c >= 0) {
            L.d->cibles[c].coche = (u8)attribut(tag, n, "checked", rien, sizeof(rien), MODE_LIEN);
            L.d->cibles[c].radio = (u8)!strcmp(genre, "radio");
        }
        boite(GENRE_CASE, c, "", (int)p->height, (int)p->height, 0);
        L.espace = 1;
        return;
    }
    /* A field to type in: text, search, email, url, password, number... */
    if (L.formulaire < 0) { entre_crochets(a_valeur && valeur[0] ? valeur : "____"); return; }
    char taille[16];
    int caracteres = attribut(tag, n, "size", taille, sizeof(taille), MODE_LIEN) ? pixels(taille) : 0;
    if (caracteres < 8) caracteres = 20;
    if (caracteres > 36) caracteres = 36;       /* The screen's letters are larger than a page's. */
    int c = cible(CIBLE_CHAMP, 0, nom, valeur);
    if (c >= 0) L.d->cibles[c].secret = (u8)!strcmp(genre, "password");
    int gris = 0;
    attribut(tag, n, "value", montre, sizeof(montre), MODE_MONTRE);
    if (!montre[0] && attribut(tag, n, "placeholder", montre, sizeof(montre), MODE_MONTRE)) gris = 1;
    boite(GENRE_CHAMP, c, montre, caracteres * avance(p, 'n') + 2 * pad, haut, gris);
    L.espace = 1;
}

static void balise(const char *tag, size_t n, char *titre, size_t *titre_n, int *dans_titre) {
    int ferme = n && tag[0] == '/';
    char nom[16];
    size_t k = 0, i = ferme ? 1u : 0u;
    while (i < n && k + 1 < sizeof(nom) && ((tag[i] >= 'a' && tag[i] <= 'z') || (tag[i] >= 'A' && tag[i] <= 'Z') ||
                                           (tag[i] >= '0' && tag[i] <= '9')))
        nom[k++] = (char)(tag[i++] | 0x20);
    nom[k] = 0;
    if (!k) return;
    (void)titre;
    if (!strcmp(nom, "title")) { *dans_titre = !ferme; if (!ferme) *titre_n = 0; return; }
    if (est(nom, CACHES)) {                     /* Not shown, and what they hold neither. */
        if (n && tag[n - 1] == '/') return;     /* <svg ... />: nothing held. */
        L.cache = ferme ? (L.cache > 0 ? L.cache - 1 : 0) : L.cache + 1;
        return;
    }
    int vide = est(nom, VIDES) || (n && tag[n - 1] == '/');
    /* A block's last word, or the one before it, is set with its own alignment, before the pile moves. */
    int bloc = est(nom, BLOCS) || est(nom, ALIGNABLES);
    if (ferme) {
        int cache_avant = L.cache;
        if (!strcmp(nom, "form")) L.formulaire = -1;
        if (!cache_avant && bloc) mot_fini();
        depile(nom);
        if (cache_avant) return;                /* The end of what was hidden, or something inside it. */
    } else {
        char style[512];
        style_de(tag, n, style, sizeof(style));
        if (L.cache) {                          /* Inside something hidden: only what opens and closes. */
            if (!vide) empile(nom, L.aligne, 0, 0);
            return;
        }
        if (cache_par(tag, n, style)) {
            if (!vide) empile(nom, L.aligne, 1, 0);
            return;
        }
        if (bloc) mot_fini();
        ferme_sans_le_dire(nom);
        char id[128];
        if (attribut(tag, n, "id", id, sizeof(id), MODE_LIEN) && id[0]) ancre(id);
        if (!vide) empile(nom, aligne_de(nom, tag, n, style, L.aligne), 0, !strcmp(nom, "button"));
        if (!strcmp(nom, "img")) { image(tag, n, style); return; }
        if (!strcmp(nom, "input")) { champ(tag, n); return; }
        if (!strcmp(nom, "form")) {
            char action[URL_CHEMIN], methode[16];
            struct document *d = L.d;
            attribut(tag, n, "action", action, sizeof(action), MODE_LIEN);
            attribut(tag, n, "method", methode, sizeof(methode), MODE_LIEN);
            if (d->formulaires_nombre < 512
                && grandit((void **)&d->formulaires, &d->formulaires_place, d->formulaires_nombre,
                           sizeof(struct formulaire))) {
                d->formulaires[d->formulaires_nombre].action = garde_texte(action, strlen(action));
                d->formulaires[d->formulaires_nombre].post = (u8)!strcasecmp(methode, "post");
                L.formulaire = (int)d->formulaires_nombre++;
            }
        }
        if (!strcmp(nom, "button")) {
            char genre[16], bnom[256], bvaleur[1024];
            mot_fini();
            if (!attribut(tag, n, "type", genre, sizeof(genre), MODE_LIEN)) genre[0] = 0;
            if (L.formulaire >= 0 && strcasecmp(genre, "button") && strcasecmp(genre, "reset")) {
                attribut(tag, n, "name", bnom, sizeof(bnom), MODE_LIEN);
                int a_valeur = attribut(tag, n, "value", bvaleur, sizeof(bvaleur), MODE_LIEN);
                int c = cible(CIBLE_BOUTON, 0, bnom[0] ? bnom : 0, a_valeur ? bvaleur : 0);
                if (c >= 0) { L.lien = c; L.genre = GENRE_BOUTON; L.espace = 1; }
            }
            return;
        }
    }
    if (!strcmp(nom, "br")) {
        mot_fini();
        rattrape();
        /* V1.22.0: one empty line at most. */
        struct document *d = L.d;
        if (L.ligne_vide && (!d->nombre || d->morceaux[d->nombre - 1].ligne < L.ligne - 1)) return;
        nouvelle_ligne();
        return;
    }
    if (!strcmp(nom, "h1") || !strcmp(nom, "h2")) { mot_fini(); pause(2); L.titre = !ferme; return; }
    if (nom[0] == 'h' && nom[1] >= '3' && nom[1] <= '6' && !nom[2]) { mot_fini(); pause(2); L.gras = !ferme; return; }
    if (!strcmp(nom, "b") || !strcmp(nom, "strong") || !strcmp(nom, "th")) {
        mot_fini();
        L.gras = !ferme;
        if (!strcmp(nom, "th")) L.espace = 1;
        return;
    }
    if (!strcmp(nom, "small") || !strcmp(nom, "sub") || !strcmp(nom, "sup")) { mot_fini(); L.petit = !ferme; return; }
    if (!strcmp(nom, "pre")) { mot_fini(); pause(2); L.pre = !ferme; return; }
    if (!strcmp(nom, "td")) { mot_fini(); if (!ferme) L.espace = 1; return; }
    if (!strcmp(nom, "tr")) { mot_fini(); pause(1); return; }
    if (!strcmp(nom, "ul") || !strcmp(nom, "ol")) {
        mot_fini();
        pause(L.listes ? 1 : 2);
        if (!ferme && L.listes < PROFONDEUR) {
            L.ordonnee[L.listes] = nom[0] == 'o';
            L.numeros[L.listes] = 0;
            ++L.listes;
        } else if (ferme && L.listes) {
            --L.listes;
        }
        L.retrait = L.listes * 28 * L.echelle / 2;
        return;
    }
    if (!strcmp(nom, "li")) {
        mot_fini();
        pause(1);
        if (ferme) return;
        rattrape();
        if (L.ligne_vide) L.x = L.retrait;
        if (L.listes && L.ordonnee[L.listes - 1]) {
            char num[12];
            int v = ++L.numeros[L.listes - 1], m = 0;
            char rev[8];
            do { rev[m++] = (char)('0' + v % 10); v /= 10; } while (v && m < 7);
            for (int q = 0; q < m; ++q) num[q] = rev[m - 1 - q];
            num[m] = '.';
            num[m + 1] = 0;
            lettres(num);
        } else {
            lettre(0xb7u);
        }
        mot_fini();
        L.espace = 1;
        return;
    }
    if (!strcmp(nom, "blockquote")) {
        mot_fini();
        pause(2);
        L.retrait += ferme ? -28 : 28;
        if (L.retrait < 0) L.retrait = 0;
        return;
    }
    if (!strcmp(nom, "a")) {
        mot_fini();
        if (ferme) { L.lien = -1; return; }
        char href[URL_CHEMIN], nom_a[128];
        if (attribut(tag, n, "name", nom_a, sizeof(nom_a), MODE_LIEN) && nom_a[0]) ancre(nom_a);
        if (attribut(tag, n, "href", href, sizeof(href), MODE_LIEN) && href[0] && strcmp(href, "#")) {
            int c = href[0] == '#' ? cible(CIBLE_ANCRE, href + 1, 0, 0) : cible(CIBLE_LIEN, href, 0, 0);
            if (c >= 0) {
                /* V1.22.0: two links side by side (spaced by the page's style) get a space. */
                const struct morceau *avant = L.d->nombre ? &L.d->morceaux[L.d->nombre - 1] : 0;
                if (avant && avant->lien >= 0 && avant->ligne == L.ligne && avant->x + avant->largeur == L.x)
                    L.espace = 1;
                L.lien = c;
            }
        }
        return;
    }
    if (est(nom, BLOCS) || !strcmp(nom, "li")) {
        mot_fini();
        pause(!strcmp(nom, "div") || !strcmp(nom, "dt") || !strcmp(nom, "dd") || !strcmp(nom, "table") ? 1 : 2);
    }
}

/* <meta charset="..."> or its http-equiv form, read before the text. */
static void jeu_du_texte(const u8 *o, size_t n) {
    size_t tete = n < 2048 ? n : 2048;
    for (size_t i = 0; i + 8 < tete; ++i)
        if (!memcmp(o + i, "charset=", 8) || !memcmp(o + i, "CHARSET=", 8)) {
            size_t j = i + 8;
            if (j < tete && (o[j] == '"' || o[j] == '\'')) ++j;
            if (j + 5 <= tete && ((o[j] | 0x20) == 'u') && ((o[j + 1] | 0x20) == 't') && ((o[j + 2] | 0x20) == 'f'))
                return;
            L.cp1252 = 1;
            return;
        }
}

struct document *html_lit(const u8 *o, size_t n, const char *jeu, int texte_brut, int largeur, int echelle,
                          const struct taille_image *tailles, size_t tailles_nombre) {
    struct document *d = (struct document *)calloc(1, sizeof(struct document));
    if (!d) return 0;
    memset(&L, 0, sizeof(L));
    L.d = d;
    L.largeur = largeur > 100 ? largeur : 100;
    L.echelle = echelle > 0 ? echelle : 2;
    L.lien = -1;
    L.formulaire = -1;
    L.tailles = tailles;
    L.tailles_n = tailles ? tailles_nombre : 0;
    L.cp1252 = jeu && jeu[0] && !strstr(jeu, "utf");
    if (!jeu || !jeu[0]) jeu_du_texte(o, n);
    d->utf8 = !L.cp1252;
    nouvelle_ligne();
    char titre[160];
    size_t titre_n = 0;
    int dans_titre = 0;
    if (texte_brut) L.pre = 1;
    static char tag[TAG_MOST];
    for (size_t i = 0; i < n;) {
        u8 c = o[i];
        if (!texte_brut && c == '<') {
            if (i + 4 <= n && !memcmp(o + i, "<!--", 4)) {
                size_t j = i + 4;
                while (j + 3 <= n && memcmp(o + j, "-->", 3)) ++j;
                i = j + 3 <= n ? j + 3 : n;
                continue;
            }
            size_t j = i + 1;
            char quote = 0;
            while (j < n && (quote || o[j] != '>')) {
                if (quote && o[j] == quote) quote = 0;
                else if (!quote && (o[j] == '"' || o[j] == '\'') && j > i + 1 && o[j - 1] == '=') quote = (char)o[j];
                ++j;
            }
            size_t len = j - i - 1;
            if (len > 0 && len < TAG_MOST && o[i + 1] != '!' && o[i + 1] != '?') {
                memcpy(tag, o + i + 1, len);
                tag[len] = 0;
                balise(tag, len, titre, &titre_n, &dans_titre);
                /* The text of a script or a style is not HTML: straight to its end. */
                int script = !strncasecmp(tag, "script", 6), style = !strncasecmp(tag, "style", 5);
                if (L.cache && (script || style) && tag[len - 1] != '/') {
                    const char *fin_ = script ? "</script" : "</style";
                    size_t f = j;
                    while (f + strlen(fin_) <= n && strncasecmp((const char *)o + f, fin_, strlen(fin_))) ++f;
                    j = f > j ? f - 1 : j;
                }
            }
            i = j < n ? j + 1 : n;
            continue;
        }
        uint32_t cp;
        if (!texte_brut && c == '&') {
            size_t j = i;
            cp = entite(o, n, &j);
            if (cp) i = j;
            else { cp = '&'; ++i; }
        } else {
            cp = lis_caractere(o, n, &i);
        }
        if (dans_titre) {
            if (cp == '\n' || cp == '\t' || cp == '\r' || cp == 0xa0u) cp = ' ';
            /* The title's nearest letters (the text's own are caractere()'s). */
            if (cp == 0x2013u || cp == 0x2014u || cp == 0x2212u) cp = '-';
            else if (cp == 0x2018u || cp == 0x2019u) cp = '\'';
            else if (cp == 0x201cu || cp == 0x201du) cp = '"';
            else if (cp == 0x2022u) cp = 0xb7u;
            if (titre_n + 1 < sizeof(titre) && cp < 0x100u && !(cp == ' ' && (!titre_n || titre[titre_n - 1] == ' ')))
                titre[titre_n++] = (char)cp;
            continue;
        }
        caractere(cp);
    }
    mot_fini();
    ferme_ligne();
    while (titre_n && titre[titre_n - 1] == ' ') --titre_n;
    memcpy(d->titre, titre, titre_n);
    d->titre[titre_n] = 0;
    if (d->lignes_nombre) d->hauteur = d->lignes[d->lignes_nombre - 1].y + d->lignes[d->lignes_nombre - 1].hauteur;
    d->arene = L.blocs;                         /* The texts go with the document. */
    L.blocs = 0;
    L.d = 0;
    return d;
}

void document_libere(struct document *d) {
    if (!d) return;
    for (struct bloc *b = (struct bloc *)d->arene; b;) {
        struct bloc *s = b->suivant;
        free(b);
        b = s;
    }
    free(d->morceaux);
    free(d->lignes);
    free(d->cibles);
    free(d->formulaires);
    free(d->ancres);
    free(d->images);
    free(d);
}

/* The page as text, a line of the screen a line here (the PC's tests): a box in brackets. */
size_t html_texte(const struct document *d, char *out, size_t place) {
    size_t n = 0;
    int ligne = -1;
    for (size_t i = 0; d && i < d->nombre && n + 2 < place; ++i) {
        const struct morceau *m = &d->morceaux[i];
        if (m->ligne != ligne && ligne >= 0) out[n++] = '\n';
        ligne = m->ligne;
        const char *t = m->texte;
        if (m->genre == GENRE_CASE)
            t = m->lien >= 0 && d->cibles[m->lien].coche ? "[x]" : "[ ]";
        else if (m->genre == GENRE_CHAMP && !m->texte[0])
            t = "[____]";
        int crochets = (m->genre == GENRE_IMAGE || m->genre == GENRE_CHAMP || (m->genre == GENRE_BOUTON && m->hauteur))
                       && t == m->texte;
        if (crochets && n + 2 < place) out[n++] = '[';
        for (; *t && n + 2 < place; ++t) out[n++] = *t;
        if (crochets && n + 2 < place) out[n++] = ']';
    }
    if (place) out[n < place ? n : place - 1] = 0;
    return n;
}
