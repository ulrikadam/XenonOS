"""Execute the real BMP reader and picture viewer on Windows x64.

Pictures are built here in every supported layout, stored on a simulated
FAT32 volume, decoded by the kernel code and compared pixel for pixel with
what was put in. The screen is PC memory read back through the independent
tile formula; nothing here involves the console.
"""
import ctypes
import os
import random
import struct
import unittest
from pathlib import Path
from fat_image import FatImage
from native_video import (Config, FatEntry, Picture, PROGRESS_HOOK, SECTOR_HOOK, load_renderer,
                          reference_index, snapshot)

ROOT = Path(__file__).resolve().parents[1]
OK, BAD_ARGUMENT, NOT_BMP, UNSUPPORTED, BAD_FILE, READ_ERROR, TOO_LARGE, CANCELLED = range(8)


def make_pixels(width, height, seed=1):
    rng = random.Random(seed * 1000003 + width * 4099 + height)
    return [[rng.randrange(1 << 24) for _ in range(width)] for _ in range(height)]


def bmp(pixels, bits=24, top_down=False, masks=False, palette=None, info_size=40, compression=None,
        planes=1, declared=None):
    """A BMP file holding `pixels` (rows of 0x00RRGGBB, top row first)."""
    height, width = len(pixels), len(pixels[0])
    stride = (width * bits + 31) // 32 * 4
    table = b""
    if bits == 8:
        palette = palette or sorted({p for row in pixels for p in row})
        table = b"".join(struct.pack("<I", colour) for colour in palette)
    rows = []
    for row in (pixels if top_down else reversed(pixels)):
        if bits == 8: data = bytes(palette.index(p) for p in row)
        elif bits == 24: data = b"".join(struct.pack("<I", p)[:3] for p in row)
        else: data = b"".join(struct.pack("<I", p | 0xff000000) for p in row)
        rows.append(data.ljust(stride, b"\0"))
    body = b"".join(rows)
    if compression is None: compression = 3 if masks else 0
    w, h = declared or (width, -height if top_down else height)
    info = struct.pack("<IiiHHIIiiII", info_size, w, h, planes, bits, compression, len(body), 2835, 2835,
                       len(palette) if bits == 8 else 0, 0)
    if masks: info += struct.pack("<IIII", 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000)
    info = info.ljust(info_size, b"\0")
    offset = 14 + len(info) + len(table)
    return struct.pack("<2sIHHI", b"BM", offset + len(body), 0, 0, offset) + info + table + body


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ImageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def volume(self, files, fail_at=None, **options):
        image = FatImage(files, **options)

        def read(lba, out):
            if fail_at is not None and lba >= fail_at: return 1
            ctypes.memmove(out, image.read(lba), 512)
            return 0
        self.hook = SECTOR_HOOK(read)
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.assertEqual(self.lib.xo_fat_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p)), 0)
        self.disk = image
        return image

    def open(self, data, name="IMAGE.BMP", expect=OK, **options):
        self.volume({name: data}, **options)
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(self.fs, 0, name.encode(), ctypes.byref(entry)), 0)
        self.picture = Picture()
        self.assertEqual(self.lib.xo_image_open(self.fs, ctypes.byref(entry), ctypes.byref(self.picture)), expect)
        return self.picture

    def load(self):
        p = self.picture
        buffer = (ctypes.c_uint32 * (p.width * p.height + 2))()
        buffer[0] = buffer[-1] = 0xdeadbeef
        target = ctypes.cast(ctypes.byref(buffer, 4), ctypes.POINTER(ctypes.c_uint32))
        code = self.lib.xo_image_load(ctypes.byref(p), target, p.width * p.height)
        self.assertEqual((buffer[0], buffer[-1]), (0xdeadbeef, 0xdeadbeef))
        flat = list(buffer[1:-1])
        return code, [flat[y * p.width:(y + 1) * p.width] for y in range(p.height)]

    def test_every_supported_layout_decodes_exactly(self):
        for width, height in ((1, 1), (5, 3), (6, 4), (7, 9), (32, 32), (65, 17)):
            pixels = make_pixels(width, height)
            few = [[(0x112233, 0xffffff, 0x000000, 0x00ff80)[(x + y) % 4] for x in range(width)]
                   for y in range(height)]
            cases = {"24 bottom-up": bmp(pixels), "24 top-down": bmp(pixels, top_down=True),
                     "32": bmp(pixels, bits=32), "32 top-down": bmp(pixels, bits=32, top_down=True),
                     "32 masks v4": bmp(pixels, bits=32, masks=True, info_size=108),
                     "24 v5 header": bmp(pixels, info_size=124),
                     "8 small palette": bmp(few, bits=8), "8 top-down": bmp(few, bits=8, top_down=True)}
            for label, data in cases.items():
                with self.subTest(size=(width, height), layout=label):
                    picture = self.open(data)
                    self.assertEqual((picture.width, picture.height), (width, height))
                    self.assertEqual(self.load(), (OK, few if label.startswith("8") else pixels))

    def test_full_palette_and_bad_index(self):
        palette = [(i * 0x010203) & 0xffffff for i in range(256)]
        pixels = [[palette[(x * 7 + y * 13) % 256] for x in range(40)] for y in range(10)]
        self.open(bmp(pixels, bits=8, palette=palette))
        self.assertEqual(self.load(), (OK, pixels))
        # A pixel pointing past a short palette is shown black, not read out of bounds.
        short = bytearray(bmp([[0x111111, 0x222222]], bits=8, palette=[0x111111, 0x222222]))
        short[struct.unpack_from("<I", short, 10)[0] + 1] = 200
        self.open(bytes(short))
        self.assertEqual(self.load(), (OK, [[0x111111, 0]]))

    def test_large_picture_on_a_fragmented_volume(self):
        pixels = make_pixels(300, 200)
        self.open(bmp(pixels), sectors_per_cluster=2, fragmented=True)
        self.assertEqual(self.load(), (OK, pixels))
        # Rows and columns can be sampled: every third pixel of one row.
        out = (ctypes.c_uint32 * 100)()
        self.assertEqual(self.lib.xo_image_row(ctypes.byref(self.picture), 57, 2, 100, 3, out), OK)
        self.assertEqual(list(out)[:99], pixels[57][2:299:3][:99])
        self.assertEqual(list(out)[99], pixels[57][299])
        for row, first, count, step in ((200, 0, 1, 1), (0, 300, 1, 1), (0, 0, 301, 1), (0, 2, 100, 4),
                                        (0, 0, 1, 0), (0, 299, 2, 1)):
            self.assertEqual(self.lib.xo_image_row(ctypes.byref(self.picture), row, first, count, step, out),
                             BAD_ARGUMENT)
        self.assertTrue(all(lba < self.disk.blocks for lba in self.disk.reads))

    def test_capacity_is_respected(self):
        self.open(bmp(make_pixels(20, 10)))
        buffer = (ctypes.c_uint32 * 200)(*[0xa5a5a5a5] * 200)
        self.assertEqual(self.lib.xo_image_load(ctypes.byref(self.picture), buffer, 199), TOO_LARGE)
        self.assertEqual(set(buffer), {0xa5a5a5a5})
        self.assertEqual(self.lib.xo_image_load(ctypes.byref(self.picture), buffer, 200), OK)
        self.assertEqual(self.lib.xo_image_load(ctypes.byref(self.picture), None, 200), BAD_ARGUMENT)

    def test_files_that_are_refused(self):
        pixels = make_pixels(8, 8)
        good = bmp(pixels)
        self.open(b"Ceci n'est pas une image, mais un texte assez long pour etre examine.", expect=NOT_BMP)
        self.open(b"BM" + bytes(20), expect=NOT_BMP)                               # Too short.
        self.open(b"\x89PNG\r\n\x1a\n" + bytes(100), expect=NOT_BMP)
        self.open(bmp(pixels, compression=1), expect=UNSUPPORTED)                 # RLE.
        self.open(bmp(pixels, bits=32, compression=3), expect=UNSUPPORTED)        # Masks missing.
        self.open(good[:14] + struct.pack("<I", 12) + good[18:], expect=UNSUPPORTED)   # OS/2 header.
        for bits in (1, 4, 16):
            self.open(good[:28] + struct.pack("<H", bits) + good[30:], expect=UNSUPPORTED)
        swapped = bytearray(bmp(pixels, bits=32, masks=True, info_size=108))
        struct.pack_into("<II", swapped, 54, 0x000000ff, 0x0000ff00)              # Red and blue swapped.
        self.open(bytes(swapped), expect=UNSUPPORTED)
        self.open(bmp(pixels, planes=2), expect=BAD_FILE)
        self.open(bmp(pixels, declared=(0, 8)), expect=BAD_FILE)
        self.open(bmp(pixels, declared=(-8, 8)), expect=BAD_FILE)
        self.open(bmp(pixels, declared=(8, 0)), expect=BAD_FILE)
        self.open(bmp(pixels, declared=(4097, 8)), expect=TOO_LARGE)
        self.open(bmp(pixels, declared=(8, 5000)), expect=TOO_LARGE)
        self.open(bmp(pixels, declared=(8, 9)), expect=BAD_FILE)                  # One row too many.
        self.open(bmp(pixels, declared=(4096, 4096)), expect=BAD_FILE)            # Far larger than the file.
        self.open(good[:-1], expect=BAD_FILE)                                     # Truncated.
        self.open(good[:10] + struct.pack("<I", 20) + good[14:], expect=BAD_FILE)  # Data inside header.
        self.open(good[:10] + struct.pack("<I", 0x7fffffff) + good[14:], expect=BAD_FILE)
        cut = bmp([[0x111111] * 4], bits=8, palette=[0x111111])
        self.open(cut[:46] + struct.pack("<I", 256) + cut[50:60], expect=BAD_FILE)  # Palette past the end.
        self.assertEqual(self.picture.width, 0)                                    # Nothing usable left.

    def test_read_errors_and_arguments(self):
        data = bmp(make_pixels(64, 64))
        image = self.volume({"IMAGE.BMP": data})
        entry = FatEntry()
        self.lib.xo_app_find(self.fs, 0, b"IMAGE.BMP", ctypes.byref(entry))
        start = image.cluster_lba(entry.cluster)
        picture = Picture()
        self.volume({"IMAGE.BMP": data}, fail_at=start)
        self.assertEqual(self.lib.xo_image_open(self.fs, ctypes.byref(entry), ctypes.byref(picture)), READ_ERROR)
        self.volume({"IMAGE.BMP": data}, fail_at=start + 4)
        self.assertEqual(self.lib.xo_image_open(self.fs, ctypes.byref(entry), ctypes.byref(picture)), OK)
        buffer = (ctypes.c_uint32 * 4096)()
        self.assertEqual(self.lib.xo_image_load(ctypes.byref(picture), buffer, 4096), READ_ERROR)
        self.assertEqual(self.lib.xo_image_open(None, ctypes.byref(entry), ctypes.byref(picture)), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_image_open(self.fs, None, ctypes.byref(picture)), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_image_open(self.fs, ctypes.byref(entry), None), BAD_ARGUMENT)
        folder = FatEntry(b"DOSSIER.BMP", 1, 0, entry.cluster)
        self.assertEqual(self.lib.xo_image_open(self.fs, ctypes.byref(folder), ctypes.byref(picture)), BAD_ARGUMENT)

    def test_names(self):
        for name, expected in ((b"PHOTO.BMP", 1), (b"photo.bmp", 1), (b"A.Bmp", 1), (b".BMP", 0), (b"BMP", 0),
                               (b"PHOTO.BMPX", 0), (b"PHOTO.JPG", 0), (b"PHOTO.BM", 0), (b"", 0)):
            self.assertEqual(self.lib.xo_image_is_bmp(name), expected)
        self.assertEqual(self.lib.xo_image_is_bmp(None), 0)

    # ---- viewer
    def screen(self, width=640, height=480, pitch=640):
        s, c = snapshot(width, height, pitch), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.raw = (ctypes.c_uint32 * (c.bytes // 4 + 2))()
        self.raw[0] = self.raw[-1] = 0xdeadbeef
        target = ctypes.cast(ctypes.byref(self.raw, 4), ctypes.POINTER(ctypes.c_uint32))
        self.assertEqual(self.lib.xo_gfx_begin(ctypes.byref(c), target, c.bytes), 0)
        self.lib.xo_gfx_clear(0x000000)

    def tearDown(self):
        self.lib.xo_gfx_stop()

    def shown(self):
        """Screen as rows of 0x00RRGGBB."""
        c, data = self.config, self.raw[1:-1]
        self.assertEqual((self.raw[0], self.raw[-1]), (0xdeadbeef, 0xdeadbeef))

        def rgb(word):
            return ((word >> 24) & 0xff) | ((word >> 8) & 0xff00) | ((word << 8) & 0xff0000)
        return [[rgb(data[reference_index(x, y, c.pitch)]) for x in range(c.width)] for y in range(c.height)]

    def show(self, progress=None):
        hook = PROGRESS_HOOK(progress) if progress else None
        return self.lib.xo_image_show(ctypes.byref(self.picture), self.config.width, self.config.height,
                                      ctypes.cast(hook, ctypes.c_void_p) if hook else None)

    def expected(self, pixels, grow=1, shrink=1):
        c = self.config
        rows = [row[::shrink] for row in pixels[::shrink]]
        out = [[0] * c.width for _ in range(c.height)]
        left = (c.width - len(rows[0]) * grow) // 2
        top = (c.height - len(rows) * grow) // 2
        for y, row in enumerate(rows):
            for x, colour in enumerate(row):
                for dy in range(grow):
                    for dx in range(grow):
                        out[top + y * grow + dy][left + x * grow + dx] = colour
        return out

    def test_small_pictures_are_enlarged_and_centred(self):
        for (width, height), grow in (((100, 60), 4), ((160, 120), 4), ((200, 150), 3), ((320, 240), 2),
                                      ((321, 100), 1), ((640, 480), 1)):
            with self.subTest(size=(width, height)):
                pixels = make_pixels(width, height)
                self.open(bmp(pixels, top_down=(width % 3 == 0)))
                self.screen()
                self.assertEqual(self.show(), OK)
                self.assertEqual(self.shown(), self.expected(pixels, grow=grow))

    def test_large_pictures_are_reduced(self):
        for (width, height), shrink in (((641, 100), 2), ((700, 500), 2), ((1280, 720), 2), ((1300, 100), 3),
                                        ((200, 1000), 3), ((2000, 90), 4)):
            with self.subTest(size=(width, height)):
                pixels = make_pixels(width, height)
                self.open(bmp(pixels, bits=32), sectors_per_cluster=8)       # Up to 3.7 MB.
                self.screen()
                self.assertEqual(self.show(), OK)
                self.assertEqual(self.shown(), self.expected(pixels, shrink=shrink))

    def test_every_depth_and_step_through_the_shared_row(self):
        # V1.31.0: the stored row and the converted one share their 16 KiB (kernel/image.c): each depth, each step
        # (1 to 5 bytes apart, and more), the converted pixels as if they had their own memory.
        import random
        r = random.Random(1310)
        colours = [r.randrange(1 << 24) for _ in range(200)]
        for bits in (8, 24, 32):
            for (width, height), shrink in (((640, 40), 1), ((1000, 30), 2), ((1500, 20), 3), ((3000, 12), 5)):
                with self.subTest(bits=bits, shrink=shrink):
                    pixels = [[colours[r.randrange(len(colours))] for _ in range(width)] for _ in range(height)]
                    self.open(bmp(pixels, bits=bits, palette=colours if bits == 8 else None), sectors_per_cluster=8)
                    self.screen()
                    self.assertEqual(self.show(), OK)
                    self.assertEqual(self.shown(), self.expected(pixels, shrink=shrink))

    def test_test_card_fills_the_720p_screen(self):
        self.open((ROOT / "build/MIRE.BMP").read_bytes(), "MIRE.BMP")
        self.assertEqual((self.picture.width, self.picture.height, self.picture.bits), (320, 180, 24))
        self.screen(1280, 720, 1280)
        calls = []
        self.assertEqual(self.show(lambda: calls.append(1) or 0), OK)
        image = self.shown()
        self.assertEqual(image[0][0], 0xffffff)                     # White frame in all four corners:
        self.assertEqual(image[719][1279], 0xffffff)                # exactly the whole screen.
        self.assertEqual(image[100][100], 0xffffff)                 # First colour bar.
        self.assertEqual(image[100][1200], 0x000000)                # Last one.
        self.assertGreaterEqual(len(calls), 180 // 8)

    def test_drawing_can_be_stopped(self):
        pixels = make_pixels(64, 64)
        self.open(bmp(pixels))
        self.screen()
        calls = []
        self.assertEqual(self.show(lambda: calls.append(1) or len(calls) >= 3), CANCELLED)
        self.assertEqual(len(calls), 3)
        image = self.shown()
        # Bottom-up file: the 24 rows read so far are the lowest ones.
        full = self.expected(pixels, grow=4)
        self.assertEqual(image[112 + 40 * 4:], full[112 + 40 * 4:])
        self.assertEqual({v for row in image[:112 + 40 * 4] for v in row}, {0})

    def test_sample_drawings_for_the_game(self):
        for name in ("ETOILE.BMP", "TETE.BMP"):
            self.open((ROOT / "build" / name).read_bytes(), name)
            self.assertEqual((self.picture.width, self.picture.height), (32, 32))
            code, pixels = self.load()
            self.assertEqual(code, OK)
            self.assertEqual(pixels[0][0], 0x0a1020)                # Corners match the game's background.
            self.assertGreater(len({p for row in pixels for p in row}), 20)


if __name__ == "__main__":
    unittest.main()
