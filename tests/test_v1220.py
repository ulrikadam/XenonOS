"""V1.22.0 (M154): the programs' folder APP, their names and pictograms, the mouse in the players.

The user, 7 December 2026: "les app que l'on crée comme le lecteur audio, vidéo et internet il faut leur
trouver un nom" (then Pulsar, Cinéma, Boussole), "pour la hiérarchie dans la clé il faut un dossier APP
(tous les .XOA) et l'onglet programme les voit tout seul", "si possible un picto (icon) des programmes",
"la souris fonctionne très bien dans l'OS mais pas dans les app". Here:
- the build names the three programs as the user did (sources.txt's "nom"), the others keep their folder's;
- every program carries its pictogram and its name in a section never loaded (scripts/make_icones.py), read
  back from the files as built, and by the kernel's own reader (kernel/app.c, xo_app_icon) from a simulated
  key, damaged files included;
- the kernel looks for a program in APP first, then at the root: the browser's question, the players,
  the menu's section (its labels and pictograms);
- a program's save beside it, else at the key's root;
- the players read the mouse as their buttons; the kernel answers it empty to the player behind.
The browser's own layout, forms, pictures and mouse: tests/test_navigue.py."""
import ctypes
import random
import re
import struct
import subprocess
import sys
import unittest
from pathlib import Path

from fat_image import FatImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo, PadState,
                          load_renderer, menu_goto, screen_text, snapshot)
from usb_sim import OHCI, Simulator, UsbKey

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import build  # noqa: E402
import make_icones  # noqa: E402

A = 0x1000
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
ICON_BYTES = 8 + 24 + 96 * 96 // 2 + 40 * 40 // 2


def sections(data):
    """{name: (kind, flags, offset, size)} of an ELF32 big-endian file."""
    shoff, = struct.unpack(">I", data[32:36])
    count, names = struct.unpack(">HH", data[48:52])
    table = [struct.unpack(">10I", data[shoff + i * 40: shoff + i * 40 + 40]) for i in range(count)]
    strings = table[names][4]
    out = {}
    for s in table:
        name = data[strings + s[0]: data.index(b"\0", strings + s[0])].decode("latin-1")
        out[name] = (s[1], s[2], s[4], s[5])
    return out


class NamesAndPicturesTests(unittest.TestCase):
    def test_the_users_names(self):
        self.assertEqual(build.app_name(ROOT / "apps/lecteur"), "PULSAR")
        self.assertEqual(build.app_name(ROOT / "apps/video"), "CINEMA")
        self.assertEqual(build.app_name(ROOT / "apps/navigue"), "BOUSSOLE")
        self.assertEqual(build.app_name(ROOT / "apps/comete"), "COMETE")
        for name in ("PULSAR", "CINEMA", "BOUSSOLE", "COMETE"):
            self.assertTrue((ROOT / "build" / (name + ".XOA")).is_file(), name)

    def test_the_pictograms_are_the_scripts(self):
        done = subprocess.run([sys.executable, str(ROOT / "scripts/make_icones.py"), "--verifie"], capture_output=True)
        self.assertEqual(done.returncode, 0, done.stdout)
        programs = sorted(p.name for p in (ROOT / "apps").iterdir() if (p / "main.c").is_file())
        self.assertEqual(programs, sorted(make_icones.DRAWINGS))       # Each program has one.

    def test_each_program_carries_its_own(self):
        for folder, label in make_icones.LABELS.items():
            name = build.app_name(ROOT / "apps" / folder)
            data = (ROOT / "build" / (name + ".XOA")).read_bytes()
            kind, flags, offset, size = sections(data)[".xo_icone"]
            with self.subTest(folder=folder):
                self.assertEqual((kind, flags, size), (1, 0, ICON_BYTES))         # PROGBITS, never loaded.
                self.assertEqual(data[offset:offset + ICON_BYTES], make_icones.section(folder))
                self.assertEqual(data[offset + 8:offset + 32].rstrip(b"\0").decode("latin-1"), label)
        self.assertEqual(make_icones.LABELS["lecteur"], "Pulsar")
        self.assertEqual(make_icones.LABELS["video"], "Cinéma")
        self.assertEqual(make_icones.LABELS["navigue"], "Boussole")

    def test_drawn_and_not_empty(self):
        for folder in make_icones.DRAWINGS:
            data = make_icones.section(folder)
            big, small = data[32:32 + 4608], data[32 + 4608:]
            lit = sum((b >> 4 > 0) + (b & 15 > 0) for b in big)
            self.assertGreater(lit, 96 * 96 // 10, folder)               # Something to see,
            self.assertLess(lit, 96 * 96 * 7 // 10, folder)              # not a block.
            self.assertGreater(sum((b >> 4 > 0) + (b & 15 > 0) for b in small), 40 * 40 // 10, folder)


class KeyTests(unittest.TestCase):
    """The kernel's own code on a simulated key: APP first, then the root; the pictograms read back."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def start(self, tree, **image):
        s, c = snapshot(1280, 720, 1280), Config()
        # V1.86.0: these tests see the key whole (Réglages › Personnalisation › Fichiers système : affichés).
        self.lib.xo_menu_set_system_files(1)
        self.addCleanup(self.lib.xo_menu_set_system_files, 0)
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.key = UsbKey(FatImage(tree, **image))
        self.sim.devices[OHCI[1]].plug(1, self.key)
        self.lib.xo_usb_start()
        self.lib.xo_usb_poll()
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, c)))
        menu_goto(self.press, lambda: [x for x in screen_text(self.lib)[:-1] if x], "FICHIERS DE LA CLE USB")
        self.press(A)
        problem = ctypes.c_uint32()
        self.lib.xo_disk_volume.restype = ctypes.c_void_p
        self.fs = self.lib.xo_disk_volume(ctypes.byref(problem))

    def tearDown(self):
        if hasattr(self, "key"):
            self.assertLessEqual(set(self.key.opcodes), {0x00, 0x03, 0x12, 0x25, 0x28})  # Read only.

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def locate(self, name):
        entry, where = FatEntry(), ctypes.c_uint32(99)
        found = self.lib.xo_app_locate(self.fs, name, ctypes.byref(entry), ctypes.byref(where))
        return found, where.value, entry

    def test_app_first_then_the_root(self):
        pulsar = (ROOT / "build/PULSAR.XOA").read_bytes()
        bonjour = (ROOT / "build/BONJOUR.XOA").read_bytes()
        self.start({"BONJOUR.XOA": bonjour, "PULSAR.XOA": b"old", "app": {"PULSAR.XOA": pulsar, "COMETE.SAV": bytes(512)}})
        folder = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_app_folder(self.fs, ctypes.byref(folder)), 1)      # Whatever its case.
        found, where, entry = self.locate(b"PULSAR.XOA")
        self.assertEqual((found, where, entry.size), (0, folder.value, len(pulsar)))     # APP's, not the root's.
        found, where, entry = self.locate(b"bonjour.xoa")
        self.assertEqual((found, where, entry.size), (0, 0, len(bonjour)))              # Else the root's.
        self.assertNotEqual(self.locate(b"CINEMA.XOA")[0], 0)
        # The browser's question, from the menu's card: in APP, then at the root.
        self.assertEqual(self.lib.xo_files_open_program(b"PULSAR.XOA"), 1)
        self.assertEqual(self.lib.xo_files_directory(), folder.value)
        self.assertEqual(self.lib.xo_files_open_program(b"BONJOUR.XOA"), 1)
        self.assertEqual(self.lib.xo_files_directory(), 0)
        self.assertEqual(self.lib.xo_files_open_program(b"CHRONO.XOA"), 0)

    def test_without_app_or_with_a_file_of_that_name(self):
        bonjour = (ROOT / "build/BONJOUR.XOA").read_bytes()
        for tree in ({"BONJOUR.XOA": bonjour}, {"BONJOUR.XOA": bonjour, "APP": b"not a folder"},
                     {"BONJOUR.XOA": bonjour, "APPS": {"BONJOUR.XOA": b"x"}}):
            with self.subTest(tree=list(tree)):
                self.start(tree)
                folder = ctypes.c_uint32()
                self.assertEqual(self.lib.xo_app_folder(self.fs, ctypes.byref(folder)), 0)
                self.assertEqual(self.locate(b"BONJOUR.XOA")[:2], (0, 0))
                self.assertEqual(self.lib.xo_files_open_program(b"BONJOUR.XOA"), 1)

    def icon(self, name):
        entry, where = FatEntry(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_app_locate(self.fs, name, ctypes.byref(entry), ctypes.byref(where)), 0, name)
        out = (ctypes.c_uint8 * ICON_BYTES)()
        return self.lib.xo_app_icon(self.fs, ctypes.byref(entry), out), bytes(out)

    def test_the_pictograms_read_by_the_kernel(self):
        built = {build.app_name(ROOT / "apps" / f) + ".XOA": f for f in make_icones.LABELS}
        self.start({"APP": {n: (ROOT / "build" / n).read_bytes() for n in built}}, sectors_per_cluster=8)
        for name, folder in built.items():
            got, data = self.icon(name.encode())
            self.assertEqual((got, data), (1, make_icones.section(folder)), name)

    def test_damaged_programs_give_no_pictogram(self):
        good = (ROOT / "build/BONJOUR.XOA").read_bytes()
        offset = sections(good)[".xo_icone"][2]
        shoff = struct.unpack(">I", good[32:36])[0]
        chance = random.Random(1220)
        damaged = {"VIDE.XOA": b"", "COURT.XOA": good[:40], "SANS.XOA": good[:offset]}
        for k in range(60):
            data = bytearray(good)
            for _ in range(chance.randint(1, 6)):
                at = chance.choice([chance.randrange(52), shoff + chance.randrange(len(good) - shoff),
                                    offset + chance.randrange(16)])
                data[at] = chance.randrange(256)
            damaged["A%d.XOA" % k] = bytes(data)
        wrong = bytearray(good)
        wrong[offset + 31] = 0x41                                       # Its name not ended.
        damaged["NOM.XOA"] = bytes(wrong)
        wrong = bytearray(good)
        wrong[offset + 5] = 64                                          # Another size.
        damaged["TAILLE.XOA"] = bytes(wrong)
        wrong = bytearray(good)
        wrong[offset + 7] = 1                                           # Not the zero of its header.
        damaged["ZERO.XOA"] = bytes(wrong)
        wrong = bytearray(good)
        wrong[48:50] = (9999).to_bytes(2, "big")                        # Too many sections.
        damaged["TROP.XOA"] = bytes(wrong)
        self.start({"APP": damaged})
        for name, data in damaged.items():
            with self.subTest(name=name):
                got, out = self.icon(name.encode())
                if got:                                                 # Only ever a well-made one.
                    self.assertEqual(out[:8], b"XOIC\x01\x60\x28\x00")
                    self.assertEqual(out[31], 0)
                if name in ("VIDE.XOA", "COURT.XOA", "SANS.XOA", "NOM.XOA", "TAILLE.XOA", "TROP.XOA", "ZERO.XOA"):
                    self.assertEqual(got, 0)


class MenuTests(unittest.TestCase):
    """The section Programmes: each card's label and pictogram as the program gives them."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_labels_and_pictograms(self):
        s, c = snapshot(1280, 720, 1280), Config()
        # V1.86.0: these tests see the key whole (Réglages › Personnalisation › Fichiers système : affichés).
        self.lib.xo_menu_set_system_files(1)
        self.addCleanup(self.lib.xo_menu_set_system_files, 0)
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), buf, c.bytes, BACKGROUND)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, c)))
        names = b"".join(n.ljust(16, b"\0") for n in (b"CINEMA.XOA", b"COMETE.XOA", b"AUTRE.XOA"))
        labels = b"".join(n.ljust(24, b"\0") for n in ("Cin\xe9ma".encode("latin-1"), b"", b""))
        pictures = (ctypes.c_uint8 * (96 * 96 // 2 + 40 * 40 // 2) * 2)()
        table = (ctypes.c_void_p * 3)(ctypes.addressof(pictures[0]), ctypes.addressof(pictures[1]), None)
        self.lib.xo_menu_set_programs(names, labels, table, 3)
        self.assertEqual(self.lib.xo_menu_entry_label(1, 0), "Cin\xe9ma".encode("latin-1"))   # Its own name,
        self.assertEqual(self.lib.xo_menu_entry_label(1, 2), b"Autre")                        # else the file's.
        self.assertEqual(self.lib.xo_menu_entry_picture(1, 0, 96), ctypes.addressof(pictures[0]))
        self.assertEqual(self.lib.xo_menu_entry_picture(1, 1, 40), ctypes.addressof(pictures[1]) + 4608)
        self.assertIsNone(self.lib.xo_menu_entry_picture(1, 1, 28))   # Not a card's size.
        self.assertIsNone(self.lib.xo_menu_entry_picture(1, 2, 96))   # None given.
        self.assertIsNone(self.lib.xo_menu_entry_picture(0, 0, 96))   # Not the programs' section.
        self.assertIsNone(self.lib.xo_menu_entry_picture(1, 3, 96))   # "All the files".


class FormTests(unittest.TestCase):
    def test_the_players_and_their_files(self):
        for f, name in (("open_media", "PULSAR.XOA"), ("open_video", "CINEMA.XOA")):
            body = MAIN[MAIN.index("static void %s(void) {" % f):]
            body = body[:body.index("\n}\n")]
            self.assertIn('xo_app_locate(key, "%s", &player, &where)' % name, body)
            self.assertIn("run_program(key, &player, XO_DISK_KEY, where, 1);", body)
            self.assertNotIn("xo_app_find(key, 0,", body)

    def test_the_mouse_in_the_players(self):
        video = (ROOT / "apps/video/main.c").read_text(encoding="utf-8")
        appuis = video[video.index("static u32 appuis(void) {"):]
        appuis = appuis[:appuis.index("\n}\n")]
        for word in ("xo->mouse(&m)", "maintenant |= XO_PAD_A", "maintenant |= XO_PAD_B", "nouveaux |= XO_PAD_UP"):
            self.assertIn(word, appuis)
        lecteur = (ROOT / "apps/lecteur/main.c").read_text(encoding="utf-8")
        pressed = lecteur[lecteur.index("static u32 pressed_now(u32 *held) {"):]
        pressed = pressed[:pressed.index("\n}\n")]
        for word in ("kernel->mouse(&mouse)", "now |= XO_PAD_A", "now |= XO_PAD_B", "pressed |= XO_PAD_UP"):
            self.assertIn(word, pressed)

    def test_the_cards_draw_a_programs_own(self):
        shell = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
        card = shell[shell.index("static void card("):]
        card = card[:card.index("\n}\n")]
        self.assertIn("xo_menu_entry_picture(section, entry, f->icons->size)", card)
        self.assertIn("xo_paint_mask(c,", card)
        self.assertIn("program_icons = (u8 *)xo_heap_take(XO_MENU_PROGRAMS_MOST * ICON_BYTES, XO_OWNER_KERNEL);", MAIN)
        self.assertEqual(re.findall(r"#define XO_MENU_PROGRAMS_MOST (\d+)u",
                                    (ROOT / "include/menu.h").read_text(encoding="utf-8")), ["10"])


if __name__ == "__main__":
    unittest.main()
