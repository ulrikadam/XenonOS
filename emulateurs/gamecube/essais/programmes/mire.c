/* GC.XOA (GPL-2.0): the test pattern of the trials ("mire"), a GameCube program written here. */
/* Built by essais/mire.py with Zig for the Gekko (-target powerpc-freestanding-eabi -mcpu=750: integers only, no C
 * library), with essais/programmes/crt0.S and demo_asm.S, made a .dol of three sections (code, constants, data)
 * and a BSS, then run by essais/essai_dol.py (the .dol alone, gc_boot_dol) and essais/essai_disque.py (on a disc
 * image made here, its .dol loaded by our apploader through the boot without the IPL), and by GC.XOA in the kit's
 * simulator. It draws into its XFB (physical 0x00C00000, 640 x 480, YUV 4:2:2: Y0 U Y1 V for two points) a picture
 * whose every point the trials know:
 *   rows   0-119  eight bars of 80 points at full levels: white, yellow, cyan, green, magenta, red, blue, black
 *                 (YUV from RGB by the integer BT.601 formula below, which essais/mire.py repeats);
 *   rows 120-199  a grey ramp, Y = 16 + (219 x + 319) / 639 for point x;
 *   rows 200-279  a checkerboard of 16 x 16 squares, Y 235 and 16, the top left one white;
 *   rows 280-319  vertical lines one point wide: Y 235 on even points, 16 on odd ones;
 *   rows 320-359  the fields its interrupt handler counted: Y 235 on the first 4 x count points (640 at most), Y 64
 *                 after them;
 *   rows 360-479  black (Y 16), with a block of 128 x 96 points at (256, 372): the picture MIRE.BIN that the
 *                 program reads from the disc by the DI (YUV 4:2:2, 24 576 bytes) when the disc's file table
 *                 (left at 0x80000038 by the apploader) names it, else blue (Y 41, U 240, V 110).
 * Grey points have U = V = 128. Then the video interface in NTSC 480i (as essais/programmes/demo.c), the external
 * interrupt at each field (demo_asm.S's handler, copied to 0x500: the fields at physical 0x1804), the decrementer's
 * vector a plain rfi, and a loop that draws the count and waits for the next field on a branch to itself.
 * Its results, at physical 0x1800 (read by the trials through the bench):
 *   +0x00 0x4D495245 ("MIRE")   +0x04 fields counted by the handler   +0x08 the disc: 0 no file table, 1 MIRE.BIN
 *   read, 2 a file table without it, 3 the DI said an error or never ended, 4 a file of the wrong size
 *   +0x0C its bytes read   +0x10 their CRC-32   +0x14 DISR after the read   +0x18 the word at 0x80000000 (the
 *   disc's code)   +0x1C the count the bar shows   +0x20 1 once the picture is drawn and the VI started
 *   +0x24 the arena's top (0x80000034)   +0x28 the file table (0x80000038)   +0x2C the sum of mire_data (.data)
 *   +0x30 the CRC table's word 1 (the BSS, filled at run time).
 * Values from YAGCD (the registers) and the manuals; no code of anyone else's. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define UNCACHED(physical) (0xC0000000u | (physical))
#define R16(address) (*(volatile u16 *)(address))
#define R32(address) (*(volatile u32 *)(address))

#define RESULTS 0x00001800u
#define PICTURE 0x00B00000u                     /* MIRE.BIN read here */
#define XFB 0x00C00000u
#define VI 0xCC002000u
#define PI 0xCC003000u
#define DI 0xCC006000u

#define WIDTH 640u
#define HEIGHT 480u
#define WORDS_A_LINE (WIDTH / 2u)
#define BLOCK_X 256u
#define BLOCK_Y 372u
#define BLOCK_W 128u
#define BLOCK_H 96u
#define BLOCK_BYTES (BLOCK_W * BLOCK_H * 2u)
#define MEM1_BYTES 0x01800000u
#define LIMIT 50000000u                         /* polls before the DI is said not to answer */

enum { R_MAGIC, R_FIELDS, R_DISC, R_BYTES, R_CRC, R_DISR, R_CODE, R_DRAWN, R_READY, R_ARENA, R_FST, R_DATA, R_BSS };
enum { DISC_NONE, DISC_READ, DISC_ABSENT, DISC_ERROR, DISC_SIZE };

extern const u32 irq_handler[], irq_handler_end[];
void wait_field(void);

static volatile u32 *const results = (volatile u32 *)UNCACHED(RESULTS);
static volatile u32 *const xfb = (volatile u32 *)UNCACHED(XFB);

/* The constants (.rodata) and the data (.data) of the .dol's other sections; the CRC table in the BSS. */
static const u8 bars[8][3] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0},
                              {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0}};
static const char wanted[] = "MIRE.BIN";
u32 mire_data[8] = {0x13579BDFu, 0x2468ACE0u, 0x0F1E2D3Cu, 0x4B5A6978u,
                    0x8796A5B4u, 0xC3D2E1F0u, 0x01234567u, 0x89ABCDEFu};
u32 mire_crc_table[256];

/* ---------------------------------------------------------------- colours */
/* BT.601 with Y from 16 to 235, in 1/65536: two points of the same colour as one XFB word (Y U Y V). Every
 * intermediate value stays positive for r, g, b in 0-255. */
static u32 yuv_word(u32 r, u32 g, u32 b) {
    u32 y = ((16u << 16) + 16829u * r + 33039u * g + 6416u * b + 32768u) >> 16;
    u32 u = ((128u << 16) + 28784u * b + 32768u - 9714u * r - 19071u * g) >> 16;
    u32 v = ((128u << 16) + 28784u * r + 32768u - 24103u * g - 4681u * b) >> 16;
    return (y << 24) | (u << 16) | (y << 8) | v;
}

static u32 grey_pair(u32 y0, u32 y1) { return (y0 << 24) | (128u << 16) | (y1 << 8) | 128u; }

/* ---------------------------------------------------------------- CRC-32 (the usual one, as zlib's) */
static void crc_start(void) {
    for (u32 n = 0; n < 256u; ++n) {
        u32 c = n;
        for (u32 k = 0; k < 8u; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        mire_crc_table[n] = c;
    }
}

static u32 crc_of(const volatile u8 *p, u32 n) {
    u32 c = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; ++i) c = mire_crc_table[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return ~c;
}

/* ---------------------------------------------------------------- the disc */
/* The file MIRE.BIN in the file table the apploader left (0x80000038, its largest size at 0x8000003C): 1 and its
 * place on the disc and its size; 0 when there is no table; 2 when the table does not name it. Every entry and
 * name is read inside the table's bytes. */
static u32 file_find(u32 *offset, u32 *bytes) {
    u32 fst = R32(UNCACHED(0x38u)), most = R32(UNCACHED(0x3Cu)), base, count, names;
    if (!fst) return DISC_NONE;
    base = fst & 0x1FFFFFFFu;
    if (base >= MEM1_BYTES || most > MEM1_BYTES - base || most < 12u) return DISC_ABSENT;
    count = R32(UNCACHED(base + 8u));                   /* the root's entry: the number of entries */
    if (!count || count > most / 12u) return DISC_ABSENT;
    names = count * 12u;
    for (u32 i = 1; i < count; ++i) {
        u32 first = R32(UNCACHED(base + 12u * i)), at = names + (first & 0xFFFFFFu), k = 0;
        if (first >> 24) continue;                      /* a directory */
        while (at + k < most && wanted[k] && *(volatile u8 *)UNCACHED(base + at + k) == (u8)wanted[k]) ++k;
        if (wanted[k] || at + k >= most || *(volatile u8 *)UNCACHED(base + at + k)) continue;
        *offset = R32(UNCACHED(base + 12u * i + 4u));
        *bytes = R32(UNCACHED(base + 12u * i + 8u));
        return DISC_READ;
    }
    return DISC_ABSENT;
}

/* `bytes` of the disc from `offset` to the physical address `to` by the DI's DMA, polled: DISR, or all ones when
 * the command never ended. */
static u32 di_read(u32 to, u32 offset, u32 bytes) {
    R32(DI + 0x00u) = 0x54u;                            /* DISR: the three interrupts' causes cleared, masks off */
    R32(DI + 0x08u) = 0xA8000000u;                      /* DICMDBUF0: read */
    R32(DI + 0x0Cu) = offset >> 2;                      /* DICMDBUF1: the offset in words */
    R32(DI + 0x10u) = bytes;                            /* DICMDBUF2: the length */
    R32(DI + 0x14u) = to;                               /* DIMAR */
    R32(DI + 0x18u) = bytes;                            /* DILENGTH */
    R32(DI + 0x1Cu) = 3u;                               /* DICR: DMA, TSTART */
    for (u32 i = 0; i < LIMIT; ++i)
        if (!(R32(DI + 0x1Cu) & 1u)) return R32(DI + 0x00u);
    return 0xFFFFFFFFu;
}

static u32 disc_picture(void) {
    u32 offset = 0, bytes = 0, state = file_find(&offset, &bytes), status;
    if (state != DISC_READ) return state;
    if (bytes != BLOCK_BYTES || (offset & 3u)) return DISC_SIZE;
    status = di_read(PICTURE, offset, bytes);
    results[R_DISR] = status;
    if (status == 0xFFFFFFFFu || (status & 0x04u) || !(status & 0x10u)) return DISC_ERROR;   /* DEINT, or no TCINT */
    results[R_BYTES] = bytes;
    results[R_CRC] = crc_of((const volatile u8 *)UNCACHED(PICTURE), bytes);
    return DISC_READ;
}

/* ---------------------------------------------------------------- the picture */
static void counter_draw(u32 count) {
    u32 lit = count > 160u ? 640u : 4u * count;
    for (u32 y = 320u; y < 360u; ++y)
        for (u32 w = 0; w < WORDS_A_LINE; ++w)
            xfb[y * WORDS_A_LINE + w] = grey_pair(2u * w < lit ? 235u : 64u, 2u * w + 1u < lit ? 235u : 64u);
    results[R_DRAWN] = count;
}

static void pattern_draw(u32 disc) {
    u32 words[8];
    for (u32 i = 0; i < 8u; ++i) words[i] = yuv_word(bars[i][0], bars[i][1], bars[i][2]);
    for (u32 y = 0; y < 120u; ++y)
        for (u32 w = 0; w < WORDS_A_LINE; ++w) xfb[y * WORDS_A_LINE + w] = words[w / 40u];
    for (u32 y = 120u; y < 200u; ++y)
        for (u32 w = 0; w < WORDS_A_LINE; ++w)
            xfb[y * WORDS_A_LINE + w] = grey_pair(16u + (219u * (2u * w) + 319u) / 639u,
                                                  16u + (219u * (2u * w + 1u) + 319u) / 639u);
    for (u32 y = 200u; y < 280u; ++y)
        for (u32 w = 0; w < WORDS_A_LINE; ++w) {
            u32 light = (((2u * w) / 16u + (y - 200u) / 16u) & 1u) ? 16u : 235u;
            xfb[y * WORDS_A_LINE + w] = grey_pair(light, light);
        }
    for (u32 y = 280u; y < 320u; ++y)
        for (u32 w = 0; w < WORDS_A_LINE; ++w) xfb[y * WORDS_A_LINE + w] = grey_pair(235u, 16u);
    counter_draw(0);
    for (u32 y = 360u; y < HEIGHT; ++y)
        for (u32 w = 0; w < WORDS_A_LINE; ++w) xfb[y * WORDS_A_LINE + w] = grey_pair(16u, 16u);
    for (u32 line = 0; line < BLOCK_H; ++line)
        for (u32 w = 0; w < BLOCK_W / 2u; ++w) {
            u32 at = (BLOCK_Y + line) * WORDS_A_LINE + BLOCK_X / 2u + w;
            xfb[at] = disc == DISC_READ ? R32(UNCACHED(PICTURE) + 4u * (line * (BLOCK_W / 2u) + w)) : 0x29F0296Eu;
        }
}

/* ---------------------------------------------------------------- the processor and the video interface */
static void code_written(u32 address, u32 bytes) {
    for (u32 a = address & ~31u; a < address + bytes; a += 32u)
        __asm__ volatile("dcbst 0, %0\n\tsync\n\ticbi 0, %0" : : "r"(a) : "memory");
    __asm__ volatile("sync\n\tisync" : : : "memory");
}

static void vectors_install(void) {
    volatile u32 *to = (volatile u32 *)0x80000500u;
    u32 n = 0;
    for (const u32 *p = irq_handler; p < irq_handler_end && n < 64u; ++p) to[n++] = *p;
    code_written(0x80000500u, n * 4u);
    *(volatile u32 *)0x80000900u = 0x4C000064u;         /* the decrementer's: rfi */
    code_written(0x80000900u, 4u);
}

static void video_start(void) {
    R16(VI + 0x00u) = 0x0F06u;                          /* VTR: 240 lines a field, 6 equalisation half-lines */
    R32(VI + 0x04u) = 0x476901ADu;                      /* HTR0 */
    R32(VI + 0x0Cu) = 0x00030018u;                      /* VTO, VTE */
    R32(VI + 0x10u) = 0x00020019u;
    R16(VI + 0x48u) = 0x2850u;                          /* 40 x 16 points a line, 80 x 32 bytes from a field's line */
    R32(VI + 0x1Cu) = 0x10000000u | (XFB >> 5);         /* TFBL, BFBL: the two fields, a line apart */
    R32(VI + 0x24u) = 0x10000000u | ((XFB + WIDTH * 2u) >> 5);
    R32(VI + 0x30u) = 0x10010001u;                      /* DI0: on, line 1; DI1: on, line 264 */
    R32(VI + 0x34u) = 0x10000000u | (264u << 16) | 1u;
    R16(VI + 0x02u) = 0x0001u;                          /* DCR: on, interlaced, NTSC */
}

static void interrupts_on(void) {
    u32 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    msr |= 0x8000u;
    __asm__ volatile("mtmsr %0\n\tisync" : : "r"(msr) : "memory");
}

int main(void) {
    u32 sum = 0, disc;
    for (u32 i = 0; i < 16u; ++i) results[i] = 0;
    results[R_MAGIC] = 0x4D495245u;
    for (u32 i = 0; i < 8u; ++i) sum += mire_data[i];
    results[R_DATA] = sum;
    crc_start();
    results[R_BSS] = mire_crc_table[1];
    results[R_CODE] = R32(UNCACHED(0x00u));
    results[R_ARENA] = R32(UNCACHED(0x34u));
    results[R_FST] = R32(UNCACHED(0x38u));
    disc = disc_picture();
    results[R_DISC] = disc;
    pattern_draw(disc);
    vectors_install();
    video_start();
    R32(PI + 0x04u) = 0x100u;                           /* INTMR: the video interface only */
    interrupts_on();
    results[R_READY] = 1;
    for (;;) {
        counter_draw(results[R_FIELDS]);
        wait_field();
    }
}
