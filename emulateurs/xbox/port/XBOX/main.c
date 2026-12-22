/* XBOX.XOA (GPL-2.0): an emulator of the first Xbox (2001) for XenonOS, written from nothing. 19 December 2026, its
 * first step (the user's "commence l'emulateur xbox 1gen"): the machine of ../../src (the Pentium III interpreted,
 * its 64 MiB seen through a page table, the XBE loader, the disc's file system XDVDFS, the Xbox kernel rewritten:
 * no BIOS, no kernel image, no key, no game is part of this program).
 *
 * The disc: the document XenonOS gives the program (a game of the section Jeux: an XISO, or a whole disc's image,
 * maybe of 4 GiB and more), or else ESSAI.ISO beside the program. Its default.xbe is loaded and started as the
 * real kernel would; the picture it gives the screen (AvSetDisplayMode, or the NV2A's start register) is put in the
 * layout of the console's chip and shown by it (film_show), 4:3 at the screen's full height, its points repeated
 * when the scale is a whole number. The Xbox's graphics chip, its sound and its USB do nothing yet.
 *
 * The pads: players 1 to 4 are the Xbox's four (the cross, Start, Back, the sticks pressed, A B X Y, LB and RB as
 * the white and black buttons, the triggers, the sticks); nothing in this step reads them yet. The guide button's
 * "quit", or Back + LB + RB held then A, ends the program.
 *
 * The journal (every line in capitals, without accents, 100 signs at most): the disc, the XBE (its title as a
 * hexadecimal code, its keys, sections, kernel calls), every 5 s the pictures, the speed against a real Xbox, the
 * instructions a second, the kernel's calls and threads; the kernel's functions called but not written yet; at the
 * end, why the machine stopped. The DbgPrint text of the trial programs built here (title 0x58424F58) is copied to
 * the journal; for any other XBE, only how many lines (a game's own words never go to the journal). */
#define XO_APP_NEEDS 15                         /* film_show */
#define XO_APP_FLOAT 1                          /* the machine's x87 and SSE compute with double and float */
#include "xo_app.h"
#include "xbox.h"

static const struct xo_api *xo;
static struct xbox machine;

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

/* ---------------------------------------------------------------- the journal: a line at a time */
#define LINE_MOST 100u
static char line[LINE_MOST + 2u];
static u32 line_n;

static void l_text(const char *t) {
    while (*t && line_n < LINE_MOST) line[line_n++] = *t++;
}
static void l_dec(u32 v) {
    char d[10];
    u32 n = 0;
    do {
        d[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n && line_n < LINE_MOST) line[line_n++] = d[--n];
}
static void l_char(char c) {
    if (line_n < LINE_MOST) line[line_n++] = c;
}
static void l_tenths(u32 v) {           /* a number of tenths, with its decimal comma: 246 -> "24,6" */
    l_dec(v / 10u);
    l_char(',');
    l_char((char)('0' + v % 10u));
}
static void l_hex(u32 v, u32 digits) {
    while (digits-- && line_n < LINE_MOST) line[line_n++] = "0123456789ABCDEF"[(v >> (4u * digits)) & 15u];
}
static void l_end(void) {
    line[line_n++] = '\n';
    line[line_n] = 0;
    xo->puts(line);
    line_n = 0;
}
static void say(const char *t) {
    l_text(t);
    l_end();
}

/* ---------------------------------------------------------------- the disc */
/* Read in aligned chunks of 64 KiB, four kept (the least recently used one replaced): the file system reads a few
 * sectors at a time, a game's files whole; a read of the key for each would be slow. */
#define CHUNK 0x10000u
#define CHUNKS 4u
#define NO_CHUNK 0xFFFFFFFFu
static const char essai_name[] = "ESSAI.ISO";
static struct {
    u32 from_doc, far;                  /* the document (doc_read_far when the kernel has it), or ESSAI.ISO */
    u64 bytes;
    u8 *chunk[CHUNKS];
    u64 chunk_at[CHUNKS];
    u32 chunk_got[CHUNKS], chunk_age[CHUNKS], clock;
    u32 reads, failed;
} disc;

static u32 source_read(u64 offset, u8 *out, u32 bytes) {
    disc.reads++;
    if (disc.from_doc && disc.far) return xo->doc_read_far((u32)offset, (u32)(offset >> 32), out, bytes);
    if (offset >> 32) return 0;
    return disc.from_doc ? xo->doc_read((u32)offset, out, bytes) : xo->file_read(essai_name, (u32)offset, out, bytes);
}

static u32 chunk_of(u64 at) {
    u32 best = 0, got = 0, want;
    for (u32 k = 0; k < CHUNKS; ++k)
        if (disc.chunk_at[k] == at) {
            disc.chunk_age[k] = ++disc.clock;
            return k;
        }
    for (u32 k = 1; k < CHUNKS; ++k)
        if (disc.chunk_age[k] < disc.chunk_age[best]) best = k;
    want = disc.bytes - at < CHUNK ? (u32)(disc.bytes - at) : CHUNK;
    disc.chunk_at[best] = ~(u64)0;      /* (empty while it is read: a failed read leaves nothing half kept) */
    while (got < want) {                /* (a read may give fewer bytes than asked: the rest asked again) */
        u32 n = source_read(at + got, disc.chunk[best] + got, want - got);
        if (!n || n > want - got) break;
        got += n;
    }
    if (!got) {
        disc.failed++;
        return NO_CHUNK;
    }
    disc.chunk_at[best] = at;
    disc.chunk_got[best] = got;
    disc.chunk_age[best] = ++disc.clock;
    return best;
}

/* The machine's host: up to `bytes` of the image from `offset`; fewer at its end, or where it cannot be read. */
static u32 disc_read(void *self, u64 offset, void *out, u32 bytes) {
    u8 *to = out;
    u32 done = 0;
    (void)self;
    while (done < bytes && offset + done < disc.bytes) {
        u64 at = offset + done, base = at & ~(u64)(CHUNK - 1u);
        u32 k = chunk_of(base), in = (u32)(at - base), n;
        if (k == NO_CHUNK || in >= disc.chunk_got[k]) break;
        n = disc.chunk_got[k] - in;
        if (n > bytes - done) n = bytes - done;
        memcpy(to + done, disc.chunk[k] + in, n);
        done += n;
    }
    return done;
}

static u32 essai_readable(u64 at) {
    u8 b;
    return at <= 0xFFFFFFFFu && xo->file_read(essai_name, (u32)at, &b, 1) == 1u;
}

/* The disc: the document (its size from doc_name, or doc_size_far), or ESSAI.ISO (its size found by reads of one
 * byte: doubling, then halving). 0 when there is neither. */
static u32 disc_open(void) {
    char name[64];
    u32 size = xo->doc_name(name, sizeof(name));
    for (u32 k = 0; k < CHUNKS; ++k) disc.chunk_at[k] = ~(u64)0;
    if (size) {
        disc.from_doc = 1;
        disc.far = xo->version >= 17u;
        if (disc.far) {
            u32 high = 0, low = xo->doc_size_far(&high);
            disc.bytes = ((u64)high << 32) | low;
        } else {
            disc.bytes = size;
        }
        return disc.bytes != 0;
    }
    if (!essai_readable(0)) return 0;
    {
        u64 low = 0, high = 1;                          /* low can be read, high cannot (or is past 4 GiB) */
        while (essai_readable(high)) {
            low = high;
            high <<= 1;
            if (high > 0xFFFFFFFFu) {
                high = (u64)1 << 32;
                break;
            }
        }
        while (high - low > 1u) {
            u64 middle = low + ((high - low) >> 1);
            if (essai_readable(middle)) low = middle;
            else high = middle;
        }
        disc.bytes = low + 1u;
    }
    return 1;
}

static u32 utc_now(void *self) {
    (void)self;
    return xo->version >= 14u ? xo->clock_utc() : 0u;
}

/* ---------------------------------------------------------------- the picture */
#define WIDEST 1280u
#define TALLEST 720u
#define TILE_ROWS 736u
static struct {
    u32 *tiles[2], turn, refused, sharp_refused, flags, blit;
    u32 shown;
} pic;

/* A word of the chip from its colour: blue, green, red, zero from its first byte to its last. */
static u32 chip_word(u32 r, u32 g, u32 b) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return b | (g << 8) | (r << 16);
#else
    return (b << 24) | (g << 16) | (r << 8);
#endif
}
/* A guest point of 32 bits is blue, green, red, (unused) in memory: the chip's own order; its last byte emptied. */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define KEEP_BGR 0x00FFFFFFu
#else
#define KEEP_BGR 0xFFFFFF00u
#endif

/* The point x of a row of the guest's picture, as the chip's word. */
static u32 point(const u8 *row, u32 x, u32 format) {
    u32 v;
    if (format == XBOX_FMT_LIN_X8R8G8B8 || format == XBOX_FMT_LIN_A8R8G8B8) {
        __builtin_memcpy(&v, row + 4u * x, 4);
        return v & KEEP_BGR;
    }
    v = (u32)row[2u * x] | ((u32)row[2u * x + 1u] << 8);
    if (format == XBOX_FMT_LIN_R5G6B5) {
        u32 r = (v >> 11) & 31u, g = (v >> 5) & 63u, b = v & 31u;
        return chip_word((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2));
    }
    {
        u32 r = (v >> 10) & 31u, g = (v >> 5) & 31u, b = v & 31u;
        return chip_word((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2));
    }
}

/* The picture's w x h points into the chip's layout (xo_app.h, film_show), two rows at a time: 8 words hold 4
 * points of a row and the 4 below; `pitch` points a row (a multiple of 32), `rows` rows (those past h black). */
static void to_tiles(u32 *tiles, const struct xbox_display *d, u32 w, u32 h, u32 pitch, u32 rows) {
    const u8 *ram = machine.ram;
    for (u32 y = 0; y < rows; y += 2u) {
        u32 *out = tiles + (y / 32u) * pitch * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        u32 has_a = y < h, has_b = y + 1u < h;
        const u8 *a = has_a ? ram + d->phys + y * d->pitch : ram, *b = has_b ? ram + d->phys + (y + 1u) * d->pitch : ram;
        for (u32 x = 0; x < pitch; x += 4u) {
            u32 *o = out + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            for (u32 k = 0; k < 4u; ++k) {
                u32 in = x + k < w;
                o[k] = has_a && in ? point(a, x + k, d->format) : 0u;
                o[4u + k] = has_b && in ? point(b, x + k, d->format) : 0u;
            }
        }
    }
}

/* The same picture as 0x00RRGGBB words, top row first (gfx_blit), every `step`th point. */
static void to_rgb(u32 *out, const struct xbox_display *d, u32 w, u32 h, u32 step) {
    for (u32 y = 0; y < h; ++y) {
        const u8 *row = machine.ram + d->phys + y * step * d->pitch;
        for (u32 x = 0; x < w; ++x) {
            u32 c = point(row, x * step, d->format);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            out[y * w + x] = c;
#else
            out[y * w + x] = ((c >> 24) & 0xFFu) | ((c >> 8) & 0xFF00u) | ((c << 8) & 0xFF0000u);
#endif
        }
    }
}

/* The guest's picture now, cut to what the buffers hold and to the memory: 0 when there is none to show. */
static u32 picture_now(struct xbox_display *d, u32 *w, u32 *h) {
    if (!xbox_display(&machine, d)) return 0;
    if ((d->bytes != 4u && d->bytes != 2u) || d->pitch > 0x00100000u) return 0;      /* (a pitch of 1 MiB: absurd) */
    if (d->format != XBOX_FMT_LIN_X8R8G8B8 && d->format != XBOX_FMT_LIN_A8R8G8B8 && d->format != XBOX_FMT_LIN_R5G6B5
        && d->format != XBOX_FMT_LIN_X1R5G5B5 && d->format != XBOX_FMT_LIN_A1R5G5B5)
        return 0;
    *w = d->width < WIDEST ? d->width : WIDEST;
    *h = d->height < TALLEST ? d->height : TALLEST;
    if (d->phys >= XBOX_RAM_BYTES || *w * d->bytes > d->pitch) return 0;
    while (*h && (u64)d->phys + (u64)(*h - 1u) * d->pitch + *w * d->bytes > XBOX_RAM_BYTES) --*h;
    return *w >= 16u && *h >= 16u;
}

/* The picture shown: by the chip, two pictures each in its turn; by the processor (gfx_blit, unscaled, cut to the
 * screen) after three refusals of the chip. A 4:3 picture as tall as the screen. */
static void show(void) {
    struct xbox_display d;
    u32 w, h, pitch, rows, sw, sh;
    if (!picture_now(&d, &w, &h)) return;
    pitch = (w + 31u) & ~31u;
    rows = (h + 31u) & ~31u;
    sh = xo->height;
    sw = sh * 4u / 3u;
    if (sw > xo->width) {
        sw = xo->width;
        sh = sw * 3u / 4u;
    }
    if (!pic.blit && pic.refused < 3u) {
        u32 *next = pic.tiles[pic.turn ^ 1u];
        u32 sharp = (!pic.sharp_refused && sw % w == 0u && sh % h == 0u) ? XO_FILM_SHARP : 0u, taken;
        to_tiles(next, &d, w, h, pitch, rows);
        taken = xo->film_show(next, w, h, pitch, sw | sharp | pic.flags, sh);
        if (!taken && sharp) {                          /* a kernel before V1.26.1 refuses XO_FILM_SHARP */
            taken = xo->film_show(next, w, h, pitch, sw | pic.flags, sh);
            pic.sharp_refused = taken;
        }
        if (taken) {
            pic.turn ^= 1u;
            pic.refused = 0;
            pic.shown++;
            return;
        }
        if (++pic.refused >= 3u) pic.blit = 1;
    }
    {
        u32 bw = w < xo->width ? w : xo->width, bh = h < xo->height ? h : xo->height;
        to_rgb(pic.tiles[0], &d, bw, bh, 1u);
        xo->gfx_blit((xo->width - bw) / 2u, (xo->height - bh) / 2u, bw, bh, pic.tiles[0]);
        xo->gfx_present();
        pic.shown++;
    }
}

/* Where a text of letters 12 points wide (scale 2) starts, centred. */
static u32 centred(const char *t) {
    u32 n = 0;
    while (t[n]) ++n;
    return n * 12u < xo->width ? (xo->width - n * 12u) / 2u : 0u;
}

/* A screen of text over black (and the last picture of the guest above it, at its own size, when there is one):
 * the end, the question before quitting, the wait for the first picture. Through gfx_ (the chip's picture gives
 * way to it); the buffer the chip may still read is not touched. */
static void screen_text(const char *first, const char *second, u32 with_picture) {
    struct xbox_display d;
    u32 w, h, top = xo->height / 2u - 40u;
    xo->gfx_fill(0, 0, xo->width, xo->height, 0);
    if (with_picture && picture_now(&d, &w, &h)) {
        u32 step = 1, room = xo->height > 140u ? xo->height - 140u : xo->height;
        while (w / step > xo->width || h / step > room) ++step;
        w /= step;
        h /= step;
        to_rgb(pic.tiles[pic.blit ? 0u : pic.turn ^ 1u], &d, w, h, step);
        xo->gfx_blit((xo->width - w) / 2u, (room - h) / 2u + 10u, w, h, pic.tiles[pic.blit ? 0u : pic.turn ^ 1u]);
        top = (room - h) / 2u + h + 30u;
    }
    if (first) xo->gfx_text(centred(first), top, 2, 0xFFFFFFu, 0, first);
    if (second) xo->gfx_text(centred(second), top + 36u, 2, 0xB0B0B0u, 0, second);
    xo->gfx_present();
}

/* ---------------------------------------------------------------- the pads */
static u32 pads(void) {
    u32 all = 0;
    for (u32 i = 0; i < 4u; ++i) {
        struct xo_pad_state p = {0, 0, 0, 0, 0, 0, 0, 0};
        struct xbox_pad *x = &machine.pad[i];
        u32 there = xo->player_pad(i + 1u, &p);
        static const struct { u32 from, to; } map[] = {
            {XO_PAD_UP, XBOX_PAD_UP}, {XO_PAD_DOWN, XBOX_PAD_DOWN}, {XO_PAD_LEFT, XBOX_PAD_LEFT},
            {XO_PAD_RIGHT, XBOX_PAD_RIGHT}, {XO_PAD_START, XBOX_PAD_START}, {XO_PAD_BACK, XBOX_PAD_BACK},
            {XO_PAD_LS, XBOX_PAD_LEFT_THUMB}, {XO_PAD_RS, XBOX_PAD_RIGHT_THUMB}};
        x->present = there ? 1u : 0u;
        x->buttons = 0;
        for (u32 k = 0; k < 8u; ++k) x->analog[k] = 0;
        x->lx = x->ly = x->rx = x->ry = 0;
        if (!there) continue;
        all |= p.buttons;
        for (u32 k = 0; k < sizeof(map) / sizeof(map[0]); ++k)
            if (p.buttons & map[k].from) x->buttons |= map[k].to;
        x->analog[XBOX_PAD_A] = (p.buttons & XO_PAD_A) ? 255u : 0u;
        x->analog[XBOX_PAD_B] = (p.buttons & XO_PAD_B) ? 255u : 0u;
        x->analog[XBOX_PAD_X] = (p.buttons & XO_PAD_X) ? 255u : 0u;
        x->analog[XBOX_PAD_Y] = (p.buttons & XO_PAD_Y) ? 255u : 0u;
        x->analog[XBOX_PAD_WHITE] = (p.buttons & XO_PAD_LB) ? 255u : 0u;
        x->analog[XBOX_PAD_BLACK] = (p.buttons & XO_PAD_RB) ? 255u : 0u;
        x->analog[XBOX_PAD_LEFT_TRIGGER] = (u8)(p.lt > 255u ? 255u : p.lt);
        x->analog[XBOX_PAD_RIGHT_TRIGGER] = (u8)(p.rt > 255u ? 255u : p.rt);
        x->lx = (s16)(p.lx & 0xFFFFu);
        x->ly = (s16)(p.ly & 0xFFFFu);
        x->rx = (s16)(p.rx & 0xFFFFu);
        x->ry = (s16)(p.ry & 0xFFFFu);
    }
    return all;
}

static u32 quit_order(void) { return (xo->orders() & 0xFFu) == XO_ORDER_QUIT; }

static void wait_b(void) {
    u32 held = 0xFFFFFFFFu;
    for (;;) {
        struct xo_pad_state p = {0, 0, 0, 0, 0, 0, 0, 0};
        xo->pad(&p);
        if (p.buttons & ~held & XO_PAD_B) return;
        held = p.buttons;
        if (quit_order()) return;
        xo->sleep_ms(20);
    }
}

/* Back + LB + RB together: asked first. 1: quit. */
static u32 really_leave(void) {
    u32 held = 0xFFFFFFFFu;
    screen_text("QUITTER ? A : OUI  B : NON", 0, 0);
    for (;;) {
        struct xo_pad_state p = {0, 0, 0, 0, 0, 0, 0, 0};
        u32 pressed;
        xo->pad(&p);
        pressed = p.buttons & ~held;
        held = p.buttons;
        if (pressed & XO_PAD_A) return 1;
        if (pressed & XO_PAD_B) return 0;
        if (quit_order()) return 1;
        xo->sleep_ms(20);
    }
}

/* ---------------------------------------------------------------- what the machine said */
/* DbgPrint's text (the kernel keeps its last 4 KiB): for the trial programs built here (title XBOX_TRIAL_TITLE_ID),
 * each new line to the journal, in capitals, other signs as '?'; for any other XBE only counted. */
static struct {
    u32 seen, lines, lost;
    char pending[LINE_MOST];
    u32 pending_n;
} dbg;

static void debug_follow(void) {
    u32 total = machine.k.debug_total, trial = machine.xbe.title_id == XBOX_TRIAL_TITLE_ID;
    if (total - dbg.seen > XBOX_DEBUG_BYTES) {
        dbg.lost += total - dbg.seen - XBOX_DEBUG_BYTES;
        dbg.seen = total - XBOX_DEBUG_BYTES;
    }
    for (; dbg.seen != total; ++dbg.seen) {
        u32 c = (u8)machine.k.debug[dbg.seen % XBOX_DEBUG_BYTES];
        if (c == '\n') {
            dbg.lines++;
            if (trial) {
                l_text("XBOX DBG : ");
                for (u32 i = 0; i < dbg.pending_n; ++i) l_char(dbg.pending[i]);
                l_end();
            }
            dbg.pending_n = 0;
            continue;
        }
        if (c == '\r' || !trial) continue;
        if (c >= 'a' && c <= 'z') c -= 32u;
        if (c < 0x20u || c > 0x7Eu) c = '?';
        if (dbg.pending_n < LINE_MOST - 11u) dbg.pending[dbg.pending_n++] = (char)c;
    }
}

/* The kernel's functions called but not written yet, said when new ones appear (their ordinals, ten a line). */
static u32 missing_said;
static void missing_follow(void) {
    u32 known = machine.k.missing_count < XBOX_MISSING ? machine.k.missing_count : XBOX_MISSING;
    while (missing_said < known) {
        l_text("XBOX : FONCTIONS DU NOYAU PAS ENCORE ECRITES :");
        for (u32 n = 0; n < 10u && missing_said < known; ++n, ++missing_said) {
            l_text(" ");
            l_dec(machine.k.missing[missing_said]);
        }
        l_end();
    }
    if (machine.k.missing_count > XBOX_MISSING && missing_said == XBOX_MISSING) {
        say("XBOX : ET D'AUTRES FONCTIONS DU NOYAU PAS ENCORE ECRITES (PLUS DE 16)");
        missing_said++;
    }
}

/* Timers and DPCs the kernel could not take (its tables full: the game would wait for them for ever): said when it
 * first happens, then again at most every 5 s while the counts grow. */
static struct { u32 timers, dpcs, at, said; } refused;
static void refusals_follow(u32 now_ms) {
    u32 t = machine.k.timers_refused, d = machine.k.dpcs_refused;
    if (t == refused.timers && d == refused.dpcs) return;
    if (refused.said && now_ms - refused.at < 5000u) return;
    if (t != refused.timers) {
        l_text("XBOX : MINUTERIES PLEINES (");
        l_dec(XBOX_TIMERS);
        l_text(" ARMEES AU PLUS) : ");
        l_dec(t);
        l_text(" ARMEMENTS REFUSES");
        l_end();
    }
    if (d != refused.dpcs) {
        l_text("XBOX : FILE DES DPC PLEINE (");
        l_dec(XBOX_DPCS);
        l_text(" AU PLUS) : ");
        l_dec(d);
        l_text(" DPC REFUSES");
        l_end();
    }
    refused.timers = t;
    refused.dpcs = d;
    refused.at = now_ms;
    refused.said = 1;
}

static u64 instructions(void) {
    u64 all = 0;
    for (u32 i = 0; i < XBOX_THREADS; ++i) all += machine.k.thread[i].instructions;
    return all;
}

/* ---------------------------------------------------------------- the measures, every 5 s */
static struct {
    u32 since, frames, calls, lines, shown, computed, computing, longest, showing;
    u64 cycles, instructions;
} m;

/* n / (ms x unit), the divisor kept on 32 bits (xbox_udiv64: the console divides no 64-bit number itself). */
static u32 per(u64 n, u32 ms, u32 unit) {
    u64 q = ms <= 0xFFFFFFFFu / unit ? xbox_udiv64(n, ms * unit, 0) : xbox_udiv64(xbox_udiv64(n, ms, 0), unit, 0);
    return q > 0xFFFFFFFFu ? 0xFFFFFFFFu : (u32)q;
}

static void measures_start(void) {
    m.since = tic();
    m.frames = machine.frames;
    m.calls = machine.k.calls_total;
    m.lines = dbg.lines;
    m.shown = pic.shown;
    m.cycles = machine.cycles;
    m.instructions = instructions();
    m.computed = m.computing = m.longest = m.showing = 0;
}

/* 'XBOX 5S : 300 IMAGES, VITESSE 12 %, 8 M INSTR/S, 1234 APPELS NOYAU, 3 FILS': the machine's pictures, its time
 * against a real Xbox's (the idle time it skipped counted), the instructions its threads ran, the kernel's calls
 * and the game's threads alive; then a picture's computing (average, longest) and showing, in milliseconds. */
static void measures_say(u32 now) {
    u32 spent = now - m.since, ms = spent / TICS_MS;
    u64 cycles = machine.cycles - m.cycles, done = instructions() - m.instructions;
    if (spent < 5000u * TICS_MS || !ms) return;
    l_text("XBOX 5S : ");
    l_dec(machine.frames - m.frames);
    l_text(" IMAGES, VITESSE ");
    l_dec(per(cycles * 3u, ms, 22000u));                       /* cycles / (ms x 733 333.3) x 100 */
    l_text(" %, ");
    l_dec(per(done, ms, 1000u));
    l_text(" M INSTR/S, ");
    l_dec(machine.k.calls_total - m.calls);
    l_text(" APPELS NOYAU, ");
    l_dec(machine.k.alive);
    l_text(" FILS");
    if (machine.xbe.title_id != XBOX_TRIAL_TITLE_ID && dbg.lines != m.lines) {
        l_text(", ");
        l_dec(dbg.lines - m.lines);
        l_text(" LIGNES DBG");
    }
    l_end();
    l_text("XBOX 5S : CALCUL D'UNE IMAGE ");
    l_tenths(m.computed ? m.computing / m.computed / (TICS_MS / 10u) : 0u);
    l_text(" MS EN MOYENNE, ");
    l_tenths(m.longest / (TICS_MS / 10u));
    l_text(" AU PLUS, ");
    l_dec(pic.shown - m.shown);
    l_text(" MONTREES EN ");
    l_tenths(pic.shown != m.shown ? m.showing / (pic.shown - m.shown) / (TICS_MS / 10u) : 0u);
    l_text(" MS");
    if (dbg.lost) {
        l_text(", DBG PERDU ");
        l_dec(dbg.lost);
    }
    l_end();
    measures_start();
}

/* ---------------------------------------------------------------- the start, the end */
static const char *const boot_why[] = {"", "PAS DE DISQUE", "PAS DE VOLUME XDVDFS SUR LE DISQUE",
                                       "PAS DE DEFAULT.XBE SUR LE DISQUE", "LE XBE EST REFUSE",
                                       "PAS ASSEZ DE MEMOIRE DANS LA MACHINE"};
static const char *const xbe_why[] = {"", "LECTURE", "PAS DE MARQUE XBEH", "EN-TETE", "AUCUNE CLE NE CONVIENT",
                                      "SECTION", "MEMOIRE", "APPELS DU NOYAU", "TROP DE SECTIONS OU DE BIBLIOTHEQUES"};

static void say_disc(void) {
    l_text("XBOX : DISQUE : ");
    l_text(disc.from_doc ? "DOCUMENT DE " : "ESSAI.ISO, ");
    l_dec(disc.bytes >> 20 ? (u32)(disc.bytes >> 20) : (u32)(disc.bytes >> 10));
    l_text(disc.bytes >> 20 ? " MO" : " KO");
    if (machine.disc.found) {
        if (machine.disc.base) {
            l_text(", IMAGE D'UN DISQUE ENTIER (PARTITION A ");
            l_hex((u32)machine.disc.base, 8);
            l_text(")");
        } else {
            l_text(", IMAGE XISO");
        }
    }
    l_end();
}

static void say_xbe(void) {
    const struct xbox_xbe *b = &machine.xbe;
    l_text("XBOX : XBE : TITRE ");
    l_hex(b->title_id, 8);
    l_text(b->kind == XBOX_XBE_RETAIL ? ", CLES DE DETAIL, " : b->kind == XBOX_XBE_DEBUG ? ", CLES DE DEVELOPPEMENT, "
           : b->kind == XBOX_XBE_BETA ? ", CLES BETA, " : ", CLES ?, ");
    l_dec(b->sections);
    l_text(" SECTIONS, ");
    l_dec(b->imports);
    l_text(" APPELS DU NOYAU RESOLUS");
    l_end();
    l_text("XBOX : XBE : BASE ");
    l_hex(b->base, 8);
    l_text(", IMAGE ");
    l_dec(b->image_bytes >> 10);
    l_text(" KO, ENTREE ");
    l_hex(b->entry, 8);
    l_text(", PILE ");
    l_dec(b->stack_bytes >> 10);
    l_text(" KO, ");
    l_dec(b->libraries);
    l_text(" BIBLIOTHEQUES");
    if (b->tls) l_text(", TLS");
    l_end();
}

/* Why the machine stopped, to the journal; the first line again on the last screen. */
static void say_end(char *screen, u32 room) {
    const struct xbox_end *e = &machine.end;
    l_text("XBOX : FIN : ");
    switch (e->reason) {
    case XBOX_END_RETURN:
        l_text("RETOUR AU TABLEAU DE BORD (HALRETURNTOFIRMWARE ");
        l_dec(e->code);
        l_text(")");
        break;
    case XBOX_END_FAULT:
        l_text("FAUTE ");
        l_hex(e->code, 2);
        l_text(" A L'ADRESSE ");
        l_hex(e->address, 8);
        l_text(", EIP ");
        l_hex(e->eip, 8);
        l_text(", FIL ");
        l_dec(e->thread);
        break;
    case XBOX_END_BUGCHECK:
        l_text("ARRET DU NOYAU (BUG CHECK ");
        l_hex(e->code, 8);
        l_text(")");
        break;
    case XBOX_END_THREADS:
        l_text("TOUS LES FILS ONT FINI");
        break;
    case XBOX_END_MISSING:
        l_text("FONCTION DU NOYAU INCONNUE APPELEE (");
        l_dec(e->code);
        l_text("), EIP ");
        l_hex(e->eip, 8);
        break;
    case XBOX_END_INT3:
        l_text("INT3 A EIP ");
        l_hex(e->eip, 8);
        break;
    default:
        l_text("RAISON ");
        l_dec(e->reason);
        break;
    }
    for (u32 i = 0; i + 1u < room && i < line_n; ++i) screen[i] = line[i];
    screen[line_n < room ? line_n : room - 1u] = 0;
    l_end();
    if (e->reason == XBOX_END_FAULT) {                  /* the instruction's bytes, when they are there */
        u8 bytes[8];
        if (mem_get(&machine, e->eip, bytes, sizeof(bytes))) {
            l_text("XBOX : OCTETS A EIP :");
            for (u32 i = 0; i < sizeof(bytes); ++i) {
                l_text(" ");
                l_hex(bytes[i], 2);
            }
            l_end();
        }
    }
}

/* ---------------------------------------------------------------- the program */
static u32 app(const struct xo_api *api) {
    struct xbox_host host;
    static char last_screen[LINE_MOST + 1u];
    u32 boot, frames = 0, start_ms, paced = 0, stuck_said = 0;
    u8 *ram, *pages_memory;
    xo = api;
    api->clear();
    api->color(XO_COLOR_TITLE);
    say("XBOX - EMULATEUR XBOX, PREMIERE ETAPE");
    api->color(XO_COLOR_WHITE);
    ram = api->memory_take(XBOX_RAM_BYTES);
    pages_memory = api->memory_take(XBOX_PAGE_TABLE_BYTES);
    pic.tiles[0] = api->memory_take(WIDEST * TILE_ROWS * 4u);
    pic.tiles[1] = api->memory_take(WIDEST * TILE_ROWS * 4u);
    disc.chunk[0] = api->memory_take(CHUNK * CHUNKS);
    if (!ram || !pages_memory || !pic.tiles[0] || !pic.tiles[1] || !disc.chunk[0]) {
        say("PAS ASSEZ DE MEMOIRE");
        say("B : QUITTER");
        wait_b();
        return 1;
    }
    for (u32 k = 1; k < CHUNKS; ++k) disc.chunk[k] = disc.chunk[0] + k * CHUNK;
    if (!disc_open()) {
        say("PAS DE DISQUE XBOX : DONNEZ UNE IMAGE XISO PAR L'ONGLET JEUX,");
        say("OU POSEZ ESSAI.ISO A COTE DU PROGRAMME.");
        say("B : QUITTER");
        wait_b();
        return 1;
    }
    host.self = 0;
    host.disc_read = disc_read;
    host.disc_bytes = disc.bytes;
    host.utc = utc_now;
    xbox_start(&machine, ram, (u32 *)(void *)pages_memory, &host);
    boot = xbox_boot(&machine);
    say_disc();
    if (boot != XBOX_BOOT_OK) {
        l_text("XBOX : DEMARRAGE IMPOSSIBLE : ");
        l_text(boot < sizeof(boot_why) / sizeof(boot_why[0]) ? boot_why[boot] : "?");
        if (boot == XBOX_BOOT_BAD_XBE) {
            l_text(" (");
            l_text(machine.xbe.error < sizeof(xbe_why) / sizeof(xbe_why[0]) ? xbe_why[machine.xbe.error] : "?");
            l_text(")");
        }
        l_end();
        say("B : QUITTER");
        wait_b();
        return 1;
    }
    say_xbe();
    pic.flags = api->version >= 19u ? XO_FILM_NOW : 0u;
    api->gfx_start(0);
    screen_text("XBOX : LE PROGRAMME N'A PAS ENCORE DONNE D'IMAGE", 0, 0);
    measures_start();
    start_ms = api->uptime_ms();
    for (;;) {
        u32 t0, spent, state, held, now_ms, due;
        if (quit_order()) break;
        held = pads();
        if ((held & (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) == (XO_PAD_BACK | XO_PAD_LB | XO_PAD_RB)) {
            if (really_leave()) break;
            start_ms = api->uptime_ms();                /* not caught up: counted from now */
            paced = 0;
            continue;
        }
        t0 = tic();
        state = xbox_run_frame(&machine);
        spent = tic() - t0;
        m.computed++;
        m.computing += spent;
        if (spent > m.longest) m.longest = spent;
        frames++;
        debug_follow();
        missing_follow();
        refusals_follow(api->uptime_ms());
        if (state == XBOX_ENDED) break;
        {
            u32 s = tic();
            show();
            m.showing += tic() - s;
        }
        if (state == XBOX_STUCK && !stuck_said) {
            say("XBOX : TOUS LES FILS ATTENDENT, RIEN NE LES REVEILLERA");
            stuck_said = 1;
        }
        measures_say(tic());
        /* 60 pictures a real second: slept when ahead; when behind, on without sleeping (far behind: from now). */
        paced++;
        due = start_ms + paced * 50u / 3u;
        now_ms = api->uptime_ms();
        if ((s32)(due - now_ms) > 0) {
            api->sleep_ms(due - now_ms > 100u ? 100u : due - now_ms);
        } else if ((s32)(now_ms - due) > 100) {
            start_ms = now_ms;
            paced = 0;
        }
        if (paced >= 3000000u) {                        /* (kept far from overflowing) */
            start_ms = now_ms;
            paced = 0;
        }
    }
    refused.said = 0;                                   /* what was refused since the last line, said now */
    refusals_follow(api->uptime_ms());
    if (machine.state == XBOX_ENDED) {
        say_end(last_screen, sizeof(last_screen));
        l_text("XBOX : ");
        l_dec(frames);
        l_text(" IMAGES CALCULEES, ");
        l_dec(pic.shown);
        l_text(" MONTREES, ");
        l_dec(machine.k.calls_total);
        l_text(" APPELS DU NOYAU");
        l_end();
        screen_text(last_screen, "B : QUITTER", 1);
        wait_b();
    }
    api->gfx_end();
    api->clear();
    return 0;
}
XO_APP(app);
