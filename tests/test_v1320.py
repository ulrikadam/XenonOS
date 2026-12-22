"""V1.32.0 (the user's "dans l'onglet Jeux ne mets pas NES et SNES mais d'abord la plateforme puis le modèle de
console, pareil pour HomeBrew", "il faut pouvoir enregistrer l'état du jeu quand on le quitte et aussi mettre des
jeux en favoris", and the emulators found in APP\\Emulator\\<console>).

- the favourites' file (kernel/games.c): read and written back the same, every line not right left out;
- a game's files' names (its state, its battery memory): only signs the key's writer writes;
- the section Jeux: a card for each platform, its consoles on the page it opens; HomeBrew's card, its platforms,
  their consoles; B back the way it came; the favourites' card first; a favourite marked in a list, Y; a card
  whose game has a saved state: A takes it up, X starts anew;
- a file of the key replaced whole (kernel/disk.c's xo_disk_key_replace, built with the key's writer): the
  power cut at every write leaves the old file or the new one, never neither;
- by the form: where the emulator is looked for, which program may keep a game's files and when its state is
  given back, the guide button's stop that lets a game keep its state, the requests' checks, the journal."""
import ctypes
import os
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import test_menu  # noqa: E402
from test_v1260 import Game  # noqa: E402
import test_v1310 as writer  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
DISK = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
MENU_H = (ROOT / "include/menu.h").read_text(encoding="utf-8")
NL = chr(10)
A, B, X, Y, START, UP, DOWN = 0x1000, 0x2000, 0x4000, 0x8000, 0x0010, 0x0001, 0x0002
LABEL = 40
GAMES_SECTION = 2


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def number_of(enum_start, name):
    body = MENU_H[MENU_H.index(enum_start):]
    names = re.findall(r"\bXO_[A-Z0-9_]+\b", re.sub(r"/\*.*?\*/", "", body[:body.index("};")], flags=re.S))
    return names.index(name)


SCREEN = lambda name: number_of("enum { XO_MENU_MAIN", name)
ACTION = lambda name: number_of("enum { XO_ACTION_NONE", name)


class Favorite(ctypes.Structure):
    _fields_ = [("place", ctypes.c_char * 160), ("file", ctypes.c_char * 64), ("label", ctypes.c_char * 64)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FileTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)

    def read(self, text, most=64):
        out = (Favorite * 64)()
        count = self.lib.xo_favorites_read(text, len(text), out, most)
        return [(f.place.decode("latin-1"), f.file.decode("latin-1"), f.label.decode("latin-1")) for f in out[:count]]

    def test_read_and_written_back_the_same(self):
        text = ("Emulator/Nintendo/Nes|Jeu un.zip|Jeu \xe9t\xe9\r\n"
                "HomeBrew/Sega/Megadrive|demo.md|\r\n").encode("latin-1")
        got = self.read(text)
        self.assertEqual(got, [("Emulator/Nintendo/Nes", "Jeu un.zip", "Jeu \xe9t\xe9"), ("HomeBrew/Sega/Megadrive", "demo.md", "")])
        favorites = (Favorite * 2)()
        for f, (place, name, label) in zip(favorites, got):
            f.place, f.file, f.label = place.encode("latin-1"), name.encode("latin-1"), label.encode("latin-1")
        out = ctypes.create_string_buffer(512)
        n = self.lib.xo_favorites_write(favorites, 2, out, 512)
        self.assertEqual(out.raw[:n], text)
        self.assertEqual(self.lib.xo_favorites_write(favorites, 2, out, n - 1), 0)        # Does not fit: nothing.
        self.assertEqual(self.read(text.replace(b"\r\n", b"\n")), got)                     # LF alone too.

    def test_every_wrong_line_left_out(self):
        good = b"Emulator/Nintendo/Nes|a.nes|A\n"
        for wrong in (b"|a.nes|A\n", b"Emulator/Nintendo/Nes||A\n", b"Emulator/Nintendo/Nes|a.nes\n",
                      b"Emulator|a|b|c\n", b"Emulator/N\x01|a.nes|A\n", b"Emulator|a\tb.nes|A\n",
                      b"E" * 160 + b"|a.nes|A\n", b"Emulator|" + b"a" * 64 + b"|A\n", b"Emulator|a.nes|" + b"L" * 64 + b"\n"):
            self.assertEqual(self.read(good + wrong + good), [("Emulator/Nintendo/Nes", "a.nes", "A")] * 2, wrong)
        self.assertEqual(len(self.read(good * 70)), 64)                                     # 64 at most.
        self.assertEqual(len(self.read(good * 70, most=3)), 3)
        self.assertEqual(self.read(b""), [])

    def name(self, file, ending=".sta"):
        out = ctypes.create_string_buffer(64)
        self.lib.xo_games_save_name(file.encode("latin-1"), ending.encode(), out, 64)
        return out.value.decode("latin-1")

    def test_a_game_s_files_names(self):
        self.assertEqual(self.name("Jeu de plates-formes (E) [!].zip"), "Jeu de plates-formes (E) [!].sta")
        self.assertEqual(self.name("caf\xe9 & th\xe9.nes", ".srm"), "caf_ & th_.srm")
        self.assertEqual(self.name("a:b*c?d.sfc"), "a_b_c_d.sta")
        self.assertEqual(self.name(" .. .nes"), "jeu.sta")
        self.assertEqual(self.name("sans extension"), "sans extension.sta")
        self.assertEqual(self.name("x" * 80 + ".zip"), "x" * 48 + ".sta")
        self.assertEqual(self.name("fin .  .nes"), "fin.sta")
        lib = writer.build()
        for file in ("Jeu (E) [!].zip", "caf\xe9|x.nes", "a\\b/c\"d<e>f.zip", "   .zip", "x" * 99):
            self.assertEqual(lib.xo_fatw_name_valid(self.name(file).encode("latin-1")), 1, file)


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

    def consoles(self, *rows):
        """(label, text, maker, homebrew)"""
        labels = b"".join(r[0].encode("latin-1").ljust(LABEL, b"\0") for r in rows)
        texts = b"".join(r[1].encode().ljust(LABEL, b"\0") for r in rows)
        makers = b"".join(r[2].encode().ljust(LABEL, b"\0") for r in rows)
        brew = bytes(r[3] for r in rows)
        self.kept += [labels, texts, makers, brew]
        self.lib.xo_menu_set_consoles(labels, texts, len(rows))
        self.lib.xo_menu_set_console_places(makers, brew, len(rows))

    def to_games(self):
        self.press(0x0200)
        self.press(0x0200)
        self.assertEqual(self.lib.xo_menu_section(), GAMES_SECTION)

    def rows(self):
        return [l[2:] for l in self.lines() if l.startswith(("> ", "  "))]

    def chosen(self):
        return next(l[2:] for l in self.lines() if l.startswith("> "))

    def shelf(self):
        self.consoles(("NES \xb7 357 jeux", "NES : 357 JEUX", "Nintendo", 0),
                      ("Super Nintendo \xb7 554 jeux", "SUPER NINTENDO : 554 JEUX", "Nintendo", 0),
                      ("Mega Drive \xb7 9 jeux", "MEGA DRIVE : 9 JEUX", "Sega", 0),
                      ("NES \xb7 3 jeux", "NES : 3 JEUX", "Nintendo", 1),
                      ("Atari \xb7 2 jeux", "ATARI : 2 JEUX", "", 0))
        self.lib.xo_menu_set_favorites(0)
        self.lib.xo_menu_set_games(None, None, None, None, 0)
        self.to_games()

    def test_platforms_then_their_consoles(self):
        self.shelf()
        self.assertEqual(self.rows()[:5], ["NINTENDO : 2 CONSOLES", "SEGA : 1 CONSOLE", "ATARI : 2 JEUX",
                                           "HOMEBREW : 1 CONSOLE", "TOUS LES FICHIERS DE LA CLE"])
        self.assertEqual(self.lib.xo_menu_entry_label(GAMES_SECTION, 0), b"Nintendo")
        self.assertEqual(self.lib.xo_menu_entry_detail(GAMES_SECTION, 0), b"2 consoles")
        self.assertEqual(self.lib.xo_menu_entry_detail(GAMES_SECTION, 2), b"2 jeux")        # A console on its own card.
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_PLATFORM"))
        self.assertEqual(self.lines()[0], "NINTENDO")
        self.assertEqual(self.rows(), ["NES : 357 JEUX", "SUPER NINTENDO : 554 JEUX"])
        self.press(DOWN)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 1)
        games = (Game * 3)()
        for i in range(3):
            games[i].label = b"Jeu %d" % i
        self.kept.append(games)
        self.lib.xo_menu_game_list(b"Super Nintendo", ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p),
                                   ctypes.sizeof(Game), 3, 0)
        self.press(B)                                               # Back to the platform's page.
        self.assertEqual((self.lib.xo_menu_screen(), self.chosen()), (SCREEN("XO_MENU_PLATFORM"), "SUPER NINTENDO : 554 JEUX"))
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_MAIN"))
        self.press(DOWN)
        self.press(DOWN)                                            # A console without a platform: its games at once.
        self.assertEqual(self.press(A), ACTION("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 4)
        self.lib.xo_menu_game_list(b"Atari", ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p),
                                   ctypes.sizeof(Game), 3, 0)
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_MAIN"))

    def test_homebrew_its_platforms_then_their_consoles(self):
        self.shelf()
        for _ in range(3):
            self.press(DOWN)
        self.assertEqual(self.chosen(), "HOMEBREW : 1 CONSOLE")
        self.press(A)
        self.assertEqual((self.lines()[0], self.rows()), ("HOMEBREW", ["NINTENDO : 1 CONSOLE"]))
        self.press(A)
        self.assertEqual((self.lines()[0], self.rows()), ("HOMEBREW / NINTENDO", ["NES : 3 JEUX"]))
        self.assertEqual(self.press(A), ACTION("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 3)                      # HomeBrew's, not Emulator's.
        games = (Game * 1)()
        games[0].label = b"Demo"
        self.kept.append(games)
        self.lib.xo_menu_game_list(b"NES", ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p),
                                   ctypes.sizeof(Game), 1, 0)
        self.press(B)                                                       # From the list: its page.
        self.assertEqual(self.rows(), ["NES : 3 JEUX"])
        self.press(B)                                                       # From the page: HomeBrew's platforms.
        self.assertEqual(self.rows(), ["NINTENDO : 1 CONSOLE"])
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_MAIN"))

    def test_favourites_first_marked_and_y(self):
        self.shelf()
        self.lib.xo_menu_set_favorites(2)
        self.assertEqual(self.rows()[0], "FAVORIS : 2 JEUX")
        self.assertEqual(self.lib.xo_menu_entry_detail(GAMES_SECTION, 0), b"2 jeux")
        self.assertEqual(self.press(A), ACTION("XO_ACTION_FAVORITES"))
        games = (Game * 3)()
        for i in range(3):
            games[i].label = b"Jeu %d" % i
        marks = b"\x01\x00\x01"
        self.kept += [games, marks]
        self.lib.xo_menu_game_list_marked(b"Favoris", ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p),
                                          ctypes.sizeof(Game), 3, 0, marks)
        self.assertEqual(self.rows(), ["* JEU 0", "JEU 1", "* JEU 2"])
        self.assertEqual(self.press(Y), ACTION("XO_ACTION_GAME_FAVORITE"))
        self.lib.xo_menu_game_list(b"Favoris", ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p),
                                   ctypes.sizeof(Game), 3, 0)
        self.assertEqual(self.rows(), ["JEU 0", "JEU 1", "JEU 2"])          # A list without marks: none.

    def test_a_saved_game_taken_up_or_started_anew(self):
        self.shelf()
        lines = b"Genre : Plateforme".ljust(64, b"\0")
        self.kept.append(lines)
        self.lib.xo_menu_game_card_saved(b"Jeu 1", b"NES", lines, 1, 1)
        self.assertIn("PARTIE SAUVEGARDEE", self.lines())
        self.assertEqual(self.lines()[-1], "A : REPRENDRE   X : NOUVELLE PARTIE   Y : FAVORI   B : RETOUR")
        self.assertEqual(self.press(X), ACTION("XO_ACTION_GAME_PLAY"))
        self.assertEqual(self.lib.xo_menu_game_fresh(), 1)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_GAME_PLAY"))
        self.assertEqual(self.lib.xo_menu_game_fresh(), 0)
        self.assertEqual(self.press(Y), ACTION("XO_ACTION_GAME_FAVORITE"))
        self.lib.xo_menu_game_card(b"Jeu 1", b"NES", lines, 1)              # Without a state: X does nothing.
        self.assertNotIn("PARTIE SAUVEGARDEE", self.lines())
        self.assertEqual(self.press(X), 0)


# ---- a file of the key replaced whole: kernel/disk.c's own xo_disk_key_replace, with the key's writer ----
REPLACE_STUBS = r"""
static u32 key_written;
static struct { u32 unused; } volume;
static void xo_fat_forget(void *place) { (void)place; }
static u32 key_writer(void) { return 0; }       /* The test opened the writer itself. */
"""
_replace = None


def replace_library():
    """The key's writer and disk.c's join_path and xo_disk_key_replace, as one library."""
    global _replace
    if _replace:
        return _replace
    source = writer.SOURCE.read_text(encoding="utf-8") + REPLACE_STUBS
    source += function(DISK, "static u32 join_path(char *out, u32 room, const char *a, const char *b, const char *c) {")
    source += function(DISK, "u32 xo_disk_key_replace(const char *folder, const char *name, u8 *data, u32 bytes, u32 stamp, "
                             "u32 *written) {")
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    c, shim, obj, shim_obj, dll = (out / "v1320_replace.c", out / "v1320_shim.c", out / "v1320_replace.obj",
                                   out / "v1320_shim.obj", out / "v1320_replace.dll")
    c.write_text(source.replace('#include "fat_write.h"', '#include "fat_write.h"\nu32 xo_disk_key_replace(const char *, '
                                'const char *, u8 *, u32, u32, u32 *);', 1), encoding="utf-8", newline="\n")
    shim.write_text(writer.SHIM, encoding="utf-8", newline="\n")
    zig = writer.find_zig()
    for src, o in ((c, obj), (shim, shim_obj)):
        r = subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                            "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow",
                            "-Werror", "-I", str(ROOT / "include"), "-c", str(src), "-o", str(o)], capture_output=True, text=True)
        assert not r.returncode, r.stderr[-3000:]
    r = subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                        "/export:xo_fatw_open", "/export:xo_fatw_bulk", "/export:xo_disk_key_replace", str(obj), str(shim_obj)],
                       capture_output=True, text=True)
    assert not r.returncode, r.stdout[-3000:] + r.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    lib.xo_fatw_open.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]
    lib.xo_fatw_open.restype = ctypes.c_uint32
    lib.xo_fatw_bulk.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
    lib.xo_fatw_bulk.restype = None
    lib.xo_disk_key_replace.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32,
                                        ctypes.POINTER(ctypes.c_uint32)]
    lib.xo_disk_key_replace.restype = ctypes.c_uint32
    _replace = lib
    return lib


def put_file(lib, key, folder, name, data):
    writer.opened(lib, key)
    written = ctypes.c_uint32()
    buf = ctypes.create_string_buffer(data, len(data))
    return lib.xo_disk_key_replace(folder.encode(), name.encode(), buf, len(data), writer.STAMP, ctypes.byref(written))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ReplaceTests(unittest.TestCase):
    def test_replaced_whole_and_the_power_cut_at_every_write(self):
        lib = replace_library()
        image = writer.make_image(fresh=True)
        old, new = b"vieux " * 300, b"nouveau " * 500
        key = writer.Key(image)
        self.assertEqual(put_file(lib, key, "Audio", "Favoris.txt", old), 0)
        self.assertEqual(writer.check(key.view(), image.sectors)["Audio"], {"Favoris.txt": old})
        first = key.view()
        self.assertEqual(put_file(lib, key, "Audio/Saves", "jeu.sta", new), 0)       # A folder made on the way.
        self.assertEqual(writer.check(key.view(), image.sectors)["Audio"]["Saves"], {"jeu.sta": new})
        for cut in range(0, 80):
            key = writer.Key(image, cut_at=cut)
            key.sectors = dict(first)
            code = put_file(lib, key, "Audio", "Favoris.txt", new)
            tree = writer.check(key.sectors, image.sectors, cut=True)["Audio"]
            kept, fresh = tree.get("Favoris.txt"), tree.get("Favoris.txt.new")
            # Never neither: the old one, the new one, or the new one under its ".new" name (read when alone).
            self.assertTrue(kept in (old, new) or fresh == new, (cut, code, sorted(tree)))
            if code == 0:
                self.assertEqual((kept, fresh), (new, None))
                writer.check(key.sectors, image.sectors)
                break
        else:
            self.fail("never ended")

    def test_nothing_protected(self):
        lib = replace_library()
        image = writer.make_image(fresh=True)
        key = writer.Key(image)
        before = key.view()
        for folder, name in (("", "NOYAU.ELF"), ("Audio", "x.SAV"), ("Content", "a.txt"), ("BadUpdatePayload", "b"),
                             ("Audio", "a?b")):
            self.assertNotEqual(put_file(lib, key, folder, name, b"abc"), 0, (folder, name))
        self.assertEqual(writer.changed(before, key.view()), [])


class FormTests(unittest.TestCase):
    def test_the_emulator_looked_for_in_its_console_s_folder(self):
        find = function(MAIN, "static u32 emulator_find(struct xo_fat *fs, const struct xo_console *c, struct xo_fat_entry *out, u32 *where) {")
        self.assertLess(find.index("file_in(fs, c->cluster, name, &cluster, &size)"), find.index("c->kind->folder, &own"))
        self.assertLess(find.index("c->kind->folder, &own"), find.index("else if (emulators && file_in(fs, folder, name, &cluster, &size))"))
        self.assertIn('{"SNES", "Super Nintendo", {".sfc", ".smc", 0, 0}, "XSNES.XOA"}',
                      (ROOT / "kernel/games.c").read_text(encoding="utf-8"))

    def test_a_game_s_files_for_its_emulator_only(self):
        here = function(MAIN, "static u32 game_files_here(u32 kind) {")
        # V1.83.0: the key's generation when the game was given (saves_key): the PlayStation disc's game too.
        for rule in ("document.game", "document.program == program", "document.saves", "kind <= XO_GAME_BATTERY",
                     "document.saves_key == xo_usb_storage_generation()"):
            self.assertIn(rule, here)
        store = function(MAIN, "static u32 api_game_store(u32 kind, u32 data, u32 bytes) {")
        self.assertIn("if (!game_files_here(kind) || !data || !bytes || bytes > XO_GAME_STORE_MOST) return 1;", store)
        self.assertIn("xo_games_save_name(document.save_file", store)
        self.assertIn("xo_disk_key_replace(folder, name, copy, bytes", store)
        fetch = function(MAIN, "static u32 api_game_fetch(u32 kind, u32 out, u32 room) {")
        self.assertIn("(kind == XO_GAME_STATE && !document.resume)) return 0;", fetch)
        self.assertIn("size > room) return 0;", fetch)
        play = function(MAIN, "static void game_play(void) {")
        self.assertIn("document.resume = !xo_menu_game_fresh() && game_kept(", play)
        user = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
        self.assertIn("        if (a > XO_GAME_BATTERY || !c || c > XO_GAME_STORE_MOST) return 0;\n"
                      "        values[1] = xo_user_memory(program, b, c, 1);", user)
        team = (ROOT / "kernel/team.c").read_text(encoding="utf-8")
        self.assertNotIn("GAME_STORE", team)                    # Never while tasks run: it reads the program's memory.
        self.assertNotIn("GAME_FETCH", team)

    def test_stopped_from_the_guide_button_it_keeps_its_state_first(self):
        attend = function(MAIN, "static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
        self.assertIn("if (game_keeps(program) && !quit_asked) {", attend)
        self.assertIn("opened[program].orders = XO_ORDER_QUIT;", attend)
        self.assertIn("loop.uptime_ms - quit_since >= 15000u", attend)
        keeps = function(MAIN, "static u32 game_keeps(u32 program) {")
        self.assertIn("xo_app_needs(program) >= 16u", keeps)

    def test_the_journal_names_nothing(self):
        for name in ("static u32 api_game_store(", "static void favorites_open(void) {", "static u32 favorites_save(void) {",
                     "static void game_play(void) {"):
            body = function(MAIN, name)
            for line in re.findall(r"xo_netlog_line\([^;]*;|put\(line[^;]*;", body):
                for word in ("file", "label", "place", "name", "heading"):
                    self.assertNotIn(word, line, (name, line))

    def test_favourites_written_by_the_key_s_writer_only(self):
        self.assertEqual(MAIN.count("xo_disk_key_replace("), 4)              # V1.78.0: and what was played last forgotten.
        self.assertNotEqual(MAIN.count("xo_disk_key_replace("), 3)              # The favourites, a game's files (V1.54.0: the last game).
        self.assertIn('xo_disk_key_replace("Games", FAVORITES_FILE, text, bytes', MAIN)


if __name__ == "__main__":
    unittest.main()
