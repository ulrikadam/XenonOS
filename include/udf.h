#ifndef XENONOS_UDF_H
#define XENONOS_UDF_H
#include "iso.h"

/* Reader for UDF discs (V1.7.0, M136): the same services as kernel/iso.c,
 * for a disc that carries no ISO 9660 volume (written "like a USB flash
 * drive", for instance). One disc at a time, read only: nothing here can
 * write a disc. Folders and files are named by the place of their entry
 * instead of a sector.
 *
 * `last` is the disc's last sector and `session` the first sector of its
 * last session, both from the drive's list of tracks (0 when the drive did
 * not say). Returns XO_FAT_OK, XO_FAT_NO_PARTITION (not a UDF disc),
 * XO_FAT_BAD_GEOMETRY (UDF, but damaged or not handled here) or
 * XO_FAT_READ_ERROR. */
u32 xo_udf_mount(struct xo_fat *volume, xo_iso_read read, u32 last, u32 session);
/* After a mount: whole sectors of a file read by runs; 0 to stop. */
void xo_udf_fast(xo_iso_run run);

/* What the last mount found, for the journal. */
enum {
    XO_UDF_UNTRIED, XO_UDF_RECOGNITION, XO_UDF_ANCHOR, XO_UDF_VOLUME, XO_UDF_BLOCK, XO_UDF_MAPS,
    XO_UDF_SPARING, XO_UDF_VAT, XO_UDF_METADATA, XO_UDF_FILE_SET, XO_UDF_ROOT, XO_UDF_MOUNTED
};
/* Kinds of partition maps, four bits each in `maps` (the first map lowest). */
enum { XO_UDF_MAP_PLAIN = 1, XO_UDF_MAP_VIRTUAL, XO_UDF_MAP_SPARABLE, XO_UDF_MAP_METADATA, XO_UDF_MAP_OTHER = 15 };
struct xo_udf_report {
    u32 stage;          /* XO_UDF_MOUNTED, or the stage it stopped at. */
    u32 recognised;     /* 1 BEA01, 2 NSR02, 4 NSR03, 8 TEA01, 16 CD001, 32 BOOT2, 64 CDW02. */
    u32 anchor;         /* The sector of the anchor taken; 0: none. */
    u32 revision;       /* UDF revision of the logical volume, 0x0102 to 0x0260; 0: not known. */
    u32 maps;           /* XO_UDF_MAP_* of each partition map. */
    u32 sectors;        /* Size of the disc as the drive gave it; 0: not given. */
};
const struct xo_udf_report *xo_udf_report(void);

/* For the measure of the reading: the first sector of the file `file` and
 * how many of its sectors follow it on the disc in a row (65536 at most).
 * Returns 0 on success. */
u32 xo_udf_place(u32 file, u32 *sector, u32 *count);

#endif
