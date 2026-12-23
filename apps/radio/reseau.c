/* RADIO.XOA (V1.88.0): its connections. One GET over http or https at a time on each of two connections (the
 * station's sound through flux.c, the directory through flux2.c, BOUSSOLE.XOA's code compiled twice), without
 * waiting: the redirections followed, the chunks taken off, the ICY titles taken out. Nothing that comes is
 * trusted: every length is checked. This file alone sees navigue.h. */
#include "../navigue/navigue.h"
#include "radio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SILENCE_MS 15000u
#define AGENT "XenonOS-Radio/1.88"

static const struct reseau services = {radio_k_ouvre, radio_k_etat, radio_k_envoie, radio_k_recoit, radio_k_ferme,
                                       radio_k_alea, radio_k_heure, radio_k_fichier, radio_k_ms};
const struct reseau *reseau = &services;

const char *reseau_pourquoi(uint32_t etat) {
    switch (etat) {
    case NET_FERME: return "Internet est ferm\xe9.";
    case NET_PAS_DE_CHEMIN: return "Pas de chemin vers Internet : la console n'a pas d'adresse.";
    case NET_NOM_INCONNU: case NET_NOM_IMPOSSIBLE: return "Ce serveur est inconnu du serveur de noms.";
    case NET_NOM_ECHOUE: return "Le serveur de noms de la box ne r\xe9pond pas.";
    case NET_REFUS: return "Le serveur refuse la connexion.";
    case NET_SILENCE: return "Le serveur ne r\xe9pond pas.";
    case NET_COUPE: return "La connexion a \xe9t\xe9 coup\xe9" "e.";
    default: return "La connexion n'a pas pu se faire.";
    }
}

/* The second connection (flux2.c). */
int flux2_ouvre(const struct url *u);
int flux2_avance(void);
size_t flux2_ecrit(const void *octets, size_t combien);
size_t flux2_lit(void *dans, size_t place);
void flux2_ferme(void);
const char *flux2_erreur(void);

struct canal {
    int (*ouvre)(const struct url *u);
    int (*avance)(void);
    size_t (*ecrit)(const void *octets, size_t combien);
    size_t (*lit)(void *dans, size_t place);
    void (*ferme)(void);
    const char *(*erreur)(void);
};
static const struct canal canal_son = {flux_ouvre, flux_avance, flux_ecrit, flux_lit, flux_ferme, flux_erreur};
static const struct canal canal_liste = {flux2_ouvre, flux2_avance, flux2_ecrit, flux2_lit, flux2_ferme, flux2_erreur};

int radio_ferme(const char *erreur) { return erreur && !strcmp(erreur, reseau_pourquoi(NET_FERME)); }

/* ---- text ---- */
void radio_copie(char *to, size_t room, const char *from) {
    size_t n = 0;
    while (from && from[n] && n + 1 < room) { to[n] = from[n]; ++n; }
    to[n] = 0;
}

/* UTF-8 made Latin-1, the letters of the interface (police.c); what it cannot say becomes '?'. Text that is not
 * UTF-8 is taken as Latin-1 already. */
void radio_latin1(char *to, size_t room, const char *from, size_t bytes) {
    const unsigned char *s = (const unsigned char *)from;
    int utf8 = 1;
    for (size_t i = 0; i < bytes && utf8;) {
        unsigned c = s[i];
        size_t more = c < 0x80u ? 0 : (c & 0xe0u) == 0xc0u ? 1 : (c & 0xf0u) == 0xe0u ? 2 : (c & 0xf8u) == 0xf0u ? 3 : 9;
        if (more == 9) utf8 = 0;
        for (size_t k = 1; utf8 && k <= more; ++k)
            if (i + k >= bytes || (s[i + k] & 0xc0u) != 0x80u) utf8 = 0;
        i += more + 1;
    }
    size_t n = 0;
    for (size_t i = 0; i < bytes && n + 1 < room;) {
        unsigned c = s[i++];
        if (utf8 && c >= 0x80u) {
            unsigned code = 0;
            size_t more = (c & 0xe0u) == 0xc0u ? 1 : (c & 0xf0u) == 0xe0u ? 2 : 3;
            code = c & (more == 1 ? 0x1fu : more == 2 ? 0x0fu : 0x07u);
            for (size_t k = 0; k < more && i < bytes; ++k) code = (code << 6) | (s[i++] & 0x3fu);
            c = code == 0x2019u || code == 0x2018u ? '\'' : code == 0x201cu || code == 0x201du ? '"'
              : code == 0x2013u || code == 0x2014u ? '-' : code >= 0xa0u && code <= 0xffu ? code : '?';
        }
        if (c < 32u || (c >= 127u && c < 160u)) c = ' ';
        to[n++] = (char)c;
    }
    while (n && to[n - 1] == ' ') --n;
    to[n] = 0;
}

/* ---- one GET over http or https, without waiting: its redirections, chunks and ICY titles ---- */
struct http {
    const struct canal *c;
    int etat, ouvert, sauts, icy;
    struct url u;
    char requete[URL_CHEMIN + URL_HOTE + 300];
    size_t requete_n, envoye;
    char tete[8192];
    size_t tete_n;
    int statut;
    char type[64];
    size_t longueur, recu;
    int morceaux, morceau_etat;                 /* Chunked: 0 its size, 1 its bytes, 2 the line after. */
    size_t morceau_reste;
    char ligne[20];
    size_t ligne_n;
    u32 metaint, avant_meta, meta_reste;        /* ICY: bytes of sound between two titles. */
    int meta_etat;                              /* 0 sound, 1 the length byte, 2 the title's bytes. */
    char meta[4096];
    size_t meta_n;
    char titre[160];                            /* The last title given (Latin-1). */
    int titre_neuf;
    char erreur[200];
    u32 vu_ms;
    http_corps_f corps;
    http_place_f place;                         /* What the body may still take. */
};

static void h_erreur(struct http *h, const char *pourquoi) {
    radio_copie(h->erreur, sizeof(h->erreur), pourquoi);
    if (h->ouvert) h->c->ferme();
    h->ouvert = 0;
    h->etat = H_ERREUR;
}

static void h_ferme(struct http *h) {
    if (h->ouvert) h->c->ferme();
    h->ouvert = 0;
    h->etat = H_RIEN;
}

static int h_vers(struct http *h, const struct url *u) {
    h->u = *u;
    h->tete_n = h->envoye = h->recu = h->longueur = 0;
    h->statut = h->morceaux = h->morceau_etat = 0;
    h->morceau_reste = h->ligne_n = 0;
    h->metaint = h->avant_meta = h->meta_reste = 0;
    h->meta_etat = 0;
    h->type[0] = 0;
    snprintf(h->requete, sizeof(h->requete), "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: " AGENT "\r\nAccept: */*\r\n%s"
             "Connection: close\r\n\r\n", u->chemin, u->hote, h->icy ? "Icy-MetaData: 1\r\n" : "");
    h->requete_n = strlen(h->requete);
    if (h->ouvert) h->c->ferme();
    h->ouvert = 1;
    h->vu_ms = reseau->ms();
    if (h->c->ouvre(u) == FLUX_ERREUR) {
        h_erreur(h, h->c->erreur());
        return 0;
    }
    h->etat = H_EN_COURS;
    return 1;
}

static int h_commence(struct http *h, const char *adresse) {
    struct url u;
    h->sauts = 0;
    h->titre[0] = 0;
    h->titre_neuf = 0;
    h->erreur[0] = 0;
    if (!url_lit(adresse, 0, &u)) {
        h_erreur(h, "Adresse illisible.");
        return 0;
    }
    return h_vers(h, &u);
}

static size_t chercher(const char *tete, const char *nom, char *dans, size_t place) {
    size_t n = strlen(nom);
    for (const char *p = tete; *p; ++p) {
        if ((p == tete || p[-1] == '\n') && !strncasecmp(p, nom, n)) {
            const char *v = p + n;
            while (*v == ' ') ++v;
            size_t k = 0;
            while (v[k] && v[k] != '\r' && v[k] != '\n' && k + 1 < place) { dans[k] = v[k]; ++k; }
            dans[k] = 0;
            return k ? k : 1;
        }
    }
    if (place) dans[0] = 0;
    return 0;
}

/* The ICY title: StreamTitle='...'; */
static void h_titre(struct http *h) {
    h->meta[h->meta_n < sizeof(h->meta) ? h->meta_n : sizeof(h->meta) - 1u] = 0;
    const char *p = strstr(h->meta, "StreamTitle='");
    if (!p) return;
    p += 13;
    const char *fin = strstr(p, "';");
    if (!fin) fin = p + strlen(p);
    char titre[sizeof(h->titre)];
    radio_latin1(titre, sizeof(titre), p, (size_t)(fin - p));
    if (strcmp(titre, h->titre)) {
        radio_copie(h->titre, sizeof(h->titre), titre);
        h->titre_neuf = 1;
    }
}

/* Bytes of the body, chunks taken off: the ICY titles taken out, the rest to the body. */
static void h_son(struct http *h, const u8 *o, size_t n) {
    while (n) {
        if (!h->metaint) {
            h->corps(o, n);
            return;
        }
        if (h->meta_etat == 0) {
            size_t k = h->metaint - h->avant_meta < n ? h->metaint - h->avant_meta : n;
            h->corps(o, k);
            o += k;
            n -= k;
            h->avant_meta += (u32)k;
            if (h->avant_meta >= h->metaint) h->meta_etat = 1;
        } else if (h->meta_etat == 1) {
            h->meta_reste = (u32)*o++ * 16u;
            --n;
            h->meta_n = 0;
            h->meta_etat = h->meta_reste ? 2 : 0;
            h->avant_meta = 0;
        } else {
            size_t k = h->meta_reste < n ? h->meta_reste : n;
            for (size_t i = 0; i < k; ++i) if (h->meta_n + 1 < sizeof(h->meta)) h->meta[h->meta_n++] = (char)o[i];
            o += k;
            n -= k;
            h->meta_reste -= (u32)k;
            if (!h->meta_reste) {
                h_titre(h);
                h->meta_etat = 0;
            }
        }
    }
}

static void h_corps(struct http *h, const u8 *o, size_t n) {
    h->recu += n;
    if (!h->morceaux) {
        h_son(h, o, n);
        return;
    }
    while (n) {
        if (h->morceau_etat == 1) {
            size_t k = h->morceau_reste < n ? h->morceau_reste : n;
            h_son(h, o, k);
            o += k;
            n -= k;
            h->morceau_reste -= k;
            if (!h->morceau_reste) { h->morceau_etat = 2; h->ligne_n = 0; }
            continue;
        }
        char c = (char)*o++;
        --n;
        if (c != '\n') {
            if (h->ligne_n + 1 < sizeof(h->ligne)) h->ligne[h->ligne_n++] = c;
            continue;
        }
        h->ligne[h->ligne_n] = 0;
        h->ligne_n = 0;
        if (h->morceau_etat == 2) { h->morceau_etat = 0; continue; }
        h->morceau_reste = (size_t)strtoul(h->ligne, 0, 16);
        if (!h->morceau_reste) { h->etat = H_FINI; return; }
        h->morceau_etat = 1;
    }
}

/* The head read: the status, a redirection, the kind, chunks, ICY. 0: the request goes elsewhere. */
static int h_tete(struct http *h) {
    char valeur[600];
    h->tete[h->tete_n] = 0;
    h->statut = (int)strtoul(h->tete + (h->tete[0] == 'I' ? 4 : 9), 0, 10);    /* "ICY 200 OK", "HTTP/1.x 200" */
    if (h->statut >= 300 && h->statut < 400 && chercher(h->tete, "Location:", valeur, sizeof(valeur))) {
        struct url suite;
        if (++h->sauts > 6 || !url_lit(valeur, &h->u, &suite)) {
            h_erreur(h, h->sauts > 6 ? "Trop de redirections." : "Redirection illisible.");
            return 0;
        }
        h_vers(h, &suite);
        return 0;
    }
    if (h->statut != 200) {
        char dit[80];
        snprintf(dit, sizeof(dit), "Le serveur a r\xe9pondu %d.", h->statut);
        h_erreur(h, h->statut == 404 ? "Cette adresse n'existe plus (404)." : dit);
        return 0;
    }
    chercher(h->tete, "Content-Type:", h->type, sizeof(h->type));
    for (char *t = h->type; *t; ++t) if (*t >= 'A' && *t <= 'Z') *t = (char)(*t + 32);
    h->morceaux = chercher(h->tete, "Transfer-Encoding:", valeur, sizeof(valeur)) && strstr(valeur, "hunked");
    h->longueur = chercher(h->tete, "Content-Length:", valeur, sizeof(valeur)) ? (size_t)strtoul(valeur, 0, 10) : 0;
    if (h->icy && chercher(h->tete, "icy-metaint:", valeur, sizeof(valeur))) {
        unsigned long m = strtoul(valeur, 0, 10);
        h->metaint = m && m <= (1u << 20) ? (u32)m : 0;
    }
    h->etat = H_CORPS;
    return 1;
}

/* One turn of work, never waiting. */
static void h_tour(struct http *h) {
    static u8 morceau[16384];
    if (h->etat != H_EN_COURS && h->etat != H_CORPS) return;
    int st = h->c->avance();
    if (st == FLUX_ERREUR) {
        if (h->etat == H_CORPS && h->longueur && h->recu >= h->longueur) h->etat = H_FINI;
        else h_erreur(h, h->c->erreur());
        return;
    }
    if (st == FLUX_PRET && h->envoye < h->requete_n) h->envoye += h->c->ecrit(h->requete + h->envoye, h->requete_n - h->envoye);
    for (int tours = 0; tours < 4 && (h->etat == H_EN_COURS || h->etat == H_CORPS); ++tours) {
        size_t place = sizeof(morceau);
        if (h->etat == H_CORPS && h->place) {
            size_t libre = h->place();
            if (libre < 512u) break;                /* Read again once the sound has gone on. */
            if (place > libre) place = libre;
        }
        size_t n = h->c->lit(morceau, place);
        if (!n) {
            if (st == FLUX_FINI) {
                if (h->etat == H_CORPS) h->etat = H_FINI;
                else h_erreur(h, "Le serveur a ferm\xe9 sans r\xe9pondre.");
            } else if (reseau->ms() - h->vu_ms > SILENCE_MS) {
                h_erreur(h, "Le serveur ne r\xe9pond plus.");
            }
            return;
        }
        h->vu_ms = reseau->ms();
        size_t i = 0;
        while (h->etat == H_EN_COURS && i < n) {
            if (h->tete_n + 1 >= sizeof(h->tete)) {
                h_erreur(h, "R\xe9ponse illisible.");
                return;
            }
            h->tete[h->tete_n++] = (char)morceau[i++];
            if (h->tete_n >= 4 && !memcmp(h->tete + h->tete_n - 4, "\r\n\r\n", 4) && !h_tete(h)) return;
        }
        if (h->etat == H_CORPS && i < n) h_corps(h, morceau + i, n - i);
    }
}


/* ---- the two GETs ---- */
static struct http gets[2] = {{.c = &canal_son}, {.c = &canal_liste}};
static struct http *de(int qui) { return &gets[qui == HTTP_LISTE ? 1 : 0]; }

int rh_commence(int qui, const char *adresse, int icy, http_corps_f corps, http_place_f place) {
    struct http *h = de(qui);
    h->icy = icy;
    h->corps = corps;
    h->place = place;
    return h_commence(h, adresse);
}
void rh_tour(int qui) { h_tour(de(qui)); }
void rh_ferme(int qui) { h_ferme(de(qui)); }
int rh_etat(int qui) { return de(qui)->etat; }
const char *rh_erreur(int qui) { return de(qui)->erreur; }
const char *rh_type(int qui) { return de(qui)->type; }
const char *rh_titre(int qui) { return de(qui)->titre; }
int rh_titre_neuf(int qui) {
    struct http *h = de(qui);
    int neuf = h->titre_neuf;
    h->titre_neuf = 0;
    return neuf;
}
size_t rh_recu(int qui) { return de(qui)->recu; }

int rh_est_liste(int qui) {
    const struct http *h = de(qui);
    const char *chemin = h->u.chemin;
    size_t n = strlen(chemin);
    const char *q = strchr(chemin, '?');
    if (q) n = (size_t)(q - chemin);
    int fin_liste = n >= 4 && (!strncasecmp(chemin + n - 4, ".m3u", 4) || !strncasecmp(chemin + n - 4, ".pls", 4));
    int fin_hls = n >= 5 && !strncasecmp(chemin + n - 5, ".m3u8", 5);
    return strstr(h->type, "mpegurl") || strstr(h->type, "scpls") || fin_liste || fin_hls;
}
