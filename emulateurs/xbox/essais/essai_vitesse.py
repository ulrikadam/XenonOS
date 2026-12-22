"""XBOX.XOA (GPL-2.0): essais/essai_vitesse.py, the interpreter's speed on long loops, measured on this PC.

essais/programmes/boucle.c is built six times (-DPARTIE=0 to 5), each an XBE on its own XISO, each started by the
whole machine (essais/banc.py, built with -O2 as XBOX.XOA is): the shortest loop (DEC ECX / JNZ, 300 million
instructions), the CRC-32 of 1 MiB by a table (ordinary integer C), 1 MiB of words read and written, the x87 in
double precision, SSE (MULPS, ADDPS), and a kernel call (KeGetCurrentIrql). Each part is run three times and its
fastest run kept: the instructions the machine counted, the PC's time, millions of instructions a second. Each
part's result (said by DbgPrint) is checked against the same computation made here, so that a fast but wrong
interpreter could not pass.

Then what it means: the console estimated (the PC divided by 17, the ratio PS1.XOA's interpreter measured on the
console: 258 M instructions a second on this PC, about 15 there; an estimate, not a measure), against a real Xbox's
Pentium III at 733 MHz (733 million cycles a second; the machine counts one instruction a cycle).

python essais/essai_vitesse.py   (from emulateurs/xbox): its results in French, then R\u00c9USSI or what is wrong (exit 0 or 1).
"""
import struct
import sys
import time
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import banc  # noqa: E402
import xbe   # noqa: E402
import xiso  # noqa: E402

OUT = banc.OUT / "vitesse"
CONSOLE_SLOWER = 17
P3_HZ = 733.333e6
RUNS = 3
PARTS = [(0, "DEC ECX / JNZ, 150 millions de tours (la boucle la plus courte)"),
         (1, "CRC-32 d'1 Mio par une table, 48 fois (du C ordinaire sur des entiers)"),
         (2, "1 Mio de mots lus et ecrits, 192 fois (la memoire)"),
         (3, "x87 en double precision, 40 millions de tours"),
         (4, "SSE : 1024 flottants 4 par 4 (MULPS, ADDPS), 12 000 fois"),
         (5, "un appel du noyau (KeGetCurrentIrql), 3 millions de fois")]
faults = []


def check(condition, text):
    if not condition:
        faults.append(text)
        print("  FAUX : " + text)
    return condition


def expected(part):
    """What boucle.c says for each part, computed here."""
    import numpy
    if part == 0:
        return "BOUCLE 0 RESULTAT 0"
    if part == 1:
        block = (numpy.arange(256 * 1024, dtype=numpy.uint64) * 2654435761 & 0xFFFFFFFF).astype("<u4").tobytes()
        crc = 0
        for _ in range(48):
            crc = zlib.crc32(block, crc)
        return "BOUCLE 1 RESULTAT %08X" % crc
    if part == 2:
        words = numpy.arange(256 * 1024, dtype=numpy.uint32)
        for r in range(192):
            words = words * numpy.uint32(3) + (words >> numpy.uint32(5)) + numpy.uint32(r)
        total = numpy.bitwise_xor.reduce(words + numpy.arange(256 * 1024, dtype=numpy.uint32))
        return "BOUCLE 2 RESULTAT %08X" % int(total)
    if part == 3:
        d = 0.0
        for i in range(4000000):
            d = d * 0.99999 + 0.001 * float(i & 7)
        return "BOUCLE 3 RESULTAT %016X" % struct.unpack("<Q", struct.pack("<d", d))[0]
    if part == 4:
        i = numpy.arange(1024)
        fa = (i & 63).astype(numpy.float32) * numpy.float32(0.25)
        fb = (i % 10).astype(numpy.float32) * numpy.float32(0.001)
        for _ in range(12000):
            fa = fa * numpy.float32(0.999) + fb
        total = 0
        for bits in fa.view(numpy.uint32):
            total = (total * 31 + int(bits)) & 0xFFFFFFFF
        return "BOUCLE 4 RESULTAT %08X" % total
    return "BOUCLE 5 RESULTAT 0"


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except (AttributeError, ValueError):
        pass
    began = time.perf_counter()
    OUT.mkdir(parents=True, exist_ok=True)
    lib = banc.core("vitesse")
    rows = []
    print("La machine entiere (src/*.c en -O2, comme XBOX.XOA), chaque partie lancee %d fois, la plus rapide gardee :"
          % RUNS)
    for part, title in PARTS:
        program = xbe.program("boucle%d" % part, ["boucle.c"], defines=["PARTIE=%d" % part])
        iso = xiso.make({"default.xbe": program}, OUT / ("boucle%d.iso" % part))
        want = expected(part)
        best = None
        for _ in range(RUNS):
            r = banc.run_iso(lib, iso, frames=1000000)
            said = [s.strip() for s in r["text"].splitlines() if s.strip()]
            check(r["reason"] == banc.XBOX_END_RETURN and "XBOX FIN 0" in said,
                  "partie %d : fin %s code %d" % (part, r["reason_name"], r["code"]))
            check(want in said, "partie %d : %r au lieu de %r" % (part, [s for s in said if s.startswith("BOUCLE")],
                                                                    want))
            if best is None or r["seconds"] < best["seconds"]:
                best = r
        mips = best["instructions"] / best["seconds"] / 1e6
        calls = best["calls"]
        rows.append((part, title, best["instructions"], best["seconds"], mips, calls))
        print("  %d. %s :" % (part, title))
        print("     %s instructions en %.3f s : %.1f M instructions par seconde sur ce PC ; console : environ %.1f M/s "
              "(estimation) ; resultat %s (juste)" % (format(best["instructions"], ",").replace(",", " "),
                                                      best["seconds"], mips, mips / CONSOLE_SLOWER,
                                                      want.split("RESULTAT ")[1]))
        if part == 5:
            per_call = best["seconds"] / max(calls, 1) * 1e9
            print("     %d appels du noyau : %.0f ns chacun sur ce PC (boucle comprise), environ %.1f microsecondes sur "
                  "la console (estimation) ; %.1f millions d'appels par seconde sur ce PC"
                  % (calls, per_call, per_call * CONSOLE_SLOWER / 1000, calls / best["seconds"] / 1e6))
    loop = rows[0][4]
    typical = rows[1][4]
    print()
    print("Ce que cela veut dire (la boucle longue, partie 0, et le C ordinaire, partie 1) :")
    for name, mips in (("la boucle DEC/JNZ", loop), ("le CRC-32 en C", typical)):
        console = mips / CONSOLE_SLOWER
        print("  %s : %.1f M instructions/s sur ce PC, %.1f %% d'un Pentium III a 733 MHz (733 M instructions/s en "
              "comptant une instruction par cycle, comme la machine) ;" % (name, mips, 100 * mips * 1e6 / P3_HZ))
        print("    sur la console (ce PC divise par %d, estimation, pas une mesure) : environ %.1f M/s, %.2f %% d'un "
              "Pentium III : un jeu qui occupe tout le processeur de la Xbox irait environ %.0f fois moins vite que "
              "sur une Xbox (une image de 1/60 s en demanderait environ %.1f s)"
              % (CONSOLE_SLOWER, console, 100 * console * 1e6 / P3_HZ, P3_HZ / (console * 1e6),
                 P3_HZ / (console * 1e6) / 60))
    slowest = min(rows[:5], key=lambda row: row[4])
    fastest = max(rows[:5], key=lambda row: row[4])
    print("  selon le code : de %.1f M/s (partie %d) a %.1f M/s (partie %d) sur ce PC"
          % (slowest[4], slowest[0], fastest[4], fastest[0]))
    print("  l'interpreteur sert a verifier ; pour jouer, il faudra le traducteur x86 vers PowerPC (l'etape suivante),"
          " et meme traduit, la vitesse d'une vraie Xbox n'est pas promise : elle sera mesuree")
    check(loop > 20.0, "la boucle ne fait que %.1f M/s" % loop)
    print("(en %.0f s)" % (time.perf_counter() - began))
    print()
    if faults:
        print("CE QUI EST FAUX (%d) :" % len(faults))
        for f in faults[:40]:
            print("  - " + f)
        sys.exit(1)
    print("R\u00c9USSI")
    sys.exit(0)


if __name__ == "__main__":
    main()
