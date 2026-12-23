"""V1.86.0 (the user's "Changer toutes les petites images par de vraies", 23 December 2026): the menu's cards show
real objects instead of their pictograms.

- scripts/objets_reels.py draws the 23 objects of the cards; scripts/make_objets.py writes interface/objets.bin
  (each card's picture: colour with no plastic, what the plastic adds, coverage; each tile's picture for the Arc,
  the user's choice B: dark plastic, turned a little); scripts/make_ui_assets.py puts them in APP\\INTERFACE.DAT;
- kernel/ui_file.c checks every object's place, makes the tiles' pictures words, and makes the cards' pictures in
  the theme's colour (again when it changes) in memory the kernel gives;
- the cards (the cards' size only) draw the object where the pictogram was; the Arc's tiles show it over their
  gradient (kernel/art.c, motif XO_ART_MOTIFS + the pictogram); without the file, everything as before.
"""
import ctypes
import os
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))

DATA = (ROOT / "interface/INTERFACE.DAT").read_bytes()
BIN = (ROOT / "interface/objets.bin").read_bytes()
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
ART = (ROOT / "kernel/art.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/ui_assets.h").read_text(encoding="utf-8")
ASSETS = (ROOT / "kernel/ui_assets.c").read_text(encoding="utf-8")


def icon_number(name):
    names = re.findall(r"XO_ICON_(\w+),", HEADER.split("enum {")[-1])
    return names.index(name.upper())


class FileTests(unittest.TestCase):
    def test_the_objects_of_every_card(self):
        import make_objets
        import make_ui_assets
        got = make_objets.read(BIN)
        self.assertEqual(list(got), make_ui_assets.CARD_ICONS)
        for name, (cbox, cbytes, tbox, tbytes) in got.items():
            x, y, w, h = cbox
            self.assertTrue(x + w <= 96 and y + h <= 96 and w > 40 and h > 40, name)
            self.assertEqual(len(cbytes), w * h * 5)
            x, y, w, h = tbox
            self.assertTrue(x + w <= 124 and y + h <= 124 and w > 50 and h > 50, name)
            self.assertEqual(len(tbytes), w * h * 4)
        # Each in the file, where the kernel's table says.
        table = re.findall(r"\{XO_ICON_(\w+), (\d+)u, 0x([0-9a-f]{8})u, (\d+)u, 0x([0-9a-f]{8})u\}", ASSETS)
        self.assertEqual([t[0].lower() for t in table], make_ui_assets.CARD_ICONS)
        for name, card_at, cbox, tile_at, tbox in table:
            c = got[name.lower()][0]
            self.assertEqual(int(cbox, 16), c[0] | c[1] << 8 | c[2] << 16 | c[3] << 24)
            self.assertEqual(DATA[int(card_at):int(card_at) + len(got[name.lower()][1])], got[name.lower()][1])
            self.assertEqual(DATA[int(tile_at):int(tile_at) + len(got[name.lower()][3])], got[name.lower()][3])
            self.assertEqual(int(tile_at) % 4, 0)
        words = int(re.search(r"xo_ui_card_words = (\d+)u", ASSETS).group(1))
        self.assertEqual(words, sum(v[0][2] * v[0][3] for v in got.values()))

    def test_plastic_follows_the_accent(self):
        import make_objets
        cbox, cbytes, _, _ = make_objets.read(BIN)["usb"]
        points = [cbytes[i:i + 5] for i in range(0, len(cbytes), 5)]
        plastic = [p for p in points if p[4] == 255 and p[3] > 60]
        metal = [p for p in points if p[4] == 255 and p[3] == 0 and min(p[:3]) > 150]
        self.assertGreater(len(plastic), 500)                       # the body takes the theme's colour
        self.assertGreater(len(metal), 100)                         # the connector keeps its own


@unittest.skipUnless(os.name == "nt", "the kernel's code is compiled for Windows x64")
class KernelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from native_video import load_renderer
        cls.lib = load_renderer()

    def card(self, name, accent):
        box = ctypes.c_uint32()
        at = self.lib.xo_ui_card_object(icon_number(name), accent, ctypes.byref(box))
        self.assertTrue(at, name)
        w, h = box.value >> 16 & 255, box.value >> 24
        return box.value, list((ctypes.c_uint32 * (w * h)).from_address(at))

    def test_cards_in_the_themes_colour(self):
        import make_objets
        box, violet = self.card("usb", 0x8f7bff)
        cbox, cbytes, _, _ = make_objets.read(BIN)["usb"]
        self.assertEqual(box, cbox[0] | cbox[1] << 8 | cbox[2] << 16 | cbox[3] << 24)
        for i, word in enumerate(violet):
            r, g, b, d, a = cbytes[5 * i:5 * i + 5]
            self.assertEqual(word >> 24, 255 - a)
            if a:
                self.assertEqual(word >> 16 & 255, min(255, r + (d * 0x8f >> 7)))
                self.assertEqual(word & 255, min(255, b + (d * 0xff >> 7)))
        _, green = self.card("usb", 0x3fcf8e)
        self.assertNotEqual(violet, green)                          # made again for another colour
        changed = sum(1 for v, gr in zip(violet, green) if v != gr)
        self.assertLess(changed, len(violet))                       # the metal and the clear points unchanged
        _, again = self.card("usb", 0x8f7bff)
        self.assertEqual(again, violet)

    def test_only_the_cards_pictograms(self):
        box = ctypes.c_uint32()
        for name in ("file", "lock", "pause", "sun"):
            self.assertFalse(self.lib.xo_ui_card_object(icon_number(name), 0x8f7bff, ctypes.byref(box)), name)
            self.assertFalse(self.lib.xo_ui_tile_object(icon_number(name), ctypes.byref(box)), name)
        import make_ui_assets
        for name in make_ui_assets.CARD_ICONS:
            self.assertTrue(self.lib.xo_ui_tile_object(icon_number(name), ctypes.byref(box)), name)

    def test_tile_pictures_are_words(self):
        import make_objets
        box = ctypes.c_uint32()
        at = self.lib.xo_ui_tile_object(icon_number("harddisk"), ctypes.byref(box))
        _, _, tbox, tbytes = make_objets.read(BIN)["harddisk"]
        w, h = tbox[2], tbox[3]
        words = (ctypes.c_uint32 * (w * h)).from_address(at)
        for i in range(0, w * h, 97):
            r, g, b, a = tbytes[4 * i:4 * i + 4]
            self.assertEqual(words[i], (255 - a) << 24 | r << 16 | g << 8 | b)

    def test_the_arcs_tile_shows_its_object(self):
        w, h = 200, 128
        enum = (ROOT / "include/art.h").read_text(encoding="utf-8").split("enum {")[1].split("XO_ART_MOTIFS")[0]
        motifs = len(re.findall(r"XO_ART_\w+,", enum))
        self.assertEqual(motifs, 12)
        crystal, real = (ctypes.c_uint32 * (w * h))(), (ctypes.c_uint32 * (w * h))()
        self.lib.xo_art_draw(crystal, w, h, 7, 0xf0a046, 0x301020, 5, 18)                 # XO_ART_CRYSTAL
        self.lib.xo_art_draw(real, w, h, motifs + icon_number("usb"), 0xf0a046, 0x301020, 5, 18)
        self.assertNotEqual(list(crystal), list(real))
        # The left of the tile is the gradient alone (the object stands to the right), and the right holds grey
        # plastic and metal, unlike the warm gradient.
        greyish = 0
        for row in range(20, 110):
            for col in range(120, 196):
                v = real[row * w + col]
                r, g, b = v >> 16 & 255, v >> 8 & 255, v & 255
                greyish += abs(r - b) < 30 and r < 200
        self.assertGreater(greyish, 1500)
        # The corners stay rounded.
        self.assertEqual(real[0] >> 24, crystal[0] >> 24)
        self.assertGreater(real[0] >> 24, 200)
        # A pictogram without an object: the crystal, as before.
        none = (ctypes.c_uint32 * (w * h))()
        self.lib.xo_art_draw(none, w, h, motifs + icon_number("file"), 0xf0a046, 0x301020, 5, 18)
        self.assertEqual(list(none), list(crystal))


@unittest.skipUnless(os.name == "nt", "the kernel's code is compiled for Windows x64")
class PlacesTests(unittest.TestCase):
    """The user's "Dossier XENONOS": the new places first, the old ones after; the key's system files hidden in the
    browser unless Réglages says shown."""
    PROGRAMS, EMULATORS, BIOS, THEMES, LANGUAGES, SYSTEM, SAVES = range(7)

    @classmethod
    def setUpClass(cls):
        from native_video import load_renderer
        cls.lib = load_renderer()

    def start(self, tree, shown=0):
        from fat_image import FatImage
        from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, menu_goto,
                                  screen_text, snapshot)
        from usb_sim import OHCI, Simulator, UsbKey
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_menu_set_system_files(shown)
        self.addCleanup(self.lib.xo_menu_set_system_files, 0)
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.key = UsbKey(FatImage(tree))
        self.sim.devices[OHCI[1]].plug(1, self.key)
        self.lib.xo_usb_start()
        self.lib.xo_usb_poll()
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, c)))
        self.screen = lambda: [x for x in screen_text(self.lib)[:-1] if x]
        menu_goto(self.press, self.screen, "FICHIERS DE LA CLE USB")
        self.press(0x1000)
        problem = ctypes.c_uint32()
        self.lib.xo_disk_volume.restype = ctypes.c_void_p
        self.fs = self.lib.xo_disk_volume(ctypes.byref(problem))

    def press(self, buttons):
        from native_video import PadState
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def names(self):
        return [line[2:50].rstrip() for line in self.screen() if line[:2] in ("> ", "  ") and len(line) > 50]

    def place(self, which, new=False):
        folder = ctypes.c_uint32(99)
        found = (self.lib.xo_place_new if new else self.lib.xo_place)(self.fs, which, ctypes.byref(folder))
        return found, folder.value

    def cluster_of(self, path):
        from native_video import FatEntry
        folder = 0
        for name in path:
            found = ctypes.c_uint32()
            self.assertEqual(self.lib.xo_app_folder_in(self.fs, folder, name.encode(), ctypes.byref(found)), 1, name)
            folder = found.value
        return folder

    def test_the_new_places_first(self):
        tree = {"xenon.elf": b"x", "NOYAU.ELF": b"x", "REGLAGES.SAV": bytes(512), "Audio": {"a.mp3": b"x"},
                "XENONOS": {"Programmes": {"BONJOUR.XOA": b"x"}, "Emulateurs": {"NES": {"XNES.XOA": b"x"}},
                            "BIOS": {"SCPH1001.BIN": b"x"}, "Themes": {"Arc": {"THEME.TXT": b"x"}},
                            "Langues": {"EN.TXT": b"x"}, "Systeme": {"INTERFACE.DAT": b"x"},
                            "Sauvegardes": {"REGLAGES.SAV": bytes(512)}},
                "APP": {"PULSAR.XOA": b"x", "Emulator": {}, "Themes": {}, "Langues": {}}}
        self.start(tree)
        for which, path in ((self.PROGRAMS, ["XENONOS", "Programmes"]), (self.EMULATORS, ["XENONOS", "Emulateurs"]),
                            (self.BIOS, ["XENONOS", "BIOS"]), (self.THEMES, ["XENONOS", "Themes"]),
                            (self.LANGUAGES, ["XENONOS", "Langues"]), (self.SYSTEM, ["XENONOS", "Systeme"]),
                            (self.SAVES, ["XENONOS", "Sauvegardes"])):
            self.assertEqual(self.place(which), (1, self.cluster_of(path)), path)
            self.assertEqual(self.place(which, new=True), (1, self.cluster_of(path)), path)
        folder = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_app_folder(self.fs, ctypes.byref(folder)), 1)
        self.assertEqual(folder.value, self.cluster_of(["XENONOS", "Programmes"]))

    def test_an_old_key_read_as_it_is(self):
        tree = {"xenon.elf": b"x", "REGLAGES.SAV": bytes(512),
                "APP": {"PULSAR.XOA": b"x", "Emulator": {"NES": {}}, "Themes": {}, "Langues": {}}}
        self.start(tree)
        app = self.cluster_of(["APP"])
        self.assertEqual(self.place(self.PROGRAMS), (1, app))
        self.assertEqual(self.place(self.BIOS), (1, app))
        self.assertEqual(self.place(self.SYSTEM), (1, app))
        self.assertEqual(self.place(self.EMULATORS), (1, self.cluster_of(["APP", "Emulator"])))
        self.assertEqual(self.place(self.THEMES), (1, self.cluster_of(["APP", "Themes"])))
        self.assertEqual(self.place(self.LANGUAGES), (1, self.cluster_of(["APP", "Langues"])))
        self.assertEqual(self.place(self.SAVES), (1, 0))                    # The root.
        for which in range(7):
            self.assertEqual(self.place(which, new=True)[0], 0)

    def test_system_files_hidden_unless_shown(self):
        tree = {"xenon.elf": b"x", "NOYAU.ELF": b"x", "WIFI.SAV": bytes(512), "BadUpdatePayload": {}, "Content": {},
                "XENONOS": {"Programmes": {}}, "APP": {}, "CACERT.PEM": b"x", "Audio": {"a.mp3": b"x"},
                "Games": {"FAVORIS.TXT": b"x", "DERNIER.TXT": b"x", "NES": {}}, "notes.txt": b"x"}
        self.start(tree)
        self.assertEqual(sorted(self.names()), ["Audio", "Games", "notes.txt"])
        self.press(0x0002)                                              # Down to Games, then into it.
        while not self.screen()[[i for i, l in enumerate(self.screen()) if l.startswith("> ")][0]][2:].startswith("Games"):
            self.press(0x0002)
        self.press(0x1000)
        self.assertEqual(self.names(), ["NES"])                         # The favourites and the last game left out.
        self.start(tree, shown=1)
        self.assertEqual(len(self.names()), 11)                         # Everything, as before.

    def test_programs_saves_and_bios_sources(self):
        api = MAIN[MAIN.index("static u32 api_file_read("):]
        api = api[:api.index("\n}\n")]
        self.assertIn("xo_place_new(fs, XO_PLACE_BIOS, &bios)", api)
        self.assertIn("opened[serving].source == XO_DISK_KEY", api)
        saves = MAIN[MAIN.index("static u32 save_folder("):]
        saves = saves[:saves.index("\n}\n")]
        self.assertIn("kept = saves_folder(fs, save)", saves)
        for name in ("NAS.SAV", "WIFI.SAV", "REGLAGES.SAV"):
            self.assertNotIn('(fs, 0, "%s"' % name, MAIN)
        self.assertIn('#define RECENTS_HOME "XENONOS/SYSTEME"', MAIN)


class SourceTests(unittest.TestCase):
    def test_cards_draw_the_object_at_their_own_size_only(self):
        body = SHELL[SHELL.index("static u32 real_object("):]
        body = body[:body.index("\n}\n")]
        self.assertIn("f->icons == &xo_icons_big", body)
        self.assertIn("colours()->accent", body)
        self.assertEqual(SHELL.count("real_object(c, f,"), 2)          # the menu's cards, a game's card
        self.assertIn("l->motif = XO_ART_MOTIFS + icon", SHELL)

    def test_arcs_discs_and_the_top_bar_keep_their_pictograms(self):
        disc = SHELL[SHELL.index("static void arc_disc("):]
        disc = disc[:disc.index("\n}\n")]
        self.assertNotIn("real_object", disc)
        self.assertIn("xo_paint_icon", disc)

    def test_the_kernel_gives_room_and_logs(self):
        start = MAIN[MAIN.index("LITTLE static void interface_start(void)"):]
        start = start[:start.index("\n}\n")]
        self.assertIn("xo_heap_take(xo_ui_card_words * 4u, XO_OWNER_KERNEL)", start)
        self.assertIn("xo_ui_objects_room(room,", start)
        self.assertIn("OBJETS REELS OUI", start)
        self.assertIn("LU EN MS ", start)

    def test_no_64_bit_division_in_the_tiles(self):
        self.assertNotIn("long long", ART)                           # __divdi3 is not in the kernel

    def test_a_programs_first_text_ends_its_launch(self):
        # The user's "VIBRE.XOA fonctionne mais je n'ai rien à l'écran": a text program stayed behind the Arc's
        # launch face. The text page's count is noted when the program comes in front; once it moves, the
        # launch's face goes and the page is the program's text.
        run = MAIN[MAIN.index("    api_clear();\n    publish();\n    launch_text_mark();"):]
        self.assertLess(run.index("launch_text_mark();"), run.index("user_start(program"))
        self.assertIn("static void launch_text_mark(void) { launch.text = xo_console_generation(); }", MAIN)
        face = MAIN[MAIN.index("    if (ui.app) return;\n    /* V1.86.0"):]
        face = face[:face.index("u32 page = loop.app_running")]
        self.assertIn("if (launch.on && loop.app_running && xo_console_generation() != launch.text) launch_end();", face)

    def test_arc_is_the_theme_to_start_with(self):
        # "mettre le thème Arc en principal de base": what REGLAGES.SAV does not say is Arc; what it says (a
        # folder, or none for Classique) is read over it, as before.
        self.assertIn('} looks = {.wanted = "Arc"};', MAIN)
        read = MAIN[MAIN.index("u32 t = 0;                              /* V1.52.0: the theme's folder"):]
        read = read[:read.index("looks.wanted[t] = 0;")]
        self.assertIn("looks.wanted[t] = (char)data[19 + t];", read)
        self.assertTrue((ROOT / "themes/Arc/THEME.TXT").is_file())

    def test_version(self):
        self.assertRegex((ROOT / "include/version.h").read_text(encoding="utf-8"), r'#define XO_VERSION "V1\.8[6-9]\.')


if __name__ == "__main__":
    unittest.main()
