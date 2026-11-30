#ifndef XENONOS_DVD_H
#define XENONOS_DVD_H
#include "xenonos.h"

/* The console's disc drive, read only (docs/DISQUE.md). */
#define XO_DVD_SECTOR_BYTES 2048u

enum {
    XO_DVD_OK, XO_DVD_ABSENT, XO_DVD_TIMEOUT, XO_DVD_REFUSED, XO_DVD_NO_DISC, XO_DVD_NOT_READY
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
};

/* Asks the drive who it is. Returns an XO_DVD_* code. */
u32 xo_dvd_probe(void);
/* Reads one 2048-byte sector. May take up to ten seconds while a disc
 * spins up; the kernel does nothing else meanwhile. */
u32 xo_dvd_read(u32 sector, u8 *out);
const struct xo_dvd_report *xo_dvd_report(void);

/* Device registers one byte wide, and four bytes in the order of the data
 * stream (arch/powerpc/mmio.S; the PC tests supply their own). */
u32 xo_mmio_read8(u32 bus_address);
void xo_mmio_write8(u32 bus_address, u32 value);
u32 xo_mmio_read32be(u32 bus_address);
void xo_mmio_write32be(u32 bus_address, u32 value);

#endif
