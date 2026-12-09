/* MODELE.XOA: the starting point of a XenonOS program, made by
 * "python xoa.py new NAME" (the guide: README.md or LISEZMOI.md beside
 * xoa.py). Change it as you like; each part shows one family of services
 * of xo_app.h:
 *   - the text screen: clear, color, puts, put_dec;
 *   - the pad: a button pressed (not held), the cross, the left stick;
 *   - the time: uptime_ms, sleep_ms;
 *   - drawing: gfx_start, gfx_fill, gfx_text, gfx_present, gfx_end;
 *   - sound: sound_note;
 *   - the save: the record, kept in MODELE.SAV (made blank once by
 *     "python xoa.py save MODELE", copied once beside MODELE.XOA).
 * A on the first screen starts a small game: bring the square onto the
 * star with the cross or the left stick. B leaves. The score is the
 * program's result, which XenonOS shows afterwards.
 */
/* The services above are all in version 12: it runs on XenonOS V1.17.0 and
 * later. A program that needs a newer one (13: the vector unit) says so. */
#define XO_APP_NEEDS 12
#include "xo_app.h"

#define PROGRAM_NAME "MODELE"
#define SIZE 32u                        /* The square and the star, in pixels. */
#define BAR 64u                         /* The band at the top, for the score. */
#define BACKGROUND 0x00101830u          /* Colours are 0x00RRGGBB. */
#define BAND 0x00202a48u
#define PLAYER 0x0040c0ffu
#define STAR 0x00ffd040u
#define RECORD_MARK 0x4d4f4431u         /* Says the save holds our record. */

/* What the save holds: at most 496 bytes, here eight. */
struct record {
    u32 mark;
    u32 best;
};

/* No C library here: these two small helpers make the texts. */
static char *add_text(char *at, const char *text) {
    while (*text) *at++ = *text++;
    return at;
}

static char *add_number(char *at, u32 value) {
    char digits[10];
    u32 count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (count) *at++ = digits[--count];
    return at;
}

/* A stick's raw 16-bit value as a signed number, -32768 to 32767. */
static int stick(u32 raw) {
    raw &= 0xffffu;
    return raw >= 0x8000u ? (int)raw - 0x10000 : (int)raw;
}

/* A small random number generator (xorshift), started from the time. */
static u32 random_next(u32 *state) {
    u32 x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x ? x : 1u;
    return *state;
}

/* Reads the pad (all of them together): returns the buttons pressed since
 * the last call, a button already held does not count again. Without a pad,
 * nothing is held and the sticks are at rest. */
static u32 pressed(const struct xo_api *api, struct xo_pad_state *pad, u32 *held) {
    if (!api->pad(pad)) {
        pad->buttons = 0;
        pad->lx = pad->ly = pad->rx = pad->ry = 0;
    }
    u32 fresh = pad->buttons & ~*held;
    *held = pad->buttons;
    return fresh;
}

static u32 record_read(const struct xo_api *api) {
    struct record saved;
    saved.mark = 0;
    saved.best = 0;
    if (api->save_read(&saved, sizeof(saved)) == sizeof(saved) && saved.mark == RECORD_MARK) return saved.best;
    return 0;                           /* No MODELE.SAV, or nothing saved yet. */
}

static u32 record_write(const struct xo_api *api, u32 best) {
    struct record saved;
    saved.mark = RECORD_MARK;
    saved.best = best;
    return api->save_write(&saved, sizeof(saved));     /* 1: written and read back. */
}

static void draw_band(const struct xo_api *api, u32 score, u32 best) {
    char line[64];
    char *at = add_text(line, "SCORE ");
    at = add_number(at, score);
    at = add_text(at, "   RECORD ");
    at = add_number(at, score > best ? score : best);
    at = add_text(at, "   B : QUITTER");
    *at = 0;
    api->gfx_fill(0, 0, api->width, BAR, BAND);
    /* Letters are 6 x 9 pixels times the scale: 18 x 27 here. */
    api->gfx_text(32, 18, 3, 0x00ffffffu, BAND, line);
}

static void place_star(const struct xo_api *api, u32 *random, u32 player_x, u32 player_y, u32 *x, u32 *y) {
    do {
        *x = random_next(random) % (api->width - SIZE);
        *y = BAR + random_next(random) % (api->height - BAR - SIZE);
    } while (*x + SIZE > player_x && *x < player_x + SIZE && *y + SIZE > player_y && *y < player_y + SIZE);
}

/* The game: returns the score once B is pressed. */
static u32 play(const struct xo_api *api, u32 best) {
    struct xo_pad_state pad;
    u32 held = 0xffffffffu;             /* Whatever is held at the start does not count. */
    u32 random = api->uptime_ms() | 1u;
    u32 x = (api->width - SIZE) / 2u, y = (api->height - SIZE) / 2u;
    u32 star_x, star_y, score = 0;

    api->gfx_start(BACKGROUND);         /* The picture replaces the text screen. */
    draw_band(api, score, best);
    place_star(api, &random, x, y, &star_x, &star_y);
    api->gfx_fill(star_x, star_y, SIZE, SIZE, STAR);
    api->gfx_fill(x, y, SIZE, SIZE, PLAYER);
    api->gfx_present();                 /* Nothing shows before this call. */

    for (;;) {
        u32 fresh = pressed(api, &pad, &held);
        if (fresh & XO_PAD_B) break;
        int dx = 0, dy = 0;
        if (held & XO_PAD_LEFT) dx = -6;
        if (held & XO_PAD_RIGHT) dx = 6;
        if (held & XO_PAD_UP) dy = -6;
        if (held & XO_PAD_DOWN) dy = 6;
        int sx = stick(pad.lx), sy = stick(pad.ly);         /* The stick, beyond a dead zone. */
        if (sx > 8000 || sx < -8000) dx = sx / 4096;
        if (sy > 8000 || sy < -8000) dy = -sy / 4096;       /* Up is positive. */
        if (dx || dy) {
            int nx = (int)x + dx, ny = (int)y + dy;
            if (nx < 0) nx = 0;
            if (nx > (int)(api->width - SIZE)) nx = (int)(api->width - SIZE);
            if (ny < (int)BAR) ny = (int)BAR;
            if (ny > (int)(api->height - SIZE)) ny = (int)(api->height - SIZE);
            api->gfx_fill(x, y, SIZE, SIZE, BACKGROUND);       /* Only what changes is drawn again. */
            x = (u32)nx;
            y = (u32)ny;
            if (x + SIZE > star_x && x < star_x + SIZE && y + SIZE > star_y && y < star_y + SIZE) {
                ++score;
                api->sound_note(880, 80, 60);                  /* 880 Hz, 80 ms, volume 60 of 100. */
                api->gfx_fill(star_x, star_y, SIZE, SIZE, BACKGROUND);
                place_star(api, &random, x, y, &star_x, &star_y);
                api->gfx_fill(star_x, star_y, SIZE, SIZE, STAR);
                draw_band(api, score, best);
            }
            api->gfx_fill(x, y, SIZE, SIZE, PLAYER);
            api->gfx_present();
        }
        api->sleep_ms(16);              /* About sixty turns a second; the screen and USB live meanwhile. */
    }
    api->gfx_end();                     /* Back to the text screen. */
    return score;
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    u32 held = 0xffffffffu;             /* A launched the program: it is still held. */
    u32 best = record_read(api);

    api->clear();
    api->color(XO_COLOR_TITLE);
    api->puts(PROGRAM_NAME " : MON PROGRAMME\n\n");
    api->color(XO_COLOR_WHITE);
    api->puts("AMENEZ LE CARRE SUR L'ETOILE,\n");
    api->puts("A LA CROIX OU AU STICK GAUCHE.\n\n");
    api->puts("RECORD : ");
    api->put_dec(best);
    api->puts("\n\n");
    api->color(XO_COLOR_GREEN);
    api->puts("A : JOUER    B : QUITTER\n");
    api->color(XO_COLOR_WHITE);

    for (;;) {
        u32 fresh = pressed(api, &pad, &held);
        if (fresh & XO_PAD_B) return 0;
        if (fresh & XO_PAD_A) break;
        api->sleep_ms(20);              /* Call pad or sleep_ms often: nothing else refreshes the screen. */
    }

    u32 score = play(api, best);
    api->clear();
    api->puts("SCORE : ");
    api->put_dec(score);
    api->puts("\n\n");
    if (score > best) {
        if (record_write(api, score)) {
            api->color(XO_COLOR_GREEN);
            api->puts("NOUVEAU RECORD, ENREGISTRE.\n");
        } else {
            api->color(XO_COLOR_AMBER);
            api->puts("NOUVEAU RECORD, MAIS PAS DE " PROGRAM_NAME ".SAV :\nRIEN N'A ETE GARDE.\n");
        }
        api->color(XO_COLOR_WHITE);
    }
    api->puts("\nA OU B : TERMINER\n");
    held = 0xffffffffu;
    while (!(pressed(api, &pad, &held) & (XO_PAD_A | XO_PAD_B))) api->sleep_ms(20);
    return score;                       /* XenonOS shows it after the program ends. */
}

XO_APP(run);
