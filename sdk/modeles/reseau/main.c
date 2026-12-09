/* NOM.XOA: a page read from the Internet, from "python xoa.py new NOM --modele reseau". A asks example.com
 * for its home page (plain http, port 80) and shows the start of the answer; B leaves. The console must be
 * on the network, with the Internet open (Réglages, Réseau, Internet au démarrage, or "Ouvrir Internet").
 *
 * What it shows: the Internet services of version 14 (net_open, net_state, net_send, net_receive,
 * net_close), waiting without blocking the screen, and libxo's texts.
 * Try it on the PC first: python xoa.py run NOM (the simulator uses the PC's own connection). */
#define XO_APP_NEEDS 14                         /* The Internet (V1.21.0). */
#include "xo.h"

#define HOST "example.com"
#define ANSWER_MOST 3000u

static const char *why(u32 state) {
    switch (state) {
    case XO_NET_CLOSED: return "INTERNET EST FERME SUR LA CONSOLE";
    case XO_NET_NO_WAY: return "PAS DE RESEAU (NI CABLE NI WI-FI)";
    case XO_NET_NO_SUCH_NAME: return "CE NOM N'EXISTE PAS";
    case XO_NET_REFUSED: return "LE SITE A REFUSE LA CONNEXION";
    case XO_NET_NO_ANSWER: return "LE SITE NE REPOND PAS";
    default: return "LA CONNEXION A ECHOUE";
    }
}

/* Asks for the page and keeps the start of the answer in `answer`. Returns what went wrong, or 0. */
static const char *fetch(char *answer, u32 room) {
    static const char request[] = "GET / HTTP/1.0\r\nHost: " HOST "\r\nUser-Agent: XenonOS\r\n\r\n";
    u32 c = xo->net_open(HOST, 80), sent = 0, got = 0, since = xo_now();
    if (!c) return "PAS DE CONNEXION LIBRE";
    for (;;) {
        u32 state = xo->net_state(c);
        if (state >= XO_NET_CLOSED) {
            xo->net_close(c);
            return got ? 0 : why(state);
        }
        if (state == XO_NET_OPEN && sent < sizeof(request) - 1u)
            sent += xo->net_send(c, request + sent, sizeof(request) - 1u - sent);
        if (state == XO_NET_OPEN || state == XO_NET_ENDED) {
            u32 n = xo->net_receive(c, answer + got, room - 1u - got);
            got += n;
            answer[got] = 0;
            if (got + 1u >= room || (state == XO_NET_ENDED && !n)) break;
        }
        if (xo_now() - since > 10000u) {
            xo->net_close(c);
            return got ? 0 : "PAS DE REPONSE EN 10 SECONDES";
        }
        xo->sleep_ms(10);                       /* Also keeps the screen and the pad alive. */
    }
    xo->net_close(c);
    return 0;
}

static void screen(const char *line) {
    xo->clear();
    xo->color(XO_COLOR_TITLE);
    xo_printf("NOM - UNE PAGE D'INTERNET\n\n");
    xo->color(XO_COLOR_WHITE);
    xo_printf("A : DEMANDER HTTP://%s/   B : QUITTER\n\n", HOST);
    if (line) xo->puts(line);
}

static u32 run(const struct xo_api *api) {
    static char answer[ANSWER_MOST];
    xo_begin(api);
    screen(0);
    for (;;) {
        xo_frame(30);
        if (xo_pressed(XO_PAD_B)) break;
        if (!xo_pressed(XO_PAD_A)) continue;
        screen("DEMANDE EN COURS...\n");
        answer[0] = 0;
        const char *problem = fetch(answer, sizeof(answer));
        screen(0);
        if (problem) {
            xo->color(XO_COLOR_AMBER);
            xo_printf("%s\n", problem);
        } else {
            xo->color(XO_COLOR_GREEN);
            xo_printf("%u OCTETS RECUS, LE DEBUT :\n\n", xo_strlen(answer));
            xo->color(XO_COLOR_WHITE);
            answer[1200] = 0;                   /* What the text screen shows well. */
            xo->puts(answer);
        }
    }
    return 0;
}

XO_APP(run);
