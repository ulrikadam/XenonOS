/* XBOX.XOA (GPL-2.0): trial program essai_xbe (essais/essai_xbe.py): a program made as a game is, which calls the
 * kernel for what a game needs first and draws a picture that the trial checks point by point.
 *
 * In order: DbgPrint; KeQueryPerformanceFrequency and KeQueryPerformanceCounter; 640 x 480 points of 32 bits taken
 * by MmAllocateContiguousMemory and given to the screen (MmGetPhysicalAddress, AvSetDisplayMode, X8R8G8B8); the
 * file \??\D:\media\motif.bin (a tile of 64 x 64 points, blue, green, red, unused) opened by NtCreateFile and read by
 * NtReadFile, then \??\D:\textes\message.txt; the top half drawn here (red across, green down, blue 0x80); a thread
 * (PsCreateSystemThreadEx) draws the bottom half with the tile repeated, signals an event (KeSetEvent) when half of
 * it is done, and ends; the main thread waits for the event, then for the thread itself (ObReferenceObjectByHandle,
 * KeWaitForSingleObject on its KTHREAD), then draws a white frame of 4 points around everything; the counter read
 * again; the picture stays 6 s (KeDelayExecutionThread); main returns 0: depart.c says "XBOX FIN 0" and calls
 * HalReturnToFirmware(2). Every line is said by DbgPrint in capitals, at most 89 signs (XBOX.XOA copies them to the
 * journal). Returns the failures. */
#include "xboxkrnl.h"

#define WIDE 640u
#define HIGH 480u
#define TILE 64u
#define FRAME 4u

static u32 tile[TILE * TILE];
static char message[128];
static volatile u32 *screen;
static u32 event[4];                    /* a KEVENT: its DISPATCHER_HEADER */
static volatile u32 rows_done, thread_ran;
static int failures;
static struct { u16 length, maximum; u32 buffer; } ostring;
static struct { u32 root, name, attributes; } oattr;

static u32 length_of(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

static u32 attributes_of(const char *path) {
    ostring.length = (u16)length_of(path);
    ostring.maximum = (u16)(ostring.length + 1u);
    ostring.buffer = (u32)path;
    oattr.root = 0;
    oattr.name = (u32)&ostring;
    oattr.attributes = XBOX_OBJ_CASE_INSENSITIVE;
    return (u32)&oattr;
}

static void bad(const char *what, u32 value) {
    DbgPrint("ESSAI XBE : FAUX %s %08X\n", what, value);
    failures++;
}

static u32 crc32(const u8 *p, u32 n) {
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; ++i) {
        crc ^= p[i];
        for (u32 k = 0; k < 8u; ++k) crc = (crc & 1u) ? 0xEDB88320u ^ (crc >> 1) : crc >> 1;
    }
    return ~crc;
}

/* A file of the disc read whole into `out` (at most `room` bytes): NtCreateFile, NtReadFile, NtClose. */
static u32 read_file(const char *path, void *out, u32 room, u32 *opened) {
    u32 h = 0, iosb[2] = {0, 0}, where[2] = {0, 0}, status;
    status = NtCreateFile((u32)&h, XBOX_GENERIC_READ | XBOX_SYNCHRONIZE, attributes_of(path), (u32)iosb, 0,
                          XBOX_FILE_ATTRIBUTE_NORMAL, XBOX_FILE_SHARE_READ, XBOX_FILE_OPEN,
                          XBOX_FILE_SYNCHRONOUS_IO_NONALERT | XBOX_FILE_NON_DIRECTORY_FILE);
    *opened = iosb[1];
    if (status) {
        bad("NTCREATEFILE", status);
        return 0;
    }
    iosb[0] = iosb[1] = 0xFFFFFFFFu;
    status = NtReadFile(h, 0, 0, 0, (u32)iosb, (u32)out, room, (u32)where);
    NtClose(h);
    if (status) {
        bad("NTREADFILE", status);
        return 0;
    }
    return iosb[1];
}

/* The thread: the bottom half, the tile repeated; the event set when half of its rows are drawn. */
static u32 XBOX_STDCALL draw_bottom(u32 context) {
    thread_ran = context;
    for (u32 y = HIGH / 2u; y < HIGH; ++y) {
        volatile u32 *row = screen + y * WIDE;
        const u32 *from = tile + ((y - HIGH / 2u) % TILE) * TILE;
        for (u32 x = 0; x < WIDE; ++x) row[x] = from[x % TILE];
        rows_done++;
        if (rows_done == HIGH / 4u) KeSetEvent((u32)event, 0, 0);
    }
    return 0x600Du;
}

int main(void) {
    u64 frequency, before, after;
    u32 picture, physical, got, opened, crc, thread = 0, id = 0, kthread = 0, status;
    s64 stay = -60000000LL;             /* 6 s, relative, in 100 ns */
    DbgPrint("ESSAI XBE : DEPART\n");
    frequency = KeQueryPerformanceFrequency();
    before = KeQueryPerformanceCounter();
    DbgPrint("ESSAI XBE : KEQUERYPERFORMANCEFREQUENCY %u\n", (u32)frequency);

    picture = MmAllocateContiguousMemory(WIDE * HIGH * 4u);
    if (!picture) {
        bad("MMALLOCATECONTIGUOUSMEMORY", 0);
        return failures;
    }
    physical = MmGetPhysicalAddress(picture);
    if (picture & 0xFFFu) bad("IMAGE PAS ALIGNEE", picture);
    if (picture - physical != 0x80000000u) bad("IMAGE PAS VUE A 0X80000000 + PHYSIQUE", physical);
    DbgPrint("ESSAI XBE : MMALLOCATECONTIGUOUSMEMORY %08X, PHYSIQUE %08X\n", picture, physical);
    screen = (volatile u32 *)picture;
    DbgPrint("ESSAI XBE : MMISADDRESSVALID NV2A %u, IMAGE %u, ZERO %u\n", MmIsAddressValid(XBOX_NV2A),
             MmIsAddressValid(picture), MmIsAddressValid(0));
    AvSetDisplayMode(XBOX_NV2A, 0, 0, XBOX_FMT_LIN_X8R8G8B8, WIDE * 4u, physical);
    DbgPrint("ESSAI XBE : AVSETDISPLAYMODE 640 X 480, X8R8G8B8, 2560 OCTETS PAR LIGNE\n");

    got = read_file("\\??\\D:\\media\\motif.bin", tile, sizeof(tile), &opened);
    crc = crc32((const u8 *)tile, got);
    DbgPrint("ESSAI XBE : NTCREATEFILE MEDIA\\MOTIF.BIN (%u), NTREADFILE %u OCTETS, CRC %08X\n", opened, got, crc);
    if (got != sizeof(tile) || opened != XBOX_FILE_OPENED) bad("MOTIF.BIN", got);
    got = read_file("\\??\\D:\\TEXTES\\Message.TXT", message, sizeof(message) - 1u, &opened);
    message[got] = 0;
    while (got && (message[got - 1u] == '\n' || message[got - 1u] == '\r')) message[--got] = 0;
    DbgPrint("ESSAI XBE : MESSAGE.TXT : %s\n", message);

    for (u32 y = 0; y < HIGH / 2u; ++y) {
        volatile u32 *row = screen + y * WIDE;
        u32 green = y * 255u / (HIGH / 2u - 1u);
        for (u32 x = 0; x < WIDE; ++x) row[x] = ((x * 255u / (WIDE - 1u)) << 16) | (green << 8) | 0x80u;
    }

    KeInitializeEvent((u32)event, XBOX_EVENT_NOTIFICATION_OBJECT, 0);
    status = PsCreateSystemThreadEx((u32)&thread, 0, 16384u, 0, (u32)&id, (u32)draw_bottom, 7, 0, 0, 0);
    if (status) bad("PSCREATESYSTEMTHREADEX", status);
    DbgPrint("ESSAI XBE : PSCREATESYSTEMTHREADEX %08X, FIL NUMERO %u\n", status, id);
    status = ObReferenceObjectByHandle(thread, (u32)&PsThreadObjectType, (u32)&kthread);
    if (status || !kthread) bad("OBREFERENCEOBJECTBYHANDLE", status);
    status = KeWaitForSingleObject((u32)event, 0, 0, 0, 0);
    DbgPrint("ESSAI XBE : KEWAITFORSINGLEOBJECT (EVENEMENT) %08X, LE FIL A FAIT %u LIGNES\n", status, rows_done);
    if (status || rows_done < HIGH / 4u) bad("ATTENTE DE L'EVENEMENT", status);
    status = KeWaitForSingleObject(kthread, 0, 0, 0, 0);
    DbgPrint("ESSAI XBE : KEWAITFORSINGLEOBJECT (FIL) %08X, LE FIL A FAIT %u LIGNES\n", status, rows_done);
    if (status || rows_done != HIGH / 2u || thread_ran != 7u) bad("ATTENTE DU FIL", status);
    ObfDereferenceObject(kthread);
    NtClose(thread);

    for (u32 y = 0; y < HIGH; ++y)
        for (u32 x = 0; x < WIDE; ++x)
            if (x < FRAME || x >= WIDE - FRAME || y < FRAME || y >= HIGH - FRAME) screen[y * WIDE + x] = 0x00FFFFFFu;

    after = KeQueryPerformanceCounter();
    if (after <= before) bad("KEQUERYPERFORMANCECOUNTER", (u32)(after - before));
    DbgPrint("ESSAI XBE : KEQUERYPERFORMANCECOUNTER +%u (%u MICROSECONDES DE LA MACHINE)\n", (u32)(after - before),
             (u32)(after - before) / 733u);
    DbgPrint("ESSAI XBE : IMAGE FINIE, MONTREE 6 S, PUIS HALRETURNTOFIRMWARE ; %u FAUTES\n", (u32)failures);
    KeDelayExecutionThread(0, 0, (u32)&stay);
    return failures;
}
