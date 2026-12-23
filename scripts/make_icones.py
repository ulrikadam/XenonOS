"""The programs' pictograms for the menu's section Programmes (V1.22.0, the
user's "et si possible un picto (icon) des programmes", 7 December 2026).

Each program of apps/ gets apps/<folder>/icone.c: a section of its file,
".xo_icone", never loaded, that the kernel reads from the key
(kernel/main.c, icon_read): "XOIC", version 1, the sides 96 and 40 (the
sizes of the cards' own pictograms), 0, the name the program gives itself
(24 bytes, Latin-1, ended by 0), then the pictogram at 96 and at 40 points
in 16 levels, two points a byte, high half first (kernel/paint.c,
xo_paint_mask), drawn in the menu's colour like the kernel's own.

Every drawing is made here from circles, lines and polygons, nothing taken
from anywhere. The files are never edited by hand: tests/test_v1220.py
checks they are this script's.

    python scripts/make_icones.py           write them
    python scripts/make_icones.py --verifie say whether they are the script's
"""
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SIDES = (96, 40)
SAMPLES = 4                                     # Per side of a point: 16 looks a point.
LABEL_BYTES = 24

# The name each program gives itself (the user's names for three of them).
LABELS = {"bonjour": "Bonjour", "chrono": "Chrono", "comete": "Comète", "cube3d": "Cube 3D", "garde": "Garde",
          "lecteur": "Pulsar", "navigue": "Boussole", "puce": "Puce", "taches": "Tâches", "video": "Cinéma",
          "vibre": "Vibre", "maj": "Mise à jour", "radio": "Radio"}


# ---- shapes: each says how much of it covers (x, y), in a square of side 1 ----
def disc(cx, cy, r):
    return lambda x, y: 1.0 if (x - cx) ** 2 + (y - cy) ** 2 <= r * r else 0.0


def ring(cx, cy, r, width, keep=None):
    def f(x, y):
        d = math.hypot(x - cx, y - cy)
        if abs(d - r) > width / 2:
            return 0.0
        return 1.0 if keep is None or keep(math.degrees(math.atan2(cy - y, x - cx))) else 0.0
    return f


def segment(x0, y0, x1, y1, width):
    def f(x, y):
        dx, dy = x1 - x0, y1 - y0
        t = max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy)))
        return 1.0 if math.hypot(x - x0 - t * dx, y - y0 - t * dy) <= width / 2 else 0.0
    return f


def polygon(points):
    def f(x, y):
        inside = False
        for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
            if (ay > y) != (by > y) and x < ax + (y - ay) * (bx - ax) / (by - ay):
                inside = not inside
        return 1.0 if inside else 0.0
    return f


def box(x0, y0, x1, y1, r=0.0):
    def f(x, y):
        if not (x0 <= x <= x1 and y0 <= y <= y1):
            return 0.0
        cx, cy = min(max(x, x0 + r), x1 - r), min(max(y, y0 + r), y1 - r)
        return 1.0 if math.hypot(x - cx, y - cy) <= r + 1e-9 else 0.0
    return f


def frame(x0, y0, x1, y1, width, r=0.0):
    outer, inner = box(x0, y0, x1, y1, r), box(x0 + width, y0 + width, x1 - width, y1 - width, max(0.0, r - width))
    return lambda x, y: outer(x, y) * (1.0 - inner(x, y))


def union(*shapes):
    return lambda x, y: max(s(x, y) for s in shapes)


def minus(shape, *holes):
    return lambda x, y: shape(x, y) * (1.0 - max(h(x, y) for h in holes))


def shade(shape, level):
    return lambda x, y: shape(x, y) * level


# ---- the drawings ----
def pulsar():
    """A star that beats: a disc, and its waves on both sides."""
    sides = lambda a: abs(a) < 48 or abs(a) > 132
    return union(disc(0.5, 0.5, 0.12), ring(0.5, 0.5, 0.25, 0.065, sides), ring(0.5, 0.5, 0.385, 0.065, sides))


def cinema():
    """A clapperboard, a play mark in its body."""
    body = box(0.14, 0.40, 0.86, 0.84, 0.05)
    bar = polygon([(0.14, 0.27), (0.84, 0.13), (0.86, 0.24), (0.16, 0.38)])
    stripes = [polygon([(0.14 + k * 0.17, 0.42), (0.23 + k * 0.17, 0.42), (0.30 + k * 0.17, 0.10), (0.21 + k * 0.17, 0.10)])
               for k in range(4)]
    play = polygon([(0.44, 0.52), (0.44, 0.74), (0.62, 0.63)])
    return union(minus(body, play), minus(bar, *stripes))


def boussole():
    """A compass: its ring, its needle (the north full, the south lighter)."""
    north = polygon([(0.66, 0.24), (0.56, 0.56), (0.44, 0.44)])
    south = polygon([(0.34, 0.76), (0.44, 0.44), (0.56, 0.56)])
    return union(ring(0.5, 0.5, 0.39, 0.07), minus(union(north, shade(south, 0.55)), disc(0.5, 0.5, 0.035)))


def comete():
    """A comet: its head and its tail."""
    return union(disc(0.66, 0.34, 0.15), shade(segment(0.60, 0.42, 0.18, 0.84, 0.10), 0.85),
                 shade(segment(0.55, 0.32, 0.12, 0.62, 0.06), 0.6), shade(segment(0.70, 0.46, 0.42, 0.90, 0.06), 0.6))


def cube3d():
    """A cube seen from above a corner: its edges, its top lighter."""
    c, r = (0.5, 0.52), 0.36
    corners = [(c[0] + r * math.cos(math.radians(a)), c[1] - r * math.sin(math.radians(a))) for a in (90, 30, -30, -90, -150, 150)]
    edges = [segment(*corners[i], *corners[(i + 1) % 6], 0.06) for i in range(6)]
    inner = [segment(c[0], c[1], *corners[i], 0.06) for i in (1, 3, 5)]
    top = shade(polygon([corners[0], corners[1], c, corners[5]]), 0.45)
    return union(top, *edges, *inner)


def puce():
    """V1.49.0: a chip, its pins on four sides, a triangle on it: what the chip draws for a program."""
    pins = []
    for k in range(4):
        p = 0.32 + k * 0.12
        pins += [segment(p, 0.08, p, 0.20, 0.05), segment(p, 0.80, p, 0.92, 0.05),
                 segment(0.08, p, 0.20, p, 0.05), segment(0.80, p, 0.92, p, 0.05)]
    body = minus(box(0.20, 0.20, 0.80, 0.80, 0.06), polygon([(0.50, 0.32), (0.68, 0.66), (0.32, 0.66)]))
    return union(body, *pins)


def chrono():
    """A stopwatch: its face, its button, its hand."""
    return union(ring(0.5, 0.57, 0.31, 0.07), box(0.43, 0.10, 0.57, 0.17, 0.02), segment(0.5, 0.17, 0.5, 0.26, 0.06),
                 segment(0.5, 0.57, 0.62, 0.42, 0.06), disc(0.5, 0.57, 0.05))


def bonjour():
    """A speech bubble."""
    bubble = union(box(0.12, 0.18, 0.88, 0.66, 0.12), polygon([(0.26, 0.62), (0.44, 0.62), (0.22, 0.86)]))
    return minus(bubble, disc(0.32, 0.42, 0.055), disc(0.5, 0.42, 0.055), disc(0.68, 0.42, 0.055))


def garde():
    """A shield with a tick: the program that guards."""
    shield = polygon([(0.5, 0.10), (0.84, 0.22), (0.80, 0.56), (0.5, 0.90), (0.20, 0.56), (0.16, 0.22)])
    tick = union(segment(0.34, 0.50, 0.46, 0.62, 0.08), segment(0.46, 0.62, 0.68, 0.36, 0.08))
    return minus(shield, tick)


def taches():
    """A list of things to do, two of them done."""
    rows = []
    for k, y in enumerate((0.24, 0.50, 0.76)):
        rows.append(frame(0.12, y - 0.09, 0.30, y + 0.09, 0.045, 0.03))
        rows.append(segment(0.42, y, 0.86, y, 0.07))
        if k < 2:
            rows.append(union(segment(0.16, y, 0.21, y + 0.05, 0.045), segment(0.21, y + 0.05, 0.30, y - 0.07, 0.045)))
    return union(*rows)


def vibre():
    """V1.85.0: a pad between two waves: its motors."""
    body = box(0.28, 0.36, 0.72, 0.62, 0.10)
    grips = union(disc(0.32, 0.62, 0.10), disc(0.68, 0.62, 0.10))
    pad = minus(union(body, grips), disc(0.38, 0.48, 0.045), disc(0.62, 0.48, 0.045))
    waves = [ring(0.5, 0.5, r, 0.045, keep) for r in (0.36, 0.46)          # the angle in degrees
             for keep in (lambda a: abs(a) < 32, lambda a: abs(a) > 148)]
    return union(pad, *waves)


def miseajour():
    """V1.87.0: a circle that turns round, an arrow coming down into it: XenonOS made new."""
    turn = ring(0.5, 0.5, 0.34, 0.07, lambda a: not (-125 < a < -55))      # Open at the top.
    stem = box(0.45, 0.20, 0.55, 0.56, 0.02)
    head = union(*[box(0.5 - w, 0.54 + 0.035 * k, 0.5 + w, 0.585 + 0.035 * k, 0.0)
                   for k, w in enumerate((0.17, 0.13, 0.09, 0.05))])
    return union(turn, stem, head)


def radio():
    """V1.88.0: a radio set: its body, its loudspeaker's grille, its dial, its aerial."""
    body = box(0.14, 0.38, 0.86, 0.80, 0.07)
    grille = union(*[box(0.22, 0.47 + 0.075 * k, 0.52, 0.50 + 0.075 * k, 0.012) for k in range(4)])
    dial = ring(0.67, 0.59, 0.10, 0.045)
    aerial = segment(0.30, 0.38, 0.70, 0.14, 0.045)
    return union(minus(body, grille, disc(0.67, 0.59, 0.145)), dial, aerial, disc(0.70, 0.14, 0.04))


DRAWINGS = {"bonjour": bonjour, "chrono": chrono, "comete": comete, "cube3d": cube3d, "garde": garde,
            "lecteur": pulsar, "navigue": boussole, "puce": puce, "taches": taches, "video": cinema,
            "vibre": vibre, "maj": miseajour, "radio": radio}


def levels(shape, side):
    """The drawing at `side` points: 16 levels a point, two points a byte, high half first."""
    out = bytearray()
    for py in range(side):
        row = []
        for px in range(side):
            total = 0.0
            for sy in range(SAMPLES):
                for sx in range(SAMPLES):
                    total += shape((px + (sx + 0.5) / SAMPLES) / side, (py + (sy + 0.5) / SAMPLES) / side)
            row.append(min(15, int(round(total / (SAMPLES * SAMPLES) * 15))))
        if side % 2:
            row.append(0)
        out += bytes((row[i] << 4) | row[i + 1] for i in range(0, len(row), 2))
    return bytes(out)


def section(folder):
    label = LABELS[folder].encode("latin-1")
    assert len(label) < LABEL_BYTES
    shape = DRAWINGS[folder]()
    return (b"XOIC" + bytes((1, SIDES[0], SIDES[1], 0)) + label + bytes(LABEL_BYTES - len(label))
            + b"".join(levels(shape, side) for side in SIDES))


def c_source(folder, name):
    data = section(folder)
    lines = ["/* %s.XOA's pictogram and the name it gives itself, for the menu's section Programmes" % name,
             " * (V1.22.0): made by scripts/make_icones.py, never edited by hand. A section of the program's",
             " * file that is never loaded: the kernel reads it from the key (kernel/main.c, icon_read). */",
             "#if defined(__ELF__)",
             "__asm__(\".pushsection .xo_icone,\\\"\\\",@progbits\\n\""]
    for i in range(0, len(data), 24):
        lines.append("        \".byte %s\\n\"" % ",".join(str(b) for b in data[i:i + 24]))
    lines += ["        \".popsection\\n\");", "#endif", "typedef int xo_icone_du_programme;", ""]
    return "\n".join(lines)


def program_name(folder):
    """The program's file name, as scripts/build.py's app_name."""
    sys.path.insert(0, str(ROOT / "scripts"))
    import build
    return build.app_name(ROOT / "apps" / folder)


def main():
    check = "--verifie" in sys.argv
    wrong = []
    for folder in sorted(DRAWINGS):
        path = ROOT / "apps" / folder / "icone.c"
        text = c_source(folder, program_name(folder))
        if check:
            if not path.is_file() or path.read_text(encoding="utf-8") != text:
                wrong.append(str(path))
        else:
            path.write_text(text, encoding="utf-8", newline="\n")
    if check:
        print("Pictogrammes : " + ("conformes." if not wrong else "différents : " + ", ".join(wrong)))
        return 1 if wrong else 0
    print("Pictogrammes écrits : %d programmes." % len(DRAWINGS))
    return 0


if __name__ == "__main__":
    sys.exit(main())
