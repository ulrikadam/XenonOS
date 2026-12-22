/* GC.XOA (GPL-2.0): a GameCube emulator for XenonOS, written from nothing, as PS1.XOA. 18 December 2026, its
 * first step: the whole machine of ../../src (the Gekko processor interpreted, the memories, every device, the
 * boot without the IPL), with no drawing by the graphics processor (its commands are received and counted, a
 * copy to the XFB is filled with the clear colour), no state kept, no memory card.
 *
 * What it reads: the document XenonOS gives it (the section Jeux), a disc image (.ISO, .GCM: the word 0xC2339F3D
 * at 0x1C) started by its own apploader, or a program (.DOL); without one, DEMO.DOL beside this program (our
 * demonstration, essais/programmes/demo.c). No IPL and no game is part of this program. A disc's name and game
 * code are never written to the journal, nor what the game prints (g->tty).
 *
 * The pad: A, B, X, Y and START as the GameCube's; the cross is its D-pad; RB is Z; LT and RT are the analog L
 * and R (pressed past 200: their buttons too); the left stick is the main stick and the right stick the C stick
 * (128 + s / 300, nothing inside 8 000 of the middle). Player 1: the first pad (or all of them); players 2 to 4:
 * theirs, plugged when present. Back + LB + RB together, then A: the program ends (so does the guide button's
 * order to quit).
 *
 * The picture: what the video interface shows (its XFB, YUV turned into colours by ../../src/vi.c) put in the
 * layout of the console's graphics chip and shown by it (film_show), as a 4:3 picture as tall as the screen;
 * the sound: what the AI DMA played (sound_pcm). The picture's rows are put in the chip's layout by bands of 32
 * rows shared between this thread and the tasks the kernel gives (three at most; they call no service), while the
 * machine waits, when the first pictures, timed both ways, say it is faster (one journal line tells). Every 5 s
 * two lines go to the hidden text screen, which the kernel sends to its journal: the speed, then where a field's
 * time went. */
#define XO_APP_NEEDS 19
#define XO_APP_FLOAT 1
#define XO_APP_TASKS 3
#include "xo_app.h"
#include "gc.h"

static const struct xo_api *xo;
static struct gc machine;

/* The compiler's own calls (no C library): a word at a time where both sides allow it (the ARAM's transfers, a
 * .dol's sections), the bytes around one at a time; written through volatile so that no loop here is ever turned
 * back into a call to itself. */
typedef u32 __attribute__((may_alias)) any_word;
void *memset(void *to, int value, __SIZE_TYPE__ count) {
    volatile u8 *p = to;
    u32 v = (u8)value;
    v |= v << 8;
    v |= v << 16;
    while (count && ((__SIZE_TYPE__)p & 3u)) {
        *p++ = (u8)value;
        --count;
    }
    for (; count >= 4u; count -= 4u, p += 4) *(volatile any_word *)p = v;
    while (count--) *p++ = (u8)value;
    return to;
}
void *memcpy(void *to, const void *from, __SIZE_TYPE__ count) {
    volatile u8 *d = to;
    const u8 *s = from;
    if (!(((__SIZE_TYPE__)d | (__SIZE_TYPE__)s) & 3u))
        for (; count >= 4u; count -= 4u, d += 4, s += 4) *(volatile any_word *)d = *(const any_word *)s;
    while (count--) *d++ = *s++;
    return to;
}

/* ---------------------------------------------------------------- time */
/* The time base, read by the program itself (49 875 ticks a millisecond on the Xenon); on the PC (the kit's
 * simulator), the kernel's milliseconds. */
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
static u32 host_clock(void *self) {
    (void)self;
    return tic();
}

/* Called by the boot while the disc's apploader runs (after each slice of a million cycles and each read): the
 * pad's service every 40 ms, so that the console stays awake and its emergency exit (BACK + START + LB + RB) still
 * works during a long boot. */
static u32 boot_last;
static void boot_wait(void *self) {
    (void)self;
    if (tic() - boot_last >= 40u * TICS_MS) {
        struct xo_pad_state ignored = {0};
        xo->pad(&ignored);
        boot_last = tic();
    }
}

/* ---------------------------------------------------------------- the journal's lines */
/* A line built here, then written at most 100 signs long (upper case, no accents). */
struct line {
    char text[160];
    u32 n;
};
static void add(struct line *l, const char *s) {
    while (*s && l->n < 150u) l->text[l->n++] = *s++;
}
static void add_dec(struct line *l, u32 v) {
    char digits[12];
    u32 k = 0;
    do {
        digits[k++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && k < 12u);
    while (k && l->n < 150u) l->text[l->n++] = digits[--k];
}
static void add_hex(struct line *l, u32 v) {
    for (u32 i = 0; i < 8u && l->n < 150u; ++i) {
        u32 d = (v >> (28u - 4u * i)) & 15u;
        l->text[l->n++] = (char)(d < 10u ? '0' + d : 'A' + d - 10u);
    }
}
static void say_line(struct line *l) {
    if (l->n > 100u) l->n = 100u;
    l->text[l->n++] = '\n';
    l->text[l->n] = 0;
    xo->puts(l->text);
    l->n = 0;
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

/* A message on the text screen, then B to leave. */
static u32 refuse(const char *first, const char *second) {
    struct line l = {{0}, 0};
    if (first && first[0]) {
        add(&l, first);
        say_line(&l);
    }
    if (second) {
        add(&l, second);
        say_line(&l);
    }
    add(&l, "B : QUITTER.");
    say_line(&l);
    wait_b();
    return 1;
}

/* ---------------------------------------------------------------- the document */
static struct {
    u32 size;                           /* the document's bytes (0: none) */
    char name[256];
} doc;

static u32 disc_read(void *self, u32 offset, void *out, u32 bytes) {
    (void)self;
    if (offset >= doc.size) return 0;
    if (bytes > doc.size - offset) bytes = doc.size - offset;
    return xo->doc_read(offset, out, bytes);
}

static u32 lower(u32 c) { return c >= 'A' && c <= 'Z' ? c + 32u : c; }
static u32 named_dol(const char *name) {
    u32 n = 0;
    while (name[n] && n < 255u) ++n;
    return n >= 4u && name[n - 4u] == '.' && lower((u8)name[n - 3u]) == 'd' && lower((u8)name[n - 2u]) == 'o'
           && lower((u8)name[n - 1u]) == 'l';
}

/* A .dol's size from its header: the end of its farthest section (0 when it says nothing sensible). */
static u32 dol_size(const u8 *head) {
    u32 end = 0;
    for (u32 i = 0; i < 18u; ++i) {
        u32 offset = gc_be32(head + 4u * i), size = gc_be32(head + 0x90u + 4u * i);
        if (!size) continue;
        if (offset > GC_MEM1_BYTES || size > GC_MEM1_BYTES - offset) return 0;
        if (offset + size > end) end = offset + size;
    }
    return end;
}

/* `bytes` of a file (the document, or one beside the program) into `to`, a megabyte at a time. */
static u32 read_whole(const char *file, u8 *to, u32 bytes) {
    u32 at = 0;
    while (at < bytes) {
        u32 piece = bytes - at < (1u << 20) ? bytes - at : (1u << 20);
        u32 got = file ? xo->file_read(file, at, to + at, piece) : xo->doc_read(at, to + at, piece);
        if (got != piece) return 0;
        at += piece;
    }
    return 1;
}

/* ---------------------------------------------------------------- the picture */
#define WIDEST 736u                     /* 720 points rounded up to the chip's tiles of 32 */
#define TALLEST 576u
static struct {
    u32 *tiles[2], turn, refused;
    u32 *blit;
} shown;

/* A band of the picture's rows [from, to) (multiples of 32: each band its own tiles) and the rows it converts. */
#define BANDS_MOST 4u
static struct band {
    const struct gc_picture *p;
    u32 *tiles;
    u32 w, h, pitch, from, to;
    u32 row_a[WIDEST], row_b[WIDEST];
} bands[BANDS_MOST];

/* The rows of a band in the chip's layout (xo_app.h, film_show), two rows at a time: 8 words hold 4 points of a
 * row and the 4 below; past the picture's width and height, black. Run by this thread or by a task: it reads the
 * machine's memory, writes only its own tiles and rows, and calls no service. */
static void to_tiles(struct band *b) {
    for (u32 y = b->from; y < b->to; y += 2u) {
        u32 *out = b->tiles + (y / 32u) * b->pitch * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        u32 has_a = y < b->h, has_b = y + 1u < b->h;
        if (has_a) gc_vi_row(&machine, b->p, y, b->row_a, GC_RGB_CHIP);
        if (has_b) gc_vi_row(&machine, b->p, y + 1u, b->row_b, GC_RGB_CHIP);
        for (u32 x = 0; x < b->pitch; x += 4u) {
            u32 *o = out + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            for (u32 k = 0; k < 4u; ++k) {
                u32 in = x + k < b->w;
                o[k] = has_a && in ? b->row_a[x + k] : 0u;
                o[4u + k] = has_b && in ? b->row_b[x + k] : 0u;
            }
        }
    }
}

static u32 band_work(void *argument) {
    to_tiles(argument);
    return 0;
}

/* Whether the tasks help, measured rather than assumed: the first TRIALS pictures are made in turn by this thread
 * alone and shared with the tasks, timed, and the faster way is kept and said in the journal (the kit's simulator
 * waits for a task by sleeps of a millisecond or more, the console's kernel does not). */
#define TRIALS 16u
static struct {
    u32 tried, tics[2], mode;           /* mode: 0 still measuring, 1 this thread alone, 2 with the tasks */
} split;

static void split_said(u32 parts) {
    struct line l = {{0}, 0};
    add(&l, "GC /100 MS : IMAGE EN TUILES PAR CE FIL SEUL ");
    add_dec(&l, split.tics[0] / (TRIALS / 2u) / 499u);
    add(&l, ", PAR ");
    add_dec(&l, parts);
    add(&l, " FILS ");
    add_dec(&l, split.tics[1] / (TRIALS / 2u) / 499u);
    add(&l, split.mode == 2u ? " : LES FILS GARDES" : " : CE FIL SEUL GARDE");
    say_line(&l);
}

/* The whole picture in the chip's layout: band 0 here, the others by the tasks (or here when none is free); every
 * task waited for before this returns. */
static void tiles_make(u32 *tiles, const struct gc_picture *p, u32 w, u32 h, u32 pitch, u32 rows) {
    u32 blocks = rows / 32u, most = 1u + (xo->tasks < BANDS_MOST ? xo->tasks : BANDS_MOST - 1u), started[BANDS_MOST];
    u32 shared, parts, t0 = tic();
    if (most > blocks) most = blocks;
    if (most < 2u) split.mode = 1u;
    shared = split.mode ? split.mode == 2u : (split.tried & 1u);
    parts = shared ? most : 1u;
    for (u32 k = 0; k < parts; ++k) {
        struct band *b = &bands[k];
        b->p = p;
        b->tiles = tiles;
        b->w = w;
        b->h = h;
        b->pitch = pitch;
        b->from = blocks * k / parts * 32u;
        b->to = blocks * (k + 1u) / parts * 32u;
        started[k] = k ? xo->task_start(band_work, b) : 0u;
    }
    to_tiles(&bands[0]);
    for (u32 k = 1; k < parts; ++k) {
        if (started[k]) xo->task_wait(started[k]);
        else to_tiles(&bands[k]);
    }
    if (!split.mode) {
        split.tics[shared] += tic() - t0;
        if (++split.tried >= TRIALS) {
            split.mode = split.tics[1] < split.tics[0] ? 2u : 1u;
            split_said(most);
        }
    }
}

/* What the screen shows now: by the chip, the two pictures in turn, as tall as the screen in 4:3 (each point
 * repeated, not smoothed, when the scale is a whole number); by the processor (gfx_blit, unscaled) after three
 * refusals of the chip. Nothing when the video interface shows nothing: 0. */
static u32 show(void) {
    struct gc_picture p;
    u32 w, h, pitch, rows, sw, sh;
    if (!gc_vi_picture(&machine, &p)) return 0;
    w = p.width > 720u ? 720u : p.width;
    h = p.height > TALLEST ? TALLEST : p.height;
    if (w < 16u || h < 16u) return 0;
    p.width = w;
    p.height = h;
    pitch = (w + 31u) & ~31u;
    rows = (h + 31u) & ~31u;
    sh = xo->height;
    sw = sh * 4u / 3u;
    if (sw > xo->width) {
        sw = xo->width;
        sh = sw * 3u / 4u;
    }
    if (shown.refused < 3u) {
        u32 *next = shown.tiles[shown.turn ^ 1u];
        tiles_make(next, &p, w, h, pitch, rows);
        if (xo->film_show(next, w, h, pitch, sw | XO_FILM_NOW | ((sw % w == 0u && sh % h == 0u) ? XO_FILM_SHARP : 0u), sh)) {
            shown.turn ^= 1u;
            shown.refused = 0;
            return 1;
        }
        shown.refused++;
    }
    if (!shown.blit) {
        shown.blit = xo->memory_take(720u * TALLEST * 4u);
        if (!shown.blit) return 0;
    }
    for (u32 y = 0; y < h; ++y) gc_vi_row(&machine, &p, y, shown.blit + y * w, GC_RGB_WORD);
    xo->gfx_blit((xo->width - w) / 2u, (xo->height - h) / 2u, w, h, shown.blit);
    xo->gfx_present();
    return 1;
}

/* ---------------------------------------------------------------- the pads */
/* A stick's raw 16-bit value as the GameCube's 0 to 255 (128 in the middle, up and right high). */
static u8 axis(u32 raw) {
    s32 s = (s32)(raw & 0xffffu) - ((raw & 0x8000u) ? 0x10000 : 0), v;
    if (s > -8000 && s < 8000) return 128u;
    v = 128 + s / 300;
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (u8)v;
}

static void pad_to_gamecube(const struct xo_pad_state *p, struct gc_pad *g, u32 plugged) {
    static const struct { u32 from, to; } map[] = {
        {XO_PAD_A, GC_PAD_A}, {XO_PAD_B, GC_PAD_B}, {XO_PAD_X, GC_PAD_X}, {XO_PAD_Y, GC_PAD_Y},
        {XO_PAD_START, GC_PAD_START}, {XO_PAD_UP, GC_PAD_UP}, {XO_PAD_DOWN, GC_PAD_DOWN},
        {XO_PAD_LEFT, GC_PAD_LEFT}, {XO_PAD_RIGHT, GC_PAD_RIGHT}, {XO_PAD_RB, GC_PAD_Z}};
    u32 held = 0;
    for (u32 i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
        if (p->buttons & map[i].from) held |= map[i].to;
    if (p->lt > 200u) held |= GC_PAD_L;
    if (p->rt > 200u) held |= GC_PAD_R;
    g->plugged = plugged;
    g->buttons = held;
    g->stick_x = axis(p->lx);
    g->stick_y = axis(p->ly);
    g->c_x = axis(p->rx);
    g->c_y = axis(p->ry);
    g->l = (u8)(p->lt > 255u ? 255u : p->lt);
    g->r = (u8)(p->rt > 255u ? 255u : p->rt);
}

static void say(const char *line1, const char *line2) {
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    xo->gfx_text(xo->width / 2u - 240u, xo->height / 2u - 40u, 2, 0xffffffu, 0, line1);
    if (line2) xo->gfx_text(xo->width / 2u - 240u, xo->height / 2u + 10u, 2, 0xb0b0b0u, 0, line2);
    xo->gfx_present();
}

/* Back + LB + RB together: asked first. */
static u32 really_leave(void) {
    u32 held = 0xffffffffu;
    say("QUITTER LE JEU ?", "A : OUI   B : NON");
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

/* ---------------------------------------------------------------- the sound */
static s16 pcm[2u * 4096u];
static u32 sound_frames;

static void sound_give(void) {
    u32 got = gc_ai_take(&machine, pcm, 4096u);
    if (got && xo->sound_waiting() < 150u) sound_frames += xo->sound_pcm(pcm, got, gc_ai_rate(&machine), 2u);
}

/* ---------------------------------------------------------------- the measures */
static struct {
    u32 since, fields, computing, longest, showing, shown, sound;
    u32 instructions, cycles, idle, gx, disc, cpu, devices;
} m;

/* Ticks per field as hundredths of a millisecond (a hundredth: 498.75 ticks). */
static u32 hundredths(u32 tics, u32 count) { return count ? tics / count / 499u : 0u; }

static void measures_mark(void) {
    m.instructions = machine.cpu.instructions;
    m.cycles = machine.cpu.cycles;
    m.idle = machine.cpu.idle;
    m.gx = machine.gx.commands;
    m.disc = machine.di.bytes;
    m.cpu = machine.spent[GC_SPENT_CPU];
    m.devices = machine.spent[GC_SPENT_DEVICES] + machine.spent[GC_SPENT_GX];
    m.fields = m.computing = m.longest = m.showing = m.shown = m.sound = 0;
}

/* Every 5 s, two lines: fields computed, the speed against a real GameCube, millions of instructions a second,
 * the share of the cycles a waiting loop jumped over, the graphics commands and the disc's KiB; then a field's
 * computing (average and longest), the processor's and the devices' part of it, the showing and the sound. */
static void say_measures(u32 now, u32 period) {
    struct line l = {{0}, 0};
    u32 spent = now - m.since, ms, cycles, devices;
    if (spent < 5000u * TICS_MS) return;
    ms = spent / TICS_MS;
    cycles = machine.cpu.cycles - m.cycles;
    devices = machine.spent[GC_SPENT_DEVICES] + machine.spent[GC_SPENT_GX] - m.devices;
    add(&l, "GC 5S : ");
    add_dec(&l, m.fields);
    add(&l, " IMAGES, VITESSE ");
    add_dec(&l, m.fields * (period / 100u) / (spent / 10000u));
    add(&l, " %, ");
    add_dec(&l, (machine.cpu.instructions - m.instructions) / ms / 1000u);
    add(&l, " M INSTR/S, SAUTE ");
    add_dec(&l, (machine.cpu.idle - m.idle) / (cycles / 100u + 1u));
    add(&l, " %, GX ");
    add_dec(&l, machine.gx.commands - m.gx);
    add(&l, ", DISQUE ");
    add_dec(&l, (machine.di.bytes - m.disc) / 1024u);
    add(&l, " KO");
    say_line(&l);
    add(&l, "GC /100 MS : CALCUL ");
    add_dec(&l, hundredths(m.computing, m.fields));
    add(&l, " MAX ");
    add_dec(&l, hundredths(m.longest, 1u));
    add(&l, ", PROC ");
    add_dec(&l, hundredths(machine.spent[GC_SPENT_CPU] - m.cpu, m.fields));
    add(&l, ", PUCES ");
    add_dec(&l, hundredths(devices, m.fields));
    add(&l, ", MONTRER ");
    add_dec(&l, hundredths(m.showing, m.shown));
    add(&l, ", SON ");
    add_dec(&l, hundredths(m.sound, m.fields));
    say_line(&l);
    m.since = now;
    measures_mark();
}

/* ---------------------------------------------------------------- the boot */
static const char *const boot_reasons[] = {
    "DEMARRE",
    "PAS DE DISQUE",
    "CE N'EST PAS UN DISQUE GAMECUBE (MOT MAGIQUE ABSENT)",
    "LE DISQUE EST TROP COURT",
    "LE CHARGEUR DU DISQUE EST VIDE OU TROP GROS",
    "L'ENTREE DU CHARGEUR DU DISQUE EST HORS DE LA MEMOIRE",
    "LE CHARGEUR A DEMANDE UNE LECTURE IMPOSSIBLE",
    "LE CHARGEUR NE S'EST PAS ARRETE A TEMPS",
    "LE CHARGEUR A FAIT UNE FAUTE",
    "L'ENTREE DU JEU EST HORS DE LA MEMOIRE",
    "L'EN-TETE DU PROGRAMME .DOL EST FAUX",
    "UNE SECTION DU PROGRAMME .DOL SORT DE LA MEMOIRE",
    "L'ENTREE DU PROGRAMME .DOL EST HORS DE SES SECTIONS",
};

static u32 boot_refused(u32 code) {
    struct line l = {{0}, 0};
    add(&l, "GC : DEMARRAGE IMPOSSIBLE, CODE ");
    add_dec(&l, code);
    say_line(&l);
    add(&l, code < sizeof(boot_reasons) / sizeof(boot_reasons[0]) ? boot_reasons[code] : "RAISON INCONNUE");
    if (code == GC_BOOT_APPLOADER_FAULT) {
        add(&l, " (EXCEPTION ");
        add_hex(&l, machine.boot.exception);
        add(&l, " A ");
        add_hex(&l, machine.boot.exception_pc);
        add(&l, ")");
    }
    say_line(&l);
    add(&l, "B : QUITTER.");
    say_line(&l);
    wait_b();
    return 1;
}

enum { FROM_NOTHING, FROM_DISC, FROM_DOL, FROM_DEMO };

/* 19 December 2026: the compressed disc images Dolphin writes (RVZ and WIA: "RVZ\1", "WIA\1"; GCZ: the
 * little-endian word B10BC001; CISO: "CISO"), which this step does not read: said as such. */
static u32 compressed(const u8 *h) {
    return (h[0] == 'R' && h[1] == 'V' && h[2] == 'Z' && h[3] == 1u)
        || (h[0] == 'W' && h[1] == 'I' && h[2] == 'A' && h[3] == 1u)
        || (h[0] == 0x01u && h[1] == 0xC0u && h[2] == 0x0Bu && h[3] == 0xB1u)
        || (h[0] == 'C' && h[1] == 'I' && h[2] == 'S' && h[3] == 'O');
}

static u32 app(const struct xo_api *api) {
    static u8 head[GC_DOL_HEADER_BYTES];
    struct gc_host host;
    struct line l = {{0}, 0};
    u8 *mem1, *aram, *dol = 0;
    u32 kind = FROM_NOTHING, dol_bytes = 0, code, start, frames = 0, last_call, stops = 0;
    const u32 wanted = GC_MEM1_BYTES + GC_ARAM_BYTES + 2u * WIDEST * TALLEST * 4u;
    xo = api;
    api->clear();
    api->color(XO_COLOR_TITLE);
    add(&l, "GC - EMULATEUR GAMECUBE, ETAPE 1 : PROCESSEUR INTERPRETE, SANS DESSIN GX");
    say_line(&l);
    api->color(XO_COLOR_WHITE);
    mem1 = api->memory_take(GC_MEM1_BYTES);
    aram = mem1 ? api->memory_take(GC_ARAM_BYTES) : 0;
    shown.tiles[0] = aram ? api->memory_take(WIDEST * TALLEST * 4u) : 0;
    shown.tiles[1] = shown.tiles[0] ? api->memory_take(WIDEST * TALLEST * 4u) : 0;
    if (!shown.tiles[1]) {
        add(&l, "GC : PAS ASSEZ DE MEMOIRE (");
        add_dec(&l, (wanted + (1u << 20) - 1u) >> 20);
        add(&l, " MO DEMANDES)");
        say_line(&l);
        return refuse("", 0);
    }

    /* The document: a disc (its magic word), a .dol (its name, or a header whose sections lie inside it), or
     * neither. */
    doc.size = api->doc_name(doc.name, sizeof(doc.name));
    if (doc.size == 0xffffffffu) doc.size = 0;
    if (doc.size) {
        u32 got = api->doc_read(0, head, sizeof(head)), by_head = got == sizeof(head) ? dol_size(head) : 0u;
        if (got >= 4u && compressed(head))
            return refuse("GC : LES IMAGES COMPRESSEES (.RVZ, .WIA, .GCZ, .CISO) NE SE LISENT PAS ENCORE :",
                          "DONNEZ UNE IMAGE ENTIERE (.ISO, .GCM).");
        if (got >= 0x20u && gc_be32(head + 0x1Cu) == GC_DISC_MAGIC) kind = FROM_DISC;
        else if (named_dol(doc.name) || (by_head && by_head <= doc.size)) kind = FROM_DOL;
        else if (doc.size <= GC_MEM1_BYTES) kind = FROM_DOL;            /* a .dol under another name: checked below */
        if (kind == FROM_DOL) dol_bytes = doc.size < GC_MEM1_BYTES ? doc.size : GC_MEM1_BYTES;
    } else if (api->file_read("DEMO.DOL", 0, head, sizeof(head)) == sizeof(head)) {
        kind = FROM_DEMO;
        dol_bytes = dol_size(head);
        if (!dol_bytes) return refuse("GC : DEMO.DOL A COTE DU PROGRAMME N'EST PAS UN PROGRAMME .DOL.", 0);
    } else {
        return refuse("GC : AUCUN JEU. DONNEZ UN DISQUE (.ISO, .GCM) OU UN PROGRAMME (.DOL) PAR LA SECTION JEUX,",
                      "OU POSEZ DEMO.DOL A COTE DE GC.XOA.");
    }
    if (kind == FROM_DOL || kind == FROM_DEMO) {
        dol = api->memory_take(dol_bytes);
        if (!dol) {
            add(&l, "GC : PAS ASSEZ DE MEMOIRE (");
            add_dec(&l, (wanted + dol_bytes + (1u << 20) - 1u) >> 20);
            add(&l, " MO DEMANDES)");
            say_line(&l);
            return refuse("", 0);
        }
        if (!read_whole(kind == FROM_DEMO ? "DEMO.DOL" : 0, dol, dol_bytes))
            return refuse("GC : LE PROGRAMME .DOL NE SE LIT PAS EN ENTIER.", 0);
        if (!gc_dol_check(dol, dol_bytes)) {
            if (kind == FROM_DEMO) return refuse("GC : DEMO.DOL A COTE DU PROGRAMME N'EST PAS UN PROGRAMME .DOL.", 0);
            return refuse("GC : CE DOCUMENT N'EST NI UN DISQUE GAMECUBE NI UN PROGRAMME .DOL.", 0);
        }
    } else if (kind != FROM_DISC) {
        return refuse("GC : CE DOCUMENT N'EST NI UN DISQUE GAMECUBE NI UN PROGRAMME .DOL.", 0);
    }

    /* The machine, its settings (French, the date, NTSC for a .dol, a retail console), then the boot. */
    memset(&host, 0, sizeof(host));
    host.clock = host_clock;
    if (kind == FROM_DISC) {
        host.disc_read = disc_read;
        host.disc_bytes = doc.size;
        host.boot_wait = boot_wait;
    }
    gc_start(&machine, mem1, aram, &host);
    machine.config.language = 2;
    {
        /* The date in universal time: a GameCube's clock holds the local time its owner set, but no service gives
         * the programs the time zone the kernel knows (its settings, language and region) yet: in France the
         * game's clock is one hour behind in winter, two in summer (LISEZMOI, "Ce qui manque encore"). */
        u32 now = api->clock_utc();
        machine.config.time_2000 = now > 946684800u ? now - 946684800u : 0u;
    }
    machine.config.tv_mode = GC_TV_NTSC;
    machine.config.force_tv = 0;
    machine.config.console_type = GC_CONSOLE_RETAIL;
    gc_reset(&machine);
    if (kind == FROM_DISC) {
        boot_last = tic();
        code = gc_boot_disc(&machine);
        if (code != GC_BOOT_OK) return boot_refused(code);
        add(&l, "GC : DISQUE DE ");
        add_dec(&l, doc.size >> 20);
        add(&l, " MO, REGION ");
        add_dec(&l, machine.boot.region);
        add(&l, machine.boot.tv_mode == GC_TV_PAL ? ", IMAGE PAL, CHARGEUR " : ", IMAGE NTSC, CHARGEUR ");
        add_dec(&l, machine.boot.apploader_bytes);
        add(&l, " OCTETS, ");
        add_dec(&l, machine.boot.reads);
        add(&l, " LECTURES");
        say_line(&l);
        add(&l, "GC : ENTREE DU JEU ");
        add_hex(&l, machine.boot.entry);
        add(&l, ", ");
        add_dec(&l, machine.boot.apploader_calls);
        add(&l, " APPELS DU CHARGEUR, ");
        add_dec(&l, machine.boot.read_bytes >> 10);
        add(&l, " KO LUS, IDENTITE DU DISQUE ");
        add_hex(&l, machine.boot.disc_crc);
    } else {
        code = gc_boot_dol(&machine, dol, dol_bytes);
        api->memory_give(dol);                          /* its sections are in MEM1 now */
        if (code != GC_BOOT_OK) return boot_refused(code);
        add(&l, kind == FROM_DEMO ? "GC : DEMO.DOL A COTE DU PROGRAMME, " : "GC : PROGRAMME .DOL DE ");
        add_dec(&l, dol_bytes);
        add(&l, " OCTETS, ");
        add_dec(&l, machine.boot.sections);
        add(&l, machine.boot.sections > 1u ? " SECTIONS, " : " SECTION, ");
        add_dec(&l, machine.boot.image_bytes);
        add(&l, " OCTETS CHARGES, ENTREE ");
        add_hex(&l, machine.boot.entry);
    }
    say_line(&l);

    api->gfx_start(0);
    start = tic();
    last_call = start;
    m.since = start;
    measures_mark();
    for (;;) {
        u32 field_cycles = gc_vi_field_cycles(&machine), micro, period, fields = machine.vi.fields, piece, t0, t1, spent;
        struct xo_pad_state p = {0};
        s32 wait;
        micro = field_cycles / 486u;                    /* a real field, in the time base's ticks */
        if (micro < 1000u) micro = 1000u;
        if (micro > 50000u) micro = 50000u;
        period = micro * TICS_MS / 1000u;
        if ((frames & 3u) == 0u && (api->orders() & 0xffu) == XO_ORDER_QUIT) break;
        if (!api->player_pad(1, &p)) api->pad(&p);
        if ((p.buttons & (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave()) break;
            start = tic();                              /* not caught up: counted from now */
            last_call = start;
            continue;
        }
        pad_to_gamecube(&p, &machine.pads[0], 1);
        for (u32 k = 2; k <= 4u; ++k) {
            struct xo_pad_state q = {0};
            u32 there = api->player_pad(k, &q);
            pad_to_gamecube(&q, &machine.pads[k - 1u], there);
        }
        last_call = tic();

        /* The field, an eighth at a time: the pad's service called every 40 ms meanwhile, so that the console
         * stays awake while the interpreter is slow. */
        t0 = tic();
        piece = field_cycles / 8u;
        if (piece < 1000u) piece = 1000u;
        for (u32 n = 0; machine.vi.fields == fields && n < 64u; ++n) {
            gc_run(&machine, piece);
            if (machine.cpu.stopped) {                  /* (host calls are off here: never, in principle) */
                machine.cpu.stopped = 0;
                if (!stops++) {
                    add(&l, "GC : LE PROCESSEUR S'EST ARRETE, APPEL ");
                    add_dec(&l, machine.cpu.hostcall);
                    say_line(&l);
                }
                break;
            }
            if (tic() - last_call >= 40u * TICS_MS) {
                struct xo_pad_state ignored = {0};
                api->pad(&ignored);
                last_call = tic();
            }
        }
        t1 = tic();
        spent = t1 - t0;
        frames++;
        m.fields++;
        m.computing += spent;
        if (spent > m.longest) m.longest = spent;
        if (show()) {
            m.shown++;
            m.showing += tic() - t1;
        }
        {
            u32 s = tic();
            sound_give();
            m.sound += tic() - s;
        }
        last_call = tic();
        say_measures(last_call, period);
        start += period;
        wait = (s32)(start - tic());
        if (wait >= (s32)TICS_MS && wait < 100 * (s32)TICS_MS) {
            api->sleep_ms((u32)wait / TICS_MS);
            last_call = tic();
        } else if (wait < -100 * (s32)TICS_MS) {
            start = tic();                              /* far behind: counted from now */
        }
    }
    api->gfx_end();
    api->clear();
    return 0;
}
XO_APP(app);
