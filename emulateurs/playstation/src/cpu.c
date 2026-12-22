/* PS1.XOA (GPL-2.0): the PlayStation's processor, a MIPS R3000A, interpreted (ps1.h).
 *
 * What a program can tell it by:
 * - a jump or a branch takes effect after the instruction that follows it (its slot);
 * - a load reaches its register one instruction late: the instruction after it still reads the old value, and a
 *   second load to the same register right after makes the first never land;
 * - ADD, ADDI and SUB trap on overflow, and then write nothing;
 * - a word read or written at an address that is not a multiple of four, a half word at an odd one, a jump to
 *   such an address: an address error, the address kept in BadVaddr;
 * - LWL, LWR, SWL, SWR for words astride, low byte first; LWL and LWR on a register being loaded read the value
 *   on its way;
 * - a division by zero gives -1 or 1 and the dividend as the remainder; the most negative number by -1 gives itself;
 * - an exception stacks the mode and interrupt bits of the status register, says its cause, whether it struck in
 *   a slot (then the address kept is the branch's), and goes to the BIOS's or the memory's handler;
 * - while the status register isolates the cache, a write does not reach the memory.
 * Two cycles are counted for each instruction, as the usual approximation has it. A write to the main memory tells
 * the translated processor (rec.c, PS1_WROTE) when it is translated code. */
#include "ps1.h"

#define SR_IEC 0x1u
#define SR_ISOLATE 0x10000u
#define SR_BEV 0x400000u
#define SR_CU2 0x40000000u
#define CAUSE_BD 0x80000000u

#ifdef PS1_PROFILE
/* For the trials on the PC only (essais/essai_course.py): how many times each instruction of the main memory ran. */
u32 ps1_profile[PS1_RAM_BYTES / 4u];
#endif
#ifdef PS1_TRACE_CD
u32 ps1_trace_pc;                       /* For the trials on the PC only: the instruction under way (cdrom.c). */
#endif

/* The memory as the processor reaches it. The main memory and the scratchpad are read and written here; anything
 * else is a device's (bus.c), which must find the count of cycles: `now` is written to the machine then, and only
 * then (the loop below keeps it in a register). */
static inline u32 mem32(struct ps1 *p, u32 address, u32 now) {
    u32 a = address & 0x1fffffffu;
    if (a < 0x00800000u) return le32(p->ram + (a & (PS1_RAM_BYTES - 4u)));
    if (a - 0x1f800000u < PS1_SCRATCH_BYTES) return le32(p->scratch + ((a - 0x1f800000u) & ~3u));
    p->cpu.cycles = now;
    return ps1_read32(p, address);
}
static inline u32 mem16(struct ps1 *p, u32 address, u32 now) {
    u32 a = address & 0x1fffffffu;
    if (a < 0x00800000u) return le16(p->ram + (a & (PS1_RAM_BYTES - 2u)));
    if (a - 0x1f800000u < PS1_SCRATCH_BYTES) return le16(p->scratch + ((a - 0x1f800000u) & ~1u));
    p->cpu.cycles = now;
    return ps1_read16(p, address);
}
static inline u32 mem8(struct ps1 *p, u32 address, u32 now) {
    u32 a = address & 0x1fffffffu;
    if (a < 0x00800000u) return p->ram[a & (PS1_RAM_BYTES - 1u)];
    if (a - 0x1f800000u < PS1_SCRATCH_BYTES) return p->scratch[a - 0x1f800000u];
    p->cpu.cycles = now;
    return ps1_read8(p, address);
}
static inline void store32(struct ps1 *p, u32 address, u32 value, u32 now) {
    u32 a = address & 0x1fffffffu;
    if (p->cpu.cop0[COP0_SR] & SR_ISOLATE) return;
    if (a < 0x00800000u) { put32(p->ram + (a & (PS1_RAM_BYTES - 4u)), value); PS1_WROTE(p, a); }
    else if (a - 0x1f800000u < PS1_SCRATCH_BYTES) put32(p->scratch + ((a - 0x1f800000u) & ~3u), value);
    else { p->cpu.cycles = now; ps1_write32(p, address, value); }
}
static inline void store16(struct ps1 *p, u32 address, u32 value, u32 now) {
    u32 a = address & 0x1fffffffu;
    if (p->cpu.cop0[COP0_SR] & SR_ISOLATE) return;
    if (a < 0x00800000u) { put16(p->ram + (a & (PS1_RAM_BYTES - 2u)), (u16)value); PS1_WROTE(p, a); }
    else if (a - 0x1f800000u < PS1_SCRATCH_BYTES) put16(p->scratch + ((a - 0x1f800000u) & ~1u), (u16)value);
    else { p->cpu.cycles = now; ps1_write16(p, address, value); }
}
static inline void store8(struct ps1 *p, u32 address, u32 value, u32 now) {
    u32 a = address & 0x1fffffffu;
    if (p->cpu.cop0[COP0_SR] & SR_ISOLATE) return;
    if (a < 0x00800000u) { p->ram[a & (PS1_RAM_BYTES - 1u)] = (u8)value; PS1_WROTE(p, a); }
    else if (a - 0x1f800000u < PS1_SCRATCH_BYTES) p->scratch[a - 0x1f800000u] = (u8)value;
    else { p->cpu.cycles = now; ps1_write8(p, address, value); }
}

/* ---- The user's "La vitesse d'abord" (18 December 2026; in a race, 24 % of the instructions were a loop of five that
 * read a word of the memory again and again until an interrupt changed it). A loop that only waits is not turned
 * until the next event. ps1_spin_loop: whether the instructions from t to the branch b (back to t) and its slot are
 * such a loop: one page, sixteen instructions at most; only loads (never in the slot) and arithmetic that cannot
 * stop on an exception; no store, no other jump; and every register they read is either one they never write or
 * one they wrote before in the same turn (a load's value counted one instruction late, as it lands). Each turn
 * then leaves the processor as the turn before did, as long as the memory is the same; and within a run nothing but
 * the processor changes the memory (the devices and the interrupts come at its end). ps1_spin, at the end of a turn
 * (the branch taken, its slot run): the same loop's second turn in a row, no port read since the turn before (a
 * port may change something when read), no interrupt asked: the run's last cycles pass at once, the processor at
 * the loop's first instruction, as after any of its turns. The translated processor (rec.c) makes the same checks
 * at the same places: the two stay alike to the cycle. ---- */
static u32 code_word(const struct ps1 *p, u32 address, u32 *ins) {
    u32 a = address & 0x1fffffffu;
    if (a < 0x00800000u) *ins = le32(p->ram + (a & (PS1_RAM_BYTES - 4u)));
    else if (a >= 0x1fc00000u && a < 0x1fc00000u + PS1_BIOS_BYTES) *ins = le32(p->bios + (a - 0x1fc00000u));
    else return 0;
    return 1;
}

/* What an instruction of such a loop reads and writes: 0 when it may not be in one. */
static u32 spin_parts(u32 ins, u32 *s1, u32 *s2, u32 *d, u32 *load) {
    u32 op = ins >> 26, rs = (ins >> 21) & 31u, rt = (ins >> 16) & 31u, rd = (ins >> 11) & 31u, fn = ins & 63u;
    *s1 = *s2 = *d = *load = 0;
    switch (op) {
    case 0x00:
        if (fn == 0x00u || fn == 0x02u || fn == 0x03u) { *d = rd; *s1 = rt; return 1; }    /* SLL SRL SRA, NOP */
        if (fn == 0x04u || fn == 0x06u || fn == 0x07u) { *d = rd; *s1 = rt; *s2 = rs; return 1; }
        if (fn == 0x21u || fn == 0x23u || (fn >= 0x24u && fn <= 0x27u) || fn == 0x2au || fn == 0x2bu) {
            *d = rd; *s1 = rs; *s2 = rt; return 1;                  /* ADDU SUBU AND OR XOR NOR SLT SLTU */
        }
        return 0;
    case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e: *d = rt; *s1 = rs; return 1;
    case 0x0f: *d = rt; return 1;                                   /* LUI */
    case 0x20: case 0x21: case 0x23: case 0x24: case 0x25: *d = rt; *s1 = rs; *load = 1; return 1;
    default: return 0;
    }
}

u32 ps1_spin_loop(const struct ps1 *p, u32 b, u32 t) {
    u32 ins, op, rs, rt, all = 0, written = 0, pending = 0, n, target;
    if ((t & 3u) || t > b || b - t > 56u || (t >> 12) != ((b + 4u) >> 12) || !code_word(p, b, &ins)) return 0;
    op = ins >> 26;
    rs = (ins >> 21) & 31u;
    rt = (ins >> 16) & 31u;
    if (op == 0x02u) target = ((b + 4u) & 0xf0000000u) | ((ins & 0x03ffffffu) << 2);       /* J */
    else if (op == 0x04u || op == 0x05u || ((op == 0x06u || op == 0x07u) && !rt) || (op == 0x01u && rt <= 1u))
        target = b + 4u + ((u32)(s32)(s16)(ins & 0xffffu) << 2);                         /* BEQ BNE BLEZ BGTZ BLTZ BGEZ */
    else return 0;
    if (target != t) return 0;
    n = (b - t) / 4u + 2u;
    for (u32 i = 0; i < n; ++i) {                                   /* What it writes; nothing else in it. */
        u32 at = t + 4u * i, s1, s2, d, load;
        if (at == b) continue;
        if (!code_word(p, at, &ins) || !spin_parts(ins, &s1, &s2, &d, &load) || (load && i == n - 1u)) return 0;
        all |= 1u << d;
    }
    all &= ~1u;
    for (u32 i = 0; i < n; ++i) {                                   /* In order: each register read is its own. */
        u32 at = t + 4u * i, s1, s2, d, load;
        code_word(p, at, &ins);
        if (at == b) {
            s1 = rs;
            s2 = (op == 0x04u || op == 0x05u) ? rt : 0u;
            if (op == 0x02u) s1 = 0;
            d = load = 0;
        } else {
            spin_parts(ins, &s1, &s2, &d, &load);
        }
        if ((s1 && !(written & (1u << s1)) && (all & (1u << s1))) || (s2 && !(written & (1u << s2)) && (all & (1u << s2))))
            return 0;
        if (pending) {
            if (d == pending) return 0;                             /* Written again before it lands: not that. */
            written |= 1u << pending;
            pending = 0;
        }
        if (load && d) pending = d;
        else if (d) written |= 1u << d;
    }
    return 1;
}

#ifdef PS1_SPIN_DEBUG
u32 ps1_spin_why[6];                    /* For the trials on the PC only: checks, and why one did not skip. */
#endif
u32 ps1_spin(struct ps1 *p, u32 b, u32 now, u32 limit) {
    struct ps1_cpu *c = &p->cpu;
#ifdef PS1_SPIN_DEBUG
    ps1_spin_why[0]++;
    if (c->spin_b != b) ps1_spin_why[1]++;
    else if (c->io_seen) ps1_spin_why[2]++;
    else if ((c->cop0[COP0_SR] & SR_IEC) && (c->cop0[COP0_SR] & c->cop0[COP0_CAUSE] & 0xff00u)) ps1_spin_why[3]++;
    else if ((s32)(limit - now) <= 0) ps1_spin_why[4]++;
    else ps1_spin_why[5]++;
#endif
    u32 skip = c->spin_b == b && !c->io_seen && !p->spin_off && (s32)(limit - now) > 0
               && !((c->cop0[COP0_SR] & SR_IEC) && (c->cop0[COP0_SR] & c->cop0[COP0_CAUSE] & 0xff00u));
    c->spin_b = b;
    c->io_seen = 0;
    if (!skip) return now;
    c->spins++;
    c->spun += limit - now;
    return limit;
}

void ps1_cpu_reset(struct ps1 *p) {
    struct ps1_cpu *c = &p->cpu;
    for (u32 i = 0; i < 32u; ++i) c->r[i] = c->cop0[i] = c->cop2d[i] = c->cop2c[i] = 0;
    c->hi = c->lo = c->load_reg = c->load_value = c->branch = c->slot = c->stopped = c->gte_flag = c->gte_commands = 0;
    c->spin_b = c->io_seen = c->stepping = c->step_end = c->spins = c->spun = 0;
    c->cop0[COP0_SR] = SR_BEV;          /* The BIOS's handlers, interrupts off. */
    c->cop0[COP0_PRID] = 2u;
    c->pc = 0xbfc00000u;                /* The BIOS's first instruction. */
    c->next_pc = c->pc + 4u;
}

void ps1_cpu_start_at(struct ps1 *p, u32 pc, u32 gp, u32 sp) {
    struct ps1_cpu *c = &p->cpu;
    ps1_cpu_reset(p);
    c->cop0[COP0_SR] = 0;               /* The memory's handlers (0x80000080), as once the BIOS has started a program. */
    c->pc = pc;
    c->next_pc = pc + 4u;
    c->r[28] = gp;
    c->r[29] = c->r[30] = sp;
}

/* An exception at the instruction `at` (in a branch's slot or not). `unit`: the coprocessor refused (PS1_CPU only).
 * Returns where the processor goes on. */
static u32 exception(struct ps1 *p, u32 code, u32 unit, u32 at, u32 slot) {
    struct ps1_cpu *c = &p->cpu;
    u32 sr = c->cop0[COP0_SR];
    u32 cause = (c->cop0[COP0_CAUSE] & 0x0000ff00u) | (code << 2) | (unit << 28);
    c->spin_b = 0;                      /* A loop's turns in a row end here. */
    c->cop0[COP0_SR] = (sr & ~0x3fu) | ((sr << 2) & 0x3fu);
    if (slot) {
        cause |= CAUSE_BD;
        c->cop0[COP0_EPC] = at - 4u;
    } else {
        c->cop0[COP0_EPC] = at;
    }
    c->cop0[COP0_CAUSE] = cause;
    return (sr & SR_BEV) ? 0xbfc00180u : 0x80000080u;
}

/* The loop keeps what changes at every instruction in the host's registers (where the processor is, the load on its
 * way, the count of cycles): the console's processor waits a long time when a value just written to memory is read
 * back, and the first way of this loop did so five times an instruction (measured on the console the 16 December
 * 2026: 15 million instructions a second). The count of cycles is written to the machine only before a device is
 * reached (the helpers above) and at the end; the run's end is read from the machine, where a device may have
 * brought it nearer. Whatever is called from here and may reach a device or the time needs that count first. */
void ps1_cpu_run(struct ps1 *p, u32 cycles) {
    struct ps1_cpu *c = &p->cpu;
    u32 pc = c->pc, next_pc = c->next_pc, branch = c->branch, load_reg = c->load_reg, load_value = c->load_value, now = c->cycles;
    c->end = now + cycles;
    while ((s32)(c->end - now) > 0 && !c->stopped) {
        u32 at = pc, slot = branch, ins, rs, rt, rd, a, b, loading, on_its_way, before = 0, imm, simm, address, v;
        branch = 0;
        now += 2u;
#define TRAP(code, unit) do { pc = exception(p, (code), (unit), at, slot); next_pc = pc + 4u; branch = 0; } while (0)
        /* An interrupt asked for and let through, before the instruction. */
        if ((c->cop0[COP0_SR] & SR_IEC) && (c->cop0[COP0_SR] & c->cop0[COP0_CAUSE] & 0xff00u)) {
            if (load_reg) c->r[load_reg] = load_value;  /* The load on its way lands. */
            load_reg = load_value = 0;
            TRAP(PS1_INT, 0);
            continue;
        }
        if ((at & 3u) || !(at & 0x1fffff00u)) {         /* Rare: a bad address, or the memory's first 256 bytes. */
            if (at & 3u) {
                c->cop0[COP0_BADVADDR] = at;
                TRAP(PS1_ADEL, 0);
                continue;
            }
            /* The BIOS's routines are called through 0xA0, 0xB0 and 0xC0, their number in $t1: its "print a
             * character" is A(0x3C) and B(0x3D). What it prints is kept for the trials and the journal. */
            if (((at & 0xffu) == 0xa0u && c->r[9] == 0x3cu) || ((at & 0xffu) == 0xb0u && c->r[9] == 0x3du)) ps1_tty(p, c->r[4] & 0xffu);
        }
        ins = mem32(p, at, now);
#ifdef PS1_PROFILE
        ps1_profile[(at >> 2) & (PS1_RAM_BYTES / 4u - 1u)]++;
#endif
#ifdef PS1_TRACE_CD
        ps1_trace_pc = at;
#endif
        pc = next_pc;
        next_pc = pc + 4u;
        /* A slot whose branch went back a little: a loop that may only wait (ps1_spin_loop), the run's end at once. */
#define SPIN_AFTER_SLOT() do { if (slot && pc <= at - 4u && at - 4u - pc <= 56u && ps1_spin_loop(p, at - 4u, pc)) { \
        c->cycles = now; \
        now = ps1_spin(p, at - 4u, now, c->stepping ? (c->soon ? now : c->step_end) : c->end); } } while (0)
        if (!ins) {                                     /* Nothing to do (every other branch's slot holds one): */
            if (load_reg) {                             /* but the load on its way lands. */
                c->r[load_reg] = load_value;
                load_reg = load_value = 0;
            }
            SPIN_AFTER_SLOT();
            continue;
        }
        rs = (ins >> 21) & 31u;
        rt = (ins >> 16) & 31u;
        rd = (ins >> 11) & 31u;
        a = c->r[rs];                                   /* Read before the load on its way lands. */
        b = c->r[rt];
        loading = load_reg;
        on_its_way = load_value;
        if (loading) {
            before = c->r[loading];
            c->r[loading] = on_its_way;
            load_reg = load_value = 0;
        }
        imm = ins & 0xffffu;
        simm = (u32)(s32)(s16)imm;
        address = a + simm;
/* A load: lands after the next instruction; the load before it to the same register never does. */
#define LOAD(value) do { v = (value); if (rt && rt == loading) c->r[rt] = before; if (rt) { load_reg = rt; load_value = v; } } while (0)
#define BRANCH(taken) do { if (taken) next_pc = at + 4u + (simm << 2); branch = 1; } while (0)

        switch (ins >> 26) {
        case 0x00:
            switch (ins & 63u) {
            case 0x00: c->r[rd] = b << ((ins >> 6) & 31u); break;                       /* SLL */
            case 0x02: c->r[rd] = b >> ((ins >> 6) & 31u); break;                       /* SRL */
            case 0x03: c->r[rd] = (u32)((s32)b >> ((ins >> 6) & 31u)); break;           /* SRA */
            case 0x04: c->r[rd] = b << (a & 31u); break;                                /* SLLV */
            case 0x06: c->r[rd] = b >> (a & 31u); break;                                /* SRLV */
            case 0x07: c->r[rd] = (u32)((s32)b >> (a & 31u)); break;                    /* SRAV */
            case 0x08: next_pc = a; branch = 1; break;                            /* JR */
            case 0x09: c->r[rd] = at + 8u; next_pc = a; branch = 1; break;        /* JALR */
            case 0x0c: TRAP(PS1_SYSCALL, 0); break;
            case 0x0d: TRAP(PS1_BREAK, 0); break;
            case 0x10: c->r[rd] = c->hi; break;                                         /* MFHI */
            case 0x11: c->hi = a; break;                                                /* MTHI */
            case 0x12: c->r[rd] = c->lo; break;                                         /* MFLO */
            case 0x13: c->lo = a; break;                                                /* MTLO */
            case 0x18: {                                                                /* MULT */
                s64 m = (s64)(s32)a * (s64)(s32)b;
                c->lo = (u32)m;
                c->hi = (u32)((u64)m >> 32);
                break;
            }
            case 0x19: {                                                                /* MULTU */
                u64 m = (u64)a * (u64)b;
                c->lo = (u32)m;
                c->hi = (u32)(m >> 32);
                break;
            }
            case 0x1a:                                                                  /* DIV */
                if (!b) {
                    c->lo = (s32)a >= 0 ? 0xffffffffu : 1u;
                    c->hi = a;
                } else if (a == 0x80000000u && b == 0xffffffffu) {
                    c->lo = 0x80000000u;
                    c->hi = 0;
                } else {
                    c->lo = (u32)((s32)a / (s32)b);
                    c->hi = (u32)((s32)a % (s32)b);
                }
                break;
            case 0x1b:                                                                  /* DIVU */
                if (!b) {
                    c->lo = 0xffffffffu;
                    c->hi = a;
                } else {
                    c->lo = a / b;
                    c->hi = a % b;
                }
                break;
            case 0x20:                                                                  /* ADD */
                v = a + b;
                if (~(a ^ b) & (a ^ v) & 0x80000000u) TRAP(PS1_OVERFLOW, 0);
                else c->r[rd] = v;
                break;
            case 0x21: c->r[rd] = a + b; break;                                         /* ADDU */
            case 0x22:                                                                  /* SUB */
                v = a - b;
                if ((a ^ b) & (a ^ v) & 0x80000000u) TRAP(PS1_OVERFLOW, 0);
                else c->r[rd] = v;
                break;
            case 0x23: c->r[rd] = a - b; break;                                         /* SUBU */
            case 0x24: c->r[rd] = a & b; break;
            case 0x25: c->r[rd] = a | b; break;
            case 0x26: c->r[rd] = a ^ b; break;
            case 0x27: c->r[rd] = ~(a | b); break;
            case 0x2a: c->r[rd] = (s32)a < (s32)b; break;                               /* SLT */
            case 0x2b: c->r[rd] = a < b; break;                                         /* SLTU */
            default: TRAP(PS1_RI, 0); break;
            }
            break;
        case 0x01: {                                                                    /* BLTZ, BGEZ, and with a link */
            u32 taken = ((s32)a < 0) ^ (rt & 1u);
            if ((rt & 0x1eu) == 0x10u) c->r[31] = at + 8u;
            BRANCH(taken);
            break;
        }
        case 0x02: next_pc = ((at + 4u) & 0xf0000000u) | ((ins & 0x03ffffffu) << 2); branch = 1; break;     /* J */
        case 0x03:                                                                       /* JAL */
            c->r[31] = at + 8u;
            next_pc = ((at + 4u) & 0xf0000000u) | ((ins & 0x03ffffffu) << 2);
            branch = 1;
            break;
        case 0x04: BRANCH(a == b); break;                                               /* BEQ */
        case 0x05: BRANCH(a != b); break;                                               /* BNE */
        case 0x06: BRANCH((s32)a <= 0); break;                                          /* BLEZ */
        case 0x07: BRANCH((s32)a > 0); break;                                           /* BGTZ */
        case 0x08:                                                                       /* ADDI */
            v = a + simm;
            if (~(a ^ simm) & (a ^ v) & 0x80000000u) TRAP(PS1_OVERFLOW, 0);
            else c->r[rt] = v;
            break;
        case 0x09: c->r[rt] = a + simm; break;                                          /* ADDIU */
        case 0x0a: c->r[rt] = (s32)a < (s32)simm; break;                                /* SLTI */
        case 0x0b: c->r[rt] = a < simm; break;                                          /* SLTIU */
        case 0x0c: c->r[rt] = a & imm; break;
        case 0x0d: c->r[rt] = a | imm; break;
        case 0x0e: c->r[rt] = a ^ imm; break;
        case 0x0f: c->r[rt] = imm << 16; break;                                         /* LUI */
        case 0x10:                                                                       /* Coprocessor 0 */
            if (rs == 0x00u) LOAD(c->cop0[rd]);                                         /* MFC0 */
            else if (rs == 0x04u) {                                                     /* MTC0 */
                if (rd == COP0_CAUSE) c->cop0[rd] = (c->cop0[rd] & ~0x300u) | (b & 0x300u);     /* Its two software bits. */
                else if (rd != COP0_PRID && rd != COP0_BADVADDR) c->cop0[rd] = b;
            } else if (rs == 0x10u && (ins & 63u) == 0x10u) {                           /* RFE */
                u32 sr = c->cop0[COP0_SR];
                c->cop0[COP0_SR] = (sr & ~0xfu) | ((sr >> 2) & 0xfu);
            } else {
                TRAP(PS1_RI, 0);
            }
            break;
        case 0x12:                                                                       /* Coprocessor 2: the geometry engine */
            if (!(c->cop0[COP0_SR] & SR_CU2)) TRAP(PS1_CPU, 2);
            else if (rs & 0x10u) ps1_gte_command(c, ins);                               /* A command (gte.c) */
            else if (rs == 0x00u) LOAD(ps1_gte_data(c, rd));                            /* MFC2 */
            else if (rs == 0x02u) LOAD(ps1_gte_control(c, rd));                         /* CFC2 */
            else if (rs == 0x04u) ps1_gte_set_data(c, rd, b);                           /* MTC2 */
            else if (rs == 0x06u) ps1_gte_set_control(c, rd, b);                        /* CTC2 */
            else TRAP(PS1_RI, 0);
            break;
        case 0x11: TRAP(PS1_CPU, 1); break;                                     /* No coprocessor 1, */
        case 0x13: TRAP(PS1_CPU, 3); break;                                     /* nor 3. */
        case 0x20: LOAD((u32)(s32)(s8)mem8(p, address, now)); break;                         /* LB */
        case 0x21:                                                                       /* LH */
            if (address & 1u) { c->cop0[COP0_BADVADDR] = address; TRAP(PS1_ADEL, 0); }
            else LOAD((u32)(s32)(s16)mem16(p, address, now));
            break;
        case 0x22: {                                                                     /* LWL */
            u32 word = mem32(p, address & ~3u, now), cur = rt == loading ? on_its_way : b, shift = (address & 3u) * 8u;
            LOAD((cur & (0x00ffffffu >> shift)) | (word << (24u - shift)));
            break;
        }
        case 0x23:                                                                       /* LW */
            if (address & 3u) { c->cop0[COP0_BADVADDR] = address; TRAP(PS1_ADEL, 0); }
            else LOAD(mem32(p, address, now));
            break;
        case 0x24: LOAD(mem8(p, address, now)); break;                                       /* LBU */
        case 0x25:                                                                       /* LHU */
            if (address & 1u) { c->cop0[COP0_BADVADDR] = address; TRAP(PS1_ADEL, 0); }
            else LOAD(mem16(p, address, now));
            break;
        case 0x26: {                                                                     /* LWR */
            u32 word = mem32(p, address & ~3u, now), cur = rt == loading ? on_its_way : b, shift = (address & 3u) * 8u;
            LOAD(shift ? (cur & (0xffffffffu << (32u - shift))) | (word >> shift) : word);
            break;
        }
        case 0x28: store8(p, address, b, now); break;                                        /* SB */
        case 0x29:                                                                       /* SH */
            if (address & 1u) { c->cop0[COP0_BADVADDR] = address; TRAP(PS1_ADES, 0); }
            else store16(p, address, b, now);
            break;
        case 0x2a: {                                                                     /* SWL */
            u32 word = mem32(p, address & ~3u, now), shift = (address & 3u) * 8u;
            store32(p, address & ~3u, shift == 24u ? b : (word & (0xffffff00u << shift)) | (b >> (24u - shift)), now);
            break;
        }
        case 0x2b:                                                                       /* SW */
            if (address & 3u) { c->cop0[COP0_BADVADDR] = address; TRAP(PS1_ADES, 0); }
            else store32(p, address, b, now);
            break;
        case 0x2e: {                                                                     /* SWR */
            u32 word = mem32(p, address & ~3u, now), shift = (address & 3u) * 8u;
            store32(p, address & ~3u, shift ? (word & (0x00ffffffu >> (24u - shift))) | (b << shift) : b, now);
            break;
        }
        case 0x32:                                                                       /* LWC2 */
            if (!(c->cop0[COP0_SR] & SR_CU2)) TRAP(PS1_CPU, 2);
            else if (address & 3u) { c->cop0[COP0_BADVADDR] = address; TRAP(PS1_ADEL, 0); }
            else ps1_gte_set_data(c, rt, mem32(p, address, now));
            break;
        case 0x3a:                                                                       /* SWC2 */
            if (!(c->cop0[COP0_SR] & SR_CU2)) TRAP(PS1_CPU, 2);
            else if (address & 3u) { c->cop0[COP0_BADVADDR] = address; TRAP(PS1_ADES, 0); }
            else store32(p, address, ps1_gte_data(c, rt), now);
            break;
        default: TRAP(PS1_RI, 0); break;
        }
        if (c->r[0]) c->r[0] = 0;                       /* Written by mistake: it stays 0. Seldom: no store otherwise. */
        SPIN_AFTER_SLOT();
#undef SPIN_AFTER_SLOT
#undef LOAD
#undef BRANCH
#undef TRAP
    }
    c->pc = pc;
    c->next_pc = next_pc;
    c->branch = branch;
    c->load_reg = load_reg;
    c->load_value = load_value;
    c->cycles = now;
}
