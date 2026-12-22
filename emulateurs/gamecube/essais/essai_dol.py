"""GC.XOA (GPL-2.0) : l'essai d'un programme .dol fait ici, sur toute la machine du PC (essais/banc.py).

La mire (essais/programmes/mire.c, voir essais/mire.py) est compilée par Zig pour le Gekko
(-target powerpc-freestanding-eabi -mcpu=750, des entiers seulement, sans bibliothèque C), avec crt0.S et
demo_asm.S, liée par ld.lld, et mise dans un .dol de trois sections (code, constantes, données) et une BSS. Puis :
  1. gc_dol_check et gc_boot_dol : les sections en mémoire, la BSS vidée (remplie d'octets 0xA5 avant), le
     processeur à l'entrée, comme l'IPL le laisse, sa base de temps à la date donnée (ce que lit OSGetTime) et
     0x800030D8 à son opposé (le « temps du système » compté depuis l'allumage) ;
  2. 60 demi-images (gc_run_frame) : le programme dessine sa mire dans son XFB, règle l'interface vidéo (NTSC
     480i), compte les demi-images par l'interruption de la VI (vecteur 0x500) et dessine ce compte ;
  3. l'image que montre la VI (gc_vi_picture, gc_vi_row) écrite dans build/gc-xfb.png et comparée point par point
     à la mire attendue, calculée ici (essais/mire.py : la conversion BT.601 en virgule flottante ; un point peut
     différer de 1) ; la barre du compteur égale au compte que le programme a laissé.
Le dernier mot : RÉUSSI, ou ÉCHEC et les essais faux.
Usage : python essais/essai_dol.py"""
import ctypes
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import banc  # noqa: E402
import mire  # noqa: E402

FIELDS = 60
DATE = 851990400                        # 31 December 2026 at 0 h, in seconds since 1 January 2000
TB_HZ = 40500000
failures = []


def check(name, good, detail=""):
    print("%-62s %s" % (name, "bon" if good else "FAUX : " + str(detail)))
    if not good:
        failures.append(name)
    return bool(good)


def memory(lib, physical, n):
    out = ctypes.create_string_buffer(n)
    lib.m_save(physical, out, n)
    return out.raw


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    print("essai d'un programme .dol fait ici : la mire (essais/programmes/mire.c)")
    built = mire.build()
    print("  compilée par Zig : zig cc %s %s, %d fichiers, puis ld.lld"
          % (" ".join(mire.TARGET), " ".join(mire.FLAGS[:2]), len(mire.SOURCES)))
    print("  .dol de %d octets : %s ; BSS 0x%08X (%d octets, pile comprise) ; entrée 0x%08X"
          % (len(built.dol), ", ".join("%s 0x%08X (%d octets)" % (n, a, len(d)) for n, a, d in built.sections),
             built.bss[0], built.bss[1], built.entry))
    lib = banc.core()
    lib.m_start()
    lib.m_config(0, 0, 2, DATE)                         # NTSC, French, the date

    # 1. The .dol accepted and loaded as the IPL would leave it.
    dol = built.dol
    check("gc_dol_check : 3 sections", lib.m_dol_check(dol, len(dol)) == 3, lib.m_dol_check(dol, len(dol)))
    bss_at, bss_bytes = banc.gc_phys(built.bss[0]), built.bss[1]
    lib.m_load(bss_at, b"\xA5" * bss_bytes, bss_bytes)
    code = lib.m_boot_dol(dol, len(dol))
    check("gc_boot_dol : code 0", code == 0, code)
    info = [lib.m_boot_info(i) for i in range(16)]
    check("compte rendu : .dol, 3 sections, entrée", (info[0], info[10], info[9]) == (2, 3, built.entry),
          "sorte %d, %d sections, entrée %08X" % (info[0], info[10], info[9]))
    same = all(memory(lib, banc.gc_phys(a), len(d)) == d for _, a, d in built.sections)
    check("les trois sections en mémoire, octet pour octet", same)
    check("la BSS vidée (%d octets remplis de 0xA5 avant)" % bss_bytes, memory(lib, bss_at, bss_bytes) == bytes(bss_bytes))
    check("le processeur à l'entrée, MSR de l'IPL (0x2032)", (lib.m_cpu(0), lib.m_cpu(1)) == (built.entry, 0x2032),
          "pc %08X, MSR %08X" % (lib.m_cpu(0), lib.m_cpu(1)))
    tb = lib.m_cpu(11) | (lib.m_cpu(12) << 32)
    adjust = struct.unpack(">Q", memory(lib, 0x30D8, 8))[0]
    check("base de temps = la date (OSGetTime), 0x800030D8 = son opposé",
          tb == DATE * TB_HZ and (tb + adjust) & 0xFFFFFFFFFFFFFFFF == 0, "%016X, %016X" % (tb, adjust))

    # 2. The program runs: FIELDS fields of the whole machine.
    start = time.perf_counter()
    for _ in range(FIELDS):
        lib.m_frame()
    spent = time.perf_counter() - start
    r = mire.results(lib)
    check("le programme a tourné (MIRE, image prête)", r["magic"] == mire.MAGIC and r["ready"] == 1,
          "%08X, prête %d" % (r["magic"], r["ready"]))
    check("ses données (.data) et sa BSS justes", (r["data"], r["bss"]) == (mire.DATA_SUM, mire.CRC_TABLE_1),
          "%08X %08X" % (r["data"], r["bss"]))
    check("sans disque : pas de table des fichiers (0x80000038 = 0)", (r["disc"], r["fst"]) == (0, 0),
          "disque %d, table %08X" % (r["disc"], r["fst"]))
    fields = r["fields"]
    check("demi-images comptées par l'interruption : %d sur %d" % (fields, FIELDS), FIELDS - 10 <= fields <= FIELDS,
          fields)
    check("le compte dessiné est le compte", r["drawn"] == fields, "%d et %d" % (r["drawn"], fields))
    exceptions, last = lib.m_cpu(14), lib.m_cpu(15)
    print("  %d exceptions prises, la dernière au vecteur 0x%X ; %d instructions ; %.3f s pour %d demi-images"
          % (exceptions, last, lib.m_cpu(9), spent, FIELDS))
    check("les exceptions sont celles de la VI (0x500) et du décompteur (0x900)", last in (0x500, 0x900)
          and exceptions >= fields, "%d, dernière 0x%X" % (exceptions, last))

    # 3. The picture.
    image = banc.picture(lib)
    if not check("la VI montre une image", image is not None):
        return finish()
    path = banc.OUT / "gc-xfb.png"
    image.save(path)
    print("  image écrite : %s" % path)
    check("640 x 480 points", image.size == (640, 480), image.size)
    want = mire.expected(fields, None)
    for region, worst, off in mire.compare(image, want):
        check("mire, %s : écart %d, %d points à plus de 1" % (region, worst, off), worst <= 1 and off == 0,
              "écart %d, %d points" % (worst, off))
    lit = mire.lit_points(image)
    check("la barre du compteur : %d points blancs = 4 x %d" % (lit, fields), lit == min(640, 4 * fields), lit)
    rgb = image.convert("RGB")
    colours = [rgb.getpixel((40 + 80 * i, 60)) for i in range(8)]
    good = all(all(abs(a - b) <= 3 for a, b in zip(c, w)) for c, w in zip(colours, mire.BARS))
    check("les huit barres à 3 près de leurs couleurs voulues", good,
          " ".join("%02X%02X%02X" % c for c in colours))
    return finish()


def finish():
    if failures:
        print("ÉCHEC : %d essai(s) faux : %s" % (len(failures), " ; ".join(failures)))
        return 1
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main())
