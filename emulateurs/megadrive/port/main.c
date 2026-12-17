/* MD.XOA: a Sega Mega Drive (Genesis) emulator for XenonOS, the port of Mednafen's Mega Drive module (Genesis Plus
 * by Charles MacDonald, and the Mednafen Team; its 68000 Mednafen's, its Z80 Fuse's: GPL-2.0-or-later), with the
 * YM2612 of ymfm (Aaron Giles, BSD-3-Clause) and the PSG of CrabEmu (Lawrence Sebald, GPL-2.0). This file and the
 * port's others are written for XenonOS, GPL-2.0.
 *
 * Built as SMS.XOA is: the game comes as the document (the section Jeux), the picture goes to the screen by the
 * graphics chip (film_show, each point repeated), the sound to the kernel at 48 000 frames a second, the pads are
 * the console's players (four with a tap, when the game uses one), and the game is kept when it is left
 * (game_store: the whole machine, and the cartridge's memory when it has one) and taken up again when the user
 * asks for it (game_fetch).
 *
 * The pad: the cross or the left stick; X = A, A = B, B = C (the Mega Drive's three buttons, in a row as on its
 * pad); for a game made for the six-button pad, Y = Y, LB or LT = X, RB or RT = Z, BACK = MODE; START = START.
 * LB + RB together ask whether to leave. The speed is the console's own: 59.92 pictures a second, or 49.70 for a
 * European game (its cartridge says so, or its file's name does when the cartridge allows it). Every 5 s a line
 * of measures goes to the journal. */
#define XO_APP_FLOAT 1
#define XO_APP_NEEDS 16
#define XO_APP_TASKS 1                          /* A thread for the YM2612's samples (md_sound.cpp). */
#include "xo_app.h"
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "md_core.h"

static const struct xo_api *xo;
static uint32_t started;                /* gfx_start was called. */

/* ---------------------------------------------------------------- a stop */
_Noreturn void video_fatal(const char *why) {
    if (xo) {
        if (started) xo->gfx_end();
        xo->sound_stop();
        xo->clear();
        xo->color(XO_COLOR_RED);
        xo->puts("MD.XOA S'EST ARRETE : ");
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

/* The program's static objects with a constructor (the module's 68000 and VDP, ymfm's YM2612): a C library's start
 * runs them, and nothing does here (the kernel calls the program's function), as N64.XOA found. Run once, after the
 * heap (they allocate). On the PC the C library's start runs them. */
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
 * emulated, shown, skipped; a picture's computing (on average and the longest), its drawing, and the time spent
 * outside both and outside the waits (the kernel's services), in hundredths of a millisecond. 2.5 s later, the
 * parts of one picture in 64 (md_measures): the 68000, the Z80 (with the YM2612's samples it asks for), the VDP
 * (with its lines drawn), its lines, the YM2612, the PSG. Two lines said at once lose the first (the journal). */
static struct {
    uint32_t since, emulated, shown, skipped, emulating, longest, drawing, outside, parts_due, measured;
} m;
/* For the parts' line: per picture, the YM2612's samples made (on the other thread), the pads read, the sound
 * given to the kernel, the wait for the other thread. */
static struct { uint32_t frames, made, pads, sound, waited; } part;
static uint32_t hundredths(uint32_t tics, uint32_t count) { return count ? tics / count * 100u / TICS_MS : 0u; }

static void say_measures(uint32_t now, uint32_t hz) {
    if (m.parts_due && now - m.since >= 5000u / 2u * TICS_MS) {
        m.parts_due = 0;
        uint32_t got[8];
        md_measures(got);
        got[4] = part.made;                     /* The YM2612: every picture, on its thread. */
        static const char *const names[] = {"68K ", " Z80 ", " VDP ", " LIGNES ", " FM ", " PSG "};
        xo->clear();
        xo->puts("MD PARTS : ");
        for (uint32_t i = 0; i < 6u; i++) {
            xo->puts(names[i]);
            xo->put_dec(hundredths(got[i], i == 4u ? part.frames : m.measured));
        }
        xo->puts(" PAD ");
        xo->put_dec(hundredths(part.pads, part.frames));
        xo->puts(" SON ");
        xo->put_dec(hundredths(part.sound, part.frames));
        xo->puts(" ATT ");
        xo->put_dec(hundredths(part.waited, part.frames));
        xo->puts(" /100 MS\n");
        m.measured = 0;
        part.frames = part.made = part.pads = part.sound = part.waited = 0;
    }
    if (now - m.since < 5000u * TICS_MS || !m.emulated) return;
    xo->clear();
    xo->puts("MD 5S : ");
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
    xo->puts(" /100 MS, ");
    xo->put_dec(hz);
    xo->puts(" HZ\n");
    uint32_t keep = now, measured = m.measured;
    for (uint32_t i = 0; i < sizeof(m) / 4u; i++) ((uint32_t *)&m)[i] = 0;
    m.since = keep;
    m.measured = measured;
    m.parts_due = 1;
}

/* ---------------------------------------------------------------- the screen */
/* The module's picture (md_picture): 256 or 320 points a row, 224 or 240 rows (twice as many when the game
 * interlaces), each word already as the chip takes it (blue, green, red, zero from its first byte). It goes to the
 * chip in its tiles of 32 x 32 points (xo_app.h, film_show), two rows at a time as the chip keeps them (8 words: 4
 * points of a row, the 4 below); past the picture, black, up to `pitch` points and `rows` rows. */
#define PIC_W 320u
#define PIC_H 480u
#define TILE_WORDS (PIC_W * PIC_H)

static void to_tiles(const uint32_t *picture, uint32_t stride, uint32_t w, uint32_t h, uint32_t pitch, uint32_t rows,
                     uint32_t *tiles) {
    for (uint32_t y = 0; y < rows; y += 2u) {
        uint32_t *out = tiles + (y / 32u) * pitch * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        const uint32_t *a = picture + y * stride, *b = a + stride;
        uint32_t has_a = y < h, has_b = y + 1u < h;
        for (uint32_t x = 0; x < pitch; x += 4u) {
            uint32_t *o = out + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            for (uint32_t k = 0; k < 4u; ++k) {
                uint32_t in = x + k < w;
                o[k] = has_a && in ? a[x + k] : 0u;
                o[4u + k] = has_b && in ? b[x + k] : 0u;
            }
        }
    }
}

/* A chip's word as gfx_blit takes it (0x00RRGGBB). */
static uint32_t blit_of(uint32_t c) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return c & 0xffffffu;                       /* The PC (the simulator): the chip's bytes are these words. */
#else
    return ((c >> 8) & 0xffu) << 16 | ((c >> 16) & 0xffu) << 8 | (c >> 24);
#endif
}

/* A line in the middle of the screen, over black (the processor's drawing, not the chip's). */
static void say(const char *line1, const char *line2) {
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    xo->gfx_text(xo->width / 2 - 240, xo->height / 2 - 40, 2, 0xffffffu, 0, line1);
    if (line2) xo->gfx_text(xo->width / 2 - 240, xo->height / 2 + 10, 2, 0xb0b0b0u, 0, line2);
    xo->gfx_present();
}

/* The picture shown: by the chip in two pictures, each in its turn (the chip reads one while the next is made);
 * by the processor (gfx_blit, each point repeated up to 3 times) after three refusals of the chip. The size of the
 * screen's points is the largest whole number that fits (an interlaced picture's rows count half). */
static struct {
    uint32_t *chip[2], turn, refused, scale, w, h;
    uint32_t *blit;
} shown;

static void show(void) {
    uint32_t w, h, stride;
    const uint32_t *picture = md_picture(&w, &h, &stride);
    if (!w || w > PIC_W || !h || h > PIC_H) return;
    uint32_t tall = h > 300u ? 2u : 1u;         /* Interlaced: 448 or 480 rows on a 224 or 240 rows' height. */
    if (w != shown.w || h != shown.h) {
        uint32_t s = xo->width / w;
        if (xo->height / (h / tall) < s) s = xo->height / (h / tall);
        shown.scale = s ? s : 1u;
        shown.w = w;
        shown.h = h;
        xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    }
    if (shown.chip[0] && shown.refused < 3u) {
        uint32_t pitch = (w + 31u) & ~31u, rows = (h + 31u) & ~31u, *next = shown.chip[shown.turn ^ 1u];
        to_tiles(picture, stride, w, h, pitch, rows, next);
        if (xo->film_show(next, w, h, pitch, (w * shown.scale) | XO_FILM_SHARP, h / tall * shown.scale)) {
            shown.turn ^= 1u;
            shown.refused = 0;
            return;
        }
        shown.refused++;
    }
    uint32_t s = shown.scale > 3u ? 3u : shown.scale, ww = w * s, hh = h / tall * s;
    if (!shown.blit) {
        shown.blit = xo->memory_take(PIC_W * 3u * (PIC_H / 2u * 3u) * 4u);
        if (!shown.blit) return;
    }
    for (uint32_t y = 0; y < h / tall; y++) {
        uint32_t *dst = shown.blit + y * s * ww;
        const uint32_t *src = picture + y * tall * stride;
        for (uint32_t x = 0; x < w; x++) {
            uint32_t c = blit_of(src[x]);
            for (uint32_t k = 0; k < s; k++) dst[x * s + k] = c;
        }
        for (uint32_t k = 1; k < s; k++)
            for (uint32_t x = 0; x < ww; x++) dst[k * ww + x] = dst[x];
    }
    xo->gfx_blit((xo->width - ww) / 2u, (xo->height - hh) / 2u, ww, hh, shown.blit);
    xo->gfx_present();
}

/* ---------------------------------------------------------------- the sound's thread */
/* The last picture's sound made by a task of XenonOS (another processor thread) while the next picture is
 * computed: md_sound_make calls no service. Its time, from the time base (the PC's simulator: not measured). */
static volatile uint32_t made_tics;
static uint32_t sound_task(void *which) {
#if defined(__powerpc__)
    uint32_t t = tic();
    md_sound_make((int)(intptr_t)which);
    made_tics = tic() - t;
#else
    md_sound_make((int)(intptr_t)which);
    made_tics = 0;
#endif
    return 1;
}

/* ---------------------------------------------------------------- the pads */
/* The module's pads take their buttons in the order of their descriptions (input/gamepad.cpp, Gamepad6IDII). */
enum { MD_UP = 1u << 0, MD_DOWN = 1u << 1, MD_LEFT = 1u << 2, MD_RIGHT = 1u << 3, MD_B = 1u << 4, MD_C = 1u << 5,
       MD_A = 1u << 6, MD_START = 1u << 7, MD_Z = 1u << 8, MD_Y = 1u << 9, MD_X = 1u << 10, MD_MODE = 1u << 11 };

static uint32_t buttons_of(const struct xo_pad_state *p) {
    uint32_t b = p->buttons, out = 0;
    int32_t lx = (int16_t)p->lx, ly = (int16_t)p->ly;
    if ((b & XO_PAD_UP) || ly > 16000) out |= MD_UP;
    if ((b & XO_PAD_DOWN) || ly < -16000) out |= MD_DOWN;
    if ((b & XO_PAD_LEFT) || lx < -16000) out |= MD_LEFT;
    if ((b & XO_PAD_RIGHT) || lx > 16000) out |= MD_RIGHT;
    if (b & XO_PAD_X) out |= MD_A;
    if (b & XO_PAD_A) out |= MD_B;
    if (b & XO_PAD_B) out |= MD_C;
    if (b & XO_PAD_START) out |= MD_START;
    if (b & XO_PAD_Y) out |= MD_Y;
    if ((b & XO_PAD_LB) || p->lt > 100u) out |= MD_X;
    if ((b & XO_PAD_RB) || p->rt > 100u) out |= MD_Z;
    if (b & XO_PAD_BACK) out |= MD_MODE;
    return out;
}

/* Player 1: the first pad alone (player_pad(1)), or all of them together when it is not there (a keyboard);
 * players 2 to 4: their pads, each asked for every picture while it is there, else once a second. */
static struct { uint32_t there[4], asked[4]; } pads;
static uint32_t read_pads(uint32_t frame) {
    struct xo_pad_state p[4];
    memset(p, 0, sizeof(p));
    if (!xo->player_pad(1, &p[0])) xo->pad(&p[0]);
    for (uint32_t i = 1; i < 4u; i++) {
        if (pads.there[i] || frame - pads.asked[i] >= 60u) {
            pads.asked[i] = frame;
            pads.there[i] = xo->player_pad(i + 1u, &p[i]);
        }
        if (!pads.there[i]) memset(&p[i], 0, sizeof(p[i]));
    }
    for (uint32_t i = 0; i < 4u; i++) md_set_pad(i, buttons_of(&p[i]));
    return p[0].buttons;
}

/* ---------------------------------------------------------------- the game kept, taken up */
static uint8_t *state, *battery;
static uint32_t state_room, battery_bytes;

/* The game's state, then its cartridge's memory, kept on the key by XenonOS. */
static void keep(void) {
    say("SAUVEGARDE DE LA PARTIE...", 0);
    uint32_t bytes = state ? md_state_save(state, state_room) : 0u;
    if (bytes) xo->game_store(XO_GAME_STATE, state, bytes);
    if (battery) {
        md_battery_read(battery);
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

#define GAME_MOST (16u << 20)                   /* The largest Mega Drive games are 4 MiB (5 with a mapper). */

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

/* A copier's file (Super Magic Drive, .smd): a header of 512 bytes, then blocks of 16 KiB each with its odd bytes,
 * then its even ones. Made a plain game again in place; the new size. */
static uint32_t from_smd(uint8_t *rom, uint32_t size) {
    if (size < 512u + 16384u || (size - 512u) % 16384u || rom[8] != 0xaa || rom[9] != 0xbb) return size;
    uint8_t *block = malloc(16384u);
    if (!block) return size;
    uint32_t n = size - 512u;
    for (uint32_t at = 0; at < n; at += 16384u) {
        memcpy(block, rom + 512u + at, 16384u);
        for (uint32_t i = 0; i < 8192u; i++) {
            rom[at + 2u * i] = block[8192u + i];
            rom[at + 2u * i + 1u] = block[i];
        }
    }
    free(block);
    return n;
}

static uint32_t main_app(const struct xo_api *api) {
    xo = api;
    char name[256] = {0};
    uint32_t size = xo->doc_name(name, sizeof(name));
    xo->clear();
    xo->puts("MD.XOA - SEGA MEGA DRIVE (MEDNAFEN 1.32.1)\nCHARGEMENT DU JEU...\n");
    /* Started without a document (from the file browser): GAME.MD (or .BIN, .GEN), else DEMO.MD, beside the
     * program, as SMS.XOA plays its GAME.SMS. */
    static const char *const beside_names[] = {"GAME.MD", "GAME.BIN", "GAME.GEN", "DEMO.MD"};
    const char *beside = 0;
    for (uint32_t i = 0; !size && i < 4u; i++)
        if ((size = file_size(beside_names[i])) != 0) beside = beside_names[i];
    if (beside) {
        for (uint32_t k = 0; beside[k]; k++) name[k] = beside[k];
    }
    if (!size) return stop("AUCUN JEU : LANCER UN JEU MEGA DRIVE DEPUIS L'ONGLET JEUX\n(OU METTRE GAME.MD A COTE DE MD.XOA).");
    if (size > GAME_MOST || size == 0xffffffffu) return stop("JEU TROP GRAND.");
    if (size < 0x200u) return stop("JEU TROP PETIT.");
#if defined(__powerpc__)
    /* The C library's memory: the game twice (as read, then the module's own copy), and 4 MiB (the saved game,
     * ymfm's channels, the module's devices). */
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
    size = from_smd(rom, size);
    md_load(rom, size, (int)md_european(name));
    free(rom);

    /* The cartridge's memory, kept by XenonOS for each game; then the game where it was left, when the user
     * asked for it (XenonOS gives the state only then). */
    battery_bytes = md_battery_size();
    if (battery_bytes) {
        battery = malloc(battery_bytes);
        if (battery && xo->game_fetch(XO_GAME_BATTERY, battery, battery_bytes) == battery_bytes)
            md_battery_write(battery);
    }
    state_room = md_state_size();
    state = malloc(state_room);
    uint32_t kept = state ? xo->game_fetch(XO_GAME_STATE, state, state_room) : 0u;
    if (kept && !md_state_load(state, kept)) {
        xo->puts("LA PARTIE GARDEE NE SE LIT PAS : NOUVELLE PARTIE.\n");
        xo->sleep_ms(1500);
        md_reset(1);
        if (battery && xo->game_fetch(XO_GAME_BATTERY, battery, battery_bytes) == battery_bytes)
            md_battery_write(battery);
    }

    xo->gfx_start(0);
    started = 1;
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    shown.chip[0] = xo->memory_take(TILE_WORDS * 4u);
    shown.chip[1] = shown.chip[0] ? xo->memory_take(TILE_WORDS * 4u) : 0;
    if (!shown.chip[1] || (((uintptr_t)shown.chip[0] | (uintptr_t)shown.chip[1]) & 4095u)) shown.chip[0] = 0;

    /* The console's own speed: a picture every 262 lines of 3 420 master cycles (313 for PAL), counted on the time
     * base the program reads itself (tic: no call to the kernel, whose every service first takes a turn of its
     * loop: USB, Wi-Fi, screen). A picture more than one behind is computed without its lines drawn nor shown
     * (3 in a row at most): skipped, it costs less, and the time is made up. */
    uint32_t pal = (uint32_t)md_pal(), hz = pal ? 50u : 60u, frame = 0, late = 0, leave = 0;
    uint32_t period = (uint32_t)(pal ? 313ull * 3420ull * 49875000ull / 53203424ull : 262ull * 3420ull * 49875000ull / 53693175ull);
    uint32_t next = tic(), loop_end = next;
    m.since = next;
    for (;; frame++) {
        uint32_t begun = tic();
        if ((frame & 3u) == 0 && (xo->orders() & 0xffu) == XO_ORDER_QUIT) {  /* The guide button. */
            leave = 1;
            break;
        }
        uint32_t tp = tic();
        uint32_t held = read_pads(frame);
        part.pads += tic() - tp;
        if ((held & (XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave()) {
                leave = 1;
                break;
            }
            xo->gfx_fill(0, 0, xo->width, xo->height, 0);
            shown.w = 0;
            next = loop_end = tic();
            continue;
        }
        uint32_t skip = late < 3u && (int32_t)(begun - next) > (int32_t)period;
        late = skip ? late + 1u : 0u;
        uint32_t measured = (frame & 63u) == 0;
        /* The last picture's sound: made on the other thread while this one is computed (or here, without one). */
        int job = md_sound_take();
        uint32_t task = 0;
        if (job >= 0 && xo->tasks) task = xo->task_start(sound_task, (void *)(intptr_t)job);
        if (job >= 0 && !task) {
            uint32_t tm = tic();
            md_sound_make(job);
            part.made += tic() - tm;
        }
        uint32_t t0 = tic();
        md_frame(!skip, (int)measured);
        uint32_t t1 = tic(), spent = t1 - t0;
        if (task) {                             /* No other service while it runs (xo_app.h): waited for here. */
            xo->task_wait(task);
            uint32_t tw = tic();
            part.waited += tw - t1;
            part.made += made_tics;
            t1 = tw;
        }
        part.frames++;
        m.emulated++;
        m.emulating += spent;
        if (spent > m.longest) m.longest = spent;
        m.measured += measured;
        uint32_t drawn = 0;
        if (skip) {
            m.skipped++;
        } else {
            show();
            m.shown++;
            drawn = tic() - t1;
            m.drawing += drawn;
        }
        uint32_t ts = tic(), frames = 0;
        const int16_t *pcm = md_sound(&frames);
        if (job >= 0 && frames > 0 && xo->sound_waiting() < 70u) xo->sound_pcm(pcm, frames, 48000u, 2u);
        part.sound += tic() - ts;
        say_measures(tic(), hz);
        next += period;
        uint32_t before_wait = tic();
        m.outside += (before_wait - loop_end) - spent - drawn;     /* The pads, the sound, the wait for its thread. */
        int32_t wait = (int32_t)(next - before_wait);
        if (wait >= (int32_t)TICS_MS && wait < 100 * (int32_t)TICS_MS) xo->sleep_ms((uint32_t)wait / TICS_MS);
        else if (wait < -100 * (int32_t)TICS_MS) next = tic();
        loop_end = tic();
    }
    xo->sound_stop();
    if (leave) keep();
    xo->gfx_end();
    xo->clear();
    return 0;
}
XO_APP(main_app);
