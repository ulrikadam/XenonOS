"""PS1.XOA: the film decoder (src/mdec.c, 18 December 2026) on the PC, through its ports and the transfers as a game
uses them. Its results are checked against two things written here: a model in Python of the chip as its description
gives it (psx-spx, "Macroblock Decoder"), which it must match word for word, and sums in floating point (the inverse
transform, the colours), which it must match within 1.
- the inverse transform against floating point, with the standard scale table: blocks as films have them, and dense;
- blocks of their first value alone: one flat colour; known colours made of Y, Cr and Cb;
- the four depths (4, 8, 15 and 24 bits), signed or not, bit 15, the places of the points in the words;
- the padding (FE00h) and the ends of blocks; the scale 0 (values doubled, no zigzag);
- the status' bits, command after command, word after word; the block going out while decoded words wait;
- transfer 0 then transfer 1 (in slices, as a game takes a film's columns), and transfer 1 first; their flags; their
  address and count written while they are under way; counts of 0 (10000h);
- after each decoding taken to its end: nothing left to take, the decoder idle, both transfers ended;
- the processor reading the port (8 by 8 blocks); the chip started again in the middle;
- counts and values a guest may give to harm it: the decoder's own rules checked after them (banc.py, m_mdec_sane),
  a hostile sequence of port accesses checked step after step, the words that go round the memory's end against the
  model; the machine built with -fsanitize=undefined -fsanitize-trap=undefined (any undefined act stops the trial);
- the machine kept in the middle of the work (19 December 2026), taken up by an emptied machine: the same to the end.
Usage: python essais/essai_mdec.py [graine]"""
import ctypes
import hashlib
import math
import random
import sys
import time

import banc

SEED = int(sys.argv[1]) if len(sys.argv) > 1 else 1995
rnd = random.Random(SEED)
lib = banc.core(name="banc-ub", flags=("-fsanitize=undefined", "-fsanitize-trap=undefined"))
lib.m_start(0)
faults = []
RAM = ctypes.addressof(lib.m_ram().contents)
MDEC0, MDEC1 = 0x1F801820, 0x1F801824
DPCR, DICR = 0x1F8010F0, 0x1F8010F4


def check(name, ok, detail=""):
    print("  %-62s %s%s" % (name, "bon" if ok else "FAUX", (" : " + detail) if detail else ""))
    if not ok:
        faults.append(name)
    return ok


# ---------------------------------------------------------------- the model, from the chip's description
ZIGZAG = [0, 1, 5, 6, 14, 15, 27, 28,                   # the place's order in the data (place = across + 8 down)
          2, 4, 7, 13, 16, 26, 29, 42,
          3, 8, 12, 17, 25, 30, 41, 43,
          9, 11, 18, 24, 31, 40, 44, 53,
          10, 19, 23, 32, 39, 45, 52, 54,
          20, 22, 33, 38, 46, 51, 55, 60,
          21, 34, 37, 47, 50, 56, 59, 61,
          35, 36, 48, 49, 57, 58, 62, 63]
ZAGZIG = [0] * 64
for _place, _k in enumerate(ZIGZAG):
    ZAGZIG[_k] = _place
# The standard scale table: 2 c(z) cos((2x + 1) z pi / 16) in 14-bit fractions, rounded down (c(0) = 1/sqrt 2).
STD_SCALE = [math.floor(32768 * (math.sqrt(0.5) if z == 0 else 1.0) * math.cos((2 * x + 1) * z * math.pi / 16))
             for z in range(8) for x in range(8)]
STD_QUANT = [2, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38,
             22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58,
             26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83]
WORDS = [8, 16, 192, 128]


def s10(h):
    v = h & 0x3FF
    return v - 0x400 if v & 0x200 else v


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def rl_decode(hw, pos, qt):
    """One block from the halfwords at `pos` (the description's rl_decode_block): its 64 values and where it ended."""
    blk = [0] * 64
    while hw[pos] == 0xFE00:
        pos += 1
    n = hw[pos]
    pos += 1
    k = 0
    q = n >> 10
    val = s10(n) * qt[0] if q else s10(n) * 2
    while True:
        val = clamp(val, -0x400, 0x3FF)
        if q:
            blk[ZAGZIG[k]] = val
        else:
            blk[k] = val
        n = hw[pos]
        pos += 1
        k += (n >> 10) + 1
        if k > 63:
            break
        val = (s10(n) * qt[k] * q + 4) >> 3 if q else s10(n) * 2
    return blk, pos


def idct(blk, scale, extra=3):
    """The description's two passes: dst[x+8y] = (sum_z src[y+8z] * (scale[x+8z] / 8) + 0FFFh) / 2000h; its rounding
    to whole numbers between the passes is a guess ("or so?"): the decoder keeps `extra` more bits there (3; 0: the
    description's own, measured below)."""
    s = [v >> 3 for v in scale]
    src = blk
    for shift in (13 - extra, 13 + extra):
        dst = [0] * 64
        for x in range(8):
            for y in range(8):
                dst[x + 8 * y] = (sum(src[y + 8 * z] * s[x + 8 * z] for z in range(8)) + (1 << (shift - 1)) - 1) >> shift
        src = dst
    return src


def byte(v, signed):
    return (v if signed else v + 128) & 0xFF


def rgb_of(y, cr, cb):
    """The colour's parts, as the decoder computes them (14-bit fractions of 1.402, 0.3437, 0.7143, 1.772)."""
    return (clamp(y + ((22970 * cr + 8192) >> 14), -128, 127),
            clamp(y + ((-5631 * cb - 11703 * cr + 8192) >> 14), -128, 127),
            clamp(y + ((29032 * cb + 8192) >> 14), -128, 127))


def decode(hw, command, qy, qc, scale):
    """What transfer 1 gives for the halfwords `hw` under a decode command: the words, macroblock after macroblock
    (only whole ones), and each one's points (for the processor's order)."""
    depth, signed, top = (command >> 27) & 3, (command >> 26) & 1, 0x8000 if command & 0x02000000 else 0
    words, pos = [], 0
    hw = list(hw) + [0xFE00] * 300                      # (past the end: padding, never a whole macroblock)
    end = len(hw) - 300
    while True:
        if depth < 2:
            while pos < end and hw[pos] == 0xFE00:
                pos += 1
            if pos >= end:
                break
            blk, pos = rl_decode(hw, pos, qy)
            if pos > end:
                break
            pts = [byte(clamp(((v & 0x1FF) ^ 0x100) - 0x100, -128, 127), signed) for v in idct(blk, scale)]
            if depth == 1:
                words += [pts[i] | pts[i + 1] << 8 | pts[i + 2] << 16 | pts[i + 3] << 24 for i in range(0, 64, 4)]
            else:
                words += [sum((pts[i + j] >> 4) << (4 * j) for j in range(8)) for i in range(0, 64, 8)]
            continue
        blocks = []
        for b in range(6):
            while pos < end and hw[pos] == 0xFE00:
                pos += 1
            if pos >= end:
                return words
            blk, pos = rl_decode(hw, pos, qc if b < 2 else qy)
            if pos > end:
                return words
            blocks.append(idct(blk, scale))
        cr, cb = blocks[0], blocks[1]
        pix = [[None] * 16 for _ in range(16)]
        for q in range(4):
            xx, yy = (q & 1) * 8, (q >> 1) * 8
            for y in range(8):
                for x in range(8):
                    c = ((x + xx) >> 1) + ((y + yy) >> 1) * 8
                    r, g, b_ = rgb_of(blocks[2 + q][x + 8 * y], cr[c], cb[c])
                    pix[y + yy][x + xx] = (byte(r, signed), byte(g, signed), byte(b_, signed))
        if depth == 2:
            raw = bytes(v for row in pix for p in row for v in p)
            words += [int.from_bytes(raw[i:i + 4], "little") for i in range(0, 768, 4)]
        else:
            for row in pix:
                for x in range(0, 16, 2):
                    a = [(p[0] >> 3) | (p[1] >> 3) << 5 | (p[2] >> 3) << 10 | top for p in row[x:x + 2]]
                    words.append(a[0] | a[1] << 16)
    return words


def by_blocks(words, depth):
    """A colour macroblock's words as the processor reads them: its four 8 by 8 blocks one after the other."""
    each = 6 if depth == 2 else 4
    out = []
    for b in range(4):
        for r in range(8):
            row = (b >> 1) * 8 + r
            out += words[row * 2 * each + (b & 1) * each:][:each]
    return out


# ---------------------------------------------------------------- making data
def block_hw(values_by_k, q, pad=0, end="fe00"):
    """A block's halfwords: `values_by_k` {k: value in the data's order} (k 0 the DC), scale q."""
    out = [0xFE00] * pad
    out.append((q << 10) | (values_by_k.get(0, 0) & 0x3FF))
    last = 0
    for k in sorted(x for x in values_by_k if x > 0):
        out.append(((k - last - 1) << 10) | (values_by_k[k] & 0x3FF))
        last = k
    if end == "fe00":
        out.append(0xFE00)
    else:                                               # ended by a count of zeros past the 64th value
        out.append(((63 - last) << 10) | (rnd.randrange(1024)))
    return out


def random_block(dense=False, q=None, pad_most=0):
    q = rnd.randrange(1, 64) if q is None else q
    vals = {0: rnd.randrange(-512, 512)}
    k = 0
    while True:
        k += 1 + (0 if dense else rnd.choice([0, 0, 0, 1, 2, 5]))
        if k > 63 or (not dense and rnd.random() < 0.18):
            break
        vals[k] = rnd.randrange(-512, 512) if dense else rnd.choice([-1, 1, -2, 2, -3, 3, rnd.randrange(-60, 60)])
    return block_hw(vals, q, pad=rnd.randrange(pad_most + 1), end=rnd.choice(["fe00", "fe00", "run"]))


def to_words(hw):
    if len(hw) % 2:
        hw = hw + [0xFE00]
    return [hw[i] | hw[i + 1] << 16 for i in range(0, len(hw), 2)]


def halves(words):
    """The halfwords of `words`, the low one first: as the decoder takes them."""
    return [h for w in words for h in (w & 0xFFFF, w >> 16)]


def sent(hw):
    """The words the transfers give the decoder for the halfwords `hw`: FE00h added to an odd count, then FE00FE00h up
    to the transfers' blocks of 32 words."""
    words = to_words(hw)
    return words + [0xFE00FE00] * (-len(words) % 32)


def model(hw, command, qy=None, qc=None, scale=None):
    """What the decoder must give for `hw` sent by the transfers: the model run on the very halfwords it is given (the
    padding too: an FE00h inside a block ends it)."""
    return decode(halves(sent(hw)), command, qy or QY, qc or QC, scale or SCALE)


def stream(macroblocks, depth, **kw):
    hw = []
    for _ in range(macroblocks):
        for _ in range(6 if depth >= 2 else 1):
            hw += random_block(**kw)
    return hw


# ---------------------------------------------------------------- the machine
def reset(control=0x60000000):
    lib.m_mdec_control(0x80000000)
    lib.m_mdec_control(control)


def tables(qy, qc, scale):
    lib.m_mdec_write(0x40000001)
    raw = bytes(qy) + bytes(qc)
    for i in range(0, 128, 4):
        lib.m_mdec_write(int.from_bytes(raw[i:i + 4], "little"))
    lib.m_mdec_write(0x60000000)
    for i in range(0, 64, 2):
        lib.m_mdec_write((scale[i] & 0xFFFF) | (scale[i + 1] & 0xFFFF) << 16)


def put_words(at, words):
    raw = b"".join((w & 0xFFFFFFFF).to_bytes(4, "little") for w in words)
    ctypes.memmove(RAM + at, raw, len(raw))


def get_words(at, n):
    raw = ctypes.string_at(RAM + at, 4 * n)
    return [int.from_bytes(raw[i:i + 4], "little") for i in range(0, 4 * n, 4)]


def chcr(n):
    return lib.m_word(0x1F801088 + 16 * n)


def dma(n, at, words, block=32):
    """Transfer n started by blocks of `block` words (as the games do; one block when the words are not a whole number
    of them): 0 from the memory, 1 to it."""
    if words % block:
        block = words
    lib.m_poke32(0x1F801080 + 16 * n, at)
    lib.m_poke32(0x1F801084 + 16 * n, ((words // block) << 16) | block)
    lib.m_poke32(0x1F801088 + 16 * n, 0x01000201 if n == 0 else 0x01000200)


def flags():
    return (lib.m_word(DICR) >> 24) & 0x7F


def flags_clear():
    lib.m_poke32(DICR, (lib.m_word(DICR) & 0x00FFFFFF) | 0x7F000000)


SETTLED = {"faits": 0, "faux": []}


def settled(name):
    """A decoding taken to its end: nothing left to take, no parameter to come (FFFFh), both transfers ended, the
    decoder's own rules holding; else noted under `name` (the check at the end of the trial says which)."""
    s = lib.m_mdec_status()
    ok = s & 0xA000FFFF == 0x8000FFFF and not (chcr(0) | chcr(1)) & 0x01000000 and lib.m_mdec_sane() == 0
    SETTLED["faits"] += 1
    if not ok:
        SETTLED["faux"].append("%s (%08x, %08x, %08x, règles %x)" % (name, s, chcr(0), chcr(1), lib.m_mdec_sane()))
    return ok


def through_dma(hw, command, slices=1, out_first=False, at_in=0x40000, at_out=0x100000):
    """`hw` decoded by the transfers as a game does: the command by the processor, the parameters by transfer 0, the
    words out by transfer 1 in `slices` parts (or transfer 1 started first, whole). The words out: as many as the model
    makes of the words sent; then nothing must be left (settled)."""
    words = sent(hw)
    put_words(at_in, words)
    want = len(model(hw, command))
    put_words(at_out, [0xDEADBEEF] * want)
    if out_first:
        dma(1, at_out, want)
        lib.m_mdec_write(command | len(words))
        dma(0, at_in, len(words))
    else:
        lib.m_mdec_write(command | len(words))
        dma(0, at_in, len(words))
        part = (want // slices + 31) // 32 * 32
        done = 0
        while done < want:
            n = min(part, want - done)
            dma(1, at_out + 4 * done, n)
            done += n
    got = get_words(at_out, want)
    settled("%08x, %d mots%s" % (command, len(words), ", transfert 1 d'abord" if out_first else ""))
    return got


lib.m_poke32(DPCR, lib.m_word(DPCR) | 0x88)            # transfers 0 and 1 let run (as a game's start does)
lib.m_poke32(DICR, 0x00830000)                          # their flags raised at their end
QY = STD_QUANT
QC = [min(255, v + 3) for v in STD_QUANT]
SCALE = STD_SCALE

print("Décodeur des films (MDEC), graine %d" % SEED)
print("1. La transformée inverse contre les nombres à virgule (table d'échelle standard)")
reset()
tables(QY, QC, SCALE)
check("table d'échelle standard = celle de la description", [v & 0xFFFF for v in STD_SCALE[:16]] == [
    0x5A82] * 8 + [0x7D8A, 0x6A6D, 0x471C, 0x18F8, 0xE707, 0xB8E3, 0x9592, 0x8275])
C = [[(math.sqrt(0.125) if u == 0 else 0.5) * math.cos((2 * x + 1) * u * math.pi / 16) for x in range(8)] for u in range(8)]


def float_idct(blk):
    return [sum(C[u][y] * C[v][x] * blk[v + 8 * u] for u in range(8) for v in range(8)) for y in range(8) for x in range(8)]


def c_idct(blk):
    a = (ctypes.c_int32 * 64)(*blk)
    b = (ctypes.c_int32 * 64)()
    lib.m_mdec_idct(ctypes.byref(a), ctypes.byref(b))
    return list(b)


def film_like():
    """A block as a film has: a smooth 8 by 8 picture (-128..127), its transform, quantised as the data is."""
    base, gx, gy, w = rnd.uniform(-100, 100), rnd.uniform(-8, 8), rnd.uniform(-8, 8), rnd.uniform(0, 30)
    fx, fy, ph = rnd.uniform(0, 3), rnd.uniform(0, 3), rnd.uniform(0, 6)
    pic = [[clamp(base + gx * (x - 3.5) + gy * (y - 3.5) + w * math.sin(fx * x + fy * y + ph) + rnd.uniform(-6, 6),
                  -128, 127) for x in range(8)] for y in range(8)]
    q = rnd.randrange(1, 12)
    blk = [0] * 64
    for u in range(8):
        for v in range(8):
            f = sum(C[u][y] * C[v][x] * pic[y][x] for y in range(8) for x in range(8))
            k = ZIGZAG[v + 8 * u]                       # the value = data x qt x q / 8 (the DC: data x qt)
            data = clamp(round(f * 8 / (QY[k] * q)) if k else round(f / QY[0]), -512, 511)
            blk[v + 8 * u] = clamp((data * QY[k] * q + 4) >> 3, -1024, 1023) if k else clamp(data * QY[0], -1024, 1023)
    return blk


for name, make, count in (("blocs comme ceux des films", film_like, 1500),
                          ("blocs de la seule valeur continue", lambda: [rnd.randrange(-1024, 1024)] + [0] * 63, 500),
                          ("blocs creux au hasard", lambda: [rnd.randrange(-1024, 1024) if rnd.random() < 0.15 else 0
                                                             for _ in range(64)], 800),
                          ("blocs pleins au hasard (le pire)", lambda: [rnd.randrange(-1024, 1024) for _ in range(64)], 400)):
    worst, exact, hist = 0.0, True, {}
    for _ in range(count):
        blk = make()
        got = c_idct(blk)
        exact &= got == idct(blk, SCALE)
        ref = float_idct(blk)
        e = max(abs(a - b) for a, b in zip(got, ref))
        hist[min(int(e + 0.999999), 3)] = hist.get(min(int(e + 0.999999), 3), 0) + 1
        worst = max(worst, e)
    detail = "écart au plus %.3f ; %s" % (worst, ", ".join("%d blocs à %d au plus" % (hist[k], k) for k in sorted(hist)))
    if "pire" in name:
        print("  %-62s %s : %s" % (name + " : " + ("comme le modèle" if exact else "PAS COMME LE MODÈLE"),
                                    "mesuré", detail))
        if not exact:
            faults.append(name)
    else:
        check(name + ", comme le modèle", exact)
        check(name + ", écart au plus 1", worst <= 1.0, detail)
worst = max(max(abs(a - b) for a, b in zip(idct(blk, SCALE, 0), float_idct(blk))) for blk in (film_like() for _ in range(300)))
print("  %-62s mesuré : écart au plus %.3f" % ("(l'arrondi de la description entre les passes, sur les mêmes blocs)", worst))
# The standard table recognised (the shorter sums, src/mdec.c fast8): the very same results, even at the extremes;
# another table (one value changed): the sums of the description, as the model.
check("table standard reconnue (sommes courtes)", lib.m_mdec_count(4) == 1)
extremes = [[1023] * 64, [-1024] * 64, [1023 if (i + i // 8) % 2 else -1024 for i in range(64)],
            [-1024 if i % 3 else 1023 for i in range(64)]] + [[rnd.choice([-1024, 1023, 0]) for _ in range(64)]
                                                              for _ in range(200)]
check("valeurs extrêmes, table standard : comme le modèle", all(c_idct(b) == idct(b, SCALE) for b in extremes))
other = list(SCALE)
other[9] -= 8                                           # (its upper 13 bits changed)
tables(QY, QC, other)
blocks_other = [film_like() for _ in range(200)] + extremes[:50]
check("une autre table : plus reconnue, les sommes de la description",
      lib.m_mdec_count(4) == 0 and all(c_idct(b) == idct(b, other) for b in blocks_other))
tables(QY, QC, SCALE)
check("table standard donnée de nouveau : reconnue", lib.m_mdec_count(4) == 1)

print("2. Couleurs : blocs de leur seule valeur continue")
reset()
tables(QY, QC, SCALE)


def dc_macroblock(y, cr, cb, q=1):
    """Six blocks of their DC alone (data = value / qt[0]: the DC is 8 times a block's points)."""
    hw = []
    for value, qt in ((cr, QC), (cb, QC), (y, QY), (y, QY), (y, QY), (y, QY)):
        hw += block_hw({0: value * 8 // qt[0]}, q)
    return hw


def point_of(value, qt):
    """The point a block of its DC alone gives, as the transform makes it (checked above against floating point)."""
    return idct(rl_decode(block_hw({0: value * 8 // qt[0]}, 1) + [0xFE00], 0, qt)[0], SCALE)[0]


for signed in (0, 1):
    flat_ok, colour_ok, worst = True, True, 0.0
    for _ in range(60):
        y, cr, cb = rnd.randrange(-128, 128), rnd.randrange(-100, 100), rnd.randrange(-100, 100)
        got = through_dma(dc_macroblock(y, cr, cb), 0x30000000 | signed << 26)     # 24 bits
        raw = b"".join(w.to_bytes(4, "little") for w in got)
        px = {raw[i:i + 3] for i in range(0, 768, 3)}
        flat_ok &= len(px) == 1
        p = raw[:3]
        yy, rr, bb = point_of(y, QY), point_of(cr, QC), point_of(cb, QC)
        want = (yy + 1.402 * rr, yy - 0.3437 * bb - 0.7143 * rr, yy + 1.772 * bb)
        for got_c, w in zip(p, want):
            w = clamp(w, -128, 127) + (0 if signed else 128)
            g = got_c - 256 if signed and got_c > 127 else got_c
            worst = max(worst, abs(g - w))
    check("16 x 16 points d'une seule couleur (%s)" % ("signée" if signed else "non signée"), flat_ok)
    check("cette couleur à 1 près des sommes à virgule (%s)" % ("signée" if signed else "non signée"), worst <= 1.0,
          "écart au plus %.3f" % worst)

known = {"noir": (0, 0, 0), "blanc": (255, 255, 255), "rouge": (255, 0, 0), "vert": (0, 255, 0), "bleu": (0, 0, 255),
         "jaune": (255, 255, 0), "cyan": (0, 255, 255), "magenta": (255, 0, 255), "gris": (128, 128, 128),
         "orange": (255, 128, 0)}
worst, names = 0, []
for name, (r, g, b) in known.items():
    rs, gs, bs = r - 128, g - 128, b - 128
    y = 0.299 * rs + 0.587 * gs + 0.114 * bs
    cr, cb = (rs - y) / 1.402, (bs - y) / 1.772
    hw = []
    for value, qt in ((cr, QC), (cb, QC), (y, QY), (y, QY), (y, QY), (y, QY)):
        hw += block_hw({0: clamp(round(value * 8 / qt[0]), -512, 511)}, 1)
    got = through_dma(hw, 0x30000000)
    p = b"".join(w.to_bytes(4, "little") for w in got)[:3]
    e = max(abs(a - b_) for a, b_ in zip(p, (r, g, b)))
    worst = max(worst, e)
    names.append("%s %d,%d,%d" % (name, p[0], p[1], p[2]))
check("dix couleurs connues refaites à 2 près (Y, Cr, Cb arrondis)", worst <= 2, "écart au plus %d" % worst)
print("     " + " ; ".join(names))

print("3. Les quatre profondeurs, signées ou non, bit 15 ; la place des points")
reset()
tables(QY, QC, SCALE)
for depth, dname in ((0, "4 bits"), (1, "8 bits"), (2, "24 bits"), (3, "15 bits")):
    for signed in (0, 1):
        for top in ((0, 1) if depth == 3 else (0,)):
            command = 0x20000000 | depth << 27 | signed << 26 | top << 25
            hw = stream(12 if depth >= 2 else 40, depth, pad_most=1)
            want = model(hw, command)
            got = through_dma(hw, command, slices=3)
            check("%s, %s%s : %d mots comme le modèle" % (dname, "signés" if signed else "non signés",
                                                           ", bit 15" if top else "", len(want)), got == want)
# Where the points are: a block whose points change across only (its value at place 1, the frequency across).
reset()
tables(QY, QC, SCALE)
hw = block_hw({0: 0, 1: 40}, 8)
pts = idct(rl_decode(hw + [0xFE00], 0, QY)[0], SCALE)
across = all(pts[x + 8 * y] == pts[x] for x in range(8) for y in range(8)) and pts[0] != pts[7]
got8 = through_dma(hw, 0x28000000)                      # 8 bits, not signed
first = [(got8[0] >> (8 * i)) & 0xFF for i in range(4)]
check("valeur à la place 1 : points changeant de gauche à droite seulement", across)
check("8 bits : le premier point dans l'octet bas", first == [byte(clamp(v, -128, 127), 0) for v in pts[:4]],
      "%s" % first)
got4 = through_dma(hw, 0x20000000)
check("4 bits : le premier point dans les 4 bits bas", [(got4[0] >> (4 * i)) & 15 for i in range(8)]
      == [byte(clamp(v, -128, 127), 0) >> 4 for v in pts[:8]])
# The four Y blocks' places: four greys, Cr = Cb = 0.
hw = []
for value, qt in ((0, QC), (0, QC), (-100, QY), (-30, QY), (30, QY), (100, QY)):
    hw += block_hw({0: value * 8 // qt[0]}, 1)
got = through_dma(hw, 0x38000000)                       # 15 bits
corner = [got[0] & 31, got[4] & 31, got[8 * 8] & 31, got[8 * 8 + 4] & 31]
check("Y1 en haut à gauche, Y2 à droite, Y3 en bas à gauche, Y4 à droite", corner[0] < corner[1] < corner[2] < corner[3],
      "rouges %s" % corner)
got24 = through_dma(dc_macroblock(20, 60, -40), 0x30000000)
raw = b"".join(w.to_bytes(4, "little") for w in got24[:3])
check("24 bits : rouge, vert, bleu, puis le point suivant", raw[0] > raw[1] > raw[2] and raw[3:6] == raw[0:3],
      "%s" % list(raw[:6]))
w15 = through_dma(dc_macroblock(20, 60, -40), 0x3A000000)[0]          # 15 bits, bit 15
check("15 bits : rouge en bas, bleu en haut, bit 15", (w15 & 0x8000) and (w15 >> 16) == (w15 & 0xFFFF)
      and (w15 & 31) == raw[0] >> 3 and (w15 >> 5 & 31) == raw[1] >> 3 and (w15 >> 10 & 31) == raw[2] >> 3,
      "%04x" % (w15 & 0xFFFF))

print("4. Remplissage, fins de bloc, échelle 0")
reset()
tables(QY, QC, SCALE)
blocks = [random_block() for _ in range(6 * 4)]
plain = [h for blk in blocks for h in blk]
padded = [0xFE00] * 5 + [h for blk in blocks for h in [0xFE00] * rnd.randrange(4) + blk]
check("FE00h avant et entre les blocs : sans effet", through_dma(padded, 0x30000000) == through_dma(plain, 0x30000000))
same = {0: 50, 3: 20, 10: -7}
a = block_hw(same, 4, end="fe00")
b = block_hw(same, 4, end="run")
check("bloc fini par FE00h ou par un compte de zéros trop long : pareil", through_dma(a, 0x28000000)
      == through_dma(b, 0x28000000))
zero = block_hw({0: 30, 2: 40}, 0)
pts0 = idct(rl_decode(zero + [0xFE00], 0, QY)[0], SCALE)
blk0 = rl_decode(zero + [0xFE00], 0, QY)[0]
check("échelle 0 : valeurs doublées, à la place 2 (pas de zigzag)", blk0[0] == 60 and blk0[2] == 80 and blk0[8] == 0)
got = through_dma(zero, 0x2C000000)                     # 8 bits, signed
check("échelle 0 : points comme le modèle, changeant de gauche à droite",
      got == model(zero, 0x2C000000) and all(pts0[x + 8 * y] == pts0[x] for x in range(8) for y in range(8)))
ref = float_idct([60, 0, 80] + [0] * 61)
check("échelle 0 : à 1 près des sommes à virgule", max(abs(a_ - b_) for a_, b_ in zip(pts0, ref)) <= 1.0)

print("5. Le registre d'état")
reset(0)
check("après le départ : 80040000h", lib.m_mdec_status() == 0x80040000, "%08x" % lib.m_mdec_status())
lib.m_mdec_control(0x60000000)
check("transferts permis, rien à faire : 80040000h", lib.m_mdec_status() == 0x80040000, "%08x" % lib.m_mdec_status())
mb = dc_macroblock(10, 20, 30)
mw = to_words(mb)
lib.m_mdec_write(0x3E000000 | len(mw))                  # 15 bits, signed, bit 15
s = lib.m_mdec_status()
check("commande de décodage : occupé, profondeur et bits, compte - 1, Cr",
      s == (0x80000000 | 0x20000000 | 0x10000000 | 0x07800000 | 4 << 16 | (len(mw) - 1)), "%08x" % s)
seen = []
for i, w in enumerate(mw):
    lib.m_mdec_write(w)
    seen.append((lib.m_mdec_status() >> 16) & 7)
s = lib.m_mdec_status()
# Bits 18-16 while decoded words wait: the block they are taken from (psx-spx: "If there's data in the output fifo,
# then the Current Block bits are always set to the current output block number"), Y1 first.
check("bloc en cours : Cr (4), Cb (5), Y1 à Y4 (0 à 3), puis celui qui sort : Y1 (0)", seen[0] == 5 and seen[-1] == 0
      and [b_ for i_, b_ in enumerate(seen) if i_ == 0 or seen[i_ - 1] != b_] == [5, 0, 1, 2, 3, 0], "%s" % seen)
check("fin : plus occupé, FFFFh, des mots à prendre, demande de sortie, Y1 sort",
      s == (0x08000000 | 0x07800000 | 0 << 16 | 0xFFFF), "%08x" % s)
out_blocks = []
for _ in range(128):
    out_blocks.append((lib.m_mdec_status() >> 16) & 7)
    lib.m_mdec_read()
check("15 bits lus par le processeur : Y1 à Y4 (0 à 3) sortent, 32 mots chacun", out_blocks == [i // 32 for i in range(128)],
      "%s" % [b_ for i_, b_ in enumerate(out_blocks) if i_ == 0 or out_blocks[i_ - 1] != b_])
check("tout pris : sortie vide, de nouveau le bloc en cours (Cr)",
      lib.m_mdec_status() == (0x80000000 | 0x07800000 | 4 << 16 | 0xFFFF), "%08x" % lib.m_mdec_status())
mw24 = to_words(dc_macroblock(10, 20, 30))
lib.m_mdec_write(0x30000000 | len(mw24))
for w in mw24:
    lib.m_mdec_write(w)
out_blocks = []
for _ in range(192):
    out_blocks.append((lib.m_mdec_status() >> 16) & 7)
    lib.m_mdec_read()
check("24 bits lus par le processeur : Y1 à Y4 (0 à 3) sortent, 48 mots chacun", out_blocks == [i // 48 for i in range(192)],
      "après 48 mots : %d" % out_blocks[48])
lib.m_mdec_write(0x30000000 | len(mw24))
for w in mw24:
    lib.m_mdec_write(w)
dma(1, 0x100000, 96)                                    # transfer 1 takes the rows of Y1 and Y2
after96 = (lib.m_mdec_status() >> 16) & 7
for _ in range(96):
    lib.m_mdec_read()
check("24 bits, 96 mots pris par le transfert 1 (les lignes de Y1 et Y2) : Y3 (2) sort", after96 == 2, "%d" % after96)
mono_w = to_words(block_hw({0: 40, 1: 20}, 2))
lib.m_mdec_write(0x28000000 | len(mono_w))              # a monochrome block (8 bits), not taken
for w in mono_w:
    lib.m_mdec_write(w)
mono_waits = (lib.m_mdec_status() >> 16) & 7
lib.m_mdec_write(0x30000000 | len(mw24))
for w in mw24[:2]:                                      # then Cr and Cb of a colour one: the decoder at Y1
    lib.m_mdec_write(w)
mono_still = (lib.m_mdec_status() >> 16) & 7
for _ in range(16):
    lib.m_mdec_read()
colour_on = (lib.m_mdec_status() >> 16) & 7
check("monochrome qui attend : 4 (Y), même le décodeur en couleur à Y1 ; pris : Y1 (0) en cours",
      (mono_waits, mono_still, colour_on) == (4, 4, 0), "%d, %d, %d" % (mono_waits, mono_still, colour_on))
for w in mw24[2:]:
    lib.m_mdec_write(w)
for _ in range(192):
    lib.m_mdec_read()
lib.m_mdec_write(0x40000001)
check("tables (luminance et couleur) : 31 mots encore, occupé", lib.m_mdec_status() & 0x2000FFFF == 0x20000000 | 31)
for i in range(32):
    lib.m_mdec_write(int.from_bytes(bytes(QY + QC)[4 * i:4 * i + 4], "little"))
check("tables reçues : plus occupé, FFFFh", lib.m_mdec_status() & 0x2000FFFF == 0xFFFF)
lib.m_mdec_write(0x40000000)
check("table de luminance seule : 15 mots encore", lib.m_mdec_status() & 0xFFFF == 15)
for i in range(16):
    lib.m_mdec_write(int.from_bytes(bytes(QY)[4 * i:4 * i + 4], "little"))
lib.m_mdec_write(0x60000000)
check("table d'échelle : 31 mots encore", lib.m_mdec_status() & 0xFFFF == 31)
for i in range(32):
    lib.m_mdec_write((SCALE[2 * i] & 0xFFFF) | (SCALE[2 * i + 1] & 0xFFFF) << 16)
lib.m_mdec_write(0x1E001234)
s = lib.m_mdec_status()
check("commande 0 : bits 15-0 tels quels, bits 28-25 montrés, pas occupé", s & 0x27FFFFFF == 0x07800000 | 4 << 16 | 0x1234,
      "%08x" % s)
lib.m_mdec_write(0xE0005678)
s = lib.m_mdec_status()
check("commande 7 : pareil", s & 0x27FFFFFF == 4 << 16 | 0x5678, "%08x" % s)
lib.m_mdec_write(0x20000000)
check("décodage de 0 mot : rien à faire, FFFFh", lib.m_mdec_status() & 0x2000FFFF == 0xFFFF)
# The FIFO in, full: a decoder that waits (what it made not taken), words written by the processor.
reset()
lots = to_words(stream(12, 2))
lib.m_mdec_write(0x30000000 | len(lots))
for w in lots[:400]:
    lib.m_mdec_write(w)
s = lib.m_mdec_status()
check("décodeur qui attend : entrée pleine, pas de demande d'entrée, demande de sortie",
      s & 0x58000000 == 0x48000000, "%08x" % s)

print("6. Les transferts")
reset()
tables(QY, QC, SCALE)
hw = stream(30, 2)
want = model(hw, 0x30000000)
flags_clear()
words = sent(hw)
put_words(0x40000, words)
lib.m_mdec_write(0x30000000 | len(words))
dma(0, 0x40000, len(words))
check("transfert 0 lancé : occupé tant que la sortie n'est pas prise", chcr(0) & 0x01000000 and not flags() & 1)
got, done, steps, ends = [], 0, 0, []
while done < len(want):
    n = min(32 * 45, len(want) - done)
    dma(1, 0x100000 + 4 * done, n)
    ends.append(not chcr(1) & 0x01000000 and flags() & 2)
    lib.m_poke32(DICR, (lib.m_word(DICR) & 0x00FFFFFF) | 0x02000000)
    done += n
    steps += 1
got = get_words(0x100000, len(want))
check("transfert 1 en %d parts : chacune finie, son drapeau levé" % steps, all(ends))
check("puis le transfert 0 fini, son drapeau levé", not chcr(0) & 0x01000000 and flags() & 1)
check("les %d mots comme le modèle (transfert 0 puis 1)" % len(want), got == want)
check("adresse du transfert 0 à sa fin", lib.m_word(0x1F801080) == 0x40000 + 4 * len(words),
      "%08x" % lib.m_word(0x1F801080))
settled("transfert 0 puis 1 en parts")
flags_clear()
check("transfert 1 d'abord, puis la commande et le transfert 0", through_dma(hw, 0x30000000, out_first=True) == want)
check("... les deux finis, leurs drapeaux levés", not (chcr(0) | chcr(1)) & 0x01000000 and flags() & 3 == 3)
lib.m_poke32(0x1F801070, 0)                             # the interrupts acknowledged
flags_clear()
lib.m_poke32(DICR, 0x00820000)
through_dma(dc_macroblock(1, 2, 3), 0x30000000)
check("interruption 3 demandée à la fin du transfert 1", lib.m_count(5) & 8)
lib.m_poke32(DICR, 0x00830000)
# Transfer 1 waiting, its words not all made: busy until the next command gives them.
reset()
flags_clear()
want2 = decode(dc_macroblock(5, 6, 7) * 2, 0x30000000, QY, QC, SCALE)
dma(1, 0x100000, len(want2))
lib.m_mdec_write(0x30000000 | len(to_words(dc_macroblock(5, 6, 7))))
for w in to_words(dc_macroblock(5, 6, 7)):
    lib.m_mdec_write(w)
half = chcr(1) & 0x01000000 and not flags() & 2
lib.m_mdec_write(0x30000000 | len(to_words(dc_macroblock(5, 6, 7))))
for w in to_words(dc_macroblock(5, 6, 7)):
    lib.m_mdec_write(w)
check("transfert 1 à moitié servi : occupé ; fini par la commande suivante", half and not chcr(1) & 0x01000000
      and flags() & 2 and get_words(0x100000, len(want2)) == want2)
settled("transfert 1 à moitié servi")
# The transfers' registers (psx-spx, the transfers): by blocks, MADR and BCR are where a transfer is and what is left,
# and what it goes on from when the program writes them while it is under way; each count is 1 to FFFFh, 0 meaning
# 10000h (BC, BS and BA alike). All at once (mode 0), the chip does not read them again.
one_hw = dc_macroblock(5, 6, 7)
one = to_words(one_hw)
mb_words = model(one_hw, 0x30000000)                    # one macroblock: 192 words


def macroblock_by_processor():
    lib.m_mdec_write(0x30000000 | len(one))
    for w in one:
        lib.m_mdec_write(w)


reset()
flags_clear()
put_words(0x100000, [0xDEADBEEF] * 400)
put_words(0x140000, [0xDEADBEEF] * 200)
dma(1, 0x100000, 384)                                   # two macroblocks asked, one made
macroblock_by_processor()
before = (lib.m_word(0x1F801090), lib.m_word(0x1F801094))
lib.m_poke32(0x1F801090, 0x140000)                      # moved by the program, not stopped
lib.m_poke32(0x1F801094, (6 << 16) | 32)
lib.m_poke32(0x1F801098, 0x01000200)
moved = (lib.m_word(0x1F801090), lib.m_word(0x1F801094))
macroblock_by_processor()
check("transfert 1 déplacé pendant qu'il attend (MADR, BCR) : la suite à la nouvelle adresse, son nouveau compte",
      before == (0x100300, 0x00060020) and moved == (0x140000, 0x00060020) and get_words(0x100000, 192) == mb_words
      and get_words(0x140000, 192) == mb_words and get_words(0x100300, 4) == [0xDEADBEEF] * 4
      and not chcr(1) & 0x01000000 and flags() & 2 and lib.m_word(0x1F801090) == 0x140300,
      "avant %08x %08x, écrits %08x %08x, fin %08x" % (before + moved + (lib.m_word(0x1F801090),)))
settled("transfert 1 déplacé")
reset()
flags_clear()
put_words(0x100000, [0xDEADBEEF] * 400)
put_words(0x180000, [0xDEADBEEF] * 200)
dma(1, 0x100000, 384)
macroblock_by_processor()
lib.m_mdec_control(0x80000000)                          # the decoder started again, transfer 1 not stopped
lib.m_mdec_control(0x60000000)
lib.m_poke32(0x1F801090, 0x180000)
lib.m_poke32(0x1F801094, 0x00060020)
lib.m_poke32(0x1F801098, 0x01000200)
again = lib.m_word(0x1F801090)
macroblock_by_processor()
check("décodeur remis à zéro, transfert 1 pas arrêté puis réarmé ailleurs : la nouvelle adresse",
      again == 0x180000 and get_words(0x180000, 192) == mb_words and get_words(0x100300, 4) == [0xDEADBEEF] * 4
      and not chcr(1) & 0x01000000 and flags() & 2, "MADR relu %08x" % again)
settled("transfert 1 réarmé")
reset()
flags_clear()
put_words(0x100000, [0xDEADBEEF] * 200)
lib.m_poke32(0x1F801090, 0x100000)
lib.m_poke32(0x1F801094, 0x00000020)                    # 0 blocks of 32 words: 10000h blocks
lib.m_poke32(0x1F801098, 0x01000200)
waits = chcr(1) & 0x01000000 and not flags() & 2
macroblock_by_processor()
bcr = lib.m_word(0x1F801094)
check("transfert 1, 0 bloc (10000h) : occupé, sans drapeau ; le macrobloc pris, 65 530 blocs restants",
      waits and get_words(0x100000, 192) == mb_words and bcr == 0xFFFA0020 and chcr(1) & 0x01000000
      and not flags() & 2, "BCR %08x" % bcr)
lib.m_poke32(0x1F801098, 0)                             # stopped by the program
reset()
lib.m_poke32(0x1F801090, 0x100000)
lib.m_poke32(0x1F801094, 0x00010000)                    # one block of 0 words: 10000h words
lib.m_poke32(0x1F801098, 0x01000200)
macroblock_by_processor()
bcr1, busy1 = lib.m_word(0x1F801094), chcr(1) & 0x01000000
lib.m_poke32(0x1F801098, 0)
reset()
lib.m_poke32(0x1F801094, 0)                             # 0 blocks of 0 words: 2^32 words, kept within 32 bits
lib.m_poke32(0x1F801098, 0x01000200)
macroblock_by_processor()
bcr2, busy2 = lib.m_word(0x1F801094), chcr(1) & 0x01000000
lib.m_poke32(0x1F801098, 0)
check("blocs de 0 mot (10000h mots), puis 0 bloc de 0 mot (2^32 mots) : occupés, comptes justes, sans drapeau",
      busy1 and bcr1 == 0x00010000 and busy2 and bcr2 == 0 and not flags() & 2, "BCR %08x, %08x" % (bcr1, bcr2))
reset()
flags_clear()
params = sent(one_hw)
put_words(0x40000, params + [0] * 0x10000)              # its parameters, then words 0 (commands that do nothing)
put_words(0x100000, [0xDEADBEEF] * 200)
dma(1, 0x100000, 192)
lib.m_mdec_write(0x30000000 | len(params))
lib.m_poke32(0x1F801080, 0x40000)
lib.m_poke32(0x1F801084, 0x00000001)                    # 0 blocks of 1 word: 10000h words
lib.m_poke32(0x1F801088, 0x01000201)
s = lib.m_mdec_status()
check("transfert 0, 0 bloc de 1 mot : ses 65 536 mots partent (le macrobloc, puis des commandes 0), fini au bout",
      get_words(0x100000, 192) == mb_words and not (chcr(0) | chcr(1)) & 0x01000000 and flags() & 3 == 3
      and lib.m_word(0x1F801080) == 0x80000 and s & 0xA0000000 == 0x80000000 and lib.m_mdec_sane() == 0,
      "MADR %08x, état %08x" % (lib.m_word(0x1F801080), s))
reset()
flags_clear()
put_words(0x100000, [0xDEADBEEF] * 200)
put_words(0x180000, [0xDEADBEEF] * 200)
lib.m_poke32(0x1F801090, 0x100000)
lib.m_poke32(0x1F801094, 192)                           # all at once: 192 words
lib.m_poke32(0x1F801098, 0x11000000)                    # started, to the memory
lib.m_poke32(0x1F801090, 0x180000)                      # written while it waits: not read again
macroblock_by_processor()
check("tout d'un coup (mode 0) : une adresse écrite pendant qu'il attend ne change rien",
      get_words(0x100000, 192) == mb_words and get_words(0x180000, 4) == [0xDEADBEEF] * 4
      and not chcr(1) & 0x01000000 and flags() & 2)
settled("tout d'un coup")

print("7. Le processeur lit le port ; le décodeur remis à zéro au milieu")
reset(0)
tables(QY, QC, SCALE)
for depth in (2, 3):
    hw = stream(2, depth)
    command = 0x20000000 | depth << 27
    words = to_words(hw)
    want = decode(halves(words), command, QY, QC, SCALE)
    lib.m_mdec_write(command | len(words))
    got = []
    for w in words:
        lib.m_mdec_write(w)
        while not lib.m_mdec_status() & 0x80000000:
            got.append(lib.m_mdec_read())
    size = WORDS[depth]
    check("%s par le processeur : blocs de 8 x 8 l'un après l'autre" % ("24 bits" if depth == 2 else "15 bits"),
          got == by_blocks(want[:size], depth) + by_blocks(want[size:], depth))
reset()
tables(QY, QC, SCALE)
hw = stream(30, 2)
words = to_words(hw)
words += [0xFE00FE00] * (-len(words) % 32)
put_words(0x40000, words)
lib.m_mdec_write(0x30000000 | len(words))
dma(0, 0x40000, len(words))
dma(1, 0x100000, 32 * 10)
lib.m_mdec_control(0x80000000)
s = lib.m_mdec_status()
check("remis à zéro au milieu : 80040000h", s == 0x80040000, "%08x" % s)
lib.m_poke32(0x1F801088, 0)                             # transfer 0 stopped, as a game does
lib.m_mdec_control(0x60000000)
check("le transfert 0 arrêté par le jeu reste arrêté", lib.m_mdec_status() == 0x80040000)
hw = stream(8, 2)
check("puis un décodage entier, juste", through_dma(hw, 0x30000000) == model(hw, 0x30000000))

print("8. Ce qu'un programme peut donner pour lui nuire")
reset()
noise = [rnd.randrange(1 << 32) for _ in range(0x8000)]
put_words(0x20000, noise)
lib.m_mdec_write(0x3000FFFF)                            # 65535 words of noise
lib.m_poke32(0x1F801080, 0x20000)
lib.m_poke32(0x1F801084, 0xFFFF0020)                    # 65535 blocks of 32 words: more than the memory
lib.m_poke32(0x1F801088, 0x01000201)
lib.m_poke32(0x1F801090, 0x180000)
lib.m_poke32(0x1F801094, 0xFFFF0020)
lib.m_poke32(0x1F801098, 0x01000200)
s = lib.m_mdec_status()
# Its own rules (banc.py, m_mdec_sane): its FIFO in, the words waiting against their macroblocks, the block, the
# tables' places, no value outside the columns marked, the transfers' addresses, what follows it in the machine.
check("bruit, comptes de 65535 : il décode, ses règles tiennent", lib.m_mdec_sane() == 0 and lib.m_mdec_count(0) > 0,
      "%08x, %d blocs, règles %x" % (s, lib.m_mdec_count(0), lib.m_mdec_sane()))
for _ in range(3000):
    lib.m_mdec_write(rnd.randrange(1 << 32))
    lib.m_mdec_read()
check("puis 3 000 mots écrits et lus au hasard : ses règles tiennent", lib.m_mdec_sane() == 0,
      "règles %x" % lib.m_mdec_sane())
lib.m_poke32(0x1F801088, 0)
lib.m_poke32(0x1F801098, 0)
reset()
lib.m_mdec_write(0x40000001)
for _ in range(200):                                    # far more than the tables' 32 words
    lib.m_mdec_write(0x01010101)
lib.m_mdec_write(0x60000000)
for _ in range(32):
    lib.m_mdec_write(0x80008000)                        # the scale table at its most (-32768)
big = [block_hw({k: (511 if k % 2 else -512) for k in range(64)}, 63) for _ in range(6)]
hw = [h for blk in big for h in blk]
qmax = [255] * 64
lib.m_mdec_write(0x40000001)
for _ in range(32):
    lib.m_mdec_write(0xFFFFFFFF)
scale_max = [-32768] * 64
check("valeurs, tables et échelle au plus fort : comme le modèle (sommes sans débordement)",
      through_dma(hw, 0x30000000) == model(hw, 0x30000000, qmax, qmax, scale_max))
# A block ended by a count of zeros past its end (FC07h), then FFFFh begins another that the FE00h added to the odd
# count ends: two blocks. Twice in a row, nothing must be left between them (settled).
past = [0x0400 | 5, 0xFC00 | 7, 0xFFFF]
check("comptes de zéros au-delà de la fin du bloc : sans effet ailleurs (deux fois de suite)",
      all(through_dma(past, 0x28000000) == model(past, 0x28000000, qmax, qmax, scale_max) for _ in range(2))
      and len(model(past, 0x28000000)) == 32)
reset()
tables(QY, QC, SCALE)
for _ in range(100):                                    # the FIFO in full: words lost, never written past it
    lib.m_mdec_write(0x3000FFFF)
# The model: the decoder takes the words until five macroblocks wait (no room for a sixth: 1 024 words), the next 32
# wait in its FIFO, the rest are lost; then transfer 1, at 64 words from the memory's end, goes round to 0.
params = [0x3000FFFF] * 99
took = next(i for i in range(len(params) + 1) if len(decode(halves(params[:i]), 0x30000000, QY, QC, SCALE)) >= 5 * 192)
wrap = decode(halves(params[:took + 32]), 0x30000000, QY, QC, SCALE)
fifo = lib.m_mdec_count(6)
put_words(0x1FFF00, [0xDEADBEEF] * 64)
put_words(0, [0xDEADBEEF] * (len(wrap) - 64 + 8))
dma(1, 0x1FFF00, 0x800)                                 # 2 048 words asked: it waits for the rest
got = get_words(0x1FFF00, 64) + get_words(0, len(wrap) - 64 + 8)
check("entrée trop pleine (%d mots gardés), transfert au bout de la mémoire : %d mots comme le modèle, 64 au bout puis "
      "la suite à 0, rien au-delà ; ses règles tiennent" % (fifo, len(wrap)),
      fifo == 32 and got == wrap + [0xDEADBEEF] * 8 and chcr(1) & 0x01000000 and lib.m_mdec_sane() == 0,
      "%d mots pris d'abord, règles %x" % (took, lib.m_mdec_sane()))
lib.m_poke32(0x1F801098, 0)
# A hostile program, step after step (its own random numbers): the ports and the transfers' registers written and read
# a byte, a halfword or a word at a time, any value (commands of any count, starts again, transfers all at once, by
# blocks, by list, going down, counts of 0 and FFFFh, addresses anywhere), the memory scribbled where transfer 0
# reads; after each step the decoder's own rules must hold (and any undefined act stops the trial: -fsanitize).
fuzz = random.Random(SEED * 31 + 8)
REGS = (MDEC0, MDEC1, 0x1F801080, 0x1F801084, 0x1F801088, 0x1F801090, 0x1F801094, 0x1F801098, DPCR, DICR)


def hostile(reg):
    f = fuzz
    if reg == MDEC0:
        return f.choice([f.choice([0x20000000, 0x28000000, 0x30000000, 0x38000000, 0x3E000000]) | f.randrange(0x10000),
                         0x40000000, 0x40000001, 0x60000000, f.randrange(1 << 32), f.randrange(1 << 32)])
    if reg == MDEC1:
        return f.choice([0x80000000, 0x60000000, 0x40000000, 0x20000000, 0, f.randrange(1 << 32)])
    if reg in (0x1F801080, 0x1F801090):
        return f.choice([f.randrange(1 << 32), 0x1FFF00 + 4 * f.randrange(64), f.randrange(0x200000), 0xFFFFFFFC])
    if reg in (0x1F801084, 0x1F801094):
        return f.choice([0, 0xFFFF0020, 0x00000020, 0x00010000, 0xFFFFFFFF, (f.randrange(1, 64) << 16) | 32,
                         f.randrange(1 << 32)])
    if reg in (0x1F801088, 0x1F801098):
        return f.choice([0x01000200, 0x01000201, 0x01000202, 0x01000203, 0x11000000, 0x11000003, 0x01000400,
                         0x01000401, 0, f.randrange(1 << 32)])
    if reg == DPCR:
        return lib.m_word(DPCR) ^ f.choice([0x8, 0x80, 0x88, 0])
    return f.choice([0x00830000, 0x7F000000, 0x00800000, f.randrange(1 << 32)])


STEPS = 30000
start, broken, reads, writes = time.perf_counter(), None, 0, 0
for step in range(STEPS):
    reg = fuzz.choice(REGS)
    size = fuzz.choice((4, 4, 4, 2, 1))
    at = reg + (fuzz.randrange(4 // size) * size if size < 4 else 0)
    if fuzz.random() < 0.3:
        lib.m_peek(at, size)
        reads += 1
    else:
        value = hostile(reg) >> (8 * (at & 3))
        lib.m_poke(at, value & (0xFF if size == 1 else 0xFFFF if size == 2 else 0xFFFFFFFF), size)
        writes += 1
    if fuzz.random() < 0.01:
        put_words(fuzz.randrange(0, 0x200000 - 256, 4), [fuzz.randrange(1 << 32) for _ in range(64)])
    if lib.m_mdec_sane():
        broken = (step, lib.m_mdec_sane())
        break
spent = time.perf_counter() - start
check("%d pas hostiles (%d écritures, %d lectures ; ports en 8, 16, 32 bits) : ses règles tiennent après chacun"
      % (STEPS, writes, reads), broken is None and lib.m_mdec_count(0) > 0,
      ("au pas %d, règles %x" % broken) if broken else "%d blocs décodés, %.1f s" % (lib.m_mdec_count(0), spent))
lib.m_poke32(0x1F801088, 0)
lib.m_poke32(0x1F801098, 0)
lib.m_poke32(DPCR, lib.m_word(DPCR) | 0x88)
lib.m_poke32(DICR, 0x00830000)
reset()
tables(QY, QC, SCALE)
hw = stream(6, 2)
check("et elle décode encore juste après tout cela", through_dma(hw, 0x30000000) == model(hw, 0x30000000))

print("9. Partie gardée en plein travail, reprise par une machine vidée")
ROOM = 4 << 20
kept = (ctypes.c_ubyte * ROOM)()


def block_ends(hw_):
    """Where each block of the halfwords `hw_` ends (the place after its last halfword), the padding skipped."""
    found, pos, padded = [], 0, list(hw_) + [0xFE00] * 300
    while True:
        while pos < len(hw_) and padded[pos] == 0xFE00:
            pos += 1
        if pos >= len(hw_):
            return found
        pos = rl_decode(padded, pos, QY)[1]
        if pos > len(hw_):
            return found
        found.append(pos)


def snapshot():
    """What the work leaves: the main memory, all the decoder holds, the transfers' registers, the interrupts."""
    regs = [lib.m_word(a) for a in (0x1F801080, 0x1F801084, 0x1F801088, 0x1F801090, 0x1F801094, 0x1F801098, DPCR, DICR,
                                     0x1F801070)]
    return (hashlib.sha256(ctypes.string_at(RAM, 0x200000)).hexdigest(),
            ctypes.string_at(lib.m_mdec_struct(), lib.m_mdec_size()), regs)


def kept_at_work(name, at_work, to_the_end, want):
    """`at_work()` puts the decoder at work (it says how, and whether all it should be is); the machine is kept there;
    `to_the_end()` (the same in both machines) gives what the processor read and what transfer 1 wrote, which must be
    `want`; then a machine emptied (m_start, m_wipe) takes up what was kept and does the same: all must be the same."""
    how, as_meant = at_work()
    n = lib.m_state_save(kept, ROOM)
    first = to_the_end()
    settled(name)
    one = snapshot()
    lib.m_start(0)
    lib.m_wipe()
    taken_up = lib.m_state_load(kept, n)
    second = to_the_end()
    settled(name + ", reprise")
    two = snapshot()
    check("%s : gardée en %d octets, reprise %s" % (name, n, "acceptée" if taken_up else "REFUSÉE"),
          as_meant and n > 0 and taken_up == 1, how)
    check("... jusqu'au bout : les mots comme le modèle", first == want)
    differ = [part for part, a, b in zip(("mémoire", "décodeur", "registres"), one, two) if a != b]
    check("... reprise par une machine vidée : la même suite, mot pour mot, la même machine à la fin",
          second == first and not differ, ", ".join(differ))


# 24 bits: the fifth macroblock ends in a word's low halfword, so that the word which ends it begins the sixth.
while True:
    hw_a = stream(14, 2)
    e = block_ends(hw_a)
    if (e[29] - 1) % 2:
        hw_a = [0xFE00] + hw_a
        e = [x + 1 for x in e]
    if hw_a[e[29]] != 0xFE00:
        break
words_a = sent(hw_a)
model_a = model(hw_a, 0x30000000)
read_first = []


def at_work_a():
    reset(0x40000000)                                   # transfer 0 let run, transfer 1 not
    tables(QY, QC, SCALE)
    put_words(0x40000, words_a)
    put_words(0x100000, [0xDEADBEEF] * 13 * 192)
    lib.m_mdec_write(0x30000000 | len(words_a))
    dma(0, 0x40000, len(words_a))
    read_first[:] = [lib.m_mdec_read() for _ in range(50)]
    dma(1, 0x100000, 13 * 192)
    state = (bool(chcr(0) & 0x01000000), lib.m_mdec_count(6), lib.m_mdec_count(7), lib.m_mdec_count(5),
             lib.m_mdec_count(8), bool(chcr(1) & 0x01000000))
    return ("transfert 0 occupé %s, %d mots dans l'entrée, %d en attente (le 1er macrobloc lu à moitié), bloc commencé "
            "%d (bloc %d), transfert 1 occupé %s" % state), state == (True, 32, 4 * 192 + 142, 1, 4, True)


def to_the_end_a():
    rest = [lib.m_mdec_read() for _ in range(142)]      # the first macroblock, by the processor
    lib.m_mdec_control(0x60000000)                      # transfer 1 let run: all the rest
    return read_first + rest, get_words(0x100000, 13 * 192)


kept_at_work("partie gardée au travail (24 bits : entrée pleine, 5 macroblocs attendent, le 6e commencé)", at_work_a,
             to_the_end_a, (by_blocks(model_a[:192], 2), model_a[192:]))
# 15 bits: transfer 0 ends in the middle of the third macroblock's Y2 (a long block), transfer 1 waits for the rest.
dense = random_block(dense=True)
hw_b = (stream(2, 3) + [h for _ in range(3) for h in random_block()] + dense
        + [h for _ in range(2) for h in random_block()] + stream(1, 3))
cut = (block_ends(hw_b)[14] + 7) // 2                   # (words: Y2's first halfwords given, not its end)
words_b = sent(hw_b)
model_b = model(hw_b, 0x38000000)


def at_work_b():
    reset()
    tables(QY, QC, SCALE)
    put_words(0x40000, words_b)
    put_words(0x100000, [0xDEADBEEF] * 512)
    dma(1, 0x100000, 512)
    lib.m_mdec_write(0x38000000 | len(words_b))
    dma(0, 0x40000, cut)
    state = (bool(chcr(0) & 0x01000000), bool(chcr(1) & 0x01000000), lib.m_mdec_count(7), lib.m_mdec_count(8),
             lib.m_mdec_count(5), bool(lib.m_mdec_status() & 0x20000000))
    return ("transfert 0 occupé %s, transfert 1 occupé %s, %d mots en attente, bloc %d, bloc commencé %d, occupé %s"
            % state), state == (False, True, 0, 1, 1, True) and get_words(0x100000, 256) == model_b[:256]


def to_the_end_b():
    dma(0, 0x40000 + 4 * cut, len(words_b) - cut)
    return [], get_words(0x100000, 512)


kept_at_work("partie gardée au milieu d'un macrobloc (15 bits : Y2 à moitié, transfert 1 en attente)", at_work_b,
             to_the_end_b, ([], model_b))

check("après chacun des %d décodages menés au bout : rien à prendre, au repos, transferts finis, règles tenues"
      % SETTLED["faits"], not SETTLED["faux"], "; ".join(SETTLED["faux"][:3]))
if faults:
    print("ECHEC : " + " ; ".join(faults))
    sys.exit(1)
print("RÉUSSI")
