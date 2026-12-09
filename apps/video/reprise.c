/* VIDEO.XOA's places (V1.19.0): where each film was left, so that the
 * player offers to go on from there the next time it is opened. Kept in
 * the program's save, VIDEO.SAV (496 bytes at most): a mark, then up to 30
 * films, the latest first, each known by a sum of its name and its size
 * (the name itself is never kept). A film left in its first or its last
 * half minute is forgotten. V1.20.0: then a word of settings, at byte 488
 * (0 in a blank or older save): the save is always written whole. */
#include "video.h"
#include <string.h>

#define MARQUE 0x58565231u                      /* "XVR1" */
#define PLACES 30
#define MARGE_MS 30000

struct place {
    uint32_t nom, taille, seconde, duree;
};

static struct {
    uint32_t marque, nombre;
    struct place places[PLACES];
    uint32_t reglages;
} carnet;

_Static_assert(sizeof(carnet) == 492, "the settings at byte 488, within the save's 496 bytes");

static uint32_t empreinte(const char *nom) {      /* FNV-1a, the case aside. */
    uint32_t h = 2166136261u;
    for (; *nom; ++nom) {
        uint8_t c = (uint8_t)*nom;
        if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 'a' + 'A');
        h = (h ^ c) * 16777619u;
    }
    return h;
}

void reprise_lit(const struct reprise_acces *acces) {
    memset(&carnet, 0, sizeof(carnet));
    uint32_t n = acces->lit(&carnet, sizeof(carnet));
    if (n < 8u || carnet.marque != MARQUE || carnet.nombre > PLACES || n < 8u + carnet.nombre * sizeof(struct place)) {
        memset(&carnet, 0, sizeof(carnet));
        carnet.marque = MARQUE;
    }
    if (n < sizeof(carnet)) carnet.reglages = 0;
}

uint32_t reprise_reglages(void) { return carnet.reglages; }

void reprise_reglages_garde(uint32_t reglages) { carnet.reglages = reglages; }

/* Changes the settings and writes the save. 1 when written. */
int reprise_regle(const struct reprise_acces *acces, uint32_t reglages) {
    carnet.reglages = reglages;
    carnet.marque = MARQUE;
    return (int)acces->ecrit(&carnet, sizeof(carnet));
}

/* Where this film was left, in ms; 0 when it was not. */
int64_t reprise_cherche(const char *nom, uint32_t taille) {
    uint32_t h = empreinte(nom);
    for (uint32_t i = 0; i < carnet.nombre; ++i)
        if (carnet.places[i].nom == h && carnet.places[i].taille == taille) return (int64_t)carnet.places[i].seconde * 1000;
    return 0;
}

/* Notes where the film is left (or forgets it, near its ends), then writes
 * the save. Returns 1 when it was written, 0 without VIDEO.SAV. */
int reprise_note(const struct reprise_acces *acces, const char *nom, uint32_t taille, int64_t position_ms,
                 int64_t duree_ms) {
    uint32_t h = empreinte(nom), garde = 1;
    if (position_ms < MARGE_MS || (duree_ms > 0 && position_ms > duree_ms - MARGE_MS)) garde = 0;
    uint32_t n = 0;
    struct place nouvelle = {h, taille, (uint32_t)(position_ms / 1000), (uint32_t)(duree_ms > 0 ? duree_ms / 1000 : 0)};
    struct place autres[PLACES];
    for (uint32_t i = 0; i < carnet.nombre; ++i)
        if (!(carnet.places[i].nom == h && carnet.places[i].taille == taille)) autres[n++] = carnet.places[i];
    uint32_t total = 0;
    if (garde) carnet.places[total++] = nouvelle;
    for (uint32_t i = 0; i < n && total < PLACES; ++i) carnet.places[total++] = autres[i];
    carnet.nombre = total;
    carnet.marque = MARQUE;
    for (uint32_t i = total; i < PLACES; ++i) memset(&carnet.places[i], 0, sizeof(carnet.places[i]));
    return (int)acces->ecrit(&carnet, sizeof(carnet));
}
