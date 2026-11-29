#include "disk.h"
#include "usb.h"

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

u32 xo_disk_write(u32 lba, const u8 *data) {
    u32 problem = 0;
    struct xo_fat *fs = xo_disk_volume(&problem);
    if (!fs || !data) return 1;
    u32 sectors = fs->cluster_count * fs->sectors_per_cluster;
    if (lba < fs->data_lba || lba - fs->data_lba >= sectors) return 1;
    return xo_usb_storage_write(lba, data);
}
