/* GB.XOA: a Game Boy and Game Boy Color emulator for XenonOS, the port of Gambatte (libretro's fork; Sindre Aamas:
 * GPL-2.0). This file and the port's others are written for XenonOS, GPL-2.0.
 *
 * Built as MD.XOA and SMS.XOA are: the game comes as the document (the section Jeux), the picture goes to the screen
 * by the graphics chip (film_show, each point repeated), the sound to the kernel at 48 000 frames a second, the pad
 * is the first player's, and the game is kept when it is left (game_store: the whole machine, and the cartridge's
 * memory with its clock when it has them) and taken up again when the user asks for it (game_fetch).
 *
 * The pad: the cross or the left stick; A or X = the Game Boy's B, B or Y = its A (its two buttons in their places,
 * B on the left, A on the right, as SMS.XOA's 1 and 2); BACK = SELECT, START = START. LB + RB together ask whether
 * to leave. The speed is the console's own: 4 194 304 cycles a second, a picture every 70 224 (59.73 a second),
 * counted by its sound samples. Every 5 s a line of measures goes to the journal. */
#define XO_APP_FLOAT 1
#define XO_APP_NEEDS 16
#include "xo_app.h"
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "gb_core.h"

static const struct xo_api *xo;
static uint32_t started;                /* gfx_start was called. */

/* ---------------------------------------------------------------- a stop */
_Noreturn void video_fatal(const char *why) {
    if (xo) {
        if (started) xo->gfx_end();
        xo->sound_stop();
        xo->clear();
        xo->color(XO_COLOR_RED);
        xo->puts("GB.XOA S'EST ARRETE : ");
        xo->puts(why);
        xo->puts("\n");
        xo->sleep_ms(5000);
    }
#if defined(XO_APP_PROTECTED)
    xo_request(XO_REQUEST_EXIT, 1u, 0, 0, 0, 0, 0);
#endif
#if defined(__powerpc__)
    for (;;) __builtin_trap();
#else
    abort();
#endif
}
#if defined(__powerpc__)
uint32_t video_milliseconds(void) { return xo ? xo->uptime_ms() : 0u; }

/* The cartridges' clocks (MBC3, HuC3) read the time of day: the console's clock when it knows it, else a day of
 * 2026 that goes on with the kernel's time (the game's clock then only runs while it plays). Asked of the kernel
 * once, then counted on the kernel's milliseconds. */
long long video_seconds(void) {
    static long long base;
    static uint32_t base_ms, known;
    if (!xo) return 0;
    if (!known) {
        uint32_t utc = xo->clock_utc();
        base = utc ? (long long)utc : 1767225600ll;     /* 1 January 2026 when the clock is not known. */
        base_ms = xo->uptime_ms();
        known = 1;
    }
    return base + (long long)((xo->uptime_ms() - base_ms) / 1000u);
}

/* The program's static objects with a constructor: a C library's start runs them, and nothing does here (the kernel
 * calls the program's function), as N64.XOA found. Run once, after the heap (they may allocate). On the PC the C
 * library's start runs them. */
extern void (*const __init_array_start[])(void);
extern void (*const __init_array_end[])(void);
static void run_constructors(void) {
    for (void (*const *f)(void) = __init_array_start; f < __init_array_end; ++f) (*f)();
}
#endif

/* ---------------------------------------------------------------- time, for the measures */
/* The time base, read by the program itself (49 875 ticks a millisecond on the Xenon); on the PC, the kernel's
 * milliseconds. */
#define TICS_MS 49875u
static uint32_t tic(void) {
#if defined(__powerpc__)
    uint32_t t;
    __asm__ volatile("mftb %0" : "=r"(t));
    return t;
#else
    return xo->uptime_ms() * TICS_MS;
#endif
}

/* Every 5 s, what the console managed, to the hidden text screen (the kernel sends it to its journal): pictures
 * emulated, shown; a picture's computing (on average and the longest), its drawing, and the time spent outside both
 * and outside the waits (the pads, the sound, the kernel's services), in hundredths of a millisecond. One line at a
 * time (of two said together the journal loses the first), under 100 characters. */
static struct {
    uint32_t since, emulated, shown, emulating, longest, drawing, outside;
} m;
static uint32_t hundredths(uint32_t tics, uint32_t count) { return count ? tics / count * 100u / TICS_MS : 0u; }

static void say_measures(uint32_t now) {
    if (now - m.since < 5000u * TICS_MS || !m.emulated) return;
    xo->clear();
    xo->puts("GB 5S : ");
    xo->put_dec(m.emulated);
    xo->puts(" IMAGES, ");
    xo->put_dec(m.shown);
    xo->puts(" MONTREES, CALCUL ");
    xo->put_dec(hundredths(m.emulating, m.emulated));
    xo->puts(" MAX ");
    xo->put_dec(hundredths(m.longest, 1u));
    xo->puts(" DESSIN ");
    xo->put_dec(hundredths(m.drawing, m.shown));
    xo->puts(" HORS ");
    xo->put_dec(hundredths(m.outside, m.emulated));
    xo->puts(gb_is_cgb() ? " /100 MS, GBC\n" : " /100 MS, GB\n");
    uint32_t keep = now;
    memset(&m, 0, sizeof(m));
    m.since = keep;
}

/* ---------------------------------------------------------------- the screen */
/* The core's picture: 160 x 144 words 0x00RRGGBB. It goes to the chip in its tiles of 32 x 32 points (xo_app.h,
 * film_show), two rows at a time as the chip keeps them (8 words: 4 points of a row, the 4 below), each word as the
 * chip takes it (blue, green, red, zero from its first byte); 160 rows (past the picture, black). */
#define PIC_W 160u
#define PIC_H 144u
#define PITCH 160u                              /* PIC_W, a whole number of tiles. */
#define ROWS 160u                               /* PIC_H rounded up to a tile. */
#define TILE_WORDS (PITCH * ROWS)

/* A word 0x00RRGGBB as the chip takes it: its bytes blue, green, red, zero. */
static uint32_t chip_of(uint32_t c) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return c & 0xffffffu;                       /* The PC (the simulator): the chip's bytes are this word's. */
#else
    return (c & 0xffu) << 24 | ((c >> 8) & 0xffu) << 16 | ((c >> 16) & 0xffu) << 8;
#endif
}

static void to_tiles(const uint32_t *picture, uint32_t *tiles) {
    for (uint32_t y = 0; y < ROWS; y += 2u) {
        uint32_t *out = tiles + (y / 32u) * PITCH * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        const uint32_t *a = picture + y * PIC_W, *b = a + PIC_W;
        uint32_t has_a = y < PIC_H, has_b = y + 1u < PIC_H;
        for (uint32_t x = 0; x < PITCH; x += 4u) {
            uint32_t *o = out + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            for (uint32_t k = 0; k < 4u; ++k) {
                o[k] = has_a ? chip_of(a[x + k]) : 0u;
                o[4u + k] = has_b ? chip_of(b[x + k]) : 0u;
            }
        }
    }
}

/* A line in the middle of the screen, over black (the processor's drawing, not the chip's). */
static void say(const char *line1, const char *line2) {
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    xo->gfx_text(xo->width / 2 - 240, xo->height / 2 - 40, 2, 0xffffffu, 0, line1);
    if (line2) xo->gfx_text(xo->width / 2 - 240, xo->height / 2 + 10, 2, 0xb0b0b0u, 0, line2);
    xo->gfx_present();
}

/* The picture shown: by the chip in two pictures, each in its turn (the chip reads one while the next is made); by
 * the processor (gfx_blit, each point repeated up to 4 times) after three refusals of the chip. The size of the
 * screen's points is the largest whole number that fits (5 in 720p: 800 x 720). */
static struct {
    uint32_t *chip[2], turn, refused, scale;
    uint32_t *blit;
} shown;

static void show(void) {
    const uint32_t *picture = gb_picture();
    if (!shown.scale) {
        uint32_t s = xo->width / PIC_W;
        if (xo->height / PIC_H < s) s = xo->height / PIC_H;
        shown.scale = s ? s : 1u;
        xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    }
    if (shown.chip[0] && shown.refused < 3u) {
        uint32_t *next = shown.chip[shown.turn ^ 1u];
        to_tiles(picture, next);
        if (xo->film_show(next, PIC_W, PIC_H, PITCH, (PIC_W * shown.scale) | XO_FILM_SHARP, PIC_H * shown.scale)) {
            shown.turn ^= 1u;
            shown.refused = 0;
            return;
        }
        shown.refused++;
    }
    uint32_t s = shown.scale > 4u ? 4u : shown.scale, ww = PIC_W * s, hh = PIC_H * s;
    if (!shown.blit) {
        shown.blit = xo->memory_take(PIC_W * 4u * PIC_H * 4u * 4u);
        if (!shown.blit) return;
    }
    for (uint32_t y = 0; y < PIC_H; y++) {
        uint32_t *dst = shown.blit + y * s * ww;
        const uint32_t *src = picture + y * PIC_W;
        for (uint32_t x = 0; x < PIC_W; x++) {
            uint32_t c = src[x] & 0xffffffu;
            for (uint32_t k = 0; k < s; k++) dst[x * s + k] = c;
        }
        for (uint32_t k = 1; k < s; k++)
            for (uint32_t x = 0; x < ww; x++) dst[k * ww + x] = dst[x];
    }
    xo->gfx_blit((xo->width - ww) / 2u, (xo->height - hh) / 2u, ww, hh, shown.blit);
    xo->gfx_present();
}

/* ---------------------------------------------------------------- the pad */
/* Gambatte's buttons (inputgetter.h). */
enum { GB_A = 0x01u, GB_B = 0x02u, GB_SELECT = 0x04u, GB_START = 0x08u, GB_RIGHT = 0x10u, GB_LEFT = 0x20u,
       GB_UP = 0x40u, GB_DOWN = 0x80u };

static uint32_t buttons_of(const struct xo_pad_state *p) {
    uint32_t b = p->buttons, out = 0;
    int32_t lx = (int16_t)p->lx, ly = (int16_t)p->ly;
    if ((b & XO_PAD_UP) || ly > 16000) out |= GB_UP;
    if ((b & XO_PAD_DOWN) || ly < -16000) out |= GB_DOWN;
    if ((b & XO_PAD_LEFT) || lx < -16000) out |= GB_LEFT;
    if ((b & XO_PAD_RIGHT) || lx > 16000) out |= GB_RIGHT;
    /* A Game Boy's cross cannot press two opposite ways at once; some games go wrong when told so. */
    if ((out & (GB_UP | GB_DOWN)) == (GB_UP | GB_DOWN)) out &= ~(GB_UP | GB_DOWN);
    if ((out & (GB_LEFT | GB_RIGHT)) == (GB_LEFT | GB_RIGHT)) out &= ~(GB_LEFT | GB_RIGHT);
    if (b & (XO_PAD_A | XO_PAD_X)) out |= GB_B;
    if (b & (XO_PAD_B | XO_PAD_Y)) out |= GB_A;
    if (b & XO_PAD_BACK) out |= GB_SELECT;
    if (b & XO_PAD_START) out |= GB_START;
    return out;
}

/* The first pad alone (player_pad(1)), or all of them together when it is not there (a keyboard). */
static uint32_t read_pad(void) {
    struct xo_pad_state p;
    memset(&p, 0, sizeof(p));
    if (!xo->player_pad(1, &p)) xo->pad(&p);
    gb_set_pad(buttons_of(&p));
    return p.buttons;
}

/* ---------------------------------------------------------------- the game kept, taken up */
static uint8_t *state, *battery;
static uint32_t state_room, battery_bytes;

/* The game's state, then its cartridge's memory (and clock), kept on the key by XenonOS. */
static void keep(void) {
    say("SAUVEGARDE DE LA PARTIE...", 0);
    uint32_t bytes = state ? gb_state_save(state, state_room) : 0u;
    if (bytes) xo->game_store(XO_GAME_STATE, state, bytes);
    if (battery) {
        gb_battery_read(battery);
        xo->game_store(XO_GAME_BATTERY, battery, battery_bytes);
    }
}

/* LB + RB: leave? A yes (the game is kept), B no. */
static uint32_t really_leave(void) {
    uint32_t held = 0xffffffffu;
    say("QUITTER LE JEU ?", "A : OUI, LA PARTIE EST GARDEE   B : NON");
    for (;;) {
        struct xo_pad_state p = {0};
        xo->pad(&p);
        uint32_t pressed = p.buttons & ~held;
        held = p.buttons;
        if (pressed & XO_PAD_A) return 1;
        if (pressed & XO_PAD_B) return 0;
        if ((xo->orders() & 0xffu) == XO_ORDER_QUIT) return 1;
        xo->sleep_ms(20);
    }
}

/* ---------------------------------------------------------------- the program */
static uint32_t stop(const char *why) {
    if (started) xo->gfx_end();
    xo->clear();
    xo->puts(why);
    xo->puts("\nB : QUITTER.\n");
    for (;;) {
        struct xo_pad_state p = {0};
        xo->pad(&p);
        if (p.buttons & XO_PAD_B) break;
        if ((xo->orders() & 0xffu) == XO_ORDER_QUIT) break;
        xo->sleep_ms(20);
    }
    return 1;
}

#define GAME_MOST (8u << 20)                    /* The largest Game Boy Color cartridges hold 8 MiB. */

/* A file's size beside the program (file_read only reads): the first offset where nothing is read, found by
 * doubling then halving; 0 when there is no such file or it is larger than GAME_MOST. */
static uint32_t file_size(const char *file) {
    uint8_t byte;
#define THERE(at) (xo->file_read(file, (at), &byte, 1) == 1)
    if (!THERE(0)) return 0;
    uint32_t low = 0, high = 1;                 /* Byte `low` is there; byte `high` is to be found out. */
    while (THERE(high)) {
        low = high;
        if (high > GAME_MOST) return 0;
        high *= 2u;
    }
    while (high - low > 1u) {
        uint32_t middle = low + (high - low) / 2u;
        if (THERE(middle)) low = middle;
        else high = middle;
    }
#undef THERE
    return high;
}

static uint32_t main_app(const struct xo_api *api) {
    xo = api;
    char name[256] = {0};
    uint32_t size = xo->doc_name(name, sizeof(name));
    xo->clear();
    xo->puts("GB.XOA - GAME BOY ET GAME BOY COLOR (GAMBATTE)\nCHARGEMENT DU JEU...\n");
    /* Started without a document (from the file browser): GAME.GB or GAME.GBC, else DEMO.GB, beside the program, as
     * MD.XOA plays its GAME.MD. */
    static const char *const beside_names[] = {"GAME.GB", "GAME.GBC", "DEMO.GB"};
    const char *beside = 0;
    for (uint32_t i = 0; !size && i < 3u; i++)
        if ((size = file_size(beside_names[i])) != 0) beside = beside_names[i];
    if (!size) return stop("AUCUN JEU : LANCER UN JEU GAME BOY DEPUIS L'ONGLET JEUX\n(OU METTRE GAME.GB A COTE DE GB.XOA).");
    if (size > GAME_MOST || size == 0xffffffffu) return stop("JEU TROP GRAND.");
    if (size < 0x150u) return stop("JEU TROP PETIT.");
#if defined(__powerpc__)
    /* The C library's memory: the game twice (as read, then the core's own copy), and 4 MiB (the cartridge's memory,
     * the saved game, the core's machine). */
    uint32_t heap_bytes = 2u * ((size + 0xffffu) & ~0xffffu) + (4u << 20);
    void *heap = xo->memory_take(heap_bytes);
    if (!heap) return stop("PAS ASSEZ DE MEMOIRE POUR LE JEU.");
    video_heap(heap, heap_bytes);
    run_constructors();
#endif
    uint8_t *rom = malloc(size);
    if (!rom) return stop("PAS ASSEZ DE MEMOIRE POUR LE JEU.");
    for (uint32_t at = 0; at < size;) {
        uint32_t piece = size - at > 65536u ? 65536u : size - at;
        uint32_t got = beside ? xo->file_read(beside, at, rom + at, piece) : xo->doc_read(at, rom + at, piece);
        if (got != piece) return stop("JEU TRONQUE OU MAL LU.");
        at += piece;
    }
    if (gb_load(rom, size)) return stop("CARTOUCHE INCONNUE DE GAMBATTE (MBC6, MBC7, CAMERA...) OU JEU ABIME.");
    free(rom);

    /* The cartridge's memory, kept by XenonOS for each game; then the game where it was left, when the user asked
     * for it (XenonOS gives the state only then). */
    battery_bytes = gb_battery_size();
    if (battery_bytes) {
        battery = malloc(battery_bytes);
        if (battery && xo->game_fetch(XO_GAME_BATTERY, battery, battery_bytes) == battery_bytes)
            gb_battery_write(battery);
    }
    state_room = gb_state_size();
    state = state_room ? malloc(state_room) : 0;
    uint32_t kept = state ? xo->game_fetch(XO_GAME_STATE, state, state_room) : 0u;
    if (kept && !gb_state_load(state, kept)) {
        xo->puts("LA PARTIE GARDEE NE SE LIT PAS : NOUVELLE PARTIE.\n");
        xo->sleep_ms(1500);
        gb_reset();
        if (battery && xo->game_fetch(XO_GAME_BATTERY, battery, battery_bytes) == battery_bytes)
            gb_battery_write(battery);
    }

    xo->gfx_start(0);
    started = 1;
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    shown.chip[0] = xo->memory_take(TILE_WORDS * 4u);
    shown.chip[1] = shown.chip[0] ? xo->memory_take(TILE_WORDS * 4u) : 0;
    if (!shown.chip[1] || (((uintptr_t)shown.chip[0] | (uintptr_t)shown.chip[1]) & 4095u)) shown.chip[0] = 0;

    /* The console's own speed: 2 097 152 sound samples a second (half its cycles), 35 112 a picture, counted on the
     * time base the program reads itself (tic: no call to the kernel). A picture more than one behind is computed
     * without being shown (3 in a row at most), and the time is made up. */
    const uint32_t period = (uint32_t)(35112ull * (TICS_MS * 1000ull) >> 21);
    uint64_t samples = 0;
    uint32_t start = tic(), late = 0, leave = 0, loop_end = start;
    m.since = start;
    for (uint32_t frame = 0;; frame++) {
        uint32_t next = start + (uint32_t)(samples * (TICS_MS * 1000ull) >> 21);
        uint32_t begun = tic();
        if ((frame & 3u) == 0 && (xo->orders() & 0xffu) == XO_ORDER_QUIT) {  /* The guide button. */
            leave = 1;
            break;
        }
        uint32_t held = read_pad();
        if ((held & (XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave()) {
                leave = 1;
                break;
            }
            xo->gfx_fill(0, 0, xo->width, xo->height, 0);
            shown.scale = 0;
            start = loop_end = tic();           /* The time counted again from here. */
            samples = 0;
            continue;
        }
        uint32_t skip = late < 3u && (int32_t)(begun - next) > (int32_t)period;
        late = skip ? late + 1u : 0u;
        int pictured = 0;
        uint32_t t0 = tic();
        samples += gb_frame(&pictured);
        uint32_t t1 = tic(), spent = t1 - t0, drawn = 0;
        m.emulated++;
        m.emulating += spent;
        if (spent > m.longest) m.longest = spent;
        if (!skip && pictured) {
            show();
            m.shown++;
            drawn = tic() - t1;
            m.drawing += drawn;
        }
        uint32_t frames = 0;
        const int16_t *pcm = gb_sound(&frames);
        if (frames > 0 && xo->sound_waiting() < 70u) xo->sound_pcm(pcm, frames, 48000u, 2u);
        say_measures(tic());
        next = start + (uint32_t)(samples * (TICS_MS * 1000ull) >> 21);
        uint32_t before_wait = tic();
        m.outside += (before_wait - loop_end) - spent - drawn;     /* The pad, the sound, the measures. */
        int32_t wait = (int32_t)(next - before_wait);
        if (wait >= (int32_t)TICS_MS && wait < 100 * (int32_t)TICS_MS) xo->sleep_ms((uint32_t)wait / TICS_MS);
        else if (wait < -100 * (int32_t)TICS_MS) {      /* Far behind (a pause of the kernel): counted from now. */
            start = tic();
            samples = 0;
        }
        loop_end = tic();
    }
    xo->sound_stop();
    if (leave) keep();
    xo->gfx_end();
    xo->clear();
    return 0;
}
XO_APP(main_app);
