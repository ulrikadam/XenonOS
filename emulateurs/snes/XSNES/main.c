#define XO_APP_NEEDS 16
#define XO_APP_TASKS 3                          /* 0.11: threads to draw the picture's lines with (snes.h's Picture). */
#include "xo_app.h"
#include "snes.h"
#include "save.h"
#include "state.h"
/* XSNES 0.11 (from XSNES 0.10; measured on the console, 10 December 2026: 14.8 ms a frame at 50 Hz, 17 at most, and
 * a game at 60 Hz has 16.7; on the PC the lines' drawing is 58 % of a frame, the processor 32 %, the sound 11 %):
 * the lines' drawing apart from the machine and shared between threads. The machine's frame keeps what each line's
 * drawing reads (snes.c, snes_frame_kept); then the lines are drawn in bands, one by this thread and one by each
 * task XenonOS gave (three asked for), each band put straight into the chip's tiles. The very same points
 * (work/emus/xsnes11_same.py); without a task, or without the memory for a picture, everything as 0.10 did.
 * XSNES 0.10 (from XSNES 0.9): the drawing without shifts by a register's amount, which the Xenon does
 * slowly (snes.c: a tile's eight points from two tables, a layer's bit in the point's word, the line's
 * colours read once; the very same points). XSNES 0.9 (from XSNES 0.8): the points composed as words and the windows from a table made once a line
 * (snes.c: the very same points); the picture of a frame shown when the next one starts, so that it is
 * computed while the kernel waits for the screen's blank (0.8 waited, 7 ms a picture on the console); the
 * frames drawn timed apart. XSNES 0.8 (from XSNES 0.7): the picture drawn faster (snes.c: a tile's eight points at once, the
 * colours from a table; the very same points; on the PC a frame of mode 1 takes 0.92 ms instead of 1.45), a late picture not drawn (three in a row at most) so that
 * the game keeps its pace, the measures every 5 s in the journal. XSNES 0.7 (XenonOS V1.32.0, from XSNES 0.6): the core corrected (apu.c: the boot protocol of the sound
 * processor followed step by step, its instructions' lengths; snes.c: DMA's length, the header chosen by its
 * checksum). 0.6: the picture by the graphics chip (film_show, each point repeated), the game's state kept
 * when it is left and taken up again (services of version 16), the cartridge's memory kept for each game, a
 * question before Back + LB + RB leaves, the texts in French. */
static Snes snes;
static u32 screen[768 * 717];
static u32 *chip[2], turn, chip_refused;
/* 0.11: the picture kept (borrowed: half a megabyte), its bands, the tasks that draw them. A band draws its lines,
 * then puts them into the chip's tiles (rows of two lines: a band starts on an even line; the last one fills the
 * rows under the picture). A task calls no service. */
#define BANDS 4u
static Picture *kept;
static struct band { Picture *picture; u32 from, to, rows_to, height; u32 *tiles; } bands[BANDS];
static u32 band_work(void *argument) {
    const struct band *b = argument;
    snes_picture_draw(b->picture, b->from, b->to);
    if (b->tiles) snes_tiles_rows(b->picture->pixels, b->height, b->tiles, b->from, b->rows_to);
    return 0;
}

/* 0.8: the time base, read by the program itself, for its measures (49 875 ticks a millisecond on the
 * Xenon); on the PC, the kernel's milliseconds. */
#define TICS_MS 49875u
static u32 tic(const struct xo_api *api) {
#if defined(__powerpc__)
    u32 t;
    (void)api;
    __asm__ volatile("mftb %0" : "=r"(t));
    return t;
#else
    return api->uptime_ms() * TICS_MS;
#endif
}

/* 0.8: every 5 s, what the console managed, to the hidden text screen (the kernel sends it to its journal):
 * pictures computed, shown and not drawn, the time of each, the pace asked (50 or 60 a second). */
/* 0.11: the line is shorter (the journal cuts at a hundred signs) and says the lines' drawing apart: its time for
 * a picture drawn, on how many threads, and how many pictures had lines drawn early (the game wrote the video
 * memory before the picture's end). */
static struct { u32 since, emulated, shown, skipped, emulating, drawing, lines, threads, early; } m;
static void say_measures(const struct xo_api *api, u32 now, u32 hz, u32 drawn) {
    if (now - m.since < 5000u || !m.emulated) return;
    api->clear();
    api->puts("XSNES 5S : EMUL ");
    api->put_dec(m.emulated);
    api->puts(" MONTR ");
    api->put_dec(m.shown);
    api->puts(" SAUT ");
    api->put_dec(m.skipped);
    api->puts(", CALCUL ");
    api->put_dec(m.emulating / m.emulated * 100u / TICS_MS);
    api->puts(" (DESSINEES ");
    api->put_dec(drawn);
    api->puts(") LIGNES ");
    api->put_dec(m.lines / (m.emulated - m.skipped ? m.emulated - m.skipped : 1u) * 100u / TICS_MS);
    api->puts(" FILS ");
    api->put_dec(m.threads);
    api->puts(" TOT ");
    api->put_dec(m.early);
    api->puts(" PUCE ");
    api->put_dec(m.shown ? m.drawing / m.shown * 100u / TICS_MS : 0);
    api->puts(" /100 MS, ");
    api->put_dec(hz);
    api->puts(" HZ\n");
    u32 keep = now;
    for (u32 i = 0; i < sizeof(m) / 4; i++) ((u32 *)&m)[i] = 0;
    m.since = keep;
}

static u16 buttons(u32 b) {
    return ((b & XO_PAD_X) ? 0x8000 : 0) | ((b & XO_PAD_Y) ? 0x4000 : 0) | ((b & XO_PAD_BACK) ? 0x2000 : 0)
           | ((b & XO_PAD_START) ? 0x1000 : 0) | ((b & XO_PAD_UP) ? 0x800 : 0) | ((b & XO_PAD_DOWN) ? 0x400 : 0)
           | ((b & XO_PAD_LEFT) ? 0x200 : 0) | ((b & XO_PAD_RIGHT) ? 0x100 : 0) | ((b & XO_PAD_A) ? 0x80 : 0)
           | ((b & XO_PAD_B) ? 0x40 : 0) | ((b & XO_PAD_LB) ? 0x20 : 0) | ((b & XO_PAD_RB) ? 0x10 : 0);
}
void *memset(void *dst, int c, __SIZE_TYPE__ n) {
    volatile u8 *p = dst;
    while (n--) *p++ = (u8)c;
    return dst;
}

static const char *choose_rom(const struct xo_api *api) {
    static const char *names[] = {"GAME.SFC", "MODE1.SFC", "GAME2.SFC", "GAME3.SFC", "GAME4.SFC",
                                  "GAME5.SFC", "GAME6.SFC", "GAME7.SFC", "GAME8.SFC", "GAME9.SFC"};
    const char *found[10];
    u32 count = 0, selected = 0, last = 0;
    u8 byte;
    for (u32 i = 0; i < 10; i++)
        if (api->file_read(names[i], 0, &byte, 1) == 1) found[count++] = names[i];
    if (!count) return "GAME.SFC";
    if (count == 1) return found[0];
    for (;;) {
        api->clear();
        api->color(XO_COLOR_TITLE);
        api->puts("XSNES 0.11 - CHOISIR UN JEU\n\n");
        api->color(XO_COLOR_WHITE);
        for (u32 i = 0; i < count; i++) {
            api->puts(i == selected ? "> " : "  ");
            api->puts(found[i]);
            api->puts("\n");
        }
        api->puts("\nHAUT, BAS : CHOISIR   A : JOUER   B : QUITTER\n");
        for (;;) {
            struct xo_pad_state pad = {0};
            api->pad(&pad);
            u32 pressed = pad.buttons & ~last;
            last = pad.buttons;
            if (pressed & XO_PAD_B) return 0;
            if (pressed & XO_PAD_A) return found[selected];
            if (pressed & XO_PAD_UP) {
                selected = (selected + count - 1) % count;
                break;
            }
            if (pressed & XO_PAD_DOWN) {
                selected = (selected + 1) % count;
                break;
            }
            api->sleep_ms(20);
        }
    }
}

static void say(const struct xo_api *api, const char *line1, const char *line2) {
    api->gfx_fill(0, 0, api->width, api->height, 0);
    api->gfx_text(api->width / 2 - 240, api->height / 2 - 40, 2, 0xffffffu, 0, line1);
    if (line2) api->gfx_text(api->width / 2 - 240, api->height / 2 + 10, 2, 0xb0b0b0u, 0, line2);
    api->gfx_present();
}

static u32 really_leave(const struct xo_api *api) {
    u32 held = 0xffffffffu;
    say(api, "QUITTER LE JEU ?", "A : OUI, LA PARTIE EST GARDEE   B : NON");
    for (;;) {
        struct xo_pad_state p = {0};
        api->pad(&p);
        u32 pressed = p.buttons & ~held;
        held = p.buttons;
        if (pressed & XO_PAD_A) return 1;
        if (pressed & XO_PAD_B) return 0;
        if ((api->orders() & 0xffu) == XO_ORDER_QUIT) return 1;
        api->sleep_ms(20);
    }
}

static void keep(const struct xo_api *api, u8 *state) {
    say(api, "SAUVEGARDE DE LA PARTIE...", 0);
    u32 bytes = state ? snes_state_save(&snes, state, XSNES_STATE_MOST) : 0;
    if (bytes) api->game_store(XO_GAME_STATE, state, bytes);
    if (snes.sramsize && snes.sramsize <= sizeof(snes.sram)) api->game_store(XO_GAME_BATTERY, snes.sram, snes.sramsize);
}

static u32 app(const struct xo_api *api) {
    char name[256] = {0};
    u32 doc = api->doc_name(name, sizeof(name)), length = 0;
    const char *filename = doc ? name : choose_rom(api);
    if (!filename) return 0;
    u8 *rom = api->memory_take(4194304 + 512);
    u8 *state = api->memory_take(XSNES_STATE_MOST);
    if (!rom) {
        api->puts("PAS ASSEZ DE MEMOIRE.\n");
        return 1;
    }
    api->clear();
    api->puts("XSNES 0.11 - EMULATEUR SUPER NINTENDO (EXPERIMENTAL)\nCHARGEMENT DU JEU...\n");
    while (length < 4194304 + 512) {
        u32 chunk = 4096;
        if (chunk > 4194304 + 512 - length) chunk = 4194304 + 512 - length;
        u32 got = doc ? api->doc_read(length, rom + length, chunk) : api->file_read(filename, length, rom + length, chunk);
        length += got;
        if (got < chunk) break;
    }
    if (!snes_load(&snes, rom, length)) {
        api->puts("JEU ABSENT OU NON PRIS EN CHARGE (LOROM OU HIROM).\n");
        goto fail;
    }
    /* The cartridge's memory: XenonOS keeps it for each game (0.6); else the 0.5's save beside the program. */
    if (snes.sramsize && snes.sramsize <= sizeof(snes.sram)
        && api->game_fetch(XO_GAME_BATTERY, snes.sram, snes.sramsize) != snes.sramsize) {
        u8 saved[496];
        u32 savedlen = api->save_read(saved, sizeof saved);
        if (savedlen) save_decode(&snes, saved, savedlen);
    }
    u32 fetched = state ? api->game_fetch(XO_GAME_STATE, state, XSNES_STATE_MOST) : 0;
    if (fetched && !snes_state_load(&snes, state, fetched)) {
        api->puts("LA PARTIE GARDEE NE SE LIT PAS : NOUVELLE PARTIE.\n");
        api->sleep_ms(1500);
    }
    u32 scale = api->width / 256;
    if (api->height / 239 < scale) scale = api->height / 239;
    if (scale > 3) scale = 3;
    if (!scale) goto fail;
    u32 w = scale * 256, h = scale * 224, next = api->uptime_ms(), frac = 0, refresh = snes.pal ? 50 : 60, last = 0,
        show = 0, frames = 0, fps = 0, stamp = next, oldh = 0, leave = 0, late = 0, skipped = 0;
    m.since = next;
    api->gfx_start(0);
    chip[0] = api->memory_take(XSNES_TILES_WORDS * 4);
    chip[1] = chip[0] ? api->memory_take(XSNES_TILES_WORDS * 4) : 0;
    if (!chip[1] || (((u32)chip[0] | (u32)chip[1]) & 4095u)) chip[0] = 0;
    kept = api->memory_take(sizeof(Picture));   /* 0.11: without it, a line is drawn when the machine reaches it. */
    u32 helpers = kept ? (api->tasks < BANDS - 1u ? api->tasks : BANDS - 1u) : 0u;
    /* 0.8: each turn asks first (pad, sound, pace), then shows the picture made the turn before, then computes
     * the next frame: the kernel waits for the screen's blank and draws while the frame is computed (in 0.7
     * the next request waited for it, 8 ms a picture on the console). */
    u32 ready = 0, ready_h = 0, drawn_calc = 0, drawn_frames = 0, started = 0;
    while (!snes.halt) {
        struct xo_pad_state pad = {0}, p2 = {0};
        api->pad(&pad);
        if ((api->orders() & 0xffu) == XO_ORDER_QUIT) {     /* The guide button: keep it, then end. */
            leave = 1;
            break;
        }
        if ((pad.buttons & (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave(api)) {
                leave = 1;
                break;
            }
            api->gfx_fill(0, 0, api->width, api->height, 0);
            next = api->uptime_ms();
            oldh = 0;
            ready = 0;
            continue;
        }
        api->player_pad(1, &p2);
        snes.pad[0] = buttons(pad.buttons);
        snes.pad[1] = buttons(p2.buttons);
        if ((pad.buttons & XO_PAD_BACK) && !(last & XO_PAD_BACK) && (pad.buttons & XO_PAD_START)) {
            show ^= 1;
            ready = 0;
            api->gfx_fill(0, 0, api->width, api->height, 0);
        }
        last = pad.buttons;
        if (api->sound_waiting() < 70 && snes.audiocount) api->sound_pcm(snes.audio, snes.audiocount, 32000, 2);
        if (started) {                                  /* The pace, from the second turn on. */
            next += 1000 / refresh;
            frac += 1000 % refresh;
            if (frac >= refresh) {
                frac -= refresh;
                next++;
            }
            int wait = (int)(next - api->uptime_ms());
            late = wait < 0;
            if (wait > 0 && wait < 100) api->sleep_ms(wait);
            else if (wait < -100) next = api->uptime_ms();
        }
        u32 now = api->uptime_ms();
        if (now - stamp >= 1000) {
            fps = frames * 1000 / (now - stamp);
            frames = 0;
            stamp = now;
        }
        say_measures(api, now, refresh, drawn_frames ? drawn_calc / drawn_frames * 100u / TICS_MS : 0);
        if (!m.emulated) drawn_calc = drawn_frames = 0;
        if (ready) {                                    /* The picture of the turn before, by the chip. */
            ready = 0;
            if (api->film_show(chip[turn ^ 1u], 256, ready_h, 256, w | XO_FILM_SHARP, scale * ready_h)) {
                turn ^= 1u;
                chip_refused = 0;
                m.shown++;
            } else {
                chip_refused++;
            }
        }
        /* 0.8: behind time, the next picture is computed but not drawn (three in a row at most). */
        snes_draw = !(late && skipped < 3u);
        skipped = snes_draw ? 0u : skipped + 1u;
        u32 t0 = tic(api);
        u32 to_chip = chip[0] && chip_refused < 3u && !show, tiled = 0;
        if (kept) {
            /* 0.11: the machine's frame, each line's state kept; then the lines, in bands: this thread's and one
             * for each task. No service is asked for while a task runs (xo_app.h): none is, until all are waited for. */
            snes_frame_kept(&snes, kept);
            if (snes.halt) break;
            u32 tl = tic(api);
            if (snes_draw && kept->kept) {
                u32 lines = kept->visible, count = helpers + 1u, task[BANDS] = {0}, used = 1;
                for (u32 k = 0; k < count; ++k) {
                    bands[k].picture = kept;
                    bands[k].from = (lines * k / count) & ~1u;
                    bands[k].to = k + 1u == count ? lines : (lines * (k + 1u) / count) & ~1u;
                    bands[k].rows_to = k + 1u == count ? 256u : bands[k].to;
                    bands[k].height = lines;
                    bands[k].tiles = to_chip ? chip[turn ^ 1u] : 0;
                }
                for (u32 k = 1; k < count; ++k) {
                    task[k] = api->task_start(band_work, &bands[k]);
                    used += task[k] != 0u;
                }
                band_work(&bands[0]);
                for (u32 k = 1; k < count; ++k) {
                    if (task[k]) api->task_wait(task[k]);
                    else band_work(&bands[k]);      /* No thread for it: drawn here. */
                }
                tiled = to_chip;
                m.lines += tic(api) - tl;
                m.threads = used;
                m.early += kept->early != 0u;
            }
        } else {
            snes_frame(&snes);
            if (snes.halt) break;
        }
        const u32 *pixels = kept ? kept->pixels : snes.pixels;
        u32 t1 = tic(api);
        frames++;
        started = 1;
        m.emulated++;
        m.emulating += t1 - t0;
        if (!snes_draw) {
            m.skipped++;
            continue;
        }
        drawn_calc += t1 - t0;
        drawn_frames++;
        h = scale * snes.visible;
        if (to_chip) {                                  /* Made larger by the chip, each point repeated. */
            if (!tiled) snes_tiles(pixels, snes.visible, chip[turn ^ 1u]);      /* 0.11: else the bands did. */
            ready = 1;
            ready_h = snes.visible;
            m.drawing += tic(api) - t1;
            continue;
        }
        if (oldh != h) {
            api->gfx_fill(0, 0, api->width, api->height, 0);
            oldh = h;
        }
        for (u32 y = 0; y < snes.visible; y++) {
            u32 *dst = screen + y * scale * w;
            for (u32 x = 0; x < 256; x++) {
                u32 c = pixels[y * 256 + x];
                for (u32 k = 0; k < scale; k++) dst[x * scale + k] = c;
            }
            for (u32 k = 1; k < scale; k++)
                for (u32 x = 0; x < w; x++) dst[k * w + x] = dst[x];
        }
        api->gfx_blit((api->width - w) / 2, (api->height - h) / 2, w, h, screen);
        if (show) {
            char msg[] = "IPS : 000 PAL ";
            if (!snes.pal) {
                msg[10] = 'N';
                msg[11] = 'T';
                msg[12] = 'S';
                msg[13] = 'C';
            }
            u32 f = fps > 999 ? 999 : fps;
            msg[6] = (char)('0' + f / 100);
            msg[7] = (char)('0' + f / 10 % 10);
            msg[8] = (char)('0' + f % 10);
            api->gfx_text(8, 8, 2, 0xffffff, 0, msg);
        }
        api->gfx_present();
        m.shown++;
        m.drawing += tic(api) - t1;
    }
    snes_draw = 1;
    api->sound_stop();
    if (leave && !snes.halt) keep(api, state);
    api->gfx_end();
    api->clear();
    if (snes.halt) {
        api->puts("PROCESSEUR ARRETE. INSTRUCTION : ");
        api->put_hex(snes.illegal);
        api->puts(" ADRESSE : ");
        api->put_hex(snes.fault);
        api->puts("\n");
        goto fail;
    }
    api->memory_give(rom);
    if (state) api->memory_give(state);
    if (kept) api->memory_give(kept);
    return 0;
fail:
    api->memory_give(rom);
    if (state) api->memory_give(state);
    api->puts("B : QUITTER.\n");
    for (;;) {
        struct xo_pad_state p = {0};
        api->pad(&p);
        if (p.buttons & XO_PAD_B) break;
        if ((api->orders() & 0xffu) == XO_ORDER_QUIT) break;
        api->sleep_ms(20);
    }
    return 1;
}
XO_APP(app);
