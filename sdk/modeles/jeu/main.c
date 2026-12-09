/* NOM.XOA: a small game made with libxo, from "python xoa.py new NOM --modele jeu" (the guide: README.md or
 * LISEZMOI.md beside xoa.py). Stars fall; catch them with the paddle (the cross, the left stick or the
 * mouse). Three missed: the game is over. The record is kept in the save (NOM.SAV: make it blank once with
 * "python xoa.py save NOM" and copy it beside NOM.XOA).
 *
 * What it shows of libxo: a small canvas enlarged to the screen with sharp pixels (xo_canvas_open), the
 * game's beat (xo_frame), the pad (xo_pressed, xo_direction), drawing (xo_fill_rect, xo_fill_circle,
 * xo_text), random numbers, notes (xo_beep) and the save (xo_save_load, xo_save_store).
 * Try it on the PC first: python xoa.py run NOM */
#define XO_APP_NEEDS 15                         /* The canvas is enlarged by the graphics chip (V1.25.0). */
#include "xo.h"

#define WIDTH 320                               /* The canvas: 320 x 180 points, the screen's shape. */
#define HEIGHT 180
#define PADDLE_W 36
#define PADDLE_H 6
#define STARS 6
#define RECORD_MARK 0x4e4f4d31u                 /* "NOM1": says the save holds this game's record. */

struct star {
    int x, y, speed, alive;
};

static struct star stars[STARS];
static int paddle, score, missed, record;

static void new_star(struct star *s) {
    s->x = xo_random_between(6, WIDTH - 6);
    s->y = -xo_random_between(10, 120);         /* Above the top: they do not all arrive at once. */
    s->speed = xo_random_between(1, 2 + score / 10);
    s->alive = 1;
}

static void new_game(void) {
    paddle = WIDTH / 2;
    score = missed = 0;
    for (int i = 0; i < STARS; ++i) new_star(&stars[i]);
}

/* One turn of the game: the paddle moves, the stars fall. 0 once it is over. */
static int play(void) {
    u32 d = xo_direction();
    if (d & XO_PAD_LEFT) paddle -= 4;
    if (d & XO_PAD_RIGHT) paddle += 4;
    if (xo_mouse_x() >= 0 && xo_mouse_held(1)) paddle = xo_mouse_x();
    paddle = xo_clamp(paddle, PADDLE_W / 2, WIDTH - PADDLE_W / 2);
    for (int i = 0; i < STARS; ++i) {
        struct star *s = &stars[i];
        s->y += s->speed;
        if (s->y >= HEIGHT - 14 && s->y <= HEIGHT - 8 && xo_abs(s->x - paddle) <= PADDLE_W / 2 + 3) {
            ++score;
            xo_beep(880 + 20 * (u32)(score % 12), 40);
            new_star(s);
        } else if (s->y > HEIGHT) {
            ++missed;
            xo_beep(150, 200);
            new_star(s);
        }
    }
    return missed < 3;
}

static void draw(int playing) {
    xo_clear(XO_RGB(16, 24, 48));
    for (int i = 0; i < 40; ++i)                /* A sky that does not move: the same stars each time. */
        xo_pixel((i * 97) % WIDTH, (i * 53) % (HEIGHT - 20), XO_RGB(90, 100, 140));
    for (int i = 0; i < STARS; ++i) {
        xo_fill_circle(stars[i].x, stars[i].y, 3, XO_YELLOW);
        xo_pixel(stars[i].x - 1, stars[i].y - 1, XO_WHITE);
    }
    xo_fill_rect(paddle - PADDLE_W / 2, HEIGHT - 10, PADDLE_W, PADDLE_H, XO_RGB(64, 192, 255));
    xo_textf(4, 3, 1, XO_WHITE, "SCORE %d   RECORD %d", score, record);
    for (int i = 0; i < 3 - missed; ++i) xo_fill_circle(WIDTH - 10 - 10 * i, 7, 3, XO_RED);
    if (!playing) {
        const char *title = missed >= 3 ? "PERDU !" : "ATTRAPE LES ETOILES";
        xo_text((WIDTH - (int)xo_text_width(title, 2)) / 2, 60, 2, XO_YELLOW, title);
        xo_text((WIDTH - (int)xo_text_width("A : JOUER     B : QUITTER", 1)) / 2, 100, 1, XO_WHITE,
                "A : JOUER     B : QUITTER");
    }
    xo_show();
}

static u32 run(const struct xo_api *api) {
    int playing = 0;
    xo_begin(api);
    if (!xo_save_load(&record, sizeof(record), RECORD_MARK)) record = 0;
    if (!xo_canvas_open(WIDTH, HEIGHT, 1)) return 0;
    new_game();
    missed = 0;
    for (;;) {
        xo_frame(60);
        if (!playing) {
            if (xo_pressed(XO_PAD_B)) break;
            if (xo_pressed(XO_PAD_A | XO_PAD_START)) {
                new_game();
                playing = 1;
            }
        } else if (xo_pressed(XO_PAD_B) || !play()) {
            playing = 0;
            if (score > record) {
                record = score;
                xo_save_store(&record, sizeof(record), RECORD_MARK);
            }
        }
        draw(playing);
    }
    xo_canvas_close();
    return (u32)record;                         /* XenonOS shows a program's result when it ends. */
}

XO_APP(run);
