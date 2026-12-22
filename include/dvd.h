#ifndef XENONOS_DVD_H
#define XENONOS_DVD_H
#include "xenonos.h"

/* The console's disc drive, read only (docs/DISQUE.md). */
#define XO_DVD_SECTOR_BYTES 2048u
#define XO_DVD_AUDIO_BYTES 2352u         /* One sector of an audio CD: 1/75 s of sound. */
#define XO_DVD_TRACKS 99u
#define XO_DVD_RUN 16u                   /* Sectors one READ may carry (M98): 32 KiB. */

enum {
    XO_DVD_OK, XO_DVD_ABSENT, XO_DVD_TIMEOUT, XO_DVD_REFUSED, XO_DVD_NO_DISC, XO_DVD_NOT_READY,
    XO_DVD_STOPPED,         /* M100: B asked to stop while the drive made the kernel wait. */
    XO_DVD_PENDING          /* V1.82.4: a read without waiting still on its way (xo_dvd_whole_step). */
};

/* What the last operations found, for the log and the screen. */
struct xo_dvd_report {
    u32 outcome;            /* XO_DVD_* of the last call. */
    u32 present;            /* 1 once the drive has answered. */
    u32 status, error;      /* Registers when something went wrong. */
    u32 sense;              /* Key << 16 | code << 8 | qualifier of the last refusal. */
    u32 retries, reads;     /* Reads asked again; sectors read. */
    char model[25];         /* Vendor and product named by the drive. */
    u32 asked, asked_sense; /* Non-zero when the drive would not name itself, and why. */
    u32 commands;           /* READ and READ CD packets sent (M98). */
    u32 speed, speed_sense; /* M99: XO_DVD_* of the last SET CD SPEED (0xffffffff: never), why refused. */
    char revision[5];       /* V1.82.3: its firmware's revision as INQUIRY gives it (bytes 32 to 35). */
};

/* The tracks of a CD. start[tracks] is where the last track ends. */
struct xo_dvd_toc {
    u32 tracks;
    u32 start[XO_DVD_TRACKS + 1u];      /* First sector of each track. */
    u8 data[XO_DVD_TRACKS];             /* 1: a data track, not sound. */
};

/* Reads the list of tracks. Returns an XO_DVD_* code. */
u32 xo_dvd_toc(struct xo_dvd_toc *out);
/* V1.79.0: the same list asked once, without waiting (the menu's notice when a disc is put in): XO_DVD_OK and
 * the tracks, XO_DVD_NO_DISC, XO_DVD_NOT_READY while the disc spins up (to be asked again later), XO_DVD_REFUSED.
 * The same packet as xo_dvd_toc (and, the first time, the question "who are you"). */
u32 xo_dvd_peek(struct xo_dvd_toc *out);
/* V1.82.2: why the last xo_dvd_peek had no list: key << 16 | code << 8 | qualifier, as the drive said it to the
 * REQUEST SENSE that followed (no packet of its own); 0xffffffff when it was not asked. For the journal. */
u32 xo_dvd_peek_sense(void);
/* V1.82.3 (the user's "on ne peut pas créer un petit programme pour forcer des lectures ou des demandes au lecteur
 * pour l'interroger", 18 December 2026): questions of the public standard (MMC) that change nothing, asked once
 * after the tray moved, their answers for the journal (codes only, never what the disc holds). Each: XO_DVD_OK
 * when answered, else why not (its sense: key << 16 | code << 8 | qualifier; 0xffffffff when the drive said
 * nothing). The drive refused SET CD SPEED and START STOP UNIT (05/81/00): neither is asked here. */
struct xo_dvd_quiz {
    char revision[5];
    u32 ready, ready_sense;                     /* TEST UNIT READY (00). */
    u32 events, events_sense;                   /* GET EVENT STATUS NOTIFICATION (4A), the media's, polled: */
    u32 media_event, media_status;              /*   its event (4 bits), its status (bit 1 a disc, bit 0 open). */
    u32 config, config_sense;                   /* GET CONFIGURATION (46): */
    u32 profile, profiles[8], profiles_n;       /*   the current profile (0: none), those the drive knows. */
    u32 caps, caps_sense;                       /* MODE SENSE (10) (5A), page 2A: */
    u32 caps_bytes, max_kbs, now_kbs;           /*   its bytes 2 to 5, the speeds it gives (KB/s). */
    u32 info, info_sense;                       /* READ DISC INFORMATION (51): */
    u32 disc_status, sessions, disc_kind;       /*   byte 2, the sessions, byte 8 (0x20: CD-ROM XA). */
    u32 full, full_sense, points, full_kind;    /* READ TOC, the full table (43, format 2): entries, A0's PSEC. */
    u32 mech, mech_sense, mech_state;           /* MECHANISM STATUS (BD): byte 1 (bit 4: the tray open). */
    u32 data16, data16_sense;                   /* READ (28) of sector 16, */
    u32 raw16, raw16_sense;                     /* and READ CD (BE), the whole sector. */
};
u32 xo_dvd_quiz(struct xo_dvd_quiz *q);
/* Reads one sector of sound (2352 bytes, 588 stereo frames at 44.1 kHz). */
u32 xo_dvd_read_audio(u32 sector, u8 *out);
/* M105: `count` sectors of sound (1 to XO_DVD_RUN) by one READ CD, the same
 * packet with a larger count, taken in the blocks the drive offers. The same
 * retries as xo_dvd_read_many while a disc spins up. Only the copy of a
 * track uses it. */
u32 xo_dvd_read_audio_many(u32 sector, u32 count, u8 *out);
/* V1.82.0: `count` whole sectors (1 to XO_DVD_RUN) of any kind, 2352 bytes each (mark, header, sub-header, data,
 * error codes), by the same READ CD; a drive may refuse it. */
u32 xo_dvd_read_raw_many(u32 sector, u32 count, u8 *out);
/* V1.82.4 (the user's "les 2", 18 December 2026: the PlayStation disc read ahead while its emulator computes): the
 * same READ CD of whole sectors, without keeping the kernel waiting. _begin sends it (count 1 to XO_DVD_RUN; `out`,
 * count * 2352 bytes, must stay until it has ended; `now_ms` the kernel's clock). _step, called between the
 * kernel's other work, takes the block the drive offers if there is one and never waits: XO_DVD_PENDING meanwhile,
 * then XO_DVD_OK or why not (XO_DVD_TIMEOUT after 10 s), and *got the bytes taken so far. _settle waits for its end
 * (10 s at most), the milliseconds waited in *waited (may be 0). Any other command lets it end first. No new
 * packet, no new register: only when its blocks are taken. */
u32 xo_dvd_whole_begin(u32 sector, u32 count, u8 *out, u32 now_ms);
u32 xo_dvd_whole_step(u32 now_ms, u32 *got);
u32 xo_dvd_whole_settle(u32 *waited);

/* Asks the drive who it is. Returns an XO_DVD_* code. */
u32 xo_dvd_probe(void);
/* Reads one 2048-byte sector. May take up to ten seconds while a disc
 * spins up; since M100 the kernel lives meanwhile (xo_dvd_on_idle). */
u32 xo_dvd_read(u32 sector, u8 *out);
/* Reads `count` sectors (1 to XO_DVD_RUN) by one READ (M98), as libxenon's
 * register path does: each sector waited for, a failure between two seen at
 * once. The same retries as xo_dvd_read while a disc spins up. */
u32 xo_dvd_read_many(u32 sector, u32 count, u8 *out);
/* M99, the user's decision: SET CD SPEED, the highest read speed the drive
 * allows; nothing else. Volatile: the drive forgets it when the console is
 * switched off. An XO_DVD_* code. */
u32 xo_dvd_set_speed(void);
/* Waits on the drive since power-on (M99): waits, states read, 1 ms pauses. */
void xo_dvd_waits(u32 out[3]);
/* M100: called about every 20 ms while the drive makes thread 0 wait (a
 * disc spinning up, sectors not yet there): the kernel lives meanwhile.
 * Non-zero to stop: the call under way then ends with XO_DVD_STOPPED. */
typedef u32 (*xo_dvd_idle)(void);
void xo_dvd_on_idle(xo_dvd_idle hook);
/* M100: times the drive said "the disc changed" (sense key 6), since power-on. */
u32 xo_dvd_changes(void);
/* M128: packets the drive took since power-on; its state register read once
 * (as each wait reads it: that acknowledges a request it raised). */
u32 xo_dvd_packets(void);
u32 xo_dvd_status(void);
const struct xo_dvd_report *xo_dvd_report(void);

/* Device registers one byte wide, and four bytes in the order of the data
 * stream (arch/powerpc/mmio.S; the PC tests supply their own). */
u32 xo_mmio_read8(u32 bus_address);
void xo_mmio_write8(u32 bus_address, u32 value);
u32 xo_mmio_read32be(u32 bus_address);
void xo_mmio_write32be(u32 bus_address, u32 value);

#endif
