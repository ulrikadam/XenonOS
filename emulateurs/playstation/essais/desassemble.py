"""PS1.XOA: MIPS instructions as text, for the trials (essai_course.py, essai_attente.py)."""


REG = ["zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
       "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"]


def words(ram, address, n):
    at = address & 0x1ffffc
    return [int.from_bytes(ram[at + 4 * i:at + 4 * i + 4], "little") for i in range(n)]


def show(ins, at):
    """A MIPS instruction as text (the usual ones; the rest as a number)."""
    op, rs, rt, rd = ins >> 26, (ins >> 21) & 31, (ins >> 16) & 31, (ins >> 11) & 31
    imm = ins & 0xffff
    simm = imm - 0x10000 if imm & 0x8000 else imm
    target = (at + 4 + (simm << 2)) & 0xffffffff
    if ins == 0:
        return "nop"
    if op == 0:
        fn = ins & 63
        names = {0x21: "addu", 0x23: "subu", 0x24: "and", 0x25: "or", 0x26: "xor", 0x27: "nor", 0x2a: "slt", 0x2b: "sltu",
                 0x20: "add", 0x22: "sub", 0x04: "sllv", 0x06: "srlv", 0x07: "srav"}
        if fn in names:
            return "%s %s, %s, %s" % (names[fn], REG[rd], REG[rs], REG[rt])
        if fn in (0, 2, 3):
            return "%s %s, %s, %d" % (("sll", "", "srl", "sra")[fn], REG[rd], REG[rt], (ins >> 6) & 31)
        if fn == 8:
            return "jr %s" % REG[rs]
        if fn == 9:
            return "jalr %s" % REG[rs]
        if fn in (0x10, 0x12):
            return "%s %s" % ("mfhi" if fn == 0x10 else "mflo", REG[rd])
        if fn in (0x18, 0x19, 0x1a, 0x1b):
            return "%s %s, %s" % (("mult", "multu", "div", "divu")[fn - 0x18], REG[rs], REG[rt])
        return "special %02x" % fn
    if op in (4, 5):
        return "%s %s, %s, %08x" % ("beq" if op == 4 else "bne", REG[rs], REG[rt], target)
    if op in (6, 7):
        return "%s %s, %08x" % ("blez" if op == 6 else "bgtz", REG[rs], target)
    if op == 1:
        return "%s %s, %08x" % (("bltz", "bgez")[rt & 1] + ("al" if rt & 0x10 else ""), REG[rs], target)
    if op in (2, 3):
        return "%s %08x" % ("j" if op == 2 else "jal", ((at + 4) & 0xf0000000) | ((ins & 0x3ffffff) << 2))
    if op in (8, 9, 10, 11, 12, 13, 14):
        name = ("addi", "addiu", "slti", "sltiu", "andi", "ori", "xori")[op - 8]
        return "%s %s, %s, %d" % (name, REG[rt], REG[rs], simm if op < 12 else imm)
    if op == 15:
        return "lui %s, %04x" % (REG[rt], imm)
    loads = {0x20: "lb", 0x21: "lh", 0x22: "lwl", 0x23: "lw", 0x24: "lbu", 0x25: "lhu", 0x26: "lwr", 0x28: "sb",
             0x29: "sh", 0x2a: "swl", 0x2b: "sw", 0x2e: "swr", 0x32: "lwc2", 0x3a: "swc2"}
    if op in loads:
        return "%s %s, %d(%s)" % (loads[op], REG[rt] if op < 0x30 else "g%d" % rt, simm, REG[rs])
    if op == 0x10:
        return "cop0 %s %d" % ({0: "mfc0", 4: "mtc0"}.get(rs, "?"), rd)
    if op == 0x12:
        return "gte %s" % ("command %02x" % (ins & 63) if rs & 0x10 else {0: "mfc2", 2: "cfc2", 4: "mtc2", 6: "ctc2"}.get(rs, "?"))
    return "op %02x" % op
