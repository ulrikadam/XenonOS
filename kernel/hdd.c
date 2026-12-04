#include "hdd.h"
#include "dvd.h"                        /* Byte-wide register accessors. */
#include "fatx.h"                       /* Where the data partition starts. */
#include "usb.h"

/* The console's internal hard disk: an ATA device behind the controller at
 * 0xea001300, used as libxenon drivers/diskio/ata.c uses it. XeLL has
 * already set the controller up; it is taken as it is.
 *
 * Three commands exist in this file: IDENTIFY DEVICE (EC), READ SECTORS
 * EXT (24) and, since M88 (the user's decision, step 2 of the writing
 * series, docs/DISQUE-DUR.md), WRITE SECTORS EXT (34). Since M94 (the
 * user's decision) READ and WRITE SECTORS EXT may carry up to MANY_MOST
 * sectors, as libxenon's xenon_ata_read_sectors and xenon_ata_write_sectors
 * do: the disk asks for each sector in turn. Writing has two
 * locks of its own: the gate (xo_hdd_write_gate), opened by the kernel
 * only for the one operation confirmed on screen, and the bounds of the
 * data partition. There is no security, password, format or settings
 * command, and nothing here can be turned into one by a wrong argument:
 * each command byte is a constant. The disk's serial number is never
 * copied out of the identification. Every wait is bounded.
 */
#define BASE 0xea001300u
#define DATA (BASE + 0u)
#define ERROR (BASE + 1u)
#define COUNT (BASE + 2u)
#define LOW (BASE + 3u)
#define MIDDLE (BASE + 4u)
#define HIGH (BASE + 5u)
#define DEVICE (BASE + 6u)
#define COMMAND (BASE + 7u)
#define STATUS (BASE + 7u)

#define BUSY 0x80u
#define READY 0x40u
#define REQUEST 0x08u
#define FAILED 0x01u
#define FAULT 0x20u                     /* Device fault: the write did not happen. */
#define MANY_MOST 32u                   /* Sectors a command at most (M94): a cluster of the data partition. */

static struct xo_hdd_report last;
/* Commands given to the disk since power-on (M86): the continuous service
 * compares them with the disk's requests. */
static u32 commands;

/* M93: the state is read SPINS times before the first pause of a
 * millisecond (2000 until M92: the console's copies went at some 310 Ko/s,
 * about 0.75 ms a command), and the waits are counted for the journal:
 * how many, how many states read, how many pauses. */
#define SPINS 20000u
static u32 waits, spun, pauses;

static u32 wait(u32 mask, u32 value, u32 limit_ms) {
    ++waits;
    for (u32 spins = 0; spins < SPINS; ++spins) {
        if ((xo_mmio_read8(STATUS) & mask) == value) {
            spun += spins + 1u;
            return 0;
        }
    }
    spun += SPINS;
    for (u32 ms = 0; ms < limit_ms; ++ms) {
        ++pauses;
        xo_delay_ms(1);
        if ((xo_mmio_read8(STATUS) & mask) == value) return 0;
    }
    last.status = xo_mmio_read8(STATUS);
    return 1;
}

/* The 512 bytes that follow a command. A disk that was asleep may need
 * several seconds to spin up. */
static u32 take(u8 *out) {
    if (wait(BUSY | READY, READY, 10000)) return XO_HDD_TIMEOUT;
    if (xo_mmio_read8(STATUS) & FAILED) {
        last.error = xo_mmio_read8(ERROR);
        return XO_HDD_REFUSED;
    }
    if (wait(BUSY | REQUEST, REQUEST, 10000)) return XO_HDD_TIMEOUT;
    for (u32 i = 0; i < XO_HDD_SECTOR_BYTES; i += 4u) {
        u32 word = xo_mmio_read32be(DATA);
        out[i] = (u8)(word >> 24);
        out[i + 1u] = (u8)(word >> 16);
        out[i + 2u] = (u8)(word >> 8);
        out[i + 3u] = (u8)word;
    }
    if (xo_mmio_read8(STATUS) & FAILED) {
        last.error = xo_mmio_read8(ERROR);
        return XO_HDD_REFUSED;
    }
    return XO_HDD_OK;
}

u32 xo_hdd_probe(void) {
    static u8 info[XO_HDD_SECTOR_BYTES];
    for (u32 i = 0; i < sizeof(last); ++i) ((u8 *)&last)[i] = 0;
    last.status = xo_mmio_read8(STATUS);
    if (last.status == 0xffu) return last.outcome = XO_HDD_ABSENT;
    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;
    xo_mmio_write8(DEVICE, 0xe0);
    ++commands;
    xo_mmio_write8(COMMAND, 0xec);          /* IDENTIFY DEVICE */
    u32 code = take(info);
    if (code) return last.outcome = code;
    /* Words of the identification are stored low byte first. Word 83 bit
     * 10: 48-bit addresses, the only kind this driver uses. */
    if (!(info[167] & 0x04u)) return last.outcome = XO_HDD_UNSUPPORTED;
    /* Words 100 to 103: number of sectors. More than 2^32 - 1 is counted
     * as that: 2 TiB, far beyond any disk of this console. */
    last.sectors = info[200] | ((u32)info[201] << 8) | ((u32)info[202] << 16) | ((u32)info[203] << 24);
    if (info[204] | info[205] | info[206] | info[207]) last.sectors = 0xffffffffu;
    /* Words 27 to 46: the model, two characters a word, the first one in
     * the high byte. The serial number (words 10 to 19) is left alone. */
    for (u32 i = 0; i < 40u; ++i) {
        u8 ch = info[54u + (i ^ 1u)];
        last.model[i] = (ch >= 0x20u && ch <= 0x7eu) ? (char)ch : ' ';
    }
    last.model[40] = 0;
    for (u32 i = 40; i && last.model[i - 1u] == ' '; --i) last.model[i - 1u] = 0;
    for (u32 i = 0; i < sizeof(info); ++i) info[i] = 0;                /* Serial number included. */
    if (!last.sectors) return last.outcome = XO_HDD_UNSUPPORTED;
    last.present = 1;
    return last.outcome = XO_HDD_OK;
}

u32 xo_hdd_read(u32 sector, u8 *out) {
    if (!out) return XO_HDD_REFUSED;
    if (!last.present && xo_hdd_probe()) return last.outcome;
    if (sector >= last.sectors) return last.outcome = XO_HDD_REFUSED;
    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;
    /* 48-bit address in two halves, the high one first, as libxenon. */
    xo_mmio_write8(COUNT, 0);
    xo_mmio_write8(LOW, (sector >> 24) & 0xffu);
    xo_mmio_write8(MIDDLE, 0);
    xo_mmio_write8(HIGH, 0);
    xo_mmio_write8(COUNT, 1);
    xo_mmio_write8(LOW, sector & 0xffu);
    xo_mmio_write8(MIDDLE, (sector >> 8) & 0xffu);
    xo_mmio_write8(HIGH, (sector >> 16) & 0xffu);
    xo_mmio_write8(DEVICE, 0xe0);
    ++commands;
    xo_mmio_write8(COMMAND, 0x24);          /* READ SECTORS EXT */
    u32 code = take(out);
    if (!code) last.reads++;
    return last.outcome = code;
}

const struct xo_hdd_report *xo_hdd_report(void) { return &last; }

/* Writing (M88). Closed at power-on; the kernel opens it around the one
 * operation confirmed on screen and closes it right after. */
static u32 gate, written;

void xo_hdd_write_gate(u32 open) { gate = open ? 1u : 0u; }

u32 xo_hdd_write(u32 sector, const u8 *data) {
    if (!gate || !data) return XO_HDD_REFUSED;                       /* Nothing sent. */
    if (!last.present && xo_hdd_probe()) return last.outcome;
    if (sector < XO_FATX_DATA_SECTOR || sector >= last.sectors) return last.outcome = XO_HDD_REFUSED;
    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;
    /* The address as for a read: 48 bits in two halves, the high one first. */
    xo_mmio_write8(COUNT, 0);
    xo_mmio_write8(LOW, (sector >> 24) & 0xffu);
    xo_mmio_write8(MIDDLE, 0);
    xo_mmio_write8(HIGH, 0);
    xo_mmio_write8(COUNT, 1);
    xo_mmio_write8(LOW, sector & 0xffu);
    xo_mmio_write8(MIDDLE, (sector >> 8) & 0xffu);
    xo_mmio_write8(HIGH, (sector >> 16) & 0xffu);
    xo_mmio_write8(DEVICE, 0xe0);
    ++commands;
    xo_mmio_write8(COMMAND, 0x34);          /* WRITE SECTORS EXT */
    /* As libxenon: the disk asks for the data, then takes it a word at a time. */
    if (wait(BUSY | REQUEST, REQUEST, 10000)) return last.outcome = XO_HDD_TIMEOUT;
    if (xo_mmio_read8(STATUS) & (FAILED | FAULT)) {
        last.error = xo_mmio_read8(ERROR);
        return last.outcome = XO_HDD_REFUSED;
    }
    for (u32 i = 0; i < XO_HDD_SECTOR_BYTES; i += 4u)
        xo_mmio_write32be(DATA, ((u32)data[i] << 24) | ((u32)data[i + 1u] << 16) | ((u32)data[i + 2u] << 8) | data[i + 3u]);
    /* Then, more than libxenon: the end of the write waited for, and its state read. */
    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;
    if (xo_mmio_read8(STATUS) & (FAILED | FAULT)) {
        last.error = xo_mmio_read8(ERROR);
        return last.outcome = XO_HDD_REFUSED;
    }
    ++written;
    return last.outcome = XO_HDD_OK;
}

u32 xo_hdd_written(void) { return written; }

/* M94: the address and a count, as for one sector (48 bits in two halves,
 * the high one first, as libxenon); the count's high byte is 0. */
static void address(u32 sector, u32 count) {
    xo_mmio_write8(COUNT, 0);
    xo_mmio_write8(LOW, (sector >> 24) & 0xffu);
    xo_mmio_write8(MIDDLE, 0);
    xo_mmio_write8(HIGH, 0);
    xo_mmio_write8(COUNT, count & 0xffu);
    xo_mmio_write8(LOW, sector & 0xffu);
    xo_mmio_write8(MIDDLE, (sector >> 8) & 0xffu);
    xo_mmio_write8(HIGH, (sector >> 16) & 0xffu);
    xo_mmio_write8(DEVICE, 0xe0);
}

u32 xo_hdd_read_many(u32 sector, u32 count, u8 *out) {
    if (!out || !count || count > MANY_MOST) return XO_HDD_REFUSED;
    if (!last.present && xo_hdd_probe()) return last.outcome;
    if (sector >= last.sectors || count > last.sectors - sector) return last.outcome = XO_HDD_REFUSED;
    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;
    address(sector, count);
    commands += count;                      /* The disk may raise a request for each sector. */
    xo_mmio_write8(COMMAND, 0x24);          /* READ SECTORS EXT */
    for (u32 i = 0; i < count; ++i) {
        u32 code = take(out + i * XO_HDD_SECTOR_BYTES);
        if (code) return last.outcome = code;
    }
    last.reads += count;
    return last.outcome = XO_HDD_OK;
}

u32 xo_hdd_write_many(u32 sector, u32 count, const u8 *data) {
    if (!gate || !data) return XO_HDD_REFUSED;                       /* Nothing sent (M94). */
    if (!count || count > MANY_MOST) return XO_HDD_REFUSED;
    if (!last.present && xo_hdd_probe()) return last.outcome;
    if (sector < XO_FATX_DATA_SECTOR || sector >= last.sectors || count > last.sectors - sector)
        return last.outcome = XO_HDD_REFUSED;                       /* The whole run inside the data partition. */
    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;
    address(sector, count);
    commands += count;                      /* The disk may raise a request for each sector. */
    xo_mmio_write8(COMMAND, 0x34);          /* WRITE SECTORS EXT */
    for (u32 s = 0; s < count; ++s) {
        const u8 *p = data + s * XO_HDD_SECTOR_BYTES;
        /* No longer busy: then either it asks for this sector, or it failed
         * (an error ends the command, and it will never ask). */
        if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;
        u32 state = xo_mmio_read8(STATUS);
        if ((state & (FAILED | FAULT)) || !(state & REQUEST)) {
            last.error = xo_mmio_read8(ERROR);
            return last.outcome = XO_HDD_REFUSED;
        }
        for (u32 i = 0; i < XO_HDD_SECTOR_BYTES; i += 4u)
            xo_mmio_write32be(DATA, ((u32)p[i] << 24) | ((u32)p[i + 1u] << 16) | ((u32)p[i + 2u] << 8) | p[i + 3u]);
    }
    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;     /* The end of the whole write. */
    if (xo_mmio_read8(STATUS) & (FAILED | FAULT)) {
        last.error = xo_mmio_read8(ERROR);
        return last.outcome = XO_HDD_REFUSED;
    }
    written += count;
    return last.outcome = XO_HDD_OK;
}

void xo_hdd_waits(u32 out[3]) {
    out[0] = waits;
    out[1] = spun;
    out[2] = pauses;
}

/* The disk's state, read once, nothing sent (M86). As at the start of
 * each command, reading it acknowledges a request the disk has raised:
 * the one XeLL leaves stays raised until then (M85). 0xff: no disk. */
u32 xo_hdd_status(void) { return xo_mmio_read8(STATUS); }

u32 xo_hdd_commands(void) { return commands; }
