"""GC.XOA (GPL-2.0): builds the program for the console and our demonstration, and tries GC.XOA in the kit's
simulator.

  1. port/GC/sources.txt written again from the files present: a comment, "inclure ../../src", then one line
     "noyau ../../src/<file>.c" for each src/*.c, sorted;
  2. GC.XOA built from port/ by the kit (python ../../../sdk/xoa.py build GC, never -g): its size,
     its SHA-256 and CRC-32, the warnings the build printed (there must be none), its memory under 4 MiB; the link is
     made with --no-undefined (nothing missing, no __udivdi3 or other helper of a C library);
  3. build/DEMO.DOL: essais/programmes/demo.c (with demo_asm.S and paires.S) built by ppc.cc, made a .dol by
     ppc.program_dol: its size and CRC-32;
  4. with --simulateur: GC.XOA run in the kit's simulator (xoa.py run GC --document ... --sans-fenetre --duree 6500
     --capture ...) with three documents, each checked by its last picture and the lines it wrote to the text
     screen that XenonOS sends to its journal (upper case, no accent, 100 signs at most):
       a. build/DEMO.DOL: the colours where the demonstration draws its eight bars, its 440 Hz in the sound the
          simulator kept (port/build/simulateur/GC-son.wav: what GC.XOA gave sound_pcm);
       b. build/gc-mire.dol (essais/mire.py): the whole screen against the test pattern as the simulator shows it
          (4:3 as tall as the screen, each point repeated), every point within 1;
       c. build/gc-disque.iso (the disc of essais/essai_disque.py: our apploader, the test pattern, MIRE.BIN): the
          same, with the block read from the disc, and the boot's lines.
     The last word: RÉUSSI, or ÉCHEC and what was wrong.
Nothing is copied anywhere else. Usage: python essais/construire.py [--simulateur]"""
import hashlib
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
PORT = ROOT / "port"
BUILD = ROOT / "build"
PYTHON = sys.executable
XOA = "../../../sdk/xoa.py"            # from port/, as the kit's guide says
DEMO_SOURCES = ("demo.c", "demo_asm.S", "paires.S")
WARNINGS = ("-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror")
# The bars the demonstration draws (75 %), left to right.
BARS = [(191, 191, 191), (191, 191, 0), (0, 191, 191), (0, 191, 0), (191, 0, 191), (191, 0, 0), (0, 0, 191), (0, 0, 0)]
SCREEN = (1280, 720)                    # the simulator's screen
DURATION = 6500                         # ms: past the first 5-second measure

sys.path.insert(0, str(HERE))
import ppc  # noqa: E402

failures = []


def check(name, good, detail=""):
    print("%-62s %s" % (name, "bon" if good else "FAUX : " + str(detail)))
    if not good:
        failures.append(name)
    return bool(good)


def python():
    return PYTHON if Path(PYTHON).is_file() else sys.executable


def write_sources():
    """port/GC/sources.txt from the files of src/: the list of lines written."""
    files = sorted(p.name for p in (ROOT / "src").glob("*.c"))
    lines = ["# GC.XOA: the machine's own files, kept beside the program (emulateurs/gamecube/src); written by essais/construire.py.",
             "inclure ../../src"] + ["noyau ../../src/%s" % f for f in files]
    (PORT / "GC" / "sources.txt").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return lines


def build_xoa():
    """GC.XOA by the kit: (path, bytes, warnings, what the kit printed); path None when it failed."""
    r = subprocess.run([python(), XOA, "build", "GC"], cwd=str(PORT), capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    said = (r.stdout + r.stderr).strip()
    warnings = [line for line in said.splitlines() if "warning" in line.lower() or "avertissement" in line.lower()]
    target = PORT / "build" / "GC.XOA"
    if r.returncode or not target.is_file():
        return None, b"", warnings, said
    return target, target.read_bytes(), warnings, said


def build_demo():
    """build/DEMO.DOL: (path, size, crc, the Program)."""
    program = ppc.cc([ppc.PROGRAMMES / name for name in DEMO_SOURCES], flags=WARNINGS)
    data = ppc.program_dol(program)
    path = BUILD / "DEMO.DOL"
    path.write_bytes(data)
    return path, len(data), zlib.crc32(data), program


def simulate(document, capture_name, duration=DURATION):
    """GC.XOA in the kit's simulator with `document`: (the capture's path or None, what the kit printed, the lines
    of the text screen)."""
    capture = BUILD / capture_name
    screen = PORT / "build" / "simulateur" / "GC-ecran.txt"
    for old in (capture, screen):
        if old.exists():
            old.unlink()
    r = subprocess.run([python(), XOA, "run", "GC", "--document", str(document), "--sans-fenetre", "--duree",
                        str(duration), "--capture", str(capture)], cwd=str(PORT), capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    said = (r.stdout + r.stderr).strip()
    lines = screen.read_text(encoding="latin-1").splitlines() if screen.is_file() else []
    return (capture if capture.is_file() else None), said, lines


def shown_box(width, height):
    """Where main.c puts a 4:3 picture as tall as the screen: (left, top, shown width, shown height)."""
    shown_h = height
    shown_w = shown_h * 4 // 3
    if shown_w > width:
        shown_w = width
        shown_h = shown_w * 3 // 4
    return (width - shown_w) // 2, (height - shown_h) // 2, shown_w, shown_h


def bar_colours(capture):
    """The colours of the capture where the eight bars should be: each bar sampled in its middle, a quarter of the
    way down (above the square)."""
    from PIL import Image
    image = Image.open(capture).convert("RGB")
    left, top, shown_w, shown_h = shown_box(*image.size)
    return [image.getpixel((left + (2 * i + 1) * shown_w // 16, top + shown_h // 4)) for i in range(8)]


def as_screen(want, width, height):
    """A picture (numpy (h, w, 3)) as the simulator's film_show puts it on its screen: in the box of shown_box,
    screen point (x, y) of the box showing the picture's point (x w / shown_w, y h / shown_h), black around."""
    import numpy
    h, w = want.shape[:2]
    left, top, shown_w, shown_h = shown_box(width, height)
    ys = (numpy.arange(shown_h) * h) // shown_h
    xs = (numpy.arange(shown_w) * w) // shown_w
    out = numpy.zeros((height, width, 3), dtype=numpy.uint8)
    out[top:top + shown_h, left:left + shown_w] = want[ys[:, None], xs[None, :]]
    return out


def mire_on_screen(capture, block):
    """The capture of the test pattern against the expected screen: (largest difference, points off by more than 1,
    the count of fields its bar shows)."""
    import numpy
    from PIL import Image
    import mire
    got = numpy.asarray(Image.open(capture).convert("RGB"), dtype=numpy.int32)
    height, width = got.shape[:2]
    left, top, shown_w, shown_h = shown_box(width, height)
    row = top + (340 * shown_h + shown_h - 1) // 480                    # a screen row showing the picture's row 340
    xs = (numpy.arange(shown_w) * 640) // shown_w
    white = got[row, left:left + shown_w].min(axis=-1) > 200
    lit = len(set(xs[white].tolist()))
    count = 161 if lit >= 640 else lit // 4
    want = as_screen(mire.expected(count, block), width, height).astype(numpy.int32)
    diff = numpy.abs(got - want).max(axis=-1)
    return int(diff.max()), int((diff > 1).sum()), count


def sound_peak(path):
    """The strongest frequency of the simulator's sound file (its middle, 32 768 frames of the left channel), or 0."""
    import wave
    import numpy
    if not path.is_file():
        return 0.0
    with wave.open(str(path)) as w:
        rate, channels = w.getframerate(), w.getnchannels()
        data = numpy.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, channels)
    left = data[:, 0].astype(numpy.float64)
    if len(left) < 65536:
        return 0.0
    middle = left[len(left) // 2:len(left) // 2 + 32768]
    spectrum = numpy.abs(numpy.fft.rfft(middle))
    return (int(numpy.argmax(spectrum[1:])) + 1) * rate / len(middle)


def journal_ok(lines):
    """Every line of the text screen: upper-case ASCII without accents, 100 signs at most."""
    return all(len(line) <= 100 and all(32 <= ord(c) < 127 for c in line) and line == line.upper() for line in lines)


def try_documents():
    """GC.XOA in the simulator with DEMO.DOL, the test pattern's .dol and the disc image."""
    import mire
    demo = BUILD / "DEMO.DOL"
    built = mire.build()
    block = mire.block_file()
    disc = ppc.disc(built.dol, apploader_bytes=ppc.default_apploader(), game_code=b"GZZE", maker=b"01",
                    name=b"DISQUE D ESSAI DE LA MIRE", files=[("MIRE.BIN", block)])
    disc_path = BUILD / "gc-disque.iso"
    disc_path.write_bytes(disc)
    mire_path = BUILD / "gc-mire.dol"

    # a. The demonstration.
    capture, said, lines = simulate(demo, "simulateur_demo.png")
    for line in lines:
        print("  journal : " + line)
    if check("a. DEMO.DOL : une image capturée", capture is not None, said[-300:]):
        colours = bar_colours(capture)
        check("a. DEMO.DOL : les huit barres à 2 près (%s)" % " ".join("%02X%02X%02X" % c for c in colours),
              all(all(abs(x - y) <= 2 for x, y in zip(c, b)) for c, b in zip(colours, BARS)))
    check("a. DEMO.DOL : le journal dit le .dol, puis la vitesse",
          any(l.startswith("GC : PROGRAMME .DOL DE %d OCTETS" % demo.stat().st_size) for l in lines)
          and any(l.startswith("GC 5S : ") for l in lines), lines)
    peak = sound_peak(PORT / "build" / "simulateur" / "GC-son.wav")
    check("a. DEMO.DOL : le son donné à sound_pcm, 440 Hz (%.1f Hz trouvés)" % peak, abs(peak - 440.0) < 3.0, peak)
    check("a. DEMO.DOL : lignes en majuscules sans accent, 100 signes au plus", journal_ok(lines))

    # b. The test pattern's .dol.
    capture, said, lines = simulate(mire_path, "simulateur_mire.png")
    for line in lines:
        print("  journal : " + line)
    if check("b. gc-mire.dol : une image capturée", capture is not None, said[-300:]):
        worst, off, count = mire_on_screen(capture, None)
        check("b. gc-mire.dol : tout l'écran égal à la mire (écart %d, %d points à plus de 1, compte %s)"
              % (worst, off, ">160" if count > 160 else count), worst <= 1 and off == 0 and count > 0)
    check("b. gc-mire.dol : le journal dit le .dol (3 sections, entrée)",
          ("GC : PROGRAMME .DOL DE %d OCTETS, 3 SECTIONS" % mire_path.stat().st_size) in "\n".join(lines)
          and ("ENTREE %08X" % built.entry) in "\n".join(lines), lines)
    check("b. gc-mire.dol : lignes en majuscules sans accent, 100 signes au plus", journal_ok(lines))

    # c. The disc image.
    capture, said, lines = simulate(disc_path, "simulateur_disque.png")
    for line in lines:
        print("  journal : " + line)
    if check("c. gc-disque.iso : une image capturée", capture is not None, said[-300:]):
        worst, off, count = mire_on_screen(capture, block)
        check("c. gc-disque.iso : tout l'écran égal à la mire, bloc du disque compris (écart %d, %d points)"
              % (worst, off), worst <= 1 and off == 0 and count > 0)
    text = "\n".join(lines)
    check("c. gc-disque.iso : le journal dit le disque et son démarrage",
          "GC : DISQUE DE 0 MO, REGION 1, IMAGE NTSC, CHARGEUR 992 OCTETS, 6 LECTURES" in text
          and ("GC : ENTREE DU JEU %08X, 10 APPELS DU CHARGEUR" % built.entry) in text
          and ("IDENTITE DU DISQUE %08X" % zlib.crc32(disc[:0x20])) in text, lines)
    check("c. gc-disque.iso : lignes en majuscules sans accent, 100 signes au plus", journal_ok(lines))

    # d. Compressed images (19 December 2026): said as such, the machine not started.
    for name, magic in (("gc-compresse.rvz", b"RVZ\x01"), ("gc-compresse.gcz", bytes((1, 0xC0, 0x0B, 0xB1)))):
        path = BUILD / name
        path.write_bytes(magic + bytes(0x8000 - len(magic)))
        capture, said, lines = simulate(path, "simulateur_compresse.png", 2500)
        for line in lines:
            print("  journal : " + line)
        text = "\n".join(lines)
        check("d. %s : refusée comme image compressée, la machine pas lancée" % name,
              "GC : LES IMAGES COMPRESSEES (.RVZ, .WIA, .GCZ, .CISO) NE SE LISENT PAS ENCORE :" in text
              and "DONNEZ UNE IMAGE ENTIERE (.ISO, .GCM)." in text and "GC 5S" not in text, lines)
        check("d. %s : lignes en majuscules sans accent, 100 signes au plus" % name, journal_ok(lines))


def main(argv=None):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    argv = sys.argv[1:] if argv is None else argv
    lines = write_sources()
    print("sources.txt : %d fichiers de src/ (%s)" % (len(lines) - 2, ", ".join(l.split("/")[-1] for l in lines[2:])))
    target, data, warnings, said = build_xoa()
    for line in said.splitlines():
        print("  " + line)
    if not check("GC.XOA construit par le kit (édition des liens --no-undefined)", target is not None, said[-500:]):
        return finish()
    used = re.search(r"(\d[\d\s\u202f\xa0]*) Kio sur (\d[\d\s\u202f\xa0]*) Kio", said)
    kib = int(re.sub(r"\D", "", used.group(1))) if used else -1
    print("GC.XOA : %d octets, SHA-256 %s, CRC32 %08X" % (len(data), hashlib.sha256(data).hexdigest(), zlib.crc32(data)))
    check("GC.XOA : aucun avertissement", not warnings, warnings)
    check("GC.XOA : %d Kio de mémoire (code, données, pile en plus) sur 4 Mio" % kib, 0 < kib and kib + 64 <= 4096, kib)
    chart = (PORT / "build" / "GC.map").read_text(encoding="utf-8", errors="replace")
    helpers = [h for h in ("__udivdi3", "__divdi3", "__umoddi3", "__moddi3", "__fixdfdi", "__floatdidf") if h in chart]
    check("GC.XOA : aucune aide de bibliothèque C (__udivdi3...)", not helpers, helpers)
    path, size, crc, program = build_demo()
    print("DEMO.DOL : %d octets, CRC32 %08X, entrée %08X" % (size, crc, program.entry))
    if "--simulateur" in argv:
        try_documents()
    return finish()


def finish():
    if failures:
        print("ÉCHEC : %d essai(s) faux : %s" % (len(failures), " ; ".join(failures)))
        return 1
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main())
