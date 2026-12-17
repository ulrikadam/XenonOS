"""V1.33.0 (the user's "une fois entré dans Nintendo je n'aime pas le mode liste, je préfère des tuiles", "à côté
de Nintendo il n'y a pas HomeBrew, [son jeu] doit se trouver dedans", "dans Favoris pas d'image ni de
description" and "logo.png doit s'afficher sur la tuile"), against the kernel's own code built for the PC:

- a logo's transparency (kernel/png.c, xo_png_transparency): kept in each point's top byte for a picture with an
  alpha channel and for a palette's tRNS, and never otherwise; the pictures of before unchanged;
- a logo made the cards' size (kernel/games.c, xo_games_scale_clear): each colour weighed by how much of it shows,
  the transparency averaged, against a model written here;
- a logo laid by the drawing (kernel/paint.c): its clear points leave what is there, the others blended;
- the menu: HomeBrew's card beside the platforms, the XenonOS games of Games and of Games\\HomeBrew in it, first
  on its page, their own names; the logos on the cards and the tiles; a platform's page in tiles, the cross moving
  from tile to tile; the shell drawing them, each its own place to be pointed at, the logo drawn on its tile;
- by the form, kernel/main.c: a logo only read, decoded with its transparency then the decoders back as they
  were, after the game pictures' helper; HomeBrew's games looked for in Games\\HomeBrew; a favourite's card and
  picture read from its own console's gamelist.xml; the time of a game's files written, in milliseconds.
The pictures and names here are made up: never a user's games, cards or logos."""
import ctypes
import io
import os
import random
import re
import sys
import unittest
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import test_menu  # noqa: E402
from native_video import Config, MenuInfo, load_renderer, snapshot, untile  # noqa: E402
from test_interface import Canvas, Status, reference_index  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU_H = (ROOT / "include/menu.h").read_text(encoding="utf-8")
NL = chr(10)
A, B, X, Y, UP, DOWN, LEFT, RIGHT, RB = 0x1000, 0x2000, 0x4000, 0x8000, 0x0001, 0x0002, 0x0004, 0x0008, 0x0200
LABEL = 40
GAMES_SECTION = 2
HIT_CARD = 2
SHELL_PAGE = 1


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def number_of(enum_start, name):
    body = MENU_H[MENU_H.index(enum_start):]
    names = re.findall(r"\bXO_[A-Z0-9_]+\b", re.sub(r"/\*.*?\*/", "", body[:body.index("};")], flags=re.S))
    return names.index(name)


SCREEN = lambda name: number_of("enum { XO_MENU_MAIN", name)
ACTION = lambda name: number_of("enum { XO_ACTION_NONE", name)


def png(image):
    out = io.BytesIO()
    image.save(out, format="PNG")
    return out.getvalue()


# ---- a logo's transparency, kernel/png.c ----
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TransparencyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.flag = ctypes.c_uint32.in_dll(cls.lib, "xo_png_transparency")

    def tearDown(self):
        self.flag.value = 0

    def decode(self, data, clear):
        self.flag.value = clear
        pixels = (ctypes.c_uint32 * (1 << 16))()
        work = (ctypes.c_ubyte * (1 << 20))()
        w, h = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_png_decode(data, len(data), pixels, 1 << 16, work, len(work), ctypes.byref(w), ctypes.byref(h))
        self.flag.value = 0
        self.assertEqual(code, 0)
        return list(pixels[:w.value * h.value])

    @staticmethod
    def picture(mode, seed, size=(23, 17)):
        r = random.Random(seed)
        image = Image.new("RGBA", size)
        image.putdata([(r.randrange(256), r.randrange(256), r.randrange(256),
                        r.choice((0, 255, r.randrange(256)))) for _ in range(size[0] * size[1])])
        return image.convert(mode) if mode != "RGBA" else image

    def test_an_alpha_channel_kept_in_the_top_byte(self):
        image = self.picture("RGBA", 1)
        got = self.decode(png(image), 1)
        want = [(255 - a) << 24 | r << 16 | g << 8 | b for r, g, b, a in image.getdata()]
        self.assertEqual(got, want)
        grey = self.picture("LA", 2)
        self.assertEqual(self.decode(png(grey), 1), [(255 - a) << 24 | v * 0x010101 for v, a in grey.getdata()])

    def test_a_palette_s_trns(self):
        image = Image.new("P", (16, 4))
        image.putpalette([c for i in range(16) for c in (i * 16, 255 - i * 16, i * 7)])
        image.putdata([i % 16 for i in range(64)])
        alphas = bytes([0, 255, 128, 10, 200])                 # Five entries: the others are opaque.
        image.info["transparency"] = alphas
        data = png(image)
        self.assertIn(b"tRNS", data)
        got = self.decode(data, 1)
        palette = image.getpalette()
        for i, word in enumerate(got):
            k = i % 16
            clear = 255 - alphas[k] if k < len(alphas) else 0
            self.assertEqual(word, clear << 24 | palette[3 * k] << 16 | palette[3 * k + 1] << 8 | palette[3 * k + 2], i)
        self.assertEqual(self.decode(data, 0), [w & 0xffffff for w in got])           # The pictures of before.

    def test_never_otherwise_and_the_pictures_of_before_unchanged(self):
        rgba = self.picture("RGBA", 3)
        before = [((r * a + 127) // 255) << 16 | ((g * a + 127) // 255) << 8 | (b * a + 127) // 255
                  for r, g, b, a in rgba.getdata()]
        self.assertEqual(self.decode(png(rgba), 0), before)                 # Over black, as always.
        rgb = self.picture("RGB", 4)
        self.assertEqual(self.decode(png(rgb), 1), [r << 16 | g << 8 | b for r, g, b in rgb.getdata()])
        image = Image.new("P", (4, 1))
        image.putpalette([10, 20, 30] * 4)
        with_trns = io.BytesIO()
        image.save(with_trns, format="PNG", transparency=bytes([0, 0, 0, 0]))
        self.decode(with_trns.getvalue(), 1)
        self.assertEqual(self.decode(png(image), 1), [0x0a141e] * 4)        # A tRNS seen before: forgotten.


# ---- a logo made the cards' size, kernel/games.c ----
def scaled_clear(points, width, height, out_w, out_h):
    out = []
    for y in range(out_h):
        y0, y1 = y * height // out_h, (y + 1) * height // out_h
        y1 = max(y1, y0 + 1)
        for x in range(out_w):
            x0, x1 = x * width // out_w, (x + 1) * width // out_w
            x1 = max(x1, x0 + 1)
            block = [points[sy * width + sx] for sy in range(y0, y1) for sx in range(x0, x1)]
            n, seen = len(block), sum(255 - (p >> 24) for p in block)
            if not seen:
                out.append(0xff000000)
                continue
            word = (255 - (seen + n // 2) // n) << 24
            for shift in (16, 8, 0):
                word |= (sum((p >> shift & 255) * (255 - (p >> 24)) for p in block) + seen // 2) // seen << shift
            out.append(word)
    return out


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ScaleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def scale(self, points, w, h, ow, oh, clear=True):
        src = (ctypes.c_uint32 * len(points))(*points)
        out = (ctypes.c_uint32 * (ow * oh))()
        call = self.lib.xo_games_scale_clear if clear else self.lib.xo_games_scale
        self.assertEqual(call(src, w, h, out, ow, oh), 1)
        return list(out)

    def test_each_colour_weighed_by_how_much_of_it_shows(self):
        r = random.Random(7)
        for w, h, ow, oh in ((40, 30, 13, 9), (9, 7, 27, 21), (64, 64, 64, 64), (100, 3, 7, 2)):
            points = [r.choice((0, 255, r.randrange(256))) << 24 | r.randrange(1 << 24) for _ in range(w * h)]
            self.assertEqual(self.scale(points, w, h, ow, oh), scaled_clear(points, w, h, ow, oh), (w, h, ow, oh))
        self.assertEqual(self.scale([0xff123456] * 16, 4, 4, 2, 2), [0xff000000] * 4)     # All clear: all clear.
        # Half white and opaque, half black and clear: white, half shown (not grey).
        self.assertEqual(self.scale([0x00ffffff, 0xff000000], 2, 1, 1, 1), [0x7fffffff])

    def test_an_opaque_picture_as_before(self):
        r = random.Random(8)
        points = [r.randrange(1 << 24) for _ in range(37 * 23)]
        self.assertEqual(self.scale(points, 37, 23, 11, 8), self.scale(points, 37, 23, 11, 8, clear=False))

    def test_what_is_refused(self):
        src, out = (ctypes.c_uint32 * 4)(), (ctypes.c_uint32 * 4)()
        for args in ((None, 2, 2, out, 2, 2), (src, 2, 2, None, 2, 2), (src, 0, 2, out, 2, 2), (src, 2, 2, out, 0, 2),
                     (src, 5000, 1, out, 1, 1), (src, 1, 1, out, 5000, 1), (src, 4096, 4096, out, 1, 1)):
            self.assertEqual(self.lib.xo_games_scale_clear(*args), 0, args[1:3] + args[4:])


# ---- a logo laid by the drawing, kernel/paint.c ----
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DrawingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def canvas(self, width=640, height=480):
        s, c = snapshot(width, height, width), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        buf = (ctypes.c_uint32 * (c.bytes // 4))()
        canvas = ctypes.create_string_buffer(4096)
        self.assertEqual(self.lib.xo_canvas_begin(canvas, ctypes.byref(c), buf), 0)
        return c, buf, canvas

    def test_clear_points_leave_what_is_there(self):
        r = random.Random(9)
        points = [r.choice((0, 255, 1, 254, r.randrange(256))) << 24 | r.randrange(1 << 24) for _ in range(30 * 20)]
        pic = (ctypes.c_uint32 * len(points))(*points)
        for alpha in (255, 128):
            c, buf, canvas = self.canvas()
            ground = [r.randrange(1 << 24) << 8 for _ in range(len(buf))]
            for i, v in enumerate(ground):
                buf[i] = v
            before = untile(c, buf)
            self.lib.xo_paint_picture(canvas, 7, 5, 30, 20, pic, alpha)
            rows = untile(c, buf)
            for y in range(c.height):
                for x in range(c.width):
                    old = before[y][x]
                    if not (7 <= x < 37 and 5 <= y < 25):
                        self.assertEqual(rows[y][x], old)
                        continue
                    p = points[(y - 5) * 30 + x - 7]
                    clear, rgb = p >> 24, p & 0xffffff
                    a = alpha if not clear else alpha * (255 - clear) // 255
                    want = old if clear == 255 else self.lib.xo_paint_blend(old, rgb, a) if a < 255 else (
                        (rgb & 255) << 24 | (rgb >> 8 & 255) << 16 | (rgb >> 16 & 255) << 8)
                    if rows[y][x] != want:
                        self.fail("alpha %d at (%d, %d): %08x, not %08x" % (alpha, x, y, rows[y][x], want))

    def test_the_same_from_the_kept_orders_band_by_band(self):
        r = random.Random(10)
        pic = (ctypes.c_uint32 * (40 * 40))(*[r.choice((0, 255, r.randrange(256))) << 24 | r.randrange(1 << 24)
                                              for _ in range(1600)])
        c, buf, canvas = self.canvas()
        for i in range(len(buf)):
            buf[i] = 0x33445500
        self.lib.xo_paint_picture(canvas, 100, 33, 40, 40, pic, 255)
        at_once = list(buf)
        for i in range(len(buf)):
            buf[i] = 0x33445500
        orders = ctypes.create_string_buffer(128 * 1024)
        self.lib.xo_paint_list_start(canvas, orders)
        self.lib.xo_paint_picture(canvas, 100, 33, 40, 40, pic, 255)
        self.lib.xo_paint_list_stop(canvas)
        band = ctypes.create_string_buffer(4096)
        for y0 in range(0, c.height, 32):
            self.lib.xo_canvas_band(band, canvas, y0, y0 + 32)
            self.lib.xo_paint_replay(band, orders)
        self.assertEqual(list(buf), at_once)


# ---- the menu: HomeBrew, the logos, the tiles ----
class Shelf:
    """Consoles: (label, text, maker, homebrew); the XenonOS games: (name, folder, label)."""

    CONSOLES = (("NES \xb7 357 jeux", "NES : 357 JEUX", "Nintendo", 0),
                ("Super Nintendo \xb7 554 jeux", "SUPER NINTENDO : 554 JEUX", "Nintendo", 0),
                ("Mega Drive \xb7 9 jeux", "MEGA DRIVE : 9 JEUX", "Sega", 0),
                ("Atari \xb7 2 jeux", "ATARI : 2 JEUX", "", 0),
                ("NES \xb7 3 jeux", "NES : 3 JEUX", "Nintendo", 1))
    GAMES = (("ORBITE.XOA", "HomeBrew/ORBITE", "Orbite"), ("ASTRO.XOA", "Astro", ""))

    def __init__(self, test, consoles=CONSOLES, games=GAMES):
        self.test, self.lib, self.kept = test, test.lib, []
        rows = consoles
        labels = b"".join(r[0].encode("latin-1").ljust(LABEL, b"\0") for r in rows)
        texts = b"".join(r[1].encode().ljust(LABEL, b"\0") for r in rows)
        makers = b"".join(r[2].encode().ljust(LABEL, b"\0") for r in rows)
        brew = bytes(r[3] for r in rows)
        names = b"".join(g[0].encode().ljust(16, b"\0") for g in games)
        folders = b"".join(g[1].encode().ljust(32, b"\0") for g in games)
        own = b"".join(g[2].encode("latin-1").ljust(24, b"\0") for g in games)
        self.kept += [labels, texts, makers, brew, names, folders, own]
        self.lib.xo_menu_set_consoles(labels, texts, len(rows))
        self.lib.xo_menu_set_console_places(makers, brew, len(rows))
        self.lib.xo_menu_set_favorites(0)
        self.lib.xo_menu_set_games(names, folders, own, None, len(games))
        # 15 December 2026: the menu keeps the logos' places without copying them; they are taken back when the
        # test ends, before Python gives their memory back (tests/test_v1630.py, bare_menu: the faces of another
        # module of the same process read them, now and then, in memory that was no longer there).
        if hasattr(test, "addCleanup"):
            test.addCleanup(self.lib.xo_menu_set_homebrew_logo, None, 0)
            test.addCleanup(self.lib.xo_menu_set_logos, None, None, None, None, 0)

    def logo(self, w, h, word):
        points = (ctypes.c_uint32 * (w * h))(*([word] * (w * h)))
        self.kept.append(points)
        return points, w | h << 16

    def logos(self, consoles, makers, homebrew=None):
        """{console: (w, h, word)}, the same for its platform's; HomeBrew's."""
        n = len(self.CONSOLES)
        console_points, console_sizes = (ctypes.c_void_p * n)(), (ctypes.c_uint32 * n)()
        maker_points, maker_sizes = (ctypes.c_void_p * n)(), (ctypes.c_uint32 * n)()
        for table, points, sizes in ((consoles, console_points, console_sizes), (makers, maker_points, maker_sizes)):
            for c, (w, h, word) in table.items():
                p, size = self.logo(w, h, word)
                points[c], sizes[c] = ctypes.cast(p, ctypes.c_void_p), size
        self.kept += [console_points, console_sizes, maker_points, maker_sizes]
        self.lib.xo_menu_set_logos(console_points, console_sizes, maker_points, maker_sizes, n)
        if homebrew:
            p, size = self.logo(*homebrew)
            self.lib.xo_menu_set_homebrew_logo(p, size)
        else:
            self.lib.xo_menu_set_homebrew_logo(None, 0)


def address(points):
    return ctypes.cast(points, ctypes.c_void_p).value


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)

    def setUp(self):
        test_menu.MenuTests.setUp(self)

    lines = test_menu.MenuTests.lines
    press = test_menu.MenuTests.press

    def to_games(self):
        self.press(RB)
        self.press(RB)
        self.assertEqual(self.lib.xo_menu_section(), GAMES_SECTION)

    def rows(self):
        return [l[2:] for l in self.lines() if l.startswith(("> ", "  "))]

    def entry_logo(self, entry, section=GAMES_SECTION):
        w, h = ctypes.c_uint32(9), ctypes.c_uint32(9)
        p = self.lib.xo_menu_entry_logo(section, entry, ctypes.byref(w), ctypes.byref(h))
        return p, w.value, h.value

    def page_logo(self, tile):
        w, h = ctypes.c_uint32(9), ctypes.c_uint32(9)
        p = self.lib.xo_menu_page_logo(tile, ctypes.byref(w), ctypes.byref(h))
        return p, w.value, h.value

    def page(self):
        return [(self.lib.xo_menu_page_label(t).decode("latin-1"), self.lib.xo_menu_page_detail(t).decode("latin-1"))
                for t in range(self.lib.xo_menu_page_count())]

    def test_homebrew_beside_nintendo_its_games_first(self):
        Shelf(self)
        self.to_games()
        self.assertEqual(self.rows(), ["NINTENDO : 2 CONSOLES", "SEGA : 1 CONSOLE", "ATARI : 2 JEUX",
                                       "HOMEBREW : 2 JEUX, 1 CONSOLE", "TOUS LES FICHIERS DE LA CLE"])
        self.assertEqual(self.lib.xo_menu_entry_detail(GAMES_SECTION, 3), b"2 jeux, 1 console")
        for _ in range(3):
            self.press(DOWN)
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_PLATFORM"))
        self.assertEqual(self.lib.xo_menu_page_heading(), b"HomeBrew")
        # The games first, by their own name, or their folder's alone ("HomeBrew/" is where it lies, not its name).
        self.assertEqual(self.rows(), ["JOUER A ORBITE", "JOUER A ASTRO", "NINTENDO : 1 CONSOLE"])
        self.assertEqual(self.page(), [("Orbite", "Jeu XenonOS"), ("Astro", "Jeu XenonOS"), ("Nintendo", "1 console")])
        self.assertEqual(self.press(A), ACTION("XO_ACTION_GAME"))
        self.assertEqual(self.lib.xo_menu_game(), b"ORBITE.XOA")
        self.assertEqual(self.lib.xo_menu_game_folder(), b"HomeBrew/ORBITE")

    def test_homebrew_with_games_alone_or_consoles_alone(self):
        Shelf(self, consoles=Shelf.CONSOLES[:4], games=Shelf.GAMES[:1])
        self.to_games()
        self.assertEqual(self.rows()[3], "HOMEBREW : 1 JEU")
        Shelf(self, games=())
        self.assertEqual(self.rows()[3], "HOMEBREW : 1 CONSOLE")
        Shelf(self, consoles=Shelf.CONSOLES[:4], games=())
        self.assertEqual(self.rows(), ["NINTENDO : 2 CONSOLES", "SEGA : 1 CONSOLE", "ATARI : 2 JEUX",
                                       "TOUS LES FICHIERS DE LA CLE"])                 # Nothing: no card.

    def test_a_platform_s_page_in_tiles(self):
        Shelf(self)
        self.to_games()
        self.assertEqual(self.lib.xo_menu_page_count(), 0)                  # Not on its page: no tiles.
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lib.xo_menu_page_heading(), b"Nintendo")
        self.assertEqual(self.page(), [("NES", "357 jeux"), ("Super Nintendo", "554 jeux")])   # Its name, its number under it.
        self.assertEqual(self.lib.xo_menu_page_row(), 0)
        self.press(RIGHT)
        self.assertEqual(self.lib.xo_menu_page_row(), 1)
        self.press(LEFT)
        self.assertEqual(self.lib.xo_menu_page_row(), 0)
        self.press(DOWN)
        self.assertEqual(self.lib.xo_menu_page_row(), 1)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 1)

    def test_the_logos_on_the_cards_and_the_tiles(self):
        shelf = Shelf(self)
        shelf.logos({0: (40, 20, 0x00112233), 3: (16, 16, 0x00445566)}, {0: (60, 30, 0x00778899), 4: (8, 8, 0x00aabbcc)},
                    homebrew=(30, 12, 0x00ddeeff))
        self.to_games()
        nintendo = self.entry_logo(0)                                       # Its platform's logo (kernel/main.c: each console's the same).
        self.assertEqual(nintendo[1:], (60, 30))
        self.assertEqual(ctypes.c_uint32.from_address(nintendo[0]).value, 0x00778899)
        self.assertEqual(self.entry_logo(1), (None, 0, 0))                   # Sega: none.
        atari = self.entry_logo(2)                                          # A console on its own card: its own.
        self.assertEqual((atari[1:], ctypes.c_uint32.from_address(atari[0]).value), ((16, 16), 0x00445566))
        brew = self.entry_logo(3)
        self.assertEqual((brew[1:], ctypes.c_uint32.from_address(brew[0]).value), ((30, 12), 0x00ddeeff))
        self.assertEqual(self.entry_logo(4), (None, 0, 0))                   # All the key's files.
        self.assertEqual(self.entry_logo(0, section=1), (None, 0, 0))        # Another section.
        self.press(A)
        nes = self.page_logo(0)
        self.assertEqual((nes[1:], ctypes.c_uint32.from_address(nes[0]).value), ((40, 20), 0x00112233))
        self.assertEqual(self.page_logo(1), (None, 0, 0))
        self.assertEqual(self.page_logo(2), (None, 0, 0))                    # No such tile.
        self.press(B)
        self.press(DOWN)
        self.press(DOWN)
        self.press(DOWN)
        self.press(A)                                                       # HomeBrew's page.
        self.assertEqual(self.page_logo(0), (None, 0, 0))                    # A game: none.
        nintendo = self.page_logo(2)
        self.assertEqual((nintendo[1:], ctypes.c_uint32.from_address(nintendo[0]).value), ((8, 8), 0x00aabbcc))
        shelf.logos({}, {})
        self.assertEqual(self.page_logo(2), (None, 0, 0))                    # Another key: gone.

    def test_a_logo_without_a_size_is_none(self):
        shelf = Shelf(self)
        points, _ = shelf.logo(4, 4, 0x00010203)
        sizes = (ctypes.c_uint32 * 5)(0, 4, 4 << 16, 0, 0)
        table = (ctypes.c_void_p * 5)(*([ctypes.cast(points, ctypes.c_void_p)] * 5))
        shelf.kept += [sizes, table]
        self.lib.xo_menu_set_logos(table, sizes, table, sizes, 5)
        self.to_games()
        self.assertEqual(self.entry_logo(0), (None, 0, 0))                   # Nintendo: console 0's platform.
        self.assertEqual(self.entry_logo(2), (None, 0, 0))
        self.lib.xo_menu_set_logos(None, None, None, None, 5)
        self.assertEqual(self.entry_logo(0), (None, 0, 0))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ShellTests(unittest.TestCase):
    """kernel/shell.c: a platform's page drawn in tiles, as test_v1140's HitTests draw the sections."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.k = Canvas(self.lib, 1280, 720)
        self.text_config = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        self.text = (ctypes.c_uint32 * (self.text_config.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(self.text_config), self.text, self.text_config.bytes,
                                                  0x00102030), 0)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, self.k.c)))
        self.lib.xo_shell_reset()
        self.status = Status(b"21:30", b"V1.33.0", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0)

    lines = test_menu.MenuTests.lines
    press = test_menu.MenuTests.press

    def face(self):
        for now in (5000, 65000):                                       # Then faded in, the chosen one grown.
            ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
            self.lib.xo_shell_face(self.k.canvas, now, SHELL_PAGE, ctypes.byref(self.status), 0)

    def hits(self):
        found = {}
        for y in range(0, 720, 4):
            for x in range(0, 1280, 4):
                kind, index, chosen = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
                if self.lib.xo_shell_hit(x, y, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen)) \
                        and kind.value == HIT_CARD:
                    box = found.setdefault(index.value, [x, y, x, y, chosen.value])
                    box[2], box[3] = max(box[2], x), max(box[3], y)
        return found

    @staticmethod
    def word(rgb):
        return (rgb & 255) << 24 | (rgb >> 8 & 255) << 16 | (rgb >> 16 & 255) << 8

    def test_the_tiles_their_places_and_the_logo(self):
        shelf = Shelf(self)
        shelf.logos({0: (50, 30, 0x0013579b)}, {})
        self.press(RB)
        self.press(RB)
        self.press(A)                                                       # Nintendo's page.
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_PLATFORM"))
        self.face()
        tiles = self.hits()
        self.assertEqual(sorted(tiles), [0, 1])
        self.assertEqual({t[4] for t in tiles.values()}, {0})              # The chosen one: the first.
        (ax0, ay0, ax1, ay1, _), (bx0, by0, bx1, by1, _) = tiles[0], tiles[1]
        self.assertLess(ax1, bx0)                                           # Side by side, one row.
        self.assertEqual((ay0, ay1), (by0, by1))
        self.assertGreaterEqual(ax1 - ax0, 190)                            # 196 points of 720 each.
        pitch = self.k.c.pitch
        logo = [(x, y) for y in range(720) for x in range(1280) if self.k.buf[reference_index(x, y, pitch)] == self.word(0x13579b)]
        self.assertEqual(len(logo), 50 * 30)                                # The logo whole, once.
        xs, ys = {x for x, _ in logo}, {y for _, y in logo}
        self.assertTrue(ax0 <= min(xs) and max(xs) <= ax1 + 4 and ay0 <= min(ys) and max(ys) <= ay1 + 4)
        self.assertEqual(max(xs) - min(xs) + 1, 50)
        self.press(RIGHT)
        self.face()
        self.assertEqual({t[4] for t in self.hits().values()}, {1})


# ---- by the form, kernel/main.c ----
class FormTests(unittest.TestCase):
    def test_a_logo_only_read_its_transparency_then_the_decoders_as_before(self):
        body = function(MAIN, "static const u32 *logo_for(struct xo_fat *fs, u32 folder, u32 *size) {")
        self.assertIn('file_in(fs, folder, "logo.png", &cluster, &bytes) || !bytes || bytes > LOGO_FILE_MOST) return 0;', body)
        self.assertLess(body.index("game_picture_settle();"), body.index("xo_png_decode("))
        self.assertIn("    xo_png_transparency = 1;\n    ok = ok && !xo_png_decode(file, bytes, points, LOGO_POINTS, work, "
                      "work_bytes, &w, &h);\n    xo_png_transparency = 0;\n", body)
        self.assertIn("xo_games_scale_clear(points, w, h, kept, ow, oh)", body)
        self.assertIn("xo_heap_give(area);", body)
        for never in ("xo_disk_key_", "xo_fatw_", "xo_netlog_line", "fat_write"):
            self.assertNotIn(never, body)
        self.assertEqual(MAIN.count("xo_png_transparency = 1;"), 1)
        self.assertIn("if (logos.generation != generation) {", body)          # Another key: the logos go.

    def test_homebrew_s_games_looked_for_in_its_folder(self):
        scan = function(MAIN, "static void games_scan(void) {")
        self.assertIn('u32 brew_there = fs && xo_app_folder_in(fs, games, "HOMEBREW", &brew);', scan)
        self.assertIn('const char *before = side ? "HomeBrew/" : "";', scan)
        self.assertIn("if (!length || shift + length + 1u > XO_MENU_GAME_FOLDER) continue;", scan)
        files = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
        opened = function(files, "u32 xo_files_open_game(const char *folder, const char *name) {")
        self.assertIn("enter_named(XO_GAMES_FOLDER) && enter_path(folder)", opened)

    def test_a_favourite_s_card_from_its_own_console(self):
        cards = function(MAIN, "static void favorite_cards(u32 row) {")
        self.assertIn("if (c >= shelf.consoles || shelf.xml_console == c + 1u) return;", cards)
        self.assertIn('file_in(fs, shelf.console[c].cluster, "gamelist.xml", &cluster, &size)', cards)
        self.assertIn("xo_cards_match(shelf.xml, size, shelf.cards, shelf.cards_count, shelf.games + first, last - first + 1u);",
                      cards)
        self.assertLess(cards.index("game_picture_new_list();"), cards.index("xo_heap_give(shelf.xml)"))
        card = function(MAIN, "static void game_card(void) {")
        self.assertLess(card.index("favorite_cards(row);"), card.index("const struct xo_card *card ="))
        picture = function(MAIN, "static u32 game_picture_file(struct xo_fat *fs, u32 row) {")
        self.assertIn("if (shelf.favorites && shelf.xml_console != shelf_console(row) + 1u) return 0;", picture)
        self.assertIn("folder = shelf.console[shelf_console(row)].cluster;", picture)
        opened = function(MAIN, "static void shelf_from(const struct xo_favorite *list, u32 count, const char *heading) {")   # V1.54.0.
        self.assertLess(opened.index("for (u32 c = 0; c < shelf.consoles; ++c)"), opened.index("for (u32 k = 0; list && k < count"))

    def test_the_time_of_a_game_s_files_in_milliseconds(self):
        store = function(MAIN, "static u32 api_game_store(u32 kind, u32 data, u32 bytes) {")
        self.assertIn("timebase_low()", store)
        self.assertNotIn("loop.uptime_ms", store)

    def test_the_journal_names_nothing(self):
        for name in ("static void consoles_scan(void) {", "static void favorite_cards(u32 row) {", "static void games_scan(void) {"):
            body = function(MAIN, name)
            for line in re.findall(r"xo_netlog_line\([^;]*;|put\(line[^;]*;", body):
                for word in ("file", "label", "place", "name", "folder", "logo"):
                    self.assertNotIn(word, line, (name, line))


if __name__ == "__main__":
    unittest.main()
