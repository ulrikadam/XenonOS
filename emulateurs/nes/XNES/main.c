#define XO_APP_NEEDS 16
#include "xo_app.h"
#include "nes.h"
#include "save.h"
#include "state.h"
#include "region.h"
/* XNES 1.3 (from XNES 1.2): a European game (its file's name says so) runs at 50 pictures a second, as
 * on a European console (1.2 read only the header, which almost never says it: 60, a fifth too fast); the
 * measures every 5 s in the journal. XNES 1.2 (XenonOS V1.32.0, from XNES 1.1): the core corrected (nes.c: mappers 30, 32, 37, 69, 118, 119,
 * 144 and 232). 1.1: the picture by the graphics chip (film_show, each point repeated: XenonOS V1.26.1), the game's state kept when it is left and taken up again (services of version
 * 16), the cartridge's memory kept for each game, a question before LB + RB leaves, the texts in French. */
static Nes nes;
static u32 screen[768 * 720];
static u8 state[XNES_STATE_MOST];
static u32 *chip[2], turn, chip_refused;

/* 1.3: the time base, read by the program itself, for its measures (49 875 ticks a millisecond on the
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

/* 1.3: every 5 s, what the console managed, to the hidden text screen (the kernel sends it to its journal):
 * pictures computed, shown and not drawn, the time of each, the pace asked (50 or 60 a second). */
static struct { u32 since, emulated, shown, skipped, emulating, drawing; } m;
static void say_measures(const struct xo_api *api, u32 now, u32 hz) {
    if (now - m.since < 5000u || !m.emulated) return;
    api->clear();
    api->puts("XNES 5S : EMULEES ");
    api->put_dec(m.emulated);
    api->puts(" MONTREES ");
    api->put_dec(m.shown);
    api->puts(" SAUTEES ");
    api->put_dec(m.skipped);
    api->puts(", CALCUL ");
    api->put_dec(m.emulating / m.emulated * 100u / TICS_MS);
    api->puts(" DESSIN ");
    api->put_dec(m.shown ? m.drawing / m.shown * 100u / TICS_MS : 0);
    api->puts(" /100 MS, ");
    api->put_dec(hz);
    api->puts(" HZ\n");
    u32 keep = now;
    for (u32 i = 0; i < sizeof(m) / 4; i++) ((u32 *)&m)[i] = 0;
    m.since = keep;
}

static u8 buttons(u32 b) {
    return ((b & XO_PAD_A) ? 1 : 0) | ((b & (XO_PAD_B | XO_PAD_X)) ? 2 : 0) | ((b & XO_PAD_BACK) ? 4 : 0)
           | ((b & XO_PAD_START) ? 8 : 0) | ((b & XO_PAD_UP) ? 16 : 0) | ((b & XO_PAD_DOWN) ? 32 : 0)
           | ((b & XO_PAD_LEFT) ? 64 : 0) | ((b & XO_PAD_RIGHT) ? 128 : 0);
}

static const char *choose(const struct xo_api *api) {
    static const char *names[] = {"GAME.NES", "GAME2.NES", "GAME3.NES", "GAME4.NES", "GAME5.NES",
                                  "GAME6.NES", "GAME7.NES", "GAME8.NES", "GAME9.NES", "GAME10.NES"};
    const char *found[10];
    u32 count = 0, selected = 0, last = 0;
    u8 byte;
    for (u32 i = 0; i < 10; i++)
        if (api->file_read(names[i], 0, &byte, 1) == 1) found[count++] = names[i];
    if (!count) return names[0];
    if (count == 1) return found[0];
    for (;;) {
        api->clear();
        api->puts("XNES - CHOISIR UN JEU\n\n");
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

/* A line in the middle of the screen, over black (the processor's drawing, not the chip's). */
static void say(const struct xo_api *api, const char *line1, const char *line2) {
    api->gfx_fill(0, 0, api->width, api->height, 0);
    api->gfx_text(api->width / 2 - 240, api->height / 2 - 40, 2, 0xffffffu, 0, line1);
    if (line2) api->gfx_text(api->width / 2 - 240, api->height / 2 + 10, 2, 0xb0b0b0u, 0, line2);
    api->gfx_present();
}

/* LB + RB: leave? A yes (the game is kept), B no. */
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
        u32 order = api->orders() & 0xffu;
        if (order == XO_ORDER_QUIT) return 1;
        api->sleep_ms(20);
    }
}

/* The game's state, then its cartridge's memory, kept on the key by XenonOS. */
static void keep(const struct xo_api *api) {
    say(api, "SAUVEGARDE DE LA PARTIE...", 0);
    u32 bytes = nes_state_save(&nes, state, sizeof(state));
    if (bytes) api->game_store(XO_GAME_STATE, state, bytes);
    if (nes.battery) api->game_store(XO_GAME_BATTERY, nes.sram, sizeof(nes.sram));
}

static u32 main_app(const struct xo_api *api) {
    u8 h[16];
    u32 offset = 16;
    char name[256] = {0};
    u32 doc = api->doc_name(name, sizeof(name));
    const char *path = doc ? name : choose(api);
    if (!path) return 0;
#define READ(off, dst, size) (doc ? api->doc_read((off), (dst), (size)) : api->file_read(path, (off), (dst), (size)))
    api->clear();
    api->puts("XNES 1.3 - EMULATEUR NES\nCHARGEMENT DU JEU...\n");
    if (READ(0, h, 16) != 16 || !nes_header(&nes, h)) {
        api->puts("JEU ABSENT OU NON PRIS EN CHARGE (iNES / NES 2.0).\n");
        goto fail;
    }
    if (h[6] & 4) {
        if (READ(offset, nes.sram + 4096, 512) != 512) goto truncated;
        offset += 512;
    }
    for (u32 i = 0; i < nes.prgsize; i += 4096)
        if (READ(offset + i, nes.prg + i, 4096) != 4096) goto truncated;
    offset += nes.prgsize;
    if (!nes.chr_ram)
        for (u32 i = 0; i < nes.chrsize; i += 4096)
            if (READ(offset + i, nes.chr + i, 4096) != 4096) goto truncated;
    u32 european = doc && xnes_european(name);  /* 1.3: the name says it, the header seldom. */
    if (european) nes.region = 1;
    nes_reset(&nes);
    /* The cartridge's memory: XenonOS keeps it for each game (1.1); else the 1.0's save beside the program. */
    u8 saved[496];
    if (nes.battery && api->game_fetch(XO_GAME_BATTERY, nes.sram, sizeof(nes.sram)) != sizeof(nes.sram)) {
        u32 len = api->save_read(saved, sizeof saved);
        if (len) nes_save_decode(&nes, saved, len);
    }
    /* The game taken up where it was left, when the user asked for it (XenonOS gives the state only then). */
    u32 resumed = 0, kept = api->game_fetch(XO_GAME_STATE, state, sizeof(state));
    if (kept) {
        resumed = nes_state_load(&nes, state, kept);
        if (resumed && european) nes.region = 1;     /* A state kept by 1.2 at 60 Hz: at 50 from now on. */
        if (!resumed) {
            api->puts("LA PARTIE GARDEE NE SE LIT PAS : NOUVELLE PARTIE.\n");
            api->sleep_ms(1500);
        }
    }
    u32 scale = api->width / 256;
    if (api->height / 240 < scale) scale = api->height / 240;
    if (scale > 3) scale = 3;
    if (!scale) {
        api->puts("ECRAN TROP PETIT.\n");
        goto fail;
    }
    u32 w = 256 * scale, hh = 240 * scale, x0 = (api->width - w) / 2, y0 = (api->height - hh) / 2;
    api->gfx_start(0);
    chip[0] = api->memory_take(XNES_TILES_WORDS * 4);
    chip[1] = chip[0] ? api->memory_take(XNES_TILES_WORDS * 4) : 0;
    if (!chip[1] || (((u32)chip[0] | (u32)chip[1]) & 4095u)) chip[0] = 0;
    u32 next = api->uptime_ms(), frac = 0, refresh = nes.region ? 50 : 60, leave = 0;
    m.since = next;
    while (!nes.halt) {
        struct xo_pad_state p = {0}, p2 = {0};
        api->pad(&p);
        u32 order = api->orders() & 0xffu;
        if (order == XO_ORDER_QUIT) {             /* The guide button: keep it, then end. */
            leave = 1;
            break;
        }
        if ((p.buttons & (XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave(api)) {
                leave = 1;
                break;
            }
            api->gfx_fill(0, 0, api->width, api->height, 0);
            next = api->uptime_ms();
            continue;
        }
        api->player_pad(1, &p2);
        nes.pad[0] = buttons(p.buttons);
        nes.pad[1] = buttons(p2.buttons);
        u32 t0 = tic(api);
        nes_frame(&nes);
        if (nes.halt) break;
        u32 t1 = tic(api);
        m.emulated++;
        m.emulating += t1 - t0;
        u32 by_chip = 0;
        if (chip[0] && chip_refused < 3u) {       /* Made larger by the chip, each point repeated. */
            nes_tiles(nes.pixels, 240, chip[turn ^ 1u]);
            if (api->film_show(chip[turn ^ 1u], 256, 240, 256, w | XO_FILM_SHARP, hh)) {
                turn ^= 1u;
                chip_refused = 0;
                by_chip = 1;
            } else {
                chip_refused++;
            }
        }
        if (!by_chip) {
            for (u32 y = 0; y < 240; y++) {
                u32 *dst = screen + y * scale * w;
                for (u32 x = 0; x < 256; x++) {
                    u32 c = nes.pixels[y * 256 + x];
                    for (u32 k = 0; k < scale; k++) dst[x * scale + k] = c;
                }
                for (u32 k = 1; k < scale; k++)
                    for (u32 x = 0; x < w; x++) dst[k * w + x] = dst[x];
            }
            api->gfx_blit(x0, y0, w, hh, screen);
            api->gfx_present();
        }
        m.shown++;
        m.drawing += tic(api) - t1;
        say_measures(api, api->uptime_ms(), refresh);
        if (api->sound_waiting() < 70 && nes.audiocount) api->sound_pcm(nes.audio, nes.audiocount, 48000, 1);
        frac += 1000 % refresh;
        next += 1000 / refresh;
        if (frac >= refresh) {
            frac -= refresh;
            next++;
        }
        int wait = (int)(next - api->uptime_ms());
        if (wait > 0 && wait < 100) api->sleep_ms(wait);
        else if (wait < -100) next = api->uptime_ms();
    }
    api->sound_stop();
    if (leave && !nes.halt) keep(api);
    api->gfx_end();
    api->clear();
    if (nes.halt) {
        api->puts("INSTRUCTION DU PROCESSEUR NON PRISE EN CHARGE : ");
        api->put_hex(nes.illegal);
        api->puts(" A L'ADRESSE ");
        api->put_hex((u16)(nes.pc - 1));
        api->puts("\n");
        goto fail;
    }
    (void)resumed;
    return 0;
truncated:
    api->puts("JEU TRONQUE OU MAL LU.\n");
fail:
    api->puts("B : QUITTER.\n");
    for (;;) {
        struct xo_pad_state p = {0};
        api->pad(&p);
        if (p.buttons & XO_PAD_B) break;
        if ((api->orders() & 0xffu) == XO_ORDER_QUIT) break;
        api->sleep_ms(20);
    }
    return 1;
#undef READ
}
XO_APP(main_app);
void *memset(void *dst, int c, __SIZE_TYPE__ n) {
    volatile u8 *p = dst;
    while (n--) *p++ = (u8)c;
    return dst;
}
