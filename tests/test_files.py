"""End-to-end on Windows x64: simulated USB key -> real USB storage code ->
real FAT32 reader -> real file browser and menu. The key and controllers are
simulated (tests/usb_sim.py, tests/fat_image.py): no Xbox hardware involved.
"""
import ctypes
import os
import re
import unittest
from pathlib import Path
from fat_image import FatImage
from native_video import VERSION  # The title's number.
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo,
                          PadState, load_renderer, screen_text, snapshot)
from usb_sim import OHCI, Simulator, UsbKey, wired_pad

ROOT = Path(__file__).resolve().parents[1]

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
        # V1.86.0: these tests see the key whole (Réglages › Personnalisation › Fichiers système : affichés).
        self.lib.xo_menu_set_system_files(1)
        self.addCleanup(self.lib.xo_menu_set_system_files, 0)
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
        menu_goto(self.press, self.lines, "FICHIERS DE LA CLE USB")
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    def entries(self):
        """(selected, name, detail) for each entry line of the browser."""
        result = []
        for line in self.lines():
            if line[:2] in ("> ", "  ") and len(line) > 50:
                result.append((line[0] == ">", line[2:50].rstrip(), line[51:].strip()))
        return result

    def test_a_programs_question_b_goes_back_to_the_section(self):
        # M125: a program chosen in the section Programmes opens at its question; B goes straight back
        # (it went back to the key's list, then B again).
        tree = dict(TREE)
        tree["COMETE.XOA"] = b"XOAP" + bytes(200)
        self.plug(tree)
        self.boot()
        names = b"COMETE.XOA".ljust(16, b"\0")
        self.lib.xo_menu_set_programs(names, None, None, 1)
        menu_goto(self.press, self.lines, "LANCER COMETE")
        state = PadState(1, A, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), 64)      # XO_ACTION_PROGRAM: the caller opens it.
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        self.assertEqual(self.lib.xo_files_open_program(b"COMETE.XOA"), 1)       # What kernel/main.c does then.
        self.assertEqual(self.lines()[0], "COMETE.XOA")
        self.assertEqual(self.lines()[-1], "A : LANCER     B : ANNULER")
        self.press(B)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section()), (MAIN, 1))
        # Chosen in the key's list instead, B goes back to the list, as before.
        self.open_browser()
        for _ in range(4):
            if self.entries() and [e for e in self.entries() if e[0]][0][1] == "COMETE.XOA":
                break
            self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[-1], "A : LANCER     B : ANNULER")
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)
        self.assertIn("DOSSIER : RACINE DE LA CLE", self.lines())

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
        self.assertEqual(self.lines()[0], "XENONOS " + VERSION)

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
        self.assertEqual(lines[:3], ["xenon.elf", "TAILLE : 3004 OCTETS", ".ELF" + "." * 59])
        self.assertEqual(lines[-1], "BAS : PAGE SUIVANTE     B : RETOUR")

    def test_the_key_is_read_several_sectors_at_a_time(self):
        import random
        rng = random.Random(11)
        data = bytes(rng.randrange(256) for _ in range(100000))
        key = self.plug({"GROS.BIN": data}, sectors_per_cluster=8)
        self.boot()
        fs = self.lib.xo_disk_volume(None)
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(fs, 0, b"GROS.BIN", ctypes.byref(entry)), 0)
        out = ctypes.create_string_buffer(100000)
        done = ctypes.c_uint32()
        before = len(key.opcodes)
        self.assertEqual(self.lib.xo_fat_read(fs, entry.cluster, entry.size, 0, out, 100000, ctypes.byref(done)), 0)
        self.assertEqual((done.value, out.raw), (100000, data))
        reads = key.opcodes[before:].count(0x28)
        self.assertLess(reads, 100000 // 8192 + 6)                  # Was 196: one for each sector.
        # The call itself, at the edges of the key.
        many = self.lib.xo_usb_storage_read_many
        block = ctypes.create_string_buffer(16 * 512 + 4)
        self.assertEqual(many(0, 16, block), 0)
        self.assertEqual(block.raw[:16 * 512], b"".join(key.image.read(i) for i in range(16)))
        self.assertEqual(block.raw[16 * 512:], bytes(4))
        last = key.image.blocks
        self.assertEqual(many(last - 2, 2, block), 0)
        for number, count in ((0, 0), (0, 17), (last - 1, 2), (last, 1), (0xffffffff, 2)):
            self.assertEqual(many(number, count, block), 1, (number, count))
        self.assertEqual(many(0, 1, None), 1)

    def test_a_refused_run_is_asked_again_once(self):
        key = self.plug({"GROS.BIN": bytes(range(256)) * 64}, sectors_per_cluster=8)
        self.boot()
        self.lib.xo_disk_volume(None)
        block = ctypes.create_string_buffer(8 * 512)
        key.bad_reads = 1
        self.assertEqual(self.lib.xo_usb_storage_read_many(40, 8, block), 0)
        self.assertEqual(block.raw, b"".join(key.image.read(40 + i) for i in range(8)))
        key.bad_reads = 2
        self.assertNotEqual(self.lib.xo_usb_storage_read_many(40, 8, block), 0)

    def test_files_of_a_kind_not_read_yet_say_so(self):
        # V1.15.0: an MP3 goes to LECTEUR.XOA (tests/test_v1150.py); V1.16.0: an M4A too; a WMA is still not read.
        # V1.19.0: an MP4 goes to VIDEO.XOA (tests/test_v1190.py); a WMV is still not read.
        self.plug({"Chanson.wma": b"ID3" + bytes(300), "FILM.WMV": bytes(10), "Notice.pdf": b"%PDF-1.4",
                   "NOTES.MP3.TXT": b"du texte", "sans point": b"du texte aussi"})
        self.boot()
        self.open_browser()
        for name, said in (("Chanson.wma", "SON WMA"), ("FILM.WMV", "VIDEO WMV"), ("Notice.pdf", "DOCUMENT PDF")):
            self.press(A)
            self.assertEqual(self.lines()[0], name)
            self.assertEqual(self.lines()[2:], [said, "XENONOS NE SAIT PAS ENCORE LIRE CE GENRE DE FICHIER.",
                                                "B : RETOUR"])
            self.press(DOWN)                                            # Not a text: no pages to turn.
            self.assertEqual(self.lines()[0], name)
            self.press(B)
            self.press(DOWN)
        self.press(A)                                                   # The ending decides, not a word inside.
        self.assertEqual(self.lines()[2], "du texte")
        self.press(B)
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[2], "du texte aussi")

    # ---- reading a text page by page
    def read(self, content, name="TEXTE.TXT"):
        self.plug({name: content}, sectors_per_cluster=2)
        self.boot()
        self.open_browser()
        self.press(A)
        return self.page()

    def page(self):
        """(lines of text, footer) of the page shown."""
        lines = [line for line in screen_text(self.lib)[:-1]]
        while lines and not lines[-1]:
            lines.pop()
        footer = lines.pop()
        body = lines[4:]
        while body and not body[-1]:
            body.pop()
        return body, footer

    def test_long_text_is_read_page_by_page_to_its_end(self):
        words = [("mot%d" % n) for n in range(4000)]
        content = " ".join(words).encode()
        body, footer = self.read(content)
        self.assertEqual(footer, "BAS : PAGE SUIVANTE     B : RETOUR")
        seen, pages = list(body), 1
        while "FIN DU FICHIER" not in footer:
            self.press(DOWN)
            body, footer = self.page()
            self.assertEqual(self.lines()[1], "TAILLE : %d OCTETS     PAGE %d" % (len(content), pages + 1))
            seen += body
            pages += 1
            self.assertLess(pages, 100)
        self.assertGreater(pages, 5)
        self.assertEqual(" ".join(seen).split(), words)             # Every word, once, in order, none cut.
        self.assertTrue(all(len(line) < self.lib.xo_console_cols() for line in seen))
        self.press(DOWN)                                            # Nothing after the end.
        self.assertEqual(self.page()[0], body)
        # Back to the start, a page at a time: the same pages again.
        back = []
        for _ in range(pages - 1):
            self.press(UP)
            back = self.page()[0] + back
        self.assertEqual(" ".join(back + body).split(), words)
        self.assertEqual(self.page()[1], "BAS : PAGE SUIVANTE     B : RETOUR")
        self.press(UP)                                              # Nothing before the start.
        self.assertEqual(self.lines()[1], "TAILLE : %d OCTETS" % len(content))
        self.press(B)
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")

    def test_other_buttons_turn_the_pages_too(self):
        content = b"\n".join(b"ligne %d" % n for n in range(200))
        body, footer = self.read(content)
        first = body[0]
        for forward, backward in ((0x0008, 0x0004), (0x0200, 0x0100), (A, UP)):    # Right/left, RB/LB, A.
            self.press(forward)
            self.assertNotEqual(self.page()[0][0], first)
            self.press(backward)
            self.assertEqual(self.page()[0][0], first)

    def test_lines_are_kept_and_long_ones_cut_between_words(self):
        cols = 64
        long_line = "un deux trois " * 10
        content = ("court\r\n\n" + long_line + "\n" + "x" * 150 + "\nfin").encode()
        body, footer = self.read(content)
        self.assertEqual(footer, "B : RETOUR")
        self.assertEqual(body[:2], ["court", ""])
        self.assertEqual(" ".join(body[2:5]).split(), long_line.split())
        self.assertTrue(all(len(line) <= cols - 1 for line in body))
        self.assertEqual("".join(body[5:8]), "x" * 150)             # No space to cut at: cut where it is full.
        self.assertEqual(body[8:], ["fin"])

    def test_both_ways_of_writing_accents(self):
        text = "\xe9t\xe9 no\xebl fa\xe7on o\xf9 d\xe9j\xe0 ma\xf1ana stra\xdfe"
        body, _ = self.read(text.encode("latin-1"))
        self.assertEqual(body, [text])

    def test_utf8_text(self):
        text = "\xe9t\xe9 no\xebl fa\xe7on o\xf9 d\xe9j\xe0 ma\xf1ana stra\xdfe"
        fancy = "\ufeff" + text + "\n\u2018a\u2019 \u201cb\u201d c\u2013d\u2014e f\u2026 5\xa0\u20ac \u2022 \u4e2d \U0001f600 fin"
        body, _ = self.read(fancy.encode("utf-8"))
        self.assertEqual(body, [text, "'a' \"b\" c-d-e f. 5 E * . . fin"])

    def test_text_cut_in_the_middle_of_a_character(self):
        body, _ = self.read("abc\xe9".encode("utf-8")[:-1])           # The file ends inside a letter.
        self.assertEqual(body, ["abc\xc3"])

    def test_a_character_across_two_readings_is_not_broken(self):
        # More than one reading of 16 384 bytes, every character two bytes long.
        content = ("\xe9" * 40 + "\n").encode("utf-8") * 500
        body, footer = self.read(content)
        seen = list(body)
        while "FIN DU FICHIER" not in footer:
            self.press(DOWN)
            body, footer = self.page()
            seen += body
        self.assertEqual(seen, ["\xe9" * 40] * 500)

    def test_empty_file(self):
        body, footer = self.read(b"")
        self.assertEqual((body, footer), ([], "B : RETOUR"))

    def test_pictures_and_sounds_are_told_by_their_names(self):
        self.plug({"A.PNG": b"x", "b.jpg": b"x", "C.JPEG": b"x", "D.WAV": b"x", "E.TXT": b"x"})
        self.boot()
        self.open_browser()
        state = PadState(1, 0, 0, 0, 0, 0, 0, 0)

        def choose(row):
            for buttons in [DOWN, 0] * row + [A]:
                state.buttons = buttons
                action = self.lib.xo_menu_input(ctypes.byref(state))
            state.buttons = 0
            self.lib.xo_menu_input(ctypes.byref(state))
            name = ctypes.cast(self.lib.xo_files_selected(), ctypes.POINTER(FatEntry)).contents.name
            self.lib.xo_files_after_picture(0)
            for _ in range(row):
                self.press(UP)
            return action, name
        header = (ROOT / "include/menu.h").read_text(encoding="utf-8")
        media = re.findall(r"XO_ACTION_\w+", header[header.index("enum { XO_ACTION_NONE"):].split("};")[0]).index(
            "XO_ACTION_MEDIA")
        self.assertEqual([choose(row) for row in range(4)],               # Picture; V1.17.0: a WAV to LECTEUR.XOA.
                         [(5, b"A.PNG"), (5, b"b.jpg"), (5, b"C.JPEG"), (media, b"D.WAV")])
        for code, text in ((7, "CETTE SORTE D'IMAGE N'EST PAS LUE."),
                           (8, "IMAGE TROP GRANDE (32 MILLIONS DE POINTS AU PLUS)"),
                           (9, "CE FICHIER N'EST PAS UN SON WAV LISIBLE"), (10, "SON NON PRIS EN CHARGE."),
                           (11, "FICHIER TROP GROS (32 MO AU PLUS)"),
                           (12, "PAS ASSEZ DE MEMOIRE LIBRE POUR CETTE IMAGE :")):          # M126.
            self.lib.xo_files_after_picture(code)
            self.assertEqual(self.lines()[1], text)
        self.lib.xo_files_after_picture(13)                          # V1.15.0: no player on the key.
        self.assertEqual(self.lines()[1:3], ["CE SON SE LIT AVEC PULSAR.XOA,", "A COPIER DANS LE DOSSIER APP DE LA CLE USB."])
        self.lib.xo_files_after_picture(14)                          # V1.19.0: no video player on the key.
        self.assertEqual(self.lines()[1:3], ["CETTE VIDEO SE LIT AVEC CINEMA.XOA,",
                                             "A COPIER DANS LE DOSSIER APP DE LA CLE USB."])
        self.lib.xo_files_after_picture(15)                          # V1.19.0: the other player waits behind.
        self.assertEqual(self.lines()[1:3], ["UN AUTRE LECTEUR ATTEND DERRIERE LE MENU :",
                                             "ARRETEZ-LE D'ABORD (BOUTON GUIDE)."])
        self.lib.xo_files_after_picture(16)                          # V1.40.0: a DVD protected.
        self.assertEqual(self.lines()[1:3], ["CE DVD EST PROTEGE CONTRE LA COPIE (CSS) :", "XENONOS NE SAIT PAS LE LIRE."])
        self.lib.xo_files_after_picture(17)                          # V1.40.0: a DVD's film not read.
        self.assertEqual(self.lines()[1:3], ["LE DEBUT DE CE FILM NE SE LIT PAS :", "DVD PROTEGE (CSS), RAYE OU ABIME ?"])
        self.lib.xo_files_after_picture(18)                          # Unknown: back to the list.
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")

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
        for code, text in ((2, "CE FICHIER N'EST PAS L'IMAGE QUE SON NOM ANNONCE"), (4, "FICHIER IMAGE INCOHERENT"),
                           (5, "ERREUR DE LECTURE DU FICHIER"),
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
