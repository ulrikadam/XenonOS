"""V1.27.0 (the user's "revoir l'affichage des rom ce n'est pas beau et pas de photo du jeux", then "la fenetre
de fermeture d'une app ne me plait pas ils faudrais plustot une fenetre style popup avec souhaiter vous vraiment
quiter cette application, jeux"), against the kernel's own code built for the PC:

- a card's picture: its path through the console's folders (kernel/games.c), any file staying inside itself;
- the picture's size in its room, and the picture made that size: each point the average of those it covers,
  against a model written here;
- the picture laid by the drawing (kernel/paint.c), at once and from the kept orders, band by band, cut by the
  image's edges, laid over what is there when it fades in;
- the menu: the console's name on its card and its number of games under it; the chosen game's picture and
  lines only while that game is the one chosen, beside the list and on the card;
- by the form, kernel/main.c: the picture read only once the cursor rests, decoded by a helper that touches only
  its own memory, never given back while that helper works, dropped when another row or console is wanted; the
  question before a program is stopped; a program that ended as it should goes straight back where it was.
The pictures here are made up: never a user's games or cards."""
import ctypes
import os
from pathlib import Path
import random
import re
import unittest

from native_video import Config, MenuInfo, PadState, load_renderer, screen_text, snapshot, untile
from test_v1260 import Card, Game, IMAGE

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)
NAME = 64
A, B, DOWN, RB = 0x1000, 0x2000, 0x0002, 0x0200
WAITING, SHOWN, MISSING = 1, 2, 3
VIEW_LIST, VIEW_TEXT = 1, 2


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def scaled(points, width, height, out_w, out_h):
    """The model: each point the rounded average of the points it covers, the nearest one at least."""
    out = []
    for y in range(out_h):
        y0, y1 = y * height // out_h, (y + 1) * height // out_h
        y1 = max(y1, y0 + 1)
        for x in range(out_w):
            x0, x1 = x * width // out_w, (x + 1) * width // out_w
            x1 = max(x1, x0 + 1)
            block = [points[sy * width + sx] for sy in range(y0, y1) for sx in range(x0, x1)]
            n = len(block)
            word = 0
            for shift in (16, 8, 0):
                word |= (sum(p >> shift & 255 for p in block) + n // 2) // n << shift
            out.append(word)
    return out


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PictureFileTests(unittest.TestCase):
    """kernel/games.c: where a card's picture lies, as the key names it."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def parts(self, image, most=4, raw=None):
        xml = raw if raw is not None else ("<gameList><game><path>./Jeu.nes</path><image>%s</image></game></gameList>" % image).encode("utf-8")
        buf = ctypes.create_string_buffer(xml, len(xml))
        cards = (Card * 4)()
        count = self.lib.xo_cards_index(buf, len(xml), cards, 4)
        out = ctypes.create_string_buffer(b"\xa5" * (NAME * 5), NAME * 5)
        n = self.lib.xo_cards_image(buf, len(xml), ctypes.byref(cards[0]) if count else None, out, most)
        self.assertEqual(out.raw[NAME * most:], b"\xa5" * (NAME * (5 - most)))                    # Never past its room.
        got = []
        for i in range(n):
            piece = out.raw[i * NAME:(i + 1) * NAME]
            self.assertIn(b"\0", piece)
            got.append(piece[:piece.index(b"\0")].decode("latin-1"))
        return got

    def test_its_folders_and_its_file(self):
        self.assertEqual(self.parts("./images/Premier Jeu (Europe).png"), ["images", "Premier Jeu (Europe).png"])
        self.assertEqual(self.parts("images\\Jeu.PNG"), ["images", "Jeu.PNG"])
        self.assertEqual(self.parts(".//images/./sous/Jeu.jpg"), ["images", "sous", "Jeu.jpg"])
        self.assertEqual(self.parts("Jeu.png"), ["Jeu.png"])
        self.assertEqual(self.parts("./images/Deuxième &amp; été.png"), ["images", "Deuxi?me & ?t?.png"])   # As the key names it.
        long_name = "Un nom de jeu tres long (Europe) (En,Fr,De,Es,It) (Rev 1) (Virtual Console).png"
        self.assertEqual(self.parts("./images/" + long_name), ["images", long_name[:63]])

    def test_what_is_refused(self):
        self.assertEqual(self.parts("../images/Jeu.png"), [])                  # Never above the console's folder.
        self.assertEqual(self.parts("./images/../../Jeu.png"), [])
        self.assertEqual(self.parts("./a/b/c/d/Jeu.png"), [])                  # Five pieces: more than four.
        self.assertEqual(self.parts("./a/b/Jeu.png", most=2), [])
        self.assertEqual(self.parts(""), [])
        self.assertEqual(self.parts("./"), [])
        raw = b"<gameList><game><path>./Jeu.nes</path><image/></game></gameList>"
        self.assertEqual(self.parts(None, raw=raw), [])

    def test_any_file_stays_inside_itself(self):
        r = random.Random(1270)
        base = "<gameList><game><path>./Jeu.nes</path><image>./images/Un jeu (Europe).png</image></game></gameList>".encode()
        for trial in range(1500):
            data = bytearray(base)
            for _ in range(r.randrange(1, 8)):
                kind = r.randrange(3)
                if kind == 0 and data: data[r.randrange(len(data))] = r.randrange(256)
                elif kind == 1: data[r.randrange(len(data) + 1):0] = r.choice([b"/", b"\\", b"..", b"&#", b"\xf0\x9f", b"./" * 40, b"x" * 300])
                elif data: del data[r.randrange(len(data)):]
            self.parts(None, most=r.choice([1, 2, 4]), raw=bytes(data))
        # A card that says more than the file holds.
        card = Card()
        card.at[IMAGE], card.length[IMAGE] = 10, 0xfffffff0
        buf = ctypes.create_string_buffer(b"x" * 32, 32)
        out = ctypes.create_string_buffer(NAME * 4)
        self.assertEqual(self.lib.xo_cards_image(buf, 32, ctypes.byref(card), out, 4), 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ScaleTests(unittest.TestCase):
    """kernel/games.c: the picture's size in its room, and the picture made that size."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def fit(self, w, h, rw, rh):
        ow, oh = ctypes.c_uint32(7), ctypes.c_uint32(7)
        self.lib.xo_games_fit(w, h, rw, rh, ctypes.byref(ow), ctypes.byref(oh))
        return ow.value, oh.value

    def test_its_size_in_its_room(self):
        for args, size in (((800, 600, 452, 320), (426, 320)), ((800, 600, 678, 480), (640, 480)),
                           ((640, 480, 452, 339), (452, 339)), ((256, 224, 452, 320), (256, 224)),     # One time.
                           ((128, 112, 452, 320), (384, 336) if 336 <= 320 else (256, 224)),           # Two fit: 256 x 224.
                           ((100, 80, 452, 320), (400, 320)), ((300, 1200, 452, 320), (80, 320)),
                           ((5000, 10, 452, 320), (452, 1)), ((10, 5000, 452, 320), (1, 320)),
                           ((0, 600, 452, 320), (0, 0)), ((800, 600, 0, 320), (0, 0)), ((9000, 600, 452, 320), (0, 0))):
            self.assertEqual(self.fit(*args), size, args)
        for _ in range(500):                                   # Never more than its room, its proportions kept.
            r = random.Random(_)
            w, h, rw, rh = r.randrange(1, 3000), r.randrange(1, 3000), r.randrange(1, 900), r.randrange(1, 900)
            ow, oh = self.fit(w, h, rw, rh)
            self.assertTrue(1 <= ow <= rw and 1 <= oh <= rh, (w, h, rw, rh, ow, oh))
            if w > rw or h > rh:
                self.assertTrue(ow == rw or oh == rh, (w, h, rw, rh, ow, oh))

    def scale(self, points, w, h, ow, oh):
        src = (ctypes.c_uint32 * max(1, len(points)))(*points)
        out = (ctypes.c_uint32 * (ow * oh + 4))()
        for i in range(ow * oh, ow * oh + 4):
            out[i] = 0xdeadbeef
        done = self.lib.xo_games_scale(src, w, h, out, ow, oh)
        self.assertEqual(list(out[ow * oh:]), [0xdeadbeef] * 4)                  # Nothing past it.
        return done, list(out[:ow * oh])

    def test_each_point_the_average_of_those_it_covers(self):
        r = random.Random(7)
        for w, h, ow, oh in ((800, 600, 426, 320), (64, 48, 64, 48), (7, 5, 3, 2), (3, 2, 7, 5), (256, 224, 512, 448),
                             (33, 17, 32, 16), (1, 1, 5, 5), (5, 5, 1, 1)):
            points = [r.randrange(1 << 24) | (r.randrange(256) << 24) for _ in range(w * h)]   # The top byte is not the colour.
            done, got = self.scale(points, w, h, ow, oh)
            self.assertEqual(done, 1)
            self.assertEqual(got, scaled([p & 0xffffff for p in points], w, h, ow, oh), (w, h, ow, oh))

    def test_what_is_refused(self):
        for w, h, ow, oh in ((0, 5, 2, 2), (5, 0, 2, 2), (5, 5, 0, 2), (5, 5, 2, 0), (5000, 1, 2, 2), (1, 5000, 2, 2),
                             (5, 5, 5000, 1), (2100, 2100, 2, 2)):
            done, got = self.scale([0] * 4, w, h, ow, oh) if w * h <= 4 else (None, None)
            if done is None:
                out = (ctypes.c_uint32 * 8)()
                done = self.lib.xo_games_scale((ctypes.c_uint32 * 4)(), w, h, out, ow, oh)
            self.assertEqual(done, 0, (w, h, ow, oh))
        self.assertEqual(self.lib.xo_games_scale(None, 2, 2, (ctypes.c_uint32 * 4)(), 2, 2), 0)
        self.assertEqual(self.lib.xo_games_scale((ctypes.c_uint32 * 4)(), 2, 2, None, 2, 2), 0)


class Canvas(ctypes.Structure):
    pass


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DrawingTests(unittest.TestCase):
    """kernel/paint.c: a picture laid at once, and from the kept orders band by band."""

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

    def picture(self, w, h, seed):
        r = random.Random(seed)
        return (ctypes.c_uint32 * (w * h))(*[r.randrange(1 << 24) for _ in range(w * h)])

    @staticmethod
    def word(rgb):
        return (rgb & 255) << 24 | (rgb >> 8 & 255) << 16 | (rgb >> 16 & 255) << 8

    def test_laid_at_its_own_size_and_cut_by_the_edges(self):
        c, buf, canvas = self.canvas()
        pic = self.picture(40, 30, 1)
        for x, y in ((10, 20), (-15, -7), (620, 470)):
            for i in range(len(buf)):
                buf[i] = 0x11223300
            self.lib.xo_paint_picture(canvas, x, y, 40, 30, pic, 255)
            rows = untile(c, buf)
            for py in range(max(0, y - 3), min(c.height, y + 33)):
                for px in range(max(0, x - 3), min(c.width, x + 43)):
                    inside = x <= px < x + 40 and y <= py < y + 30
                    want = self.word(pic[(py - y) * 40 + px - x]) if inside else 0x11223300
                    if rows[py][px] != want:
                        self.fail("(%d, %d) at (%d, %d): %08x, not %08x" % (x, y, px, py, rows[py][px], want))

    def test_the_same_from_the_kept_orders_band_by_band(self):
        c, buf, canvas = self.canvas()
        pic = self.picture(64, 50, 2)
        self.lib.xo_paint_picture(canvas, 100, 33, 64, 50, pic, 255)
        at_once = list(buf)
        for i in range(len(buf)):
            buf[i] = 0
        orders = ctypes.create_string_buffer(128 * 1024)
        self.lib.xo_paint_list_start(canvas, orders)
        self.lib.xo_paint_picture(canvas, 100, 33, 64, 50, pic, 255)
        self.lib.xo_paint_list_stop(canvas)
        self.assertEqual(list(buf), [0] * len(buf))                       # Kept, not drawn.
        band = ctypes.create_string_buffer(4096)
        for y0 in range(0, c.height, 32):
            self.lib.xo_canvas_band(band, canvas, y0, y0 + 32)
            self.lib.xo_paint_replay(band, orders)
        self.assertEqual(list(buf), at_once)

    def test_laid_over_what_is_there_while_it_fades_in(self):
        c, buf, canvas = self.canvas()
        pic = (ctypes.c_uint32 * 4)(0xffffff, 0x000000, 0x804020, 0x0000ff)
        for i in range(len(buf)):
            buf[i] = 0
        self.lib.xo_paint_picture(canvas, 0, 0, 4, 1, pic, 128)
        row = untile(c, buf)[0]
        self.assertTrue(0x7c000000 <= row[0] & 0xff000000 <= 0x84000000)       # Half of white over black.
        self.assertEqual(row[1], 0)
        self.assertEqual(row[4:8], [0] * 4)
        for args in ((0, 0, 0, 4, pic, 255), (0, 0, 4, 0, pic, 255), (0, 0, 4, 4, None, 255), (0, 0, 4, 4, pic, 0),
                     (0, 0, 5000, 1, pic, 255)):
            before = list(buf)
            self.lib.xo_paint_picture(canvas, *args)
            self.assertEqual(list(buf), before, args)                      # Nothing drawn.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(unittest.TestCase):
    """kernel/menu.c and kernel/view.c: the cards of the consoles, a game's picture and lines."""

    @classmethod
    def setUpClass(cls):
        import test_menu
        test_menu.MenuTests.setUpClass.__func__(cls)
        cls.view = load_renderer().xo_view_now

    def setUp(self):
        import test_menu
        test_menu.MenuTests.setUp(self)
        self.kept = []

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def described(self):
        """The view: its kind, its lines, and its picture (state, size, points)."""
        from test_interface import View
        address = self.lib.xo_view_now()
        self.assertTrue(address)
        view = View.from_address(address)
        tail = ctypes.sizeof(View)
        tail += (-tail) % 8                                       # The pointer's place.
        pointer = ctypes.c_void_p.from_address(address + tail).value
        width, height, state = (ctypes.c_uint32 * 3).from_address(address + tail + 8)
        lines = [view.line[i].text.decode("latin-1") for i in range(view.lines)]
        return view.kind, lines, state, width, height, pointer

    def consoles(self, *labels):
        data = b"".join(l.encode("latin-1").ljust(40, b"\0") for l in labels)
        texts = b"".join(l.split(" \xb7")[0].upper().encode("latin-1").ljust(40, b"\0") for l in labels)
        self.lib.xo_menu_set_consoles(data, texts, len(labels))

    def test_a_consoles_name_and_its_games_under_it(self):
        self.consoles("Super Nintendo \xb7 554 jeux", "NES \xb7 1 jeu", "Sans nombre", "Deux points \xb7", "X\xb7Y \xb7 3 jeux")
        for entry, label, detail in ((0, "Super Nintendo", "554 jeux"), (1, "NES", "1 jeu"), (2, "Sans nombre", None),
                                     (3, "Deux points", None), (4, "X\xb7Y", "3 jeux")):
            self.assertEqual(self.lib.xo_menu_entry_label(2, entry).decode("latin-1"), label)
            got = self.lib.xo_menu_entry_detail(2, entry)
            self.assertEqual(got.decode("latin-1") if got else None, detail)

    def game_list(self, count=40, first=3):
        games = (Game * count)()
        for i in range(count):
            games[i].label = ("Jeu %02d" % i).encode()
        self.kept.append(games)
        self.lib.xo_menu_game_list(b"NES", ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p),
                                   ctypes.sizeof(Game), count, first)

    def test_the_chosen_games_picture_and_lines_only(self):
        self.game_list()
        kind, lines, state, *_ = self.described()
        self.assertEqual((kind, lines, state), (VIEW_LIST, [], WAITING))          # Nothing given yet: waited for.
        points = (ctypes.c_uint32 * (426 * 320))()
        self.kept.append(points)
        side = b"".join(t.encode("latin-1").ljust(64, b"\0") for t in ("1987 \xb7 Plateforme", "2 joueurs \xb7 Un studio", "x", "y"))
        self.lib.xo_menu_game_picture(3, points, 426, 320, SHOWN)
        self.lib.xo_menu_game_side(3, side, 4)                                    # Three at most.
        kind, lines, state, width, height, pointer = self.described()
        self.assertEqual((lines, state, width, height, pointer), (["1987 \xb7 Plateforme", "2 joueurs \xb7 Un studio", "x"], SHOWN,
                                                                  426, 320, ctypes.addressof(points)))
        text = screen_text(self.lib)
        self.press(DOWN)                                                          # Another game: waited for.
        kind, lines, state, width, height, pointer = self.described()
        self.assertEqual((lines, state, width, height, pointer), ([], WAITING, 0, 0, None))
        self.lib.xo_menu_game_picture(3, points, 426, 320, SHOWN)                 # Late: for the row before.
        self.assertEqual(self.described()[2], WAITING)
        self.lib.xo_menu_game_picture(4, None, 0, 0, MISSING)
        self.assertEqual(self.described()[2], MISSING)
        self.lib.xo_menu_game_picture(4, None, 0, 0, SHOWN)                       # Shown, but nothing to show.
        self.assertEqual(self.described()[2], MISSING)
        self.press(0x0001)                                                        # Back up: the row before's again.
        self.lib.xo_menu_game_picture(3, points, 426, 320, SHOWN)
        self.assertEqual(self.described()[2], SHOWN)
        self.assertEqual(screen_text(self.lib), text)                             # The text screen is the same.
        lines4 = b"".join(t.encode("latin-1").ljust(64, b"\0") for t in ("Genre : Plateforme", "", "Un r\xe9sum\xe9."))
        self.kept.append(lines4)
        self.lib.xo_menu_game_card(b"Jeu 03", b"NES", lines4, 3)                  # Its card: the same picture.
        kind, lines, state, width, height, pointer = self.described()
        self.assertEqual((kind, state, pointer), (VIEW_TEXT, SHOWN, ctypes.addressof(points)))
        self.lib.xo_menu_game_picture(0xffffffff, None, 0, 0, 0)                  # Forgotten (memory given back).
        self.assertEqual(self.described()[2], WAITING)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ListingTests(unittest.TestCase):
    """V1.27.1 (the user's "elle s'affiche mais pas rapide"), kernel/fat.c: a folder listed piece by piece goes on
    from where the last piece stopped, and gives exactly what one listing gives, whatever is asked between."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def mount(self, tree):
        from fat_image import FatImage
        from native_video import SECTOR_HOOK
        image = FatImage(tree, clusters=8192)
        self.reads = 0

        def read(lba, out):
            self.reads += 1
            ctypes.memmove(out, image.read(lba), 512)
            return 0
        self.hook = SECTOR_HOOK(read)
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.assertEqual(self.lib.xo_fat_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p)), 0)

    def folder(self, parent, name):
        cluster = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_app_folder_in(self.fs, parent, name.encode(), ctypes.byref(cluster)), 1)
        return cluster.value

    def listing(self, folder, skip, most):
        from native_video import FatEntry
        out = (FatEntry * max(most, 1))()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_fat_list(self.fs, folder, skip, out, most, ctypes.byref(count), ctypes.byref(more)), 0)
        return [(e.name.decode("latin-1"), e.directory, e.size, e.cluster) for e in out[:count.value]], more.value

    def test_piece_by_piece_as_at_once_and_far_fewer_reads(self):
        long_names = {("Un jeu au nom bien long num\xe9ro %03d (Europe) (En,Fr,De).png" % i): bytes([i % 256]) * (i % 7 + 1)
                      for i in range(376)}
        long_names.update({"COURT%03d.PNG" % i: b"c" for i in range(30)})
        self.mount({"images": long_names, "autre": {"a%02d.txt" % i: b"x" for i in range(40)}})
        images, other = self.folder(0, "IMAGES"), self.folder(0, "AUTRE")
        whole, more = self.listing(images, 0, 1000)
        self.assertEqual((len(whole), more), (406, 0))
        before = self.reads
        pieces, skip = [], 0
        while True:
            got, more = self.listing(images, skip, 16)
            pieces += got
            skip += len(got)
            if not more:
                break
        self.assertEqual(pieces, whole)
        piecewise = self.reads - before
        # Each sector of the folder once, or nearly: before V1.27.1, the first ones again for each piece.
        folder_sectors = (sum(32 * (1 + (len(n) + 12) // 13) for n in long_names) + 511) // 512
        self.assertLess(piecewise, folder_sectors * 2, (piecewise, folder_sectors))
        r = random.Random(1271)
        for trial in range(300):                        # Whatever is asked between, the same answers.
            skip, most = r.randrange(420), r.choice([1, 2, 7, 16, 64])
            if r.randrange(3) == 0:
                self.listing(other, r.randrange(45), r.choice([1, 16]))
            if r.randrange(5) == 0:
                self.lib.xo_fat_forget(self.fs)
            got, more = self.listing(images, skip, most)
            self.assertEqual(got, whole[skip:skip + most], (trial, skip, most))
            self.assertEqual(more, int(skip + most < len(whole)), (trial, skip, most))


# ---- V1.27.1: kernel/main.c's pictures of the games, run against a model of the menu, the key and the helper.
GALLERY = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xenonos.h"
#include "fat.h"
#include "games.h"
#include "view.h"
#include "menu.h"
#define XO_TIMEBASE_HZ 50000000u
#define XO_OWNER_KERNEL 1u
#define XO_NETLOG_WIDTH 100u
#define ROOM(out) ((u32)sizeof(out))
static u32 put_in(char *out, u32 room, u32 n, const char *text) {
    if (n >= room) n = room - 1u;
    while (*text && n < room - 1u) out[n++] = *text++;
    out[n] = 0;
    return n;
}
static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) { char t[12]; sprintf(t, "%u", value); return put_in(out, room, n, t); }
static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) { char t[12]; sprintf(t, "%0*X", (int)digits, value); return put_in(out, room, n, t); }
#define put(out, n, text) put_in((out), ROOM(out), (n), (text))
#define put_hex(out, n, value, digits) put_hex_in((out), ROOM(out), (n), (value), (digits))
#define put_dec(out, n, value) put_dec_in((out), ROOM(out), (n), (value))
#define FAIL(...) do { printf("BROKEN: "); printf(__VA_ARGS__); printf(" (turn %u)\n", turn); exit(3); } while (0)
#define ROWS 40u
static u32 turn, now_ms, screen = XO_MENU_GAME_LIST, row, missing_from = 30u, decodes, reads, writes_on_shown;
static struct { u32 uptime_ms, working; } loop;
static struct { u32 app; } ui;
static struct { u32 width, height; } video = {1280, 720};
static struct xo_fat volume;
static struct xo_fat *xo_disk_volume(u32 *problem) { *problem = 0; return &volume; }
static u32 timebase_low(void) { return now_ms * (XO_TIMEBASE_HZ / 1000u); }
static void publish(void) {}
static void xo_netlog_line(const char *line) { if (strstr(line, "Jeu")) FAIL("a game named in the journal"); }
static u32 name_is(const char *a, const char *b) { return !strcmp(a, b); }
static struct {
    struct xo_console console[1];
    u32 open, count, cards_count, xml_bytes;
    struct xo_game games[ROWS];
    struct xo_card cards[ROWS];
    u8 *xml;
    u32 consoles, favorites, xml_console;       /* V1.33.0: one console, no favourites here. */
} shelf;
static u32 shelf_shown(void) { return shelf.open; }     /* V1.32.0: a console's list (no favourites here). */
static u32 shelf_console(u32 row) { (void)row; return shelf.open ? shelf.open - 1u : 99u; }
static void favorite_cards(u32 row) { (void)row; }
static u32 card_field(const struct xo_card *card, u32 field, char *out, u32 room) { (void)card; (void)field; if (room) out[0] = 0; return 0; }
/* The menu: what it shows, for which row. */
static const u32 *shown_points;
static u32 shown_row = 0xffffffffu, shown_state, gives;
void xo_menu_game_picture(u32 r, const u32 *points, u32 width, u32 height, u32 state) {
    (void)width; (void)height;
    shown_row = r; shown_points = points; shown_state = state; ++gives;
    if (state == XO_VIEW_PICTURE_SHOWN && points && points[0] != r + 1000u) FAIL("row %u shown with row %u's picture", r, points[0] - 1000u);
}
void xo_menu_game_side(u32 r, const char *lines, u32 count) { (void)r; (void)lines; (void)count; }
u32 xo_menu_screen(void) { return screen; }
u32 xo_menu_game_row(void) { return row; }
u32 xo_menu_game_near(int step) {          /* V1.34.0: the rows shown around it (no search here). */
    int k = (int)row + step;
    return k < 0 || (u32)k >= shelf.count ? 0xffffffffu : (u32)k;
}
/* The key: pictures named by the cards of rows below missing_from; their size, their contents. */
u32 xo_cards_image(const u8 *xml, u32 bytes, const struct xo_card *card, char parts[][XO_FAT_NAME_BYTES], u32 most) {
    (void)xml; (void)bytes; (void)most;
    u32 r = (u32)(card - shelf.cards);
    if (r >= missing_from) return 0;
    strcpy(parts[0], "images");
    sprintf(parts[1], "p%02u.png", r);
    return 2;
}
u32 xo_fat_list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max, u32 *count, u32 *more) {
    (void)fs;
    u32 total = directory == 77u ? ROWS : 1u;
    *count = 0; *more = 0;
    for (u32 i = skip; i < total && *count < max; ++i) {
        struct xo_fat_entry *e = &out[(*count)++];
        memset(e, 0, sizeof(*e));
        if (directory == 77u) { sprintf(e->name, "p%02u.png", i); e->cluster = 100u + i; e->size = 300000u + i; }
        else { strcpy(e->name, "images"); e->directory = 1; e->cluster = 77u; }
    }
    *more = *count == max && skip + *count < total;
    return 0;
}
u32 xo_fat_read(struct xo_fat *fs, u32 cluster, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    (void)fs;
    if (offset + bytes > size) FAIL("read past the file");
    if (offset == 0) { out[0] = (u8)(cluster - 100u); ++reads; }
    *done = bytes;
    now_ms += 5u;
    return 0;
}
u32 xo_picture_is(const char *name) { return strstr(name, ".png") != 0; }
u32 xo_picture_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u8 *work, u32 work_bytes, u32 *w, u32 *h) {
    (void)bytes; (void)capacity; (void)work; (void)work_bytes;
    pixels[0] = file[0]; *w = 800; *h = 600; ++decodes;
    return 0;
}
void xo_games_fit(u32 width, u32 height, u32 rw, u32 rh, u32 *ow, u32 *oh) { (void)width; (void)height; *ow = rw; *oh = rh * 0u + 320u; }
u32 xo_games_scale(const u32 *from, u32 width, u32 height, u32 *out, u32 ow, u32 oh) {
    (void)width; (void)height; (void)ow; (void)oh;
    if (shown_state == XO_VIEW_PICTURE_SHOWN && out == shown_points) ++writes_on_shown;
    out[0] = from[0] + 1000u;
    return 1;
}
void xo_shell_picture_room(u32 sw, u32 sh, u32 *w, u32 *h) { (void)sw; (void)sh; *w = 452; *h = 320; }
static void *taken;
static u32 held;
void *xo_heap_take(u32 bytes, u32 owner) { (void)owner; ++held; return calloc(1, bytes); }
static u32 (*job)(void *);
void xo_heap_give(void *p) { if (job) FAIL("memory given back while the helper works"); --held; free(p); }
/* The helper: its job runs when its end is first asked for, a few turns later. */
static void *job_arg;
static u32 job_turns, job_result, jobs_run;
u32 xo_smp_run(u32 (*j)(void *), void *a) { if (job) FAIL("two jobs at once"); job = j; job_arg = a; job_turns = 3; return 2u; }
u32 xo_smp_done(u32 thread, u32 *result) {
    if (thread != 2u || !job) FAIL("asked for a job that is not there");
    if (job_turns--) return 0;
    *result = job(job_arg); ++jobs_run; job = 0;
    return 1;
}
u32 xo_smp_wait(u32 thread, u32 *result, u32 ms) { (void)ms; job_turns = 0; return xo_smp_done(thread, result); }
/* V1.80.0: the tiles (no page of tiles here: the list in rows) and their making. */
static u32 tiles_given;
void xo_menu_game_tile(u32 r, const u32 *points) { (void)r; (void)points; ++tiles_given; }
u32 xo_menu_game_page(u32 *rows, u32 most) { (void)rows; (void)most; return 0; }
u32 xo_games_cover(const u32 *from, u32 width, u32 height, u32 *out, u32 ow, u32 oh, u32 radius) {
    (void)width; (void)height; (void)ow; (void)oh; (void)radius;
    out[0] = from[0] + 2000u;
    return 1;
}
@BLOCK@
int main(void) {
    srand(1271);
    shelf.open = 1; shelf.consoles = 1; shelf.count = ROWS; shelf.console[0].cluster = 5u; shelf.xml = (u8 *)"x"; shelf.cards_count = ROWS;
    for (u32 i = 0; i < ROWS; ++i) shelf.games[i].card = i + 1u;
    gpic.list_now = 1;
    u32 instant = 0, waits = 0;
    for (turn = 0; turn < 20000u; ++turn) {
        u32 r = (u32)rand() % 100u;
        if (r < 4u) row = (row + 1u) % ROWS;                    /* The cursor moves, now and then. */
        else if (r < 6u) row = (row + ROWS - 1u) % ROWS;
        else if (r == 6u) row = (u32)rand() % ROWS;
        else if (r == 7u && !(rand() % 20)) screen = screen == XO_MENU_GAME_LIST ? XO_MENU_GAME_CARD : XO_MENU_GAME_LIST;
        else if (r == 8u && !(rand() % 40)) { screen = XO_MENU_MAIN; }
        else if (r == 9u && screen == XO_MENU_MAIN) { screen = XO_MENU_GAME_LIST; game_picture_new_list(); }
        else if (r == 10u && !(rand() % 30)) game_picture_let_go();         /* As a game started would. */
        now_ms += 10u;
        loop.uptime_ms = now_ms;
        u32 before = row, given_before = gives;
        game_picture_turn();
        if (screen == XO_MENU_MAIN && !gpic.running && (gpic.memory || gpic.names)) FAIL("memory kept off the list");
        if (gives != given_before && shown_row == before && shown_state == XO_VIEW_PICTURE_SHOWN) ++instant;
        if (gpic.have == row + 1u && shown_row != row && screen != XO_MENU_MAIN) FAIL("row %u given but row %u shown", row, shown_row);
        if (gpic.have == row + 1u && row >= missing_from && shown_state != XO_VIEW_PICTURE_MISSING) FAIL("a picture for none");
        if (gpic.have != row + 1u) ++waits;
    }
    if (writes_on_shown) FAIL("the picture shown was written over %u times", writes_on_shown);
    /* The cursor rests: the rows around are made ready; then each move to them is given at once. */
    screen = XO_MENU_GAME_LIST; game_picture_new_list(); row = 10;
    for (u32 i = 0; i < 400u; ++i) { now_ms += 10u; loop.uptime_ms = now_ms; game_picture_turn(); }
    if (shown_row != 10u || shown_state != XO_VIEW_PICTURE_SHOWN) FAIL("row 10 not shown after resting");
    u32 decoded = decodes;
    row = 11; now_ms += 10u; loop.uptime_ms = now_ms; game_picture_turn();
    if (shown_row != 11u || shown_state != XO_VIEW_PICTURE_SHOWN) FAIL("row 11 not given at once (made ready before)");
    row = 9; game_picture_turn();
    if (shown_row != 9u) FAIL("row 9 not given at once");
    row = 10; game_picture_turn();
    if (shown_row != 10u) FAIL("row 10 not given at once (kept)");
    if (decodes != decoded) FAIL("a kept picture decoded again");
    screen = XO_MENU_MAIN; game_picture_turn(); game_picture_settle(); game_picture_turn();
    if (held) FAIL("%u pieces of memory kept after the list", held);
    printf("%u decodes, %u reads, %u given at once, %u turns waiting\n", decodes, reads, instant, waits);
    printf("ALL GOOD\n");
    return 0;
}
'''

GALLERY_FAULTS = [
    ("the shown slot written over", "        if (s + 1u == gpic.shown_slot) continue;", "        if (s + 1u == gpic.shown_slot) return s + 1u;"),
    ("another row's picture shown", "    if (list == gpic.list_now && row + 1u == gpic.wanted && gpic.have != gpic.wanted) game_picture_give(row, into);",
     "    if (list == gpic.list_now && gpic.have != gpic.wanted) game_picture_give(gpic.wanted - 1u, into);"),
    ("nothing made ready around", "        target = game_picture_next(row);\n        if (target >= shelf.count) return;", "        return;"),
    ("a kept one not given at once", "        if (kept) {                                 /* Kept, or made ready while the cursor rested: at once. */",
     "        if (0) {"),
    ("memory given back while the helper works", "static void game_picture_let_go(void) {\n    if (gpic.running) return;",
     "static void game_picture_let_go(void) {"),
]


def gallery(name, change=None):
    import subprocess
    from build import find_zig
    start = MAIN.index("#define GAME_PICTURE_REST_MS")
    block = MAIN[start:MAIN.index("/* M124: the settings on the key, REGLAGES.SAV")]
    if change:
        assert block.count(change[0]) == 1, change[0]
        block = block.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(GALLERY.replace("@BLOCK@", block), encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O1", "-w", "-I", str(ROOT / "include"), str(source), "-o", str(program)],
                           capture_output=True, text=True)
    assert not built.returncode, built.stderr[-3000:]
    run = subprocess.run([str(program)], capture_output=True, text=True, timeout=120)
    return run.returncode, run.stdout


@unittest.skipUnless(os.name == "nt", "a Windows program")
class GalleryTests(unittest.TestCase):
    def test_every_rule_holds_wherever_the_cursor_goes(self):
        import sys
        sys.path.insert(0, str(ROOT / "scripts"))
        code, said = gallery("v1271_gallery")
        self.assertEqual(code, 0, said)
        self.assertIn("ALL GOOD", said)

    def test_every_fault_is_noticed(self):
        import sys
        sys.path.insert(0, str(ROOT / "scripts"))
        for number, (what, old, new) in enumerate(GALLERY_FAULTS):
            with self.subTest(what):
                code, said = gallery("v1271_gallery_fault%d" % number, (old, new))
                self.assertNotEqual(code, 0, said)


class FormTests(unittest.TestCase):
    """kernel/main.c, by the form."""

    def test_the_picture_is_read_once_the_cursor_rests(self):
        turn = function(MAIN, "static void game_picture_turn(void) {")
        marks = ["    if (gpic.running) {", "        if (!xo_smp_done(gpic.helper, &code)) return;",
                 "        u32 kept = game_picture_kept(row);", "            game_picture_give(row, kept);",
                 "        } else if (gpic.wanted != row + 1u) {",
                 "        target = game_picture_next(row);",
                 "    } else if (loop.uptime_ms - gpic.wanted_at < GAME_PICTURE_REST_MS) {",
                 "        if (!fs || !into || !game_picture_file(fs, target)) {",
                 "    u32 most = target == row ? GAME_PICTURE_PIECE : GAME_PICTURE_AHEAD, done = 0;",
                 "    if (!fs || xo_fat_read(fs, gpic.cluster, gpic.size, gpic.read_at, gpic.file + gpic.read_at, piece, &done) || done != piece) {",
                 "    gpic.out = gpic.slot[gpic.into - 1u].points;",
                 "    gpic.helper = xo_smp_run(game_picture_job, &gpic);"]
        at = [turn.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        self.assertIn("#define GAME_PICTURE_PIECE (1u << 20)", MAIN)
        self.assertIn("#define GAME_PICTURE_AHEAD (256u << 10)", MAIN)
        self.assertIn("return gpic.size && gpic.size <= GAME_PICTURE_FILE_MOST && xo_picture_is(gpic.names[i].name);",
                      function(MAIN, "static u32 game_picture_file(struct xo_fat *fs, u32 row) {"))
        self.assertIn("game_picture_turn();", MAIN[MAIN.index("    for (;;) {\n        step();"):])

    def test_the_helper_touches_its_own_memory_only(self):
        job = function(MAIN, "static u32 game_picture_job(void *argument) {")
        body = job[job.index("{") + 1:]
        for name in re.findall(r"\b(?:gpic|shelf|loop|ui|video|document|menu)\b", body):
            self.fail("the job touches " + name)
        self.assertIn("xo_picture_decode(p->file, p->bytes, p->decoded, GAME_PICTURE_POINTS, p->work, GAME_PICTURE_WORK", job)
        self.assertIn("p->out_w * p->out_h > GAME_PICTURE_SHOWN", job)
        self.assertIn("xo_games_scale(p->decoded, width, height, p->out, p->out_w, p->out_h)", job)

    def test_never_given_back_while_the_helper_works(self):
        go = function(MAIN, "static void game_picture_let_go(void) {")
        self.assertLess(go.index("    if (gpic.running) return;"), go.index("xo_heap_give(gpic.memory)"))
        self.assertLess(go.index("xo_menu_game_picture(0xffffffffu, 0, 0, 0, XO_VIEW_PICTURE_NONE);"), go.index("xo_heap_give(gpic.memory)"))
        play = function(MAIN, "static void game_play(void) {")
        self.assertLess(play.index("    game_picture_settle();"), play.index("    game_picture_let_go();"))
        self.assertLess(play.index("    game_picture_let_go();"), play.index("    run_program(fs, &emulator, XO_DISK_KEY, where, 1);"))
        view = function(MAIN, "static void view_picture(void) {")
        self.assertTrue(view.startswith("static void view_picture(void) {\n    game_picture_settle();"))

    def test_another_rows_or_consoles_picture_is_dropped(self):
        done = function(MAIN, "static void game_picture_done(u32 code) {")
        keep = function(MAIN, "static void game_picture_keep(u32 row, u32 list, u32 into, u32 state, u32 width, u32 height) {")
        self.assertIn("    if (list == gpic.list_now && row + 1u == gpic.wanted && gpic.have != gpic.wanted) game_picture_give(row, into);",
                      keep)
        self.assertIn("game_picture_keep(gpic.row, gpic.list, gpic.into,", done)
        room = function(MAIN, "static u32 game_picture_room_for(void) {")
        self.assertIn("        if (s + 1u == gpic.shown_slot) continue;", room)
        self.assertIn("    game_picture_new_list();", function(MAIN, "static void games_open(u32 index) {"))
        fresh = function(MAIN, "static void game_picture_new_list(void) {")
        self.assertIn("gpic.list_now++;", fresh)
        for line in re.findall(r'xo_netlog_line\([^;]*;|put\(line[^;]*;', done):
            self.assertNotIn("name", line)

    def test_asked_before_a_program_is_stopped(self):
        attend = function(MAIN, "static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
        self.assertIn("if (chosen == PANEL_STOP && quit_confirmed(program, helper)) {", attend)
        self.assertIn("                    loop.app_stop = 1;", attend)        # V1.32.0: a game keeps its state first.
        self.assertIn("} else if (chosen == 2u && quit_confirmed(program, 0)) {", function(MAIN, "static void kept_panel(void) {"))
        ask = function(MAIN, "static u32 quit_confirmed(u32 program, u32 helper) {")
        self.assertLess(ask.index("XO_ICON_PLAY, 0);"), ask.index("p.danger = p.count;"))   # "Non" first, chosen at first.
        self.assertIn("return chosen && means[chosen - 1u];", ask)
        self.assertIn('"Souhaitez-vous vraiment quitter"', ask)

    def test_a_program_that_ended_well_goes_straight_back(self):
        ended = function(MAIN, "static void program_ended(u32 program, u32 result) {")
        marks = ["    u32 well = result < XO_FILES_WAITING || result == 0xffffffffu;", "    if (well) {",
                 "            xo_files_after_picture(0);", "            if (xo_files_direct()) xo_menu_sections();",
                 "    } else {" + NL + "        xo_files_resume(opened[program].name, 0, result == 0xfffffffeu ? 0xffffffffu : result);",
                 "    if (game && well) xo_menu_game_list_again();"]
        at = [ended.index(m) for m in marks]
        self.assertEqual(at, sorted(at))

    def test_the_kernels_texts_are_latin1(self):
        """Since V1.27.0: a letter past ASCII written as \\xNN in a text of kernel/main.c, never as UTF-8 (the
        notes of "Réglages gardés" were shown as two letters each)."""
        for number, line in enumerate(MAIN.split(NL), 1):
            code = line.split("/*")[0]
            if line.lstrip().startswith(("*", "/*")):
                continue
            for literal in re.findall(r'"(?:[^"\\]|\\.)*"', code):
                self.assertTrue(all(ord(ch) < 128 for ch in literal), "line %d: %s" % (number, literal))


if __name__ == "__main__":
    unittest.main()
