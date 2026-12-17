"""PS1.XOA: the picture chip's trials on the PC (src/gpu.c). Its commands are given straight to it and the
picture's memory is read back: what a shape covers (against an exact sum in fractions), that two shapes side by side
never draw a point twice, fills, copies, pictures in and out, textures of 4, 8 and 15 bits, the four ways of mixing,
the mask, shading, lines, the drawing area and its offset.
Usage: python essais/essai_gpu.py"""
import random
import sys
from fractions import Fraction
from math import ceil

import banc

lib = banc.core()
lib.m_start(0)
V = banc.vram(lib)
results = []


def gp0(*words):
    for w in words:
        lib.m_gp0(w & 0xffffffff)


def xy(x, y):
    return ((y & 0x7ff) << 16) | (x & 0x7ff)


def fresh(x1=0, y1=0, x2=1023, y2=511, ox=0, oy=0):
    lib.m_gp1(0)
    gp0(0xe3000000 | (y1 << 10) | x1, 0xe4000000 | (y2 << 10) | x2, 0xe5000000 | ((oy & 0x7ff) << 11) | (ox & 0x7ff), 0xe6000000)
    gp0(0x02000000, 0, (512 << 16) | 1023)             # The whole memory black (1023 across rounds up to 1024).
    V[:, :] = 0


def check(name, good, detail=""):
    results.append(good)
    print("%-34s %s" % (name, "bon" if good else "FAUX " + str(detail)))


def covered(points):
    """The points a triangle covers, by exact fractions: on each line, from the left edge rounded up to the right
    edge rounded up (not included); the bottom line left out."""
    (x0, y0), (x1, y1), (x2, y2) = sorted(points, key=lambda p: p[1])
    out = set()
    if y0 == y2:
        return out
    for y in range(y0, y2):
        along = Fraction(x0) + Fraction((x2 - x0) * (y - y0), y2 - y0)
        if y < y1:
            other = Fraction(x0) + Fraction((x1 - x0) * (y - y0), y1 - y0)
        else:
            other = Fraction(x1) + Fraction((x2 - x1) * (y - y1), y2 - y1)
        left, right = min(along, other), max(along, other)
        for x in range(ceil(left), ceil(right)):
            out.add((x, y))
    return out


def drawn(box=260):
    return {(int(x), int(y)) for y, x in zip(*V[:box, :box].nonzero())}


random.seed(1616)

# 1. What a triangle covers.
wrong = 0
for trial in range(400):
    fresh()
    if trial < 300:
        pts = [(random.randrange(0, 250), random.randrange(0, 250)) for _ in range(3)]
    else:                                               # Small ones, where every rounding shows.
        cx, cy = random.randrange(20, 200), random.randrange(20, 200)
        pts = [(cx + random.randrange(-6, 7), cy + random.randrange(-6, 7)) for _ in range(3)]
    gp0(0x20ffffff, xy(*pts[0]), xy(*pts[1]), xy(*pts[2]))
    area = (pts[1][0] - pts[0][0]) * (pts[2][1] - pts[0][1]) - (pts[2][0] - pts[0][0]) * (pts[1][1] - pts[0][1])
    want = covered(pts) if area else set()
    if drawn() != want:
        wrong += 1
check("triangles : 400 formes couvertes", wrong == 0, "%d differentes" % wrong)

# 2. Two triangles sharing an edge, added to what is behind: no point drawn twice, none missed.
wrong = 0
for trial in range(200):
    fresh()
    q = [(random.randrange(0, 250), random.randrange(0, 250)) for _ in range(4)]
    gp0(0xe1000020)                                     # The sum of what is behind and what comes.
    gp0(0x2a080808, xy(*q[0]), xy(*q[1]), xy(*q[2]), xy(*q[3]))
    both = V[:260, :260]
    union = covered(q[:3]) | covered(q[1:])
    twice = covered(q[:3]) & covered(q[1:])
    if twice:                                           # They overlap (a folded shape): only their union is compared.
        if drawn() != union:
            wrong += 1
    elif int(both.max()) > 0x0421 or drawn() != union:
        wrong += 1
check("deux triangles cote a cote", wrong == 0, "%d fausses" % wrong)

# 3. A fan around a point: every point of the square drawn once.
fresh()
gp0(0xe1000020)
corners = [(10, 10), (110, 10), (110, 110), (10, 110)]
for i in range(4):
    gp0(0x22080808, xy(57, 43), xy(*corners[i]), xy(*corners[(i + 1) % 4]))
square = V[10:110, 10:110]
check("eventail : chaque point une fois", int(square.min()) == 0x0421 and int(square.max()) == 0x0421 and int(V[:130, :130].sum()) == 0x0421 * 10000)

# 4. A fill, a copy, a picture in and out.
fresh()
gp0(0x02ff8040, xy(35, 20), (10 << 16) | 20)            # x rounded down to 32, 20 across rounded up to 32.
check("remplissage", int(V[20, 32]) == 0x7e08 and int(V[29, 63]) == 0x7e08 and int(V[30, 32]) == 0 and int(V[20, 64]) == 0 and int(V[20, 31]) == 0)
words = [random.getrandbits(32) & 0x7fff7fff for _ in range(6 * 5 // 2)]
gp0(0xa0000000, xy(300, 100), (5 << 16) | 6, *words)
flat = [(w >> (16 * k)) & 0xffff for w in words for k in range(2)]
check("image du processeur", [int(v) for v in V[100:105, 300:306].flatten()] == flat)
gp0(0xc0000000, xy(300, 100), (5 << 16) | 6)
back = [lib.m_gpuread() for _ in range(15)]
check("image rendue au processeur", back == words)
gp0(0x80000000, xy(300, 100), xy(400, 200), (5 << 16) | 6)
check("copie dans la memoire", (V[200:205, 400:406] == V[100:105, 300:306]).all())

# 5. Textures: 16 colours (4 bits), 256 (8 bits), direct (15 bits), on a rectangle and on a four-sided shape.
fresh()
table = [0] + [random.randrange(1, 0x8000) for _ in range(255)]
gp0(0xa0000000, xy(0, 480), (1 << 16) | 256, *[table[i] | (table[i + 1] << 16) for i in range(0, 256, 2)])
texture4 = [[random.randrange(16) for _ in range(16)] for _ in range(16)]
texture8 = [[random.randrange(256) for _ in range(16)] for _ in range(16)]
texture15 = [[random.randrange(1, 0x8000) for _ in range(16)] for _ in range(16)]
rows4 = [sum(row[i] << (4 * i) for i in range(4)) | (sum(row[4 + i] << (4 * i) for i in range(4)) << 16) for row in texture4]
rows4 += [sum(row[8 + i] << (4 * i) for i in range(4)) | (sum(row[12 + i] << (4 * i) for i in range(4)) << 16) for row in texture4]
gp0(0xa0000000, xy(640, 0), (16 << 16) | 4)             # 16 points of 4 bits: 4 words a row.
for r in range(16):
    gp0(rows4[r], rows4[16 + r])
gp0(0xa0000000, xy(704, 0), (16 << 16) | 8)             # 16 points of 8 bits: 8 words a row.
for row in texture8:
    gp0(*[row[i] | (row[i + 1] << 8) | (row[i + 2] << 16) | (row[i + 3] << 24) for i in range(0, 16, 4)])
gp0(0xa0000000, xy(768, 0), (16 << 16) | 16)
for row in texture15:
    gp0(*[row[i] | (row[i + 1] << 16) for i in range(0, 16, 2)])
clut = ((480 << 6) | 0) << 16
for name, page, depth, texture, look in (("4 bits", 10, 0, texture4, lambda v: table[v]), ("8 bits", 11, 1, texture8, lambda v: table[v]),
                                         ("15 bits", 12, 2, texture15, lambda v: v)):
    gp0(0x02000000, 0, (300 << 16) | 512)
    gp0(0xe1000000 | page | (depth << 7))
    gp0(0x7d808080, xy(40, 30), clut)                   # A rectangle of 16 by 16, the texture as it is.
    want = [[look(v) for v in row] for row in texture]
    got = [[int(v) for v in row] for row in V[30:46, 40:56]]
    check("texture %s : rectangle" % name, got == want)
    gp0(0x2d808080, xy(100, 30), clut, xy(116, 30), (page | (depth << 7)) << 16 | 16, xy(100, 46), 16 << 8, xy(116, 46), (16 << 8) | 16)
    got = [[int(v) for v in row] for row in V[30:46, 100:116]]
    check("texture %s : quatre coins" % name, got == want)
    gp0(0x2d808080, xy(200, 30), clut, xy(232, 30), (page | (depth << 7)) << 16 | 16, xy(200, 62), 16 << 8, xy(232, 62), (16 << 8) | 16)
    got = [[int(v) for v in row] for row in V[30:62:2, 200:232:2]]
    check("texture %s : agrandie deux fois" % name, got == want)

# 6. The four ways of mixing, the texture's own bit, the mask.
def mixed(b, f, how):
    out = 0
    for shift in (0, 5, 10):
        cb, cf = (b >> shift) & 31, (f >> shift) & 31
        c = [(cb + cf) >> 1, min(31, cb + cf), max(0, cb - cf), min(31, cb + (cf >> 2))][how]
        out |= c << shift
    return out

good = True
for how in range(4):
    for _ in range(40):
        fresh()
        b24, f24 = random.getrandbits(24), random.getrandbits(24)
        b15 = ((b24 >> 3) & 31) | (((b24 >> 11) & 31) << 5) | (((b24 >> 19) & 31) << 10)
        f15 = ((f24 >> 3) & 31) | (((f24 >> 11) & 31) << 5) | (((f24 >> 19) & 31) << 10)
        gp0(0xe1000000 | (how << 5), 0x60000000 | b24, xy(5, 5), (4 << 16) | 4, 0x62000000 | f24, xy(5, 5), (4 << 16) | 4)
        good &= int(V[6, 6]) == mixed(b15, f15, how)
check("les quatre melanges", good)
fresh()
gp0(0xe6000001, 0x60ffffff, xy(0, 0), (2 << 16) | 2)   # Written with the mask set,
gp0(0xe6000002, 0x600000ff, xy(0, 0), (4 << 16) | 4)   # then left alone by what checks it.
check("le masque", int(V[0, 0]) == 0xffff and int(V[1, 1]) == 0xffff and int(V[2, 2]) == 0x001f and int(V[0, 3]) == 0x001f)

# 7. Shading: each corner's own colour at the corner, even steps between.
fresh()
gp0(0x38000000, xy(0, 0), 0x000000f8, xy(31, 0), 0x0000f800, xy(0, 31), 0x00f8f8f8, xy(31, 31))   # 8 a point: a whole step.
row = [int(v) & 31 for v in V[0, 0:31]]
col = [(int(v) >> 5) & 31 for v in V[0:31, 0]]
both = [int(V[i, i]) for i in range(16)]             # The first triangle's half: red and green alone.
check("degrade", row == list(range(31)) and col == list(range(31)) and both == [i | (i << 5) for i in range(16)], (row[:6], col[:6], both[:4]))

# 8. Lines: both ends, one point for each step of the longer side.
good = True
for _ in range(200):
    fresh()
    a = (random.randrange(0, 250), random.randrange(0, 250))
    b = (random.randrange(0, 250), random.randrange(0, 250))
    gp0(0x40ffffff, xy(*a), xy(*b))
    count = int((V[:260, :260] != 0).sum())
    good &= count == max(abs(a[0] - b[0]), abs(a[1] - b[1])) + 1 and int(V[a[1], a[0]]) and int(V[b[1], b[0]])
check("lignes : 200", bool(good))
fresh()
gp0(0x48ffffff, xy(10, 10), xy(20, 10), xy(20, 20), xy(10, 20), 0x55555555)
check("ligne de plusieurs points", int((V[:40, :40] != 0).sum()) == 31 and int(V[20, 10]) and not int(V[15, 10]))

# 9. The drawing area and its offset.
fresh(x1=50, y1=40, x2=99, y2=79, ox=30, oy=20)
gp0(0x20ffffff, xy(0, 0), xy(200, 0), xy(0, 200))
inside = V[40:80, 50:100]
check("zone de dessin et decalage", int((V != 0).sum()) == int((inside != 0).sum()) == 50 * 40)

print("TOUT EST BON" if all(results) else "DES ESSAIS SONT FAUX")
sys.exit(0 if all(results) else 1)
