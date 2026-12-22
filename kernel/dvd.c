#include "dvd.h"
#include "usb.h"

/* The console's disc drive: an ATAPI device behind the controller at
 * 0xea001200, used as libxenon drivers/diskio/ata.c uses it (registers one
 * byte wide, data four bytes at a time, in the order they come off the
 * disc). XeLL has already set the controller up; it is taken as it is,
 * without the reset XeLL does.
 *
 * Read only, by construction: the only packets ever sent are INQUIRY (12),
 * REQUEST SENSE (03), READ (28), READ TOC (43) and READ CD (BE; since M105
 * up to XO_DVD_RUN sectors of sound by one, for a track's copy); since
 * V1.82.3, questions that change nothing (xo_dvd_quiz): TEST UNIT READY (00),
 * GET EVENT STATUS NOTIFICATION (4A), GET CONFIGURATION (46), MODE SENSE
 * (5A), READ DISC INFORMATION (51), MECHANISM STATUS (BD). Since M98
 * a READ may ask for up to XO_DVD_RUN sectors, as libxenon's does. Since
 * M99 (the user's decision) one setting, the read speed: SET CD SPEED (BB),
 * from the measure of the disc only. Since M100 the kernel lives while the
 * drive makes it wait (`idle`), and B may stop the wait. There is no command here that writes a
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

static struct xo_dvd_report last = {.speed = 0xffffffffu};
static u32 waits, states, pauses;          /* M99: where reading spends its time. */
static xo_dvd_idle idle;                    /* M100: the kernel's turn while it waits; 0: none. */
static u32 halted;                          /* M100: B asked to stop the call under way. */
static u32 changes;                         /* M100: "the disc changed", seen. */
static u32 packets;                         /* M128: packets the drive took, since power-on. */
/* V1.82.4: the READ CD of whole sectors taken without waiting (xo_dvd_whole_*): while `on`, the drive owes it its
 * blocks; nothing else is sent before it has ended. */
#define WHOLE_MOST_MS 10000u
static struct {
    u32 on, count, bytes, got, since, outcome;
    u8 *out;
} later;
static u32 whole_settle(u32 *waited);

/* What a wait that came to nothing means: the time ran out, or B (M100). */
static u32 failed(void) { return halted ? XO_DVD_STOPPED : XO_DVD_TIMEOUT; }

/* A pause while a disc spins up, between two commands (M100): the kernel
 * lives meanwhile; 1 when B asked to stop (or had, during the command). */
static u32 rest(u32 ms) {
    if (halted) return 1;
    for (u32 t = 0; t < ms; t += 20u) {
        xo_delay_ms(20);
        if (idle && idle()) {
            halted = 1;
            return 1;
        }
    }
    return 0;
}

/* Waits until (status & mask) == value. Polls quickly first, then once a
 * millisecond. Returns 0 on success, 1 when the time is up. */
static u32 wait(u32 mask, u32 value, u32 limit_ms) {
    ++waits;
    for (u32 spins = 0; spins < 2000u; ++spins) {
        ++states;
        if ((xo_mmio_read8(STATUS) & mask) == value) return 0;
    }
    for (u32 ms = 0; ms < limit_ms; ++ms) {
        xo_delay_ms(1);
        ++pauses;
        ++states;
        if ((xo_mmio_read8(STATUS) & mask) == value) return 0;
        /* The kernel lives meanwhile (M100). B is obeyed once the command
         * under way is over: one left half done would keep its data waiting,
         * and the drive would not take the next. */
        if (idle && ms % 20u == 19u && idle()) halted = 1;
    }
    last.status = xo_mmio_read8(STATUS);
    return 1;
}

void xo_dvd_on_idle(xo_dvd_idle hook) { idle = hook; }

u32 xo_dvd_changes(void) { return changes; }

/* Sends one 12-byte packet. Returns 0 when the drive took it. */
static u32 packet(const u8 command[12]) {
    if (later.on) (void)whole_settle(0);    /* V1.82.4: a read without waiting ends first. */
    if (wait(BUSY, 0, 1000)) return failed();
    xo_mmio_write8(DEVICE, 0);
    xo_mmio_write8(FEATURES, 0);            /* Data by the register, not by DMA. */
    xo_mmio_write8(COUNT, 0);
    xo_mmio_write8(HIGH, 0xff);
    xo_mmio_write8(MIDDLE, 0xff);
    xo_mmio_write8(COMMAND, 0xa0);          /* PACKET */
    if (wait(BUSY | READY, READY, 1000)) return failed();
    if (wait(BUSY | REQUEST, REQUEST, 1000)) return failed();
    for (u32 i = 0; i < 12u; i += 4u)
        xo_mmio_write32be(DATA, ((u32)command[i] << 24) | ((u32)command[i + 1u] << 16)
                                | ((u32)command[i + 2u] << 8) | command[i + 3u]);
    ++packets;
    return XO_DVD_OK;
}

u32 xo_dvd_packets(void) { return packets; }

/* M128: the state register read once, as every wait reads it (reading it
 * is what acknowledges an ATA device's request). */
u32 xo_dvd_status(void) { return xo_mmio_read8(STATUS); }

/* Takes the answer to a packet: `bytes` is a multiple of 4. */
static u32 answer(u8 *out, u32 bytes, u32 limit_ms) {
    if (wait(BUSY | READY, READY, limit_ms)) return failed();
    if (xo_mmio_read8(STATUS) & FAILED) {
        last.error = xo_mmio_read8(ERROR);
        return XO_DVD_REFUSED;
    }
    if (wait(BUSY | REQUEST, REQUEST, limit_ms)) return failed();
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

void xo_dvd_waits(u32 out[3]) {
    out[0] = waits;
    out[1] = states;
    out[2] = pauses;
}

u32 xo_dvd_probe(void) {
    /* The last byte is the one libxenon sends. Observed on a Trinity: with
     * a zero there, the console's drive refuses the question (status 0x51,
     * error 0x54: "illegal request"). */
    static const u8 command[12] = {0x12, 0, 0, 0, 36, 0xc0};
    u8 data[36];
    for (u32 i = 0; i < sizeof(last); ++i) ((u8 *)&last)[i] = 0;
    last.speed = 0xffffffffu;               /* Not asked since this probe (M99). */
    halted = 0;
    last.status = xo_mmio_read8(STATUS);
    /* Nothing on the bus reads as all ones. */
    if (last.status == 0xffu) return last.outcome = XO_DVD_ABSENT;
    last.present = 1;
    u32 code = packet(command);
    if (!code) code = answer(data, sizeof(data), 1000);
    if (code == XO_DVD_STOPPED) return last.outcome = code;    /* B (M100): nothing learnt. */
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
    for (u32 i = 0; i < 4u; ++i) {              /* V1.82.3: the firmware's revision. */
        u8 ch = data[32u + i];
        last.revision[i] = (ch >= 0x20u && ch <= 0x7eu) ? (char)ch : ' ';
    }
    last.revision[4] = 0;
    return last.outcome = XO_DVD_OK;
}

u32 xo_dvd_read(u32 sector, u8 *out) {
    u8 command[12] = {0x28, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,
                      0, 0, 1, 0, 0, 0};
    if (!out) return XO_DVD_REFUSED;
    halted = 0;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    /* A disc just closed in needs a few seconds: the drive says "becoming
     * ready" or "the disc changed", and the read is asked again. */
    for (u32 attempt = 0; attempt < 20u; ++attempt) {
        u32 code = packet(command);
        if (!code) {
            last.commands++;
            code = answer(out, XO_DVD_SECTOR_BYTES, 5000);
        }
        if (!code) {
            last.reads++;
            return last.outcome = halted ? XO_DVD_STOPPED : XO_DVD_OK;    /* Read; B stops what comes next. */
        }
        if (code == XO_DVD_TIMEOUT || code == XO_DVD_STOPPED) return last.outcome = code;
        last.sense = sense();
        u32 key = last.sense >> 16, reason = (last.sense >> 8) & 0xffu;
        if (key == 6u) ++changes;                   /* The disc changed (M100). */
        if (key == 2u && reason == 0x3au) return last.outcome = XO_DVD_NO_DISC;
        if (!((key == 2u && reason == 0x04u) || key == 6u)) return last.outcome = XO_DVD_REFUSED;
        last.retries++;
        if (rest(500)) return last.outcome = XO_DVD_STOPPED;
    }
    return last.outcome = XO_DVD_NOT_READY;
}

/* One sector of a run (M98): the drive no longer busy, no failure, then
 * the sector offered, as libxenon's xenon_ata_pio_read takes each one. */
static u32 take(u8 *out, u32 limit_ms) {
    if (wait(BUSY, 0, limit_ms)) return failed();
    if (xo_mmio_read8(STATUS) & FAILED) {                     /* Failed between two sectors. */
        last.error = xo_mmio_read8(ERROR);
        return XO_DVD_REFUSED;
    }
    if (wait(BUSY | REQUEST, REQUEST, limit_ms)) return failed();
    for (u32 i = 0; i < XO_DVD_SECTOR_BYTES; i += 4u) {
        u32 word = xo_mmio_read32be(DATA);
        out[i] = (u8)(word >> 24);
        out[i + 1u] = (u8)(word >> 16);
        out[i + 2u] = (u8)(word >> 8);
        out[i + 3u] = (u8)word;
    }
    return XO_DVD_OK;
}

u32 xo_dvd_read_many(u32 sector, u32 count, u8 *out) {
    /* The same READ, its count above one: libxenon's xenon_atapi_read_sectors. */
    u8 command[12] = {0x28, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,
                      0, (u8)(count >> 8), (u8)count, 0, 0, 0};
    if (!out || !count || count > XO_DVD_RUN) return last.outcome = XO_DVD_REFUSED;    /* Nothing sent. */
    halted = 0;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    for (u32 attempt = 0; attempt < 20u; ++attempt) {
        u32 code = packet(command);
        if (!code) {
            last.commands++;
            if (wait(BUSY | READY, READY, 5000)) code = failed();     /* As libxenon, after the packet. */
        }
        for (u32 s = 0; !code && s < count; ++s) code = take(out + s * XO_DVD_SECTOR_BYTES, 5000);
        if (!code && (xo_mmio_read8(STATUS) & FAILED)) {
            last.error = xo_mmio_read8(ERROR);
            code = XO_DVD_REFUSED;
        }
        if (!code) {
            last.reads += count;
            return last.outcome = halted ? XO_DVD_STOPPED : XO_DVD_OK;
        }
        if (code == XO_DVD_TIMEOUT || code == XO_DVD_STOPPED) return last.outcome = code;
        last.sense = sense();
        u32 key = last.sense >> 16, reason = (last.sense >> 8) & 0xffu;
        if (key == 6u) ++changes;
        if (key == 2u && reason == 0x3au) return last.outcome = XO_DVD_NO_DISC;
        if (!((key == 2u && reason == 0x04u) || key == 6u)) return last.outcome = XO_DVD_REFUSED;
        last.retries++;
        if (rest(500)) return last.outcome = XO_DVD_STOPPED;
    }
    return last.outcome = XO_DVD_NOT_READY;
}

/* The read speed (M99, the user's decision, 4 December 2026): SET CD SPEED,
 * read speed 0xFFFF, "as fast as the drive allows"; the write speed at
 * 0xFFFF as the standard asks of a drive that does not write; rotation left
 * as it is. No data either way. The drive forgets it when the console is
 * switched off. Neither libxenon nor XeLL sends it: the packet is the
 * public standard's (MMC). */
u32 xo_dvd_set_speed(void) {
    static const u8 command[12] = {0xbb, 0, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0};
    halted = 0;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    u32 code = packet(command);
    /* Done: neither busy nor asking for data. */
    if (!code && wait(BUSY | READY | REQUEST, READY, 5000)) code = failed();
    if (!code && (xo_mmio_read8(STATUS) & FAILED)) {
        last.error = xo_mmio_read8(ERROR);
        code = XO_DVD_REFUSED;
    }
    last.speed_sense = code == XO_DVD_REFUSED ? sense() : 0;
    last.speed = code;
    return last.outcome = code;
}

u32 xo_dvd_toc(struct xo_dvd_toc *out) {
    /* Format 0, addresses as sector numbers, from the first track on. */
    static const u8 command[12] = {0x43, 0, 0, 0, 0, 0, 0, 0x03, 0x24};
    static u8 data[804];                    /* 4 + 100 entries of 8 bytes. */
    if (!out) return XO_DVD_REFUSED;
    out->tracks = 0;
    halted = 0;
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
                if (data[at + 2u] == 0xaau)
                    return last.outcome = !out->tracks ? XO_DVD_REFUSED : halted ? XO_DVD_STOPPED : XO_DVD_OK;
                if (out->tracks >= XO_DVD_TRACKS) break;                            /* More than a CD can hold. */
                out->data[out->tracks] = (data[at + 1u] & 0x04u) != 0;
                out->tracks++;
            }
            out->tracks = 0;                /* No closing entry: not believed. */
            return last.outcome = XO_DVD_REFUSED;
        }
        last.sense = sense();
        u32 key = last.sense >> 16, reason = (last.sense >> 8) & 0xffu;
        if (key == 6u) ++changes;
        if (key == 2u && reason == 0x3au) return last.outcome = XO_DVD_NO_DISC;
        if (!((key == 2u && reason == 0x04u) || key == 6u)) return last.outcome = XO_DVD_REFUSED;
        last.retries++;
        if (rest(500)) return last.outcome = XO_DVD_STOPPED;
    }
    return last.outcome = XO_DVD_NOT_READY;
}

/* V1.82.2: why the last peek had no list (REQUEST SENSE's answer, as sense() gives it); 0xffffffff when the drive
 * was not asked (a list came, or the packet itself was not taken). Kept for the journal only. */
static u32 peek_said = 0xffffffffu;

u32 xo_dvd_peek_sense(void) { return peek_said; }

/* V1.79.0: xo_dvd_toc's packet once, nothing waited for. A disc that changed is counted as there. */
u32 xo_dvd_peek(struct xo_dvd_toc *out) {
    static const u8 command[12] = {0x43, 0, 0, 0, 0, 0, 0, 0x03, 0x24};
    static u8 data[804];
    peek_said = 0xffffffffu;
    if (!out) return XO_DVD_REFUSED;
    out->tracks = 0;
    if (!last.present && xo_dvd_probe()) return XO_DVD_REFUSED;
    if (packet(command)) return XO_DVD_REFUSED;
    u32 got = answer_some(data, sizeof(data));
    if (got >= 12u) {
        u32 listed = (((u32)data[0] << 8) | data[1]) + 2u;
        if (listed > got) listed = got;
        for (u32 at = 4; at + 8u <= listed; at += 8u) {
            u32 start = ((u32)data[at + 4u] << 24) | ((u32)data[at + 5u] << 16) | ((u32)data[at + 6u] << 8) | data[at + 7u];
            if (out->tracks && start < out->start[out->tracks - 1u]) break;
            out->start[out->tracks] = start;
            if (data[at + 2u] == 0xaau) return out->tracks ? XO_DVD_OK : XO_DVD_REFUSED;
            if (out->tracks >= XO_DVD_TRACKS) break;
            out->data[out->tracks] = (data[at + 1u] & 0x04u) != 0;
            out->tracks++;
        }
        out->tracks = 0;
        return XO_DVD_REFUSED;
    }
    u32 said = sense(), key = said >> 16, reason = (said >> 8) & 0xffu;
    peek_said = said;
    if (key == 6u) ++changes;
    if (key == 2u && reason == 0x3au) return XO_DVD_NO_DISC;
    return (key == 2u && reason == 0x04u) || key == 6u ? XO_DVD_NOT_READY : XO_DVD_REFUSED;
}

u32 xo_dvd_read_audio(u32 sector, u8 *out) {
    /* Any kind of sector, user data only: on an audio CD, 2352 bytes of sound. */
    halted = 0;
    u8 command[12] = {0xbe, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,
                      0, 0, 1, 0x10, 0, 0};
    if (!out) return XO_DVD_REFUSED;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    u32 code = packet(command);
    if (!code) {
        last.commands++;
        code = answer(out, XO_DVD_AUDIO_BYTES, 5000);
    }
    if (code == XO_DVD_REFUSED) last.sense = sense();
    if (!code) last.reads++;
    if (!code && halted) code = XO_DVD_STOPPED;  /* Read; B stops the playing (M100). */
    return last.outcome = code;
}

/* M105: `bytes` taken in the blocks the drive offers, each as long as it
 * says. A block that is not a multiple of 4, or longer than what is left,
 * is taken all the same and dropped: the drive is never left with data
 * waiting, and the read is refused. */
static u32 blocks(u8 *out, u32 bytes, u32 limit_ms) {
    for (u32 got = 0; got < bytes;) {
        if (wait(BUSY, 0, limit_ms)) return failed();
        if (xo_mmio_read8(STATUS) & FAILED) {                     /* Failed between two blocks. */
            last.error = xo_mmio_read8(ERROR);
            return XO_DVD_REFUSED;
        }
        if (wait(BUSY | REQUEST, REQUEST, limit_ms)) return failed();
        u32 offered = xo_mmio_read8(MIDDLE) | (xo_mmio_read8(HIGH) << 8);
        if (!offered) offered = bytes - got;                       /* Not said: what is left. */
        if ((offered & 3u) || offered > bytes - got) {
            for (u32 i = 0; i < offered; i += 4u) (void)xo_mmio_read32be(DATA);
            return XO_DVD_REFUSED;
        }
        for (u32 i = 0; i < offered; i += 4u) {
            u32 word = xo_mmio_read32be(DATA);
            out[got + i] = (u8)(word >> 24);
            out[got + i + 1u] = (u8)(word >> 16);
            out[got + i + 2u] = (u8)(word >> 8);
            out[got + i + 3u] = (u8)word;
        }
        got += offered;
    }
    return XO_DVD_OK;
}

/* M105: why a READ CD of several sectors was refused, judged as a READ's:
 * 0 to send it again (the disc spins up; or it changed, and that is
 * counted), else the outcome. */
static u32 judged(void) {
    last.sense = sense();
    u32 k = last.sense >> 16, why = (last.sense >> 8) & 0xffu;
    if (k == 6u) {
        ++changes;
        return 0;
    }
    if (k == 2u && why == 0x3au) return XO_DVD_NO_DISC;
    return (k == 2u && why == 0x04u) ? 0 : XO_DVD_REFUSED;
}

/* M105: xo_dvd_read_audio's READ CD, its count above one; V1.82.0: `fields` its ninth byte (0x10 the user data
 * alone, 0xF8 the whole sector). */
static u32 read_cd_many(u32 sector, u32 count, u8 *out, u8 fields) {
    u8 command[12] = {0xbe, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,
                      0, 0, (u8)count, fields, 0, 0};
    if (!out || count < 1u || count > XO_DVD_RUN) return last.outcome = XO_DVD_REFUSED;     /* Nothing sent. */
    halted = 0;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    for (u32 round = 0; round < 20u; ++round) {
        u32 code = packet(command);
        if (code == XO_DVD_OK) {
            last.commands++;
            if (wait(BUSY | READY, READY, 5000)) code = failed();
        }
        if (code == XO_DVD_OK) code = blocks(out, count * XO_DVD_AUDIO_BYTES, 5000);
        if (code == XO_DVD_OK && (xo_mmio_read8(STATUS) & FAILED)) {
            last.error = xo_mmio_read8(ERROR);
            code = XO_DVD_REFUSED;
        }
        if (code == XO_DVD_OK) {
            last.reads += count;
            return last.outcome = halted ? XO_DVD_STOPPED : XO_DVD_OK;
        }
        if (code == XO_DVD_TIMEOUT || code == XO_DVD_STOPPED) return last.outcome = code;
        if ((code = judged()) != 0) return last.outcome = code;
        last.retries++;
        if (rest(500)) return last.outcome = XO_DVD_STOPPED;
    }
    return last.outcome = XO_DVD_NOT_READY;
}

u32 xo_dvd_read_audio_many(u32 sector, u32 count, u8 *out) { return read_cd_many(sector, count, out, 0x10); }

/* V1.82.0 (the user's "il faut aussi pouvoir jouer avec un vrai CD de PlayStation dans le lecteur"): whole sectors
 * of any kind: the mark, the header, the sub-header, the data and its error codes, 2352 bytes each, as a disc's
 * image keeps them (the PlayStation's films and sounds are in sectors whose data is not 2048 bytes). */
u32 xo_dvd_read_raw_many(u32 sector, u32 count, u8 *out) { return read_cd_many(sector, count, out, 0xf8); }

/* ---- V1.82.4: the same READ CD of whole sectors, taken without waiting (include/dvd.h). Its blocks are taken as
 * blocks() takes them: each as long as the drive says, a block that cannot be meant taken and dropped (the drive
 * is never left with data waiting) and the read refused; a failure seen at once, and why asked. ---- */
static void whole_end(u32 code, u32 ask) {
    later.on = 0;                               /* First: sense() sends a packet. */
    if (code == XO_DVD_REFUSED && ask) {
        last.error = xo_mmio_read8(ERROR);
        last.sense = sense();
        if ((last.sense >> 16) == 6u) ++changes;    /* The disc changed (M100): the disc's reader sees it. */
    }
    if (code == XO_DVD_OK) last.reads += later.count;
    later.outcome = last.outcome = code;
}

/* One look at the drive: a block taken if it offers one; never a wait. */
static void whole_poll(void) {
    u32 status = xo_mmio_read8(STATUS);
    ++states;
    if (status & BUSY) return;
    if (status & FAILED) {
        whole_end(XO_DVD_REFUSED, 1);
        return;
    }
    if (!(status & REQUEST)) return;            /* Between two blocks, or not begun yet. */
    u32 left = later.bytes - later.got, offered = xo_mmio_read8(MIDDLE) | (xo_mmio_read8(HIGH) << 8);
    if (!offered) offered = left;               /* Not said: what is left. */
    if ((offered & 3u) || offered > left) {
        for (u32 i = 0; i < offered; i += 4u) (void)xo_mmio_read32be(DATA);
        whole_end(XO_DVD_REFUSED, 0);
        return;
    }
    u8 *out = later.out + later.got;
    for (u32 i = 0; i < offered; i += 4u) {
        u32 word = xo_mmio_read32be(DATA);
        out[i] = (u8)(word >> 24);
        out[i + 1u] = (u8)(word >> 16);
        out[i + 2u] = (u8)(word >> 8);
        out[i + 3u] = (u8)word;
    }
    later.got += offered;
    if (later.got < later.bytes) return;
    whole_end((xo_mmio_read8(STATUS) & FAILED) ? XO_DVD_REFUSED : XO_DVD_OK, 1);    /* As read_cd_many, at its end. */
}

static u32 whole_settle(u32 *waited) {
    u32 ms = 0;
    while (later.on) {
        for (u32 spins = 0; later.on && spins < 2000u; ++spins) whole_poll();
        if (!later.on) break;
        if (ms >= WHOLE_MOST_MS) {
            whole_end(XO_DVD_TIMEOUT, 0);
            break;
        }
        xo_delay_ms(1);
        ++ms;
        ++pauses;
    }
    if (waited) *waited = ms;
    return later.outcome;
}

u32 xo_dvd_whole_begin(u32 sector, u32 count, u8 *out, u32 now_ms) {
    u8 command[12] = {0xbe, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,
                      0, 0, (u8)count, 0xf8, 0, 0};
    if (!out || count - 1u >= XO_DVD_RUN) return last.outcome = XO_DVD_REFUSED;    /* 1 to XO_DVD_RUN, else nothing sent. */
    if (later.on) (void)whole_settle(0);
    halted = 0;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    u32 code = packet(command);
    if (code) return last.outcome = code;
    last.commands++;
    ++waits;
    later.on = 1;
    later.out = out;
    later.count = count;
    later.bytes = count * XO_DVD_AUDIO_BYTES;
    later.got = 0;
    later.since = now_ms;
    later.outcome = XO_DVD_PENDING;
    return XO_DVD_OK;
}

u32 xo_dvd_whole_step(u32 now_ms, u32 *got) {
    if (later.on) {
        whole_poll();
        if (later.on && now_ms - later.since >= WHOLE_MOST_MS) whole_end(XO_DVD_TIMEOUT, 0);
    }
    if (got) *got = later.got;
    return later.on ? XO_DVD_PENDING : later.outcome;
}

u32 xo_dvd_whole_settle(u32 *waited) { return whole_settle(waited); }

const struct xo_dvd_report *xo_dvd_report(void) { return &last; }

/* V1.82.3: one question that changes nothing; its answer, up to `room` bytes (a multiple of 4; 0: none), in
 * `out`, its length in *got. XO_DVD_OK, or why not: *said the refusal's sense (0xffffffff: the drive said
 * nothing). */
static u32 question(const u8 command[12], u8 *out, u32 room, u32 *got, u32 *said) {
    u32 code, taken;
    *said = 0xffffffffu;
    *got = 0;
    code = packet(command);
    if (code) return code;
    if (!room) {
        if (wait(BUSY | READY | REQUEST, READY, 5000)) return failed();
        if (xo_mmio_read8(STATUS) & FAILED) {
            last.error = xo_mmio_read8(ERROR);
            *said = sense();
            return XO_DVD_REFUSED;
        }
        *said = 0;
        return XO_DVD_OK;
    }
    taken = answer_some(out, room);
    if (!taken) {
        *said = sense();
        return XO_DVD_REFUSED;
    }
    *got = taken;
    *said = 0;
    return XO_DVD_OK;
}

static u32 be16(const u8 *b) { return ((u32)b[0] << 8) | b[1]; }

u32 xo_dvd_quiz(struct xo_dvd_quiz *q) {
    static const u8 ready[12] = {0x00};
    static const u8 events[12] = {0x4a, 0x01, 0, 0, 0x10, 0, 0, 0x00, 0x08};     /* Polled, the media, 8 bytes. */
    static const u8 config[12] = {0x46, 0x00, 0, 0, 0, 0, 0, 0x00, 0x40};        /* Every feature from 0. */
    static const u8 caps[12] = {0x5a, 0x08, 0x2a, 0, 0, 0, 0, 0x00, 0x40};       /* Page 2A, now, no blocks. */
    static const u8 info[12] = {0x51, 0, 0, 0, 0, 0, 0, 0x00, 0x24};
    static const u8 full[12] = {0x43, 0x02, 0x02, 0, 0, 0, 0x01, 0x01, 0x00};    /* As minutes, format 2. */
    static const u8 mech[12] = {0xbd, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x08};
    static u8 buffer[2352];
    u32 got;
    if (!q) return XO_DVD_REFUSED;
    for (u32 i = 0; i < sizeof(*q); ++i) ((u8 *)q)[i] = 0;
    halted = 0;
    if (!last.present && xo_dvd_probe()) return last.outcome;
    for (u32 i = 0; i < 5u; ++i) q->revision[i] = last.revision[i];
    q->ready = question(ready, buffer, 0, &got, &q->ready_sense);
    q->events = question(events, buffer, 8, &got, &q->events_sense);
    if (q->events == XO_DVD_OK && got >= 6u) {
        q->media_event = buffer[4] & 15u;
        q->media_status = buffer[5];
    }
    q->config = question(config, buffer, 64, &got, &q->config_sense);
    if (q->config == XO_DVD_OK && got >= 8u) {
        q->profile = be16(buffer + 6);
        if (got >= 12u && !buffer[8] && !buffer[9])                     /* Feature 0: the profiles it knows. */
            for (u32 at = 12; at + 4u <= 12u + buffer[11] && at + 4u <= got && q->profiles_n < 8u; at += 4u)
                q->profiles[q->profiles_n++] = be16(buffer + at);
    }
    q->caps = question(caps, buffer, 64, &got, &q->caps_sense);
    if (q->caps == XO_DVD_OK && got >= 8u) {
        u32 at = 8u + be16(buffer + 6);                                 /* After the blocks' descriptors (none). */
        if (at + 16u <= got && (buffer[at] & 0x3fu) == 0x2au) {
            q->caps_bytes = ((u32)buffer[at + 2] << 24) | ((u32)buffer[at + 3] << 16) | ((u32)buffer[at + 4] << 8)
                          | buffer[at + 5];
            q->max_kbs = be16(buffer + at + 8);
            q->now_kbs = be16(buffer + at + 14);
        }
    }
    q->info = question(info, buffer, 36, &got, &q->info_sense);
    if (q->info == XO_DVD_OK && got >= 9u) {
        q->disc_status = buffer[2];
        q->sessions = buffer[4];
        q->disc_kind = buffer[8];
    }
    q->full = question(full, buffer, 256, &got, &q->full_sense);
    if (q->full == XO_DVD_OK && got >= 4u) {
        u32 listed = be16(buffer) + 2u;
        if (listed > got) listed = got;
        q->full_kind = 0xffffffffu;
        for (u32 at = 4; at + 11u <= listed; at += 11u) {
            q->points++;
            if (buffer[at + 3] == 0xa0u) q->full_kind = buffer[at + 9];      /* A0's PSEC: the disc's kind. */
        }
    }
    q->mech = question(mech, buffer, 8, &got, &q->mech_sense);
    if (q->mech == XO_DVD_OK && got >= 2u) q->mech_state = buffer[1];
    q->data16 = xo_dvd_read(16, buffer);                                /* Read anyway: the drive says why not. */
    q->data16_sense = q->data16 == XO_DVD_OK ? 0u : q->data16 == XO_DVD_TIMEOUT || q->data16 == XO_DVD_STOPPED
                    ? 0xffffffffu : last.sense;
    q->raw16 = xo_dvd_read_raw_many(16, 1, buffer);
    q->raw16_sense = q->raw16 == XO_DVD_OK ? 0u : q->raw16 == XO_DVD_TIMEOUT || q->raw16 == XO_DVD_STOPPED
                   ? 0xffffffffu : last.sense;
    return XO_DVD_OK;
}
