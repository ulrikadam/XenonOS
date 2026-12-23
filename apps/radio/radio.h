/* RADIO.XOA (V1.88.0): what main.c and reseau.c share. reseau.c alone sees BOUSSOLE.XOA's navigue.h (and the
 * letters of VIDEO.XOA it brings); main.c sees PULSAR.XOA's drawing and letters. */
#ifndef RADIO_H
#define RADIO_H
#include <stddef.h>
#include <stdint.h>

/* main.c: the kernel's services the connections need. */
uint32_t radio_k_ouvre(const char *hote, uint32_t port);
uint32_t radio_k_etat(uint32_t c);
uint32_t radio_k_envoie(uint32_t c, const void *octets, uint32_t combien);
uint32_t radio_k_recoit(uint32_t c, void *dans, uint32_t place);
void radio_k_ferme(uint32_t c);
uint32_t radio_k_alea(void *dans, uint32_t combien);
uint32_t radio_k_heure(void);
uint32_t radio_k_fichier(const char *nom, uint32_t ou, void *dans, uint32_t combien);
uint32_t radio_k_ms(void);

/* reseau.c: text. */
void radio_copie(char *to, size_t room, const char *from);
/* UTF-8 made Latin-1 (the interface's letters); '?' for what it cannot say; text that is not UTF-8 is kept. */
void radio_latin1(char *to, size_t room, const char *from, size_t bytes);

/* reseau.c: one GET over http or https, without waiting, its redirections, chunks and ICY titles followed.
 * Two at once: HTTP_SON (the station's sound) and HTTP_LISTE (the directory), each on its own connection. */
enum { HTTP_SON, HTTP_LISTE };
enum { H_RIEN, H_EN_COURS, H_CORPS, H_FINI, H_ERREUR };
typedef void (*http_corps_f)(const unsigned char *octets, size_t combien);
typedef size_t (*http_place_f)(void);           /* What the body may still take; 0 for no limit. */
int rh_commence(int qui, const char *adresse, int icy, http_corps_f corps, http_place_f place);
void rh_tour(int qui);
void rh_ferme(int qui);
int rh_etat(int qui);
const char *rh_erreur(int qui);
const char *rh_type(int qui);                 /* Content-Type, lower case. */
const char *rh_titre(int qui);                /* The last ICY title (Latin-1), "" when none. */
int rh_titre_neuf(int qui);                   /* 1 once after a new title. */
size_t rh_recu(int qui);                      /* Bytes of the body that came. */
int rh_est_liste(int qui);                    /* A playlist (.m3u, .pls, HLS) rather than sound. */
int radio_ferme(const char *erreur);            /* The error says that Internet is closed. */

#endif
