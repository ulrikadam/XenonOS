"""V1.72.0 (the user's "pour tous les émulateurs, dans le menu Réglages, ajouter une section pour les émulateurs avec
divers réglages et surtout le mapping des touches", 16 December 2026): Réglages › Émulateurs.

For each console that has an emulator: which key of the pad is each of its buttons, how large its picture is shown,
smoothed or not. The kernel does it between the pad and the emulator and between the emulator and the screen: no
emulator is built again.

- the table of each emulator's own keys, as read in its sources (kept again here: a change of one is a decision);
- the pad an emulator sees: untouched when the keys are its own; else the keys asked for; triggers; the cross, the
  sticks and the guide button never changed;
- the picture's size and smoothing; what REGLAGES.SAV keeps, and what an older file gives;
- the three pages of the menu, from the pad;
- in the kernel: only for a game, only while its picture is on the image.
Nothing here was observed on a console.
"""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import PadState, load_renderer, screen_text  # noqa: E402
from test_v1630 import FaceTests, function  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU_H = (ROOT / "include/menu.h").read_text(encoding="utf-8")
NL = chr(10)
A, B, X, Y, LB, RB, LT, RT, BACK, START, LS, RS = range(12)                 # XO_PADKEY_*.
SOURCES = 12
PAD = {"UP": 0x0001, "DOWN": 0x0002, "LEFT": 0x0004, "RIGHT": 0x0008, "START": 0x0010, "BACK": 0x0020, "LS": 0x0040,
       "RS": 0x0080, "LB": 0x0100, "RB": 0x0200, "GUIDE": 0x0400, "A": 0x1000, "B": 0x2000, "X": 0x4000, "Y": 0x8000}
BIT = {A: PAD["A"], B: PAD["B"], X: PAD["X"], Y: PAD["Y"], LB: PAD["LB"], RB: PAD["RB"], BACK: PAD["BACK"],
       START: PAD["START"], LS: PAD["LS"], RS: PAD["RS"]}
ALSO_LT, ALSO_RT = 0x10000, 0x20000
# Each console: its folder, then for each button: its name, the key its emulator reads, the key asked at first,
# the other keys its emulator reads for it too.
EMUS = [
    ("NES", [("A", A, A, 0), ("B", B, B, PAD["X"]), ("SELECT", BACK, BACK, 0), ("START", START, START, 0)]),
    ("SNES", [("B", X, A, 0), ("A", A, B, 0), ("Y", Y, X, 0), ("X", B, Y, 0), ("L", LB, LB, 0), ("R", RB, RB, 0),
              ("SELECT", BACK, BACK, 0), ("START", START, START, 0)]),
    ("N64", [("A", A, A, 0), ("B", B, B, PAD["X"]), ("Z", LT, LT, 0), ("L", LB, LB, 0), ("R", RB, RB, ALSO_RT),
             ("START", START, START, 0), ("C HAUT", Y, Y, 0)]),
    ("GB", [("A", B, B, PAD["Y"]), ("B", A, A, PAD["X"]), ("SELECT", BACK, BACK, 0), ("START", START, START, 0)]),
    ("GBC", [("A", B, B, PAD["Y"]), ("B", A, A, PAD["X"]), ("SELECT", BACK, BACK, 0), ("START", START, START, 0)]),
    ("MASTERSYSTEM", [("BOUTON 1", A, A, PAD["X"]), ("BOUTON 2", B, B, PAD["Y"]), ("PAUSE", START, START, 0)]),
    ("MEGADRIVE", [("A", X, X, 0), ("B", A, A, 0), ("C", B, B, 0), ("X", LB, LB, ALSO_LT), ("Y", Y, Y, 0),
                   ("Z", RB, RB, ALSO_RT), ("START", START, START, 0), ("MODE", BACK, BACK, 0)]),
]
NES, SNES, N64, GB, GBC, SMS, MD = range(7)


class Key(ctypes.Structure):
    _fields_ = [("text", ctypes.c_char_p), ("label", ctypes.c_char_p), ("native", ctypes.c_uint8), ("usual", ctypes.c_uint8),
                ("also", ctypes.c_uint32)]


class Console(ctypes.Structure):
    _fields_ = [("folder", ctypes.c_char_p), ("keys", ctypes.c_uint8), ("key", Key * 8)]


class Settings(ctypes.Structure):
    _fields_ = [("image", ctypes.c_uint8), ("smooth", ctypes.c_uint8), ("key", ctypes.c_uint8 * 8)]


class Kind(ctypes.Structure):
    _fields_ = [("folder", ctypes.c_char_p), ("label", ctypes.c_char_p), ("extension", ctypes.c_char_p * 4),
                ("emulator", ctypes.c_char_p)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class KeysTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def usual(self, console):
        s = Settings()
        self.lib.xo_emu_usual(console, ctypes.byref(s))
        return s

    def seen(self, console, s, buttons=0, lt=0, rt=0, lx=0, ly=0, rx=0, ry=0):
        pad = PadState(1, buttons, lt, rt, lx, ly, rx, ry)
        self.lib.xo_emu_pad(console, ctypes.byref(s), ctypes.byref(pad))
        return pad

    def test_the_table_is_each_emulator_s_own_way(self):
        self.assertEqual(self.lib.xo_emu_count(), len(EMUS))
        for index, (folder, keys) in enumerate(EMUS):
            console = Console.from_address(self.lib.xo_emu_console(index))
            self.assertEqual((console.folder.decode(), console.keys), (folder, len(keys)))
            kind = Kind.from_address(self.lib.xo_emu_kind(index))
            self.assertTrue(kind.emulator, folder)                          # A console that has an emulator.
            self.assertEqual(self.lib.xo_emu_of(self.lib.xo_emu_kind(index)), index + 1)
            for i, (text, native, usual, also) in enumerate(keys):
                key = console.key[i]
                self.assertEqual((key.text.decode(), key.native, key.usual, key.also), (text, native, usual, also), (folder, i))
                self.assertTrue(key.label.decode("latin-1"))
        self.assertIsNone(self.lib.xo_emu_console(len(EMUS)))
        self.assertEqual(self.lib.xo_emu_of(None), 0)

    def test_at_first_as_the_emulator_but_the_super_nintendo(self):
        for index, (folder, keys) in enumerate(EMUS):
            s = self.usual(index)
            self.assertEqual((s.image, s.smooth), (0, 0))
            self.assertEqual(list(s.key)[:len(keys)], [k[2] for k in keys], folder)
            self.assertEqual(self.lib.xo_emu_changed(index, ctypes.byref(s)), 0)
            self.assertEqual(self.lib.xo_emu_plain(index, ctypes.byref(s)), 0 if folder == "SNES" else 1, folder)

    def test_its_own_keys_the_pad_untouched(self):
        s = self.usual(NES)
        everything = 0xffff
        pad = self.seen(NES, s, everything, 200, 90, 1, 2, 3, 4)
        self.assertEqual((pad.buttons, pad.lt, pad.rt, pad.lx, pad.ly, pad.rx, pad.ry), (everything, 200, 90, 1, 2, 3, 4))

    def test_the_super_nintendo_laid_as_its_own_pad(self):
        s = self.usual(SNES)                                                # XSNES reads X for B, A for A, Y for Y, B for X.
        for held, given in (("A", "X"), ("B", "A"), ("X", "Y"), ("Y", "B"), ("LB", "LB"), ("RB", "RB"), ("BACK", "BACK"),
                            ("START", "START")):
            self.assertEqual(self.seen(SNES, s, PAD[held]).buttons, PAD[given], held)
        both = self.seen(SNES, s, PAD["A"] | PAD["Y"] | PAD["UP"] | PAD["GUIDE"], 7, 8, 100, 200, 300, 400)
        self.assertEqual(both.buttons, PAD["X"] | PAD["B"] | PAD["UP"] | PAD["GUIDE"])     # The cross and the guide: kept.
        self.assertEqual((both.lt, both.rt, both.lx, both.ly, both.rx, both.ry), (7, 8, 100, 200, 300, 400))

    def test_a_key_asked_for(self):
        s = self.usual(NES)
        s.key[0] = Y                                                        # The NES's A on the pad's Y.
        self.assertEqual(self.seen(NES, s, PAD["Y"]).buttons, PAD["A"])
        self.assertEqual(self.seen(NES, s, PAD["A"]).buttons, 0)            # The pad's A is no longer the NES's A,
        self.assertEqual(self.seen(NES, s, PAD["B"]).buttons, PAD["B"])     # B still is B,
        self.assertEqual(self.seen(NES, s, PAD["X"]).buttons, 0)            # and X, which XNES reads for B too, no more.
        self.assertEqual(self.seen(NES, s, PAD["LB"] | PAD["RB"]).buttons, PAD["LB"] | PAD["RB"])   # Others: untouched.
        s.key[1] = Y                                                        # Two buttons on one key: both held.
        self.assertEqual(self.seen(NES, s, PAD["Y"]).buttons, PAD["A"] | PAD["B"])

    def test_the_triggers(self):
        s = self.usual(MD)
        s.key[0] = LT                                                       # The Mega Drive's A on the left trigger.
        pad = self.seen(MD, s, 0, 200, 0)
        self.assertEqual((pad.buttons, pad.lt), (PAD["X"], 0))              # Given as X; the trigger itself no longer read.
        self.assertEqual(self.seen(MD, s, 0, 100, 0).buttons, 0)            # Held beyond 100 only.
        self.assertEqual(self.seen(MD, s, PAD["LB"]).buttons, PAD["LB"])    # The Mega Drive's X stays on LB.
        n = self.usual(N64)
        n.key[2] = RB                                                       # The N64's Z (read on the left trigger) on RB,
        n.key[4] = RT                                                       # its R on the right trigger.
        pad = self.seen(N64, n, PAD["RB"], 250, 0)
        self.assertEqual((pad.buttons, pad.lt, pad.rt), (0, 255, 0))        # Z given as a trigger held whole; LT itself: nothing.
        pad = self.seen(N64, n, 0, 0, 180)
        self.assertEqual((pad.buttons, pad.lt, pad.rt), (PAD["RB"], 0, 0))  # R given as RB.

    def test_the_picture(self):
        def shown(image, smooth, width, height, asked=(640, 480), sharp=0):
            s = Settings(image, smooth)
            w, h, keen = ctypes.c_uint32(asked[0]), ctypes.c_uint32(asked[1]), ctypes.c_uint32(sharp)
            self.lib.xo_emu_picture(ctypes.byref(s), width, height, 1280, 720, ctypes.byref(w), ctypes.byref(h), ctypes.byref(keen))
            return w.value, h.value, keen.value

        self.assertEqual(shown(0, 0, 256, 224), (640, 480, 0))              # As the emulator asks.
        self.assertEqual(shown(0, 0, 256, 224, sharp=1), (640, 480, 1))
        self.assertEqual(shown(1, 0, 256, 224), (768, 672, 1))              # Whole points: three times, as they are.
        self.assertEqual(shown(1, 0, 160, 144), (800, 720, 1))              # A Game Boy's: five times.
        self.assertEqual(shown(1, 2, 256, 224), (768, 672, 0))              # Whole points, smoothed if asked.
        self.assertEqual(shown(1, 0, 1600, 900), (1280, 720, 1))            # Never larger than the image.
        self.assertEqual(shown(2, 0, 256, 224), (960, 720, 0))              # A 4:3 screen.
        self.assertEqual(shown(3, 0, 256, 224), (1280, 720, 0))             # The whole image.
        self.assertEqual(shown(3, 1, 256, 224), (1280, 720, 1))             # Never smoothed.
        self.assertEqual(shown(0, 1, 256, 224), (640, 480, 1))
        self.assertEqual(shown(0, 2, 256, 224, sharp=1), (640, 480, 0))     # Always smoothed.

    def test_kept_and_given_back(self):
        raw = (ctypes.c_uint8 * 5)()
        for index, (folder, keys) in enumerate(EMUS):
            s = self.usual(index)
            s.image, s.smooth = 2, 1
            for i in range(len(keys)):
                s.key[i] = (i * 5 + index) % SOURCES
            self.lib.xo_emu_pack(ctypes.byref(s), raw)
            back = Settings()
            self.lib.xo_emu_unpack(index, raw, ctypes.byref(back))
            self.assertEqual((back.image, back.smooth, list(back.key)[:len(keys)]), (2, 1, list(s.key)[:len(keys)]), folder)
        zero = (ctypes.c_uint8 * 5)()                                       # An older file: the first settings.
        back = Settings(3, 2)
        self.lib.xo_emu_unpack(SNES, zero, ctypes.byref(back))
        self.assertEqual((back.image, back.smooth, list(back.key)), (0, 0, list(self.usual(SNES).key)))
        wrong = (ctypes.c_uint8 * 5)(0x80 | 3 | (3 << 2), 0xff, 0x1d, 0, 0)     # Numbers out of their range: that part as at first.
        self.lib.xo_emu_unpack(NES, wrong, ctypes.byref(back))
        self.assertEqual((back.image, back.smooth), (3, 0))
        self.assertEqual(list(back.key)[:4], [A, B, BACK, B])               # 15, 15 and 13: as at first; 1: the pad's B.

    def test_the_keys_names(self):
        self.assertEqual([self.lib.xo_emu_source_text(k).decode() for k in range(SOURCES)],
                         ["A", "B", "X", "Y", "LB", "RB", "LT", "RT", "BACK", "START", "STICK GAUCHE", "STICK DROIT"])


class MenuTests(FaceTests):
    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def number(self, start, name):
        """A name's number in the enum of include/menu.h that starts so."""
        text = MENU_H[MENU_H.index(start):]
        body = re.sub(r"/\*.*?\*/", "", text[text.index("{") + 1:text.index("};")], flags=re.S)
        return [n.strip() for n in body.split(",") if n.strip()].index(name)

    def screen(self, name):
        return self.number("enum { XO_MENU_MAIN", name)

    def action(self, name):
        return self.number("enum { XO_ACTION_NONE", name)

    def push(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def open(self):
        self.section(5)
        for _ in range(8):                                                  # Réglages: its seventh card.
            if "> EMULATEURS" in self.lines():
                break
            self.push(PAD["RIGHT"])
        self.assertIn("> EMULATEURS", self.lines())
        self.assertEqual(self.lib.xo_menu_selection(), 7)                   # V1.78.0: after Son.
        self.push(PAD["A"])
        self.assertEqual(self.lib.xo_menu_screen(), self.screen("XO_MENU_EMUS"))

    def settings(self, console):
        return Settings.from_address(self.lib.xo_menu_emu(console))

    def tearDown(self):
        for console in range(len(EMUS)):                                    # As at first, for the modules after this one.
            s = Settings()
            self.lib.xo_emu_usual(console, ctypes.byref(s))
            self.lib.xo_menu_set_emu(console, ctypes.byref(s))
        super().tearDown()

    def test_the_consoles(self):
        self.open()
        rows = [l[2:] for l in self.lines() if l.startswith(("> ", "  "))]
        self.assertEqual(rows, ["NES", "SUPER NINTENDO", "NINTENDO 64", "GAME BOY", "GAME BOY COLOR", "MASTER SYSTEM", "MEGA DRIVE"])
        self.assertEqual(self.lines()[0].strip(), "EMULATEURS")
        self.push(PAD["B"])
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()), (0, 5, 7))

    def test_a_console_s_page(self):
        self.open()
        self.push(PAD["DOWN"])
        self.push(PAD["A"])                                                 # The Super Nintendo.
        self.assertEqual(self.lib.xo_menu_screen(), self.screen("XO_MENU_EMU"))
        self.assertEqual(self.lines()[0].strip(), "SUPER NINTENDO")
        self.assertIn("> TOUCHES : D'ORIGINE", self.lines())                # Laid as its own pad, and nothing chosen yet.
        self.assertIn("  TAILLE DE L'IMAGE : COMME L'EMULATEUR", self.lines())
        self.push(PAD["DOWN"])
        self.assertEqual(self.push(PAD["RIGHT"]), self.action("XO_ACTION_SETTINGS"))        # The caller keeps it.
        self.assertIn("> TAILLE DE L'IMAGE : POINTS ENTIERS", self.lines())
        self.assertEqual(self.settings(SNES).image, 1)
        self.assertEqual(self.push(PAD["LEFT"]), self.action("XO_ACTION_SETTINGS"))
        self.assertEqual(self.push(PAD["LEFT"]), self.action("XO_ACTION_SETTINGS"))         # Round: the last one.
        self.assertIn("> TAILLE DE L'IMAGE : PLEIN ECRAN", self.lines())
        self.push(PAD["DOWN"])
        self.assertEqual(self.push(PAD["A"]), self.action("XO_ACTION_SETTINGS"))
        self.assertIn("> LISSAGE DE L'IMAGE : NON", self.lines())
        self.assertEqual(self.lib.xo_emu_changed(SNES, self.lib.xo_menu_emu(SNES)), 1)
        self.push(PAD["B"])                                                 # The list says which console is changed.
        self.assertIn("> SUPER NINTENDO : MODIFIE", self.lines())
        self.assertIn("  NES", self.lines())
        self.push(PAD["A"])
        self.push(PAD["UP"])                                                # Round: the last row.
        self.assertIn("> REMETTRE LES REGLAGES D'ORIGINE", self.lines())
        self.assertEqual(self.push(PAD["A"]), self.action("XO_ACTION_SETTINGS"))
        self.assertEqual(self.lib.xo_emu_changed(SNES, self.lib.xo_menu_emu(SNES)), 0)

    def test_the_keys(self):
        self.open()
        self.push(PAD["A"])                                                 # The NES.
        self.assertIn("> TOUCHES : D'ORIGINE", self.lines())
        self.push(PAD["A"])
        self.assertEqual(self.lib.xo_menu_screen(), self.screen("XO_MENU_EMU_KEYS"))
        self.assertEqual([l for l in self.lines() if l.startswith(("> ", "  "))], ["> A : A", "  B : B", "  SELECT : BACK", "  START : START"])
        self.assertEqual(self.push(PAD["RIGHT"]), self.action("XO_ACTION_SETTINGS"))
        self.assertIn("> A : B", self.lines())
        self.assertEqual(self.push(PAD["LEFT"]), self.action("XO_ACTION_SETTINGS"))
        self.assertEqual(self.push(PAD["LEFT"]), self.action("XO_ACTION_SETTINGS"))         # Round.
        self.assertIn("> A : STICK DROIT", self.lines())
        self.push(PAD["DOWN"])
        for _ in range(3):
            self.assertEqual(self.push(PAD["A"]), self.action("XO_ACTION_SETTINGS"))        # A: the next key.
        self.assertIn("> B : LB", self.lines())
        self.assertEqual(list(self.settings(NES).key)[:4], [RS, LB, BACK, START])
        self.assertEqual(list(self.settings(SNES).key)[:4], [A, B, X, Y])                   # Another console's: untouched.
        self.push(PAD["B"])
        self.assertEqual(self.lib.xo_menu_screen(), self.screen("XO_MENU_EMU"))
        self.assertIn("> TOUCHES : CHOISIES", self.lines())

    def test_the_pages_are_drawn(self):
        self.open()
        self.push(PAD["A"])
        self.push(PAD["A"])
        raw = self.orders(9000, 1).raw                                      # The keys' page, as the interface draws it.
        for words in (b"NES\0", b"Select\0", b"Back\0", b"Changer\0"):
            self.assertIn(words, raw)


class FormTests(unittest.TestCase):
    def test_only_a_game_only_while_its_picture_is_shown(self):
        keys = function(MAIN, "static void emu_keys(struct xo_pad_state *out) {")
        self.assertIn("if (!out || !document.game || !document.emu || !document.emu_seen) return;", keys)
        self.assertIn("if (loop.uptime_ms - document.emu_seen_ms > EMU_SEEN_MS) return;", keys)
        self.assertEqual(MAIN.count("        emu_keys(out);"), 2)           # The pad, and each player's.
        show = function(MAIN, "static u32 api_film_show(u32 points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {")
        self.assertLess(show.index("xo_emu_picture(xo_menu_emu(document.emu - 1u)"), show.index("/* Checked again here"))
        self.assertIn("    if (document.game) {                        /* V1.72.0: the game is on the image: its keys are the user's. */", show)
        self.assertIn("    document.emu = document.emu_seen = 0;       /* V1.72.0. */", function(MAIN, "static void document_forget(void) {"))
        self.assertIn("    document.emu = xo_emu_of(c->kind);", MAIN)

    def test_kept_in_the_settings_file(self):
        self.assertIn("#define SETTINGS_OLD 39u", MAIN)
        self.assertIn("#define SETTINGS_BYTES (SETTINGS_OLD + XO_EMU_MOST * XO_EMU_SAVED)", MAIN)
        load = function(MAIN, "static void settings_load(void) {")
        self.assertIn("(data[4] == 11u && length >= SETTINGS_OLD)", load)   # An older file is still read,
        self.assertIn("(data[4] == 12u && length >= SETTINGS_BYTES)", load)
        self.assertIn("xo_emu_unpack(k, data + SETTINGS_OLD + k * XO_EMU_SAVED, &asked);", load)
        write = function(MAIN, "static void settings_write(u32 quiet) {")
        self.assertIn("{'X', 'O', 'U', 'I', 15u,", write)
        self.assertIn("xo_emu_pack(xo_menu_emu(k), data + SETTINGS_OLD + k * XO_EMU_SAVED);", write)
        self.assertLessEqual(39 + 8 * 5, 496)                               # XO_SAVE_MAX.


if __name__ == "__main__":
    unittest.main()
