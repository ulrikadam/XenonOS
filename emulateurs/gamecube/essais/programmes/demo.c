/* GC.XOA (GPL-2.0): our homebrew demonstration for the GameCube, the integration program of the trials. */
/* Built by essais/construire.py as build/DEMO.DOL (essais/ppc.py: cc, then program_dol), run on the PC bench
 * (essais/essai_banc.py) and by GC.XOA on the console. It never uses the bench's host calls (illegal on a real
 * machine and in GC.XOA): it keeps its results in low memory the OS leaves free, physical 0x1800 (0x80001800):
 *   +0x00 0x44454D4F ("DEMO")        +0x04 fields counted by its interrupt handler
 *   +0x08 the last pad word (channel 0's INBUFH)
 *   +0x0C ARAM check (1: what came back equals what went)
 *   +0x10 DSP check (1: the ROM's mail seen; 2: the task's TASK_INIT too)
 *   +0x14 GX check (1: the pixel engine's finish seen)   +0x18 paired singles (1: right)
 *   +0x1C, +0x20 the square's x and y.
 * Once at the start: the paired singles (paires.S), the DSP's handshake by polling (reset; its ROM's mail; the
 * five boot mails of a 1 KiB stand-in microcode; TASK_INIT), an ARAM round trip of 4 KiB (MEM1 -> ARAM 0x10000
 * -> another buffer, ARINT polled), the graphics FIFO (the gather pipe, the PI's and CP's FIFO on the same
 * 64 KiB: CP, XF and BP loads, a quad of 4 vertices, a display list called, BP 0x45, the finish polled), and a
 * 440 Hz sine played by the AI DMA at 32 kHz (one block of 800 stereo frames, 11 periods exactly, repeated).
 * Then the video interface in NTSC 480i on an XFB at physical 0x00C00000 showing eight colour bars (75 %) and a
 * 32 x 32 white square that the pad's main stick moves, the external interrupt at each field (demo_asm.S,
 * copied to 0x500), and a loop that waits for the next field on a branch to itself. Values from YAGCD
 * chapter 5 (the registers) and the manuals; no code of anyone else's. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef short s16;

#define UNCACHED(physical) (0xC0000000u | (physical))
#define R16(address) (*(volatile u16 *)(address))
#define R32(address) (*(volatile u32 *)(address))

/* Physical places in MEM1 used by the demonstration (above its own image, below the boot's). */
#define RESULTS 0x00001800u
#define SOUND 0x00B00000u                       /* 3200 bytes */
#define ARAM_FROM 0x00B10000u                   /* 4 KiB, and its copy back */
#define ARAM_BACK 0x00B20000u
#define UCODE 0x00B30000u                       /* 1 KiB */
#define FIFO 0x00B40000u                        /* 64 KiB */
#define LIST 0x00B60000u                        /* 32 bytes */
#define PAIRS 0x00B70000u                       /* 4 x 2 bytes */
#define XFB 0x00C00000u                         /* 640 x 480 x 2 bytes */
#define ARAM_AT 0x00010000u

/* The devices' registers. */
#define CP 0xCC000000u
#define PE 0xCC001000u
#define VI 0xCC002000u
#define PI 0xCC003000u
#define DSP 0xCC005000u
#define SI 0xCC006400u
#define AI 0xCC006C00u
#define WGP 0xCC008000u

#define WIDTH 640u
#define HEIGHT 480u
#define WORDS_A_LINE (WIDTH / 2u)               /* two points a word: Y0 U Y1 V */
#define SQUARE 32u
#define LIMIT 20000000u                         /* polls before a device is said not to answer */

extern const u32 irq_handler[], irq_handler_end[];
void wait_field(void);
void paired_singles(const u8 *a, const u8 *b, const u8 *c, u8 *out);

static volatile u32 *const results = (volatile u32 *)UNCACHED(RESULTS);
static u32 bar_word[8];

/* ---------------------------------------------------------------- the processor */
static void code_written(u32 address, u32 bytes) {
    for (u32 a = address & ~31u; a < address + bytes; a += 32u)
        __asm__ volatile("dcbst 0, %0\n\tsync\n\ticbi 0, %0" : : "r"(a) : "memory");
    __asm__ volatile("sync\n\tisync" : : : "memory");
}

/* The external interrupt's handler at 0x500 and a return at 0x900 (the decrementer's), through the cached
 * mapping, then out of the data cache and into the instruction cache. */
static void vectors_install(void) {
    volatile u32 *to = (volatile u32 *)0x80000500u;
    u32 n = 0;
    for (const u32 *p = irq_handler; p < irq_handler_end && n < 64u; ++p) to[n++] = *p;
    code_written(0x80000500u, n * 4u);
    *(volatile u32 *)0x80000900u = 0x4C000064u;         /* rfi */
    code_written(0x80000900u, 4u);
}

static void hid2_set(void) {                            /* quantized loads, gather pipe, paired singles */
    u32 v;
    __asm__ volatile("mfspr %0, 920" : "=r"(v));
    v |= 0xE0000000u;
    __asm__ volatile("mtspr 920, %0\n\tisync" : : "r"(v) : "memory");
}

static void interrupts_on(void) {
    u32 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    msr |= 0x8000u;
    __asm__ volatile("mtmsr %0\n\tisync" : : "r"(msr) : "memory");
}

/* ---------------------------------------------------------------- paired singles */
static u32 pairs_check(void) {
    volatile u8 *p = (volatile u8 *)UNCACHED(PAIRS);
    static const u8 start[8] = {10, 20, 3, 4, 1, 2, 0, 0};
    for (u32 i = 0; i < 8u; ++i) p[i] = start[i];
    paired_singles((const u8 *)p, (const u8 *)p + 2, (const u8 *)p + 4, (u8 *)p + 6);
    return p[6] == 82u && p[7] == 31u;
}

/* ---------------------------------------------------------------- the DSP */
static u32 mail_from_dsp(u32 *mail) {
    for (u32 i = 0; i < LIMIT; ++i) {
        u32 high = R16(DSP + 0x04u);
        if (high & 0x8000u) {
            *mail = (high << 16) | R16(DSP + 0x06u);
            return 1;
        }
    }
    return 0;
}

static u32 mail_to_dsp(u32 mail) {
    u32 i = 0;
    while (R16(DSP + 0x00u) & 0x8000u)                  /* the one before taken first */
        if (++i == LIMIT) return 0;
    R16(DSP + 0x00u) = (u16)(mail >> 16);
    R16(DSP + 0x02u) = (u16)mail;
    return 1;
}

static u32 dsp_check(void) {
    static const u32 boot[10] = {0x80F3A001u, UCODE, 0x80F3C002u, 0, 0x80F3A002u, 1024u, 0x80F3B002u, 0,
                                 0x80F3D001u, 0x10u};
    volatile u8 *code = (volatile u8 *)UNCACHED(UCODE);
    u32 mail = 0;
    R16(DSP + 0x0Au) = 0x0805u;                         /* INIT, HALT, RES: reset and halted, */
    R16(DSP + 0x0Au) = 0x0800u;                         /* then let go: its ROM starts */
    if (!mail_from_dsp(&mail) || mail != 0x8071FEEDu) return 0;
    for (u32 i = 0; i < 1024u; ++i) code[i] = (u8)(i * 7u + 3u);
    for (u32 i = 0; i < 10u; ++i)
        if (!mail_to_dsp(boot[i])) return 1;
    return mail_from_dsp(&mail) && mail == 0xDCD10000u ? 2u : 1u;
}

/* ---------------------------------------------------------------- the ARAM */
static u32 aram_dma(u32 memory, u32 aram, u32 bytes, u32 to_memory) {
    u32 count = bytes | (to_memory ? 0x80000000u : 0u);
    R16(DSP + 0x20u) = (u16)(memory >> 16);
    R16(DSP + 0x22u) = (u16)memory;
    R16(DSP + 0x24u) = (u16)(aram >> 16);
    R16(DSP + 0x26u) = (u16)aram;
    R16(DSP + 0x28u) = (u16)(count >> 16);
    R16(DSP + 0x2Au) = (u16)count;                      /* the low half starts it */
    for (u32 i = 0; i < LIMIT; ++i) {
        u32 csr = R16(DSP + 0x0Au);
        if (csr & 0x20u) {                              /* ARINT: done; cleared by writing it, nothing else */
            R16(DSP + 0x0Au) = (u16)((csr & ~0xABu) | 0x20u);
            return 1;
        }
    }
    return 0;
}

static u32 aram_check(void) {
    volatile u8 *from = (volatile u8 *)UNCACHED(ARAM_FROM), *back = (volatile u8 *)UNCACHED(ARAM_BACK);
    for (u32 i = 0; i < 4096u; ++i) {
        from[i] = (u8)(i * 13u + 7u);
        back[i] = 0;
    }
    if (!aram_dma(ARAM_FROM, ARAM_AT, 4096u, 0) || !aram_dma(ARAM_BACK, ARAM_AT, 4096u, 1)) return 0;
    for (u32 i = 0; i < 4096u; ++i)
        if (back[i] != from[i]) return 0;
    return 1;
}

/* ---------------------------------------------------------------- the graphics FIFO */
static void pipe8(u32 v) { *(volatile u8 *)WGP = (u8)v; }
static void pipe16(u32 v) { *(volatile u16 *)WGP = (u16)v; }
static void pipe32(u32 v) { *(volatile u32 *)WGP = v; }
static void pipe_float(float f) {
    union { float f; u32 u; } x;
    x.f = f;
    pipe32(x.u);
}
static void cp_load(u32 reg, u32 value) { pipe8(0x08u); pipe8(reg); pipe32(value); }
static void bp_load(u32 reg, u32 value) { pipe8(0x61u); pipe32((reg << 24) | (value & 0xFFFFFFu)); }
static void xf_load(u32 address, u32 count, const u32 *values) {
    pipe8(0x10u);
    pipe32(((count - 1u) << 16) | address);
    for (u32 i = 0; i < count; ++i) pipe32(values[i]);
}
static void cp_reg32(u32 offset, u32 value) {           /* CP's 32-bit registers: the low half first */
    R16(CP + offset) = (u16)value;
    R16(CP + offset + 2u) = (u16)(value >> 16);
}

static void fifo_start(void) {
    u32 end = FIFO + 0x10000u - 32u;
    R16(CP + 0x02u) = 0;                                /* the CP stopped while its FIFO is set */
    cp_reg32(0x20u, FIFO);                              /* base, end, watermarks, distance, write, read */
    cp_reg32(0x24u, end);
    cp_reg32(0x28u, 0x10000u - 0x4000u);
    cp_reg32(0x2Cu, 0x8000u);
    cp_reg32(0x30u, 0);
    cp_reg32(0x34u, FIFO);
    cp_reg32(0x38u, FIFO);
    R32(PI + 0x0Cu) = FIFO;                             /* the processor's side of the same FIFO */
    R32(PI + 0x10u) = end;
    R32(PI + 0x14u) = FIFO;
    __asm__ volatile("mtspr 921, %0\n\tisync" : : "r"(0x0C008000u) : "memory");     /* WPAR */
    R16(CP + 0x02u) = 0x11u;                            /* reads on, linked to the processor */
}

static void list_write(void) {
    /* A display list of 32 bytes: a CP load (matrix index A = 0), a BP load (GENMODE), a one-word XF load (one
     * colour channel), then NOPs. */
    static const u8 list[32] = {0x08, 0x30, 0x00, 0x00, 0x00, 0x00,
                                0x61, 0x00, 0x00, 0x04, 0x10,
                                0x10, 0x00, 0x00, 0x10, 0x09, 0x00, 0x00, 0x00, 0x01};
    volatile u8 *to = (volatile u8 *)UNCACHED(LIST);
    for (u32 i = 0; i < 32u; ++i) to[i] = list[i];
}

static u32 gx_check(void) {
    static const float viewport[6] = {320.0f, -240.0f, 16777215.0f, 662.0f, 582.0f, 16777215.0f};
    static const float identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -1};
    static const float quad[4][3] = {{-0.5f, 0.5f, 0}, {0.5f, 0.5f, 0}, {0.5f, -0.5f, 0}, {-0.5f, -0.5f, 0}};
    static const u32 colour[4] = {0xFF0000FFu, 0x00FF00FFu, 0x0000FFFFu, 0xFFFFFFFFu};
    static const u32 one = 1;
    u32 words[12];
    list_write();
    fifo_start();
    R16(PE + 0x0Au) = 0x0Fu;                            /* finish and token: enabled, old ones cleared */
    cp_load(0x50u, 0x2200u);                            /* VCD: position and colour 0, direct */
    cp_load(0x60u, 0);
    cp_load(0x70u, 0x40016009u);                        /* VAT 0: position xyz f32, colour RGBA8888 */
    cp_load(0x80u, 0x80000000u);
    cp_load(0x90u, 0);
    for (u32 i = 0; i < 6u; ++i) {
        union { float f; u32 u; } x;
        x.f = viewport[i];
        words[i] = x.u;
    }
    xf_load(0x101Au, 6u, words);                        /* the viewport */
    for (u32 i = 0; i < 12u; ++i) {
        union { float f; u32 u; } x;
        x.f = identity[i];
        words[i] = x.u;
    }
    xf_load(0x0000u, 12u, words);                       /* position matrix 0 */
    xf_load(0x1009u, 1u, &one);                         /* one colour channel */
    bp_load(0x00u, 0x000410u);                          /* GENMODE */
    bp_load(0x20u, (342u << 12) | 342u);                /* the scissor */
    bp_load(0x21u, ((342u + 479u) << 12) | (342u + 639u));
    pipe8(0x80u);                                       /* a quad, VAT 0, 4 vertices of 16 bytes */
    pipe16(4u);
    for (u32 v = 0; v < 4u; ++v) {
        pipe_float(quad[v][0]);
        pipe_float(quad[v][1]);
        pipe_float(quad[v][2]);
        pipe32(colour[v]);
    }
    pipe8(0x40u);                                       /* the display list */
    pipe32(LIST);
    pipe32(32u);
    bp_load(0x45u, 0x02u);                              /* draw done: the finish */
    for (u32 i = 0; i < 8u; ++i) pipe32(0);             /* 32 bytes of NOPs push the rest out of the pipe */
    for (u32 i = 0; i < LIMIT; ++i) {
        if (R16(PE + 0x0Au) & 0x08u) {
            R16(PE + 0x0Au) = 0x0Bu;                    /* seen, cleared */
            return 1;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- the sound */
/* sin and cos of a small angle by their series (no C library). */
static double series_sin(double x) {
    double x2 = x * x;
    return x * (1.0 - x2 / 6.0 * (1.0 - x2 / 20.0 * (1.0 - x2 / 42.0 * (1.0 - x2 / 72.0))));
}
static double series_cos(double x) {
    double x2 = x * x;
    return 1.0 - x2 / 2.0 * (1.0 - x2 / 12.0 * (1.0 - x2 / 30.0 * (1.0 - x2 / 56.0 * (1.0 - x2 / 90.0))));
}

static void sound_start(void) {
    volatile u16 *pcm = (volatile u16 *)UNCACHED(SOUND);
    const double w = 2.0 * 3.14159265358979323846 * 440.0 / 32000.0;
    double c2 = 2.0 * series_cos(w), before = 0.0, now = series_sin(w);
    pcm[0] = pcm[1] = 0;
    for (u32 n = 1; n < 800u; ++n) {                    /* y[n] = 2 cos(w) y[n-1] - y[n-2] */
        double v = now * 16000.0;
        s32 s = v >= 0.0 ? (s32)(v + 0.5) : -(s32)(0.5 - v);
        pcm[2u * n] = pcm[2u * n + 1u] = (u16)(s16)s;
        {
            double next = c2 * now - before;
            before = now;
            now = next;
        }
    }
    R32(AI + 0x00u) = 0x40u;                            /* AICR: the DMA's sound at 32 kHz */
    R16(DSP + 0x30u) = (u16)(SOUND >> 16);
    R16(DSP + 0x32u) = (u16)SOUND;
    R16(DSP + 0x36u) = (u16)(0x8000u | 100u);           /* play 100 blocks of 32 bytes, again and again */
}

/* ---------------------------------------------------------------- the picture */
static u32 yuv(s32 r, s32 g, s32 b) {                   /* BT.601, Y 16-235, in 1/65536 */
    s32 y = ((16 << 16) + 16829 * r + 33039 * g + 6416 * b + 32768) >> 16;
    s32 u = ((128 << 16) - 9714 * r - 19071 * g + 28784 * b + 32768) >> 16;
    s32 v = ((128 << 16) + 28784 * r - 24103 * g - 4681 * b + 32768) >> 16;
    return ((u32)y << 24) | ((u32)u << 16) | ((u32)y << 8) | (u32)v;
}

static void bars_make(void) {
    static const u8 rgb[8][3] = {{191, 191, 191}, {191, 191, 0}, {0, 191, 191}, {0, 191, 0},
                                 {191, 0, 191}, {191, 0, 0}, {0, 0, 191}, {0, 0, 0}};
    volatile u32 *xfb = (volatile u32 *)UNCACHED(XFB);
    for (u32 i = 0; i < 8u; ++i) bar_word[i] = yuv(rgb[i][0], rgb[i][1], rgb[i][2]);
    for (u32 y = 0; y < HEIGHT; ++y)
        for (u32 x = 0; x < WORDS_A_LINE; ++x) xfb[y * WORDS_A_LINE + x] = bar_word[x / 40u];
}

/* The square at (x, y) drawn (white) or taken away (the bars under it again); x even. */
static void square(u32 x, u32 y, u32 on) {
    volatile u32 *xfb = (volatile u32 *)UNCACHED(XFB);
    for (u32 row = y; row < y + SQUARE; ++row)
        for (u32 w = x / 2u; w < (x + SQUARE) / 2u; ++w)
            xfb[row * WORDS_A_LINE + w] = on ? 0xEB80EB80u : bar_word[w / 40u];
}

static void video_start(void) {
    R16(VI + 0x00u) = 0x0F06u;                          /* VTR: 240 lines a field, 6 equalisation half-lines */
    R32(VI + 0x04u) = 0x476901ADu;                      /* HTR0 */
    R32(VI + 0x0Cu) = 0x00030018u;                      /* VTO, VTE */
    R32(VI + 0x10u) = 0x00020019u;
    R16(VI + 0x48u) = 0x2850u;                          /* the picture: 40 x 32 bytes a line, 80 x 32 a field's */
    R32(VI + 0x1Cu) = 0x10000000u | (XFB >> 5);         /* TFBL, BFBL: the two fields, a line apart */
    R32(VI + 0x24u) = 0x10000000u | ((XFB + WIDTH * 2u) >> 5);
    R32(VI + 0x30u) = 0x10010001u;                      /* DI0: on, line 1; DI1: on, line 264 */
    R32(VI + 0x34u) = 0x10000000u | (264u << 16) | 1u;
    R16(VI + 0x02u) = 0x0001u;                          /* DCR: on, interlaced, NTSC */
}

static void pad_start(void) {
    R32(SI + 0x00u) = 0x00400300u;                      /* channel 0: the pad's state, analog mode 3 */
    R32(SI + 0x38u) = 0x80000000u;                      /* SISR WR: the output buffers taken */
    R32(SI + 0x30u) = 0x00070180u;                      /* SIPOLL: channel 0, once a field */
}

int main(void) {
    u32 x = (WIDTH - SQUARE) / 2u, y = (HEIGHT - SQUARE) / 2u;
    for (u32 i = 0; i < 16u; ++i) results[i] = 0;
    results[0] = 0x44454D4Fu;
    vectors_install();
    hid2_set();
    results[6] = pairs_check();
    results[4] = dsp_check();
    results[3] = aram_check();
    results[5] = gx_check();
    sound_start();
    bars_make();
    square(x, y, 1);
    results[7] = x;
    results[8] = y;
    video_start();
    pad_start();
    R32(PI + 0x04u) = 0x100u;                           /* INTMR: the video interface only */
    interrupts_on();
    for (;;) {
        u32 high = R32(SI + 0x04u), nx = x, ny = y;
        (void)R32(SI + 0x08u);
        results[2] = high;
        if (!(high & 0x80000000u) && (high & 0x00800000u)) {    /* a pad answered (no error, its origin bit) */
            s32 sx = (s32)((high >> 8) & 0xFFu) - 128, sy = (s32)(high & 0xFFu) - 128;
            s32 tx = (s32)x + sx / 32 * 2, ty = (s32)y - sy / 16;
            if (tx < 0) tx = 0;
            if (tx > (s32)(WIDTH - SQUARE)) tx = (s32)(WIDTH - SQUARE);
            if (ty < 0) ty = 0;
            if (ty > (s32)(HEIGHT - SQUARE)) ty = (s32)(HEIGHT - SQUARE);
            nx = (u32)tx;
            ny = (u32)ty;
        }
        if (nx != x || ny != y) {
            square(x, y, 0);
            square(nx, ny, 1);
            x = nx;
            y = ny;
            results[7] = x;
            results[8] = y;
        }
        wait_field();
    }
}
