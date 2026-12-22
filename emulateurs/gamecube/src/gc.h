/* GC.XOA (GPL-2.0): a GameCube emulator for XenonOS, written from nothing, as PS1.XOA.
 * 18 December 2026, the user's "commence l'emulateur xbox 1gen et game cube": its first step.
 *
 * This file: the whole machine as its parts see it, and the only door between them. Its plan is
 * emulateurs/gamecube/LISEZMOI.md, which says who writes what. Nobody but the plan's author changes this file: a part that
 * needs something more says so; it never adds a header of its own.
 *   - gekko.c: the processor, an IBM Gekko (a PowerPC 750CXe with paired singles), interpreted;
 *   - mem.c, hw.c, vi.c (and hw_*.c if their author splits hw.c): the bus, the memories and every device: PI,
 *     MI, VI, the DSP interface (mailboxes, ARAM DMA, AI DMA), AI, DI, SI, EXI, and the graphics processor's
 *     FIFO, captured and counted (CP, PE, the gather pipe);
 *   - boot.c: a disc started without the IPL (its own apploader run by the processor), a .dol, what the IPL
 *     leaves in memory and in the processor;
 *   - essais/ (the PC bench, ppc.py, the trials) and port/GC (GC.XOA, the program for the console).
 *
 * Byte order. The GameCube keeps its words high byte first, as the Xbox 360 does and the PC does not. MEM1,
 * ARAM and the locked cache hold the GameCube's own bytes and are read and written through the helpers below
 * (gc_be32, gc_put_be32...), never through a cast: the same C runs on the console and on the PC bench.
 *
 * Trust. Every address, length, count, offset or index that a GameCube program (or a disc) gives is checked or
 * masked before it is used: nothing it does may make the emulator read or write outside its own buffers, divide
 * by zero, or loop without end on the host's side.
 *
 * Console rules for every file here: C11, no C library, no 64-bit division (no __udivdi3: divide on 32 bits),
 * no large local arrays (the stack is 64 KiB), floating point only in the processor's files (GC.XOA's main.c
 * says XO_APP_FLOAT, so every file is built with the processor's floating point), -Wall -Wextra -Wshadow
 * -Werror. Never a pointer kept in a u32 (the PC bench has 64-bit pointers).
 *
 * No IPL, no BIOS, no game is part of this program. */
#ifndef GC_H
#define GC_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef short s16;
typedef int s32;
typedef long long s64;

struct gc;                              /* the whole machine, below */

/* ================================================================ the machine's sizes and places */
#define GC_MEM1_BYTES 0x01800000u       /* Main memory, 24 MiB at physical 0 (cached at 0x80000000, uncached 0xC0000000). */
#define GC_ARAM_BYTES 0x01000000u       /* Auxiliary memory, 16 MiB, reached by the DSP interface's DMA only (its
                                         * address has 26 bits: the rest of that 64 MiB space holds nothing). */
#define GC_ARAM_MASK (GC_ARAM_BYTES - 1u)
#define GC_LC_BASE 0xE0000000u          /* The locked half of the data cache (HID2[LCE]), physical as mapped by a BAT. */
#define GC_LC_BYTES 0x4000u             /* 16 KiB. */
#define GC_EFB_BASE 0x08000000u         /* The embedded frame buffer seen by the processor (0xC8000000). Step 1: none. */
#define GC_EFB_END 0x0C000000u
#define GC_HW_BASE 0x0C000000u          /* The devices' registers (0xCC000000 uncached). Physical addresses: */
#define GC_CP_BASE 0x0C000000u          /*   command processor, 16-bit registers */
#define GC_PE_BASE 0x0C001000u          /*   pixel engine, 16-bit */
#define GC_VI_BASE 0x0C002000u          /*   video interface, 16-bit (its 32-bit registers as two halves) */
#define GC_PI_BASE 0x0C003000u          /*   processor interface, 32-bit */
#define GC_MI_BASE 0x0C004000u          /*   memory interface, 16-bit */
#define GC_DSP_BASE 0x0C005000u         /*   DSP interface: mailboxes, ARAM DMA, AI DMA, 16-bit */
#define GC_DI_BASE 0x0C006000u          /*   DVD interface, 32-bit */
#define GC_SI_BASE 0x0C006400u          /*   serial interface (the pads), 32-bit */
#define GC_EXI_BASE 0x0C006800u         /*   external interface (SRAM, clock, cards), 32-bit */
#define GC_AI_BASE 0x0C006C00u          /*   audio (streaming) interface, 32-bit */
#define GC_WGP_BASE 0x0C008000u         /*   the write-gather pipe to the graphics FIFO (writes only), to 0x0C008FFF */
#define GC_IPL_BASE 0xFFF00000u         /* The IPL's ROM, where the processor starts: never present here. */

#define GC_CPU_HZ 486000000u            /* The Gekko's clock: the unit of the machine's time (g->cpu.cycles). */
#define GC_BUS_HZ 162000000u
#define GC_TB_HZ 40500000u              /* Time base and decrementer: the bus clock / 4, */
#define GC_CYCLES_PER_TICK 12u          /* one tick every 12 processor cycles. */

/* Where a cached or uncached address of the IPL's standard mapping (DBAT0: 0x80000000, DBAT1: 0xC0000000) points
 * in physical memory; any other address is returned as it is. For boot.c, the bench and the DMAs' addresses. */
static inline u32 gc_phys(u32 address) {
    u32 top = address >> 28;
    return (top == 0x8u || top == 0x9u || top == 0xCu || top == 0xDu) ? (address & 0x1FFFFFFFu) : address;
}

/* ================================================================ big-endian bytes, whatever the host */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static inline u16 gc_be16(const u8 *p) { u16 v; __builtin_memcpy(&v, p, 2); return v; }
static inline u32 gc_be32(const u8 *p) { u32 v; __builtin_memcpy(&v, p, 4); return v; }
static inline u64 gc_be64(const u8 *p) { u64 v; __builtin_memcpy(&v, p, 8); return v; }
static inline void gc_put_be16(u8 *p, u32 v) { u16 w = (u16)v; __builtin_memcpy(p, &w, 2); }
static inline void gc_put_be32(u8 *p, u32 v) { __builtin_memcpy(p, &v, 4); }
static inline void gc_put_be64(u8 *p, u64 v) { __builtin_memcpy(p, &v, 8); }
#else
static inline u16 gc_be16(const u8 *p) { u16 v; __builtin_memcpy(&v, p, 2); return __builtin_bswap16(v); }
static inline u32 gc_be32(const u8 *p) { u32 v; __builtin_memcpy(&v, p, 4); return __builtin_bswap32(v); }
static inline u64 gc_be64(const u8 *p) { u64 v; __builtin_memcpy(&v, p, 8); return __builtin_bswap64(v); }
static inline void gc_put_be16(u8 *p, u32 v) { u16 w = __builtin_bswap16((u16)v); __builtin_memcpy(p, &w, 2); }
static inline void gc_put_be32(u8 *p, u32 v) { v = __builtin_bswap32(v); __builtin_memcpy(p, &v, 4); }
static inline void gc_put_be64(u8 *p, u64 v) { v = __builtin_bswap64(v); __builtin_memcpy(p, &v, 8); }
#endif

/* CRC-32 (the usual polynomial 0xEDB88320, reflected), started with crc = 0: to tell two microcodes, two discs
 * or two programs apart in the journal without naming them. Bit by bit: for a few KiB at a time. */
static inline u32 gc_crc32(u32 crc, const u8 *p, u32 n) {
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (u32 k = 0; k < 8u; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

/* ================================================================ the processor's registers and numbers */
/* MSR bits (PowerPC 750). */
#define GC_MSR_POW 0x00040000u
#define GC_MSR_ILE 0x00010000u
#define GC_MSR_EE 0x00008000u           /* external and decrementer exceptions allowed */
#define GC_MSR_PR 0x00004000u           /* problem (user) state */
#define GC_MSR_FP 0x00002000u           /* floating point available (the OS switches FP context lazily on 0x800) */
#define GC_MSR_ME 0x00001000u
#define GC_MSR_FE0 0x00000800u
#define GC_MSR_SE 0x00000400u
#define GC_MSR_BE 0x00000200u
#define GC_MSR_FE1 0x00000100u
#define GC_MSR_IP 0x00000040u           /* exception vectors at 0xFFF00000 (the IPL's ROM) instead of 0 */
#define GC_MSR_IR 0x00000020u           /* instruction translation */
#define GC_MSR_DR 0x00000010u           /* data translation */
#define GC_MSR_PM 0x00000004u
#define GC_MSR_RI 0x00000002u
#define GC_MSR_LE 0x00000001u           /* never used by GameCube programs: not supported */
#define GC_MSR_SAVED 0x87C0FF73u        /* the bits an exception copies to SRR1 and rfi takes back */

/* Exceptions: their vector (offset from 0, or from 0xFFF00000 when MSR[IP]). A value of this kind may be OR-ed
 * with the SRR1 bits below where a function returns "an exception to take" (0: none). */
#define GC_EXC_RESET 0x0100u
#define GC_EXC_MACHINE 0x0200u
#define GC_EXC_DSI 0x0300u
#define GC_EXC_ISI 0x0400u
#define GC_EXC_EXTERNAL 0x0500u
#define GC_EXC_ALIGNMENT 0x0600u
#define GC_EXC_PROGRAM 0x0700u
#define GC_EXC_FPU 0x0800u              /* floating point unavailable */
#define GC_EXC_DECREMENTER 0x0900u
#define GC_EXC_SYSCALL 0x0C00u
#define GC_EXC_TRACE 0x0D00u
#define GC_EXC_PERFORMANCE 0x0F00u
#define GC_EXC_VECTOR 0x0000FFFFu       /* the vector's part of such a value; the rest are SRR1 bits */
#define GC_SRR1_NOT_FOUND 0x40000000u   /* ISI: no translation */
#define GC_SRR1_NO_EXECUTE 0x10000000u  /* ISI: a no-execute segment (SR[N]) */
#define GC_SRR1_PROTECTION 0x08000000u  /* ISI: the block or page forbids the fetch */
#define GC_SRR1_FP 0x00100000u          /* program: floating-point enabled exception */
#define GC_SRR1_ILLEGAL 0x00080000u     /* program: illegal instruction */
#define GC_SRR1_PRIVILEGED 0x00040000u  /* program: privileged instruction in problem state */
#define GC_SRR1_TRAP 0x00020000u        /* program: tw, twi */
#define GC_DSISR_NOT_FOUND 0x40000000u
#define GC_DSISR_PROTECTION 0x08000000u
#define GC_DSISR_STORE 0x02000000u

/* SPR numbers (mfspr, mtspr). XER, LR and CTR live in their own fields of struct gc_cpu; every other one in
 * spr[] at its number. */
enum {
    GC_SPR_XER = 1, GC_SPR_LR = 8, GC_SPR_CTR = 9, GC_SPR_DSISR = 18, GC_SPR_DAR = 19, GC_SPR_DEC = 22,
    GC_SPR_SDR1 = 25, GC_SPR_SRR0 = 26, GC_SPR_SRR1 = 27, GC_SPR_TBL_READ = 268, GC_SPR_TBU_READ = 269,
    GC_SPR_SPRG0 = 272, GC_SPR_SPRG1 = 273, GC_SPR_SPRG2 = 274, GC_SPR_SPRG3 = 275, GC_SPR_EAR = 282,
    GC_SPR_TBL = 284, GC_SPR_TBU = 285, GC_SPR_PVR = 287,
    GC_SPR_IBAT0U = 528, GC_SPR_IBAT0L = 529, GC_SPR_IBAT1U = 530, GC_SPR_IBAT1L = 531, GC_SPR_IBAT2U = 532,
    GC_SPR_IBAT2L = 533, GC_SPR_IBAT3U = 534, GC_SPR_IBAT3L = 535, GC_SPR_DBAT0U = 536, GC_SPR_DBAT0L = 537,
    GC_SPR_DBAT1U = 538, GC_SPR_DBAT1L = 539, GC_SPR_DBAT2U = 540, GC_SPR_DBAT2L = 541, GC_SPR_DBAT3U = 542,
    GC_SPR_DBAT3L = 543,
    GC_SPR_GQR0 = 912,                  /* GQR0 to GQR7: 912 to 919 */
    GC_SPR_HID2 = 920, GC_SPR_WPAR = 921, GC_SPR_DMAU = 922, GC_SPR_DMAL = 923,
    GC_SPR_UMMCR0 = 936, GC_SPR_UPMC1 = 937, GC_SPR_UPMC2 = 938, GC_SPR_USIA = 939, GC_SPR_UMMCR1 = 940,
    GC_SPR_UPMC3 = 941, GC_SPR_UPMC4 = 942, GC_SPR_USDA = 943, GC_SPR_MMCR0 = 952, GC_SPR_PMC1 = 953,
    GC_SPR_PMC2 = 954, GC_SPR_SIA = 955, GC_SPR_MMCR1 = 956, GC_SPR_PMC3 = 957, GC_SPR_PMC4 = 958,
    GC_SPR_SDA = 959, GC_SPR_HID0 = 1008, GC_SPR_HID1 = 1009, GC_SPR_IABR = 1010, GC_SPR_DABR = 1013,
    GC_SPR_L2CR = 1017, GC_SPR_ICTC = 1019, GC_SPR_THRM1 = 1020, GC_SPR_THRM2 = 1021, GC_SPR_THRM3 = 1022
};
#define GC_PVR_GEKKO 0x00083214u
#define GC_HID2_LSQE 0x80000000u        /* quantized loads and stores (always allowed here) */
#define GC_HID2_WPE 0x40000000u         /* write-gather pipe */
#define GC_HID2_PSE 0x20000000u         /* paired singles (always allowed here) */
#define GC_HID2_LCE 0x10000000u         /* locked cache */
#define GC_L2CR_L2IP 0x00000001u        /* "invalidate in progress": always reads 0 */

/* Host calls: primary opcode 1, never an instruction of the Gekko. While g->cpu.hostcalls_on, running one stops
 * the processor's run (g->cpu.stopped = GC_STOP_HOSTCALL, g->cpu.hostcall = its number, g->cpu.pc = the word
 * after it); otherwise it is an illegal instruction, as on the real processor. The bench's programs end with
 * hostcall GC_HC_END; boot.c uses GC_HC_RETURN and GC_HC_REPORT; GC_HC_PRINT: a trial's program prints the
 * string at r3 (the bench appends it to g->tty, then goes on). */
#define GC_HOSTCALL(n) (0x04000000u | ((n) & 0x03FFFFFFu))
enum { GC_HC_END = 0, GC_HC_RETURN = 1, GC_HC_REPORT = 2, GC_HC_PRINT = 3 };
enum { GC_RUNNING = 0, GC_STOP_HOSTCALL = 1 };

/* ================================================================ the devices' numbers */
/* The PI's interrupt causes (INTSR 0xCC003000, INTMR 0xCC003004). Bit 16 is the reset switch: 1 while released
 * (always here). */
enum {
    GC_INT_ERROR = 1 << 0, GC_INT_RSW = 1 << 1, GC_INT_DI = 1 << 2, GC_INT_SI = 1 << 3, GC_INT_EXI = 1 << 4,
    GC_INT_AI = 1 << 5, GC_INT_DSP = 1 << 6, GC_INT_MI = 1 << 7, GC_INT_VI = 1 << 8, GC_INT_PE_TOKEN = 1 << 9,
    GC_INT_PE_FINISH = 1 << 10, GC_INT_CP = 1 << 11, GC_INT_DEBUG = 1 << 12, GC_INT_HSP = 1 << 13,
    GC_INT_RESET_UP = 1 << 16
};
#define GC_PI_FIFO_WRAP 0x04000000u     /* PI FIFO write pointer (0xCC003014): it went back to the FIFO's base */
#define GC_FLIPPER_REV 0x246500B1u      /* 0xCC00302C: the graphics chip's revision (bits 28-31: 2) */

/* The DSP interface's control register (0xCC00500A). */
enum {
    GC_DSP_RES = 1 << 0, GC_DSP_PIINT = 1 << 1, GC_DSP_HALT = 1 << 2, GC_DSP_AIDINT = 1 << 3, GC_DSP_AIDINTMSK = 1 << 4,
    GC_DSP_ARINT = 1 << 5, GC_DSP_ARINTMSK = 1 << 6, GC_DSP_DSPINT = 1 << 7, GC_DSP_DSPINTMSK = 1 << 8,
    GC_DSP_DMA_BUSY = 1 << 9, GC_DSP_INIT_CODE = 1 << 10, GC_DSP_INIT = 1 << 11
};
#define GC_MAIL_FULL 0x80000000u        /* a mailbox holds a mail not yet taken */
/* The DSP's ROM: its first mail after it starts, then what it takes to boot a task (mail pairs: the command,
 * then its value), and the mails the SDK's task microcodes send (with the DSP interrupt). */
#define GC_DSP_ROM_READY 0x8071FEEDu
#define GC_DSP_BOOT_IRAM_MRAM 0x80F3A001u   /* value: where in MEM1 the code is */
#define GC_DSP_BOOT_IRAM_ADDR 0x80F3C002u   /* value: where in the DSP's instruction memory it goes */
#define GC_DSP_BOOT_IRAM_LENGTH 0x80F3A002u /* value: its bytes */
#define GC_DSP_BOOT_DRAM_MRAM 0x80F3B002u   /* value: data to load (0: none) */
#define GC_DSP_BOOT_START 0x80F3D001u       /* value: the code's start: the task runs */
#define GC_DSP_TASK_INIT 0xDCD10000u
#define GC_DSP_TASK_RESUME 0xDCD10001u
#define GC_DSP_TASK_YIELD 0xDCD10002u
#define GC_DSP_TASK_DONE 0xDCD10003u
#define GC_DSP_TASK_SYNC 0xDCD10004u
enum { GC_DSP_STOPPED = 0, GC_DSP_ROM = 1, GC_DSP_TASK = 2 };   /* what the DSP's stand-in is doing */

/* DVD drive commands (DICMDBUF0's top byte) and the error codes its 0xE0 command reports. */
enum { GC_DI_INQUIRY = 0x12, GC_DI_READ = 0xA8, GC_DI_SEEK = 0xAB, GC_DI_ERROR = 0xE0, GC_DI_STREAM = 0xE1,
       GC_DI_STREAM_STATUS = 0xE2, GC_DI_STOP = 0xE3, GC_DI_AUDIO_CONFIG = 0xE4 };
#define GC_DI_ERR_NONE 0x00000000u
#define GC_DI_ERR_NO_DISC 0x01023A00u
#define GC_DI_ERR_COMMAND 0x00052000u
#define GC_DI_ERR_RANGE 0x00052100u

/* A standard pad's buttons, in the order of its answer's high half (struct gc_pad.buttons). */
enum {
    GC_PAD_LEFT = 0x0001, GC_PAD_RIGHT = 0x0002, GC_PAD_DOWN = 0x0004, GC_PAD_UP = 0x0008, GC_PAD_Z = 0x0010,
    GC_PAD_R = 0x0020, GC_PAD_L = 0x0040, GC_PAD_A = 0x0100, GC_PAD_B = 0x0200, GC_PAD_X = 0x0400,
    GC_PAD_Y = 0x0800, GC_PAD_START = 0x1000
};
#define GC_PAD_USE_ORIGIN 0x0080u       /* set in every answer of a pad (not a button) */
#define GC_PAD_ID 0x090000u             /* a standard pad's answer to command 0x00: 09 00 00 */

enum { GC_TV_NTSC = 0, GC_TV_PAL = 1 }; /* what 0x800000CC says */
#define GC_CONSOLE_RETAIL 3u            /* 0x8000002C: 1 + (the Flipper revision >> 28) */

/* Boot (boot.c): where things go. The apploader is the disc's own program that loads the game. */
#define GC_DISC_MAGIC 0xC2339F3Du       /* at 0x1C of a GameCube disc */
#define GC_DISC_HEADER_BYTES 0x440u     /* boot.bin */
#define GC_DISC_BI2 0x440u              /* bi2.bin, 0x2000 bytes */
#define GC_DISC_BI2_BYTES 0x2000u
#define GC_APPLOADER_DISC 0x2440u       /* its header (0x20 bytes), then its code */
#define GC_APPLOADER_AT 0x81200000u     /* where its code goes and runs */
#define GC_APPLOADER_MOST 0x00100000u   /* code + trailer: up to the stubs' page */
#define GC_BOOT_STUBS 0x81300000u       /* report (hostcall 2; blr), return (hostcall 1), the call's slots */
#define GC_BOOT_STACK 0x816FFFF0u
#define GC_BOOT_BI2 0x817FE000u         /* bi2.bin in memory (0x800000F4 points there), up to the end of MEM1 */
#define GC_BOOT_MSR (GC_MSR_FP | GC_MSR_IR | GC_MSR_DR | GC_MSR_RI)
#define GC_DOL_HEADER_BYTES 0x100u      /* 7 text and 11 data sections, the BSS, the entry */
enum {
    GC_BOOT_OK = 0, GC_BOOT_NO_DISC, GC_BOOT_NOT_GAMECUBE, GC_BOOT_SHORT_DISC, GC_BOOT_APPLOADER_SIZE,
    GC_BOOT_APPLOADER_ENTRY, GC_BOOT_APPLOADER_READ, GC_BOOT_APPLOADER_STUCK, GC_BOOT_APPLOADER_FAULT,
    GC_BOOT_BAD_ENTRY, GC_BOOT_DOL_HEADER, GC_BOOT_DOL_SECTION, GC_BOOT_DOL_ENTRY
};
enum { GC_KIND_NONE = 0, GC_KIND_DISC = 1, GC_KIND_DOL = 2 };

/* The picture (vi.c): what the screen shows, in the XFB (YUV 4:2:2: Y0 U Y1 V for two points). */
struct gc_picture {
    u32 top, bottom;                    /* physical: each field's first line (bottom = top when not interlaced) */
    u32 stride;                         /* bytes from a field's line to its next one (PICCONF STD x 32) */
    u32 skip;                           /* points to leave out at the left of each line (TFBL's XOF) */
    u32 width, height;                  /* points shown (even, at most 720), lines shown (at most 576) */
    u32 interlaced;                     /* 1: line y from (y & 1 ? bottom : top) + (y >> 1) x stride; else top + y x stride */
};
enum { GC_RGB_WORD = 0,                 /* gc_vi_row: each point as the value 0x00RRGGBB */
       GC_RGB_CHIP = 1 };               /* each point as the word whose bytes in memory are B, G, R, 0 (film_show's) */

#define GC_AI_OUT 8192u                 /* frames of sound kept until the host takes them */
#define GC_VI_CLAMP 1088u               /* the VI's table of colour levels (struct gc_vi) */
#define GC_TTY_BYTES 1024u

/* ================================================================ the processor */
union gc_double { double d; u64 u; };   /* an FPR half, as a number or as its bits */

struct gc_cpu {
    u32 gpr[32];
    union gc_double ps0[32], ps1[32];   /* each FPR: ps0 (the FPR itself for double instructions) and ps1 */
    u32 pc;                             /* the instruction to run next */
    u32 cr, xer, lr, ctr, msr, fpscr;
    u32 sr[16];                         /* segment registers */
    u32 spr[1024];                      /* every other SPR at its number (BATs, SRR0/1, DSISR, DAR, DEC, SDR1,
                                         * SPRG0-3, HID0/1/2, GQR0-7, WPAR, DMAU/L, L2CR, PVR, the counters...) */
    u64 tb;                             /* the time base, and spr[GC_SPR_DEC], as they were at the clock tb_at; */
    u32 tb_at;                          /* gekko.c brings both up to date when they are read and when a run ends */
    u32 tb_frac;                        /* processor cycles already gone toward the next tick (0 to 11) */
    u32 dec_pending;                    /* the decrementer went negative: its exception waits for MSR[EE] */
    u32 reserved, reserve_at;           /* lwarx's reservation, and its 32-byte granule */
    /* Time. g->cpu.cycles is the machine's clock: processor cycles (one an instruction), wrapping; every device
     * compares with it as (s32)(a - b). A run stops when it reaches `end`; a device that raises an interrupt or
     * changes its schedule while the processor runs brings `end` to now (gc_soon). Before any access that is not
     * MEM1 or the locked cache, the processor writes its count here; after it, it reads `end` again. */
    u32 cycles, end;
    u32 stopped, hostcall, hostcalls_on;
    u32 instructions;                   /* run so far (wrapping) */
    u32 idle;                           /* cycles jumped over by a branch to itself */
    u32 exceptions, last_exception, last_exception_pc;      /* taken so far; the last one's vector and SRR0 */
    /* gekko.c's own, derived from the BATs, segment registers, SDR1 and MSR (gc_cpu_changed rebuilds them):
     * their exact meaning is written at the top of gekko.c. Nobody else reads them. */
    u32 map_d[16], map_i[16];
    u32 tlb[256];
    u32 own[32];
};

/* ================================================================ the devices */
struct gc_wgp {                         /* the write-gather pipe (mem.c) */
    u8 bytes[32];
    u32 used;                           /* bytes gathered toward the next burst of 32 */
    u32 bursts;
};

struct gc_pi {
    u32 cause;                          /* INTSR without bit 16: the devices' lines and the edge causes */
    u32 mask;                           /* INTMR */
    u32 fifo_base, fifo_end, fifo_wp;   /* the processor's FIFO (0x0C, 0x10, 0x14; wp carries GC_PI_FIFO_WRAP) */
    u32 reg[16];                        /* every register as last written (0x00 to 0x3C) */
    u32 resets;                         /* writes to the reset register 0x24 (counted, nothing reset) */
};

struct gc_mi {
    u16 reg[0x40];                      /* 0xCC004000 to 0xCC00407E as last written; no interrupt ever */
};

struct gc_vi {
    u16 reg[0x40];                      /* 0xCC002000 to 0xCC00207E as written, the display interrupts' INT bits
                                         * (bit 15 of 0x30, 0x34, 0x38, 0x3C) kept up to date here */
    u32 half_line;                      /* half-lines since the frame began (both fields) */
    u32 units;                          /* cycles into the current half-line */
    u32 field;                          /* 0: the first (top, odd) field, 1: the second */
    u32 fields;                         /* fields since the start: one host picture each (gc_run_frame) */
    u32 half_line_cycles;               /* derived from HTR0 and VICLK (gc_vi_write16), never 0 */
    u32 half_lines_odd, half_lines_even;/* derived from VTR, VTO, VTE, never 0 */
    u8 clamp[GC_VI_CLAMP];              /* gc_vi_row's colour levels: clamp[i] = i - 512 kept within 0 to 255 (made
                                         * by gc_vi_reset: a constant, no state) */
};

#define GC_DSP_MAILS 8u
struct gc_dsp {
    u16 csr;                            /* 0x0A, its live bits (GC_DSP_*) */
    u32 to_dsp;                         /* the processor's mail (0x00 high, then 0x02 low): GC_MAIL_FULL until taken */
    u32 to_dsp_wait;                    /* cycles until the DSP takes it (0: nothing waits) */
    u32 from_dsp;                       /* the mail shown to the processor (0x04, 0x06): GC_MAIL_FULL until read */
    u32 queue[GC_DSP_MAILS], queued;    /* mails the DSP will post, oldest first, */
    u32 queue_wait;                     /* the next one after so many cycles */
    u32 queue_interrupt;                /* bit n: queue[n] comes with the DSP interrupt (DSPINT) */
    u32 state;                          /* GC_DSP_STOPPED, GC_DSP_ROM, GC_DSP_TASK */
    u32 boot_command;                   /* the ROM's command whose value comes next, or 0 */
    u32 iram_mram, iram_addr, iram_length, dram_mram, start;    /* the boot mails' values */
    u32 ucode_crc, ucode_bytes, ucodes; /* the microcode the last boot loaded (gc_crc32 of its bytes), and count */
    u32 mails_in, mails_out, pokes;     /* mails taken, mails posted, PIINT written */
    u16 ar_size, ar_mode, ar_refresh;   /* 0x12, 0x16 (bit 0 set: the ARAM is ready), 0x1A */
    u32 ar_mm, ar_aram, ar_count;       /* 0x20/22, 0x24/26, 0x28/2A (bit 31 of the count: ARAM to MEM1) */
    u32 ar_wait;                        /* cycles until the ARAM transfer under way is done (0: none) */
    u32 ar_dmas, ar_bytes;
    u32 ai_start, ai_control;           /* 0x30/32, 0x36 (bit 15: play; bits 0-14: 32-byte blocks) */
    u32 ai_at, ai_left;                 /* the block under way: where it reads, its 32-byte pieces left */
    u32 ai_units;                       /* cycles into the next 32-byte piece */
    u32 ai_blocks;                      /* blocks begun (each with AIDINT) */
    u16 reg[0x40];                      /* every register as last written */
};

struct gc_ai {
    u32 control, volume, samples, interrupt_at;   /* AICR, AIVR, AISCNT, AIIT */
    u32 units;                          /* cycles into the next streaming sample */
    s16 out[GC_AI_OUT * 2u];            /* what the AI DMA played: left, right, host order, a ring */
    u32 made, taken;                    /* frames put in `out` and taken by the host since the start */
};

struct gc_di {
    u32 sr, cvr, cmd[3], mar, length, cr, imm, cfg;   /* 0x00 to 0x24 */
    u32 wait;                           /* cycles until the command under way ends (0: none) */
    u32 error;                          /* what the 0xE0 command reports (GC_DI_ERR_*) */
    u32 latency, per_kib;               /* a command's cycles, and more for each KiB read (gc_reset sets them; the
                                         * host may change them) */
    u32 commands, reads, bytes, errors;
    u8 trail[32];                       /* the last commands' top bytes, the newest at trail[(commands - 1) & 31] */
};

struct gc_si {
    u32 out[4], in_hi[4], in_lo[4];     /* each channel's command, and its last answer (0x00 + 12 x channel) */
    u32 poll, comcsr, sr, exilk;        /* 0x30, 0x34, 0x38, 0x3C */
    u8 buffer[128];                     /* 0x80 to 0xFF */
    u32 wait;                           /* cycles until the transfer under way ends */
    u32 polls, transfers;
};

struct gc_exi_channel {
    u32 csr, mar, length, cr, data;     /* 0x00, 0x04, 0x08, 0x0C, 0x10 (+ 0x14 x channel) */
    u32 wait;                           /* cycles until the transfer under way ends */
    u32 selected;                       /* the device chosen by CS (0, 1, 2; 3: none) */
    u32 command, has_command, offset;   /* the IPL device's command word, and the bytes moved since */
};
struct gc_exi {
    struct gc_exi_channel ch[3];
    u8 sram[64];                        /* the console's settings (language...), with their checksums */
    u32 rtc;                            /* seconds since 1 January 2000, */
    u32 rtc_units;                      /* and cycles into the next one */
    u32 transfers;
};

struct gc_gx_parser {                   /* one reader of graphics commands: the FIFO's, or a display list's */
    u32 state;                          /* hw.c's own codes: an opcode, its arguments, data to skip... */
    u32 want, have;                     /* argument bytes wanted and gathered in head[] */
    u32 left;                           /* data bytes still to come (vertices, XF words) */
    u32 address;                        /* where the next XF word goes */
    u8 head[16];
};
struct gc_gx {
    u16 cp[0x40];                       /* the command processor's registers (0xCC000000 to 0x7E) */
    u16 pe[0x20];                       /* the pixel engine's (0xCC001000 to 0x3E) */
    u32 bp[256];                        /* BP registers (24 bits), as the commands wrote them */
    u32 cpr[256];                       /* CP registers loaded by the commands (VCD 0x50/0x60, VAT, arrays...) */
    u32 xf[0x800];                      /* XF memory 0x0000 to 0x07FF (matrices, lights) */
    u32 xfr[0x60];                      /* XF registers 0x1000 to 0x105F */
    u32 bp_mask;                        /* the mask of the next BP write (BP 0xFE), else 0xFFFFFF */
    struct gc_gx_parser fifo, list;
    u32 token;                          /* the last PE token */
    /* Counts, for the trials and the journal. */
    u32 bytes, commands, draws, vertices, cp_loads, xf_loads, index_loads, bp_loads, lists, nops, unknown;
    u32 tokens, finishes, copies, xfb_copies;
    u8 trail[32];                       /* the last opcodes (FIFO and lists), the newest at trail[(commands - 1) & 31] */
};

/* ================================================================ the host's side */
struct gc_pad {                         /* a pad of the GameCube as the host holds it */
    u32 plugged;                        /* 0: nothing answers on this port */
    u32 buttons;                        /* GC_PAD_* */
    u8 stick_x, stick_y, c_x, c_y;      /* 0 to 255, 128 in the middle, up and right high */
    u8 l, r;                            /* the triggers' travel, 0 to 255 */
};

struct gc_host {
    void *self;                         /* given back to each callback */
    /* The disc: `bytes` of it from byte `offset` into `out`; returns the bytes copied (fewer past its end, 0 on
     * an error). 0 when there is no disc. */
    u32 (*disc_read)(void *self, u32 offset, void *out, u32 bytes);
    u32 disc_bytes;                     /* the disc's size; 0: no disc in the drive */
    /* Optional: called by the SI just before it answers a poll (once a field), to fill g->pads[]; without it,
     * g->pads[] is read as the host left it. */
    void (*pads_read)(void *self, struct gc *g);
    /* Optional: a clock for the measures (GC.XOA: the time base), else 0. */
    u32 (*clock)(void *self);
    /* Optional: called while a disc boots (gc_boot_disc), after every slice of a million cycles of its apploader and
     * after each of its reads, so that the host may call its own services meanwhile (GC.XOA: the pad's, which keeps
     * the console awake and its emergency exit working); else 0. */
    void (*boot_wait)(void *self);
};

struct gc_config {                      /* the host's choices; boot.c and the EXI read them */
    u32 tv_mode;                        /* GC_TV_NTSC or GC_TV_PAL for a .dol (a disc says its own) */
    u32 force_tv;                       /* 1: tv_mode even for a disc */
    u32 language;                       /* the SRAM's: 0 English, 1 German, 2 French, 3 Spanish, 4 Italian, 5 Dutch */
    u32 time_2000;                      /* seconds since 1 January 2000 (the clock and the OS's date) */
    u32 console_type;                   /* 0x8000002C (gc_reset: GC_CONSOLE_RETAIL) */
};

struct gc_boot_info {                   /* what boot.c did, for the journal (codes and counts, never a name) */
    u32 kind;                           /* GC_KIND_* */
    u32 error;                          /* GC_BOOT_* */
    u32 region;                         /* bi2's country code (0 Japan, 1 America, 2 Europe...), 0xFF unknown */
    u32 tv_mode;
    u32 disc_crc;                       /* gc_crc32 of the disc header's first 0x20 bytes */
    u32 apploader_bytes, apploader_calls, reads, read_bytes;
    u32 entry, sections, image_bytes;   /* the program started: where, its sections, their bytes */
    u32 fst_at, fst_bytes;
    u32 exception, exception_pc;        /* a fault during the apploader: its vector and where */
};

enum { GC_SPENT_CPU, GC_SPENT_DEVICES, GC_SPENT_GX, GC_SPENT_N };

/* ================================================================ the whole machine */
struct gc {
    struct gc_cpu cpu;
    u8 *mem1;                           /* GC_MEM1_BYTES, the host's */
    u8 *aram;                           /* GC_ARAM_BYTES, the host's */
    u8 lc[GC_LC_BYTES];                 /* the locked cache */
    u32 irq;                            /* the processor's external interrupt line: (PI cause & mask) != 0 */
    u32 synced;                         /* the clock the devices are up to date with (gc_sync) */
    struct gc_wgp wgp;
    struct gc_pi pi;
    struct gc_mi mi;
    struct gc_vi vi;
    struct gc_dsp dsp;
    struct gc_ai ai;
    struct gc_di di;
    struct gc_si si;
    struct gc_exi exi;
    struct gc_gx gx;
    struct gc_host host;
    struct gc_config config;
    struct gc_pad pads[4];
    struct gc_boot_info boot;
    u32 unknown_reads, unknown_writes, unknown_last;    /* physical addresses nothing answers (mem.c) */
    u32 efb_reads, efb_writes;
    char tty[GC_TTY_BYTES];             /* what the apploader, the EXI's UART or a trial printed (never shown on the */
    u32 tty_used, tty_total;            /* console's journal: it may name a game) */
    u32 spent[GC_SPENT_N];              /* the host's clock spent in each part (when host.clock) */
    u32 hw_own[32];                     /* mem.c, hw.c, vi.c's own words, meaning written at the top of hw.c */
    u32 boot_own[16];                   /* boot.c's own */
};

/* MEM1 or ARAM bytes [address, address + bytes) as a pointer, when they lie wholly inside; else 0. */
static inline u8 *gc_mem1(struct gc *g, u32 physical, u32 bytes) {
    return physical < GC_MEM1_BYTES && bytes <= GC_MEM1_BYTES - physical ? g->mem1 + physical : (u8 *)0;
}
static inline u8 *gc_aram(struct gc *g, u32 address, u32 bytes) {
    return address < GC_ARAM_BYTES && bytes <= GC_ARAM_BYTES - address ? g->aram + address : (u8 *)0;
}
/* A device raised an interrupt or changed its schedule during the processor's run: the run ends after this
 * instruction, and gc_run_frame asks every device again. */
static inline void gc_soon(struct gc *g) { g->cpu.end = g->cpu.cycles; }
/* A character for g->tty (the older half goes when it is full). */
static inline void gc_tty(struct gc *g, u32 character) {
    if (g->tty_used + 1u >= GC_TTY_BYTES) {
        u32 half = GC_TTY_BYTES / 2u;
        for (u32 i = 0; i + half < g->tty_used; ++i) g->tty[i] = g->tty[i + half];
        g->tty_used -= half;
    }
    g->tty[g->tty_used++] = (char)character;
    g->tty[g->tty_used] = 0;
    g->tty_total++;
}
static inline u32 gc_clock(const struct gc *g) { return g->host.clock ? g->host.clock(g->host.self) : 0u; }

/* ================================================================ gekko.c: the processor */
/* The Gekko as it powers on: MSR = GC_MSR_IP, pc = 0xFFF00100, PVR = GC_PVR_GEKKO, everything else 0. */
void gc_cpu_reset(struct gc *g);
/* The BATs, segment registers, SDR1 or MSR were written from outside the processor (boot.c, the bench): its
 * derived tables are made again. */
void gc_cpu_changed(struct gc *g);
/* Runs until `cycles` more have passed, a device brought the end nearer (gc_soon), or a host call stopped it.
 * Returns at once while g->cpu.stopped (the caller clears it). Takes the external interrupt (g->irq) and the
 * decrementer when MSR[EE] allows, at its start and after rfi or mtmsr. */
void gc_cpu_run(struct gc *g, u32 cycles);
/* An exception taken now: SRR0 = g->cpu.pc (the caller sets it: the faulting instruction for DSI, ISI, program,
 * FPU, alignment; the next one for sc; the one not yet run for external and decrementer), SRR1 = the saved MSR
 * bits | the code's SRR1 bits, the new MSR, the vector. `code`: GC_EXC_* | GC_SRR1_* bits. */
void gc_cpu_exception(struct gc *g, u32 code);
/* An effective address translated as the processor would (data: `data` 1; instruction fetch: 0), without
 * exception and without touching the R and C bits: 1 and *physical, or 0 when nothing maps it. */
u32 gc_cpu_translate(struct gc *g, u32 address, u32 data, u32 *physical);
/* The time base now (brought up to date with g->cpu.cycles). */
u64 gc_cpu_timebase(struct gc *g);

/* ================================================================ mem.c: the bus (physical addresses) */
/* MEM1, the locked cache, the registers (each block called with its offset; 16-bit blocks: two accesses for a
 * 32-bit one, the lower address first; 32-bit blocks: a narrower write carries its byte mask), the gather pipe,
 * the EFB (none: reads 0) and nothing (reads 0, counted in unknown_*). Never an exception. */
u32 gc_read8(struct gc *g, u32 physical);
u32 gc_read16(struct gc *g, u32 physical);
u32 gc_read32(struct gc *g, u32 physical);
u64 gc_read64(struct gc *g, u32 physical);      /* two 32-bit reads, the high word at the lower address */
void gc_write8(struct gc *g, u32 physical, u32 value);
void gc_write16(struct gc *g, u32 physical, u32 value);
void gc_write32(struct gc *g, u32 physical, u32 value);
void gc_write64(struct gc *g, u32 physical, u64 value);
/* The gather pipe: `bytes` (1, 2 or 4) of `value`, high byte first; each 32 make a burst (gc_fifo_burst). */
void gc_wgp_write(struct gc *g, u32 value, u32 bytes);
void gc_wgp_reset(struct gc *g);                /* WPAR written: the pipe emptied */
u32 gc_wgp_pending(const struct gc *g);         /* bytes gathered not yet sent (WPAR's bit 31 BNE when not 0) */

/* ================================================================ hw.c: the machine's time and its devices */
/* The machine on its buffers (MEM1, ARAM: the host's, zeroed by it), the host's callbacks copied, then gc_reset. */
void gc_start(struct gc *g, u8 *mem1, u8 *aram, const struct gc_host *host);
/* Power on: the processor (gc_cpu_reset) and every device; the memories keep their bytes; config, host and pads
 * stay; config.console_type set to GC_CONSOLE_RETAIL when 0. */
void gc_reset(struct gc *g);
/* Runs until the next field begins (one picture for the host), or a host call stopped the processor: then 0. */
u32 gc_run_frame(struct gc *g);
/* Runs `cycles` more, devices included (for the trials). */
void gc_run(struct gc *g, u32 cycles);
/* Brings every device up to the processor's clock. */
void gc_sync(struct gc *g);
/* Cycles until the next thing a device has to do (at least 1). */
u32 gc_next(const struct gc *g);
/* A device's interrupt line to the PI (`bits`: GC_INT_*) is now `on` (1) or off (0); g->irq follows, and the
 * processor's run ends soon when it rises. */
void gc_pi_set(struct gc *g, u32 bits, u32 on);
/* Each device: its power-on state, its registers (offset from its base), its time (cycles passed; cycles until
 * its next event, 0xFFFFFFFF: none). Writes to 32-bit registers carry the mask of the bytes written. */
void gc_pi_reset(struct gc *g);
u32 gc_pi_read32(struct gc *g, u32 offset);
void gc_pi_write32(struct gc *g, u32 offset, u32 value, u32 mask);
void gc_mi_reset(struct gc *g);
u32 gc_mi_read16(struct gc *g, u32 offset);
void gc_mi_write16(struct gc *g, u32 offset, u32 value);
void gc_dsp_reset(struct gc *g);
u32 gc_dsp_read16(struct gc *g, u32 offset);
void gc_dsp_write16(struct gc *g, u32 offset, u32 value);
void gc_dsp_advance(struct gc *g, u32 cycles);
u32 gc_dsp_next(const struct gc *g);
void gc_ai_reset(struct gc *g);
u32 gc_ai_read32(struct gc *g, u32 offset);
void gc_ai_write32(struct gc *g, u32 offset, u32 value, u32 mask);
void gc_ai_advance(struct gc *g, u32 cycles);
u32 gc_ai_next(const struct gc *g);
/* The sound the AI DMA played since the last call: at most `most` frames (left, right, 16 bits, host order),
 * the oldest first; the frames given. Its rate: 32000 or 48000 frames a second. */
u32 gc_ai_take(struct gc *g, s16 *out, u32 most);
u32 gc_ai_rate(const struct gc *g);
void gc_di_reset(struct gc *g);
u32 gc_di_read32(struct gc *g, u32 offset);
void gc_di_write32(struct gc *g, u32 offset, u32 value, u32 mask);
void gc_di_advance(struct gc *g, u32 cycles);
u32 gc_di_next(const struct gc *g);
void gc_si_reset(struct gc *g);
u32 gc_si_read32(struct gc *g, u32 offset);
void gc_si_write32(struct gc *g, u32 offset, u32 value, u32 mask);
void gc_si_advance(struct gc *g, u32 cycles);
u32 gc_si_next(const struct gc *g);
void gc_si_field(struct gc *g);                 /* a field began: the pads polled (called by vi.c) */
void gc_exi_reset(struct gc *g);
u32 gc_exi_read32(struct gc *g, u32 offset);
void gc_exi_write32(struct gc *g, u32 offset, u32 value, u32 mask);
void gc_exi_advance(struct gc *g, u32 cycles);
u32 gc_exi_next(const struct gc *g);
void gc_sram_sum(struct gc *g);                 /* the SRAM's two checksums made again */
/* The graphics processor (captured and counted, not drawn): its registers, the FIFO's bursts, the commands. */
void gc_gx_reset(struct gc *g);
u32 gc_cp_read16(struct gc *g, u32 offset);
void gc_cp_write16(struct gc *g, u32 offset, u32 value);
u32 gc_pe_read16(struct gc *g, u32 offset);
void gc_pe_write16(struct gc *g, u32 offset, u32 value);
void gc_fifo_burst(struct gc *g, const u8 *burst);              /* 32 bytes from the gather pipe */
void gc_gx_feed(struct gc *g, const u8 *bytes, u32 n);          /* bytes the GP reads from its FIFO */
void gc_gx_list(struct gc *g, u32 physical, u32 bytes);         /* a display list called (CALL_DL) */
u32 gc_gx_vertex_bytes(const struct gc *g, u32 vat);            /* one vertex's bytes now, for format `vat` (0-7) */

/* ================================================================ vi.c: the video interface */
void gc_vi_reset(struct gc *g);
u32 gc_vi_read16(struct gc *g, u32 offset);
void gc_vi_write16(struct gc *g, u32 offset, u32 value);
void gc_vi_advance(struct gc *g, u32 cycles);
u32 gc_vi_next(const struct gc *g);
u32 gc_vi_field_cycles(const struct gc *g);     /* a field's length in processor cycles (the host's pace) */
/* What the screen shows now: 1 and *p, or 0 when nothing is shown (VI off, or a picture not wholly in MEM1). */
u32 gc_vi_picture(const struct gc *g, struct gc_picture *p);
/* Line y (0 to p->height - 1) of that picture: p->width points into out[], as `order` says (GC_RGB_*). */
void gc_vi_row(const struct gc *g, const struct gc_picture *p, u32 y, u32 *out, u32 order);

/* ================================================================ boot.c: starting without the IPL */
/* What the IPL leaves before any program: the low memory's globals (0x80000000 to 0x800000FF, 0x80003000 to
 * 0x800030FF), the default exception stubs, the BATs, HID0, HID2, the GQRs, MSR = GC_BOOT_MSR, the time base at
 * the date (config.time_2000), the XF's identity post-matrix. g->boot is cleared. No device register is written. */
void gc_boot_machine(struct gc *g);
/* The host's disc (g->host): its header, bi2.bin, the video interface on in the disc's TV mode as the IPL leaves it,
 * its apploader run by the processor (entry, init, main as long as it asks for reads, close: within budgets of
 * cycles and of bytes read, host.boot_wait called on the way), then the processor at the game's entry. GC_BOOT_OK or
 * the reason (g->boot). */
u32 gc_boot_disc(struct gc *g);
/* A .dol in the host's memory: its sections in MEM1, its BSS emptied, the video interface on in config.tv_mode as
 * the IPL leaves it, the processor at its entry. */
u32 gc_boot_dol(struct gc *g, const u8 *dol, u32 bytes);
/* Whether `bytes` of `dol` are a .dol this machine can load: its sections in use (at least 1), else 0. */
u32 gc_dol_check(const u8 *dol, u32 bytes);
/* A function of the GameCube's run by the processor alone (no device advanced): r3 to r5, LR = the return stub,
 * at most `most` cycles, by slices of a million (host.boot_wait called after each); *result = r3 on return.
 * GC_BOOT_OK, GC_BOOT_APPLOADER_STUCK (too long) or GC_BOOT_APPLOADER_FAULT (an exception was taken:
 * g->boot.exception). Host calls GC_HC_REPORT met on the way are served (the string at r3 into g->tty). */
u32 gc_boot_call(struct gc *g, u32 address, u32 r3, u32 r4, u32 r5, u32 most, u32 *result);

#endif
