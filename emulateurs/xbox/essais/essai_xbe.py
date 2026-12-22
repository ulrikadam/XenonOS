"""XBOX.XOA (GPL-2.0): essais/essai_xbe.py, a program made here as a game is, run by the whole machine, then by
XBOX.XOA in the kit's simulator of the console.

essais/programmes/essai_xbe.c (compiled by Zig for the Pentium III, i386 freestanding, linked to the kernel's
exports by essais/xbe.py into an XBE with retail keys) calls DbgPrint, KeQueryPerformanceFrequency and
KeQueryPerformanceCounter, MmAllocateContiguousMemory and MmGetPhysicalAddress, AvSetDisplayMode, NtCreateFile and
NtReadFile (two files of an XISO made here, in folders, one named in other capitals), KeInitializeEvent,
PsCreateSystemThreadEx (a thread that draws half the picture and sets the event), ObReferenceObjectByHandle and
KeWaitForSingleObject (on the event, then on the thread), KeDelayExecutionThread, then HalReturnToFirmware(2).

1. The whole machine (essais/banc.py): the XISO started as a game; every DbgPrint line checked (the CRC-32 of the
   file read, the message, the statuses); each of those kernel functions called; the screen's mode; the picture
   compared point by point with the one computed here, and written as build/xbox-image.png.
2. XBOX.XOA built by the kit (python ../../../sdk/xoa.py build XBOX, from port/): no warning, nothing
   missing at the link, its size and its share of the 4 MiB, its SHA-256.
3. XBOX.XOA run in the kit's simulator with the same XISO as its document: at 3.5 s (the picture shown by
   film_show, 4:3 at the screen's full height) and at the end (its journal: what it was given, the XBE, every
   DbgPrint line, the measures every 5 s, why it stopped; the last screen shows the picture at its own size).

python essais/essai_xbe.py   (from emulateurs/xbox): its results in French, then R\u00c9USSI or what is wrong (exit 0 or 1).
"""
import hashlib
import os
import re
import subprocess
import sys
import time
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import banc  # noqa: E402
import xbe   # noqa: E402
import xiso  # noqa: E402

OUT = banc.OUT / "xbe"
PICTURE = banc.OUT / "xbox-image.png"
PORT = banc.ROOT / "port"
SDK = banc.ROOT.parents[1] / "sdk" / "xoa.py"
MESSAGE = "BONJOUR DEPUIS UN FICHIER DU DISQUE, LU PAR NTREADFILE"
WIDE, HIGH, TILE, FRAME = 640, 480, 64, 4
CALLED = ["DbgPrint", "KeQueryPerformanceFrequency", "KeQueryPerformanceCounter", "MmAllocateContiguousMemory",
          "MmGetPhysicalAddress", "MmIsAddressValid", "AvSetDisplayMode", "NtCreateFile", "NtReadFile", "NtClose", "KeInitializeEvent",
          "PsCreateSystemThreadEx", "ObReferenceObjectByHandle", "KeSetEvent", "KeWaitForSingleObject",
          "ObfDereferenceObject", "KeDelayExecutionThread", "HalReturnToFirmware"]
faults = []


def check(condition, text):
    if not condition:
        faults.append(text)
        print("  FAUX : " + text)
    return condition


def tile_bytes():
    """The tile of media/motif.bin: 64 x 64 points of blue, green, red, unused (0xFF)."""
    out = bytearray()
    for j in range(TILE):
        for i in range(TILE):
            out += bytes(((i * 4) & 255, (j * 4) & 255, ((i ^ j) * 4) & 255, 0xFF))
    return bytes(out)


def expected_picture():
    """The picture essai_xbe.c draws, as an array of 480 x 640 x 3 (red, green, blue)."""
    import numpy
    x = numpy.arange(WIDE)[None, :]
    y = numpy.arange(HIGH)[:, None]
    rgb = numpy.zeros((HIGH, WIDE, 3), dtype=numpy.int64)
    top = y < HIGH // 2
    rgb[:, :, 0] = numpy.where(top, x * 255 // (WIDE - 1), 0)
    rgb[:, :, 1] = numpy.where(top, y * 255 // (HIGH // 2 - 1), 0)
    rgb[:, :, 2] = numpy.where(top, 0x80, 0)
    tile = numpy.frombuffer(tile_bytes(), dtype=numpy.uint8).reshape(TILE, TILE, 4)
    ty = (numpy.arange(HIGH) - HIGH // 2) % TILE
    tx = numpy.arange(WIDE) % TILE
    below = tile[ty[:, None], tx[None, :]]
    for c, k in ((0, 2), (1, 1), (2, 0)):
        rgb[:, :, c] = numpy.where(top, rgb[:, :, c], below[:, :, k])
    edge = (x < FRAME) | (x >= WIDE - FRAME) | (y < FRAME) | (y >= HIGH - FRAME)
    for c in range(3):
        rgb[:, :, c] = numpy.where(edge, 255, rgb[:, :, c])
    return rgb.astype(numpy.uint8)


def the_iso():
    program = xbe.program("essai_xbe", ["essai_xbe.c"])
    files = {"default.xbe": program, "media/motif.bin": tile_bytes(),
             "textes/message.txt": (MESSAGE + "\r\n").encode("ascii"), "media/autre/vide.bin": b"",
             "LISEZ.TXT": b"une image faite par essais/essai_xbe.py\r\n"}
    return xiso.make(files, OUT / "essai_xbe.iso"), program


def essai_machine(lib, iso, program):
    import numpy
    from PIL import Image
    info = xbe.parse(program)
    keys = {"retail": "de detail", "debug": "de developpement", "beta": "beta"}.get(info["kind"], "?")
    print("Le programme : essais/programmes/essai_xbe.c compile pour le Pentium III : XBE de %d octets, cles %s, "
          "%d sections, %d entrees du noyau importees, titre %08X"
          % (len(program), keys, len(info["sections"]), len(info["ordinals"] or ()), info["title_id"]))
    print("Toute la machine (essais/banc.py), l'image build/xbe/essai_xbe.iso demarree comme un jeu :")
    r = banc.run_iso(lib, iso, frames=3000)
    said = [s.rstrip("\r") for s in r["text"].splitlines()]
    print("  demarrage %s ; fin : %s, code %d ; %d images de la machine (%.1f s de son temps) en %.2f s ; "
          "%.2f millions d'instructions ; %d appels du noyau"
          % (banc.BOOT_NAMES[r["boot"]] if r["boot"] < 6 else r["boot"], r["reason_name"], r["code"], r["frames"],
             r["cycles"] / banc.XBOX_CPU_HZ, r["seconds"], r["instructions"] / 1e6, r["calls"]))
    for line in said:
        print("  DbgPrint : " + line)
    check(r["boot"] == 0, "demarrage %d" % r["boot"])
    check(r["state"] == banc.XBOX_ENDED and r["reason"] == banc.XBOX_END_RETURN and r["code"] == 2,
          "fin %s code %d (attendu : RETOUR, HalReturnToFirmware(2))" % (r["reason_name"], r["code"]))
    check(not r["missing"], "fonctions du noyau pas encore ecrites appelees : %r" % r["missing"])
    crc = zlib.crc32(tile_bytes())
    exact = ["ESSAI XBE : DEPART", "ESSAI XBE : KEQUERYPERFORMANCEFREQUENCY 733333333",
             "ESSAI XBE : MMISADDRESSVALID NV2A 1, IMAGE 1, ZERO 0",
             "ESSAI XBE : AVSETDISPLAYMODE 640 X 480, X8R8G8B8, 2560 OCTETS PAR LIGNE",
             "ESSAI XBE : NTCREATEFILE MEDIA\\MOTIF.BIN (1), NTREADFILE 16384 OCTETS, CRC %08X" % crc,
             "ESSAI XBE : MESSAGE.TXT : " + MESSAGE,
             "ESSAI XBE : KEWAITFORSINGLEOBJECT (FIL) 00000000, LE FIL A FAIT 240 LIGNES",
             "ESSAI XBE : IMAGE FINIE, MONTREE 6 S, PUIS HALRETURNTOFIRMWARE ; 0 FAUTES", "XBOX FIN 0"]
    shaped = [r"ESSAI XBE : MMALLOCATECONTIGUOUSMEMORY (8[0-3][0-9A-F]{3}000), PHYSIQUE (0[0-3][0-9A-F]{3}000)",
              r"ESSAI XBE : PSCREATESYSTEMTHREADEX 00000000, FIL NUMERO \d+",
              r"ESSAI XBE : KEWAITFORSINGLEOBJECT \(EVENEMENT\) 00000000, LE FIL A FAIT (\d+) LIGNES",
              r"ESSAI XBE : KEQUERYPERFORMANCECOUNTER \+(\d+) \((\d+) MICROSECONDES DE LA MACHINE\)"]
    for line in exact:
        check(line in said, "il manque la ligne %r" % line)
    found = {}
    for pattern in shaped:
        hit = next((re.fullmatch(pattern, s) for s in said if re.fullmatch(pattern, s)), None)
        found[pattern] = hit
        check(hit is not None, "il manque une ligne de la forme %r" % pattern)
    check(not any("FAUX" in s for s in said), "le programme a dit FAUX")
    check(len(said) == len(exact) + len(shaped), "%d lignes au lieu de %d" % (len(said), len(exact) + len(shaped)))
    half = found[shaped[2]]
    if half:
        check(120 <= int(half.group(1)) <= 240, "le fil avait fait %s lignes a l'evenement" % half.group(1))
    print("  les %d lignes attendues y sont (le CRC-32 de media/motif.bin, %08X, calcule ici)" % (len(said), crc))
    counts = ["%s %d" % (name, lib.m_calls(xbe.EXPORTS[name][0])) for name in CALLED]
    for name in CALLED:
        check(lib.m_calls(xbe.EXPORTS[name][0]) >= 1, "%s n'a pas ete appelee" % name)
    print("  appels du noyau : " + ", ".join(counts))
    shown = banc.display(lib)
    where = found[shaped[0]]
    print("  ecran : %s" % ("adresse physique %08X, %d x %d, %d octets par ligne, format %02X, %d octets par point"
                            % shown if shown else "aucun"))
    check(shown is not None and shown[1:] == (WIDE, HIGH, WIDE * 4, 0x1E, 4) and
          (where is None or shown[0] == int(where.group(2), 16)), "mode de l'ecran %r" % (shown,))
    image = banc.picture(lib)
    if not check(image is not None, "pas d'image"):
        return None
    image.save(PICTURE)
    got = numpy.asarray(image.convert("RGB"), dtype=numpy.int64)
    want = expected_picture().astype(numpy.int64)
    wrong = int(numpy.count_nonzero(numpy.any(got != want, axis=2)))
    check(wrong == 0, "image : %d points differents de l'image calculee ici" % wrong)
    print("  image build/xbox-image.png (%d x %d) : %d points sur %d identiques a l'image calculee ici (degrade en "
          "haut par le fil principal, motif lu sur le disque en bas par le second fil, cadre blanc)"
          % (image.size[0], image.size[1], WIDE * HIGH - wrong, WIDE * HIGH))
    return want


def essai_imports(lib):
    """The loader and the kernel together: an XBE may import the kernel's exports (1 to 378) and nothing else."""
    print("Les numeros importes (xbe.c et kernel_export_address) :")
    code = [{"name": ".text", "va": 0x11000, "data": b"\xCC", "flags": None}]
    for ordinals, good, what in ((list(range(1, 379)), True, "les 378 fonctions du noyau"),
                                 ([1, 379], False, "le numero 379 (aucun noyau ne l'a)"),
                                 ([8, 0x200], False, "0x200, le piege de fin d'un fil du noyau d'ici"),
                                 ([8, 0x3FF], False, "0x3FF, le dernier piege")):
        iso = xiso.make({"default.xbe": xbe.make(code, 0x11000, ordinals=ordinals)}, OUT / "imports.iso")
        lib.m_start()
        lib.m_disc(str(iso).encode())
        boot = lib.m_boot()
        error = lib.m_xbe(9)
        ok = (boot == 0) if good else (boot == 4 and error == 7)
        check(ok, "XBE qui importe %s : demarrage %d, erreur %d" % (what, boot, error))
        print("  un XBE qui importe %s : %s" % (what, "accepte" if boot == 0 else
                                               "refuse (XBOX_BOOT_BAD_XBE, XBOX_XBE_IMPORTS)" if error == 7 else
                                               "demarrage %d, erreur %d" % (boot, error)))


def build_xoa():
    """XBOX.XOA by the kit: (its bytes, the kit's words), or None."""
    print("XBOX.XOA construit par le kit (xoa.py build XBOX, depuis port/) :")
    environment = dict(os.environ, XOA_LANG="fr")
    r = subprocess.run([sys.executable, str(SDK), "build", "XBOX"], cwd=str(PORT), capture_output=True, text=True,
                       encoding="utf-8", errors="replace", env=environment)
    words = r.stdout + r.stderr
    target = PORT / "build" / "XBOX.XOA"
    if not check(r.returncode == 0 and target.is_file(), "XBOX.XOA ne se construit pas :\n" + words):
        return None
    data = target.read_bytes()
    lowered = words.lower()
    check("warning" not in lowered and "avertissement" not in lowered, "le kit a dit un avertissement :\n" + words)
    used = re.search(r"(\d+) Kio sur (\d+) Kio", words)
    check(used is not None and int(used.group(1)) < 4096 and len(data) < 4 << 20,
          "XBOX.XOA trop grand : %d octets, %s" % (len(data), used.group(0) if used else "?"))
    the_map = PORT / "build" / "XBOX.map"
    helpers = []
    if the_map.is_file():
        text = the_map.read_text(encoding="latin-1", errors="replace")
        helpers = [h for h in ("__udivdi3", "__divdi3", "__umoddi3", "__moddi3", "__fixdfdi", "__fixunsdfdi",
                               "__floatdidf", "__floatundidf", "__ashldi3", "__lshrdi3") if h in text]
    check(not helpers, "fonctions de bibliotheque appelees : %s" % ", ".join(helpers))
    for line in words.splitlines():
        if line.strip():
            print("  kit : " + line.strip())
    print("  port/build/XBOX.XOA : %d octets, SHA-256 %s... ; aucun avertissement ; aucune fonction de bibliotheque "
          "(__udivdi3 et les autres) dans sa carte ; %s Kio de memoire sur %s (la pile de 64 Kio en plus)"
          % (len(data), hashlib.sha256(data).hexdigest()[:8], used.group(1) if used else "?",
             used.group(2) if used else "?"))
    return data


def simulate(iso, duration, capture):
    environment = dict(os.environ, XOA_LANG="fr")
    if capture.exists():
        capture.unlink()
    journal = PORT / "build" / "simulateur" / "XBOX-ecran.txt"
    if journal.exists():
        journal.unlink()
    r = subprocess.run([sys.executable, str(SDK), "run", "XBOX", "--document", os.path.relpath(iso, PORT),
                        "--sans-fenetre", "--duree", str(duration), "--capture", os.path.relpath(capture, PORT)],
                       cwd=str(PORT), capture_output=True, text=True, encoding="utf-8", errors="replace",
                       env=environment, timeout=900)
    lines = []
    if journal.is_file():
        lines = [s.rstrip() for s in journal.read_text(encoding="latin-1").splitlines() if s.strip()]
    return r, lines


def essai_simulateur(iso, want):
    import numpy
    from PIL import Image
    print("XBOX.XOA dans le simulateur du kit, l'image build/xbe/essai_xbe.iso comme document :")
    film = OUT / "xoa-film.png"
    r, lines = simulate(iso, 3500, film)
    if check(film.is_file(), "simulateur a 3,5 s : pas de capture\n" + r.stdout + r.stderr):
        image = numpy.asarray(Image.open(film).convert("RGB"), dtype=numpy.int64)
        h, w = image.shape[:2]
        sw = h * 4 // 3
        left = (w - sw) // 2
        region = Image.fromarray(image[:, left:left + sw].astype(numpy.uint8)).resize((WIDE, HIGH), Image.BOX)
        diff = numpy.abs(numpy.asarray(region, dtype=numpy.int64) - want)
        mean = float(diff.mean())
        close = float(numpy.mean(numpy.all(diff <= 32, axis=2)))
        sides = max(int(image[:, :left].max()) if left else 0, int(image[:, left + sw:].max()) if left else 0)
        check(mean < 8.0 and close > 0.95, "simulateur a 3,5 s : l'image montree differe (ecart moyen %.1f, %.1f %% "
              "des points a 32 pres)" % (mean, 100 * close))
        check(sides <= 8, "simulateur a 3,5 s : les bandes des cotes ne sont pas noires (%d)" % sides)
        print("  a 3,5 s (build/xbe/xoa-film.png, %d x %d) : l'image montree par film_show en 4:3 sur toute la hauteur "
              "(%d x %d, bandes noires sur les cotes) ; ramenee a 640 x 480, ecart moyen %.2f niveau, %.1f %% des points "
              "a 32 niveaux pres de l'image calculee ici (le simulateur agrandit de 1,5 en repetant les points ; la puce de "
              "la console lissera)"
              % (w, h, sw, h, mean, 100 * close))
    end = OUT / "xoa-fin.png"
    r, lines = simulate(iso, 11000, end)
    for line in lines:
        print("  journal : " + line)
    tail = [w for w in r.stdout.splitlines() if w.strip()]
    print("  simulateur : " + (" / ".join(tail[-2:]) if tail else "(rien)"))
    crc = zlib.crc32(tile_bytes())
    wanted = ["XBOX - EMULATEUR XBOX, PREMIERE ETAPE",
              "XBOX : DISQUE : DOCUMENT DE %d KO, IMAGE XISO" % (iso.stat().st_size >> 10),
              "XBOX DBG : ESSAI XBE : DEPART",
              "XBOX DBG : ESSAI XBE : NTCREATEFILE MEDIA\\MOTIF.BIN (1), NTREADFILE 16384 OCTETS, CRC %08X" % crc,
              "XBOX DBG : ESSAI XBE : MESSAGE.TXT : " + MESSAGE,
              "XBOX DBG : ESSAI XBE : KEWAITFORSINGLEOBJECT (FIL) 00000000, LE FIL A FAIT 240 LIGNES",
              "XBOX DBG : XBOX FIN 0", "XBOX : FIN : RETOUR AU TABLEAU DE BORD (HALRETURNTOFIRMWARE 2)"]
    for line in wanted:
        check(line in lines, "journal : il manque %r" % line)
    patterns = [r"XBOX : XBE : TITRE 58424F58, CLES DE DETAIL, \d+ SECTIONS, 378 APPELS DU NOYAU RESOLUS",
                r"XBOX : XBE : BASE 00010000, IMAGE \d+ KO, ENTREE 00011000, PILE 64 KO, 5 BIBLIOTHEQUES",
                r"XBOX 5S : \d+ IMAGES, VITESSE \d+ %, \d+ M INSTR/S, \d+ APPELS NOYAU, \d+ FILS",
                r"XBOX : \d+ IMAGES CALCULEES, \d+ MONTREES, \d+ APPELS DU NOYAU"]
    for pattern in patterns:
        check(any(re.fullmatch(pattern, s) for s in lines), "journal : pas de ligne de la forme %r" % pattern)
    check(all(len(s) <= 100 and s.isascii() and s == s.upper() for s in lines),
          "journal : une ligne de plus de 100 signes, ou pas en capitales ASCII")
    print("  journal : %d lignes, toutes en capitales sans accent, 100 signes au plus ; ce qu'il a recu (un document "
          "de %d Ko, une image XISO), le XBE, les lignes DbgPrint, les mesures, la fin : %s"
          % (len(lines), iso.stat().st_size >> 10, "comme attendu" if all(x in lines for x in wanted) else "FAUX"))
    if check(end.is_file(), "simulateur a la fin : pas de capture"):
        image = numpy.asarray(Image.open(end).convert("RGB"), dtype=numpy.int64)
        h, w = image.shape[:2]
        room = h - 140 if h > 140 else h
        x0, y0 = (w - WIDE) // 2, (room - HIGH) // 2 + 10
        part = image[y0:y0 + HIGH, x0:x0 + WIDE]
        worst = int(numpy.abs(part - want).max()) if part.shape[:2] == (HIGH, WIDE) else 999
        check(worst <= 2, "simulateur a la fin : l'image a sa taille differe (%d)" % worst)
        print("  a la fin (build/xbe/xoa-fin.png) : l'ecran de fin montre l'image a sa taille (640 x 480 en %d, %d), "
              "ecart au plus %d niveau(x) de l'image calculee ici, puis la raison de l'arret et B : QUITTER"
              % (x0, y0, worst))


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except (AttributeError, ValueError):
        pass
    began = time.perf_counter()
    OUT.mkdir(parents=True, exist_ok=True)
    iso, program = the_iso()
    lib = banc.core("essai_xbe")
    want = essai_machine(lib, iso, program)
    essai_imports(lib)
    data = build_xoa()
    if data is not None and want is not None:
        essai_simulateur(iso, want)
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
