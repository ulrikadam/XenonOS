/* BONJOUR.XOA: first XenonOS program. It only uses the services of
 * include/xo_app.h (screen, pad, time, one file read) and touches no
 * hardware itself. B leaves the program.
 */
#define XO_APP_NEEDS 1                   /* Text services only. */
#include "xo_app.h"

static void label(const struct xo_api *api, u32 row, const char *text) {
    api->locate(row, 0);
    api->color(XO_COLOR_GREY);
    api->puts(text);
    api->color(XO_COLOR_WHITE);
}

/* Text after a label: clipped to the screen width and padded with spaces,
 * so that it erases the previous value and never wraps to the next row. */
static void value(const struct xo_api *api, u32 label_width, const char *text) {
    char line[129];
    u32 width = api->columns > label_width ? api->columns - label_width : 0, n = 0;
    if (width > sizeof(line) - 1u) width = sizeof(line) - 1u;
    while (n < width && text[n]) { line[n] = text[n]; ++n; }
    while (n < width) line[n++] = ' ';
    line[n] = 0;
    api->puts(line);
}

static void buttons(const struct xo_api *api, u32 held) {
    static const struct { u32 bit; const char *name; } names[] = {
        {XO_PAD_UP, "HAUT "}, {XO_PAD_DOWN, "BAS "}, {XO_PAD_LEFT, "GAUCHE "},
        {XO_PAD_RIGHT, "DROITE "}, {XO_PAD_A, "A "}, {XO_PAD_X, "X "}, {XO_PAD_Y, "Y "},
        {XO_PAD_LB, "LB "}, {XO_PAD_RB, "RB "}, {XO_PAD_START, "START "},
        {XO_PAD_BACK, "BACK "}, {XO_PAD_GUIDE, "GUIDE "}
    };
    char line[80];
    u32 n = 0;
    for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (!(held & names[i].bit)) continue;
        for (const char *p = names[i].name; *p && n < sizeof(line) - 1u; ++p) line[n++] = *p;
    }
    line[n] = 0;
    value(api, 11, line);
}

static u32 run(const struct xo_api *api) {
    char text[61];
    struct xo_pad_state pad;
    u32 presses = 0, previous = 0xffffffffu;

    api->clear();
    api->color(XO_COLOR_TITLE);
    api->puts("BONJOUR DEPUIS UN PROGRAMME !\n\n");
    api->color(XO_COLOR_WHITE);
    api->puts("CE PROGRAMME A ETE LU SUR LA CLE USB PUIS LANCE PAR XENONOS.\n");
    api->puts("SERVICES DU NOYAU, VERSION ");
    api->put_dec(api->version);
    api->puts(" - ECRAN DE ");
    api->put_dec(api->columns);
    api->puts(" X ");
    api->put_dec(api->rows);
    api->puts("\n");

    /* First line of a text file next to the program, if there is one. */
    u32 got = api->file_read("LISEZMOI.TXT", 0, text, sizeof(text) - 1u);
    label(api, 5, "LISEZMOI.TXT : ");
    if (!got) {
        value(api, 15, "(ABSENT)");
    } else {
        text[got] = 0;
        for (u32 i = 0; i < got; ++i) {
            if (text[i] == '\r' || text[i] == '\n') { text[i] = 0; break; }
            if (text[i] < 0x20 || text[i] > 0x7e) text[i] = '.';
        }
        value(api, 15, text);
    }
    label(api, 11, "B : QUITTER LE PROGRAMME");

    for (;;) {
        u32 connected = api->pad(&pad);
        u32 now = connected ? pad.buttons : 0;
        u32 pressed = now & ~previous;          /* Buttons held at start do not count. */
        previous = now;
        for (u32 bit = 1; bit < 0x10000u; bit <<= 1)
            if (pressed & bit) ++presses;
        label(api, 7, "TEMPS    : ");
        api->put_dec(api->uptime_ms() / 1000u);
        api->puts(" S  ");
        label(api, 8, "BOUTONS  : ");
        if (connected) buttons(api, now);
        else value(api, 11, "MANETTE ETEINTE");
        label(api, 9, "APPUIS   : ");
        api->put_dec(presses);
        if (pressed & XO_PAD_B) break;
        api->sleep_ms(20);
    }
    api->locate(13, 0);
    api->puts("AU REVOIR.\n");
    return presses;                              /* Shown by the kernel afterwards. */
}

XO_APP(run);
