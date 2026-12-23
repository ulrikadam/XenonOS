/* PS1.XOA (GPL-2.0): a PlayStation emulator for XenonOS, written from nothing. 16 December 2026, its third step:
 * the whole machine but its film decoder (../../src); 17 December, its sound, then its sound stretched to the time
 * the console takes (stretch.c), and its processor translated to the console's own (../../src/rec.c: X and BACK
 * held while it starts, the interpreter instead; X alone before 23 December 2026, but X is the card's "nouvelle
 * partie", still held when the game starts: a new game ran interpreted, at 58 %). Y held while it starts: each picture drawn by the helper threads while the
 * next one is computed (tried on the console on 18 December 2026: slower, the menus' computing 15 ms a picture
 * instead of 7); otherwise drawn at its end by those threads and this one. Given a game by the section Jeux (the
 * document: a disc's image, 2352 bytes a sector as a .bin or .img holds them, or 2048 as an .iso; or the disc in the
 * drive, V1.82.0), the BIOS starts it as the
 * real machine does; without one, the BIOS shows its logo, then its own menu. Every 5 s the console's speed is said.
 * Since 18 December 2026 the films too: the film decoder (../../src/mdec.c), its blocks and time said every 5 s.
 *
 * The BIOS is the user's own file, read beside this program: SCPH5502.BIN (Europe), SCPH5501.BIN or SCPH1001.BIN
 * (America), SCPH5500.BIN (Japan), BIOS.BIN; the one of the disc's own region first. None is part of this program.
 *
 * The picture: the part of the machine's picture memory that its screen shows (256 to 640 points across, 240 to
 * 576 down, 15-bit colours or 24), put in the layout the console's chip reads (film_show), shown as a 4:3 picture.
 * The pad: the cross or the left stick; A = cross, B = circle, X = square, Y = triangle; LB, RB = L1, R1; the
 * triggers = L2, R2; Start; Back = Select. The guide button's "quit" (or Back + LB + RB together, then A) keeps the
 * game where it is, then ends the program (the memory card and the game kept: below).
 * Every 5 s a line goes to the hidden text screen, which the kernel sends to its journal. */
#define XO_APP_NEEDS 16
#define XO_APP_TASKS 3                          /* The picture drawn by several threads (below). */
#include "xo_app.h"
#include "ps1.h"
#include "stretch.h"

static const struct xo_api *xo;
static struct ps1 machine;

void *memset(void *to, int value, __SIZE_TYPE__ count) {
    volatile u8 *p = to;
    while (count--) *p++ = (u8)value;
    return to;
}
void *memcpy(void *to, const void *from, __SIZE_TYPE__ count) {
    u8 *d = to;
    const u8 *s = from;
    while (count--) *d++ = *s++;
    return to;
}

/* The time base, read by the program itself (49 875 ticks a millisecond on the Xenon); on the PC, the kernel's
 * milliseconds. */
#define TICS_MS 49875u
static u32 tic(void) {
#if defined(__powerpc__)
    u32 t;
    __asm__ volatile("mftb %0" : "=r"(t));
    return t;
#else
    return xo->uptime_ms() * TICS_MS;
#endif
}

/* ---------------------------------------------------------------- the disc: the document */
/* A disc's image: whole sectors of 2352 bytes (each begins with twelve bytes: 0, ten times 0xFF, 0), or their 2048
 * bytes of data alone. Read from the document 32 sectors at a time (a read of the key for each would be slow). */
#define AHEAD 32u
static struct {
    u32 raw, sectors;
    u8 *ahead;
    u32 first, count;
} disc;

static u32 disc_read(void *host, u32 lba, u8 *sector) {
    u32 each = disc.raw ? 2352u : 2048u;
    const u8 *from;
    (void)host;
    if (lba >= disc.sectors) return 0;
    if (lba < disc.first || lba >= disc.first + disc.count) {
        u32 want = disc.sectors - lba < AHEAD ? disc.sectors - lba : AHEAD;
        disc.first = lba;
        disc.count = xo->doc_read(lba * each, disc.ahead, want * each) / each;
        if (!disc.count) return 0;
    }
    from = disc.ahead + (lba - disc.first) * each;
    if (disc.raw) {
        for (u32 i = 0; i < 2352u; ++i) sector[i] = from[i];
    } else {                                            /* The sector's mark, its place, mode 2, form 1; then its data. */
        u32 at = lba + 150u, minutes = at / 4500u, seconds = (at / 75u) % 60u, frames = at % 75u;
        for (u32 i = 0; i < 24u; ++i) sector[i] = i >= 1u && i <= 10u ? 0xffu : 0u;
        sector[12] = (u8)(((minutes / 10u) << 4) | (minutes % 10u));
        sector[13] = (u8)(((seconds / 10u) << 4) | (seconds % 10u));
        sector[14] = (u8)(((frames / 10u) << 4) | (frames % 10u));
        sector[15] = 2;
        sector[18] = sector[22] = 0x08;
        for (u32 i = 0; i < 2048u; ++i) sector[24u + i] = from[i];
        for (u32 i = 2072u; i < 2352u; ++i) sector[i] = 0;
    }
    return 1;
}

/* The document as a disc: 0 when there is none (or not one). Its region is read in its fifth sector, where every
 * PlayStation disc says who licensed it: "... Amer  ica", "... Euro pe", or "... Inc." alone (Japan). */
static u32 disc_open(void) {
    static u8 sector[2352];
    char name[64];
    u32 size = xo->doc_name(name, sizeof(name)), region = 0;
    u8 mark[12];
    if (size < 32u * 2048u || xo->doc_read(0, mark, 12) != 12u) return 0;
    disc.raw = mark[0] == 0u && mark[1] == 0xffu && mark[10] == 0xffu && mark[11] == 0u;
    disc.sectors = size / (disc.raw ? 2352u : 2048u);
    disc.ahead = xo->memory_take(AHEAD * 2352u);
    disc.first = disc.count = 0;
    if (!disc.ahead || !disc_read(0, 4, sector)) return 0;
    for (u32 i = 24u; i + 4u < 24u + 96u; ++i) {
        const u8 *t = sector + i;
        if (t[0] == 'A' && t[1] == 'm' && t[2] == 'e' && t[3] == 'r') region = 'A';
        else if (t[0] == 'E' && t[1] == 'u' && t[2] == 'r' && t[3] == 'o') region = 'E';
        else if (t[0] == 'I' && t[1] == 'n' && t[2] == 'c' && t[3] == '.' && !region) region = 'I';
    }
    machine.disc.present = 1;
    machine.disc.sectors = disc.sectors;
    machine.disc.tracks = 1;
    machine.disc.track_start[1] = 0;
    machine.disc.region = (u8)region;
    machine.disc.read = disc_read;
    return 1;
}

/* ---------------------------------------------------------------- the picture */
#define WIDEST 640u
#define TALLEST 576u
static struct {
    u32 *tiles[2], turn, refused;
    u32 *colours;                       /* A 15-bit colour as the chip takes it: blue, green, red, zero, from its first byte. */
    u32 *blit;
    /* The user's "La vitesse d'abord" (18 December 2026; the race computed in 17 to 22 ms, each picture then waited
     * for the screen's next blank: two blanks a picture, 60 %): XO_FILM_NOW when the kernel knows it (version 19),
     * shown at once; 0 with LB held at the start, or an older kernel: at the screen's blank, as before. */
    u32 at_once;
} shown;

static u32 chip_word(u32 r, u32 g, u32 b) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return b | (g << 8) | (r << 16);    /* The PC (the simulator). */
#else
    return (b << 24) | (g << 16) | (r << 8);
#endif
}

static void colours_make(void) {
    for (u32 c = 0; c < 0x8000u; ++c) {
        u32 r = c & 31u, g = (c >> 5) & 31u, b = (c >> 10) & 31u;
        shown.colours[c] = chip_word((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2));
    }
}

/* A point of the screen at (x, y) of what is shown: its word in the chip's layout (xo_app.h, film_show). Two rows
 * at a time: 8 words hold 4 points of a row and the 4 below. */
static void to_tiles(u32 *tiles, u32 dx, u32 dy, u32 w, u32 h, u32 pitch, u32 rows, u32 deep) {
    const u16 *vram = machine.gpu.vram;
    const u32 *colours = shown.colours;
    for (u32 y = 0; y < rows; y += 2u) {
        const u16 *a = vram + (((dy + y) & 511u) << 10), *b = vram + (((dy + y + 1u) & 511u) << 10);
        u32 *out = tiles + (y / 32u) * pitch * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        u32 has_a = y < h, has_b = y + 1u < h;
        for (u32 x = 0; x < pitch; x += 4u) {
            u32 *o = out + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            if (deep) {                                 /* 24 bits: three bytes a point, red first. */
                for (u32 k = 0; k < 4u; ++k) {
                    u32 n = (x + k) * 3u, at = dx + n / 2u, odd = n & 1u;
                    u32 a0 = a[at & 1023u], a1 = a[(at + 1u) & 1023u], b0 = b[at & 1023u], b1 = b[(at + 1u) & 1023u];
                    u32 pa = odd ? (a0 >> 8) | (a1 << 8) : a0 | (a1 << 16), pb = odd ? (b0 >> 8) | (b1 << 8) : b0 | (b1 << 16);
                    u32 in = x + k < w;
                    o[k] = has_a && in ? chip_word(pa & 255u, (pa >> 8) & 255u, (pa >> 16) & 255u) : 0u;
                    o[4u + k] = has_b && in ? chip_word(pb & 255u, (pb >> 8) & 255u, (pb >> 16) & 255u) : 0u;
                }
            } else if (x + 4u <= w && dx + x + 4u <= 1024u) {
                const u16 *pa = a + dx + x, *pb = b + dx + x;
                if (has_a) { o[0] = colours[pa[0] & 0x7fffu]; o[1] = colours[pa[1] & 0x7fffu]; o[2] = colours[pa[2] & 0x7fffu]; o[3] = colours[pa[3] & 0x7fffu]; }
                else o[0] = o[1] = o[2] = o[3] = 0;
                if (has_b) { o[4] = colours[pb[0] & 0x7fffu]; o[5] = colours[pb[1] & 0x7fffu]; o[6] = colours[pb[2] & 0x7fffu]; o[7] = colours[pb[3] & 0x7fffu]; }
                else o[4] = o[5] = o[6] = o[7] = 0;
            } else {
                for (u32 k = 0; k < 4u; ++k) {
                    u32 in = x + k < w;
                    o[k] = has_a && in ? colours[a[(dx + x + k) & 1023u] & 0x7fffu] : 0u;
                    o[4u + k] = has_b && in ? colours[b[(dx + x + k) & 1023u] & 0x7fffu] : 0u;
                }
            }
        }
    }
}

/* The picture shown: by the chip in two pictures, each in its turn; by the processor (gfx_blit, unscaled) after
 * three refusals of the chip. A 4:3 picture as tall as the screen; its points repeated, not smoothed, when the
 * screen's size is a whole number of them. */
struct display { u32 dx, dy, w, h, deep; };

static void show(const struct display *d) {
    u32 dx = d->dx, dy = d->dy, w = d->w, h = d->h, deep = d->deep, pitch, rows, sw, sh;
    if (w > WIDEST) w = WIDEST;
    if (h > TALLEST) h = TALLEST;
    if (w < 16u || h < 16u) return;
    pitch = (w + 31u) & ~31u;
    rows = (h + 31u) & ~31u;
    sh = xo->height;
    sw = sh * 4u / 3u;
    if (sw > xo->width) {
        sw = xo->width;
        sh = sw * 3u / 4u;
    }
    if (shown.tiles[0] && shown.refused < 3u) {
        u32 *next = shown.tiles[shown.turn ^ 1u];
        to_tiles(next, dx, dy, w, h, pitch, rows, deep);
        if (xo->film_show(next, w, h, pitch, sw | ((sw % w == 0u && sh % h == 0u) ? XO_FILM_SHARP : 0u) | shown.at_once, sh)) {
            shown.turn ^= 1u;
            shown.refused = 0;
            return;
        }
        shown.refused++;
    }
    if (!shown.blit) {
        shown.blit = xo->memory_take(WIDEST * TALLEST * 4u);
        if (!shown.blit) return;
    }
    for (u32 y = 0; y < h; ++y) {
        const u16 *row = machine.gpu.vram + (((dy + y) & 511u) << 10);
        u32 *to = shown.blit + y * w;
        for (u32 x = 0; x < w; ++x) {
            u32 c = row[(dx + x) & 1023u];
            to[x] = ((c & 31u) << 19) | ((c & 0x3e0u) << 6) | ((c >> 7) & 0xf8u);
        }
    }
    xo->gfx_blit((xo->width - w) / 2u, (xo->height - h) / 2u, w, h, shown.blit);
    xo->gfx_present();
}

/* ---------------------------------------------------------------- the pad */
static u32 buttons_of(const struct xo_pad_state *p) {
    static const struct { u32 from, to; } map[] = {
        {XO_PAD_UP, PS1_PAD_UP}, {XO_PAD_DOWN, PS1_PAD_DOWN}, {XO_PAD_LEFT, PS1_PAD_LEFT}, {XO_PAD_RIGHT, PS1_PAD_RIGHT},
        {XO_PAD_START, PS1_PAD_START}, {XO_PAD_BACK, PS1_PAD_SELECT}, {XO_PAD_A, PS1_PAD_CROSS}, {XO_PAD_B, PS1_PAD_CIRCLE},
        {XO_PAD_X, PS1_PAD_SQUARE}, {XO_PAD_Y, PS1_PAD_TRIANGLE}, {XO_PAD_LB, PS1_PAD_L1}, {XO_PAD_RB, PS1_PAD_R1},
        {XO_PAD_LS, PS1_PAD_L3}, {XO_PAD_RS, PS1_PAD_R3}};
    u32 held = 0;
    s32 lx = (s16)p->lx, ly = (s16)p->ly;
    for (u32 i = 0; i < sizeof(map) / sizeof(map[0]); ++i) if (p->buttons & map[i].from) held |= 1u << map[i].to;
    if (p->lt > 100u) held |= 1u << PS1_PAD_L2;
    if (p->rt > 100u) held |= 1u << PS1_PAD_R2;
    if (lx < -16000) held |= 1u << PS1_PAD_LEFT;
    if (lx > 16000) held |= 1u << PS1_PAD_RIGHT;
    if (ly > 16000) held |= 1u << PS1_PAD_UP;
    if (ly < -16000) held |= 1u << PS1_PAD_DOWN;
    return held;
}

/* ---------------------------------------------------------------- the picture drawn by several threads */
/* (src/gpu.c, struct ps1_gpu: defer, band.) What draws is kept while the machine runs; then the tasks the kernel
 * gives (three at most) and this thread each draw a line in so many, every one from the same words in the same
 * order, at the picture's end, or as soon as something reads or writes the picture's memory (src/gpu.c, flush).
 * Since the user's "La vitesse d'abord" by default, before with Y held (`later`; Y held now: drawn at the picture's
 * end, as before; on the console, 18 December 2026, the race's processor no slower, the drawing done in time), the
 * tasks alone draw each picture while the processor computes the next one
 * (in another of the two queues); they are waited for before anything else is drawn, before the picture's memory is
 * read or written, and at the next picture's end, when that picture is shown, one picture late. Checked on the PC
 * (essais/essai_suivante.py): the machine the same after every picture. Without a task, drawn as it goes. */
#define QUEUE_WORDS (1u << 18)
static struct ps1_gpu copies[XO_TASKS_MOST + 1u];
static struct job {
    struct ps1_gpu *copy;
    const u32 *words;
    u32 count;
} jobs[XO_TASKS_MOST + 1u];
static u32 bands = 1, flush_tics, *queues[2], queue_turn, started[XO_TASKS_MOST + 1u], drawing, at_end, later;
/* With Y (the user's "La vitesse d'abord", 18 December 2026; drawn during the next picture it was slower on the
 * console, 1b6ac2cd): the kernel gives the tasks on the other core first, then the one on this thread's own core,
 * which then slows the processor down while it draws. That one is kept, doing nothing, to the end: the two others
 * draw, on the other core, while this one computes. */
static u32 spare;
static u32 nothing(void *argument) { (void)argument; return 0; }

static u32 band_work(void *argument) {
    struct job *job = argument;
    ps1_gpu_replay(job->copy, job->words, job->count);
    return 0;
}

/* The words handed to the tasks, drawn: waited for (those no task took, drawn here). */
static void band_wait(void) {
    u32 t;
    if (!drawing) return;
    t = tic();
    for (u32 k = 0; k < bands; ++k) {
        if (started[k]) xo->task_wait(started[k]);
        else band_work(&jobs[k]);
    }
    drawing = 0;
    flush_tics += tic() - t;
}

static void band_flush(void *host) {
    (void)host;
    band_wait();                                        /* The words handed over before: drawn first. */
    if (!machine.gpu.queued) return;
    for (u32 k = 0; k < bands; ++k) {                   /* Band 0 is this thread's, unless the tasks draw alone. */
        jobs[k].copy = &copies[k];
        jobs[k].words = machine.gpu.queue;
        jobs[k].count = machine.gpu.queued;
        started[k] = (later || k) ? xo->task_start(band_work, &jobs[k]) : 0u;
    }
    drawing = 1;
    if (later && at_end && queues[1]) {                 /* A picture's end: drawn while the next is computed, */
        queue_turn ^= 1u;                               /* which keeps its words in the other queue. */
        machine.gpu.queue = queues[queue_turn];
    } else {
        band_wait();
    }
}

static void bands_start(void) {
    if (xo->tasks < 1u || xo->tasks > XO_TASKS_MOST) {
        bands = 1;
        later = 0;
        return;
    }
    bands = later ? xo->tasks : xo->tasks + 1u;
    if (later && xo->tasks >= 3u) {                     /* The second task given is on this core: kept aside. */
        u32 first = xo->task_start(nothing, 0);
        spare = first ? xo->task_start(nothing, 0) : 0u;
        if (first) xo->task_wait(first);
        if (spare) bands = xo->tasks - 1u;
    }
    queues[0] = xo->memory_take(QUEUE_WORDS * 4u);
    if (!queues[0]) {
        bands = 1;
        later = 0;
        return;
    }
    if (later) queues[1] = xo->memory_take(QUEUE_WORDS * 4u);   /* Without it, each picture drawn at its end. */
    for (u32 k = 0; k < bands; ++k) ps1_gpu_band(&machine, &copies[k], k, bands);
    machine.gpu.queue = queues[0];
    machine.gpu.queue_most = QUEUE_WORDS;
    machine.gpu.queued = machine.gpu.dirty = 0;
    machine.gpu.flush = band_flush;
    machine.gpu.host = 0;
    machine.gpu.defer = 1;
}

/* ---------------------------------------------------------------- the sound */
/* (src/spu.c) What the sound chip made during the picture, 44 100 frames a second, given to the kernel, which keeps
 * about a third of a second. While a slow console makes less than a second of sound a second, what was missing was
 * heard as gaps ("son haché", tried on the console on 17 December 2026); since then the sound is stretched to the
 * time the console takes, as high as it was, only slower, as the game is (stretch.c). Without the memory for it, as
 * before. */
static s16 pcm[2u * 4096u];
static u32 sound_frames;
static struct stretch *stretch;

static u32 to_pcm(const short *samples, u32 frames, u32 rate, u32 channels) { return xo->sound_pcm(samples, frames, rate, channels); }
static u32 to_waiting(void) { return xo->sound_waiting(); }
static const struct stretch_out sound_to = {to_pcm, to_waiting};

static void sound_give(void) {
    u32 got = ps1_spu_take(&machine, pcm, 4096u);
    if (stretch) stretch_give(stretch, pcm, got, xo->uptime_ms(), &sound_to);
    else if (got && xo->sound_waiting() < 150u) sound_frames += xo->sound_pcm(pcm, got, 44100u, 2u);
}

/* ---------------------------------------------------------------- the memory card and the game kept */
/* (src/sio.c, src/state.c; the user's "il faut créer le système de carte mémoire et le système de reprise comme pour
 * NES et SNES", 18 December 2026.) The memory card in the first socket is the game's battery memory, which XenonOS
 * keeps for each game (game_fetch and game_store: <the game>.srm in the Saves folder beside it, 128 KiB, the layout
 * other emulators give a card); a new one, formatted, when there is none. It is kept once the game has not written
 * to it for 2 s (its own save over: the game is not held up while it writes), and when the game ends. The whole
 * machine is kept when the game ends (the guide button's "quit", or Back + LB + RB then A): packed, 1 to 2 MiB, it
 * needs a kernel of version 20 at least (8 MiB a state); the kernel gives it back when the game is played again
 * ("Jouer"; "Nouvelle partie" starts the game again, the card as it is). */
#define STATE_MOST (4u << 20)
#define CARD_REST_MS 2000u
static struct {
    u8 *data;
    u32 seen, changed, since, refused;
} card;
static u8 *state_memory;
static u32 *state_table;

static void say(const char *line1, const char *line2) {
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    xo->gfx_text(xo->width / 2u - 240u, xo->height / 2u - 40u, 2, 0xffffffu, 0, line1);
    if (line2) xo->gfx_text(xo->width / 2u - 240u, xo->height / 2u + 10u, 2, 0xb0b0b0u, 0, line2);
    xo->gfx_present();
}

/* The card, kept when the game wrote to it and has not since for CARD_REST_MS (or at the end: `last`). Refused once
 * (a game XenonOS keeps nothing for: none from Jeux), not asked again. 1 when the kernel was asked (it took time). */
static u32 card_keep(u32 now, u32 last) {
    u32 t, code;
    if (!card.data) return 0;
    if (machine.sio.written != card.seen) {
        card.seen = machine.sio.written;
        card.changed = 1;
        card.since = now;
    }
    if (!card.changed || card.refused || (!last && now - card.since < CARD_REST_MS)) return 0;
    card.changed = 0;
    t = tic();
    code = xo->game_store(XO_GAME_BATTERY, card.data, PS1_CARD_BYTES);
    xo->puts(code ? "PS1 : CARTE MEMOIRE NON GARDEE, CODE " : "PS1 : CARTE MEMOIRE GARDEE EN ");
    xo->put_dec(code ? code : (tic() - t) / TICS_MS);
    xo->puts(code ? "\n" : " MS\n");
    if (code) card.refused = 1;
    return 1;
}

/* Back + LB + RB together: asked first, as XSNES does. */
static u32 really_leave(void) {
    u32 held = 0xffffffffu;
    say("QUITTER LE JEU ?", "A : OUI, LA PARTIE EST GARDEE   B : NON");
    for (;;) {
        struct xo_pad_state p = {0};
        u32 pressed;
        xo->pad(&p);
        pressed = p.buttons & ~held;
        held = p.buttons;
        if (pressed & XO_PAD_A) return 1;
        if (pressed & XO_PAD_B) return 0;
        if ((xo->orders() & 0xffu) == XO_ORDER_QUIT) return 1;
        xo->sleep_ms(20);
    }
}

/* The game's end: its card, then the whole machine, kept. The picture's words drawn first: what is kept is whole. */
static void keep_game(void) {
    u32 t0, t1, bytes, code = 0;
    say("SAUVEGARDE DE LA PARTIE...", 0);
    band_wait();
    ps1_gpu_flush(&machine);
    band_wait();
    card_keep(xo->uptime_ms(), 1);
    if (!state_memory) {
        xo->puts(xo->version < 20u ? "PS1 : PARTIE NON GARDEE (NOYAU AVANT LA VERSION 20)\n"
                                   : "PS1 : PARTIE NON GARDEE (PAS ASSEZ DE MEMOIRE)\n");
        return;
    }
    t0 = tic();
    bytes = ps1_state_save(&machine, state_memory, STATE_MOST, state_table);
    t1 = tic();
    if (bytes) code = xo->game_store(XO_GAME_STATE, state_memory, bytes);
    if (!bytes || code) {
        xo->puts("PS1 : PARTIE NON GARDEE, CODE ");
        xo->put_dec(bytes ? code : 0xffu);
        xo->puts("\n");
        return;
    }
    xo->puts("PS1 : PARTIE GARDEE, ");
    xo->put_dec(bytes);
    xo->puts(" OCTETS (");
    xo->put_dec(bytes / ((PS1_RAM_BYTES + PS1_VRAM_WORDS * 2u + PS1_SOUND_BYTES) / 100u));
    xo->puts(" %), PLIEE EN ");
    xo->put_dec((t1 - t0) / TICS_MS);
    xo->puts(" MS, RANGEE EN ");
    xo->put_dec((tic() - t1) / TICS_MS);
    xo->puts(" MS\n");
}

/* ---------------------------------------------------------------- the measures */
static struct {
    u32 since, emulated, shown, emulating, longest, drawing, shapes;
    u32 rec[6];                         /* rec.c's counts at the last line. */
    u32 cycles, spun;                   /* The machine's cycles and those its waiting loops skipped, at the last line. */
    u32 sound;                          /* Giving the sound (stretch.c and the kernel). */
    u32 blocks;                         /* The film decoder's blocks at the last line. */
} m;
static u32 hundredths(u32 tics, u32 count) { return count ? tics / count * 100u / TICS_MS : 0u; }

/* Every 5 s, to the journal, in two lines (a line is cut at 100 signs): pictures computed and shown, the speed
 * against a real PlayStation, the shapes the machine drew; then a picture's computing (average and longest), its
 * showing, and the drawing done by the threads at the end of each picture, in hundredths of a millisecond. */
static void say_measures(u32 now, u32 period) {
    u32 spent = now - m.since;
    if (spent < 5000u * TICS_MS) return;
    xo->clear();
    xo->puts("PS1 5S : ");
    xo->put_dec(m.emulated);
    xo->puts(" IMAGES, ");
    xo->put_dec(m.shown);
    xo->puts(" MONTREES, VITESSE ");
    xo->put_dec(m.emulated * (period / 100u) / (spent / 10000u));
    xo->puts(" %, FORMES ");
    xo->put_dec(machine.gpu.drawn - m.shapes);
    xo->puts(", SON ");                                 /* Frames of sound given in the 5 s (220 500 at most). */
    if (stretch) {
        xo->put_dec(stretch->given);
        stretch->given = 0;
        if (stretch->stretching) {                      /* The speed it is stretched to. */
            xo->puts(" ETIRE A ");
            xo->put_dec(stretch_percent(stretch));
            xo->puts(" %");
        }
    } else {
        xo->put_dec(sound_frames);
    }
    sound_frames = 0;
    xo->puts("\nPS1 /100 MS : CALCUL ");
    xo->put_dec(hundredths(m.emulating, m.emulated));
    xo->puts(" MAX ");
    xo->put_dec(hundredths(m.longest, 1u));
    xo->puts(", MONTRER ");
    xo->put_dec(hundredths(m.drawing, m.shown));
    xo->puts(", FILS ");                                /* The drawing at the end, or the wait for the tasks'. */
    xo->put_dec(bands);
    xo->puts(later ? " ATTENTE " : " EN ");
    xo->put_dec(hundredths(flush_tics, m.emulated));
    xo->puts("\n");
    if (machine.rec) {                                  /* The translated processor: its blocks and code so far, */
        u32 now_counts[6];                              /* the instructions the interpreter took in the 5 s. */
        ps1_rec_counts(&machine, now_counts);
        xo->puts("PS1 TRADUIT : BLOCS ");
        xo->put_dec(now_counts[0]);
        xo->puts(", CODE ");
        xo->put_dec(now_counts[1] / 256u);
        xo->puts(" KO, VIDAGES ");
        xo->put_dec(now_counts[2]);
        xo->puts(", INTERP ");
        xo->put_dec(now_counts[3] - m.rec[3]);
        xo->puts(", ENTREES ");
        xo->put_dec(now_counts[4] - m.rec[4]);
        xo->puts(", REECRITS ");
        xo->put_dec(now_counts[5]);
        xo->puts("\n");
        for (u32 i = 0; i < 6u; ++i) m.rec[i] = now_counts[i];
    }
    {                                                   /* Where a picture's computing went (src/ps1.h, ps1_spent). */
        static const char *const names[PS1_SPENT_MDEC] = {"PS1 PARTS /100 MS : TRAD ", ", INTERP ", ", COMPIL ",
                                                           ", PUCES ", ", SPU ", ", GTE "};
        for (u32 k = 0; k < PS1_SPENT_MDEC; ++k) {
            xo->puts(names[k]);
            xo->put_dec(hundredths(ps1_spent[k], m.emulated));
            ps1_spent[k] = 0;
        }
        xo->puts(", SON ");
        xo->put_dec(hundredths(m.sound, m.emulated));
        if (machine.cpu.cycles != m.cycles) {           /* The cycles of the 5 s that waiting loops skipped. */
            xo->puts(", SAUTE ");
            xo->put_dec((machine.cpu.spun - m.spun) / ((machine.cpu.cycles - m.cycles) / 100u + 1u));
            xo->puts(" %");
        }
        xo->puts("\n");
        m.sound = 0;
        m.cycles = machine.cpu.cycles;
        m.spun = machine.cpu.spun;
    }
    if (machine.mdec.blocks != m.blocks) {              /* A film (src/mdec.c): its blocks in the 5 s, their time. */
        u32 blocks = machine.mdec.blocks - m.blocks, t = ps1_spent[PS1_SPENT_MDEC];
        xo->puts("PS1 FILM 5S : BLOCS ");
        xo->put_dec(blocks);
        xo->puts(", MDEC ");
        xo->put_dec(hundredths(t, m.emulated));
        xo->puts(" /100 MS PAR IMAGE, ");
        xo->put_dec(t / blocks * 20u + t % blocks * 20u / blocks);     /* A tick of the time base: 20 ns. */
        xo->puts(" NS PAR BLOC\n");
    }
    ps1_spent[PS1_SPENT_MDEC] = 0;
    m.blocks = machine.mdec.blocks;
    m.since = now;
    flush_tics = 0;
    m.emulated = m.shown = m.emulating = m.longest = m.drawing = 0;
    m.shapes = machine.gpu.drawn;
}

static void wait_b(void) {
    for (;;) {
        struct xo_pad_state p = {0};
        xo->pad(&p);
        if (p.buttons & XO_PAD_B) return;
        if ((xo->orders() & 0xffu) == XO_ORDER_QUIT) return;
        xo->sleep_ms(20);
    }
}

static u32 app(const struct xo_api *api) {
    /* Each BIOS file's name and its region; BIOS.BIN: whatever the user put there. */
    static const struct { const char *name; u8 region; } files[] = {
        {"SCPH5502.BIN", 'E'}, {"SCPH5501.BIN", 'A'}, {"SCPH1001.BIN", 'A'}, {"SCPH5500.BIN", 'I'}, {"BIOS.BIN", 0}};
    u8 *ram, *bios, *sound;
    u16 *vram;
    u32 found = 0xffu, start, late = 0, frames = 0, with_disc, last_spent = 0, shown_tics, kept_waiting = 0;
    struct display kept = {0, 0, 0, 0, 0};
    struct xo_pad_state held = {0};
    xo = api;
    api->pad(&held);                                    /* X + BACK held while it starts: the interpreter; Y: drawn at the end; */
    later = (held.buttons & XO_PAD_Y) == 0;             /* Drawn during the next picture, unless Y is held. */
    shown.at_once = api->version >= 19u && !(held.buttons & XO_PAD_LB) ? XO_FILM_NOW : 0u;
    ps1_clock = tic;                                    /* The machine's measures, in the time base's ticks. */
    api->clear();
    api->color(XO_COLOR_TITLE);
    api->puts("PS1 - EMULATEUR PLAYSTATION\n\n");
    api->color(XO_COLOR_WHITE);
    ram = api->memory_take(PS1_RAM_BYTES);
    bios = api->memory_take(PS1_BIOS_BYTES);
    vram = api->memory_take(PS1_VRAM_WORDS * 2u);
    sound = api->memory_take(PS1_SOUND_BYTES);
    shown.colours = api->memory_take(0x8000u * 4u);
    shown.tiles[0] = api->memory_take(WIDEST * TALLEST * 4u);
    shown.tiles[1] = shown.tiles[0] ? api->memory_take(WIDEST * TALLEST * 4u) : 0;
    if (!ram || !bios || !vram || !sound || !shown.colours) {
        api->puts("PAS ASSEZ DE MEMOIRE.\nB : QUITTER.\n");
        wait_b();
        return 1;
    }
    if (!shown.tiles[1]) shown.tiles[0] = 0;
    stretch = api->memory_take(sizeof(struct stretch));
    card.data = api->memory_take(PS1_CARD_BYTES);
    if (api->version >= 20u) {                          /* States of up to 8 MiB (the game kept: above). */
        state_memory = api->memory_take(STATE_MOST);
        state_table = state_memory ? api->memory_take(PS1_STATE_TABLE * 4u) : 0;
        if (!state_table) state_memory = 0;
    }
    ps1_start(&machine, ram, bios, vram, sound);        /* (The disc is said to the machine before its BIOS is read.) */
    if (card.data) {
        u32 got = api->game_fetch(XO_GAME_BATTERY, card.data, PS1_CARD_BYTES);
        if (got != PS1_CARD_BYTES) ps1_card_format(card.data);
        machine.sio.card[0] = card.data;
        api->puts(got == PS1_CARD_BYTES ? "PS1 : CARTE MEMOIRE 1 : CELLE DU JEU\n" : "PS1 : CARTE MEMOIRE 1 : NEUVE, FORMATEE\n");
    }
    with_disc = disc_open();
    for (u32 turn = 0; turn < 2u && found == 0xffu; ++turn)             /* The disc's own region first, then any. */
        for (u32 i = 0; i < sizeof(files) / sizeof(files[0]) && found == 0xffu; ++i) {
            if (!turn && (!machine.disc.region || files[i].region != machine.disc.region)) continue;
            if (api->file_read(files[i].name, 0, bios, PS1_BIOS_BYTES) == PS1_BIOS_BYTES) found = i;
        }
    if (found == 0xffu) {
        api->puts("LE BIOS DE VOTRE PLAYSTATION N'EST PAS A COTE DU PROGRAMME.\n");
        api->puts("POSEZ-Y SCPH5502.BIN, SCPH5501.BIN, SCPH5500.BIN OU SCPH1001.BIN.\n\nB : QUITTER.\n");
        wait_b();
        return 1;
    }
    api->puts("PS1 : BIOS ");
    api->puts(files[found].name);
    if (with_disc) {
        static char letter[2];
        letter[0] = machine.disc.region ? (char)machine.disc.region : '?';
        api->puts(disc.raw ? ", DISQUE EN SECTEURS ENTIERS, REGION " : ", DISQUE EN DONNEES SEULES, REGION ");
        api->puts(letter);
        api->puts(", SECTEURS ");
        api->put_dec(disc.sectors);
        api->puts("\n");
        if (!machine.disc.region) machine.disc.region = files[found].region ? files[found].region : (u8)'E';
    } else {
        api->puts(", SANS DISQUE.\n");
    }
    colours_make();
    ps1_reset(&machine);                                /* Started again, now that its BIOS and its disc are there. */
    machine.spin_off = (held.buttons & XO_PAD_RB) != 0; /* RB: every waiting loop turned, as before (src/cpu.c). */
    if (machine.spin_off) api->puts("PS1 : ATTENTES TOURNEES COMME AVANT (RB)\n");
    api->puts(shown.at_once ? "PS1 : IMAGE MONTREE SANS ATTENDRE L'ECRAN\n"
                            : "PS1 : IMAGE MONTREE AU BALAYAGE DE L'ECRAN\n");
    if ((held.buttons & (XO_PAD_X | XO_PAD_BACK)) != (XO_PAD_X | XO_PAD_BACK)) {     /* Translated: 24 MiB, or less. */
        static const u32 sizes[] = {24u << 20, 16u << 20, 12u << 20, 8u << 20};
        for (u32 i = 0; i < 4u && !machine.rec; ++i) {
            u8 *memory = api->memory_take(sizes[i]);
            if (memory) ps1_rec_start(&machine, memory, sizes[i]);
        }
    }
    api->puts(machine.rec ? "PS1 : PROCESSEUR TRADUIT\n" : "PS1 : PROCESSEUR INTERPRETE\n");
    bands_start();
    api->puts("PS1 : IMAGE DESSINEE PAR ");
    api->put_dec(machine.gpu.defer ? bands : 1u);
    api->puts(!machine.gpu.defer ? " FIL, LE PRINCIPAL\n" : !queues[1] ? " FILS\n"
              : spare ? " FILS DE L'AUTRE COEUR PENDANT L'IMAGE SUIVANTE\n" : " FILS PENDANT L'IMAGE SUIVANTE\n");
    if (state_memory) {                                 /* The game kept: taken up where it was. */
        u32 got = api->game_fetch(XO_GAME_STATE, state_memory, STATE_MOST);
        if (got && ps1_state_load(&machine, state_memory, got)) {
            if (machine.gpu.defer)
                for (u32 k = 0; k < bands; ++k) ps1_gpu_band(&machine, &copies[k], k, bands);
            card.seen = machine.sio.written;
            api->puts("PS1 : PARTIE REPRISE\n");
        } else if (got) {                               /* Its memories may be written over in part: emptied. */
            memset(ram, 0, PS1_RAM_BYTES);
            memset(vram, 0, PS1_VRAM_WORDS * 2u);
            memset(sound, 0, PS1_SOUND_BYTES);
            ps1_reset(&machine);
            api->puts("PS1 : LA PARTIE GARDEE NE SE LIT PAS : NOUVELLE PARTIE\n");
            api->sleep_ms(1500);
        }
    }
    api->gfx_start(0);
    if (stretch) stretch_reset(stretch, api->uptime_ms());
    start = tic();
    m.since = start;
    m.blocks = machine.mdec.blocks;                     /* (A game taken up kept its count.) */
    for (;;) {
        /* A real machine's picture: 49.76 a second (PAL) or 59.83 (NTSC), in ticks. */
        u32 period = (machine.gpu.status & 0x100000u) ? 1002291u : 833668u, begun, t0, t1, spent, skip;
        struct xo_pad_state p = {0};
        s32 wait;
        if ((frames & 3u) == 0u && (api->orders() & 0xffu) == XO_ORDER_QUIT) break;
        if (!api->player_pad(1, &p)) api->pad(&p);
        if ((p.buttons & (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave()) break;
            start = tic();                              /* Not caught up: counted from now. */
            if (stretch) stretch_reset(stretch, api->uptime_ms());
            continue;
        }
        machine.sio.buttons[0] = buttons_of(&p);
        begun = tic();
        /* More than a picture behind: not shown, when that lets it catch up (the computing alone fits in a real
         * picture's time); otherwise showing it costs little and leaving it out would only make it jerky. */
        skip = late < 3u && (s32)(begun - start) > (s32)period && last_spent < period;
        late = skip ? late + 1u : 0u;
        t0 = tic();
        ps1_run_frame(&machine);
        shown_tics = 0;
        if (later) {
            band_wait();                                /* The picture before: drawn (its tasks had a picture's */
            if (kept_waiting && !skip) {                /* time), shown now; */
                u32 s = tic();
                show(&kept);
                shown_tics = tic() - s;
                m.shown++;
                m.drawing += shown_tics;
            }
            ps1_gpu_display(&machine, &kept.dx, &kept.dy, &kept.w, &kept.h, &kept.deep);
            kept_waiting = 1;
            at_end = 1;                                 /* this one handed to the tasks, shown at the next one's end. */
            ps1_gpu_flush(&machine);
            at_end = 0;
        } else {
            ps1_gpu_flush(&machine);                    /* What was kept, drawn now by every thread. */
        }
        {
            u32 s = tic();
            sound_give();
            m.sound += tic() - s;
        }
        t1 = tic();
        spent = t1 - t0 - shown_tics;
        last_spent = spent;
        frames++;
        m.emulated++;
        m.emulating += spent;
        if (spent > m.longest) m.longest = spent;
        if (!later && !skip) {                          /* Drawn at its end: shown now. */
            struct display now;
            ps1_gpu_display(&machine, &now.dx, &now.dy, &now.w, &now.h, &now.deep);
            show(&now);
            m.shown++;
            m.drawing += tic() - t1;
        }
        say_measures(tic(), period);
        if ((frames & 15u) == 0u && card_keep(api->uptime_ms(), 0)) {     /* The card kept once the game stopped */
            start = tic();                              /* writing to it; the time it took not caught up. */
            if (stretch) stretch_reset(stretch, api->uptime_ms());
        }
        start += period;
        wait = (s32)(start - tic());
        if (wait >= (s32)TICS_MS && wait < 100 * (s32)TICS_MS) api->sleep_ms((u32)wait / TICS_MS);
        else if (wait < -100 * (s32)TICS_MS) start = tic();           /* Far behind: counted from now. */
    }
    keep_game();                                        /* Its card and the whole machine (above). */
    band_wait();                                        /* The tasks' drawing done before the program ends. */
    api->gfx_end();
    api->clear();
    return 0;
}
XO_APP(app);
