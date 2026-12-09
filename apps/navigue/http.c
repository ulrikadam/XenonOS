/* NAVIGUE.XOA's pages (V1.21.0): one GET in HTTP/1.1 at a time, the
 * answer read as it comes (its length, or in chunks, or to the end of the
 * connection), redirections followed (five at most), nothing sent about
 * the user but what any browser says: what it accepts, and its name.
 * V1.22.0: a form's fields sent by POST (what the user typed and what the
 * page itself put in its form, nothing else; a redirection after it is a
 * GET), and the page's pictures asked for as pictures. */
#include "navigue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CORPS_MOST (8u << 20)
#define ENTETE_MOST 32768u
#define SILENCE_MS 30000u

struct page page;

#define ACCEPTE_PAGE "text/html,application/xhtml+xml,text/plain;q=0.9,*/*;q=0.5"
#define ACCEPTE_IMAGE "image/png,image/jpeg;q=0.9,*/*;q=0.5"

enum { MORCEAU_TAILLE, MORCEAU_DONNEES, MORCEAU_FIN_LIGNE, MORCEAU_SUITE, MORCEAU_FINI };

static struct {
    char *requete, *envoi;                      /* The request (malloc'd); a POST's fields, else 0. */
    int image;
    size_t longueur, envoye;
    int redirections;
    char entete[ENTETE_MOST];
    size_t entete_n;
    int entete_fini, morceaux, morceau_etat, a_longueur, compresse;
    size_t reste, longueur_annoncee, place;
    char taille_ligne[24];
    size_t taille_n;
    char location[URL_CHEMIN + URL_HOTE];
    uint32_t vu_ms;
} h;

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int same_name(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (lower((u8)a[i]) != lower((u8)b[i])) return 0;
    return 1;
}

static void fin(int etat, const char *pourquoi) {
    page.etat = etat;
    if (pourquoi) {
        size_t n = strlen(pourquoi);
        if (n >= sizeof(page.erreur)) n = sizeof(page.erreur) - 1;
        memcpy(page.erreur, pourquoi, n);
        page.erreur[n] = 0;
    }
    flux_ferme();
}

static void demarre(void) {
    memset(h.entete, 0, sizeof(h.entete));
    h.entete_n = 0;
    h.entete_fini = h.morceaux = h.a_longueur = h.compresse = 0;
    h.morceau_etat = MORCEAU_TAILLE;
    h.reste = h.longueur_annoncee = 0;
    h.taille_n = 0;
    h.location[0] = 0;
    page.statut = 0;
    page.type[0] = page.jeu[0] = page.erreur[0] = 0;
    page.taille = 0;
    h.vu_ms = reseau->ms();
    free(h.requete);
    size_t envoi = h.envoi ? strlen(h.envoi) : 0, place = strlen(page.url.chemin) + strlen(page.url.hote) + envoi + 600;
    h.requete = (char *)malloc(place);
    if (!h.requete) { fin(PAGE_ERREUR, "Plus de m\xe9moire."); return; }
    int n = snprintf(h.requete, place,
                     "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: Mozilla/5.0 (compatible; XenonOS-Boussole/1.22)\r\n"
                     "Accept: %s\r\nAccept-Language: fr,en;q=0.5\r\nAccept-Encoding: identity\r\n",
                     h.envoi ? "POST" : "GET", page.url.chemin, page.url.hote, h.image ? ACCEPTE_IMAGE : ACCEPTE_PAGE);
    if (h.envoi && n > 0 && (size_t)n < place)
        n += snprintf(h.requete + n, place - (size_t)n,
                      "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: %u\r\n", (unsigned)envoi);
    if (n > 0 && (size_t)n < place)
        snprintf(h.requete + n, place - (size_t)n, "Connection: close\r\n\r\n%s", h.envoi ? h.envoi : "");
    h.longueur = strlen(h.requete);
    h.envoye = 0;
    if (flux_ouvre(&page.url) == FLUX_ERREUR) fin(PAGE_ERREUR, flux_erreur());
}

void http_commence(const struct url *u) { http_commence_avec(u, 0, 0); }

void http_commence_avec(const struct url *u, const char *envoi, int image) {
    http_arrete();
    h.envoi = envoi ? (char *)malloc(strlen(envoi) + 1) : 0;
    if (h.envoi) strcpy(h.envoi, envoi);
    h.image = image;
    page.url = *u;
    page.etat = PAGE_EN_COURS;
    page.debut_ms = reseau->ms();
    h.redirections = 0;
    demarre();
}

void http_arrete(void) {
    flux_ferme();
    free(h.envoi);
    h.envoi = 0;
    free(page.corps);
    page.corps = 0;
    page.taille = 0;
    h.place = 0;
    if (page.etat == PAGE_EN_COURS) page.etat = PAGE_RIEN;
}

size_t http_recu(void) { return page.taille; }

static int garde(const u8 *octets, size_t n) {
    if (page.taille + n > CORPS_MOST) return 0;
    if (page.taille + n + 1 > h.place) {
        size_t place = h.place ? h.place : 65536;
        while (place < page.taille + n + 1) place *= 2;
        u8 *plus = (u8 *)realloc(page.corps, place);
        if (!plus) return 0;
        page.corps = plus;
        h.place = place;
    }
    memcpy(page.corps + page.taille, octets, n);
    page.taille += n;
    page.corps[page.taille] = 0;
    return 1;
}

static void champ(const char *nom, size_t nom_n, const char *valeur, size_t n) {
    while (n && (valeur[n - 1] == ' ' || valeur[n - 1] == '\t')) --n;
    if (nom_n == 14 && same_name(nom, "content-length", 14)) {
        size_t v = 0;
        for (size_t i = 0; i < n && valeur[i] >= '0' && valeur[i] <= '9' && v < CORPS_MOST * 2u; ++i)
            v = v * 10 + (size_t)(valeur[i] - '0');
        h.a_longueur = 1;
        h.longueur_annoncee = v;
    } else if (nom_n == 17 && same_name(nom, "transfer-encoding", 17)) {
        for (size_t i = 0; i + 7 <= n; ++i)
            if (same_name(valeur + i, "chunked", 7)) h.morceaux = 1;
    } else if (nom_n == 16 && same_name(nom, "content-encoding", 16)) {
        if (n && !same_name(valeur, "identity", n < 8 ? n : 8)) h.compresse = 1;
    } else if (nom_n == 8 && same_name(nom, "location", 8)) {
        if (n >= sizeof(h.location)) n = sizeof(h.location) - 1;
        memcpy(h.location, valeur, n);
        h.location[n] = 0;
    } else if (nom_n == 12 && same_name(nom, "content-type", 12)) {
        size_t t = 0;
        while (t < n && valeur[t] != ';' && t + 1 < sizeof(page.type)) { page.type[t] = (char)lower((u8)valeur[t]); ++t; }
        page.type[t] = 0;
        for (size_t i = 0; i + 8 <= n; ++i)
            if (same_name(valeur + i, "charset=", 8)) {
                size_t j = i + 8, k = 0;
                if (j < n && valeur[j] == '"') ++j;
                while (j < n && valeur[j] != ';' && valeur[j] != '"' && valeur[j] != ' ' && k + 1 < sizeof(page.jeu))
                    page.jeu[k++] = (char)lower((u8)valeur[j++]);
                page.jeu[k] = 0;
            }
    }
}

/* The header, whole: its status and its fields. 0 when it is not HTTP. */
static int lis_entete(void) {
    char *e = h.entete;
    if (strncmp(e, "HTTP/1.", 7) || e[8] != ' ' || e[9] < '1' || e[9] > '5') return 0;
    page.statut = (e[9] - '0') * 100 + (e[10] - '0') * 10 + (e[11] - '0');
    char *ligne = strstr(e, "\r\n");
    while (ligne && ligne[2] && !(ligne[2] == '\r' && ligne[3] == '\n')) {
        char *debut = ligne + 2, *suite = strstr(debut, "\r\n");
        if (!suite) break;
        char *deux = memchr(debut, ':', (size_t)(suite - debut));
        if (deux) {
            char *v = deux + 1;
            while (v < suite && (*v == ' ' || *v == '\t')) ++v;
            champ(debut, (size_t)(deux - debut), v, (size_t)(suite - v));
        }
        ligne = suite;
    }
    return 1;
}

/* The body's bytes, its chunks taken apart. Returns 0 when the page is whole. */
static int corps(const u8 *o, size_t n) {
    if (!h.morceaux) {
        if (h.a_longueur && page.taille + n > h.longueur_annoncee) n = h.longueur_annoncee - page.taille;
        if (n && !garde(o, n)) return -1;
        return h.a_longueur && page.taille >= h.longueur_annoncee ? 0 : 1;
    }
    for (size_t i = 0; i < n;) {
        switch (h.morceau_etat) {
        case MORCEAU_TAILLE:
            if (o[i] == '\n') {
                h.taille_ligne[h.taille_n] = 0;
                size_t v = 0;
                for (size_t k = 0; k < h.taille_n; ++k) {
                    int c = lower((u8)h.taille_ligne[k]);
                    if (c >= '0' && c <= '9') v = v * 16 + (size_t)(c - '0');
                    else if (c >= 'a' && c <= 'f') v = v * 16 + (size_t)(c - 'a' + 10);
                    else break;
                    if (v > CORPS_MOST) return -1;
                }
                h.taille_n = 0;
                h.reste = v;
                h.morceau_etat = v ? MORCEAU_DONNEES : MORCEAU_SUITE;
            } else if (o[i] != '\r' && h.taille_n + 1 < sizeof(h.taille_ligne)) {
                h.taille_ligne[h.taille_n++] = (char)o[i];
            }
            ++i;
            break;
        case MORCEAU_DONNEES: {
            size_t k = n - i < h.reste ? n - i : h.reste;
            if (!garde(o + i, k)) return -1;
            i += k;
            h.reste -= k;
            if (!h.reste) h.morceau_etat = MORCEAU_FIN_LIGNE;
            break;
        }
        case MORCEAU_FIN_LIGNE:
            if (o[i] == '\n') h.morceau_etat = MORCEAU_TAILLE;
            ++i;
            break;
        case MORCEAU_SUITE:                     /* The trailer: lines until an empty one. */
            if (o[i] == '\n') {
                if (!h.taille_n) { h.morceau_etat = MORCEAU_FINI; return 0; }
                h.taille_n = 0;
            } else if (o[i] != '\r') {
                ++h.taille_n;
            }
            ++i;
            break;
        default:
            return 0;
        }
    }
    return h.morceau_etat == MORCEAU_FINI ? 0 : 1;
}

static void redirige(void) {
    struct url suite;
    if (++h.redirections > 5 || !url_lit(h.location, &page.url, &suite)) {
        fin(PAGE_ERREUR, h.redirections > 5 ? "Trop de redirections." : "Redirection vers une adresse illisible.");
        return;
    }
    flux_ferme();
    free(page.corps);
    page.corps = 0;
    h.place = 0;
    page.url = suite;
    free(h.envoi);                              /* After a form sent: the page it leads to, by GET. */
    h.envoi = 0;
    demarre();
}

int http_avance(void) {
    static u8 lu[16384];
    if (page.etat != PAGE_EN_COURS) return page.etat;
    int st = flux_avance();
    if (st == FLUX_ERREUR) { fin(PAGE_ERREUR, flux_erreur()); return page.etat; }
    uint32_t now = reseau->ms();
    if (st == FLUX_PRET && h.envoye < h.longueur) {
        size_t n = flux_ecrit(h.requete + h.envoye, h.longueur - h.envoye);
        h.envoye += n;
        if (n) h.vu_ms = now;
    }
    for (int tour = 0; tour < 32 && page.etat == PAGE_EN_COURS; ++tour) {
        size_t n = flux_lit(lu, sizeof(lu));
        if (!n) break;
        h.vu_ms = now;
        size_t i = 0;
        while (!h.entete_fini && i < n) {
            if (h.entete_n + 1 >= sizeof(h.entete)) { fin(PAGE_ERREUR, "En-t\xeate de r\xe9ponse trop long."); return page.etat; }
            h.entete[h.entete_n++] = (char)lu[i++];
            if (h.entete_n >= 4 && !memcmp(h.entete + h.entete_n - 4, "\r\n\r\n", 4)) {
                h.entete_fini = 1;
                if (!lis_entete()) { fin(PAGE_ERREUR, "Le site n'a pas r\xe9pondu en HTTP."); return page.etat; }
                if (page.statut >= 300 && page.statut < 400 && h.location[0] && page.statut != 304) {
                    redirige();
                    return page.etat;
                }
                if (h.compresse) { fin(PAGE_ERREUR, "Le site a envoy\xe9 une page compress\xe9" "e, que la console ne lit pas."); return page.etat; }
                if (h.a_longueur && !h.longueur_annoncee && !h.morceaux) { fin(PAGE_PRETE, 0); return page.etat; }
            }
        }
        if (h.entete_fini && i < n) {
            int encore = corps(lu + i, n - i);
            if (encore < 0) {
                fin(page.taille ? PAGE_PRETE : PAGE_ERREUR, "Page trop grande : seul son d\xe9" "but est montr\xe9.");
                return page.etat;
            }
            if (!encore) { fin(PAGE_PRETE, 0); return page.etat; }
        }
    }
    st = flux_avance();
    if (st == FLUX_FINI) {
        if (!h.entete_fini) fin(PAGE_ERREUR, "Le site a ferm\xe9 sans r\xe9pondre.");
        else fin(PAGE_PRETE, 0);
    } else if (st == FLUX_ERREUR) {
        if (h.entete_fini && page.taille) fin(PAGE_PRETE, 0);         /* Cut at the end: what came is shown. */
        else fin(PAGE_ERREUR, flux_erreur());
    } else if (now - h.vu_ms > SILENCE_MS) {
        fin(PAGE_ERREUR, "Le site ne r\xe9pond plus.");
    }
    return page.etat;
}
