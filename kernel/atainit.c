#include "atainit.h"
#include "dvd.h"                        /* Byte-wide register accessors. */
#include "usb.h"

/* M114 (the user's decision, 4 December 2026, "Oui, écris M114"): the hard
 * disk's and the drive's controllers prepared by XenonOS itself, step 2 of
 * starting without XeLL (docs/DEMARRAGE-SANS-XELL.md). The order and the
 * values are those of libxenon's xenon_ata_init and xenon_atapi_init
 * (drivers/diskio/ata.c, commit 1334a0ff), which XeLL runs at every
 * power-on. That file is GRUB's code, under the GPL version 3 or later:
 * it is FOLLOWED here, step by step, never copied (XenonOS is GPL-2.0).
 *
 * For each controller: two configuration words and the four low bits of
 * its control word, a pause; then xenon_ata_init1: IDENTIFY DEVICE (EC); a
 * packet device refuses it and is asked INQUIRY (packet 12) instead;
 * whether a device answers on the port; then the controller's reset (the
 * device control register: 6, then 2). Nothing is read from or written to
 * the disk's or a disc's contents; no command that configures, formats or
 * locks; never a key. A wait libxenon would make without end ends after
 * WAIT_MOST readings of the state, counted. Started by a button and, since
 * M119 (the user's decision), once at power-on before the disk's service
 * starts (kernel/main.c, ata_prepare). */
#define REG_DATA 0u
#define REG_ERROR 1u
#define REG_FEATURES 1u
#define REG_SECTORS 2u
#define REG_LBALOW 3u
#define REG_LBAMID 4u
#define REG_LBAHIGH 5u
#define REG_DISK 6u
#define REG_CMD 7u
#define REG_STATUS 7u
#define REG2_CONTROL 0u
#define CMD_IDENTIFY 0xecu
#define CMD_PACKET 0xa0u
#define WAIT_MOST 200000u

static const struct {
    u32 io, io2, config, settle_ms;
} places[2] = {
    {0xea001300u, 0xea001320u, 0xd0110000u, 1000u},     /* xenon_ata_init: the hard disk. */
    {0xea001200u, 0xea001220u, 0xd0108000u, 200u},      /* xenon_atapi_init: the drive. */
};

static u32 which, cut;

static u32 get(u32 r) { return xo_mmio_read8(places[which].io + r); }
static void set(u32 r, u32 v) { xo_mmio_write8(places[which].io + r, v); }
static u32 get2(u32 r) { return xo_mmio_read8(places[which].io2 + r); }
static void set2(u32 r, u32 v) { xo_mmio_write8(places[which].io2 + r, v); }

/* libxenon's waits: until (state & mask) == want. */
static void wait_state(u32 mask, u32 want) {
    for (u32 n = 0; n < WAIT_MOST; ++n)
        if ((get(REG_STATUS) & mask) == want) return;
    cut++;
}

/* xenon_ata_pio_read: the error, or 0 once the words are read. */
static u32 pio_read(u32 *out, u32 bytes) {
    if (get(REG_STATUS) & 1u) return get(REG_ERROR);
    wait_state(0x08u, 0x08u);
    for (u32 i = 0; i < bytes / 4u; ++i) out[i] = xo_mmio_read32be(places[which].io + REG_DATA);
    if (get(REG_STATUS) & 1u) return get(REG_ERROR);
    return 0;
}

/* xenon_ata_pio_write. */
static u32 pio_write(const u32 *words, u32 bytes) {
    wait_state(0x08u, 0x08u);
    for (u32 i = 0; i < bytes / 4u; ++i) xo_mmio_write32be(places[which].io + REG_DATA, words[i]);
    if (get(REG_STATUS) & 1u) return get(REG_ERROR);
    return 0;
}

/* xenon_ata_identify, and xenon_atapi_inquiry_model when the device
 * refuses it (ABRT). Nothing of what is read is kept: the disk's serial
 * number is in it. */
static u32 identity[128];

static u32 identify(struct xo_ata_report *out) {
    static const u32 inquiry[3] = {0x12000000u, 0x24c00000u, 0x00000000u};     /* 12 00 00 00 24 C0, then zeros. */
    wait_state(0x80u, 0x00u);
    set(REG_DISK, 0xe0u);
    set(REG_CMD, CMD_IDENTIFY);
    wait_state(0xc0u, 0x40u);
    u32 error = pio_read(identity, 512u);
    out->identify_error = error;
    if (error & 4u) {
        set(REG_DISK, 0);
        set(REG_FEATURES, 0);
        set(REG_SECTORS, 0);
        set(REG_LBAHIGH, 0xffu);
        set(REG_LBAMID, 0xffu);
        set(REG_CMD, CMD_PACKET);
        wait_state(0xc0u, 0x40u);
        pio_write(inquiry, 12u);
        wait_state(0xc0u, 0x40u);
        u32 failed = pio_read(identity, 0x24u);
        for (u32 i = 0; i < 128u; ++i) identity[i] = 0;
        return failed ? XO_ATA_NONE : XO_ATA_PACKET;
    }
    for (u32 i = 0; i < 128u; ++i) identity[i] = 0;
    return error ? XO_ATA_NONE : XO_ATA_DISK;
}

u32 xo_ata_prepare(u32 device, struct xo_ata_report *out) {
    struct xo_ata_report none;
    if (!out) out = &none;
    which = device ? 1u : 0u;
    cut = 0;
    out->code = out->kind = out->identify_error = out->cut = 0;
    /* 1. "preinit (start from scratch)": two configuration words, the
     * control word's low bits, a pause. */
    xo_mmio_write32le(places[which].config + 0x60u, 0x00112400u);
    xo_mmio_write32le(places[which].config + 0x80u, 0x407231beu);
    xo_mmio_write32le(places[which].io + 0x18u, xo_mmio_read32le(places[which].io + 0x18u) & 0xfffffff0u);
    xo_delay_ms(places[which].settle_ms);
    /* 2. xenon_ata_init1: who is there (its answer is not a condition). */
    out->kind = identify(out);
    /* 3. Is a device on the port? */
    set(REG_DISK, 0);
    xo_delay_ms(50);
    set(REG_LBALOW, 0x5au);
    xo_delay_ms(50);
    if (get(REG_LBALOW) != 0x5au) {
        out->code = XO_ATA_ABSENT;
        out->cut = cut;
        return out->code;
    }
    /* 4. The controller's reset, then its state read as libxenon reads it. */
    set2(REG2_CONTROL, 6u);
    xo_delay_ms(50);
    set2(REG2_CONTROL, 2u);
    for (u32 i = 0; i < 4u; ++i) (void)get2(REG2_CONTROL);
    set(REG_DISK, 0);
    for (u32 i = 0; i < 4u; ++i) (void)get2(REG2_CONTROL);
    out->cut = cut;
    out->code = cut ? XO_ATA_TROUBLE : XO_ATA_OK;
    return out->code;
}
