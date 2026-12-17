"""V1.82.0, on Windows x64: the user's "si on rip un CD audio il faut créer un dossier avec le nom de l'album et le
titre des tracks", and "il faut aussi pouvoir jouer avec un vrai CD de PlayStation dans le lecteur".

When MusicBrainz said the album and the titles (V1.80.0), a whole CD copied (X on the disc's page) goes into a
folder named after the album ("Album (2)" when it is taken), each track as "01 Its title.wav", the head of each file
carrying its titles; a letter with an accent loses it, a sign neither disk takes is left out. Without titles,
nothing changes: "CD 01", "Piste 01.wav".

A PlayStation's disc (ISO 9660, its system "PLAYSTATION") is known as one, and read for PS1.XOA as an image of it:
whole sectors of 2352 bytes by READ CD when the drive gives them, else its data alone. The discs and the drive are
assumed from the public standards (tests/dvd_sim.py); nothing here was seen on a console.
"""
import struct
import ctypes
import os
import unittest
from pathlib import Path

from dvd_sim import AudioDisc, IsoImage
from native_video import load_renderer
from test_disc_copy import ONE, TWO, Bench
from test_hdd_write import action_number
from test_v180 import X, A, B, copy_many

ROOT = Path(__file__).resolve().parents[1]
HEAD_MAKER = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_void_p))


def name_of(lib, title, room=43):
    out = ctypes.create_string_buffer(room)
    lib.xo_disk_title_name(title, out, room)
    return out.value


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AlbumFolderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.copy_action = action_number("XO_ACTION_HDD_COPY")
        cls.lib.xo_disk_title_name.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32]
        cls.lib.xo_disk_album.argtypes = [ctypes.c_char_p]
        cls.lib.xo_disk_album_folder.restype = ctypes.c_char_p
        cls.lib.xo_disk_copy_heads.argtypes = [ctypes.c_void_p]

    def bench(self, disc):
        bench = Bench(self.lib, disc)
        self.addCleanup(bench.close)
        self.addCleanup(self.lib.xo_disk_copy_heads, None)
        return bench

    def exists(self, bench, path):
        try:
            return bench.content(path)[0]
        except KeyError:
            return None

    def name(self, bench, titles, album):
        """What kernel/main.c's cd_name_rows gives once MusicBrainz answered: the titles, then the album."""
        stride = 48
        names = b"".join(t.ljust(stride, b"\0")[:stride] for t in titles)
        self.lib.xo_disk_track_names(names, stride, len(titles))
        self.lib.xo_disk_album(album)

    def test_titles_as_names(self):
        lib = self.lib
        self.assertEqual(name_of(lib, b"Nuits d'\xe9t\xe9"), b"Nuits dete")           # Accents gone, "'" left out.
        self.assertEqual(name_of(lib, b"\xc6on \xdfcherzo \xc7a"), b"AEon sscherzo Ca")
        self.assertEqual(name_of(lib, b"  A/B: live?  "), b"A B live")                # Signs neither disk takes.
        self.assertEqual(name_of(lib, b"Vol. 2 (Remix)"), b"Vol 2 (Remix)")         # A dot would be an extension.
        self.assertEqual(name_of(lib, b"\"*?<>|"), b"")                               # Nothing left.
        self.assertEqual(name_of(lib, b"x" * 80), b"x" * 42)                          # The disks' 42 at most.
        self.assertEqual(name_of(lib, b"abcdef", 4), b"abc")
        self.assertEqual(name_of(lib, None), b"")

    def test_the_whole_cd_in_its_album_folder(self):
        bench = self.bench(AudioDisc([ONE, TWO]))
        self.name(bench, [b"Premi\xe8re", b"Deux: la suite"], b"Nuits d'\xe9t\xe9")
        self.assertEqual(self.lib.xo_disk_album_folder(), b"Nuits dete")
        self.assertEqual(bench.press(X), 0)
        lines = bench.lines()
        self.assertIn("DOSSIER : XENONOS/MUSIQUE/Nuits dete, UN NOUVEAU DOSSIER", lines)
        self.assertIn("(SUIVI DE (2) S'IL EXISTE DEJA, ET AINSI DE SUITE)", lines)
        self.assertIn("CHAQUE PISTE AU NOM DE SON TITRE", lines)
        self.assertEqual(bench.press(A), self.copy_action)
        code, many, count, rip = copy_many(bench)
        self.assertEqual((code, many.done, count, rip, many.made), (0, 2, 2, 1, b"Nuits dete"))
        self.assertEqual(len(self.exists(bench, "XENONOS/MUSIQUE/Nuits dete/01 Premiere.wav")), 44 + len(ONE))
        self.assertEqual(len(self.exists(bench, "XENONOS/MUSIQUE/Nuits dete/02 Deux la suite.wav")), 44 + len(TWO))
        self.assertIn("DANS LE NOUVEAU DOSSIER : Nuits dete", bench.lines())
        bench.press(B)
        bench.press(X)
        bench.press(A)
        code, many, _, _ = copy_many(bench)                             # Again: "(2)", its names as they are.
        self.assertEqual((code, many.made, many.renamed), (0, b"Nuits dete (2)", 0))
        self.assertEqual(len(self.exists(bench, "XENONOS/MUSIQUE/Nuits dete (2)/01 Premiere.wav")), 44 + len(ONE))

    def test_a_long_album_numbered_within_42(self):
        bench = self.bench(AudioDisc([ONE]))
        self.name(bench, [b"Un"], b"A" * 47)
        for k, expected in ((1, b"A" * 42), (2, b"A" * 38 + b" (2)")):
            bench.press(X)
            bench.press(A)
            code, many, _, _ = copy_many(bench)
            self.assertEqual((code, many.made), (0, expected), k)
            self.assertIsNotNone(self.exists(bench, "XENONOS/MUSIQUE/%s/01 Un.wav" % expected.decode()))
            bench.press(B)

    def test_without_titles_as_before(self):
        bench = self.bench(AudioDisc([ONE, TWO]))
        self.name(bench, [], None)
        bench.press(X)
        self.assertIn("DOSSIER : XENONOS/MUSIQUE/CD 01, UN NOUVEAU DOSSIER", bench.lines())
        bench.press(A)
        code, many, _, _ = copy_many(bench)
        self.assertEqual((code, many.made), (0, b"CD 01"))
        self.assertIsNotNone(self.exists(bench, "XENONOS/MUSIQUE/CD 01/Piste 02.wav"))

    def test_a_track_without_its_title_keeps_its_number(self):
        bench = self.bench(AudioDisc([ONE, TWO]))
        self.name(bench, [b"Un", b"?!"], b"Album")
        bench.press(X)
        bench.press(A)
        code, many, _, _ = copy_many(bench)
        self.assertEqual((code, many.made), (0, b"Album"))
        self.assertIsNotNone(self.exists(bench, "XENONOS/MUSIQUE/Album/01 Un.wav"))
        self.assertIsNotNone(self.exists(bench, "XENONOS/MUSIQUE/Album/Piste 02.wav"))

    def test_the_head_with_its_titles(self):
        bench = self.bench(AudioDisc([ONE, TWO]))
        self.name(bench, [b"Un", b"Deux"], b"Album")
        heads = {}

        def make(track, out):
            head = b"RIFF" + bytes(4) + b"WAVE" + b"LIST" + bytes(4) + b"INFOINAM" + b"T%d" % track
            heads[track] = ctypes.create_string_buffer(head, len(head))
            out[0] = ctypes.cast(heads[track], ctypes.c_void_p).value
            return len(head)
        maker = HEAD_MAKER(make)
        self.lib.xo_disk_copy_heads(ctypes.cast(maker, ctypes.c_void_p))
        bench.press(X)
        bench.press(A)
        code, many, _, _ = copy_many(bench)
        self.assertEqual(code, 0)
        two = self.exists(bench, "XENONOS/MUSIQUE/Album/02 Deux.wav")
        self.assertEqual(two[:len(heads[2].raw)], heads[2].raw)          # Its head, then its sound.
        self.assertEqual(len(two), len(heads[2].raw) + len(TWO))
        self.assertEqual(two[len(heads[2].raw):], TWO)

    def test_a_playstation_disc_read_whole(self):
        lib = self.lib
        lib.xo_disk_playstation.restype = ctypes.c_uint32
        tree = {"SYSTEM.CNF": b"BOOT = cdrom:\\SLES_000.00;1\r\n", "SLES_000.00": bytes(range(256)) * 400}
        disc = IsoImage(tree, system=b"PLAYSTATION")
        bench = self.bench(disc)
        self.assertEqual(lib.xo_disk_playstation(), 1)
        self.assertEqual(lib.xo_files_disc_game(), 1)
        each = ctypes.c_uint32()
        sectors = lib.xo_disk_image(ctypes.byref(each))
        self.assertEqual((sectors, each.value), (len(disc.sectors), 2352))
        self.assertGreater(sectors, 40)
        out = ctypes.create_string_buffer(2352 * 20)
        self.assertEqual(lib.xo_disk_image_read(15, 20, 2352, out), 0)      # More than one READ CD carries.
        for k in range(20):
            self.assertEqual(out.raw[k * 2352:(k + 1) * 2352], disc.raw(15 + k), k)
        self.assertEqual(out.raw[2352 + 24:2352 + 24 + 12], b"\x01CD001\x01\x00PLAY")       # Sector 16: its descriptor.
        packets = [bytes(p) for p in bench.drive.packets if p[0] == 0xbe]
        self.assertTrue(packets and all(p[9] == 0xf8 for p in packets))
        self.assertNotEqual(lib.xo_disk_image_read(len(disc.sectors) - 1, 2, 2352, out), 0)   # Past its end.

    def test_its_data_alone_when_the_drive_refuses_whole_sectors(self):
        lib = self.lib
        disc = IsoImage({"SYSTEM.CNF": b"BOOT"}, system=b"PLAYSTATION")
        bench = self.bench(disc)
        bench.drive.raw_refused = True
        each = ctypes.c_uint32()
        self.assertEqual(lib.xo_disk_image(ctypes.byref(each)), len(disc.sectors))
        self.assertEqual(each.value, 2048)
        out = ctypes.create_string_buffer(2048 * 3)
        self.assertEqual(lib.xo_disk_image_read(16, 3, 2048, out), 0)
        self.assertEqual(out.raw, b"".join(disc.sectors[16:19]))

    def test_another_disc_is_not_a_game(self):
        lib = self.lib
        for system in (b"", b"PLAYSTATION 2", b"WIN32"):
            bench = self.bench(IsoImage({"A.TXT": b"a"}, system=system))
            self.assertEqual((lib.xo_disk_playstation(), system), (1 if system == b"PLAYSTATION 2" else 0, system))
            each = ctypes.c_uint32()
            if system != b"PLAYSTATION 2":
                self.assertEqual(lib.xo_disk_image(ctypes.byref(each)), 0)
                self.assertEqual(each.value, 0)
            bench.close()
        bench = self.bench(AudioDisc([ONE]))
        self.assertEqual((lib.xo_disk_playstation(), lib.xo_files_disc_game()), (0, 0))

    def test_the_form_of_the_disc_game(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertIn("if (document.source == DOCUMENT_DISC) {", main)
        self.assertIn("return disc_piece(offset, (u8 *)out, bytes) ? 0u : bytes;", main)
        self.assertIn("} else if (action == XO_ACTION_DISC_GAME) {\n            disc_game_play();", main)
        self.assertIn("document.saves = document.resume = 0;", main)              # No state kept of a disc.
        self.assertIn("console.kind = xo_games_kind(\"PS1\");", main)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (!menu.disc_audio && xo_files_disc_game()) return XO_ACTION_DISC_GAME;", menu)
        dvd = (ROOT / "kernel/dvd.c").read_text(encoding="utf-8")
        self.assertIn("return read_cd_many(sector, count, out, 0xf8);", dvd)

    def test_the_form_in_the_kernel(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertIn("xo_disk_album(cd.done == 1u ? cd.found.album : 0);", main)
        self.assertIn("xo_disk_copy_heads(track ? rip_head : 0);", main)
        self.assertIn("\"DISQUE DUR : COPIE DE TOUT LE CD, EN WAV, AU NOM DE L'ALBUM ET DES TITRES\"", main)
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("xo_disk_album(0);", disk)                         # Forgotten with the titles.


if __name__ == "__main__":
    unittest.main()
