"""PS1.XOA: the translated processor (src/rec.c, its code run by the model of the console's processor, ppc_sim.c)
against the interpreter (src/cpu.c), which must give the very same machine, cycle for cycle.
- the processor's trials (essais/mips, as essai_cpu.py), run translated;
- programs drawn at random (arithmetic, shifts, products, loads and stores aligned or not and astride, jumps and
  their slots, the geometry engine, exceptions, interrupts, code written over while it runs), each run twice from
  the same state, interpreted then translated: every register, the main memory and the scratchpad compared;
- a game (one of the user's, work/ps1/jeux, never published): the picture's memory, the main memory and the
  processor compared after every picture.
No name of a game is printed. Usage: python essais/essai_rec.py [programmes N] [jeu image.bin images [presses]]"""
import ctypes
import hashlib
import random
import struct
import sys
import time
from pathlib import Path

import banc
import essai_cpu

ROOT = Path(__file__).resolve().parent.parent
STATE = ctypes.c_uint32 * 108


def state(lib):
    s = STATE()
    lib.m_cpu_state(ctypes.byref(s))
    return list(s)


def memory_hash(lib):
    ram = ctypes.string_at(lib.m_ram(), 0x200000)
    scratch = ctypes.string_at(lib.m_scratch(), 0x400)
    return hashlib.sha256(ram + scratch).hexdigest()


# ---------------------------------------------------------------- the processor's trials, translated
def cpu_trials(lib):
    pieces, symbols = essai_cpu.trials()
    want = essai_cpu.expectations(symbols)
    ok = True
    for name, expected in want.items():
        essai_cpu.begin(lib, pieces, symbols, name)
        assert lib.m_rec(8), "le traducteur ne demarre pas"
        stopped = lib.m_rec_run(20000)
        got = essai_cpu.registers(lib)
        ok &= essai_cpu.check(name, got, expected) and bool(stopped)
    essai_cpu.begin(lib, pieces, symbols, "t_interrupt")
    assert lib.m_rec(8), "le traducteur ne demarre pas"
    lib.m_interrupt(0)
    stopped = lib.m_rec_run(20000)
    ok &= essai_cpu.check("t_interrupt", essai_cpu.registers(lib), dict(v0=1, v1=0x401, a0=0x400, s4=1)) and bool(stopped)
    essai_cpu.begin(lib, pieces, symbols, "run_c")
    assert lib.m_rec(8), "le traducteur ne demarre pas"
    stopped = lib.m_rec_run(4000000)
    ok &= essai_cpu.check("c_essai", essai_cpu.registers(lib), essai_cpu.c_expected()) and bool(stopped)
    lib.m_rec_off()
    return ok


# ---------------------------------------------------------------- programs drawn at random
CODE, DATA, SCRATCH, PORTS = 0x80010000, 0x80100000, 0x1f800100, 0x1f801000
POINTERS = {17: DATA, 18: SCRATCH, 19: CODE, 20: PORTS}             # s1-s4: never written by the programs.
TARGETS = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 21, 22, 23, 24, 25, 28, 29, 30, 31]


def r_type(rs, rt, rd, sa, fn):
    return (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | fn


def i_type(op, rs, rt, imm):
    return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xffff)


def program(rng, gte):
    words = []
    n = rng.randint(20, 70)
    for i in range(n):
        left = n - i
        pick = rng.random()
        rd, rs, rt = rng.choice(TARGETS), rng.randrange(32), rng.randrange(32)
        if pick < 0.30:
            fn = rng.choice([0x20, 0x21, 0x21, 0x22, 0x23, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2a, 0x2b, 0x00, 0x02, 0x03, 0x04, 0x06, 0x07])
            words.append(r_type(rs, rt, rd, rng.randrange(32), fn))
        elif pick < 0.36:
            words.append(r_type(rs, rt, 0, 0, rng.choice([0x18, 0x19, 0x1a, 0x1b, 0x11, 0x13])))
            if rng.random() < 0.7:
                words.append(r_type(0, 0, rng.choice(TARGETS), 0, rng.choice([0x10, 0x12])))
        elif pick < 0.52:
            op = rng.choice([0x08, 0x09, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f])
            words.append(i_type(op, rs, rd, rng.choice([rng.randrange(0x10000), rng.randrange(-8, 8), 0x7fff, 0x8000])))
        elif pick < 0.70:
            base = rng.choice([17, 17, 17, 18, 18, 19, 20] if rng.random() < 0.97 else [rs])
            off = rng.randrange(-64, 64) if base != 20 else rng.choice([0, 4, 8, 0x14, 0x60])
            if base == 19:
                off = rng.randrange(0, 4 * n + 8)
            op = rng.choice([0x20, 0x21, 0x22, 0x23, 0x23, 0x24, 0x25, 0x26])
            if rng.random() < 0.85:
                off &= ~(3 if op == 0x23 else 1 if op in (0x21, 0x25) else 0)
            words.append(i_type(op, base, rd, off))
        elif pick < 0.82:
            base = rng.choice([17, 17, 18, 18, 19] if rng.random() < 0.98 else [20])
            off = rng.randrange(-64, 64) if base != 19 else rng.randrange(4 * (i + 2), 4 * n + 8)
            if base == 20:
                off = rng.choice([0, 4, 8, 0x60])
            op = rng.choice([0x28, 0x29, 0x2a, 0x2b, 0x2b, 0x2e])
            if rng.random() < 0.85:
                off &= ~(3 if op == 0x2b else 1 if op == 0x29 else 0)
            if base == 19 and op != 0x2b:
                op, off = 0x2b, off & ~3
            value = rt if base != 19 else 0                         # Code written over: with a NOP.
            words.append(i_type(op, base, value, off))
        elif pick < 0.92 and left > 3:
            kind = rng.random()
            dist = rng.randint(1, min(6, left - 1))
            if kind < 0.55:
                op = rng.choice([0x04, 0x05, 0x06, 0x07])
                words.append(i_type(op, rs, rt if op < 6 else 0, dist))
            elif kind < 0.75:
                words.append(i_type(0x01, rs, rng.choice([0x00, 0x01, 0x10, 0x11]), dist))
            elif kind < 0.85:
                words.append(((0x03 if rng.random() < 0.5 else 0x02) << 26) | (((CODE + 4 * (i + dist + 1)) >> 2) & 0x03ffffff))
            else:
                words.append(r_type(19, 0, rng.choice([0, 31, rd]), 0, 0x09 if rng.random() < 0.5 else 0x08))
            slot = rng.random()                                     # The slot: anything but a jump.
            if slot < 0.3:
                words.append(i_type(0x23, 17, rng.choice(TARGETS), 4 * rng.randrange(-8, 8)))
            elif slot < 0.5:
                words.append(i_type(0x2b, 17, rng.randrange(32), 4 * rng.randrange(-8, 8)))
            else:
                words.append(r_type(rng.randrange(32), rng.randrange(32), rng.choice(TARGETS), 0, 0x21))
        elif pick < 0.96 and gte:
            g = rng.random()
            if g < 0.25:
                words.append(i_type(0x12, 4, rs, 0) | (rng.randrange(32) << 11))           # MTC2
            elif g < 0.45:
                words.append(i_type(0x12, 0, rd, 0) | (rng.randrange(32) << 11))           # MFC2
            elif g < 0.55:
                words.append(i_type(0x12, 6, rs, 0) | (rng.randrange(32) << 11))           # CTC2
            elif g < 0.65:
                words.append(i_type(0x12, 2, rd, 0) | (rng.randrange(32) << 11))           # CFC2
            elif g < 0.85:
                words.append(0x4a000000 | rng.choice([0x0180001, 0x0280030, 0x0400012, 0x0486012, 0x0c00006, 0x0a00428,
                                                      0x0d80013, 0x0f8002a, 0x168002e, 0x170003d]))
            else:
                words.append(i_type(rng.choice([0x32, 0x3a]), 17, rng.randrange(32), 4 * rng.randrange(-8, 8)))
        else:
            words.append(rng.choice([0, 0, 0x0000000c, i_type(0x10, 0, rd, 0) | (rng.choice([12, 13, 14]) << 11)]))
    words.append(0x08000000 | ((CODE >> 2) & 0x03ffffff))              # Round again.
    words.append(0)
    return words


HANDLER = [0x401a7000, 0x277b0001, 0x275a0004, 0x03400008, 0x42000010]   # mfc0 k0,EPC; addiu k1,1; addiu k0,4; jr k0; rfe


def setup(lib, rng_seed, words, gte, interrupts):
    rng = random.Random(rng_seed)
    lib.m_start(0)
    code = struct.pack("<%dI" % len(words), *words)
    lib.m_put(CODE, code, len(code))
    handler = struct.pack("<5I", *HANDLER)
    lib.m_put(0x80000080, handler, len(handler))
    data = bytes(rng.randrange(256) for _ in range(512))
    lib.m_put(DATA - 256, data, len(data))
    scratch = bytes(rng.randrange(256) for _ in range(512))
    lib.m_put(0x1f800000, scratch, len(scratch))
    lib.m_go(CODE, 0, 0x801ff000)
    for r in range(1, 32):
        lib.m_set(r, POINTERS.get(r, rng.choice([rng.randrange(1 << 32), rng.randrange(-4, 4) & 0xffffffff, 0x80000000, 0x7fffffff])))
    lib.m_set(26, 0)
    lib.m_set(27, 0)
    sr = (0x40000000 if gte else 0) | (0x401 if interrupts else 0)
    lib.m_cop0_set(12, sr)
    if interrupts:
        lib.m_put(0x1f801074, b"\xff\x07\x00\x00", 4)


def run_program(lib, seed, translated):
    rng = random.Random(seed)
    gte, interrupts = rng.random() < 0.5, rng.random() < 0.4
    words = program(rng, gte)
    setup(lib, seed * 7 + 1, words, gte, interrupts)
    if translated:
        assert lib.m_rec(8), "le traducteur ne demarre pas"
    else:
        lib.m_rec_off()
    for k in range(6):
        lib.m_run_all(rng.randrange(200, 3000))
        if interrupts and k == 2:
            lib.m_interrupt(rng.randrange(7))
    result = (state(lib), memory_hash(lib))
    lib.m_rec_off()
    return result, words


def random_programs(lib, count):
    bad = 0
    started = time.perf_counter()
    for seed in range(count):
        (want, want_mem), words = run_program(lib, seed, False)
        (got, got_mem), _ = run_program(lib, seed, True)
        if want != got or want_mem != got_mem:
            bad += 1
            if bad <= 5:
                names = essai_cpu.NAMES + ["hi", "lo", "pc", "next_pc", "branch", "load_reg", "load_value", "cycles",
                                           "SR", "CAUSE", "EPC", "BADVADDR"] + ["d%d" % i for i in range(32)] + ["c%d" % i for i in range(32)]
                diff = ["%s %08x/%08x" % (names[i], want[i], got[i]) for i in range(108) if want[i] != got[i]]
                print("programme %d : DIFFERENT : %s%s" % (seed, ", ".join(diff[:8]), "" if want_mem == got_mem else ", MEMOIRE"))
                print("  " + " ".join("%08x" % w for w in words[:40]))
    print("programmes au hasard : %d, %d différents, en %.1f s" % (count, bad, time.perf_counter() - started))
    return bad == 0


# ---------------------------------------------------------------- a game, picture by picture
def game(lib, image, frames, presses):
    head = image.read_bytes()[:2352 * 5]
    raw = head[:12] == bytes([0]) + bytes([255]) * 10 + bytes([0])
    each = 2352 if raw else 2048
    text = head[4 * each + (24 if raw else 0):][:96]
    region = ord("A") if b"Amer" in text else ord("E") if b"Euro" in text else ord("I")
    bios = (ROOT / "bios" / "scph5502.bin").read_bytes()

    def run(translated):
        lib.m_start(0)
        lib.m_bios(bios, 0x80000)
        lib.m_disc(str(image).encode(), 1 if raw else 0, image.stat().st_size // each, region)
        lib.m_reset()
        if translated:
            assert lib.m_rec(32), "le traducteur ne demarre pas"
        else:
            lib.m_rec_off()
        out = []
        started = time.perf_counter()
        for frame in range(1, frames + 1):
            held = 0
            for a, b, bit, hold in presses:
                if a <= frame < b and (hold == "h" or (hold == "1" and frame - a < 6) or (not hold and (frame - a) % 60 < 6)):
                    held |= 1 << bit
            lib.m_buttons(0, held)
            lib.m_frame()
            vram = ctypes.string_at(lib.m_vram(), 1024 * 512 * 2)
            out.append(hashlib.sha256(vram + ctypes.string_at(lib.m_ram(), 0x200000)).hexdigest()[:16] + "%08x" % state(lib)[39])
        spent = time.perf_counter() - started
        lib.m_rec_counts(ctypes.byref(counts))
        lib.m_rec_off()
        return out, spent

    counts = (ctypes.c_uint32 * 6)()

    want, t_interp = run(False)
    before = lib.m_sim_executed()
    got, t_rec = None, 0.0
    lib.m_start(0)
    got, t_rec = run(True)
    first = next((i for i, (a, b) in enumerate(zip(want, got)) if a != b), None)
    executed = lib.m_sim_executed() - before
    print("jeu : %d images ; interprète %.1f s, traduit (modèle du PowerPC) %.1f s" % (frames, t_interp, t_rec))
    print("      blocs %d, mots de code %d, vidages %d, instructions interprétées %d, entrées %d, pages réécrites %d"
          % tuple(counts))
    print("      instructions PowerPC %d, soit %d par image" % (executed, executed // max(frames, 1)))
    if first is None:
        print("      les %d images sont identiques (image, mémoire, cycles)" % frames)
        return True
    print("      DIFFERENT à partir de l'image %d" % (first + 1))
    return False


def main():
    lib = banc.core()
    args = sys.argv[1:]
    ok = True
    if not args or "processeur" in args:
        ok &= cpu_trials(lib)
    if not args or "programmes" in args:
        count = int(args[args.index("programmes") + 1]) if "programmes" in args and len(args) > args.index("programmes") + 1 else 2000
        ok &= random_programs(lib, count)
    if "jeu" in args:
        at = args.index("jeu")
        presses = []
        if len(args) > at + 3 and args[at + 3]:
            for p in args[at + 3].split(","):
                span, bit, *how = p.split(":")
                a, b = (int(v) for v in span.split("-"))
                presses.append((a, b, int(bit), how[0] if how else ""))
        ok &= game(lib, Path(args[at + 1]), int(args[at + 2]), presses)
    print("TOUT EST BON" if ok else "DES ESSAIS SONT FAUX")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
