/* NOM.XOA: a tool on the text screen, made with libxo, from "python xoa.py new NOM --modele outil". A list
 * of pages chosen with the cross (held, it repeats), opened with A, left with B: the console's size and
 * version, the time, the pad as it is now, a file of the program's folder read whole.
 *
 * What it shows of libxo: xo_printf (printf's way), xo_repeat for lists, xo_file_load, the time.
 * Try it on the PC first: python xoa.py run NOM */
#define XO_APP_NEEDS 14                         /* clock_utc (V1.21.0). */
#include "xo.h"

static const char *const pages[] = {"LA CONSOLE", "L'HEURE", "LA MANETTE", "UN FICHIER (LISEZMOI.TXT)"};
#define PAGES 4

static void list(u32 chosen) {
    xo->clear();
    xo->color(XO_COLOR_TITLE);
    xo_printf("NOM - UN OUTIL FAIT AVEC LIBXO\n\n");
    for (u32 i = 0; i < PAGES; ++i) {
        xo->color(i == chosen ? XO_COLOR_GREEN : XO_COLOR_WHITE);
        xo_printf("%s %s\n", i == chosen ? ">" : " ", pages[i]);
    }
    xo->color(XO_COLOR_GREY);
    xo_printf("\nCROIX : CHOISIR   A : OUVRIR   B : QUITTER\n");
}

/* Seconds since 1970 as a date (universal time). */
static void date(u32 t) {
    u32 days = t / 86400u, rest = t % 86400u, year = 1970, month = 0;
    static const u32 lengths[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    for (;;) {
        u32 in_year = (year % 4u == 0 && (year % 100u != 0 || year % 400u == 0)) ? 366u : 365u;
        if (days < in_year) break;
        days -= in_year;
        ++year;
    }
    for (; month < 12u; ++month) {
        u32 n = lengths[month] + (month == 1u && year % 4u == 0 && (year % 100u != 0 || year % 400u == 0));
        if (days < n) break;
        days -= n;
    }
    xo_printf("%02u/%02u/%u %02u:%02u:%02u (TEMPS UNIVERSEL)\n", days + 1u, month + 1u, year, rest / 3600u,
              rest / 60u % 60u, rest % 60u);
}

static void page(u32 which) {
    for (;;) {
        xo->clear();
        xo->color(XO_COLOR_TITLE);
        xo_printf("%s\n\n", pages[which]);
        xo->color(XO_COLOR_WHITE);
        if (which == 0) {
            xo_printf("SERVICES : VERSION %u\nECRAN : %u X %u POINTS\nTEXTE : %u COLONNES, %u LIGNES\n",
                      xo->version, xo->width, xo->height, xo->columns, xo->rows);
            xo_printf("EN MARCHE DEPUIS %u S\n", xo_now() / 1000u);
        } else if (which == 1) {
            u32 t = xo->version >= 14u ? xo->clock_utc() : 0u;
            if (t) date(t);
            else xo_printf("L'HEURE N'EST PAS CONNUE.\n");
        } else if (which == 2) {
            const struct xo_pad_state *p = xo_pad_state();
            xo_printf("BRANCHEE : %s\nBOUTONS : %04X\nSTICK GAUCHE : %4d %4d\nSTICK DROIT : %4d %4d\n",
                      xo_pad_connected() ? "OUI" : "NON", p->buttons, xo_stick_x(), xo_stick_y(), xo_stick2_x(),
                      xo_stick2_y());
            xo_printf("GACHETTES : %3u %3u\n", xo_trigger_left(), xo_trigger_right());
        } else {
            u32 bytes = 0;
            char *text = (char *)xo_file_load("LISEZMOI.TXT", &bytes);
            if (!text) {
                xo_printf("PAS DE LISEZMOI.TXT A COTE DU PROGRAMME.\n");
            } else {
                xo_printf("%u OCTETS :\n\n", bytes);
                text[bytes < 1500u ? bytes : 1500u] = 0;      /* xo_file_load keeps room after the end. */
                xo->puts(text);
                xo_free(text);
            }
        }
        xo->color(XO_COLOR_GREY);
        xo_printf("\n\nB : RETOUR\n");
        for (u32 waited = 0; waited < 10u; ++waited) {    /* The page is drawn again 5 times a second. */
            xo_frame(50);
            if (xo_pressed(XO_PAD_B)) return;
        }
    }
}

static u32 run(const struct xo_api *api) {
    u32 chosen = 0;
    xo_begin(api);
    list(chosen);
    for (;;) {
        xo_frame(50);
        if (xo_pressed(XO_PAD_B)) break;
        if (xo_repeat(XO_PAD_DOWN)) chosen = (chosen + 1u) % PAGES;
        else if (xo_repeat(XO_PAD_UP)) chosen = (chosen + PAGES - 1u) % PAGES;
        else if (xo_pressed(XO_PAD_A)) page(chosen);
        else continue;
        list(chosen);
    }
    return 0;
}

XO_APP(run);
