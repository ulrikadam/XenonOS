"""GC.XOA (GPL-2.0): the PowerPC tools of the GameCube trials, written here from the manuals (the PowerPC
Programming Environments Manual, IBM's 750CL manual for the Gekko's paired singles, YAGCD chapters 13 and 14
for the .dol, the apploader and the disc).

What it gives:

  assemble(source, origin=0x80003100, symbols=None) -> Program
      A two-pass assembler for the Gekko (a PowerPC 750 in 32-bit mode, with paired singles). One instruction
      or directive a line; labels "name:" (several on a line); comments after # or ; ; registers r0-r31 (sp is
      r1, rtoc r2), f0-f31, cr0-cr7 (also %r3 and bare numbers, as LLVM writes them); numbers in decimal or
      0x hex, negative allowed; expressions with + - * / % << >> & | ^ ~ ( ), labels, "." (the instruction's
      own address), hi(x), lo(x) and ha(x) (ha: the high half adjusted for the sign of the low one). For the
      CR bit operands (crand, bc's BI...) the names cr0-cr7 (0-7) and lt, gt, eq, so, un (0-3) count too:
      "4*cr1+eq". Directives: .long, .short, .byte (lists), .float, .double, .space n, .align n (n bytes, a
      power of two), .org address (forward only, zeros), .equ name, value (and .set), .ascii and .asciz
      ("text" with \\n \\t \\0 \\\\ \\" \\xHH), .globl and .text (ignored). Errors raise AsmError, which
      names the line. Every instruction of the 750 and the Gekko, their record (.) and overflow (o) forms,
      the usual extended mnemonics (li, mr, slwi, beq+ cr1, bdnz, blr, cmpwi, mtlr, mfsprg, trap...) and
      "hostcall n" (the word 0x04000000 | n, which stops the bench's processor).
  encode(text, address=0, symbols=None) -> int: one instruction.
  disassemble(word, address=0) -> str: its text, which encode() gives back as the same word (.long 0x...
      for a word that is no instruction).
  cc(sources, origin=0x80003100, flags=(), crt0=True) -> Program
      C (.c) and assembly (.S) built for the Gekko by Zig's clang (powerpc-none-elf, -mcpu=750, the FPU, no C
      library), essais/programmes/crt0.S first unless crt0=False, linked by ld.lld with a script made for
      `origin` (.text, .rodata, .data, .sdata, .sbss, .bss; with crt0 a 64 KiB stack after the BSS), read
      back as one image from `origin` (the BSS as zeros) with its symbols; entry = _start.
  dol(sections, entry, bss=(0, 0)) -> bytes, program_dol(program, entry=None) -> bytes,
  dol_sections(data) -> ([(kind, offset, address, size)], (bss_address, bss_size), entry)
  apploader(program) -> bytes, default_apploader() -> bytes (essais/programmes/apploader.c)
  disc(dol_bytes, ...) -> bytes: a GameCube disc image (header, bi2, apploader, .dol, file table, files).

Paired-single encodings (primary opcode 4, then 56, 57, 60, 61) as the Gekko's manual gives them; the branch
hints "+" and "-" as LLVM writes them (BO | 3 and BO | 2; bdnz+ BO 25, bdnz- 24)."""
import re
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
BUILD = ROOT / "build"
PROGRAMMES = HERE / "programmes"


class AsmError(Exception):
    """An assembly error: its line number and its line are in the message."""


class Undefined(Exception):
    """A symbol not (yet) known."""


class Program:
    """An assembled or compiled program: its bytes from `origin`, its symbols, its entry."""

    def __init__(self, origin, code, symbols, entry):
        self.origin = origin
        self.code = bytes(code)
        self.symbols = dict(symbols)
        self.entry = entry

    @property
    def size(self):
        return len(self.code)

    def word(self, address):
        """The big-endian word at `address` of the program."""
        return struct.unpack_from(">I", self.code, address - self.origin)[0]

    def __repr__(self):
        return "Program(origin=0x%08X, size=%d, entry=0x%08X)" % (self.origin, self.size, self.entry)


# ================================================================ expressions
TOKEN = re.compile(r"\s*(?:(0[xX][0-9a-fA-F]+|0[bB][01]+|\d+)|([A-Za-z_$][\w$.]*|\.[A-Za-z_$][\w$.]*)"
                   r"|(<<|>>|[-+*/%&|^~(),])|(\.))")
CR_SYMBOLS = {"cr%d" % i: i for i in range(8)}
CR_SYMBOLS.update({"lt": 0, "gt": 1, "eq": 2, "so": 3, "un": 3})


def tokens(text):
    out, at, text = [], 0, text.rstrip()
    while at < len(text):
        m = TOKEN.match(text, at)
        if not m or m.end() == at:
            raise AsmError("expression incomprise : %r" % text)
        number, name, sign, dot = m.groups()
        if number is not None:
            out.append(("n", int(number, 0)))
        elif name is not None:
            out.append(("s", name))
        elif sign is not None:
            out.append(("o", sign))
        elif dot is not None:
            out.append((".",))
        at = m.end()
    return out


class Expr:
    """Recursive descent over the tokens of one expression; values are Python integers."""

    def __init__(self, text, symbols, address, extra=None):
        self.t = tokens(text)
        self.i = 0
        self.symbols = symbols
        self.address = address
        self.extra = extra or {}
        self.text = text

    def peek(self):
        return self.t[self.i] if self.i < len(self.t) else None

    def take(self, op=None):
        tok = self.peek()
        if op is not None and tok != ("o", op):
            raise AsmError("%r attendu dans %r" % (op, self.text))
        self.i += 1
        return tok

    def value(self):
        v = self.binary(0)
        if self.peek() is not None:
            raise AsmError("expression incomprise : %r" % self.text)
        return v

    LEVELS = [("|",), ("^",), ("&",), ("<<", ">>"), ("+", "-"), ("*", "/", "%")]

    def binary(self, level):
        if level == len(self.LEVELS):
            return self.unary()
        v = self.binary(level + 1)
        while True:
            tok = self.peek()
            if not tok or tok[0] != "o" or tok[1] not in self.LEVELS[level]:
                return v
            self.take()
            w = self.binary(level + 1)
            op = tok[1]
            if op == "|":
                v |= w
            elif op == "^":
                v ^= w
            elif op == "&":
                v &= w
            elif op == "<<":
                v <<= w
            elif op == ">>":
                v >>= w
            elif op == "+":
                v += w
            elif op == "-":
                v -= w
            elif op == "*":
                v *= w
            elif op in "/%":
                if w == 0:
                    raise AsmError("division par zéro : %r" % self.text)
                q = abs(v) // abs(w) * (1 if (v >= 0) == (w >= 0) else -1)
                v = q if op == "/" else v - q * w

    def unary(self):
        tok = self.peek()
        if tok == ("o", "-"):
            self.take()
            return -self.unary()
        if tok == ("o", "+"):
            self.take()
            return self.unary()
        if tok == ("o", "~"):
            self.take()
            return ~self.unary()
        return self.primary()

    def primary(self):
        tok = self.take()
        if tok is None:
            raise AsmError("expression incomplète : %r" % self.text)
        if tok[0] == "n":
            return tok[1]
        if tok == (".",):
            return self.address
        if tok == ("o", "("):
            v = self.binary(0)
            self.take(")")
            return v
        if tok[0] == "s":
            name = tok[1]
            low = name.lower()
            if low in ("hi", "lo", "ha") and self.peek() == ("o", "("):
                self.take("(")
                v = self.binary(0)
                self.take(")")
                v &= 0xFFFFFFFF
                if low == "hi":
                    return (v >> 16) & 0xFFFF
                if low == "lo":
                    return v & 0xFFFF
                return ((v + 0x8000) >> 16) & 0xFFFF
            if name in self.extra:
                return self.extra[name]
            if name in self.symbols:
                return self.symbols[name]
            raise Undefined(name)
        raise AsmError("expression incomprise : %r" % self.text)


def split_top(text):
    """The operands of a line: split at the commas outside parentheses and quotes."""
    parts, depth, quote, cur = [], 0, False, ""
    for ch in text:
        if ch == '"':
            quote = not quote
        if not quote:
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            elif ch == "," and depth == 0:
                parts.append(cur.strip())
                cur = ""
                continue
        cur += ch
    if cur.strip() or parts:
        parts.append(cur.strip())
    return parts


# ================================================================ the instructions
def _op(n):
    return n << 26


def _x(o, xo):
    return _op(o) | (xo << 1)


def _x6(o, xo):
    return _op(o) | (xo << 1)


SPR_NAMES = {"xer": 1, "lr": 8, "ctr": 9, "dsisr": 18, "dar": 19, "dec": 22, "sdr1": 25, "srr0": 26, "srr1": 27,
             "sprg0": 272, "sprg1": 273, "sprg2": 274, "sprg3": 275, "ear": 282, "tbl": 284, "tbu": 285, "pvr": 287,
             "hid2": 920, "wpar": 921, "dmau": 922, "dmal": 923, "ummcr0": 936, "upmc1": 937, "upmc2": 938,
             "usia": 939, "ummcr1": 940, "upmc3": 941, "upmc4": 942, "usda": 943, "mmcr0": 952, "pmc1": 953,
             "pmc2": 954, "sia": 955, "mmcr1": 956, "pmc3": 957, "pmc4": 958, "sda": 959, "hid0": 1008,
             "hid1": 1009, "iabr": 1010, "dabr": 1013, "l2cr": 1017, "ictc": 1019, "thrm1": 1020, "thrm2": 1021,
             "thrm3": 1022}
for _i in range(4):
    SPR_NAMES["ibat%du" % _i] = 528 + 2 * _i
    SPR_NAMES["ibat%dl" % _i] = 529 + 2 * _i
    SPR_NAMES["dbat%du" % _i] = 536 + 2 * _i
    SPR_NAMES["dbat%dl" % _i] = 537 + 2 * _i
for _i in range(8):
    SPR_NAMES["gqr%d" % _i] = 912 + _i

# Each operand kind: the bits it fills (for the disassembler's masks).
FIELD_BITS = {
    "rD": 31 << 21, "rS": 31 << 21, "rA": 31 << 16, "rB": 31 << 11,
    "frD": 31 << 21, "frS": 31 << 21, "frA": 31 << 16, "frB": 31 << 11, "frC": 31 << 6,
    "crfD": 7 << 23, "crfS": 7 << 18, "crbD": 31 << 21, "crbA": 31 << 16, "crbB": 31 << 11,
    "BO": 31 << 21, "BI": 31 << 16, "TO": 31 << 21, "L": 1 << 21,
    "SH": 31 << 11, "MB": 31 << 6, "ME": 31 << 1, "NB": 31 << 11, "SR": 15 << 16,
    "CRM": 255 << 12, "FM": 255 << 17, "IMM": 15 << 12,
    "simm": 0xFFFF, "uimm": 0xFFFF, "d(rA)": 0xFFFF | (31 << 16), "psd(rA)": 0xFFF | (31 << 16),
    "spr": 0x3FF << 11, "tbr": 0x3FF << 11, "BD": 0xFFFC, "LI": 0x3FFFFFC,
    "W15": 1 << 15, "I12": 7 << 12, "W10": 1 << 10, "I7": 7 << 7, "hc": 0x3FFFFFF,
}

TABLE = [
    ("hostcall", _op(1), "hc", ""),
    ("twi", _op(3), "TO,rA,simm", ""),
    ("mulli", _op(7), "rD,rA,simm", ""),
    ("subfic", _op(8), "rD,rA,simm", ""),
    ("cmpli", _op(10), "crfD,L,rA,uimm", ""),
    ("cmpi", _op(11), "crfD,L,rA,simm", ""),
    ("addic", _op(12), "rD,rA,simm", ""),
    ("addic.", _op(13), "rD,rA,simm", ""),
    ("addi", _op(14), "rD,rA,simm", ""),
    ("addis", _op(15), "rD,rA,simm", ""),
    ("bc", _op(16), "BO,BI,BD", "aa lk"),
    ("sc", _op(17) | 2, "", ""),
    ("b", _op(18), "LI", "aa lk"),
    ("mcrf", _x(19, 0), "crfD,crfS", ""),
    ("bclr", _x(19, 16), "BO,BI", "lk"),
    ("crnor", _x(19, 33), "crbD,crbA,crbB", ""),
    ("rfi", _x(19, 50), "", ""),
    ("crandc", _x(19, 129), "crbD,crbA,crbB", ""),
    ("isync", _x(19, 150), "", ""),
    ("crxor", _x(19, 193), "crbD,crbA,crbB", ""),
    ("crnand", _x(19, 225), "crbD,crbA,crbB", ""),
    ("crand", _x(19, 257), "crbD,crbA,crbB", ""),
    ("creqv", _x(19, 289), "crbD,crbA,crbB", ""),
    ("crorc", _x(19, 417), "crbD,crbA,crbB", ""),
    ("cror", _x(19, 449), "crbD,crbA,crbB", ""),
    ("bcctr", _x(19, 528), "BO,BI", "lk"),
    ("rlwimi", _op(20), "rA,rS,SH,MB,ME", "rc"),
    ("rlwinm", _op(21), "rA,rS,SH,MB,ME", "rc"),
    ("rlwnm", _op(23), "rA,rS,rB,MB,ME", "rc"),
    ("ori", _op(24), "rA,rS,uimm", ""),
    ("oris", _op(25), "rA,rS,uimm", ""),
    ("xori", _op(26), "rA,rS,uimm", ""),
    ("xoris", _op(27), "rA,rS,uimm", ""),
    ("andi.", _op(28), "rA,rS,uimm", ""),
    ("andis.", _op(29), "rA,rS,uimm", ""),
    ("cmp", _x(31, 0), "crfD,L,rA,rB", ""),
    ("tw", _x(31, 4), "TO,rA,rB", ""),
    ("subfc", _x(31, 8), "rD,rA,rB", "oe rc"),
    ("addc", _x(31, 10), "rD,rA,rB", "oe rc"),
    ("mulhwu", _x(31, 11), "rD,rA,rB", "rc"),
    ("mfcr", _x(31, 19), "rD", ""),
    ("lwarx", _x(31, 20), "rD,rA,rB", ""),
    ("lwzx", _x(31, 23), "rD,rA,rB", ""),
    ("slw", _x(31, 24), "rA,rS,rB", "rc"),
    ("cntlzw", _x(31, 26), "rA,rS", "rc"),
    ("and", _x(31, 28), "rA,rS,rB", "rc"),
    ("cmpl", _x(31, 32), "crfD,L,rA,rB", ""),
    ("subf", _x(31, 40), "rD,rA,rB", "oe rc"),
    ("dcbst", _x(31, 54), "rA,rB", ""),
    ("lwzux", _x(31, 55), "rD,rA,rB", ""),
    ("andc", _x(31, 60), "rA,rS,rB", "rc"),
    ("mulhw", _x(31, 75), "rD,rA,rB", "rc"),
    ("mfmsr", _x(31, 83), "rD", ""),
    ("dcbf", _x(31, 86), "rA,rB", ""),
    ("lbzx", _x(31, 87), "rD,rA,rB", ""),
    ("neg", _x(31, 104), "rD,rA", "oe rc"),
    ("lbzux", _x(31, 119), "rD,rA,rB", ""),
    ("nor", _x(31, 124), "rA,rS,rB", "rc"),
    ("subfe", _x(31, 136), "rD,rA,rB", "oe rc"),
    ("adde", _x(31, 138), "rD,rA,rB", "oe rc"),
    ("mtcrf", _x(31, 144), "CRM,rS", ""),
    ("mtmsr", _x(31, 146), "rS", ""),
    ("stwcx.", _x(31, 150) | 1, "rS,rA,rB", ""),
    ("stwx", _x(31, 151), "rS,rA,rB", ""),
    ("stwux", _x(31, 183), "rS,rA,rB", ""),
    ("subfze", _x(31, 200), "rD,rA", "oe rc"),
    ("addze", _x(31, 202), "rD,rA", "oe rc"),
    ("mtsr", _x(31, 210), "SR,rS", ""),
    ("stbx", _x(31, 215), "rS,rA,rB", ""),
    ("subfme", _x(31, 232), "rD,rA", "oe rc"),
    ("addme", _x(31, 234), "rD,rA", "oe rc"),
    ("mullw", _x(31, 235), "rD,rA,rB", "oe rc"),
    ("mtsrin", _x(31, 242), "rS,rB", ""),
    ("dcbtst", _x(31, 246), "rA,rB", ""),
    ("stbux", _x(31, 247), "rS,rA,rB", ""),
    ("add", _x(31, 266), "rD,rA,rB", "oe rc"),
    ("dcbt", _x(31, 278), "rA,rB", ""),
    ("lhzx", _x(31, 279), "rD,rA,rB", ""),
    ("eqv", _x(31, 284), "rA,rS,rB", "rc"),
    ("tlbie", _x(31, 306), "rB", ""),
    ("eciwx", _x(31, 310), "rD,rA,rB", ""),
    ("lhzux", _x(31, 311), "rD,rA,rB", ""),
    ("xor", _x(31, 316), "rA,rS,rB", "rc"),
    ("mfspr", _x(31, 339), "rD,spr", ""),
    ("lhax", _x(31, 343), "rD,rA,rB", ""),
    ("mftb", _x(31, 371), "rD,tbr", ""),
    ("lhaux", _x(31, 375), "rD,rA,rB", ""),
    ("sthx", _x(31, 407), "rS,rA,rB", ""),
    ("orc", _x(31, 412), "rA,rS,rB", "rc"),
    ("ecowx", _x(31, 438), "rS,rA,rB", ""),
    ("sthux", _x(31, 439), "rS,rA,rB", ""),
    ("or", _x(31, 444), "rA,rS,rB", "rc"),
    ("divwu", _x(31, 459), "rD,rA,rB", "oe rc"),
    ("mtspr", _x(31, 467), "spr,rS", ""),
    ("dcbi", _x(31, 470), "rA,rB", ""),
    ("nand", _x(31, 476), "rA,rS,rB", "rc"),
    ("divw", _x(31, 491), "rD,rA,rB", "oe rc"),
    ("mcrxr", _x(31, 512), "crfD", ""),
    ("lswx", _x(31, 533), "rD,rA,rB", ""),
    ("lwbrx", _x(31, 534), "rD,rA,rB", ""),
    ("lfsx", _x(31, 535), "frD,rA,rB", ""),
    ("srw", _x(31, 536), "rA,rS,rB", "rc"),
    ("tlbsync", _x(31, 566), "", ""),
    ("lfsux", _x(31, 567), "frD,rA,rB", ""),
    ("mfsr", _x(31, 595), "rD,SR", ""),
    ("lswi", _x(31, 597), "rD,rA,NB", ""),
    ("sync", _x(31, 598), "", ""),
    ("lfdx", _x(31, 599), "frD,rA,rB", ""),
    ("lfdux", _x(31, 631), "frD,rA,rB", ""),
    ("mfsrin", _x(31, 659), "rD,rB", ""),
    ("stswx", _x(31, 661), "rS,rA,rB", ""),
    ("stwbrx", _x(31, 662), "rS,rA,rB", ""),
    ("stfsx", _x(31, 663), "frS,rA,rB", ""),
    ("stfsux", _x(31, 695), "frS,rA,rB", ""),
    ("stswi", _x(31, 725), "rS,rA,NB", ""),
    ("stfdx", _x(31, 727), "frS,rA,rB", ""),
    ("stfdux", _x(31, 759), "frS,rA,rB", ""),
    ("lhbrx", _x(31, 790), "rD,rA,rB", ""),
    ("sraw", _x(31, 792), "rA,rS,rB", "rc"),
    ("srawi", _x(31, 824), "rA,rS,SH", "rc"),
    ("eieio", _x(31, 854), "", ""),
    ("sthbrx", _x(31, 918), "rS,rA,rB", ""),
    ("extsh", _x(31, 922), "rA,rS", "rc"),
    ("extsb", _x(31, 954), "rA,rS", "rc"),
    ("icbi", _x(31, 982), "rA,rB", ""),
    ("stfiwx", _x(31, 983), "frS,rA,rB", ""),
    ("dcbz", _x(31, 1014), "rA,rB", ""),
    ("lwz", _op(32), "rD,d(rA)", ""),
    ("lwzu", _op(33), "rD,d(rA)", ""),
    ("lbz", _op(34), "rD,d(rA)", ""),
    ("lbzu", _op(35), "rD,d(rA)", ""),
    ("stw", _op(36), "rS,d(rA)", ""),
    ("stwu", _op(37), "rS,d(rA)", ""),
    ("stb", _op(38), "rS,d(rA)", ""),
    ("stbu", _op(39), "rS,d(rA)", ""),
    ("lhz", _op(40), "rD,d(rA)", ""),
    ("lhzu", _op(41), "rD,d(rA)", ""),
    ("lha", _op(42), "rD,d(rA)", ""),
    ("lhau", _op(43), "rD,d(rA)", ""),
    ("sth", _op(44), "rS,d(rA)", ""),
    ("sthu", _op(45), "rS,d(rA)", ""),
    ("lmw", _op(46), "rD,d(rA)", ""),
    ("stmw", _op(47), "rS,d(rA)", ""),
    ("lfs", _op(48), "frD,d(rA)", ""),
    ("lfsu", _op(49), "frD,d(rA)", ""),
    ("lfd", _op(50), "frD,d(rA)", ""),
    ("lfdu", _op(51), "frD,d(rA)", ""),
    ("stfs", _op(52), "frS,d(rA)", ""),
    ("stfsu", _op(53), "frS,d(rA)", ""),
    ("stfd", _op(54), "frS,d(rA)", ""),
    ("stfdu", _op(55), "frS,d(rA)", ""),
    ("psq_l", _op(56), "frD,psd(rA),W15,I12", ""),
    ("psq_lu", _op(57), "frD,psd(rA),W15,I12", ""),
    ("psq_st", _op(60), "frS,psd(rA),W15,I12", ""),
    ("psq_stu", _op(61), "frS,psd(rA),W15,I12", ""),
    ("fdivs", _x(59, 18), "frD,frA,frB", "rc"),
    ("fsubs", _x(59, 20), "frD,frA,frB", "rc"),
    ("fadds", _x(59, 21), "frD,frA,frB", "rc"),
    ("fres", _x(59, 24), "frD,frB", "rc"),
    ("fmuls", _x(59, 25), "frD,frA,frC", "rc"),
    ("fmsubs", _x(59, 28), "frD,frA,frC,frB", "rc"),
    ("fmadds", _x(59, 29), "frD,frA,frC,frB", "rc"),
    ("fnmsubs", _x(59, 30), "frD,frA,frC,frB", "rc"),
    ("fnmadds", _x(59, 31), "frD,frA,frC,frB", "rc"),
    ("fcmpu", _x(63, 0), "crfD,frA,frB", ""),
    ("frsp", _x(63, 12), "frD,frB", "rc"),
    ("fctiw", _x(63, 14), "frD,frB", "rc"),
    ("fctiwz", _x(63, 15), "frD,frB", "rc"),
    ("fdiv", _x(63, 18), "frD,frA,frB", "rc"),
    ("fsub", _x(63, 20), "frD,frA,frB", "rc"),
    ("fadd", _x(63, 21), "frD,frA,frB", "rc"),
    ("fsel", _x(63, 23), "frD,frA,frC,frB", "rc"),
    ("fmul", _x(63, 25), "frD,frA,frC", "rc"),
    ("frsqrte", _x(63, 26), "frD,frB", "rc"),
    ("fmsub", _x(63, 28), "frD,frA,frC,frB", "rc"),
    ("fmadd", _x(63, 29), "frD,frA,frC,frB", "rc"),
    ("fnmsub", _x(63, 30), "frD,frA,frC,frB", "rc"),
    ("fnmadd", _x(63, 31), "frD,frA,frC,frB", "rc"),
    ("fcmpo", _x(63, 32), "crfD,frA,frB", ""),
    ("mtfsb1", _x(63, 38), "crbD", "rc"),
    ("fneg", _x(63, 40), "frD,frB", "rc"),
    ("mcrfs", _x(63, 64), "crfD,crfS", ""),
    ("mtfsb0", _x(63, 70), "crbD", "rc"),
    ("fmr", _x(63, 72), "frD,frB", "rc"),
    ("mtfsfi", _x(63, 134), "crfD,IMM", "rc"),
    ("fnabs", _x(63, 136), "frD,frB", "rc"),
    ("fabs", _x(63, 264), "frD,frB", "rc"),
    ("mffs", _x(63, 583), "frD", "rc"),
    ("mtfsf", _x(63, 711), "FM,frB", "rc"),
    # The Gekko's paired singles (primary opcode 4), dcbz_l and the quantized loads and stores.
    ("ps_sum0", _x(4, 10), "frD,frA,frC,frB", "rc"),
    ("ps_sum1", _x(4, 11), "frD,frA,frC,frB", "rc"),
    ("ps_muls0", _x(4, 12), "frD,frA,frC", "rc"),
    ("ps_muls1", _x(4, 13), "frD,frA,frC", "rc"),
    ("ps_madds0", _x(4, 14), "frD,frA,frC,frB", "rc"),
    ("ps_madds1", _x(4, 15), "frD,frA,frC,frB", "rc"),
    ("ps_div", _x(4, 18), "frD,frA,frB", "rc"),
    ("ps_sub", _x(4, 20), "frD,frA,frB", "rc"),
    ("ps_add", _x(4, 21), "frD,frA,frB", "rc"),
    ("ps_sel", _x(4, 23), "frD,frA,frC,frB", "rc"),
    ("ps_res", _x(4, 24), "frD,frB", "rc"),
    ("ps_mul", _x(4, 25), "frD,frA,frC", "rc"),
    ("ps_rsqrte", _x(4, 26), "frD,frB", "rc"),
    ("ps_msub", _x(4, 28), "frD,frA,frC,frB", "rc"),
    ("ps_madd", _x(4, 29), "frD,frA,frC,frB", "rc"),
    ("ps_nmsub", _x(4, 30), "frD,frA,frC,frB", "rc"),
    ("ps_nmadd", _x(4, 31), "frD,frA,frC,frB", "rc"),
    ("ps_cmpu0", _x(4, 0), "crfD,frA,frB", ""),
    ("ps_cmpo0", _x(4, 32), "crfD,frA,frB", ""),
    ("ps_cmpu1", _x(4, 64), "crfD,frA,frB", ""),
    ("ps_cmpo1", _x(4, 96), "crfD,frA,frB", ""),
    ("ps_neg", _x(4, 40), "frD,frB", "rc"),
    ("ps_mr", _x(4, 72), "frD,frB", "rc"),
    ("ps_nabs", _x(4, 136), "frD,frB", "rc"),
    ("ps_abs", _x(4, 264), "frD,frB", "rc"),
    ("ps_merge00", _x(4, 528), "frD,frA,frB", "rc"),
    ("ps_merge01", _x(4, 560), "frD,frA,frB", "rc"),
    ("ps_merge10", _x(4, 592), "frD,frA,frB", "rc"),
    ("ps_merge11", _x(4, 624), "frD,frA,frB", "rc"),
    ("dcbz_l", _x(4, 1014), "rA,rB", ""),
    ("psq_lx", _x6(4, 6), "frD,rA,rB,W10,I7", ""),
    ("psq_stx", _x6(4, 7), "frS,rA,rB,W10,I7", ""),
    ("psq_lux", _x6(4, 38), "frD,rA,rB,W10,I7", ""),
    ("psq_stux", _x6(4, 39), "frS,rA,rB,W10,I7", ""),
]


class Entry:
    """One base instruction: its fixed bits, its operands, which of the forms ., o, l, a it has, and the mask of
    the bits that must match for a word to be it."""

    def __init__(self, name, word, operands, flags):
        self.name = name
        self.word = word
        self.operands = [o for o in operands.split(",") if o]
        self.flags = set(flags.split())
        free = 0
        for o in self.operands:
            free |= FIELD_BITS[o]
        if self.flags & {"rc", "lk"}:
            free |= 1
        if "oe" in self.flags:
            free |= 0x400
        if "aa" in self.flags:
            free |= 2
        self.mask = 0xFFFFFFFF & ~free
        assert word & ~self.mask == 0, name


ENTRIES = [Entry(*row) for row in TABLE]
SPELLINGS = {}                          # every spelling of a base instruction -> (entry, rc, oe, lk, aa)
for _e in ENTRIES:
    for _oe in ((False, True) if "oe" in _e.flags else (False,)):
        for _rc in ((False, True) if "rc" in _e.flags else (False,)):
            for _lk in ((False, True) if "lk" in _e.flags else (False,)):
                for _aa in ((False, True) if "aa" in _e.flags else (False,)):
                    _s = _e.name + ("o" if _oe else "") + ("." if _rc else "") + ("l" if _lk else "") + ("a" if _aa else "")
                    assert _s not in SPELLINGS, _s
                    SPELLINGS[_s] = (_e, _rc, _oe, _lk, _aa)
BY_OPCODE = {}
for _e in ENTRIES:
    BY_OPCODE.setdefault(_e.word >> 26, []).append(_e)


# ================================================================ operands
class Ctx:
    """What an instruction's operands are read against: the symbols and the instruction's address."""

    def __init__(self, symbols, address):
        self.symbols = symbols
        self.address = address

    def value(self, text, extra=None):
        if not text:
            raise AsmError("opérande vide")
        return Expr(text, self.symbols, self.address, extra).value()

    def reg(self, text, prefix, top=31):
        t = text.strip().lower()
        if t.startswith("%"):
            t = t[1:]
        if prefix == "r" and t == "sp":
            return 1
        if prefix == "r" and t == "rtoc":
            return 2
        m = re.fullmatch(prefix + r"(\d+)", t)
        if m:
            n = int(m.group(1))
        elif re.fullmatch(r"[rf]\d+|cr\d+", t):
            raise AsmError("registre de la mauvaise sorte : %r" % text)
        else:
            n = self.value(text)
        if not 0 <= n <= top:
            raise AsmError("registre hors des bornes : %r" % text)
        return n

    def crbit(self, text):
        n = self.value(text.replace("%cr", "cr"), CR_SYMBOLS)
        if not 0 <= n <= 31:
            raise AsmError("bit de CR hors des bornes : %r" % text)
        return n

    def number(self, text, low, high):
        n = self.value(text)
        if not low <= n <= high:
            raise AsmError("valeur hors des bornes (%d à %d) : %r" % (low, high, text))
        return n

    def memory(self, text, bits):
        """`disp(rA)`: the displacement (masked to `bits`) and the register."""
        t = text.strip()
        if not t.endswith(")"):
            raise AsmError("forme d(rA) attendue : %r" % text)
        depth = 0
        for at in range(len(t) - 1, -1, -1):
            if t[at] == ")":
                depth += 1
            elif t[at] == "(":
                depth -= 1
                if depth == 0:
                    break
        else:
            raise AsmError("parenthèses incomprises : %r" % text)
        disp = self.value(t[:at]) if t[:at].strip() else 0
        top = 1 << bits
        if not -(top >> 1) <= disp <= top - 1:
            raise AsmError("déplacement hors des bornes : %r" % text)
        return disp & (top - 1), self.reg(t[at + 1:-1], "r")

    def target(self, text, bits, absolute):
        """A branch's field: the displacement from this instruction (or the address itself with AA)."""
        v = self.value(text) & 0xFFFFFFFF
        disp = v if absolute else (v - self.address) & 0xFFFFFFFF
        if disp & 0x80000000:
            disp -= 1 << 32
        if disp & 3:
            raise AsmError("cible d'un branchement non alignée : %r" % text)
        if not -(1 << (bits - 1)) <= disp < (1 << (bits - 1)):
            raise AsmError("cible d'un branchement trop loin : %r" % text)
        return disp & ((1 << bits) - 1)


def operand_bits(kind, text, ctx, aa):
    """The bits of one operand."""
    if kind in ("rD", "rS"):
        return ctx.reg(text, "r") << 21
    if kind == "rA":
        return ctx.reg(text, "r") << 16
    if kind == "rB":
        return ctx.reg(text, "r") << 11
    if kind in ("frD", "frS"):
        return ctx.reg(text, "f") << 21
    if kind == "frA":
        return ctx.reg(text, "f") << 16
    if kind == "frB":
        return ctx.reg(text, "f") << 11
    if kind == "frC":
        return ctx.reg(text, "f") << 6
    if kind in ("crfD", "crfS"):
        return ctx.reg(text, "cr", 7) << (23 if kind == "crfD" else 18)
    if kind in ("crbD", "crbA", "crbB", "BI"):
        return ctx.crbit(text) << {"crbD": 21, "crbA": 16, "crbB": 11, "BI": 16}[kind]
    if kind in ("BO", "TO"):
        return ctx.number(text, 0, 31) << 21
    if kind == "L":
        return ctx.number(text, 0, 1) << 21
    if kind == "SH":
        return ctx.number(text, 0, 31) << 11
    if kind == "MB":
        return ctx.number(text, 0, 31) << 6
    if kind == "ME":
        return ctx.number(text, 0, 31) << 1
    if kind == "NB":
        return (ctx.number(text, 0, 32) & 31) << 11
    if kind == "SR":
        return ctx.number(text, 0, 15) << 16
    if kind == "CRM":
        return ctx.number(text, 0, 255) << 12
    if kind == "FM":
        return ctx.number(text, 0, 255) << 17
    if kind == "IMM":
        return ctx.number(text, 0, 15) << 12
    if kind in ("simm", "uimm"):
        return ctx.number(text, -0x8000, 0xFFFF) & 0xFFFF
    if kind == "d(rA)":
        disp, ra = ctx.memory(text, 16)
        return disp | (ra << 16)
    if kind == "psd(rA)":
        disp, ra = ctx.memory(text, 12)
        return disp | (ra << 16)
    if kind in ("spr", "tbr"):
        t = text.strip().lower()
        if kind == "tbr" and t in ("tbl", "tbu"):
            n = 268 if t == "tbl" else 269
        elif kind == "spr" and t in SPR_NAMES:
            n = SPR_NAMES[t]
        else:
            n = ctx.number(text, 0, 1023)
        return (((n & 31) << 5) | (n >> 5)) << 11
    if kind == "BD":
        return ctx.target(text, 16, aa)
    if kind == "LI":
        return ctx.target(text, 26, aa)
    if kind == "W15":
        return ctx.number(text, 0, 1) << 15
    if kind == "I12":
        return ctx.number(text, 0, 7) << 12
    if kind == "W10":
        return ctx.number(text, 0, 1) << 10
    if kind == "I7":
        return ctx.number(text, 0, 7) << 7
    if kind == "hc":
        return ctx.number(text, 0, 0x3FFFFFF)
    raise AsmError("sorte d'opérande inconnue : %s" % kind)


# ================================================================ extended mnemonics
BRANCH_CONDS = {"lt": (12, 0), "le": (4, 1), "eq": (12, 2), "ge": (4, 0), "gt": (12, 1), "nl": (4, 0),
                "ne": (4, 2), "ng": (4, 1), "so": (12, 3), "ns": (4, 3), "un": (12, 3), "nu": (4, 3)}
TRAP_CONDS = {"lt": 16, "le": 20, "eq": 4, "ge": 12, "gt": 8, "nl": 12, "ne": 24, "ng": 20, "llt": 2, "lle": 6,
              "lge": 5, "lgt": 1, "lnl": 5, "lng": 6, "u": 31}
COND_BRANCH = re.compile(r"^b(lt|le|eq|ge|gt|nl|ne|ng|so|ns|un|nu)(lr|ctr)?(l)?(a)?([+-])?$")
BIT_BRANCH = re.compile(r"^(bdnzt|bdnzf|bdzt|bdzf|bt|bf|bdnz|bdz)(lr|ctr)?(l)?(a)?([+-])?$")
ROTATES = {
    "slwi": ("rlwinm", lambda a, s, n: [a, s, n, "0", "31-(%s)" % n]),
    "srwi": ("rlwinm", lambda a, s, n: [a, s, "(32-(%s))&31" % n, n, "31"]),
    "clrlwi": ("rlwinm", lambda a, s, n: [a, s, "0", n, "31"]),
    "clrrwi": ("rlwinm", lambda a, s, n: [a, s, "0", "0", "31-(%s)" % n]),
    "rotlwi": ("rlwinm", lambda a, s, n: [a, s, n, "0", "31"]),
    "rotrwi": ("rlwinm", lambda a, s, n: [a, s, "(32-(%s))&31" % n, "0", "31"]),
    "rotlw": ("rlwnm", lambda a, s, b: [a, s, b, "0", "31"]),
    "extlwi": ("rlwinm", lambda a, s, n, b: [a, s, b, "0", "(%s)-1" % n]),
    "extrwi": ("rlwinm", lambda a, s, n, b: [a, s, "((%s)+(%s))&31" % (b, n), "32-(%s)" % n, "31"]),
    "inslwi": ("rlwimi", lambda a, s, n, b: [a, s, "(32-(%s))&31" % b, b, "(%s)+(%s)-1" % (b, n)]),
    "insrwi": ("rlwimi", lambda a, s, n, b: [a, s, "(32-((%s)+(%s)))&31" % (b, n), b, "(%s)+(%s)-1" % (b, n)]),
    "clrlslwi": ("rlwinm", lambda a, s, b, n: [a, s, n, "(%s)-(%s)" % (b, n), "31-(%s)" % n]),
}


def cr_field_bits(text):
    """The operand "crN" of an extended branch, as the number N (text)."""
    t = text.strip().lower().lstrip("%")
    m = re.fullmatch(r"cr([0-7])", t)
    return m.group(1) if m else "(%s)" % text


def expand(mn, ops):
    """An extended mnemonic as its base instruction: (spelling, operands), or None when `mn` is none."""
    n = len(ops)
    rc = mn.endswith(".")
    stem = mn[:-1] if rc else mn
    dot = "." if rc else ""
    if mn in ("cmp", "cmpl", "cmpi", "cmpli") and n == 3:
        return mn, [ops[0], "0", ops[1], ops[2]]
    if mn == "mftb" and n == 1:
        return "mftb", [ops[0], "268"]
    if mn in ("mftbl", "mftbu") and n == 1:
        return "mftb", [ops[0], "268" if mn == "mftbl" else "269"]
    if mn in ("cmpw", "cmplw", "cmpwi", "cmplwi") and n in (2, 3):
        base = {"cmpw": "cmp", "cmplw": "cmpl", "cmpwi": "cmpi", "cmplwi": "cmpli"}[mn]
        crf = ops[0] if n == 3 else "cr0"
        return base, [crf, "0"] + ops[-2:]
    if mn == "li" and n == 2:
        return "addi", [ops[0], "0", ops[1]]
    if mn == "lis" and n == 2:
        return "addis", [ops[0], "0", ops[1]]
    if mn == "la" and n == 2:
        t = ops[1].strip()
        at = t.rfind("(")
        if not t.endswith(")") or at < 0:
            raise AsmError("la : forme d(rA) attendue")
        return "addi", [ops[0], t[at + 1:-1], t[:at] or "0"]
    if stem == "mr" and n == 2:
        return "or" + dot, [ops[0], ops[1], ops[1]]
    if stem == "not" and n == 2:
        return "nor" + dot, [ops[0], ops[1], ops[1]]
    if mn == "nop" and n == 0:
        return "ori", ["0", "0", "0"]
    if mn in ("subi", "subis", "subic", "subic.") and n == 3:
        base = {"subi": "addi", "subis": "addis", "subic": "addic", "subic.": "addic."}[mn]
        return base, [ops[0], ops[1], "-(%s)" % ops[2]]
    m = re.fullmatch(r"(sub|subc)(o?)(\.?)", mn)
    if m and n == 3:
        return ("subf" if m.group(1) == "sub" else "subfc") + m.group(2) + m.group(3), [ops[0], ops[2], ops[1]]
    if stem in ROTATES:
        base, make = ROTATES[stem]
        if n != make.__code__.co_argcount:
            raise AsmError("%s : %d opérandes attendus" % (mn, make.__code__.co_argcount))
        return base + dot, make(*ops)
    if mn in ("crset", "crclr") and n == 1:
        return ("creqv" if mn == "crset" else "crxor"), [ops[0]] * 3
    if mn in ("crmove", "crnot") and n == 2:
        return ("cror" if mn == "crmove" else "crnor"), [ops[0], ops[1], ops[1]]
    if mn == "mtcr" and n == 1:
        return "mtcrf", ["0xff", ops[0]]
    if mn == "trap" and n == 0:
        return "tw", ["31", "0", "0"]
    if mn.startswith("tw"):
        rest = mn[2:]
        if rest.endswith("i") and rest[:-1] in TRAP_CONDS and n == 2:
            return "twi", [str(TRAP_CONDS[rest[:-1]])] + ops
        if rest in TRAP_CONDS and n == 2:
            return "tw", [str(TRAP_CONDS[rest])] + ops
    if mn in ("mtsprg", "mfsprg") and n == 2:
        if mn == "mtsprg":
            return "mtspr", ["272+(%s)" % ops[0], ops[1]]
        return "mfspr", [ops[0], "272+(%s)" % ops[1]]
    m = re.fullmatch(r"(mt|mf)([id])bat([ul])", mn)
    if m and n == 2:
        base = (528 if m.group(2) == "i" else 536) + (1 if m.group(3) == "l" else 0)
        if m.group(1) == "mt":
            return "mtspr", ["%d+2*(%s)" % (base, ops[0]), ops[1]]
        return "mfspr", [ops[0], "%d+2*(%s)" % (base, ops[1])]
    if mn[:2] in ("mt", "mf") and mn[2:] in SPR_NAMES and n == 1:
        if mn[:2] == "mt":
            return "mtspr", [str(SPR_NAMES[mn[2:]]), ops[0]]
        return "mfspr", [ops[0], str(SPR_NAMES[mn[2:]])]
    if mn in ("blr", "blrl", "bctr", "bctrl") and n == 0:
        return ("bclr" if "lr" in mn else "bcctr") + ("l" if mn.endswith("l") and mn != "bctr" and mn != "blr" else ""), ["20", "0"]
    m = COND_BRANCH.match(mn)
    if m:
        cond, reg, lk, aa, hint = m.groups()
        bo, bit = BRANCH_CONDS[cond]
        if hint:
            bo |= 3 if hint == "+" else 2
        if reg:
            if aa or n > 1:
                raise AsmError("%s : forme incomprise" % mn)
            crf = cr_field_bits(ops[0]) if n == 1 else "0"
            return ("bclr" if reg == "lr" else "bcctr") + (lk or ""), [str(bo), "4*%s+%d" % (crf, bit)]
        if n not in (1, 2):
            raise AsmError("%s : 1 ou 2 opérandes attendus" % mn)
        crf = cr_field_bits(ops[0]) if n == 2 else "0"
        return "bc" + (lk or "") + (aa or ""), [str(bo), "4*%s+%d" % (crf, bit), ops[-1]]
    m = BIT_BRANCH.match(mn)
    if m:
        kind, reg, lk, aa, hint = m.groups()
        bo = {"bdnzt": 8, "bdnzf": 0, "bdzt": 10, "bdzf": 2, "bt": 12, "bf": 4, "bdnz": 16, "bdz": 18}[kind]
        if hint:
            if kind in ("bt", "bf"):
                bo |= 3 if hint == "+" else 2
            elif kind in ("bdnz", "bdz"):
                bo |= 9 if hint == "+" else 8
            else:
                raise AsmError("%s : pas d'indice pour cette forme" % mn)
        if reg == "ctr" and kind not in ("bt", "bf"):
            raise AsmError("%s : bcctr ne décompte pas CTR" % mn)
        with_bit = kind not in ("bdnz", "bdz")
        if reg:
            if aa or n != (1 if with_bit else 0):
                raise AsmError("%s : forme incomprise" % mn)
            return ("bclr" if reg == "lr" else "bcctr") + (lk or ""), [str(bo), ops[0] if with_bit else "0"]
        if n != (2 if with_bit else 1):
            raise AsmError("%s : %d opérandes attendus" % (mn, 2 if with_bit else 1))
        return "bc" + (lk or "") + (aa or ""), [str(bo), ops[0] if with_bit else "0", ops[-1]]
    return None


def encode_line(text, ctx):
    """One instruction (mnemonic and operands) as its word."""
    parts = text.strip().split(None, 1)
    if not parts:
        raise AsmError("instruction vide")
    mn = parts[0].lower()
    ops = split_top(parts[1]) if len(parts) > 1 else []
    for _ in range(3):
        if mn in SPELLINGS and not (mn in ("cmp", "cmpl", "cmpi", "cmpli") and len(ops) == 3) \
                and not (mn == "mftb" and len(ops) == 1):
            break
        got = expand(mn, ops)
        if got is None:
            raise AsmError("instruction inconnue : %s" % mn)
        mn, ops = got
    if mn not in SPELLINGS:
        raise AsmError("instruction inconnue : %s" % mn)
    entry, rc, oe, lk, aa = SPELLINGS[mn]
    if len(ops) != len(entry.operands):
        raise AsmError("%s : %d opérandes attendus, %d donnés" % (mn, len(entry.operands), len(ops)))
    word = entry.word | (1 if rc or lk else 0) | (0x400 if oe else 0) | (2 if aa else 0)
    for kind, text_op in zip(entry.operands, ops):
        word |= operand_bits(kind, text_op, ctx, aa)
    return word & 0xFFFFFFFF


def encode(text, address=0, symbols=None):
    """One instruction's word, assembled at `address`."""
    try:
        return encode_line(text, Ctx(dict(symbols or {}), address))
    except Undefined as e:
        raise AsmError("ligne 1 : symbole inconnu %s : %s" % (e, text)) from None
    except AsmError as e:
        raise AsmError("ligne 1 : %s : %s" % (e, text)) from None


# ================================================================ the disassembler
def _field(word, kind):
    if kind in ("rD", "rS", "frD", "frS", "crbD", "BO", "TO"):
        return (word >> 21) & 31
    if kind in ("rA", "frA", "crbA", "BI"):
        return (word >> 16) & 31
    if kind in ("rB", "frB", "crbB", "SH", "NB"):
        return (word >> 11) & 31
    if kind == "frC":
        return (word >> 6) & 31
    if kind == "crfD":
        return (word >> 23) & 7
    if kind == "crfS":
        return (word >> 18) & 7
    if kind == "L":
        return (word >> 21) & 1
    if kind == "MB":
        return (word >> 6) & 31
    if kind == "ME":
        return (word >> 1) & 31
    if kind == "SR":
        return (word >> 16) & 15
    if kind == "CRM":
        return (word >> 12) & 255
    if kind == "FM":
        return (word >> 17) & 255
    if kind == "IMM":
        return (word >> 12) & 15
    if kind in ("spr", "tbr"):
        f = (word >> 11) & 0x3FF
        return ((f & 31) << 5) | (f >> 5)
    if kind == "W15":
        return (word >> 15) & 1
    if kind == "I12":
        return (word >> 12) & 7
    if kind == "W10":
        return (word >> 10) & 1
    if kind == "I7":
        return (word >> 7) & 7
    if kind == "hc":
        return word & 0x3FFFFFF
    raise KeyError(kind)


def _signed(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


def _show(kind, word, address, aa):
    if kind in ("rD", "rS", "rA", "rB"):
        return "r%d" % _field(word, kind)
    if kind in ("frD", "frS", "frA", "frB", "frC"):
        return "f%d" % _field(word, kind)
    if kind in ("crfD", "crfS"):
        return "cr%d" % _field(word, kind)
    if kind == "simm":
        return "%d" % _signed(word & 0xFFFF, 16)
    if kind == "uimm":
        return "0x%X" % (word & 0xFFFF)
    if kind == "d(rA)":
        return "%d(r%d)" % (_signed(word & 0xFFFF, 16), (word >> 16) & 31)
    if kind == "psd(rA)":
        return "%d(r%d)" % (_signed(word & 0xFFF, 12), (word >> 16) & 31)
    if kind == "BD":
        disp = _signed(word & 0xFFFC, 16)
        return "0x%X" % ((disp if aa else address + disp) & 0xFFFFFFFF)
    if kind == "LI":
        disp = _signed(word & 0x3FFFFFC, 26)
        return "0x%X" % ((disp if aa else address + disp) & 0xFFFFFFFF)
    if kind in ("CRM", "FM"):
        return "0x%X" % _field(word, kind)
    return "%d" % _field(word, kind)


def _base_text(entry, word, address):
    rc = bool(word & 1) and "rc" in entry.flags
    lk = bool(word & 1) and "lk" in entry.flags
    oe = bool(word & 0x400) and "oe" in entry.flags
    aa = bool(word & 2) and "aa" in entry.flags
    name = entry.name + ("o" if oe else "") + ("." if rc else "") + ("l" if lk else "") + ("a" if aa else "")
    ops = [_show(k, word, address, aa) for k in entry.operands]
    return name, ops, (rc, lk, aa)


SIMPLE_BRANCH = {(12, 0): "lt", (12, 1): "gt", (12, 2): "eq", (12, 3): "so", (4, 0): "ge", (4, 1): "le",
                 (4, 2): "ne", (4, 3): "ns"}
SPR_SHORT = {1: "xer", 8: "lr", 9: "ctr"}


def _simplified(entry, word, address):
    """The usual extended mnemonic for a few words (each gives back the same word)."""
    name, ops, (rc, lk, aa) = _base_text(entry, word, address)
    n = entry.name
    if n == "addi" and ((word >> 16) & 31) == 0:
        return "li %s, %s" % (ops[0], ops[2])
    if n == "addis" and ((word >> 16) & 31) == 0:
        return "lis %s, 0x%X" % (ops[0], word & 0xFFFF)
    if n == "or" and ((word >> 21) & 31) == ((word >> 11) & 31):
        return "mr%s %s, %s" % ("." if rc else "", ops[0], ops[1])
    if n == "ori" and word == 0x60000000:
        return "nop"
    if n == "tw" and word == 0x7FE00008:
        return "trap"
    if n in ("bclr", "bcctr") and ((word >> 16) & 0x3FF) == (20 << 5):
        return ("blr" if n == "bclr" else "bctr") + ("l" if lk else "")
    if n == "mfspr" and _field(word, "spr") in SPR_SHORT:
        return "mf%s %s" % (SPR_SHORT[_field(word, "spr")], ops[0])
    if n == "mtspr" and _field(word, "spr") in SPR_SHORT:
        return "mt%s %s" % (SPR_SHORT[_field(word, "spr")], ops[1])
    if n in ("cmp", "cmpl", "cmpi", "cmpli") and not word & (1 << 21):
        short = {"cmp": "cmpw", "cmpl": "cmplw", "cmpi": "cmpwi", "cmpli": "cmplwi"}[n]
        return "%s %s, %s, %s" % (short, ops[0], ops[2], ops[3])
    if n in ("bc", "bclr", "bcctr"):
        bo, bi = (word >> 21) & 31, (word >> 16) & 31
        hint = ""
        base = bo
        if bo in (15, 7, 14, 6):
            hint = "+" if bo & 1 else "-"
            base = bo & ~3
        cond = SIMPLE_BRANCH.get((base, bi & 3))
        if cond and (n != "bclr" and n != "bcctr" or not word & 0x1800):
            crf = "cr%d, " % (bi >> 2) if bi >> 2 else ""
            if n == "bc":
                return "b%s%s%s%s %s%s" % (cond, "l" if lk else "", "a" if aa else "", hint, crf, ops[2])
            return ("b%s%s%s%s %s" % (cond, "lr" if n == "bclr" else "ctr", "l" if lk else "", hint, crf.rstrip(", "))).rstrip()
        dec = {16: "bdnz", 18: "bdz", 25: "bdnz+", 24: "bdnz-", 27: "bdz+", 26: "bdz-"}.get(bo)
        if n == "bc" and dec and bi == 0:
            stem, sign = dec[:-1] if dec[-1] in "+-" else dec, dec[-1] if dec[-1] in "+-" else ""
            return "%s%s%s%s %s" % (stem, "l" if lk else "", "a" if aa else "", sign, ops[2])
    return None


def disassemble(word, address=0):
    """The text of one word (".long 0x..." when it is no instruction this assembler knows)."""
    word &= 0xFFFFFFFF
    for entry in BY_OPCODE.get(word >> 26, ()):
        if word & entry.mask == entry.word:
            short = _simplified(entry, word, address)
            if short is not None:
                return short
            name, ops, _ = _base_text(entry, word, address)
            return (name + " " + ", ".join(ops)) if ops else name
    return ".long 0x%08X" % word


# ================================================================ the assembler
LABEL = re.compile(r"\s*([A-Za-z_.$][\w.$]*)\s*:")


def strip_comment(line):
    out, quote = "", False
    for i, ch in enumerate(line):
        if ch == '"' and (i == 0 or line[i - 1] != "\\"):
            quote = not quote
        if not quote and ch in "#;":
            break
        out += ch
    return out


def parse_string(text):
    t = text.strip()
    if len(t) < 2 or t[0] != '"' or t[-1] != '"':
        raise AsmError("chaîne entre guillemets attendue : %r" % text)
    body, out, i = t[1:-1], bytearray(), 0
    while i < len(body):
        ch = body[i]
        if ch == "\\" and i + 1 < len(body):
            nxt = body[i + 1]
            if nxt == "x":
                out.append(int(body[i + 2:i + 4], 16))
                i += 4
                continue
            out.append({"n": 10, "t": 9, "r": 13, "0": 0, "\\": 92, '"': 34}.get(nxt, ord(nxt)))
            i += 2
            continue
        out += ch.encode("latin-1")
        i += 1
    return bytes(out)


def assemble(source, origin=0x80003100, symbols=None):
    """`source` assembled from `origin`: a Program (its bytes, its symbols, its entry)."""
    given = dict(symbols or {})
    lines = []
    for number, raw in enumerate(source.splitlines(), 1):
        text = strip_comment(raw)
        labels = []
        while True:
            m = LABEL.match(text)
            if not m:
                break
            labels.append(m.group(1))
            text = text[m.end():]
        text = text.strip()
        lines.append((number, raw, labels, text))
    table = dict(given)
    defined = {}

    def fail(number, raw, message):
        raise AsmError("ligne %d : %s : %s" % (number, message, raw.strip()))

    def run_pass(emit):
        pc = origin
        out = bytearray()
        for number, raw, labels, text in lines:
            try:
                for name in labels:
                    if not emit:
                        if name in defined or name in given:
                            raise AsmError("étiquette en double : %s" % name)
                        defined[name] = pc
                        table[name] = pc
                if not text:
                    continue
                word, _, rest = text.partition(" ")
                word = word.split("\t")[0]
                rest = text[len(word):].strip()
                low = word.lower()
                ctx = Ctx(table, pc)
                if low.startswith("."):
                    pc, out = directive(low, rest, ctx, pc, out, emit, table, defined)
                    continue
                if pc & 3:
                    raise AsmError("instruction à une adresse non alignée (0x%X)" % pc)
                if emit:
                    out += struct.pack(">I", encode_line(text, ctx))
                pc += 4
            except Undefined as e:
                fail(number, raw, "symbole inconnu %s" % e)
            except AsmError as e:
                fail(number, raw, str(e))
        return out

    run_pass(False)
    code = run_pass(True)
    all_symbols = dict(given)
    all_symbols.update(defined)
    entry = defined.get("_start", defined.get("start", origin))
    return Program(origin, code, all_symbols, entry)


def directive(name, rest, ctx, pc, out, emit, table, defined):
    """One directive at `pc`: the new pc and the bytes (written only when `emit`)."""
    ops = split_top(rest) if rest else []
    if name in (".globl", ".global", ".text"):
        return pc, out
    if name in (".equ", ".set"):
        if len(ops) != 2:
            raise AsmError("%s nom, valeur" % name)
        try:
            v = ctx.value(ops[1])
        except Undefined:
            if emit:
                raise
            return pc, out
        table[ops[0]] = v
        defined[ops[0]] = v
        return pc, out
    if name in (".long", ".short", ".byte"):
        size = {".long": 4, ".short": 2, ".byte": 1}[name]
        if emit:
            for o in ops:
                v = ctx.value(o)
                if not -(1 << (8 * size - 1)) <= v < (1 << (8 * size)):
                    raise AsmError("valeur trop grande pour %s : %r" % (name, o))
                out += (v & ((1 << (8 * size)) - 1)).to_bytes(size, "big")
        return pc + size * len(ops), out
    if name in (".float", ".double"):
        fmt = ">f" if name == ".float" else ">d"
        if emit:
            for o in ops:
                try:
                    v = float(o)
                except ValueError:
                    v = float(ctx.value(o))
                out += struct.pack(fmt, v)
        return pc + struct.calcsize(fmt) * len(ops), out
    if name in (".ascii", ".asciz"):
        data = b"".join(parse_string(o) + (b"\0" if name == ".asciz" else b"") for o in ops)
        if emit:
            out += data
        return pc + len(data), out
    if name in (".space", ".align", ".org"):
        if len(ops) != 1:
            raise AsmError("%s : une valeur attendue" % name)
        v = ctx.value(ops[0])
        if name == ".space":
            if v < 0:
                raise AsmError(".space négatif")
            n = v
        elif name == ".align":
            if v <= 0 or v & (v - 1):
                raise AsmError(".align : une puissance de deux attendue")
            n = (-pc) % v
        else:
            if v < pc:
                raise AsmError(".org en arrière (0x%X < 0x%X)" % (v, pc))
            n = v - pc
        if emit:
            out += bytes(n)
        return pc + n, out
    raise AsmError("directive inconnue : %s" % name)


# ================================================================ C for the Gekko
CC_FLAGS = ["--target=powerpc-none-elf", "-mcpu=750", "-mhard-float", "-O2", "-ffreestanding", "-fno-builtin",
            "-nostdinc", "-fno-pic", "-fno-pie", "-mno-altivec"]


def _run(command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(" ".join(str(c) for c in command[:4]) + " ...\n" + r.stdout + r.stderr)
    return r


def linker_script(origin, stack):
    """The script for one program: its sections from `origin`, small data, the BSS, and with crt0 its stack."""
    tail = "    . = ALIGN(16);\n    . += 0x10000;\n    _stack_top = .;\n" if stack else ""
    return """/* GC.XOA (GPL-2.0): a trial program for the Gekko, from 0x%08X (essais/ppc.py, cc). */
SECTIONS
{
  . = 0x%08X;
  .text : { *(.text.crt0) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.*) }
  .sdata2 : { _SDA2_BASE_ = . + 0x8000; *(.sdata2 .sdata2.*) *(.sbss2 .sbss2.*) }
  .data : { *(.data .data.*) }
  .sdata : { _SDA_BASE_ = . + 0x8000; *(.sdata .sdata.*) }
  .sbss : { . = ALIGN(4); __bss_start = .; *(.sbss .sbss.*) }
  .bss : {
    *(.bss .bss.*) *(COMMON)
    . = ALIGN(32);
    __bss_end = .;
%s  }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu.attributes) *(.PPC.EMB.apuinfo) }
}
""" % (origin, origin, tail)


def read_elf(data, origin):
    """A linked ELF (32-bit, big-endian) as one image from `origin` (its PT_LOAD segments, the BSS as zeros) and
    its symbols."""
    if data[:6] != b"\x7fELF\x01\x02":
        raise ValueError("pas un ELF 32 bits poids fort d'abord")
    phoff, shoff = struct.unpack_from(">II", data, 28)
    phentsize, phnum, shentsize, shnum = struct.unpack_from(">HHHH", data, 42)
    pieces = []
    for i in range(phnum):
        kind, offset, vaddr, _, filesz, memsz = struct.unpack_from(">IIIIII", data, phoff + i * phentsize)
        if kind == 1 and memsz:
            pieces.append((vaddr, data[offset:offset + filesz] + bytes(memsz - filesz)))
    end = max((a + len(p) for a, p in pieces), default=origin)
    image = bytearray(max(0, end - origin))
    for address, piece in pieces:
        if address < origin:
            piece = piece[origin - address:]
            address = origin
        image[address - origin:address - origin + len(piece)] = piece
    symbols = {}
    for i in range(shnum):
        _, kind, _, _, offset, size, link, _, _, entsize = struct.unpack_from(">IIIIIIIIII", data, shoff + i * shentsize)
        if kind != 2 or not entsize:
            continue
        str_offset = struct.unpack_from(">I", data, shoff + link * shentsize + 16)[0]
        for k in range(size // entsize):
            st_name, value, _, info, _, shndx = struct.unpack_from(">IIIBBH", data, offset + k * entsize)
            if not st_name or shndx == 0 or (info & 15) in (3, 4):
                continue
            end_name = data.index(b"\0", str_offset + st_name)
            symbols[data[str_offset + st_name:end_name].decode()] = value
    return bytes(image), symbols


def cc(sources, origin=0x80003100, flags=(), crt0=True):
    """C and assembly built for the Gekko and linked from `origin`: a Program (entry: _start)."""
    sources = [Path(s) for s in sources]
    if crt0:
        sources = [PROGRAMMES / "crt0.S"] + sources
    work = BUILD / "cc" / ("%s_%08x" % (sources[-1].stem, origin))
    work.mkdir(parents=True, exist_ok=True)
    objects = []
    for i, source in enumerate(sources):
        obj = work / ("%02d_%s.o" % (i, source.stem))
        _run([ZIG, "clang", *CC_FLAGS, *flags, "-c", str(source), "-o", str(obj)])
        objects.append(str(obj))
    script = work / "programme.ld"
    script.write_text(linker_script(origin, crt0), encoding="utf-8")
    elf = work / "programme.elf"
    _run([ZIG, "ld.lld", "-m", "elf32ppc", "--build-id=none", "-T", str(script), *objects, "-o", str(elf)])
    image, symbols = read_elf(elf.read_bytes(), origin)
    return Program(origin, image, symbols, symbols.get("_start", origin))


# ================================================================ .dol, apploader, disc
def dol(sections, entry, bss=(0, 0)):
    """A .dol: `sections` [(address, bytes, is_text)] (7 text and 11 data at most), their file offsets from 0x100
    aligned to 32, the BSS (address, size) and the entry, as YAGCD chapter 14 lays the header out."""
    texts = [s for s in sections if s[2]]
    datas = [s for s in sections if not s[2]]
    if len(texts) > 7 or len(datas) > 11:
        raise ValueError("7 sections de code et 11 de données au plus")
    header = bytearray(0x100)
    body = bytearray()
    offset = 0x100
    for slots, (offsets, addresses, sizes) in ((texts, (0x00, 0x48, 0x90)), (datas, (0x1C, 0x64, 0xAC))):
        for i, (address, data, _) in enumerate(slots):
            offset = (offset + 31) & ~31
            struct.pack_into(">I", header, offsets + 4 * i, offset)
            struct.pack_into(">I", header, addresses + 4 * i, address & 0xFFFFFFFF)
            struct.pack_into(">I", header, sizes + 4 * i, len(data))
            need = offset - 0x100 + len(data)
            if len(body) < need:
                body += bytes(need - len(body))
            body[offset - 0x100:offset - 0x100 + len(data)] = data
            offset += len(data)
    struct.pack_into(">III", header, 0xD8, bss[0] & 0xFFFFFFFF, bss[1], entry & 0xFFFFFFFF)
    return bytes(header + body)


def program_dol(program, entry=None):
    """A Program as a .dol: one text section holding its whole image (padded to 32 bytes)."""
    image = program.code + bytes((-len(program.code)) % 32)
    return dol([(program.origin, image, True)], program.entry if entry is None else entry)


def dol_sections(data):
    """A .dol's header read back: ([(kind 'text' or 'data', offset, address, size)] of its sections in use, in
    the header's order), (bss_address, bss_size), entry."""
    if len(data) < 0x100:
        raise ValueError("en-tête .dol trop court")
    out = []
    for kind, count, offsets, addresses, sizes in (("text", 7, 0x00, 0x48, 0x90), ("data", 11, 0x1C, 0x64, 0xAC)):
        for i in range(count):
            offset, = struct.unpack_from(">I", data, offsets + 4 * i)
            address, = struct.unpack_from(">I", data, addresses + 4 * i)
            size, = struct.unpack_from(">I", data, sizes + 4 * i)
            if size:
                out.append((kind, offset, address, size))
    bss_address, bss_size, entry = struct.unpack_from(">III", data, 0xD8)
    return out, (bss_address, bss_size), entry


APPLOADER_DATE = b"2026/12/18"


def apploader(program):
    """An apploader as a disc holds it at 0x2440: a 0x20-byte header (its date, its entry: the symbol
    apploader_entry, its size rounded up to 32, a trailer of 0), then its code (built at 0x81200000)."""
    code = program.code + bytes((-len(program.code)) % 32)
    entry = program.symbols.get("apploader_entry", program.entry)
    return APPLOADER_DATE.ljust(16, b"\0") + struct.pack(">IIII", entry, len(code), 0, 0) + code


def default_apploader():
    """Our own apploader (essais/programmes/apploader.c), built at 0x81200000 without crt0."""
    program = cc([PROGRAMMES / "apploader.c"], origin=0x81200000, crt0=False,
                 flags=("-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"))
    return apploader(program)


def _align(n, a):
    return (n + a - 1) // a * a


def disc(dol_bytes, apploader_bytes=None, game_code=b"GZZE", maker=b"01", disc_number=0, version=0,
         name=b"DISQUE D ESSAI", country=1, files=(), fst_max=None, size=None, magic=0xC2339F3D):
    """A GameCube disc image: its header (code, maker, number, version, the magic at 0x1C, the name at 0x20, the
    .dol, the file table and its sizes at 0x420), bi2.bin at 0x440 (memory size, country), the apploader at
    0x2440, the .dol at the next multiple of 0x8000, the file table 32 bytes after it (root, one entry a file,
    the names), the files at multiples of 0x8000; zeros up to `size` (else a multiple of 2048).
    `files`: [(name, bytes)]."""
    if apploader_bytes is None:
        apploader_bytes = default_apploader()
    if isinstance(name, str):
        name = name.encode("latin-1")
    head = bytearray(0x440)
    head[0:4] = bytes(game_code)[:4].ljust(4, b"\0")
    head[4:6] = bytes(maker)[:2].ljust(2, b"\0")
    head[6] = disc_number & 255
    head[7] = version & 255
    struct.pack_into(">I", head, 0x1C, magic & 0xFFFFFFFF)
    head[0x20:0x20 + min(len(name), 0x3DF)] = name[:0x3DF]
    bi2 = bytearray(0x2000)
    struct.pack_into(">I", bi2, 0x04, 0x01800000)
    struct.pack_into(">I", bi2, 0x18, country)
    dol_at = _align(0x2440 + len(apploader_bytes), 0x8000)
    fst_at = _align(dol_at + len(dol_bytes), 32)
    names = bytearray()
    entries = []
    for file_name, _ in files:
        if isinstance(file_name, str):
            file_name = file_name.encode("latin-1")
        entries.append(len(names))
        names += file_name + b"\0"
    fst_size = 12 * (1 + len(files)) + len(names)
    at = _align(fst_at + fst_size, 0x8000)
    fst = bytearray(struct.pack(">III", 1 << 24, 0, 1 + len(files)))
    places = []
    for (file_name, data), name_offset in zip(files, entries):
        places.append(at)
        fst += struct.pack(">III", name_offset & 0xFFFFFF, at, len(data))
        at = _align(at + len(data), 0x8000)
    fst += names
    struct.pack_into(">IIII", head, 0x420, dol_at, fst_at, fst_size, fst_size if fst_max is None else fst_max)
    end = max(fst_at + fst_size, *(p + len(d) for p, (_, d) in zip(places, files))) if files else fst_at + fst_size
    total = size if size is not None else _align(end, 2048)
    image = bytearray(max(total, end))
    image[0:0x440] = head
    image[0x440:0x2440] = bi2
    image[0x2440:0x2440 + len(apploader_bytes)] = apploader_bytes
    image[dol_at:dol_at + len(dol_bytes)] = dol_bytes
    image[fst_at:fst_at + fst_size] = fst
    for place, (_, data) in zip(places, files):
        image[place:place + len(data)] = data
    return bytes(image[:total]) if size is not None else bytes(image)


if __name__ == "__main__":
    # python ppc.py FILE.S [origin]: the listing of a file of this assembler.
    if len(sys.argv) > 1:
        org = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0x80003100
        prog = assemble(Path(sys.argv[1]).read_text(encoding="utf-8"), org)
        for at in range(0, prog.size - prog.size % 4, 4):
            w = prog.word(prog.origin + at)
            print("%08X  %08X  %s" % (prog.origin + at, w, disassemble(w, prog.origin + at)))
