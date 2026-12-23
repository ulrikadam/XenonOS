"""V1.26.0, the section Jeux in the kernel's own menu, and what kernel/main.c does with a game.

- the section: the consoles first, then the games of Games (as many as there is room for), then the key's
  files; A on a console asks the caller for its games, A on a game opens it as before;
- a console's games: fourteen a page, the cross one by one (round), left and right (LB, RB) a page, A its
  card, START to play, B back to the section; the text screen in plain capitals;
- a game's card: its lines, a note under them, A or START to play, B back to the list where it was;
- the document of a game taken out of its .zip: read from memory by the program it was given to only,
  never past its end (kernel/main.c's own api_doc_read, built for the PC);
- by the form: what is given back and when, a game's emulator is no player, the order of game_play."""
import ctypes
import os
from pathlib import Path
import re
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
import test_menu  # noqa: E402
from test_v1260 import Game  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/menu.h").read_text(encoding="utf-8")
NL = chr(10)
A, B, X, START, UP, DOWN, LEFT, RIGHT, LB, RB = 0x1000, 0x2000, 0x4000, 0x0010, 0x0001, 0x0002, 0x0004, 0x0008, 0x0100, 0x0200


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def number_of(enum_start, name):
    body = HEADER[HEADER.index(enum_start):]
    names = re.findall(r"\bXO_[A-Z0-9_]+\b", re.sub(r"/\*.*?\*/", "", body[:body.index("};")], flags=re.S))
    return names.index(name)


SCREEN = lambda name: number_of("enum { XO_MENU_MAIN", name)
ACTION = lambda name: number_of("enum { XO_ACTION_NONE", name)
GAMES_SECTION = 2


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SectionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)

    def setUp(self):
        test_menu.MenuTests.setUp(self)
        self.kept = []

    lines = test_menu.MenuTests.lines
    press = test_menu.MenuTests.press

    def consoles(self, *pairs):
        labels = b"".join(l.encode("latin-1").ljust(40, b"\0") for l, _ in pairs)
        texts = b"".join(t.encode().ljust(40, b"\0") for _, t in pairs)
        self.lib.xo_menu_set_consoles(labels, texts, len(pairs))

    def games(self, count):
        names = b"".join(("JEU%d.XOA" % i).encode().ljust(16, b"\0") for i in range(count))
        folders = b"".join(("Jeu %d" % i).encode().ljust(32, b"\0") for i in range(count))
        labels = b"".join(("Jeu %d" % i).encode().ljust(24, b"\0") for i in range(count))
        self.lib.xo_menu_set_games(names, folders, labels, None, count)

    def to_games(self):
        self.press(RB)
        self.press(RB)
        self.assertEqual(self.lib.xo_menu_section(), GAMES_SECTION)

    def test_the_consoles_first_then_the_games(self):
        self.consoles(("NES \xb7 365 jeux", "NES : 365 JEUX"), ("Mega Drive \xb7 2 jeux", "MEGA DRIVE : 2 JEUX"))
        self.games(2)
        self.to_games()
        self.assertEqual(self.lines()[1], "JEUX   LB : PROGRAMMES   RB : MULTIMEDIA")
        # V1.33.0: the XenonOS games inside HomeBrew's card, after the consoles.
        self.assertEqual([l[2:] for l in self.lines()[2:6]],
                         ["NES : 365 JEUX", "MEGA DRIVE : 2 JEUX", "HOMEBREW : 2 JEUX", "TOUS LES FICHIERS DE LA CLE"])
        self.assertEqual(self.lib.xo_menu_entries(GAMES_SECTION), 4)
        # V1.27.0: the name on the card, the number of games under it ("Super Nintendo \xb7 554 ." was cut).
        self.assertEqual(self.lib.xo_menu_entry_label(GAMES_SECTION, 0).decode("latin-1"), "NES")
        self.assertEqual(self.lib.xo_menu_entry_detail(GAMES_SECTION, 0).decode("latin-1"), "365 jeux")
        self.assertEqual(self.lib.xo_menu_entry_label(GAMES_SECTION, 1).decode("latin-1"), "Mega Drive")
        self.assertEqual(self.press(A), ACTION("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 0)
        self.press(DOWN)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 1)
        self.press(DOWN)
        self.assertEqual(self.press(A), 0)                         # HomeBrew: its page, the games first.
        self.assertEqual([l[2:] for l in self.lines() if l.startswith(("> ", "  "))], ["JOUER A JEU 0", "JOUER A JEU 1"])
        self.press(RIGHT)                                          # The second game: its own name, not a console's.
        self.assertEqual(self.press(A), ACTION("XO_ACTION_GAME"))
        self.assertEqual(self.lib.xo_menu_game(), b"JEU1.XOA")

    def test_no_more_than_the_section_holds(self):
        self.consoles(*[("Console %d" % i, "CONSOLE %d" % i) for i in range(12)])      # V1.32.0: nine cards at most.
        self.games(10)
        self.to_games()
        self.assertEqual(self.lib.xo_menu_entries(GAMES_SECTION), 11)
        self.assertEqual(self.lib.xo_menu_entry_label(GAMES_SECTION, 7), b"Console 7")
        self.assertEqual(self.lib.xo_menu_entry_label(GAMES_SECTION, 9), b"HomeBrew")    # V1.33.0: the games inside.
        self.assertEqual(self.lines()[-2][2:], "TOUS LES FICHIERS DE LA CLE")
        self.consoles()
        self.assertEqual(self.lib.xo_menu_entries(GAMES_SECTION), 2)                   # HomeBrew and the files.

    # ---- a console's games
    def list(self, count, first=0, heading=b"NES"):
        games = (Game * max(count, 1))()
        for i in range(count):
            games[i].label = ("\xc9t\xe9 %02d" % i if i % 5 == 0 else "Jeu %02d" % i).encode("latin-1")
        self.kept += [games, heading]
        self.lib.xo_menu_game_list(heading, ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p),
                                   ctypes.sizeof(Game), count, first)

    def rows(self):
        return [l for l in self.lines() if l.startswith(("> ", "  "))]

    def chosen(self):
        return next(l[2:] for l in self.lines() if l.startswith("> "))

    def test_a_consoles_games(self):
        self.to_games()
        self.list(40)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GAME_LIST"))
        self.assertEqual(self.lines()[:2], ["NES", "40 JEUX   PAGE 1 SUR 3"])      # V1.34.0: its page.
        self.assertEqual(len(self.rows()), 14)
        self.assertEqual(self.chosen(), "ETE 00")                      # Plain capitals.
        self.assertEqual(self.lines()[-1], "A : FICHE   START : JOUER   Y : FAVORI   B : RETOUR")      # V1.32.0.
        for buttons, row in ((DOWN, 1), (UP, 0), (UP, 39), (DOWN, 0), (RIGHT, 14), (RB, 28), (RIGHT, 39), (LEFT, 25),
                             (LB, 0), (LEFT, 0), (LEFT, 0)):                  # V1.34.0: LB, the page before.
            self.press(buttons)
            self.assertEqual(self.lib.xo_menu_game_row(), row, buttons)
            self.assertEqual(self.chosen(), "%s %02d" % ("ETE" if row % 5 == 0 else "JEU", row))
            self.assertEqual(len(self.rows()), 14 if row < 28 else 12)        # The last page holds the rest.
        self.press(RIGHT)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_GAME_CARD"))
        self.assertEqual(self.press(START), ACTION("XO_ACTION_GAME_PLAY"))
        self.assertEqual(self.lib.xo_menu_game_row(), 14)
        self.assertEqual(self.press(B), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section()), (SCREEN("XO_MENU_MAIN"), GAMES_SECTION))
        self.list(40, first=33)
        self.assertEqual(self.chosen(), "JEU 33")
        self.list(40, first=99)                                        # Past the end: the first.
        self.assertEqual(self.chosen(), "ETE 00")

    def test_an_empty_list(self):
        self.list(0)
        self.assertEqual(self.lines()[1], "0 JEUX")
        self.assertEqual(self.rows(), [])
        for buttons in (A, START, DOWN, RIGHT):
            self.assertEqual(self.press(buttons), 0)
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_MAIN"))

    def test_a_card(self):
        self.list(40, first=7)
        lines = b"".join(t.encode("latin-1").ljust(64, b"\0") for t in
                         ("Ann\xe9e : 1987   Joueurs : 2", "Genre : Plateforme", "", "Un r\xe9sum\xe9."))
        self.kept.append(lines)
        self.lib.xo_menu_game_card(b"Jeu 07", b"NES", lines, 4)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GAME_CARD"))
        self.assertEqual(self.lines(), ["JEU 07", "ANNEE : 1987   JOUEURS : 2", "GENRE : PLATEFORME", "UN RESUME.",
                                        "A : JOUER   Y : FAVORI   B : RETOUR"])
        self.lib.xo_menu_game_note("Absent de la cl\xe9 : XNES.XOA".encode("latin-1"))
        self.assertIn("ABSENT DE LA CLE : XNES.XOA", self.lines())
        self.assertEqual(self.press(A), ACTION("XO_ACTION_GAME_PLAY"))
        self.assertEqual(self.press(START), ACTION("XO_ACTION_GAME_PLAY"))
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GAME_LIST"))
        self.assertEqual(self.chosen(), "JEU 07")                     # Back where it was.
        self.lib.xo_menu_game_card(b"Jeu 07", b"NES", lines, 4)
        self.assertNotIn("ABSENT DE LA CLE : XNES.XOA", self.lines())  # A new card: no note.
        self.lib.xo_menu_game_list_again()
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GAME_LIST"))
        self.assertEqual(self.chosen(), "JEU 07")


# ---- the document of a game, from memory: kernel/main.c's api_doc_read
SOURCE = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
typedef unsigned char u8;
#define XO_FAT_NAME_BYTES 64u
struct xo_fat { int unused; };
struct xo_vob { u32 parts, cluster[9], size[9], low, high; };     /* V1.40.0: a DVD's film (never one here). */
static u32 xo_vob_read(struct xo_fat *fs, const struct xo_vob *v, u32 a, u32 b, void *c, u32 d, u32 *e) {
    (void)fs; (void)v; (void)a; (void)b; (void)c; (void)d; (void)e; return 1;
}
@RECORD@
static u32 serving, volume_asked;
#define DOCUMENT_TRACK 9u                       /* V1.79.0: a track of an audio disc (never one here). */
#define DOCUMENT_DISC 10u                       /* V1.82.0: a PlayStation disc in the drive (never one here). */
static u32 disc_piece(u32 o, u8 *out, u32 b) { (void)o; (void)out; (void)b; return 1; }
static u32 xo_disk_mounts(void) { return 0; }
static u32 track_piece(u32 o, u8 *out, u32 b) { (void)o; (void)out; (void)b; return 1; }       /* V1.80.0. */
static struct xo_fat *document_volume(void) { volume_asked++; return 0; }
static u32 xo_fat_read(struct xo_fat *fs, u32 a, u32 b, u32 c, void *d, u32 e, u32 *f) { (void)fs; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return 1; }
@FUNCTION@
int main(void) {
    static u8 rom[1000], out[1100];
    u32 wrong = 0;
    for (u32 i = 0; i < sizeof(rom); ++i) rom[i] = (u8)(i * 7);
    document.memory = rom; document.size = 1000; document.given = 1; document.program = 1; serving = 1;
    memset(out, 0xa5, sizeof(out));
    wrong += api_doc_read(0, out, 1000) != 1000u || memcmp(out, rom, 1000) || out[1000] != 0xa5;
    memset(out, 0xa5, sizeof(out));
    wrong += (api_doc_read(990, out, 100) != 10u || memcmp(out, rom + 990, 10) || out[10] != 0xa5) << 1;
    wrong += (api_doc_read(1000, out, 1) != 0u || api_doc_read(0xffffffffu, out, 8) != 0u) << 2;
    wrong += (api_doc_read(5, 0, 8) != 0u) << 3;
    serving = 0;                                    /* Another program asks: nothing. */
    wrong += (api_doc_read(0, out, 8) != 0u) << 4;
    serving = 1; document.given = 0;
    wrong += (api_doc_read(0, out, 8) != 0u) << 5;
    wrong += (volume_asked != 0u) << 6;             /* Never the key for a game in memory. */
    document.memory = 0; document.given = 1;
    wrong += (api_doc_read(0, out, 8) != 0u || volume_asked != 1u) << 7;    /* On the key: as before. */
    printf("%u", wrong);
    return 0;
}
'''

FAULTS = [
    ("another program reads it", " || !document.given || document.program != serving || offset >= document.size) return 0;",
     " || !document.given || offset >= document.size) return 0;"),
    ("past its end", "        if (bytes > document.size - offset) bytes = document.size - offset;\n        for", "        for"),
    ("read by the key", "    if (document.memory) {", "    if (0) {"),
]


def doc_trial(name, change=None):
    record = MAIN[MAIN.index("static struct {\n    u32 given, program;"):]
    record = record[:record.index("} document;") + len("} document;")]
    body = function(MAIN, "static u32 api_doc_read(u32 offset, void *out, u32 bytes) {")
    if change:
        assert body.count(change[0]) == 1, change[0]
        body = body.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@RECORD@", record).replace("@FUNCTION@", body), encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    return subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout


@unittest.skipUnless(os.name == "nt", "a Windows program")
class DocumentTests(unittest.TestCase):
    def test_a_game_read_from_memory(self):
        self.assertEqual(doc_trial("v1260_doc"), "0")

    def test_every_fault_is_noticed(self):
        for number, (what, old, new) in enumerate(FAULTS):
            with self.subTest(what):
                self.assertNotEqual(doc_trial("v1260_doc_fault%d" % number, (old, new)), "0")


class FormTests(unittest.TestCase):
    def test_given_back_and_when(self):
        forget = function(MAIN, "static void document_forget(void) {")
        self.assertLess(forget.index("xo_heap_give(document.memory);"), forget.index("document.memory = 0;"))
        self.assertIn("document.given = 0;", forget)
        ended = function(MAIN, "static void program_ended(u32 program, u32 result) {")
        marks = ["    u32 media = document.given && document.program == program;",
                 "    u32 game = media && document.game;", "    if (media) document.given = 0;", "    if (game) document_forget();",
                 "    u32 well = result < XO_FILES_WAITING || result == 0xffffffffu;",     # V1.27.0.
                 "            xo_files_after_picture(0);", "    if (game && well) xo_menu_game_list_again();"]
        at = [ended.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        for name in ("static void open_media(void) {", "static void open_video(void) {"):
            body = function(MAIN, name)
            self.assertLess(body.index("if (document.game) document_forget();"), body.index("document.given"))

    def test_a_games_emulator_is_no_player(self):
        self.assertIn("static u32 media_program(u32 program) { return program < XO_PROGRAMS && ((document.given && document.program == program "
                      "&& !document.game) || radio_program(program)); }", MAIN)
        self.assertIn("struct xo_fat *fs = name && where && !document.game ? document_volume() : 0;",
                      function(MAIN, "static u32 api_doc_next(int step, char *name, u32 capacity, u32 *where) {"))

    def test_how_a_game_is_given(self):
        play = function(MAIN, "static void game_play(void) {")
        marks = ["    if (!c->kind || !c->kind->emulator) {",
                 "    if (document.given && waiting < XO_PROGRAMS && document.program == waiting && !document.game) {",
                 "    if (!emulator_find(fs, c, &emulator, &where)) {", "    document_forget();",
                 "        if (g->size > GAMES_ZIP_MOST) {", "        u8 *zip = xo_heap_take(g->size, XO_OWNER_KERNEL);",
                 "        if (!code && (member.size > GAMES_ROM_MOST || !member.size)) code = XO_ZIP_TOO_LARGE;",
                 "        if (zip) xo_heap_give(zip);", "    document.game = 1;",
                 "    run_program(fs, &emulator, XO_DISK_KEY, where, 1);", "    if (!document.given) document_forget();"]
        at = [play.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        self.assertEqual(play.count("xo_heap_give(zip)"), 1)           # Once, on every way.
        self.assertEqual(play.count("document_forget();"), 3)          # Before, on a refused archive, when not started.
        for line in re.findall(r'xo_netlog_line\([^;]*;', play + function(MAIN, "static void games_open(u32 index) {")):
            self.assertNotIn("g->", line)
            self.assertNotIn("label", line)
        self.assertIn("#define GAMES_ROM_MOST (4u << 20)", MAIN)

    def test_the_section_is_read_at_its_turn(self):
        scan = function(MAIN, "static void games_scan(void) {")
        self.assertLess(scan.index("xo_menu_set_games("), scan.index("consoles_scan();"))
        self.assertIn("        } else if (action == XO_ACTION_CONSOLE) {" + NL + "            games_open(xo_menu_console());", MAIN)
        self.assertIn("        } else if (action == XO_ACTION_GAME_PLAY) {" + NL + "            game_play();", MAIN)


if __name__ == "__main__":
    unittest.main()
