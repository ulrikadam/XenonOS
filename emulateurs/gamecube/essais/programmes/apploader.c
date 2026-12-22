/* GC.XOA (GPL-2.0): our own apploader, the small program a GameCube disc carries to load its game. */
/* Written here for the trials (essais/ppc.py, default_apploader; built at 0x81200000 without crt0, so it uses
 * no small data and no C library, only its own memory and the slots it is given). The machine (or the boot of
 * src/boot.c, which stands in for the IPL) calls, as YAGCD chapter 13 tells:
 *   apploader_entry(&init, &main, &close): the three functions' addresses written to the three slots;
 *   init(report): `report` kept, and called once with "APPLOADER D ESSAI\n";
 *   main(&dst, &len, &offset), as long as it returns 1: one read of the disc asked at a time, `len` bytes from
 *     byte `offset` to `dst`. In this order: the 0x20 bytes at 0x420 (the .dol's offset, the file table's
 *     offset, size and largest size) into a buffer of its own; the .dol's header (0x100 bytes) into another;
 *     each of the .dol's sections in use (7 of code, then 11 of data) to its address; then, when the file
 *     table is not empty, the table to fst = (the arena's top at 0x80000034, 0x81800000 when 0) minus its
 *     largest size, rounded down to 32, after which 0x80000038 = fst, 0x8000003C = its largest size and
 *     0x80000034 = fst; 0 once nothing is left;
 *   close(): the .dol's entry.
 * The boot part (src/boot.c, essais/essai_demarrage.py) relies on exactly this behaviour. */
typedef unsigned char u8;
typedef unsigned int u32;
typedef void (*report_fn)(const char *text);
typedef void (*init_fn)(report_fn report);
typedef int (*main_fn)(void **dst, u32 *len, u32 *offset);
typedef void *(*close_fn)(void);

enum { ASK_INFO, ASK_HEADER, ASK_SECTIONS, ASK_TABLE, DONE };

static report_fn report;
static u32 step, section;
static u32 info[8] __attribute__((aligned(32)));        /* 0x420: .dol, table, table's size, its largest size */
static u32 header[0x40] __attribute__((aligned(32)));   /* The .dol's header, 0x100 bytes. */

#define WORD(address) (*(volatile u32 *)(address))

static void loader_init(report_fn given) {
    report = given;
    if (report) report("APPLOADER D ESSAI\n");
}

/* The .dol's section n (0-6 code, 7-17 data): its offset in the .dol, its address, its size. */
static void section_of(u32 n, u32 *offset, u32 *address, u32 *size) {
    u32 slot = n < 7u ? n : n - 7u;
    *offset = header[(n < 7u ? 0x00u : 0x1Cu) / 4u + slot];
    *address = header[(n < 7u ? 0x48u : 0x64u) / 4u + slot];
    *size = header[(n < 7u ? 0x90u : 0xACu) / 4u + slot];
}

static int loader_main(void **dst, u32 *len, u32 *offset) {
    switch (step) {
    case ASK_INFO:
        *dst = info;
        *len = 0x20u;
        *offset = 0x420u;
        step = ASK_HEADER;
        return 1;
    case ASK_HEADER:
        *dst = header;
        *len = 0x100u;
        *offset = info[0];
        step = ASK_SECTIONS;
        section = 0;
        return 1;
    case ASK_SECTIONS:
        while (section < 18u) {
            u32 at, address, size;
            section_of(section++, &at, &address, &size);
            if (size) {
                *dst = (void *)address;
                *len = size;
                *offset = info[0] + at;
                return 1;
            }
        }
        step = ASK_TABLE;
        /* fall through */
    case ASK_TABLE:
        step = DONE;
        if (info[2]) {
            u32 top = WORD(0x80000034u), fst;
            if (!top) top = 0x81800000u;
            fst = (top - info[3]) & ~31u;
            *dst = (void *)fst;
            *len = info[2];
            *offset = info[1];
            WORD(0x80000038u) = fst;
            WORD(0x8000003Cu) = info[3];
            WORD(0x80000034u) = fst;
            return 1;
        }
        return 0;
    default:
        return 0;
    }
}

static void *loader_close(void) { return (void *)header[0xE0u / 4u]; }

void apploader_entry(init_fn *init, main_fn *main, close_fn *close) {
    *init = loader_init;
    *main = loader_main;
    *close = loader_close;
}
