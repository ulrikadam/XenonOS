/* RADIO.XOA: the radios of the web (V1.88.0, the user's "dans l'onglet Multimédia il faut créer un lecteur de
 * radio via le web", then "annuaire plus la liste", 23 December 2026; docs/RADIO.md).
 *
 * Multimédia › Radio starts it. Its lists: "Ma liste", the stations of RADIOS.TXT beside it (one a line,
 * "Name | address", written on a PC); "France" and "Monde", the most listened to in the free directory
 * radio-browser.info; "Genres", the most listened to of a genre there. A station's sound comes over http or
 * https, MP3 (minimp3) or AAC and HE-AAC (faad2), PULSAR.XOA's decoders; the title being played (ICY) is
 * shown when the station gives it. The directory's list and the sound come at once, each through its own
 * connection (flux.c, flux2.c).
 *
 * B goes back to the menu and the sound goes on there (version 23); the guide button's panel then pauses it,
 * goes to the next or previous station of the list, or stops it. Nothing of a station or of the directory is
 * trusted: every length is checked, every loop ends. RADIO.SAV keeps the volume and the last station. */
#define XO_APP_NEEDS 14                         /* The Internet (14), the program's own sound (11), orders (12). */
#define XO_APP_FLOAT 1                          /* faad2, the bars. */
#include "xo_app.h"
#include "radio.h"
#include "../lecteur/lecteur.h"
#include "../lecteur/dessin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef RADIO_ANNUAIRE
#define RADIO_ANNUAIRE "all.api.radio-browser.info"     /* The PC's tests give another. */
#endif
#define LISTE_MOST 150u
#define ANNUAIRE_MOST (2u << 20)
#define COMP_BYTES (384u << 10)                 /* The station's sound, as it came, waiting to be decoded. */

static const struct xo_api *kernel;
void video_heap(void *base, size_t bytes);      /* VIDEO.XOA's small C library (its video.h brings its own letters). */

/* ---- what the shared C library, the connections and PULSAR.XOA's files need ---- */
uint32_t video_milliseconds(void) { return kernel ? kernel->uptime_ms() : 0; }

_Noreturn void video_fatal(const char *why) {
    if (kernel) {
        kernel->gfx_text(48, 48, 2, 0xffc04du, 0x070a14u, "RADIO.XOA S'EST ARRETE :");
        kernel->gfx_text(48, 96, 2, 0xffc04du, 0x070a14u, why);
        kernel->gfx_present();
        kernel->sleep_ms(4000);
    }
#if defined(__powerpc__) && defined(XO_APP_PROTECTED)
    xo_request(XO_REQUEST_EXIT, 1u, 0, 0, 0, 0, 0);
#endif
    for (;;) __builtin_trap();
}

uint32_t lecteur_get(uint32_t offset, void *out, uint32_t bytes) {   /* aac.c's MP4 boxes: never here. */
    (void)offset;
    (void)out;
    (void)bytes;
    return 0;
}

uint32_t radio_k_ouvre(const char *h, uint32_t p) { return kernel->net_open(h, p); }
uint32_t radio_k_etat(uint32_t c) { return kernel->net_state(c); }
uint32_t radio_k_envoie(uint32_t c, const void *o, uint32_t n) { return kernel->net_send(c, o, n); }
uint32_t radio_k_recoit(uint32_t c, void *o, uint32_t n) { return kernel->net_receive(c, o, n); }
void radio_k_ferme(uint32_t c) { kernel->net_close(c); }
uint32_t radio_k_alea(void *o, uint32_t n) { return kernel->net_random(o, n); }
uint32_t radio_k_heure(void) { return kernel->clock_utc(); }
uint32_t radio_k_fichier(const char *nom, uint32_t ou, void *o, uint32_t n) { return kernel->file_read(nom, ou, o, n); }
uint32_t radio_k_ms(void) { return kernel->uptime_ms(); }

/* ---- the stations ---- */
struct station {
    char nom[72];
    char url[420];
    char info[40];                              /* "MP3 · 128 kbps · FR" */
};
enum { L_MIENNE, L_FRANCE, L_MONDE, L_GENRES, L_ONGLETS, L_GENRE = L_ONGLETS };
static const char *const onglets[L_ONGLETS] = {"Ma liste", "France", "Monde", "Genres"};
static const char *const genres[][2] = {
    {"Pop", "pop"}, {"Rock", "rock"}, {"Jazz", "jazz"}, {"Classique", "classical"}, {"\xc9lectro", "electronic"},
    {"Rap et hip-hop", "hiphop"}, {"Info", "news"}, {"Ann\xe9" "es 80", "80s"}, {"Ann\xe9" "es 90", "90s"},
    {"D\xe9tente", "chillout"}, {"Dance", "dance"}, {"M\xe9tal", "metal"}, {"Reggae", "reggae"}, {"Blues", "blues"},
    {"Country", "country"}, {"Soul", "soul"}, {"Enfants", "kids"}, {"Musique de films", "soundtrack"}};
#define GENRES (sizeof(genres) / sizeof(genres[0]))

struct liste {
    struct station *s;
    u32 n;
    int lue;                                    /* 0 never asked, 1 asked, 2 come, -1 failed. */
    char erreur[160];
};
static struct liste listes[L_ONGLETS + 1];      /* The four tabs, then the genre opened. */
static u32 genre_choisi;

/* RADIOS.TXT: "Name | address" a line ('#': a remark; an address alone is its own name). */
static void lis_ma_liste(void) {
    static char texte[64u << 10];
    struct liste *l = &listes[L_MIENNE];
    /* V1.88.0: without the file (a key updated through the Internet, which never brings it: it is the user's),
     * the stations it starts with. */
    static const char depart[] =
        "France Inter | http://icecast.radiofrance.fr/franceinter-midfi.mp3\n"
        "franceinfo | http://icecast.radiofrance.fr/franceinfo-midfi.mp3\n"
        "France Culture | http://icecast.radiofrance.fr/franceculture-midfi.mp3\n"
        "France Musique | http://icecast.radiofrance.fr/francemusique-midfi.mp3\n"
        "FIP | http://icecast.radiofrance.fr/fip-midfi.mp3\n"
        "FIP (AAC haute qualite) | http://icecast.radiofrance.fr/fip-hifi.aac\n"
        "Mouv' | http://icecast.radiofrance.fr/mouv-midfi.mp3\n";
    u32 n = kernel->file_read("RADIOS.TXT", 0, texte, sizeof(texte) - 1u);
    if (!n) {
        n = sizeof(depart) - 1u;
        memcpy(texte, depart, n);
    }
    texte[n] = 0;
    l->n = 0;
    l->lue = 2;
    for (char *ligne = texte; *ligne && l->n < LISTE_MOST;) {
        char *fin = ligne;
        while (*fin && *fin != '\n') ++fin;
        char garde = *fin;
        *fin = 0;
        char *barre = strchr(ligne, '|');
        char *adresse = barre ? barre + 1 : ligne;
        while (*adresse == ' ' || *adresse == '\t') ++adresse;
        size_t an = strlen(adresse);
        while (an && (adresse[an - 1] == '\r' || adresse[an - 1] == ' ' || adresse[an - 1] == '\t')) adresse[--an] = 0;
        if (*ligne != '#' && (!strncasecmp(adresse, "http://", 7) || !strncasecmp(adresse, "https://", 8))) {
            struct station *s = &l->s[l->n++];
            size_t nn = barre ? (size_t)(barre - ligne) : an;
            while (nn && (ligne[nn - 1] == ' ' || ligne[nn - 1] == '\t')) --nn;
            radio_latin1(s->nom, sizeof(s->nom), barre ? ligne : adresse, nn);
            radio_copie(s->url, sizeof(s->url), adresse);
            radio_copie(s->info, sizeof(s->info), "RADIOS.TXT");
        }
        *fin = garde;
        ligne = garde ? fin + 1 : fin;
    }
}

/* ---- the directory's answer (JSON): an array of objects; only a few of their fields are read ---- */
static const char *json_blanc(const char *p, const char *fin) {
    while (p < fin && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
    return p;
}

/* A string from p (at its '"'): written as UTF-8 into `to`; where it ends, or 0. */
static const char *json_chaine(const char *p, const char *fin, char *to, size_t room, size_t *ecrit) {
    size_t n = 0;
    if (p >= fin || *p != '"') return 0;
    for (++p; p < fin; ++p) {
        unsigned c = (unsigned char)*p;
        if (c == '"') {
            if (to && room) to[n < room ? n : room - 1] = 0;
            if (ecrit) *ecrit = n < room ? n : (room ? room - 1 : 0);
            return p + 1;
        }
        if (c == '\\') {
            if (++p >= fin) return 0;
            c = (unsigned char)*p;
            if (c == 'u') {
                unsigned code = 0;
                for (int k = 0; k < 4; ++k) {
                    if (++p >= fin) return 0;
                    unsigned h = (unsigned char)*p;
                    code = code * 16u + (h >= '0' && h <= '9' ? h - '0' : (h | 32u) >= 'a' && (h | 32u) <= 'f' ? (h | 32u) - 'a' + 10u : 0u);
                }
                char u8[3];
                size_t k = 0;
                if (code < 0x80u) u8[k++] = (char)code;
                else if (code < 0x800u) { u8[k++] = (char)(0xc0u | (code >> 6)); u8[k++] = (char)(0x80u | (code & 0x3fu)); }
                else { u8[k++] = (char)(0xe0u | (code >> 12)); u8[k++] = (char)(0x80u | ((code >> 6) & 0x3fu)); u8[k++] = (char)(0x80u | (code & 0x3fu)); }
                for (size_t i = 0; i < k; ++i) if (to && n + 1 < room) to[n++] = u8[i];
                continue;
            }
            c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' || c == 'f' ? ' ' : c;
        }
        if (to && n + 1 < room) to[n++] = (char)c;
    }
    return 0;
}

/* A value skipped (string, number, true, false, null, array, object): where it ends, or 0. */
static const char *json_saute(const char *p, const char *fin, int profondeur) {
    p = json_blanc(p, fin);
    if (p >= fin || profondeur > 16) return 0;
    if (*p == '"') return json_chaine(p, fin, 0, 0, 0);
    if (*p == '{' || *p == '[') {
        char ferme = *p == '{' ? '}' : ']';
        p = json_blanc(p + 1, fin);
        if (p < fin && *p == ferme) return p + 1;
        for (;;) {
            if (ferme == '}') {
                p = json_chaine(json_blanc(p, fin), fin, 0, 0, 0);
                if (!p) return 0;
                p = json_blanc(p, fin);
                if (p >= fin || *p != ':') return 0;
                ++p;
            }
            p = json_saute(p, fin, profondeur + 1);
            if (!p) return 0;
            p = json_blanc(p, fin);
            if (p < fin && *p == ',') { ++p; continue; }
            if (p < fin && *p == ferme) return p + 1;
            return 0;
        }
    }
    while (p < fin && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r') ++p;
    return p;
}

static int codec_lu(const char *codec) {
    return !strcasecmp(codec, "MP3") || !strcasecmp(codec, "AAC") || !strcasecmp(codec, "AAC+");
}

/* The directory's answer made a list: stations of MP3 or AAC, not HLS, with an address. */
static void liste_de_json(struct liste *l, const char *texte, size_t taille) {
    const char *p = json_blanc(texte, texte + taille), *fin = texte + taille;
    l->n = 0;
    if (p >= fin || *p != '[') {
        radio_copie(l->erreur, sizeof(l->erreur), "L'annuaire a r\xe9pondu autre chose qu'une liste.");
        l->lue = -1;
        return;
    }
    p = json_blanc(p + 1, fin);
    while (p < fin && *p == '{' && l->n < LISTE_MOST) {
        char nom[200] = "", url[600] = "", codec[16] = "", pays[8] = "", cle[24], nombre[16];
        u32 kbps = 0, hls = 0;
        size_t nom_n = 0;
        p = json_blanc(p + 1, fin);
        while (p < fin && *p == '"') {
            p = json_chaine(p, fin, cle, sizeof(cle), 0);
            if (!p) goto abime;
            p = json_blanc(p, fin);
            if (p >= fin || *p != ':') goto abime;
            p = json_blanc(p + 1, fin);
            if (!strcmp(cle, "name")) p = json_chaine(p, fin, nom, sizeof(nom), &nom_n);
            else if (!strcmp(cle, "url_resolved")) p = json_chaine(p, fin, url, sizeof(url), 0);
            else if (!strcmp(cle, "codec")) p = json_chaine(p, fin, codec, sizeof(codec), 0);
            else if (!strcmp(cle, "countrycode")) p = json_chaine(p, fin, pays, sizeof(pays), 0);
            else if (!strcmp(cle, "bitrate") || !strcmp(cle, "hls")) {
                const char *q = json_saute(p, fin, 0);
                if (!q) goto abime;
                size_t k = (size_t)(q - p) < sizeof(nombre) - 1u ? (size_t)(q - p) : sizeof(nombre) - 1u;
                memcpy(nombre, p, k);
                nombre[k] = 0;
                u32 v = (u32)strtoul(nombre, 0, 10);
                if (cle[0] == 'b') kbps = v; else hls = v;
                p = q;
            } else {
                p = json_saute(p, fin, 0);
            }
            if (!p) goto abime;
            p = json_blanc(p, fin);
            if (p < fin && *p == ',') p = json_blanc(p + 1, fin);
        }
        if (p >= fin || *p != '}') goto abime;
        p = json_blanc(p + 1, fin);
        if (p < fin && *p == ',') p = json_blanc(p + 1, fin);
        size_t un = strlen(url);
        if (hls || !codec_lu(codec) || un >= sizeof(l->s[0].url) || (strncasecmp(url, "http://", 7) && strncasecmp(url, "https://", 8)))
            continue;
        struct station *s = &l->s[l->n++];
        radio_latin1(s->nom, sizeof(s->nom), nom, nom_n);
        if (!s->nom[0]) radio_copie(s->nom, sizeof(s->nom), "Sans nom");
        radio_copie(s->url, sizeof(s->url), url);
        if (kbps && kbps < 2000u) snprintf(s->info, sizeof(s->info), "%s \xb7 %u kbps%s%s", codec, (unsigned)kbps, pays[0] ? " \xb7 " : "", pays);
        else snprintf(s->info, sizeof(s->info), "%s%s%s", codec, pays[0] ? " \xb7 " : "", pays);
    }
    l->lue = 2;
    if (!l->n) radio_copie(l->erreur, sizeof(l->erreur), "Aucune station lisible ici.");
    return;
abime:
    l->lue = l->n ? 2 : -1;
    if (!l->n) radio_copie(l->erreur, sizeof(l->erreur), "La r\xe9ponse de l'annuaire est abim\xe9" "e.");
}

/* ---- the directory ---- */
static u8 *reponse;
static size_t reponse_n;
static int reponse_trop;
static int liste_demandee = -1;                 /* Which list the directory is answering. */

static void annuaire_corps(const u8 *o, size_t n) {
    if (reponse_trop || reponse_n + n + 1u > ANNUAIRE_MOST) { reponse_trop = 1; return; }
    memcpy(reponse + reponse_n, o, n);
    reponse_n += n;
}

static void demande_liste(int quelle) {
    char adresse[300];
    if (quelle == L_FRANCE)
        snprintf(adresse, sizeof(adresse), "https://" RADIO_ANNUAIRE "/json/stations/search?countrycode=FR&hidebroken=true&order=clickcount&reverse=true&limit=200");
    else if (quelle == L_MONDE)
        snprintf(adresse, sizeof(adresse), "https://" RADIO_ANNUAIRE "/json/stations/search?hidebroken=true&order=clickcount&reverse=true&limit=200");
    else if (quelle == L_GENRE)
        snprintf(adresse, sizeof(adresse), "https://" RADIO_ANNUAIRE "/json/stations/search?tag=%s&hidebroken=true&order=clickcount&reverse=true&limit=200",
                 genres[genre_choisi][1]);
    else return;
    reponse_n = 0;
    reponse_trop = 0;
    listes[quelle].lue = 1;
    listes[quelle].n = 0;
    listes[quelle].erreur[0] = 0;
    liste_demandee = quelle;
    rh_commence(HTTP_LISTE, adresse, 0, annuaire_corps, 0);
}

/* 1 when a list has just come (or failed). */
static int annuaire_tour(void) {
    if (liste_demandee < 0) return 0;
    rh_tour(HTTP_LISTE);
    struct liste *l = &listes[liste_demandee];
    if (rh_etat(HTTP_LISTE) == H_ERREUR) {
        radio_copie(l->erreur, sizeof(l->erreur), rh_erreur(HTTP_LISTE));
        l->lue = -1;
    } else if (rh_etat(HTTP_LISTE) == H_FINI) {
        rh_ferme(HTTP_LISTE);
        if (reponse_trop) {
            radio_copie(l->erreur, sizeof(l->erreur), "La r\xe9ponse de l'annuaire est trop longue.");
            l->lue = -1;
        } else {
            reponse[reponse_n] = 0;
            liste_de_json(l, (const char *)reponse, reponse_n);
        }
    } else {
        return 0;
    }
    liste_demandee = -1;
    return 1;
}

/* ---- the station's sound ---- */
enum { S_ARRET, S_CONNEXION, S_MEMOIRE, S_ECOUTE, S_PAUSE, S_ERREUR };
enum { C_INCONNU, C_MP3, C_AAC };
static u8 *comp;                                /* COMP_BYTES: what came, from comp_debut to comp_fin. */
static size_t comp_debut, comp_fin;
static int etat = S_ARRET, codec, aac_pret, liste_lue_son;
static u32 debit_vu;                            /* Bytes a second the station sends (from its first seconds). */
static u32 depuis_ms, essais, reprise_ms;
static char probleme[200];
static struct station ecoutee;                  /* The station played. */
static struct station *jouees;                  /* LISTE_MOST: the list it was chosen in (next, previous). */
static u32 jouees_n, jouee;
static u8 liste_texte[16384];                   /* A playlist (.m3u, .pls), read whole. */
static size_t liste_texte_n;
static int dans_liste;                          /* The body is a playlist. */

static size_t comp_place(void) {
    if (comp_debut > COMP_BYTES / 2u) {         /* What was decoded is let go: the rest at the start. */
        memmove(comp, comp + comp_debut, comp_fin - comp_debut);
        comp_fin -= comp_debut;
        comp_debut = 0;
    }
    return COMP_BYTES - comp_fin;
}

static void son_corps(const u8 *o, size_t n) {
    if (!liste_lue_son) {                       /* The head is read: sound, or a playlist (it may come whole now). */
        liste_lue_son = 1;
        dans_liste = rh_est_liste(HTTP_SON);
    }
    if (dans_liste) {
        size_t k = sizeof(liste_texte) - 1u - liste_texte_n < n ? sizeof(liste_texte) - 1u - liste_texte_n : n;
        memcpy(liste_texte + liste_texte_n, o, k);
        liste_texte_n += k;
        return;
    }
    size_t libre = comp_place();
    if (n > libre) n = libre;
    memcpy(comp + comp_fin, o, n);
    comp_fin += n;
}

static size_t son_place(void) { return dans_liste ? sizeof(liste_texte) - 1u - liste_texte_n : comp_place(); }

static void son_arrete(void) {
    rh_ferme(HTTP_SON);
    comp_debut = comp_fin = 0;
    aac_pret = 0;
    codec = C_INCONNU;
}

static void son_commence(const char *adresse) {
    son_arrete();
    dans_liste = 0;
    liste_texte_n = 0;
    liste_lue_son = 0;
    debit_vu = 0;
    probleme[0] = 0;
    etat = S_CONNEXION;
    depuis_ms = kernel->uptime_ms();
    mp3_restart();
    if (!rh_commence(HTTP_SON, adresse, 1, son_corps, son_place)) {
        radio_copie(probleme, sizeof(probleme), rh_erreur(HTTP_SON));
        etat = S_ERREUR;
    }
}

static void ecoute(const struct station *s, const struct liste *l, u32 place) {
    ecoutee = *s;
    if (l && l->n && jouees) {
        memcpy(jouees, l->s, l->n * sizeof(struct station));
        jouees_n = l->n;
        jouee = place;
    }
    essais = 0;
    son_commence(s->url);
}

static void station_voisine(int pas) {
    if (!jouees_n) return;
    jouee = (jouee + jouees_n + (u32)(pas < 0 ? -1 : 1)) % jouees_n;
    ecoutee = jouees[jouee];
    essais = 0;
    son_commence(ecoutee.url);
}

/* A playlist's first address (.m3u: its first line that is one; .pls: File1=). */
static int adresse_de_liste(char *dans, size_t place) {
    liste_texte[liste_texte_n] = 0;
    if (strstr((const char *)liste_texte, "#EXT-X-")) return -1;              /* HLS: not read here. */
    for (char *p = (char *)liste_texte; *p;) {
        char *fin = p;
        while (*fin && *fin != '\n' && *fin != '\r') ++fin;
        char garde = *fin;
        *fin = 0;
        char *a = p;
        if (!strncasecmp(a, "File", 4)) { char *eq = strchr(a, '='); if (eq) a = eq + 1; }
        while (*a == ' ') ++a;
        if (!strncasecmp(a, "http://", 7) || !strncasecmp(a, "https://", 8)) {
            radio_copie(dans, place, a);
            return 1;
        }
        *fin = garde;
        p = garde ? fin + 1 : fin;
    }
    return 0;
}

/* The decoder chosen from the kind the station says, else from its first bytes. */
static void choisit_codec(void) {
    if (strstr(rh_type(HTTP_SON), "aac") || strstr(rh_type(HTTP_SON), "mp4a")) { codec = C_AAC; return; }
    if (strstr(rh_type(HTTP_SON), "mpeg") || strstr(rh_type(HTTP_SON), "mp3")) { codec = C_MP3; return; }
    if (strstr(rh_type(HTTP_SON), "ogg") || strstr(rh_type(HTTP_SON), "opus") || strstr(rh_type(HTTP_SON), "flac")) {
        radio_copie(probleme, sizeof(probleme), "Cette station envoie de l'Ogg, de l'Opus ou du FLAC : la radio lit le MP3 et l'AAC.");
        return;
    }
    if (comp_fin - comp_debut < 4096u) return;  /* Its first bytes, to look at. */
    const u8 *p = comp + comp_debut;
    for (size_t i = 0; i + 1 < comp_fin - comp_debut && i < 4096u; ++i) {
        if (p[i] == 0xffu && (p[i + 1] & 0xf6u) == 0xf0u) { codec = C_AAC; return; }
        if (p[i] == 0xffu && (p[i + 1] & 0xe0u) == 0xe0u) { codec = C_MP3; return; }
    }
    codec = C_MP3;
}

static u32 rate_vu = 44100;
static short stereo[XO_PCM_MOST * 2u];
static short mono_pcm[MP3_MOST_SAMPLES * 2u];
static u32 a_jouer, joue;                       /* Frames of stereo[]: decoded, given to the kernel. */
static u32 volume = 8;
static const u32 gain[11] = {0, 655, 1638, 3277, 5243, 7864, 11141, 15073, 19661, 25559, 32768};

/* One frame decoded into stereo[]: its frames (0: more of the station is needed). */
static u32 decode(void) {
    size_t dispo = comp_fin - comp_debut;
    const u8 *p = comp + comp_debut;
    if (codec == C_MP3) {
        if (dispo < 2048u) return 0;
        struct mp3_frame fr;
        int n = mp3_decode(p, (int)(dispo > 65536u ? 65536u : dispo), mono_pcm, &fr);
        if (fr.bytes <= 0) {
            if (dispo > 32768u) comp_debut += 1;    /* Nothing found in that much: past its first byte. */
            return 0;
        }
        comp_debut += (size_t)fr.bytes;
        if (n <= 0 || fr.rate <= 0) return 0;
        rate_vu = (u32)fr.rate;
        u32 frames = (u32)n > XO_PCM_MOST ? XO_PCM_MOST : (u32)n;
        for (u32 i = 0; i < frames; ++i) {
            stereo[i * 2u] = mono_pcm[fr.channels > 1 ? i * 2u : i];
            stereo[i * 2u + 1u] = mono_pcm[fr.channels > 1 ? i * 2u + 1u : i];
        }
        return frames;
    }
    if (codec != C_AAC) return 0;
    size_t i = 0;                               /* The next frame's start. */
    while (i + 7u <= dispo && !(p[i] == 0xffu && (p[i + 1] & 0xf6u) == 0xf0u)) ++i;
    comp_debut += i;
    p += i;
    dispo -= i;
    if (dispo < 7u) return 0;
    u32 taille = ((u32)(p[3] & 3u) << 11) | ((u32)p[4] << 3) | (p[5] >> 5);
    if (taille < 7u || taille > 8192u) { comp_debut += 1; return 0; }
    if (dispo < taille + 7u) return 0;          /* The whole frame, and the next one's start. */
    if (p[taille] != 0xffu || (p[taille + 1u] & 0xf6u) != 0xf0u) { comp_debut += 1; return 0; }
    if (!aac_pret) {
        struct aac_about about;
        u32 saut = 0;
        if (aac_open_adts(p, (u32)dispo, &about, &saut) < 0) {
            radio_copie(probleme, sizeof(probleme), "Le son AAC de cette station n'est pas lisible.");
            return 0;
        }
        aac_pret = 1;
        comp_debut += saut;
        return 0;
    }
    u32 frames = 0, rate = 0;
    int pris = aac_decode_adts(p, taille, stereo, XO_PCM_MOST, &frames, &rate);
    comp_debut += pris > 0 ? taille : 1u;
    if (rate) rate_vu = rate;
    return frames;
}

static void adoucit(u32 frames) {
    u32 g = gain[volume > 10u ? 10u : volume];
    if (g == 32768u) return;
    for (u32 i = 0; i < frames * 2u; ++i) stereo[i] = (short)(((int)stereo[i] * (int)g) >> 15);
}

/* The sound's turn: what came read, decoded, given to the kernel. */
static void son_tour(void) {
    if (etat == S_ARRET || etat == S_PAUSE || etat == S_ERREUR) return;
    rh_tour(HTTP_SON);
    int se = rh_etat(HTTP_SON);
    if ((se == H_CORPS || se == H_FINI) && !liste_lue_son) {
        liste_lue_son = 1;
        dans_liste = rh_est_liste(HTTP_SON);
    }
    u32 now = kernel->uptime_ms();
    if (dans_liste && (se == H_FINI || se == H_ERREUR || liste_texte_n >= sizeof(liste_texte) - 1u)) {
        char suite[sizeof(ecoutee.url)];
        int lu = adresse_de_liste(suite, sizeof(suite));
        if (lu < 0 || !lu || ++essais > 3) {
            radio_copie(probleme, sizeof(probleme), lu < 0 ? "Cette station est en HLS : la radio ne le lit pas encore." : "La liste de cette station est vide.");
            son_arrete();
            etat = S_ERREUR;
            return;
        }
        son_commence(suite);
        return;
    }
    if (se == H_ERREUR || (se == H_FINI && comp_fin == comp_debut)) {
        /* Cut: tried again three times, two seconds apart. */
        if (se == H_ERREUR) radio_copie(probleme, sizeof(probleme), rh_erreur(HTTP_SON));
        else radio_copie(probleme, sizeof(probleme), "La station a coup\xe9 le son.");
        int fermee = radio_ferme(probleme);
        if (!fermee && essais < 3u && etat != S_CONNEXION) {
            if (!reprise_ms) reprise_ms = now;
            if (now - reprise_ms >= 2000u) {
                ++essais;
                reprise_ms = 0;
                char garde[sizeof(probleme)];
                radio_copie(garde, sizeof(garde), probleme);
                son_commence(ecoutee.url);
                radio_copie(probleme, sizeof(probleme), garde);
            }
            return;
        }
        son_arrete();
        etat = S_ERREUR;
        return;
    }
    if (dans_liste || se != H_CORPS) {
        if (se == H_FINI && comp_fin > comp_debut) {} else return;
    }
    if (codec == C_INCONNU) {
        choisit_codec();
        if (probleme[0] && codec == C_INCONNU) { son_arrete(); etat = S_ERREUR; return; }
        if (codec == C_INCONNU) return;
    }
    if (etat == S_CONNEXION) { etat = S_MEMOIRE; depuis_ms = now; }
    if (!debit_vu && now - depuis_ms >= 2000u && rh_recu(HTTP_SON)) debit_vu = (u32)(rh_recu(HTTP_SON) * 1000u / (now - depuis_ms + 1u));
    if (etat == S_MEMOIRE) {
        /* Three seconds of the station kept before it is heard: the Wi-Fi's pauses go by unheard. */
        size_t voulu = debit_vu ? (size_t)debit_vu * 3u : 48000u;
        if (voulu > COMP_BYTES / 2u) voulu = COMP_BYTES / 2u;
        if (comp_fin - comp_debut < voulu && se == H_CORPS) return;
        etat = S_ECOUTE;
        essais = 0;
    }
    for (u32 tour = 0; tour < 24u; ++tour) {
        if (joue < a_jouer) {
            joue += kernel->sound_pcm(stereo + joue * 2u, a_jouer - joue, rate_vu, 2);
            if (joue < a_jouer) return;             /* The kernel's queue is full. */
            continue;
        }
        a_jouer = decode();
        joue = 0;
        if (!a_jouer) {
            if (probleme[0] && codec == C_AAC && !aac_pret) { son_arrete(); etat = S_ERREUR; return; }
            if (comp_fin - comp_debut < 2048u && !kernel->sound_waiting() && se == H_CORPS) {
                etat = S_MEMOIRE;                   /* Nothing left: kept again before it is heard. */
                depuis_ms = now;
            }
            return;
        }
        adoucit(a_jouer);
        spectre_pousse(stereo, a_jouer);
    }
}

static void son_pause(void) {
    if (etat == S_PAUSE || etat == S_ERREUR || etat == S_ARRET) {
        if (ecoutee.url[0]) { essais = 0; son_commence(ecoutee.url); }
        return;
    }
    son_arrete();
    a_jouer = joue = 0;
    kernel->sound_pcm(0, 0, rate_vu, 2);
    etat = S_PAUSE;
}

/* ---- what is kept: the volume and the last station (RADIO.SAV) ---- */
struct garde { char marque[4]; u8 volume, onglet, libre[2]; char nom[72]; char url[400]; };
_Static_assert(sizeof(struct garde) <= 496u, "the save holds it");

static void lis_garde(u32 *onglet) {
    struct garde g;
    memset(&g, 0, sizeof(g));
    if (kernel->save_read(&g, sizeof(g)) < sizeof(g) || memcmp(g.marque, "RAD1", 4)) return;
    volume = g.volume <= 10u ? g.volume : 8u;
    *onglet = g.onglet < L_ONGLETS ? g.onglet : L_MIENNE;
    g.nom[sizeof(g.nom) - 1] = 0;
    g.url[sizeof(g.url) - 1] = 0;
    radio_copie(ecoutee.nom, sizeof(ecoutee.nom), g.nom);
    radio_copie(ecoutee.url, sizeof(ecoutee.url), g.url);
}

static void ecrit_garde(u32 onglet) {
    struct garde g;
    memset(&g, 0, sizeof(g));
    memcpy(g.marque, "RAD1", 4);
    g.volume = (u8)volume;
    g.onglet = (u8)onglet;
    radio_copie(g.nom, sizeof(g.nom), ecoutee.nom);
    radio_copie(g.url, sizeof(g.url), ecoutee.url);
    kernel->save_write(&g, sizeof(g));
}

/* ---- the screen (PULSAR.XOA's colours and letters) ---- */
#define FOND_HAUT 0x131a33u
#define FOND_BAS 0x070a14u
#define LUEUR 0x3a2f8au
#define BLANC 0xeef1f8u
#define DOUX 0xc3cce0u
#define TERNE 0x7f8ab0u
#define VERT 0x5dcaa5u
#define VIOLET 0x7f77ddu
#define PISTE 0x262e4au
#define PASTILLE 0x9fe1cbu
#define ENCRE 0x10152au
#define AMBRE 0xffc04du
#define BOUTON_A 0x639922u
#define BOUTON_B 0xe24b4au
#define BOUTON_X 0x3b7dd8u
#define GRIS 0x3a4160u
#define CARTE 0x1a2242u
#define MARGE 64
#define DROITE (1280 - MARGE)
#define LISTE_X MARGE
#define LISTE_W 640
#define LISTE_Y 132
#define LIGNE_H 46
#define LIGNES 10
#define CARTE_X 744
#define CARTE_W (DROITE - CARTE_X)
#define CARTE_Y 132
#define CARTE_H 470
#define BARRES_Y 400
#define BARRES_H 120
#define AIDE_Y 650
#define BARS 24u
#define DOT " \xb7 "

static u32 onglet = L_MIENNE, choix[L_ONGLETS + 1], haut[L_ONGLETS + 1];
static int dans_genre;                          /* Genres: a genre's stations shown. */
static struct { float shown[BARS]; u32 last; } bars;
static int internet_ferme;

static void blit(u32 x, u32 y, u32 w, u32 h, const u32 *rgb) { kernel->gfx_blit(x, y, w, h, rgb); }
static void present(void) { kernel->gfx_present(); }

static int aide_disque(int x, int y, const char *lettre, u32 fond, const char *quoi) {
    const struct police *p = police(POLICE_PETIT);
    int r = px(12);
    dessin_disque(x + r, y + r, r, fond, 255);
    dessin_texte(p, x + r - (int)dessin_largeur(p, lettre) / 2, y + r - (int)p->height / 2, lettre, 0xffffffu, 255);
    return x + 2 * r + px(8) + (int)dessin_texte(p, x + 2 * r + px(8), y + r - (int)p->height / 2, quoi, TERNE, 255) + px(24);
}

static int aide_pilule(int x, int y, const char *etiquette, const char *quoi) {
    const struct police *p = police(POLICE_PETIT);
    int h = px(24), w = (int)dessin_largeur(p, etiquette) + px(16);
    dessin_arrondi(x, y, w, h, h / 2, GRIS, 255);
    dessin_texte(p, x + px(8), y + (h - (int)p->height) / 2, etiquette, BLANC, 255);
    return x + w + px(8) + (int)dessin_texte(p, x + w + px(8), y + (h - (int)p->height) / 2, quoi, TERNE, 255) + px(24);
}

/* What does not move: the background, the name, the help. Kept as the background. */
static void ecran_fond(void) {
    const struct police *petit = police(POLICE_PETIT);
    dessin_fond(FOND_HAUT, FOND_BAS, LUEUR, px(CARTE_X + CARTE_W / 2), px(300), px(620));
    dessin_picto(picto_set(PICTOS_PETITS), PICTO_NOTE, px(MARGE), px(30), VERT, 255);
    dessin_texte(petit, px(MARGE) + px(30), px(30), "Radio" DOT "radio-browser.info et RADIOS.TXT", TERNE, 255);
    int x = px(MARGE), y = px(AIDE_Y);
    x = aide_disque(x, y, "A", BOUTON_A, "\xc9" "couter");
    x = aide_disque(x, y, "X", BOUTON_X, "Pause");
    x = aide_disque(x, y, "B", BOUTON_B, kernel->version >= 23u ? "Menu" : "Quitter");
    x = aide_pilule(x, y, "LB  RB", "Liste");
    x = aide_pilule(x, y, "LT  RT", "Volume");
    memcpy(toile.fond, toile.points, toile.width * toile.height * 4u);
}

static void ecran_onglets(void) {
    const struct police *petit = police(POLICE_PETIT);
    int x = px(MARGE), y = px(78), h = px(34), top = y;
    dessin_efface(x, top, px(DROITE) - x, h);
    for (u32 i = 0; i < L_ONGLETS; ++i) {
        int w = (int)dessin_largeur(petit, onglets[i]) + px(34);
        int on = i == onglet;
        dessin_arrondi(x, y, w, h, h / 2, on ? PASTILLE : GRIS, on ? 255 : 200);
        dessin_texte(petit, x + px(17), y + (h - (int)petit->height) / 2, onglets[i], on ? ENCRE : DOUX, 255);
        x += w + px(10);
    }
    dessin_envoie(px(MARGE), top, px(DROITE) - px(MARGE), h);
}

/* The list shown: the tab's, or a genre's. */
static u32 vue(void) { return onglet == L_GENRES && dans_genre ? (u32)L_GENRE : onglet; }
static u32 lignes_de(u32 v) { return v == L_GENRES ? (u32)GENRES : v == L_GENRE ? listes[v].n + 1u : listes[v].n; }

static void ecran_liste(void) {
    const struct police *petit = police(POLICE_PETIT), *texte = police(POLICE_TEXTE);
    int x = px(LISTE_X), y0 = px(LISTE_Y), w = px(LISTE_W), lh = px(LIGNE_H);
    dessin_efface(x - px(4), y0 - px(4), w + px(8), lh * LIGNES + px(8));
    u32 v = vue(), n = lignes_de(v);
    struct liste *l = &listes[v];
    const char *vide = 0;
    if (v != L_GENRES && v != L_GENRE && l->lue == 1) vide = "Chargement de l'annuaire...";
    else if (v == L_GENRE && l->lue == 1) vide = "Chargement du genre...";
    else if (v != L_GENRES && l->lue == -1) vide = l->erreur;
    else if (v == L_MIENNE && !n) vide = "RADIOS.TXT est vide : ajoutez-y vos stations sur le PC (Nom | adresse).";
    else if ((v == L_FRANCE || v == L_MONDE) && l->lue == 2 && !n) vide = l->erreur[0] ? l->erreur : "Aucune station lisible ici.";
    if (internet_ferme && v != L_MIENNE && v != L_GENRES)
        vide = kernel->version >= 23u ? "Internet est ferm\xe9 : A pour l'ouvrir." : "Internet est ferm\xe9 : ouvrez-le dans R\xe9glages, R\xe9seau.";
    if (vide && (v != L_GENRE || l->lue != 2)) {
        dessin_texte_coupe(texte, x + px(8), y0 + px(16), vide, (u32)(w - px(16)), v == L_MIENNE && !n ? DOUX : AMBRE, 255);
        if (v == L_GENRE) dessin_texte_coupe(petit, x + px(8), y0 + px(16) + (int)texte->height + px(10), "B : retour aux genres", (u32)w, TERNE, 255);
        dessin_envoie(x - px(4), y0 - px(4), w + px(8), lh * LIGNES + px(8));
        return;
    }
    u32 c = choix[v], top = haut[v];
    if (c >= n) c = choix[v] = n ? n - 1u : 0;
    if (c < top) top = c;
    if (c >= top + LIGNES) top = c - LIGNES + 1u;
    haut[v] = top;
    for (u32 i = top; i < n && i < top + LIGNES; ++i) {
        int y = y0 + (int)(i - top) * lh;
        if (i == c) dessin_arrondi(x, y, w, lh - px(4), px(12), 0x2a3466u, 255);
        const char *nom, *info = 0;
        if (v == L_GENRES) nom = genres[i][0];
        else if (v == L_GENRE && i == 0) { nom = "\xab Retour aux genres"; info = genres[genre_choisi][0]; }
        else {
            const struct station *s = &l->s[v == L_GENRE ? i - 1u : i];
            nom = s->nom;
            info = s->info;
        }
        int joue_ici = etat != S_ARRET && v != L_GENRES && !(v == L_GENRE && i == 0)
                     && !strcmp(l->s[v == L_GENRE ? i - 1u : i].url, ecoutee.url);
        if (joue_ici) dessin_picto(picto_set(PICTOS_PETITS), PICTO_VOLUME, x + px(10), y + (lh - px(4) - (int)picto_set(PICTOS_PETITS)->size) / 2, VERT, 255);
        int tx = x + px(joue_ici ? 38 : 14);
        u32 room = (u32)(w - (tx - x) - px(12));
        if (info) {
            u32 iw = dessin_largeur(petit, info);
            if (iw > room / 2u) iw = room / 2u;
            dessin_texte_coupe(petit, x + w - px(12) - (int)iw, y + (lh - px(4) - (int)petit->height) / 2, info, iw, TERNE, 255);
            room -= iw + (u32)px(14);
        }
        dessin_texte_coupe(texte, tx, y + (lh - px(4) - (int)texte->height) / 2, nom, room, i == c ? BLANC : DOUX, 255);
    }
    if (n > LIGNES) {                           /* Where in the list: a thin bar on the right. */
        int bh = lh * LIGNES * (int)LIGNES / (int)n, by = y0 + (lh * LIGNES - bh) * (int)top / (int)(n - LIGNES);
        dessin_arrondi(x + w + px(2), by, px(3), bh, px(1), TERNE, 160);
    }
    dessin_envoie(x - px(4), y0 - px(4), w + px(8), lh * LIGNES + px(8));
}

static const char *dit_etat(void) {
    switch (etat) {
    case S_CONNEXION: return "Connexion...";
    case S_MEMOIRE: return "Mise en m\xe9moire...";
    case S_ECOUTE: return "En \xe9" "coute";
    case S_PAUSE: return "En pause" DOT "X pour reprendre";
    case S_ERREUR: return "Arr\xea" "t\xe9" "e";
    default: return "Choisissez une station";
    }
}

static void ecran_carte(void) {
    const struct police *petit = police(POLICE_PETIT), *texte = police(POLICE_TEXTE), *grand = police(POLICE_GRAND);
    int x = px(CARTE_X), y = px(CARTE_Y), w = px(CARTE_W), h = px(BARRES_Y) - y - px(14), pad = px(28);
    dessin_efface(x, y, w, h);
    dessin_arrondi(x, y, w, px(CARTE_H), px(22), CARTE, 225);
    u32 room = (u32)(w - 2 * pad);
    int ty = y + pad;
    dessin_texte(petit, x + pad, ty, dit_etat(), etat == S_ECOUTE ? VERT : etat == S_ERREUR ? AMBRE : DOUX, 255);
    ty += (int)petit->height + px(14);
    const char *nom = ecoutee.nom[0] ? ecoutee.nom : "Radio";
    const struct police *np = dessin_largeur(grand, nom) <= room ? grand : texte;
    dessin_texte_coupe(np, x + pad, ty, nom, room, BLANC, 255);
    ty += (int)np->height + px(10);
    if (etat == S_ERREUR && probleme[0]) {
        dessin_texte_coupe(petit, x + pad, ty, probleme, room, AMBRE, 255);
        ty += (int)petit->height + px(6);
    } else if (rh_titre(HTTP_SON)[0] && etat != S_ARRET) {
        dessin_texte_coupe(texte, x + pad, ty, rh_titre(HTTP_SON), room, DOUX, 255);
        ty += (int)texte->height + px(6);
    }
    if (etat == S_ECOUTE || etat == S_MEMOIRE) {
        char pastille[48];
        snprintf(pastille, sizeof(pastille), "%s", codec == C_AAC ? "AAC" : codec == C_MP3 ? "MP3" : "...");
        if (debit_vu) snprintf(pastille + strlen(pastille), sizeof(pastille) - strlen(pastille), DOT "%u kbps", (unsigned)(debit_vu * 8u / 1000u));
        int pw = (int)dessin_largeur(petit, pastille) + px(28), ph = px(28);
        dessin_arrondi(x + pad, ty + px(6), pw, ph, ph / 2, PASTILLE, 255);
        dessin_texte(petit, x + pad + px(14), ty + px(6) + (ph - (int)petit->height) / 2, pastille, ENCRE, 255);
    }
    dessin_envoie(x, y, w, h);
}

static void ecran_volume(void) {
    int step = px(12), bw = px(7), bh = px(18), right = px(DROITE) - px(28), cy = px(CARTE_Y + CARTE_H) - px(36);
    int x0 = right - 10 * step + (step - bw), top = cy - px(16);
    const struct pictos *petits = picto_set(PICTOS_PETITS);
    dessin_efface(px(CARTE_X), top, px(CARTE_W), px(32));
    dessin_arrondi(px(CARTE_X), top - px(8), px(CARTE_W), px(48), 0, CARTE, 225);
    for (u32 i = 0; i < 10u; ++i)
        dessin_arrondi(x0 + (int)i * step, cy - bh / 2, bw, bh, bw / 2, i < volume ? VERT : PISTE, 255);
    dessin_picto(petits, PICTO_VOLUME, x0 - (int)petits->size - px(10), cy - (int)petits->size / 2, DOUX, 255);
    if (codec == C_AAC && (etat == S_ECOUTE || etat == S_MEMOIRE))     /* faad2's notice (the GPL's section 2c). */
        dessin_texte(police(POLICE_PETIT), px(CARTE_X) + px(28), cy - (int)police(POLICE_PETIT)->height / 2,
                     "Code from FAAD2 is copyright (c) Nero AG", 0x5d6787u, 255);
    dessin_envoie(px(CARTE_X), top - px(8), px(CARTE_W), px(48));
}

static void ecran_barres(u32 now) {
    float level[BARS];
    u32 dt = bars.last ? now - bars.last : 33u;
    bars.last = now;
    if (dt > 200u) dt = 200u;
    u32 waiting = rate_vu / 1000u * kernel->sound_waiting() + (a_jouer - joue);
    u32 pushed = spectre_compte(), heard = pushed > waiting ? pushed - waiting : 0;
    if (etat == S_ECOUTE) spectre_mesure(heard, rate_vu, level, BARS);
    else for (u32 i = 0; i < BARS; ++i) level[i] = 0.0f;
    int x = px(CARTE_X) + px(28), w = px(CARTE_W) - px(56), y = px(BARRES_Y), h = px(BARRES_H), gap = px(6);
    int bw = (w - (int)(BARS - 1u) * gap) / (int)BARS, left = x + (w - (bw * (int)BARS + gap * (int)(BARS - 1u))) / 2;
    dessin_efface(x, y, w, h);
    dessin_rect(x, y, w, h, CARTE, 225);
    for (u32 i = 0; i < BARS; ++i) {
        float fall = bars.shown[i] - 0.0016f * (float)dt;
        bars.shown[i] = level[i] > fall ? level[i] : fall > 0.0f ? fall : 0.0f;
        int bh = (int)(bars.shown[i] * (float)(h - px(8))) + px(4), bx = left + (int)i * (bw + gap);
        dessin_arrondi(bx, y + h - bh, bw, bh, bw / 2 < bh / 2 ? bw / 2 : bh / 2, dessin_melange(VERT, VIOLET, i * 256u / (BARS - 1u)), 235);
    }
    dessin_envoie(x, y, w, h);
}

static void ecran_tout(u32 now) {
    ecran_fond();
    ecran_onglets();
    ecran_liste();
    ecran_carte();
    ecran_barres(now);
    ecran_volume();
    dessin_envoie(0, 0, (int)toile.width, (int)toile.height);
    dessin_montre();
}

/* ---- the pad ---- */
#define PAD_LT 0x10000u
#define PAD_RT 0x20000u
static u32 appuis(u32 *tenus) {
    struct xo_pad_state p;
    kernel->pad(&p);
    u32 maintenant = p.buttons;
    if (p.lt > 170u) maintenant |= PAD_LT;
    if (p.rt > 170u) maintenant |= PAD_RT;
    if (p.lt > 64u && (*tenus & PAD_LT)) maintenant |= PAD_LT;
    if (p.rt > 64u && (*tenus & PAD_RT)) maintenant |= PAD_RT;
    u32 neufs = maintenant & ~*tenus;
    *tenus = maintenant;
    return neufs;
}

/* A list asked of the directory when it is shown and was never asked (or failed and is asked again). */
static void liste_voulue(u32 v, int encore) {
    if (v == L_MIENNE || v == L_GENRES) return;
    if (listes[v].lue == 1 || (listes[v].lue == 2 && !encore)) return;
    if (listes[v].lue == -1 && !encore) return;
    if (liste_demandee >= 0) {                  /* One at a time: the one shown wins. */
        listes[liste_demandee].lue = 0;
        rh_ferme(HTTP_LISTE);
        liste_demandee = -1;
    }
    demande_liste((int)v);
}

static u32 radio(const struct xo_api *given) {
    kernel = given;
    dessin_blit = blit;
    dessin_present = present;
    toile.width = kernel->width;
    toile.height = kernel->height;
    toile.grand = toile.height >= 1000u;
    kernel->gfx_start(FOND_BAS);
    void *memoire = 0;
    u32 pret = 64u << 20;
    while (!memoire && pret >= (24u << 20)) {
        memoire = kernel->memory_take(pret);
        if (!memoire) pret -= 8u << 20;
    }
    if (!memoire) {
        u32 tenus = 0xffffffffu;
        kernel->gfx_text(48, 48, 2, AMBRE, FOND_BAS, "PAS ASSEZ DE MEMOIRE LIBRE : FERME LES AUTRES PROGRAMMES.");
        kernel->gfx_text(48, 96, 2, TERNE, FOND_BAS, "B : RETOUR");
        kernel->gfx_present();
        while (!(appuis(&tenus) & XO_PAD_B)) kernel->sleep_ms(20);
        return 0;
    }
    video_heap(memoire, pret);
    toile.points = malloc(toile.width * toile.height * 4u);
    toile.fond = malloc(toile.width * toile.height * 4u);
    comp = malloc(COMP_BYTES);
    reponse = malloc(ANNUAIRE_MOST);
    jouees = malloc(LISTE_MOST * sizeof(struct station));
    for (u32 i = 0; i <= L_ONGLETS; ++i) {
        listes[i].s = malloc(LISTE_MOST * sizeof(struct station));
        listes[i].n = 0;
        listes[i].lue = 0;
    }
    if (!toile.points || !toile.fond || !comp || !reponse || !jouees || !listes[L_ONGLETS].s) return 0;
    spectre_debut();
    lis_ma_liste();
    lis_garde(&onglet);
    if (onglet == L_MIENNE && !listes[L_MIENNE].n) onglet = L_FRANCE;
    if (ecoutee.url[0]) {                       /* The last station: chosen again in its list when it is there. */
        for (u32 i = 0; i < listes[L_MIENNE].n; ++i) if (!strcmp(listes[L_MIENNE].s[i].url, ecoutee.url)) choix[L_MIENNE] = i;
    }
    liste_voulue(onglet == L_MIENNE ? L_FRANCE : onglet, 0);
    u32 tenus = 0xffffffffu, derriere = 0, now = kernel->uptime_ms(), dessin_ms = 0;
    int carte_vue = -1;
    char titre_vu[160] = "";
    ecran_tout(now);
    for (;;) {
        u32 ordres = kernel->orders(), ordre = ordres & 0xffu, appuye = 0;
        int liste_change = 0, carte_change = 0, volume_change = 0, tout = 0;
        if (ordres & XO_ORDER_BEHIND) {
            derriere = 1;
            tenus = 0xffffffffu;
        } else {
            tout = (int)derriere;
            derriere = 0;
            appuye = appuis(&tenus);
        }
        if (ordre == XO_ORDER_PAUSE) son_pause();
        else if (ordre == XO_ORDER_NEXT) station_voisine(1);
        else if (ordre == XO_ORDER_PREVIOUS) station_voisine(-1);
        u32 v = vue(), n = lignes_de(v);
        if (appuye & XO_PAD_B) {
            if (onglet == L_GENRES && dans_genre) {
                dans_genre = 0;
                liste_change = 1;
            } else if ((etat == S_ECOUTE || etat == S_MEMOIRE || etat == S_CONNEXION) && kernel->version >= 23u && kernel->program_behind()) {
                ecrit_garde(onglet);
                tenus = 0xffffffffu;
            } else {
                ecrit_garde(onglet);
                son_arrete();
                rh_ferme(HTTP_LISTE);
                kernel->sound_pcm(0, 0, rate_vu, 2);
                return 0;
            }
        }
        if (appuye & (XO_PAD_LB | XO_PAD_RB)) {
            onglet = (onglet + (appuye & XO_PAD_RB ? 1u : L_ONGLETS - 1u)) % L_ONGLETS;
            dans_genre = 0;
            liste_voulue(vue(), 0);
            tout = 1;
        }
        if ((appuye & XO_PAD_DOWN) && n && choix[v] + 1u < n) { ++choix[v]; liste_change = 1; }
        if ((appuye & XO_PAD_UP) && choix[v]) { --choix[v]; liste_change = 1; }
        if ((appuye & XO_PAD_RIGHT) && n) { choix[v] = choix[v] + LIGNES < n ? choix[v] + LIGNES : n - 1u; liste_change = 1; }
        if (appuye & XO_PAD_LEFT) { choix[v] = choix[v] > LIGNES ? choix[v] - LIGNES : 0; liste_change = 1; }
        if ((appuye & PAD_RT) && volume < 10u) { ++volume; volume_change = 1; }
        if ((appuye & PAD_LT) && volume) { --volume; volume_change = 1; }
        if (appuye & XO_PAD_X) son_pause();
        if (appuye & XO_PAD_A) {
            if (internet_ferme && v != L_MIENNE && v != L_GENRES && kernel->version >= 23u) {
                if (kernel->net_ask_open()) {
                    internet_ferme = 0;
                    liste_voulue(v, 1);
                    liste_change = 1;
                }
            } else if (v == L_GENRES) {
                genre_choisi = choix[v];
                dans_genre = 1;
                choix[L_GENRE] = haut[L_GENRE] = 0;
                listes[L_GENRE].lue = 0;
                liste_voulue(L_GENRE, 1);
                liste_change = 1;
            } else if (v == L_GENRE && choix[v] == 0) {
                dans_genre = 0;
                liste_change = 1;
            } else if (listes[v].lue == -1) {
                liste_voulue(v, 1);                 /* Asked again. */
                liste_change = 1;
            } else if (n) {
                u32 i = v == L_GENRE ? choix[v] - 1u : choix[v];
                if (i < listes[v].n) {
                    if (!strcmp(listes[v].s[i].url, ecoutee.url) && (etat == S_ECOUTE || etat == S_MEMOIRE)) son_pause();
                    else ecoute(&listes[v].s[i], &listes[v], i);
                    liste_change = 1;
                }
            }
        }
        if (annuaire_tour()) {
            int ferme = radio_ferme(rh_erreur(HTTP_LISTE));
            if (ferme) internet_ferme = 1;
            liste_change = 1;
        }
        int avant = etat;
        son_tour();
        if (etat == S_ERREUR && radio_ferme(probleme)) internet_ferme = 1;
        if (etat != avant) { carte_change = 1; liste_change = 1; }
        if (rh_titre_neuf(HTTP_SON)) carte_change = 1;
        if (derriere) {                         /* Nothing drawn behind the menu. */
            if (etat != S_ECOUTE || joue < a_jouer) kernel->sleep_ms(etat == S_ECOUTE ? 6u : 30u);
            continue;
        }
        now = kernel->uptime_ms();
        if (tout) {
            ecran_tout(now);
            carte_vue = etat;
            radio_copie(titre_vu, sizeof(titre_vu), rh_titre(HTTP_SON));
            dessin_ms = now;
        } else {
            int montre = 0;
            if (liste_change) { ecran_liste(); montre = 1; }
            if (carte_change || carte_vue != etat || strcmp(titre_vu, rh_titre(HTTP_SON)) || (etat == S_MEMOIRE && now - dessin_ms > 500u)) {
                ecran_carte();
                ecran_volume();
                carte_vue = etat;
                radio_copie(titre_vu, sizeof(titre_vu), rh_titre(HTTP_SON));
                dessin_ms = now;
                montre = 1;
            } else if (volume_change) { ecran_volume(); montre = 1; }
            if (now - bars.last >= 33u) { ecran_barres(now); montre = 1; }
            if (montre) dessin_montre();
        }
        if (etat != S_ECOUTE || joue < a_jouer) kernel->sleep_ms(4);
    }
}

#ifndef __powerpc__
/* The PC's tests: what the screen says (dessin.c), and the state of the sound. */
uint32_t radio_textes(char *out, uint32_t bytes) { return lecteur_test_textes(out, bytes); }
uint32_t radio_etat(void) { return (uint32_t)etat | (uint32_t)codec << 8; }
#endif

XO_APP(radio);
