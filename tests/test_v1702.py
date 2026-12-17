"""V1.70.2 (the journal of the trial of V1.70.1, 15 December 2026): a face drawn again took 25 to 38 ms on the
console (two images), at most 66 ms; the background alone 0.3 ms.

- frosted glass, the likeliest cost: along a row the blurred picture goes from one of its columns to the next in a
  straight line: three sums and three steps for each point, no product, nothing read of the image where the plate
  is whole. Within a level of colour of the reckoning point by point, kept here in Python;
- the face's bands are given to the helpers first: the background's short bands took them before;
- the journal says where a face's time goes: each kind of order, the bands together, the longest, the time at the
  wall, the cache, how many bands thread 0 drew.
Nothing here was observed on a console.
"""
import ctypes
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_v1630 import function  # noqa: E402
from test_v1690 import FrostTests, GLASS_MARK, word  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
NL = chr(10)
W, H = 1280, 720
FW, FH = 128, 72
CLOCK = ctypes.CFUNCTYPE(ctypes.c_uint32)


def blurred(picture):
    """kernel/paint.c's frost_make, for a picture already FW x FH: each colour with its neighbours, twice."""
    grid = [[list(picture(x, y)) for x in range(FW)] for y in range(FH)]

    def line(cells):
        was = [c[:] for c in cells]
        for i, c in enumerate(cells):
            before, after = was[max(i - 1, 0)], was[min(i + 1, len(cells) - 1)]
            for k in range(3):
                c[k] = (before[k] + was[i][k] + after[k] + 1) // 3

    for _ in range(2):
        for row in grid:
            line(row)
        for x in range(FW):
            line([grid[y][x] for y in range(FH)])
    return grid


def reckoned(grid, px, py, rgb, tint):
    """The colour of a point of a plate: between four colours of the blurred picture, then tinted (V1.69.0's way)."""
    fx, fy = px * (FW - 1) * 64 // (W - 1), py * (FH - 1) * 64 // (H - 1)
    gx, gy, tx, ty = fx >> 6, fy >> 6, fx & 63, fy & 63
    if gx >= FW - 1:
        gx, tx = FW - 2, 64
    if gy >= FH - 1:
        gy, ty = FH - 2, 64
    out = []
    for k in range(3):
        v = (grid[gy][gx][k] * (64 - tx) * (64 - ty) + grid[gy][gx + 1][k] * tx * (64 - ty)
             + grid[gy + 1][gx][k] * (64 - tx) * ty + grid[gy + 1][gx + 1][k] * tx * ty) >> 12
        out.append((v * (256 - tint) + ((rgb >> (16 - 8 * k)) & 0xff) * tint) >> 8)
    return out


class GlassTests(FrostTests):
    def test_within_a_level_or_two_of_the_reckoning_point_by_point(self):
        def colour(x, y):
            return ((x * 37 + y * 11) % 256, (x * x + 3 * y) % 256, (255 - 2 * x + 5 * y) % 256)

        self.picture(lambda x, y: word(*colour(x, y)), FW, FH)             # A cell for a point: frost_make only blurs.
        grid = blurred(colour)
        self.lib.xo_paint_frost(1)
        for layer in (0, 1):
            for tint, rgb in ((0, 0), (128, 0x204080), (254, 0xffffff)):
                self.clear()
                self.lib.xo_canvas_layer(self.k.canvas, layer)
                self.lib.xo_paint_round(self.k.canvas, 3, 5, 1270, 700, 0, rgb | GLASS_MARK | ((tint >> 1) << 25), 255)
                self.lib.xo_canvas_layer(self.k.canvas, 0)
                worst = 0
                for py in range(5, 705, 23):
                    for px in list(range(3, 1273, 7)) + [1272]:
                        got = self.point(px, py)
                        want = reckoned(grid, px, py, rgb, tint + (tint >> 6))
                        worst = max(worst, max(abs(a - b) for a, b in zip(got, want)))
                self.assertLessEqual(worst, 2, (layer, tint))

    def test_a_plate_half_there_and_its_corners(self):
        self.picture(lambda x, y: word(200, 100, 50))
        self.lib.xo_paint_frost(1)
        self.clear()
        self.lib.xo_canvas_layer(self.k.canvas, 1)
        self.lib.xo_paint_round(self.k.canvas, 100, 100, 300, 200, 30, GLASS_MARK, 255)
        raw = bytes(self.k.buf)
        self.lib.xo_canvas_layer(self.k.canvas, 0)
        weights = {(x, y): raw[self.index_all[y][x] * 4] for x, y in ((250, 200), (100, 100), (101, 103), (399, 299), (110, 105))}
        self.assertEqual(weights[(250, 200)], 255)                          # Whole inside,
        self.assertEqual(weights[(100, 100)], 0)                            # nothing at the corner's tip,
        self.assertEqual(weights[(399, 299)], 0)
        self.assertTrue(0 < weights[(110, 105)] < 255 or weights[(101, 103)] == 0, weights)     # smoothed between.

    def test_the_time_of_each_kind(self):
        from test_v1700 import SameWordsTests  # noqa: F401  (the list's shape is test_v1630's)
        kept = ctypes.create_string_buffer(8 + 4 + 1024 * 56 + 16384 + 64)
        self.lib.xo_paint_list_start.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
        self.lib.xo_paint_list_stop.argtypes = [ctypes.c_void_p]
        self.picture(lambda x, y: word(10, 20, 30))
        self.lib.xo_paint_frost(1)
        self.lib.xo_paint_list_start(self.k.canvas, kept)
        self.lib.xo_paint_fill(self.k.canvas, 10, 10, 50, 50, 0x102030, 255)
        self.lib.xo_paint_round(self.k.canvas, 100, 10, 50, 50, 8, 0x102030, 200)
        self.lib.xo_paint_round(self.k.canvas, 200, 10, 50, 50, 8, 0x102030 | GLASS_MARK, 255)
        self.lib.xo_paint_frame(self.k.canvas, 300, 10, 50, 50, 8, 2, 0xffffff, 255)
        self.lib.xo_paint_frame(self.k.canvas, 400, 10, 50, 50, 8, 2, 0xffffff, 255)
        self.lib.xo_paint_list_stop(self.k.canvas)
        ticks = [0]

        def tick():
            ticks[0] += 5                                                   # Each order: five between its two readings.
            return ticks[0]

        clock = CLOCK(tick)
        spent = (ctypes.c_uint32 * 11)()
        self.clear()
        self.lib.xo_paint_replay_timed(self.k.canvas, kept, ctypes.cast(clock, ctypes.c_void_p), spent)
        self.assertEqual(list(spent), [5, 5, 10, 0, 0, 0, 0, 0, 0, 0, 5])   # A plate, a round, two frames, a glass.
        timed = bytes(self.k.buf)
        self.clear()
        self.lib.xo_paint_replay(self.k.canvas, kept)
        self.assertEqual(bytes(self.k.buf), timed)                          # The same image without a clock.
        self.lib.xo_paint_frost(0)
        spent = (ctypes.c_uint32 * 11)()
        self.lib.xo_paint_replay_timed(self.k.canvas, kept, ctypes.cast(clock, ctypes.c_void_p), spent)
        self.assertEqual((spent[1], spent[10]), (10, 0))                    # No frost: a rounded rectangle as another.


class FormTests(unittest.TestCase):
    def test_no_product_for_each_point(self):
        frost = function(PAINT, "static void round_frost(struct xo_canvas *c, int x, int y, int w, int h, int radius, u32 rgb, u32 tint, u32 alpha) {")
        each = frost[frost.index("            u32 word = ((sum[2] >> 22) << 24)"):]
        self.assertNotIn(" * ", each.split("u32 k = corner_row")[0])        # Three sums, three steps.
        self.assertIn("if (a >= 255u) *to = layer ? word | 0xffu : word;", each)       # Whole: nothing read of the image.

    def test_the_face_s_bands_first(self):
        bands = function(MAIN, "static u32 chip_ui_bands(u32 layer_due) {")
        self.assertLess(bands.index("bands_of(ui_bands, &chip_layer_canvas"), bands.index("bands_of(ui_bands + count, &chip_back_canvas"))
        self.assertIn("if (face_bands && ok) redrawn_bands(ui_bands, face_bands, ran, timebase_low() - from);", bands)
        run = function(MAIN, "static u32 bands_run(struct ui_band *set, u32 count) {")
        self.assertIn("        set[k].mine = !launched[k];", run)
        job = function(MAIN, "static u32 ui_band_job(void *argument) {")
        self.assertIn("xo_paint_replay_timed(&band->canvas, band->list, timebase_low, band->spent);", job)

    def test_the_journal_s_lines_fit(self):
        log = function(MAIN, "static void redrawn_log(void) {")
        for name in ('"FACE : EFFACER "', '", VERRE "', '"FACE : BANDES ENSEMBLE "', '", AU MUR "', '", FIL PRINCIPAL "'):
            self.assertIn(name, log)
        first = "FACE : EFFACER 9999, PLEINS 9999, RONDS 9999, VERRE 9999, CADRES 9999, TEXTES 9999, PICTOS 9999, AUTRES 9999"
        second = "FACE : BANDES ENSEMBLE 99999, LA PLUS LONGUE 99999, AU MUR 99999, VIDAGE 9999, FIL PRINCIPAL 999 SUR 999"
        self.assertLessEqual(max(len(first), len(second)), 100 + 9)         # Never so long: tenths of ms a face.


if __name__ == "__main__":
    unittest.main()
