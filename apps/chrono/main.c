/* CHRONO.XOA: a program that goes on working while it waits behind the
 * menu or behind another program (docs/PROTECTION.md, step 7, part 3).
 *
 * A starts sixty seconds of work that asks the kernel for nothing but the
 * time, waits of 100 ms, reads of LIVRE.TXT and memory taken and given
 * back: what a program behind is still answered for. The screen is written
 * before and after the work, never during it. Kept open meanwhile, it goes
 * on; brought back after a minute, the results are already there. The
 * longest wait says whether it was held up: a little over 100 ms means it
 * was not. B leaves the program.
 */
#define XO_APP_NEEDS 6                   /* Memory on request. */
#include "xo_app.h"

#define WORK_MS 60000u
#define FILE_NAME "LIVRE.TXT"
#define MEMORY_BYTES 65536u

static char block[512];

static void line(const struct xo_api *api, u32 row, u32 color, const char *text) {
    api->locate(row, 0);
    api->color(color);
    api->puts(text);
    api->color(XO_COLOR_WHITE);
}

static void blank(const struct xo_api *api, u32 from, u32 to) {
    char spaces[129];
    u32 n = 0;
    while (n + 1u < api->columns && n < sizeof(spaces) - 1u) spaces[n++] = ' ';
    spaces[n] = 0;
    for (u32 row = from; row <= to; ++row) {
        api->locate(row, 0);
        api->puts(spaces);
    }
}

struct work { u32 total, waits, longest, reads, bytes, missing, taken, clean, refused; };

/* Nothing here but the time, waits, the file and memory. */
static void work(const struct xo_api *api, struct work *w) {
    u32 start = api->uptime_ms();
    for (;;) {
        u32 before = api->uptime_ms();
        if (before - start >= WORK_MS) break;
        api->sleep_ms(100);
        u32 after = api->uptime_ms();
        ++w->waits;
        if (after - before > w->longest) w->longest = after - before;
        if (w->waits % 10u == 0u) {             /* Once a second: 512 bytes of the file. */
            u32 got = api->file_read(FILE_NAME, (w->reads * 512u) % 12288u, block, sizeof(block));
            if (got) {
                ++w->reads;
                w->bytes += got;
            } else {
                ++w->missing;
            }
        }
        if (w->waits % 50u == 0u) {             /* Every five seconds: memory taken, written, given back. */
            u32 *memory = (u32 *)api->memory_take(MEMORY_BYTES);
            if (memory) {
                ++w->taken;
                if (!memory[0] && !memory[MEMORY_BYTES / 4u - 1u]) ++w->clean;
                for (u32 i = 0; i < MEMORY_BYTES / 4u; i += 1024u) memory[i] = w->waits + i;
                api->memory_give(memory);
            } else {
                ++w->refused;
            }
        }
    }
    w->total = api->uptime_ms() - start;
}

static void number_line(const struct xo_api *api, u32 row, const char *label, u32 value, const char *tail) {
    line(api, row, XO_COLOR_WHITE, label);
    api->put_dec(value);
    api->puts(tail);
}

static void results(const struct xo_api *api, const struct work *w, u32 rounds) {
    blank(api, 10, 19);
    line(api, 10, XO_COLOR_GREEN, "TRAVAIL FINI.");
    number_line(api, 11, "DUREE DU TRAVAIL      : ", w->total, " MS");
    number_line(api, 12, "ATTENTES DE 100 MS    : ", w->waits, "");
    number_line(api, 13, "LA PLUS LONGUE        : ", w->longest, " MS");
    if (w->reads || !w->missing) {
        number_line(api, 14, "LECTURES DE " FILE_NAME " : ", w->reads, "");
        api->puts(" (");
        api->put_dec(w->bytes);
        api->puts(" OCTETS)");
    } else {
        line(api, 14, XO_COLOR_AMBER, FILE_NAME " ABSENT : AUCUNE LECTURE.");
    }
    number_line(api, 15, "MEMOIRE PRISE ET RENDUE : ", w->taken, " FOIS");
    api->puts(w->clean == w->taken ? ", TOUJOURS VIDE" : ", PAS TOUJOURS VIDE");
    if (w->refused) number_line(api, 16, "MEMOIRE REFUSEE       : ", w->refused, " FOIS");
    number_line(api, 18, "TRAVAUX FAITS DEPUIS LE LANCEMENT : ", rounds, "");
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    u32 previous = 0xffffffffu, rounds = 0;

    api->clear();
    api->color(XO_COLOR_TITLE);
    api->puts("CHRONO : UN PROGRAMME QUI TRAVAILLE DERRIERE\n\n");
    api->color(XO_COLOR_WHITE);
    api->puts("A : 60 SECONDES DE TRAVAIL SANS ECRAN NI MANETTE\n");
    api->puts("    (L'HEURE, DES ATTENTES, " FILE_NAME " LU, DE LA MEMOIRE)\n");
    api->puts("B : QUITTER\n\n");
    api->color(XO_COLOR_AMBER);
    api->puts("PENDANT LE TRAVAIL : BOUTON GUIDE, \"GARDER OUVERT\",\n");
    api->puts("PUIS REVIENS APRES UNE MINUTE : LE RESULTAT DOIT Y ETRE.\n");
    api->color(XO_COLOR_WHITE);

    for (;;) {
        u32 connected = api->pad(&pad);
        u32 now = connected ? pad.buttons : 0;
        u32 pressed = now & ~previous;          /* Buttons held at start do not count. */
        previous = now;
        if (pressed & XO_PAD_B) break;
        if (pressed & XO_PAD_A) {
            struct work w;                  /* Field by field: there is no library to clear it. */
            w.total = w.waits = w.longest = w.reads = w.bytes = w.missing = w.taken = w.clean = w.refused = 0;
            blank(api, 10, 19);
            line(api, 10, XO_COLOR_AMBER, "TRAVAIL EN COURS (60 SECONDES)...");
            work(api, &w);
            ++rounds;
            results(api, &w, rounds);
            previous = 0xffffffffu;             /* What was held during the work does not count. */
        }
        api->sleep_ms(20);
    }
    return rounds;                              /* Shown by the kernel afterwards. */
}

XO_APP(run);
