"""Brings over from libxenon what switches address translation on
(docs/PROTECTION.md). Run by hand, never by the build:

    python scripts/vm_from_libxenon.py ../../work/libxenon/libxenon

From libxenon's startup/xenon/startup_from_xell.S and drivers/ppc/except.S
it writes:

1. arch/powerpc/vm_libxenon.inc: assembler macros holding libxenon's own
   lines, not a character changed but for the lines that name its tables
   (ours have other names and another address, and each thread has its own
   table of segments):
     XO_VM_SLB    the sixteen segments and the size of the large pages,
     XO_VM_TLB    every translation the processor remembers, dropped,
     XO_VM_SOFT   "software tlb reload",
     XO_VM_CODE   a translation loaded after a miss on an instruction,
     XO_VM_DATA   the same after a miss on data,
     XO_VM_USER   the same for one of its "user pages" of 64 KiB, each with
                  its own place in memory and its own rights (step 3);
2. tests/vm_golden.json: what those reload lines compute, for a set of
   addresses. The script carries a small interpreter of the few
   instructions they use and runs libxenon's text through it; the tests
   compare kernel/vm.c, which states the same arithmetic in C, with that.
"""
import hashlib
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
MASK = (1 << 64) - 1


def lines_of(path):
    return [line.rstrip("\r") for line in path.read_text(encoding="utf-8", errors="replace").split("\n")]


def index(lines, test, start=0):
    for i in range(start, len(lines)):
        if test(lines[i]): return i
    raise AssertionError("not found")


def pieces(libxenon):
    start = lines_of(libxenon / "startup/xenon/startup_from_xell.S")
    slb_first = index(start, lambda l: "setup SLB identity mapping" in l)
    slb_last = index(start, lambda l: l.startswith("after_slb:"), slb_first) - 1
    tlb_first = slb_last + 2
    tlb_last = index(start, lambda l: "/* setup MSR */" in l, tlb_first) - 1
    soft_first = index(start, lambda l: l.strip() == "li %r3, 0", tlb_last)
    soft_last = index(start, lambda l: l.strip() == "mtspr lpcr, %r5", soft_first)
    assert soft_last - soft_first == 5, (soft_first, soft_last)
    exc = lines_of(libxenon / "drivers/ppc/except.S")

    def begins(source):
        """The line that takes the address of the miss, where the computing follows it (the same
        line also stands in a DEBUG block that prints it)."""
        hits = [i for i, l in enumerate(exc) if l.startswith("\t%s %%r3 // get faulting address" % source)
                and next(x for x in exc[i + 1:] if x.strip()).startswith("\trldicl %r4, %r3, 36, 60")]
        assert len(hits) == 1, hits
        return hits[0]
    code_first = begins("mfsrr0")
    code_last = index(exc, lambda l: l.strip() == "b except_return", code_first)
    data_first = begins("mfdar")
    data_last = index(exc, lambda l: l.strip() == "b except_return", data_first)
    assert code_last < data_first
    user_first = index(exc, lambda l: l.startswith("user_page_handler:"), data_last) + 1
    user_last = index(exc, lambda l: l.strip() == "b except_return", user_first)
    assert user_last < index(exc, lambda l: l.startswith("user_segfault_handler:"), user_first)
    return {
        "SLB": start[slb_first:slb_last + 1],
        "TLB": start[tlb_first:tlb_last + 1],
        "SOFT": start[soft_first:soft_last + 1],
        "CODE": exc[code_first:code_last + 1],
        "DATA": exc[data_first:data_last + 1],
        "USER": exc[user_first:user_last + 1],
    }


def ours(line):
    """The lines that name libxenon's tables, which live at 0x80000000 there
    and are read here before translation: ours, at their own address. The
    table of segments is the calling thread's (64 bytes each, by the
    thread's number), and the table of user pages is that of the program the
    thread works for (16 KiB each, by the lowest bit of its number). r5 is
    free in both places, libxenon's lines set it further on."""
    stripped = line.strip()
    if re.fullmatch(r"addis %r4, %r4, pagetable@ha? - 0x80000000", stripped):
        return ("\tmfspr %r5, 1023; rldicl %r5, %r5, 0, 61; sldi %r5, %r5, 6; add %r4, %r4, %r5; "
                "addis %r4, %r4, xo_vm_tables@ha")
    if re.fullmatch(r"lwz %r4, pagetable@l\(%r4\)( /\*.*\*/)?", stripped):
        return "\tlwz %r4, xo_vm_tables@l(%r4)"
    if stripped == "addis %r4, %r4, userpagetable@ha - 0x80000000":
        return ("\tmfspr %r5, 1023; rldicl %r5, %r5, 0, 61; sldi %r5, %r5, 2; addis %r5, %r5, xo_vm_program@ha; "
                "lwz %r5, xo_vm_program@l(%r5); rldicl %r5, %r5, 0, 63; sldi %r5, %r5, 14; add %r4, %r4, %r5; "
                "addis %r4, %r4, xo_vm_user_pages@ha")
    if stripped == "lwz %r4, userpagetable@l(%r4)":
        return "\tlwz %r4, xo_vm_user_pages@l(%r4)"
    assert "pagetable" not in line.split("/*")[0].split("//")[0], line
    return line


def code_of(line):
    """A line as the assembler is given it: its trailing '//' remark goes, since
    this assembler does not know that way of writing one. Nor does it know
    "tlbiel" with its second operand (L, which says how much to drop): that
    instruction is given as the word it stands for, primary opcode 31,
    extended opcode 274, L in bit 21 and the register in bits 11 to 15."""
    line = re.sub(r"\s*//.*$", "", line)
    drop = re.fullmatch(r"\s*tlbiel\s+%r(\d+),\s*([01])\s*", line)
    if drop:
        return "\t.long 0x%08x" % (0x7c000224 | int(drop.group(2)) << 21 | int(drop.group(1)) << 11)
    assert "tlbiel" not in line, line
    return line


# ---- a small interpreter of the instructions of the reload pieces

def rotl(value, count):
    count &= 63
    return ((value << count) | (value >> (64 - count))) & MASK if count else value


def mask_bits(begin, end):
    """IBM numbering: bit 0 is the most significant."""
    assert begin <= end
    return ((1 << (64 - begin)) - 1) & ~((1 << (63 - end)) - 1) & MASK


def number(token, names):
    token = token.strip()
    for name, value in names.items():
        token = re.sub(r"\b%s\b" % name, str(value), token)
    assert re.fullmatch(r"[0-9a-fA-Fx+\-* ()]+", token), token
    return eval(token)


def run(piece, address, hint, table, pages=None, dsisr=0):
    """What libxenon's lines load into the three registers of the processor:
    [index, rpn, vpn]; None where they branch to a fault; "user" where they
    branch to the user pages."""
    names = {"PAGE_BITS": 12}
    reg = {i: 0xdead0000 + i for i in range(32)}
    reg[3] = address                    # The user pages' lines start with the address in r3.
    out, program, labels, debug = {}, [], {}, 0
    for raw in piece:
        line = raw.strip()
        if line.startswith("#if"):
            debug += 1
            continue
        if line.startswith("#endif"):
            debug -= 1
            continue
        if debug: continue
        line = re.sub(r"/\*.*?\*/", "", re.sub(r"//.*$", "", line)).strip()
        if not line: continue
        if line.endswith(":"):
            labels[line[:-1]] = len(program)
            continue
        program.append(line)
    pc, compared = 0, None
    r = lambda a: int(a.replace("%r", ""))
    while True:
        assert pc < len(program), "fell off the end"
        line = program[pc]
        pc += 1
        op, _, rest = line.partition(" ")
        args = [a.strip() for a in rest.split(",")] if rest else []
        if op in ("mfsrr0", "mfdar"):
            reg[r(args[0])] = address
        elif op == "mfdsisr":
            reg[r(args[0])] = dsisr
        elif op == "rldicl":
            reg[r(args[0])] = rotl(reg[r(args[1])], number(args[2], names)) & mask_bits(number(args[3], names), 63)
        elif op == "rldicr":
            reg[r(args[0])] = rotl(reg[r(args[1])], number(args[2], names)) & mask_bits(0, number(args[3], names))
        elif op == "rldimi":
            shift, begin = number(args[2], names), number(args[3], names)
            mask = mask_bits(begin, 63 - shift)
            reg[r(args[0])] = (reg[r(args[0])] & ~mask & MASK) | (rotl(reg[r(args[1])], shift) & mask)
        elif op == "sldi":
            reg[r(args[0])] = (reg[r(args[1])] << number(args[2], names)) & MASK
        elif op == "srdi":
            reg[r(args[0])] = reg[r(args[1])] >> number(args[2], names)
        elif op == "subi":
            reg[r(args[0])] = (reg[r(args[1])] - number(args[2], names)) & MASK
        elif op == "andi.":
            reg[r(args[0])] = reg[r(args[1])] & number(args[2], names)
        elif op == "addis":
            assert "pagetable" in args[2] and args[0] == args[1] == "%r4"
        elif op == "lwz":
            assert args[0] == "%r4" and reg[4] % 4 == 0
            if "userpagetable" in args[1]:
                assert 0 <= reg[4] < 4 * 20480, hex(reg[4])
                reg[4] = (pages or {}).get(reg[4] // 4, 0)
            else:
                assert "pagetable" in args[1] and reg[4] < 64
                reg[4] = table[reg[4] // 4]
        elif op in ("cmpldi", "cmplwi"):
            width = MASK if op == "cmpldi" else 0xffffffff
            compared = (reg[r(args[0])] & width, number(args[1], names))
        elif op == "cmpwi":
            low = reg[r(args[0])] & 0xffffffff
            compared = (low - (1 << 32) if low >> 31 else low, number(args[1], names))
        elif op in ("beq", "bne", "b"):
            if op == "b" or (compared[0] == compared[1]) == (op == "beq"):
                target = args[0]
                if target in ("page_fault", "user_segfault_handler"): return None
                if target == "user_page_handler": return "user"
                if target == "except_return":
                    return [out["PpeTlbIndex"], out["PpeTlbRpn"], out["PpeTlbVpn"]]
                assert target.endswith("f") and target[:-1] in labels and labels[target[:-1]] >= pc, target
                pc = labels[target[:-1]]
        elif op == "or":
            reg[r(args[0])] = reg[r(args[1])] | reg[r(args[2])]
        elif op == "ori":
            reg[r(args[0])] = reg[r(args[1])] | number(args[2], names)
        elif op == "mr":
            reg[r(args[0])] = reg[r(args[1])]
        elif op == "mfspr":
            assert args[1] == "PpeTlbIndexHint"
            reg[r(args[0])] = hint
        elif op == "mtspr":
            out[args[0]] = reg[r(args[1])]
        else:
            raise AssertionError("instruction not known: " + line)


# What the kernel's table of segments holds (kernel/vm.c): memory as the
# processor sees it without translation, with libxenon's flags for memory,
# and three of the segments of libxenon's own table, for the devices.
CACHED, GUARDED, READ_ONLY = 0x190, 0x1b8, 3
TABLE = [0] * 16
TABLE[0x0] = (0x00000000 >> 10) | CACHED
TABLE[0x1] = (0x10000000 >> 10) | CACHED
TABLE[0x2] = (0x20000000000 >> 10) | GUARDED
TABLE[0xd] = (0xd0000000 >> 10) | GUARDED
TABLE[0xe] = (0xe0000000 >> 10) | GUARDED
# The table of a thread that runs a program without rights (step 3):
# nothing but libxenon's user pages, and only the first of the five
# segments where libxenon has them: 256 MiB of addresses are plenty, and
# the table of pages stays small (4096 words instead of 20480).
USER_TABLE = [0, 0, 0, 0xffffffff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
USER_BASE = 0x30000000
# User pages for the golden cases: a program's 4 MiB where the kernel puts
# them, one page that may only be read, one elsewhere in memory.
USER_PAGES = {((0x30400000 - USER_BASE) >> 16) + i: (0x00400000 + (i << 16)) | CACHED for i in range(64)}
USER_PAGES[(0x30900000 - USER_BASE) >> 16] = 0x00900000 | CACHED | READ_ONLY
USER_PAGES[(0x3a230000 - USER_BASE) >> 16] = 0x1a550000 | CACHED


def main(libxenon):
    libxenon = libxenon.resolve()
    header = (libxenon / "drivers/ppc/vm.h").read_text(encoding="utf-8", errors="replace")
    assert re.search(r"#define VM_WIMG_CACHED 0x190\b", header)
    assert re.search(r"#define VM_WIMG_GUARDED 0x1B8\b", header)
    assert re.search(r"#define VM_WIMG_MODIFIER_READ_ONLY 3\b", header)
    assert re.search(r"#define VM_USER_PAGE_BITS 16\b", header)
    sprs = (libxenon / "drivers/ppc/xenonsprs.h").read_text(encoding="utf-8", errors="replace")
    numbers = {name: int(re.search(r"#define %s\s+(\d+)" % name, sprs).group(1))
               for name in ("PpeTlbIndexHint", "PpeTlbIndex", "PpeTlbVpn", "PpeTlbRpn", "hid6", "lpcr", "lpidr")}
    parts = pieces(libxenon)
    digest = hashlib.sha256("\n".join("\n".join(parts[name]) for name in sorted(parts)).encode("utf-8")).hexdigest()

    text = ["/* Written by scripts/vm_from_libxenon.py: never by hand.",
            " * libxenon's own lines (startup/xenon/startup_from_xell.S, drivers/ppc/except.S), under a BSD",
            " * licence, as assembler macros. Each line stands twice: as libxenon wrote it, in a remark, and",
            " * as the assembler is given it, without its trailing remark. The lines that name its tables",
            " * differ on purpose; \"tlbiel\" is given as the word it stands for; the lines of its DEBUG",
            " * blocks are left out. SHA-256 of libxenon's lines: " + digest + " */"]
    text += ["#define %s %d" % item for item in sorted(numbers.items())]
    text += ["#define PAGE_BITS 12", ""]
    for name in ("SLB", "TLB", "SOFT", "CODE", "DATA", "USER"):
        text.append(".macro XO_VM_" + name)
        debug = 0
        for line in parts[name]:
            if line.strip().startswith("#if"):
                debug += 1
            elif line.strip().startswith("#endif"):
                debug -= 1
            elif not debug and line.strip():
                assert "*/" not in line or "/*" in line
                text.append("/* " + line.strip().replace("/*", "(").replace("*/", ")") + " */")
                text.append(code_of(ours(line)))
        assert not debug
        text.append(".endm")
        text.append("")
    (ROOT / "arch/powerpc/vm_libxenon.inc").write_text("\n".join(text), encoding="utf-8", newline="\n")

    cases = []
    hints = [0, 0x0000112000000898, 0xffffffffffffffff, 0x00000a5000000001]
    addresses = [0x00000000, 0x00100000, 0x00100004, 0x0010fffc, 0x00110000, 0x007ffffc, 0x00800000, 0x01234567,
                 0x0fffffff, 0x10000000, 0x1bfe0000, 0x1e000000, 0x1fffffff, 0x20000000, 0x20050008, 0x2fffffff,
                 0x30000000, 0x80100000, 0xc8000000, 0xd0000000, 0xd0108010, 0xea001000, 0xea00105c, 0xec806110,
                 0xefffffff, 0xf0000000, 0xffffffff]
    for kind in ("CODE", "DATA"):
        for hint in hints:
            for address in addresses:
                cases.append({"kind": kind, "address": address, "hint": hint, "loaded": run(parts[kind], address, hint, TABLE)})
    assert any(case["loaded"] is None for case in cases) and any(case["loaded"] for case in cases)
    # libxenon's own table too, to know the interpreter by what libxenon maps.
    theirs = [0, 0, (0x20000000000 >> 10) | 0x1b8, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
              (0x00000000 >> 10) | 0x190, (0x10000000 >> 10) | 0x190, (0x00000000 >> 10) | 0x1b8,
              (0x10000000 >> 10) | 0x1b8, (0xc0000000 >> 10) | 0x1b8, (0xd0000000 >> 10) | 0x1b8,
              (0xe0000000 >> 10) | 0x1b8, 0]
    known = run(parts["DATA"], 0xea001000, 0, theirs)
    assert known[1] == 0xea000000 | 0x1b8, hex(known[1])       # The device's page, guarded.
    assert run(parts["DATA"], 0x80104567, 0, theirs)[1] == 0x00100000 | 0x190
    assert run(parts["DATA"], 0x20061000, 0, theirs)[1] == 0x20000060000 | 0x1b8
    assert run(parts["DATA"], 0x00001000, 0, theirs) is None
    assert run(parts["DATA"], 0x30000000, 0, theirs) == "user"

    # ---- the user pages (step 3)
    WRITE = 0x02000000                  # The bit of DSISR that says the miss was a store.
    user_cases = []
    for address in (0x30400000, 0x30400010, 0x3040fffc, 0x30410000, 0x307ffffc, 0x30800000, 0x303ffffc, 0x30000000,
                    0x30900000, 0x3090abcd, 0x3a230004, 0x3a23ffff, 0x3a240000, 0x3fffffff, 0x40000000, 0x41230004,
                    0x7fffffff, 0x2fffffff):
        for hint in hints[:2]:
            for dsisr in (0, WRITE, 0x40000000, 0x42000000):
                first = run(parts["DATA"], address, hint, USER_TABLE)
                assert first in ("user", None) and (first == "user") == (0x30000000 <= address < 0x40000000)
                user_cases.append({"address": address, "hint": hint, "dsisr": dsisr,
                                   "loaded": run(parts["USER"], address, hint, USER_TABLE, USER_PAGES, dsisr)
                                   if first == "user" else None})
    by = {(c["address"], c["dsisr"]): c["loaded"] for c in user_cases if c["hint"] == 0}
    assert by[(0x30400010, 0)][1] == 0x00400000 | 0x190 and by[(0x30410000, WRITE)][1] == 0x00410000 | 0x190
    assert by[(0x30800000, 0)] is None and by[(0x30000000, 0)] is None      # Not given: a fault.
    assert by[(0x30900000, 0)][1] == 0x00900000 | 0x193 and by[(0x30900000, WRITE)] is None     # Read, never written.
    assert by[(0x3a230004, WRITE)][1] == 0x1a550000 | 0x190
    assert by[(0x41230004, 0)] is None and by[(0x40000000, 0)] is None
    # A thread without rights reaches nothing but user pages.
    for address in addresses:
        loaded = run(parts["DATA"], address, 0, USER_TABLE)
        assert loaded is None or (loaded == "user" and 0x30000000 <= address < 0x40000000), hex(address)

    (ROOT / "tests/vm_golden.json").write_text(json.dumps({
        "about": "What libxenon's reload lines compute; written by scripts/vm_from_libxenon.py, not by hand.",
        "libxenon_sha256": digest, "table": TABLE, "libxenon_table": theirs, "sprs": numbers, "cases": cases,
        "user_table": USER_TABLE, "user_pages": {str(k): v for k, v in sorted(USER_PAGES.items())},
        "user_cases": user_cases,
    }, indent=1) + "\n", encoding="utf-8", newline="\n")
    print("traduction :", sum(len(part) for part in parts.values()), "lignes de libxenon, sha256", digest)
    print("            ", len(cases), "cas calcules,", sum(1 for case in cases if case["loaded"]), "traduits ;",
          len(user_cases), "cas de pages par programme,", sum(1 for case in user_cases if case["loaded"]), "traduits")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(pathlib.Path(sys.argv[1]))
