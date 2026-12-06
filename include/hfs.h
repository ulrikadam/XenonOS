#ifndef XENONOS_HFS_H
#define XENONOS_HFS_H
#include "iso.h"

/* Reader for a Mac's discs (V1.13.0, M143): HFS (Inside Macintosh: Files),
 * HFS Plus and HFSX (Apple's Technical Note TN1150), an HFS Plus volume
 * inside an HFS wrapper; at the start of the disc, or in the first
 * Apple_HFS partition of an Apple partition map. The same services as
 * kernel/iso.c. One disc at a time, read only: nothing here can write a
 * disc. Folders and files are named by their catalog node ID; only the
 * data forks are read (a resource fork is never shown).
 *
 * `last` is the disc's last sector, from the drive's list of tracks (0
 * when the drive did not say). Returns XO_FAT_OK, XO_FAT_NO_PARTITION (not
 * a Mac's volume), XO_FAT_BAD_GEOMETRY (a Mac's volume, damaged or not
 * handled here) or XO_FAT_READ_ERROR. */
u32 xo_hfs_mount(struct xo_fat *volume, xo_iso_read read, u32 last);
/* After a mount: whole sectors of a file read by runs; 0 to stop. */
void xo_hfs_fast(xo_iso_run run);

/* What the last mount found, for the journal. */
enum {
    XO_HFS_UNTRIED, XO_HFS_SIGNATURE, XO_HFS_MAP, XO_HFS_HEADER, XO_HFS_EXTENTS, XO_HFS_CATALOG, XO_HFS_ROOT,
    XO_HFS_MOUNTED
};
enum { XO_HFS_KIND_HFS = 1, XO_HFS_KIND_PLUS, XO_HFS_KIND_X, XO_HFS_KIND_WRAPPED };
struct xo_hfs_report {
    u32 stage;          /* XO_HFS_MOUNTED, or the stage it stopped at. */
    u32 kind;           /* XO_HFS_KIND_*; 0: no volume found. */
    u32 mapped;         /* 1: inside an Apple partition map. */
    u32 start;          /* The volume's first 512-byte unit on the disc. */
    u32 block;          /* Bytes of an allocation block. */
    u32 node;           /* Bytes of a node of the catalog. */
    u32 files, folders; /* As the volume counts them. */
};
const struct xo_hfs_report *xo_hfs_report(void);

/* For the measure of the reading: the first sector of the file `file` and
 * how many of its sectors follow it on the disc in a row (65536 at most).
 * Returns 0 on success. */
u32 xo_hfs_place(u32 file, u32 *sector, u32 *count);

#endif
