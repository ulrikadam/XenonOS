#ifndef XENONOS_ATAINIT_H
#define XENONOS_ATAINIT_H
#include "xenonos.h"

/* M114: the hard disk's (0) and the drive's (1) controllers prepared by
 * XenonOS, as libxenon's xenon_ata_init and xenon_atapi_init do
 * (kernel/atainit.c, docs/DEMARRAGE-SANS-XELL.md). A trial, by a button, and
 * since M119 once at power-on. */
enum { XO_ATA_OK, XO_ATA_ABSENT, XO_ATA_TROUBLE };   /* TROUBLE: a wait cut. */
enum { XO_ATA_NONE, XO_ATA_DISK, XO_ATA_PACKET };    /* Who answered: IDENTIFY, or INQUIRY. */

struct xo_ata_report {
    u32 code, kind, identify_error, cut;
};

u32 xo_ata_prepare(u32 device, struct xo_ata_report *out);

#endif
