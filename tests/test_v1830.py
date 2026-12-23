"""V1.83.0 (the user's "il faut créer le système de carte mémoire et le système de reprise comme pour NES et SNES",
18 December 2026: before the picture's fix V1.82.8 goes on the key, PS1.XOA keeps its memory card and the whole
machine, as XNES and XSNES keep theirs).

- a game's state of up to 8 MiB (services of version 20; PS1.XOA's are 1 to 2 MiB packed), 1 MiB before;
- the PlayStation disc in the drive kept for as a game of Jeux: its number read in its SYSTEM.CNF (kernel/games.c
  xo_games_disc_number, compiled as it stands, against the BOOT lines discs have), its files in the Saves folder of
  the key's PlayStation folder, the question "Reprendre / Nouvelle partie" when a state is kept (kernel/menu.c,
  compiled as it stands), what kernel/main.c does of it, read in its source;
- the picture a film kept for the screen's blank (V1.82.8) dropped when the program draws something else.
PS1.XOA's card is tried on the PC by emulateurs/playstation/essais/essai_carte.py, its state by a trial that
needs a game (kept private). Nothing here was observed on a console: the card a game writes, the state kept when
the game ends and taken up the next time, the time the key takes, are the console's to say.
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from dvd_sim import IsoImage  # noqa: E402
from native_video import load_renderer  # noqa: E402
from test_disc_copy import Bench  # noqa: E402
from test_v1280 import ACTION, SCREEN  # noqa: E402
from test_v1770 import View  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
APP = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
NL = chr(10)
A, B, X = 0x1000, 0x2000, 0x4000


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class ServicesTests(unittest.TestCase):
    def test_states_of_8_mib_with_version_20(self):
        self.assertIn("#define XO_API_VERSION 23u", APP)
        self.assertIn("20 a game's\n                                         * state of up to 8 MiB (V1.83.0)", APP)
        self.assertIn("#define XO_GAME_STORE_MOST (8u << 20)     /* Version 20 (V1.83.0); 1 MiB before. */", APP)
        self.assertIn("up to 8 MiB, where a kernel\n     * before it refuses more than 1 MiB, `room` too", APP)
        user = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
        self.assertIn("if (a > XO_GAME_BATTERY || !c || c > XO_GAME_STORE_MOST) return 0;", user)     # Both services.
        store = function(MAIN, "static u32 api_game_store(u32 kind, u32 data, u32 bytes) {")
        self.assertIn("bytes > XO_GAME_STORE_MOST) return 1;", store)
        self.assertIn("u8 *copy = xo_heap_take(bytes, XO_OWNER_KERNEL);", store)       # 8 MiB of the kernel's heap.
        sim = (ROOT / "sdk/simulateur/sim.c").read_text(encoding="utf-8")
        self.assertIn("if (bytes > XO_GAME_STORE_MOST) return 1;", sim)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))     # V1.84.0 since.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DiscNumberTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def number(self, text, room=64):
        out = ctypes.create_string_buffer(room)
        n = self.lib.xo_games_disc_number(text, len(text), out, room)
        self.assertEqual(n, len(out.value))
        return out.value.decode("latin-1")

    def test_the_numbers_discs_give(self):
        self.assertEqual(self.number(b"BOOT = cdrom:\\SLES_123.45;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFFF0\r\n"), "SLES-12345")
        self.assertEqual(self.number(b"BOOT=cdrom:\\SCUS_234.56;1\n"), "SCUS-23456")
        self.assertEqual(self.number(b"boot = cdrom:\\slps_012.34;1\n"), "SLPS-01234")      # Any case: its own.
        self.assertEqual(self.number(b"  BOOT\t=\tcdrom:SLUS_003.45;1 arg\n"), "SLUS-00345")
        self.assertEqual(self.number(b"BOOT = cdrom0:\\GAME\\SLES_004.56;1\n"), "SLES-00456")
        self.assertEqual(self.number(b"TCB = 4\nBOOT = cdrom:\\SCES_000.07;1"), "SCES-00007")    # Not the first line.
        self.assertEqual(self.number(b"BOOT = cdrom:\\PSX.EXE;1\n"), "PSX-EXE")                # Another name: itself.
        self.assertEqual(self.number(b"BOOT = cdrom:\\MAIN_1.EXE;1\n"), "MAIN_1-EXE")

    def test_nothing_without_a_believable_name(self):
        for text in (b"", b"TCB = 4\n", b"BOOT2 = cdrom0:\\SLUS_567.89;1\n", b"BOOT = \n", b"BOOT cdrom:\\SLES_123.45;1\n",
                     b"BOOT = cdrom:\\" + b"A" * 33 + b";1\n", b"BOOT = cdrom:\\SL$S_123.45;1\n", b"BOOT = cdrom:\\;1\n"):
            self.assertEqual(self.number(text), "", text)
        self.assertEqual(self.number(b"BOOT = cdrom:\\SLES_123.45;1\n", room=32), "")        # 33 bytes of room at least.
        self.assertEqual(self.number(b"BOOT = cdrom:\\" + b"A" * 32 + b";1\n"), "A" * 32)
        # Cut where it was read: what is there is taken, never past its length.
        text = b"BOOT = cdrom:\\SLES_123.45;1\n"
        out = ctypes.create_string_buffer(64)
        self.assertEqual((self.lib.xo_games_disc_number(text, 20, out, 64), out.value), (6, b"SLES_1"))    # Another name.
        self.assertEqual((self.lib.xo_games_disc_number(text, 25, out, 64), out.value), (10, b"SLES-12345"))

    def test_the_question_when_its_game_is_kept(self):
        bench = Bench(self.lib, IsoImage({"SYSTEM.CNF": b"BOOT = cdrom:\\SLES_123.45;1\r\n"}))
        self.addCleanup(bench.close)
        lib = self.lib
        for _ in range(4):
            if lib.xo_menu_screen() == SCREEN("XO_MENU_MAIN"):
                break
            bench.press(B)
        lib.xo_menu_ask_resume()
        self.assertEqual(lib.xo_menu_screen(), SCREEN("XO_MENU_ASK_RESUME"))
        self.assertEqual(bench.lines(), ["DISQUE PLAYSTATION", "UNE PARTIE DE CE JEU EST GARDEE SUR LA CLE.",
                                         "NOUVELLE PARTIE : LA CARTE MEMOIRE RESTE COMME ELLE EST.",
                                         "A : REPRENDRE     X : NOUVELLE PARTIE     B : ANNULER"])
        v = View.from_address(lib.xo_view_now())
        self.assertEqual((v.title, v.line[0].text, v.line[1].text), (b"Disque PlayStation", "Une partie de ce jeu est gard\xe9e sur la cl\xe9.".encode("latin-1"),
                                                                     "Nouvelle partie : la carte m\xe9moire reste comme elle est.".encode("latin-1")))
        self.assertEqual([v.key[k].label for k in range(v.keys)], [b"Reprendre", b"Nouvelle partie", b"Annuler"])
        self.assertEqual(lib.xo_menu_resume_answered(), 0)
        self.assertEqual(bench.press(X), ACTION("XO_ACTION_DISC_GAME"))     # X: a new game,
        self.assertEqual((lib.xo_menu_game_fresh(), lib.xo_menu_screen()), (1, SCREEN("XO_MENU_FILES")))
        self.assertEqual((lib.xo_menu_resume_answered(), lib.xo_menu_resume_answered()), (1, 0))      # said once.
        lib.xo_menu_ask_resume()
        self.assertEqual(bench.press(A), ACTION("XO_ACTION_DISC_GAME"))     # A: taken up.
        self.assertEqual((lib.xo_menu_game_fresh(), lib.xo_menu_resume_answered()), (0, 1))
        lib.xo_menu_ask_resume()
        self.assertEqual(bench.press(B), 0)                                 # B: nothing played, nothing answered.
        self.assertEqual((lib.xo_menu_screen(), lib.xo_menu_resume_answered()), (SCREEN("XO_MENU_MAIN"), 0))


class KernelTests(unittest.TestCase):
    def test_the_disc_s_number_read_on_it(self):
        number = function(MAIN, "static u32 disc_game_number(char *out, u32 room) {")
        self.assertIn('struct xo_fat *disc = xo_disk_current(&problem);', number)
        self.assertIn('!file_in(disc, 0, "SYSTEM.CNF", &cluster, &size)', number)
        self.assertIn("size < sizeof(text) ? size : sizeof(text)", number)            # 512 bytes at most.
        self.assertIn("return xo_games_disc_number((const char *)text, done, out, room);", number)
        self.assertNotIn("netlog", number)                                             # Never said.

    def test_the_disc_kept_for_as_a_game(self):
        play = function(MAIN, "static void disc_game_play(void) {")
        order = ["if (shelf.key != xo_usb_storage_generation() || !shelf.consoles) consoles_scan();",
                 "while (saves < shelf.consoles && shelf.console[saves].kind != console.kind) ++saves;",
                 "u32 numbered = saves < shelf.consoles && disc_game_number(number, sizeof(number));",
                 'text_in(file, n, sizeof(file), ".cd");',
                 "kept = game_kept(key, shelf.console[saves].cluster, file, XO_GAME_STATE, &kept_cluster, &kept_size);",
                 "if (kept && !answered) {",
                 'xo_menu_ask_resume();\n        xo_netlog_line("JEUX : DISQUE PLAYSTATION, SA PARTIE EST GARDEE : QUESTION POSEE");'
                 "\n        return;",
                 "document_forget();",
                 "if (numbered && console_place(saves, document.save_place, sizeof(document.save_place))) {",
                 "document.saves = shelf.console[saves].cluster;",
                 "document.saves_key = xo_usb_storage_generation();",
                 "put(document.save_file, 0, file);",
                 "document.resume = kept && !xo_menu_game_fresh();",
                 'launch_named("Disque PlayStation", "PlayStation", 0);']
        at = [play.index(o) for o in order]
        self.assertEqual(at, sorted(at))
        self.assertLess(play.index("u32 answered = xo_menu_resume_answered();"), play.index("if (!sectors"))  # Used once.
        for line in ('"JEUX : DISQUE PLAYSTATION, SA PARTIE EST GARDEE : QUESTION POSEE"',
                     '"JEUX : DISQUE PLAYSTATION, SA PARTIE GARDEE EST REPRISE"',
                     '"JEUX : DISQUE PLAYSTATION, SA CARTE ET SA PARTIE SONT GARDEES SUR LA CLE"',
                     '"JEUX : DISQUE PLAYSTATION, SANS NUMERO : RIEN N\'EST GARDE"',
                     '"JEUX : DISQUE PLAYSTATION, PAS DE DOSSIER PLAYSTATION SUR LA CLE : RIEN N\'EST GARDE"'):
            self.assertIn(line, play)
        for said in [line for line in play.split(NL) if "netlog" in line or "put(line" in line or "note(" in line]:
            self.assertNotIn("number", said)                                            # The number is never said,
            self.assertNotIn("file", said)                                              # nor its files.

    def test_the_files_on_the_key_that_was_there(self):
        here = function(MAIN, "static u32 game_files_here(u32 kind) {")
        self.assertIn("document.saves_key == xo_usb_storage_generation();", here)
        self.assertNotIn("document.source == XO_DISK_KEY", here)                        # A disc's game too.
        self.assertIn("document.saves_key = document.generation;   /* V1.83.0. */", function(MAIN, "static void game_play(void) {"))
        self.assertIn("shelf.key = xo_usb_storage_generation();", function(MAIN, "static void consoles_scan(void) {"))

    def test_a_picture_kept_dropped_by_gfx_present(self):
        present = function(MAIN, "static void api_gfx_present(void) {")
        self.assertLess(present.index("film_pending_drop();"), present.index("if (!xo_gfx_dirty(&offset, &bytes)) return;"))
        drop = function(MAIN, "static void film_pending_drop(void) {")
        self.assertIn("if (film.pending) film.dropped++;", drop)     # (api_film_show's own form changed in V1.83.1.)
        self.assertIn("film.pending = 0;", drop)


if __name__ == "__main__":
    unittest.main()
