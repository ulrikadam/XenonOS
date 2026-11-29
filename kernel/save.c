#include "save.h"
#include "app.h"

/* Layout of the save sector, little-endian:
 *   0 "XOSV"   4 version (1)   8 payload length   12 FNV-1a of the payload
 *  16 payload, then zeros up to 512.
 * A write only ever goes to the first sector of a file that was found by
 * name, is exactly one sector long, is not read-only, and currently holds
 * either zeros or a save: nothing else on the key can be reached from here.
 */
#define MAGIC 0x56534f58u               /* "XOSV" */
#define VERSION 1u

static u32 get32(const u8 *p) {
    return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void put32(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

static u32 checksum(const u8 *data, u32 length) {
    u32 hash = 2166136261u;
    for (u32 i = 0; i < length; ++i) hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

u32 xo_save_name(const char *program, char *out) {
    u32 length = 0;
    if (!program || !out) return 1;
    while (program[length]) ++length;
    if (length < 5u || length >= XO_FAT_NAME_BYTES || program[length - 4u] != '.') return 1;
    for (u32 i = 0; i < length - 3u; ++i) out[i] = program[i];
    out[length - 3u] = 'S';
    out[length - 2u] = 'A';
    out[length - 1u] = 'V';
    out[length] = 0;
    return 0;
}

/* 0 = valid save, XO_SAVE_EMPTY = all zeros, XO_SAVE_FOREIGN otherwise. */
static u32 classify(const u8 *sector) {
    u32 length = get32(sector + 8);
    if (get32(sector) == MAGIC && get32(sector + 4) == VERSION && length <= XO_SAVE_MAX
        && get32(sector + 12) == checksum(sector + 16, length)) return XO_SAVE_OK;
    for (u32 i = 0; i < XO_SAVE_FILE_BYTES; ++i)
        if (sector[i]) return XO_SAVE_FOREIGN;
    return XO_SAVE_EMPTY;
}

/* Finds the file and reads its only sector. *lba receives where it lives. */
static u32 locate(struct xo_fat *fs, u32 directory, const char *name, u8 *sector, u32 *lba) {
    struct xo_fat_entry file;
    u32 done = 0;
    if (xo_app_find(fs, directory, name, &file)) return XO_SAVE_ABSENT;
    if (file.size != XO_SAVE_FILE_BYTES) return XO_SAVE_WRONG_SIZE;
    if (file.attributes & 0x01u) return XO_SAVE_READ_ONLY;
    if (xo_fat_file_sector(fs, file.cluster, lba)) return XO_SAVE_IO_ERROR;
    if (xo_fat_read(fs, file.cluster, file.size, 0, sector, XO_SAVE_FILE_BYTES, &done)
        || done != XO_SAVE_FILE_BYTES) return XO_SAVE_IO_ERROR;
    return XO_SAVE_OK;
}

u32 xo_save_read(struct xo_fat *fs, u32 directory, const char *name,
                 u8 *out, u32 capacity, u32 *length) {
    u8 sector[XO_SAVE_FILE_BYTES];
    u32 lba = 0;
    if (length) *length = 0;
    if (!fs || !name || !length || (capacity && !out)) return XO_SAVE_BAD_ARGUMENT;
    u32 error = locate(fs, directory, name, sector, &lba);
    if (error) return error;
    error = classify(sector);
    if (error) return error;
    *length = get32(sector + 8);
    for (u32 i = 0; i < *length && i < capacity; ++i) out[i] = sector[16u + i];
    return XO_SAVE_OK;
}

u32 xo_save_write(struct xo_fat *fs, u32 directory, const char *name,
                  const u8 *data, u32 length, xo_sector_write write) {
    u8 sector[XO_SAVE_FILE_BYTES], check[XO_SAVE_FILE_BYTES];
    u32 lba = 0;
    if (!fs || !name || !write || (length && !data)) return XO_SAVE_BAD_ARGUMENT;
    if (length > XO_SAVE_MAX) return XO_SAVE_TOO_LONG;
    u32 error = locate(fs, directory, name, sector, &lba);
    if (error) return error;
    /* Whatever is there now must be ours (or blank): a file that merely
     * happens to be 512 bytes long is left alone. */
    if (classify(sector) == XO_SAVE_FOREIGN) return XO_SAVE_FOREIGN;
    for (u32 i = 0; i < XO_SAVE_FILE_BYTES; ++i) sector[i] = 0;
    put32(sector, MAGIC);
    put32(sector + 4, VERSION);
    put32(sector + 8, length);
    for (u32 i = 0; i < length; ++i) sector[16u + i] = data[i];
    put32(sector + 12, checksum(sector + 16, length));
    if (write(lba, sector)) {
        xo_fat_forget(fs);
        return XO_SAVE_IO_ERROR;
    }
    xo_fat_forget(fs);                  /* The cached copy is out of date. */
    if (fs->read(lba, check)) return XO_SAVE_IO_ERROR;
    for (u32 i = 0; i < XO_SAVE_FILE_BYTES; ++i)
        if (check[i] != sector[i]) return XO_SAVE_VERIFY_FAILED;
    return XO_SAVE_OK;
}
