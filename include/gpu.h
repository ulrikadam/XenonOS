#ifndef XENONOS_GPU_H
#define XENONOS_GPU_H
#include "xenonos.h"

/* The graphics chip (docs/PUCE-GRAPHIQUE.md). Five registers are read,
 * those libxenon's xe.c reads itself: where the image shown is and how
 * large (0x6110, 0x6120, 0x6134, 0x6138), and whether the screen is
 * between two images (0x6534, bit 0x1000, Xe_IsVBlank). One function
 * writes, xo_gpu_show, and only the first four of them. */
struct xo_gpu_screen {
    u32 surface;                        /* Address of the image shown. */
    u32 pitch;                          /* Points in a line of memory. */
    u32 width, height;
};
void xo_gpu_screen(struct xo_gpu_screen *out);

/* Tells the chip which image to show: the four registers above, written
 * in the order and with the meaning of libxenon's Xe_SetFrameBufferSurface.
 * The image must be laid out as the one XeLL set up. Returns the address
 * the chip reads back, or 0xffffffff, writing nothing, when the request
 * makes no sense (no size, or an image that leaves the 512 MiB). The
 * user's express decision was given for this write on 2026-11-30. */
u32 xo_gpu_show(const struct xo_gpu_screen *screen);

/* 1 while the screen is between two images (vertical blank). */
u32 xo_gpu_in_blank(void);

/* Waits until the screen is between two images: at once when it already
 * is, else until the blank begins. `clock` gives the time in ticks; 0 is
 * returned when `limit` ticks went by without a blank (a signal that does
 * not move), 1 otherwise. Only reads the chip. */
u32 xo_gpu_wait_blank(u32 (*clock)(void), u32 limit);

/* Counting the images: fed with what xo_gpu_in_blank said and the time it
 * was asked, in ticks of any clock that wraps on 32 bits. */
struct xo_gpu_count {
    u32 samples, blanks;                /* Readings; times a blank began. */
    u32 was_blank, last_time;
    u32 first_edge, last_edge;          /* When the first and the last blank began. */
    u32 started, blank_ticks;           /* Ticks spent in blank since the start. */
};
void xo_gpu_count_start(struct xo_gpu_count *count, u32 blank, u32 now);
void xo_gpu_count_sample(struct xo_gpu_count *count, u32 blank, u32 now);
/* Images a second in tenths (599 for 59.9), 0 when fewer than two blanks
 * were seen; and the share of the time spent in blank, in thousandths. */
u32 xo_gpu_count_rate(const struct xo_gpu_count *count, u32 ticks_per_second);
u32 xo_gpu_count_blank_share(const struct xo_gpu_count *count);

/* V1.9.0: the screen's blank interrupting (R500's 0x6540, bit 0) or not
 * (0, Linux's value), and acknowledged (0x10 in 0x6534). */
void xo_gpu_blank_irq(u32 on);
/* V1.9.1: 0x6534 whole, read only (bit 0 occurred, 12 in the blank, 16 the interrupt raised). */
u32 xo_gpu_blank_status(void);
void xo_gpu_blank_ack(void);

#endif
