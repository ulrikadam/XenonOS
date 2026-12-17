"""V1.39.0 (M171): the user's "oui les 2 correction" (a film of the network drive stood still a minute; the Wi-Fi
acknowledged each frame) and "comme pour les rom de jeux partout dans lecteur reseau ajoute lb/rb pour changer de page
et X pour recherche", against the kernel's and Cinéma's own code built for the PC:

- the network drive's folders (kernel/files.c, kernel/menu.c): LB and RB, left and right too, from page to page,
  round ("PAGE 2 SUR 3"); X opens the keyboard on the screen (XO_TEXT_FILES_SEARCH), START shows only the entries
  whose name holds each word, the case and the accents aside, their pages too; B gives the whole folder back, the
  cursor on the entry it was on; another folder starts without it; nothing found is said; the page's description
  (its place, its keys); the keyboard's text is not the NAS's private one;
- Cinéma (apps/video/media.c): FFmpeg's MP4 reader no longer reads more than its 64 KiB at once while a film
  plays (ff_configure_buffers_for_index made that memory up to 16 MiB), and the tracks it does not play are left;
- at home a segment's acknowledgement waits 10 ms for the next one (kernel/sock.c): with a frame every 3 ms, as
  the Wi-Fi gives them, every other one is acknowledged; away, each one as before.
The names here are made up: never a user's files."""
import ctypes
import os
from pathlib import Path
import random
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
import test_menu  # noqa: E402
from native_video import FatEntry  # noqa: E402
from test_interface import View  # noqa: E402
from test_v1340 import SCREEN, A, B, X, START, UP, DOWN, LEFT, RIGHT, LB, RB  # noqa: E402
from test_v1340 import VIEW_BUTTONS, BUTTON_A, BUTTON_B, BUTTON_X, BUTTON_LB, BUTTON_RB  # noqa: E402
import test_v1210 as socks  # noqa: E402
import test_v1380  # noqa: E402

FILES = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
MENU_H = (ROOT / "include/menu.h").read_text(encoding="utf-8")
MEDIA = (ROOT / "apps/video/media.c").read_text(encoding="utf-8")
SOCK = (ROOT / "kernel/sock.c").read_text(encoding="utf-8")
SOCK_H = (ROOT / "include/sock.h").read_text(encoding="utf-8")
XO_TEXT_FILES_SEARCH = 6
XO_DISK_KEY, XO_DISK_NAS = 0, 3
WIDTH = 48                                          # A name's room on the text screen (64 columns less 16).

LIST = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                        ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32))
GET = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32))
WHY = ctypes.CFUNCTYPE(ctypes.c_uint32)


class FakeNas:
    """A volume as kernel/nas.c gives one (struct xo_fat with its `list`): folders by number, each a list of
    (name, directory, size, number) in the order shown."""

    def __init__(self, folders):
        self.folders = folders
        self.fs = (ctypes.c_uint8 * 4096)()
        self.callbacks = (LIST(self.list), GET(self.get), WHY(lambda: 0))
        base = ctypes.addressof(self.fs)
        ctypes.c_uint64.from_address(base + 8).value = ctypes.cast(self.callbacks[0], ctypes.c_void_p).value
        ctypes.c_uint32.from_address(base + 24).value = 1                   # Mounted.
        self.asked = 0

    def get(self, problem):
        if problem:
            problem[0] = 0
        return ctypes.addressof(self.fs)

    def list(self, _fs, directory, skip, out, most, count, more):
        self.asked += 1
        entries = self.folders.get(directory, [])
        rows = ctypes.cast(out, ctypes.POINTER(FatEntry))
        n = 0
        for name, folder, size, number in entries[skip:skip + most]:
            rows[n].name = name.encode("latin-1")
            rows[n].directory, rows[n].size, rows[n].cluster, rows[n].attributes = folder, size, number, 1
            n += 1
        count[0] = n
        more[0] = int(skip + n < len(entries))
        return 0


def a_share():
    root = [("Dossier A", 1, 0, 5)] + [("Course %02d" % i if i % 4 == 0 else "Film %02d" % i, 0, 1000 + i, 10 + i)
                                       for i in range(40)]
    return {0: root, 5: [("Un", 0, 1, 100), ("Deux", 0, 2, 101), ("Trois", 0, 3, 102)]}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class BrowserTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)

    def setUp(self):
        test_menu.MenuTests.setUp(self)
        self.nas = FakeNas(a_share())
        self.lib.xo_disk_set_nas(ctypes.cast(self.nas.callbacks[1], ctypes.c_void_p),
                                 ctypes.cast(self.nas.callbacks[2], ctypes.c_void_p))
        self.lib.xo_files_open_nas()
        self.lib.xo_menu_files()

    def tearDown(self):
        self.lib.xo_disk_select(XO_DISK_KEY)
        self.lib.xo_disk_set_nas(None, None)

    lines = test_menu.MenuTests.lines
    press = test_menu.MenuTests.press

    def rows(self):
        return [l[2:2 + WIDTH].rstrip() for l in self.lines() if l[:1] in (">", " ") and len(l) > WIDTH]

    def chosen(self):
        return next(l[2:2 + WIDTH].rstrip() for l in self.lines() if l.startswith(">"))

    def pages_line(self):
        return next(l for l in self.lines() if "LB RB : PAGE" in l)

    def search(self, text):
        self.assertEqual(self.press(X), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_typing(), self.lib.xo_menu_text_for()),
                         (SCREEN("XO_MENU_ASK_TEXT"), 1, XO_TEXT_FILES_SEARCH))
        self.assertEqual(self.lib.xo_menu_private(), 0)                     # Not the NAS's password.
        for _ in range(40):                                                 # What was there, erased.
            self.press(X)
        for ch in text:
            self.lib.xo_keyboard_type(ord(ch))
        self.assertEqual(self.press(START), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_typing()), (SCREEN("XO_MENU_FILES"), 0))

    def test_lb_and_rb_from_page_to_page_round(self):
        self.assertEqual(self.lines()[0], "LECTEUR RESEAU (LECTURE SEULE)")
        self.assertEqual(self.rows()[:2], ["Dossier A", "Course 00"])
        self.assertEqual(self.pages_line(), "PAGE 1 SUR 3   LB RB : PAGE   X : CHERCHER")
        self.assertEqual(self.lines()[-1], "A : OUVRIR     B : RETOUR")
        for button, first, page in ((RB, "Film 13", 2), (RB, "Film 27", 3), (RB, "Dossier A", 1), (LB, "Film 27", 3),
                                    (LEFT, "Film 13", 2), (RIGHT, "Film 27", 3), (RIGHT, "Dossier A", 1)):
            self.press(button)
            self.assertEqual((self.rows()[0], self.chosen()), (first, first), button)
            self.assertEqual(self.pages_line(), "PAGE %d SUR 3   LB RB : PAGE   X : CHERCHER" % page)
        self.press(LB)
        self.assertEqual(len(self.rows()), 13)                              # The last page: 41 = 14 + 14 + 13.
        self.press(DOWN)
        self.press(UP)
        self.assertEqual(self.chosen(), "Film 27")

    def test_one_page_says_no_page(self):
        self.press(A)                                                       # Into "Dossier A".
        self.assertEqual(self.rows(), ["Un", "Deux", "Trois"])
        self.assertEqual(self.pages_line(), "LB RB : PAGE   X : CHERCHER")
        self.press(RB)
        self.assertEqual(self.chosen(), "Un")

    def test_a_search_its_pages_and_back_to_the_whole_folder(self):
        self.search("course")
        self.assertIn("RECHERCHE : COURSE, 10 SUR 41", self.lines())
        self.assertEqual(self.rows(), ["Course %02d" % i for i in range(0, 40, 4)])
        self.assertEqual(self.pages_line(), "LB RB : PAGE   X : CHERCHER")
        self.assertEqual(self.lines()[-1], "A : OUVRIR     B : TOUTE LA LISTE")
        self.assertEqual(self.lib.xo_files_search_text(), b"course")
        self.press(DOWN)
        self.press(DOWN)
        self.assertEqual(self.chosen(), "Course 08")
        self.press(B)                                                       # The whole folder, on its entry.
        self.assertEqual(self.lib.xo_files_search_text(), b"")
        self.assertEqual(self.chosen(), "Course 08")
        self.assertEqual(self.pages_line(), "PAGE 1 SUR 3   LB RB : PAGE   X : CHERCHER")
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_FILES"))
        self.search("FILM")                                                 # 30 found: their own pages.
        self.assertIn("RECHERCHE : FILM, 30 SUR 41", self.lines())
        self.assertEqual(self.pages_line(), "PAGE 1 SUR 3   LB RB : PAGE   X : CHERCHER")
        self.press(RB)
        self.press(RB)
        self.assertEqual(self.rows(), ["Film 38", "Film 39"])
        for _ in range(20):                                                 # B, then B again: up and out.
            self.press(DOWN)
        self.press(B)
        self.assertEqual(self.chosen(), "Film 39")
        self.assertEqual(self.pages_line(), "PAGE 3 SUR 3   LB RB : PAGE   X : CHERCHER")

    def test_every_word_the_case_and_the_accents_aside(self):
        self.search("\xc9 film 2")                                          # "É" is not in any name.
        self.assertIn("RIEN NE CORRESPOND A LA RECHERCHE", " ".join(self.lines()))
        self.search("film 2")
        self.assertEqual(self.rows(), ["Film %02d" % i for i in range(2, 40) if i % 4 and "2" in "%02d" % i])
        self.search("   ")                                                  # Nothing typed: the whole folder.
        self.assertEqual(self.lib.xo_files_search_text(), b"")
        self.assertEqual(len(self.rows()), 14)

    def test_the_keyboard_let_go_changes_nothing(self):
        self.search("course")
        self.assertEqual(self.press(X), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_ASK_TEXT"))
        self.press(B)                                                       # The keyboard's B: let go.
        for _ in range(3):
            if self.lib.xo_menu_screen() == SCREEN("XO_MENU_FILES"):
                break
            self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_FILES"))
        self.assertEqual(self.lib.xo_files_search_text(), b"course")
        self.assertEqual(len(self.rows()), 10)

    def test_another_folder_starts_without_it(self):
        self.search("dossier")
        self.assertEqual(self.rows(), ["Dossier A"])
        self.press(A)
        self.assertEqual(self.rows(), ["Un", "Deux", "Trois"])
        self.assertEqual(self.lib.xo_files_search_text(), b"")
        self.assertFalse(any(l.startswith("RECHERCHE") for l in self.lines()))
        self.press(B)
        self.assertEqual(len(self.rows()), 14)
        self.assertFalse(any(l.startswith("RECHERCHE") for l in self.lines()))

    def test_the_page_description(self):
        v = View.from_address(self.lib.xo_view_now())
        self.assertEqual(v.place, "Lecteur r\xe9seau  \xb7  page 1 sur 3".encode("latin-1"))
        self.assertEqual((v.first, v.total, v.more), (0, 41, 1))
        keys = [(v.key[i].button, v.key[i].label.decode("latin-1")) for i in range(v.keys)]
        self.assertEqual(keys, [(BUTTON_A, "Ouvrir"), (BUTTON_X, "Chercher"),
                                (VIEW_BUTTONS | 1 << BUTTON_LB | 1 << BUTTON_RB, "Page"), (BUTTON_B, "Retour")])
        self.search("course")
        v = View.from_address(self.lib.xo_view_now())
        self.assertEqual(v.place, "Lecteur r\xe9seau  \xb7  \xab course \xbb : 10 sur 41".encode("latin-1"))
        self.assertEqual(v.key[v.keys - 1].label, b"Toute la liste")
        self.search("zzz")
        v = View.from_address(self.lib.xo_view_now())
        self.assertEqual(v.empty, "Rien ne correspond \xe0 la recherche.".encode("latin-1"))


class SourceTests(unittest.TestCase):
    def test_only_the_network_drive(self):
        body = FILES[FILES.index("u32 xo_files_input(u32 keys) {"):]
        pages = body[body.index("(keys & (XO_KEY_PREVIOUS | XO_KEY_NEXT)) && nas_here()"):]
        self.assertLess(body.index("&& nas_here()) {"), body.index("(keys & XO_KEY_MARK) &&"))
        self.assertIn("return 20;", pages[:pages.index("(keys & XO_KEY_MARK) &&")])
        self.assertIn("XO_TEXT_FILES_SEARCH,", MENU_H)                      # After the others, which keep their numbers;
        self.assertIn("XO_TEXT_WEATHER };", MENU_H)                         # V1.78.0: the weather's place after it.
        self.assertEqual(MENU.count("menu.text_for <= XO_TEXT_NAS_PASSWORD"), 2)

    def test_cinema_reads_its_own_way_again(self):
        open_at = MEDIA.index("avformat_open_input(&m.format")
        info_at = MEDIA.index("avformat_find_stream_info(m.format")
        between = MEDIA[open_at:info_at]
        self.assertIn("ffiocontext(m.io)->orig_buffer_size = TAMPON;", between)
        self.assertIn("ffiocontext(m.io)->short_seek_threshold = 32 * 1024;", between)
        self.assertIn("m.format->streams[i]->discard = AVDISCARD_ALL;", MEDIA)

    def test_ten_milliseconds(self):
        self.assertIn("#define XO_SOCK_ACK_OWED_MS 10u", SOCK_H)
        self.assertIn("now_ms - s->ack_owed_at >= XO_SOCK_ACK_OWED_MS", SOCK)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AckTests(unittest.TestCase):
    """A frame every 3 ms, as the console's Wi-Fi gave them on 9 December: every other one acknowledged."""

    class World(test_v1380.EveryOtherTests.World):
        def serve(self):
            if self.now % 3 == 0:
                super().serve()

    def transfer(self, home):
        w = self.World(self)
        w.segments = 0
        if home:
            w.lib.xo_socks_home(w.n)
        where = bytes([192, 168, 1, 20]) if home else socks.SERVER
        reply = bytes(random.Random(9).randrange(256) for _ in range(200000))
        w.listen[(where, 445)] = (reply, False)
        c = w.open("192.168.1.20" if home else "example.com", 445)
        got = bytearray()
        w.run(120000, step=1, reader=lambda: got.extend(w.receive(c)), until=lambda: len(got) == len(reply))
        self.assertEqual(bytes(got), reply)
        acks = [s for s in w.tcp_sent() if not s["data"] and s["flags"] == socks.ACK]
        return len(acks), w.segments

    def test_three_milliseconds_apart(self):
        home, segments = self.transfer(True)
        self.assertLess(home, 0.65 * segments)
        self.assertGreater(home, 0.4 * segments)
        away, segments = self.transfer(False)
        self.assertGreaterEqual(away, segments)


try:
    import test_v1190 as films
except Exception:                                   # noqa: BLE001 - its harness is Windows's
    films = None


if films is not None:
    class Counting(films.VideoKernel):
        """The bytes read in each step of the player (between two looks at its clock), once a picture is shown."""

        def __init__(self, *a, **k):
            super().__init__(*a, **k)
            self.looks, self.shown, self.steps = 0, 0, {}

        def uptime_ms(self):
            self.looks += 1
            return super().uptime_ms()

        def doc_read(self, offset, out, size):
            got = super().doc_read(offset, out, size)
            if self.shown:
                self.steps[self.looks] = self.steps.get(self.looks, 0) + got
            return got

        def gfx_present(self):
            self.shown += 1
            super().gfx_present()

    class FilmTests(films.VideoBase):
        def test_never_more_than_its_memory_at_once(self):
            """V1.38.0 read 372 KiB of mjpeg-pcm.mov and 377 KiB of hd-720.mp4 in one step (their whole film: the
            memory was twice what lies between two tracks); now 64 KiB at a time, and a packet bigger than that
            read whole, as it must be: 134 KiB at most here."""
            for name in ("mjpeg-pcm.mov", "hd-720.mp4", "anamorphique.mp4", "h264-aac.mp4", "long.mp4"):
                kernel = self.play(Counting(name, (films.VIDEOS / name).read_bytes()))
                self.assertTrue(kernel.shown, name)
                self.assertLessEqual(max(kernel.steps.values(), default=0), 3 * 65536, name)


if __name__ == "__main__":
    unittest.main()
