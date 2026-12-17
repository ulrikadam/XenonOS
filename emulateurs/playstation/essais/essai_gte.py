"""PS1.XOA: the geometry engine's trials on the PC (src/gte.c): its registers' ways, and its commands against the
same sums made here with Python's whole numbers.
Usage: python essais/essai_gte.py"""
import random
import sys

import banc

lib = banc.core()
lib.m_start(0)
results = []
random.seed(1994)


def data(reg, value=None):
    if value is None:
        return lib.m_gte_get(0, reg)
    lib.m_gte_set(0, reg, value & 0xffffffff)


def ctrl(reg, value=None):
    if value is None:
        return lib.m_gte_get(1, reg)
    lib.m_gte_set(1, reg, value & 0xffffffff)


def s32(v):
    v &= 0xffffffff
    return v - (1 << 32) if v & 0x80000000 else v


def s16(v):
    v &= 0xffff
    return v - 0x10000 if v & 0x8000 else v


def check(name, good, detail=""):
    results.append(bool(good))
    print("%-40s %s" % (name, "bon" if good else "FAUX " + str(detail)))


def matrix(base, m):
    ctrl(base, (m[0] & 0xffff) | ((m[1] & 0xffff) << 16))
    ctrl(base + 1, (m[2] & 0xffff) | ((m[3] & 0xffff) << 16))
    ctrl(base + 2, (m[4] & 0xffff) | ((m[5] & 0xffff) << 16))
    ctrl(base + 3, (m[6] & 0xffff) | ((m[7] & 0xffff) << 16))
    ctrl(base + 4, m[8] & 0xffff)


def vector(n, v):
    data(n * 2, (v[0] & 0xffff) | ((v[1] & 0xffff) << 16))
    data(n * 2 + 1, v[2] & 0xffff)


SF = 1 << 19
LM = 1 << 10

# 1. The registers' ways.
data(1, 0x8000)
data(7, 0x12345678)
ctrl(26, 0x9000)
ctrl(4, 0xffff8001)
check("registres : signes et largeurs", data(1) == 0xffff8000 and data(7) == 0x5678 and ctrl(26) == 0xffff9000 and ctrl(4) == 0xffff8001)
data(12, 1); data(13, 2); data(14, 3); data(15, 4)
check("registres : point d'ecran pousse", (data(12), data(13), data(14), data(15)) == (2, 3, 4, 4))
data(28, 0x7fff)
check("registres : couleur sur 15 bits", (data(9), data(10), data(11)) == (0xf80, 0xf80, 0xf80) and data(29) == 0x7fff)
good = True
for v, want in ((0, 32), (0xffffffff, 32), (1, 31), (0x80000000, 1), (0x7fffffff, 1), (0x00010000, 15), (0xfff00000, 12)):
    data(30, v)
    good &= data(31) == want
check("registres : bits de tete", good)
ctrl(31, 0xffffffff)
check("registres : FLAG", ctrl(31) == 0xfffff000)

# 2. The division, against the exact one: within one of the rounded quotient, and 1 in 16 384 for the large ones.
matrix(0, [0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000])
for n in range(5, 8):
    ctrl(n, 0)
ctrl(24, 0); ctrl(25, 0); ctrl(27, 1); ctrl(28, 0)
worst = 0
for _ in range(20000):
    z = random.randrange(1, 0x10000)
    h = random.randrange(0, min(0x10000, 2 * z))
    ctrl(26, h)
    vector(0, [0, 0, z if z < 0x8000 else 0])
    if z >= 0x8000:                                     # A depth past 15 bits: through the move.
        ctrl(7, z)
    else:
        ctrl(7, 0)
    lib.m_gte(0x01 | SF)
    q = s32(data(24))                                   # MAC0 = the quotient times DQA (1) plus DQB (0).
    exact = min(0x1ffff, (h * 0x20000 // z + 1) // 2)
    worst = max(worst, abs(q - exact) - exact // 16384)       # The chip's table gives 15 good bits: one more off past them.
check("division : 20 000 quotients", worst <= 1, "ecart %d" % worst)
ctrl(26, 1000); ctrl(7, 0)
vector(0, [0, 0, 400])
lib.m_gte(0x01 | SF)
check("division : trop pres, signale", s32(data(24)) == 0x1ffff and ctrl(31) & (1 << 17) and ctrl(31) & 0x80000000)

# 3. A point turned, moved and brought to the screen.
def turn(m, t, v, sf, lm):
    mac, ir, flag = [], [], 0
    for r in range(3):
        total = t[r] * 4096 + m[r * 3] * v[0] + m[r * 3 + 1] * v[1] + m[r * 3 + 2] * v[2]
        mac.append(total >> (12 if sf else 0))
    return mac

wrong = 0
for _ in range(3000):
    m = [random.randrange(-0x1000, 0x1001) for _ in range(9)]
    t = [random.randrange(-2000, 2000), random.randrange(-2000, 2000), random.randrange(500, 6000)]
    v = [random.randrange(-300, 300) for _ in range(3)]
    h, ofx, ofy = random.randrange(100, 400), random.randrange(0, 320) << 16, random.randrange(0, 240) << 16
    matrix(0, m)
    for n in range(3):
        ctrl(5 + n, t[n])
    ctrl(24, ofx); ctrl(25, ofy); ctrl(26, h); ctrl(27, 0); ctrl(28, 0)
    vector(0, v)
    lib.m_gte(0x01 | SF)
    mac = turn(m, t, v, 1, 0)
    z = max(0, min(0xffff, mac[2]))
    got = [s32(data(25)), s32(data(26)), s32(data(27))]
    if got != mac or data(19) != z:
        wrong += 1
        continue
    if h < 2 * z:
        q = s32(0)                                      # The chip's own quotient, read through DQA = 1.
        ctrl(27, 1)
        lib.m_gte(0x01 | SF)
        q = s32(data(24))
        ctrl(27, 0)
        sx = max(-0x400, min(0x3ff, (q * max(-0x8000, min(0x7fff, mac[0])) + ofx) >> 16))
        sy = max(-0x400, min(0x3ff, (q * max(-0x8000, min(0x7fff, mac[1])) + ofy) >> 16))
        if (s16(data(14)), s16(data(14) >> 16)) != (sx, sy):
            wrong += 1
check("RTPS : 3 000 points", wrong == 0, "%d faux" % wrong)

# 4. Three points at once, the triangle's side, the average depth.
matrix(0, [0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000])
ctrl(5, 0); ctrl(6, 0); ctrl(7, 1000); ctrl(24, 160 << 16); ctrl(25, 120 << 16); ctrl(26, 500); ctrl(27, 0); ctrl(28, 0)
points = [(-100, -50, 0), (100, -50, 200), (0, 80, 400)]
for n, v in enumerate(points):
    vector(n, v)
lib.m_gte(0x30 | SF)
screen = [(s16(data(12 + n)), s16(data(12 + n) >> 16)) for n in range(3)]
near = [(160 + round(500 * x / (1000 + z)), 120 + round(500 * y / (1000 + z))) for x, y, z in points]
check("RTPT : trois points", all(abs(a - b) <= 1 and abs(c - d) <= 1 for (a, c), (b, d) in zip(screen, near)) and
      [data(17), data(18), data(19)] == [1000, 1200, 1400], (screen, near))
lib.m_gte(0x06)
(x0, y0), (x1, y1), (x2, y2) = screen
check("NCLIP : le cote du triangle", s32(data(24)) == x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1)
ctrl(29, 0x555); ctrl(30, 0x400)
lib.m_gte(0x2d)
check("AVSZ3 : la profondeur moyenne", s32(data(24)) == 0x555 * 3600 and data(7) == (0x555 * 3600) >> 12)
lib.m_gte(0x2e)
check("AVSZ4", data(7) == (0x400 * (data(16) + 3600)) >> 12)

# 5. The general sums.
wrong = 0
for _ in range(2000):
    ir = [random.randrange(-0x8000, 0x8000) for _ in range(3)]
    ir0 = random.randrange(0, 0x1001)
    d = [random.randrange(-0x8000, 0x8000) for _ in range(3)]
    matrix(0, [d[0], 0, 0, 0, d[1], 0, 0, 0, d[2]])
    for n in range(3):
        data(9 + n, ir[n])
    data(8, ir0)
    lib.m_gte(0x28 | SF)                                # SQR
    sq = [s32(data(25 + n)) for n in range(3)]
    if sq != [(x * x) >> 12 for x in ir]:
        wrong += 1
    for n in range(3):
        data(9 + n, ir[n])
    lib.m_gte(0x0c | SF)                                # OP
    op = [s32(data(25 + n)) for n in range(3)]
    if op != [(ir[2] * d[1] - ir[1] * d[2]) >> 12, (ir[0] * d[2] - ir[2] * d[0]) >> 12, (ir[1] * d[0] - ir[0] * d[1]) >> 12]:
        wrong += 1
    for n in range(3):
        data(9 + n, ir[n])
    lib.m_gte(0x3d | SF)                                # GPF
    if [s32(data(25 + n)) for n in range(3)] != [(x * ir0) >> 12 for x in ir]:
        wrong += 1
check("SQR, OP, GPF : 2 000", wrong == 0, "%d faux" % wrong)

wrong = 0
for _ in range(2000):                                   # MVMVA: every matrix, vector and move but the odd ones.
    mats = [[random.randrange(-0x8000, 0x8000) for _ in range(9)] for _ in range(3)]
    moves = [[random.randrange(-0x80000, 0x80000) for _ in range(3)] for _ in range(2)]
    vecs = [[random.randrange(-0x8000, 0x8000) for _ in range(3)] for _ in range(3)]
    for n, base in enumerate((0, 8, 16)):
        matrix(base, mats[n])
    for n, base in enumerate((5, 13)):
        for k in range(3):
            ctrl(base + k, moves[n][k])
    for n in range(3):
        vector(n, vecs[n])
    mx, vx, tx, sf = random.randrange(3), random.randrange(3), random.choice((0, 1, 3)), random.randrange(2)
    lib.m_gte(0x12 | (mx << 17) | (vx << 15) | (tx << 13) | (SF if sf else 0))
    t = moves[tx] if tx < 2 else [0, 0, 0]
    want = turn(mats[mx], t, vecs[vx], sf, 0)
    if [s32(data(25 + n)) for n in range(3)] != [s32(w) for w in want]:
        wrong += 1
    if [s32(data(9 + n)) for n in range(3)] != [max(-0x8000, min(0x7fff, s32(w))) for w in want]:
        wrong += 1
check("MVMVA : 2 000", wrong == 0, "%d faux" % wrong)

# 6. Colours: towards the far colour, the light, what is too bright signalled.
data(6, 0x20406080)                                     # Red 0x80, green 0x60, blue 0x40, code 0x20.
ctrl(21, 0xff0); ctrl(22, 0x800); ctrl(23, 0)
data(8, 0)
lib.m_gte(0x10 | SF)
check("DPCS : sans profondeur, la couleur", data(22) == 0x20406080)
data(8, 0x1000)
lib.m_gte(0x10 | SF)
check("DPCS : au loin, la couleur du fond", data(22) == 0x200080ff, hex(data(22)))
data(8, 0x800)
lib.m_gte(0x10 | SF)
check("DPCS : a mi-chemin", data(22) == 0x202070bf, hex(data(22)))
matrix(8, [0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000])
matrix(16, [0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000])
for n in range(13, 16):
    ctrl(n, 0)
vector(0, [0x800, 0x400, 0x1000])
lib.m_gte(0x1e | SF | LM)                               # NCS: the light alone.
check("NCS : la lumiere", data(22) == 0x20ff4080 and ctrl(31) & (1 << 19) and ctrl(31) & 0x80000000 == 0, hex(data(22)))
lib.m_gte(0x1b | SF | LM)                               # NCCS: times the colour.
check("NCCS : fois la couleur", data(22) == 0x20401840, hex(data(22)))

print("TOUT EST BON" if all(results) else "DES ESSAIS SONT FAUX")
sys.exit(0 if all(results) else 1)
