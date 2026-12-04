#ifndef XENONOS_HDD_H
#define XENONOS_HDD_H
#include "xenonos.h"

/* The console's internal hard disk (docs/DISQUE-DUR.md): read, and since
 * M88 written one sector at a time, only while the kernel holds the gate
 * open for the one operation confirmed on screen, only inside the data
 * partition. */
#define XO_HDD_SECTOR_BYTES 512u

enum { XO_HDD_OK, XO_HDD_ABSENT, XO_HDD_TIMEOUT, XO_HDD_REFUSED, XO_HDD_UNSUPPORTED };

struct xo_hdd_report {
    u32 outcome, present;
    u32 status, error;      /* Registers when something went wrong. */
    u32 sectors, reads;     /* Size of the disk; sectors read so far. */
    char model[41];         /* Model named by the disk. Never its serial number. */
};

/* Asks the disk who it is and how large. Returns an XO_HDD_* code. */
u32 xo_hdd_probe(void);
/* Reads one 512-byte sector. May take seconds if the disk was asleep. */
u32 xo_hdd_read(u32 sector, u8 *out);
const struct xo_hdd_report *xo_hdd_report(void);
/* The disk's state register, read once; nothing is sent. Reading it
 * acknowledges a request the disk has raised (M86). */
u32 xo_hdd_status(void);
/* Commands given to the disk since power-on (M86). */
u32 xo_hdd_commands(void);
/* Writing (M88): the gate, closed at power-on; one sector, refused
 * (XO_HDD_REFUSED, nothing sent) while the gate is closed or outside the
 * data partition; sectors written since power-on. */
void xo_hdd_write_gate(u32 open);
u32 xo_hdd_write(u32 sector, const u8 *data);
u32 xo_hdd_written(void);
/* M94: `count` sectors (1 to 32) in one command, as libxenon reads and
 * writes them; writing behind the same gate, the whole run inside the
 * data partition. */
u32 xo_hdd_read_many(u32 sector, u32 count, u8 *out);
u32 xo_hdd_write_many(u32 sector, u32 count, const u8 *data);
/* M93: the driver's waits since power-on: how many, states read in
 * them, pauses of a millisecond. */
void xo_hdd_waits(u32 out[3]);

#endif
