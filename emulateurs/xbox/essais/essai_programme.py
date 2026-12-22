"""XBOX.XOA (GPL-2.0): the trial of the whole machine and of the console program (essais/essai_programme.py), which
needs every part (src/*.c):

- bonjour: built, put as default.xbe on an XISO, started as a game (banc.run_iso): its text holds "BONJOUR DE LA
  XBOX" and "XBOX FIN 0", it ends by HalReturnToFirmware(2), the screen's mode is 640 x 480, 2560 bytes a row,
  X8R8G8B8, its picture (build/programmes/bonjour.png) has the eight bars and the white frame;
- vitesse: its results compared with the same computed in Python (CRC-32, the sort, single and double precision),
  the instructions the machine ran and the PC's time: millions of instructions a second on this PC, and an estimate
  for the console (17 times fewer: an estimate, as PS1.XOA's interpreter measured it);
- XBOX.XOA built by the kit (xoa.py build, from port/: its size and its share of the 4 MiB), then run in the kit's
  simulator of the console on this PC with bonjour's image as its document: its last screen
  (build/programmes/bonjour-xoa.png) must show the bars.

python essais/essai_programme.py   (from emulateurs/xbox): its results in French, then TOUT EST BON or DES ESSAIS SONT FAUX
(exit code 0 or 1).
"""
import os
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import banc  # noqa: E402
import xbe   # noqa: E402
import xiso  # noqa: E402

OUT = xbe.OUT
PORT = banc.ROOT / "port"
SDK = banc.ROOT.parents[1] / "sdk" / "xoa.py"
CONSOLE_SLOWER = 17             # PS1.XOA's interpreter: 258 M instructions/s on this PC, about 15 on the console
BARS = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0), (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]
BAR_NAMES = ["blanc", "jaune", "cyan", "vert", "magenta", "rouge", "bleu", "noir"]
faults = []


def check(condition, text):
    if not condition:
        faults.append(text)
        print("  FAUX : " + text)
    return condition


def bars_in_row(image, y):
    """The eight bars found in order along the row y (runs of 20 points at least of each colour, a few levels off)."""
    width = image.size[0]
    row = [image.getpixel((x, y))[:3] for x in range(width)]
    runs, start = [], 0
    for x in range(1, width + 1):
        if x == width or row[x] != row[start]:
            runs.append((row[start], x - start))
            start = x
    wanted = 0
    for colour, length in runs:
        if wanted < 8 and length >= 20 and all(abs(a - b) <= 8 for a, b in zip(colour, BARS[wanted])):
            wanted += 1
    return wanted == 8


def essai_bonjour(lib):
    print("bonjour : une image de huit barres, 2 s, puis le retour au tableau de bord")
    data = xbe.program("bonjour", ["bonjour.c"])
    iso = xiso.make({"default.xbe": data}, OUT / "bonjour.iso")
    r = banc.run_iso(lib, iso, frames=600)
    text = r["text"]
    print("  demarrage %s ; fin : %s, code %d, EIP %08X ; %d images de la machine en %.2f s ; %d appels du noyau"
          % (banc.BOOT_NAMES[r["boot"]] if r["boot"] < 6 else r["boot"], r["reason_name"], r["code"], r["eip"],
             r["frames"], r["seconds"], r["calls"]))
    for said in text.splitlines():
        print("  DbgPrint : " + said)
    if r["missing"]:
        print("  fonctions du noyau pas encore ecrites appelees : " + " ".join(str(n) for n in r["missing"]))
    check(r["boot"] == 0, "bonjour : demarrage %d" % r["boot"])
    check("BONJOUR DE LA XBOX" in text, "bonjour : pas de BONJOUR DE LA XBOX")
    check("XBOX FIN 0" in text, "bonjour : pas de XBOX FIN 0")
    check(r["state"] == banc.XBOX_ENDED and r["reason"] == banc.XBOX_END_RETURN and r["code"] == 2,
          "bonjour : fin %s (%d), code %d" % (r["reason_name"], r["reason"], r["code"]))
    shown = banc.display(lib)
    print("  ecran : %s" % ("adresse %08X, %d x %d, %d octets par ligne, format %02X, %d octets par point" % shown
                            if shown else "aucun"))
    check(shown is not None and shown[1:5] == (640, 480, 2560, 0x1E) and shown[5] == 4,
          "bonjour : mode de l'ecran %r" % (shown,))
    image = banc.picture(lib)
    if not check(image is not None, "bonjour : pas d'image"):
        return
    image.save(OUT / "bonjour.png")
    found = []
    for i, colour in enumerate(BARS):
        got = image.getpixel((40 + 80 * i, 240))
        found.append(got == colour)
        check(got == colour, "bonjour : barre %d (%s) : %r" % (i, BAR_NAMES[i], got))
    frame = [image.getpixel(p) for p in ((3, 3), (636, 240), (320, 476), (320, 2), (2, 470))]
    check(all(c == (255, 255, 255) for c in frame), "bonjour : cadre %r" % frame)
    print("  image : build/programmes/bonjour.png ; barres %d sur 8 justes, cadre blanc %s"
          % (sum(found), "juste" if all(c == (255, 255, 255) for c in frame) else "FAUX"))


def vitesse_attendue():
    """vitesse.c's results, computed again here."""
    import numpy
    seed, block = 12345, bytearray(1 << 20)
    for i in range(1 << 20):
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        block[i] = seed >> 24
    numbers = []
    for _ in range(10000):
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        numbers.append(seed)
    numbers.sort()
    folded = 0
    for v in numbers:
        folded = (folded * 31 + v) & 0xFFFFFFFF
    f, a, b = numpy.float32(0), numpy.float32(0.9999), numpy.float32(0.001)
    for i in range(200000):
        f = numpy.float32(f * a) + numpy.float32(b * numpy.float32(i & 7))
    d = 0.0
    for i in range(200000):
        d = d * 0.99999 + 0.001 * float(i & 7)
    low, high = struct.unpack("<II", struct.pack("<d", d))
    return {"VITESSE CRC32": "%u" % zlib.crc32(block),
            "VITESSE TRI": "1 %u %u %u" % (numbers[0], numbers[-1], folded),
            "VITESSE SIMPLE": "%u" % struct.unpack("<I", struct.pack("<f", float(f)))[0],
            "VITESSE DOUBLE": "%u %u" % (low, high)}


def essai_vitesse(lib):
    print("vitesse : du calcul seul (CRC-32 d'1 Mio, tri de 10 000 nombres, simple et double precision)")
    data = xbe.program("vitesse", ["vitesse.c"])
    iso = xiso.make({"default.xbe": data}, OUT / "vitesse.iso")
    r = banc.run_iso(lib, iso, frames=20000)
    check(r["state"] == banc.XBOX_ENDED and r["reason"] == banc.XBOX_END_RETURN and "XBOX FIN 0" in r["text"],
          "vitesse : fin %s, code %d, EIP %08X" % (r["reason_name"], r["code"], r["eip"]))
    said = {}
    for text_line in r["text"].splitlines():
        for key in ("VITESSE CRC32", "VITESSE TRI", "VITESSE SIMPLE", "VITESSE DOUBLE"):
            if text_line.startswith(key + " "):
                said[key] = text_line[len(key) + 1:].strip()
    wanted = vitesse_attendue()
    for key, value in wanted.items():
        good = check(said.get(key) == value, "vitesse : %s dit %r au lieu de %r" % (key, said.get(key), value))
        print("  %s : %s (%s)" % (key, said.get(key), "juste" if good else "attendu " + value))
    seconds = max(r["seconds"], 1e-9)
    millions = r["instructions"] / seconds / 1e6
    print("  %.1f millions d'instructions en %.2f s sur ce PC : %.1f M instructions par seconde, toute la machine"
          % (r["instructions"] / 1e6, seconds, millions))
    print("  soit %.1f %% d'une vraie Xbox (733 M instructions par seconde)" % (100.0 * millions / 733.333))
    print("  estimation pour la console (%d fois moins, comme l'interpreteur de PS1.XOA) : environ %.1f M/s, "
          "%.2f %% d'une vraie Xbox (une estimation, pas une mesure)"
          % (CONSOLE_SLOWER, millions / CONSOLE_SLOWER, 100.0 * millions / CONSOLE_SLOWER / 733.333))
    check(r["instructions"] > 50_000_000, "vitesse : seulement %d instructions comptees" % r["instructions"])


def essai_xoa():
    print("XBOX.XOA : construit par le kit, puis essaye dans le simulateur de la console sur ce PC")
    environment = dict(os.environ, XOA_LANG="fr")
    r = subprocess.run([sys.executable, str(SDK), "build", "XBOX"], cwd=str(PORT), capture_output=True, text=True,
                       encoding="utf-8", errors="replace", env=environment)
    target = PORT / "build" / "XBOX.XOA"
    if not check(r.returncode == 0 and target.is_file(), "XBOX.XOA ne se construit pas :\n" + r.stdout + r.stderr):
        return
    used = re.search(r"(\d+) Kio sur (\d+) Kio", r.stdout)
    share = "%s Kio sur %s Kio, %d %%" % (used.group(1), used.group(2), 100 * int(used.group(1)) // int(used.group(2))) \
        if used else "?"
    print("  port/build/XBOX.XOA : %d octets ; memoire du programme (code, donnees) : %s (la pile de 64 Kio en plus)"
          % (target.stat().st_size, share))
    capture = OUT / "bonjour-xoa.png"
    if capture.exists():
        capture.unlink()
    r = subprocess.run([sys.executable, str(SDK), "run", "XBOX", "--document", "../build/programmes/bonjour.iso",
                        "--sans-fenetre", "--duree", "6000", "--capture", "../build/programmes/bonjour-xoa.png"],
                       cwd=str(PORT), capture_output=True, text=True, encoding="utf-8", errors="replace",
                       env=environment, timeout=600)
    journal = PORT / "build" / "simulateur" / "XBOX-ecran.txt"
    if journal.is_file():
        for said in journal.read_text(encoding="latin-1").splitlines():
            if said.strip():
                print("  journal : " + said)
    result = [w for w in r.stdout.splitlines() if w.strip() and w.isascii()]
    print("  simulateur : " + (" / ".join(result[-3:]) if result else "(rien)"))
    if not check(capture.is_file(), "simulateur : pas de capture\n" + r.stdout + r.stderr):
        return
    from PIL import Image
    image = Image.open(capture).convert("RGB")
    found = [y for y in range(image.size[1] // 4, image.size[1] * 3 // 4, 20) if bars_in_row(image, y)]
    check(bool(found), "simulateur : les barres ne sont pas sur la capture")
    print("  capture build/programmes/bonjour-xoa.png (%d x %d) : les huit barres %s"
          % (image.size[0], image.size[1], "y sont (lignes %d a %d)" % (found[0], found[-1]) if found else "n'y sont PAS"))


if __name__ == "__main__":
    missing = [f for f in ("x86.c", "x87.c", "sse.c", "mem.c", "xbe.c", "xiso.c", "kernel.c", "kthread.c")
               if not (banc.SRC / f).is_file()]
    if missing:
        print("Les parties de la machine ne sont pas toutes la : il manque src/" + ", src/".join(missing))
        print()
        print("DES ESSAIS SONT FAUX (1)")
        sys.exit(1)
    lib = banc.core("programme")
    essai_bonjour(lib)
    essai_vitesse(lib)
    essai_xoa()
    print()
    print("DES ESSAIS SONT FAUX (%d)" % len(faults) if faults else "TOUT EST BON")
    sys.exit(1 if faults else 0)
