"""V1.86.0 (the user's "Changer toutes les petites images par de vraies", 23 December 2026): the real objects
that stand for the menu's cards, drawn on a 96-unit grid at 8 x (scripts/make_objets.py makes the kernel's
pictures of them). XenonOS's own drawings, shapes only.

Each object is lit from the upper left. Its plastic takes `accent` (the theme's colour in the cards; a dark
graphite on the tiles of the interface "Arc", the user's choice B); metal, glass and lights keep their own.
The canvas holds its colours over black (premultiplied by their coverage).
"""
import math

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

S = 8
N = 96 * S
YY, XX = np.mgrid[0:N, 0:N] / S


def u(v):
    return v * S


class Canvas:
    def __init__(self):
        self.rgb = np.zeros((N, N, 3))
        self.a = np.zeros((N, N))

    def put(self, m, colour, alpha=1.0):
        m = np.clip(m * alpha, 0, 1)
        c = np.asarray(colour, float)
        if c.ndim == 1:
            c = c[None, None, :]
        self.rgb = self.rgb * (1 - m[..., None]) + c * m[..., None]
        self.a = self.a * (1 - m) + m

    def image(self):
        img = np.dstack([np.clip(self.rgb, 0, 255), np.clip(self.a * 255, 0, 255)]).astype(np.uint8)
        return Image.fromarray(img, "RGBA")


def shape(fn, blur=0.0):
    m = Image.new("L", (N, N), 0)
    fn(ImageDraw.Draw(m))
    if blur:
        m = m.filter(ImageFilter.GaussianBlur(u(blur)))
    return np.asarray(m, float) / 255.0


def rr(x0, y0, x1, y1, r, blur=0.0):
    return shape(lambda d: d.rounded_rectangle([u(x0), u(y0), u(x1), u(y1)], radius=u(r), fill=255), blur)


def el(x0, y0, x1, y1, blur=0.0):
    return shape(lambda d: d.ellipse([u(x0), u(y0), u(x1), u(y1)], fill=255), blur)


def pg(points, blur=0.0):
    return shape(lambda d: d.polygon([(u(x), u(y)) for x, y in points], fill=255), blur)


def ln(points, w, blur=0.0):
    return shape(lambda d: d.line([(u(x), u(y)) for x, y in points], fill=255, width=int(u(w)), joint="curve"), blur)


def lit(colour, x0, x1, y0, y1, side=0.75, top=0.14):
    """The colour lit from the upper left over the box x0..x1, y0..y1."""
    t = np.clip((XX - x0) / max(x1 - x0, 1e-6), 0, 1)
    v = np.clip((YY - y0) / max(y1 - y0, 1e-6), 0, 1)
    k = (1 + side / 2) - side * t
    k = k * (1 + top / 2 - top * v)
    return np.clip(np.asarray(colour, float)[None, None, :] * k[..., None], 0, 255)


def steel(x0, x1, y0, y1):
    t = np.clip((XX - x0) / max(x1 - x0, 1e-6), 0, 1)
    a, b, c = np.array([240, 240, 248.0]), np.array([146, 146, 166.0]), np.array([206, 206, 222.0])
    out = np.where((t < 0.55)[..., None], a + (b - a) * (t / 0.55)[..., None],
                   b + (c - b) * ((t - 0.55) / 0.45)[..., None])
    return out * (1 - 0.10 * np.clip((YY - y0) / max(y1 - y0, 1e-6), 0, 1))[..., None]


def gold(x0, x1):
    t = np.clip((XX - x0) / max(x1 - x0, 1e-6), 0, 1)
    return np.array([255, 222, 120.0]) * (1.1 - 0.4 * t)[..., None]


WHITE = (255, 255, 255)
SHADOW = (4, 3, 16)


def shadow(c, x0, y0, x1, y1, a=0.5):
    c.put(el(x0, y0, x1, y1, blur=3), SHADOW, a)


def gloss(c, m, x0, y0, x1, y1, a=0.25):
    c.put(rr(x0, y0, x1, y1, 2, blur=1.2) * m, WHITE, a)


# ---------------------------------------------------------------------------------------------- the objects

def usb(c, accent):
    shadow(c, 26, 82, 70, 92, 0.55)
    c.put(rr(33, 9, 63, 38, 2.5), steel(33, 63, 9, 38))
    for x0 in (38.5, 50.5):
        c.put(rr(x0, 16, x0 + 7, 23, 0.8), (28, 26, 48))
        c.put(rr(x0, 21.6, x0 + 7, 23, 0.4), (95, 92, 125), 0.8)
    c.put(rr(34.5, 9.8, 61.5, 11.4, 0.8), WHITE, 0.55)
    body = rr(27, 34, 69, 88, 9)
    c.put(body, lit(accent, 27, 69, 34, 88, side=0.8))
    c.put(rr(27, 34, 69, 37.5, 1.5) * body, (30, 24, 70), 0.55)
    c.put(rr(36, 50, 60, 76, 6), lit(np.asarray(accent) * 0.62, 36, 60, 50, 76, side=0.4))
    c.put(rr(36, 50, 60, 51.6, 1), (20, 14, 60), 0.45)
    c.put(rr(36.5, 74.6, 59.5, 76, 1), WHITE, 0.18)
    c.put(rr(28.2, 38, 30.4, 84, 1.1), WHITE, 0.35)
    gloss(c, body, 31.5, 40, 35, 82, 0.28)
    c.put(el(44, 40.5, 52, 48.5, blur=1.6) * body, (170, 255, 235), 0.55)
    c.put(el(46.3, 42.8, 49.7, 46.2), (225, 255, 248))
    c.put(el(44.8, 79.2, 51.2, 85.6), (22, 18, 52))
    c.put(el(45.6, 80.0, 50.4, 84.8), (60, 50, 120))


def harddisk(c, accent):
    """An opened 3.5-inch drive: its aluminium case, the mirror platter, the arm."""
    shadow(c, 12, 82, 84, 94, 0.5)
    case = rr(14, 8, 82, 90, 6)
    c.put(case, steel(14, 82, 8, 90) * 0.92)
    c.put(rr(17, 11, 79, 87, 4), steel(17, 79, 11, 87) * 0.78)          # the recess
    # platter: a mirror, with the light sweeping round it
    px, py, pr = 46, 42, 27
    ang = np.arctan2(YY - py, XX - px)
    rad = np.hypot(XX - px, YY - py)
    sweep = 0.5 + 0.5 * np.cos(2 * (ang + 0.8))
    plat = (np.array([120, 124, 150.0]) + np.array([130, 128, 105.0]) * sweep[..., None])
    plat = plat * (0.92 + 0.08 * np.cos(rad * 2.2))[..., None]
    c.put(el(px - pr - 1.5, py - pr - 1.5, px + pr + 1.5, py + pr + 1.5), (60, 60, 78))
    c.put(el(px - pr, py - pr, px + pr, py + pr), plat)
    c.put(el(px - 8, py - 8, px + 8, py + 8), steel(px - 8, px + 8, py - 8, py + 8))
    c.put(el(px - 3, py - 3, px + 3, py + 3), (70, 70, 90))
    for a in range(0, 360, 60):                                          # the clamp's screws
        sx, sy = px + 5.5 * math.cos(math.radians(a)), py + 5.5 * math.sin(math.radians(a))
        c.put(el(sx - 1, sy - 1, sx + 1, sy + 1), (90, 90, 110))
    # the arm, from its pivot to the head
    c.put(ln([(68, 74), (52, 34)], 5.5, blur=0.8), SHADOW, 0.4)
    c.put(ln([(68, 72), (52, 32)], 4.6), steel(50, 70, 30, 74))
    c.put(pg([(49.5, 29.5), (54.5, 31.5), (52.5, 35.5), (48.5, 33.5)]), (60, 60, 75))
    # the coil's cover: the theme's plastic
    cov = pg([(60, 66), (78, 62), (80, 84), (62, 86), (58, 78)])
    c.put(cov, lit(accent, 58, 80, 62, 86, side=0.7))
    c.put(el(63, 67, 73, 77), steel(63, 73, 67, 77))
    c.put(el(66, 70, 70, 74), (70, 70, 90))
    gloss(c, cov, 61, 68, 63.5, 82, 0.25)
    for x, y in ((19, 13), (77, 13), (19, 85), (77, 85)):               # the case's screws
        c.put(el(x - 2.2, y - 2.2, x + 2.2, y + 2.2), (90, 92, 110))
        c.put(ln([(x - 1.3, y), (x + 1.3, y)], 0.8), (40, 40, 52))
    c.put(rr(15, 9, 81, 10.6, 1), WHITE, 0.45)


def disc(c, accent):
    shadow(c, 14, 80, 82, 94, 0.45)
    cx, cy, r = 48, 46, 38
    ang = np.arctan2(YY - cy, XX - cx)
    rad = np.hypot(XX - cx, YY - cy)
    # silver with a rainbow sheen, tinted by the plastic colour
    hue = (ang * 2 + rad * 0.05) % (2 * math.pi)
    rain = np.stack([0.5 + 0.5 * np.cos(hue), 0.5 + 0.5 * np.cos(hue - 2.1), 0.5 + 0.5 * np.cos(hue + 2.1)], -1)
    sheen = 0.5 + 0.5 * np.cos(2 * (ang + 0.7))
    base = np.array([178, 180, 196.0])[None, None, :] * (0.78 + 0.30 * sheen[..., None])
    col = base * 0.72 + rain * 255 * 0.20 + np.asarray(accent, float) * 0.12
    c.put(el(cx - r, cy - r, cx + r, cy + r), col)
    c.put(el(cx - r, cy - r, cx + r, cy + r) - el(cx - r + 1.2, cy - r + 1.2, cx + r - 1.2, cy + r - 1.2), WHITE, 0.5)
    c.put(el(cx - 15, cy - 15, cx + 15, cy + 15), (210, 214, 228), 0.85)     # the clear inner ring
    c.put(el(cx - 11, cy - 11, cx + 11, cy + 11), lit(accent, cx - 11, cx + 11, cy - 11, cy + 11), 0.9)
    hole = el(cx - 5.5, cy - 5.5, cx + 5.5, cy + 5.5)
    c.rgb = c.rgb * (1 - hole[..., None])
    c.a = c.a * (1 - hole)
    c.put(el(cx - 6.5, cy - 6.5, cx + 6.5, cy + 6.5) - el(cx - 5.5, cy - 5.5, cx + 5.5, cy + 5.5), (90, 90, 110), 0.9)
    streak = pg([(cx - 30, cy - 16), (cx - 22, cy - 26), (cx + 4, cy - 4), (cx - 4, cy + 4)], blur=2.5)
    c.put(streak * el(cx - r, cy - r, cx + r, cy + r), WHITE, 0.35)


def network(c, accent):
    """The network drive: a small box with two drive bays and its lights."""
    shadow(c, 18, 82, 78, 94, 0.55)
    body = rr(20, 8, 76, 88, 7)
    c.put(body, lit(accent, 20, 76, 8, 88, side=0.8))
    c.put(rr(24, 12, 72, 84, 4), lit(np.asarray(accent) * 0.75, 24, 72, 12, 84, side=0.5))
    for y in (16, 44):                                                   # the two bays
        c.put(rr(27, y, 69, y + 24, 3), (30, 28, 44))
        c.put(rr(28, y + 1, 68, y + 23, 2.5), steel(28, 68, y, y + 24) * 0.62)
        for k in range(5):
            c.put(rr(31, y + 5 + k * 3.2, 58, y + 6.2 + k * 3.2, 0.5), (40, 40, 56), 0.7)
        c.put(rr(61, y + 4, 65, y + 20, 1.5), (40, 40, 56))
        c.put(el(61.6, y + 4.8, 64.4, y + 7.6), (120, 255, 170))
    for k, col in enumerate([(120, 200, 255), (120, 255, 170), (255, 200, 90)]):
        x = 32 + k * 8
        c.put(el(x - 3, 73, x + 3, 79, blur=1.2), col, 0.6)
        c.put(el(x - 1.4, 74.6, x + 1.4, 77.4), col)
    c.put(rr(21.5, 12, 23.5, 84, 1), WHITE, 0.32)
    gloss(c, body, 25, 12, 28, 84, 0.12)


def wifi(c, accent):
    """The Wi-Fi: a router and its two antennas, the waves above."""
    shadow(c, 10, 80, 86, 92, 0.55)
    for x0, x1 in ((24, 18), (72, 78)):                                 # antennas
        c.put(ln([(x0, 58), (x1, 14)], 6.5), (34, 32, 46))
        c.put(ln([(x0 - 1.2, 56), (x1 - 1.2, 16)], 1.6), (110, 108, 130), 0.8)
        c.put(rr(x0 - 5, 54, x0 + 5, 62, 2), steel(x0 - 5, x0 + 5, 54, 62) * 0.7)
    for r, a in ((14, 0.9), (22, 0.6)):
        c.put(shape(lambda d, r=r: d.arc([u(48 - r), u(30 - r), u(48 + r), u(30 + r)], 220, 320, fill=255,
                                         width=int(u(3.2)))), (150, 235, 255), a)
    c.put(el(45.5, 27.5, 50.5, 32.5), (190, 245, 255))
    body = rr(10, 56, 86, 82, 8)
    c.put(body, lit(accent, 10, 86, 56, 82, side=0.7))
    c.put(rr(12, 57, 84, 59, 1), WHITE, 0.35)
    c.put(rr(14, 74, 82, 78, 1.5), lit(np.asarray(accent) * 0.6, 14, 82, 74, 78, side=0.3))
    for k in range(5):
        x = 22 + k * 9
        col = (120, 255, 170) if k < 4 else (120, 200, 255)
        c.put(el(x - 2.6, 63, x + 2.6, 68.2, blur=1), col, 0.6)
        c.put(el(x - 1.2, 64.4, x + 1.2, 66.8), col)


def cpu(c, accent):
    """The processor: its substrate, the gold contacts, the metal lid."""
    shadow(c, 14, 80, 82, 92, 0.5)
    for k in range(9):                                                   # gold contacts along each side
        p = 22 + k * 6.5
        c.put(rr(p - 1.3, 12, p + 1.3, 20, 0.6), gold(10, 86))
        c.put(rr(p - 1.3, 76, p + 1.3, 84, 0.6), gold(10, 86))
        c.put(rr(12, p - 1.3, 20, p + 1.3, 0.6), gold(10, 86))
        c.put(rr(76, p - 1.3, 84, p + 1.3, 0.6), gold(10, 86))
    sub = rr(17, 17, 79, 79, 4)
    c.put(sub, lit(np.asarray(accent) * 0.85, 17, 79, 17, 79, side=0.6))
    c.put(rr(18, 18, 78, 19.5, 1), WHITE, 0.3)
    lid = rr(27, 27, 69, 69, 4)
    c.put(rr(27.5, 28.5, 70, 71, 4, blur=1), SHADOW, 0.5)
    c.put(lid, steel(27, 69, 27, 69))
    c.put(rr(28, 28, 68, 29.5, 1), WHITE, 0.55)
    for k, w in enumerate((22, 16, 19)):
        c.put(rr(34, 46 + k * 5, 34 + w, 47.6 + k * 5, 0.6), (110, 110, 130), 0.7)
    c.put(el(33, 33, 38, 38), (110, 110, 130), 0.6)
    streak = pg([(27, 40), (40, 27), (48, 27), (27, 48)], blur=2)
    c.put(streak * lid, WHITE, 0.3)


def gamepad(c, accent):
    shadow(c, 12, 78, 84, 92, 0.55)
    body = np.clip(rr(16, 28, 80, 60, 14) + el(10, 38, 38, 84) + el(58, 38, 86, 84), 0, 1)
    c.put(body, lit(accent, 10, 86, 28, 84, side=0.6))
    c.put(np.clip(rr(17, 29, 79, 31, 1), 0, 1) * body, WHITE, 0.35)
    gloss(c, body, 14, 46, 18, 72, 0.25)
    # left stick, the cross, the right stick
    for x, y in ((30, 44), (58, 60)):
        c.put(el(x - 8, y - 8, x + 8, y + 8), (30, 28, 42))
        c.put(el(x - 6, y - 6.5, x + 6, y + 5.5), lit((70, 68, 86), x - 6, x + 6, y - 6, y + 6))
        c.put(el(x - 3.8, y - 4.6, x + 3.8, y + 2.6), (95, 93, 112), 0.7)
    c.put(rr(34, 54, 46, 58.6, 1), (40, 38, 54))
    c.put(rr(37.7, 50.3, 42.3, 62.3, 1), (40, 38, 54))
    c.put(rr(38.5, 51, 41.5, 52.6, 0.5), (110, 108, 130), 0.6)
    # the four buttons
    for (x, y), col in zip(((66, 52), (73, 45), (59, 45), (66, 38)),
                           ((90, 200, 90), (230, 80, 70), (70, 130, 235), (240, 200, 60))):
        c.put(el(x - 3.9, y - 3.9, x + 3.9, y + 3.9), (30, 28, 42))
        c.put(el(x - 3.2, y - 3.4, x + 3.2, y + 3.0), lit(col, x - 3, x + 3, y - 3, y + 3, side=0.5))
        c.put(el(x - 1.8, y - 2.6, x + 0.6, y - 0.6), WHITE, 0.55)
    c.put(el(44, 32, 52, 40), steel(44, 52, 32, 40))
    c.put(el(46, 34, 50, 38), (150, 235, 200), 0.8)


def keyboard(c, accent):
    shadow(c, 6, 72, 90, 86, 0.55)
    base = rr(6, 30, 90, 74, 6)
    c.put(base, lit(accent, 6, 90, 30, 74, side=0.5))
    c.put(rr(7, 31, 89, 32.4, 1), WHITE, 0.35)
    keys = []
    for row in range(3):
        for k in range(8):
            keys.append((11 + k * 9.6, 35 + row * 10, 8, 8))
    keys.append((25, 65, 46, 6))
    for x, y, w, h in keys:
        c.put(rr(x, y + 0.8, x + w, y + h + 0.8, 1.6), (20, 18, 34), 0.7)
        c.put(rr(x, y, x + w, y + h, 1.6), lit((228, 228, 238), x, x + w, y, y + h, side=0.25, top=0.25))
        c.put(rr(x + 0.8, y + 0.6, x + w - 0.8, y + 1.6, 0.6), WHITE, 0.6)


def folder(c, accent):
    """A cardboard folder, papers sticking out."""
    shadow(c, 10, 80, 86, 92, 0.5)
    back = pg([(10, 20), (36, 20), (42, 28), (86, 28), (86, 82), (10, 82)])
    c.put(rr(10, 18, 86, 82, 5) * 0 + back, lit(np.asarray(accent) * 0.7, 10, 86, 18, 82, side=0.4))
    c.put(rr(11, 19, 35, 21, 1), WHITE, 0.3)
    for k, (dx, col) in enumerate(((0, (236, 236, 244)), (4, (250, 250, 255)))):
        sheet = rr(17 + dx, 25 + k * 3, 79 - dx, 70, 1.5)
        c.put(sheet, lit(col, 17, 79, 25, 70, side=0.15, top=0.1))
        for j in range(3):
            c.put(rr(24 + dx, 33 + k * 3 + j * 5, 62 - dx - j * 6, 34.2 + k * 3 + j * 5, 0.5), (150, 150, 175), 0.6)
    front = pg([(8, 40), (88, 40), (84, 84), (12, 84)])
    c.put(front, lit(accent, 8, 88, 40, 84, side=0.6))
    c.put(pg([(8, 40), (88, 40), (87.6, 42), (8.4, 42)]), WHITE, 0.45)
    gloss(c, front, 14, 46, 60, 49, 0.18)
    c.put(rr(40, 60, 56, 66, 2), lit(np.asarray(accent) * 0.6, 40, 56, 60, 66, side=0.3))


def music(c, accent):
    """Headphones."""
    shadow(c, 12, 82, 84, 94, 0.5)
    band = shape(lambda d: d.arc([u(16), u(10), u(80), u(78)], 180, 360, fill=255, width=int(u(7))))
    c.put(band, lit((60, 58, 76), 16, 80, 10, 50, side=0.5))
    c.put(shape(lambda d: d.arc([u(18), u(12), u(78), u(76)], 200, 290, fill=255, width=int(u(1.6)))), WHITE, 0.35)
    c.put(shape(lambda d: d.arc([u(22), u(16), u(74), u(72)], 185, 355, fill=255, width=int(u(4)))),
          lit(np.asarray(accent) * 0.8, 22, 74, 16, 50, side=0.4))
    for x0 in (10, 62):
        c.put(rr(x0 + 6, 40, x0 + 18, 50, 3), steel(x0 + 6, x0 + 18, 40, 50) * 0.8)
        cup = rr(x0, 46, x0 + 24, 84, 10)
        c.put(cup, lit(accent, x0, x0 + 24, 46, 84, side=0.7))
        gloss(c, cup, x0 + 3, 52, x0 + 6, 78, 0.28)
    c.put(rr(30, 50, 36, 80, 3), (40, 38, 56))
    c.put(rr(60, 50, 66, 80, 3), (40, 38, 56))
    c.put(el(19, 60, 23, 64, blur=0.8), (150, 235, 255), 0.8)


def video(c, accent):
    """A film clapperboard."""
    shadow(c, 10, 82, 86, 94, 0.5)
    board = rr(12, 38, 84, 84, 4)
    c.put(board, lit((54, 52, 70), 12, 84, 38, 84, side=0.5))
    c.put(rr(16, 48, 80, 80, 2), lit(np.asarray(accent) * 0.9, 16, 80, 48, 80, side=0.5))
    for j in range(3):
        c.put(rr(22, 54 + j * 8, 74 - j * 10, 56 + j * 8, 0.8), WHITE, 0.75)
    for k in range(6):                                                  # stripes of the bottom bar
        x = 12 + k * 12
        c.put(pg([(x, 38), (x + 6, 38), (x + 12, 46), (x + 6, 46)]) * rr(12, 38, 84, 46, 2), (240, 240, 248))
    top = pg([(10, 30), (80, 12), (82, 20), (12, 38)])
    c.put(top, (40, 38, 54))
    for k in range(6):
        x = 12 + k * 12
        stripe = pg([(x, 30 - k * 3.1), (x + 6, 28.5 - k * 3.1), (x + 10, 34.5 - k * 3.1), (x + 4, 36 - k * 3.1)])
        c.put(stripe * top, (240, 240, 248))
    c.put(el(9, 31, 17, 39), steel(9, 17, 31, 39))
    c.put(rr(13, 39, 83, 40.4, 0.6), WHITE, 0.3)


def power(c, accent):
    """A round power button in its metal ring, its light on."""
    shadow(c, 14, 80, 82, 94, 0.5)
    c.put(el(12, 10, 84, 82), steel(12, 84, 10, 82))
    c.put(el(17, 15, 79, 77), (40, 38, 54))
    btn = el(19, 17, 77, 75)
    ang = np.hypot(XX - 40, YY - 36)
    dome = lit(accent, 19, 77, 17, 75, side=0.7) * (1.15 - 0.006 * ang)[..., None]
    c.put(btn, np.clip(dome, 0, 255))
    sym_arc = shape(lambda d: d.arc([u(33), u(31), u(63), u(61)], -60, 240, fill=255, width=int(u(4.4))))
    sym_bar = rr(45.8, 25, 50.2, 46, 2.2)
    sym = np.clip(sym_arc + sym_bar, 0, 1)
    glow = np.asarray(Image.fromarray((sym * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(u(1.8))), float) / 255
    c.put(glow, (160, 240, 255), 0.8)
    c.put(sym, (225, 250, 255))
    c.put(pg([(24, 34), (38, 20), (52, 18), (26, 46)], blur=2.5) * btn, WHITE, 0.3)


def _blurred(m, r):
    return np.asarray(Image.fromarray((np.clip(m, 0, 1) * 255).astype(np.uint8)).filter(
        ImageFilter.GaussianBlur(u(r))), float) / 255


def programs(c, accent):
    """Four glossy program tiles."""
    shadow(c, 12, 82, 84, 94, 0.5)
    cols = [accent, (70, 200, 235), (80, 210, 140), (245, 165, 70)]
    for (x, y), col in zip(((12, 12), (52, 12), (12, 52), (52, 52)), cols):
        t = rr(x, y, x + 32, y + 32, 8)
        c.put(rr(x + 0.8, y + 1.6, x + 32.8, y + 33.6, 8, blur=1), SHADOW, 0.45)
        c.put(t, lit(col, x, x + 32, y, y + 32, side=0.6, top=0.3))
        c.put(rr(x + 3, y + 2.5, x + 29, y + 15, 6) * t, WHITE, 0.22)
        c.put(el(x + 10, y + 10, x + 22, y + 22), WHITE, 0.85)
        c.put(el(x + 13, y + 13, x + 19, y + 19), lit(col, x + 13, x + 19, y + 13, y + 19), 1.0)


def image(c, accent):
    """Two photo prints, a landscape on the front one."""
    shadow(c, 12, 82, 86, 94, 0.5)
    back = pg([(22, 14), (84, 22), (78, 80), (16, 72)])
    c.put(_blurred(back, 1.5), SHADOW, 0.4)
    c.put(back, lit((230, 230, 240), 16, 84, 14, 80, side=0.2))
    c.put(pg([(27, 20), (79, 27), (75, 62), (23, 55)]), lit(np.asarray(accent) * 0.8, 23, 79, 20, 62, side=0.4))
    front = rr(10, 26, 72, 86, 2)
    c.put(rr(11, 28, 73, 88, 2, blur=1.4), SHADOW, 0.5)
    c.put(front, lit((248, 248, 252), 10, 72, 26, 86, side=0.15))
    v = np.clip((YY - 31) / 36, 0, 1)
    sky = np.array([120, 190, 250.0]) * (1 - v[..., None]) + np.asarray(accent, float) * 0.9 * v[..., None]
    pic = rr(15, 31, 67, 72, 1)
    c.put(pic, sky)
    c.put(el(48, 36, 58, 46, blur=0.6) * pic, (255, 236, 170))
    c.put(pg([(15, 72), (15, 58), (30, 44), (44, 60), (52, 52), (67, 66), (67, 72)]) * pic, (70, 110, 90))
    c.put(pg([(26, 48), (30, 44), (34, 48), (30, 50)]) * pic, WHITE, 0.8)
    c.put(pg([(15, 72), (15, 66), (40, 62), (67, 68), (67, 72)]) * pic, (50, 85, 70))
    c.put(pg([(15, 31), (30, 31), (15, 50)], blur=2) * pic, WHITE, 0.25)


def globe(c, accent):
    """An earth globe on its stand."""
    shadow(c, 22, 84, 74, 94, 0.55)
    c.put(rr(30, 80, 66, 88, 4), lit(accent, 30, 66, 80, 88, side=0.6))
    c.put(rr(44, 70, 52, 82, 2), steel(44, 52, 70, 82))
    c.put(shape(lambda d: d.arc([u(12), u(6), u(84), u(78)], 40, 230, fill=255, width=int(u(3.2)))),
          steel(12, 84, 6, 78))
    cx, cy, r = 48, 42, 30
    sph = el(cx - r, cy - r, cx + r, cy + r)
    c.put(sph, lit((50, 120, 220), cx - r, cx + r, cy - r, cy + r, side=0.8, top=0.3))
    land = np.clip(el(30, 22, 50, 40) + el(40, 30, 56, 52) + el(56, 18, 70, 34) + el(58, 44, 72, 64)
                   + el(28, 48, 38, 60), 0, 1) * sph
    c.put(land, lit((90, 180, 110), cx - r, cx + r, cy - r, cy + r, side=0.8, top=0.3))
    c.put(el(cx - r, cy - r, cx + r, cy + r) - el(cx - r + 4, cy - r + 1, cx + r + 6, cy + r + 4), SHADOW, 0.0)
    shade = np.clip((np.hypot(XX - (cx - 10), YY - (cy - 10)) - 20) / 26, 0, 1) * sph
    c.put(shade, (10, 20, 50), 0.55)
    c.put(el(30, 24, 44, 36, blur=2) * sph, WHITE, 0.5)


def forget(c, accent):
    """An eraser, its crumbs."""
    shadow(c, 12, 74, 86, 88, 0.5)
    rub = pg([(14, 60), (40, 30), (62, 46), (36, 76)])
    c.put(rub, lit((250, 238, 240), 14, 62, 30, 76, side=0.3))
    c.put(pg([(14, 60), (36, 76), (36, 80), (14, 64)]), (200, 180, 190))
    sleeve = pg([(40, 30), (62, 14), (86, 30), (62, 46)])
    c.put(sleeve, lit(accent, 40, 86, 14, 46, side=0.6))
    c.put(pg([(62, 46), (86, 30), (86, 34), (62, 50)]), lit(np.asarray(accent) * 0.6, 62, 86, 30, 50, side=0.2))
    c.put(pg([(36, 76), (62, 46), (62, 50), (36, 80)]), (210, 192, 200))
    c.put(pg([(42, 30.5), (62, 16), (66, 18), (46, 33)]), WHITE, 0.35)
    for x, y, r in ((16, 76, 2.2), (24, 82, 1.6), (10, 70, 1.4), (30, 84, 1.2)):
        c.put(el(x - r, y - r, x + r, y + r), (235, 220, 225))
    c.put(ln([(12, 86), (40, 86)], 2), (200, 200, 220), 0.35)


def _star(cx, cy, r1, r2, n=4, rot=-90):
    pts = []
    for k in range(n * 2):
        a = math.radians(rot + k * 180 / n)
        r = r1 if k % 2 == 0 else r2
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def sparkles(c, accent):
    """A magic wand and its sparkles."""
    shadow(c, 10, 80, 60, 92, 0.45)
    c.put(ln([(14, 84), (52, 46)], 7), (34, 32, 46))
    c.put(ln([(13, 82), (51, 44)], 1.6), (110, 108, 130), 0.7)
    c.put(ln([(48, 50), (56, 42)], 7.2), (245, 245, 252))
    for cx, cy, r, col in ((66, 30, 16, (255, 236, 150)), (40, 20, 8, tuple(np.minimum(255, np.asarray(accent) * 1.3))),
                           (80, 56, 7, (160, 230, 255))):
        st = pg(_star(cx, cy, r, r * 0.3))
        c.put(_blurred(st, r * 0.25), col, 0.8)
        c.put(st, col)
        c.put(pg(_star(cx, cy, r * 0.55, r * 0.15)), WHITE, 0.8)
    for x, y in ((56, 52), (30, 34), (74, 14), (86, 40)):
        c.put(el(x - 1.4, y - 1.4, x + 1.4, y + 1.4), WHITE, 0.9)


def play(c, accent):
    """A round play button, its ring of metal."""
    shadow(c, 14, 80, 82, 94, 0.5)
    c.put(el(12, 10, 84, 82), steel(12, 84, 10, 82))
    c.put(el(17, 15, 79, 77), (40, 38, 54))
    btn = el(19, 17, 77, 75)
    c.put(btn, lit(accent, 19, 77, 17, 75, side=0.7))
    tri = pg([(40, 30), (64, 46), (40, 62)])
    c.put(_blurred(tri, 1.8), (160, 240, 255), 0.8)
    c.put(tri, (225, 250, 255))
    c.put(pg([(24, 34), (38, 20), (52, 18), (26, 46)], blur=2.5) * btn, WHITE, 0.3)


def palette(c, accent):
    """A painter's palette, its paints and a brush."""
    shadow(c, 8, 78, 88, 92, 0.5)
    body = np.clip(el(8, 18, 88, 82) - el(56, 54, 72, 70), 0, 1)
    c.put(body, lit((214, 168, 112), 8, 88, 18, 82, side=0.5, top=0.25))
    c.put(el(56, 54, 72, 70) - el(58, 56, 70, 68), (150, 110, 70), 0.0)
    for (x, y), col in zip(((26, 36), (42, 28), (60, 30), (74, 44), (24, 56)),
                           ((235, 80, 80), (250, 200, 70), (80, 200, 120), tuple(accent), (80, 150, 240))):
        blob = el(x - 6.5, y - 5.5, x + 6.5, y + 6)
        c.put(blob, lit(col, x - 6, x + 6, y - 6, y + 6, side=0.5))
        c.put(el(x - 3.6, y - 3.8, x - 0.4, y - 1.2), WHITE, 0.6)
    c.put(ln([(36, 84), (78, 40)], 4.4), (50, 40, 36))
    c.put(ln([(70, 48), (80, 38)], 4.8), steel(70, 80, 38, 48))
    c.put(ln([(78, 40), (86, 32)], 3.6), tuple(accent))


def moon(c, accent):
    """The moon, its craters, two stars."""
    cx, cy, r = 46, 50, 32
    sph = el(cx - r, cy - r, cx + r, cy + r)
    c.put(_blurred(sph, 4), (200, 210, 255), 0.35)
    c.put(sph, lit((222, 222, 230), cx - r, cx + r, cy - r, cy + r, side=0.5, top=0.2))
    for x, y, rr_ in ((36, 38, 7), (56, 56, 9), (40, 64, 5), (60, 34, 4), (28, 54, 4)):
        c.put(el(x - rr_, y - rr_, x + rr_, y + rr_) * sph, (170, 170, 186))
        c.put(el(x - rr_ + 1.4, y - rr_ + 1.4, x + rr_, y + rr_) * sph, (196, 196, 208))
    shade = np.clip((np.hypot(XX - (cx - 14), YY - (cy - 14)) - 22) / 26, 0, 1) * sph
    c.put(shade, np.asarray(accent, float) * 0.25, 0.75)
    for st, col in ((_star(82, 18, 7, 2), (255, 240, 190)), (_star(84, 46, 4, 1.2), (190, 230, 255))):
        c.put(pg(st), col)


def tool(c, accent):
    """A wrench across a screwdriver."""
    shadow(c, 10, 80, 86, 92, 0.5)
    c.put(ln([(22, 22), (60, 60)], 4), steel(20, 62, 20, 62))
    c.put(pg([(18, 18), (22, 16), (26, 22), (22, 26)]), (120, 120, 140))
    handle = ln([(56, 56), (80, 80)], 12)
    c.put(handle, lit(accent, 56, 84, 56, 84, side=0.6))
    c.put(ln([(58, 56), (78, 76)], 2), WHITE, 0.3)
    c.put(ln([(24, 76), (64, 34)], 9), steel(20, 70, 30, 80))
    c.put(ln([(24, 74), (62, 34)], 2), WHITE, 0.5)
    head = np.clip(el(56, 14, 84, 42) - pg([(70, 28), (90, 10), (96, 26), (76, 40)]) - el(66, 24, 74, 32), 0, 1)
    c.put(head, steel(56, 84, 14, 42))
    ring = np.clip(el(14, 64, 34, 84) - el(19, 69, 29, 79), 0, 1)
    c.put(ring, steel(14, 34, 64, 84))


def info(c, accent):
    """A small book, its gold emblem."""
    shadow(c, 14, 82, 84, 94, 0.5)
    c.put(rr(22, 12, 80, 86, 3), (236, 234, 240))
    for k in range(4):
        c.put(rr(78, 16 + k * 17, 80, 17 + k * 17, 0.3), (190, 190, 205), 0.6)
    cover = rr(16, 10, 76, 84, 4)
    c.put(cover, lit(accent, 16, 76, 10, 84, side=0.6))
    c.put(rr(16, 10, 23, 84, 3), lit(np.asarray(accent) * 0.65, 16, 23, 10, 84, side=0.3))
    c.put(rr(24, 12, 74, 13.6, 0.6), WHITE, 0.4)
    c.put(el(37, 30, 63, 56) - el(39, 32, 61, 54), gold(37, 63))
    c.put(el(47.5, 35, 52.5, 40), gold(47, 53))
    c.put(rr(47.7, 42, 52.3, 51, 1.2), gold(47, 53))
    c.put(rr(32, 66, 68, 68, 0.8), gold(30, 70), 0.8)


def volume(c, accent):
    """A speaker: its cabinet, the tweeter and the woofer."""
    shadow(c, 18, 82, 78, 94, 0.55)
    box_ = rr(22, 8, 74, 88, 5)
    c.put(box_, lit(accent, 22, 74, 8, 88, side=0.7))
    c.put(rr(23.5, 9, 72.5, 10.6, 1), WHITE, 0.35)
    for cx, cy, r in ((48, 26, 9), (48, 60, 19)):
        c.put(el(cx - r - 2, cy - r - 2, cx + r + 2, cy + r + 2), steel(cx - r, cx + r, cy - r, cy + r) * 0.8)
        c.put(el(cx - r, cy - r, cx + r, cy + r), (34, 32, 44))
        rad = np.hypot(XX - cx, YY - cy)
        cone = np.array([60, 58, 76.0]) * (1.3 - 0.6 * np.clip(rad / r, 0, 1))[..., None]
        c.put(el(cx - r + 1.5, cy - r + 1.5, cx + r - 1.5, cy + r - 1.5), cone)
        c.put(el(cx - r * 0.35, cy - r * 0.35, cx + r * 0.35, cy + r * 0.35), steel(cx - r, cx + r, cy - r, cy + r))
        c.put(el(cx - r * 0.7, cy - r * 0.75, cx - r * 0.1, cy - r * 0.3, blur=1) , WHITE, 0.2)
    gloss(c, box_, 25, 12, 28, 84, 0.18)


OBJECTS = {"usb": usb, "harddisk": harddisk, "disc": disc, "network": network, "wifi": wifi, "cpu": cpu,
           "gamepad": gamepad, "keyboard": keyboard,
           "folder": folder, "music": music, "video": video, "power": power,
           "programs": programs, "image": image, "globe": globe, "forget": forget, "sparkles": sparkles,
           "play": play, "palette": palette, "moon": moon, "tool": tool, "info": info, "volume": volume}


def draw(name, accent):
    c = Canvas()
    OBJECTS[name](c, np.asarray(accent, float))
    return c.image()


def draw_premultiplied(name, accent):
    """The object as Pillow's premultiplied "RGBa" (its colours are kept over black): resized and turned as such,
    then .convert("RGBA") gives the colours themselves."""
    c = Canvas()
    OBJECTS[name](c, np.asarray(accent, float))
    img = np.dstack([np.clip(c.rgb, 0, 255), np.clip(c.a * 255, 0, 255)]).astype(np.uint8)
    return Image.frombytes("RGBa", (N, N), img.tobytes())
