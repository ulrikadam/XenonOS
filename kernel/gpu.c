#include "dvd.h"
#include "gpu.h"

/* The graphics chip. Registers at 0xec800000, big-endian, as libxenon
 * uses them (drivers/xenos/xe.c: r32(0x6110), r32(0x6120), r32(0x6134),
 * r32(0x6138), and Xe_IsVBlank: r32(0x6534) & 0x1000). No other register
 * is read. Four are written, by xo_gpu_show alone, as
 * Xe_SetFrameBufferSurface writes them. */
#define GPU_BASE 0xec800000u
#define GPU_SURFACE 0x6110u
#define GPU_PITCH 0x6120u
#define GPU_WIDTH 0x6134u
#define GPU_HEIGHT 0x6138u
#define GPU_BLANK_STATUS 0x6534u
#define GPU_IN_BLANK 0x1000u
/* V1.9.0 (the user's decision of 5 December 2026): the blank's interrupt.
 * Linux names 0x6540 R500_DxMODE_INT_MASK and writes 0 there when the chip
 * interrupts (arch/powerpc/platforms/xenon/interrupt.c, Free60's 7.3); the
 * public R5xx registers, as Linux's radeon driver uses them (rs600d.h):
 * bit 0 of 0x6540 allows the first screen's blank to interrupt, 0x10
 * written to 0x6534 acknowledges it. */
#define GPU_INT_MASK 0x6540u
#define GPU_BLANK_INT 0x1u
#define GPU_BLANK_ACK 0x10u

void xo_gpu_screen(struct xo_gpu_screen *out) {
    if (!out) return;
    out->surface = xo_mmio_read32be(GPU_BASE + GPU_SURFACE);
    out->pitch = xo_mmio_read32be(GPU_BASE + GPU_PITCH);
    out->width = xo_mmio_read32be(GPU_BASE + GPU_WIDTH);
    out->height = xo_mmio_read32be(GPU_BASE + GPU_HEIGHT);
}

u32 xo_gpu_show(const struct xo_gpu_screen *screen) {
    if (!screen || !screen->width || !screen->height || screen->pitch < screen->width) return 0xffffffffu;
    if (screen->pitch > 0x4000u || screen->height > 0x4000u) return 0xffffffffu;
    u32 bytes = screen->pitch * screen->height * 4u;
    if (screen->surface >= 0x20000000u || bytes > 0x20000000u - screen->surface) return 0xffffffffu;
    xo_mmio_write32be(GPU_BASE + GPU_SURFACE, screen->surface);
    xo_mmio_write32be(GPU_BASE + GPU_PITCH, screen->pitch);
    xo_mmio_write32be(GPU_BASE + GPU_WIDTH, screen->width);
    xo_mmio_write32be(GPU_BASE + GPU_HEIGHT, screen->height);
    return xo_mmio_read32be(GPU_BASE + GPU_SURFACE);
}

u32 xo_gpu_in_blank(void) {
    return (xo_mmio_read32be(GPU_BASE + GPU_BLANK_STATUS) & GPU_IN_BLANK) ? 1u : 0u;
}

u32 xo_gpu_wait_blank(u32 (*clock)(void), u32 limit) {
    if (!clock) return 0;
    u32 start = clock();
    if (xo_gpu_in_blank()) return 1;
    while (clock() - start < limit)
        if (xo_gpu_in_blank()) return 1;
    return 0;
}

void xo_gpu_count_start(struct xo_gpu_count *count, u32 blank, u32 now) {
    if (!count) return;
    count->samples = count->blanks = 0;
    count->was_blank = blank ? 1u : 0u;
    count->last_time = count->started = now;
    count->first_edge = count->last_edge = 0;
    count->blank_ticks = 0;
}

void xo_gpu_count_sample(struct xo_gpu_count *count, u32 blank, u32 now) {
    if (!count) return;
    blank = blank ? 1u : 0u;
    count->samples++;
    /* Unsigned differences: the clock may wrap between two readings. */
    if (count->was_blank) count->blank_ticks += now - count->last_time;
    if (blank && !count->was_blank) {
        if (!count->blanks) count->first_edge = now;
        count->last_edge = now;
        count->blanks++;
    }
    count->was_blank = blank;
    count->last_time = now;
}

u32 xo_gpu_count_rate(const struct xo_gpu_count *count, u32 ticks_per_second) {
    if (!count || count->blanks < 2u) return 0;
    u32 span = count->last_edge - count->first_edge, images = count->blanks - 1u;
    if (!span || ticks_per_second > 0xffffffffu / 10u) return 0;
    /* images / (span / ticks_per_second), in tenths, rounded: the span is
     * divided first so that nothing overflows 32 bits. */
    u32 period = span / images;
    if (!period) return 0;
    return (ticks_per_second * 10u + period / 2u) / period;
}

u32 xo_gpu_count_blank_share(const struct xo_gpu_count *count) {
    if (!count) return 0;
    u32 total = count->last_time - count->started;
    if (total < 1000u) return 0;
    return count->blank_ticks / (total / 1000u);
}

/* V1.9.1: the whole register, read only (bit 0 a blank occurred, bit 12 in
 * the blank, bit 16 its interrupt raised: rs600d.h). */
u32 xo_gpu_blank_status(void) { return xo_mmio_read32be(GPU_BASE + GPU_BLANK_STATUS); }

void xo_gpu_blank_irq(u32 on) { xo_mmio_write32be(GPU_BASE + GPU_INT_MASK, on ? GPU_BLANK_INT : 0); }
void xo_gpu_blank_ack(void) { xo_mmio_write32be(GPU_BASE + GPU_BLANK_STATUS, GPU_BLANK_ACK); }
