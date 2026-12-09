/* NAVIGUE.XOA's connection to a server (V1.21.0): plain, or TLS by
 * BearSSL 0.6 (MIT, third_party/bearssl, unchanged), driven without ever
 * waiting: each turn moves the bytes the kernel has (version 14) through
 * BearSSL's engine. The certificates are checked against the authorities
 * of CACERT.PEM, beside NAVIGUE.XOA (no file: no https), at the time of the
 * console's clock. */
#include "navigue.h"
#include "bearssl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CACERT "CACERT.PEM"
#define CACERT_MOST (4u << 20)
#define DAYS_TO_1970 719528u                    /* BearSSL counts days from 1 January of year 0. */
#define BUILT_UNIX 1796601600u                  /* 7 December 2026: the clock is never trusted before. */

static struct {
    int etat, https, pret, vide;
    uint32_t c;
    char erreur[200];
} f;

static br_ssl_client_context cc;
static br_x509_minimal_context xc;
static unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];

/* ---- the authorities, read once from CACERT.PEM ---- */
static br_x509_trust_anchor *ancres;
static size_t ancres_nombre, ancres_place;
static int ancres_lues;                         /* 0 not yet, 1 read (maybe none), -1 no file. */

struct tampon { u8 *octets; size_t taille, place; int trop; };

static void ajoute(void *ctx, const void *src, size_t len) {
    struct tampon *t = (struct tampon *)ctx;
    if (t->trop) return;
    if (t->taille + len > t->place) {
        size_t place = t->place ? t->place * 2 : 4096;
        while (place < t->taille + len) place *= 2;
        if (place > (1u << 20)) { t->trop = 1; return; }
        u8 *plus = (u8 *)realloc(t->octets, place);
        if (!plus) { t->trop = 1; return; }
        t->octets = plus;
        t->place = place;
    }
    memcpy(t->octets + t->taille, src, len);
    t->taille += len;
}

static void *copie(const void *src, size_t len) {
    void *p = malloc(len ? len : 1);
    if (p && len) memcpy(p, src, len);
    return p;
}

/* One certificate (DER): an authority, its name and its key kept. */
static void ancre(const u8 *der, size_t len) {
    struct tampon dn = {0, 0, 0, 0};
    br_x509_decoder_context dc;
    br_x509_decoder_init(&dc, ajoute, &dn);
    br_x509_decoder_push(&dc, der, len);
    const br_x509_pkey *pk = br_x509_decoder_get_pkey(&dc);
    if (!pk || dn.trop || !dn.taille) { free(dn.octets); return; }
    if (ancres_nombre == ancres_place) {
        size_t place = ancres_place ? ancres_place * 2 : 64;
        br_x509_trust_anchor *plus = (br_x509_trust_anchor *)realloc(ancres, place * sizeof(*ancres));
        if (!plus) { free(dn.octets); return; }
        ancres = plus;
        ancres_place = place;
    }
    br_x509_trust_anchor *a = &ancres[ancres_nombre];
    memset(a, 0, sizeof(*a));
    a->dn.data = dn.octets;
    a->dn.len = dn.taille;
    a->flags = br_x509_decoder_isCA(&dc) ? BR_X509_TA_CA : 0;
    a->pkey.key_type = pk->key_type;
    if (pk->key_type == BR_KEYTYPE_RSA) {
        a->pkey.key.rsa.n = (unsigned char *)copie(pk->key.rsa.n, pk->key.rsa.nlen);
        a->pkey.key.rsa.nlen = pk->key.rsa.nlen;
        a->pkey.key.rsa.e = (unsigned char *)copie(pk->key.rsa.e, pk->key.rsa.elen);
        a->pkey.key.rsa.elen = pk->key.rsa.elen;
        if (!a->pkey.key.rsa.n || !a->pkey.key.rsa.e) return;
    } else if (pk->key_type == BR_KEYTYPE_EC) {
        a->pkey.key.ec.curve = pk->key.ec.curve;
        a->pkey.key.ec.q = (unsigned char *)copie(pk->key.ec.q, pk->key.ec.qlen);
        a->pkey.key.ec.qlen = pk->key.ec.qlen;
        if (!a->pkey.key.ec.q) return;
    } else {
        free(dn.octets);
        return;
    }
    ++ancres_nombre;
}

/* An object's name, as BearSSL 0.6 gives it: the dashes that end the line may still follow it. */
static int nom_pem(const char *nom, const char *voulu) {
    size_t n = strlen(voulu);
    if (strncmp(nom, voulu, n)) return 0;
    for (nom += n; *nom; ++nom)
        if (*nom != '-') return 0;
    return 1;
}

static void lis_ancres(void) {
    if (ancres_lues) return;
    br_pem_decoder_context pc;
    struct tampon objet = {0, 0, 0, 0};
    int dedans = 0, vu = 0;
    static u8 morceau[8192];
    br_pem_decoder_init(&pc);
    for (uint32_t ou = 0; ou < CACERT_MOST;) {
        uint32_t n = reseau->fichier(CACERT, ou, morceau, sizeof(morceau));
        if (!n) break;
        vu = 1;
        ou += n;
        size_t fait = 0;
        while (fait < n) {
            fait += br_pem_decoder_push(&pc, morceau + fait, n - fait);
            switch (br_pem_decoder_event(&pc)) {
            case BR_PEM_BEGIN_OBJ:
                objet.taille = 0;
                objet.trop = 0;
                dedans = nom_pem(br_pem_decoder_name(&pc), "CERTIFICATE")
                         || nom_pem(br_pem_decoder_name(&pc), "X509 CERTIFICATE");
                br_pem_decoder_setdest(&pc, dedans ? ajoute : 0, dedans ? &objet : 0);
                break;
            case BR_PEM_END_OBJ:
                if (dedans && !objet.trop && objet.taille) ancre(objet.octets, objet.taille);
                dedans = 0;
                break;
            case BR_PEM_ERROR:
                dedans = 0;
                br_pem_decoder_init(&pc);       /* A damaged one: the next ones still read. */
                break;
            default:
                break;
            }
        }
        if (n < sizeof(morceau)) break;
    }
    free(objet.octets);
    ancres_lues = vu ? 1 : -1;
}

int flux_certificats(void) {
    lis_ancres();
    return ancres_lues < 0 ? -1 : (int)ancres_nombre;
}

/* ---- the connection ---- */

static int erreur(const char *pourquoi) {
    size_t n = strlen(pourquoi);
    if (n >= sizeof(f.erreur)) n = sizeof(f.erreur) - 1;
    memcpy(f.erreur, pourquoi, n);
    f.erreur[n] = 0;
    if (f.c) reseau->ferme(f.c);
    f.c = 0;
    return f.etat = FLUX_ERREUR;
}

const char *flux_erreur(void) { return f.erreur; }

int flux_ouvre(const struct url *u) {
    flux_ferme();
    memset(&f, 0, sizeof(f));
    f.https = u->https;
    if (f.https) {
        lis_ancres();
        if (ancres_lues < 0)
            return erreur("Pas de certificats d'autorit\xe9s : copiez CACERT.PEM \xe0 c\xf4t\xe9 de BOUSSOLE.XOA "
                          "(voir docs/NAVIGATEUR.md).");
        if (!ancres_nombre) return erreur("CACERT.PEM ne contient aucun certificat lisible.");
        br_ssl_client_init_full(&cc, &xc, ancres, ancres_nombre);
        br_ssl_engine_set_buffer(&cc.eng, iobuf, sizeof(iobuf), 1);
        uint32_t maintenant = reseau->heure();
        if (maintenant < BUILT_UNIX) maintenant = BUILT_UNIX;
        br_x509_minimal_set_time(&xc, maintenant / 86400u + DAYS_TO_1970, maintenant % 86400u);
        u8 graine[32];
        uint32_t donne = reseau->alea(graine, sizeof(graine));
        uint32_t instant = reseau->ms();
        br_ssl_engine_inject_entropy(&cc.eng, graine, donne);
        br_ssl_engine_inject_entropy(&cc.eng, &instant, sizeof(instant));
        memset(graine, 0, sizeof(graine));
        if (!donne || !br_ssl_client_reset(&cc, u->hote, 0)) return erreur("TLS : impossible de commencer.");
    }
    f.c = reseau->ouvre(u->hote, u->port);
    if (!f.c) return erreur("Toutes les connexions de la console sont prises.");
    return f.etat = FLUX_EN_COURS;
}

static const char *tls_pourquoi(int code) {
    switch (code) {
    case BR_ERR_X509_NOT_TRUSTED:
        return "Le certificat du site n'est garanti par aucune autorit\xe9 de CACERT.PEM.";
    case BR_ERR_X509_EXPIRED:
        return "Le certificat du site est p\xe9rim\xe9 ou pas encore valable (l'heure de la console est-elle juste ?).";
    case BR_ERR_X509_BAD_SERVER_NAME:
        return "Le certificat du site est celui d'un autre nom.";
    case BR_ERR_BAD_VERSION:
    case BR_ERR_BAD_CIPHER_SUITE:
        return "Le site ne parle pas une version de TLS que la console conna\xeet.";
    default:
        return 0;
    }
}

int flux_avance(void) {
    if (f.etat != FLUX_EN_COURS && f.etat != FLUX_PRET) return f.etat;
    uint32_t net = reseau->etat(f.c);
    if (net == NET_NOM || net == NET_CONNEXION) return f.etat;
    if (!f.https) {
        if (net >= NET_FERME && net != NET_COUPE) return erreur(reseau_pourquoi(net));
        if ((net == NET_FINI || net == NET_COUPE) && f.vide) return f.etat = FLUX_FINI;
        return f.etat = FLUX_PRET;
    }
    br_ssl_engine_context *eng = &cc.eng;
    for (int tour = 0; tour < 8; ++tour) {
        unsigned st = br_ssl_engine_current_state(eng);
        if (st & BR_SSL_CLOSED) {
            int code = br_ssl_engine_last_error(eng);
            if (code == BR_ERR_OK) return f.etat = FLUX_FINI;
            const char *dit = tls_pourquoi(code);
            if (dit) return erreur(dit);
            char texte[64];
            snprintf(texte, sizeof(texte), "Erreur TLS n\xb0%d.", code);
            return erreur(texte);
        }
        if (st & (BR_SSL_SENDAPP | BR_SSL_RECVAPP)) f.pret = 1;
        int bouge = 0;
        if (st & BR_SSL_SENDREC) {
            size_t len;
            unsigned char *buf = br_ssl_engine_sendrec_buf(eng, &len);
            uint32_t n = reseau->envoie(f.c, buf, (uint32_t)(len > 65536u ? 65536u : len));
            if (n) { br_ssl_engine_sendrec_ack(eng, n); bouge = 1; }
        }
        if (st & BR_SSL_RECVREC) {
            size_t len;
            unsigned char *buf = br_ssl_engine_recvrec_buf(eng, &len);
            uint32_t n = reseau->recoit(f.c, buf, (uint32_t)(len > 65536u ? 65536u : len));
            if (n) { br_ssl_engine_recvrec_ack(eng, n); bouge = 1; }
            else if (net == NET_FINI || net == NET_COUPE) {
                /* Closed without TLS's farewell: many servers do; what came is kept (http.c knows its length). */
                if (f.pret && !(st & BR_SSL_RECVAPP)) return f.etat = FLUX_FINI;
                if (!f.pret) return erreur("Le site a coup\xe9 pendant la poign\xe9" "e de main TLS.");
            }
        }
        if (net >= NET_FERME && net != NET_COUPE) return erreur(reseau_pourquoi(net));
        if (!bouge) break;
    }
    return f.etat = f.pret ? FLUX_PRET : FLUX_EN_COURS;
}

size_t flux_ecrit(const void *octets, size_t combien) {
    if (f.etat != FLUX_PRET) return 0;
    if (!f.https) return reseau->envoie(f.c, octets, (uint32_t)(combien > 65536u ? 65536u : combien));
    br_ssl_engine_context *eng = &cc.eng;
    if (!(br_ssl_engine_current_state(eng) & BR_SSL_SENDAPP)) return 0;
    size_t len;
    unsigned char *buf = br_ssl_engine_sendapp_buf(eng, &len);
    if (len > combien) len = combien;
    memcpy(buf, octets, len);
    br_ssl_engine_sendapp_ack(eng, len);
    br_ssl_engine_flush(eng, 0);
    return len;
}

size_t flux_lit(void *dans, size_t place) {
    if (f.etat != FLUX_PRET && f.etat != FLUX_FINI) return 0;
    if (!f.c) return 0;
    if (!f.https) {
        uint32_t n = reseau->recoit(f.c, dans, (uint32_t)(place > 65536u ? 65536u : place));
        f.vide = n == 0;
        return n;
    }
    br_ssl_engine_context *eng = &cc.eng;
    if (!(br_ssl_engine_current_state(eng) & BR_SSL_RECVAPP)) return 0;
    size_t len;
    unsigned char *buf = br_ssl_engine_recvapp_buf(eng, &len);
    if (len > place) len = place;
    memcpy(dans, buf, len);
    br_ssl_engine_recvapp_ack(eng, len);
    return len;
}

void flux_ferme(void) {
    if (f.c) reseau->ferme(f.c);
    f.c = 0;
    f.etat = FLUX_RIEN;
}
