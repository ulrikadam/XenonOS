#include "disk.h"
#include "usb.h"
#include "dvd.h"
#include "iso.h"

static struct xo_fat volume;
static u32 mounted_generation, mount_result;

struct xo_fat *xo_disk_volume(u32 *problem) {
    u32 generation = xo_usb_storage_generation();
    if (!generation) {
        mounted_generation = 0;
        volume.mounted = 0;
        if (problem) *problem = XO_DISK_NO_KEY;
        return 0;
    }
    if (generation != mounted_generation) {
        mount_result = xo_fat_mount(&volume, xo_usb_storage_read);
        mounted_generation = generation;
    }
    if (problem) *problem = mount_result;
    return mount_result ? 0 : &volume;
}

/* ---- the disc in the drive ---- */

static struct xo_fat disc;
static u32 on_disc, disc_ready, disc_tried, disc_problem;

static u32 disc_sector(u32 sector, u8 *out) { return xo_dvd_read(sector, out); }

void xo_disk_select(u32 use_disc) {
    on_disc = use_disc != 0;
    disc_ready = 0;
    disc.mounted = 0;
}

u32 xo_disk_on_disc(void) { return on_disc; }

u32 xo_disk_disc_problem(void) { return disc_problem; }

u32 xo_disk_disc_tried(void) {
    u32 tried = disc_tried;
    disc_tried = 0;
    return tried;
}

struct xo_fat *xo_disk_current(u32 *problem) {
    if (!on_disc) return xo_disk_volume(problem);
    if (problem) *problem = 0;
    if (disc_ready) return &disc;
    disc_tried = 1;
    u32 code = xo_dvd_probe();
    u32 format = 0;
    if (!code) format = xo_iso_mount(&disc, disc_sector);
    if (!code && !format) {
        disc_ready = 1;
        disc_problem = 0;
        return &disc;
    }
    disc.mounted = 0;
    u32 drive = xo_dvd_report()->outcome;
    if (code) disc_problem = code == XO_DVD_ABSENT ? XO_DISK_NO_DRIVE : XO_DISK_DRIVE_ERROR;
    else if (drive == XO_DVD_NO_DISC || drive == XO_DVD_NOT_READY) disc_problem = XO_DISK_NO_DISC;
    /* "Illegal mode for this track": what the drive answers when asked for
     * data on an audio CD (observed on a Trinity). */
    else if (drive == XO_DVD_REFUSED && (xo_dvd_report()->sense >> 8) == 0x0564u)
        disc_problem = 300u + XO_FAT_NO_PARTITION;
    else if (drive) disc_problem = XO_DISK_DRIVE_ERROR;
    else disc_problem = 300u + format;
    if (problem) *problem = disc_problem;
    return 0;
}

u32 xo_disk_write(u32 lba, const u8 *data) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !data) return 1;
    u32 sectors = fs->cluster_count * fs->sectors_per_cluster;
    if (lba < fs->data_lba || lba - fs->data_lba >= sectors) return 1;
    return xo_usb_storage_write(lba, data);
}
