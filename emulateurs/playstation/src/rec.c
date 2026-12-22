/* PS1.XOA (GPL-2.0): the processor translated to the console's own (MIPS R3000A to PowerPC), 17 December 2026: the
 * user's "travaille un maximum pour que l'émulateur tourne à 100 %". Interpreted (cpu.c), the console spent some
 * 300 of its cycles on each of the PlayStation's instructions (31.6 ms of a race's picture, 20 ms being all there
 * is). Here a run of instructions (a block: up to its jump and the jump's slot, 48 at most) is turned once into the
 * console's code, kept, and run directly the next times.
 *
 * It does exactly what cpu.c does, cycle for cycle, so that the PC can check it picture by picture against the
 * interpreter (essais/essai_rec.py, the console's processor modelled by ppc_sim.c):
 * - two cycles an instruction; a block runs only when all of it fits before the run's end, otherwise the
 *   interpreter takes the instructions one by one up to the end;
 * - a device is reached with the cycles it would see in cpu.c; after it, the block gives the hand back (after that
 *   instruction) if an interrupt is asked and let through, if a device brought the run's end to now (ps1_soon), if a
 *   test ended, or if its own code was written over;
 * - a load reaches its register after the next instruction, as in cpu.c (the value on its way in r28); one in a
 *   jump's slot goes on its way to the next block (its register's number in r27): it lands there before the
 *   block's first instruction when that one neither reads nor loads that register (each block says which its first
 *   instruction reads), else the interpreter takes that instruction;
 * - what would raise an exception (an address not aligned, an addition that overflows, the geometry engine off) is
 *   left to the interpreter, which runs that instruction again from the same state; so are the coprocessor 0,
 *   SYSCALL, BREAK and the memory's first 256 bytes (the BIOS's calls, whose printing the journal keeps);
 * - the main memory and the scratchpad are reached directly; anything else through bus.c; a write to a 4 KiB page
 *   word that is translated code lets the code of its 4 KiB page go (as do the transfers, PS1_WROTE); a game's data
 *   often shares a page with its code, and is written there without any of it going.
 *
 * Registers of the console (PowerPC, 32 bits, the program's own calling convention): r31 the processor's state
 * (struct ps1_cpu), r30 the main memory, r29 the cycles at the block's start, r28 a load's value on its way, r27
 * where the jump goes, r14-r26 thirteen of the PlayStation's registers kept there all the time (MAP); r0, r3-r12
 * for the work of an instruction. The translated code is entered through a small piece made once (enter), which
 * keeps the program's registers r14-r31, and goes from block to block through a table of the blocks by address
 * (dispatch) without coming back to C until it has to. */
#include "ps1.h"

#define SR_IEC 0x1u
#define SR_ISOLATE 0x10000u
#define SR_CU2 0x40000000u

#define MOST 48u                                /* Instructions in a block, at most (a jump's slot included). */
#define BLOCK_WORDS 12288u                      /* Words of code a block may need, at most (checked). */
#define TABLE_RAM (PS1_RAM_BYTES / 4u)          /* The table: a word for each of the main memory's words, */
#define TABLE_WORDS (TABLE_RAM + PS1_BIOS_BYTES / 4u)   /* then for each of the BIOS's. */
#define PAGES (PS1_RAM_BYTES >> 12)
#define NOT_HERE 1u                             /* In the table: an instruction left to the interpreter. */

/* The host. On the console, the code made is run; on the PC, a model of the console's processor runs it
 * (ppc_sim.c), and the addresses the code uses are the model's. */
#if defined(__powerpc__)
static u32 host(const void *x) { return (u32)x; }
static void host_run(u32 entry) { ((void (*)(void))entry)(); }
static u32 host_helper(u32 (*f)(u32, u32)) { return (u32)f; }
static void host_map(void *x, u32 bytes, u32 kind) { (void)x; (void)bytes; (void)kind; }
static void host_made(const u32 *from, u32 words) {
    u32 a = (u32)from & ~127u, end = (u32)(from + words);
    for (u32 at = a; at < end; at += 128u) __asm__ volatile("dcbst 0,%0" :: "r"(at) : "memory");
    __asm__ volatile("sync" ::: "memory");
    for (u32 at = a; at < end; at += 128u) __asm__ volatile("icbi 0,%0" :: "r"(at) : "memory");
    __asm__ volatile("sync; isync" ::: "memory");
}
#else
u32 ppc_sim_address(const void *x);
void ppc_sim_run(u32 entry);
u32 ppc_sim_helper(u32 (*f)(u32, u32));
void ppc_sim_map(void *x, u32 bytes, u32 kind);
static u32 host(const void *x) { return ppc_sim_address(x); }
static void host_run(u32 entry) { ppc_sim_run(entry); }
static u32 host_helper(u32 (*f)(u32, u32)) { return ppc_sim_helper(f); }
static void host_map(void *x, u32 bytes, u32 kind) { ppc_sim_map(x, bytes, kind); }
static void host_made(const u32 *from, u32 words) { (void)from; (void)words; }
#endif
enum { MAP_WORDS = 0, MAP_BYTES = 1 };          /* ppc_sim_map: read as the host's words, or as bytes. */

struct ps1_rec {
    u32 *table;                                 /* The host's address of each block, by the instruction's place. */
    u8 pages[PAGES];                            /* 1: a block starts in this page; 2: one from the page before ends here. */
    u8 words[TABLE_RAM];                        /* 1: this word of the main memory is translated code. */
    u32 *code, *code_at, *code_end, *code_first;
    u32 *enter, *exit, *exit_raw, *dispatch, *lands;
    u32 *slow_read[3], *slow_write[3], *leave, *bail;   /* Shared by every block: what is not the usual. */
    u32 counts[6];                              /* Blocks, words made, times let go, interpreted, entries, pages let go. */
};

static struct ps1 *m;                           /* The machine (one, PS1.XOA's): the helpers' and the compiler's. */

/* ---------------------------------------------------------------- the state's places (struct ps1_cpu) */
#define CPU(field) ((u32)__builtin_offsetof(struct ps1_cpu, field))
#define REG(g) (CPU(r) + 4u * (g))

/* ---------------------------------------------------------------- the console's instructions */
static u32 *out;

static void put(u32 w) { *out++ = w; }
static void d_form(u32 op, u32 d, u32 a, u32 imm) { put((op << 26) | (d << 21) | (a << 16) | (imm & 0xffffu)); }
static void x_form(u32 s, u32 a, u32 b, u32 xo) { put((31u << 26) | (s << 21) | (a << 16) | (b << 11) | (xo << 1)); }
static void addi(u32 d, u32 a, u32 imm) { d_form(14, d, a, imm); }     /* a: never r0 (it would mean 0) */
static void addis(u32 d, u32 a, u32 imm) { d_form(15, d, a, imm); }
static void li(u32 d, u32 imm) { d_form(14, d, 0, imm); }
static void lis(u32 d, u32 imm) { d_form(15, d, 0, imm); }
static void ori(u32 a, u32 s, u32 imm) { d_form(24, s, a, imm); }
static void xori(u32 a, u32 s, u32 imm) { d_form(26, s, a, imm); }
static void xoris(u32 a, u32 s, u32 imm) { d_form(27, s, a, imm); }
static void andi_(u32 a, u32 s, u32 imm) { d_form(28, s, a, imm); }
static void andis_(u32 a, u32 s, u32 imm) { d_form(29, s, a, imm); }
static void lwz(u32 d, u32 a, u32 off) { d_form(32, d, a, off); }
static void stw(u32 s, u32 a, u32 off) { d_form(36, s, a, off); }
static void stwu(u32 s, u32 a, u32 off) { d_form(37, s, a, off); }
static void lmw(u32 d, u32 a, u32 off) { d_form(46, d, a, off); }
static void stmw(u32 s, u32 a, u32 off) { d_form(47, s, a, off); }
static void cmpwi(u32 a, u32 imm) { put((11u << 26) | (a << 16) | (imm & 0xffffu)); }       /* cr0 */
static void cmplwi(u32 a, u32 imm) { put((10u << 26) | (a << 16) | (imm & 0xffffu)); }
static void cmpw(u32 a, u32 b) { x_form(0, a, b, 0); }
static void cmplw(u32 a, u32 b) { x_form(0, a, b, 32); }
static void add(u32 d, u32 a, u32 b) { x_form(d, a, b, 266); }
static void subf(u32 d, u32 a, u32 b) { x_form(d, a, b, 40); }        /* d = b - a */
static void subfc(u32 d, u32 a, u32 b) { x_form(d, a, b, 8); }
static void subfe(u32 d, u32 a, u32 b) { x_form(d, a, b, 136); }
static void neg(u32 d, u32 a) { x_form(d, a, 0, 104); }
static void mullw(u32 d, u32 a, u32 b) { x_form(d, a, b, 235); }
static void mulhw(u32 d, u32 a, u32 b) { x_form(d, a, b, 75); }
static void mulhwu(u32 d, u32 a, u32 b) { x_form(d, a, b, 11); }
static void divw(u32 d, u32 a, u32 b) { x_form(d, a, b, 491); }
static void divwu(u32 d, u32 a, u32 b) { x_form(d, a, b, 459); }
static void and_(u32 a, u32 s, u32 b) { x_form(s, a, b, 28); }
static void andc(u32 a, u32 s, u32 b) { x_form(s, a, b, 60); }
static void or_(u32 a, u32 s, u32 b) { x_form(s, a, b, 444); }
static void xor_(u32 a, u32 s, u32 b) { x_form(s, a, b, 316); }
static void nor(u32 a, u32 s, u32 b) { x_form(s, a, b, 124); }
static void slw(u32 a, u32 s, u32 b) { x_form(s, a, b, 24); }
static void srw(u32 a, u32 s, u32 b) { x_form(s, a, b, 536); }
static void sraw(u32 a, u32 s, u32 b) { x_form(s, a, b, 792); }
static void srawi(u32 a, u32 s, u32 sh) { x_form(s, a, sh, 824); }
static void extsb(u32 a, u32 s) { x_form(s, a, 0, 954); }
static void extsh(u32 a, u32 s) { x_form(s, a, 0, 922); }
static void lwzx(u32 d, u32 a, u32 b) { x_form(d, a, b, 23); }
static void lbzx(u32 d, u32 a, u32 b) { x_form(d, a, b, 87); }
static void stbx(u32 s, u32 a, u32 b) { x_form(s, a, b, 215); }
static void lwbrx(u32 d, u32 a, u32 b) { x_form(d, a, b, 534); }
static void lhbrx(u32 d, u32 a, u32 b) { x_form(d, a, b, 790); }
static void stwbrx(u32 s, u32 a, u32 b) { x_form(s, a, b, 662); }
static void sthbrx(u32 s, u32 a, u32 b) { x_form(s, a, b, 918); }
static void rlwinm(u32 a, u32 s, u32 sh, u32 mb, u32 me) {
    put((21u << 26) | (s << 21) | (a << 16) | (sh << 11) | (mb << 6) | (me << 1));
}
static void mr(u32 d, u32 s) { if (d != s) or_(d, s, s); }
static void mtctr(u32 s) { put(0x7c0903a6u | (s << 21)); }
static void mtlr(u32 s) { put(0x7c0803a6u | (s << 21)); }
static void mflr(u32 d) { put(0x7c0802a6u | (d << 21)); }
static void bctr(void) { put(0x4e800420u); }
static void bctrl(void) { put(0x4e800421u); }
static void blr(void) { put(0x4e800020u); }

/* Branches: `b` to a place known; a conditional one patched once its place is known. BO 12: if the bit is set, 4:
 * if it is clear; BI: cr0's LT 0, GT 1, EQ 2. */
enum { IF_SET = 12, IF_CLEAR = 4, LT = 0, GT = 1, EQ = 2 };
static void b_to(const u32 *target) { u32 off = (u32)((target - out) * 4); put((18u << 26) | (off & 0x03fffffcu)); }
static void bl_to(const u32 *target) { u32 off = (u32)((target - out) * 4); put((18u << 26) | (off & 0x03fffffcu) | 1u); }
static u32 *b_later(void) { put(18u << 26); return out - 1; }
static u32 *bc_later(u32 bo, u32 bi) { put((16u << 26) | (bo << 21) | (bi << 16)); return out - 1; }
__attribute__((unused)) static void bc_to(u32 bo, u32 bi, const u32 *target) {   /* (essai_codage.py) */
 u32 off = (u32)((target - out) * 4); put((16u << 26) | (bo << 21) | (bi << 16) | (off & 0xfffcu)); }
static void bc_patch(u32 *at, const u32 *target) { *at |= (u32)((target - at) * 4) & 0xfffcu; }
static void here(u32 *at) {                     /* A branch made earlier comes here. */
    u32 off = (u32)((out - at) * 4);
    if ((*at >> 26) == 18u) *at |= off & 0x03fffffcu;
    else *at |= off & 0xfffcu;
}

static void constant(u32 d, u32 v) {
    if ((u32)(s32)(s16)v == v) {
        li(d, v);
    } else {
        lis(d, v >> 16);
        if (v & 0xffffu) ori(d, d, v & 0xffffu);
    }
}

/* ---------------------------------------------------------------- the PlayStation's registers on the console's */
enum { CTX = 31, RAM = 30, CYC = 29, PEND = 28, NEXT = 27 };
/* Thirteen registers kept in the console's (the most used by a game's code: results, arguments, temporaries, the
 * stack, the return address); the others are read from and written to struct ps1_cpu. */
static const u8 MAP[32] = {
    [2] = 14, [3] = 15, [4] = 16, [5] = 17, [6] = 18, [7] = 19, [8] = 20, [9] = 21, [10] = 22, [11] = 23,
    [16] = 24, [29] = 25, [31] = 26};

static u32 src(u32 g, u32 tmp) {
    if (!g) { li(tmp, 0); return tmp; }
    if (MAP[g]) return MAP[g];
    lwz(tmp, CTX, REG(g));
    return tmp;
}
static u32 dst(u32 g, u32 tmp) { return g && MAP[g] ? MAP[g] : tmp; }
static void commit(u32 g, u32 reg) { if (g && !MAP[g]) stw(reg, CTX, REG(g)); }
static void land(u32 g) {                       /* The value on its way reaches its register. */
    if (MAP[g]) mr(MAP[g], PEND);
    else stw(PEND, CTX, REG(g));
}

/* ---------------------------------------------------------------- the helpers, in C (called by the code made) */
static u32 asked(const struct ps1_cpu *c) { return (c->cop0[COP0_SR] & SR_IEC) && (c->cop0[COP0_SR] & c->cop0[COP0_CAUSE] & 0xff00u); }

/* After a device was reached: whether the code made must give the hand back after this instruction. */
static void after_device(void) {
    struct ps1_cpu *c = &m->cpu;
    if (c->stopped || (s32)(c->end - c->cycles) <= 0 || asked(c)) c->rec_exit = 1;
}
static u32 h_read8(u32 address, u32 unused) { u32 v = ps1_read8(m, address); (void)unused; after_device(); return v; }
static u32 h_read16(u32 address, u32 unused) { u32 v = ps1_read16(m, address); (void)unused; after_device(); return v; }
static u32 h_read32(u32 address, u32 unused) { u32 v = ps1_read32(m, address); (void)unused; after_device(); return v; }
static u32 h_write8(u32 address, u32 value) { ps1_write8(m, address, value); after_device(); return 0; }
static u32 h_write16(u32 address, u32 value) { ps1_write16(m, address, value); after_device(); return 0; }
static u32 h_write32(u32 address, u32 value) { ps1_write32(m, address, value); after_device(); return 0; }

/* The memory as cpu.c reaches it (its mem32 and store32), for the helpers below. */
static u32 word_at(u32 address) {
    u32 a = address & 0x1fffffffu;
    if (a < 0x00800000u) return le32(m->ram + (a & (PS1_RAM_BYTES - 4u)));
    if (a - 0x1f800000u < PS1_SCRATCH_BYTES) return le32(m->scratch + ((a - 0x1f800000u) & ~3u));
    return h_read32(address, 0);
}
static void word_to(u32 address, u32 value) {
    u32 a = address & 0x1fffffffu;
    if (a < 0x00800000u) {
        put32(m->ram + (a & (PS1_RAM_BYTES - 4u)), value);
        PS1_WROTE(m, a);
    } else if (a - 0x1f800000u < PS1_SCRATCH_BYTES) {
        put32(m->scratch + ((a - 0x1f800000u) & ~3u), value);
    } else {
        h_write32(address, value);
    }
}
static u32 h_lwl(u32 address, u32 cur) { u32 word = word_at(address & ~3u), shift = (address & 3u) * 8u; return (cur & (0x00ffffffu >> shift)) | (word << (24u - shift)); }
static u32 h_lwr(u32 address, u32 cur) {
    u32 word = word_at(address & ~3u), shift = (address & 3u) * 8u;
    return shift ? (cur & (0xffffffffu << (32u - shift))) | (word >> shift) : word;
}
static u32 h_swl(u32 address, u32 b) {
    u32 word = word_at(address & ~3u), shift = (address & 3u) * 8u;
    word_to(address & ~3u, shift == 24u ? b : (word & (0xffffff00u << shift)) | (b >> (24u - shift)));
    return 0;
}
static u32 h_swr(u32 address, u32 b) {
    u32 word = word_at(address & ~3u), shift = (address & 3u) * 8u;
    word_to(address & ~3u, shift ? (word & (0x00ffffffu >> (24u - shift))) | (b << shift) : b);
    return 0;
}
/* The user's "La vitesse d'abord": the end of a turn of a loop that only waits (cpu.c, ps1_spin): the cycles where
 * the processor goes on. `b`: the loop's branch. */
static u32 h_spin(u32 cycles, u32 b) {
    struct ps1_cpu *c = &m->cpu;
    c->cycles = cycles;
    return ps1_spin(m, b, cycles, c->end);
}
static u32 h_gte(u32 ins, u32 unused) { (void)unused; PS1_TIMED(PS1_SPENT_GTE, ps1_gte_command(&m->cpu, ins)); return 0; }
static u32 h_mfc2(u32 reg, u32 unused) { (void)unused; return ps1_gte_data(&m->cpu, reg); }
static u32 h_cfc2(u32 reg, u32 unused) { (void)unused; return ps1_gte_control(&m->cpu, reg); }
static u32 h_mtc2(u32 reg, u32 value) { ps1_gte_set_data(&m->cpu, reg, value); return 0; }
static u32 h_ctc2(u32 reg, u32 value) { ps1_gte_set_control(&m->cpu, reg, value); return 0; }
static u32 h_lwc2(u32 address, u32 reg) { ps1_gte_set_data(&m->cpu, reg, word_at(address)); return 0; }
static u32 h_swc2(u32 address, u32 reg) { word_to(address, ps1_gte_data(&m->cpu, reg)); return 0; }

/* ---------------------------------------------------------------- what an instruction is, for the compiler */
enum { NO, PLAIN, JUMP, LOAD };                 /* Left to the interpreter; done here; a jump (a slot follows); a load. */

/* Its kind, and the register it writes itself (not a load's, which comes one instruction late). */
static u32 kind_of(u32 ins, u32 *writes) {
    u32 op = ins >> 26, rs = (ins >> 21) & 31u, rt = (ins >> 16) & 31u, rd = (ins >> 11) & 31u, fn = ins & 63u;
    *writes = 0;
    switch (op) {
    case 0x00:
        switch (fn) {
        case 0x00: case 0x02: case 0x03: case 0x04: case 0x06: case 0x07: case 0x10: case 0x12:
        case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27: case 0x2a: case 0x2b:
            *writes = rd;
            return PLAIN;
        case 0x11: case 0x13: case 0x18: case 0x19: case 0x1a: case 0x1b: return PLAIN;
        case 0x08: return JUMP;
        case 0x09: *writes = rd; return JUMP;
        default: return NO;                     /* SYSCALL, BREAK, and what is not an instruction. */
        }
    case 0x01:
        if ((rt & 0x1eu) == 0x10u) *writes = 31;
        return JUMP;
    case 0x02: case 0x04: case 0x05: case 0x06: case 0x07: return JUMP;
    case 0x03: *writes = 31; return JUMP;
    case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e: case 0x0f: *writes = rt; return PLAIN;
    case 0x12:
        if (rs & 0x10u) return PLAIN;
        if (rs == 0x00u || rs == 0x02u) return LOAD;    /* MFC2, CFC2: a load's delay. */
        if (rs == 0x04u || rs == 0x06u) return PLAIN;
        return NO;
    case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: return LOAD;
    case 0x28: case 0x29: case 0x2a: case 0x2b: case 0x2e: case 0x32: case 0x3a: return PLAIN;
    default: return NO;                         /* Coprocessors 0, 1, 3 and what is not an instruction. */
    }
}

/* ---------------------------------------------------------------- compiling a block */
struct step {
    u32 at, ins, kind, writes, pend, newpend, slot;
};
static struct step steps[MOST];
static u32 count, block_pc, jumps;              /* The block's instructions, its address, whether it ends in a jump. */
static u32 spin_t;                              /* Where the loop that only waits begins (0: not one), its branch last. */

/* The cold code: written after the block's own, reached only when something is not the usual. */
enum { COLD_BAIL, COLD_EXIT, COLD_LOAD, COLD_STORE };
static struct cold {
    u32 what, i, *from, *back, size, sign, value;
} colds[MOST * 6u];
static u32 colds_n;
static u32 *bail_at[MOST], *exit_at[MOST];      /* Each instruction's way out, written once (0: not yet). */
static u32 *to_exit_branches[MOST * 4u + 4u];
static u32 to_exit_n;

static void cold(u32 what, u32 i, u32 *from, u32 *back, u32 size, u32 sign, u32 value) {
    struct cold *k = &colds[colds_n++];
    k->what = what; k->i = i; k->from = from; k->back = back; k->size = size; k->sign = sign; k->value = value;
}

/* After instruction i: a value on its way lands, unless i wrote that register itself or loads it again; i's own
 * load (in `value`) is then on its way. */
static void tail(u32 i, u32 value) {
    const struct step *s = &steps[i];
    if (s->pend && s->pend != s->writes && s->pend != s->newpend) land(s->pend);
    if (s->newpend) mr(PEND, value);
}

/* The cycles cpu.c would have counted with instruction i under way, written for a device to read. */
static void cycles_for(u32 i) { addi(0, CYC, 2u * (i + 1u)); stw(0, CTX, CPU(cycles)); }

/* A call to a helper: its arguments in r3, r4. */
static void call(u32 (*f)(u32, u32)) { constant(0, host_helper(f)); mtctr(0); bctrl(); }

/* After a helper that reaches a device: back to C after this instruction when it says so. */
static void maybe_leave(u32 i) {
    lwz(0, CTX, CPU(rec_exit));
    cmpwi(0, 0);
    cold(COLD_EXIT, i, bc_later(IF_CLEAR, EQ), 0, 0, 0, 0);
}

static void bail(u32 bo, u32 bi, u32 i) { cold(COLD_BAIL, i, bc_later(bo, bi), 0, 0, 0, 0); }

/* The geometry engine must be on (SR's CU2), else the interpreter raises the exception. */
static void need_gte(u32 i) { lwz(0, CTX, CPU(cop0[COP0_SR])); andis_(0, 0, SR_CU2 >> 16); bail(IF_SET, EQ, i); }

/* An address: register + offset, in r9. */
static void address(u32 rs, u32 simm) { u32 a = src(rs, 11); addi(9, a, simm); }

static void load(u32 i, u32 size, u32 sign) {
    u32 *slow;
    if (size > 1u) { andi_(0, 9, size - 1u); bail(IF_CLEAR, EQ, i); }
    andis_(0, 9, 0x1f80u);
    slow = bc_later(IF_CLEAR, EQ);
    rlwinm(10, 9, 0, 11, 31);                   /* The main memory: address & 0x1fffff. */
    if (size == 4u) lwbrx(3, RAM, 10);
    else if (size == 2u) lhbrx(3, RAM, 10);
    else lbzx(3, RAM, 10);
    cold(COLD_LOAD, i, slow, out, size, sign, 0);
    if (sign && size == 2u) extsh(3, 3);
    if (sign && size == 1u) extsb(3, 3);
}

static void store(u32 i, u32 size, u32 value) {
    u32 *slow, *code;
    if (size > 1u) { andi_(0, 9, size - 1u); bail(IF_CLEAR, EQ, i); }
    andis_(0, 9, 0x1f80u);
    slow = bc_later(IF_CLEAR, EQ);
    rlwinm(10, 9, 0, 11, 31);
    rlwinm(8, 10, 30, 2, 31);                   /* Its word: translated code? */
    constant(7, host(m->rec->words));
    lbzx(0, 7, 8);
    cmpwi(0, 0);
    code = bc_later(IF_CLEAR, EQ);              /* Translated code: through bus.c, which lets it go. */
    if (size == 4u) stwbrx(value, RAM, 10);
    else if (size == 2u) sthbrx(value, RAM, 10);
    else stbx(value, RAM, 10);
    cold(COLD_STORE, i, slow, out, size, 0, value);
    cold(COLD_STORE, i, code, out, size, 0, value);
}

/* SLTU, and SLT on values moved by 2^31: d = a < b. */
static void below(u32 d, u32 a, u32 b) { subfc(3, b, a); subfe(3, 3, 3); neg(d, 3); }

/* One instruction. */
static void instruction(u32 i) {
    const struct step *s = &steps[i];
    u32 ins = s->ins, op = ins >> 26, rs = (ins >> 21) & 31u, rt = (ins >> 16) & 31u, rd = (ins >> 11) & 31u;
    u32 imm = ins & 0xffffu, simm = (u32)(s32)(s16)imm, sa = (ins >> 6) & 31u, a, b, d;
    if (!ins) { tail(i, 3); return; }                                   /* NOP */
    switch (op) {
    case 0x00:
        switch (ins & 63u) {
        case 0x00: case 0x02: case 0x03:                                /* SLL, SRL, SRA */
            b = src(rt, 12);
            d = dst(rd, 3);
            if ((ins & 63u) == 0x00u) rlwinm(d, b, sa, 0, 31u - sa);
            else if ((ins & 63u) == 0x02u) rlwinm(d, b, (32u - sa) & 31u, sa, 31);
            else srawi(d, b, sa);
            commit(rd, d);
            break;
        case 0x04: case 0x06: case 0x07:                                /* SLLV, SRLV, SRAV */
            a = src(rs, 11);
            b = src(rt, 12);
            andi_(4, a, 31);
            d = dst(rd, 3);
            if ((ins & 63u) == 0x04u) slw(d, b, 4);
            else if ((ins & 63u) == 0x06u) srw(d, b, 4);
            else sraw(d, b, 4);
            commit(rd, d);
            break;
        case 0x08: case 0x09:                                           /* JR, JALR: where, read first */
            a = src(rs, 11);
            mr(NEXT, a);
            if ((ins & 63u) == 0x09u && rd) { d = dst(rd, 3); constant(d, s->at + 8u); commit(rd, d); }
            break;
        case 0x10: case 0x12:                                           /* MFHI, MFLO */
            d = dst(rd, 3);
            lwz(d, CTX, (ins & 63u) == 0x10u ? CPU(hi) : CPU(lo));
            commit(rd, d);
            break;
        case 0x11: case 0x13:                                           /* MTHI, MTLO */
            a = src(rs, 11);
            stw(a, CTX, (ins & 63u) == 0x11u ? CPU(hi) : CPU(lo));
            break;
        case 0x18: case 0x19:                                           /* MULT, MULTU */
            a = src(rs, 11);
            b = src(rt, 12);
            mullw(3, a, b);
            if ((ins & 63u) == 0x18u) mulhw(4, a, b);
            else mulhwu(4, a, b);
            stw(3, CTX, CPU(lo));
            stw(4, CTX, CPU(hi));
            break;
        case 0x1a: {                                                    /* DIV */
            u32 *zero, *not_minus, *ordinary, *done1, *done2;
            a = src(rs, 11);
            b = src(rt, 12);
            cmpwi(b, 0);
            zero = bc_later(IF_SET, EQ);
            cmpwi(b, 0xffffu);
            not_minus = bc_later(IF_CLEAR, EQ);
            lis(0, 0x8000u);
            cmpw(a, 0);
            ordinary = bc_later(IF_CLEAR, EQ);
            lis(3, 0x8000u);                                            /* The most negative by -1: itself, 0. */
            stw(3, CTX, CPU(lo));
            li(4, 0);
            stw(4, CTX, CPU(hi));
            done1 = b_later();
            here(not_minus);
            here(ordinary);
            divw(3, a, b);
            mullw(4, 3, b);
            subf(4, 4, a);
            stw(3, CTX, CPU(lo));
            stw(4, CTX, CPU(hi));
            done2 = b_later();
            here(zero);                                                 /* By 0: -1 or 1, the dividend left. */
            srawi(3, a, 31);
            add(3, 3, 3);
            li(4, 0xffffu);
            subf(3, 3, 4);
            stw(3, CTX, CPU(lo));
            stw(a, CTX, CPU(hi));
            here(done1);
            here(done2);
            break;
        }
        case 0x1b: {                                                    /* DIVU */
            u32 *zero, *done;
            a = src(rs, 11);
            b = src(rt, 12);
            cmpwi(b, 0);
            zero = bc_later(IF_SET, EQ);
            divwu(3, a, b);
            mullw(4, 3, b);
            subf(4, 4, a);
            stw(3, CTX, CPU(lo));
            stw(4, CTX, CPU(hi));
            done = b_later();
            here(zero);
            li(3, 0xffffu);
            stw(3, CTX, CPU(lo));
            stw(a, CTX, CPU(hi));
            here(done);
            break;
        }
        case 0x20: case 0x22:                                           /* ADD, SUB: an overflow, to the interpreter */
            a = src(rs, 11);
            b = src(rt, 12);
            if ((ins & 63u) == 0x20u) add(3, a, b);
            else subf(3, b, a);
            xor_(4, a, b);
            xor_(5, a, 3);
            if ((ins & 63u) == 0x20u) andc(4, 5, 4);
            else and_(4, 5, 4);
            cmpwi(4, 0);
            bail(IF_SET, LT, i);
            d = dst(rd, 3);
            mr(d, 3);
            commit(rd, d);
            break;
        case 0x21: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27: case 0x2a: case 0x2b:
            a = src(rs, 11);
            b = src(rt, 12);
            d = dst(rd, 3);
            switch (ins & 63u) {
            case 0x21: add(d, a, b); break;
            case 0x23: subf(d, b, a); break;
            case 0x24: and_(d, a, b); break;
            case 0x25: or_(d, a, b); break;
            case 0x26: xor_(d, a, b); break;
            case 0x27: nor(d, a, b); break;
            case 0x2a: xoris(5, a, 0x8000u); xoris(6, b, 0x8000u); below(d, 5, 6); break;
            default: below(d, a, b); break;
            }
            commit(rd, d);
            break;
        }
        break;
    case 0x01:                                                          /* BLTZ, BGEZ, and with a link */
        a = src(rs, 11);
        cmpwi(a, 0);
        if ((rt & 0x1eu) == 0x10u) { d = dst(31, 3); constant(d, s->at + 8u); commit(31, d); }
        constant(NEXT, s->at + 8u);
        {
            u32 *skip = bc_later((rt & 1u) ? IF_SET : IF_CLEAR, LT);    /* BGEZ: not taken if below 0. */
            constant(NEXT, s->at + 4u + (simm << 2));
            here(skip);
        }
        break;
    case 0x02: case 0x03:                                               /* J, JAL */
        if (op == 0x03u) { d = dst(31, 3); constant(d, s->at + 8u); commit(31, d); }
        constant(NEXT, ((s->at + 4u) & 0xf0000000u) | ((ins & 0x03ffffffu) << 2));
        break;
    case 0x04: case 0x05: case 0x06: case 0x07: {                       /* BEQ, BNE, BLEZ, BGTZ */
        u32 *skip;
        a = src(rs, 11);
        if (op <= 0x05u) {
            if (rt) cmpw(a, src(rt, 12));
            else cmpwi(a, 0);
        } else {
            cmpwi(a, 0);
        }
        constant(NEXT, s->at + 8u);
        if (op == 0x04u) skip = bc_later(IF_CLEAR, EQ);
        else if (op == 0x05u) skip = bc_later(IF_SET, EQ);
        else if (op == 0x06u) skip = bc_later(IF_SET, GT);
        else skip = bc_later(IF_CLEAR, GT);
        constant(NEXT, s->at + 4u + (simm << 2));
        here(skip);
        break;
    }
    case 0x08:                                                          /* ADDI: an overflow, to the interpreter */
        a = src(rs, 11);
        constant(4, simm);
        add(3, a, 4);
        xor_(5, a, 4);
        xor_(6, a, 3);
        andc(5, 6, 5);
        cmpwi(5, 0);
        bail(IF_SET, LT, i);
        d = dst(rt, 3);
        mr(d, 3);
        commit(rt, d);
        break;
    case 0x09: a = src(rs, 11); d = dst(rt, 3); addi(d, a, simm); commit(rt, d); break;
    case 0x0a: case 0x0b:                                               /* SLTI, SLTIU */
        a = src(rs, 11);
        constant(6, simm);
        d = dst(rt, 3);
        if (op == 0x0au) { xoris(5, a, 0x8000u); xoris(6, 6, 0x8000u); below(d, 5, 6); }
        else below(d, a, 6);
        commit(rt, d);
        break;
    case 0x0c: a = src(rs, 11); d = dst(rt, 3); andi_(d, a, imm); commit(rt, d); break;
    case 0x0d: a = src(rs, 11); d = dst(rt, 3); ori(d, a, imm); commit(rt, d); break;
    case 0x0e: a = src(rs, 11); d = dst(rt, 3); xori(d, a, imm); commit(rt, d); break;
    case 0x0f: d = dst(rt, 3); lis(d, imm); commit(rt, d); break;
    case 0x12:                                                          /* The geometry engine */
        need_gte(i);
        if (rs & 0x10u) {
            constant(3, ins);
            call(h_gte);
        } else if (rs == 0x00u || rs == 0x02u) {
            li(3, rd);
            call(rs ? h_cfc2 : h_mfc2);
        } else {
            b = src(rt, 12);
            mr(4, b);
            li(3, rd);
            call(rs == 0x04u ? h_mtc2 : h_ctc2);
        }
        break;
    case 0x20: case 0x21: case 0x23: case 0x24: case 0x25:              /* LB, LH, LW, LBU, LHU */
        address(rs, simm);
        load(i, op == 0x23u ? 4u : (op & 1u) ? 2u : 1u, op <= 0x21u);
        break;
    case 0x22: case 0x26:                                               /* LWL, LWR: the value on its way, if any */
        address(rs, simm);
        cycles_for(i);
        if (s->pend && s->pend == rt) mr(4, PEND);
        else { b = src(rt, 12); mr(4, b); }
        mr(3, 9);
        call(op == 0x22u ? h_lwl : h_lwr);
        maybe_leave(i);
        break;
    case 0x28: case 0x29: case 0x2b:                                    /* SB, SH, SW */
        address(rs, simm);
        b = src(rt, 12);
        store(i, op == 0x2bu ? 4u : op == 0x29u ? 2u : 1u, b);
        break;
    case 0x2a: case 0x2e:                                               /* SWL, SWR */
        address(rs, simm);
        b = src(rt, 12);
        cycles_for(i);
        mr(4, b);
        mr(3, 9);
        call(op == 0x2au ? h_swl : h_swr);
        maybe_leave(i);
        break;
    case 0x32: case 0x3a:                                               /* LWC2, SWC2 */
        need_gte(i);
        address(rs, simm);
        andi_(0, 9, 3);
        bail(IF_CLEAR, EQ, i);
        cycles_for(i);
        mr(3, 9);
        li(4, rt);
        call(op == 0x32u ? h_lwc2 : h_swc2);
        maybe_leave(i);
        break;
    }
    tail(i, 3);
}

/* Back to C after instruction i (a device asked for it): what i still had to do, then the shared way out
 * (r3 where it goes on, r4 a load on its way). A byte or half word from bus.c is still to be extended. */
static void exit_stub(u32 i) {
    const struct step *s = &steps[i];
    u32 op = s->ins >> 26;
    if (op == 0x20u) extsb(3, 3);
    if (op == 0x21u) extsh(3, 3);
    tail(i, 3);
    if (s->slot) mr(3, NEXT);
    else constant(3, s->at + 4u);
    li(4, s->newpend);
    addi(CYC, CYC, 2u * (i + 1u));
    b_to(m->rec->leave);
}

/* Instruction i left to the interpreter, from the state before it (the shared way: r3 its address, r4 a load on
 * its way, r5 1 in a jump's slot). */
static void bail_stub(u32 i) {
    const struct step *s = &steps[i];
    constant(3, s->at);
    li(4, s->pend);
    li(5, s->slot);
    if (i) addi(CYC, CYC, 2u * i);
    b_to(m->rec->bail);
}

static u32 size_index(u32 size) { return size == 4u ? 2u : size - 1u; }

/* The cold code, after the block's own; colds_n grows as it is written (the ways out a slow path needs). */
static void colds_write(void) {
    for (u32 k = 0; k < colds_n; ++k) {
        struct cold c = colds[k];
        if (c.what == COLD_BAIL) {
            if (bail_at[c.i]) { bc_patch(c.from, bail_at[c.i]); continue; }
            here(c.from);
            bail_at[c.i] = out;
            bail_stub(c.i);
        } else if (c.what == COLD_EXIT) {
            if (exit_at[c.i]) { bc_patch(c.from, exit_at[c.i]); continue; }
            here(c.from);
            exit_at[c.i] = out;
            exit_stub(c.i);
        } else {                                /* Not the main memory, or translated code written over: */
            here(c.from);                       /* the shared slow way (the scratchpad, or bus.c). */
            if (c.what == COLD_STORE) mr(4, c.value);
            addi(8, CYC, 2u * (c.i + 1u));
            bl_to(c.what == COLD_LOAD ? m->rec->slow_read[size_index(c.size)] : m->rec->slow_write[size_index(c.size)]);
            cold(COLD_EXIT, c.i, bc_later(IF_CLEAR, EQ), 0, 0, 0, 0);
            b_to(c.back);
        }
    }
}

/* The instruction at `pc`, from the main memory or the BIOS; its place in the table (0xffffffff: neither). */
static u32 place(u32 pc) {
    u32 a = pc & 0x1fffffffu;
    if (a < 0x00800000u) return (a & (PS1_RAM_BYTES - 4u)) >> 2;
    if (a - 0x1fc00000u < PS1_BIOS_BYTES) return TABLE_RAM + ((a - 0x1fc00000u) >> 2);
    return 0xffffffffu;
}
static u32 fetch(u32 index) { return index < TABLE_RAM ? le32(m->ram + 4u * index) : le32(m->bios + 4u * (index - TABLE_RAM)); }

static void let_all_go(struct ps1_rec *r) {
    for (u32 i = 0; i < TABLE_WORDS; ++i) r->table[i] = 0;
    for (u32 i = 0; i < PAGES; ++i) r->pages[i] = 0;
    for (u32 i = 0; i < TABLE_RAM; ++i) r->words[i] = 0;
    r->code_at = r->code_first;
    r->counts[2]++;
}

static u32 *pointer(const struct ps1_rec *r, u32 entry) { return r->code + (entry - host(r->code)) / 4u; }

/* The block that starts at `pc`, made now. Returns its entry, or 0 when its first instruction is the interpreter's. */
static u32 *compile(struct ps1_rec *r, u32 pc) {
    u32 first = place(pc), *entry, pend = 0, n = 0;
    if (first == 0xffffffffu || (first < TABLE_RAM && first < 0x40u) || (pc & 3u)) return 0;
    for (u32 i = 0; i < MOST; ++i) {                                    /* How far the block goes. */
        u32 index = first + i, ins, kind, writes;
        if ((first < TABLE_RAM) != (index < TABLE_RAM) || index >= TABLE_WORDS) break;
        ins = fetch(index);
        kind = kind_of(ins, &writes);
        if (kind == NO) break;
        if (kind == JUMP) {
            u32 slot_writes, slot_kind;
            if (i + 1u >= MOST || ((first < TABLE_RAM) != (index + 1u < TABLE_RAM))) break;
            slot_kind = kind_of(fetch(index + 1u), &slot_writes);
            if (slot_kind == NO || slot_kind == JUMP) break;
            n = i + 2u;
            jumps = 1;
            goto measured;
        }
        n = i + 1u;
    }
    jumps = 0;
measured:
    if (!n) {
        r->table[first] = NOT_HERE;
        return 0;
    }
    if ((u32)(r->code_end - r->code_at) < BLOCK_WORDS) let_all_go(r);
    count = n;
    block_pc = pc;
    for (u32 i = 0; i < n; ++i) {
        struct step *s = &steps[i];
        s->at = pc + 4u * i;
        s->ins = fetch(first + i);
        s->kind = kind_of(s->ins, &s->writes);
        s->slot = jumps && i == n - 1u;
        s->pend = pend;
        s->newpend = s->kind == LOAD ? (s->ins >> 16) & 31u : 0u;
        pend = s->newpend;
    }
    out = r->code_at;
    put(((1u << ((steps[0].ins >> 21) & 31u)) | (1u << ((steps[0].ins >> 16) & 31u))) & ~1u);   /* Before the entry: */
    put(pc);                                            /* the registers its first instruction may read, where, how long. */
    put(n);
    entry = out;
    colds_n = 0;
    to_exit_n = 0;
    for (u32 i = 0; i < MOST; ++i) bail_at[i] = exit_at[i] = 0;
    constant(0, pc);                                                    /* Entered for this address (not a mirror), */
    cmplw(3, 0);
    to_exit_branches[to_exit_n++] = bc_later(IF_CLEAR, EQ);
    lwz(4, CTX, CPU(end));                                              /* and all of it fits before the run's end. */
    subf(4, CYC, 4);
    cmpwi(4, 2u * n - 2u);
    to_exit_branches[to_exit_n++] = bc_later(IF_CLEAR, GT);
    for (u32 i = 0; i < n; ++i) instruction(i);
    spin_t = 0;
    if (jumps && n >= 2u) {                                             /* A loop that may only wait: its target. */
        u32 b = pc + 4u * (n - 2u), ins = steps[n - 2u].ins, op = ins >> 26, t;
        t = op == 0x02u ? (((b + 4u) & 0xf0000000u) | ((ins & 0x03ffffffu) << 2))
                        : b + 4u + ((u32)(s32)(s16)(ins & 0xffffu) << 2);
        if (t <= b && b - t <= 56u && ps1_spin_loop(m, b, t)) spin_t = t;
    }
    if (jumps) {
        addi(CYC, CYC, 2u * n);
        if (spin_t) {                                                   /* Its turn ends going back: ps1_spin. */
            u32 *other;
            constant(0, spin_t);
            cmplw(NEXT, 0);
            other = bc_later(IF_CLEAR, EQ);
            mr(3, CYC);
            constant(4, pc + 4u * (n - 2u));
            call(h_spin);
            mr(CYC, 3);
            here(other);
        }
        mr(3, NEXT);
        li(NEXT, steps[n - 1u].newpend);                                /* A load in the slot: on its way. */
        b_to(r->dispatch);
    } else if (steps[n - 1u].newpend) {                                 /* A load on its way: cpu.c takes it from here. */
        u32 next = pc + 4u * n;
        constant(3, next);
        stw(3, CTX, CPU(pc));
        addi(0, 3, 4);
        stw(0, CTX, CPU(next_pc));
        li(0, 0);
        stw(0, CTX, CPU(branch));
        li(0, steps[n - 1u].newpend);
        stw(0, CTX, CPU(load_reg));
        stw(PEND, CTX, CPU(load_value));
        addi(CYC, CYC, 2u * n);
        b_to(r->exit_raw);
    } else {
        addi(CYC, CYC, 2u * n);
        constant(3, pc + 4u * n);
        li(NEXT, 0);
        b_to(r->dispatch);
    }
    colds_write();
    for (u32 k = 0; k < to_exit_n; ++k) here(to_exit_branches[k]);     /* r3: the block's address. */
    b_to(r->exit);
    host_made(r->code_at, (u32)(out - r->code_at));
    r->counts[0]++;
    r->counts[1] += (u32)(out - r->code_at);
    r->code_at = out;
    r->table[first] = host(entry);
    if (first < TABLE_RAM) {
        u32 page = (4u * first) >> 12, last = (4u * (first + n - 1u)) >> 12;
        r->pages[page] |= 1u;
        if (last != page) r->pages[last] |= 2u;
        for (u32 i = 0; i < n; ++i) r->words[first + i] = 1;
        if (spin_t && spin_t < pc)                                      /* The loop's words before the block: in */
            for (u32 a = spin_t; a < pc; a += 4u) r->words[place(a)] = 1;      /* its page, written over: made again. */
    }
    return entry;
}

/* The value on its way (r28) when r4 says a load is on its way; 0 otherwise, as cpu.c leaves it. */
static void on_way(void) {
    u32 *none;
    cmpwi(4, 0);
    li(0, 0);
    none = bc_later(IF_SET, EQ);
    mr(0, PEND);
    here(none);
    stw(0, CTX, CPU(load_value));
}

/* The pieces made once: entering (r14-r31 kept, the state's registers read), leaving (written back), and going
 * from block to block. */
static void fixed(struct ps1_rec *r) {
    u32 *to_dispatch, *bios, *look, *misses[6], nm = 0, *export, *landed[32], *pending, *to_export[4], ne = 0, *not_slot;
    out = r->code;
    r->enter = out;
    mflr(0);
    stw(0, 1, 4);
    stwu(1, 1, (u32)-128);
    stmw(14, 1, 56);
    constant(CTX, host(&m->cpu));
    constant(RAM, host(m->ram));
    lwz(CYC, CTX, CPU(cycles));
    for (u32 g = 1; g < 32u; ++g) if (MAP[g]) lwz(MAP[g], CTX, REG(g));
    lwz(3, CTX, CPU(pc));
    li(NEXT, 0);
    to_dispatch = b_later();
    r->exit = out;                                                      /* r3: where it goes on. */
    stw(3, CTX, CPU(pc));
    addi(0, 3, 4);
    stw(0, CTX, CPU(next_pc));
    li(0, 0);
    stw(0, CTX, CPU(branch));
    stw(0, CTX, CPU(load_reg));
    r->exit_raw = out;                                                  /* The rest of the state already written. */
    stw(CYC, CTX, CPU(cycles));
    for (u32 g = 1; g < 32u; ++g) if (MAP[g]) stw(MAP[g], CTX, REG(g));
    lmw(14, 1, 56);
    addi(1, 1, 128);
    lwz(0, 1, 4);
    mtlr(0);
    blr();
    export = out;                                                       /* With a load on its way (r27, r28): */
    stw(3, CTX, CPU(pc));
    addi(0, 3, 4);
    stw(0, CTX, CPU(next_pc));
    li(0, 0);
    stw(0, CTX, CPU(branch));
    stw(NEXT, CTX, CPU(load_reg));
    stw(PEND, CTX, CPU(load_value));
    b_to(r->exit_raw);
    r->leave = out;                     /* Back to C after an instruction: r3 where it goes on, r4 a load on its way. */
    stw(3, CTX, CPU(pc));
    addi(0, 3, 4);
    stw(0, CTX, CPU(next_pc));
    li(0, 0);
    stw(0, CTX, CPU(branch));
    stw(4, CTX, CPU(load_reg));
    on_way();
    b_to(r->exit_raw);
    r->bail = out;                      /* An instruction for the interpreter: r3 its address, r4, r5 1 in a slot. */
    stw(3, CTX, CPU(pc));
    addi(0, 3, 4);
    cmpwi(5, 0);
    not_slot = bc_later(IF_SET, EQ);
    mr(0, NEXT);
    here(not_slot);
    stw(0, CTX, CPU(next_pc));
    stw(5, CTX, CPU(branch));
    stw(4, CTX, CPU(load_reg));
    on_way();
    li(0, 2);                           /* For C: this instruction is the interpreter's, now. */
    stw(0, CTX, CPU(rec_exit));
    b_to(r->exit_raw);
    for (u32 k = 0; k < 3u; ++k) {      /* Reading or writing what is not the main memory (r9 the address, r8 */
        u32 *io, *done;                 /* the cycles, r4 a value written): cr0 EQ when the block goes on. */
        u32 size = k == 2u ? 4u : k + 1u;
        for (u32 writing = 0; writing < 2u; ++writing) {
            if (writing) r->slow_write[k] = out;
            else r->slow_read[k] = out;
            mflr(0);
            stw(0, 1, 8);
            rlwinm(10, 9, 0, 3, 31);
            addis(10, 10, 0xe080u);                                     /* - 0x1f800000: the scratchpad? */
            cmplwi(10, PS1_SCRATCH_BYTES);
            io = bc_later(IF_CLEAR, LT);
            constant(6, host(m->scratch));
            if (writing) {
                if (size == 4u) stwbrx(4, 6, 10);
                else if (size == 2u) sthbrx(4, 6, 10);
                else stbx(4, 6, 10);
            } else {
                if (size == 4u) lwbrx(3, 6, 10);
                else if (size == 2u) lhbrx(3, 6, 10);
                else lbzx(3, 6, 10);
            }
            cmpw(0, 0);
            done = b_later();
            here(io);                                                   /* A device (bus.c), or code written over. */
            stw(8, CTX, CPU(cycles));
            mr(3, 9);
            if (writing) call(size == 4u ? h_write32 : size == 2u ? h_write16 : h_write8);
            else call(size == 4u ? h_read32 : size == 2u ? h_read16 : h_read8);
            lwz(0, CTX, CPU(rec_exit));
            cmpwi(0, 0);
            here(done);
            lwz(0, 1, 8);
            mtlr(0);
            blr();
        }
    }
    r->lands = out;                                                     /* Each register's landing, two words each. */
    for (u32 g = 0; g < 32u; ++g) {
        if (!g) put(0x60000000u);                                       /* (nop) */
        else if (MAP[g]) mr(MAP[g], PEND);
        else stw(PEND, CTX, REG(g));
        landed[g] = b_later();
    }
    for (u32 g = 0; g < 32u; ++g) here(landed[g]);
    li(NEXT, 0);
    mtctr(7);
    bctr();
    r->dispatch = out;                                                  /* r3: the next instruction's address. */
    here(to_dispatch);
    andi_(0, 3, 3);
    misses[nm++] = bc_later(IF_CLEAR, EQ);                              /* Not aligned: the interpreter's exception. */
    rlwinm(4, 3, 0, 3, 31);
    andis_(0, 4, 0x1f80u);
    bios = bc_later(IF_CLEAR, EQ);
    rlwinm(5, 4, 0, 11, 29);                                            /* The main memory: its place, in bytes. */
    cmplwi(5, 0x100u);
    misses[nm++] = bc_later(IF_SET, LT);                                /* Its first 256 bytes: the interpreter. */
    look = b_later();
    here(bios);
    addis(5, 4, 0xe040u);                                               /* - 0x1fc00000 */
    andis_(0, 5, 0xfff8u);
    misses[nm++] = bc_later(IF_CLEAR, EQ);
    addis(5, 5, 0x0020u);                                               /* After the main memory's words. */
    here(look);
    constant(6, host(r->table));
    lwzx(7, 6, 5);
    cmplwi(7, NOT_HERE);
    misses[nm++] = bc_later(IF_CLEAR, GT);                              /* Not made yet, or the interpreter's. */
    cmpwi(NEXT, 0);
    pending = bc_later(IF_CLEAR, EQ);
    mtctr(7);
    bctr();
    here(pending);                                                      /* A load on its way: lands here if the */
    lwz(8, 7, (u32)-12);                                                /* block's first instruction does not read */
    srw(0, 8, NEXT);                                                    /* that register, */
    andi_(0, 0, 1);
    to_export[ne++] = bc_later(IF_CLEAR, EQ);
    lwz(8, 7, (u32)-8);                                                 /* the block is this address's, */
    cmplw(3, 8);
    to_export[ne++] = bc_later(IF_CLEAR, EQ);
    lwz(8, 7, (u32)-4);                                                 /* and all of it fits before the run's end. */
    lwz(9, CTX, CPU(end));
    subf(9, CYC, 9);
    add(8, 8, 8);
    addi(8, 8, (u32)-2);
    cmpw(9, 8);
    to_export[ne++] = bc_later(IF_CLEAR, GT);
    constant(9, host(r->lands));
    rlwinm(10, NEXT, 3, 0, 28);
    add(9, 9, 10);
    mtctr(9);
    bctr();
    for (u32 k = 0; k < nm; ++k) here(misses[k]);
    cmpwi(NEXT, 0);
    to_export[ne++] = bc_later(IF_CLEAR, EQ);
    b_to(r->exit);
    for (u32 k = 0; k < ne; ++k) here(to_export[k]);
    b_to(export);
    host_made(r->code, (u32)(out - r->code));
    r->code_first = r->code_at = out;
}

u32 ps1_rec_start(struct ps1 *p, u8 *memory, u32 bytes) {
    struct ps1_rec *r;
    u32 at = 0, need = (u32)sizeof(struct ps1_rec) + TABLE_WORDS * 4u + 4096u;
    p->rec = 0;
    p->code_words = 0;
    if (!memory || bytes < need + (1u << 20)) return 0;
    r = (struct ps1_rec *)memory;
    at = ((u32)sizeof(struct ps1_rec) + 127u) & ~127u;
    r->table = (u32 *)(memory + at);
    at += TABLE_WORDS * 4u;
    r->code = (u32 *)(memory + at);
    r->code_end = (u32 *)(memory + (bytes & ~3u));
    for (u32 i = 0; i < 6u; ++i) r->counts[i] = 0;
    m = p;
    p->rec = r;
    host_map(&p->cpu, (u32)sizeof(p->cpu), MAP_WORDS);
    host_map(p->ram, PS1_RAM_BYTES, MAP_BYTES);
    host_map(p->scratch, PS1_SCRATCH_BYTES, MAP_BYTES);
    host_map(r->pages, PAGES, MAP_BYTES);
    host_map(r->words, TABLE_RAM, MAP_BYTES);
    host_map(r->table, TABLE_WORDS * 4u, MAP_WORDS);
    host_map(r->code, (u32)((r->code_end - r->code) * 4), MAP_WORDS);
    fixed(r);
    let_all_go(r);
    r->counts[2] = 0;
    p->code_words = r->words;
    return 1;
}

void ps1_rec_written(struct ps1 *p, u32 address) {
    struct ps1_rec *r = p->rec;
    u32 page = (address & (PS1_RAM_BYTES - 1u)) >> 12, k;
    if (!r) return;
    r->counts[5]++;
    for (k = page; ; --k) {                     /* Its blocks, and those of the page before that end in it. */
        u32 was = r->pages[k];
        if (was & 1u) for (u32 i = 0; i < 1024u; ++i) r->table[k * 1024u + i] = 0;
        for (u32 i = 0; i < 1024u; ++i) r->words[k * 1024u + i] = 0;
        r->pages[k] = 0;
        if (!(was & 2u) || !k) break;
    }
    p->cpu.rec_exit = 1;
}

/* (ps1.h) A machine taken up from a state: its memory is another one, every translation forgotten. */
void ps1_rec_forget(struct ps1 *p) {
    if (!p->rec) return;
    let_all_go(p->rec);
    p->cpu.rec_exit = 1;
}

void ps1_rec_counts(const struct ps1 *p, u32 out_counts[6]) {
    for (u32 i = 0; i < 6u; ++i) out_counts[i] = p->rec ? p->rec->counts[i] : 0u;
}

/* The block for the instruction at pc, made if need be; 0: the interpreter's. */
static u32 *block(struct ps1_rec *r, u32 pc) {
    u32 index = place(pc), entry;
    if (index == 0xffffffffu) return 0;
    entry = r->table[index];
    if (entry == NOT_HERE) return 0;
    if (entry) {
        u32 *e = pointer(r, entry);
        if (e[-2] == pc) return e;
    }
    {
        u32 *made;
        PS1_TIMED(PS1_SPENT_COMPILE, made = compile(r, pc));
        return made;
    }
}

void ps1_rec_run(struct ps1 *p, u32 cycles) {
    struct ps1_cpu *c = &p->cpu;
    struct ps1_rec *r = p->rec;
    c->end = c->cycles + cycles;
    c->soon = 0;
    m = p;
    while ((s32)(c->end - c->cycles) > 0 && !c->stopped) {
        u32 *e = 0;
        if (!c->branch && !c->load_reg && !asked(c) && !(c->cop0[COP0_SR] & SR_ISOLATE)) e = block(r, c->pc);
        if (e && (s32)(c->end - c->cycles) > (s32)(2u * e[-1] - 2u)) {
            c->rec_exit = 0;
            r->counts[4]++;
            PS1_TIMED(PS1_SPENT_REC, host_run(host(r->enter)));
            if (c->rec_exit != 2u || (s32)(c->end - c->cycles) <= 0 || c->stopped) continue;
        }
        {
            u32 end = c->end;                   /* One instruction, as cpu.c does it. */
            c->stepping = 1;                    /* Its run's real end: for a loop that only waits (ps1_spin). */
            c->step_end = end;
            PS1_TIMED(PS1_SPENT_INTERP, ps1_cpu_run(p, 2u));
            c->stepping = 0;
            r->counts[3]++;
            if (!c->soon) c->end = end;
            c->soon = 0;
        }
    }
}
