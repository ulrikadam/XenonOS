"""V1.26.0 (the user's decision of 8 December 2026: "si dans un dossier Games\\Emulator il y a des ROM, elles
s'affichent dans le nouvel onglet Jeux"), step 1: kernel/games.c, against the kernel's own code built for the PC.

- the consoles of Games\\Emulator\\<maker>\\<console>, on FAT32 keys built by tests/fat_image.py;
- the cards of a gamelist.xml (EmulationStation's way): entities, UTF-8, the fields, the paths matched to the
  key's names (long names cut at 63, '?' past ASCII); every span inside the file, whatever the file;
- a game taken out of its .zip (stored, deflated, in a folder, among others): the same bytes as Python's
  zipfile put in, its CRC checked; a damaged file refused, never read or written past;
- titles, the order, the text screen's letters, descriptions cut into lines.
The files here are made up: never a user's games or cards."""
import ctypes
import io
import os
import random
import unittest
import zipfile
import zlib

from fat_image import FatImage
from native_video import SECTOR_HOOK, load_renderer

NAME = 64


class Game(ctypes.Structure):
    _fields_ = [("file", ctypes.c_char * NAME), ("label", ctypes.c_char * 64), ("cluster", ctypes.c_uint32),
                ("size", ctypes.c_uint32), ("card", ctypes.c_uint32)]


class Card(ctypes.Structure):
    _fields_ = [("at", ctypes.c_uint32 * 9), ("length", ctypes.c_uint32 * 9)]


class Console(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_void_p), ("folder", ctypes.c_char * NAME), ("maker", ctypes.c_char * NAME),
                ("cluster", ctypes.c_uint32), ("games", ctypes.c_uint32)]


class Member(ctypes.Structure):
    _fields_ = [("method", ctypes.c_uint32), ("at", ctypes.c_uint32), ("packed", ctypes.c_uint32),
                ("size", ctypes.c_uint32), ("crc", ctypes.c_uint32), ("name", ctypes.c_char * NAME)]


PATH, NAME_F, DESC, IMAGE, DATE, GENRE, PLAYERS, DEVELOPER, PUBLISHER = range(9)
ZIP_OK, NOT_ZIP, NONE, TOO_LARGE, UNSUPPORTED, BAD, CRC = range(7)


def key_name(text):
    """A name as the kernel reads it from the key: '?' past ASCII, cut at 63."""
    return "".join(c if 0x20 <= ord(c) <= 0x7e else "?" for c in text)[:63]


def fold(text):
    table = "AAAAAAACEEEEIIIIDNOOOOOXOUUUUYTSAAAAAAACEEEEIIIIDNOOOOO/OUUUUYTY"
    return "".join(table[ord(c) - 0xc0] if ord(c) >= 0xc0 else c.upper() for c in text)


def a_zip(members, method=zipfile.ZIP_DEFLATED):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", method) as z:
        for name, data in members:
            z.writestr(name, data)
    return out.getvalue()


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GamesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.nes = cls.lib.xo_games_kind(b"nes")

    # ---- helpers
    def title(self, name):
        out = ctypes.create_string_buffer(64)
        self.lib.xo_games_title(name.encode("latin-1"), out, 64)
        return out.value.decode("latin-1")

    def cards(self, xml, most=64):
        buf = ctypes.create_string_buffer(xml, len(xml))
        cards = (Card * most)()
        return buf, cards, self.lib.xo_cards_index(buf, len(xml), cards, most)

    def text(self, buf, size, card, field, room=4096):
        out = ctypes.create_string_buffer(room + 4)
        out.raw = b"\0" * room + b"\xa5" * 4
        n = self.lib.xo_cards_text(buf, size, ctypes.byref(card), field, out, room)
        self.assertEqual(out.raw[room:], b"\xa5" * 4)                 # Never past its room.
        self.assertLess(n, room)
        return out.raw[:n].decode("latin-1")

    def find(self, data, kind=None):
        buf = ctypes.create_string_buffer(data, len(data))
        m = Member()
        return buf, m, self.lib.xo_zip_find(buf, len(data), kind if kind is not None else self.nes, ctypes.byref(m))

    def extract(self, buf, size, m, room):
        out = ctypes.create_string_buffer(room + 8)
        out.raw = b"\0" * room + b"\x5a" * 8
        code = self.lib.xo_zip_extract(buf, size, ctypes.byref(m), out, room)
        self.assertEqual(out.raw[room:], b"\x5a" * 8)
        return code, out.raw[:m.size] if code == ZIP_OK else None

    # ---- the consoles' kinds
    def test_the_kinds_and_their_games(self):
        self.assertTrue(self.nes)
        for folder in (b"NES", b"Nes", b"nes"):
            self.assertEqual(self.lib.xo_games_kind(folder), self.nes)
        for folder in (b"Snes", b"Megadrive", b"Mastersystem", b"PS1", b"XBOX Original", b"N64"):
            self.assertTrue(self.lib.xo_games_kind(folder), folder)
        self.assertFalse(self.lib.xo_games_kind(b"Nes2"))
        self.assertFalse(self.lib.xo_games_kind(b"images"))
        for name, kind, game in (("Jeu.nes", self.nes, 1), ("JEU.NES", self.nes, 1), ("Jeu.zip", self.nes, 1),
                                 ("Jeu.ZIP", None, 1), ("Jeu.nes.txt", self.nes, 0), ("gamelist.xml", self.nes, 0),
                                 (".nes", self.nes, 0), ("nes", self.nes, 0), ("Jeu.sfc", self.nes, 0),
                                 ("Jeu.nes", None, 0), ("", self.nes, 0)):
            self.assertEqual(self.lib.xo_games_is_game(kind, name.encode()), game, name)

    def test_titles(self):
        for name, title in (("Super Jeu (Europe) (Rev 1).zip", "Super Jeu"), ("Jeu [!].nes", "Jeu"),
                            ("Un  jeu_avec   espaces (USA).nes", "Un jeu avec espaces"), ("Jeu - La suite (Japan).zip", "Jeu - La suite"),
                            ("(Europe).zip", "(Europe)"), ("Sans extension", "Sans extension"), ("a.b.c.nes", "a.b.c"),
                            (".nes", ".nes"), ("Jeu (sans fin.nes", "Jeu"), ("Jeu) (X).nes", "Jeu)")):
            self.assertEqual(self.title(name), title, name)
        out = ctypes.create_string_buffer(b"\xa5" * 12)
        self.lib.xo_games_title(b"Un titre bien trop long pour la place.nes", out, 8)
        self.assertEqual(out.raw[:8], b"Un titr\0")
        self.assertEqual(out.raw[8:12], b"\xa5" * 4)                   # Never past its room.

    # ---- the cards
    XML = ("<?xml version=\"1.0\"?>\n<gameList>\n"
           "  <game id=\"1\" source=\"x\">\n    <path>./Premier Jeu (Europe).zip</path>\n    <name>Premier Jeu</name>\n"
           "    <desc>L&apos;histoire d&#233;bute &amp; continue &lt;ici&gt; &#x2026;\nSecond paragraphe : été, ’, “haut”, œuvre, 日.</desc>\n"
           "    <image>./images/Premier Jeu (Europe).png</image>\n    <releasedate>19870515T000000</releasedate>\n"
           "    <genre>Plateforme</genre>\n    <players>1-2</players>\n    <developer>Studio &quot;Un&quot;</developer>\n"
           "  </game>\n"
           "  <game><path>./Deuxième jeu.nes</path><name>Deuxième</name><image/><desc></desc></game>\n"
           "  <game/>\n"
           "  <game><name>Sans chemin</name></game>\n"
           "  <game><path>./roms/sous/Troisième.zip</path></game>\n"
           "</gameList>\n").encode("utf-8")

    def test_the_cards_and_their_texts(self):
        buf, cards, count = self.cards(self.XML)
        self.assertEqual(count, 3)                                     # The empty one and the one without a path left out.
        first = cards[0]
        self.assertEqual(self.text(buf, len(self.XML), first, PATH), "./Premier Jeu (Europe).zip")
        self.assertEqual(self.text(buf, len(self.XML), first, NAME_F), "Premier Jeu")
        self.assertEqual(self.text(buf, len(self.XML), first, DESC),
                         "L'histoire d\xe9bute & continue <ici> ...\nSecond paragraphe : \xe9t\xe9, ', \"haut\", oeuvre, ?.")
        self.assertEqual(self.text(buf, len(self.XML), first, DATE), "19870515T000000")
        self.assertEqual(self.text(buf, len(self.XML), first, GENRE), "Plateforme")
        self.assertEqual(self.text(buf, len(self.XML), first, PLAYERS), "1-2")
        self.assertEqual(self.text(buf, len(self.XML), first, DEVELOPER), 'Studio "Un"')
        self.assertEqual(self.text(buf, len(self.XML), first, PUBLISHER), "")
        second = cards[1]
        self.assertEqual(self.text(buf, len(self.XML), second, NAME_F), "Deuxi\xe8me")
        self.assertEqual(self.text(buf, len(self.XML), second, IMAGE), "")
        self.assertEqual(self.text(buf, len(self.XML), second, DESC), "")
        self.assertEqual(self.text(buf, len(self.XML), first, NAME_F, room=5), "Prem")    # Cut to its room.

    def test_the_cards_matched_to_the_keys_names(self):
        long_name = "Un nom de jeu tres long (Europe) (En,Fr,De,Es,It) (Rev 1) (Virtual Console).zip"
        xml = ("<gameList>"
               "<game><path>./%s</path><name>Le Long</name></game>"
               "<game><path>./Deuxième jeu.nes</path><name>Deuxième</name></game>"
               "<game><path>./roms/Dans un dossier.ZIP</path><name>Dossier</name></game>"
               "<game><path>./Absent.zip</path><name>Absent</name></game>"
               "<game><path>./Sans nom.nes</path></game>"
               "</gameList>" % long_name).encode("utf-8")
        files = [long_name, "Deuxi\xe8me jeu.nes", "dans un dossier.zip", "Sans nom.nes", "Sans carte (USA).nes"]
        games = (Game * 8)()
        for i, f in enumerate(files):
            games[i].file = key_name(f).encode("ascii")
            games[i].label = self.title(key_name(f)).encode("latin-1")
        buf, cards, count = self.cards(xml)
        self.assertEqual(self.lib.xo_cards_match(buf, len(xml), cards, count, games, len(files)), 4)
        self.assertEqual([g.card for g in games[:5]], [1, 2, 3, 5, 0])
        self.assertEqual([g.label.decode("latin-1") for g in games[:5]],
                         ["Le Long", "Deuxi\xe8me", "Dossier", "Sans nom", "Sans carte"])   # Without a name: its title stays.

    def test_any_file_stays_inside_itself(self):
        r = random.Random(1260)
        for trial in range(1500):
            data = bytearray(self.XML)
            for _ in range(r.randrange(1, 12)):
                kind = r.randrange(4)
                if kind == 0 and data: del data[r.randrange(len(data)):]                       # Cut short.
                elif kind == 1 and data: data[r.randrange(len(data))] = r.randrange(256)
                elif kind == 2: data[r.randrange(len(data) + 1):0] = r.choice([b"<game>", b"</game>", b"&#", b"&", b"<path>", b"\xf0\x9f", b"<"])
                elif kind == 3 and data: del data[r.randrange(len(data)):r.randrange(len(data)) + 30]
            data = bytes(data)
            buf, cards, count = self.cards(data, most=16)
            self.assertLessEqual(count, 16)
            for c in cards[:count]:
                for f in range(9):
                    if c.length[f]: self.assertLessEqual(c.at[f] + c.length[f], len(data), trial)
                self.text(buf, len(data), c, r.randrange(9), room=r.choice([1, 2, 7, 300]))
            games = (Game * 4)()
            for g in games: g.file = b"Premier Jeu (Europe).zip"
            self.lib.xo_cards_match(buf, len(data), cards, count, games, 4)
        # A card that says more than the file holds.
        card = Card()
        card.at[NAME_F], card.length[NAME_F] = 10, 0xfffffff0
        buf = ctypes.create_string_buffer(b"x" * 32, 32)
        self.assertEqual(self.text(buf, 32, card, NAME_F), "")

    # ---- order, letters, lines
    def test_the_order(self):
        labels = ["\xc9t\xe9", "abc", "Abc", "zebre", "\xe9clair", "B", "a", "Abc", "", "10-Yard", "2 joueurs"] * 3
        r = random.Random(7)
        r.shuffle(labels)
        games = (Game * len(labels))()
        for i, l in enumerate(labels):
            games[i].label = l.encode("latin-1")
            games[i].cluster = i
        self.lib.xo_games_sort(games, len(labels))
        expected = sorted(range(len(labels)), key=lambda i: fold(labels[i]))      # Python's sort keeps the order too.
        self.assertEqual([g.cluster for g in games[:len(labels)]], expected)
        many = (Game * 2048)()
        for i in range(2048):
            many[i].label = ("%04d" % r.randrange(500)).encode()
            many[i].cluster = i
        self.lib.xo_games_sort(many, 2048)
        keys = [(many[i].label, many[i].cluster) for i in range(2048)]
        self.assertEqual(keys, sorted(keys))
        self.assertEqual(sorted(k[1] for k in keys), list(range(2048)))         # Each one once.

    def test_the_text_screens_letters(self):
        out = ctypes.create_string_buffer(64)
        self.lib.xo_games_plain("D\xe9j\xe0 vu, \xc7a \xe9t\xe9 !\x01".encode("latin-1"), out, 64)
        self.assertEqual(out.value, b"DEJA VU, CA ETE !?")

    def test_lines(self):
        text = ("Un texte assez long pour tenir sur plusieurs lignes, avec des mots.\n\nUn second paragraphe "
                "avec unmotvraimenttroplongpourtenirsurunelignedelapage et la fin.")
        for width in (10, 20, 33):
            start, length = (ctypes.c_uint32 * 64)(), (ctypes.c_uint32 * 64)()
            cut = ctypes.c_uint32()
            n = self.lib.xo_games_wrap(text.encode(), width, start, length, 64, ctypes.byref(cut))
            lines = [text[start[i]:start[i] + length[i]] for i in range(n)]
            self.assertEqual(cut.value, 0)
            self.assertTrue(all(len(l) <= width for l in lines))
            self.assertEqual(" ".join(" ".join(l.split()) for l in lines if l).replace(" ", ""),
                             text.replace(" ", "").replace("\n", ""))       # Every letter, in order.
            self.assertIn("", lines)                                        # The paragraph's end.
            self.assertTrue(all(not l.startswith(" ") and not l.endswith(" ") for l in lines))
            for l in lines:                                                 # Words whole wherever they fit.
                if l and len(l) < width - 1 and l != lines[-1]: self.assertNotIn("unmotvraiment", l[:3])
        start, length = (ctypes.c_uint32 * 3)(), (ctypes.c_uint32 * 3)()
        cut = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_games_wrap(text.encode(), 20, start, length, 3, ctypes.byref(cut)), 3)
        self.assertEqual(cut.value, 1)

    # ---- the .zip
    def test_a_game_out_of_its_zip(self):
        rom = bytes(random.Random(3).randrange(256) for _ in range(40976))
        for members, method in (([("Jeu.nes", rom)], zipfile.ZIP_DEFLATED), ([("Jeu.nes", rom)], zipfile.ZIP_STORED),
                                ([("lisezmoi.txt", b"x"), ("roms/JEU.NES", rom)], zipfile.ZIP_DEFLATED),
                                ([("autre.zip", b"PK"), ("Jeu.nes", rom)], zipfile.ZIP_DEFLATED)):
            data = a_zip(members, method)
            buf, m, code = self.find(data)
            self.assertEqual(code, ZIP_OK, members[-1][0])
            self.assertEqual(m.name.decode(), members[-1][0])
            self.assertEqual((m.size, m.crc), (len(rom), zlib.crc32(rom)))
            self.assertEqual(self.extract(buf, len(data), m, len(rom)), (ZIP_OK, rom))
            self.assertEqual(self.extract(buf, len(data), m, len(rom) - 1)[0], TOO_LARGE)
        # Written to a stream that cannot go back: sizes after the data (a data descriptor).
        class Stream(io.RawIOBase):
            def __init__(self): self.data = bytearray()
            def writable(self): return True
            def write(self, b): self.data += b; return len(b)
        s = Stream()
        with zipfile.ZipFile(s, "w", zipfile.ZIP_DEFLATED) as z:
            with z.open("Jeu.nes", "w") as f: f.write(rom)
        data = bytes(s.data)
        buf, m, code = self.find(data)
        self.assertEqual(self.extract(buf, len(data), m, len(rom)), (ZIP_OK, rom))
        self.assertEqual(self.lib.xo_crc32(ctypes.create_string_buffer(rom, len(rom)), len(rom)), zlib.crc32(rom))

    def test_a_zip_that_is_not_right(self):
        rom = bytes(range(256)) * 40
        good = a_zip([("Jeu.nes", rom)])
        self.assertEqual(self.find(a_zip([("Jeu.sfc", rom)]))[2], NONE)
        self.assertEqual(self.find(b"pas un zip" * 10)[2], NOT_ZIP)
        self.assertEqual(self.find(b"")[2], NOT_ZIP)
        self.assertEqual(self.find(good, kind=0)[2], NONE)                    # A console XenonOS does not know.
        locked = bytearray(good)
        central = locked.rfind(b"PK\x01\x02")
        locked[central + 8] |= 1
        self.assertEqual(self.find(bytes(locked))[2], UNSUPPORTED)
        bad = bytearray(good)                                               # One byte of the game changed: its CRC.
        local = bytes(bad).find(b"PK\x03\x04")
        bad[local + 30 + 7 + 5] ^= 0xff
        buf, m, code = self.find(bytes(bad))
        self.assertIn(self.extract(buf, len(bad), m, len(rom))[0], (CRC, BAD))
        r = random.Random(126)
        for trial in range(1500):
            data = bytearray(good)
            for _ in range(r.randrange(1, 6)):
                at = r.randrange(len(data))
                if r.randrange(3): data[at] = r.randrange(256)
                else: del data[at:]
                if not data: break
            data = bytes(data)
            buf, m, code = self.find(data)
            if code == ZIP_OK:
                self.assertLessEqual(m.at + m.packed, len(data), trial)
                code, out = self.extract(buf, len(data), m, 20000)
                if code == ZIP_OK: self.assertEqual(out, rom)              # Never a wrong game said right.

    # ---- on a key
    def mount(self, tree):
        image = FatImage(tree, clusters=8192)

        def read(lba, out):
            ctypes.memmove(out, image.read(lba), 512)
            return 0
        self.hook = SECTOR_HOOK(read)
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.assertEqual(self.lib.xo_fat_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p)), 0)
        return image

    def folder(self, parent, name):
        cluster = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_app_folder_in(self.fs, parent, name.encode(), ctypes.byref(cluster)), 1)
        return cluster.value

    def test_the_consoles_on_a_key(self):
        roms = {("Jeu %03d (Europe).zip" % i): a_zip([("Jeu %03d.nes" % i, bytes([i]) * 64)]) for i in range(40)}
        roms.update({"Seul.nes": b"NES\x1a" + bytes(60), "gamelist.xml": b"<gameList/>", "_lisezmoi.txt": b"x",
                     "images": {"Jeu 001 (Europe).png": b"png"}, "Vide.nes": b""})
        tree = {"Games": {"ORBITE": {"ORBITE.XOA": b"x"}, "HomeBrew": {},
                          "Emulator": {"Nintendo": {"Nes": roms, "Snes": {}, "N64": {"lisezmoi.txt": b"x"}},
                                       "Sega": {"Megadrive": {"Un.md": b"md", "Deux.zip": b"PK"}},
                                       "Autre": {"Inconnue": {"x.zip": b"PK", "y.bin": b"b"}},
                                       "Lynx": {"Direct.zip": b"PK"}}}}  # Gb is the Game Boy's since V1.49.3 (test_v1493.py): Lynx, never in the table, in its place.
        self.mount(tree)
        emulator = self.folder(self.folder(0, "GAMES"), "EMULATOR")
        out = (Console * 16)()
        count = self.lib.xo_games_consoles(self.fs, emulator, out, 16)
        found = {(c.maker.decode(), c.folder.decode()): (c.games, bool(c.kind)) for c in out[:count]}
        self.assertEqual(found, {("Nintendo", "Nes"): (41, True), ("Sega", "Megadrive"): (2, True),
                                 ("Autre", "Inconnue"): (1, False), ("", "Lynx"): (1, False)})
        self.assertEqual(self.lib.xo_games_consoles(self.fs, emulator, out, 2), 2)       # At most what is asked.
        nes = next(c for c in out[:count] if c.folder == b"Nes")
        games = (Game * 64)()
        n = self.lib.xo_games_list(self.fs, nes.cluster, nes.kind, games, 64)
        self.assertEqual(n, 41)                                         # Not the empty one, the card file, the folder.
        files = sorted(g.file.decode() for g in games[:n])
        self.assertEqual(files, sorted(list(k for k in roms if k.endswith(".zip")) + ["Seul.nes"]))
        self.assertTrue(all(g.size and g.cluster and not g.card for g in games[:n]))
        self.assertEqual(self.lib.xo_games_list(self.fs, nes.cluster, nes.kind, games, 10), 10)


if __name__ == "__main__":
    unittest.main()
