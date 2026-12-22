"""GC.XOA (GPL-2.0) : la vitesse de l'interpréteur du Gekko sur ce PC, et ce qu'elle veut dire pour la console.

Quatre programmes longs, chacun d'abord vérifié (ses résultats recalculés ici en Python), puis chronométré :
  1. une boucle d'entiers (chargement, addition, rotation, ou exclusif, rangement, comparaison, branchements),
     assemblée par essais/ppc.py, environ 150 millions d'instructions, le processeur seul (gc_cpu_run) ;
  2. une boucle de virgule flottante et de paires (psq_l, ps_madd, ps_add, ps_mul, lfs, fmadds, fadd, psq_st,
     stfs), environ 120 millions d'instructions, le processeur seul ;
  3. un programme C compilé par Zig pour le Gekko (essais/programmes/vitesse.c : CRC-32, produits de matrices
     d'entiers, calcul sur des nombres simples, tri), environ 150 millions d'instructions, le processeur seul ;
  4. la boucle 1 sur toute la machine (gc_run_frame, demi-image par demi-image), l'interface vidéo réglée en NTSC
     480i qui interrompt deux fois par trame (un gestionnaire à 0x500 acquitte et compte), le décompteur servi.
Pour chacun : millions d'instructions par seconde sur ce PC, l'estimation pour la console (PC / 17, le rapport
mesuré avec PS1.XOA : 258 millions sur le PC, environ 15 sur la console), et ce que cela fait d'un Gekko à 486 MHz
(ici une instruction compte pour un cycle : 486 millions d'instructions par seconde font la vitesse réelle).
Le dernier mot : RÉUSSI (tous les programmes justes, les mesures faites), ou ÉCHEC et les essais faux.
Usage : python essais/essai_vitesse.py [court]   (court : des programmes dix fois plus courts)"""
import ctypes
import struct
import sys
import time
import zlib
from pathlib import Path

import numpy

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import banc  # noqa: E402
import ppc  # noqa: E402

GEKKO_HZ = 486_000_000
CONSOLE = 17                            # the PC / console ratio measured with PS1.XOA
FIELD_CYCLES = 8_108_100                # an NTSC field (59.94 a second) in processor cycles
SHORT = "court" in sys.argv[1:]
MSR_IPL = 0x2032
failures = []
measures = []

INTEGER = """
    start:
        li r9, 0
    outer:
        lis r3, 0x8010
        li r4, 1024
        mtctr r4
    inner:
        lwz r5, 0(r3)
        add r5, r5, r9
        rlwinm r6, r5, 3, 0, 28
        xor r6, r6, r5
        stw r6, 0(r3)
        cmpwi r6, 0
        beq skip
        addi r9, r9, 1
    skip:
        addi r3, r3, 4
        bdnz inner
        addic. r10, r10, -1
        bne outer
        hostcall 0
"""

FLOATING = """
    start:
        lis r7, 0x8000
        lfs f10, 0x100(r7)
    outer:
        lis r3, 0x8010
        lis r5, 0x8020
        li r4, 512
        mtctr r4
    inner:
        psq_l f1, 0(r3), 0, 0
        psq_l f2, 8(r3), 0, 0
        ps_madd f3, f1, f2, f10
        ps_add f4, f3, f1
        ps_mul f5, f4, f2
        lfs f6, 16(r3)
        fmadds f7, f6, f6, f10
        fadd f8, f7, f6
        psq_st f5, 0(r5), 0, 0
        stfs f8, 8(r5)
        addi r3, r3, 8
        addi r5, r5, 16
        bdnz inner
        addic. r10, r10, -1
        bne outer
        hostcall 0
"""

# The external interrupt's handler for measure 4, in real mode at 0x500: DI0's and DI1's INT bits cleared, one
# more at physical 0x1804; SPRG0 to SPRG2 keep r3, r4 and CR.
HANDLER = """
        mtsprg0 r3
        mtsprg1 r4
        mfcr r3
        mtsprg2 r3
        lis r3, 0x0C00
        lhz r4, 0x2030(r3)
        rlwinm r4, r4, 0, 17, 31
        sth r4, 0x2030(r3)
        lhz r4, 0x2034(r3)
        rlwinm r4, r4, 0, 17, 31
        sth r4, 0x2034(r3)
        lwz r4, 0x1804(0)
        addi r4, r4, 1
        stw r4, 0x1804(0)
        mfsprg2 r3
        mtcrf 0xff, r3
        mfsprg0 r3
        mfsprg1 r4
        rfi
"""


def check(name, good, detail=""):
    print("%-62s %s" % (name, "bon" if good else "FAUX : " + str(detail)))
    if not good:
        failures.append(name)
    return bool(good)


def memory(lib, physical, n):
    out = ctypes.create_string_buffer(n)
    lib.m_save(physical, out, n)
    return out.raw


def run_alone(lib, most=4_000_000_000):
    """The processor alone until its host call: (stopped, seconds)."""
    start = time.perf_counter()
    spent = 0
    while spent < most:
        before = lib.m_cpu(10)
        if lib.m_run(100_000_000):
            return True, time.perf_counter() - start
        spent += (lib.m_cpu(10) - before) & 0xFFFFFFFF
    return False, time.perf_counter() - start


def fresh(lib, program, data=()):
    """A new machine, what the IPL leaves, the program at its origin, `data` [(physical, bytes)], DEC far."""
    lib.m_start()
    lib.m_ipl()
    banc.load_program(lib, program)
    for at, raw in data:
        lib.m_load(at, raw, len(raw))
    lib.m_set_spr(22, 0x7FFFFFFF)


def measure(name, instructions, seconds, exceptions):
    rate = instructions / seconds / 1e6
    console = rate / CONSOLE
    measures.append((name, rate, console))
    print("  %s : %.1f millions d'instructions en %.2f s : %.0f millions par seconde sur ce PC ; console estimée"
          " (PC / %d) : %.1f millions par seconde, %.1f %% d'un Gekko à 486 MHz%s"
          % (name, instructions / 1e6, seconds, rate, CONSOLE, console, 100 * console * 1e6 / GEKKO_HZ,
             "" if not exceptions else " (%d exceptions)" % exceptions))
    return rate


# ---------------------------------------------------------------- 1. integers
def integer_model(outer, words):
    """The integer loop in Python: the 1024 words and r9 after `outer` passes."""
    r9 = 0
    words = list(words)
    for _ in range(outer):
        for i in range(1024):
            r5 = (words[i] + r9) & 0xFFFFFFFF
            r6 = (((r5 << 3) | (r5 >> 29)) & 0xFFFFFFF8) ^ r5
            words[i] = r6
            if r6:
                r9 = (r9 + 1) & 0xFFFFFFFF
    return words, r9


def trial_integer(lib):
    program = ppc.assemble(INTEGER, origin=0x80003100)
    start = [(i * 2654435761) & 0xFFFFFFFF for i in range(1024)]
    raw = struct.pack(">1024I", *start)
    fresh(lib, program, [(0x100000, raw)])
    lib.m_set_gpr(10, 3)
    lib.m_go(program.entry, MSR_IPL)
    stopped, _ = run_alone(lib, 10_000_000)
    words, r9 = integer_model(3, start)
    got = list(struct.unpack(">1024I", memory(lib, 0x100000, 4096)))
    check("1. boucle d'entiers : 3 tours égaux au modèle Python (1024 mots, r9)",
          stopped and got == words and lib.m_gpr(9) == r9, "r9 %08X au lieu de %08X" % (lib.m_gpr(9), r9))
    outer = 1500 if SHORT else 15000
    fresh(lib, program, [(0x100000, raw)])
    lib.m_set_gpr(10, outer)
    lib.m_go(program.entry, MSR_IPL)
    stopped, seconds = run_alone(lib)
    check("1. boucle d'entiers : %d tours jusqu'à la fin, sans exception" % outer, stopped and lib.m_cpu(14) == 0
          and lib.m_gpr(10) == 0, "arrêt %s, %d exceptions" % (stopped, lib.m_cpu(14)))
    return measure("1. entiers", lib.m_cpu(9), seconds, lib.m_cpu(14))


# ---------------------------------------------------------------- 2. floating point and paired singles
def trial_floating(lib):
    program = ppc.assemble(FLOATING, origin=0x80003100)
    data = [(0x100, struct.pack(">f", 0.125)), (0x100000, struct.pack(">f", 0.75) * 4200)]
    outer = 2000 if SHORT else 20000
    fresh(lib, program, data)
    lib.m_set_gpr(10, outer)
    lib.m_go(program.entry, MSR_IPL)
    stopped, seconds = run_alone(lib)
    # Every pass computes the same exact values: f5 = ((0.75 x 0.75 + 0.125) + 0.75) x 0.75 = 1.078125 in both
    # halves, f8 = (0.75 x 0.75 + 0.125) + 0.75 = 1.4375.
    want = (struct.pack(">ff", 1.078125, 1.078125) + struct.pack(">f", 1.4375) + bytes(4)) * 512
    got = memory(lib, 0x200000, 16 * 512)
    expected_count = 2 + outer * (4 + 13 * 512 + 2) + 1
    check("2. virgule et paires : %d tours, les valeurs exactes rangées" % outer, stopped and got == want
          and lib.m_cpu(14) == 0, "arrêt %s, %d exceptions" % (stopped, lib.m_cpu(14)))
    check("2. virgule et paires : le compte d'instructions exact (%d)" % expected_count,
          lib.m_cpu(9) == expected_count & 0xFFFFFFFF, lib.m_cpu(9))
    return measure("2. virgule et paires", lib.m_cpu(9), seconds, lib.m_cpu(14))


# ---------------------------------------------------------------- 3. a C program
def c_model(rounds):
    """essais/programmes/vitesse.c in Python: (crc, matrices, singles, sorts)."""
    seed = [12345]

    def nxt():
        seed[0] = (seed[0] * 1664525 + 1013904223) & 0xFFFFFFFF
        return seed[0]

    data = bytearray(nxt() >> 24 for _ in range(16384))
    a = numpy.zeros((16, 16), dtype=numpy.int64)
    b = numpy.zeros((16, 16), dtype=numpy.int64)
    for i in range(16):
        for j in range(16):
            a[i, j] = (nxt() >> 20) - 2048
            b[i, j] = (nxt() >> 20) - 2048
    xs = []
    for _ in range(1024):
        v = (nxt() >> 16) & 0xFFFF
        xs.append(numpy.float32(v) / numpy.float32(256.0))
    x = numpy.array(xs, dtype=numpy.float32)
    y = numpy.zeros(1024, dtype=numpy.float32)
    crc = matrices = sorts = 0
    half = numpy.float32(0.5)
    for r in range(rounds):
        data[r % 16384] ^= (r * 7 + 1) & 0xFF
        crc = zlib.crc32(data, crc)
        a[r % 16, (r // 16) % 16] += 1
        matrices = (matrices + int((a @ b).sum())) & 0xFFFFFFFF
        y = (y * half) + x
        numbers = sorted(nxt() >> 8 for _ in range(64))
        sorts = (sorts + sum(v * (i + 1) for i, v in enumerate(numbers))) & 0xFFFFFFFF
    singles = int(y.view(numpy.uint32).astype(numpy.uint64).sum()) & 0xFFFFFFFF
    return crc, matrices, singles, sorts


def trial_c(lib):
    program = ppc.cc([ppc.PROGRAMMES / "vitesse.c"], flags=("-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"))
    rounds = 100 if SHORT else 1000
    fresh(lib, program, [(0x1800, struct.pack(">I", rounds))])
    lib.m_go(program.entry, MSR_IPL)
    stopped, seconds = run_alone(lib)
    got = struct.unpack(">4I", memory(lib, 0x1804, 16))
    want = c_model(rounds)
    print("  programme C : image de %d octets (code, données, BSS, pile de 64 Kio), %d tours" % (program.size, rounds))
    check("3. programme C : CRC, matrices, nombres simples, tris justes", stopped and got == want,
          "%s au lieu de %s" % (" ".join("%08X" % v for v in got), " ".join("%08X" % v for v in want)))
    return measure("3. programme C (Zig, -O2)", lib.m_cpu(9), seconds, lib.m_cpu(14))


# ---------------------------------------------------------------- 4. the whole machine
def trial_machine(lib):
    program = ppc.assemble(INTEGER, origin=0x80003100)
    handler = ppc.assemble(HANDLER, origin=0x500)
    start = [(i * 2654435761) & 0xFFFFFFFF for i in range(1024)]
    outer = 1500 if SHORT else 15000
    fresh(lib, program, [(0x100000, struct.pack(">1024I", *start)), (0x500, bytes(handler.code)),
                         (0x900, struct.pack(">I", 0x4C000064)), (0x1804, bytes(4))])
    # The video interface as the demonstration sets it (NTSC 480i), its two display interrupts on, the PI's mask.
    for offset, value, size in ((0x00, 0x0F06, 2), (0x04, 0x476901AD, 4), (0x0C, 0x00030018, 4), (0x10, 0x00020019, 4),
                                (0x48, 0x2850, 2), (0x1C, 0x10000000 | (0x00C00000 >> 5), 4),
                                (0x24, 0x10000000 | ((0x00C00000 + 1280) >> 5), 4), (0x30, 0x10010001, 4),
                                (0x34, 0x10000000 | (264 << 16) | 1, 4), (0x02, 0x0001, 2)):
        lib.m_write(0x0C002000 + offset, value, size)
    lib.m_write(0x0C003004, 0x100, 4)
    lib.m_set_gpr(10, outer)
    lib.m_go(program.entry, MSR_IPL | 0x8000)
    fields_before = lib.m_count(0)
    begin = time.perf_counter()
    frames = 0
    while lib.m_frame() and frames < 100000:
        frames += 1
    seconds = time.perf_counter() - begin
    fields = lib.m_count(0) - fields_before
    taken = struct.unpack(">I", memory(lib, 0x1804, 4))[0]
    check("4. toute la machine : la boucle finie, %d demi-images, %d interruptions de la VI" % (fields, taken),
          lib.m_cpu(7) == 1 and lib.m_gpr(10) == 0 and abs(taken - fields) <= 2 and fields > 10,
          "arrêt %d, r10 %d" % (lib.m_cpu(7), lib.m_gpr(10)))
    rate = measure("4. toute la machine (gc_run_frame, la VI qui interrompt)", lib.m_cpu(9), seconds, 0)
    print("  soit %.0f demi-images émulées par seconde sur ce PC quand le programme occupe tout le processeur"
          % (fields / seconds))
    return rate


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    print("la vitesse de l'interpréteur du Gekko (src/gekko.c), toute la machine construite par essais/banc.py")
    lib = banc.core()
    trial_integer(lib)
    trial_floating(lib)
    trial_c(lib)
    trial_machine(lib)
    print()
    print("ce que cela veut dire :")
    print("  le Gekko va à 486 MHz ; la machine compte une instruction par cycle : la vitesse réelle demande 486"
          " millions d'instructions par seconde (le vrai processeur en fait jusqu'à deux par cycle : un jeu peut en"
          " demander plus encore).")
    for name, rate, console in measures:
        busy = FIELD_CYCLES / (console * 1e6)
        print("  %-56s PC %4.0f M/s (%5.1f %% de la vitesse réelle) ; console estimée %4.1f M/s (%.1f %%) :"
              " une demi-image d'un jeu qui occupe tout le processeur y prendrait %.2f s"
              % (name, rate, 100 * rate * 1e6 / GEKKO_HZ, console, 100 * console * 1e6 / GEKKO_HZ, busy))
    if failures:
        print("ÉCHEC : %d essai(s) faux : %s" % (len(failures), " ; ".join(failures)))
        return 1
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main())
