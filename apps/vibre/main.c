/* VIBRE.XOA (V1.85.0, the user's "Manettes d'abord", 23 December 2026): tries the pads' motors, the kernel's
 * service pad_rumble (version 21). On any pad, players 1 to 4: A the left (heavy) motor, B the right one, X
 * both, as long as it is held; BACK leaves. A program without rights: its requests go through kernel/user.c.
 */
#define XO_APP_NEEDS 21                  /* pad_rumble. */
#include "xo_app.h"

static void at(const struct xo_api *api, u32 row, const char *text) {
    char line[81];
    u32 n = 0;
    while (n < 80u && text[n]) { line[n] = text[n]; ++n; }
    while (n < 60u) line[n++] = ' ';    /* What was there before is erased. */
    line[n] = 0;
    api->locate(row, 0);
    api->puts(line);
}

static void put(char *line, u32 *n, const char *text) {
    while (*text && *n < 79u) line[(*n)++] = *text++;
    line[*n] = 0;
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state all, one;
    u32 going[5] = {0, 0, 0, 0, 0};
    api->clear();
    api->color(XO_COLOR_TITLE);
    api->puts("ESSAI DES VIBRATIONS\n\n");
    api->color(XO_COLOR_WHITE);
    api->puts("A : MOTEUR DE GAUCHE   B : MOTEUR DE DROITE   X : LES DEUX\n");
    api->puts("SUR N'IMPORTE QUELLE MANETTE, TANT QU'ON APPUIE.\n");
    api->puts("BACK : QUITTER.\n");
    for (;;) {
        api->pad(&all);                 /* The screen and USB, and BACK from any pad. */
        if (all.buttons & XO_PAD_BACK) break;
        for (u32 player = 1; player <= 4u; ++player) {
            char line[80];
            u32 n = 0, big = 0, small = 0;
            line[0] = 0;
            put(line, &n, "JOUEUR ");
            line[n++] = (char)('0' + player);
            line[n] = 0;
            if (!api->player_pad(player, &one)) {
                put(line, &n, " : PAS DE MANETTE");
                at(api, 6u + player, line);
                continue;
            }
            if (one.buttons & (XO_PAD_A | XO_PAD_X)) big = 200;
            if (one.buttons & (XO_PAD_B | XO_PAD_X)) small = 200;
            u32 taken = 1;
            if (big || small || going[player]) {    /* Asked again each turn while held; 0, 0 once released. */
                taken = api->pad_rumble(player, big, small);
                going[player] = big || small;
            }
            put(line, &n, !taken ? " : CETTE MANETTE NE VIBRE PAS"
                          : big && small ? " : LES DEUX MOTEURS"
                          : big ? " : MOTEUR DE GAUCHE" : small ? " : MOTEUR DE DROITE" : " : PRETE");
            at(api, 6u + player, line);
        }
        api->sleep_ms(20);
    }
    for (u32 player = 1; player <= 4u; ++player)
        if (going[player]) api->pad_rumble(player, 0, 0);
    return 0;
}

XO_APP(run);
