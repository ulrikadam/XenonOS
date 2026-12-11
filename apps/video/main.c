/* VIDEO.XOA, XenonOS's video player (V1.19.0, docs/LECTEUR-VIDEO.md).
 * The kernel gives it the video the user opened in the file browser (its
 * document, read through doc_read); FFmpeg 9.1 takes the film apart and
 * decodes it (media.c); each picture is brought to the screen's size by the
 * program and its three tasks at the same time (image.c), the interface
 * drawn over it (ecran.c), then given to the kernel; the sound goes to the
 * kernel as 16-bit stereo (son.c) and is the clock the pictures follow.
 * A pauses, the cross and the shoulder buttons go back or forward, B
 * leaves; where the film was left is kept in VIDEO.SAV (reprise.c), and the
 * player offers to go on from there the next time. A program without
 * rights, as every other: it asks the kernel for everything.
 * V1.20.0: it asks for the vector unit (services version 13): FFmpeg's
 * AltiVec functions that the Xenon can run (sources.txt, ffppc.c). Y then
 * X switches them off or on again (the film opened again where it was),
 * as X held when the film is chosen; kept in VIDEO.SAV. */
#define XO_APP_FLOAT 1                          /* FFmpeg's audio decoders compute with floating point. */
#define XO_APP_TASKS 3                          /* The pictures' conversion, shared out. */
#define XO_APP_VECTOR 1                         /* V1.20.0: AltiVec. */
#define XO_APP_NEEDS 13                         /* The vector unit: XenonOS V1.20.0 and later. */
#include "xo_app.h"
#include "video.h"
#include <stdio.h>
#include <string.h>
#include "libavutil/frame.h"

static const struct xo_api *xo;
static uint32_t memoire_mo;                     /* The C library's memory, in MiB. */

uint32_t video_milliseconds(void) { return xo ? xo->uptime_ms() : 0; }

/* The time base, read by the program itself (a user's instruction); on the Cell's and the Xenon's
 * processors its low word may read 0 as it turns over: read again then, as Linux does. On the PC, the
 * milliseconds. */
uint32_t video_tic(void) {
#if defined(__powerpc__)
    uint32_t t;
    do {
        __asm__ volatile("mftb %0" : "=r"(t));
    } while (!t);
    return t;
#else
    return video_milliseconds() * VIDEO_TICS_MS;
#endif
}

struct video_mesure mesure;
/* What main.c itself measures, for the same 5 s. */
static struct { uint32_t conversion, ecran, copie, interface, son_donne, dodo_ms, retard_ms, tours; } temps;
static uint32_t temps_par_la_puce;              /* V1.25.0: pictures shown by the graphics chip in the same 5 s. */

_Noreturn void video_fatal(const char *why) {
    if (xo) {
        xo->gfx_end();
        xo->clear();
        xo->color(XO_COLOR_RED);
        xo->puts("CINEMA.XOA S'EST ARRETE : ");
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
/* V1.40.0: from 4 GiB on (a DVD's film), through version 17's doc_read_far. */
static uint32_t lire_document(uint64_t at, void *out, uint32_t bytes) {
    uint32_t fait = 0;
    while (fait < bytes) {                      /* By pieces of 64 KiB: the key's turn comes between. */
        uint32_t n = bytes - fait > 65536u ? 65536u : bytes - fait;
        uint64_t ici = at + fait;
        uint32_t got = xo->version >= 17u ? xo->doc_read_far((uint32_t)ici, (uint32_t)(ici >> 32), (uint8_t *)out + fait, n)
                     : (ici >> 32) ? 0 : xo->doc_read((uint32_t)ici, (uint8_t *)out + fait, n);
        if (!got) break;
        fait += got;
        mesure.octets += got;
        if (got < n) break;
    }
    return fait;
}

static uint32_t lire_sauvegarde(void *out, uint32_t capacity) { return xo->save_read(out, capacity); }
static uint32_t ecrire_sauvegarde(const void *data, uint32_t bytes) { return xo->save_write(data, bytes); }
static const struct reprise_acces sauvegarde = {lire_sauvegarde, ecrire_sauvegarde};

/* ---- the screen ---- */
static void montre_lignes(int y, int h) {
    if (y < 0) { h += y; y = 0; }
    if (y + h > (int)toile.height) h = (int)toile.height - y;
    if (h <= 0) return;
    xo->gfx_blit(0, (u32)y, toile.width, (u32)h, toile.points + (u32)y * toile.width);
}

static void montre_tout(void) {
    montre_lignes(0, (int)toile.height);
    xo->gfx_present();
}

/* ---- the pad ---- */
#define BOUTON_LT 0x00010000u                   /* The triggers, pressed past half way. */
#define BOUTON_RT 0x00020000u
static u32 tenus = 0xffffffffu;                 /* What is held: pressing again counts only once released. */

static u32 appuis(void) {
    struct xo_pad_state p;
    u32 maintenant = 0;
    if (xo->pad(&p)) {
        maintenant = p.buttons & 0xffffu;
        if (p.lt > 128u) maintenant |= BOUTON_LT;
        if (p.rt > 128u) maintenant |= BOUTON_RT;
    }
    /* V1.22.0 (the user's "la souris fonctionne très bien dans l'OS mais pas dans les app"): the mouse as
     * the pad, its left button A (pause, play), the right one B (leave), the middle one Y (what is
     * playing); V1.23.0: its wheel the volume, as in Pulsar. */
    struct xo_app_mouse m;
    memset(&m, 0, sizeof(m));
    if (xo->mouse(&m)) {
        if (m.buttons & 1u) maintenant |= XO_PAD_A;
        if (m.buttons & 2u) maintenant |= XO_PAD_B;
        if (m.buttons & 4u) maintenant |= XO_PAD_Y;
    }
    u32 nouveaux = maintenant & ~tenus;
    tenus = maintenant;
    if (m.wheel > 0) nouveaux |= XO_PAD_UP;
    if (m.wheel < 0) nouveaux |= XO_PAD_DOWN;
    return nouveaux;
}

/* What ends a film: the user leaves, or the guide button's panel asks for another; V1.20.0: or the same
 * film opened again (RELANCE), the vector unit switched, from relance_ms. */
enum { QUITTER, SUIVANTE, PRECEDENTE, NOUVELLE, RELANCE };
static int vectoriel = 1;                       /* V1.20.0: the user's choice. */
static int64_t relance_ms = -1;

static int ordre_de(u32 ordres) {
    switch (ordres & 0xffu) {
    case XO_ORDER_NEXT: return SUIVANTE;
    case XO_ORDER_PREVIOUS: return PRECEDENTE;
    case XO_ORDER_NEW: return NOUVELLE;
    default: return -1;
    }
}

/* Waits for B (or for the guide button's panel to give another film). */
static int attend_sortie(void) {
    tenus = 0xffffffffu;
    for (;;) {
        u32 a = appuis();
        int o = ordre_de(xo->orders());
        if (o >= 0) return o;
        if (a & (XO_PAD_B | XO_PAD_A)) return QUITTER;
        xo->sleep_ms(30);
    }
}

/* ---- one film ---- */
static struct image_bande bandes[XO_TASKS_MOST + 1];
static struct image_source source;
static AVFrame *vue;                            /* The picture on the screen, to draw the interface again over it. */
static int vx, vy, vw, vh, vue_la;              /* Where the film is shown. */
static int interface_avant;                     /* The interface was over the last picture. */

/* V1.23.0: the tasks FFmpeg's threads do not hold. */
uint32_t video_tache_demarre(uint32_t (*travail)(void *), void *argument) { return xo->task_start(travail, argument); }
uint32_t video_tache_attend(uint32_t tache) { return xo->task_wait(tache); }

/* V1.23.0: a heavy film's decoding on the program's tasks, from two of them. V1.23.1: on all of them (one
 * was kept to help the pictures to the screen: couleur.c's vectors now do that work in a few milliseconds
 * on the program's own thread, which mostly waits for the decoders anyway). */
int video_fils_decodage(void) { return xo->tasks >= 2u ? (int)xo->tasks : 1; }

/* `hauteur` rows into `points`, `pas` points a row: the canvas, or (V1.25.0, `tuiles`) the chip's picture. */
static void convertit_vers(const struct image_source *s, uint32_t *points, uint32_t pas, int hauteur, int tuiles) {
    u32 libres = xo->tasks > (u32)video_fils_pris() ? xo->tasks - (u32)video_fils_pris() : 0u;
    u32 parts = libres + 1u, tache[XO_TASKS_MOST];
    if (parts > XO_TASKS_MOST + 1u) parts = XO_TASKS_MOST + 1u;
    for (u32 i = 0; i < parts; ++i) {
        bandes[i].source = s;
        bandes[i].points = points;
        bandes[i].pas = pas;
        bandes[i].premiere = (hauteur * (int)i / (int)parts) & ~1;   /* V1.23.1: whole pairs of rows. */
        bandes[i].derniere = i + 1u == parts ? hauteur : (hauteur * (int)(i + 1u) / (int)parts) & ~1;
        bandes[i].numero = (int)i;
        bandes[i].tuiles = tuiles;
    }
    for (u32 i = 0; i + 1u < parts; ++i) {
        tache[i] = xo->task_start(image_bande, &bandes[i]);
        if (!tache[i]) image_bande(&bandes[i]);    /* No thread free: done here. */
    }
    image_bande(&bandes[parts - 1u]);
    for (u32 i = 0; i + 1u < parts; ++i)
        if (tache[i]) xo->task_wait(tache[i]);
}

static void convertit(const struct image_source *s) { convertit_vers(s, toile.points, toile.width, vh, 0); }

/* ---- V1.25.0 (the user's "fais ça en même temps", 8 December 2026): the picture shown by the chip ----
 * The services of version 15 (film_show): the film's picture is turned into points at its own size,
 * straight into a picture the graphics chip reads, and the chip puts it on the screen at the size shown.
 * The processor no longer brings it to the screen's size, and the kernel no longer copies it (9 to 10 ms
 * a picture, on thread 0, until now). Two pictures, each in its turn: the chip reads one while the next is
 * made. Only the pictures nearly every film has (the fast way: 4:2:0, 8 bits), no larger than the screen,
 * and without the interface over them: with it, and whenever the chip refuses, the processor's way, as
 * before. Three refusals: no longer asked. */
static struct {
    uint32_t *image[2];
    uint32_t octets;                            /* Each one's room: a picture of the screen's size. */
    int largeur, hauteur, pas;                  /* What they hold now. */
    int tour;                                   /* The one on the screen. */
    int avant;                                  /* The last picture was shown by the chip. */
    int refus, abandon;
    uint32_t attente;                           /* After a refusal: not asked again before then. */
} puce;
static int prete_puce;                          /* What `prete` (below) was made for: the chip's picture. */

static void puce_memoire(void) {
    uint32_t pas = (toile.width + 31u) & ~31u;
    memset(&puce, 0, sizeof(puce));
    if (xo->version < 15u) return;              /* An older kernel: the processor's way. */
    puce.octets = pas * 4u * ((toile.height + 31u) & ~31u);
    puce.image[0] = xo->memory_take(puce.octets);
    puce.image[1] = puce.image[0] ? xo->memory_take(puce.octets) : 0;
    if (!puce.image[1] || (((uintptr_t)puce.image[0] | (uintptr_t)puce.image[1]) & 4095u)) {
        if (puce.image[1]) xo->memory_give(puce.image[1]);
        if (puce.image[0]) xo->memory_give(puce.image[0]);
        puce.image[0] = puce.image[1] = 0;
    }
}

static int puce_peut(const struct image_source *s, const struct etat_ecran *e) {
    if (e || !puce.image[0] || puce.abandon) return 0;
    if (puce.refus && (int32_t)(video_milliseconds() - puce.attente) < 0) return 0;
    return s->sorte == IMAGE_420 && s->bits == 8 && s->largeur >= 16 && s->hauteur >= 16 && !(s->largeur & 1)
        && !(s->hauteur & 1) && s->largeur <= (int)toile.width && s->hauteur <= (int)toile.height;
}

/* The picture into the one the chip is not reading. 0: not by the fast way (then never again). */
static int puce_convertit(const struct image_source *s) {
    int pas = (s->largeur + 31) & ~31;
    if ((uint32_t)pas * 4u * (uint32_t)((s->hauteur + 31) & ~31) > puce.octets) return 0;
    if (puce.largeur != s->largeur || puce.hauteur != s->hauteur) {
        memset(puce.image[0], 0, puce.octets);  /* Another size: black past its rows and its width again. */
        memset(puce.image[1], 0, puce.octets);
        puce.largeur = s->largeur;
        puce.hauteur = s->hauteur;
        puce.pas = pas;
    }
    if (!image_prepare(s, 0, 0, s->largeur, s->hauteur) || !image_rapide()) {
        puce.abandon = 1;
        return 0;
    }
    convertit_vers(s, puce.image[puce.tour ^ 1], (uint32_t)pas, s->hauteur, 1);
    return 1;
}

static void puce_refusee(void) {
    puce.avant = 0;
    if (++puce.refus >= 3) puce.abandon = 1;
    puce.attente = video_milliseconds() + 5000u;
}

/* V1.23.2 (the user's "les vidéos doivent être très fluides"): the picture that waits next is turned into
 * the canvas's points ahead of its time, while the kernel shows the one before (it answers gfx_present
 * before doing it): `prete` is that picture's own number, 0 when the canvas holds another picture's points.
 * Only where the picture on the screen is; anything else is dessine's. */
static uint32_t prete;

static void prepare_la_suivante(int64_t horloge) {
    int64_t ms;
    AVFrame *g = media_image(&ms);
    uint32_t serie = media_image_serie();
    int x, y, w, h;
    if (!g || !serie || serie == prete || !vue_la) return;
    /* V1.23.3: not one already late (it may be left for a newer one: its points would be made for nothing). */
    if (ms >= 0 && horloge >= 0 && ms - media.depart_ms < horloge - 100) return;
    if (!media_source(g, &source)) return;
    image_place(g->width, g->height, media.aspect_num, media.aspect_den, (int)toile.width, (int)toile.height, &x, &y, &w, &h);
    if (x != vx || y != vy || w != vw || h != vh) return;
    uint32_t t = video_tic();
    if (puce.avant && puce_peut(&source, 0)) {  /* V1.25.0: as the picture before it, for the chip. */
        if (!puce_convertit(&source)) return;
        prete_puce = 1;
    } else {
        if (!image_prepare(&source, x, y, w, h)) return;
        convertit(&source);
        prete_puce = 0;
    }
    temps.conversion += video_tic() - t;
    prete = serie;
}

/* Draws the picture `f` (and the interface over it when `e` is given) and shows it. `serie`: its own
 * number when it comes from the queue (0: the picture already on the screen, drawn again). */
static int dessine(AVFrame *f, const struct etat_ecran *e, uint32_t serie) {
    if (!media_source(f, &source)) return 0;
    int x, y, w, h;
    image_place(f->width, f->height, media.aspect_num, media.aspect_den, (int)toile.width, (int)toile.height, &x, &y, &w, &h);
    int nouvelle_place = !vue_la || x != vx || y != vy || w != vw || h != vh;
    int par_la_puce = puce_peut(&source, e);
    /* Its points are made already: in the canvas, or in the chip's next picture. */
    int deja = serie && serie == prete && !nouvelle_place && prete_puce == par_la_puce;
    prete = 0;
    if (par_la_puce) {                          /* V1.25.0. */
        uint32_t t = video_tic();
        if (!deja && !puce_convertit(&source)) {
            par_la_puce = 0;
        } else {
            temps.conversion += video_tic() - t;
            t = video_tic();
            int pris = (int)xo->film_show(puce.image[puce.tour ^ 1], (u32)source.largeur, (u32)source.hauteur,
                                          (u32)puce.pas, (u32)w, (u32)h);
            temps.ecran += video_tic() - t;
            if (pris) {
                puce.tour ^= 1;
                puce.avant = 1;
                if (serie) temps_par_la_puce++;     /* V1.25.1: a new picture only, as the pictures shown are counted. */
                vx = x; vy = y; vw = w; vh = h;
                interface_avant = 0;
                if (vue != f) {
                    av_frame_unref(vue);
                    av_frame_ref(vue, f);
                }
                vue_la = 1;
                return 1;
            }
            puce_refusee();                     /* The processor's way for this picture, below. */
        }
        deja = 0;
    }
    int apres_la_puce = puce.avant;             /* The canvas is not what the screen shows: all of it again. */
    puce.avant = 0;
    if (apres_la_puce) nouvelle_place = 1;
    if (!deja && !image_prepare(&source, x, y, w, h)) return 0;
    vx = x; vy = y; vw = w; vh = h;
    if (nouvelle_place || e || interface_avant) {   /* Black around the picture. */
        toile_rect(0, 0, (int)toile.width, vy, 0, 255);
        toile_rect(0, vy + vh, (int)toile.width, (int)toile.height - vy - vh, 0, 255);
        toile_rect(0, vy, vx, vh, 0, 255);
        toile_rect(vx + vw, vy, (int)toile.width - vx - vw, vh, 0, 255);
        toile_oublie_textes();
    }
    uint32_t t = video_tic();
    if (!deja) convertit(&source);
    temps.conversion += video_tic() - t;
    t = video_tic();
    if (e) ecran_interface(e);
    temps.interface += video_tic() - t;
    t = video_tic();
    if (nouvelle_place || e || interface_avant) montre_lignes(0, (int)toile.height);
    else montre_lignes(vy, vh);
    temps.copie += video_tic() - t;             /* V1.23.1: the copy to the kernel's image, apart. */
    xo->gfx_present();
    temps.ecran += video_tic() - t;
    interface_avant = e != 0;
    if (vue != f) {
        av_frame_unref(vue);
        av_frame_ref(vue, f);
    }
    vue_la = 1;
    return 1;
}

static void donne_le_son(int pause) {
    if (pause) return;
    for (int k = 0; k < 6; ++k) {
        uint32_t n;
        const int16_t *p = son_morceau(XO_PCM_MOST, &n);
        if (!n) return;
        uint32_t pris = xo->sound_pcm(p, n, (u32)son_frequence(), 2);
        son_pris(pris);
        if (pris < n) return;
    }
}

/* ---- the measures, in the journal (never the film's name) ---- */
static unsigned en_ms(uint32_t tics) { return (unsigned)(tics / VIDEO_TICS_MS); }
static unsigned par(uint32_t tics, unsigned combien) { return combien ? (unsigned)(tics / VIDEO_TICS_MS / combien) : 0; }

static void journal_debut(void) {
    char ligne[96], quoi[64];
    xo->clear();                                /* The hidden text screen: only the last measures. */
    snprintf(quoi, sizeof(quoi), "%s %dX%d %d,%02d IPS", media.image, media.largeur, media.hauteur,
             media.images_par_seconde_x100 / 100, media.images_par_seconde_x100 % 100);
    snprintf(ligne, sizeof(ligne), "VIDEO : %s\n", quoi);
    xo->puts(ligne);
    snprintf(ligne, sizeof(ligne), "VIDEO : %s, SON %s, %u TACHES\n", media.conteneur, media.son[0] ? media.son : "AUCUN",
             (unsigned)xo->tasks);
    xo->puts(ligne);
    memset(&mesure, 0, sizeof(mesure));
    memset(&temps, 0, sizeof(temps));
}

/* Every 5 s: what was shown and dropped, and the milliseconds a picture took at each stage. */
static void journal_mesures(unsigned montrees, unsigned sautees, int allege, uint32_t duree_ms) {
    char ligne[96];
    xo->clear();
    unsigned images = mesure.images, occupe = duree_ms > temps.dodo_ms ? (unsigned)((duree_ms - temps.dodo_ms) * 100u / duree_ms) : 0;
    snprintf(ligne, sizeof(ligne), "VIDEO 5S : DECODEES %u MONTREES %u LAISSEES %u ALLEGE %d\n", images, montrees,
             sautees, allege);
    xo->puts(ligne);
    snprintf(ligne, sizeof(ligne), "VIDEO MS/IMAGE : DECODE %u+%u SON %u LECTURE %u\n",
             par(mesure.image_envoi, images), par(mesure.image_recu, images), par(mesure.son, images),
             par(mesure.lecture, images));
    xo->puts(ligne);
    snprintf(ligne, sizeof(ligne), "VIDEO MS/IMAGE : CONVERSION %u ECRAN %u, MS/5S : SON DONNE %u\n",
             par(temps.conversion, montrees), par(temps.ecran, montrees), en_ms(temps.son_donne));
    xo->puts(ligne);
    snprintf(ligne, sizeof(ligne), "VIDEO : OCCUPE %u %%, RETARD %u MS, LU %u KO/S, %u TOURS\n", occupe,
             (unsigned)temps.retard_ms, (unsigned)(mesure.octets / 1024u * 1000u / (duree_ms ? duree_ms : 1)),
             (unsigned)temps.tours);
    xo->puts(ligne);
    /* V1.23.1: how many threads decode, whether the colours go through the vectors, and the screen's part
     * that is the copy to the kernel's image (the rest: the wait for the screen's blank, and showing). */
    snprintf(ligne, sizeof(ligne), "VIDEO : FILS %d, VECTEURS %s, COPIE %u MS/IMAGE, INTERFACE %u\n",
             video_fils_pris(), image_rapide() ? "OUI" : "NON", par(temps.copie, montrees), en_ms(temps.interface));
    xo->puts(ligne);
    /* V1.25.0: how many of the pictures shown went by the graphics chip. */
    snprintf(ligne, sizeof(ligne), "VIDEO : PAR LA PUCE %u SUR %u%s\n", (unsigned)temps_par_la_puce, (unsigned)montrees,
             puce.abandon ? " (ABANDONNEE)" : !puce.image[0] ? " (PAS DEMANDEE)" : "");
    xo->puts(ligne);
    temps_par_la_puce = 0;
    memset(&mesure, 0, sizeof(mesure));
    memset(&temps, 0, sizeof(temps));
}

static void titre_de(const char *nom, char *titre, size_t place) {
    snprintf(titre, place, "%s", nom);
    char *point = strrchr(titre, '.');
    if (point && point != titre) *point = 0;
}

/* V1.40.0: the document's whole size (version 17: a DVD's film may pass 4 GiB), and what CINEMA.SAV keeps it by
 * beside its name: its size's low word (doc_name says 0xffffffff for every film of 4 GiB or more). */
static uint64_t taille_entiere(uint32_t taille, uint32_t *cle) {
    uint32_t haut = 0, bas = taille;
    if (xo->version >= 17u) bas = xo->doc_size_far(&haut);
    *cle = bas;
    return ((uint64_t)haut << 32) | bas;
}

static int film(const char *nom, uint32_t taille_nom) {
    uint32_t taille;
    uint64_t tout = taille_entiere(taille_nom, &taille);
    char titre[160], format[96], pourquoi[160];
    titre_de(nom, titre, sizeof(titre));
    vue_la = interface_avant = 0;
    prete = 0;
    prete_puce = puce.avant = 0;                /* V1.25.0: the messages are the canvas's. */
    ecran_message(titre, "Ouverture de la vid\xe9o...", "", 0);
    montre_tout();
    if (!media_ouvre(tout, lire_document, pourquoi, sizeof(pourquoi))) {
        media_ferme();
        ecran_message(titre, "Cette vid\xe9o ne peut pas \xeatre lue.", pourquoi, 1);
        montre_tout();
        return attend_sortie();
    }
    if (media.son[0]) snprintf(format, sizeof(format), "%s \xb7 %d x %d \xb7 %s", media.image, media.largeur, media.hauteur, media.son);
    else snprintf(format, sizeof(format), "%s \xb7 %d x %d", media.image, media.largeur, media.hauteur);
    son_vide(0);

    /* Where it was left: go on from there? V1.20.0: opened again where it was, without the question. */
    int64_t reprise = reprise_cherche(nom, taille), position = 0;
    if (relance_ms >= 0) {
        if (relance_ms > 0 && media_cherche(relance_ms)) position = relance_ms;
        relance_ms = -1;
    } else if (reprise > 0 && (!media.duree_ms || reprise < media.duree_ms)) {
        ecran_reprise(titre, reprise, media.duree_ms);
        montre_tout();
        tenus = 0xffffffffu;
        for (;;) {
            u32 a = appuis();
            int o = ordre_de(xo->orders());
            if (o >= 0) { media_ferme(); return o; }
            if (a & (XO_PAD_A | XO_PAD_START)) { position = reprise; break; }
            if (a & XO_PAD_B) break;
            xo->sleep_ms(20);
        }
        if (position && !media_cherche(position)) position = 0;
        ecran_message(titre, position ? "Reprise de la lecture..." : "Lecture depuis le d\xe9" "but...", "", 0);
        montre_tout();
    }

    struct etat_ecran e;
    memset(&e, 0, sizeof(e));
    e.titre = titre;
    e.format = format;
    e.image = media.image;
    e.son = media.son;
    e.conteneur = media.conteneur;
    e.duree_ms = media.duree_ms;
    e.largeur = media.largeur;
    e.hauteur = media.hauteur;
    e.ips_x100 = media.images_par_seconde_x100;
    e.cible_ms = -1;
    e.memoire_total_mo = memoire_mo;
    e.vectoriel = !vectoriel ? 0 : media_vectoriel_actif() ? 1 : 2;
    /* V1.23.0: the volume as last left. */
    uint32_t garde = (reprise_reglages() & REGLAGE_VOLUME_MASQUE) >> REGLAGE_VOLUME_DECALAGE;
    int volume = garde && garde <= SON_CRANS + 1u ? (int)garde - 1 : SON_CRANS;
    son_volume(volume);
    e.volume = volume;

    int pause = 0, fin = 0, infos = 0, resultat = QUITTER, erreur = 0;
    /* V1.23.1: the lightening starts where this kind of film needs it (media_allege_depart); one step is
     * given back after 8 s without a late picture, and when that step had to be taken again within 20 s it
     * is never given back for this film: no stumble every few seconds. */
    int allege = media_allege_depart(), allege_plancher = 0;
    u32 allege_rendu = 0, allege_rendu_la = 0;
    /* V1.23.3: whose fault a late picture is. On the console V1.23.2 took every late picture with another
     * waiting behind it for the screen's fault: but this thread was the late one, held 20 ms a picture by
     * the decoder's threads, and a 720p film was given back its loop filter and lost half its pictures.
     * What counts is the part of the last two seconds this thread spent in the decoder (media_tics_decodage):
     * more than a third, and late pictures are the decoding's; less than a sixth for eight seconds, and
     * there is room to give a step back. */
    uint32_t bilan_tic = video_tic(), bilan_decodage = media_tics_decodage;
    media_allege(allege);
    /* V1.23.1: the sound waits for the pictures at the start and after each jump (on the console a 720p
     * film started 1.5 s behind its sound and dropped pictures for twenty seconds to catch up): none is
     * given until the queue of pictures is full, the pictures are over, or three seconds have passed. */
    int amorce = 1;
    u32 amorce_depuis = xo->uptime_ms();
    unsigned mesure_montrees = 0, mesure_sautees = 0;
    uint32_t mesure_depuis = xo->uptime_ms();
    journal_debut();
    /* V1.25.1 (seen on the console with V1.25.0: 48 pictures shown of 116 in a film's first five seconds,
     * all of them once the interface had left): the interface stays one second when a film starts, not
     * four (where the film is taken up again is still seen). With it over the picture the processor makes,
     * enlarges and copies each one; without it the graphics chip shows them. Any button brings it for four
     * seconds, as before. */
    u32 interface_jusqu_a = xo->uptime_ms() + 1000u, cible_depuis = 0, derniere_vue = xo->uptime_ms();
    u32 retards = 0, vues_compte = 0, bilan_depuis = xo->uptime_ms(), bon_depuis = xo->uptime_ms();
    int64_t cible = -1;
    /* Without sound, or before it: the console's clock, set by the first picture. */
    int64_t base_ms = -1;
    u32 base_horloge = 0;
    int derriere = 0;
    tenus = 0xffffffffu;

    for (;;) {
        u32 maintenant = xo->uptime_ms(), a = appuis(), ordres = xo->orders();
        int o = ordre_de(ordres);
        if (o >= 0) { resultat = o; break; }
        if ((ordres & XO_ORDER_BEHIND) && !derriere) {  /* Behind the menu: paused, nothing drawn. */
            derriere = 1;
            pause = 1;
        } else if (!(ordres & XO_ORDER_BEHIND) && derriere) {
            derriere = 0;
            interface_jusqu_a = maintenant + 4000u;
            if (vue_la) {
                e.position_ms = position;
                e.pause = pause;
                e.fin = fin;
                e.infos = infos;
                dessine(vue, &e, 0);
            }
        }
        if ((ordres & 0xffu) == XO_ORDER_PAUSE) a |= XO_PAD_A;
        if (derriere) { xo->sleep_ms(50); continue; }
        int change = 0;
        if (a) { interface_jusqu_a = maintenant + 4000u; change = 1; }
        if (a & XO_PAD_B) break;
        if (fin && (a & (XO_PAD_A | XO_PAD_START))) {   /* Again from the start. */
            media_cherche(0);
            fin = pause = 0;
            position = 0;
            base_ms = -1;
            amorce = 1;
            amorce_depuis = maintenant;
        } else if (a & (XO_PAD_A | XO_PAD_START)) {
            pause = !pause;
            if (!pause) {
                base_ms = -1;                   /* The console's clock starts again from the picture. */
                interface_jusqu_a = maintenant; /* V1.25.1: and the interface leaves at once: the chip's way again. */
            }
        }
        if (a & XO_PAD_Y) infos = !infos;
        if ((a & (XO_PAD_UP | XO_PAD_DOWN)) && !fin) {        /* V1.23.0: the volume, kept with the film's place. */
            volume += (a & XO_PAD_UP) ? 1 : -1;
            if (volume < 0) volume = 0;
            if (volume > SON_CRANS) volume = SON_CRANS;
            son_volume(volume);
            e.volume = volume;
            reprise_reglages_garde((reprise_reglages() & ~REGLAGE_VOLUME_MASQUE)
                                   | ((uint32_t)(volume + 1) << REGLAGE_VOLUME_DECALAGE));
        }
        if ((a & XO_PAD_X) && infos) {          /* V1.20.0: the vector unit switched, the film opened again. */
            vectoriel = !vectoriel;
            reprise_regle(&sauvegarde, vectoriel ? reprise_reglages() & ~REGLAGE_SANS_VECTORIEL
                                                 : reprise_reglages() | REGLAGE_SANS_VECTORIEL);
            media_vectoriel(vectoriel);
            image_vectoriel(vectoriel);
            relance_ms = fin ? 0 : position;
            resultat = RELANCE;
            break;
        }
        int64_t pas = 0;
        if (a & XO_PAD_LEFT) pas -= 10000;
        if (a & XO_PAD_RIGHT) pas += 10000;
        if (a & XO_PAD_LB) pas -= 60000;
        if (a & XO_PAD_RB) pas += 60000;
        if (a & BOUTON_LT) pas -= 300000;
        if (a & BOUTON_RT) pas += 300000;
        if (pas && !fin) {
            cible = (cible >= 0 ? cible : position) + pas;
            if (cible < 0) cible = 0;
            if (media.duree_ms > 0 && cible > media.duree_ms - 1000) cible = media.duree_ms > 1000 ? media.duree_ms - 1000 : 0;
            cible_depuis = maintenant;
        }
        if (cible >= 0 && maintenant - cible_depuis > 400u) {   /* The presses have stopped: go there. */
            if (media_cherche(cible)) position = cible;
            cible = -1;
            base_ms = -1;
            change = 1;
            amorce = 1;
            amorce_depuis = maintenant;
        }

        /* Decode ahead, a few tens of milliseconds at most (V1.23.1: by the processor's own clock, not a
         * request to the kernel at each step; less once a picture waits, so that it is shown on time). */
        uint32_t travail = video_tic(), son_a = travail;
        int encore = 0;                         /* Work was left for the next turn. */
        for (;;) {
            int r = media_travaille(!pause || !vue_la || media_images_en_attente() == 0);
            if (r < 0) { erreur = 1; break; }
            if (!r) break;
            uint32_t t = video_tic();
            if (t - travail > (media_images_en_attente() ? 12u : 30u) * VIDEO_TICS_MS) { encore = 1; break; }
            /* The sound every 8 ms at most, not at each step: each time is a request to the kernel, and the
             * kernel holds a third of a second of it. */
            if (t - son_a > 8u * VIDEO_TICS_MS) { donne_le_son(pause || amorce); son_a = t; }
        }
        if (erreur) break;
        if (amorce && (media_images_pleines() || pause || maintenant - amorce_depuis > 3000u)) amorce = 0;
        uint32_t t_son = video_tic();
        donne_le_son(pause || amorce);
        temps.son_donne += video_tic() - t_son;
        ++temps.tours;

        /* The clock: the sound heard, or the console's. */
        int64_t horloge = media_a_du_son() ? son_horloge(xo->sound_waiting()) : -1;
        if (horloge >= 0) horloge -= media.depart_ms;
        int64_t ms;
        AVFrame *f = media_image(&ms);
        if (f && ms >= 0) ms -= media.depart_ms;
        if (horloge < 0 && f) {
            if (base_ms < 0 || pause) { base_ms = ms >= 0 ? ms : position; base_horloge = maintenant; }
            horloge = base_ms + (int64_t)(maintenant - base_horloge);
        }
        int montrer_interface = pause || fin || infos || cible >= 0 || (int)(interface_jusqu_a - maintenant) > 0;
        e.position_ms = position;
        e.cible_ms = cible;
        e.pause = pause;
        e.fin = fin;
        e.infos = infos;
        e.memoire_mo = video_heap_used() >> 20;

        int montree = 0;                        /* V1.23.2: a picture was shown this turn. */
        if (f && (!pause || !vue_la || ms < 0 || cible >= 0)) {
            if (ms < 0 || ms <= horloge + 15 || !vue_la || pause) {
                /* Late by more than 120 ms. V1.23.1: left only when a newer picture already waits (it will
                 * be shown instead), or, more than 400 ms behind, to keep four pictures a second as before;
                 * else shown late rather than not at all (showing one no longer costs the decoders anything). */
                int64_t retard = ms >= 0 && horloge >= 0 ? horloge - ms : 0;
                int en_retard = vue_la && !pause && retard > 120 && (media_images_en_attente() > 1
                                                 || (retard > 400 && maintenant - derniere_vue < 250u));
                if (retard > 120) ++retards;        /* Whose fault: seen every two seconds, below. */
                if (en_retard) {
                    ++e.sautees;
                } else {
                    if (ms >= 0) position = ms;
                    if (ms >= 0 && horloge > ms && (uint32_t)(horloge - ms) > temps.retard_ms)
                        temps.retard_ms = (uint32_t)(horloge - ms);
                    e.position_ms = position;
                    dessine(f, montrer_interface ? &e : 0, media_image_serie());
                    ++e.montrees;
                    derniere_vue = maintenant;
                    change = 0;
                    montree = 1;
                }
                ++vues_compte;
                media_image_vue();
            }
        } else if (change || (montrer_interface != interface_avant && vue_la)) {
            if (vue_la) dessine(vue, montrer_interface ? &e : 0, 0);
        }

        /* Too slow: decoding made lighter, a step at a time, and back when it keeps up. */
        if (maintenant - bilan_depuis > 2000u) {
            uint32_t duree = video_tic() - bilan_tic, dans = media_tics_decodage - bilan_decodage;
            int decodage_lent = duree && dans > duree / 3u;         /* This thread was mostly in the decoder. */
            if (duree && dans > duree / 6u) bon_depuis = maintenant;     /* No room to give a step back. */
            bilan_tic = video_tic();
            bilan_decodage = media_tics_decodage;
            if (vues_compte && retards * 4u > vues_compte && decodage_lent && allege < ALLEGE_MOST) {
                if (allege_rendu_la && maintenant - allege_rendu < 20000u) allege_plancher = allege + 1;
                media_allege(++allege);
                bon_depuis = maintenant;
            } else if (!retards && allege > allege_plancher && maintenant - bon_depuis > 8000u) {
                media_allege(--allege);
                bon_depuis = maintenant;
                allege_rendu = maintenant;
                allege_rendu_la = 1;
            }
            retards = vues_compte = 0;
            bilan_depuis = maintenant;
        }

        if (!fin && media_fini() && !son_attente() && xo->sound_waiting() == 0) {
            fin = 1;
            pause = 1;
            if (media.duree_ms > position) position = media.duree_ms;
            if (vue_la) { e.position_ms = position; e.fin = 1; e.pause = 1; dessine(vue, &e, 0); }
        }
        /* Every 5 s of playing: the measures in the journal. */
        if (maintenant - mesure_depuis >= 5000u) {
            if (!pause && !fin) journal_mesures(e.montrees - mesure_montrees, e.sautees - mesure_sautees, allege,
                                                maintenant - mesure_depuis);
            else { memset(&mesure, 0, sizeof(mesure)); memset(&temps, 0, sizeof(temps)); }
            mesure_montrees = e.montrees;
            mesure_sautees = e.sautees;
            mesure_depuis = maintenant;
        }
        /* V1.23.2: while the kernel shows the picture, the next one's points are made (no request to the
         * kernel in between: it would wait for the picture to be shown). */
        if (!pause && !fin && cible < 0) prepare_la_suivante(horloge);
        /* Nothing more to do now: rest until the next picture is due (the screen and USB live meanwhile).
         * V1.23.2: not in a turn that showed a picture (the kernel is still showing it: the rest would
         * only start after, and last too long); the next turn sees the time as it is. */
        if (pause) {
            xo->sleep_ms(20);
        } else if (!encore && !montree) {
            int64_t prochaine, attente = 5;
            if (media_image(&prochaine) && prochaine >= 0 && horloge >= 0) attente = prochaine - media.depart_ms - horloge - 2;
            if (attente > 0) {
                xo->sleep_ms((u32)(attente > 15 ? 15 : attente));
                temps.dodo_ms += (uint32_t)(attente > 15 ? 15 : attente);
            }
        }
    }
    if (erreur) {
        ecran_message(titre, "La lecture s'est arr\xeat\xe9" "e.", "Le fichier n'est plus lisible (cl\xe9 ou disque retir\xe9 ?).", 1);
        montre_tout();
        resultat = attend_sortie();
    }
    reprise_note(&sauvegarde, nom, taille, fin ? media.duree_ms : position, media.duree_ms);
    media_ferme();
    av_frame_unref(vue);
    vue_la = 0;
    return resultat;
}

/* ---- the program ---- */
static u32 run(const struct xo_api *given) {
    char nom[256];
    xo = given;
    uint32_t taille = xo->doc_name(nom, sizeof(nom));
    toile.width = xo->width;
    toile.height = xo->height;
    toile.points = xo->memory_take(toile.width * toile.height * 4u);
    puce_memoire();                             /* V1.25.0: before the heap takes what is left. */
    uint32_t memoire = 0;
    void *tas = 0;
    for (uint32_t mo = 160u; mo >= 32u && !tas; mo -= 16u) {
        tas = xo->memory_take(mo << 20);
        if (tas) memoire = mo;
    }
    if (!toile.points || !tas) {
        xo->clear();
        xo->color(XO_COLOR_RED);
        xo->puts("CINEMA.XOA : PAS ASSEZ DE MEMOIRE LIBRE.\n");
        xo->color(XO_COLOR_WHITE);
        xo->puts("FERMEZ LES AUTRES PROGRAMMES, PUIS RECOMMENCEZ.\n\nB : QUITTER\n");
        while (!(appuis() & XO_PAD_B)) xo->sleep_ms(30);
        return 0;
    }
    video_heap(tas, (size_t)memoire << 20);
    memoire_mo = memoire;
    image_oublie();
    vue_la = interface_avant = 0;
    tenus = 0xffffffffu;
    vue = av_frame_alloc();
    xo->gfx_start(0);
    if (!vue || !son_prepare()) video_fatal("memoire");
    if (!taille) {
        ecran_message("Cin\xe9ma", "Aucune vid\xe9o n'a \xe9t\xe9 ouverte.",
                      "Choisissez une vid\xe9o dans l'explorateur des fichiers, puis A.", 1);
        montre_tout();
        attend_sortie();
        xo->gfx_end();
        return 0;
    }
    reprise_lit(&sauvegarde);
    /* V1.20.0: the vector unit as last chosen; X held when the film was chosen cuts it (and keeps that). */
    struct xo_pad_state tenu;
    vectoriel = !(reprise_reglages() & REGLAGE_SANS_VECTORIEL);
    if (vectoriel && xo->pad(&tenu) && (tenu.buttons & XO_PAD_X)) {
        vectoriel = 0;
        reprise_regle(&sauvegarde, reprise_reglages() | REGLAGE_SANS_VECTORIEL);
    }
    media_vectoriel(vectoriel);
    image_vectoriel(vectoriel);
    relance_ms = -1;
    for (;;) {
        int suite = film(nom, taille);
        if (suite == QUITTER) break;
        if (suite == RELANCE) continue;
        if (suite == NOUVELLE) {
            taille = xo->doc_name(nom, sizeof(nom));
        } else {
            u32 ou[2];
            uint32_t t = xo->doc_next(suite == SUIVANTE ? 1 : -1, nom, sizeof(nom), ou);
            if (t) taille = t;
        }
        if (!taille) break;
    }
    av_frame_free(&vue);
    xo->gfx_end();
    return 0;
}

XO_APP(run);
