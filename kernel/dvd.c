#include "dvd.h"
#include "usb.h"

/* The console's disc drive: an ATAPI device behind the controller at
 * 0xea001200, used as libxenon drivers/diskio/ata.c uses it (registers one
 * byte wide, data four bytes at a time, in the order they come off the
 * disc). XeLL has already set the controller up; it is taken as it is,
 * without the reset XeLL does.
 *
 * Read only, by construction: the only packets ever sent are INQUIRY (12),
 * REQUEST SENSE (03), READ (28), READ TOC (43) and READ CD (BE). There is no command here that writes a
 * disc, changes a drive setting or sends the drive a key, and no access to
 * the neighbouring controller of the internal hard disk (0xea001300).
 * Every wait is bounded.
 */
#define BASE 0xea001200u
#define DATA (BASE + 0u)
#define ERROR (BASE + 1u)
#define FEATURES (BASE + 1u)
#define COUNT (BASE + 2u)
#define MIDDLE (BASE + 4u)
#define HIGH (BASE + 5u)
#define DEVICE (BASE + 6u)
#define COMMAND (BASE + 7u)
#define STATUS (BASE + 7u)

#define BUSY 0x80u
#define READY 0x40u
#define REQUEST 0x08u
#define FAILED 0x01u

static struct xo_dvd_report last;

/* Waits until (status & mask) == value. Polls quickly first, then once a
 * millisecond. Returns 0 on success, 1 when the time is up. */
static u32 wait(u32 mask, u32 value, u32 limit_ms) {
    for (u32 spins = 0; spins < 2000u; ++spins)
        if ((xo_mmio_read8(STATUS) & mask) == value) return 0;
    for (u32 ms = 0; ms < limit_ms; ++ms) {
        xo_delay_ms(1);
        if ((xo_mmio_read8(STATUS) & mask) == value) return 0;
    }
    last.status = xo_mmio_read8(STATUS);
    return 1;
}

/* Sends one 12-byte packet. Returns 0 when the drive took it. */
static u32 packet(const u8 command[12]) {
    if (wait(BUSY, 0, 1000)) return XO_DVD_TIMEOUT;
    xo_mmio_write8(DEVICE, 0);
    xo_mmio_write8(FEATURES, 0);            /* Data by the register, not by DMA. */
    xo_mmio_write8(COUNT, 0);
    xo_mmio_write8(HIGH, 0xff);
    xo_mmio_write8(MIDDLE, 0xff);
    xo_mmio_write8(COMMAND, 0xa0);          /* PACKET */
    if (wait(BUSY | READY, READY, 1000)) return XO_DVD_TIMEOUT;
    if (wait(BUSY | REQUEST, REQUEST, 1000)) return XO_DVD_TIMEOUT;
    for (u32 i = 0; i < 12u; i += 4u)
        xo_mmio_write32be(DATA, ((u32)command[i] << 24) | ((u32)command[i + 1u] << 16)
                                | ((u32)command[i + 2u] << 8) | command[i + 3u]);
    return XO_DVD_OK;
}

/* Takes the answer to a packet: `bytes` is a multiple of 4. */
static u32 answer(u8 *out, u32 bytes, u32 limit_ms) {
    if (wait(BUSY | READY, READY, limit_ms)) return XO_DVD_TIMEOUT;
    if (xo_mmio_read8(STATUS) & FAILED) {
        last.error = xo_mmio_read8(ERROR);
        return XO_DVD_REFUSED;
    }
    if (wait(BUSY | REQUEST, REQUEST, limit_ms)) return XO_DVD_TIMEOUT;
    for (u32 i = 0; i < bytes; i += 4u) {
        u32 word = xo_mmio_read32be(DATA);
        out[i] = (u8)(word >> 24);
        out[i + 1u] = (u8)(word >> 16);
        out[i + 2u] = (u8)(word >> 8);
        out[i + 3u] = (u8)word;
    }
    if (xo_mmio_read8(STATUS) & FAILED) {
        last.error = xo_mmio_read8(ERROR);
        return XO_DVD_REFUSED;
    }
    return XO_DVD_OK;
}

/* An answer whose length the drive decides, up to `room` bytes (a multiple
 * of 4): the drive says how many bytes it offers before handing them over.
 * Returns the number of bytes taken, 0 on any failure. */
static u32 answer_some(u8 *out, u32 room) {
    if (wait(BUSY | READY, READY, 5000)) return 0;
    if (xo_mmio_read8(STATUS) & FAILED) {
        last.error = xo_mmio_read8(ERROR);
        return 0;
    }
    if (wait(BUSY | REQUEST, REQUEST, 5000)) return 0;
    u32 offered = xo_mmio_read8(MIDDLE) | (xo_mmio_read8(HIGH) << 8);
    if (!offered || offered > room) offered = room;
    offered = (offered + 3u) & ~3u;
    for (u32 i = 0; i < offered; i += 4u) {
        u32 word = xo_mmio_read32be(DATA);
        out[i] = (u8)(word >> 24);
        out[i + 1u] = (u8)(word >> 16);
        out[i + 2u] = (u8)(word >> 8);
        out[i + 3u] = (u8)word;
    }
    return (xo_mmio_read8(STATUS) & FAILED) ? 0 : offered;
}

/* Why the last packet was refused: key << 16 | code << 8 | qualifier, or
 * 0xffffffff when the drive does not say. */
static u32 sense(void) {
    static const u8 command[12] = {0x03, 0, 0, 0, 24};
    u8 data[24];
    for (u32 i = 0; i < sizeof(data); ++i) data[i] = 0;
    if (packet(command) || answer(data, sizeof(data), 1000)) return 0xffffffffu;
    return ((u32)(data[2] & 15u) << 16) | ((u32)data[12] << 8) | data[13];
}

u32 xo_dvd_probe(void) {
    /* The last byte is the one libxenon sends. Observed on a Trinity: with
     * a zero there, the console's drive refuses the question (status 0x51,
     * error 0x54: "illegal request"). */
    static const u8 command[12] = {0x12, 0, 0, 0, 36, 0xc0};
    u8 data[36];
    for (u32 i = 0; i < sizeof(last); ++i) ((u8 *)&last)[i] = 0;
    last.status = xo_mmio_read8(STATUS);
    /* Nothing on the bus reads as all ones. */
    if (last.status == 0xffu) return last.outcome = XO_DVD_ABSENT;
    last.present = 1;
    u32 code = packet(command);
    if (!code) code = answer(data, sizeof(data), 1000);
    if (code == XO_DVD_TIMEOUT) {
        last.present = 0;
        return last.outcome = code;
    }
    if (code) {
        /* A drive that will not name itself may still read: the name is
         * only for the log. Why it refused is kept. */
        last.asked = code;
        last.asked_sense = sense();
        return last.outcome = XO_DVD_OK;
    }
    /* Vendor and product, 24 characters; never a serial number. */
    for (u32 i = 0; i < 24u; ++i) {
        u8 ch = data[8u + i];
        last.model[i] = (ch >= 0x20u && ch <= 0x7eu) ? (char)ch : ' ';
    }
    last.model[24] = 0;
    for (u32 i = 24; i && last.model[i - 1u] == ' '; --i) last.model[i - 1u] = 0;
    return last.outcome = XO_DVD_OK;
}

u32 xo_dvd_read(u32 sector, u8 *out) {
    u8 command[12] = {0x28, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,
                      0, 0, 1, 0, 0, 0};
    if (!out) return XO_DVD_REFUSED;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    /* A disc just closed in needs a few seconds: the drive says "becoming
     * ready" or "the disc changed", and the read is asked again. */
    for (u32 attempt = 0; attempt < 20u; ++attempt) {
        u32 code = packet(command);
        if (!code) code = answer(out, XO_DVD_SECTOR_BYTES, 5000);
        if (!code) {
            last.reads++;
            return last.outcome = XO_DVD_OK;
        }
        if (code == XO_DVD_TIMEOUT) return last.outcome = code;
        last.sense = sense();
        u32 key = last.sense >> 16, reason = (last.sense >> 8) & 0xffu;
        if (key == 2u && reason == 0x3au) return last.outcome = XO_DVD_NO_DISC;
        if (!((key == 2u && reason == 0x04u) || key == 6u)) return last.outcome = XO_DVD_REFUSED;
        last.retries++;
        xo_delay_ms(500);
    }
    return last.outcome = XO_DVD_NOT_READY;
}

u32 xo_dvd_toc(struct xo_dvd_toc *out) {
    /* Format 0, addresses as sector numbers, from the first track on. */
    static const u8 command[12] = {0x43, 0, 0, 0, 0, 0, 0, 0x03, 0x24};
    static u8 data[804];                    /* 4 + 100 entries of 8 bytes. */
    if (!out) return XO_DVD_REFUSED;
    out->tracks = 0;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    for (u32 attempt = 0; attempt < 20u; ++attempt) {
        u32 code = packet(command);
        if (code) return last.outcome = code;
        u32 got = answer_some(data, sizeof(data));
        if (got >= 12u) {
            /* Two bytes of length, first and last track, then per track:
             * a kind byte (bit 2: data, not sound), its number, its start.
             * Number 0xAA closes the list: the end of the last track. */
            u32 listed = (((u32)data[0] << 8) | data[1]) + 2u;
            if (listed > got) listed = got;
            for (u32 at = 4; at + 8u <= listed; at += 8u) {
                u32 start = ((u32)data[at + 4u] << 24) | ((u32)data[at + 5u] << 16)
                          | ((u32)data[at + 6u] << 8) | data[at + 7u];
                if (out->tracks && start < out->start[out->tracks - 1u]) break;     /* Not in order: damaged. */
                out->start[out->tracks] = start;
                if (data[at + 2u] == 0xaau) return last.outcome = out->tracks ? XO_DVD_OK : XO_DVD_REFUSED;
                if (out->tracks >= XO_DVD_TRACKS) break;                            /* More than a CD can hold. */
                out->data[out->tracks] = (data[at + 1u] & 0x04u) != 0;
                out->tracks++;
            }
            out->tracks = 0;                /* No closing entry: not believed. */
            return last.outcome = XO_DVD_REFUSED;
        }
        last.sense = sense();
        u32 key = last.sense >> 16, reason = (last.sense >> 8) & 0xffu;
        if (key == 2u && reason == 0x3au) return last.outcome = XO_DVD_NO_DISC;
        if (!((key == 2u && reason == 0x04u) || key == 6u)) return last.outcome = XO_DVD_REFUSED;
        last.retries++;
        xo_delay_ms(500);
    }
    return last.outcome = XO_DVD_NOT_READY;
}

u32 xo_dvd_read_audio(u32 sector, u8 *out) {
    /* Any kind of sector, user data only: on an audio CD, 2352 bytes of sound. */
    u8 command[12] = {0xbe, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,
                      0, 0, 1, 0x10, 0, 0};
    if (!out) return XO_DVD_REFUSED;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    u32 code = packet(command);
    if (!code) code = answer(out, XO_DVD_AUDIO_BYTES, 5000);
    if (code == XO_DVD_REFUSED) last.sense = sense();
    if (!code) last.reads++;
    return last.outcome = code;
}

const struct xo_dvd_report *xo_dvd_report(void) { return &last; }
