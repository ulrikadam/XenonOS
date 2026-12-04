/* COMETE.XOA: a small original game for XenonOS, and a measurement of how
 * fast the console draws. Steer the comet with the cross or the left stick,
 * collect stars, avoid the walls and your own trail. START plays again
 * after a crash, B leaves. Uses only include/xo_app.h (version 5).
 * The best score is kept in COMETE.SAV when that file exists on the key.
 * The star and the comet are drawn from ETOILE.BMP and TETE.BMP when those
 * 32 x 32 pictures are next to the program, as plain squares otherwise.
 *
 * Everything is drawn on a grid of 32 x 32 pixel cells, the framebuffer's
 * own tile size: only the few cells that change are redrawn each move.
 */
/* Saved data is the newest service used here: the game also runs on the
 * kernels that stop at version 5. */
#define XO_APP_NEEDS 5
#include "xo_app.h"

#define CELL 32u
#define MAX_COLS 60u                    /* 1920 / 32 */
#define MAX_ROWS 38u                    /* 1200 / 32, rounded up */
#define MAX_TRAIL (MAX_COLS * MAX_ROWS)

enum { EMPTY, WALL, TRAIL, STAR };
enum { RIGHT, DOWN, LEFT, UP };

#define C_BACK  0x0a1020u
#define C_WALL  0x304878u
#define C_HEAD  0xfff4c0u
#define C_TRAIL 0x2f9fd8u
#define C_STAR  0xffd23cu
#define C_TEXT  0xffffffu
#define C_DIM   0x8fa0b8u
#define C_ALERT 0xff6a50u

static u32 star_picture[CELL * CELL], head_picture[CELL * CELL];
static unsigned char grid[MAX_ROWS][MAX_COLS];
static unsigned char trail_x[MAX_TRAIL], trail_y[MAX_TRAIL];
static struct {
    const struct xo_api *api;
    u32 left, top, right, bottom;       /* Field in cells, walls included. */
    u32 head_x, head_y, direction, wanted;
    u32 first, count, length;           /* Ring buffer of trail cells. */
    u32 score, best, tick_ms, seed, over;
    u32 pictures;                       /* Both drawings were loaded. */
} s;

static void cell(u32 x, u32 y, u32 color) {
    s.api->gfx_fill(x * CELL, y * CELL, CELL, CELL, color);
}

static void draw_head(u32 x, u32 y) {
    if (s.pictures) s.api->gfx_blit(x * CELL, y * CELL, CELL, CELL, head_picture);
    else cell(x, y, C_HEAD);
}

static char *number(char *out, u32 value, u32 digits) {
    for (u32 divisor = 1, i = 1; i <= digits; ++i, divisor *= 10u)
        out[digits - i] = (char)('0' + value / divisor % 10u);
    return out + digits;
}

static char *append(char *out, const char *text) {
    while (*text) *out++ = *text++;
    return out;
}

static u32 text_scale(void) {
    return s.api->width >= 1000u ? 3u : s.api->width >= 500u ? 2u : 1u;
}

static void hud(void) {
    char line[40];
    char *out = number(append(line, "SCORE "), s.score, 3);
    out = number(append(out, "  RECORD "), s.best, 3);
    *out = 0;
    s.api->gfx_text(s.left * CELL, (s.top - 1u) * CELL + 2u, text_scale(), C_TEXT, C_BACK, line);
}

static u32 random_below(u32 limit) {
    s.seed = s.seed * 1664525u + 1013904223u;
    return (s.seed >> 8) % limit;
}

static void place_star(void) {
    u32 width = s.right - s.left - 2u, height = s.bottom - s.top - 2u;
    u32 x = 0, y = 0, found = 0;
    for (u32 attempt = 0; attempt < 200u && !found; ++attempt) {
        x = s.left + 1u + random_below(width);
        y = s.top + 1u + random_below(height);
        found = grid[y][x] == EMPTY && !(x == s.head_x && y == s.head_y);
    }
    for (y = found ? y : s.top + 1u; !found && y < s.bottom - 1u; ++y)   /* Nearly full. */
        for (x = s.left + 1u; x < s.right - 1u; ++x)
            if (grid[y][x] == EMPTY && !(x == s.head_x && y == s.head_y)) { found = 1; goto done; }
done:
    if (!found) return;
    grid[y][x] = STAR;
    if (s.pictures) s.api->gfx_blit(x * CELL, y * CELL, CELL, CELL, star_picture);
    else s.api->gfx_fill(x * CELL + 8u, y * CELL + 8u, 16u, 16u, C_STAR);
}

static void new_game(void) {
    for (u32 y = s.top; y < s.bottom; ++y)
        for (u32 x = s.left; x < s.right; ++x) {
            u32 edge = x == s.left || y == s.top || x + 1u == s.right || y + 1u == s.bottom;
            grid[y][x] = edge ? WALL : EMPTY;
            cell(x, y, edge ? C_WALL : C_BACK);
        }
    s.head_x = (s.left + s.right) / 2u;
    s.head_y = (s.top + s.bottom) / 2u;
    s.direction = s.wanted = RIGHT;
    s.first = s.count = 0;
    s.length = 4;
    s.score = 0;
    s.tick_ms = 150;
    s.over = 0;
    draw_head(s.head_x, s.head_y);
    place_star();
    hud();
    s.api->sound_note(523, 80, 40);     /* Start of a game. */
    s.api->sound_note(784, 120, 40);
}

/* Called when the score beats the record: remembers it and tries to save it
 * (four bytes, low byte first). Returns 1 when it is safely on the key. */
static u32 keep_record(void) {
    unsigned char bytes[4] = {(unsigned char)s.score, (unsigned char)(s.score >> 8),
                              (unsigned char)(s.score >> 16), (unsigned char)(s.score >> 24)};
    s.best = s.score;
    return s.api->save_write(bytes, 4);
}

static void crash(void) {
    static const char message[] = "PERDU !  START : REJOUER   B : QUITTER";
    u32 scale = text_scale(), width = (sizeof(message) - 1u) * 6u * scale;
    u32 x = s.api->width > width ? (s.api->width - width) / 2u : 0;
    s.over = 1;
    u32 record = s.score > s.best, kept = record && keep_record();
    s.api->sound_stop();                /* A low falling sound. */
    s.api->sound_note(220, 120, 70);
    s.api->sound_note(165, 120, 70);
    s.api->sound_note(110, 300, 70);
    cell(s.head_x, s.head_y, C_ALERT);
    hud();
    s.api->gfx_text(x, (s.top + s.bottom) / 2u * CELL, scale, C_TEXT, C_ALERT, message);
    if (record) {
        const char *note = kept ? "NOUVEAU RECORD ENREGISTRE SUR LA CLE" : "NOUVEAU RECORD (NON ENREGISTRE)";
        u32 length = 0;
        while (note[length]) ++length;
        width = length * 6u * scale;
        x = s.api->width > width ? (s.api->width - width) / 2u : 0;
        s.api->gfx_text(x, ((s.top + s.bottom) / 2u + 1u) * CELL, scale, C_TEXT, C_ALERT, note);
    }
}

static void move(void) {
    static const int step_x[4] = {1, 0, -1, 0}, step_y[4] = {0, 1, 0, -1};
    /* A half turn would run straight back into the trail: ignored. */
    if (((s.wanted + 2u) & 3u) != s.direction) s.direction = s.wanted;
    u32 x = (u32)((int)s.head_x + step_x[s.direction]);
    u32 y = (u32)((int)s.head_y + step_y[s.direction]);
    u32 found = grid[y][x];
    if (found == WALL || found == TRAIL) {
        crash();
        return;
    }
    /* The cell just left becomes trail; the oldest trail cell is released. */
    u32 last = (s.first + s.count) % MAX_TRAIL;
    trail_x[last] = (unsigned char)s.head_x;
    trail_y[last] = (unsigned char)s.head_y;
    s.count++;
    grid[s.head_y][s.head_x] = TRAIL;
    cell(s.head_x, s.head_y, C_TRAIL);
    if (found == STAR) {
        s.api->sound_note(880, 50, 50);  /* Two quick rising notes. */
        s.api->sound_note(1320, 80, 50);
        s.score++;
        s.length += 2;
        if (s.tick_ms > 70u) s.tick_ms -= 5u;
    }
    while (s.count > s.length) {
        u32 old_x = trail_x[s.first], old_y = trail_y[s.first];
        grid[old_y][old_x] = EMPTY;
        cell(old_x, old_y, C_BACK);
        s.first = (s.first + 1u) % MAX_TRAIL;
        s.count--;
    }
    s.head_x = x;
    s.head_y = y;
    grid[y][x] = EMPTY;                 /* The head itself is tracked apart. */
    draw_head(x, y);
    if (found == STAR) {
        place_star();
        hud();
    }
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    char line[48];
    u32 cols = api->width / CELL, rows = api->height / CELL;
    s.api = api;
    if (cols > MAX_COLS) cols = MAX_COLS;
    if (rows > MAX_ROWS) rows = MAX_ROWS;
    if (cols < 14u || rows < 7u) {
        api->puts("ECRAN TROP PETIT POUR COMETE\n");
        api->sleep_ms(2000);
        return 0;
    }
    /* A margin of cells is left free: televisions may crop the edges. */
    u32 margin_x = cols >= 30u ? 2u : 1u, margin_y = rows >= 20u ? 1u : 0u;
    s.left = margin_x;
    s.right = cols - margin_x;
    s.top = margin_y + 1u;              /* One row above the field for the score. */
    s.bottom = rows - margin_y;
    s.best = 0;
    unsigned char saved[4];
    if (api->save_read(saved, 4) == 4u)
        s.best = saved[0] | ((u32)saved[1] << 8) | ((u32)saved[2] << 16) | ((u32)saved[3] << 24);
    if (s.best > 999u) s.best = 0;      /* Not a score this game can produce. */
    s.seed = api->uptime_ms() * 2654435761u + 12345u;
    /* Both drawings must be exactly one cell; otherwise neither is used. */
    u32 width = 0, height = 0;
    s.pictures = api->image_load("ETOILE.BMP", star_picture, CELL * CELL, &width, &height)
                 && width == CELL && height == CELL
                 && api->image_load("TETE.BMP", head_picture, CELL * CELL, &width, &height)
                 && width == CELL && height == CELL;

    /* Measured once, shown on screen: time to clear the whole image, then
     * to draw the field cell by cell. */
    u32 started = api->uptime_ms();
    api->gfx_start(C_BACK);
    u32 cleared = api->uptime_ms();
    new_game();
    api->gfx_present();
    u32 drawn = api->uptime_ms();
    char *out = number(append(line, "EFFACER "), cleared - started, 4);
    out = number(append(out, " MS  DECOR "), drawn - cleared, 4);
    *append(out, " MS") = 0;
    u32 small = text_scale() > 1u ? text_scale() - 1u : 1u;
    u32 text_width = 30u * 6u * small, right = s.right * CELL;
    api->gfx_text(right > text_width ? right - text_width : 0, (s.top - 1u) * CELL + 6u, small, C_DIM, C_BACK, line);
    api->gfx_present();

    u32 previous = 0xffffffffu;         /* Buttons held at launch do not count. */
    u32 last = api->uptime_ms();
    for (;;) {
        u32 connected = api->pad(&pad);
        u32 now = connected ? pad.buttons : 0;
        u32 pressed = now & ~previous;
        previous = now;
        if (pressed & XO_PAD_B) break;
        if (connected) {
            /* Stick values are two's complement 16-bit numbers. */
            u32 stick_right = pad.lx >= 0x4000u && pad.lx < 0x8000u;
            u32 stick_left = pad.lx >= 0x8000u && pad.lx <= 0xc000u;
            u32 stick_up = pad.ly >= 0x4000u && pad.ly < 0x8000u;
            u32 stick_down = pad.ly >= 0x8000u && pad.ly <= 0xc000u;
            if ((now & XO_PAD_RIGHT) || stick_right) s.wanted = RIGHT;
            else if ((now & XO_PAD_LEFT) || stick_left) s.wanted = LEFT;
            else if ((now & XO_PAD_DOWN) || stick_down) s.wanted = DOWN;
            else if ((now & XO_PAD_UP) || stick_up) s.wanted = UP;
        }
        u32 time = api->uptime_ms();
        if (s.over) {
            if (pressed & XO_PAD_START) {
                new_game();
                last = time;
            }
        } else if (!connected) {
            last = time;                /* Paused while the pad is off. */
        } else if (time - last >= s.tick_ms) {
            /* Never more than one move per turn: a slow turn slows the game
             * down instead of making the comet jump. */
            last = time - last >= 2u * s.tick_ms ? time : last + s.tick_ms;
            move();
        }
        api->gfx_present();
        api->sleep_ms(4);
    }
    if (!s.over && s.score > s.best) keep_record();     /* Left in the middle of a record game. */
    api->gfx_end();
    return s.best;
}

XO_APP(run);
