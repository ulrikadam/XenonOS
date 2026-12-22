"""PS1.XOA: the processor's trials on the PC. The core (src/*.c, through banc.py) is built for the PC; the trials
(essais/mips) are built for the PlayStation's processor (MIPS I, low byte first) with the same Zig, put in the
machine's memory, and run. Each trial's registers are compared with what a PlayStation gives.
Usage: python essais/essai_cpu.py [vitesse]"""
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

import banc

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
OUT = ROOT / "build"
OUT.mkdir(exist_ok=True)
NAMES = ["zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
         "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"]
def run(command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        sys.exit(" ".join(command[:3]) + " ...\n" + r.stderr)
    return r


def trials():
    """The trials built for the PlayStation's processor: their pieces to load, their symbols."""
    elf = OUT / "essais.elf"
    sources = [str(HERE / "mips" / n) for n in ("essais.S", "depart.S", "c_essai.c")]
    objects = []
    for source in sources:                              # Each compiled alone, then linked by lld itself: Zig's own helpers
        obj = OUT / (Path(source).stem + ".o")          # for a target do not compile for MIPS I.
        run([ZIG, "cc", "-target", "mipsel-freestanding", "-mcpu=mips1", "-O2", "-ffreestanding", "-fno-pic", "-mno-abicalls",
             "-G0", "-c", source, "-o", str(obj)])
        objects.append(str(obj))
    run([ZIG, "ld.lld", "-T", str(HERE / "mips" / "essais.ld"), *objects, "-o", str(elf)])
    data = elf.read_bytes()
    assert data[:6] == b"\x7fELF\x01\x01", "a 32-bit file, low byte first"
    phoff, shoff = struct.unpack_from("<II", data, 28)
    phentsize, phnum, shentsize, shnum = struct.unpack_from("<HHHH", data, 42)
    pieces = []
    for i in range(phnum):
        kind, offset, vaddr, _, filesz, memsz = struct.unpack_from("<IIIIII", data, phoff + i * phentsize)
        if kind == 1 and memsz:
            pieces.append((vaddr, data[offset:offset + filesz] + bytes(memsz - filesz)))
    symbols = {}
    for i in range(shnum):
        name, kind, _, _, offset, size, link, _, _, entsize = struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize)
        if kind == 2:                                   # The symbols' table; its names in the section `link`.
            str_offset = struct.unpack_from("<I", data, shoff + link * shentsize + 16)[0]
            for k in range(size // entsize):
                st_name, value = struct.unpack_from("<II", data, offset + k * entsize)
                end = data.index(b"\0", str_offset + st_name)
                symbols[data[str_offset + st_name:end].decode()] = value
    return pieces, symbols


def begin(lib, pieces, symbols, entry):
    lib.m_start(1)
    for address, piece in pieces:
        lib.m_put(address, piece, len(piece))
    jump = 0x08000000 | ((symbols["handler"] >> 2) & 0x03ffffff)     # At the memory's handler: a jump to ours.
    lib.m_put(0x80000080, struct.pack("<II", jump, 0), 8)
    lib.m_go(symbols[entry], 0, 0x801ff000)


def registers(lib):
    return {name: lib.m_reg(i) for i, name in enumerate(NAMES)}


def check(name, got, want):
    wrong = {k: (hex(got[k]), hex(v & 0xffffffff)) for k, v in want.items() if got[k] != v & 0xffffffff}
    print("%-12s %s" % (name, "bon (%d registres)" % len(want) if not wrong else "FAUX : " + str(wrong)))
    return not wrong


def c_expected():
    seed, text, numbers = 12345, bytearray(), []
    for _ in range(1024):
        seed = (seed * 1103515245 + 12345) & 0xffffffff
        text.append((seed >> 16) & 255)
    for _ in range(64):
        seed = (seed * 1103515245 + 12345) & 0xffffffff
        numbers.append((seed >> 8) % 1000 - 500)
    numbers.sort()
    total = sum(n * (i + 1) for i, n in enumerate(numbers))
    return {"a0": zlib.crc32(bytes(text)), "a1": total, "a2": 610, "a3": 0x1000 + (numbers[0] + 1000) // 7}


def header(pieces, symbols, want):
    """The trials for the program itself (port/PS1/essai_mips.h): the console runs them too, on its own processor
    (the PC stores a word low byte first, as the PlayStation; the Xbox 360 does not)."""
    lines = ["/* PS1.XOA: the processor's trials (essais/mips), as bytes for the program. Written by essais/essai_cpu.py:",
             " * not changed by hand. */"]
    for i, (address, piece) in enumerate(pieces):
        body = ", ".join("0x%02x" % b for b in piece.rstrip(b"\0"))        # Its zeros at the end: the memory's own.
        lines.append("static const unsigned char trial_piece%d[] = {%s};" % (i, body or "0"))
    lines.append("static const struct { unsigned address, bytes; const unsigned char *data; } trial_pieces[] = {")
    lines += ["    {0x%08xu, sizeof(trial_piece%d), trial_piece%d}," % (address, i, i) for i, (address, _) in enumerate(pieces)]
    lines.append("};")
    lines.append("#define TRIAL_HANDLER 0x%08xu" % symbols["handler"])
    lines.append("#define TRIAL_SPEED 0x%08xu" % symbols["run_vitesse"])
    lines.append("struct trial { const char *name; unsigned entry, interrupt, cycles, count; struct { unsigned char reg; unsigned value; } want[20]; };")
    lines.append("static const struct trial cpu_trials[] = {")
    for name, (entry, interrupt, cycles, expected) in want.items():
        pairs = ", ".join("{%d, 0x%08xu}" % (NAMES.index(k), v & 0xffffffff) for k, v in expected.items())
        lines.append('    {"%s", 0x%08xu, %d, %d, %d, {%s}},' % (name, symbols[entry], interrupt, cycles, len(expected), pairs))
    lines.append("};")
    (ROOT / "port" / "PS1" / "essai_mips.h").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("ecrit : port/PS1/essai_mips.h")


def expectations(symbols):
    """What a PlayStation leaves in the registers after each trial (also essai_rec.py's)."""
    return {
        "t_arith": dict(v0=0x12345668, v1=0x12345688, a0=0x12345670, a1=0xfffffff8, a2=0xedcba988, a3=7, t2=1, t3=0,
                        t4=0x23456780, t5=0x0fffffff, t6=0xffffffff, s0=0x468acf00, s1=0xffffffff, s2=0x07ffffff, s3=1, t8=1,
                        k0=0x5608, k1=0x1234a987),
        "t_muldiv": dict(v0=0, v1=0x80000000, a0=0x7fffffff, a1=0x80000000, a2=0x80000000, a3=0, t3=0xffffffff, t4=100,
                         t5=1, t6=-100, t7=0xffffffff, s0=-100, s1=-3, s2=-1, s3=0x7ffffffc, k0=1),
        "t_delay": dict(v0=1, v1=11, a0=8, a1=1000, a2=symbols["back"], a3=symbols["back"] + 12),
        "t_load": dict(v0=0xcafebabe, v1=5, a1=0xcafebabe, a2=0x11110000, a3=9, t2=0x11110000, t3=77, t4=77, t5=0xffffffca,
                       t6=0xca, t7=0xffffbabe, s0=0xbabe, s1=0xbabebe00),
        "t_astride": dict(v0=0x55443322, v1=0x2211ccdd, a1=0xaabb4433, a2=0xadbeef00, a3=0xde),
        "t_trap": dict(v0=1, v1=2, t2=0, a0=0x30, a2=0x20, a3=0x24, t5=0x10, t6=0x80080001, t7=0x14, s0=0x10, s1=0x28,
                       s2=0x2000002c, s3=0x80000030, s4=11),
    }


def main():
    lib = banc.core()
    pieces, symbols = trials()
    ok = True
    want = expectations(symbols)
    for name, expected in want.items():
        begin(lib, pieces, symbols, name)
        stopped = lib.m_run(20000)
        got = registers(lib)
        ok &= check(name, got, expected) and bool(stopped)
        if name == "t_trap":                            # Where the first trap was, and the one in a slot: the branch's address.
            ok &= check("  (adresses)", {"a1": got["a1"] - symbols["t_trap"], "k1": lib.m_word(got["k1"]) >> 26}, {"a1": 0x14, "k1": 4})
    begin(lib, pieces, symbols, "t_interrupt")
    lib.m_interrupt(0)
    stopped = lib.m_run(20000)
    ok &= check("t_interrupt", registers(lib), dict(v0=1, v1=0x401, a0=0x400, s4=1)) and bool(stopped)
    begin(lib, pieces, symbols, "run_c")
    stopped = lib.m_run(4000000)
    ok &= check("c_essai", registers(lib), c_expected()) and bool(stopped)
    print("TOUT EST BON" if ok else "DES ESSAIS SONT FAUX")
    if "entete" in sys.argv[1:] and ok:
        names = {"ARITHMETIQUE": "t_arith", "PRODUITS": "t_muldiv", "BRANCHEMENTS": "t_delay", "CHARGEMENTS": "t_load",
                 "MOTS A CHEVAL": "t_astride", "EXCEPTIONS": "t_trap"}
        table = {said: (entry, 0, 20000, want[entry]) for said, entry in names.items()}
        table["INTERRUPTION"] = ("t_interrupt", 1, 20000, dict(v0=1, v1=0x401, a0=0x400, s4=1))
        table["PROGRAMME C"] = ("run_c", 0, 4000000, c_expected())
        header(pieces, symbols, table)
    if "vitesse" in sys.argv[1:]:
        turns = 3000
        begin(lib, pieces, symbols, "run_vitesse")
        lib.m_set(4, turns)
        start = time.perf_counter()
        while not lib.m_run(200000000):
            pass
        spent = time.perf_counter() - start
        instructions = lib.m_cycles() / 2
        print("vitesse : %.0f millions d'instructions en %.2f s : %.0f millions par seconde sur ce PC" % (instructions / 1e6, spent, instructions / spent / 1e6))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
