"""V1.70.0 (15 December 2026, after the user's "Oui, les textes"): the drawing made faster instead.

Measured on the PC before writing anything (work/mesure_textes.py, work/mesure_ordres.py): a face's letters and
pictograms are 3 to 7 % of its drawing; emptying the layer was half of it, the large plates and the frames most of
the rest. Letters by the chip would have gained next to nothing. So:

- a whole row of tiles is emptied as a run of words;
- a plate's colour is made into its word once, a row's tiles found once a row;
- a frame is four bars laid in runs, only its corners' points asking how much is covered;
- frosted glass no longer divides for each point.
The same points, the same words: checked here against the reckoning point by point (kept in Python), on a plain
image and on a layer, with and without a clip. Nothing here was observed on a console.
"""
import ctypes
import random
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_v1630 import function  # noqa: E402
from test_v1660 import ApartTests  # noqa: E402

PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
W, H = 1280, 720


def isqrt(v):
    r, bit = 0, 1 << 30
    while bit > v:
        bit >>= 2
    while bit:
        if v >= r + bit:
            v -= r + bit
            r = (r >> 1) + bit
        else:
            r >>= 1
        bit >>= 2
    return r


def disc_cover(px, py, cx16, cy16, r16):
    dx, dy = px * 16 + 8 - cx16, py * 16 + 8 - cy16
    edge = r16 + 8 - isqrt(dx * dx + dy * dy)
    return 0 if edge <= 0 else 256 if edge >= 16 else edge * 16


def round_cover(px, py, x, y, w, h, r):
    if w <= 0 or h <= 0 or px < x or py < y or px >= x + w or py >= y + h:
        return 0
    if r <= 0:
        return 256
    if px < x + r:
        cx = x + r
    elif px >= x + w - r:
        cx = x + w - r
    else:
        return 256
    if py < y + r:
        cy = y + r
    elif py >= y + h - r:
        cy = y + h - r
    else:
        return 256
    return disc_cover(px, py, cx * 16, cy * 16, r * 16)


class SameWordsTests(ApartTests):
    def words(self):
        return memoryview(bytes(self.k.buf)).cast("I")

    def junk(self, seed):
        rng = random.Random(seed)
        raw = rng.randbytes(ctypes.sizeof(self.k.buf))
        ctypes.memmove(self.k.buf, raw, len(raw))
        return memoryview(raw).cast("I")

    def blend(self, layer, word, rgb, alpha):
        return (self.lib.xo_paint_blend_layer if layer else self.lib.xo_paint_blend)(word, rgb, alpha)

    def tearDown(self):
        self.lib.xo_canvas_unclip(self.k.canvas)
        self.lib.xo_canvas_layer(self.k.canvas, 0)
        super().tearDown()

    def test_rows_emptied_and_no_other(self):
        for seed, (y0, y1) in enumerate(((0, 720), (0, 32), (32, 96), (5, 70), (31, 33), (704, 720), (690, 720), (64, 64), (100, 900))):
            before = self.junk(seed)
            self.lib.xo_canvas_clear_rows(self.k.canvas, y0, y1)
            after = self.words()
            inside = set()
            for y in range(y0, min(y1, H)):
                inside.update(self.index_all[y])
            self.assertEqual(len(inside), (min(y1, H) - y0) * W)
            wrong = sum(1 for i in range(len(after)) if after[i] != (0 if i in inside else before[i]))
            self.assertEqual(wrong, 0, (y0, y1))

    def test_a_plate_s_words(self):
        rng = random.Random(1700)
        for layer in (0, 1):
            for case in range(10):
                before = self.junk(100 + case)
                self.lib.xo_canvas_layer(self.k.canvas, layer)
                x, y, w, h = rng.randrange(-20, 1200), rng.randrange(-20, 680), rng.randrange(1, 140), rng.randrange(1, 90)
                rgb, alpha = rng.randrange(1 << 24), rng.choice((1, 37, 128, 200, 254, 255))
                clip = None
                if case % 3 == 2:
                    clip = (x + 3, y + 2, max(1, w - 9), max(1, h - 5))
                    self.lib.xo_canvas_clip(self.k.canvas, *clip)
                self.lib.xo_paint_fill(self.k.canvas, x, y, w, h, rgb, alpha)
                self.lib.xo_canvas_unclip(self.k.canvas)
                after = self.words()
                want = list(before)
                for py in range(max(0, y), min(H, y + h)):
                    for px in range(max(0, x), min(W, x + w)):
                        if clip and not (clip[0] <= px < clip[0] + clip[2] and clip[1] <= py < clip[1] + clip[3]):
                            continue
                        i = self.index_all[py][px]
                        want[i] = self.blend(layer, before[i], rgb, alpha)
                self.assertEqual(sum(1 for i in range(len(want)) if want[i] != after[i]), 0, (layer, case, x, y, w, h, alpha))

    def test_a_frame_s_words(self):
        rng = random.Random(1701)
        shapes = [(100, 100, 176, 176, 16, 3), (40, 300, 1152, 455, 20, 1), (500, 50, 60, 24, 12, 2), (10, 10, 9, 40, 3, 5),
                  (700, 600, 200, 200, 0, 4), (-10, 690, 300, 80, 24, 6), (300, 200, 40, 40, 30, 2), (900, 400, 7, 7, 2, 4),
                  (200, 500, 120, 11, 8, 3)]
        for layer in (0, 1):
            for case, (x, y, w, h, radius, thickness) in enumerate(shapes):
                before = self.junk(200 + case)
                self.lib.xo_canvas_layer(self.k.canvas, layer)
                rgb, alpha = rng.randrange(1 << 24), rng.choice((60, 159, 255))
                clip = (x + 5, y - 3, w, h - 4) if case % 4 == 3 else None
                if clip:
                    self.lib.xo_canvas_clip(self.k.canvas, *clip)
                self.lib.xo_paint_frame(self.k.canvas, x, y, w, h, radius, thickness, rgb, alpha)
                self.lib.xo_canvas_unclip(self.k.canvas)
                after = self.words()
                r = min(radius, w // 2, h // 2)
                inner = r - thickness if r > thickness else 0
                want = list(before)
                for py in range(max(0, y), min(H, y + h)):
                    for px in range(max(0, x), min(W, x + w)):
                        if clip and not (max(0, clip[0]) <= px < clip[0] + clip[2] and max(0, clip[1]) <= py < clip[1] + clip[3]):
                            continue
                        outer = round_cover(px, py, x, y, w, h, r)
                        hole = round_cover(px, py, x + thickness, y + thickness, w - 2 * thickness, h - 2 * thickness, inner)
                        if outer > hole and (alpha * (outer - hole)) >> 8:
                            i = self.index_all[py][px]
                            want[i] = self.blend(layer, before[i], rgb, (alpha * (outer - hole)) >> 8)
                self.assertEqual(sum(1 for i in range(len(want)) if want[i] != after[i]), 0, (layer, case))


class FormTests(unittest.TestCase):
    def test_one_reckoning(self):
        self.assertIn("u32 xo_paint_blend(u32 word, u32 rgb, u32 alpha) { return blend_made(word, xo_paint_word(rgb), alpha); }", PAINT)
        self.assertIn("return blend_layer_made(word, xo_paint_word(rgb) | 0xffu, alpha); }", PAINT)
        frost = function(PAINT, "static void round_frost(struct xo_canvas *c, int x, int y, int w, int h, int radius, u32 rgb, u32 tint, u32 alpha) {")
        loop = frost[frost.index("for (int px = x0;"):]
        self.assertNotIn(" / ", loop)                                       # No division for each point.


if __name__ == "__main__":
    unittest.main()
