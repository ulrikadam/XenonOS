#include "sound.h"
#include "usb.h"                        /* Register, delay and DMA hooks. */

/* Audio controller at 0xea001600, programmed exactly like libxenon
 * drivers/xenon_sound/sound.c (commit 1334a0ff): a table of 32 descriptors,
 * each naming 2048 bytes of a 64 KiB ring; the driver fills descriptors and
 * tells the controller which one is the last valid. Samples are 16-bit
 * little-endian stereo at 48 kHz. Only volatile registers are written.
 */
#define SOUND_TABLE 0xea001600u
#define SOUND_POSITION 0xea001604u
#define SOUND_CONTROL 0xea001608u
#define SOUND_EXTRA 0xea00160cu
#define DESCRIPTORS 32u
#define FRAMES (XO_SOUND_GRANULE / 4u)
#define RATE 48000u
#define AHEAD (3u * XO_SOUND_GRANULE)   /* About 32 ms queued in the controller. */
#define FADE 64u                        /* Frames of fade in and out: no clicks. */

/* V1.80.0: their own sections, placed by arch/powerpc/kernel.ld at 0x600 into a page, as on every kernel whose
 * sound was heard (the table's address is part of the value that starts the sound, as libxenon makes it). */
#if defined(__powerpc__)
#define SOUND_PLACE(name) __attribute__((aligned(256), section(name)))
#else
#define SOUND_PLACE(name) __attribute__((aligned(256)))
#endif
u8 xo_sound_buffer[XO_SOUND_BUFFER_BYTES] SOUND_PLACE(".bss.sound_buffer");
u8 xo_sound_table[256] SOUND_PLACE(".bss.sound_table");

struct note { u32 step, frames, amplitude; };

static struct {
    u32 started, write;
    struct note queue[XO_SOUND_QUEUE];
    u32 head, count;
    u32 phase, done;                    /* Progress inside the current note. */
} snd;

static void put32(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

u32 xo_sound_start(void) {
    snd.started = snd.write = snd.head = snd.count = snd.phase = snd.done = 0;
    for (u32 i = 0; i < XO_SOUND_BUFFER_BYTES; ++i) xo_sound_buffer[i] = 0;
    xo_dma_sync(xo_sound_buffer, XO_SOUND_BUFFER_BYTES);
    u32 base = xo_bus_address(xo_sound_buffer);
    for (u32 i = 0; i < DESCRIPTORS; ++i) {
        put32(xo_sound_table + i * 8u, base + i * XO_SOUND_GRANULE);
        put32(xo_sound_table + i * 8u + 4u, 0x80000000u | XO_SOUND_GRANULE);
    }
    xo_dma_sync(xo_sound_table, sizeof(xo_sound_table));
    xo_mmio_write32le(SOUND_CONTROL, 0);
    xo_mmio_write32le(SOUND_CONTROL, 0x02000000u);
    xo_mmio_write32le(SOUND_TABLE, xo_bus_address(xo_sound_table));
    xo_mmio_write32le(SOUND_CONTROL, 0x1d08001cu);
    xo_mmio_write32le(SOUND_EXTRA, 0x1cu);
    snd.started = 1;
    return 0;
}

u32 xo_sound_position(void) { return xo_mmio_read32le(SOUND_POSITION); }

u32 xo_sound_note(u32 hz, u32 ms, u32 volume) {
    if (!snd.started || snd.count >= XO_SOUND_QUEUE || !ms || ms > 5000u) return 1;
    if (volume > 100u) volume = 100u;
    if (hz && hz < 20u) hz = 20u;
    if (hz > 12000u) hz = 12000u;
    struct note *n = &snd.queue[(snd.head + snd.count) % XO_SOUND_QUEUE];
    /* Phase step = hz * 2^32 / 48000 = hz * 89478.485. */
    n->step = hz * 89478u + hz * 485u / 1000u;
    n->frames = ms * (RATE / 1000u);
    n->amplitude = hz ? volume * 120u : 0;         /* 100 % = 12000 of 32767. */
    snd.count++;
    return 0;
}

void xo_sound_stop(void) {
    snd.count = snd.done = snd.phase = 0;
}

u32 xo_sound_busy(void) { return snd.started && snd.count; }

/* Bytes the controller still has to play, as computed by libxenon. */
static u32 unplayed(void) {
    u32 status = xo_mmio_read32le(SOUND_POSITION);
    u32 reading = status & 0x1fu, last = (status >> 8) & 0x1fu, left = status >> 16;
    return ((last - reading) & 0x1fu) * XO_SOUND_GRANULE + left;
}

/* Renders the next 512 frames of the note queue; silence once it is empty. */
static void render(u8 *out) {
    for (u32 i = 0; i < FRAMES; ++i) {
        u32 sample = 0;
        if (snd.count) {
            const struct note *n = &snd.queue[snd.head];
            u32 left = n->frames - snd.done;
            u32 ramp = snd.done < left ? snd.done : left;
            u32 level = ramp >= FADE ? n->amplitude : n->amplitude * ramp / FADE;
            sample = (snd.phase & 0x80000000u) ? (0u - level) & 0xffffu : level;
            snd.phase += n->step;
            if (++snd.done >= n->frames) {
                snd.head = (snd.head + 1u) % XO_SOUND_QUEUE;
                snd.count--;
                snd.done = snd.phase = 0;
            }
        }
        out[i * 4u] = out[i * 4u + 2u] = (u8)sample;                /* Left, right. */
        out[i * 4u + 1u] = out[i * 4u + 3u] = (u8)(sample >> 8);
    }
}

void xo_sound_pump(void) {
    if (!snd.started || !snd.count) return;         /* Idle: no register access. */
    u32 queued = unplayed();
    for (u32 pass = 0; pass < 2u && snd.count && queued < AHEAD; ++pass) {
        u8 *target = xo_sound_buffer + snd.write;
        render(target);
        xo_dma_sync(target, XO_SOUND_GRANULE);
        snd.write = (snd.write + XO_SOUND_GRANULE) % XO_SOUND_BUFFER_BYTES;
        /* The descriptor just filled becomes the last valid one, then play. */
        xo_mmio_write32le(SOUND_POSITION, (((snd.write / XO_SOUND_GRANULE) - 1u) & 0x1fu) << 8);
        xo_mmio_write32le(SOUND_CONTROL, xo_mmio_read32le(SOUND_TABLE) | 0x01000000u);
        queued += XO_SOUND_GRANULE;
    }
}

u32 xo_sound_unplayed(void) { return snd.started ? unplayed() : 0; }

u32 xo_sound_room(void) {
    if (!snd.started) return 0;
    u32 queued = unplayed();
    /* Four blocks are always left free: the reader must never be caught up. */
    if (queued + 5u * XO_SOUND_GRANULE > XO_SOUND_BUFFER_BYTES) return 0;
    return (XO_SOUND_BUFFER_BYTES - queued) / XO_SOUND_GRANULE - 4u;
}

u32 xo_sound_pcm(const u8 *block) {
    if (!snd.started || !block || !xo_sound_room()) return 1;
    u8 *target = xo_sound_buffer + snd.write;
    for (u32 i = 0; i < XO_SOUND_GRANULE; ++i) target[i] = block[i];
    xo_dma_sync(target, XO_SOUND_GRANULE);
    snd.write = (snd.write + XO_SOUND_GRANULE) % XO_SOUND_BUFFER_BYTES;
    xo_mmio_write32le(SOUND_POSITION, (((snd.write / XO_SOUND_GRANULE) - 1u) & 0x1fu) << 8);
    xo_mmio_write32le(SOUND_CONTROL, xo_mmio_read32le(SOUND_TABLE) | 0x01000000u);
    return 0;
}
