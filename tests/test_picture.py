"""PNG and JPEG decoders against Pillow, and against damaged files."""
import ctypes
import io
import random
import unittest
import zlib

from PIL import Image

from native_video import load_renderer

OK, BAD_ARGUMENT, NOT_THIS, UNSUPPORTED, BAD_FILE, TOO_LARGE = range(6)


def sample(width, height, mode="RGB", seed=1):
    """A picture with smooth parts, edges and noise."""
    rng = random.Random(seed)
    image = Image.new("RGB", (width, height))
    pixels = image.load()
    for y in range(height):
        for x in range(width):
            if (x // 7 + y // 5) % 3 == 0:
                pixels[x, y] = (rng.randrange(256), rng.randrange(256), rng.randrange(256))
            else:
                pixels[x, y] = (x * 255 // max(1, width - 1), y * 255 // max(1, height - 1), (x * y) & 255)
    return image.convert(mode) if mode != "RGB" else image


def words(image):
    """What the decoders must give: 0x00RRGGBB, transparency over black."""
    rgba = image.convert("RGBA")
    out = []
    for r, g, b, a in rgba.get_flattened_data():
        out.append(((r * a + 127) // 255 << 16) | ((g * a + 127) // 255 << 8) | ((b * a + 127) // 255))
    return out


class PictureCase(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def png(self, data, capacity=None, work_bytes=None):
        size = 1 << 20
        pixels = (ctypes.c_uint32 * size)()
        work = (ctypes.c_ubyte * (4 << 20))()
        w, h = ctypes.c_uint32(77), ctypes.c_uint32(77)
        code = self.lib.xo_png_decode(data, len(data), pixels, size if capacity is None else capacity, work,
                                      len(work) if work_bytes is None else work_bytes, ctypes.byref(w),
                                      ctypes.byref(h))
        return code, w.value, h.value, pixels

    def jpeg(self, data, capacity=None):
        size = 1 << 20
        pixels = (ctypes.c_uint32 * size)()
        w, h = ctypes.c_uint32(77), ctypes.c_uint32(77)
        code = self.lib.xo_jpeg_decode(data, len(data), pixels, size if capacity is None else capacity,
                                       ctypes.byref(w), ctypes.byref(h))
        return code, w.value, h.value, pixels


def png_bytes(image, **options):
    out = io.BytesIO()
    image.save(out, "PNG", **options)
    return out.getvalue()


def jpeg_bytes(image, **options):
    out = io.BytesIO()
    image.save(out, "JPEG", **options)
    return out.getvalue()


class InflateTest(PictureCase):
    def inflate(self, data, capacity):
        out = (ctypes.c_ubyte * max(1, capacity))()
        made = ctypes.c_uint32(0)
        code = self.lib.xo_inflate(data, len(data), out, capacity, ctypes.byref(made))
        return code, bytes(out[:made.value])

    def test_all_three_kinds_of_block(self):
        rng = random.Random(4)
        texts = [b"", b"a", b"abc" * 5000, bytes(rng.randrange(256) for _ in range(70000)),
                 bytes(rng.choice(b"abcdefgh ") for _ in range(50000))]
        for text in texts:
            for level in (0, 1, 6, 9):
                for strategy in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED):
                    c = zlib.compressobj(level, zlib.DEFLATED, -15, 9, strategy)
                    packed = c.compress(text) + c.flush()
                    code, out = self.inflate(packed, len(text) + 10)
                    self.assertEqual((code, out), (OK, text))

    def test_never_writes_past_capacity(self):
        text = b"xyz" * 1000
        packed = zlib.compress(text)[2:-4]
        out = (ctypes.c_ubyte * 3100)()
        for i in range(3100):
            out[i] = 0xaa
        made = ctypes.c_uint32(0)
        self.assertNotEqual(self.lib.xo_inflate(packed, len(packed), out, 2999, ctypes.byref(made)), OK)
        self.assertEqual(bytes(out[2999:]), b"\xaa" * 101)

    def test_damaged_streams_fail_or_stay_inside(self):
        rng = random.Random(9)
        text = bytes(rng.choice(b"abcdefgh ") for _ in range(4000))
        packed = bytearray(zlib.compress(text, 9)[2:-4])
        for _ in range(600):
            bad = bytearray(packed)
            for _ in range(rng.randrange(1, 4)):
                bad[rng.randrange(len(bad))] = rng.randrange(256)
            bad = bytes(bad[:rng.randrange(1, len(bad) + 1)])
            out = (ctypes.c_ubyte * 4200)()
            made = ctypes.c_uint32(0)
            self.lib.xo_inflate(bad, len(bad), out, 4100, ctypes.byref(made))
            self.assertLessEqual(made.value, 4100)
            self.assertEqual(bytes(out[4100:]), bytes(100))


class PngTest(PictureCase):
    def check(self, image, **options):
        data = png_bytes(image, **options)
        code, w, h, pixels = self.png(data)
        self.assertEqual((code, w, h), (OK, image.width, image.height))
        self.assertEqual(list(pixels[:w * h]), words(image))

    def test_colour_kinds(self):
        base = sample(67, 41)
        self.check(base)
        self.check(base.convert("L"))
        self.check(base.convert("P", palette=Image.ADAPTIVE, colors=200))
        alpha = base.convert("RGBA")
        alpha.putalpha(sample(67, 41, seed=3).convert("L"))
        self.check(alpha)
        self.check(alpha.convert("LA"))

    def test_sixteen_bits_keep_the_coarse_half(self):
        deep = Image.new("I;16", (9, 5))
        for y in range(5):
            for x in range(9):
                deep.putpixel((x, y), (x * 7000 + y * 300) & 0xffff)
        code, w, h, pixels = self.png(png_bytes(deep))
        self.assertEqual((code, w, h), (OK, 9, 5))
        self.assertEqual([p for p in pixels[:45]],
                         [(((x * 7000 + y * 300) & 0xffff) >> 8) * 0x010101 for y in range(5) for x in range(9)])

    def test_few_bits(self):
        base = sample(53, 29)
        self.check(base.convert("1"))
        for colors, bits in ((2, 1), (4, 2), (16, 4)):
            self.check(base.convert("P", palette=Image.ADAPTIVE, colors=colors), bits=bits)

    def test_every_filter_is_met(self):
        # A large smooth-and-noisy picture makes the encoder use all filters.
        for mode, size in (("RGB", 3), ("RGBA", 4), ("L", 1), ("LA", 2)):
            image = sample(61, 40, seed=8).convert(mode)
            if "A" in mode:
                image.putalpha(sample(61, 40, seed=5).convert("L"))
            plain = image.tobytes()
            row = 61 * size
            lines, before = b"", bytes(row)
            for y in range(40):
                line = plain[y * row:(y + 1) * row]
                kind = y % 5
                coded = bytearray()
                for i, value in enumerate(line):
                    a = line[i - size] if i >= size else 0
                    b = before[i]
                    c = before[i - size] if i >= size else 0
                    p = a + b - c
                    paeth = a if abs(p - a) <= abs(p - b) and abs(p - a) <= abs(p - c) else \
                        b if abs(p - b) <= abs(p - c) else c
                    coded.append((value - (0, a, b, (a + b) // 2, paeth)[kind]) & 255)
                lines += bytes([kind]) + bytes(coded)
                before = line
            colour = {"L": 0, "RGB": 2, "LA": 4, "RGBA": 6}[mode]
            head = (61).to_bytes(4, "big") + (40).to_bytes(4, "big") + bytes([8, colour, 0, 0, 0])
            data = b"\x89PNG\r\n\x1a\n" + self.chunk(b"IHDR", head) + self.chunk(b"IDAT", zlib.compress(lines)) \
                + self.chunk(b"IEND", b"")
            self.assertEqual(words(Image.open(io.BytesIO(data))), words(image))      # The test's own file is sound.
            code, w, h, pixels = self.png(data)
            self.assertEqual((code, w, h), (OK, 61, 40))
            self.assertEqual(list(pixels[:w * h]), words(image))

    def test_data_in_many_pieces(self):
        image = sample(120, 90)
        data = png_bytes(image)
        packed = b"".join(self.chunks(data, b"IDAT"))
        head = data[:33]
        pieces = b"".join(self.chunk(b"IDAT", packed[i:i + 97]) for i in range(0, len(packed), 97))
        code, w, h, pixels = self.png(head + pieces + self.chunk(b"IEND", b""))
        self.assertEqual((code, w, h), (OK, 120, 90))
        self.assertEqual(list(pixels[:w * h]), words(image))

    @staticmethod
    def chunk(kind, body):
        return len(body).to_bytes(4, "big") + kind + body + zlib.crc32(kind + body).to_bytes(4, "big")

    @staticmethod
    def chunks(data, kind):
        at, out = 8, []
        while at + 8 <= len(data):
            length = int.from_bytes(data[at:at + 4], "big")
            if data[at + 4:at + 8] == kind:
                out.append(data[at + 8:at + 8 + length])
            at += 12 + length
        return out

    def test_refusals(self):
        image = sample(40, 30)
        data = png_bytes(image)
        self.assertEqual(self.png(b"GIF89a" + data)[0], NOT_THIS)
        self.assertEqual(self.png(data, capacity=40 * 30 - 1)[0], TOO_LARGE)
        self.assertEqual(self.png(data, capacity=40 * 30)[0], OK)
        self.assertNotEqual(self.png(data, work_bytes=100)[0], OK)
        self.assertEqual(self.png(png_bytes(image, interlace=True) if False else self.interlaced(image))[0],
                         UNSUPPORTED)
        self.assertEqual(self.lib.xo_png_is(data, len(data)), 1)
        self.assertEqual(self.lib.xo_png_is(data, 7), 0)
        self.assertEqual(self.lib.xo_png_is(None, 100), 0)

    def interlaced(self, image):
        data = bytearray(png_bytes(image))
        data[28] = 1                                    # Interlace method in IHDR.
        data[29:33] = zlib.crc32(bytes(data[12:29])).to_bytes(4, "big")
        return bytes(data)

    def test_huge_sizes_are_refused(self):
        data = bytearray(png_bytes(sample(8, 8)))
        for width, height in ((0, 8), (8, 0), (0xffffffff, 8), (70000, 70000), (8193, 1), (65536, 65536)):
            bad = bytearray(data)
            bad[16:20] = width.to_bytes(4, "big")
            bad[20:24] = height.to_bytes(4, "big")
            self.assertIn(self.png(bytes(bad))[0], (BAD_FILE, TOO_LARGE))

    def test_damaged_files_never_write_outside(self):
        rng = random.Random(21)
        sources = [png_bytes(sample(31, 23)), png_bytes(sample(31, 23).convert("P", palette=Image.ADAPTIVE)),
                   png_bytes(sample(31, 23).convert("LA"))]
        size, guard = 31 * 23, 64
        for round in range(900):
            bad = bytearray(sources[round % 3])
            for _ in range(rng.randrange(1, 5)):
                bad[rng.randrange(len(bad))] = rng.randrange(256)
            if round % 4 == 0:
                bad = bad[:rng.randrange(8, len(bad))]
            bad = bytes(bad)
            pixels = (ctypes.c_uint32 * (size + guard))()
            work = (ctypes.c_ubyte * (8192 + guard))()
            for i in range(guard):
                pixels[size + i] = 0xdeadbeef
                work[8192 + i] = 0x5a
            w, h = ctypes.c_uint32(0), ctypes.c_uint32(0)
            self.lib.xo_png_decode(bad, len(bad), pixels, size, work, 8192, ctypes.byref(w), ctypes.byref(h))
            self.assertEqual(list(pixels[size:]), [0xdeadbeef] * guard)
            self.assertEqual(bytes(work[8192:]), b"\x5a" * guard)


class JpegTest(PictureCase):
    def close(self, image, data, tolerance):
        """Same picture as Pillow's decoder, within a small difference."""
        code, w, h, pixels = self.jpeg(data)
        self.assertEqual((code, w, h), (OK, image.width, image.height))
        expected = Image.open(io.BytesIO(data)).convert("RGB")
        worst = total = 0
        for got, (r, g, b) in zip(pixels[:w * h], expected.get_flattened_data()):
            for a, e in (((got >> 16) & 255, r), ((got >> 8) & 255, g), (got & 255, b)):
                worst = max(worst, abs(a - e))
                total += abs(a - e)
        return worst, total / (w * h * 3)

    def test_full_colour_detail_matches_closely(self):
        image = sample(131, 77)
        for quality in (30, 75, 95):
            worst, mean = self.close(image, jpeg_bytes(image, quality=quality, subsampling=0), 3)
            self.assertLessEqual(worst, 3, quality)
            self.assertLess(mean, 0.6)

    def test_grey(self):
        image = sample(90, 61).convert("L")
        worst, mean = self.close(image, jpeg_bytes(image, quality=85), 2)
        self.assertLessEqual(worst, 2)

    def test_reduced_colour_detail(self):
        # Pillow smooths the colour it enlarges; here it is repeated. The
        # brightness is the same, the colour near edges differs a little.
        image = Image.new("RGB", (97, 70))
        for y in range(70):
            for x in range(97):
                image.putpixel((x, y), (x * 2, y * 3, (x + y)))
        for subsampling in (1, 2):
            worst, mean = self.close(image, jpeg_bytes(image, quality=90, subsampling=subsampling), 0)
            self.assertLess(mean, 2.0, subsampling)
            self.assertLess(worst, 24, subsampling)

    def test_restart_markers_and_odd_sizes(self):
        for width, height in ((1, 1), (7, 9), (16, 16), (17, 33), (64, 8)):
            image = sample(width, height)
            for interval in (0, 1, 3):
                data = jpeg_bytes(image, quality=90, subsampling=0, restart_marker_blocks=interval)
                if interval:
                    self.assertIn(b"\xff\xdd", data)
                worst, mean = self.close(image, data, 3)
                self.assertLessEqual(worst, 3, (width, height, interval))
                data = jpeg_bytes(image, quality=90, subsampling=2, restart_marker_blocks=interval)
                self.assertEqual(self.jpeg(data)[0], OK)

    def test_optimised_tables(self):
        image = sample(80, 60)
        worst, mean = self.close(image, jpeg_bytes(image, quality=80, subsampling=0, optimize=True), 3)
        self.assertLessEqual(worst, 3)

    def test_refusals(self):
        image = sample(48, 32)
        data = jpeg_bytes(image)
        self.assertEqual(self.jpeg(jpeg_bytes(image, progressive=True))[0], UNSUPPORTED)
        self.assertEqual(self.jpeg(b"\x89PNG" + data)[0], NOT_THIS)
        self.assertEqual(self.jpeg(data, capacity=48 * 32 - 1)[0], TOO_LARGE)
        self.assertEqual(self.jpeg(data, capacity=48 * 32)[0], OK)
        self.assertEqual(self.jpeg(data[:len(data) // 2])[0], BAD_FILE)
        self.assertEqual(self.jpeg(data[:20])[0], BAD_FILE)
        self.assertEqual(self.jpeg(jpeg_bytes(image.convert("CMYK")))[0], UNSUPPORTED)
        self.assertEqual(self.lib.xo_jpeg_is(data, len(data)), 1)
        self.assertEqual(self.lib.xo_jpeg_is(data, 3), 0)

    def test_damaged_files_never_write_outside(self):
        rng = random.Random(33)
        image = sample(37, 26)
        sources = [jpeg_bytes(image, subsampling=0), jpeg_bytes(image, subsampling=2, restart_marker_blocks=2),
                   jpeg_bytes(image.convert("L"))]
        size, guard = 37 * 26, 64
        for round in range(1500):
            bad = bytearray(sources[round % 3])
            for _ in range(rng.randrange(1, 6)):
                bad[rng.randrange(len(bad))] = rng.randrange(256)
            if round % 4 == 0:
                bad = bad[:rng.randrange(4, len(bad))]
            bad = bytes(bad)
            pixels = (ctypes.c_uint32 * (size + guard))()
            for i in range(guard):
                pixels[size + i] = 0xdeadbeef
            w, h = ctypes.c_uint32(0), ctypes.c_uint32(0)
            self.lib.xo_jpeg_decode(bad, len(bad), pixels, size, ctypes.byref(w), ctypes.byref(h))
            self.assertEqual(list(pixels[size:]), [0xdeadbeef] * guard)


class ViewTest(PictureCase):
    """Telling pictures apart, and putting a decoded one on the screen."""
    def test_names(self):
        for name, expected in ((b"A.PNG", 1), (b"photo de vacances.jpg", 1), (b"x.JpEg", 1), (b"x.jpe", 1),
                               (b".PNG", 0), (b"PNG", 0), (b"x.PNGX", 0), (b"x.BMP", 0), (b"x.GIF", 0), (b"", 0)):
            self.assertEqual(self.lib.xo_picture_is(name), expected, name)
        self.assertEqual(self.lib.xo_picture_is(None), 0)

    def test_the_content_decides_not_the_name(self):
        image = sample(20, 10)
        for data in (png_bytes(image), jpeg_bytes(image, quality=95, subsampling=0)):
            pixels = (ctypes.c_uint32 * 200)()
            work = (ctypes.c_ubyte * 65536)()
            w, h = ctypes.c_uint32(0), ctypes.c_uint32(0)
            code = self.lib.xo_picture_decode(data, len(data), pixels, 200, work, 65536, ctypes.byref(w),
                                              ctypes.byref(h))
            self.assertEqual((code, w.value, h.value), (OK, 20, 10))
        for data in (b"BM" + bytes(100), b"GIF89a" + bytes(100), b"", bytes(4)):
            self.assertEqual(self.lib.xo_picture_decode(data, len(data), pixels, 200, work, 65536, ctypes.byref(w),
                                                        ctypes.byref(h)), NOT_THIS)
        self.assertEqual(self.lib.xo_picture_decode(None, 10, pixels, 200, work, 65536, ctypes.byref(w),
                                                    ctypes.byref(h)), BAD_ARGUMENT)

    def fit(self, width, height, screen=(1280, 720)):
        grow, shrink = ctypes.c_uint32(0), ctypes.c_uint32(0)
        self.lib.xo_picture_fit(width, height, screen[0], screen[1], ctypes.byref(grow), ctypes.byref(shrink))
        return grow.value, shrink.value

    def test_fitting_to_the_screen(self):
        for size, expected in (((100, 60), (4, 1)), ((320, 240), (3, 1)), ((640, 360), (2, 1)), ((641, 100), (1, 1)),
                               ((1280, 720), (1, 1)), ((1281, 720), (1, 2)), ((4000, 3000), (1, 5)),
                               ((8192, 8192), (1, 12)), ((1, 5000), (1, 7)), ((1, 1), (4, 1)), ((0, 0), (1, 1))):
            self.assertEqual(self.fit(*size), expected, size)
        self.assertEqual(self.fit(4000, 3000, (1920, 1080)), (1, 3))

    def screen(self, width=640, height=480):
        from native_video import Config, reference_index, snapshot
        s, c = snapshot(width, height, (width + 31) // 32 * 32), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.raw = (ctypes.c_uint32 * (c.bytes // 4 + 2))()
        self.raw[0] = self.raw[-1] = 0xdeadbeef
        target = ctypes.cast(ctypes.byref(self.raw, 4), ctypes.POINTER(ctypes.c_uint32))
        self.assertEqual(self.lib.xo_gfx_begin(ctypes.byref(c), target, c.bytes), 0)
        self.addCleanup(self.lib.xo_gfx_stop)
        self.lib.xo_gfx_clear(0x000000)

    def shown(self):
        from native_video import reference_index
        c, data = self.config, self.raw[1:-1]
        self.assertEqual((self.raw[0], self.raw[-1]), (0xdeadbeef, 0xdeadbeef))

        def rgb(word):
            return ((word >> 24) & 0xff) | ((word >> 8) & 0xff00) | ((word << 8) & 0xff0000)
        return [[rgb(data[reference_index(x, y, c.pitch)]) for x in range(c.width)] for y in range(c.height)]

    def show(self, image):
        flat = words(image)
        pixels = (ctypes.c_uint32 * len(flat))(*flat)
        self.assertEqual(self.lib.xo_picture_show(pixels, image.width, image.height, self.config.width,
                                                  self.config.height), OK)
        return [flat[y * image.width:(y + 1) * image.width] for y in range(image.height)]

    def test_small_picture_enlarged_and_centred(self):
        self.screen()
        rows = self.show(sample(100, 70))                       # Four times: 400 x 280 in 640 x 480.
        screen = self.shown()
        for y in range(480):
            for x in range(640):
                inside = 120 <= x < 520 and 100 <= y < 380
                self.assertEqual(screen[y][x], rows[(y - 100) // 4][(x - 120) // 4] if inside else 0, (x, y))

    def test_same_size_is_copied_point_for_point(self):
        self.screen()
        rows = self.show(sample(640, 480))
        self.assertEqual(self.shown(), rows)

    def test_large_picture_is_averaged_down(self):
        self.screen()
        image = sample(1500, 700, seed=2)                       # Three times smaller: 500 x 233, one row left over.
        rows = self.show(image)
        screen = self.shown()
        top, left = (480 - 233) // 2, (640 - 500) // 2
        for y in (0, 1, 57, 232):
            for x in (0, 3, 250, 499):
                box = [rows[y * 3 + dy][x * 3 + dx] for dy in range(3) for dx in range(3)]
                mean = sum((p >> 16) & 255 for p in box) // 9 << 16 | sum((p >> 8) & 255 for p in box) // 9 << 8 \
                    | sum(p & 255 for p in box) // 9
                self.assertEqual(screen[top + y][left + x], mean, (x, y))
        self.assertEqual(screen[top - 1], [0] * 640)
        self.assertEqual(screen[top + 233], [0] * 640)
        self.assertTrue(all(row[left - 1] == 0 and row[left + 500] == 0 for row in screen))

    def test_a_line_one_point_wide(self):
        self.screen()
        self.show(sample(1, 2000))                              # Reduced five times: still one point wide.
        screen = self.shown()
        self.assertEqual(sum(1 for row in screen for word in row if word), sum(1 for row in screen if row[319]))

    def test_refusals_of_the_viewer(self):
        self.screen()
        pixels = (ctypes.c_uint32 * 16)()
        show = self.lib.xo_picture_show
        for arguments in ((None, 4, 4, 640, 480), (pixels, 0, 4, 640, 480), (pixels, 4, 0, 640, 480),
                          (pixels, 4, 4, 0, 480), (pixels, 4, 4, 640, 0), (pixels, 4, 4, 1921, 1080),
                          (pixels, 8193, 4, 640, 480), (pixels, 4, 8193, 640, 480)):
            self.assertEqual(show(*arguments), BAD_ARGUMENT, arguments[1:])
        self.assertTrue(all(word == 0 for row in self.shown() for word in row))


if __name__ == "__main__":
    unittest.main()
