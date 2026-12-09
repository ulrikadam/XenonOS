/* VIDEO.XOA, the video player (V1.19.0, docs/LECTEUR-VIDEO.md): what its
 * files share. xo_app.h is main.c's alone (it brings the program's
 * requests): the other files reach the kernel only through main.c. */
#ifndef VIDEO_H
#define VIDEO_H
#include <stddef.h>
#include <stdint.h>
#include "police.h"

#define HAVE_BIGENDIAN_VIDEO (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)

/* libc.c: the memory the C library hands out, from one piece lent by the
 * kernel at the start; how much of it is in use, the most ever used, and
 * how many requests were refused. */
void video_heap(void *base, size_t bytes);
uint32_t video_heap_used(void);
uint32_t video_heap_most(void);
uint32_t video_heap_failures(void);

/* main.c: abort() and exit() end here: the program stops and says why. */
_Noreturn void video_fatal(const char *why);
/* main.c: milliseconds since the console started (clock()). */
uint32_t video_milliseconds(void);
/* main.c: the processor's time base (49 875 000 a second), read by the program itself; and where the
 * time goes, in its ticks, written in the journal every 5 s: reading the film (and taking it apart),
 * decoding its pictures (packets given, pictures taken) and its sound, the pictures decoded and the
 * bytes read. */
#define VIDEO_TICS_MS 49875u
uint32_t video_tic(void);
/* V1.23.0: FFmpeg's threads over the program's tasks (fils.c): main.c starts and waits for a task; how
 * many threads the decoding is given; how many are taken now. */
uint32_t video_tache_demarre(uint32_t (*travail)(void *), void *argument);
uint32_t video_tache_attend(uint32_t tache);
int video_fils_decodage(void);
int video_fils_pris(void);
struct video_mesure { uint32_t lecture, image_envoi, image_recu, son, images, octets; };
extern struct video_mesure mesure;

/* toile.c: the screen's image, in the program's memory. */
struct toile {
    u32 *points;
    u32 width, height;
};
extern struct toile toile;
u32 toile_melange(u32 a, u32 b, u32 t256);
void toile_rect(int x, int y, int w, int h, u32 rgb, u32 alpha);
void toile_degrade(int x, int y, int w, int h, u32 rgb, u32 haut, u32 bas);
void toile_arrondi(int x, int y, int w, int h, int r, u32 rgb, u32 alpha);
void toile_disque(int cx, int cy, int r, u32 rgb, u32 alpha);
u32 toile_largeur(const struct police *p, const char *texte);
u32 toile_texte(const struct police *p, int x, int y, const char *texte, u32 rgb, u32 alpha);
u32 toile_texte_coupe(const struct police *p, int x, int y, const char *texte, u32 largeur, u32 rgb, u32 alpha);
void toile_picto(const struct pictos *set, u32 picto, int x, int y, u32 rgb, u32 alpha);
void toile_oublie_textes(void);
#ifndef __powerpc__
u32 video_test_textes(char *out, u32 bytes);    /* The PC's tests: the texts drawn, a line each. */
#endif

/* image.c: a decoded picture to the screen's points. */
enum { IMAGE_420, IMAGE_422, IMAGE_444, IMAGE_GRIS };
struct image_source {
    const uint8_t *plan[3];
    int pas[3];
    int largeur, hauteur, sorte, bits, pleine, bt709;
};
struct image_bande {                            /* The work of one task: rows premiere to derniere - 1. */
    const struct image_source *source;
    uint32_t *points;
    uint32_t pas;
    int premiere, derniere;
    int numero;                                 /* V1.23.1: which band it is, 0 to IMAGE_BANDES - 1 (its own work room). */
    int tuiles;                                 /* V1.25.0: `points` is a picture for the graphics chip, in the screen's
                                                 * layout (`pas` points a row, a multiple of 32), the film at its own size
                                                 * from its first point: the fast way only (image_rapide). */
};
#define IMAGE_BANDES 4
void image_oublie(void);
/* V1.23.1: 4:2:0 pictures of 8 bits through the vector unit (couleur.c) when it may be used (the user's
 * choice, and the check made at the start); whether the last picture prepared goes that way. */
void image_vectoriel(int oui);
int image_rapide(void);
int image_prepare(const struct image_source *s, int x, int y, int w, int h);
uint32_t image_bande(void *argument);
void image_place(int largeur, int hauteur, int aspect_num, int aspect_den, int ecran_w, int ecran_h,
                 int *x, int *y, int *w, int *h);

/* couleur.c (V1.23.1): two rows of a 4:2:0 picture to the screen's points in the vector unit, without any
 * multiplication (the Xenon has none there); the same in plain integers, to compare; two rows mixed. */
void couleur_prepare(void);
int couleur_sure(void);
void couleur_paire(int which, const uint8_t *y0, const uint8_t *y1, const uint8_t *u, const uint8_t *v,
                   uint32_t *o0, uint32_t *o1, int n);
uint32_t couleur_reference(int which, int y, int u, int v);
void couleur_melange(uint8_t *out, const uint8_t *a, const uint8_t *b, int quart, int n);
int couleur_melange_reference(int a, int b, int quart);

/* son.c: the sound, as 16-bit stereo, and the clock it gives. */
struct AVFrame;
int son_prepare(void);
void son_vide(int frequence);
int son_frequence(void);
uint32_t son_place(void);
uint32_t son_attente(void);
int son_ajoute(const struct AVFrame *f, int64_t debut_ms);
const int16_t *son_morceau(uint32_t most, uint32_t *frames);
void son_pris(uint32_t frames);
int64_t son_horloge(uint32_t attente_ms);
/* V1.23.0 (the user's "pas de contrôle du volume sur le lecteur vidéo"): the volume, 0 to 10 notches (10: as the
 * film is), for the sound added from now on. */
#define SON_CRANS 10
void son_volume(int crans);

/* media.c: the film, through FFmpeg. */
struct media_infos {
    int largeur, hauteur, aspect_num, aspect_den, images_par_seconde_x100;
    int64_t duree_ms, depart_ms;
    char image[24], son[24], conteneur[24], titre[96];
};
extern struct media_infos media;
int media_ouvre(uint32_t taille, uint32_t (*lire)(uint32_t at, void *out, uint32_t bytes), char *pourquoi, size_t place);
void media_ferme(void);
int media_travaille(int veut_images);
struct AVFrame *media_image(int64_t *ms);
void media_image_vue(void);
uint32_t media_image_serie(void);
int media_images_en_attente(void);
int media_images_pleines(void);
int media_a_du_son(void);
int media_fini(void);
int media_cherche(int64_t ms);
void media_allege(int niveau);
int media_allege_depart(void);
extern uint32_t media_tics_decodage;
#define ALLEGE_MOST 3
int media_source(const struct AVFrame *f, struct image_source *s);
const char *media_derniere_erreur(void);
/* V1.20.0: FFmpeg's AltiVec functions (those the Xenon can run) or its C ones, for the decoders opened
 * next; whether they are on. */
void media_vectoriel(int oui);
int media_vectoriel_actif(void);

/* reprise.c: where each film was left (VIDEO.SAV, through main.c). */
struct reprise_acces {
    uint32_t (*lit)(void *out, uint32_t capacity);
    uint32_t (*ecrit)(const void *data, uint32_t bytes);
};
void reprise_lit(const struct reprise_acces *acces);
int64_t reprise_cherche(const char *nom, uint32_t taille);
/* V1.20.0: the player's settings, kept after the places (0 in a blank or older VIDEO.SAV). */
#define REGLAGE_SANS_VECTORIEL 1u
/* V1.23.0: the volume kept, bits 8 to 11: the notches plus one (0: never set, the full volume). */
#define REGLAGE_VOLUME_DECALAGE 8u
#define REGLAGE_VOLUME_MASQUE (15u << REGLAGE_VOLUME_DECALAGE)
void reprise_reglages_garde(uint32_t reglages);  /* Kept in memory, written with the next note. */
uint32_t reprise_reglages(void);
int reprise_regle(const struct reprise_acces *acces, uint32_t reglages);
int reprise_note(const struct reprise_acces *acces, const char *nom, uint32_t taille, int64_t position_ms,
                 int64_t duree_ms);

/* ecran.c: the screens. */
struct etat_ecran {
    const char *titre, *format, *image, *son, *conteneur;
    int64_t position_ms, duree_ms, cible_ms;    /* cible_ms: where one goes, -1 when nowhere. */
    int pause, fin, infos, largeur, hauteur, ips_x100;
    unsigned montrees, sautees, memoire_mo, memoire_total_mo;
    int vectoriel;                              /* V1.20.0: 0 cut by the user, 1 on, 2 on but not here (PC). */
    int volume;                                 /* V1.23.0: 0 to SON_CRANS. */
};
void ecran_temps(char *out, size_t place, int64_t ms);
void ecran_message(const char *nom, const char *ligne, const char *detail, int avec_touche);
void ecran_reprise(const char *nom, int64_t ms, int64_t duree_ms);
int ecran_haut_bande(void);
int ecran_bas_bande(void);
void ecran_interface(const struct etat_ecran *e);
#endif
