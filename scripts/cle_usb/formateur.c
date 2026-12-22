/*
 * FAT32 formatter of the USB key tool (the user's decision, 22 December 2026).
 *
 * It formats a whole USB key the way XenonOS's own reader (kernel/fat.c) and
 * XeLL expect: an MBR with one partition of type 0x0C starting at 1 MiB, a
 * FAT32 volume labelled XENONOS whose data area starts on a MiB too, as
 * Microsoft's FAT specification computes it (fatgen103: two FATs, root
 * directory at cluster 2, FSInfo in sector 1, backups in sectors 6 and 7).
 *
 * Refused: a disk that is not on USB or not removable, the disk that holds
 * Windows, a disk with more than one partition, sectors other than 512 bytes,
 * more than 2 TiB. The volume is locked and dismounted before anything is
 * written; the MBR is written last, once the volume is complete.
 *
 * The same writer formats an image file (fat32_image), for the tests.
 */
#include "formateur.h"

#include <winioctl.h>
#include <stdio.h>
#include <string.h>

#define SECTOR 512u
#define PART_START 2048u
#define MIB_SECTORS 2048u

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

int fat32_layout(uint64_t disk_sectors, fat32_layout_t *l) {
    memset(l, 0, sizeof *l);
    l->disk_sectors = disk_sectors;
    if (disk_sectors < PART_START + 2u * MIB_SECTORS) return FMT_TOO_SMALL;
    uint64_t part = (disk_sectors - PART_START) / MIB_SECTORS * MIB_SECTORS;
    if (part > 0xFFFFF800ull) return FMT_TOO_BIG;
    uint64_t bytes = part * SECTOR;
    /* Cluster sizes as Windows chooses them: 4 KiB up to 8 GiB, then 8, 16, and 32 KiB above 32 GiB. */
    uint32_t per = bytes <= (8ull << 30) ? 8 : bytes <= (16ull << 30) ? 16 : bytes <= (32ull << 30) ? 32 : 64;
    for (;;) {
        uint64_t half = (256ull * per + 2) / 2;
        uint64_t fat = (part - 32 + half - 1) / half;           /* fatgen103, with 32 reserved sectors */
        uint64_t system = 32 + 2 * fat;
        uint32_t reserved = 32 + (uint32_t)((MIB_SECTORS - system % MIB_SECTORS) % MIB_SECTORS);
        system = reserved + 2 * fat;                            /* more reserved sectors: the FAT stays big enough */
        uint64_t clusters = system < part ? (part - system) / per : 0;
        if (clusters < 65525) {
            if (per > 1) { per /= 2; continue; }
            return FMT_TOO_SMALL;
        }
        if (clusters > 0x0FFFFFF5ull) return FMT_TOO_BIG;
        if (fat * (SECTOR / 4) < clusters + 2 || fat > 0x00400000ull) return FMT_TOO_BIG;
        l->part_start = PART_START;
        l->part_sectors = (uint32_t)part;
        l->per_cluster = per;
        l->reserved = reserved;
        l->fat_sectors = (uint32_t)fat;
        l->clusters = (uint32_t)clusters;
        return FMT_OK;
    }
}

static int put(HANDLE h, uint64_t sector, const void *data, uint32_t count) {
    LARGE_INTEGER at;
    at.QuadPart = (LONGLONG)(sector * SECTOR);
    DWORD done = 0;
    return SetFilePointerEx(h, at, NULL, FILE_BEGIN) && WriteFile(h, data, count * SECTOR, &done, NULL) &&
           done == count * SECTOR;
}

static int zero(HANDLE h, uint64_t sector, uint64_t count, const uint8_t *zeros) {
    while (count) {
        uint32_t n = count > MIB_SECTORS ? MIB_SECTORS : (uint32_t)count;
        if (!put(h, sector, zeros, n)) return 0;
        sector += n;
        count -= n;
    }
    return 1;
}

static void chs(uint8_t *p, uint64_t lba) {
    uint64_t cylinder = lba / (255 * 63);
    if (cylinder > 1023) { p[0] = 0xFE; p[1] = 0xFF; p[2] = 0xFF; return; }
    p[0] = (uint8_t)(lba / 63 % 255);
    p[1] = (uint8_t)((lba % 63 + 1) | ((cylinder >> 2) & 0xC0));
    p[2] = (uint8_t)cylinder;
}

int fat32_write(HANDLE h, const fat32_layout_t *l, uint32_t volume_id, DWORD *error) {
    uint8_t *zeros = VirtualAlloc(NULL, MIB_SECTORS * SECTOR, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t *s = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    int ok = zeros && s;
    uint64_t part = l->part_start, fat1 = part + l->reserved, fat2 = fat1 + l->fat_sectors;
    uint64_t data = fat2 + l->fat_sectors, end = part + l->part_sectors;

    /* Wipe what could still look like an old file system or partition table. */
    ok = ok && zero(h, 1, PART_START - 1, zeros);
    if (ok && l->disk_sectors > end) {
        uint64_t from = l->disk_sectors - 34 > end ? l->disk_sectors - 34 : end;   /* a backup GPT */
        ok = zero(h, from, l->disk_sectors - from, zeros);
    }
    ok = ok && zero(h, part, l->reserved, zeros);
    ok = ok && zero(h, fat1, 2ull * l->fat_sectors, zeros);
    ok = ok && zero(h, data, l->per_cluster, zeros);                               /* the root directory */

    if (ok) {                                                                       /* boot sector */
        memset(s, 0, SECTOR);
        s[0] = 0xEB; s[1] = 0x58; s[2] = 0x90;
        memcpy(s + 3, "MSWIN4.1", 8);
        put16(s + 11, SECTOR);
        s[13] = (uint8_t)l->per_cluster;
        put16(s + 14, l->reserved);
        s[16] = 2;                                                                  /* two FATs */
        s[21] = 0xF8;                                                               /* fixed media */
        put16(s + 24, 63);
        put16(s + 26, 255);
        put32(s + 28, l->part_start);                                               /* hidden sectors */
        put32(s + 32, l->part_sectors);
        put32(s + 36, l->fat_sectors);
        put32(s + 44, 2);                                                           /* root directory cluster */
        put16(s + 48, 1);                                                           /* FSInfo */
        put16(s + 50, 6);                                                           /* backup boot sector */
        s[64] = 0x80;
        s[66] = 0x29;
        put32(s + 67, volume_id);
        memcpy(s + 71, "XENONOS    ", 11);
        memcpy(s + 82, "FAT32   ", 8);
        s[90] = 0xF4; s[91] = 0xEB; s[92] = 0xFD;                                   /* not bootable: halt */
        s[510] = 0x55; s[511] = 0xAA;
        ok = put(h, part, s, 1) && put(h, part + 6, s, 1);
    }
    if (ok) {                                                                       /* FSInfo */
        memset(s, 0, SECTOR);
        put32(s, 0x41615252);
        put32(s + 484, 0x61417272);
        put32(s + 488, l->clusters - 1);                                            /* the root takes one */
        put32(s + 492, 3);
        s[510] = 0x55; s[511] = 0xAA;
        ok = put(h, part + 1, s, 1) && put(h, part + 7, s, 1);
    }
    if (ok) {                                                                       /* third boot sector */
        memset(s, 0, SECTOR);
        s[510] = 0x55; s[511] = 0xAA;
        ok = put(h, part + 2, s, 1) && put(h, part + 8, s, 1);
    }
    if (ok) {                                                                       /* the FATs' first entries */
        memset(s, 0, SECTOR);
        put32(s, 0x0FFFFFF8);
        put32(s + 4, 0x0FFFFFFF);
        put32(s + 8, 0x0FFFFFFF);                                                   /* the root: one cluster */
        ok = put(h, fat1, s, 1) && put(h, fat2, s, 1);
    }
    if (ok) {                                                                       /* the volume label */
        memset(s, 0, SECTOR);
        memcpy(s, "XENONOS    ", 11);
        s[11] = 0x08;
        ok = put(h, data, s, 1);
    }
    ok = ok && FlushFileBuffers(h);
    if (ok) {                                                                       /* the MBR, last */
        memset(s, 0, SECTOR);
        put32(s + 440, volume_id);
        uint8_t *e = s + 446;
        chs(e + 1, l->part_start);
        e[4] = 0x0C;                                                                /* FAT32, LBA */
        chs(e + 5, end - 1);
        put32(e + 8, l->part_start);
        put32(e + 12, l->part_sectors);
        s[510] = 0x55; s[511] = 0xAA;
        ok = put(h, 0, s, 1) && FlushFileBuffers(h);
    }
    if (!ok && error) *error = GetLastError();
    if (zeros) VirtualFree(zeros, 0, MEM_RELEASE);
    if (s) VirtualFree(s, 0, MEM_RELEASE);
    return ok ? FMT_OK : FMT_IO;
}

int fat32_image(const wchar_t *path, uint64_t mib, fat32_layout_t *l, DWORD *error) {
    int code = fat32_layout(mib * MIB_SECTORS, l);
    if (code) return code;
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { if (error) *error = GetLastError(); return FMT_IO; }
    DWORD got;
    DeviceIoControl(h, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &got, NULL);            /* big images stay small */
    LARGE_INTEGER size;
    size.QuadPart = (LONGLONG)(mib << 20);
    if (!SetFilePointerEx(h, size, NULL, FILE_BEGIN) || !SetEndOfFile(h)) {
        if (error) *error = GetLastError();
        CloseHandle(h);
        return FMT_IO;
    }
    code = fat32_write(h, l, 0x58454E4Fu, error);
    CloseHandle(h);
    return code;
}

/* The disk a drive letter is on; only one extent is accepted. */
int fat32_disk_of(wchar_t letter, uint32_t *disk_number) {
    wchar_t name[8];
    swprintf(name, 8, L"\\\\.\\%lc:", letter);
    HANDLE v = CreateFileW(name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (v == INVALID_HANDLE_VALUE) return 0;
    VOLUME_DISK_EXTENTS extents;
    DWORD got = 0;
    BOOL ok = DeviceIoControl(v, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &extents, sizeof extents, &got, NULL);
    CloseHandle(v);
    if (!ok || extents.NumberOfDiskExtents != 1) return 0;
    *disk_number = extents.Extents[0].DiskNumber;
    return 1;
}

int fat32_drive(wchar_t letter, fat32_layout_t *l, uint32_t *disk_number, DWORD *error) {
    wchar_t name[32], root[4] = {letter, L':', L'\\', 0}, windows[MAX_PATH];
    uint32_t disk = 0, system_disk = 0xFFFFFFFFu;
    DWORD got = 0;
    if (GetDriveTypeW(root) != DRIVE_REMOVABLE) return FMT_NOT_USB;
    if (!fat32_disk_of(letter, &disk)) return FMT_PARTS;
    if (GetWindowsDirectoryW(windows, MAX_PATH) && windows[1] == L':' && fat32_disk_of(windows[0], &system_disk) &&
        system_disk == disk)
        return FMT_SYSTEM;

    swprintf(name, 32, L"\\\\.\\PhysicalDrive%u", disk);
    HANDLE d = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                           0, NULL);
    if (d == INVALID_HANDLE_VALUE) {
        if (error) *error = GetLastError();
        return GetLastError() == ERROR_ACCESS_DENIED ? FMT_NEED_ADMIN : FMT_IO;
    }
    int code = FMT_OK;
    uint8_t buffer[8192];

    /* On USB, nothing else. */
    STORAGE_PROPERTY_QUERY query;
    memset(&query, 0, sizeof query);
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;
    if (!DeviceIoControl(d, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, buffer, sizeof buffer, &got, NULL) ||
        ((STORAGE_DEVICE_DESCRIPTOR *)buffer)->BusType != BusTypeUsb)
        code = FMT_NOT_USB;

    /* 512-byte sectors, and the size. */
    if (!code) {
        if (!DeviceIoControl(d, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, buffer, sizeof buffer, &got, NULL))
            code = FMT_IO;
        else if (((DISK_GEOMETRY_EX *)buffer)->Geometry.BytesPerSector != SECTOR)
            code = FMT_SECTOR;
        else
            code = fat32_layout((uint64_t)((DISK_GEOMETRY_EX *)buffer)->DiskSize.QuadPart / SECTOR, l);
    }

    /* One partition at most: the volume we lock is then everything on the disk. */
    if (!code && DeviceIoControl(d, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, buffer, sizeof buffer, &got, NULL)) {
        DRIVE_LAYOUT_INFORMATION_EX *layout = (DRIVE_LAYOUT_INFORMATION_EX *)buffer;
        DWORD used = 0;
        for (DWORD i = 0; i < layout->PartitionCount; i++)
            if (layout->PartitionEntry[i].PartitionLength.QuadPart > 0 &&
                (layout->PartitionStyle != PARTITION_STYLE_MBR || layout->PartitionEntry[i].Mbr.PartitionType != 0))
                used++;
        if (used > 1) code = FMT_PARTS;
    }

    HANDLE v = INVALID_HANDLE_VALUE;
    if (!code) {
        swprintf(name, 32, L"\\\\.\\%lc:", letter);
        v = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                        NULL);
        if (v == INVALID_HANDLE_VALUE) code = GetLastError() == ERROR_ACCESS_DENIED ? FMT_NEED_ADMIN : FMT_IO;
    }
    if (!code) {
        int locked = 0;
        for (int tries = 0; tries < 20 && !locked; tries++) {
            locked = DeviceIoControl(v, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &got, NULL);
            if (!locked) Sleep(250);
        }
        if (!locked) code = FMT_BUSY;
        else DeviceIoControl(v, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &got, NULL);
    }
    if (!code) code = fat32_write(d, l, GetTickCount() ^ (disk << 24) ^ 0x58454E4Fu, error);
    if (!code) DeviceIoControl(d, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &got, NULL);
    CloseHandle(d);
    if (v != INVALID_HANDLE_VALUE) {
        DeviceIoControl(v, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &got, NULL);
        CloseHandle(v);
    }
    if (disk_number) *disk_number = disk;
    return code;
}
