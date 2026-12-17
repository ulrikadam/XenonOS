/* SMS.XOA: a Sega Master System (and Game Gear) emulator for XenonOS, the port of SMS Plus GX (Charles
 * MacDonald, Eke-Eke, Gameblabla and others; third_party/smsplus-gx: GPL-2.0-or-later, its Z80 from MAME,
 * BSD-3-Clause, its PSG CrabEmu's, GPL-2.0). This file and the port's others are written for XenonOS, GPL-2.0.
 *
 * Built as XNES 1.3 is: the game comes as the document (the section Jeux), the picture goes to the screen by the
 * graphics chip (film_show, each point repeated), the sound to the kernel at 48 000 frames a second, the two
 * pads are the console's two players, and the game is kept when it is left (game_store: the whole machine, and
 * the cartridge's memory when it has one) and taken up again when the user asks for it (game_fetch).
 *
 * The pad: the cross or the left stick, A or X button 1, B or Y button 2, START the console's PAUSE (START on a
 * Game Gear); LB + RB together ask whether to leave. A European game (its file's name says so, as for XNES)
 * runs at 50 pictures a second, any other at 60. Every 5 s a line of measures goes to the journal. */
#define XO_APP_FLOAT 1
#define XO_APP_NEEDS 16
#include "xo_app.h"
#include "shared.h"
#include "port.h"

t_config option;                        /* SMS Plus GX's settings, which its ports define. */
extern sn76489_t psg_sn;                /* Its PSG (sound/sound.c), which its ports keep with the game. */
extern uint32_t load_rom_mem(const char *data, size_t size);  /* loadrom.c, which its libretro port declares so. */

/* The cartridge's memory: SMS Plus GX asks its port to keep it; SMS.XOA gives it to XenonOS itself (keep()). */
void system_manage_sram(uint8_t *sram, uint8_t slot_number, uint8_t mode) {
    (void)sram;
    (void)slot_number;
    (void)mode;
}

static const struct xo_api *xo;
static uint32_t started;                /* gfx_start was called. */

/* ---------------------------------------------------------------- the console's C library */
#if defined(__powerpc__)
_Noreturn void video_fatal(const char *why) {
    if (xo) {
        if (started) xo->gfx_end();
        xo->clear();
        xo->color(XO_COLOR_RED);
        xo->puts("SMS.XOA S'EST ARRETE : ");
        xo->puts(why);
        xo->puts("\n");
        xo->sleep_ms(5000);
    }
#if defined(XO_APP_PROTECTED)
    xo_request(XO_REQUEST_EXIT, 1u, 0, 0, 0, 0, 0);
#endif
    for (;;) __builtin_trap();
}
uint32_t video_milliseconds(void) { return xo ? xo->uptime_ms() : 0u; }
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

/* Every 5 s, what the console managed, to the hidden text screen (the kernel sends it to its journal). */
static struct { uint32_t since, emulated, shown, skipped, emulating, drawing; } m;
static void say_measures(uint32_t now, uint32_t hz) {
    if (now - m.since < 5000u || !m.emulated) return;
    xo->clear();
    xo->puts("SMS 5S : EMULEES ");
    xo->put_dec(m.emulated);
    xo->puts(" MONTREES ");
    xo->put_dec(m.shown);
    xo->puts(" SAUTEES ");
    xo->put_dec(m.skipped);
    xo->puts(", CALCUL ");
    xo->put_dec(m.emulating / m.emulated * 100u / TICS_MS);
    xo->puts(" DESSIN ");
    xo->put_dec(m.shown ? m.drawing / m.shown * 100u / TICS_MS : 0u);
    xo->puts(" /100 MS, ");
    xo->put_dec(hz);
    xo->puts(" HZ\n");
    uint32_t keep = now;
    for (uint32_t i = 0; i < sizeof(m) / 4u; i++) ((uint32_t *)&m)[i] = 0;
    m.since = keep;
}

/* ---------------------------------------------------------------- the screen */
/* SMS Plus GX draws each line in 16 bits (5 red, 6 green, 5 blue) into `screen`, 256 points a row; the
 * picture is the viewport (256 x 192, 224 or 240; a Game Gear's 160 x 144 from x = 48). It goes to the chip in
 * its tiles of 32 x 32 points (xo_app.h, film_show): each word blue, green, red, zero from its first byte. */
#define SCREEN_W 256u
#define SCREEN_H 256u
#define TILE_WORDS (256u * 256u)
static uint16_t *screen;

static uint32_t word_of(uint32_t p) {
    uint32_t r = p >> 11, g = (p >> 5) & 63u, b = p & 31u;
    r = (r << 3) | (r >> 2);
    g = (g << 2) | (g >> 4);
    b = (b << 3) | (b >> 2);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return r << 16 | g << 8 | b;                /* The PC (the simulator): the same bytes, its words the other way. */
#else
    return b << 24 | g << 16 | r << 8;
#endif
}

/* Two rows at a time, as the chip keeps them (8 words: 4 points of a row, the 4 below); past the picture,
 * black, up to `pitch` points and `rows` rows (multiples of 32). */
static void to_tiles(const uint16_t *picture, uint32_t w, uint32_t h, uint32_t pitch, uint32_t rows, uint32_t *tiles) {
    for (uint32_t y = 0; y < rows; y += 2u) {
        uint32_t *out = tiles + (y / 32u) * pitch * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        const uint16_t *a = picture + y * SCREEN_W, *b = a + SCREEN_W;
        uint32_t has_a = y < h, has_b = y + 1u < h;
        for (uint32_t x = 0; x < pitch; x += 4u) {
            uint32_t *o = out + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            for (uint32_t k = 0; k < 4u; ++k) {
                uint32_t in = x + k < w;
                o[k] = has_a && in ? word_of(a[x + k]) : 0u;
                o[4u + k] = has_b && in ? word_of(b[x + k]) : 0u;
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

/* The picture shown: by the chip in two pictures, each in its turn (the chip reads one while the next is
 * made); by the processor (gfx_blit, each point repeated up to 3 times) after three refusals of the chip. */
static struct {
    uint32_t *chip[2], turn, refused, scale, w, h;
    uint32_t *blit, blit_bytes;
} shown;

static void show(void) {
    uint32_t w = (uint32_t)bitmap.viewport.w, h = (uint32_t)bitmap.viewport.h;
    if (!w || w > SCREEN_W || !h || h > SCREEN_H - 16u) return;
    const uint16_t *picture = screen + (uint32_t)bitmap.viewport.x;
    if (w != shown.w || h != shown.h) {         /* The size of the screen's points, a whole number. */
        uint32_t s = xo->width / w;
        if (xo->height / h < s) s = xo->height / h;
        shown.scale = s ? s : 1u;
        shown.w = w;
        shown.h = h;
        xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    }
    if (shown.chip[0] && shown.refused < 3u) {
        uint32_t pitch = (w + 31u) & ~31u, rows = (h + 31u) & ~31u, *next = shown.chip[shown.turn ^ 1u];
        to_tiles(picture, w, h, pitch, rows, next);
        if (xo->film_show(next, w, h, pitch, (w * shown.scale) | XO_FILM_SHARP, h * shown.scale)) {
            shown.turn ^= 1u;
            shown.refused = 0;
            return;
        }
        shown.refused++;
    }
    uint32_t s = shown.scale > 3u ? 3u : shown.scale, ww = w * s, hh = h * s;
    if (!shown.blit) {
        shown.blit_bytes = SCREEN_W * 3u * (SCREEN_H * 3u) * 4u;
        shown.blit = xo->memory_take(shown.blit_bytes);
        if (!shown.blit) return;
    }
    for (uint32_t y = 0; y < h; y++) {
        uint32_t *dst = shown.blit + y * s * ww;
        const uint16_t *src = picture + y * SCREEN_W;
        for (uint32_t x = 0; x < w; x++) {
            uint32_t p = src[x], r = p >> 11, g = (p >> 5) & 63u, b = p & 31u;
            uint32_t c = ((r << 3) | (r >> 2)) << 16 | ((g << 2) | (g >> 4)) << 8 | ((b << 3) | (b >> 2));
            for (uint32_t k = 0; k < s; k++) dst[x * s + k] = c;
        }
        for (uint32_t k = 1; k < s; k++)
            for (uint32_t x = 0; x < ww; x++) dst[k * ww + x] = dst[x];
    }
    xo->gfx_blit((xo->width - ww) / 2u, (xo->height - hh) / 2u, ww, hh, shown.blit);
    xo->gfx_present();
}

/* ---------------------------------------------------------------- the pads */
static uint8_t buttons_of(const struct xo_pad_state *p) {
    uint32_t b = p->buttons;
    int32_t lx = (int16_t)p->lx, ly = (int16_t)p->ly;
    uint8_t out = 0;
    if ((b & XO_PAD_UP) || ly > 16000) out |= INPUT_UP;
    if ((b & XO_PAD_DOWN) || ly < -16000) out |= INPUT_DOWN;
    if ((b & XO_PAD_LEFT) || lx < -16000) out |= INPUT_LEFT;
    if ((b & XO_PAD_RIGHT) || lx > 16000) out |= INPUT_RIGHT;
    if (b & (XO_PAD_A | XO_PAD_X)) out |= INPUT_BUTTON1;
    if (b & (XO_PAD_B | XO_PAD_Y)) out |= INPUT_BUTTON2;
    return out;
}

/* Player 1: the first pad alone (player_pad(1)), or all of them together when it is not there (a keyboard);
 * player 2: the second pad, asked for each frame while it is there, else once a second. */
static struct { uint32_t two_there, two_asked; } pads;
static uint32_t read_pads(uint32_t frame) {
    struct xo_pad_state p1 = {0}, p2 = {0};
    if (!xo->player_pad(1, &p1)) xo->pad(&p1);
    if (pads.two_there || frame - pads.two_asked >= 60u) {
        pads.two_asked = frame;
        pads.two_there = xo->player_pad(2, &p2);
        if (!pads.two_there) p2.buttons = 0, p2.lx = p2.ly = 0;
    }
    input.pad[0] = buttons_of(&p1);
    input.pad[1] = buttons_of(&p2);
    input.system = 0;
    if ((p1.buttons | p2.buttons) & XO_PAD_START) input.system |= IS_GG ? INPUT_START : INPUT_PAUSE;
    return p1.buttons;
}

/* ---------------------------------------------------------------- the game kept, taken up */
/* What SMS Plus GX's own ports keep (its libretro port: the VDP, the console, the cartridge's mapper and memory,
 * the Z80, the FM and PSG sound chips), with the Z80's cycle count, after a mark and each part's size: a state
 * of another build whose parts changed size is refused. The Z80's pointers (to its tables, its interrupt's
 * function) are this build's own, put back after. */
#define STATE_MARK 0x534d5331u              /* "SMS1" */
struct part { void *at; uint32_t bytes; };
static uint32_t parts(struct part *p) {
    uint32_t n = 0;
    p[n++] = (struct part){&vdp, sizeof(vdp)};
    p[n++] = (struct part){&sms, sizeof(sms)};
    p[n++] = (struct part){cart.fcr, sizeof(cart.fcr)};
    p[n++] = (struct part){cart.sram, sizeof(cart.sram)};
    p[n++] = (struct part){&Z80, sizeof(Z80)};
    p[n++] = (struct part){&z80_cycle_count, sizeof(z80_cycle_count)};
    p[n++] = (struct part){YM2413_GetContextPtr(), YM2413_GetContextSize()};
    p[n++] = (struct part){FM_GetContextPtr(), FM_GetContextSize()};
    p[n++] = (struct part){&psg_sn, sizeof(psg_sn)};
    return n;
}
#define PARTS 9u

static uint32_t state_bytes(void) {
    struct part p[PARTS];
    uint32_t n = parts(p), total = 8u + 4u * n;
    for (uint32_t i = 0; i < n; i++) total += p[i].bytes;
    return total;
}

static uint32_t state_save(uint8_t *out, uint32_t room) {
    struct part p[PARTS];
    uint32_t n = parts(p), at = 0;
    if (state_bytes() > room) return 0;
    uint32_t head[2] = {STATE_MARK, n};
    memcpy(out, head, 8u);
    at = 8u;
    for (uint32_t i = 0; i < n; i++) {
        memcpy(out + at, &p[i].bytes, 4u);
        at += 4u;
    }
    for (uint32_t i = 0; i < n; i++) {
        memcpy(out + at, p[i].at, p[i].bytes);
        at += p[i].bytes;
    }
    return at;
}

static uint32_t state_load(const uint8_t *in, uint32_t bytes) {
    struct part p[PARTS];
    uint32_t n = parts(p), head[2], at = 8u;
    if (bytes != state_bytes()) return 0;
    memcpy(head, in, 8u);
    if (head[0] != STATE_MARK || head[1] != n) return 0;
    for (uint32_t i = 0; i < n; i++, at += 4u) {
        uint32_t size;
        memcpy(&size, in + at, 4u);
        if (size != p[i].bytes) return 0;
    }
    /* As SMS Plus GX's libretro port does: everything reset, then put back. */
    system_reset();
    Z80_Regs fresh = Z80;
    memcpy(&vdp, in + at, sizeof(vdp));
    at += sizeof(vdp);
    memcpy(&sms, in + at, sizeof(sms));
    at += sizeof(sms);
    vdp_init();                                 /* The timing and the sound, should the game's be PAL. */
    SMSPLUS_sound_init();
    for (uint32_t i = 2; i < n; i++) {
        if (p[i].at == FM_GetContextPtr()) FM_SetContext((uint8_t *)(uintptr_t)(in + at));
        else memcpy(p[i].at, in + at, p[i].bytes);
        at += p[i].bytes;
    }
    Z80.cc_op = fresh.cc_op;
    Z80.cc_cb = fresh.cc_cb;
    Z80.cc_ed = fresh.cc_ed;
    Z80.cc_xy = fresh.cc_xy;
    Z80.cc_xycb = fresh.cc_xycb;
    Z80.cc_ex = fresh.cc_ex;
    Z80.irq_callback = sms_irq_callback;
    if (sms.console != CONSOLE_COLECO && sms.console != CONSOLE_SG1000 && sms.console != CONSOLE_SORDM5) {
        slot.rom = cart.rom;                    /* The cartridge's mapping, from what its registers hold. */
        slot.pages = cart.pages;
        slot.mapper = cart.mapper;
        slot.fcr = &cart.fcr[0];
        mapper_reset();
        cpu_readmap[0] = &slot.rom[0];
        for (uint16_t i = 0; i < 4u; i++) {
            if (slot.mapper != MAPPER_KOREA_MSX) mapper_16k_w(i, slot.fcr[i]);
            else mapper_8k_w(i, slot.fcr[i]);
        }
    }
    bg_list_index = 0x200;                      /* Every pattern drawn again, every colour made again. */
    for (uint32_t i = 0; i < 0x200u; i++) {
        bg_name_list[i] = (uint16_t)i;
        bg_name_dirty[i] = 255;
    }
    for (int32_t i = 0; i < PALETTE_SIZE; i++) palette_sync(i);
    return 1;
}

static uint8_t *state;
static uint32_t state_room;

/* The game's state, then its cartridge's memory, kept on the key by XenonOS. */
static void keep(void) {
    say("SAUVEGARDE DE LA PARTIE...", 0);
    uint32_t bytes = state ? state_save(state, state_room) : 0u;
    if (bytes) xo->game_store(XO_GAME_STATE, state, bytes);
    if (sms.save) xo->game_store(XO_GAME_BATTERY, cart.sram, sizeof(cart.sram));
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
static uint32_t ends_with(const char *name, const char *end) {
    uint32_t n = 0, e = 0;
    while (name[n]) n++;
    while (end[e]) e++;
    if (e > n) return 0;
    for (uint32_t i = 0; i < e; i++) {
        char c = name[n - e + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != end[i]) return 0;
    }
    return 1;
}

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

#define GAME_MOST (8u << 20)                    /* The largest Master System games are 1 MiB; some of homebrew 4. */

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
    xo->puts("SMS.XOA - SEGA MASTER SYSTEM (SMS PLUS GX 1.8)\nCHARGEMENT DU JEU...\n");
    /* Started without a document (from the file browser): GAME.SMS, else DEMO.SMS, beside the program, as XNES
     * plays its GAME.NES. */
    static const char *const beside_names[] = {"GAME.SMS", "DEMO.SMS"};
    const char *beside = 0;
    for (uint32_t i = 0; !size && i < 2u; i++)
        if ((size = file_size(beside_names[i])) != 0) beside = beside_names[i];
    if (beside) {
        for (uint32_t k = 0; beside[k]; k++) name[k] = beside[k];
    }
    if (!size) return stop("AUCUN JEU : LANCER UN JEU MASTER SYSTEM DEPUIS L'ONGLET JEUX\n(OU METTRE GAME.SMS A COTE DE SMS.XOA).");
    if (size > GAME_MOST || size == 0xffffffffu) return stop("JEU TROP GRAND.");
#if defined(__powerpc__)
    /* The C library's memory: the game twice (as read, then SMS Plus GX's own copy), and 3 MiB. */
    uint32_t heap_bytes = 2u * ((size + 0xffffu) & ~0xffffu) + (3u << 20);
    void *heap = xo->memory_take(heap_bytes);
    if (!heap) return stop("PAS ASSEZ DE MEMOIRE POUR LE JEU.");
    video_heap(heap, heap_bytes);
#endif
    uint8_t *rom = malloc(size);
    screen = malloc(SCREEN_W * SCREEN_H * sizeof(uint16_t));
    if (!rom || !screen) return stop("PAS ASSEZ DE MEMOIRE POUR LE JEU.");
    for (uint32_t at = 0; at < size;) {
        uint32_t piece = size - at > 65536u ? 65536u : size - at;
        uint32_t got = beside ? xo->file_read(beside, at, rom + at, piece) : xo->doc_read(at, rom + at, piece);
        if (got != piece) return stop("JEU TRONQUE OU MAL LU.");
        at += piece;
    }

    memset(&option, 0, sizeof(option));         /* As SMS Plus GX's libretro port sets them. */
    option.fm = 1;
    option.spritelimit = 1;
    option.tms_pal = 2;
    option.soundlevel = 2;
    option.sndrate = SOUND_FREQUENCY;
    if (ends_with(name, ".gg")) option.console = 3;
    else if (ends_with(name, ".sg")) option.console = 5;
    uint32_t european = sms_european(name);
    if (european) option.country = 2;
    if (!load_rom_mem((const char *)rom, size)) return stop("PAS ASSEZ DE MEMOIRE POUR LE JEU.");
    free(rom);
    /* Where SMS Plus GX copies the game when it writes the memory control port ($3E) as a console's BIOS would
     * (memz80.c, memctrl_w): its libretro port gives it 1 MiB (bios_init, without a BIOS file); SMS.XOA the
     * game's own size, never less than what is copied. No BIOS is ever loaded. */
    bios.rom = calloc(1, cart.size);
    bios.enabled = 0;
    if (!bios.rom) return stop("PAS ASSEZ DE MEMOIRE POUR LE JEU.");
    memset(screen, 0, SCREEN_W * SCREEN_H * sizeof(uint16_t));
    bitmap.width = SCREEN_W;
    bitmap.height = 240;
    bitmap.depth = 16;
    bitmap.data = (uint8_t *)screen;
    bitmap.pitch = SCREEN_W * sizeof(uint16_t);
    bitmap.viewport.w = 256;
    bitmap.viewport.h = 192;
    bitmap.viewport.x = 0;
    bitmap.viewport.y = 0;
    if (sms.console == CONSOLE_SMS || sms.console == CONSOLE_SMS2) sms.use_fm = option.fm;
    system_poweron();
    if (!snd.enabled || !snd.output) return stop("PAS ASSEZ DE MEMOIRE POUR LE SON.");

    /* The cartridge's memory, kept by XenonOS for each game; then the game where it was left, when the user
     * asked for it (XenonOS gives the state only then). */
    xo->game_fetch(XO_GAME_BATTERY, cart.sram, sizeof(cart.sram));
    state_room = state_bytes();
    state = malloc(state_room);
    uint32_t kept = state ? xo->game_fetch(XO_GAME_STATE, state, state_room) : 0u;
    if (kept && !state_load(state, kept)) {
        xo->puts("LA PARTIE GARDEE NE SE LIT PAS : NOUVELLE PARTIE.\n");
        xo->sleep_ms(1500);
        system_reset();
        xo->game_fetch(XO_GAME_BATTERY, cart.sram, sizeof(cart.sram));
    }

    xo->gfx_start(0);
    started = 1;
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    shown.chip[0] = xo->memory_take(TILE_WORDS * 4u);
    shown.chip[1] = shown.chip[0] ? xo->memory_take(TILE_WORDS * 4u) : 0;
    if (!shown.chip[1] || (((uintptr_t)shown.chip[0] | (uintptr_t)shown.chip[1]) & 4095u)) shown.chip[0] = 0;

    uint32_t refresh = sms.display == DISPLAY_PAL ? 50u : 60u, frame = 0, late = 0, leave = 0;
    uint32_t next = xo->uptime_ms(), frac = 0;
    m.since = next;
    for (;; frame++) {
        if ((frame & 3u) == 0 && (xo->orders() & 0xffu) == XO_ORDER_QUIT) {  /* The guide button. */
            leave = 1;
            break;
        }
        uint32_t held = read_pads(frame);
        if ((held & (XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave()) {
                leave = 1;
                break;
            }
            xo->gfx_fill(0, 0, xo->width, xo->height, 0);
            shown.w = 0;
            next = xo->uptime_ms();
            continue;
        }
        /* Late by more than a picture: this one is computed without being drawn (3 in a row at most). */
        uint32_t skip = late < 3u && (int32_t)(xo->uptime_ms() - next) > (int32_t)(1000u / refresh);
        late = skip ? late + 1u : 0u;
        uint32_t t0 = tic();
        system_frame(skip);
        uint32_t t1 = tic();
        m.emulated++;
        m.emulating += t1 - t0;
        if (skip) {
            m.skipped++;
        } else {
            show();
            m.shown++;
            m.drawing += tic() - t1;
        }
        if (xo->sound_waiting() < 70u && snd.sample_count > 0)
            xo->sound_pcm(snd.output, (uint32_t)snd.sample_count, SOUND_FREQUENCY, 2);
        say_measures(xo->uptime_ms(), refresh);
        frac += 1000u % refresh;
        next += 1000u / refresh;
        if (frac >= refresh) {
            frac -= refresh;
            next++;
        }
        int32_t wait = (int32_t)(next - xo->uptime_ms());
        if (wait > 0 && wait < 100) xo->sleep_ms((uint32_t)wait);
        else if (wait < -100) next = xo->uptime_ms();
    }
    xo->sound_stop();
    if (leave) keep();
    xo->gfx_end();
    xo->clear();
    return 0;
}
XO_APP(main_app);
