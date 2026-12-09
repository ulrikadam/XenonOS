/* BOUSSOLE.XOA (NAVIGUE.XOA until V1.22.0: the user's name for it), XenonOS's light web browser
 * (V1.21.0, docs/NAVIGATEUR.md).
 * It shows the text and the links of web pages, in http and https (TLS by
 * BearSSL, the certificates checked against CACERT.PEM beside it), without
 * styles or scripts. The Internet must have been opened from the pad
 * (Réseau, « Ouvrir Internet »): the kernel lends it connections (services
 * version 14). Y types an address or words to look for, LB/RB go from link
 * to link, A opens one, B goes back, the cross scrolls. A program without
 * rights, as every other.
 *
 * V1.22.0: the page set as it asks (centred, hidden parts left out), its
 * PNG and JPEG pictures fetched once the text is shown, its forms filled
 * in and sent (A on a field opens the keyboard, A on a button sends), its
 * links to a place of the page, and the mouse (it points, the left button
 * opens or chooses, the right one goes back, the wheel scrolls). */
#define XO_APP_FLOAT 1                          /* The shared C library's mathematics. */
#define XO_APP_NEEDS 14                         /* The Internet: XenonOS V1.21.0 and later. */
#include "xo_app.h"
#include "navigue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct xo_api *xo;

/* ---- what the shared C library and drawing need (apps/video) ---- */
uint32_t video_milliseconds(void) { return xo ? xo->uptime_ms() : 0; }

_Noreturn void video_fatal(const char *why) {
    if (xo) {
        xo->gfx_end();
        xo->clear();
        xo->color(XO_COLOR_RED);
        xo->puts("BOUSSOLE.XOA S'EST ARRETE : ");
        xo->puts(why);
        xo->puts("\n");
        xo->sleep_ms(4000);
    }
#if defined(__powerpc__) && defined(XO_APP_PROTECTED)
    xo_request(XO_REQUEST_EXIT, 1u, 0, 0, 0, 0, 0);
#endif
    for (;;) __builtin_trap();
}

/* ---- the kernel's services, for the other files ---- */
static uint32_t k_ouvre(const char *h, uint32_t p) { return xo->net_open(h, p); }
static uint32_t k_etat(uint32_t c) { return xo->net_state(c); }
static uint32_t k_envoie(uint32_t c, const void *o, uint32_t n) { return xo->net_send(c, o, n); }
static uint32_t k_recoit(uint32_t c, void *o, uint32_t n) { return xo->net_receive(c, o, n); }
static void k_ferme(uint32_t c) { xo->net_close(c); }
static uint32_t k_alea(void *o, uint32_t n) { return xo->net_random(o, n); }
static uint32_t k_heure(void) { return xo->clock_utc(); }
static uint32_t k_fichier(const char *nom, uint32_t ou, void *o, uint32_t n) { return xo->file_read(nom, ou, o, n); }
static uint32_t k_ms(void) { return xo->uptime_ms(); }
static const struct reseau services = {k_ouvre, k_etat, k_envoie, k_recoit, k_ferme, k_alea, k_heure, k_fichier, k_ms};
const struct reseau *reseau = &services;

const char *reseau_pourquoi(uint32_t etat) {
    switch (etat) {
    case NET_FERME: return "Internet est ferm\xe9 : ouvrez-le \xe0 la manette (R\xe9seau, \xab Ouvrir Internet \xbb).";
    case NET_PAS_DE_CHEMIN: return "Pas de chemin vers Internet : la console n'a pas d'adresse de la box.";
    case NET_NOM_IMPOSSIBLE: return "Ce nom de site ne peut pas exister.";
    case NET_NOM_INCONNU: return "Ce site n'existe pas (le serveur de noms ne le conna\xeet pas).";
    case NET_PAS_D_ADRESSE: return "Ce site n'a pas d'adresse publique joignable.";
    case NET_NOM_ECHOUE: return "Le serveur de noms de la box ne r\xe9pond pas.";
    case NET_REFUS: return "Le site refuse la connexion.";
    case NET_SILENCE: return "Le site ne r\xe9pond pas.";
    case NET_COUPE: return "La connexion a \xe9t\xe9 coup\xe9" "e.";
    default: return "La connexion n'a pas pu se faire.";
    }
}

/* ---- the screen ---- */
#define FOND 0x0f121cu
#define BANDE 0x1b2032u
#define TEXTE 0xe6e9f2u
#define DOUX 0x9aa3b8u
#define ACCENT 0x7c8cffu
#define CHOISI 0x2c3566u
#define ROUGE 0xff7b7bu
#define BOITE 0x262c44u

static int px(int design) { return toile.height >= 1000u ? design * 3 / 2 : design; }
static int echelle(void) { return toile.height >= 1000u ? 3 : 2; }
static int haut(void) { return px(78); }
static int bas(void) { return px(46); }
static int marge(void) { return px(44); }

static void montre(void) {
    xo->gfx_blit(0, 0, toile.width, toile.height, toile.points);
    xo->gfx_present();
}

/* ---- the pad ---- */
#define BOUTON_LT 0x00010000u
#define BOUTON_RT 0x00020000u
static u32 tenus = 0xffffffffu;

static u32 appuis(int *stick) {
    struct xo_pad_state p;
    u32 maintenant = 0;
    *stick = 0;
    if (xo->pad(&p)) {
        maintenant = p.buttons & 0xffffu;
        if (p.lt > 128u) maintenant |= BOUTON_LT;
        if (p.rt > 128u) maintenant |= BOUTON_RT;
        *stick = (int)(short)(p.ly & 0xffffu);       /* Two's complement on 16 bits: up is more. */
    }
    u32 nouveaux = maintenant & ~tenus;
    tenus = maintenant;
    return nouveaux;
}

/* ---- the mouse (V1.22.0) ---- */
#define SOURIS_GAUCHE 1u
#define SOURIS_DROITE 2u
static struct { int la, x, y; u32 tenus; } souris;

/* Its new presses; *bouge when the pointer moved, *roue the wheel's notches (up: more). */
static u32 souris_lit(int *bouge, int *roue) {
    struct xo_app_mouse m;
    memset(&m, 0, sizeof(m));
    *bouge = *roue = 0;
    if (!xo->mouse(&m)) { souris.la = 0; return 0; }
    int x = (int)m.x, y = (int)m.y;
    if (x >= (int)toile.width) x = (int)toile.width - 1;
    if (y >= (int)toile.height) y = (int)toile.height - 1;
    if (!souris.la) { souris.la = 1; souris.tenus = m.buttons; *bouge = 1; }
    if (x != souris.x || y != souris.y) *bouge = 1;
    souris.x = x;
    souris.y = y;
    *roue = m.wheel;
    u32 nouveaux = m.buttons & ~souris.tenus;
    souris.tenus = m.buttons;
    return nouveaux;
}

/* ---- the browser's state ---- */
#define HISTOIRE 24
static struct {
    struct document *doc;
    int defile, choisi;                         /* Scrolled to (points); the target chosen, -1 none. */
    char adresse[URL_CHEMIN + URL_HOTE];        /* What the top shows. */
    char barre[300];                            /* What the bottom says. */
    int erreur_page, accueil;
    char histoire[HISTOIRE][URL_CHEMIN + URL_HOTE];
    int histoire_defile[HISTOIRE];
    int histoire_n;
    int charge_defile;                          /* Where to go once the page is laid out (back). */
    int attendue;                               /* A page asked for, not shown yet (even one refused at once). */
    char fragment[128];                         /* V1.22.0: the place of the page asked for ("#..."). */
    uint32_t vu_ms;
} nav;

/* V1.22.0: the page's text kept, to be laid out again when a picture's size is known; its pictures. */
#define IMAGES_PAGE 40
#define IMAGES_MEMOIRE (40u << 20)
enum { IMAGE_ATTEND, IMAGE_DEMANDEE, IMAGE_MONTREE, IMAGE_NON };
static struct {
    u8 *source;
    size_t source_n;
    char jeu[24];
    int texte;
    int nombre, en_cours, a_refaire, faites;
    u8 etat[IMAGES_PAGE];
    struct taille_image tailles[IMAGES_PAGE];
    uint32_t *points[IMAGES_PAGE];
    size_t memoire;
    uint32_t refait_ms;
} im = {.en_cours = -1};

/* V1.22.0: what was typed in a page's fields, by target. */
#define SAISIES 32
static struct { int cible; char texte[URL_CHEMIN]; } saisies[SAISIES];
static int saisies_n;

static const char *saisie(int c) {
    for (int i = 0; i < saisies_n; ++i)
        if (saisies[i].cible == c) return saisies[i].texte;
    return 0;
}

static void saisie_mets(int c, const char *t) {
    int i = 0;
    while (i < saisies_n && saisies[i].cible != c) ++i;
    if (i == saisies_n) {
        if (saisies_n == SAISIES) return;
        ++saisies_n;
    }
    saisies[i].cible = c;
    snprintf(saisies[i].texte, sizeof(saisies[i].texte), "%s", t);
}

static int largeur_page(void) { return (int)toile.width - 2 * marge(); }
static int hauteur_vue(void) { return (int)toile.height - haut() - bas(); }

static void oublie_images(void) {
    if (im.en_cours >= 0) http_arrete();
    for (int i = 0; i < im.nombre; ++i) free(im.points[i]);
    free(im.source);
    memset(&im, 0, sizeof(im));
    im.en_cours = -1;
    saisies_n = 0;
}

static void montre_document(struct document *d) {
    document_libere(nav.doc);
    nav.doc = d;
    nav.choisi = -1;
    nav.defile = 0;
}

static void document_de(const char *html) {
    oublie_images();
    montre_document(html_lit((const u8 *)html, strlen(html), "utf-8", 0, largeur_page(), echelle(), 0, 0));
}

static void accueil(void) {
    char html[3200];
    int certs = flux_certificats();
    char etat_certs[200];
    if (certs < 0) snprintf(etat_certs, sizeof(etat_certs), "Pas de fichier CACERT.PEM : seules les pages <b>http://</b> s'ouvrent (voir docs/NAVIGATEUR.md).");
    else snprintf(etat_certs, sizeof(etat_certs), "Certificats : %d autorit&eacute;s lues dans CACERT.PEM.", certs);
    snprintf(html, sizeof(html),
             "<title>Accueil</title><h1>Boussole</h1>"
             "<p>Le navigateur l&eacute;ger de XenonOS : le texte, les images PNG et JPEG, les liens et les formulaires "
             "des pages, sans scripts.</p>"
             "<p><b>Y</b> : une adresse ou une recherche &middot; <b>LB / RB</b> : lien pr&eacute;c&eacute;dent, suivant &middot; "
             "<b>A</b> : ouvrir &middot; <b>B</b> : retour &middot; <b>X</b> : recharger &middot; croix et stick : d&eacute;filer "
             "&middot; <b>START</b> : accueil &middot; <b>BACK</b> : quitter &middot; la souris : montrer, cliquer, "
             "la molette</p>"
             "<h2>Pour commencer</h2><ul>"
             "<li><a href=\"https://lite.duckduckgo.com/lite/\">DuckDuckGo Lite</a> : chercher sur le Web</li>"
             "<li><a href=\"https://fr.m.wikipedia.org/wiki/Wikip%%C3%%A9dia:Accueil_principal\">Wikip&eacute;dia</a></li>"
             "<li><a href=\"https://text.npr.org/\">NPR</a> : les nouvelles, en texte</li>"
             "<li><a href=\"https://lite.cnn.com/\">CNN Lite</a></li>"
             "<li><a href=\"https://news.ycombinator.com/\">Hacker News</a></li>"
             "<li><a href=\"http://info.cern.ch/hypertext/WWW/TheProject.html\">Le premier site du Web</a> (CERN, 1991, en http)</li>"
             "<li><a href=\"https://github.com/ulrikadam/XenonOS\">XenonOS sur GitHub</a></li>"
             "</ul><p>%s</p><p>Internet doit &ecirc;tre ouvert &agrave; la manette : R&eacute;seau, &laquo; Ouvrir Internet &raquo;.</p>",
             etat_certs);
    document_de(html);
    strcpy(nav.adresse, "Accueil");
    nav.accueil = 1;
    nav.erreur_page = 0;
}

static void erreur_page(const char *pourquoi, const char *adresse) {
    char html[1200], sur[600];
    size_t n = 0;
    for (const char *a = adresse; *a && n + 6 < sizeof(sur); ++a) {         /* The address, as text. */
        if (*a == '<') { memcpy(sur + n, "&lt;", 4); n += 4; }
        else if (*a == '&') { memcpy(sur + n, "&amp;", 5); n += 5; }
        else sur[n++] = *a;
    }
    sur[n] = 0;
    snprintf(html, sizeof(html), "<title>Erreur</title><h1>La page ne s'ouvre pas</h1><p>%s</p><p><small>%s</small></p>"
             "<p>B : revenir &middot; X : essayer encore</p>", pourquoi, sur);
    document_de(html);
    nav.erreur_page = 1;
}

/* The place of the page named after '#' in `adresse`, kept for when it is shown. */
static void garde_fragment(const char *adresse) {
    const char *f = adresse ? strchr(adresse, '#') : 0;
    snprintf(nav.fragment, sizeof(nav.fragment), "%s", f ? f + 1 : "");
}

static void va_avec(const struct url *u, int garde, const char *envoi) {
    if (garde && !nav.erreur_page && nav.histoire_n < HISTOIRE) {
        if (nav.accueil) strcpy(nav.histoire[nav.histoire_n], "");
        else strcpy(nav.histoire[nav.histoire_n], nav.adresse);
        nav.histoire_defile[nav.histoire_n] = nav.defile;
        ++nav.histoire_n;
    } else if (garde && nav.histoire_n == HISTOIRE) {
        memmove(nav.histoire[0], nav.histoire[1], sizeof(nav.histoire[0]) * (HISTOIRE - 1));
        memmove(nav.histoire_defile, nav.histoire_defile + 1, sizeof(int) * (HISTOIRE - 1));
        strcpy(nav.histoire[HISTOIRE - 1], nav.accueil ? "" : nav.adresse);
        nav.histoire_defile[HISTOIRE - 1] = nav.defile;
    }
    url_texte(u, nav.adresse, sizeof(nav.adresse));
    nav.accueil = 0;
    nav.charge_defile = 0;
    nav.attendue = 1;
    im.en_cours = -1;                           /* A picture being fetched is given up. */
    http_commence_avec(u, envoi, 0);
    snprintf(nav.barre, sizeof(nav.barre), "Connexion \xe0 %s...", u->hote);
}

static void va(const struct url *u, int garde) { va_avec(u, garde, 0); }

static void va_texte(const char *adresse, int garde) {
    struct url u;
    if (!url_lit(adresse, 0, &u)) {
        snprintf(nav.barre, sizeof(nav.barre), "Adresse illisible.");
        return;
    }
    garde_fragment(adresse);
    va(&u, garde);
}

static void retour(void) {
    if (nav.attendue && page.etat == PAGE_EN_COURS) {
        http_arrete();
        snprintf(nav.barre, sizeof(nav.barre), "Arr\xea" "t\xe9.");
        return;
    }
    if (!nav.histoire_n) { accueil(); return; }
    --nav.histoire_n;
    int defile = nav.histoire_defile[nav.histoire_n];
    if (!nav.histoire[nav.histoire_n][0]) { accueil(); nav.defile = defile; return; }
    va_texte(nav.histoire[nav.histoire_n], 0);
    nav.fragment[0] = 0;
    nav.charge_defile = defile;
}

/* The page at the place `nom` names; 1 when it is there. */
static int va_a_l_ancre(const char *nom) {
    int ligne = document_ancre(nav.doc, nom);
    if (ligne < 0 || ligne >= (int)nav.doc->lignes_nombre) return 0;
    nav.defile = nav.doc->lignes[ligne].y - px(10);
    if (nav.defile < 0) nav.defile = 0;
    return 1;
}

static void page_arrivee(void) {
    if (page.etat == PAGE_ERREUR) {
        erreur_page(page.erreur, nav.adresse);
        snprintf(nav.barre, sizeof(nav.barre), "Erreur.");
        return;
    }
    url_texte(&page.url, nav.adresse, sizeof(nav.adresse));
    int html = !page.type[0] || strstr(page.type, "html") != 0;
    int texte = strstr(page.type, "text/plain") != 0;
    if (!html && !texte) {
        char dit[200];
        snprintf(dit, sizeof(dit), "Ce contenu (%s) n'est pas montr\xe9 par le navigateur.", page.type);
        erreur_page(dit, nav.adresse);
        return;
    }
    oublie_images();
    im.source = page.corps;                     /* Kept for the page's pictures (laid out again). */
    im.source_n = page.taille;
    page.corps = 0;
    snprintf(im.jeu, sizeof(im.jeu), "%s", page.jeu);
    im.texte = texte;
    montre_document(html_lit(im.source, im.source_n, im.jeu, texte, largeur_page(), echelle(), 0, 0));
    im.nombre = nav.doc && nav.doc->images_nombre < IMAGES_PAGE ? (int)nav.doc->images_nombre
              : nav.doc ? IMAGES_PAGE : 0;
    nav.erreur_page = 0;
    nav.defile = nav.charge_defile;
    if (nav.fragment[0] && nav.doc) va_a_l_ancre(nav.fragment);
    uint32_t ms = reseau->ms() - page.debut_ms;
    snprintf(nav.barre, sizeof(nav.barre), "%u Ko en %u,%u s%s%s", (unsigned)((page.taille + 1023) / 1024),
             (unsigned)(ms / 1000u), (unsigned)(ms % 1000u / 100u), page.statut >= 400 ? " \xb7 erreur du site " : "",
             page.statut >= 400 ? (page.statut == 404 ? "(404 : page introuvable)" : "") : "");
    if (page.erreur[0]) snprintf(nav.barre, sizeof(nav.barre), "%s", page.erreur);
    http_arrete();
}

/* ---- the pictures, fetched one after the other once the page is shown (V1.22.0) ---- */
static void remet_en_page(void) {
    if (!im.source || !nav.doc) return;
    struct document *d = html_lit(im.source, im.source_n, im.jeu, im.texte, largeur_page(), echelle(), im.tailles,
                                  (size_t)im.nombre);
    if (!d) return;
    for (size_t i = 0; i < d->cibles_nombre && i < nav.doc->cibles_nombre; ++i)
        d->cibles[i].coche = nav.doc->cibles[i].coche;  /* The boxes ticked stay so. */
    int choisi = nav.choisi < (int)d->cibles_nombre ? nav.choisi : -1, defile = nav.defile;
    document_libere(nav.doc);
    nav.doc = d;
    nav.choisi = choisi;
    nav.defile = defile;
    im.a_refaire = 0;
    im.refait_ms = reseau->ms();
}

static void image_arrivee(int k, const u8 *octets, size_t taille) {
    int w = 0, h = 0;
    const struct image_page *ip = &nav.doc->images[k];
    uint32_t *p = octets ? image_lit(octets, taille, ip->largeur, ip->hauteur, echelle(), largeur_page(), &w, &h) : 0;
    if (p && im.memoire + (size_t)w * (size_t)h * 4u > IMAGES_MEMOIRE) { free(p); p = 0; }
    im.points[k] = p;
    im.etat[k] = p ? IMAGE_MONTREE : IMAGE_NON;
    im.tailles[k].largeur = p ? w : -1;
    im.tailles[k].hauteur = p ? h : -1;
    if (p) im.memoire += (size_t)w * (size_t)h * 4u;
    ++im.faites;
    /* The page is laid out again when the picture's place was not known, or it is not shown after all. */
    if (!p || ip->largeur <= 0 || ip->hauteur <= 0) im.a_refaire = 1;
}

/* One step of the pictures' fetching: 1 when something changed on the screen. */
static int images_avance(void) {
    if (!nav.doc || nav.attendue) return 0;
    if (im.en_cours >= 0) {
        int etat = http_avance();
        if (etat == PAGE_EN_COURS) return 0;
        int bon = etat == PAGE_PRETE && page.statut == 200;
        image_arrivee(im.en_cours, bon ? page.corps : 0, page.taille);
        http_arrete();
        im.en_cours = -1;
        return 1;
    }
    for (int k = 0; k < im.nombre; ++k) {
        if (im.etat[k] != IMAGE_ATTEND) continue;
        const char *a = nav.doc->images[k].adresse;
        if (!strncmp(a, "data:", 5)) {
            size_t n = 0;
            u8 *o = image_donnees(a, &n);
            image_arrivee(k, o, n);
            free(o);
            return 1;
        }
        struct url u, base;
        if (nav.accueil || !url_lit(nav.adresse, 0, &base) || !url_lit(a, &base, &u)) {
            image_arrivee(k, 0, 0);
            return 1;
        }
        im.etat[k] = IMAGE_DEMANDEE;
        im.en_cours = k;
        http_commence_avec(&u, 0, 1);
        return 0;
    }
    return 0;
}

/* ---- what can be chosen: in the order of the page ---- */
static int premier_morceau(int lien) {
    for (size_t i = 0; nav.doc && i < nav.doc->nombre; ++i)
        if (nav.doc->morceaux[i].lien == lien) return (int)i;
    return -1;
}

static int y_du_morceau(int m) {
    const struct morceau *k = &nav.doc->morceaux[m];
    return nav.doc->lignes[k->ligne].y;
}

static void rends_visible(int lien) {
    int m = premier_morceau(lien);
    if (m < 0) return;
    int y = y_du_morceau(m), h = nav.doc->lignes[nav.doc->morceaux[m].ligne].hauteur, vue = hauteur_vue();
    if (y < nav.defile) nav.defile = y - px(20);
    else if (y + h > nav.defile + vue) nav.defile = y + h - vue + px(20);
    if (nav.defile < 0) nav.defile = 0;
}

/* What the bottom says of a target chosen. */
static void dit_cible(int c) {
    const struct cible *k = &nav.doc->cibles[c];
    switch (k->genre) {
    case CIBLE_LIEN: snprintf(nav.barre, sizeof(nav.barre), "%s", k->adresse ? k->adresse : ""); break;
    case CIBLE_ANCRE: snprintf(nav.barre, sizeof(nav.barre), "Plus loin dans la page (#%s)", k->adresse ? k->adresse : ""); break;
    case CIBLE_CHAMP: snprintf(nav.barre, sizeof(nav.barre), "Un champ : A pour \xe9" "crire dedans"); break;
    case CIBLE_BOUTON: snprintf(nav.barre, sizeof(nav.barre), "Un bouton : A pour envoyer le formulaire"); break;
    case CIBLE_CASE: snprintf(nav.barre, sizeof(nav.barre), "Une case : A pour la cocher ou la d\xe9" "cocher"); break;
    default: break;
    }
}

static void choisis(int c) {
    nav.choisi = c;
    dit_cible(c);
}

static void lien_suivant(int sens) {
    if (!nav.doc || !nav.doc->cibles_nombre) return;
    /* Targets in the order they are first seen. */
    int courant = nav.choisi >= 0 ? premier_morceau(nav.choisi) : -1, meilleur = -1;
    if (courant < 0) {
        /* From what is shown. */
        for (size_t i = 0; i < nav.doc->nombre; ++i) {
            const struct morceau *k = &nav.doc->morceaux[i];
            if (k->lien < 0 || premier_morceau(k->lien) != (int)i) continue;
            if (nav.doc->lignes[k->ligne].y >= nav.defile) { meilleur = k->lien; break; }
        }
    } else if (sens > 0) {
        for (size_t i = (size_t)courant + 1; i < nav.doc->nombre; ++i) {
            const struct morceau *k = &nav.doc->morceaux[i];
            if (k->lien >= 0 && k->lien != nav.choisi && premier_morceau(k->lien) == (int)i) { meilleur = k->lien; break; }
        }
    } else {
        for (int i = courant - 1; i >= 0; --i) {
            const struct morceau *k = &nav.doc->morceaux[i];
            if (k->lien >= 0 && k->lien != nav.choisi && premier_morceau(k->lien) == i) { meilleur = k->lien; break; }
        }
    }
    if (meilleur < 0) return;
    choisis(meilleur);
    rends_visible(meilleur);
}

/* ---- forms (V1.22.0): the fields of a form, sent as the page asks ---- */
static size_t encode(char *out, size_t n, size_t place, const char *t) {
    static const char hex[] = "0123456789ABCDEF";
    for (; t && *t && n + 4 < place; ++t) {
        u8 c = (u8)*t;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
            c == '_' || c == '~')
            out[n++] = (char)c;
        else if (c == ' ')
            out[n++] = '+';
        else {
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 15u];
        }
    }
    out[n] = 0;
    return n;
}

static size_t ajoute(char *out, size_t n, size_t place, const char *nom, const char *valeur) {
    if (!nom || !nom[0] || n + 8 >= place) return n;
    if (n) out[n++] = '&';
    n = encode(out, n, place, nom);
    if (n + 2 < place) out[n++] = '=';
    out[n] = 0;
    return encode(out, n, place, valeur ? valeur : "");
}

/* Form `f` sent, with button `bouton` (-1: none, as when the keyboard's OK sends it). */
static void envoie_formulaire(int f, int bouton) {
    if (!nav.doc || f < 0 || f >= (int)nav.doc->formulaires_nombre) return;
    static char corps[16384];
    size_t n = 0;
    corps[0] = 0;
    for (size_t i = 0; i < nav.doc->cibles_nombre; ++i) {
        const struct cible *c = &nav.doc->cibles[i];
        if (c->formulaire != f) continue;
        if (c->genre == CIBLE_CACHEE) n = ajoute(corps, n, sizeof(corps), c->nom, c->valeur);
        else if (c->genre == CIBLE_CHAMP) {
            const char *s = saisie((int)i);
            n = ajoute(corps, n, sizeof(corps), c->nom, s ? s : c->valeur);
        } else if (c->genre == CIBLE_CASE && c->coche) n = ajoute(corps, n, sizeof(corps), c->nom, c->valeur);
        else if (c->genre == CIBLE_BOUTON && (int)i == bouton) n = ajoute(corps, n, sizeof(corps), c->nom, c->valeur);
    }
    struct url base, u;
    const struct formulaire *fo = &nav.doc->formulaires[f];
    if (nav.accueil || !url_lit(nav.adresse, 0, &base) || !url_lit(fo->action[0] ? fo->action : nav.adresse, &base, &u)) {
        snprintf(nav.barre, sizeof(nav.barre), "Ce formulaire ne m\xe8ne pas \xe0 une page web.");
        return;
    }
    nav.fragment[0] = 0;
    if (fo->post) {
        va_avec(&u, 1, corps);
        return;
    }
    size_t q = strcspn(u.chemin, "?");
    if (q + 2 + n >= sizeof(u.chemin)) {
        snprintf(nav.barre, sizeof(nav.barre), "Ce formulaire est trop long pour une adresse.");
        return;
    }
    u.chemin[q] = '?';
    memcpy(u.chemin + q + 1, corps, n + 1);
    va(&u, 1);
}

/* The form's first button, the one Enter would press; -1 none. */
static int premier_bouton(int f) {
    for (size_t i = 0; i < nav.doc->cibles_nombre; ++i)
        if (nav.doc->cibles[i].formulaire == f && nav.doc->cibles[i].genre == CIBLE_BOUTON) return (int)i;
    return -1;
}

static int champs_du_formulaire(int f) {
    int n = 0;
    for (size_t i = 0; i < nav.doc->cibles_nombre; ++i)
        if (nav.doc->cibles[i].formulaire == f && nav.doc->cibles[i].genre == CIBLE_CHAMP) ++n;
    return n;
}

/* ---- the keyboard on the screen (Y, or A on a field) ---- */
#define TOUCHES_RANGEES 5
static const char *const rangees[TOUCHES_RANGEES] = {"1234567890-=", "azertyuiop/:", "qsdfghjklm.?", "wxcvbn,'_@&%", ""};
static const char *const speciales[] = {"MAJ", "Espace", "Effacer", ".com", ".fr", "https://", "OK"};
#define SPECIALES 7
static struct { int ouvert, rang, col, maj, champ; char texte[URL_CHEMIN]; size_t n; } clavier;

static int colonnes(int rang) { return rang == TOUCHES_RANGEES - 1 ? SPECIALES : (int)strlen(rangees[rang]); }

static void tape(const char *t) {
    for (; *t && clavier.n + 1 < sizeof(clavier.texte); ++t) clavier.texte[clavier.n++] = *t;
    clavier.texte[clavier.n] = 0;
}

static void ouvre_clavier(int champ, const char *texte) {
    clavier.ouvert = 1;
    clavier.champ = champ;
    clavier.rang = clavier.col = clavier.maj = 0;   /* Each time from the first key. */
    clavier.n = 0;
    clavier.texte[0] = 0;
    if (texte) tape(texte);
}

static void ouvre(int c) {
    if (!nav.doc || c < 0 || c >= (int)nav.doc->cibles_nombre) return;
    struct cible *k = &nav.doc->cibles[c];
    switch (k->genre) {
    case CIBLE_LIEN: {
        struct url u, base;
        if (nav.accueil || !url_lit(nav.adresse, 0, &base)) memset(&base, 0, sizeof(base));
        if (!url_lit(k->adresse, nav.accueil ? 0 : &base, &u)) {
            snprintf(nav.barre, sizeof(nav.barre), "Ce lien ne m\xe8ne pas \xe0 une page web.");
            return;
        }
        garde_fragment(k->adresse);
        va(&u, 1);
        return;
    }
    case CIBLE_ANCRE:
        if (!va_a_l_ancre(k->adresse)) snprintf(nav.barre, sizeof(nav.barre), "Cet endroit n'est pas dans la page.");
        return;
    case CIBLE_CHAMP: {
        const char *s = saisie(c);
        ouvre_clavier(c, s ? s : k->valeur);
        return;
    }
    case CIBLE_BOUTON:
        envoie_formulaire(k->formulaire, c);
        return;
    case CIBLE_CASE:
        if (k->radio) {                         /* One of the same name in the form. */
            for (size_t i = 0; i < nav.doc->cibles_nombre; ++i) {
                struct cible *o = &nav.doc->cibles[i];
                if (o->genre == CIBLE_CASE && o->radio && o->formulaire == k->formulaire && o->nom && k->nom
                    && !strcmp(o->nom, k->nom))
                    o->coche = 0;
            }
            k->coche = 1;
        } else {
            k->coche = (u8)!k->coche;
        }
        return;
    default:
        return;
    }
}

/* The keyboard's box and a key's place in it. */
static void clavier_boite(int *x, int *y, int *cw, int *ch) {
    int w = (int)toile.width;
    *cw = px(1000) < w - px(40) ? px(1000) : w - px(40);
    *ch = px(400);
    *x = (w - *cw) / 2;
    *y = (int)toile.height - bas() - *ch - px(16);
}

static void touche_place(int r, int c, int *kx, int *ky, int *kw, int *kh) {
    int x, y, cw, ch;
    clavier_boite(&x, &y, &cw, &ch);
    *kh = px(50);
    *kw = (cw - px(40)) / colonnes(r);
    *kx = x + px(20) + c * *kw;
    *ky = y + px(108) + r * *kh;
}

/* What the keyboard shows of what is typed: stars for a secret field. */
static void montre_tape(char *out, size_t place) {
    int secret = clavier.champ >= 0 && nav.doc && clavier.champ < (int)nav.doc->cibles_nombre
                 && nav.doc->cibles[clavier.champ].secret;
    size_t n = 0;
    for (size_t i = 0; i < clavier.n && n + 2 < place; ++i) out[n++] = secret ? '*' : clavier.texte[i];
    out[n++] = '_';
    out[n] = 0;
}

static void dessine_clavier(void) {
    const struct police *petit = &polices[POLICE_PETIT], *texte = &polices[POLICE_TEXTE];
    int x, y, cw, ch;
    clavier_boite(&x, &y, &cw, &ch);
    toile_arrondi(x, y, cw, ch, px(18), 0x161a2bu, 245);
    toile_texte(petit, x + px(24), y + px(14), clavier.champ >= 0 ? "Texte du champ" : "Adresse ou recherche", DOUX, 255);
    toile_arrondi(x + px(20), y + px(42), cw - px(40), px(48), px(10), FOND, 255);
    char montre_[URL_CHEMIN + 2];
    montre_tape(montre_, sizeof(montre_));
    size_t debut = 0;
    while (toile_largeur(texte, montre_ + debut) > (u32)(cw - px(70)) && montre_[debut]) ++debut;
    toile_texte(texte, x + px(32), y + px(50), montre_ + debut, TEXTE, 255);
    for (int r = 0; r < TOUCHES_RANGEES; ++r) {
        int n = colonnes(r);
        for (int c = 0; c < n; ++c) {
            int kx, ky, kw, kh;
            touche_place(r, c, &kx, &ky, &kw, &kh);
            int choisi = clavier.rang == r && clavier.col == c;
            toile_arrondi(kx + px(3), ky + px(3), kw - px(6), kh - px(6), px(8), choisi ? ACCENT : BOITE, 255);
            char t[12];
            if (r < TOUCHES_RANGEES - 1) {
                char k = rangees[r][c];
                if (clavier.maj && k >= 'a' && k <= 'z') k = (char)(k - 32);
                t[0] = k;
                t[1] = 0;
            } else {
                snprintf(t, sizeof(t), "%s", speciales[c]);
                if (c == 0 && clavier.maj) snprintf(t, sizeof(t), "maj");
            }
            const struct police *p = r < TOUCHES_RANGEES - 1 ? texte : petit;
            int tw = (int)toile_largeur(p, t);
            toile_texte(p, kx + (kw - tw) / 2, ky + (kh - (int)p->height) / 2, t, choisi ? 0xffffffu : TEXTE, 255);
        }
    }
    toile_texte(petit, x + px(24), y + ch - px(30),
                clavier.champ >= 0 ? "A : taper \xb7 X : effacer \xb7 Y : espace \xb7 START : valider \xb7 B : annuler"
                                   : "A : taper \xb7 X : effacer \xb7 Y : espace \xb7 START : aller \xb7 B : annuler",
                DOUX, 255);
}

/* 1: done with what was typed, -1: given up, 0: still typing. */
static int clavier_touche(u32 a) {
    int n = colonnes(clavier.rang), fini = clavier.n || clavier.champ >= 0 ? 1 : -1;
    if (a & XO_PAD_LEFT) clavier.col = (clavier.col + n - 1) % n;
    if (a & XO_PAD_RIGHT) clavier.col = (clavier.col + 1) % n;
    if (a & (XO_PAD_UP | XO_PAD_DOWN)) {
        int vers = a & XO_PAD_UP ? TOUCHES_RANGEES - 1 : 1;
        int avant = colonnes(clavier.rang);
        clavier.rang = (clavier.rang + vers) % TOUCHES_RANGEES;
        int apres = colonnes(clavier.rang);
        clavier.col = clavier.col * apres / avant;
        if (clavier.col >= apres) clavier.col = apres - 1;
    }
    if (a & XO_PAD_X) { if (clavier.n) clavier.texte[--clavier.n] = 0; }
    if (a & XO_PAD_Y) tape(" ");
    if (a & XO_PAD_B) return -1;
    if (a & XO_PAD_START) return fini;
    if (a & XO_PAD_A) {
        if (clavier.rang < TOUCHES_RANGEES - 1) {
            char t[2] = {rangees[clavier.rang][clavier.col], 0};
            if (clavier.maj && t[0] >= 'a' && t[0] <= 'z') t[0] = (char)(t[0] - 32);
            tape(t);
        } else {
            switch (clavier.col) {
            case 0: clavier.maj = !clavier.maj; break;
            case 1: tape(" "); break;
            case 2: if (clavier.n) clavier.texte[--clavier.n] = 0; break;
            case 3: tape(".com"); break;
            case 4: tape(".fr"); break;
            case 5: tape("https://"); break;
            default: return fini;
            }
        }
    }
    return 0;
}

/* The key under the pointer, chosen: 1 when there is one. */
static int clavier_sous(int sx, int sy) {
    for (int r = 0; r < TOUCHES_RANGEES; ++r)
        for (int c = 0; c < colonnes(r); ++c) {
            int kx, ky, kw, kh;
            touche_place(r, c, &kx, &ky, &kw, &kh);
            if (sx >= kx && sx < kx + kw && sy >= ky && sy < ky + kh) {
                clavier.rang = r;
                clavier.col = c;
                return 1;
            }
        }
    return 0;
}

/* What was typed, done with: an address to go to, or a field's text (the form sent when it is its only field). */
static void clavier_fini(void) {
    clavier.ouvert = 0;
    if (clavier.champ < 0) {
        char adresse[URL_CHEMIN + URL_HOTE];
        url_tapee(clavier.texte, adresse, sizeof(adresse));
        va_texte(adresse, 1);
        return;
    }
    if (!nav.doc || clavier.champ >= (int)nav.doc->cibles_nombre) return;
    saisie_mets(clavier.champ, clavier.texte);
    int f = nav.doc->cibles[clavier.champ].formulaire;
    if (champs_du_formulaire(f) == 1) envoie_formulaire(f, premier_bouton(f));
    else snprintf(nav.barre, sizeof(nav.barre), "Champ rempli : RB jusqu'au bouton, puis A pour envoyer.");
}

/* ---- drawing ---- */
static const struct police *police_de(int style) {
    return &polices[style == STYLE_TITRE ? POLICE_TITRE : style == STYLE_PETIT ? POLICE_PETIT : POLICE_TEXTE];
}

/* A picture's points in its box, within the page's band only. */
static void dessine_image(const struct morceau *m, int x, int y, int top, int vue) {
    int k = m->image;
    if (k < 0 || k >= im.nombre || !im.points[k]) {
        toile_rect(x, y, m->largeur, m->hauteur, 0x161a2bu, 255);
        if (m->texte[0] && m->hauteur >= (int)polices[POLICE_PETIT].height)
            toile_texte_coupe(&polices[POLICE_PETIT], x + px(6), y + px(4), m->texte, (u32)(m->largeur > px(12) ? m->largeur - px(12) : 1),
                              DOUX, 255);
        return;
    }
    int w = im.tailles[k].largeur < m->largeur ? im.tailles[k].largeur : m->largeur;
    int h = im.tailles[k].hauteur < m->hauteur ? im.tailles[k].hauteur : m->hauteur;
    for (int r = 0; r < h; ++r) {
        int sy = y + r;
        if (sy < top || sy >= top + vue || sy < 0 || sy >= (int)toile.height) continue;
        int x0 = x < 0 ? -x : 0, x1 = x + w > (int)toile.width ? (int)toile.width - x : w;
        if (x1 <= x0) continue;
        memcpy(toile.points + (size_t)sy * toile.width + (size_t)(x + x0),
               im.points[k] + (size_t)r * (size_t)im.tailles[k].largeur + (size_t)x0, (size_t)(x1 - x0) * 4u);
    }
}

static void dessine_page(void) {
    int top = haut(), vue = hauteur_vue(), x0 = marge();
    toile_rect(0, top, (int)toile.width, vue, FOND, 255);
    if (!nav.doc) return;
    const struct document *d = nav.doc;
    for (size_t i = 0; i < d->nombre; ++i) {
        const struct morceau *m = &d->morceaux[i];
        const struct ligne_page *l = &d->lignes[m->ligne];
        int y = top + l->y - nav.defile;
        if (y + l->hauteur < top || y > top + vue) continue;
        const struct police *p = police_de(m->style);
        int base = y + l->hauteur - (int)p->height - (int)p->height / 8;
        int choisi = m->lien >= 0 && m->lien == nav.choisi;
        int x = x0 + m->x;
        if (m->genre == GENRE_IMAGE) {
            int iy = y + l->hauteur - m->hauteur - 3;
            dessine_image(m, x, iy, top, vue);
            if (choisi) {
                toile_rect(x - 3, iy - 3, m->largeur + 6, 3, ACCENT, 255);
                toile_rect(x - 3, iy + m->hauteur, m->largeur + 6, 3, ACCENT, 255);
            }
            continue;
        }
        if (m->genre == GENRE_CHAMP || m->genre == GENRE_CASE || (m->genre == GENRE_BOUTON && m->hauteur)) {
            int by = y + l->hauteur - m->hauteur - 3;
            if (by < top || by + m->hauteur > top + vue) continue;
            if (m->genre == GENRE_CASE) {
                toile_arrondi(x, by, m->largeur, m->hauteur, px(5), choisi ? ACCENT : DOUX, 255);
                toile_arrondi(x + 2, by + 2, m->largeur - 4, m->hauteur - 4, px(4), FOND, 255);
                if (m->lien >= 0 && d->cibles[m->lien].coche)
                    toile_arrondi(x + m->largeur / 4, by + m->hauteur / 4, m->largeur / 2, m->hauteur / 2, px(3), ACCENT, 255);
                continue;
            }
            int pad = px(10);
            if (m->genre == GENRE_BOUTON) {
                toile_arrondi(x, by, m->largeur, m->hauteur, px(8), choisi ? ACCENT : BOITE, 255);
                int tw = (int)toile_largeur(p, m->texte);
                toile_texte(p, x + (m->largeur - tw) / 2, by + (m->hauteur - (int)p->height) / 2, m->texte,
                            choisi ? 0xffffffu : TEXTE, 255);
                continue;
            }
            toile_arrondi(x, by, m->largeur, m->hauteur, px(8), choisi ? ACCENT : 0x3a4160u, 255);
            toile_arrondi(x + 2, by + 2, m->largeur - 4, m->hauteur - 4, px(7), 0x161a2bu, 255);
            const char *s = m->lien >= 0 ? saisie(m->lien) : 0;
            char etoiles[64];
            int gris = m->gris && !s;
            const char *t = s ? s : m->texte;
            if (s && m->lien >= 0 && d->cibles[m->lien].secret) {
                size_t n = strlen(s) < sizeof(etoiles) - 1 ? strlen(s) : sizeof(etoiles) - 1;
                memset(etoiles, '*', n);
                etoiles[n] = 0;
                t = etoiles;
            }
            toile_texte_coupe(p, x + pad, by + (m->hauteur - (int)p->height) / 2, t,
                              (u32)(m->largeur > 2 * pad ? m->largeur - 2 * pad : 1), gris ? DOUX : TEXTE, 255);
            continue;
        }
        int lien_texte = m->lien >= 0 && m->genre == GENRE_TEXTE;
        u32 couleur = lien_texte ? ACCENT : m->gris ? DOUX : TEXTE;
        if (m->genre == GENRE_BOUTON) {         /* A <button>'s words, on their button. */
            toile_rect(x - 4, base - 4, m->largeur + 8, (int)p->height + 8, choisi ? ACCENT : BOITE, 255);
            couleur = choisi ? 0xffffffu : TEXTE;
        } else if (choisi) {
            toile_rect(x - 2, base - 2, m->largeur + 4, (int)p->height + 4, CHOISI, 255);
            couleur = 0xffffffu;
        }
        /* Within the page's band only. */
        if (base < top || base + (int)p->height > top + vue) continue;
        toile_texte(p, x, base, m->texte, couleur, 255);
        if (m->gras) toile_texte(p, x + 1, base, m->texte, couleur, 255);
        if (lien_texte) toile_rect(x, base + (int)p->height - 2, m->largeur, 1, couleur, 160);
    }
    if (d->hauteur > vue) {                     /* Where we are in the page. */
        int h = vue * vue / d->hauteur;
        if (h < px(20)) h = px(20);
        int y = top + (int)((long long)(vue - h) * nav.defile / (d->hauteur - vue > 0 ? d->hauteur - vue : 1));
        toile_rect((int)toile.width - px(10), y, px(4), h, DOUX, 140);
    }
}

static void dessine_bandes(void) {
    const struct police *petit = &polices[POLICE_PETIT], *texte = &polices[POLICE_TEXTE];
    int w = (int)toile.width, h = (int)toile.height;
    toile_degrade(0, 0, w, haut(), BANDE, 0x252b44u, BANDE);
    const char *titre = nav.doc && nav.doc->titre[0] ? nav.doc->titre : "Boussole";
    toile_texte_coupe(texte, marge(), px(10), titre, (u32)(w - 2 * marge()), TEXTE, 255);
    toile_texte_coupe(petit, marge(), px(46), nav.adresse, (u32)(w - 2 * marge()), DOUX, 255);
    if (page.etat == PAGE_EN_COURS && nav.attendue) {
        uint32_t t = reseau->ms() / 4u % (uint32_t)w;
        toile_rect(0, haut() - px(3), w, px(3), BANDE, 255);
        toile_rect((int)t - px(120), haut() - px(3), px(240), px(3), ACCENT, 255);
    }
    toile_rect(0, h - bas(), w, bas(), BANDE, 255);
    int droite = 0;
    if (im.nombre && im.faites < im.nombre && !nav.attendue) {          /* The pictures still to come. */
        char t[40];
        snprintf(t, sizeof(t), "Images %d / %d", im.faites, im.nombre);
        droite = (int)toile_largeur(petit, t) + px(20);
        toile_texte(petit, w - marge() - droite + px(20), h - bas() + px(12), t, DOUX, 255);
    }
    toile_texte_coupe(petit, marge(), h - bas() + px(12), nav.barre, (u32)(w - 2 * marge() - droite),
                      nav.erreur_page ? ROUGE : DOUX, 255);
}

/* The pointer: an arrow, white on a dark edge. */
static void dessine_pointeur(void) {
    if (!souris.la) return;
    int s = px(2) / 2, x = souris.x, y = souris.y;
    for (int r = 0; r < 17; ++r) {
        int w = r < 12 ? r + 1 : 0;
        if (w) {
            toile_rect(x - s, y + r * s, (w + 1) * s + s, s + s, 0x10131cu, 230);
        }
    }
    toile_rect(x + 4 * s, y + 11 * s, 3 * s, 7 * s, 0x10131cu, 230);
    for (int r = 1; r < 12; ++r) toile_rect(x, y + r * s, (r - 1) * s + s, s, 0xffffffu, 255);
    toile_rect(x + 5 * s, y + 11 * s, s, 6 * s, 0xffffffu, 255);
}

static void dessine(void) {
    dessine_page();
    dessine_bandes();
    if (clavier.ouvert) dessine_clavier();
    dessine_pointeur();
    montre();
}

/* The target under the pointer, -1 none. */
static int cible_sous(int sx, int sy) {
    if (!nav.doc || sy < haut() || sy >= haut() + hauteur_vue()) return -1;
    int x = sx - marge(), y = sy - haut() + nav.defile;
    for (size_t i = 0; i < nav.doc->nombre; ++i) {
        const struct morceau *m = &nav.doc->morceaux[i];
        if (m->lien < 0) continue;
        const struct ligne_page *l = &nav.doc->lignes[m->ligne];
        if (y >= l->y && y < l->y + l->hauteur && x >= m->x - 2 && x < m->x + m->largeur + 2) return m->lien;
    }
    return -1;
}

#ifndef __powerpc__
/* For the PC's tests: what the browser shows, as text. */
u32 navigue_test_etat(char *out, u32 place) {
    unsigned visibles = 0, montrees = 0;
    for (size_t i = 0; nav.doc && i < nav.doc->cibles_nombre; ++i) visibles += nav.doc->cibles[i].genre != CIBLE_CACHEE;
    for (int i = 0; i < im.nombre; ++i) montrees += im.etat[i] == IMAGE_MONTREE;
    int n = snprintf(out, place, "TITRE:%s\nADRESSE:%s\nBARRE:%s\nCHOISI:%d\nLIENS:%u\nIMAGES:%u/%d/%d\nDEFILE:%d\n"
                     "CLAVIER:%s\nPAGE:\n",
                     nav.doc ? nav.doc->titre : "", nav.adresse, nav.barre, nav.choisi, visibles, montrees, im.faites,
                     im.nombre, nav.defile, clavier.ouvert ? clavier.texte : "");
    if (n < 0 || (u32)n >= place) return 0;
    return (u32)n + (u32)html_texte(nav.doc, out + n, place - (u32)n);
}

/* For the PC's tests: a target's place on the screen (its first piece's middle), 0 when not shown. */
u32 navigue_test_place(int c, int *x, int *y) {
    int m = premier_morceau(c);
    if (m < 0) return 0;
    const struct morceau *k = &nav.doc->morceaux[m];
    const struct ligne_page *l = &nav.doc->lignes[k->ligne];
    *x = marge() + k->x + k->largeur / 2;
    *y = haut() + l->y - nav.defile + l->hauteur - 6;
    return *y >= haut() && *y < haut() + hauteur_vue();
}

/* For the PC's tests: where the first piece of text starting with `debut` is set in the page (`*x`,
 * `*largeur`, its line's `*y`; the page's own width in `*page_l`); 0 when there is none. */
u32 navigue_test_mot(const char *debut, int *x, int *largeur, int *page_l, int *y) {
    for (size_t i = 0; nav.doc && i < nav.doc->nombre; ++i) {
        const struct morceau *m = &nav.doc->morceaux[i];
        if (strncmp(m->texte, debut, strlen(debut))) continue;
        *x = m->x;
        *largeur = m->largeur;
        *page_l = largeur_page();
        *y = nav.doc->lignes[m->ligne].y;
        return 1;
    }
    return 0;
}

/* For the PC's tests (damaged pages and pictures): html.c and images.c alone, on a heap of their own.
 * html: the pieces laid out; image: the points made (0 when it is not shown). */
static uint8_t tas_essai[64u << 20];
u32 navigue_test_html(const u8 *o, u32 n) {
    video_heap(tas_essai, sizeof(tas_essai));
    static const struct taille_image tailles[3] = {{20, 10}, {-1, -1}, {0, 0}};
    struct document *d = html_lit(o, n, "", 0, 1192, 2, tailles, 3);
    u32 k = d ? (u32)d->nombre + (u32)d->cibles_nombre + (u32)d->images_nombre : 0;
    char texte[4096];
    html_texte(d, texte, sizeof(texte));
    document_libere(d);
    return k;
}

u32 navigue_test_image(const u8 *o, u32 n) {
    video_heap(tas_essai, sizeof(tas_essai));
    int w = 0, h = 0;
    uint32_t *p = image_lit(o, n, 0, 0, 2, 1192, &w, &h);
    free(p);
    size_t donnees = 0;
    char adresse[256];
    snprintf(adresse, sizeof(adresse), "data:image/png;base64,%.*s", (int)(n < 200 ? n : 200), (const char *)o);
    free(image_donnees(adresse, &donnees));
    return p ? (u32)(w * h) : 0;
}
#endif

/* ---- the program ---- */
static u32 run(const struct xo_api *given) {
    xo = given;
    toile.width = xo->width;
    toile.height = xo->height;
    toile.points = xo->memory_take(toile.width * toile.height * 4u);
    void *tas = 0;
    uint32_t memoire = 0;
    for (uint32_t mo = 96u; mo >= 16u && !tas; mo -= 16u) {
        tas = xo->memory_take(mo << 20);
        if (tas) memoire = mo;
    }
    if (!toile.points || !tas || xo->version < 14u) {
        xo->clear();
        xo->color(XO_COLOR_RED);
        xo->puts(xo->version < 14u ? "BOUSSOLE.XOA DEMANDE XENONOS V1.21.0 OU PLUS.\n" : "BOUSSOLE.XOA : PAS ASSEZ DE MEMOIRE LIBRE.\n");
        xo->color(XO_COLOR_WHITE);
        xo->puts("\nB : QUITTER\n");
        int s;
        tenus = 0xffffffffu;
        while (!(appuis(&s) & XO_PAD_B)) xo->sleep_ms(30);
        return 0;
    }
    video_heap(tas, (size_t)memoire << 20);
    memset(&nav, 0, sizeof(nav));
    memset(&clavier, 0, sizeof(clavier));
    memset(&page, 0, sizeof(page));
    memset(&im, 0, sizeof(im));
    memset(&souris, 0, sizeof(souris));
    im.en_cours = -1;
    saisies_n = 0;
    nav.choisi = -1;
    tenus = 0xffffffffu;
    xo->gfx_start(FOND);
    accueil();
    snprintf(nav.barre, sizeof(nav.barre), "Y : une adresse ou une recherche \xb7 LB/RB : les liens \xb7 A : ouvrir");
    int sale = 1, attente = 0;
    uint32_t dessine_ms = 0;
    for (;;) {
        int stick, bouge, roue;
        u32 a = appuis(&stick);
        u32 clic = souris_lit(&bouge, &roue);
        if (bouge) sale = 1;
        if (clavier.ouvert) {
            if (a || clic) sale = 1;
            if (clic & SOURIS_GAUCHE) {             /* A key clicked: as A on it. */
                if (clavier_sous(souris.x, souris.y)) a |= XO_PAD_A;
            }
            if (clic & SOURIS_DROITE) a |= XO_PAD_B;
            int fait = clavier_touche(a);
            if (fait > 0) clavier_fini();
            else if (fait < 0) clavier.ouvert = 0;
        } else {
            if (bouge && souris.la) {               /* Pointing at a target chooses it. */
                int c = cible_sous(souris.x, souris.y);
                if (c >= 0 && c != nav.choisi) choisis(c);
            }
            if (clic & SOURIS_GAUCHE) {
                int c = cible_sous(souris.x, souris.y);
                if (c >= 0) { choisis(c); ouvre(c); sale = 1; }
            }
            if (clic & SOURIS_DROITE) { retour(); sale = 1; }
            if (roue) {
                nav.defile -= roue * px(80);
                sale = 1;
            }
            if (a) {
                sale = 1;
                if (a & XO_PAD_BACK) break;
                if (a & XO_PAD_Y) ouvre_clavier(-1, 0);
                if (a & XO_PAD_START) { http_arrete(); nav.attendue = 0; nav.histoire_n = 0; accueil(); }
                if (a & XO_PAD_B) retour();
                if (a & XO_PAD_X) {
                    if (nav.accueil) accueil();
                    else va_texte(nav.adresse, 0);
                }
                if (a & XO_PAD_RB) lien_suivant(1);
                if (a & XO_PAD_LB) lien_suivant(-1);
                if (a & XO_PAD_A) ouvre(nav.choisi);
                int pas = 0, vue = hauteur_vue();
                if (a & XO_PAD_DOWN) pas += vue / 4;
                if (a & XO_PAD_UP) pas -= vue / 4;
                if (a & BOUTON_RT) pas += vue - px(40);
                if (a & BOUTON_LT) pas -= vue - px(40);
                if (pas) {
                    nav.defile += pas;
                    if (nav.choisi >= 0) {              /* A target scrolled away is no longer chosen. */
                        int m = premier_morceau(nav.choisi);
                        if (m >= 0 && (y_du_morceau(m) < nav.defile || y_du_morceau(m) > nav.defile + vue)) nav.choisi = -1;
                    }
                }
            }
        }
        if (stick > 8000 || stick < -8000) {             /* The left stick: smooth scrolling. */
            nav.defile -= stick / 2500;
            sale = 1;
        }
        if (nav.doc) {
            int fin_ = nav.doc->hauteur - hauteur_vue() + px(40);
            if (nav.defile > fin_) nav.defile = fin_;
            if (nav.defile < 0) nav.defile = 0;
        }
        if (nav.attendue) {
            int etat = page.etat == PAGE_EN_COURS ? http_avance() : page.etat;
            if (etat != PAGE_EN_COURS) {
                nav.attendue = 0;
                if (etat == PAGE_RIEN) snprintf(nav.barre, sizeof(nav.barre), "Arr\xea" "t\xe9.");
                else page_arrivee();
                sale = 1;
            } else if (reseau->ms() - dessine_ms > 120u) {
                snprintf(nav.barre, sizeof(nav.barre), "Chargement de %s... %u Ko", page.url.hote,
                         (unsigned)((http_recu() + 1023) / 1024));
                sale = 1;
            }
        } else if (images_avance()) {
            sale = 1;
        }
        /* A picture's size learnt: the page laid out again, not more than about once a second. */
        if (im.a_refaire && !nav.attendue && (im.faites >= im.nombre || reseau->ms() - im.refait_ms > 900u)) {
            remet_en_page();
            sale = 1;
        }
        if (sale) {
            dessine();
            dessine_ms = reseau->ms();
            sale = 0;
        }
        attente = page.etat == PAGE_EN_COURS ? 2 : 16;
        xo->sleep_ms((u32)attente);
    }
    http_arrete();
    oublie_images();
    document_libere(nav.doc);
    nav.doc = 0;
    xo->gfx_end();
    return 0;
}

XO_APP(run);
