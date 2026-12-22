"""GC.XOA (GPL-2.0): the trials of the bench and the program (essais/ppc.py, essais/banc.py, the programs of
essais/programmes, GC.XOA). Results in French (bon / FAUX : ...).

  a) the assembler against LLVM's (Zig's clang, powerpc-none-elf, -mcpu=750): every spelling ppc.py knows
     (base instructions with their . o l a forms, and the extended mnemonics), several operand sets each, put in
     one file for each; the words LLVM writes (.text of its object) must be ppc.py's. What LLVM does not know is
     said, not counted. mftb and mftbu are compared with -mcpu=601: for the 750 LLVM writes mfspr 268/269
     (another instruction, 31/339) where the 750's manual has mftb (31/371).
  b) the Gekko's own instructions (ps_*, psq_*, dcbz_l, hostcall) against words computed here from their
     documented fields, and the .long words of essais/programmes/paires.S against encode() of their text;
  c) disassemble(encode(x)) gives x's word back, for every instruction of a) and b) and for 100 000 random words
     that disassemble() takes for an instruction; the assembler's directives, expressions and errors;
  d) dol() and dol_sections() back and forth; program_dol; apploader(); disc()'s layout (magic, offsets, bi2, the
     apploader, the file table and the files);
  e) the demonstration (build/DEMO.DOL) on the bench, booted by m_boot_dol, 120 fields: its results, its picture
     (build/demo.png: the bars, the square, the square moved by the stick), its sound (build/demo.wav, 440 Hz),
     the speed on this PC;
  f) the same demonstration on a disc made by disc() (our apploader), booted by m_boot_disc;
  g) essais/construire.py: GC.XOA built (its size), and with --simulateur the kit's simulator's last picture.
e) to g) need the other parts (src/gekko.c, mem.c, hw.c, vi.c, boot.c); without them they say so.
Usage: python essais/essai_banc.py [a b c d e f g] [--simulateur]"""
import ctypes
import random
import re
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import ppc  # noqa: E402

BUILD = ROOT / "build"
WORK = BUILD / "essai_banc"
WORK.mkdir(parents=True, exist_ok=True)
NEEDED = ("gekko.c", "mem.c", "hw.c", "vi.c", "boot.c")
ok = True
failed = []                             # the names of the checks found wrong


def check(name, good, detail=""):
    global ok
    ok &= bool(good)
    if not good:
        failed.append(name)
    print("%-58s %s" % (name, "bon" if good else "FAUX : " + str(detail)))
    return bool(good)


# ================================================================ a) the assembler against LLVM
class Op:
    """One operand, as ppc.py writes it and as LLVM's assembler wants it."""

    def __init__(self, mine, llvm=None):
        self.mine = mine
        self.llvm = mine if llvm is None else llvm


def R(n):
    return Op("r%d" % n, "%%r%d" % n)


def F(n):
    return Op("f%d" % n, "%%f%d" % n)


def CRF(n):
    return Op("cr%d" % n, "%%cr%d" % n)


def N(v):
    return Op(str(v))


def M(d, r):
    return Op("%d(r%d)" % (d, r), "%d(%%r%d)" % (d, r))


GPRS = [(3, 4, 5), (31, 0, 17), (1, 30, 2), (12, 13, 29)]
VALUES = {
    "simm": [0, -1, 32767, -32768, 100], "uimm": [0, 0xFFFF, 0x1234, 0x8000], "BO": [12, 4, 20, 16],
    "TO": [4, 31, 12, 24], "L": [0], "SH": [5, 0, 31, 17], "MB": [0, 17, 31, 6], "ME": [31, 0, 17, 9],
    "NB": [0, 4, 31, 8], "SR": [0, 15, 7, 3], "CRM": [0x81, 0xFF, 0x01, 0x40], "FM": [0xFF, 0x01, 0x80, 0x3C],
    "IMM": [0, 15, 5, 9], "crb": [0, 31, 6, 17], "spr": [8, 9, 272, 912, 1008, 528, 920, 26],
    "tbr": [268, 269], "crf": [0, 7, 3, 5],
}
TARGETS = {False: [".+8", ".-32", ".+0x7FFC", ".-0x8000"], True: ["0x100", "0x7FFC", "0", "0x2000"]}
LONG_TARGETS = {False: [".+16", ".-0x100", ".+0x1FFFFFC", ".-0x2000000"], True: ["0x100", "0x1FFFFFC", "0", "0x40"]}
GEKKO = ("ps_", "psq_", "dcbz_l", "hostcall")


def base_cases(spelling, entry, aa, k):
    """Operand set k (0, 1, 2) for one spelling of a base instruction."""
    ops = []
    regs = GPRS[k % len(GPRS)]
    gi = 0
    for kind in entry.operands:
        if kind in ("rD", "rS", "rA", "rB"):
            ops.append(R(regs[gi % 3]))
            gi += 1
        elif kind in ("frD", "frS", "frA", "frB", "frC"):
            ops.append(F((regs[gi % 3] + 2 * k) % 32))
            gi += 1
        elif kind in ("crfD", "crfS"):
            ops.append(CRF(VALUES["crf"][(k + gi) % 4]))
            gi += 1
        elif kind in ("crbD", "crbA", "crbB", "BI"):
            ops.append(N(VALUES["crb"][(k + gi) % 4]))
            gi += 1
        elif kind == "d(rA)":
            ops.append(M([0, -4, 32767, -32768][k % 4], regs[1]))
        elif kind == "BD":
            ops.append(N(TARGETS[aa][k % 4]))
        elif kind == "LI":
            ops.append(N(LONG_TARGETS[aa][k % 4]))
        else:
            ops.append(N(VALUES[kind][k % len(VALUES[kind])]))
    return ops


def extended_cases():
    """The extended mnemonics, with their operands."""
    cases = []
    r3, r4, r5 = R(3), R(4), R(5)
    cases += [("li", [r3, N(-1)]), ("li", [R(31), N(32767)]), ("lis", [r3, N(0x8000)]), ("lis", [r4, N(-2)]),
              ("la", [r3, M(8, 1)]), ("la", [r5, M(-16, 31)]), ("nop", []), ("trap", []), ("blr", []),
              ("blrl", []), ("bctr", []), ("bctrl", []), ("mtcr", [r3]), ("crset", [N(5)]), ("crclr", [N(31)]),
              ("crmove", [N(4), N(9)]), ("crnot", [N(0), N(30)]), ("mftb", [r3]), ("mftbl", [r4]), ("mftbu", [R(31)]),
              ("mftb", [r5, N(269)])]
    for dot in ("", "."):
        cases += [("mr" + dot, [r3, r4]), ("not" + dot, [r3, R(30)]),
                  ("slwi" + dot, [r3, r4, N(5)]), ("srwi" + dot, [r3, r4, N(31)]), ("clrlwi" + dot, [r3, r4, N(16)]),
                  ("clrrwi" + dot, [r3, r4, N(3)]), ("rotlwi" + dot, [r3, r4, N(7)]), ("rotrwi" + dot, [r3, r4, N(9)]),
                  ("rotlw" + dot, [r3, r4, r5]), ("extlwi" + dot, [r3, r4, N(8), N(4)]),
                  ("extrwi" + dot, [r3, r4, N(8), N(16)]), ("inslwi" + dot, [r3, r4, N(8), N(8)]),
                  ("insrwi" + dot, [r3, r4, N(4), N(12)]), ("clrlslwi" + dot, [r3, r4, N(20), N(4)])]
    for o in ("", "o"):
        for dot in ("", "."):
            cases += [("sub" + o + dot, [r3, r4, r5]), ("subc" + o + dot, [R(31), R(0), R(17)])]
    cases += [("subi", [r3, r4, N(5)]), ("subis", [r3, r4, N(-3)]), ("subic", [r3, r4, N(100)]),
              ("subic.", [r3, r4, N(1)])]
    cases += [("cmpw", [r3, r4]), ("cmpw", [CRF(3), r3, r4]), ("cmplw", [CRF(7), R(31), R(0)]),
              ("cmpwi", [r3, N(-5)]), ("cmpwi", [CRF(2), r3, N(32767)]), ("cmplwi", [r4, N(0xFFFF)]),
              ("cmplwi", [CRF(6), r5, N(9)])]
    for cond in ppc.TRAP_CONDS:
        cases += [("tw" + cond, [r3, r4]), ("tw" + cond + "i", [r5, N(-7)])]
    cases += [("mtsprg", [N(1), r3]), ("mfsprg", [r3, N(3)])]
    for kind in ("i", "d"):
        for half in ("u", "l"):
            cases += [("mt%sbat%s" % (kind, half), [N(2), r3]), ("mf%sbat%s" % (kind, half), [r4, N(3)])]
    for name in ppc.SPR_NAMES:
        cases += [("mt" + name, [r3]), ("mf" + name, [r4])]
    for cond in ppc.BRANCH_CONDS:
        for lk in ("", "l"):
            for hint in ("", "+", "-"):
                cases += [("b" + cond + lk + hint, [N(".+16")]), ("b" + cond + lk + hint, [CRF(5), N(".-64")]),
                          ("b" + cond + lk + "a" + hint, [N("0x400")]),
                          ("b" + cond + "lr" + lk + hint, []), ("b" + cond + "lr" + lk + hint, [CRF(2)]),
                          ("b" + cond + "ctr" + lk + hint, []), ("b" + cond + "ctr" + lk + hint, [CRF(7)])]
    for name in ("bdnz", "bdz"):
        for lk in ("", "l"):
            for hint in ("", "+", "-"):
                cases += [(name + lk + hint, [N(".+12")]), (name + lk + "a" + hint, [N("0x300")]),
                          (name + "lr" + lk + hint, [])]
    for name in ("bdnzt", "bdnzf", "bdzt", "bdzf"):
        for lk in ("", "l"):
            cases += [(name + lk, [N(6), N(".+20")]), (name + lk + "a", [N(31), N("0x500")]),
                      (name + "lr" + lk, [N(9)])]
    for name in ("bt", "bf"):
        for lk in ("", "l"):
            for hint in ("", "+", "-"):
                cases += [(name + lk + hint, [N(10), N(".-8")]), (name + lk + "a" + hint, [N(3), N("0x600")]),
                          (name + "lr" + lk + hint, [N(14)]), (name + "ctr" + lk + hint, [N(25)])]
    return cases


def all_cases():
    """[(mnemonic, [Op])] for every spelling of a), three operand sets for the base ones."""
    cases = []
    for spelling, (entry, rc, oe, lk, aa) in ppc.SPELLINGS.items():
        if spelling.startswith(GEKKO):
            continue
        for k in range(3):
            cases.append((spelling, base_cases(spelling, entry, aa, k)))
    return cases + extended_cases()


def text(case, llvm):
    name, ops = case
    return (name + " " + ", ".join(o.llvm if llvm else o.mine for o in ops)).strip()


def elf_text_words(data):
    """The words of the .text section of an object file (ELF32, big-endian)."""
    shoff, = struct.unpack_from(">I", data, 32)
    shentsize, shnum, shstrndx = struct.unpack_from(">HHH", data, 46)
    sections = [struct.unpack_from(">IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    names = sections[shstrndx][4]
    for s in sections:
        name = data[names + s[0]:data.index(b"\0", names + s[0])]
        if name == b".text":
            return list(struct.unpack_from(">%dI" % (s[5] // 4), data, s[4]))
    return []


def llvm_words(lines, cpu, stem):
    """LLVM's words for `lines` (one instruction a line): (words, the numbers of the lines it refused, why)."""
    source = WORK / (stem + ".s")
    obj = WORK / (stem + ".o")
    source.write_text("".join("    %s\n" % line for line in lines), encoding="utf-8")
    r = subprocess.run([ppc.ZIG, "clang", "--target=powerpc-none-elf", "-mcpu=" + cpu, "-c", str(source), "-o",
                        str(obj)], capture_output=True, text=True)
    refused = {}
    for m in re.finditer(r":(\d+):\d+: error: ([^\n]*)", r.stderr):
        refused.setdefault(int(m.group(1)) - 1, m.group(2))
    if r.returncode:
        return None, refused
    return elf_text_words(obj.read_bytes()), refused


def part_a():
    print("a) l'assembleur contre celui de LLVM (zig clang, powerpc-none-elf, -mcpu=750)")
    cases = all_cases()
    tb = ("mftb", "mftbl", "mftbu")
    groups = {"750": [c for c in cases if c[0] not in tb], "601": [c for c in cases if c[0] in tb]}
    unknown, refused_forms, compared, same, wrong = set(), {}, set(), 0, []
    for cpu, group in groups.items():
        lines = [text(c, True) for c in group]
        words, refused = llvm_words(lines, cpu, "llvm_" + cpu)
        if words is None:                               # drop what LLVM refused, then again
            for i, why in refused.items():
                name = group[i][0]
                if "invalid instruction" in why:
                    unknown.add(name)
                else:
                    refused_forms.setdefault(name, why)
            group = [c for i, c in enumerate(group) if i not in refused and c[0] not in unknown]
            lines = [text(c, True) for c in group]
            words, refused = llvm_words(lines, cpu, "llvm_" + cpu)
            if words is None:
                check("a) LLVM assemble ce qu'il connaît (-mcpu=%s)" % cpu, False, list(refused.items())[:5])
                continue
        for i, case in enumerate(group):
            mine = ppc.encode(text(case, False), 4 * i)
            compared.add(case[0])
            if mine == words[i]:
                same += 1
            else:
                wrong.append("%s : %08X au lieu de %08X" % (text(case, False), mine, words[i]))
    print("   %d mnémoniques comparées, %d mots" % (len(compared), same + len(wrong)))
    if unknown:
        print("   inconnues de LLVM (non comparées, %d) : %s" % (len(unknown), " ".join(sorted(unknown))))
    if refused_forms:
        print("   formes refusées par LLVM (non comparées, %d) : %s" % (len(refused_forms), "; ".join(
            "%s (%s)" % kv for kv in sorted(refused_forms.items())[:12])))
    check("a) mots identiques à ceux de LLVM (%d sur %d)" % (same, same + len(wrong)), not wrong, wrong[:8])
    known = {c[0] for c in all_cases()}
    check("a) chaque mnémonique essayée ou dite inconnue de LLVM", known <= compared | unknown | set(refused_forms),
          sorted(known - compared - unknown - set(refused_forms))[:10])
    return cases


# ================================================================ b) the Gekko's own instructions
A_FORM = {"ps_sum0": 10, "ps_sum1": 11, "ps_muls0": 12, "ps_muls1": 13, "ps_madds0": 14, "ps_madds1": 15, "ps_div": 18,
          "ps_sub": 20, "ps_add": 21, "ps_sel": 23, "ps_res": 24, "ps_mul": 25, "ps_rsqrte": 26, "ps_msub": 28,
          "ps_madd": 29, "ps_nmsub": 30, "ps_nmadd": 31}
A_OPERANDS = {"ps_sum0": "DACB", "ps_sum1": "DACB", "ps_muls0": "DAC", "ps_muls1": "DAC", "ps_madds0": "DACB",
              "ps_madds1": "DACB", "ps_div": "DAB", "ps_sub": "DAB", "ps_add": "DAB", "ps_sel": "DACB", "ps_res": "DB",
              "ps_mul": "DAC", "ps_rsqrte": "DB", "ps_msub": "DACB", "ps_madd": "DACB", "ps_nmsub": "DACB",
              "ps_nmadd": "DACB"}
X_FORM = {"ps_neg": 40, "ps_mr": 72, "ps_nabs": 136, "ps_abs": 264, "ps_merge00": 528, "ps_merge01": 560,
          "ps_merge10": 592, "ps_merge11": 624}
CMP_FORM = {"ps_cmpu0": 0, "ps_cmpo0": 32, "ps_cmpu1": 64, "ps_cmpo1": 96}
QX_FORM = {"psq_lx": 6, "psq_stx": 7, "psq_lux": 38, "psq_stux": 39}
QD_FORM = {"psq_l": 56, "psq_lu": 57, "psq_st": 60, "psq_stu": 61}


def gekko_cases():
    """[(text, word computed from the documented fields)]."""
    out = []
    sets = [(1, 2, 3, 4), (31, 0, 17, 9), (5, 30, 6, 29)]
    for name, xo in A_FORM.items():
        for d, a, b, c in sets:
            for rc in (0, 1):
                regs = {"D": d, "A": a, "B": b, "C": c}
                word = (4 << 26) | (xo << 1) | rc
                for letter, shift in (("D", 21), ("A", 16), ("B", 11), ("C", 6)):
                    if letter in A_OPERANDS[name]:
                        word |= regs[letter] << shift
                ops = ", ".join("f%d" % regs[letter] for letter in A_OPERANDS[name])
                out.append(("%s%s %s" % (name, "." if rc else "", ops), word))
    for name, xo in X_FORM.items():
        for d, a, b, _ in sets:
            for rc in (0, 1):
                merge = name.startswith("ps_merge")
                word = (4 << 26) | (d << 21) | ((a << 16) if merge else 0) | (b << 11) | (xo << 1) | rc
                ops = "f%d, f%d, f%d" % (d, a, b) if merge else "f%d, f%d" % (d, b)
                out.append(("%s%s %s" % (name, "." if rc else "", ops), word))
    for name, xo in CMP_FORM.items():
        for crf, a, b in ((0, 1, 2), (7, 31, 0), (3, 17, 9)):
            out.append(("%s cr%d, f%d, f%d" % (name, crf, a, b), (4 << 26) | (crf << 23) | (a << 16) | (b << 11) | (xo << 1)))
    for name, xo in QX_FORM.items():
        for d, a, b, w, i in ((1, 3, 4, 0, 1), (31, 0, 17, 1, 7), (12, 30, 2, 1, 0)):
            out.append(("%s f%d, r%d, r%d, %d, %d" % (name, d, a, b, w, i),
                        (4 << 26) | (d << 21) | (a << 16) | (b << 11) | (w << 10) | (i << 7) | (xo << 1)))
    for name, op in QD_FORM.items():
        for d, disp, a, w, i in ((1, 0, 3, 0, 1), (31, -4, 1, 1, 7), (12, 2047, 30, 0, 5), (0, -2048, 17, 1, 0)):
            out.append(("%s f%d, %d(r%d), %d, %d" % (name, d, disp, a, w, i),
                        (op << 26) | (d << 21) | (a << 16) | (w << 15) | (i << 12) | (disp & 0xFFF)))
    for a, b in ((3, 4), (0, 31), (17, 9)):
        out.append(("dcbz_l r%d, r%d" % (a, b), (4 << 26) | (a << 16) | (b << 11) | (1014 << 1)))
    for n in (0, 1, 2, 3, 0x3FFFFFF):
        out.append(("hostcall %d" % n, 0x04000000 | n))
    return out


def part_b():
    print("b) les instructions du Gekko d'après leurs champs documentés")
    cases = gekko_cases()
    wrong = []
    for line, want in cases:
        try:
            got = ppc.encode(line)
        except ppc.AsmError as e:
            wrong.append("%s : %s" % (line, e))
            continue
        if got != want:
            wrong.append("%s : %08X au lieu de %08X" % (line, got, want))
    check("b) paires, chargements quantifiés, dcbz_l, hostcall (%d mots)" % len(cases), not wrong, wrong[:8])
    source = (ppc.PROGRAMMES / "paires.S").read_text(encoding="utf-8")
    longs = re.findall(r"\.long 0x([0-9A-Fa-f]{8})\s*/\*\s*(.*?)\s*\*/", source)
    bad = ["%s : %s au lieu de %08X" % (t, w, ppc.encode(t)) for w, t in longs if int(w, 16) != ppc.encode(t)]
    check("b) programmes/paires.S : %d mots .long = encode() de leur texte" % len(longs), longs and not bad, bad)
    return cases


# ================================================================ c) round trips, directives, errors
def part_c(cases_a, cases_b):
    print("c) aller-retour du désassembleur, directives, erreurs")
    wrong = []
    lines = [(text(c, False), 4 * i) for i, c in enumerate(cases_a)] + [(t, 0x80003100) for t, _ in cases_b]
    for line, address in lines:
        word = ppc.encode(line, address)
        shown = ppc.disassemble(word, address)
        try:
            again = ppc.encode(shown, address)
        except ppc.AsmError as e:
            wrong.append("%s -> %s : %s" % (line, shown, e))
            continue
        if again != word:
            wrong.append("%s -> %s : %08X au lieu de %08X" % (line, shown, again, word))
    check("c) encode(disassemble(encode(x))) (%d instructions)" % len(lines), not wrong, wrong[:6])
    rng = random.Random(1218)
    tried = taken = 0
    wrong = []
    while tried < 100000:
        word = rng.getrandbits(32)
        tried += 1
        shown = ppc.disassemble(word, 0x80000000)
        if shown.startswith(".long"):
            continue
        taken += 1
        try:
            again = ppc.encode(shown, 0x80000000)
        except ppc.AsmError as e:
            wrong.append("%08X -> %s : %s" % (word, shown, e))
            continue
        if again != word:
            wrong.append("%08X -> %s -> %08X" % (word, shown, again))
    check("c) mots au hasard : %d instructions sur %d, chacune redonnée" % (taken, tried), not wrong, wrong[:6])

    source = """
        .equ BASE, 0x80001000
start:  lis r3, ha(table)           # a comment
        addi r3, r3, lo(table)      ; another
        lwz r4, lo(BASE + 8)(r3)
        b .
a: b:   bl far
        .align 16
table:  .long 1, -1, BASE, hi(BASE), lo(0x12348765), ha(0x12348765)
        .short 0xBEEF, -2
        .byte 1, 2, 255
        .ascii "AB\\n"
        .asciz "C"
        .align 4
        .float 1.5, -2
        .double 0.1
        .space 3
        .org table + 64
far:    blr
"""
    p = ppc.assemble(source, 0x80003100)
    t = p.symbols["table"]
    want = struct.pack(">6I", 1, 0xFFFFFFFF, 0x80001000, 0x8000, 0x8765, 0x1235) + struct.pack(">Hh", 0xBEEF, -2) \
        + bytes([1, 2, 255]) + b"AB\nC\0"
    want += bytes((-len(want)) % 4) + struct.pack(">ff", 1.5, -2.0)
    want += struct.pack(">d", 0.1) + bytes(3)
    body = p.code[t - p.origin:t - p.origin + len(want)]
    good = (p.entry == p.symbols["start"] == 0x80003100 and t % 16 == 0 and body == want
            and p.symbols["a"] == p.symbols["b"] == 0x80003110 and p.symbols["far"] == t + 64
            and p.word(0x80003100) == ppc.encode("lis r3, %d" % (((t + 0x8000) >> 16) & 0xFFFF))
            and p.word(0x80003108) == ppc.encode("lwz r4, 0x1008(r3)") and p.word(0x8000310C) == 0x48000000
            and p.word(0x80003110) == ppc.encode("bl 0x%X" % (t + 64), 0x80003110) and p.size == t + 68 - p.origin)
    check("c) directives, étiquettes, hi/lo/ha, '.', .org", good, p.symbols)
    errors = {"lwz r3": "opérandes", "foo r1": "inconnue", "addi r3, r4, 70000": "bornes", "b 0x7ffffff0": "loin", "b 0x1002": "alignée",
              "x: nop\nx: nop": "double", ".org 0\nnop": "arrière", "lwz r3, 0(f1)": "sorte", "bl nulle_part": "inconnu"}
    bad = []
    for src, word in errors.items():
        try:
            ppc.assemble(src, 0x1000)
            bad.append("%r accepté" % src)
        except ppc.AsmError as e:
            if word not in str(e) or "ligne" not in str(e):
                bad.append("%r : %s" % (src, e))
    check("c) erreurs dites avec leur ligne (%d cas)" % len(errors), not bad, bad)


# ================================================================ d) .dol, apploader, disc
def part_d():
    print("d) .dol, apploader et disque")
    rng = random.Random(7)
    sections = [(0x80003100, bytes(rng.getrandbits(8) for _ in range(100)), True),
                (0x80100000, bytes(rng.getrandbits(8) for _ in range(33)), False),
                (0x80004000, bytes(rng.getrandbits(8) for _ in range(64)), True),
                (0x80200000, bytes(rng.getrandbits(8) for _ in range(1)), False),
                (0x80300000, bytes(rng.getrandbits(8) for _ in range(4096)), False)]
    data = ppc.dol(sections, 0x80003104, (0x80400000, 0x1234))
    listed, bss, entry = ppc.dol_sections(data)
    order = [s for s in sections if s[2]] + [s for s in sections if not s[2]]
    good = len(listed) == 5 and bss == (0x80400000, 0x1234) and entry == 0x80003104
    previous_end = 0x100
    for (kind, offset, address, size), (want_address, body, is_text) in zip(listed, order):
        good &= kind == ("text" if is_text else "data") and address == want_address and size == len(body)
        good &= offset % 32 == 0 and offset >= previous_end and data[offset:offset + size] == body
        previous_end = offset + size
    check("d) dol() puis dol_sections() : 2 sections de code, 3 de données", good, listed)
    full = ppc.dol([(0x80003100 + 0x100 * i, b"\x11" * 32, True) for i in range(7)]
                   + [(0x80100000 + 0x100 * i, b"\x22" * 32, False) for i in range(11)], 0x80003100)
    check("d) dol() : 7 + 11 sections au plus", len(ppc.dol_sections(full)[0]) == 18)
    try:
        ppc.dol([(0x80003100, b"x", True)] * 8, 0)
        check("d) dol() refuse une 8e section de code", False)
    except ValueError:
        check("d) dol() refuse une 8e section de code", True)
    prog = ppc.assemble("_start: li r3, 1\nb .\n.space 5", 0x80003100)
    pdol = ppc.program_dol(prog)
    listed, _, entry = ppc.dol_sections(pdol)
    check("d) program_dol : une section de code, l'image complétée à 32",
          listed == [("text", 0x100, 0x80003100, 32)] and entry == 0x80003100 and pdol[0x100:0x100 + 13] == prog.code)

    app = ppc.default_apploader()
    app_prog = ppc.cc([ppc.PROGRAMMES / "apploader.c"], origin=0x81200000, crt0=False,
                      flags=("-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"))
    head_entry, head_size, trailer = struct.unpack_from(">III", app, 16)
    check("d) apploader() : date, entrée, taille arrondie à 32, code",
          app[:16] == b"2026/12/18" + bytes(6) and head_entry == app_prog.symbols["apploader_entry"]
          and head_size % 32 == 0 and head_size >= app_prog.size and trailer == 0 and len(app) == 0x20 + head_size
          and app[0x20:0x20 + app_prog.size] == app_prog.code, (hex(head_entry), head_size))

    dol_bytes = ppc.dol(sections[:3], 0x80003100)
    files = [("premier.bin", bytes(range(256)) * 3), ("second.dat", b"\x5A" * 70000)]
    image = ppc.disc(dol_bytes, files=files, country=2)
    bad = []
    if image[0:4] != b"GZZE" or image[4:6] != b"01" or image[6] != 0 or image[7] != 0:
        bad.append("en-tête")
    if struct.unpack_from(">I", image, 0x1C)[0] != 0xC2339F3D:
        bad.append("mot magique")
    if not image[0x20:0x3E0 + 0x20].startswith(b"DISQUE D ESSAI\0"):
        bad.append("nom")
    dol_at, fst_at, fst_size, fst_max = struct.unpack_from(">IIII", image, 0x420)
    if struct.unpack_from(">I", image, 0x444)[0] != 0x01800000 or struct.unpack_from(">I", image, 0x458)[0] != 2:
        bad.append("bi2")
    if image[0x2440:0x2440 + len(app)] != app:
        bad.append("apploader")
    if dol_at % 0x8000 or dol_at < 0x2440 + len(app) or image[dol_at:dol_at + len(dol_bytes)] != dol_bytes:
        bad.append("dol à %#x" % dol_at)
    if fst_at % 32 or fst_at < dol_at + len(dol_bytes) or fst_at >= dol_at + len(dol_bytes) + 32:
        bad.append("FST à %#x" % fst_at)
    names = b"premier.bin\0second.dat\0"
    if fst_size != 12 * 3 + len(names) or fst_max != fst_size:
        bad.append("taille du FST %d" % fst_size)
    root = struct.unpack_from(">III", image, fst_at)
    if root != (1 << 24, 0, 3):
        bad.append("racine %s" % (root,))
    places = []
    for i, (name, body) in enumerate(files):
        flags_name, offset, size = struct.unpack_from(">III", image, fst_at + 12 * (i + 1))
        name_at = fst_at + 36 + (flags_name & 0xFFFFFF)
        if flags_name >> 24 or image[name_at:name_at + len(name) + 1] != name.encode() + b"\0":
            bad.append("nom du fichier %d" % i)
        if offset % 0x8000 or size != len(body) or image[offset:offset + size] != body:
            bad.append("fichier %d à %#x" % (i, offset))
        places.append(offset)
    if image[fst_at + 36:fst_at + 36 + len(names)] != names:
        bad.append("noms")
    if places[0] < fst_at + fst_size or places[1] < places[0] + len(files[0][1]) or len(image) % 2048:
        bad.append("places %s, taille %d" % (places, len(image)))
    check("d) disc() : en-tête, bi2, apploader, .dol, FST, fichiers", not bad, bad)
    small = ppc.disc(dol_bytes, apploader_bytes=app, size=0x100000, fst_max=0x200, magic=0x12345678,
                     game_code=b"GABC", maker=b"99", disc_number=1, version=2, name="X")
    check("d) disc() : taille, plus grand FST, mot magique, code, numéro, version donnés",
          len(small) == 0x100000 and struct.unpack_from(">I", small, 0x42C)[0] == 0x200
          and struct.unpack_from(">I", small, 0x1C)[0] == 0x12345678 and small[0:8] == b"GABC99\x01\x02"
          and small[0x20:0x22] == b"X\0")


# ================================================================ e), f) the demonstration on the bench
DEMO_RESULTS = 0x1800
BARS = [(191, 191, 191), (191, 191, 0), (0, 191, 191), (0, 191, 0), (191, 0, 191), (191, 0, 0), (0, 0, 191), (0, 0, 0)]


def demo_dol():
    sys.path.insert(0, str(HERE))
    import construire
    path, size, crc, program = construire.build_demo()
    return path.read_bytes(), program


def results(lib):
    out = ctypes.create_string_buffer(0x24)
    lib.m_save(DEMO_RESULTS, out, 0x24)
    return struct.unpack(">9I", out.raw)


def close(a, b, tolerance=2):
    return all(abs(x - y) <= tolerance for x, y in zip(a, b))


def square_at(image, x, y):
    """Whether the 32 x 32 white square is at (x, y), the bars just around it."""
    inside = [image.getpixel((x + dx, y + dy)) for dx in (0, 15, 31) for dy in (0, 16, 31)]
    good = all(min(p) >= 250 for p in inside)
    for px, py in ((x - 1, y + 10), (x + 32, y + 10), (x + 10, y - 1), (x + 10, y + 32)):
        if 0 <= px < 640 and 0 <= py < 480:
            good &= close(image.getpixel((px, py)), BARS[px // 80])
    return good


def run_fields(lib, n, frames):
    """n fields; the sound collected. (seconds, instructions)."""
    import banc
    import numpy  # noqa: F401  (imported before the clock starts)
    start = time.perf_counter()
    before = lib.m_cpu(9)
    for _ in range(n):
        lib.m_frame()
        frames.append(banc.sound(lib, 8192)[1])            # at most GC_AI_OUT frames a field
    return time.perf_counter() - start, (lib.m_cpu(9) - before) & 0xFFFFFFFF


def demo_checks(lib, label, frames, seconds, instructions, save=False):
    import banc
    import numpy
    r = results(lib)
    check("%s résultats (DEMO, ARAM 1, DSP 2, GX 1, paires 1)" % label,
          r[0] == 0x44454D4F and r[3] == 1 and r[4] == 2 and r[5] == 1 and r[6] == 1, ["%#x" % v for v in r])
    check("%s %d demi-images comptées par l'interruption (100 à 120)" % (label, r[1]), 100 <= r[1] <= 120)
    image = banc.picture(lib)
    if not check("%s une image de 640 x 480" % label, image is not None and image.size == (640, 480),
                 None if image is None else image.size):
        return
    if save:
        image.save(BUILD / "demo.png")
    colours = [image.getpixel((40 + 80 * i, 100)) for i in range(8)]
    check("%s huit barres à 2 près" % label, all(close(c, b) for c, b in zip(colours, BARS)), colours)
    check("%s le carré blanc en (%d, %d)" % (label, r[7], r[8]), (r[7], r[8]) == (304, 224) and square_at(image, 304, 224))
    rate = lib.m_sound_rate()
    sound = numpy.concatenate(frames) if frames else numpy.zeros((0, 2), dtype=numpy.int16)
    if save:
        banc.write_wav(BUILD / "demo.wav", rate, sound)
    if len(sound) >= 16000 and rate:
        left = sound[-32000:, 0].astype(float)
        spectrum = numpy.abs(numpy.fft.rfft(left * numpy.hanning(len(left))))
        k = int(numpy.argmax(spectrum[1:])) + 1
        if 1 <= k < len(spectrum) - 1:          # the peak between its neighbours
            a, b, c = spectrum[k - 1], spectrum[k], spectrum[k + 1]
            k += 0.5 * (a - c) / (a - 2 * b + c)
        hz = k * rate / len(left)
        check("%s son à %.1f Hz, %d trames par seconde, %d trames" % (label, hz, rate, len(sound)),
              rate == 32000 and abs(hz - 440) <= 4.4)
    else:
        check("%s du son" % label, False, "%d trames à %d" % (len(sound), rate))
    print("   120 demi-images en %.3f s avec le son relevé à chacune (%.0f par seconde)" % (seconds, 120 / seconds if seconds else 0))
    start, before, idle = time.perf_counter(), lib.m_cpu(9), lib.m_cpu(17)
    cycles = lib.m_cpu(10)
    for _ in range(600):
        lib.m_frame()
    spent = time.perf_counter() - start
    done = (lib.m_cpu(9) - before) & 0xFFFFFFFF
    jumped = (lib.m_cpu(17) - idle) & 0xFFFFFFFF
    print("   vitesse sur ce PC : %.0f demi-images par seconde (%.0f fois une GameCube), %.1f millions d'instructions"
          " par seconde, %.1f %% des cycles sautés par l'attente" % (600 / spent, 600 / spent / 59.94, done / spent / 1e6,
                                                                   100.0 * jumped / (((lib.m_cpu(10) - cycles) & 0xFFFFFFFF) or 1)))


def part_e(lib):
    import banc
    print("e) banc.run_program, puis la démonstration sur le banc (DEMO.DOL, m_boot_dol, 120 demi-images)")
    lib.m_start()
    before = len(banc.printed)
    program = ppc.assemble("""
_start: lis r3, hi(message)
        ori r3, r3, lo(message)
        hostcall 3              # GC_HC_PRINT: served, the run goes on
        li r3, 5
        hostcall 0              # GC_HC_END
message: .asciz "BONJOUR DU GEKKO"
""", 0x80003100)
    end = banc.run_program(lib, program)
    check("e) run_program : GC_HC_PRINT servi, GC_HC_END rendu, r3 = %d" % lib.m_gpr(3),
          end == banc.GC_HC_END and banc.printed[before:] == ["BONJOUR DU GEKKO"] and lib.m_gpr(3) == 5,
          (end, banc.printed[before:]))
    stuck = ppc.assemble("_start: b .", 0x80003100)
    check("e) run_program : None quand les cycles sont épuisés", banc.run_program(lib, stuck, most=3000000) is None)
    data, program = demo_dol()
    lib.m_start()
    code = lib.m_boot_dol(data, len(data))
    if not check("e) m_boot_dol : code %d" % code, code == 0):
        return
    frames = []
    seconds, instructions = run_fields(lib, 120, frames)
    demo_checks(lib, "e)", frames, seconds, instructions, save=True)
    print("   GX : %d commandes, %d dessins, %d sommets, %d listes, %d fins, %d chargements BP, %d CP, %d XF"
          % tuple(lib.m_count(i) for i in (9, 10, 11, 16, 20, 15, 12, 13)))
    check("e) GX : un dessin de 4 sommets, une liste, une fin au moins",
          lib.m_count(10) >= 1 and lib.m_count(11) >= 4 and lib.m_count(16) >= 1 and lib.m_count(20) >= 1)
    lib.m_pad(0, 1, 0, 255 | 128 << 8 | 128 << 16 | 128 << 24, 0)        # the stick to the right
    run_fields(lib, 30, [])
    r = results(lib)
    image = __import__("banc").picture(lib)
    check("e) le manche à droite : le carré en (%d, %d)" % (r[7], r[8]),
          r[7] > 304 and (r[7] - 304) % 6 == 0 and r[8] == 224 and image is not None and square_at(image, r[7], r[8]))
    lib.m_pad(0, 1, 0, 128 | 255 << 8 | 128 << 16 | 128 << 24, 0)        # then up
    run_fields(lib, 10, [])
    r2 = results(lib)
    image = __import__("banc").picture(lib)
    check("e) puis vers le haut : le carré en (%d, %d)" % (r2[7], r2[8]),       # (one field still on the old poll)
          r2[7] - r[7] in (0, 6) and r2[8] < 224 and (224 - r2[8]) % 7 == 0 and image is not None
          and square_at(image, r2[7], r2[8]))
    if image is not None:
        image.save(BUILD / "demo_manette.png")


def part_f(lib):
    import banc
    print("f) la même démonstration sur un disque fait par disc() (notre apploader, m_boot_disc)")
    data, _ = demo_dol()
    lib.m_start()
    banc.disc_file(lib, ppc.disc(data), "demo_disque.iso")
    code = lib.m_boot_disc()
    tty = (lib.m_tty() or b"").decode("latin-1")
    info = [lib.m_boot_info(i) for i in range(16)]
    if not check("f) m_boot_disc : code %d, %d lectures, apploader de %d octets" % (code, info[7], info[5]),
                 code == 0 and info[0] == 1 and info[7] >= 3, info):
        return
    check("f) l'apploader a écrit APPLOADER D ESSAI", "APPLOADER D ESSAI" in tty, repr(tty[-80:]))
    frames = []
    seconds, instructions = run_fields(lib, 120, frames)
    demo_checks(lib, "f)", frames, seconds, instructions)


# ================================================================ g) GC.XOA
def part_g(simulator):
    import construire
    print("g) GC.XOA construit par le kit%s" % (" et essayé dans son simulateur" if simulator else ""))
    construire.write_sources()
    target, data, warnings, said = construire.build_xoa()
    if not check("g) GC.XOA : %d octets, CRC32 %08X, %d avertissement(s)" % (len(data), zlib.crc32(data), len(warnings)),
                 target is not None and not warnings, said[-600:]):
        return
    path, size, crc, _ = construire.build_demo()
    print("   DEMO.DOL : %d octets, CRC32 %08X" % (size, crc))
    if simulator:
        capture, said, _ = construire.simulate(path, "simulateur_demo.png")
        if not check("g) simulateur : une capture", capture is not None, said[-600:]):
            return
        colours = construire.bar_colours(capture)
        check("g) simulateur : les huit barres (%s)" % " ".join("%02X%02X%02X" % c for c in colours),
              all(close(c, b) for c, b in zip(colours, BARS)))
        journal = (ROOT / "port" / "build" / "simulateur" / "GC-ecran.txt")
        if journal.is_file():
            lines = journal.read_text(encoding="utf-8", errors="replace").splitlines()
            check("g) journal : %d lignes de 100 signes au plus" % len(lines), all(len(x) <= 100 for x in lines))
            for x in lines[:8]:
                print("   " + x)


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    parts = set(args) or set("abcdefg")
    simulator = "--simulateur" in sys.argv
    cases_a = cases_b = None
    if "a" in parts or "c" in parts:
        cases_a = part_a() if "a" in parts else all_cases()
    if "b" in parts or "c" in parts:
        cases_b = part_b() if "b" in parts else gekko_cases()
    if "c" in parts:
        part_c(cases_a, cases_b)
    if "d" in parts:
        part_d()
    if parts & set("efg"):
        missing = [f for f in NEEDED if not (ROOT / "src" / f).is_file()]
        if missing:
            print("e), f), g) à venir : les autres parties manquent encore (src/%s)" % ", src/".join(missing))
        else:
            import banc
            if parts & set("ef"):
                try:
                    lib = banc.core()
                except SystemExit as e:
                    check("e) la machine se construit (src/*.c et les portes)", False, str(e)[-800:])
                    lib = None
                if lib is not None:
                    if "e" in parts:
                        part_e(lib)
                    if "f" in parts:
                        part_f(lib)
            if "g" in parts:
                part_g(simulator)
    if not ok:
        print("ÉCHEC : %d essai(s) faux : %s" % (len(failed), " ; ".join(failed)))
        return 1
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main())
