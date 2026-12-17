#include "xenonos.h"
#include "usb.h"
#include "fat.h"
#include "elfload.h"
#include "ticker.h"
#include "video.h"
#include "logo.h"
#include "xenos_init.h"
#include "dvd.h"                    /* Only for xo_mmio_read32be and xo_mmio_write32be: no drive here. */

/* M118 (the user's decision, 4 December 2026, "Oui, écris M118"):
 * XenonOS's own small loader, step 3 of starting without XeLL
 * (docs/DEMARRAGE-SANS-XELL.md). Linked at 0x01000000, clear of the
 * kernel's window; entered as XeLL enters a program (arch/powerpc/
 * loader_start.S): thread 0 here, threads 1 to 5 held at entry + 0x60.
 *
 * It starts the USB controllers with the kernel's own code (kernel/usb.c,
 * kernel/ehci.c), waits for the key, reads NOYAU.ELF at its root with the
 * kernel's FAT reader (kernel/fat.c), checks and places it (loader/
 * elfload.c), stops the USB controllers as libxenon's usb_shutdown does
 * (drivers/usb/usbmain.c), makes the copied code visible to the
 * processor, and lets the six threads go as XeLL does. It touches neither
 * the hard disk, the drive, the network nor the flash. On any failure it
 * stops where it is: loader_stage says where.
 *
 * M123 (the user's decision, 5 December 2026, "Oui, écris M123"): first
 * the screen, as XenonOS prepares it (M117, M111, M119) when it is not
 * ready yet: XeLL's three settings of the system controller, then
 * libxenon's xenos_init (kernel/xenos_init.c, its messages to the
 * controller behind their gate). A screen already as libxenon leaves it
 * (XeLL's) is kept. Then the logo, "CHARGEMENT" and a bar of four steps
 * (kernel/logo.c). Without a screen, nothing is drawn: the kernel
 * prepares it, as before M123. */

/* What kernel/usb.c asks of its kernel: no screen here. */
void xo_console_color(u32 palette_index) { (void)palette_index; }
void xo_console_putc(char c) { (void)c; }
void xo_console_puts(const char *text) { (void)text; }
void xo_console_hex(u32 value) { (void)value; }
void xo_console_dec(u32 value) { (void)value; }

static u32 timebase_low(void) {
    u32 value;
    __asm__ volatile("mftb %0" : "=r"(value));
    if (!value) __asm__ volatile("mftb %0" : "=r"(value));
    return value;
}

/* As kernel/main.c: bounded, a stopped time base cannot hang it. */
void xo_delay_ms(u32 milliseconds) {
    u32 start = timebase_low();
    u32 ticks = milliseconds * (XO_TIMEBASE_HZ / 1000u);
    for (u32 spins = 0; spins < milliseconds * 400000u + 1000u; ++spins)
        if (timebase_low() - start >= ticks) return;
}

u32 xo_bus_address(const void *memory) { return (u32)memory; }

void xo_dma_flush_lines(u32 address, u32 bytes);

void xo_dma_sync(const void *memory, u32 bytes) {
    u32 start = (u32)memory & ~127u;
    xo_dma_flush_lines(start, (((u32)memory + bytes + 127u) & ~127u) - start);
}

void loader_jump(u32 entry);                    /* arch/powerpc/loader_start.S */
void loader_sync_code(u32 address, u32 bytes);
void loader_main(void);

volatile u32 loader_stage;                      /* Where it is, or where it stopped. */

#define LOADER_STEPS 4u
#define SCREEN_REGISTERS 0xec806100u            /* The ten the kernel's entry reads (video_capture.S). */

static struct xo_video_config screen;
static struct xo_xenos_report screen_report;
static u32 screen_on;

static u32 cpu_version(void) {
    u32 pvr;
    __asm__ volatile("mfpvr %0" : "=r"(pvr));
    return pvr;
}

static void screen_read(struct xo_video_snapshot *s) {
    s->enable = xo_mmio_read32be(SCREEN_REGISTERS + 0x00u);
    s->control = xo_mmio_read32be(SCREEN_REGISTERS + 0x04u);
    s->base = xo_mmio_read32be(SCREEN_REGISTERS + 0x10u);
    s->pitch = xo_mmio_read32be(SCREEN_REGISTERS + 0x20u);
    s->offset_x = xo_mmio_read32be(SCREEN_REGISTERS + 0x24u);
    s->offset_y = xo_mmio_read32be(SCREEN_REGISTERS + 0x28u);
    s->start_x = xo_mmio_read32be(SCREEN_REGISTERS + 0x2cu);
    s->start_y = xo_mmio_read32be(SCREEN_REGISTERS + 0x30u);
    s->width = xo_mmio_read32be(SCREEN_REGISTERS + 0x34u);
    s->height = xo_mmio_read32be(SCREEN_REGISTERS + 0x38u);
}

static void screen_step(u32 done) {
    if (!screen_on) return;
    if (xo_boot_screen(&screen, (volatile u32 *)screen.base, done, LOADER_STEPS, done == 0u, "")) {
        screen_on = 0;
        return;
    }
    xo_flush_framebuffer(screen.base, screen.bytes);
    if (done == LOADER_STEPS) {                 /* V1.81.0: the whole filament shown: the kernel goes on from it. */
        volatile u32 *mark = (volatile u32 *)XO_BOOT_MARK_BASE;
        mark[1] = screen.width;
        mark[2] = screen.height;
        mark[0] = XO_BOOT_MARK_MAGIC;
        __asm__ volatile("sync" ::: "memory");
    }
}

static void screen_start(void) {
    struct xo_video_snapshot s;
    screen_read(&s);
    struct xo_survey *survey = (struct xo_survey *)XO_SURVEY_BASE;
    survey->magic = 0;                          /* V1.11.0: no survey unless one is made now. */
    *(volatile u32 *)XO_BOOT_MARK_BASE = 0;     /* V1.81.0: nor a mark of the filament. */
    if (xo_video_validate(&s, &screen)) {
        xo_mmio_write32be(0xea00106cu, 0x01000000u);    /* XeLL's "irqs preinit", M117: before the screen. */
        xo_mmio_write32be(0xea001064u, 0x00000010u);
        xo_mmio_write32be(0xea00105cu, 0x0c000000u);
        xo_xenos_survey(survey, (const u32 *)&s);       /* V1.11.0: the screen as it came, read before it is set. */
        u32 code = xo_xenos_trial(cpu_version(), &screen_report);
        if (code != XO_XENOS_OK && code != XO_XENOS_TROUBLE && code != XO_XENOS_FAILED) return;
        screen_read(&s);
        if (xo_video_validate(&s, &screen)) return;
    }
    screen_on = 1;
    screen_step(0);
}

static struct xo_fat volume;
static struct xo_fat_entry listed[16];
static u8 head[4096];
static struct xo_elf_plan plan;
static u32 file_first, file_size;

static u32 read_file(void *context, u32 offset, u8 *out, u32 bytes) {
    u32 done = 0;
    (void)context;
    if (xo_fat_read(&volume, file_first, file_size, offset, out, bytes, &done)) return 0;
    return done;
}

/* Real mode: the kernel's window is RAM where it lies. */
static u8 *place(u32 address, u32 bytes) {
    (void)bytes;
    return (u8 *)address;
}

static u32 upper(u32 c) { return c >= 'a' && c <= 'z' ? c - 32u : c; }

static u32 is_kernel(const char *name) {
    static const char wanted[] = "NOYAU.ELF";
    for (u32 i = 0; i < sizeof(wanted); ++i)
        if (upper((u8)name[i]) != (u8)wanted[i]) return 0;
    return 1;
}

static void stop(u32 stage) {
    loader_stage = 0x100u | stage;
    for (;;) {}
}

/* libxenon's usb_shutdown, in its order: the two EHCI controllers'
 * interrupts off and halted, then the two OHCI controllers'. */
static void usb_quiet(void) {
    xo_mmio_write32le(0xea003028u, 0);
    xo_mmio_write32le(0xea005028u, 0);
    xo_mmio_write32le(0xea003020u, 0);
    xo_mmio_write32le(0xea005020u, 0);
    xo_mmio_write32le(0xea002014u, 1u << 31);
    xo_mmio_write32le(0xea004014u, 1u << 31);
    xo_mmio_write32le(0xea002004u, 0);
    (void)xo_mmio_read32le(0xea002004u);
    xo_mmio_write32le(0xea004004u, 0);
    (void)xo_mmio_read32le(0xea004004u);
}

void loader_main(void) {
    screen_start();                             /* M123 */
    loader_stage = 1;
    if (!xo_usb_start()) stop(1);
    /* The key, as the kernel finds it: polled until it answers, 10 s at most. */
    for (u32 waited = 0; !xo_usb_storage_blocks() && waited < 10000u; waited += 10u) {
        xo_usb_poll();
        xo_delay_ms(10);
    }
    loader_stage = 2;
    if (!xo_usb_storage_blocks() || xo_fat_mount(&volume, xo_usb_storage_read)) stop(2);
    screen_step(1);
    loader_stage = 3;
    file_size = 0;
    for (u32 skip = 0, more = 1; more && !file_size && skip < 4096u; skip += 16u) {
        u32 count = 0;
        if (xo_fat_list(&volume, 0, skip, listed, 16u, &count, &more)) stop(3);
        for (u32 i = 0; i < count && !file_size; ++i) {
            if (!listed[i].directory && is_kernel(listed[i].name)) {
                file_first = listed[i].cluster;
                file_size = listed[i].size;
            }
        }
    }
    if (!file_size) stop(3);
    screen_step(2);
    loader_stage = 4;
    u32 got = read_file(0, 0, head, file_size < sizeof(head) ? file_size : sizeof(head));
    if (xo_elf_plan(head, got, file_size, &plan)) stop(4);
    loader_stage = 5;
    if (xo_elf_load(&plan, read_file, 0, place)) stop(5);
    for (u32 i = 0; i < plan.count; ++i) loader_sync_code(plan.segment[i].address, plan.segment[i].memory);
    screen_step(3);
    loader_stage = 6;
    usb_quiet();
    screen_step(4);
    loader_stage = 7;
    loader_jump(plan.entry);
}
