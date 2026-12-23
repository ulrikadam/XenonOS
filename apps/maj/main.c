/* MAJ.XOA (V1.87.0, the user's "pouvoir mettre à jour XenonOS via internet", 23 December 2026;
 * docs/MISE-A-JOUR.md): asks GitHub for the last release's update package, shows its version, fetches it when the
 * user says yes, and gives it to the kernel. This program only fetches: the kernel alone checks the project's
 * signature and every file, and alone writes them. A program without rights.
 *
 * The package is always named XenonOS-MAJ.xou, so that GitHub's link to the last release's file of that name
 * finds it; its first 64 KiB are asked first (its list and signature: the version shown before the whole is
 * fetched), then the whole. https only, through BOUSSOLE.XOA's connection (apps/navigue/flux.c) and the
 * authorities of CACERT.PEM beside this program. */
#define XO_APP_FLOAT 1                          /* The shared C library's mathematics (printf). */
#define XO_APP_NEEDS 22                         /* update_*: XenonOS V1.87.0 and later. */
#include "xo_app.h"
#include "../navigue/navigue.h"
#include "../video/video.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define PACKAGE_URL "https://github.com/ulrikadam/XenonOS/releases/latest/download/XenonOS-MAJ.xou"
#define HEAD_BYTES 65536u
#define SILENCE_MS 30000u
#define HEADER_MOST 16384u

static const struct xo_api *xo;

/* ---- what the shared C library and the connection need ---- */
uint32_t video_milliseconds(void) { return xo ? xo->uptime_ms() : 0; }

_Noreturn void video_fatal(const char *why) {
    if (xo) {
        xo->color(XO_COLOR_RED);
        xo->puts("\nMAJ.XOA S'EST ARRETE : ");
        xo->puts(why);
        xo->puts("\n");
        xo->sleep_ms(4000);
    }
#if defined(__powerpc__) && defined(XO_APP_PROTECTED)
    xo_request(XO_REQUEST_EXIT, 1u, 0, 0, 0, 0, 0);
#endif
    for (;;) __builtin_trap();
}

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
    case NET_FERME: return "INTERNET EST FERME : OUVREZ-LE (REGLAGES, RESEAU, ETAT DU RESEAU).";
    case NET_PAS_DE_CHEMIN: return "PAS DE CHEMIN VERS INTERNET : LA CONSOLE N'A PAS D'ADRESSE DE LA BOX.";
    case NET_NOM_INCONNU: case NET_NOM_IMPOSSIBLE: return "GITHUB N'A PAS ETE TROUVE PAR LE SERVEUR DE NOMS.";
    case NET_NOM_ECHOUE: return "LE SERVEUR DE NOMS DE LA BOX NE REPOND PAS.";
    case NET_REFUS: return "GITHUB REFUSE LA CONNEXION.";
    case NET_SILENCE: return "GITHUB NE REPOND PAS.";
    case NET_COUPE: return "LA CONNEXION A ETE COUPEE.";
    default: return "LA CONNEXION N'A PAS PU SE FAIRE.";
    }
}

/* ---- the screen: lines of text ---- */
static void line(u32 row, u32 colour, const char *text) {
    char padded[81];
    u32 n = 0;
    while (n < 78u && text[n]) { padded[n] = text[n]; ++n; }
    while (n < 78u) padded[n++] = ' ';
    padded[n] = 0;
    xo->locate(row, 0);
    xo->color(colour);
    xo->puts(padded);
    xo->color(XO_COLOR_WHITE);
}

static u32 pressed(void) {
    static u32 held = 0xffffffffu;              /* What is held as it starts does not count. */
    struct xo_pad_state p;
    xo->pad(&p);
    u32 fresh = p.buttons & ~held;
    held = p.buttons;
    return fresh;
}

static u32 wait_for(u32 buttons) {
    for (;;) {
        u32 b = pressed();
        if (b & buttons) return b & buttons;
        xo->sleep_ms(20);
    }
}

/* ---- one GET over https: its redirections followed, its body into `out` ---- */
struct fetch {
    u8 *out;
    size_t room, got;                           /* The body: where it goes, its room, what came. */
    size_t length;                              /* The whole file's (Content-Range's, else Content-Length's). */
    int status;
    const char *error;
};

static size_t number_after(const char *header, const char *name) {
    size_t n = strlen(name);
    for (const char *p = header; *p; ++p) {
        if ((p == header || p[-1] == '\n') && !strncasecmp(p, name, n)) {
            const char *v = p + n;
            while (*v == ' ') ++v;
            size_t value = 0;
            while (*v >= '0' && *v <= '9') value = value * 10u + (size_t)(*v++ - '0');
            return value;
        }
    }
    return 0;
}

static int text_after(const char *header, const char *name, char *out, size_t room) {
    size_t n = strlen(name);
    for (const char *p = header; *p; ++p) {
        if ((p == header || p[-1] == '\n') && !strncasecmp(p, name, n)) {
            const char *v = p + n;
            while (*v == ' ') ++v;
            size_t k = 0;
            while (v[k] && v[k] != '\r' && v[k] != '\n' && k + 1 < room) { out[k] = v[k]; ++k; }
            out[k] = 0;
            return 1;
        }
    }
    return 0;
}

/* V1.87.2: a fetch refused because Internet is closed; one that may still find its way once it is opened. */
static int closed(const struct fetch *f) { return f->error && !strcmp(f->error, reseau_pourquoi(NET_FERME)); }
static int waiting_for_the_way(const struct fetch *f) {
    return closed(f) || (f->error && !strcmp(f->error, reseau_pourquoi(NET_PAS_DE_CHEMIN)));
}

/* `range`: only the first HEAD_BYTES. `row`: where the progress is written (0: not written). 1 when done. */
static int fetch(const char *address, int range, struct fetch *f, u32 row) {
    static char header[HEADER_MOST];
    static u8 chunk[16384];
    struct url u;
    char request[URL_CHEMIN + URL_HOTE + 300], location[URL_CHEMIN + URL_HOTE];
    f->got = f->length = 0;
    f->status = 0;
    f->error = 0;
    if (!url_lit(address, 0, &u) || !u.https) return f->error = "ADRESSE ILLISIBLE.", 0;
    for (int hops = 0; hops < 6; ++hops) {
        size_t header_n = 0, sent = 0;
        int header_done = 0;
        snprintf(request, sizeof(request), "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: XenonOS-MiseAJour/1.87\r\n"
                 "Accept: */*\r\nAccept-Encoding: identity\r\n%sConnection: close\r\n\r\n", u.chemin, u.hote,
                 range ? "Range: bytes=0-65535\r\n" : "");
        size_t request_n = strlen(request);
        if (flux_ouvre(&u) == FLUX_ERREUR) return f->error = flux_erreur(), 0;
        uint32_t seen = xo->uptime_ms(), shown = 0;
        int redirected = 0;
        for (;;) {
            int st = flux_avance();
            if (st == FLUX_ERREUR) {
                if (header_done && f->length && f->got >= f->length) break;
                return f->error = flux_erreur(), 0;
            }
            if (st == FLUX_PRET && sent < request_n) sent += flux_ecrit(request + sent, request_n - sent);
            size_t n = flux_lit(chunk, sizeof(chunk));
            if (n) seen = xo->uptime_ms();
            size_t i = 0;
            while (!header_done && i < n) {
                if (header_n + 1 >= sizeof(header)) return f->error = "REPONSE TROP LONGUE.", 0;
                header[header_n++] = (char)chunk[i++];
                header[header_n] = 0;
                if (header_n >= 4 && !memcmp(header + header_n - 4, "\r\n\r\n", 4)) {
                    header_done = 1;
                    f->status = (int)number_after(header, "HTTP/1.1");
                    if (!f->status) f->status = (int)number_after(header, "HTTP/1.0");
                    if (f->status >= 300 && f->status < 400 && text_after(header, "Location:", location, sizeof(location))) {
                        redirected = 1;
                        break;
                    }
                    if (f->status != 200 && f->status != 206)
                        return f->error = f->status == 404 ? "AUCUNE MISE A JOUR PUBLIEE SUR GITHUB." : "GITHUB A REFUSE.", 0;
                    char range_text[96];
                    if (f->status == 206 && text_after(header, "Content-Range:", range_text, sizeof(range_text))) {
                        const char *slash = strchr(range_text, '/');
                        f->length = slash ? (size_t)strtoul(slash + 1, 0, 10) : 0;
                    } else {
                        f->length = number_after(header, "Content-Length:");
                    }
                }
            }
            if (redirected) break;
            if (header_done && i < n) {
                size_t take = n - i;
                if (take > f->room - f->got) take = f->room - f->got;
                memcpy(f->out + f->got, chunk + i, take);
                f->got += take;
                if (f->got >= f->room) break;               /* What was wanted has come. */
            }
            if (row && f->length && xo->uptime_ms() - shown > 250u) {
                char text[80];
                unsigned part = (unsigned)((unsigned long long)f->got * 100u / f->length);
                snprintf(text, sizeof(text), "TELECHARGEMENT : %u %%  (%u KO SUR %u KO)    B : ANNULER", part,
                         (unsigned)(f->got / 1024u), (unsigned)(f->length / 1024u));
                line(row, XO_COLOR_WHITE, text);
                shown = xo->uptime_ms();
            }
            if (st == FLUX_FINI && !n) break;
            if (pressed() & XO_PAD_B) {
                flux_ferme();
                return f->error = "ANNULE.", 0;
            }
            if (xo->uptime_ms() - seen > SILENCE_MS) return f->error = "GITHUB NE REPOND PLUS.", 0;
            if (!n) xo->sleep_ms(2);
        }
        flux_ferme();
        if (!redirected) return header_done ? 1 : (f->error = "GITHUB A FERME SANS REPONDRE.", 0);
        struct url next;
        if (!url_lit(location, &u, &next) || !next.https) return f->error = "REDIRECTION ILLISIBLE.", 0;
        u = next;
    }
    return f->error = "TROP DE REDIRECTIONS.", 0;
}

/* The package given to the kernel, its parts in order. */
static int give(const u8 *data, size_t bytes) {
    if (!xo->update_begin((u32)bytes)) return 0;
    for (size_t at = 0; at < bytes;) {
        u32 n = bytes - at > 65536u ? 65536u : (u32)(bytes - at);
        if (!xo->update_part((u32)at, data + at, n)) return 0;
        at += n;
    }
    return 1;
}

static const char *why(u32 code) {
    switch (code) {
    case 1: return "PAQUET MAL FAIT.";
    case 2: return "SIGNATURE REFUSEE : CE PAQUET N'EST PAS CELUI DU PROJET.";
    case 3: return "CE N'EST PAS UNE VERSION PLUS RECENTE.";
    case 4: return "PAQUET INCOMPLET : RECOMMENCEZ.";
    case 5: return "UN FICHIER DU PAQUET EST ABIME : RECOMMENCEZ.";
    case 6: return "ERREUR D'ECRITURE SUR LA CLE.";
    case 7: return "PAS ASSEZ DE MEMOIRE.";
    default: return "REFUSEE.";
    }
}

static u32 run(const struct xo_api *api) {
    static u8 head[HEAD_BYTES];
    char version[24], text[96];
    u32 total = 0, files = 0;
    struct fetch f;
    xo = api;
    /* V1.87.1: the C library's heap. Without it malloc found nothing and not one authority of CACERT.PEM was
     * kept ("ne contient aucun certificat lisible", the console's first try, 23 December 2026). The kernel
     * takes the program's memory back when it ends. */
    void *heap = 0;
    u32 megabytes = 0;
    for (u32 mo = 8u; mo >= 2u && !heap; mo /= 2u) {
        heap = xo->memory_take(mo << 20);
        if (heap) megabytes = mo;
    }
    video_heap(heap, (size_t)megabytes << 20);
    xo->clear();
    if (!heap) {
        line(0, XO_COLOR_RED, "MAJ.XOA : PAS ASSEZ DE MEMOIRE LIBRE.");
        line(2, XO_COLOR_GREY, "B : QUITTER");
        wait_for(XO_PAD_B);
        return 0;
    }
    line(0, XO_COLOR_TITLE, "MISE A JOUR DE XENONOS");
    line(2, XO_COLOR_GREY, "LE PAQUET VIENT DE GITHUB ; XENONOS NE L'INSTALLE QUE S'IL EST SIGNE PAR LE PROJET.");
    line(3, XO_COLOR_GREY, "VOS SAUVEGARDES (.SAV), VOS JEUX ET VOS FICHIERS NE SONT JAMAIS TOUCHES.");
    line(5, XO_COLOR_WHITE, "RECHERCHE DE LA DERNIERE VERSION...");
    f.out = head;
    f.room = HEAD_BYTES;
    if (!fetch(PACKAGE_URL, 1, &f, 0) && closed(&f) && xo->version >= 23u) {
        /* V1.87.2 (the user's "pourquoi j'ai dû aller dans Réseau, État du réseau puis Start"): Internet opened
         * from here, at the user's press; the kernel opens it only while A is held on a pad of the console. */
        line(5, XO_COLOR_AMBER, "INTERNET EST FERME.");
        line(7, XO_COLOR_WHITE, "A : OUVRIR INTERNET (POUR CETTE FOIS)     B : QUITTER");
        if (wait_for(XO_PAD_A | XO_PAD_B) & XO_PAD_B) return 0;
        if (!xo->net_ask_open()) {
            line(5, XO_COLOR_RED, "XENONOS N'A PAS OUVERT INTERNET : OUVREZ-LE DANS REGLAGES, RESEAU, ETAT DU RESEAU.");
        } else {
            line(5, XO_COLOR_WHITE, "INTERNET OUVERT. RECHERCHE DE LA DERNIERE VERSION...");
            line(7, XO_COLOR_WHITE, "");
            u32 from = xo->uptime_ms();
            while (!fetch(PACKAGE_URL, 1, &f, 0) && waiting_for_the_way(&f) && xo->uptime_ms() - from < 20000u)
                xo->sleep_ms(1000);
        }
    }
    if (f.error) {
        line(5, XO_COLOR_RED, f.error ? f.error : "ECHEC.");
        line(7, XO_COLOR_GREY, "B : QUITTER");
        wait_for(XO_PAD_B);
        return 0;
    }
    u32 seen = give(head, f.got) ? xo->update_check(version, sizeof(version), &total) : 0;
    if (!seen) {
        line(5, XO_COLOR_RED, "LE PAQUET TROUVE N'EST PAS SIGNE PAR LE PROJET : RIEN N'EST INSTALLE.");
        line(7, XO_COLOR_GREY, "B : QUITTER");
        wait_for(XO_PAD_B);
        return 0;
    }
    if (seen != 1u) {
        snprintf(text, sizeof(text), "XENONOS EST A JOUR (LA DERNIERE VERSION PUBLIEE EST %s).", version);
        line(5, XO_COLOR_GREEN, text);
        line(7, XO_COLOR_GREY, "B : QUITTER");
        wait_for(XO_PAD_B);
        return 0;
    }
    snprintf(text, sizeof(text), "%s EST DISPONIBLE (%u KO).", version, (unsigned)(total / 1024u));
    line(5, XO_COLOR_GREEN, text);
    line(7, XO_COLOR_WHITE, "A : TELECHARGER ET INSTALLER     B : QUITTER");
    if (wait_for(XO_PAD_A | XO_PAD_B) & XO_PAD_B) return 0;
    u8 *whole = (u8 *)xo->memory_take(total);
    if (!whole) {
        line(7, XO_COLOR_RED, "PAS ASSEZ DE MEMOIRE POUR LE PAQUET.");
        wait_for(XO_PAD_B);
        return 0;
    }
    f.out = whole;
    f.room = total;
    line(7, XO_COLOR_WHITE, "");
    if (!fetch(PACKAGE_URL, 0, &f, 7) || f.got != total) {
        line(7, XO_COLOR_RED, f.error ? f.error : "LE PAQUET N'EST PAS ARRIVE EN ENTIER.");
        line(9, XO_COLOR_GREY, "B : QUITTER");
        wait_for(XO_PAD_B);
        xo->memory_give(whole);
        return 0;
    }
    line(7, XO_COLOR_WHITE, "TELECHARGE. VERIFICATION ET INSTALLATION (NE PAS ETEINDRE)...");
    u32 code = give(whole, f.got) ? xo->update_install(&files) : 7u;
    xo->memory_give(whole);
    if (code) {
        snprintf(text, sizeof(text), "MISE A JOUR REFUSEE : %s", why(code));
        line(7, XO_COLOR_RED, text);
        line(8, XO_COLOR_GREY, "RIEN N'A ETE ECRIT, SAUF EN CAS D'ERREUR D'ECRITURE (L'ANCIEN NOYAU EST GARDE).");
    } else {
        snprintf(text, sizeof(text), "MISE A JOUR FAITE : %s, %u FICHIERS ECRITS.", version, (unsigned)files);
        line(7, XO_COLOR_GREEN, text);
        line(8, XO_COLOR_WHITE, "ETEIGNEZ PUIS RALLUMEZ LA CONSOLE POUR LA NOUVELLE VERSION.");
        line(9, XO_COLOR_GREY, "L'ANCIEN NOYAU EST GARDE SOUS LE NOM NOYAU-ANCIEN.ELF.");
    }
    line(11, XO_COLOR_GREY, "B : QUITTER");
    wait_for(XO_PAD_B);
    return 0;
}

XO_APP(run);
