/* NAVIGUE.XOA, XenonOS's light web browser (V1.21.0, docs/NAVIGATEUR.md;
 * V1.22.0: the page's layout, forms, places, pictures, the mouse): what
 * its files share. xo_app.h is main.c's alone (it brings the
 * program's requests): the other files reach the kernel through `reseau`.
 * It borrows VIDEO.XOA's small C library and drawing (apps/video: libc,
 * toile.c, police.c), named in its sources.txt. */
#ifndef NAVIGUE_H
#define NAVIGUE_H
#include <stddef.h>
#include <stdint.h>
#include "../video/video.h"           /* Not the kernel's include/video.h. */

typedef uint8_t u8;

/* main.c: the kernel's services the other files use (version 14). */
struct reseau {
    uint32_t (*ouvre)(const char *hote, uint32_t port);
    uint32_t (*etat)(uint32_t connexion);
    uint32_t (*envoie)(uint32_t connexion, const void *octets, uint32_t combien);
    uint32_t (*recoit)(uint32_t connexion, void *dans, uint32_t place);
    void (*ferme)(uint32_t connexion);
    uint32_t (*alea)(void *dans, uint32_t combien);
    uint32_t (*heure)(void);                    /* Seconds since 1970, 0 unknown. */
    uint32_t (*fichier)(const char *nom, uint32_t ou, void *dans, uint32_t combien);
    uint32_t (*ms)(void);
};
extern const struct reseau *reseau;
/* What net_state says (include/xo_app.h). */
enum { NET_AUCUN, NET_NOM, NET_CONNEXION, NET_OUVERT, NET_FINI, NET_FERME = 16, NET_PAS_DE_CHEMIN, NET_NOM_IMPOSSIBLE,
       NET_NOM_INCONNU, NET_PAS_D_ADRESSE, NET_NOM_ECHOUE, NET_REFUS, NET_SILENCE, NET_COUPE };
const char *reseau_pourquoi(uint32_t etat);

/* url.c: an address, cut into its parts; a link read against the page's. */
#define URL_HOTE 256
#define URL_CHEMIN 2048
struct url {
    int https;
    char hote[URL_HOTE];                        /* Lower case. */
    uint32_t port;
    char chemin[URL_CHEMIN];                    /* From '/', with the query, without the fragment. */
};
int url_lit(const char *texte, const struct url *base, struct url *out);
void url_texte(const struct url *u, char *out, size_t place);
/* What was typed: an address (with or without "https://"), else words to look for. */
void url_tapee(const char *tape, char *out, size_t place);

/* flux.c: one connection to a server, plain or TLS (BearSSL), without waiting. */
enum { FLUX_RIEN, FLUX_EN_COURS, FLUX_PRET, FLUX_FINI, FLUX_ERREUR };
int flux_ouvre(const struct url *u);
int flux_avance(void);                          /* FLUX_..., after one turn of work. */
size_t flux_ecrit(const void *octets, size_t combien);
size_t flux_lit(void *dans, size_t place);
void flux_ferme(void);
const char *flux_erreur(void);
int flux_certificats(void);                     /* Authorities read from CACERT.PEM; -1: none. */

/* http.c: a page fetched, its redirections followed. */
enum { PAGE_RIEN, PAGE_EN_COURS, PAGE_PRETE, PAGE_ERREUR };
struct page {
    int etat;
    struct url url;                             /* Where it is, at the end of the redirections. */
    int statut;
    char type[64], jeu[24], erreur[200];
    u8 *corps;
    size_t taille;
    uint32_t debut_ms;
};
extern struct page page;
void http_commence(const struct url *u);
/* V1.22.0: `envoi` (a form's fields, application/x-www-form-urlencoded) sent by POST when not 0;
 * `image` asks for a picture rather than a page. */
void http_commence_avec(const struct url *u, const char *envoi, int image);
int http_avance(void);
void http_arrete(void);
size_t http_recu(void);

/* html.c: a page laid out in lines of the screen's letters. */
enum { STYLE_TEXTE, STYLE_TITRE, STYLE_PETIT };
/* V1.22.0: what a piece of a line is. */
enum { GENRE_TEXTE, GENRE_IMAGE, GENRE_CHAMP, GENRE_BOUTON, GENRE_CASE };
struct morceau {
    char *texte;                                /* Latin-1, as the letters are. */
    int x, ligne, largeur;
    u8 style, gras, gris, genre;
    short lien;                                 /* -1: nothing to choose; else its target (struct cible). */
    short image;                                /* GENRE_IMAGE: its picture (document.images), else -1. */
    short hauteur;                              /* GENRE_IMAGE: its height, in points. */
};
struct ligne_page { int y, hauteur; };
/* V1.22.0: what can be chosen (LB/RB, the mouse): a link, a place of the page, a form's field, button or
 * box; a form's hidden field is one too, never shown. */
enum { CIBLE_LIEN, CIBLE_ANCRE, CIBLE_CHAMP, CIBLE_BOUTON, CIBLE_CASE, CIBLE_CACHEE };
struct cible {
    u8 genre, coche, secret, radio;
    short formulaire;                           /* -1: none. */
    char *adresse;                              /* LIEN: as written; ANCRE: the name after '#'. */
    char *nom, *valeur;                         /* A field's: as the page wrote them (its bytes, entities read). */
};
struct formulaire { char *action; u8 post; };
struct ancre { char *nom; int ligne; };
struct image_page { char *adresse; int largeur, hauteur; };     /* Asked by the page, in points (0: not said). */
/* A picture's size once read (main.c): in points; 0 not yet, -1 not shown (an alt text instead). */
struct taille_image { int largeur, hauteur; };
struct document {
    char titre[160];
    struct morceau *morceaux;
    size_t nombre, place;
    struct ligne_page *lignes;
    size_t lignes_nombre, lignes_place;
    struct cible *cibles;
    size_t cibles_nombre, cibles_place;
    struct formulaire *formulaires;
    size_t formulaires_nombre, formulaires_place;
    struct ancre *ancres;
    size_t ancres_nombre, ancres_place;
    struct image_page *images;
    size_t images_nombre, images_place;
    int hauteur;                                /* Of the whole page, in points. */
    int utf8;                                   /* The page's own text is UTF-8 (a form's fields are sent so). */
    void *arene;                                /* Where its texts are kept (html.c). */
};
struct document *html_lit(const u8 *octets, size_t taille, const char *jeu, int texte_brut, int largeur, int echelle,
                          const struct taille_image *tailles, size_t tailles_nombre);
void document_libere(struct document *d);
size_t html_texte(const struct document *d, char *out, size_t place);     /* The page's words, line by line. */
int document_ancre(const struct document *d, const char *nom);              /* Its line, or -1. */

/* images.c (V1.22.0): a page's picture, PNG or JPEG (the kernel's own decoders), read and made to its
 * size on the page. Returns the points (0x00RRGGBB, `*largeur` x `*hauteur`), malloc'd, or 0. */
uint32_t *image_lit(const u8 *octets, size_t taille, int voulu_l, int voulu_h, int echelle, int place_l,
                    int *largeur, int *hauteur);
/* "data:image/...;base64,...": its bytes, malloc'd, or 0. */
u8 *image_donnees(const char *adresse, size_t *taille);

#endif
