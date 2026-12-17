/* PS1.XOA (GPL-2.0): a PlayStation emulator for XenonOS, written from nothing. 16 December 2026, its third step:
 * the whole machine but its film decoder (../../src); 17 December, its sound. Given a game by the section Jeux (the
 * document: a disc's image, 2352 bytes a sector as a .bin or .img holds them, or 2048 as an .iso; or the disc in the
 * drive, V1.82.0), the BIOS starts it as the
 * real machine does; without one, the BIOS shows its logo, then its own menu. Every 5 s the console's speed is said.
 *
 * The BIOS is the user's own file, read beside this program: SCPH5502.BIN (Europe), SCPH5501.BIN or SCPH1001.BIN
 * (America), SCPH5500.BIN (Japan), BIOS.BIN; the one of the disc's own region first. None is part of this program.
 *
 * The picture: the part of the machine's picture memory that its screen shows (256 to 640 points across, 240 to
 * 576 down, 15-bit colours or 24), put in the layout the console's chip reads (film_show), shown as a 4:3 picture.
 * The pad: the cross or the left stick; A = cross, B = circle, X = square, Y = triangle; LB, RB = L1, R1; the
 * triggers = L2, R2; Start; Back = Select. The guide button's "quit" ends the program.
 * Every 5 s a line goes to the hidden text screen, which the kernel sends to its journal. */
#define XO_APP_NEEDS 16
#define XO_APP_TASKS 3                          /* The picture drawn by several threads (below). */
#include "xo_app.h"
#include "ps1.h"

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
static void show(void) {
    u32 dx, dy, w, h, deep, pitch, rows, sw, sh;
    ps1_gpu_display(&machine, &dx, &dy, &w, &h, &deep);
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
        if (xo->film_show(next, w, h, pitch, sw | ((sw % w == 0u && sh % h == 0u) ? XO_FILM_SHARP : 0u), sh)) {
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
 * order, before the picture is shown, or as soon as something reads it. Checked on the PC (essais/essai_fils.py):
 * the very same picture memory after every frame. Without a task, drawn as before. */
#define QUEUE_WORDS (1u << 18)
static struct ps1_gpu copies[XO_TASKS_MOST + 1u];
static struct job {
    struct ps1_gpu *copy;
    const u32 *words;
    u32 count;
} jobs[XO_TASKS_MOST + 1u];
static u32 bands = 1, flush_tics;

static u32 band_work(void *argument) {
    struct job *job = argument;
    ps1_gpu_replay(job->copy, job->words, job->count);
    return 0;
}

static void band_flush(void *host) {
    u32 started[XO_TASKS_MOST + 1u] = {0}, t = tic();
    (void)host;
    for (u32 k = 0; k < bands; ++k) {
        jobs[k].copy = &copies[k];
        jobs[k].words = machine.gpu.queue;
        jobs[k].count = machine.gpu.queued;
    }
    for (u32 k = 1; k < bands; ++k) started[k] = xo->task_start(band_work, &jobs[k]);
    band_work(&jobs[0]);
    for (u32 k = 1; k < bands; ++k) {
        if (started[k]) xo->task_wait(started[k]);
        else band_work(&jobs[k]);                   /* No task free: drawn here. */
    }
    flush_tics += tic() - t;
}

static void bands_start(void) {
    u32 *queue;
    bands = xo->tasks + 1u;
    if (bands < 2u || bands > XO_TASKS_MOST + 1u) {
        bands = 1;
        return;
    }
    queue = xo->memory_take(QUEUE_WORDS * 4u);
    if (!queue) {
        bands = 1;
        return;
    }
    for (u32 k = 0; k < bands; ++k) ps1_gpu_band(&machine, &copies[k], k, bands);
    machine.gpu.queue = queue;
    machine.gpu.queue_most = QUEUE_WORDS;
    machine.gpu.queued = machine.gpu.dirty = 0;
    machine.gpu.flush = band_flush;
    machine.gpu.host = 0;
    machine.gpu.defer = 1;
}

/* ---------------------------------------------------------------- the sound */
/* (src/spu.c) What the sound chip made during the picture, 44 100 frames a second, given to the kernel, which keeps
 * about a third of a second; while a slow console makes less than a second of sound a second, what is missing is
 * heard as gaps. */
static s16 pcm[2u * 4096u];
static u32 sound_frames;

static void sound_give(void) {
    u32 got = ps1_spu_take(&machine, pcm, 4096u);
    if (got && xo->sound_waiting() < 150u) sound_frames += xo->sound_pcm(pcm, got, 44100u, 2u);
}

/* ---------------------------------------------------------------- the measures */
static struct {
    u32 since, emulated, shown, emulating, longest, drawing, shapes;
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
    xo->put_dec(sound_frames);
    sound_frames = 0;
    xo->puts("\nPS1 /100 MS : CALCUL ");
    xo->put_dec(hundredths(m.emulating, m.emulated));
    xo->puts(" MAX ");
    xo->put_dec(hundredths(m.longest, 1u));
    xo->puts(", MONTRER ");
    xo->put_dec(hundredths(m.drawing, m.shown));
    xo->puts(", FILS ");
    xo->put_dec(bands);
    xo->puts(" EN ");
    xo->put_dec(hundredths(flush_tics, m.emulated));
    xo->puts("\n");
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
    u32 found = 0xffu, start, late = 0, frames = 0, with_disc, last_spent = 0;
    xo = api;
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
    ps1_start(&machine, ram, bios, vram, sound);        /* (The disc is said to the machine before its BIOS is read.) */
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
    bands_start();
    api->puts("PS1 : IMAGE DESSINEE PAR ");
    api->put_dec(bands);
    api->puts(bands > 1u ? " FILS\n" : " FIL\n");
    api->gfx_start(0);
    start = tic();
    m.since = start;
    for (;;) {
        /* A real machine's picture: 49.76 a second (PAL) or 59.83 (NTSC), in ticks. */
        u32 period = (machine.gpu.status & 0x100000u) ? 1002291u : 833668u, begun, t0, t1, spent, skip;
        struct xo_pad_state p = {0};
        s32 wait;
        if ((frames & 3u) == 0u && (api->orders() & 0xffu) == XO_ORDER_QUIT) break;
        if (!api->player_pad(1, &p)) api->pad(&p);
        machine.sio.buttons[0] = buttons_of(&p);
        begun = tic();
        /* More than a picture behind: not shown, when that lets it catch up (the computing alone fits in a real
         * picture's time); otherwise showing it costs little and leaving it out would only make it jerky. */
        skip = late < 3u && (s32)(begun - start) > (s32)period && last_spent < period;
        late = skip ? late + 1u : 0u;
        t0 = tic();
        ps1_run_frame(&machine);
        ps1_gpu_flush(&machine);                        /* What was kept, drawn now by every thread. */
        sound_give();
        t1 = tic();
        spent = t1 - t0;
        last_spent = spent;
        frames++;
        m.emulated++;
        m.emulating += spent;
        if (spent > m.longest) m.longest = spent;
        if (!skip) {
            show();
            m.shown++;
            m.drawing += tic() - t1;
        }
        say_measures(tic(), period);
        start += period;
        wait = (s32)(start - tic());
        if (wait >= (s32)TICS_MS && wait < 100 * (s32)TICS_MS) api->sleep_ms((u32)wait / TICS_MS);
        else if (wait < -100 * (s32)TICS_MS) start = tic();           /* Far behind: counted from now. */
    }
    api->gfx_end();
    api->clear();
    return 0;
}
XO_APP(app);
