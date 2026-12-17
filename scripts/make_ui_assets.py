"""The interface's letters and pictograms (M124, docs/INTERFACE.md).

Letters: Aileron Regular (Sora Sagano, dotcolon; "No Rights Reserved",
CC0), the font Pillow carries (ImageFont.load_default), drawn by FreeType at
five sizes, Latin-1 printable characters, 16 levels of coverage. The copy
Pillow carries has no accented letters: they are made here, the plain letter
and an accent drawn in shapes (acute, grave, circumflex, diaeresis, tilde,
ring, cedilla); the few other Latin-1 signs it lacks become "?". Three sizes
keep each letter's own width (the interface's words); since M125 nothing
is drawn in the cells of the text screen any more.

Pictograms: drawn here in shapes (strokes, rings, arcs, polygons) on a grid of
96 units, sampled 4 x 4 times per pixel, at two sizes, 16 levels of coverage.
The kernel tints both and lays them over the image (kernel/paint.c).

Written to kernel/ui_assets.c, never edited by hand.

    python scripts/make_ui_assets.py
"""
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
CODES = list(range(32, 127)) + list(range(160, 256))
# (name, pixel size, cell width or 0 for each letter's own width, cell height or 0 for ascent + descent)
# M125: the two sizes in cells (the text screen in M124's panel) left: every page is drawn in its own letters now.
FONTS = [("small", 18, 0, 0), ("body", 26, 0, 0), ("title", 40, 0, 0), ("display", 72, 0, 0)]
# V1.76.0 (the interface "Arc", the large light title of its draft): the font has one weight; the display size is
# drawn THIN_N times as large, every stroke eaten by THIN points on each side, and brought down to size.
THIN = {"display": 1.45}
THIN_N = 4
# M125: the big size only for the pictograms of the menu's cards (kernel/menu.c; tests/test_interface.py
# checks that every card's is here); tiny, in lists and the status bar.
CARD_ICONS = ["usb", "programs", "wifi", "cpu", "power", "folder", "image", "music", "video", "disc", "harddisk",
              "network", "globe", "forget", "sparkles", "play", "palette", "moon", "gamepad", "keyboard", "tool", "info",
              "volume"]                                 # V1.78.0: Réglages › Son.
# ICON_SIZES: after the pictograms (V1.18.0: some are drawn at the tiny size only).
SAMPLES = 4

# ---- the pictograms, in units of a 96 x 96 grid ----
W = 7.0     # Stroke width.


def ring(cx, cy, r, w=W):
    return ("ring", cx, cy, r, w)


def line(x1, y1, x2, y2, w=W):
    return ("line", x1, y1, x2, y2, w)


def disc(cx, cy, r):
    return ("disc", cx, cy, r)


def box(x, y, w, h, r, stroke=W):
    return ("box", x, y, w, h, r, stroke)


def fill(x, y, w, h, r):
    return ("fill", x, y, w, h, r)


def arc(cx, cy, r, a0, a1, w=W):
    return ("arc", cx, cy, r, a0, a1, w)


def poly(*points):
    return ("poly", points)


def ellipse(cx, cy, rx, ry, w=W):
    return ("ellipse", cx, cy, rx, ry, w)


ICONS = [
    ("home", [line(14, 48, 48, 18), line(48, 18, 82, 48), box(24, 44, 48, 38, 4), box(40, 58, 16, 24, 3)]),
    ("gamepad", [box(10, 30, 76, 40, 18), line(30, 42, 30, 58), line(22, 50, 38, 50), disc(62, 46, 5), disc(72, 56, 5)]),
    ("music", [line(34, 22, 34, 66), line(70, 16, 70, 60), line(34, 22, 70, 16, 9), disc(26, 68, 10), disc(62, 62, 10)]),
    ("image", [box(12, 18, 72, 60, 8), poly((20, 70), (40, 46), (54, 60), (62, 52), (76, 70)), disc(64, 34, 7)]),
    ("disc", [ring(48, 48, 34), ring(48, 48, 9, 6), arc(48, 48, 23, 200, 250, 4)]),
    ("folder", [box(12, 26, 72, 52, 7), line(12, 33, 36, 33), line(36, 33, 42, 20), line(16, 20, 42, 20)]),
    ("usb", [box(30, 32, 36, 50, 6), box(36, 12, 24, 22, 3), fill(41, 18, 5, 6, 1), fill(51, 18, 5, 6, 1)]),
    ("harddisk", [box(12, 26, 72, 44, 8), line(14, 50, 82, 50), disc(68, 60, 4), disc(56, 60, 4)]),
    ("wifi", [arc(48, 74, 56, 225, 315), arc(48, 74, 38, 225, 315), arc(48, 74, 20, 225, 315), disc(48, 74, 6)]),
    ("cable", [box(30, 14, 36, 30, 5), line(40, 14, 40, 6), line(56, 14, 56, 6), line(48, 44, 48, 64), arc(60, 64, 12, 90, 180),
               line(60, 76, 84, 76)]),
    ("globe", [ring(48, 48, 34), ellipse(48, 48, 14, 34, 6), line(16, 38, 80, 38, 5), line(16, 58, 80, 58, 5)]),
    ("desktop", [box(10, 16, 76, 50, 6), line(48, 66, 48, 78), line(30, 80, 66, 80)]),
    ("settings", [ring(48, 48, 22, 8), ring(48, 48, 8, 6)] + [line(48 + 24 * math.cos(math.radians(a)), 48 + 24 * math.sin(math.radians(a)),
                                                                      48 + 34 * math.cos(math.radians(a)), 48 + 34 * math.sin(math.radians(a)), 11)
                                                                 for a in range(0, 360, 45)]),
    ("sparkles", [poly((40, 14), (47, 38), (70, 46), (47, 54), (40, 78), (33, 54), (10, 46), (33, 38)),
                  poly((72, 12), (76, 22), (86, 26), (76, 30), (72, 40), (68, 30), (58, 26), (68, 22))]),
    ("volume", [poly((14, 38), (30, 38), (50, 20), (50, 76), (30, 58), (14, 58)), arc(52, 48, 16, -50, 50), arc(52, 48, 30, -50, 50)]),
    ("keyboard", [box(8, 26, 80, 46, 7)] + [fill(18 + 13 * i, 36, 8, 7, 2) for i in range(5)]
     + [fill(18 + 13 * i, 49, 8, 7, 2) for i in range(5)] + [fill(28, 60, 40, 6, 2)]),
    ("tool", [line(24, 72, 56, 40, 11), ring(64, 32, 15, 8), line(70, 18, 78, 26, 9)]),
    ("cpu", [box(24, 24, 48, 48, 6), box(38, 38, 20, 20, 3, 5)] + [line(36 + 12 * i, 12, 36 + 12 * i, 24, 5) for i in range(3)]
     + [line(36 + 12 * i, 72, 36 + 12 * i, 84, 5) for i in range(3)] + [line(12, 36 + 12 * i, 24, 36 + 12 * i, 5) for i in range(3)]
     + [line(72, 36 + 12 * i, 84, 36 + 12 * i, 5) for i in range(3)]),
    ("thermometer", [box(38, 10, 20, 58, 10), ring(48, 74, 14), line(48, 34, 48, 70, 8), disc(48, 74, 8)]),
    ("memory", [box(10, 28, 76, 34, 5)] + [fill(18 + 15 * i, 35, 10, 20, 2) for i in range(4)]
     + [line(20 + 9 * i, 62, 20 + 9 * i, 72, 4) for i in range(7)]),
    ("info", [ring(48, 48, 34), disc(48, 30, 5), line(48, 44, 48, 66, 8)]),
    ("power", [arc(48, 52, 30, -60, 240), line(48, 12, 48, 46, 8)]),
    ("programs", [box(14, 14, 30, 30, 7), box(52, 14, 30, 30, 7), box(14, 52, 30, 30, 7), box(52, 52, 30, 30, 7)]),
    ("play", [ring(48, 48, 34), poly((40, 32), (66, 48), (40, 64))]),
    ("forget", [ring(48, 48, 34), line(34, 34, 62, 62), line(62, 34, 34, 62)]),
    ("alert", [line(48, 14, 14, 78), line(48, 14, 82, 78), line(14, 78, 82, 78), line(48, 38, 48, 58, 8), disc(48, 68, 5)]),
    ("network", [box(36, 10, 24, 20, 4), box(10, 66, 24, 20, 4), box(62, 66, 24, 20, 4), line(48, 30, 48, 48), line(22, 48, 74, 48),
                 line(22, 48, 22, 66), line(74, 48, 74, 66)]),
    # M125: Multimédia's videos, the settings' colour and rest, the pages' kinds of files and their questions.
    ("video", [box(10, 22, 76, 52, 8), poly((40, 34), (62, 48), (40, 62))]),
    ("palette", [ring(48, 48, 34), disc(34, 36, 6), disc(52, 28, 6), disc(68, 42, 6), disc(38, 60, 6)]),
    ("moon", [poly(*([(48 + 32 * math.cos(math.radians(a)), 48 + 32 * math.sin(math.radians(a))) for a in range(60, 301, 10)]
                     + [(62 + 27.8 * math.cos(math.radians(a)), 48 + 27.8 * math.sin(math.radians(a))) for a in range(274, 85, -10)])),
              disc(78, 22, 4), disc(84, 40, 3)]),
    ("file", [line(24, 12, 58, 12), line(58, 12, 74, 28), line(74, 28, 74, 84), line(74, 84, 24, 84), line(24, 84, 24, 12),
              line(58, 12, 58, 28, 5), line(58, 28, 74, 28, 5)]),
    ("text", [line(24, 12, 58, 12), line(58, 12, 74, 28), line(74, 28, 74, 84), line(74, 84, 24, 84), line(24, 84, 24, 12),
              line(36, 44, 62, 44, 5), line(36, 56, 62, 56, 5), line(36, 68, 54, 68, 5)]),
    ("lock", [box(24, 44, 48, 40, 8), arc(48, 44, 15, 180, 360, 8), disc(48, 64, 5)]),
    ("question", [ring(48, 48, 34), arc(48, 38, 11, 190, 90, 7), line(48, 49, 48, 55, 7), disc(48, 66, 5)]),
    ("check", [ring(48, 48, 34), line(32, 50, 44, 62, 8), line(44, 62, 66, 36, 8)]),
    ("link", [box(12, 37, 42, 22, 11), box(42, 37, 42, 22, 11)]),
    # V1.18.0: the guide button's panel, the player's orders.
    ("pause", [fill(24, 18, 17, 60, 5), fill(55, 18, 17, 60, 5)]),
    ("next", [poly((16, 20), (60, 48), (16, 76)), fill(64, 20, 14, 56, 4)]),
    ("previous", [fill(18, 20, 14, 56, 4), poly((80, 20), (36, 48), (80, 76))]),
    # V1.34.0: the top bar says when a mouse is there (a keyboard and the pads have theirs).
    ("mouse", [box(26, 10, 44, 76, 22), line(48, 12, 48, 38, 6), line(28, 40, 68, 40, 6)]),
    # V1.78.0: the sky, for the weather in the top bar (a clear night is the moon's).
    ("sun", [disc(48, 48, 15)] + [line(48 + 25 * math.cos(math.radians(a)), 48 + 25 * math.sin(math.radians(a)),
                                       48 + 36 * math.cos(math.radians(a)), 48 + 36 * math.sin(math.radians(a)), 7) for a in range(0, 360, 45)]),
    ("partly", [disc(64, 30, 12)] + [line(64 + 19 * math.cos(math.radians(a)), 30 + 19 * math.sin(math.radians(a)),
                                          64 + 27 * math.cos(math.radians(a)), 30 + 27 * math.sin(math.radians(a)), 6) for a in range(180, 451, 45)]
               + [fill(10, 54, 68, 26, 13), disc(34, 54, 16), disc(54, 50, 20)]),
    ("cloud", [fill(10, 46, 76, 30, 15), disc(36, 46, 18), disc(60, 40, 22)]),
    ("rain", [fill(10, 30, 76, 28, 14), disc(36, 30, 17), disc(60, 26, 20), line(30, 68, 24, 84, 7), line(50, 68, 44, 84, 7),
              line(70, 68, 64, 84, 7)]),
    ("snow", [fill(10, 30, 76, 28, 14), disc(36, 30, 17), disc(60, 26, 20), disc(28, 76, 6), disc(48, 80, 6), disc(68, 76, 6)]),
    ("storm", [fill(10, 26, 76, 28, 14), disc(36, 26, 17), disc(60, 22, 20), poly((52, 56), (36, 74), (48, 74), (40, 92), (62, 68), (50, 68))]),
    ("fog", [line(14, 30, 82, 30, 8), line(22, 48, 74, 48, 8), line(14, 66, 82, 66, 8)]),
]
ICON_NAMES = [name for name, _ in ICONS]
# V1.18.0: the panel's own pictograms are drawn in its rows only, at the tiny size: not at the others, for the
# kernel's window.
TINY_ONLY = ["pause", "next", "previous", "mouse", "sun", "partly", "cloud", "rain", "snow", "storm", "fog"]
# V1.74.0 (the layout "arc"): the sections' own pictograms at 64 points, for the chosen section's disc on the arc.
ARC_ICONS = ["home", "programs", "gamepad", "play", "folder", "settings", "cpu"]
ICON_SIZES = [("big", 96, CARD_ICONS), ("small", 40, [n for n in ICON_NAMES if n not in TINY_ONLY]), ("tiny", 28, None),
              ("arc", 64, ARC_ICONS)]


def coverage(shapes, size):
    """Ink coverage (0..1) of each pixel, sampled SAMPLES x SAMPLES times."""
    n = size * SAMPLES
    scale = 96.0 / n
    ys, xs = np.mgrid[0:n, 0:n].astype(np.float64)
    x, y = (xs + 0.5) * scale, (ys + 0.5) * scale
    ink = np.zeros((n, n), dtype=bool)
    for s in shapes:
        kind = s[0]
        if kind == "ring":
            _, cx, cy, r, w = s
            d = np.hypot(x - cx, y - cy)
            ink |= np.abs(d - r) <= w / 2
        elif kind == "disc":
            _, cx, cy, r = s
            ink |= np.hypot(x - cx, y - cy) <= r
        elif kind == "line":
            _, x1, y1, x2, y2, w = s
            dx, dy = x2 - x1, y2 - y1
            t = np.clip(((x - x1) * dx + (y - y1) * dy) / (dx * dx + dy * dy), 0, 1)
            ink |= np.hypot(x - x1 - t * dx, y - y1 - t * dy) <= w / 2
        elif kind in ("box", "fill"):
            if kind == "box":
                _, bx, by, bw, bh, r, w = s
            else:
                _, bx, by, bw, bh, r = s
                w = None

            def inside(inset, radius):
                lo_x, hi_x, lo_y, hi_y = bx + inset, bx + bw - inset, by + inset, by + bh - inset
                radius = max(radius, 0.0)
                cx = np.clip(x, lo_x + radius, hi_x - radius)
                cy = np.clip(y, lo_y + radius, hi_y - radius)
                return (x >= lo_x) & (x <= hi_x) & (y >= lo_y) & (y <= hi_y) & (np.hypot(x - cx, y - cy) <= radius)
            if w is None:
                ink |= inside(0.0, r)
            else:
                ink |= inside(-w / 2, r + w / 2) & ~inside(w / 2, max(r - w / 2, 0.0))
        elif kind == "arc":
            _, cx, cy, r, a0, a1, w = s
            d = np.hypot(x - cx, y - cy)
            a = (np.degrees(np.arctan2(y - cy, x - cx)) - a0) % 360
            span = (a1 - a0) % 360 or 360
            on = (np.abs(d - r) <= w / 2) & (a <= span)
            ends = [(cx + r * math.cos(math.radians(b)), cy + r * math.sin(math.radians(b))) for b in (a0, a1)]
            for ex, ey in ends:                                 # Round ends.
                on |= np.hypot(x - ex, y - ey) <= w / 2
            ink |= on
        elif kind == "ellipse":
            _, cx, cy, rx, ry, w = s
            # Distance to an ellipse, approximated by the normalised radius times the local scale.
            q = np.hypot((x - cx) / rx, (y - cy) / ry)
            grad = np.hypot((x - cx) / (rx * rx), (y - cy) / (ry * ry)) / np.maximum(q, 1e-6)
            ink |= np.abs(q - 1) / np.maximum(grad, 1e-6) <= w / 2
        elif kind == "poly":
            points = s[1]
            inside = np.zeros_like(ink)
            for (x1, y1), (x2, y2) in zip(points, points[1:] + points[:1]):
                cond = (y1 > y) != (y2 > y)
                xs_cross = x1 + (y - y1) * (x2 - x1) / ((y2 - y1) if y2 != y1 else 1e-9)
                inside ^= cond & (x < xs_cross)
            ink |= inside
    return ink.reshape(size, SAMPLES, size, SAMPLES).mean(axis=(1, 3))


def to_levels(alpha):
    """0..1 -> 0..15, as integers."""
    return np.clip(np.rint(alpha * 15), 0, 15).astype(np.uint8)


def pack(levels):
    """Rows of 4-bit levels, two per byte, high nibble first, each row padded to a whole byte."""
    h, w = levels.shape
    if w % 2:
        levels = np.concatenate([levels, np.zeros((h, 1), dtype=np.uint8)], axis=1)
    return bytes(((levels[:, 0::2] << 4) | levels[:, 1::2]).astype(np.uint8).flatten())


# Latin-1 letters made of a plain letter and an accent.
ACCENTS = {}
for letters, accent in (("\xe0\xc0", "grave"), ("\xe1\xc1", "acute"), ("\xe2\xc2", "circumflex"), ("\xe3\xc3", "tilde"),
                        ("\xe4\xc4", "diaeresis"), ("\xe5\xc5", "ring")):
    ACCENTS[letters[0]], ACCENTS[letters[1]] = ("a", accent), ("A", accent)
for base, small, capital in (("e", "\xe8\xe9\xea\xeb", "\xc8\xc9\xca\xcb"), ("i", "\xec\xed\xee\xef", "\xcc\xcd\xce\xcf"),
                             ("o", "\xf2\xf3\xf4\xf6", "\xd2\xd3\xd4\xd6"), ("u", "\xf9\xfa\xfb\xfc", "\xd9\xda\xdb\xdc")):
    for k, accent in enumerate(("grave", "acute", "circumflex", "diaeresis")):
        ACCENTS[small[k]], ACCENTS[capital[k]] = (base, accent), (base.upper(), accent)
ACCENTS.update({"\xf5": ("o", "tilde"), "\xd5": ("O", "tilde"), "\xf1": ("n", "tilde"), "\xd1": ("N", "tilde"),
                "\xe7": ("c", "cedilla"), "\xc7": ("C", "cedilla"), "\xfd": ("y", "acute"), "\xdd": ("Y", "acute"),
                "\xff": ("y", "diaeresis")})


def accent_cover(kind, cx, top, base, size, width, height):
    """Coverage (0..1) of an accent drawn in shapes: centred on cx, its bottom at `top` (its
    hook from `base` for the cedilla), in points of an image width x height."""
    s, w = float(size), max(1.2, size * 0.075)
    n = SAMPLES
    ys, xs = np.mgrid[0:height * n, 0:width * n].astype(np.float64)
    x, y = (xs + 0.5) / n, (ys + 0.5) / n

    def seg(x1, y1, x2, y2, thick=w):
        dx, dy = x2 - x1, y2 - y1
        tt = np.clip(((x - x1) * dx + (y - y1) * dy) / (dx * dx + dy * dy), 0, 1)
        return np.hypot(x - x1 - tt * dx, y - y1 - tt * dy) <= thick / 2
    if kind == "acute":
        ink = seg(cx - 0.07 * s, top, cx + 0.07 * s, top - 0.17 * s)
    elif kind == "grave":
        ink = seg(cx + 0.07 * s, top, cx - 0.07 * s, top - 0.17 * s)
    elif kind == "circumflex":
        ink = seg(cx - 0.12 * s, top, cx, top - 0.14 * s) | seg(cx, top - 0.14 * s, cx + 0.12 * s, top)
    elif kind == "diaeresis":
        r = w * 0.75
        ink = (np.hypot(x - (cx - 0.1 * s), y - (top - r)) <= r) | (np.hypot(x - (cx + 0.1 * s), y - (top - r)) <= r)
    elif kind == "tilde":
        ink = np.zeros_like(x, dtype=bool)
        steps = 12
        pts = [(cx - 0.13 * s + 0.26 * s * k / steps, top - 0.05 * s - 0.04 * s * math.sin(2 * math.pi * k / steps))
               for k in range(steps + 1)]
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            ink |= seg(x1, y1, x2, y2)
    elif kind == "ring":
        r = 0.065 * s
        ink = np.abs(np.hypot(x - cx, y - (top - r - w / 2)) - r) <= w / 2.4
    else:                                                       # cedilla, under the baseline
        ink = seg(cx, base - 0.02 * s, cx + 0.02 * s, base + 0.08 * s) | seg(cx + 0.02 * s, base + 0.08 * s, cx + 0.08 * s,
                                                                              base + 0.13 * s)
        ink |= seg(cx + 0.08 * s, base + 0.13 * s, cx - 0.04 * s, base + 0.2 * s)
    return ink.reshape(height, n, width, n).mean(axis=(1, 3))


def glyphs(size, cell_w=0, cell_h=0, margin=1):
    """(box width, height, baseline, advances, levels): each letter in a box one point (`margin`) wider on
    each side than the widest; in a cell font, centred in its cell and advancing by the cell."""
    font = ImageFont.load_default(size=size)
    ascent, descent = font.getmetrics()
    chars = [bytes([code]).decode("latin-1") for code in CODES]
    missing = bytes(font.getmask("\u2603"))

    def drawn(ch):
        """What the font draws for ch: itself, its plain letter, or "?" when it has nothing."""
        if ch in ACCENTS:
            return ACCENTS[ch][0]
        if ch == "\xa0":
            return " "
        return ch if bytes(font.getmask(ch)) != missing else "?"
    real = [int(round(font.getlength(drawn(ch)))) for ch in chars]
    box = (cell_w or max(real)) + 2 * margin
    height = cell_h or ascent + descent
    top = (height - ascent - descent) // 2
    baseline = top + ascent
    # The tops of the small and the capital letters, where accents rest.
    def ink_top(ch):
        image = Image.new("L", (box, height), 0)
        ImageDraw.Draw(image).text((margin, top), ch, font=font, fill=255)
        rows = np.nonzero(np.asarray(image).max(axis=1))[0]
        return int(rows[0]) if len(rows) else baseline
    x_top, cap_top = ink_top("x"), ink_top("H")
    data = []
    for ch, advance in zip(chars, real):
        image = Image.new("L", (box, height), 0)
        x = margin + ((cell_w - advance) // 2 if cell_w else 0)
        ImageDraw.Draw(image).text((x, top), drawn(ch), font=font, fill=255)
        level = np.asarray(image, dtype=np.float64) / 255.0
        if ch in ACCENTS:
            plain, accent = ACCENTS[ch]
            if plain == "i":
                level[:max(0, x_top - 1), :] = 0                 # The dot goes: the accent takes its place.
            cols = np.nonzero(level.max(axis=0))[0]
            cx = (cols[0] + cols[-1] + 1) / 2.0 if len(cols) else box / 2.0
            rest = (cap_top if plain.isupper() else x_top) - max(1.0, size * 0.06)
            if accent == "cedilla":
                cover = accent_cover(accent, cx, rest, float(baseline), size, box, height)
            else:
                cover = accent_cover(accent, cx, rest, float(baseline), size, box, height)
            level = np.maximum(level, cover)
        data.append(to_levels(level))
    advances = [cell_w] * len(chars) if cell_w else real
    return box, height, baseline, advances, data


def glyphs_thin(size, thin):
    """V1.76.0: the letters of `size` lighter than the font draws them: each drawn THIN_N times as large, what is
    nearer than `thin` points to the paper taken away, and the rest averaged down to size."""
    n = THIN_N
    box, height, baseline, advances, data = glyphs(size * n, margin=n)
    reach = thin * n
    near = [(dy, dx) for dy in range(-int(reach) - 1, int(reach) + 2) for dx in range(-int(reach) - 1, int(reach) + 2)
            if dx * dx + dy * dy <= reach * reach]
    pad = int(reach) + 2
    wide, high = -(-box // n) * n, -(-height // n) * n
    out = []
    for g in data:
        ink = np.zeros((high + 2 * pad, wide + 2 * pad), dtype=bool)
        ink[pad:pad + height, pad:pad + box] = g >= 8
        kept = ink.copy()
        for dy, dx in near:
            kept &= np.roll(np.roll(ink, dy, axis=0), dx, axis=1)
        level = kept[pad:pad + high, pad:pad + wide].reshape(high // n, n, wide // n, n).mean(axis=(1, 3))
        out.append(to_levels(level))
    return wide // n, high // n, int(round(baseline / n)), [int(round(a / n)) for a in advances], out


def icon_levels(size, only=None):
    return [to_levels(coverage(shapes, size)) for name, shapes in ICONS if only is None or name in only]


def c_array(name, data, kind="u8"):
    out = ["const %s %s[%d] = {" % (kind, name, len(data))]
    for k in range(0, len(data), 24):
        out.append("    " + "".join("0x%02x," % b for b in data[k:k + 24]))
    out.append("};")
    return out


def c_source():
    out = ["/* XenonOS's interface: letters and pictograms (M124, M125). Generated by",
           " * scripts/make_ui_assets.py, never edit by hand. The letters are drawn from",
           " * Aileron Regular by Sora Sagano, \"No Rights Reserved\" (CC0), as Pillow carries",
           " * it (THIRD_PARTY.md); the pictograms are XenonOS's own. */",
           '#include "ui_assets.h"', ""]
    for name, size, cell_w, cell_h in FONTS:
        width, height, baseline, advances, data = glyphs_thin(size, THIN[name]) if name in THIN else glyphs(size, cell_w, cell_h)
        # V1.23.5 (the review of 7 December 2026): signs drawn alike are kept once (some 35 a font are
        # the "?" of a sign the font lacks, and the two spaces are empty): each sign's place in slot_*.
        kept, slots = [], []
        for g in data:
            one = pack(g)
            if one not in kept: kept.append(one)
            slots.append(kept.index(one))
        # V1.23.6 (the review of 7 December 2026): each drawing cut down to its ink (nine points in ten of
        # a sign's box are empty): where the ink starts in the box and how big it is (box_*), and where
        # its rows are (offset_*). An empty drawing (the space) has no ink at all.
        whole = {}
        for g in data: whole.setdefault(pack(g), g)
        packed, boxes, offsets = b"", [], []
        for one in kept:
            g = whole[one]
            rows, cols = np.nonzero(g.max(axis=1))[0], np.nonzero(g.max(axis=0))[0]
            offsets.append(len(packed))
            if not len(rows):
                boxes += [0, 0, 0, 0]
                continue
            top, bottom, left, right = int(rows[0]), int(rows[-1]) + 1, int(cols[0]), int(cols[-1]) + 1
            boxes += [left, top, right - left, bottom - top]
            packed += pack(g[top:bottom, left:right])
        assert max(boxes) < 256
        out += c_array("glyphs_%s" % name, packed)
        out += c_array("advance_%s" % name, bytes(advances))
        out += c_array("slot_%s" % name, bytes(slots))
        out += c_array("box_%s" % name, bytes(boxes))
        out.append("const u32 offset_%s[%d] = {" % (name, len(offsets)))
        for k in range(0, len(offsets), 12):
            out.append("    " + "".join("%du," % v for v in offsets[k:k + 12]))
        out.append("};")
        out.append("const struct xo_font xo_font_%s = {%du, %du, %du, glyphs_%s, advance_%s, slot_%s, box_%s, offset_%s};"
                   % (name, width, height, baseline, name, name, name, name, name))
        out.append("")
    for name, size, only in ICON_SIZES:
        drawn = [n for n in ICON_NAMES if only is None or n in only]
        # V1.23.6 (the review of 7 December 2026): as the letters, each pictogram cut down to its ink
        # (two points in five of its square are empty): its box in the square, and where its rows are.
        packed, boxes, offsets = b"", [], []
        for g in icon_levels(size, only):
            rows, cols = np.nonzero(g.max(axis=1))[0], np.nonzero(g.max(axis=0))[0]
            offsets.append(len(packed))
            if not len(rows):
                boxes += [0, 0, 0, 0]
                continue
            top, bottom, left, right = int(rows[0]), int(rows[-1]) + 1, int(cols[0]), int(cols[-1]) + 1
            boxes += [left, top, right - left, bottom - top]
            packed += pack(g[top:bottom, left:right])
        assert max(boxes) < 256 and len(offsets) == len(drawn)
        out += c_array("icons_%s" % name, packed)
        out += c_array("slots_%s" % name, bytes(drawn.index(n) if n in drawn else 255 for n in ICON_NAMES))
        out += c_array("icon_box_%s" % name, bytes(boxes))
        out.append("const u32 icon_offset_%s[%d] = {" % (name, len(offsets)))
        for k in range(0, len(offsets), 12):
            out.append("    " + "".join("%du," % v for v in offsets[k:k + 12]))
        out.append("};")
        out.append("const struct xo_icons xo_icons_%s = {%du, %du, icons_%s, slots_%s, icon_box_%s, icon_offset_%s};"
                   % (name, size, len(ICONS), name, name, name, name))
        out.append("")
    # A quarter of a sine, then the whole turn, 1024 steps, scaled by 16384.
    sine = [int(round(16384 * math.sin(2 * math.pi * i / 1024))) for i in range(1024)]
    out.append("const short xo_sine[1024] = {")
    for k in range(0, 1024, 16):
        out.append("    " + " ".join("%d," % v for v in sine[k:k + 16]))
    out.append("};")
    out.append("")
    return "\n".join(out)


def header():
    out = ["#ifndef XENONOS_UI_ASSETS_H", "#define XENONOS_UI_ASSETS_H", '#include "xenonos.h"', "",
           "/* M124: the interface's letters and pictograms (scripts/make_ui_assets.py,",
           " * kernel/ui_assets.c, generated). Coverage in 16 levels, two pixels a byte,",
           " * high nibble first, each row padded to a whole byte. */",
           "struct xo_font {",
           "    u32 width, height;          /* Every glyph's box: drawn one point before the pen. */",
           "    u32 baseline;               /* From the box's top. */",
           "    const u8 *glyphs;           /* Each drawing's ink only, its rows padded to a whole byte. */",
           "    const u8 *advance;          /* How far each moves the pen. */",
           "    const u8 *slot;             /* V1.23.5: each sign's drawing (signs drawn alike share one). */",
           "    const u8 *box;              /* V1.23.6: for each drawing, its ink in the box: left, top, width, height. */",
           "    const u32 *offset;          /* V1.23.6: for each drawing, where its rows start in glyphs. */",
           "};",
           "struct xo_icons {",
           "    u32 size, count;",
           "    const u8 *data;             /* Each pictogram's ink only, its rows padded to a whole byte. */",
           "    const u8 *slot;             /* M125: each pictogram's number at this size; 255: not at this size. */",
           "    const u8 *box;              /* V1.23.6: for each, its ink in the square: left, top, width, height. */",
           "    const u32 *offset;          /* V1.23.6: for each, where its rows start in data. */",
           "};",
           "extern const struct xo_font " + ", ".join("xo_font_%s" % n for n, *_ in FONTS) + ";",
           "extern const struct xo_icons " + ", ".join("xo_icons_%s" % n for n, *_ in ICON_SIZES) + ";",
           "extern const short xo_sine[1024];      /* sin(2 pi i / 1024) x 16384. */",
           "",
           "enum {"]
    out += ["    XO_ICON_%s," % n.upper() for n in ICON_NAMES]
    out += ["    XO_ICON_COUNT", "};", "", "#endif", ""]
    return "\n".join(out)


def main():
    (ROOT / "kernel/ui_assets.c").write_text(c_source(), encoding="utf-8", newline="\n")
    (ROOT / "include/ui_assets.h").write_text(header(), encoding="utf-8", newline="\n")
    print("kernel/ui_assets.c and include/ui_assets.h written")


if __name__ == "__main__":
    main()
