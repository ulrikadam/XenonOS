/* For tests/test_v1871.py: MAJ.XOA's reading of CACERT.PEM (apps/navigue/flux.c and the shared C library),
 * alone on the PC, with or without the heap MAJ.XOA gives the library (V1.87.1). */
#include "../../apps/navigue/navigue.h"
#include "../../apps/video/video.h"
#include <stdint.h>
#include <string.h>

static const uint8_t *contenu;
static uint32_t taille;
static uint8_t tas[8u << 20];

uint32_t video_milliseconds(void) { return 0; }
_Noreturn void video_fatal(const char *why) { (void)why; for (;;) __builtin_trap(); }
const char *reseau_pourquoi(uint32_t etat) { (void)etat; return ""; }

static uint32_t f_rien(void) { return 0; }
static uint32_t f_ouvre(const char *h, uint32_t p) { (void)h; (void)p; return 0; }
static uint32_t f_etat(uint32_t c) { (void)c; return 0; }
static uint32_t f_envoie(uint32_t c, const void *o, uint32_t n) { (void)c; (void)o; (void)n; return 0; }
static uint32_t f_recoit(uint32_t c, void *o, uint32_t n) { (void)c; (void)o; (void)n; return 0; }
static void f_ferme(uint32_t c) { (void)c; }
static uint32_t f_alea(void *o, uint32_t n) { memset(o, 7, n); return n; }
static uint32_t f_fichier(const char *nom, uint32_t ou, void *o, uint32_t n) {
    if (strcmp(nom, "CACERT.PEM") || !contenu || ou >= taille) return 0;
    if (n > taille - ou) n = taille - ou;
    memcpy(o, contenu + ou, n);
    return n;
}
static const struct reseau services = {f_ouvre, f_etat, f_envoie, f_recoit, f_ferme, f_alea, f_rien, f_fichier, f_rien};
const struct reseau *reseau = &services;

int essai_certificats(const uint8_t *pem, uint32_t octets, int avec_tas) {
    contenu = pem;
    taille = octets;
    if (avec_tas) video_heap(tas, sizeof(tas));
    return flux_certificats();
}
