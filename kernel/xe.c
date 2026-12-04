#include "dvd.h"
#include "usb.h"
#include "xe.h"
#include "xe_inner.h"

/* The graphics chip's command processor (docs/3D.md).
 *
 * This file follows libxenon's drivers/xenos/xe.c function by function; the
 * name of the function followed is given above each one here. libxenon is
 * under a BSD licence (devkitxenon/LICENSE in its tree). Register numbers
 * and values are its own: they are not explained there either, and are
 * kept in the same order. Where libxenon stops the program (Xe_Fatal), this
 * code returns where it stopped; where libxenon waits without end, this
 * code gives up after a while.
 */
#define GPU 0xec800000u
#define RPTR_WRITEBACK 0x10000u
#define SCRATCH_WRITEBACK 0x10100u
#define WRITEBACK_BYTES 0x20000u
#define PRIMARY_WORDS (0x8000u / 4u)
#define SECONDARY_WORDS (0x400000u / 4u)
#define SECONDARY_GUARD (0x200000u / 4u)
#define PRIMARY_AT WRITEBACK_BYTES
#define SECONDARY_AT (WRITEBACK_BYTES + 0x10000u)
#define READY_MS 3000u
#define TRIP_MS 2000u

_Static_assert(SECONDARY_AT + SECONDARY_WORDS * 4u == XO_XE_MEMORY_BYTES, "the block holds the three pieces");

static struct {
    u8 *writeback, *primary, *secondary;
    u32 writeback_bus, primary_bus, secondary_bus;
    u32 primary_wptr, secondary_wptr, last_wptr;
    u32 frame, trips, on, settled, check;
    u32 starts;                                 /* Times the processor was started from nothing. */
} xe;

static u32 r32(u32 reg) { return xo_mmio_read32be(GPU + reg); }
static void w32(u32 reg, u32 value) { xo_mmio_write32be(GPU + reg, value); }

/* The chip reads its commands, and writes back, most significant byte first. */
static void store(u8 *at, u32 value) {
    at[0] = (u8)(value >> 24);
    at[1] = (u8)(value >> 16);
    at[2] = (u8)(value >> 8);
    at[3] = (u8)value;
}

static u32 load(const u8 *at) {
    return ((u32)at[0] << 24) | ((u32)at[1] << 16) | ((u32)at[2] << 8) | at[3];
}

/* rput32, rput32p. */
static void rput32(u32 value) { store(xe.secondary + xe.secondary_wptr++ * 4u, value); }

static void rput32p(u32 value) {
    store(xe.primary + xe.primary_wptr++ * 4u, value);
    if (xe.primary_wptr == PRIMARY_WORDS) xe.primary_wptr = 0;
}

/* Xe_pWriteReg: CP_PACKET0(reg, 0), then the value. */
static void write_reg(u32 reg, u32 value) {
    rput32(reg >> 2);
    rput32(value);
}

/* GENERATED-GINIT-BEGIN */
/* ---- generated from libxenon's xe.c by a script: do not edit by hand ----
 * The functions below are libxenon's own, renamed; every number in them
 * is as it stands there. (BSD licence, see the top of this file.) */
static u32 xy32(u32 x, u32 y) { return x | (y << 16); }

/* libxenon: Xe_pSetSurfaceClip. */
static void set_surface_clip(u32 offset_x, u32 offset_y, u32 sc_left, u32 sc_top, u32 sc_right, u32 sc_bottom)
{
    rput32(0x00022080);
        rput32(xy32(offset_x, offset_y));
        rput32(xy32(sc_left, sc_top));
        rput32(xy32(sc_right, sc_bottom));
}

/* libxenon: Xe_pGInit0. */
static void ginit0(void)
{
    rput32(0xc0003b00);
        rput32(0x00000300);

    rput32(0xc0192b00);
        rput32(0x00000000); rput32(0x00000018);
        rput32(0x00001003); rput32(0x00001200); rput32(0xc4000000); rput32(0x00001004);
        rput32(0x00001200); rput32(0xc2000000); rput32(0x00001005); rput32(0x10061200);
        rput32(0x22000000); rput32(0xc8000000); rput32(0x00000000); rput32(0x02000000);
        rput32(0xc800c000); rput32(0x00000000); rput32(0xc2000000); rput32(0xc888c03e);
        rput32(0x00000000); rput32(0xc2010100); rput32(0xc8000000); rput32(0x00000000);
        rput32(0x02000000); rput32(0x00000000); rput32(0x00000000); rput32(0x00000000);
    rput32(0xc00a2b00);
        rput32(0x00000001); rput32(0x00000009);

        rput32(0x00000000); rput32(0x1001c400); rput32(0x22000000); rput32(0xc80f8000);
        rput32(0x00000000); rput32(0xc2000000); rput32(0x00000000); rput32(0x00000000);
        rput32(0x00000000);

    rput32(0x00012180);
        rput32(0x1000000e); rput32(0x00000000);
    rput32(0x00022100);
        rput32(0x0000ffff); rput32(0x00000000); rput32(0x00000000);
    rput32(0x00022204);
        rput32(0x00010000); rput32(0x00010000); rput32(0x00000300);
    rput32(0x00002312);
        rput32(0x0000ffff);
    rput32(0x0000200d);
        rput32(0x00000000);
    rput32(0x00002200);
        rput32(0x00000000);
    rput32(0x00002203);
        rput32(0x00000000);
    rput32(0x00002208);
        rput32(0x00000004);
    rput32(0x00002104);
        rput32(0x00000000);
    rput32(0x00002280);
        rput32(0x00080008);
    rput32(0x00002302);
        rput32(0x00000004);
    set_surface_clip(0, 0, 0, 0, 16, 16);
}

/* libxenon: Xe_pGInit1. */
static void ginit1(u32 arg)
{
    rput32(0x000005c8);
        rput32(0x00020000);
    rput32(0x00078d00);
        rput32(arg | 1); rput32(arg | 1); rput32(arg | 1); rput32(arg | 1);
        rput32(arg | 1); rput32(arg | 1); rput32(arg | 1); rput32(arg | 1);
    rput32(0x00000d00);
        rput32(arg);
}

/* libxenon: Xe_pGInit2. */
static void ginit2(void)
{
    u32 i;
    for (i=0; i<24; ++i)
    {
        rput32(0xc0003600);
            rput32(0x00010081);
    }
}

/* libxenon: Xe_pGInit3. */
static void ginit3(void)
{
    rput32(0x000005c8);
        rput32(0x00020000);
    rput32(0x00000d04);
        rput32(0x00000000);
}

/* libxenon: Xe_pGInit4. */
static void ginit4(void) /* "init_0" */
{
    rput32(0x00000d02);  /* ? */
        rput32(0x00010800);
    rput32(0x00030a02);
        rput32(0xc0100000); rput32(0x07f00000); rput32(0xc0000000); rput32(0x00100000);

    ginit3();
}

/* libxenon: Xe_pGInit5. */
static void ginit5(void) /* "init_1" */
{
    rput32(0x00000d01);
        rput32(0x04000000);
    rput32(0xc0022100);
        rput32(0x00000081); rput32(0xffffffff); rput32(0x80010000);
    rput32(0xc0022100);
        rput32(0x00000082); rput32(0xffffffff); rput32(0x00000000);
    rput32(0x00000e42);
        rput32(0x00001f60);
    rput32(0x00000c85);
        rput32(0x00000003);
    rput32(0x0000057c);
        rput32(0x0badf00d);
    rput32(0x0000057b);
        rput32(0x00000000);
}

/* libxenon: Xe_pGInit6. */
static void ginit6(void)
{
    set_surface_clip(0, 0, 0, 0, 1024, 720);
    rput32(0x0002857e);
        rput32(0x00010017); rput32(0x00000000); rput32(0x03ff02cf);
    rput32(0x0002857e);
        rput32(0x00010017); rput32(0x00000004); rput32(0x03ff02cf);
}

/* libxenon: Xe_pGInit7. */
static void ginit7(void)
{
    rput32(0x000005c8);
        rput32(0x00020000);
    rput32(0x00000f01);
        rput32(0x0000200e);
}

/* libxenon: Xe_pGInit8. */
static void ginit8(void)
{
    set_surface_clip(0, 0, 0, 0, 1024, 720);
}

/* libxenon: Xe_pGInit9. */
static void ginit9(void)
{
    u32 i;
    rput32(0x0000057e);
        rput32(0x00010019);

    ginit0();

    for (i = 0x10; i <= 0x70; ++i)
        ginit1(0x00000000 | (i << 12) | ((0x80 - i) << 4));

    ginit2();
    rput32(0x0000057e);
        rput32(0x0001001a);

    ginit8();
}

/* libxenon: Xe_pGInit10. */
static void ginit10(void)
{
    set_surface_clip(0, 0, 0, 0, 1024, 720);

    rput32(0x0000057e);
        rput32(0x00010019);
    rput32(0xc0003b00);
        rput32(0x00000300);

    ginit7();

    ginit9();
}

/* libxenon: Xe_pGInit. */
static void ginit(void)
{
    rput32(0xc0114800);
        rput32(0x000003ff); rput32(0x00000000); rput32(0x00000000); rput32(0x00000000);
        rput32(0x00000080); rput32(0x00000100); rput32(0x00000180); rput32(0x00000200);
        rput32(0x00000280); rput32(0x00000300); rput32(0x00000380); rput32(0x00010800);
        rput32(0x00000007); rput32(0x00000000); rput32(0x00000000); rput32(0x00000000);
        rput32(0x00000000); rput32(0x00000000);

    ginit4();

    ginit5();
    ginit6();
    ginit10();
}

/* libxenon: Xe_pInvalidateGpuCache. */
static void invalidate_gpu_cache(u32 base, u32 size)
{
    rput32(0x00000a31);
        rput32(0x01000000);
    rput32(0x00010a2f);
        rput32(size); rput32(base);
    rput32(0xc0043c00);
        rput32(0x00000003); rput32(0x00000a31); rput32(0x00000000); rput32(0x80000000); rput32(0x00000008);
}

/* ---- end of the generated part ---- */
/* GENERATED-GINIT-END */

/* Xe_pWaitReady. 0 when ready. */
static u32 wait_ready(void) {
    for (u32 ms = 0; r32(0x1740) & 0x80000000u; ++ms) {
        if (ms >= READY_MS) return 1;
        xo_delay_ms(1);
    }
    return 0;
}

/* Xe_pResetRingbuffer, Xe_pSetupRingbuffer. */
static void setup_ringbuffer(u32 buffer_base, u32 size_in_l2qw) {
    w32(0x0704, r32(0x0704) | 0x80000000u);
    w32(0x017c, 0);
    w32(0x0714, 0);
    w32(0x0704, r32(0x0704) & ~0x80000000u);
    w32(0x0704, size_in_l2qw | 0x8020000u);
    w32(0x0700, buffer_base);
    w32(0x0718, 0x10);
}

/* Xe_pLoadUcodes. 0, or the number of the first word read back wrong, plus one. */
static u32 load_ucodes(void) {
    w32(0x117c, 0);
    xo_delay_ms(1);
    for (u32 i = 0; i < XO_XE_UCODE0_WORDS; ++i) w32(0x1180, xo_xe_ucode0[i]);
    w32(0x117c, 0);
    xo_delay_ms(1);
    for (u32 i = 0; i < XO_XE_UCODE0_WORDS; ++i) (void)r32(0x1180);
    w32(0x07e0, 0);
    for (u32 i = 0; i < XO_XE_UCODE1_WORDS; ++i) w32(0x07e8, xo_xe_ucode1[i]);
    w32(0x07e4, 0);
    for (u32 i = 0; i < XO_XE_UCODE1_WORDS; ++i)
        if (r32(0x07e8) != xo_xe_ucode1[i]) return i + 1u;
    return 0;
}

static u32 stop(struct xo_xe_report *report, u32 stage, u32 detail) {
    report->stage = stage;
    report->detail = detail;
    return stage;
}

/* Xe_pResetCP. */
static u32 reset_cp(struct xo_xe_report *report, u32 buffer_base, u32 size_in_l2qw) {
    w32(0x07d8, 0x1000FFFFu);
    xo_delay_ms(2);
    w32(0x00f0, 1);
    (void)r32(0x00f0);
    xo_delay_ms(1);
    w32(0x00f0, 0);
    xo_delay_ms(1);
    setup_ringbuffer(buffer_base, size_in_l2qw);
    if (wait_ready()) return stop(report, XO_XE_RESET_BUSY, r32(0x1740));
    u32 flags = r32(0x07d8);
    if (!(flags & 0x10000000u)) return stop(report, XO_XE_RESET_FLAG, flags);
    w32(0x07d8, 0xFFFF);
    xo_delay_ms(1);
    w32(0x3214, 7);
    w32(0x3294, 1);
    w32(0x3408, 0x800);
    if (wait_ready()) return stop(report, XO_XE_RESET_BUSY_AGAIN, r32(0x1740));
    u32 pointer = r32(0x0714);
    if (pointer) return stop(report, XO_XE_RESET_WRITE, pointer);
    pointer = r32(0x0710);
    if (pointer) return stop(report, XO_XE_RESET_READ, pointer);
    w32(0x07ec, 0x1A);
    return XO_XE_OK;
}

/* Xe_pSetup. */
static u32 setup(struct xo_xe_report *report, u32 buffer_base, u32 buffer_size) {
    if (wait_ready()) return stop(report, XO_XE_BUSY, r32(0x1740));
    w32(0x07d8, 0x1000FFFFu);
    setup_ringbuffer(buffer_base, buffer_size);
    u32 wrong = load_ucodes();
    if (wrong) return stop(report, XO_XE_UCODE, wrong - 1u);
    if (wait_ready()) return stop(report, XO_XE_BUSY_LOADED, r32(0x1740));
    w32(0x07d8, 0xFFFF);
    w32(0x07d0, 0xFFFF);
    w32(0x07f0, 0);
    w32(0x0774, 0);
    w32(0x0770, 0);
    w32(0x3214, 7);
    w32(0x3294, 1);
    w32(0x3408, 0x800);
    u32 code = reset_cp(report, buffer_base, buffer_size);
    if (code) return code;
    if (wait_ready()) return stop(report, XO_XE_SETUP_BUSY, r32(0x1740));
    return XO_XE_OK;
}

/* The two waits of Xe_pMasterInit on register 0x3c4c. 0 when it let go. */
static u32 wait_3c4c(void) {
    for (u32 ms = 0; r32(0x3c4c) & 0x80000000u; ++ms) {
        if (ms >= READY_MS) return 1;
        xo_delay_ms(1);
    }
    return 0;
}

/* Xe_pMasterInit. */
static u32 master_init(struct xo_xe_report *report, u32 buffer_base) {
    xe.check = report->check = r32(0x0e6c);     /* libxenon only remarks when 0xF00 is not all there. */
    u32 code = setup(report, buffer_base, 0xC);
    if (code) return code;
    w32(0x07d4, 0);
    w32(0x07d4, 1);
    w32(0x2054, 0x1E);
    w32(0x2154, 0x1E);
    w32(0x3c10, 0xD);
    w32(0x3c40, 0x17);
    w32(0x3c48, 0);
    if (wait_3c4c()) return stop(report, XO_XE_MASTER_FIRST, r32(0x3c4c));
    w32(0x3c40, 0x1017);
    w32(0x3c48, 0);
    if (wait_3c4c()) return stop(report, XO_XE_MASTER_SECOND, r32(0x3c4c));
    w32(0x87e4, 0x17);
    return XO_XE_OK;
}

/* Xe_pEnableWriteback. */
static void enable_writeback(u32 address, u32 blocksize) {
    u32 v = r32(0x0704);
    v &= ~0x8003F00u;
    w32(0x0704, v);
    w32(0x070c, address | 2u);
    w32(0x0704, v | (blocksize << 8));
}

/* Xe_pInvalidateGpuCache_Primary. */
static void invalidate_primary(u32 base, u32 size) {
    size += 0x1FFFu;
    size &= ~0x1FFFu;
    rput32p(0x00000a31);
    rput32p(0x01000000);
    rput32p(0x00010a2f);
    rput32p(size);
    rput32p(base);
    rput32p(0xc0043c00);
    rput32p(0x00000003);
    rput32p(0x00000a31);
    rput32p(0x00000000);
    rput32p(0x80000000);
    rput32p(0x00000008);
}

/* Xe_pRBKickSegment, Xe_pRBKick, Xe_pRBCommitPrimary. 0, or 1 when the
 * secondary buffer is full (nothing is handed over then). */
static u32 kick(void) {
    u32 base = xe.last_wptr, length = xe.secondary_wptr - xe.last_wptr;
    xo_dma_sync(xe.secondary + base * 4u, length * 4u);
    invalidate_primary(xe.secondary_bus + base * 4u, length * 4u + 0x1000u);
    rput32p(0xc0013f00);
    rput32p(xe.secondary_bus + base * 4u);
    rput32p(length);
    xe.secondary_wptr += (0u - xe.secondary_wptr) & 0x1Fu;     /* 128-byte align. */
    if (xe.secondary_wptr >= SECONDARY_WORDS) return 1;
    if (xe.secondary_wptr > SECONDARY_WORDS - SECONDARY_GUARD) xe.secondary_wptr = 0;
    xe.last_wptr = xe.secondary_wptr;
    for (u32 i = 0; i < 0x20u; ++i) rput32p(0x80000000);
    xo_dma_sync(xe.primary, PRIMARY_WORDS * 4u);
    w32(0x0714, xe.primary_wptr);
    return 0;
}

u32 xo_xe_on(void) { return xe.on; }

void xo_xe_forget(void) {
    xe.on = xe.trips = xe.settled = 0;
    xe.starts++;
}

u32 xo_xe_settled(void) { return xe.on && xe.settled; }

/* Xe_pDebugSync and Xe_Execute: a number goes through the commands into the
 * chip's scratch register, and the chip writes it back to memory. */
u32 xo_xe_trip(struct xo_xe_report *report) {
    struct xo_xe_report unused;
    if (!report) report = &unused;
    report->stage = report->detail = 0;
    report->check = xe.check;
    if (!xe.on) return stop(report, XO_XE_MEMORY, 0);
    write_reg(0x15e0, xe.frame);
    write_reg(0x1720, 0x20000);                 /* Xe_pBlockUntilIdle. */
    if (kick()) {
        xe.on = xe.settled = 0;
        return stop(report, XO_XE_GUARD, xe.secondary_wptr);
    }
    report->written = xe.primary_wptr;
    u32 seen = 0;
    for (u32 ms = 0;; ++ms) {
        xo_dma_sync(xe.writeback + SCRATCH_WRITEBACK, 4);
        seen = load(xe.writeback + SCRATCH_WRITEBACK);
        if (seen == xe.frame) break;
        if (ms >= TRIP_MS) {
            report->scratch = seen;
            xo_dma_sync(xe.writeback + RPTR_WRITEBACK, 4);
            report->read = load(xe.writeback + RPTR_WRITEBACK);
            xe.on = xe.settled = 0;             /* Nothing more is sent to a chip that did not answer. */
            return stop(report, XO_XE_SILENT, seen);
        }
        xo_delay_ms(1);
    }
    xo_dma_sync(xe.writeback + RPTR_WRITEBACK, 4);
    report->read = load(xe.writeback + RPTR_WRITEBACK);
    report->scratch = seen;
    report->trips = ++xe.trips;
    xe.frame++;
    return XO_XE_OK;
}

/* Xe_Init, as far as the write-back and its first three commands. What it
 * does next (Xe_pGInit, the cache) belongs to the next step. */
u32 xo_xe_start(u8 *memory, u32 bus, struct xo_xe_report *report) {
    struct xo_xe_report unused;
    if (!report) report = &unused;
    report->stage = report->detail = report->check = report->scratch = 0;
    report->read = report->written = report->trips = 0;
    if (xe.on) return xo_xe_trip(report);
    if (!memory || !bus || (bus % XO_XE_MEMORY_ALIGN) || bus > 0x20000000u - XO_XE_MEMORY_BYTES)
        return stop(report, XO_XE_MEMORY, bus);
    xe.writeback = memory;
    xe.primary = memory + PRIMARY_AT;
    xe.secondary = memory + SECONDARY_AT;
    xe.writeback_bus = bus;
    xe.primary_bus = bus + PRIMARY_AT;
    xe.secondary_bus = bus + SECONDARY_AT;
    xe.primary_wptr = xe.secondary_wptr = xe.last_wptr = 0;
    xe.trips = xe.settled = 0;
    xe.starts++;
    /* The round trips start at 1 and the place the chip writes to holds
     * something else: a chip that does nothing cannot be taken for one
     * that answered. (libxenon starts at 0, on memory it does not fill.) */
    xe.frame = 1;
    for (u32 i = 0; i < 0x200u; ++i) memory[RPTR_WRITEBACK + i] = 0xa5;
    xo_dma_sync(memory + RPTR_WRITEBACK, 0x200);

    u32 code = master_init(report, xe.primary_bus);
    if (code) return code;
    enable_writeback(xe.writeback_bus + RPTR_WRITEBACK, 6);
    xo_dma_sync(xe.writeback + RPTR_WRITEBACK, 4);
    write_reg(0x0774, xe.writeback_bus + SCRATCH_WRITEBACK);
    write_reg(0x0770, 0x20033);
    write_reg(0x15e0, 0x1234567);
    xe.on = 1;
    return xo_xe_trip(report);
}

/* The end of Xe_Init: the settings every drawing relies on (Xe_pGInit),
 * then the chip's cache of the whole memory is dropped
 * (Xe_pInvalidateGpuCache over 512 MiB). Nothing is drawn. They are handed
 * over in one batch with a round trip behind them: when the number comes
 * back, the chip went through all of it. Done once; asked again, only the
 * round trip. */
u32 xo_xe_settings(struct xo_xe_report *report) {
    struct xo_xe_report unused;
    if (!report) report = &unused;
    if (!xe.on) {
        report->stage = report->detail = 0;
        return stop(report, XO_XE_MEMORY, 0);
    }
    if (!xe.settled) {
        ginit();
        invalidate_gpu_cache(0, 0x20000000u);
    }
    u32 code = xo_xe_trip(report);
    if (!code) xe.settled = 1;
    return code;
}

/* ---- for kernel/xe_edram.c and kernel/xe_draw.c (include/xe_inner.h) ---- */
u32 xo_xe_read(u32 reg) { return r32(reg); }

void xo_xe_write(u32 reg, u32 value) { w32(reg, value); }

void xo_xe_put(u32 word) { rput32(word); }

u32 xo_xe_position(void) { return xe.secondary_wptr; }

u32 xo_xe_starts(void) { return xe.starts; }

u32 xo_xe_round_trip(void) {
    struct xo_xe_report report;
    return xo_xe_trip(&report);
}
