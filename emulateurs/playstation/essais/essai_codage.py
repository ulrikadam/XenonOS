"""PS1.XOA: the console's instructions as rec.c writes them (src/rec.c, its own functions), word for word against
what LLVM's assembler (Zig's) makes of the same instructions written as text. A field in the wrong place would
pass every trial on the PC (ppc_sim.c reads what rec.c writes) and fail on the console: this trial is what says
the codes are the console's. Usage: python essais/essai_codage.py"""
import struct
import subprocess
import sys
from pathlib import Path

import banc

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build"
OUT.mkdir(exist_ok=True)

# (rec.c's call, the assembler's text)
CASES = [
    ("addi(3, 11, (u32)-4)", "addi 3,11,-4"), ("addis(5, 4, 0xe040u)", "addis 5,4,-8128"), ("li(3, 0)", "li 3,0"),
    ("li(4, 0xffffu)", "li 4,-1"), ("lis(0, 0x8000u)", "lis 0,-32768"), ("lis(3, 0x1234u)", "lis 3,0x1234"),
    ("ori(3, 3, 0x1234u)", "ori 3,3,0x1234"), ("xori(4, 5, 7)", "xori 4,5,7"), ("xoris(5, 11, 0x8000u)", "xoris 5,11,0x8000"),
    ("andi_(4, 11, 31)", "andi. 4,11,31"), ("andis_(0, 9, 0x1f80u)", "andis. 0,9,0x1f80"), ("andis_(0, 0, 0x4000u)", "andis. 0,0,0x4000"),
    ("lwz(14, 31, 8)", "lwz 14,8(31)"), ("lwz(29, 31, 0x194u)", "lwz 29,0x194(31)"), ("stw(3, 31, 0x94u)", "stw 3,0x94(31)"),
    ("stw(0, 1, 4)", "stw 0,4(1)"), ("stwu(1, 1, (u32)-128)", "stwu 1,-128(1)"), ("lmw(14, 1, 56)", "lmw 14,56(1)"),
    ("stmw(14, 1, 56)", "stmw 14,56(1)"), ("cmpwi(4, 46)", "cmpwi 4,46"), ("cmpwi(11, 0xffffu)", "cmpwi 11,-1"),
    ("cmplwi(10, 1024)", "cmplwi 10,1024"), ("cmplwi(7, 1)", "cmplwi 7,1"), ("cmpw(11, 12)", "cmpw 11,12"),
    ("cmpw(11, 0)", "cmpw 11,0"), ("cmplw(3, 0)", "cmplw 3,0"), ("add(3, 11, 12)", "add 3,11,12"), ("subf(4, 4, 11)", "subf 4,4,11"),
    ("subfc(3, 12, 11)", "subfc 3,12,11"), ("subfe(3, 3, 3)", "subfe 3,3,3"), ("neg(14, 3)", "neg 14,3"),
    ("mullw(3, 11, 12)", "mullw 3,11,12"), ("mulhw(4, 11, 12)", "mulhw 4,11,12"), ("mulhwu(4, 11, 12)", "mulhwu 4,11,12"),
    ("divw(3, 11, 12)", "divw 3,11,12"), ("divwu(3, 11, 12)", "divwu 3,11,12"), ("and_(3, 11, 12)", "and 3,11,12"),
    ("andc(4, 5, 4)", "andc 4,5,4"), ("or_(3, 11, 12)", "or 3,11,12"), ("mr(14, 28)", "mr 14,28"), ("xor_(4, 11, 12)", "xor 4,11,12"),
    ("nor(3, 11, 12)", "nor 3,11,12"), ("slw(3, 12, 4)", "slw 3,12,4"), ("srw(3, 12, 4)", "srw 3,12,4"), ("sraw(3, 12, 4)", "sraw 3,12,4"),
    ("srawi(3, 12, 7)", "srawi 3,12,7"), ("srawi(3, 11, 31)", "srawi 3,11,31"), ("extsb(3, 3)", "extsb 3,3"), ("extsh(3, 3)", "extsh 3,3"),
    ("lwzx(7, 6, 5)", "lwzx 7,6,5"), ("lbzx(0, 7, 8)", "lbzx 0,7,8"), ("lbzx(3, 30, 10)", "lbzx 3,30,10"), ("stbx(12, 30, 10)", "stbx 12,30,10"),
    ("lwbrx(3, 30, 10)", "lwbrx 3,30,10"), ("lhbrx(3, 30, 10)", "lhbrx 3,30,10"), ("stwbrx(12, 30, 10)", "stwbrx 12,30,10"),
    ("sthbrx(12, 30, 10)", "sthbrx 12,30,10"), ("rlwinm(10, 9, 0, 11, 31)", "rlwinm 10,9,0,11,31"),
    ("rlwinm(8, 10, 20, 12, 31)", "rlwinm 8,10,20,12,31"), ("rlwinm(4, 3, 0, 3, 31)", "rlwinm 4,3,0,3,31"),
    ("rlwinm(5, 4, 0, 11, 29)", "rlwinm 5,4,0,11,29"), ("rlwinm(3, 12, 5, 0, 26)", "rlwinm 3,12,5,0,26"),
    ("mtctr(0)", "mtctr 0"), ("mtctr(7)", "mtctr 7"), ("mtlr(0)", "mtlr 0"), ("mflr(0)", "mflr 0"), ("bctr()", "bctr"),
    ("bctrl()", "bctrl"), ("blr()", "blr"),
    ("b_to(out + 4)", "b .+16"), ("b_to(out - 3)", "b .-12"), ("bl_to(out + 9)", "bl .+36"), ("bl_to(out - 40)", "bl .-160"), ("bc_to(IF_SET, EQ, out + 3)", "beq 0,.+12"),
    ("bc_to(IF_CLEAR, EQ, out + 5)", "bne 0,.+20"), ("bc_to(IF_SET, LT, out - 2)", "blt 0,.-8"),
    ("bc_to(IF_CLEAR, LT, out + 2)", "bge 0,.+8"), ("bc_to(IF_SET, GT, out + 2)", "bgt 0,.+8"), ("bc_to(IF_CLEAR, GT, out + 2)", "ble 0,.+8"),
]

HARNESS = r'''
#include <stdio.h>
#include "rec.c"
static u32 words[256];
int main(void) {
    out = words;
@CALLS@
    for (u32 *w = words; w < out; ++w) printf("%08x\n", *w);
    return 0;
}
'''


def text_section(path):
    data = Path(path).read_bytes()
    assert data[:4] == b"\x7fELF" and data[4] == 1 and data[5] == 2, "ELF32 big-endian attendu"
    shoff, = struct.unpack(">I", data[0x20:0x24])
    shentsize, shnum, shstrndx = struct.unpack(">HHH", data[0x2e:0x34])
    sections = [struct.unpack(">IIIIIIIIII", data[shoff + i * shentsize:shoff + i * shentsize + 40]) for i in range(shnum)]
    names = data[sections[shstrndx][4]:sections[shstrndx][4] + sections[shstrndx][5]]
    for s in sections:
        name = names[s[0]:names.index(b"\0", s[0])]
        if name == b".text":
            return data[s[4]:s[4] + s[5]]
    raise SystemExit("pas de .text")


def main():
    calls = "".join("    %s;\n" % c for c, _ in CASES)
    (OUT / "codage.c").write_text(HARNESS.replace("@CALLS@", calls), encoding="utf-8")
    others = [str(p) for p in sorted((ROOT / "src").glob("*.c")) if p.name != "rec.c"]
    banc.run([banc.ZIG, "cc", "-O1", "-std=c11", "-Wno-unused-function", "-I", str(ROOT / "src"), str(OUT / "codage.c"), *others,
              "-o", str(OUT / "codage.exe")])
    mine = subprocess.run([str(OUT / "codage.exe")], capture_output=True, text=True, check=True).stdout.split()
    (OUT / "codage.s").write_text("".join("    %s\n" % a for _, a in CASES), encoding="utf-8")
    banc.run([banc.ZIG, "cc", "-target", "powerpc-linux-musl", "-c", str(OUT / "codage.s"), "-o", str(OUT / "codage.o")])
    text = text_section(OUT / "codage.o")
    theirs = ["%08x" % w for w in struct.unpack(">%dI" % (len(text) // 4), text)]
    bad = 0
    if len(mine) != len(theirs):
        print("NOMBRES DIFFERENTS : %d contre %d" % (len(mine), len(theirs)))
        bad += 1
    for (call, text_), a, b in zip(CASES, mine, theirs):
        if a != b:
            print("DIFFERENT : %-34s %s  rec.c %s  assembleur %s" % (call, text_, a, b))
            bad += 1
    print("%d instructions comparées" % len(CASES))
    print("TOUT EST BON" if not bad else "PROBLEMES : %d" % bad)
    sys.exit(1 if bad else 0)


main()
