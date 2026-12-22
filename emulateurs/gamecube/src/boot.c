/* GC.XOA (GPL-2.0): starting without the IPL: what the IPL leaves, a disc's apploader run by the processor, a .dol. */
/*
 * The GameCube's boot ROM (the IPL) is never part of this program. What it leaves before a game runs is written
 * here instead, after the public descriptions of the machine (YAGCD chapters 4, 13, 14 and 18; WiiBrew's memory
 * map). Every line is ours.
 *
 * gc_boot_machine: what the IPL leaves, for a disc and for a .dol.
 *   - MEM1 0x00-0xFF and 0x3000-0x30FF emptied, then the OS's globals (big-endian words): 0x20 the normal boot's
 *     magic, 0x24 the version (1), 0x28 the memory's size, 0x2C the console's type, 0x30 the arena's low end (0),
 *     0x34 its high end (the end of MEM1; for a disc, bi2.bin's start: the apploader puts its FST below it and
 *     brings the arena down onto it, so that bi2.bin, which the game's OS reads later, stays whole), 0x38 and 0x3C
 *     the FST (the apploader's), 0xCC the TV mode, 0xD0 the ARAM's size, 0xEC the debug monitor (none: the end of
 *     MEM1), 0xF0 the simulated memory, 0xF4 bi2.bin (0 for a .dol), 0xF8 and 0xFC the bus and processor clocks,
 *     0x30D8 (8 bytes) the adjustment the OS adds to the time base for its "system time": minus the date in ticks;
 *   - the time base: the date in ticks (40.5 million a second) since 1 January 2000, as the IPL leaves it once it
 *     has set it from the clock, so that OSGetTime gives the date and the system time (time base + 0x30D8) counts
 *     from the power on;
 *   - `rfi` at the DSI, FP-unavailable and system-call vectors (0x300, 0x800, 0xC00): a fault before the OS has
 *     installed its own handlers comes back instead of running zeros;
 *   - the processor: IBAT0 and DBAT0 map 0x80000000 (256 MiB) to physical 0, DBAT1 maps 0xC0000000 to physical 0
 *     uncached and guarded, every other BAT 0; HID0, HID2 (quantized loads, gather pipe, paired singles), the GQRs
 *     and the segment registers 0; MSR = GC_BOOT_MSR (no external interrupt before the program installs its
 *     handlers; vectors at 0); r1 the stack, r2 and r13 the small-data bases the real IPL leaves (NTSC; a PAL disc
 *     gets the PAL IPL's); then gc_cpu_changed;
 *   - the XF's identity post-transform rows 0x3D to 0x3F (one family of programs never loads them).
 *   No device register is read or written there.
 *
 * vi_preset (gc_boot_disc and gc_boot_dol, once the TV mode is known): the video interface as the IPL leaves it, on
 * (DCR.ENB) in the mode written at 0x800000CC (DCR.FMT: NTSC or PAL), interlaced, with that mode's timings (VTR,
 * HTR0, VTO, VTE: 525 or 625 lines) and its two display interrupts allowed at the start of each field (DI0 on the
 * second field's first half-line, DI1 on line 1), its picture not read (PICCONF 0: nothing of ours is shown). The
 * SDK's VIInit (and libogc's VIDEO_Init) starts an NTSC 480i mode of its own when it finds the VI off, then reads the
 * console's mode from DCR.FMT: a PAL disc must find it on and PAL. HTR1, BBOI and BBEI, which only shape the real
 * signal, stay 0.
 *
 * gc_boot_disc: the host's disc. Its header (boot.bin, 0x440 bytes) is read where bi2.bin goes next (bi2 covers
 * it), its magic checked; bi2.bin (0x2000 bytes) goes to GC_BOOT_BI2, the arena's high end just below it, and its
 * country code chooses the TV mode; the header's first 0x20 bytes (the disc's identity) go to 0x80000000. The
 * apploader (header at disc 0x2440: entry, size, trailer; its code from 0x2460) is loaded to 0x81200000 and called
 * by the emulated processor through gc_boot_call: its entry gives its three functions, init gets our report
 * function, main is called as long as it returns non-zero, each time asking for one read of the disc (destination,
 * length, offset) that is served here straight into MEM1; close gives the game's entry. The arena's high end is
 * brought onto the FST the apploader loaded, and the processor waits at the game's entry with MSR = GC_BOOT_MSR and
 * the stack and small-data bases (r1, r2, r13) the IPL itself would still hold, whatever the apploader did with them.
 *
 * The page of stubs at GC_BOOT_STUBS (0x81300000, just above the apploader's 1 MiB):
 *   +0x00 hostcall GC_HC_REPORT, +0x04 blr: the report function given to init (the string at r3 goes to g->tty);
 *   +0x08 hostcall GC_HC_RETURN: the return address (LR) of every call made by gc_boot_call;
 *   +0x10, +0x14, +0x18: the entry's three slots (init, main, close);
 *   +0x20, +0x24, +0x28: main's three slots (destination, length, disc offset). They keep their values from one
 *   call to the next, as the real IPL's variables do.
 * gc_boot_call runs one function by slices of the processor alone (host.boot_wait called after each), serves its
 * reports, and stops it at its return, at any exception it takes, at any other host call (an illegal instruction on
 * the real Gekko: reported as vector 0x700) or when its budget is spent. During the call every exception vector of
 * the 750 holds a host call that stops the processor at once, so that a fault is reported where it happened (the
 * default stubs would repeat it, an empty vector would fault again over it); their words are put back after. When
 * the call fails, the MSR it began with is put back too: the processor is never left inside an exception handler
 * with translation off.
 *
 * gc_boot_dol: a .dol in the host's memory (never inside MEM1 itself): its 7 text and 11 data sections, its BSS
 * and its entry checked (gc_dol_check), the BSS emptied first, then the sections copied (some programs' BSS range
 * covers their small-data sections: copied after, they stay), the processor at the entry.
 *
 * Trust. A disc, an apploader and a .dol are the user's files, never trusted: every address, length, offset and
 * count they give is bounded before use (MEM1 through gc_mem1, the disc through its size, sums written so that
 * they cannot wrap); every call into the GameCube's code has a budget of cycles (BOOT_BUDGET), and the apploader's
 * calls all together another (BOOT_TOTAL: about 1.5 s on the PC, half a minute on the console at the interpreter's
 * estimated speed), at most 4096 reads and BOOT_READ_MOST bytes read. Nothing they do can make the host read or
 * write outside its buffers or run without end; host.boot_wait lets the host stay awake meanwhile.
 *
 * Byte order: MEM1 and the files are the GameCube's bytes, read and written through gc_be32 and gc_put_be32, or
 * copied as bytes: the same results on the PC and on the console. No floating point here (1.0f is its bits).
 *
 * boot_own[] (struct gc), cleared by gc_boot_machine: 0 the processor cycles spent by gc_boot_call in all (wrapping),
 * 1 the reports served, 2 the characters they added to g->tty, 3 the cycles of the last call; 4 to 15 unused (0). */
#include "gc.h"

/* What the IPL leaves. */
#define IPL_BOOT_MAGIC 0x0D15EA5Eu      /* 0x80000020: a normal boot */
#define IPL_ARENA_HI 0x81800000u        /* 0x80000034 before the apploader: the end of MEM1 */
#define IPL_MONITOR 0x81800000u         /* 0x800000EC: no debug monitor, the end of MEM1 */
#define IPL_HID0 0x0011C464u
#define IPL_BAT0U 0x80001FFFu           /* 0x80000000, 256 MiB, seen in supervisor and user state */
#define IPL_BAT0L 0x00000002u           /*   physical 0, read and write */
#define IPL_DBAT1U 0xC0001FFFu          /* 0xC0000000, 256 MiB */
#define IPL_DBAT1L 0x0000002Au          /*   physical 0, cache-inhibited, guarded, read and write */
#define IPL_R2_NTSC 0x81465CC0u         /* the small-data bases the NTSC IPL leaves */
#define IPL_R13_NTSC 0x81465320u
#define IPL_R2_PAL 0x814B5B20u          /* and the PAL one */
#define IPL_R13_PAL 0x814B4FC0u
#define PPC_RFI 0x4C000064u
#define PPC_BLR 0x4E800020u
#define XF_ONE 0x3F800000u              /* 1.0f */

/* MEM1 offsets of the OS's globals. */
#define LOW_BOOT_MAGIC 0x20u
#define LOW_VERSION 0x24u
#define LOW_MEMORY 0x28u
#define LOW_CONSOLE 0x2Cu
#define LOW_ARENA_LO 0x30u
#define LOW_ARENA_HI 0x34u
#define LOW_FST_AT 0x38u
#define LOW_FST_MAX 0x3Cu
#define LOW_TV 0xCCu
#define LOW_ARAM 0xD0u
#define LOW_MONITOR 0xECu
#define LOW_SIMULATED 0xF0u
#define LOW_BI2 0xF4u
#define LOW_BUS_HZ 0xF8u
#define LOW_CPU_HZ 0xFCu
#define LOW_OS 0x3000u
#define LOW_SYSTEM_TIME 0x30D8u
#define LOW_AREA_BYTES 0x100u
#define DISC_ID_BYTES 0x20u             /* the header's first bytes: game code, maker, disc, version... magic */

/* The disc's numbers. */
#define DISC_MAGIC_AT 0x1Cu
#define BI2_COUNTRY 0x18u
#define REGION_EUROPE 2u
#define REGION_UNKNOWN 0xFFu
#define APPLOADER_HEAD_BYTES 0x20u      /* date, entry (+0x10), size (+0x14), trailer (+0x18) */
#define APPLOADER_CODE (GC_APPLOADER_DISC + APPLOADER_HEAD_BYTES)

/* The page of stubs. */
#define STUB_PAGE_BYTES 0x40u
#define STUB_REPORT (GC_BOOT_STUBS + 0x00u)
#define STUB_RETURN (GC_BOOT_STUBS + 0x08u)
#define SLOT_ENTRY (GC_BOOT_STUBS + 0x10u)
#define SLOT_MAIN (GC_BOOT_STUBS + 0x20u)

/* The budgets. */
#define BOOT_SLICE 1000000u             /* processor cycles a pass of gc_cpu_run */
#define BOOT_BUDGET 50000000u           /* cycles each call of the apploader may take */
#define BOOT_TOTAL 500000000u           /* cycles all its calls may take together */
#define BOOT_REQUESTS 4096u             /* reads the apploader may ask for */
#define BOOT_READ_MOST (4u * GC_MEM1_BYTES)     /* bytes they may bring in all (96 MiB) */
#define BOOT_REPORT_MOST 255u           /* characters of one report */

/* The video interface as the IPL leaves it (vi_preset): each mode's interlaced timings. VTR: equalization
 * half-lines and active lines a field; VTO, VTE: the half-lines before (PRB) and after (PSB) the active ones in the
 * odd and even fields, so that 3 EQU + PRB + 2 ACV + PSB makes a field: 525 half-lines (NTSC), 625 (PAL); HTR0: a
 * half-line's 13.5 MHz clocks (HLW: 429 or 432) and the colour burst's place (HCE, HCS). */
struct vi_timing { u16 equ, acv, prb_odd, prb_even, psb_odd, psb_even, hlw, hce, hcs; };
static const struct vi_timing VI_NTSC = { 6, 240, 24, 25, 3, 2, 429, 105, 71 };
static const struct vi_timing VI_PAL = { 5, 287, 35, 36, 1, 0, 432, 106, 75 };
#define VI_DCR_ON 0x0001u               /* DCR: ENB, interlaced; FMT (bits 8-9) 0 NTSC, 1 PAL */
#define VI_DI_ON 0x1000u                /* a display interrupt's high half: its enable */

/* A .dol's header: the 18 sections' file offsets, load addresses and sizes (text 0-6, then data 7-17). */
#define DOL_SECTIONS 18u
#define DOL_OFFSETS 0x00u
#define DOL_ADDRESSES 0x48u
#define DOL_SIZES 0x90u
#define DOL_BSS 0xD8u
#define DOL_BSS_BYTES 0xDCu
#define DOL_ENTRY 0xE0u

/* ---------------------------------------------------------------- MEM1 and the disc */

/* MEM1 bytes [physical, physical + bytes) when they lie wholly inside, else 0. */
static u8 *at(struct gc *g, u32 physical, u32 bytes) {
    return g->mem1 ? gc_mem1(g, physical, bytes) : (u8 *)0;
}

static u32 inside_mem1(u32 physical, u32 bytes) {
    return physical < GC_MEM1_BYTES && bytes <= GC_MEM1_BYTES - physical;
}

static u32 word(struct gc *g, u32 physical) {
    const u8 *p = at(g, physical, 4u);
    return p ? gc_be32(p) : 0u;
}

static void put(struct gc *g, u32 physical, u32 value) {
    u8 *p = at(g, physical, 4u);
    if (p) gc_put_be32(p, value);
}

static void wipe(struct gc *g, u32 physical, u32 bytes) {
    u8 *p = at(g, physical, bytes);
    if (p) __builtin_memset(p, 0, bytes);
}

/* `bytes` of the disc from `offset` into `out`, all of them inside the disc and all given by the host: 1, else 0. */
static u32 disc_get(struct gc *g, u32 offset, u8 *out, u32 bytes) {
    u32 size = g->host.disc_bytes;
    if (!out || !g->host.disc_read || offset > size || bytes > size - offset) return 0;
    return !bytes || g->host.disc_read(g->host.self, offset, out, bytes) == bytes;
}

/* ---------------------------------------------------------------- what the IPL leaves */

void gc_boot_machine(struct gc *g) {
    struct gc_cpu *c = &g->cpu;
    u8 *time;
    u64 date;
    __builtin_memset(&g->boot, 0, sizeof g->boot);
    for (u32 i = 0; i < 16u; ++i) g->boot_own[i] = 0;

    /* The OS's globals; what is not written here stays 0: the arena's low end, the FST, bi2.bin. */
    wipe(g, 0, LOW_AREA_BYTES);
    wipe(g, LOW_OS, LOW_AREA_BYTES);
    put(g, LOW_BOOT_MAGIC, IPL_BOOT_MAGIC);
    put(g, LOW_VERSION, 1u);
    put(g, LOW_MEMORY, GC_MEM1_BYTES);
    put(g, LOW_CONSOLE, g->config.console_type ? g->config.console_type : GC_CONSOLE_RETAIL);
    put(g, LOW_ARENA_HI, IPL_ARENA_HI);
    put(g, LOW_TV, g->config.tv_mode);
    put(g, LOW_ARAM, GC_ARAM_BYTES);
    put(g, LOW_MONITOR, IPL_MONITOR);
    put(g, LOW_SIMULATED, GC_MEM1_BYTES);
    put(g, LOW_BUS_HZ, GC_BUS_HZ);
    put(g, LOW_CPU_HZ, GC_CPU_HZ);
    date = (u64)g->config.time_2000 * GC_TB_HZ;
    time = at(g, LOW_SYSTEM_TIME, 8u);
    if (time) gc_put_be64(time, 0u - date);

    /* The default exception stubs. */
    put(g, GC_EXC_DSI, PPC_RFI);
    put(g, GC_EXC_FPU, PPC_RFI);
    put(g, GC_EXC_SYSCALL, PPC_RFI);

    /* The processor. */
    for (u32 n = GC_SPR_IBAT0U; n <= (u32)GC_SPR_DBAT3L; ++n) c->spr[n] = 0;
    c->spr[GC_SPR_IBAT0U] = IPL_BAT0U;
    c->spr[GC_SPR_IBAT0L] = IPL_BAT0L;
    c->spr[GC_SPR_DBAT0U] = IPL_BAT0U;
    c->spr[GC_SPR_DBAT0L] = IPL_BAT0L;
    c->spr[GC_SPR_DBAT1U] = IPL_DBAT1U;
    c->spr[GC_SPR_DBAT1L] = IPL_DBAT1L;
    c->spr[GC_SPR_HID0] = IPL_HID0;
    c->spr[GC_SPR_HID2] = GC_HID2_LSQE | GC_HID2_WPE | GC_HID2_PSE;
    for (u32 i = 0; i < 8u; ++i) c->spr[GC_SPR_GQR0 + i] = 0;
    for (u32 i = 0; i < 16u; ++i) c->sr[i] = 0;
    c->msr = GC_BOOT_MSR;
    c->gpr[1] = GC_BOOT_STACK;
    c->gpr[2] = IPL_R2_NTSC;
    c->gpr[13] = IPL_R13_NTSC;
    c->stopped = 0;
    (void)gc_cpu_timebase(g);                           /* brought up to the clock, then set to the date */
    c->tb = date;
    gc_cpu_changed(g);

    /* The XF's identity post-transform rows (XF 0x500 + 4 x row + column). */
    g->gx.xf[0x5F4] = XF_ONE;
    g->gx.xf[0x5F9] = XF_ONE;
    g->gx.xf[0x5FE] = XF_ONE;
}

/* A 32-bit register of the video interface: its high half first (the lower address), then its low half. */
static void vi_pair(struct gc *g, u32 offset, u32 high, u32 low) {
    gc_vi_write16(g, offset, high);
    gc_vi_write16(g, offset + 2u, low);
}

/* The video interface as the IPL leaves it (see the top of this file): on, in `tv` (GC_TV_PAL, else NTSC). */
static void vi_preset(struct gc *g, u32 tv) {
    const struct vi_timing *t = tv == GC_TV_PAL ? &VI_PAL : &VI_NTSC;
    u32 field = 3u * t->equ + t->prb_odd + 2u * t->acv + t->psb_odd;       /* the first field's half-lines */
    gc_vi_write16(g, 0x00, ((u32)t->acv << 4) | t->equ);                   /* VTR */
    vi_pair(g, 0x04, ((u32)t->hcs << 8) | t->hce, t->hlw);                 /* HTR0 */
    vi_pair(g, 0x0C, t->psb_odd, t->prb_odd);                              /* VTO */
    vi_pair(g, 0x10, t->psb_even, t->prb_even);                            /* VTE */
    vi_pair(g, 0x30, VI_DI_ON | (field / 2u + 1u), t->hlw + 1u);           /* DI0: the second field's first half-line */
    vi_pair(g, 0x34, VI_DI_ON | 1u, 1u);                                   /* DI1: line 1 */
    gc_vi_write16(g, 0x48, 0);                                             /* PICCONF: no picture read */
    gc_vi_write16(g, 0x02, VI_DCR_ON | (tv == GC_TV_PAL ? 0x0100u : 0u)); /* DCR last: on, its format */
}

/* ---------------------------------------------------------------- a function of the GameCube's */

/* The 750's exception vectors (MSR[IP] off). While gc_boot_call runs a function, each holds a host call that stops
 * the processor at once: a fault is caught where it happened (the default stubs would repeat it, an empty vector
 * would fault again over it and hide where). Their words are put back after the call. */
static const u16 vectors[] = { 0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x800, 0x900, 0xC00, 0xD00, 0xF00,
                               0x1300, 0x1400, 0x1700 };
#define VECTORS (sizeof vectors / sizeof vectors[0])

/* The page of stubs, written when it is not there; `fresh`: the slots emptied too. */
static void stubs(struct gc *g, u32 fresh) {
    u8 *p = at(g, gc_phys(GC_BOOT_STUBS), STUB_PAGE_BYTES);
    if (!p) return;
    if (fresh) __builtin_memset(p, 0, STUB_PAGE_BYTES);
    if (gc_be32(p) != GC_HOSTCALL(GC_HC_REPORT) || gc_be32(p + 4) != PPC_BLR || gc_be32(p + 8) != GC_HOSTCALL(GC_HC_RETURN)) {
        gc_put_be32(p, GC_HOSTCALL(GC_HC_REPORT));
        gc_put_be32(p + 4, PPC_BLR);
        gc_put_be32(p + 8, GC_HOSTCALL(GC_HC_RETURN));
    }
}

/* The report function: the string at `address` (MEM1 only, at most 255 characters, up to a 0), its printable
 * characters and newlines appended to g->tty. */
static void report(struct gc *g, u32 address) {
    u32 physical = gc_phys(address), n;
    const u8 *p;
    g->boot_own[1]++;
    if (!inside_mem1(physical, 1u)) return;
    n = GC_MEM1_BYTES - physical;
    if (n > BOOT_REPORT_MOST) n = BOOT_REPORT_MOST;
    p = at(g, physical, n);
    for (u32 i = 0; p && i < n && p[i]; ++i) {
        u32 ch = p[i];
        if (ch == '\n' || (ch >= 0x20u && ch < 0x7Fu)) {
            gc_tty(g, ch);
            g->boot_own[2]++;
        }
    }
}

u32 gc_boot_call(struct gc *g, u32 address, u32 r3, u32 r4, u32 r5, u32 most, u32 *result) {
    struct gc_cpu *c = &g->cpu;
    u32 saved = c->hostcalls_on, msr = c->msr, exceptions = c->exceptions, spent = 0, code = GC_BOOT_APPLOADER_STUCK;
    u32 kept[VECTORS];
    if (result) *result = 0;
    stubs(g, 0);
    for (u32 i = 0; i < VECTORS; ++i) {
        kept[i] = word(g, vectors[i]);
        put(g, vectors[i], GC_HOSTCALL(GC_HC_END));
    }
    c->hostcalls_on = 1;
    c->gpr[3] = r3;
    c->gpr[4] = r4;
    c->gpr[5] = r5;
    c->lr = STUB_RETURN;
    c->pc = address;
    c->stopped = 0;
    while (spent < most) {
        u32 left = most - spent, before = c->cycles, used;
        gc_cpu_run(g, left < BOOT_SLICE ? left : BOOT_SLICE);
        used = c->cycles - before;
        if (!used) used = 1;                            /* never a pass that does not count */
        spent = used < left ? spent + used : most;
        if (g->host.boot_wait) g->host.boot_wait(g->host.self);
        if (c->exceptions != exceptions) {              /* a fault: the default stubs would only repeat it */
            g->boot.exception = c->last_exception;
            g->boot.exception_pc = c->last_exception_pc;
            code = GC_BOOT_APPLOADER_FAULT;
            break;
        }
        if (!c->stopped) continue;
        if (c->stopped == GC_STOP_HOSTCALL && c->hostcall == GC_HC_REPORT) {
            report(g, c->gpr[3]);                       /* then on: pc is already on the stub's blr */
            c->stopped = 0;
            continue;
        }
        if (c->stopped == GC_STOP_HOSTCALL && c->hostcall == GC_HC_RETURN) {
            if (result) *result = c->gpr[3];
            code = GC_BOOT_OK;
            break;
        }
        /* Any other host call: on the real Gekko, an illegal instruction (program exception) where it stands. */
        g->boot.exception = c->stopped == GC_STOP_HOSTCALL ? GC_EXC_PROGRAM : 0u;
        g->boot.exception_pc = c->stopped == GC_STOP_HOSTCALL ? c->pc - 4u : c->pc;
        code = GC_BOOT_APPLOADER_FAULT;
        break;
    }
    for (u32 i = 0; i < VECTORS; ++i) put(g, vectors[i], kept[i]);
    g->boot_own[0] += spent;
    g->boot_own[3] = spent;
    c->hostcalls_on = saved;
    c->stopped = 0;
    if (code != GC_BOOT_OK && c->msr != msr) {          /* stopped inside an exception handler (translation off,
                                                         * the default stubs' rfi not yet run): the MSR it began with */
        c->msr = msr;
        gc_cpu_changed(g);
    }
    return code;
}

/* ---------------------------------------------------------------- a disc */

static u32 refuse(struct gc *g, u32 code) {
    g->boot.error = code;
    return code;
}

/* A function of the apploader: inside its 1 MiB, on a word. */
static u32 apploader_function(u32 address) {
    return address >= GC_APPLOADER_AT && address - GC_APPLOADER_AT < GC_APPLOADER_MOST && !(address & 3u);
}

/* One call of the apploader: its own budget, cut to what the boot's whole one leaves (boot_own[0]: the cycles its
 * calls took so far); nothing left: GC_BOOT_APPLOADER_STUCK, the call not made (nor counted). */
static u32 apploader_call(struct gc *g, u32 address, u32 r3, u32 r4, u32 r5, u32 *result) {
    u32 spent = g->boot_own[0], most = BOOT_BUDGET;
    if (spent >= BOOT_TOTAL) return GC_BOOT_APPLOADER_STUCK;
    if (most > BOOT_TOTAL - spent) most = BOOT_TOTAL - spent;
    g->boot.apploader_calls++;
    return gc_boot_call(g, address, r3, r4, r5, most, result);
}

u32 gc_boot_disc(struct gc *g) {
    struct gc_cpu *c = &g->cpu;
    const u32 bi2 = gc_phys(GC_BOOT_BI2), slots = gc_phys(SLOT_ENTRY), request = gc_phys(SLOT_MAIN);
    u32 disc = g->host.disc_bytes, region, tv, crc, entry, size, trailer, code, more, game, fst, arena;
    u32 functions[3];
    u8 id[DISC_ID_BYTES], head[APPLOADER_HEAD_BYTES];
    u8 *scratch;

    __builtin_memset(&g->boot, 0, sizeof g->boot);
    g->boot.kind = GC_KIND_DISC;
    g->boot.region = REGION_UNKNOWN;
    g->boot.tv_mode = g->config.tv_mode;
    if (!g->host.disc_read || !disc || !g->mem1) return refuse(g, GC_BOOT_NO_DISC);
    if (disc < APPLOADER_CODE) return refuse(g, GC_BOOT_SHORT_DISC);

    /* The header, read where bi2.bin goes next (bi2 covers it wholly): its magic, the disc's identity. */
    scratch = at(g, bi2, GC_DISC_BI2_BYTES);
    if (!disc_get(g, 0, scratch, GC_DISC_HEADER_BYTES)) {
        wipe(g, bi2, GC_DISC_BI2_BYTES);
        return refuse(g, GC_BOOT_SHORT_DISC);
    }
    for (u32 i = 0; i < DISC_ID_BYTES; ++i) id[i] = scratch[i];
    crc = gc_crc32(0, id, DISC_ID_BYTES);
    g->boot.disc_crc = crc;
    if (gc_be32(id + DISC_MAGIC_AT) != GC_DISC_MAGIC) {
        wipe(g, bi2, GC_DISC_BI2_BYTES);
        return refuse(g, GC_BOOT_NOT_GAMECUBE);
    }
    if (!disc_get(g, GC_DISC_BI2, scratch, GC_DISC_BI2_BYTES)) {
        wipe(g, bi2, GC_DISC_BI2_BYTES);
        return refuse(g, GC_BOOT_SHORT_DISC);
    }
    region = gc_be32(scratch + BI2_COUNTRY);
    tv = g->config.force_tv ? g->config.tv_mode : region == REGION_EUROPE ? (u32)GC_TV_PAL : (u32)GC_TV_NTSC;

    /* What the IPL leaves, then the disc's own. */
    gc_boot_machine(g);
    for (u32 i = 0; i < DISC_ID_BYTES; ++i) g->mem1[i] = id[i];
    put(g, LOW_TV, tv);
    vi_preset(g, tv);
    put(g, LOW_BI2, GC_BOOT_BI2);
    put(g, LOW_ARENA_HI, GC_BOOT_BI2);                  /* the apploader's FST goes below bi2.bin, never over it */
    if (region == REGION_EUROPE) {
        c->gpr[2] = IPL_R2_PAL;
        c->gpr[13] = IPL_R13_PAL;
    }
    g->boot.kind = GC_KIND_DISC;
    g->boot.region = region;
    g->boot.tv_mode = tv;
    g->boot.disc_crc = crc;

    /* The apploader: its header, then its code (and trailer) at 0x81200000. */
    if (!disc_get(g, GC_APPLOADER_DISC, head, APPLOADER_HEAD_BYTES)) return refuse(g, GC_BOOT_SHORT_DISC);
    entry = gc_be32(head + 0x10);
    size = gc_be32(head + 0x14);
    trailer = gc_be32(head + 0x18);
    if (size > GC_APPLOADER_MOST || trailer > GC_APPLOADER_MOST - size || size + trailer > disc - APPLOADER_CODE)
        return refuse(g, GC_BOOT_APPLOADER_SIZE);
    if (entry < GC_APPLOADER_AT || entry - GC_APPLOADER_AT >= size || (entry & 3u))
        return refuse(g, GC_BOOT_APPLOADER_ENTRY);
    if (!disc_get(g, APPLOADER_CODE, at(g, gc_phys(GC_APPLOADER_AT), size + trailer), size + trailer))
        return refuse(g, GC_BOOT_SHORT_DISC);
    g->boot.apploader_bytes = size + trailer;

    /* Its entry gives its three functions. */
    stubs(g, 1);
    code = apploader_call(g, entry, SLOT_ENTRY, SLOT_ENTRY + 4u, SLOT_ENTRY + 8u, &more);
    if (code != GC_BOOT_OK) return refuse(g, code);
    for (u32 i = 0; i < 3u; ++i) {
        functions[i] = word(g, slots + 4u * i);
        if (!apploader_function(functions[i])) return refuse(g, GC_BOOT_APPLOADER_ENTRY);
    }

    /* init(report). */
    code = apploader_call(g, functions[0], STUB_REPORT, 0, 0, &more);
    if (code != GC_BOOT_OK) return refuse(g, code);

    /* main(&destination, &length, &offset) as long as it asks for a read: 4096 reads at most, BOOT_READ_MOST bytes
     * in all (read_bytes never goes past it, so it never wraps). */
    for (;;) {
        u32 to, length, offset;
        code = apploader_call(g, functions[1], SLOT_MAIN, SLOT_MAIN + 4u, SLOT_MAIN + 8u, &more);
        if (code != GC_BOOT_OK) return refuse(g, code);
        if (!more) break;
        if (g->boot.reads >= BOOT_REQUESTS) return refuse(g, GC_BOOT_APPLOADER_STUCK);
        to = gc_phys(word(g, request));
        length = word(g, request + 4u);
        offset = word(g, request + 8u);
        if (length > BOOT_READ_MOST - g->boot.read_bytes) return refuse(g, GC_BOOT_APPLOADER_STUCK);
        if (!disc_get(g, offset, at(g, to, length), length)) return refuse(g, GC_BOOT_APPLOADER_READ);
        g->boot.reads++;
        g->boot.read_bytes += length;
        if (g->host.boot_wait) g->host.boot_wait(g->host.self);
    }

    /* close() gives the game's entry. */
    code = apploader_call(g, functions[2], 0, 0, 0, &game);
    if (code != GC_BOOT_OK) return refuse(g, code);
    if ((game & 3u) || !inside_mem1(gc_phys(game), 4u)) return refuse(g, GC_BOOT_BAD_ENTRY);

    /* The FST the apploader loaded, and the arena's high end on its bottom. */
    fst = word(g, LOW_FST_AT);
    g->boot.fst_at = fst;
    g->boot.fst_bytes = word(g, LOW_FST_MAX);
    arena = word(g, LOW_ARENA_HI);
    if (fst && arena > fst) put(g, LOW_ARENA_HI, fst);

    /* The processor at the game's entry, with the registers the IPL itself would still hold. */
    c->gpr[1] = GC_BOOT_STACK;
    c->gpr[2] = region == REGION_EUROPE ? IPL_R2_PAL : IPL_R2_NTSC;
    c->gpr[13] = region == REGION_EUROPE ? IPL_R13_PAL : IPL_R13_NTSC;
    c->pc = game;
    c->msr = GC_BOOT_MSR;
    c->stopped = 0;
    gc_cpu_changed(g);
    g->boot.entry = game;
    g->boot.error = GC_BOOT_OK;
    return GC_BOOT_OK;
}

/* ---------------------------------------------------------------- a .dol */

/* GC_BOOT_OK and the sections in use and their bytes, or the reason the .dol cannot be loaded. */
static u32 dol_examine(const u8 *dol, u32 bytes, u32 *sections, u32 *image) {
    u32 used = 0, sum = 0, bss, bss_bytes, entry;
    if (!dol || bytes < GC_DOL_HEADER_BYTES) return GC_BOOT_DOL_HEADER;
    for (u32 i = 0; i < DOL_SECTIONS; ++i) {
        u32 offset = gc_be32(dol + DOL_OFFSETS + 4u * i);
        u32 address = gc_be32(dol + DOL_ADDRESSES + 4u * i);
        u32 size = gc_be32(dol + DOL_SIZES + 4u * i);
        if (!size) continue;
        if (offset < GC_DOL_HEADER_BYTES || offset > bytes || size > bytes - offset) return GC_BOOT_DOL_SECTION;
        if (!inside_mem1(gc_phys(address), size)) return GC_BOOT_DOL_SECTION;
        used++;
        sum += size;                                    /* each at most 24 MiB: 18 of them cannot wrap */
    }
    bss = gc_be32(dol + DOL_BSS);
    bss_bytes = gc_be32(dol + DOL_BSS_BYTES);
    if (bss_bytes && !inside_mem1(gc_phys(bss), bss_bytes)) return GC_BOOT_DOL_SECTION;
    if (!used) return GC_BOOT_DOL_HEADER;
    entry = gc_be32(dol + DOL_ENTRY);
    if ((entry & 3u) || !inside_mem1(gc_phys(entry), 4u)) return GC_BOOT_DOL_ENTRY;
    *sections = used;
    *image = sum;
    return GC_BOOT_OK;
}

u32 gc_dol_check(const u8 *dol, u32 bytes) {
    u32 sections = 0, image = 0;
    return dol_examine(dol, bytes, &sections, &image) == GC_BOOT_OK ? sections : 0u;
}

u32 gc_boot_dol(struct gc *g, const u8 *dol, u32 bytes) {
    struct gc_cpu *c = &g->cpu;
    u32 sections = 0, image = 0, code = dol_examine(dol, bytes, &sections, &image), entry;
    if (code != GC_BOOT_OK) {
        __builtin_memset(&g->boot, 0, sizeof g->boot);
        g->boot.kind = GC_KIND_DOL;
        g->boot.region = REGION_UNKNOWN;
        g->boot.tv_mode = g->config.tv_mode;
        return refuse(g, code);
    }
    gc_boot_machine(g);
    vi_preset(g, g->config.tv_mode);

    /* The BSS emptied first, then the sections (those it covers stay). */
    if (gc_be32(dol + DOL_BSS_BYTES)) wipe(g, gc_phys(gc_be32(dol + DOL_BSS)), gc_be32(dol + DOL_BSS_BYTES));
    for (u32 i = 0; i < DOL_SECTIONS; ++i) {
        u32 offset = gc_be32(dol + DOL_OFFSETS + 4u * i);
        u32 size = gc_be32(dol + DOL_SIZES + 4u * i);
        u8 *to = size ? at(g, gc_phys(gc_be32(dol + DOL_ADDRESSES + 4u * i)), size) : (u8 *)0;
        if (to) __builtin_memcpy(to, dol + offset, size);
    }

    entry = gc_be32(dol + DOL_ENTRY);
    c->pc = entry;
    c->msr = GC_BOOT_MSR;
    c->gpr[1] = GC_BOOT_STACK;
    c->stopped = 0;
    gc_cpu_changed(g);
    g->boot.kind = GC_KIND_DOL;
    g->boot.region = REGION_UNKNOWN;
    g->boot.tv_mode = g->config.tv_mode;
    g->boot.entry = entry;
    g->boot.sections = sections;
    g->boot.image_bytes = image;
    g->boot.error = GC_BOOT_OK;
    return GC_BOOT_OK;
}
