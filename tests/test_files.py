"""End-to-end on Windows x64: simulated USB key -> real USB storage code ->
real FAT32 reader -> real file browser and menu. The key and controllers are
simulated (tests/usb_sim.py, tests/fat_image.py): no Xbox hardware involved.
"""
import ctypes
import os
import unittest
from fat_image import FatImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo,
                          PadState, load_renderer, screen_text, snapshot)
from usb_sim import OHCI, Simulator, UsbKey, wired_pad

UP, DOWN, A, B = 0x0001, 0x0002, 0x1000, 0x2000
MAIN, FILES = 0, 5
READ_ONLY = {0x00, 0x03, 0x12, 0x25, 0x28}       # The only SCSI commands allowed.
TEXT = b"Bonjour depuis la cle USB.\r\nDeuxieme ligne.\r\n\tFin.\r\n"
TREE = {
    "BadUpdatePayload": {"default.xex": bytes(range(256)) * 4},
    "Content": {"0000000000000000": {"FFED2000": {"SAVE.DAT": b"\x00\x01binaire\xff" * 40}}},
    "xenon.elf": b"\x7fELF" + bytes(3000),
    "LISEZMOI.TXT": TEXT,
}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FilesTests(unittest.TestCase):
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
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write),
                      DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.keys = []

    def tearDown(self):
        for key in self.keys:
            self.assertLessEqual(set(key.opcodes), READ_ONLY)       # Never a write command.
            self.assertTrue(all(lba < key.image.blocks for lba in key.image.reads))
        for base in OHCI:
            self.assertEqual(self.sim.devices[base].bad_dma, [])

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def plug(self, tree=TREE, port=1, controller=1, **options):
        key = UsbKey(FatImage(tree, **options))
        self.keys.append(key)
        self.sim.devices[OHCI[controller]].plug(port, key)
        return key

    def boot(self):
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_usb_poll()
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))

    def open_browser(self):
        for _ in range(3):
            self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    def entries(self):
        """(selected, name, detail) for each entry line of the browser."""
        result = []
        for line in self.lines():
            if line[:2] in ("> ", "  ") and len(line) > 50:
                result.append((line[0] == ">", line[2:50].rstrip(), line[51:].strip()))
        return result

    # ---- storage
    def test_key_is_identified_and_started(self):
        key = self.plug()
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_console_init(ctypes.byref(self.config), self.buf, self.config.bytes, BACKGROUND)
        self.lib.xo_usb_poll()
        megabytes = key.image.blocks // 2048
        self.assertEqual(self.lines(), ["USB1 PORT 2 : APPAREIL PLEINE VITESSE",
                                        "  IDENTITE 0951:1666 CLASSE 00",
                                        "  CLE USB XENONSIM CLE DE TEST : %d MO" % megabytes])
        self.assertEqual(self.lib.xo_usb_storage_blocks(), key.image.blocks)
        self.assertNotEqual(self.lib.xo_usb_storage_generation(), 0)
        # Not ready once, sense read, then ready: the usual first answer of a key.
        self.assertEqual(key.opcodes, [0x12, 0x00, 0x03, 0x00, 0x25])
        self.assertEqual(self.sim.devices[OHCI[1]].control, 0xa4)     # Periodic + bulk lists.
        self.assertEqual(key.configured, 1)

    def test_blocks_are_read_exactly(self):
        key = self.plug(sectors_per_cluster=4, partition_start=63)
        self.boot()
        for lba in (0, 63, key.image.fat_lba, key.image.data_lba, key.image.blocks - 1):
            out = ctypes.create_string_buffer(514)
            out[512:514] = b"\xa5\xa5"
            self.assertEqual(self.lib.xo_usb_storage_read(lba, out), 0)
            self.assertEqual(out.raw[:512], key.image.sectors.get(lba, bytes(512)))
            self.assertEqual(out.raw[512:], b"\xa5\xa5")
        before = len(key.opcodes)
        self.assertNotEqual(self.lib.xo_usb_storage_read(key.image.blocks, out), 0)
        self.assertNotEqual(self.lib.xo_usb_storage_read(0xffffffff, out), 0)
        self.assertNotEqual(self.lib.xo_usb_storage_read(0, None), 0)
        self.assertEqual(len(key.opcodes), before)                    # Refused before any command.

    def test_refused_read_is_retried_once(self):
        key = self.plug()
        self.boot()
        out = ctypes.create_string_buffer(512)
        key.bad_reads = 1
        self.assertEqual(self.lib.xo_usb_storage_read(0, out), 0)
        self.assertEqual(out.raw, key.image.sectors[0])
        self.assertEqual(key.opcodes[-3:], [0x28, 0x03, 0x28])
        self.assertIn((0x02, 1, 0x81, 0), key.requests)               # Stall cleared on the IN endpoint.
        key.bad_reads = 2
        self.assertNotEqual(self.lib.xo_usb_storage_read(0, out), 0)
        self.assertEqual(self.lib.xo_usb_storage_read(0, out), 0)     # Usable again afterwards.

    def test_silent_key_times_out_and_is_dropped(self):
        key = self.plug()
        key.silent = True
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_usb_poll()
        self.assertRegex(self.lines()[-1], r"^  ECHEC CLE USB : 0000[0-9A-F]{4}$")
        self.assertEqual(self.lib.xo_usb_storage_generation(), 0)
        self.assertEqual(self.sim.devices[OHCI[1]].control, 0x84)     # Bulk list off again.
        self.assertLess(self.sim.time, 20000)

    def test_unplug_and_replug_changes_generation(self):
        self.plug()
        self.boot()
        first = self.lib.xo_usb_storage_generation()
        self.sim.devices[OHCI[1]].unplug(1)
        self.lib.xo_usb_poll()
        self.assertEqual(self.lib.xo_usb_storage_generation(), 0)
        self.assertEqual(self.sim.devices[OHCI[1]].control, 0x84)
        self.assertNotEqual(self.lib.xo_usb_storage_read(0, ctypes.create_string_buffer(512)), 0)
        self.plug({"AUTRE.TXT": b"autre cle"}, port=2)
        self.lib.xo_usb_poll()
        self.assertNotIn(self.lib.xo_usb_storage_generation(), (0, first))

    def test_pad_and_key_work_together(self):
        key = self.plug()
        pad = wired_pad()
        self.sim.devices[OHCI[1]].plug(3, pad)
        self.boot()
        out = ctypes.create_string_buffer(512)
        for lba in range(40):
            self.assertEqual(self.lib.xo_usb_storage_read(lba, out), 0)
        pad.reports.append(bytes([0x00, 0x14, 0x00, 0x10]) + bytes(16))
        self.sim.delay(1)
        self.assertEqual(self.lib.xo_usb_poll_pad(), 1)
        self.assertEqual(self.lib.xo_usb_storage_read(key.image.data_lba, out), 0)
        self.assertEqual(self.sim.devices[OHCI[1]].control, 0xa4)

    # ---- browser
    def test_browse_folders_and_back(self):
        self.plug()
        self.boot()
        self.open_browser()
        lines = self.lines()
        self.assertEqual(lines[:2], ["FICHIERS DE LA CLE USB", "DOSSIER : RACINE DE LA CLE"])
        self.assertEqual(self.entries(), [(True, "BadUpdatePayload", "<DOSSIER>"),
                                          (False, "Content", "<DOSSIER>"),
                                          (False, "xenon.elf", "3004"),
                                          (False, "LISEZMOI.TXT", str(len(TEXT)))])
        self.assertEqual(lines[-1], "A : OUVRIR     B : RETOUR")
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : Content")
        self.press(A)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : FFED2000")
        self.assertEqual(self.entries(), [(True, "SAVE.DAT", "400")])
        for expected in ("DOSSIER : 0000000000000000", "DOSSIER : Content", "DOSSIER : RACINE DE LA CLE"):
            self.press(B)
            self.assertEqual(self.lines()[1], expected)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.assertEqual(self.lines()[0], "XENONOS M35")

    def test_view_text_and_binary_files(self):
        self.plug()
        self.boot()
        self.open_browser()
        for _ in range(3):
            self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines(), ["LISEZMOI.TXT", "TAILLE : %d OCTETS" % len(TEXT),
                                        "Bonjour depuis la cle USB.", "Deuxieme ligne.", " Fin.",
                                        "B : RETOUR"])
        self.press(A)                                               # Ignored while viewing.
        self.press(B)
        self.assertEqual(self.entries()[3][0], True)                # Cursor kept on the file.
        self.press(UP)
        self.press(A)
        lines = self.lines()
        self.assertEqual(lines[:3], ["xenon.elf", "TAILLE : 3004 OCTETS", ".ELF" + "." * 60])
        self.assertEqual(lines[-2:], ["(DEBUT DU FICHIER SEULEMENT)", "B : RETOUR"])
        self.assertLessEqual(len(lines), 2 + 12 + 2)

    def test_paging_through_a_large_folder(self):
        tree = {"Photo de vacances %02d.jpg" % i: bytes(i) for i in range(33)}
        self.plug(tree, sectors_per_cluster=2)
        self.boot()
        self.open_browser()
        self.assertEqual(len(self.entries()), 14)
        self.assertIn("ELEMENTS 1 A 14, LA SUITE EN DESCENDANT", self.lines())
        for _ in range(14):
            self.press(DOWN)
        self.assertEqual(self.entries()[0], (True, "Photo de vacances 14.jpg", "14"))
        self.assertIn("ELEMENTS 15 A 28, LA SUITE EN DESCENDANT", self.lines())
        for _ in range(14 + 4):
            self.press(DOWN)
        self.assertEqual(len(self.entries()), 5)
        self.assertEqual(self.entries()[-1], (True, "Photo de vacances 32.jpg", "32"))
        self.assertIn("ELEMENTS 29 A 33", self.lines())
        self.press(DOWN)                                            # Already at the end.
        self.assertEqual(self.entries()[-1][0], True)
        for _ in range(5):
            self.press(UP)
        self.assertEqual(self.entries()[-1], (True, "Photo de vacances 27.jpg", "27"))
        for _ in range(40):
            self.press(UP)
        self.assertEqual(self.entries()[0], (True, "Photo de vacances 00.jpg", "0"))

    def test_pictures_are_handed_to_the_viewer(self):
        self.plug({"PHOTO.BMP": b"BM" + bytes(200), "NOTES.TXT": b"texte"})
        self.boot()
        self.open_browser()
        state = PadState(1, A, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), 5)     # XO_ACTION_PICTURE
        selected = ctypes.cast(self.lib.xo_files_selected(), ctypes.POINTER(FatEntry)).contents
        self.assertEqual((selected.name, selected.size), (b"PHOTO.BMP", 202))
        # Shown or stopped: straight back to the list, cursor unchanged.
        self.lib.xo_files_after_picture(0)
        self.assertEqual(self.entries(), [(True, "PHOTO.BMP", "202"), (False, "NOTES.TXT", "5")])
        self.assertEqual(self.lib.xo_files_selected(), None)
        # A problem is explained, then B returns to the list.
        for code, text in ((2, "CE FICHIER N'EST PAS UNE IMAGE BMP"), (4, "FICHIER IMAGE INCOHERENT"),
                           (5, "ERREUR DE LECTURE DE L'IMAGE"),
                           (6, "IMAGE TROP GRANDE (4096 PIXELS DE COTE AU PLUS)")):
            self.lib.xo_files_after_picture(code)
            self.assertEqual(self.lines(), ["PHOTO.BMP", text, "B : RETOUR"])
        self.lib.xo_files_after_picture(3)
        self.assertEqual(self.lines()[1:3], ["FORMAT D'IMAGE NON PRIS EN CHARGE.",
                                             "SEULS LES BMP NON COMPRESSES 8, 24 OU 32 BITS SONT LUS."])
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        self.press(B)
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")

    def test_no_key_then_retry(self):
        self.boot()
        self.open_browser()
        self.assertEqual(self.lines(), ["FICHIERS DE LA CLE USB", "AUCUNE CLE USB LISIBLE N'EST BRANCHEE",
                                        "A : REESSAYER     B : RETOUR"])
        self.plug()
        self.lib.xo_usb_poll()
        self.press(A)
        self.assertEqual(len(self.entries()), 4)
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)

    def test_key_removed_while_browsing(self):
        self.plug()
        self.boot()
        self.open_browser()
        self.press(DOWN)
        self.sim.devices[OHCI[1]].unplug(1)
        self.lib.xo_usb_poll()
        self.press(A)                                               # Enter CONTENT: key is gone.
        self.assertIn("AUCUNE CLE USB LISIBLE N'EST BRANCHEE", self.lines())
        self.plug({"NOUVEAU.TXT": b"nouvelle cle"}, port=2)
        self.lib.xo_usb_poll()
        self.press(A)
        self.assertEqual(self.entries(), [(True, "NOUVEAU.TXT", "12")])   # The new key's root.
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DE LA CLE")

    def test_unreadable_formats_are_explained(self):
        key = self.plug()
        key.image.sectors[0] = bytes(512)
        self.boot()
        self.open_browser()
        self.assertEqual(self.lines()[1], "AUCUNE PARTITION FAT32 SUR LA CLE")
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)

    def test_deep_folders_stop_at_the_limit(self):
        tree = {"SUITE.TXT": b"x"}
        for level in range(12, 0, -1):
            tree = {"N%02d" % level: tree}
        self.plug(tree)
        self.boot()
        self.open_browser()
        for _ in range(12):
            self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : N07")           # Seven levels entered.
        self.assertEqual(self.entries(), [(True, "N08", "<DOSSIER>")])
        for _ in range(7):
            self.press(B)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DE LA CLE")


if __name__ == "__main__":
    unittest.main()
