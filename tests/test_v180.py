"""V1.8.0 (M137), on Windows x64, everything the user asked for at once
("ok pour tout mais ajoute tout ça en même temps"):

- the browser: files marked (RB one, LB all) and copied together, the whole
  audio CD into a new folder "CD NN" (X), a name already taken becoming
  "name (2)" instead of stopping the copy, a new folder inside XENONOS
  (BACK), a cursor in the name being typed (LB, RB);
- the disc's page: a disc neither ISO 9660 nor UDF named (an Xbox game, a
  Mac's disc, or its first bytes); the tray's button (START) is gone with
  V1.9.0, the drive refused it (tests/test_v190.py);
- the layer the chip lays over the background: drawing on it, then laying
  it, gives what drawing straight on the background gives.

kernel/main.c (the chip started at power-on, its check, each image drawn by
it) is not built for the PC: it is checked by its form. The discs are
assumed from the public standards; nothing here was seen on a console.
"""
import ctypes
import os
import random
import re
import struct
import unittest
from pathlib import Path
from dvd_sim import AudioDisc, Drive, IsoImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, PadState, load_renderer,
                          menu_goto, screen_text, snapshot)
from test_disc import READ8_HOOK, WRITE8_HOOK
from test_disc_copy import ONE, TWO, Bench
from test_fatx_write import STAMP
from test_hdd_write import CHANGE_TREE, TICK, action_number
import test_hdd_write
import test_keyboard
from usb_sim import Simulator

ROOT = Path(__file__).resolve().parents[1]
UP, DOWN, A, B, X, Y = 0x0001, 0x0002, 0x1000, 0x2000, 0x4000, 0x8000
START, BACK, LB, RB = 0x0010, 0x0020, 0x0100, 0x0200
CURSOR_LEFT, CURSOR_RIGHT = 0x400, 0x800
SECTOR = 2048


class Many(ctypes.Structure):
    """struct xo_disk_many of include/disk.h."""
    _fields_ = [(name, ctypes.c_uint32) for name in ("total", "index", "done", "renamed", "written", "stopped", "code")] \
        + [("made", ctypes.c_char * 43)]          # V1.82.0: the album's name (XO_DISK_COPY_NAME).


def copy_many(bench, stop_at=None):
    """What kernel/main.c's hdd_copy does: the list the browser gives, xo_disk_copy_many."""
    lib = bench.lib
    files, rip = ctypes.c_void_p(), ctypes.c_uint32()
    count = lib.xo_files_copy_list(ctypes.byref(files), ctypes.byref(rip))
    calls = []

    def tick(done, size):
        calls.append(done)
        return 1 if stop_at and len(calls) >= stop_at else 0
    bench.tick = TICK(tick)
    many = Many()
    code = lib.xo_disk_copy_many(files, count, lib.xo_files_copy_destination(), rip.value, STAMP,
                                 ctypes.cast(bench.tick, ctypes.c_void_p), ctypes.byref(many))
    lib.xo_files_after_copy_many(ctypes.byref(many))
    return code, many, count, rip.value


def names_in(bench, folder):
    cluster = bench.folder_cluster(folder)
    return sorted(name for name, _ in bench.image.listing(cluster)) if hasattr(bench.image, "listing") else None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MarksAndCopiesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.copy_action = action_number("XO_ACTION_HDD_COPY")

    def bench(self, disc):
        bench = Bench(self.lib, disc)
        self.addCleanup(bench.close)
        return bench

    def exists(self, bench, path):
        try:
            return bench.content(path)[0]
        except KeyError:
            return None

    def test_files_marked_one_by_one_then_all_then_none(self):
        tree = {"Film.mp4": b"f" * 5000, "Photo.jpg": b"p" * 3000, "Note.txt": b"n" * 100, "Dossier": {"x.txt": b"x"}}
        bench = self.bench(IsoImage(tree, joliet=True))
        bench.select("Photo.jpg")
        bench.press(RB)
        lines = bench.lines()
        self.assertTrue([line for line in lines if line.startswith(" +Photo.jpg")])     # Marked, the cursor gone on.
        self.assertIn("1 MARQUE     RB : MARQUER   LB : TOUT", lines)
        self.assertEqual(lines[-1], "A : OUVRIR     Y : COPIER LES FICHIERS MARQUES     B : RETOUR")
        bench.press(UP)
        bench.press(RB)                                                 # Again: no longer marked.
        self.assertFalse([line for line in bench.lines() if "+Photo.jpg" in line])
        bench.press(LB)                                                 # Every file, never a folder.
        self.assertIn("3 MARQUES     RB : MARQUER   LB : TOUT", bench.lines())
        self.assertEqual(len([line for line in bench.lines() if line[1:2] == "+"]), 3)
        bench.press(LB)                                                 # And none.
        self.assertFalse([line for line in bench.lines() if line[1:2] == "+"])

    def test_three_files_copied_each_to_its_kind_then_again_under_new_names(self):
        tree = {"Film.mp4": b"f" * 5000, "Photo.jpg": b"p" * 3000, "Note.txt": b"n" * 100}
        bench = self.bench(IsoImage(tree, joliet=True))
        bench.press(LB)
        self.assertEqual(bench.press(Y), 0)
        lines = bench.lines()
        self.assertEqual(lines[0], "ECRIRE SUR LE DISQUE DUR ?")
        for line in ("FICHIERS : 3", "DOSSIER : CHACUN DANS LE DOSSIER DE SON GENRE",
                     "UN NOM DEJA PRIS DEVIENT \"NOM (2)\" : RIEN N'EST REMPLACE."):
            self.assertIn(line, lines)
        self.assertEqual(bench.press(A), self.copy_action)
        code, many, count, rip = copy_many(bench)
        self.assertEqual((code, many.done, many.renamed, count, rip), (0, 3, 0, 3, 0))
        self.assertEqual(self.exists(bench, "XENONOS/VIDEOS/Film.mp4"), b"f" * 5000)
        self.assertEqual(self.exists(bench, "XENONOS/IMAGES/Photo.jpg"), b"p" * 3000)
        self.assertEqual(self.exists(bench, "XENONOS/TEXTES/Note.txt"), b"n" * 100)
        self.assertIn("COPIES : 3 SUR 3", bench.lines())
        bench.press(B)
        self.assertFalse([line for line in bench.lines() if line[1:2] == "+"])          # Forgotten after the copy.
        bench.press(LB)
        bench.press(Y)
        bench.press(A)
        code, many, _, _ = copy_many(bench)                             # The same names: each becomes "(2)".
        self.assertEqual((code, many.done, many.renamed), (0, 3, 3))
        self.assertEqual(self.exists(bench, "XENONOS/VIDEOS/Film (2).mp4"), b"f" * 5000)
        self.assertEqual(self.exists(bench, "XENONOS/TEXTES/Note (2).txt"), b"n" * 100)
        self.assertEqual(self.exists(bench, "XENONOS/VIDEOS/Film.mp4"), b"f" * 5000)    # Nothing replaced.
        self.assertIn("NOMS DEJA PRIS, COPIES SOUS \"NOM (2)\" : 3", bench.lines())

    def test_one_file_whose_name_is_taken(self):
        bench = self.bench(IsoImage({"Note.txt": b"une"}, joliet=True))
        for expected, content in (("Note.txt", b"une"), ("Note (2).txt", b"une"), ("Note (3).txt", b"une")):
            bench.press(Y)
            bench.press(A)
            code, many, _, _ = copy_many(bench)
            self.assertEqual(code, 0)
            self.assertEqual(self.exists(bench, "XENONOS/TEXTES/" + expected), content)
            bench.press(B)

    def test_b_stops_the_file_under_way_and_the_rest(self):
        tree = {"A.bin": bytes(200000), "B.bin": bytes(100)}
        bench = self.bench(IsoImage(tree))
        bench.press(LB)
        bench.press(Y)
        bench.press(A)
        code, many, _, _ = copy_many(bench, stop_at=1)
        self.assertEqual((code, many.done, many.stopped), (0, 0, 1))
        self.assertIsNone(self.exists(bench, "XENONOS/A.BIN"))           # Given back, and B not begun.
        self.assertIsNone(self.exists(bench, "XENONOS/B.BIN"))
        self.assertIn("COPIES : 0 SUR 2", bench.lines())

    def test_the_whole_cd_into_a_new_folder_each_time(self):
        bench = self.bench(AudioDisc([ONE, TWO]))
        self.assertIn("X : TOUT LE CD   RB : MARQUER   LB : TOUT", bench.lines())
        self.assertEqual(bench.press(X), 0)
        lines = bench.lines()
        self.assertIn("COPIER TOUT LE CD EN FICHIERS WAV SUR LE DISQUE DUR :", lines)
        self.assertIn("PISTES : 2", lines)
        self.assertIn("DOSSIER : XENONOS/MUSIQUE/CD 01, UN NOUVEAU DOSSIER", lines)
        self.assertIn("(CD 02 S'IL EXISTE DEJA, ET AINSI DE SUITE)", lines)
        self.assertEqual(bench.press(A), self.copy_action)
        code, many, count, rip = copy_many(bench)
        self.assertEqual((code, many.done, count, rip, many.made), (0, 2, 2, 1, b"CD 01"))
        self.assertEqual(len(self.exists(bench, "XENONOS/MUSIQUE/CD 01/Piste 01.wav")), 44 + len(ONE))
        self.assertEqual(len(self.exists(bench, "XENONOS/MUSIQUE/CD 01/Piste 02.wav")), 44 + len(TWO))
        self.assertIn("DANS LE NOUVEAU DOSSIER : CD 01", bench.lines())
        bench.press(B)
        bench.press(X)
        bench.press(A)
        code, many, _, _ = copy_many(bench)                             # Ripped again: CD 02, no name taken.
        self.assertEqual((code, many.made, many.renamed), (0, b"CD 02", 0))
        self.assertEqual(len(self.exists(bench, "XENONOS/MUSIQUE/CD 02/Piste 01.wav")), 44 + len(ONE))

    def test_a_track_whose_name_is_taken(self):
        """The user's case: "Piste 01.wav" there already, the copy went no further."""
        bench = self.bench(AudioDisc([ONE]))
        bench.press(Y)
        bench.press(A)
        self.assertEqual(copy_many(bench)[0], 0)
        bench.press(B)
        bench.press(Y)
        bench.press(A)
        code, many, _, _ = copy_many(bench)
        self.assertEqual((code, many.renamed), (0, 1))
        self.assertEqual(len(self.exists(bench, "XENONOS/MUSIQUE/Piste 01 (2).wav")), 44 + len(ONE))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class NewFolderTests(unittest.TestCase):
    """BACK inside XENONOS on the hard disk: a folder the user names."""
    flow = test_hdd_write.FlowTests
    setUp, tearDown, disk, lines, press = flow.setUp, flow.tearDown, flow.disk, flow.lines, flow.press
    open_hard, rows, enter = flow.open_hard, flow.rows, flow.enter

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def type_name(self, text):
        for ch in text:
            self.lib.xo_keyboard_type(ord(ch))

    def test_a_folder_named_by_the_user(self):
        image = test_hdd_write.FatxImage(CHANGE_TREE)
        self.disk(image)
        self.open_hard()
        self.assertEqual(self.press(BACK), 0)                         # Never at the root.
        self.assertEqual(self.lines()[0], "DISQUE DUR INTERNE (LECTURE SEULE)")
        self.enter("XENONOS")
        self.assertIn("BACK : NOUVEAU DOSSIER ICI", self.lines())
        self.press(BACK)
        self.assertEqual(self.lines()[0], "NOM DU NOUVEAU DOSSIER (42 CARACTERES AU PLUS)")
        self.type_name("Mes films")
        self.press(START)
        lines = self.lines()
        self.assertIn("XENONOS VA CREER UN DOSSIER VIDE :", lines)
        self.assertIn("NOM : Mes films", lines)
        self.assertIn("DANS : XENONOS", lines)
        self.assertEqual(self.press(A), action_number("XO_ACTION_HDD_NEW_FOLDER"))
        path = self.lib.xo_files_new_folder()
        self.assertEqual(path, b"XENONOS/Mes films")
        written = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_disk_new_folder(path, STAMP, ctypes.byref(written)), 0)
        self.lib.xo_files_after_new_folder(0, written.value)
        self.assertIn("DOSSIER CREE.", self.lines())
        self.press(B)
        self.assertTrue([line for line in self.lines() if line.startswith("  Mes films") or line.startswith("> Mes films")])
        self.press(BACK)                                                # The same name again: said, not written.
        self.type_name("MES FILMS")
        self.press(START)
        self.assertIn("CE NOM EST DEJA PRIS DANS CE DOSSIER.", self.lines())
        self.assertEqual(self.lines()[0], "NOUVEAU DOSSIER")

    def test_only_inside_xenonos(self):
        files = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
        body = files[files.index("static u32 creatable(void) {"):]
        body = body[:body.index("\n}\n")]
        self.assertIn('same_name("XENONOS", files.name[1])', body)
        self.assertIn("xo_disk_source() == XO_DISK_HARD", body)
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        made = disk[disk.index("u32 xo_disk_new_folder(const char *path"):]
        made = made[:made.index("\n}\n")]
        self.assertIn("xo_hdd_write_gate(1);\n        code = xo_fatxw_folder(path, stamp);\n        xo_hdd_write_gate(0);", made)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CursorTests(unittest.TestCase):
    setUpClass = classmethod(test_keyboard.KeyboardTests.setUpClass.__func__)
    setUp = test_keyboard.KeyboardTests.setUp
    tearDown = test_keyboard.KeyboardTests.tearDown
    lines = test_keyboard.KeyboardTests.lines
    text = test_keyboard.KeyboardTests.text
    type = test_keyboard.KeyboardTests.type

    def test_typing_and_erasing_where_the_cursor_is(self):
        self.type("abcd")
        self.assertEqual(self.lines()[1].index("<"), 4)                 # At the end, as before.
        self.send(CURSOR_LEFT)
        self.send(CURSOR_LEFT)
        self.assertEqual(self.lines()[1].index("<"), 2)
        self.type("x")
        self.assertEqual(self.text(), b"abxcd")
        self.send(test_keyboard.ERASE)                                  # The one before the cursor.
        self.send(test_keyboard.ERASE)
        self.assertEqual(self.text(), b"acd")
        self.lib.xo_keyboard_type(ord("Z"))                             # A USB keyboard types there too.
        self.assertEqual(self.text(), b"aZcd")
        for _ in range(10):
            self.send(CURSOR_LEFT)
        self.send(test_keyboard.ERASE)                                  # Nothing before it.
        self.assertEqual(self.text(), b"aZcd")
        for _ in range(10):
            self.send(CURSOR_RIGHT)
        self.send(test_keyboard.ERASE)
        self.assertEqual(self.text(), b"aZc")
        self.assertEqual(self.lines()[2], "3 CARACTERES")

    def test_full_with_the_cursor_inside(self):
        self.lib.xo_keyboard_preset(b"a" * 63)
        self.send(CURSOR_LEFT)
        self.type("b")
        self.assertEqual(self.text(), b"a" * 63)                        # Refused: no room.
        self.assertEqual(self.lines()[2], "63 CARACTERES   PAS PLUS DE 63")
        self.assertEqual(self.lines()[1].index("<"), 62)

    def test_the_pad_moves_it(self):
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("| ((pressed & XO_PAD_LB) ? XO_KB_CURSOR_LEFT : 0)", menu)
        self.assertIn("| ((pressed & XO_PAD_RB) ? XO_KB_CURSOR_RIGHT : 0)", menu)


class Disc:
    """A data disc neither ISO 9660 nor UDF: sectors as given."""

    def __init__(self, changes, count=64):
        self.sectors = [bytes(SECTOR)] * count
        self.reads = []
        for sector, (offset, data) in changes.items():
            raw = bytearray(SECTOR)
            raw[offset:offset + len(data)] = data
            self.sectors[sector] = bytes(raw)

    def read(self, sector):
        self.reads.append(sector)
        return self.sectors[sector] if sector < len(self.sectors) else None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DiscPageTests(unittest.TestCase):
    """The disc's page: discs named."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.hooks8 = (READ8_HOOK(self.sim.read8), WRITE8_HOOK(self.sim.write8))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.lib.xo_test_set_hooks8(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks8))
        self.lib.xo_disk_select(0)

    def tearDown(self):
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(0)
        if self.sim.drive:
            self.assertEqual(self.sim.drive.other_commands, [])
            self.assertTrue(all(p[0] in (0x03, 0x12, 0x28, 0x43) for p in self.sim.drive.packets))

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def open_disc(self, disc):
        self.sim.drive = Drive(self.sim, disc)
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "FICHIERS DU DISQUE")
        self.press(A)
        return self.sim.drive

    def test_an_xbox_game_is_named_and_never_read_further(self):
        disc = Disc({32: (0, b"MICROSOFT*XBOX*MEDIA")})
        self.open_disc(disc)
        self.assertIn("DISQUE DE JEU XBOX : XENONOS NE LIT PAS LES JEUX", self.lines())
        self.assertEqual(self.lib.xo_disk_disc_kind(), 1)
        self.assertLessEqual(max(disc.reads), 32)                       # Its sector 32 at most: nothing of the game.

    def test_a_mac_disc(self):
        # Since V1.13.0 a Mac's disc is read (kernel/hfs.c, tests/test_v1130.py): a mark alone is a
        # damaged one, still named; an Apple map without an HFS volume is named too.
        for mark in (b"H+", b"BD", b"HX"):
            disc = Disc({0: (1024, mark)})
            self.lib.xo_disk_select(0)
            self.open_disc(disc)
            self.assertIn("DISQUE DE MAC (HFS) ABIME OU NON GERE : VOIR LE JOURNAL", self.lines())
            self.assertEqual(self.lib.xo_disk_disc_kind(), 2)
        disc = Disc({0: (0, b"ER")})
        self.lib.xo_disk_select(0)
        self.open_disc(disc)
        self.assertIn("DISQUE DE MAC SANS VOLUME HFS : NON LU", self.lines())
        self.assertEqual(self.lib.xo_disk_disc_kind(), 2)

    def test_something_else_keeps_its_first_bytes(self):
        disc = Disc({16: (0, bytes(range(1, 9)))})
        self.open_disc(disc)
        self.assertIn("CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660, UDF, HFS)", self.lines())
        self.assertEqual(self.lib.xo_disk_disc_kind(), 3)
        self.assertEqual(ctypes.string_at(self.lib.xo_disk_disc_sample(), 8), bytes(range(1, 9)))

    def test_an_iso_disc_is_not_named(self):
        self.open_disc(IsoImage({"A.TXT": b"x"}))
        self.assertEqual(self.lib.xo_disk_disc_kind(), 0)

@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LayerTests(unittest.TestCase):
    """The face drawn on a transparent layer, laid over the background as the
    chip does it (one, one less the layer's transparency), gives what drawing
    straight on the background gives."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    @staticmethod
    def channels(word):
        return [(word >> shift) & 0xff for shift in (24, 16, 8)]

    def laid(self, layer, ground):
        a = layer & 0xff
        return [l + g * (255 - a) // 255 for l, g in zip(self.channels(layer), self.channels(ground))]

    def test_one_shape_after_another(self):
        rng = random.Random(7)
        worst = 0
        for _ in range(3000):
            ground = rng.randrange(1 << 24) << 8
            direct, layer = ground, 0
            for _ in range(rng.randrange(1, 5)):
                rgb, alpha = rng.randrange(1 << 24), rng.choice([0, 1, 40, 128, 200, 254, 255, rng.randrange(256)])
                direct = self.lib.xo_paint_blend(direct, rgb, alpha)
                layer = self.lib.xo_paint_blend_layer(layer, rgb, alpha)
            gap = max(abs(a - b) for a, b in zip(self.channels(direct), self.laid(layer, ground)))
            worst = max(worst, gap)
        self.assertLessEqual(worst, 4)

    def test_nothing_drawn_lets_the_background_through(self):
        for ground in (0, 0x11223300, 0xffffff00):
            self.assertEqual(self.laid(0, ground), self.channels(ground))
        self.assertEqual(self.lib.xo_paint_blend_layer(0, 0x102030, 255), 0x302010ff)
        self.assertEqual(self.lib.xo_paint_blend_layer(0x12345678, 0x102030, 0), 0x12345678)

    def test_the_chips_numbers(self):
        for num, den in ((-1281, 1280), (1279, 1280), (-1, 1), (1, 1), (721, 720), (-719, 720), (3, 4), (-1, 1280)):
            got = struct.unpack("<f", struct.pack("<I", self.lib.xo_paint_float(num, den)))[0]
            self.assertAlmostEqual(got, num / den, delta=abs(num / den) * 2 ** -22)
        self.assertEqual(self.lib.xo_paint_float(0, 5), 0)
        self.assertEqual(self.lib.xo_paint_float(1, 1), 0x3f800000)
        self.assertEqual(self.lib.xo_paint_float(-1, 1), 0xbf800000)

    def test_the_chip_refuses_what_it_cannot_carry(self):
        lib = self.lib
        lib.xo_xe_scene_end()                   # Whatever an earlier test of the same process left open.
        self.assertEqual(lib.xo_xe_scene_picture(0x10000, 640, 360, 640, 1), 1)
        self.assertEqual(lib.xo_xe_scene_picture(0x10010, 640, 360, 640, 1), 0)    # Not on a 4 KiB page.
        self.assertEqual(lib.xo_xe_scene_picture(0x10000, 640, 360, 650, 1), 0)    # A row not of whole tiles.
        self.assertEqual(lib.xo_xe_scene_picture(0x10000, 640, 360, 600, 1), 0)    # Narrower than the picture.
        self.assertEqual(lib.xo_xe_scene_picture(0x10000, 0, 360, 640, 1), 0)
        self.assertEqual(lib.xo_xe_scene_picture(0, 0, 0, 0, 0), 1)                # Back to the image's own size.
        self.assertEqual(lib.xo_xe_scene_blend_over(), 0)                          # No scene: nothing sent.


class ChipFormTests(unittest.TestCase):
    """kernel/main.c is not built for the PC: the chip's way, by its form."""
    main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def body(self, head):
        text = self.main[self.main.index(head):]
        return text[:text.index("\n}\n")]

    def test_started_once_at_power_on_after_the_rest(self):
        loop = self.main[self.main.index("        /* V1.8.0: the chip for the interface, once the rest has had its turn"):]
        loop = loop[:loop.index("#endif")]
        self.assertIn("if (!chip_ui.tried && smcserve_boot_done && face.settings_done && !action && xo_menu_screen() == "
                      "XO_MENU_MAIN\n            && !programs_open() && !g3d.on && (loop.uptime_ms >= 12000u || boot_screen_on)) {", loop)
        self.assertEqual(self.main.count("chip_ui_boot();"), 1)
        boot = self.body("static void chip_ui_boot(void) {")
        self.assertIn("chip_ui.tried = 1;", boot)
        self.assertLess(boot.index("if (!chip_ui.wanted) {"), boot.index("chip_scene(&shown"))
        self.assertLess(boot.index("if (!chip_shows_ours(&shown)) {"), boot.index("chip_scene(&shown"))
        self.assertLess(boot.index("chip_scene(&shown"), boot.index("chip_ui_check(&worst)"))
        self.assertLess(boot.index("chip_ui_check(&worst)"), boot.index("chip_ui.on = 1;"))
        self.assertIn('xo_netlog_line(xo_xe_edram_ready() ? "INTERFACE PAR LA PUCE : LA PUCE EST DEJA EN ROUTE"', boot)

    def test_the_check_reads_points_back_both_ways(self):
        check = self.body("static u32 chip_ui_check(u32 *worst) {")
        self.assertIn("for (u32 shift = 0; shift < 2u; ++shift) {", check)
        self.assertIn("chip_ui_compose(XO_BACK_BASE)", check)              # Into the hidden image, never shown.
        self.assertIn("if (gap <= 3u) {", check)
        self.assertEqual(check.count("chip_point(XO_BACK_BASE"), 4)

    def test_any_refusal_gives_the_image_back_to_the_processor(self):
        show = self.body("static void chip_ui_show(void) {")
        self.assertIn("if (code) chip_ui_off(code);", show)
        off = self.body("static void chip_ui_off(u32 code) {")
        self.assertIn("chip_ui.on = chip_ui.face_ready = 0;", off)
        self.assertIn("face.pending = 1;", off)
        frame = self.body("static void ui_draw(u32 now) {")
        self.assertIn("by_chip = chip_ui.on && !chip_ui.lost", frame)
        self.assertIn("ok = ui_bands_draw();", frame)                      # The processor's way, as before.
        scene = self.body("static u32 chip_scene(const struct xo_gpu_screen *shown, u32 color) {")
        self.assertIn("chip_ui.lost = 1;", scene)                          # Any other user of the chip.

    def test_the_switch_never_from_the_pc(self):
        setting = self.body("static void chip_ui_setting(void) {")
        self.assertLess(setting.index("if (loop.remote_until) {"), setting.index("chip_ui.wanted = xo_menu_chip_wanted();"))
        self.assertIn("settings_save();", setting)
        essai = (ROOT / "scripts/essai.py").read_text(encoding="utf-8")
        self.assertIn("DESSIN PAR LA PUCE", essai)

    def test_only_libxenons_calls_go_to_the_chip(self):
        xe = (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8")
        added = xe[xe.index("/* ---- V1.8.0 (the user's decision, 5 December 2026: the chip draws the"):
                   xe.index("/* ---- V1.49.0 (the user's \"A, par la puce\"")]      # V1.49.0: test_v1490.py.
        self.assertNotRegex(added, r"xo_mmio_|rput|put_word")
        self.assertEqual(sorted(set(re.findall(r"\bXe_\w+(?=\()", added))),
                         ["Xe_GetFramebufferSurface", "Xe_InstantiateShader", "Xe_LoadShaderFromMemory",   # V1.65.0: the
                          "Xe_SetBlendOp", "Xe_SetDestBlend", "Xe_SetSrcBlend"])                            # second pixel program.


if __name__ == "__main__":
    unittest.main()
