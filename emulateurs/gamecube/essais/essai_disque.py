"""GC.XOA (GPL-2.0) : l'essai d'une image de disque GameCube faite ici, démarrée sans IPL, sur toute la machine du
PC (essais/banc.py).

Le disque (essais/ppc.py, disc) : son en-tête (code de jeu GZZE à nous, le mot magique 0xC2339F3D), bi2.bin, notre
apploader (essais/programmes/apploader.c, compilé par Zig pour le Gekko), le .dol de la mire (essais/mire.py) et une
table des fichiers qui nomme MIRE.BIN, une image de 128 x 96 points en YUV 4:2:2 faite ici. Puis :
  1. gc_boot_disc : l'apploader lancé par le processeur émulé (son entrée, init, main tant qu'il demande des
     lectures, close), ses lectures servies, le .dol chargé par lui, la table des fichiers posée sous le haut de
     l'arène, donc sous bi2.bin qui reste entier, la mémoire basse de l'IPL (l'identité du disque) ;
  2. 60 demi-images : le programme trouve MIRE.BIN dans la table des fichiers, le lit par le lecteur (DI, une
     lecture DMA de 24 576 octets, sa somme CRC-32 rendue), le dessine dans sa mire, compte les demi-images ;
  3. l'image (build/gc-disque.png) comparée point par point à la mire attendue, son bloc venu du disque compris ;
  4. le même disque sans MIRE.BIN (le bloc bleu), puis un disque au mot magique faux (refusé).
Le dernier mot : RÉUSSI, ou ÉCHEC et les essais faux.
Usage : python essais/essai_disque.py"""
import ctypes
import struct
import sys
import time
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import banc  # noqa: E402
import mire  # noqa: E402
import ppc  # noqa: E402

FIELDS = 60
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


def fields_run(lib, n):
    start = time.perf_counter()
    for _ in range(n):
        lib.m_frame()
    return time.perf_counter() - start


def boot(lib, image, name):
    lib.m_start()
    banc.disc_file(lib, image, name)
    return lib.m_boot_disc()


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    print("essai d'une image de disque faite ici, démarrée sans IPL par son apploader")
    built = mire.build()
    block = mire.block_file()
    loader = ppc.default_apploader()
    disc = ppc.disc(built.dol, apploader_bytes=loader, game_code=b"GZZE", maker=b"01",
                    name=b"DISQUE D ESSAI DE LA MIRE", files=[("MIRE.BIN", block)])
    dol_at, fst_at, fst_size, _ = struct.unpack_from(">IIII", disc, 0x420)
    print("  disque de %d octets : apploader de %d octets à 0x2440, .dol de %d octets à 0x%X, table des fichiers de"
          " %d octets à 0x%X, MIRE.BIN de %d octets" % (len(disc), len(loader), len(built.dol), dol_at, fst_size,
                                                         fst_at, len(block)))
    lib = banc.core()

    # 1. The boot without the IPL.
    code = boot(lib, disc, "gc-disque.iso")
    check("gc_boot_disc : code 0", code == 0, code)
    info = [lib.m_boot_info(i) for i in range(16)]
    app_size, app_trailer = struct.unpack_from(">II", loader, 0x14)
    sections = sum(len(d) + (-len(d) % 32) for _, _, d in built.sections)
    reads = 2 + len(built.sections) + 1
    calls = 1 + 1 + (reads + 1) + 1
    print("  compte rendu : %d appels de l'apploader, %d lectures, %d octets lus, entrée 0x%08X, table à 0x%08X"
          % (info[6], info[7], info[8], info[9], info[12]))
    check("un disque, région 1 (Amérique), image NTSC", (info[0], info[1], info[2], info[3]) == (1, 0, 1, 0),
          info[:4])
    check("somme de l'identité du disque (ses 0x20 premiers octets)", info[4] == zlib.crc32(disc[:0x20]),
          "%08X" % info[4])
    check("apploader de %d octets, %d appels" % (app_size + app_trailer, calls), (info[5], info[6]) ==
          (app_size + app_trailer, calls), "%d octets, %d appels" % (info[5], info[6]))
    check("%d lectures demandées (0x420, en-tête du .dol, %d sections, table)" % (reads, len(built.sections)),
          (info[7], info[8]) == (reads, 0x20 + 0x100 + sections + fst_size), "%d lectures, %d octets" % (info[7], info[8]))
    check("l'entrée du jeu : celle du .dol", info[9] == built.entry and lib.m_cpu(0) == built.entry,
          "%08X, pc %08X" % (info[9], lib.m_cpu(0)))
    tty = lib.m_tty() or b""
    check("l'apploader a écrit son rapport (APPLOADER D ESSAI)", b"APPLOADER D ESSAI" in tty, tty[:60])
    fst_mem = (0x817FE000 - fst_size) & ~31             # below bi2.bin, where the arena's top was
    check("la table des fichiers sous bi2.bin, égale au disque", info[12] == fst_mem and
          memory(lib, banc.gc_phys(fst_mem), fst_size) == disc[fst_at:fst_at + fst_size], "%08X" % info[12])
    low = memory(lib, 0, 0x40)
    arena, fst_word = struct.unpack_from(">II", low, 0x34)
    check("mémoire basse : l'identité du disque, l'arène sur la table", low[:0x20] == disc[:0x20] and
          (arena, fst_word) == (fst_mem, fst_mem), "arène %08X, table %08X" % (arena, fst_word))
    check("bi2.bin entier à 0x817FE000, au-dessus de la table", memory(lib, 0x017FE000, 0x2000) == disc[0x440:0x2440])
    same = all(memory(lib, banc.gc_phys(a), len(d)) == d for _, a, d in built.sections)
    check("les sections du .dol en mémoire, chargées par l'apploader", same)

    # 2. The program runs and reads its file through the DI.
    spent = fields_run(lib, FIELDS)
    r = mire.results(lib)
    print("  %d demi-images en %.3f s ; DI : %d commandes, %d lectures, %d octets, %d erreurs"
          % (FIELDS, spent, lib.m_count(24), lib.m_count(25), lib.m_count(26), lib.m_count(27)))
    check("le programme a tourné (MIRE, image prête)", r["magic"] == mire.MAGIC and r["ready"] == 1,
          "%08X, prête %d" % (r["magic"], r["ready"]))
    check("il voit le code du disque à 0x80000000 (GZZE)", r["code"] == struct.unpack(">I", b"GZZE")[0],
          "%08X" % r["code"])
    check("il a trouvé MIRE.BIN et l'a lu par le DI", (r["disc"], r["bytes"]) == (1, len(block)),
          "état %d, %d octets" % (r["disc"], r["bytes"]))
    check("CRC-32 de ce qu'il a lu = celui du fichier (%08X)" % zlib.crc32(block), r["crc"] == zlib.crc32(block),
          "%08X" % r["crc"])
    check("DISR : TCINT, sans erreur", (r["disr"] & 0x14) == 0x10, "%08X" % r["disr"])
    check("le DI a compté une lecture de 24 576 octets, aucune erreur",
          (lib.m_count(25), lib.m_count(26), lib.m_count(27)) == (1, len(block), 0))
    fields = r["fields"]
    check("demi-images comptées par l'interruption : %d sur %d" % (fields, FIELDS), FIELDS - 12 <= fields <= FIELDS,
          fields)

    # 3. The picture.
    image = banc.picture(lib)
    if check("la VI montre une image de 640 x 480", image is not None and image.size == (640, 480)):
        path = banc.OUT / "gc-disque.png"
        image.save(path)
        print("  image écrite : %s" % path)
        for region, worst, off in mire.compare(image, mire.expected(fields, block)):
            check("mire, %s : écart %d, %d points à plus de 1" % (region, worst, off), worst <= 1 and off == 0,
                  "écart %d, %d points" % (worst, off))
        check("la barre du compteur = 4 x %d" % fields, mire.lit_points(image) == min(640, 4 * fields),
              mire.lit_points(image))

    # 4. The same disc without the file, then a disc that is not a GameCube's.
    bare = ppc.disc(built.dol, apploader_bytes=loader, game_code=b"GZZE", maker=b"01", name=b"DISQUE SANS FICHIER")
    code = boot(lib, bare, "gc-disque-sans-fichier.iso")
    fields_run(lib, 20)
    r = mire.results(lib)
    image = banc.picture(lib)
    worst = max(w for _, w, _ in mire.compare(image, mire.expected(r["fields"], None))) if image else 255
    check("sans MIRE.BIN : démarré, fichier absent, le bloc bleu", code == 0 and r["disc"] == 2 and worst <= 1
          and lib.m_count(25) == 0, "code %d, état %d, écart %d" % (code, r["disc"], worst))
    wrong = bytearray(disc)
    wrong[0x1C:0x20] = b"\0\0\0\0"
    code = boot(lib, bytes(wrong), "gc-disque-faux.iso")
    check("mot magique faux : refusé (CE N'EST PAS UN DISQUE GAMECUBE, code 2)", code == 2 and
          lib.m_boot_info(1) == 2, code)
    return finish()


def finish():
    if failures:
        print("ÉCHEC : %d essai(s) faux : %s" % (len(failures), " ; ".join(failures)))
        return 1
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main())
