"""V1.40.0 (M172): the user's "tu vas implémenter la lecture de DVD vidéo", against the kernel's and Cinéma's own code
built for the PC:

- a DVD's films (kernel/vob.c): the names VTS_nn_k.VOB and VIDEO_TS, a title set's pieces gathered (from any piece,
  one following the other, a missing one ending it), the main film (the biggest title set), a film read across its
  pieces and past 4 GiB, a pack scrambled (CSS) or clear, a navigation pack, what is not a pack;
- the browser (kernel/files.c): VIDEO_TS shown as "DVD vidéo", the cursor on the main film on the way in (on its
  page), each piece named, A on the film for Cinéma;
- version 17 of the programs' services (include/xo_app.h, kernel/main.c, kernel/user.c): a document bigger than
  4 GiB, its size's two words and a piece of it from (low, high); a program without rights' checks;
- Cinéma (apps/video): a DVD's film with its uncompressed sound (LPCM, a decoder of FFmpeg's added), and a film of
  more than 4 GiB whose end is read past 4 GiB, by version 17; an older kernel's way kept;
- by the form, kernel/main.c: the film made of its pieces before it is given, refused when scrambled or unread,
  the journal never naming it.
The DVDs here are made up: FFmpeg's test pattern and tones, never a user's."""
import ctypes
import os
from pathlib import Path
import random
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
import test_menu  # noqa: E402
from native_video import FatEntry, load_renderer  # noqa: E402
from test_interface import View  # noqa: E402
from test_v1340 import SCREEN, ACTION, A, B, DOWN  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
USER = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
FILES_H = (ROOT / "include/files.h").read_text(encoding="utf-8")
CINEMA = (ROOT / "apps/video/main.c").read_text(encoding="utf-8")
MEDIA = (ROOT / "apps/video/media.c").read_text(encoding="utf-8")
VIDEOS = ROOT / "tests/videos"
XO_DISK_KEY = 0
ICON_VIDEO = None                                   # Read from include/ui_assets.h below.
GIB = 1 << 30

LIST = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                        ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint32))
FILE = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                        ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32))
GET = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32))
WHY = ctypes.CFUNCTYPE(ctypes.c_uint32)


def icon(name):
    import re
    text = (ROOT / "include/ui_assets.h").read_text(encoding="utf-8")
    body = text[text.index("XO_ICON_"):]
    names = re.findall(r"\b(XO_ICON_[A-Z0-9_]+)\b", re.sub(r"/\*.*?\*/", "", body[:body.index("}")], flags=re.S))
    return names.index(name)


class Vob(ctypes.Structure):                        # include/vob.h
    _fields_ = [("parts", ctypes.c_uint32), ("cluster", ctypes.c_uint32 * 9), ("size", ctypes.c_uint32 * 9),
                ("low", ctypes.c_uint32), ("high", ctypes.c_uint32)]


def content(cluster, offset, n):
    """A file's bytes, made from its number and the place: any piece of any size, at once."""
    out = bytearray(n)
    for i in range(n):
        at = offset + i
        out[i] = (cluster * 131 + at * 7 + (at >> 11)) & 0xff
    return bytes(out)


class Volume:
    """A volume as kernel/fat.h has one (its `list` and `file`): folders by number, each a list of
    (name, directory, size, number) in the order shown; a file's bytes made by `content` unless given."""

    def __init__(self, folders, files=None):
        self.folders, self.files = folders, files or {}
        self.fs = (ctypes.c_uint8 * 4096)()
        self.callbacks = (LIST(self.list), FILE(self.file), GET(self.get), WHY(lambda: 0))
        base = ctypes.addressof(self.fs)
        ctypes.c_uint64.from_address(base + 8).value = ctypes.cast(self.callbacks[0], ctypes.c_void_p).value
        ctypes.c_uint64.from_address(base + 16).value = ctypes.cast(self.callbacks[1], ctypes.c_void_p).value
        ctypes.c_uint32.from_address(base + 24).value = 1
        self.reads = []

    def get(self, problem):
        if problem:
            problem[0] = 0
        return ctypes.addressof(self.fs)

    def list(self, _fs, directory, skip, out, most, count, more):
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

    def file(self, _fs, first, size, offset, out, n, done):
        self.reads.append((first, offset, n))
        n = max(0, min(n, size - offset))
        data = self.files[first][offset:offset + n] if first in self.files else content(first, offset, n)
        ctypes.memmove(out, data, len(data))
        done[0] = len(data)
        return 0


def a_dvd(big=False):
    """A DVD's folder (7): its index, its menu, title set 1 in three pieces, a small title set 2, title set 3 with
    its second piece missing. `big`: title set 1's pieces of 3 GiB each (9 GiB together)."""
    one = 3 * GIB if big else 300000
    entries = [("VIDEO_TS.BUP", 0, 12288, 20), ("VIDEO_TS.IFO", 0, 12288, 21), ("VIDEO_TS.VOB", 0, 40960, 22),
               ("VTS_01_0.BUP", 0, 40960, 23), ("VTS_01_0.IFO", 0, 40960, 24), ("VTS_01_0.VOB", 0, 90000, 25),
               ("VTS_01_1.VOB", 0, one, 31), ("VTS_01_2.VOB", 0, one, 32), ("VTS_01_3.VOB", 0, one // 3, 33),
               ("VTS_02_0.IFO", 0, 8192, 40), ("VTS_02_1.VOB", 0, 200000, 41),
               ("VTS_03_1.VOB", 0, 50000, 51), ("VTS_03_3.VOB", 0, 50000, 53)]
    return {0: [("Autre", 1, 0, 3), ("VIDEO_TS", 1, 0, 7)], 3: [], 7: entries}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class VobTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def name(self, text):
        s, p = ctypes.c_uint32(77), ctypes.c_uint32(77)
        ok = self.lib.xo_vob_name(text.encode("latin-1") if text is not None else None, ctypes.byref(s), ctypes.byref(p))
        return (s.value, p.value) if ok else None

    def test_names(self):
        self.assertEqual(self.name("VTS_01_1.VOB"), (1, 1))
        self.assertEqual(self.name("vts_12_0.vob"), (12, 0))
        self.assertEqual(self.name("VTS_99_9.VOB"), (99, 9))
        for wrong in ("VTS_00_1.VOB", "VTS_1_1.VOB", "VTS_01_1.VOBX", "VTS_01_1.IFO", "VIDEO_TS.VOB", "VTS_0A_1.VOB",
                      "VTS-01_1.VOB", "", None):
            self.assertIsNone(self.name(wrong), wrong)
        self.assertEqual([self.lib.xo_vob_dvd_folder(n) for n in (b"VIDEO_TS", b"video_ts", b"VIDEO_TSX", b"AUDIO_TS", None)],
                         [1, 1, 0, 0, 0])

    def gather(self, volume, set_, part):
        v = Vob()
        ok = self.lib.xo_vob_gather(ctypes.addressof(volume.fs), 7, set_, part, ctypes.byref(v))
        return ok, [(v.cluster[i], v.size[i]) for i in range(v.parts)], v.low | v.high << 32

    def test_pieces_one_after_the_other(self):
        dvd = Volume(a_dvd())
        self.assertEqual(self.gather(dvd, 1, 1), (1, [(31, 300000), (32, 300000), (33, 100000)], 700000))
        self.assertEqual(self.gather(dvd, 1, 2), (1, [(32, 300000), (33, 100000)], 400000))
        self.assertEqual(self.gather(dvd, 3, 1), (1, [(51, 50000)], 50000))      # The second piece is missing.
        self.assertEqual(self.gather(dvd, 3, 2), (0, [], 0))
        self.assertEqual(self.gather(dvd, 2, 0), (0, [], 0))                     # A menu is not a film.
        self.assertEqual(self.gather(dvd, 4, 1), (0, [], 0))
        self.assertEqual(self.lib.xo_vob_main(ctypes.addressof(dvd.fs), 7), 1)
        self.assertEqual(self.lib.xo_vob_main(ctypes.addressof(dvd.fs), 3), 0)    # No DVD there.
        folders = a_dvd()
        folders[7] = [e if e[0] != "VTS_02_1.VOB" else ("VTS_02_1.VOB", 0, 900000, 41) for e in folders[7]]
        self.assertEqual(self.lib.xo_vob_main(ctypes.addressof(Volume(folders).fs), 7), 2)

    def read(self, volume, v, at, n):
        out = (ctypes.c_uint8 * max(n, 1))()
        done = ctypes.c_uint32(99)
        code = self.lib.xo_vob_read(ctypes.addressof(volume.fs), ctypes.byref(v), at & 0xffffffff, at >> 32, out, n,
                                    ctypes.byref(done))
        self.assertEqual(code, 0)
        return bytes(out[:done.value])

    def test_read_across_the_pieces(self):
        dvd = Volume(a_dvd())
        v = Vob()
        self.lib.xo_vob_gather(ctypes.addressof(dvd.fs), 7, 1, 1, ctypes.byref(v))
        whole = content(31, 0, 300000) + content(32, 0, 300000) + content(33, 0, 100000)
        rng = random.Random(14)
        for _ in range(60):
            at = rng.randrange(0, 700100)
            n = rng.randrange(0, 70000)
            self.assertEqual(self.read(dvd, v, at, n), whole[at:at + n], (at, n))
        self.assertEqual(self.read(dvd, v, 299990, 20), whole[299990:300010])
        self.assertEqual(self.read(dvd, v, 700000, 10), b"")

    def test_past_four_gib(self):
        dvd = Volume(a_dvd(big=True))
        ok, parts, total = self.gather(dvd, 1, 1)
        self.assertEqual((ok, total), (1, 7 * GIB))
        v = Vob()
        self.lib.xo_vob_gather(ctypes.addressof(dvd.fs), 7, 1, 1, ctypes.byref(v))
        self.assertEqual((v.low, v.high), ((7 * GIB) & 0xffffffff, 1))
        for at, n in ((5 * GIB, 4096), (3 * GIB - 100, 300), (6 * GIB + 12345, 5000), (7 * GIB - 10, 100)):
            part, local = (31, at) if at < 3 * GIB else (32, at - 3 * GIB) if at < 6 * GIB else (33, at - 6 * GIB)
            got = self.read(dvd, v, at, n)
            if at + n <= 3 * GIB or (at >= 3 * GIB and at + n <= 6 * GIB) or at >= 6 * GIB:
                self.assertEqual(got, content(part, local, min(n, 7 * GIB - at)), (at, n))
            else:                                                       # Across a piece's end.
                self.assertEqual(got, content(31, at, 3 * GIB - at) + content(32, 0, at + n - 3 * GIB))

    @staticmethod
    def pack(*packets, mpeg1=False):
        head = b"\x00\x00\x01\xba" + (b"\x21" if mpeg1 else b"\x44") + b"\x00\x04\x00\x04\x01\x01\x89\xc3" + b"\xf8"
        body = b"".join(packets)
        return (head + body + b"\xff" * 2048)[:2048]

    @staticmethod
    def pes(stream, flags=0x80, length=40):
        return b"\x00\x00\x01" + bytes([stream]) + struct.pack(">H", length) + bytes([flags, 0x80, 5]) + b"\x00" * (length - 3)

    def test_packs(self):
        P = self.lib.xo_vob_pack
        CLEAR, SCRAMBLED, NO_PACKET, NOT_A_PACK = range(4)
        nav = self.pes(0xbb, length=18) + self.pes(0xbf, length=980) + self.pes(0xbf, length=1018)
        self.assertEqual(P(self.pack(self.pes(0xe0))), CLEAR)
        self.assertEqual(P(self.pack(self.pes(0xe0, flags=0x80 | 0x10))), SCRAMBLED)     # CSS's bits.
        self.assertEqual(P(self.pack(self.pes(0xbd, flags=0x80 | 0x30))), SCRAMBLED)
        self.assertEqual(P(self.pack(self.pes(0xc0, flags=0x84))), CLEAR)
        self.assertEqual(P(self.pack(nav[:6 + 18])), NO_PACKET)                         # A system header, then nothing.
        self.assertEqual(P(self.pack(self.pes(0xbe, length=1990))), NO_PACKET)          # Padding.
        self.assertEqual(P(b"\x00" * 2048), NOT_A_PACK)
        self.assertEqual(P(self.pack(self.pes(0xe0), mpeg1=True)), NOT_A_PACK)
        film = (VIDEOS / "dvd-lpcm.vob").read_bytes()
        kinds = [P(film[i:i + 2048]) for i in range(0, 40 * 2048, 2048)]
        self.assertIn(CLEAR, kinds)
        self.assertNotIn(SCRAMBLED, kinds)
        self.assertNotIn(NOT_A_PACK, kinds)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class BrowserTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)

    def open(self, folders):
        self.volume = Volume(folders)
        self.lib.xo_disk_set_nas(ctypes.cast(self.volume.callbacks[2], ctypes.c_void_p),
                                 ctypes.cast(self.volume.callbacks[3], ctypes.c_void_p))
        self.lib.xo_files_open_nas()
        self.lib.xo_menu_files()

    def setUp(self):
        test_menu.MenuTests.setUp(self)

    def tearDown(self):
        self.lib.xo_disk_select(XO_DISK_KEY)
        self.lib.xo_disk_set_nas(None, None)

    lines = test_menu.MenuTests.lines
    press = test_menu.MenuTests.press

    def chosen(self):
        return next(l[2:50].rstrip() for l in self.lines() if l.startswith(">"))

    def rows(self):
        v = View.from_address(self.lib.xo_view_now())
        return [(v.row[i].label.decode("latin-1"), v.row[i].detail.decode("latin-1"), v.row[i].icon) for i in range(v.rows)]

    def test_a_dvd_folder(self):
        self.open(a_dvd())
        self.assertTrue(any(l.startswith("  ") and "VIDEO_TS" in l and l.rstrip().endswith("<DVD VIDEO>")
                            for l in self.lines()))
        self.assertIn(("VIDEO_TS", "DVD vid\xe9o", icon("XO_ICON_VIDEO")), self.rows())
        self.assertIn(("Autre", "Dossier", icon("XO_ICON_FOLDER")), self.rows())
        self.press(DOWN)
        self.press(A)                                                       # In: on its main film.
        self.assertEqual(self.chosen(), "VTS_01_1.VOB")
        details = {label: detail for label, detail, _ in self.rows()}
        self.assertEqual(details["VTS_01_1.VOB"], "Film du DVD  \xb7  293 Ko")
        self.assertEqual(details["VTS_01_2.VOB"], "Suite du film  \xb7  293 Ko")
        self.assertEqual(details["VTS_01_0.VOB"].split("  ")[0], "Menu du DVD")
        self.assertEqual(details["VIDEO_TS.VOB"].split("  ")[0], "Menu du DVD")
        self.assertEqual(details["VIDEO_TS.IFO"].split("  ")[0], "Index du DVD")
        self.assertEqual(details["VTS_01_0.BUP"].split("  ")[0], "Index du DVD")
        self.press(A)
        self.assertEqual(FatEntry.from_address(self.lib.xo_files_selected()).name, b"VTS_01_1.VOB")

    def test_the_main_film_on_its_page(self):
        folders = a_dvd()
        small = [("VTS_%02d_%d.VOB" % (s, p), 0, 1000, 100 + s * 10 + p) for s in (1, 2, 3) for p in range(4)]
        folders[7] = sorted([e for e in folders[7] if not e[0].startswith(("VTS_01", "VTS_02", "VTS_03"))] + small
                            + [("VTS_05_1.VOB", 0, 5000000, 151), ("VTS_05_2.VOB", 0, 300, 152)])
        self.open(folders)
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.chosen(), "VTS_05_1.VOB")                     # Past the first page.
        self.assertIn("PAGE 2 SUR 2", " ".join(self.lines()))
        details = {label: detail for label, detail, _ in self.rows()}
        self.assertTrue(details["VTS_05_1.VOB"].startswith("Film du DVD"))
        self.press(B)
        self.press(A)                                                       # "Autre": an ordinary folder.
        self.assertFalse(any("Film du DVD" in d for _, d, _ in self.rows()))


class SourceTests(unittest.TestCase):
    def test_version_17(self):
        self.assertIn("#define XO_API_VERSION 18u", HEADER)       # V1.49.0: 18, the chip for programs.
        self.assertIn("    XO_REQUEST_GAME_STORE, XO_REQUEST_GAME_FETCH,", HEADER)
        self.assertIn("    XO_REQUEST_DOC_SIZE_FAR, XO_REQUEST_DOC_READ_FAR," + chr(10), HEADER)   # V1.49.0: more after.
        tail = HEADER[HEADER.index("u32 (*game_fetch)(u32 kind, void *out, u32 room);"):]
        self.assertLess(tail.index("u32 (*doc_size_far)(u32 *high);"), tail.index("u32 (*doc_read_far)(u32 low, u32 high"))
        self.assertLess(tail.index("u32 (*doc_read_far)"), tail.index("};"))
        self.assertIn("xo_user_game_fetch, \\" + chr(10) + "        xo_user_doc_size_far, xo_user_doc_read_far, xo_user_chip_start", HEADER)  # V1.49.0.
        self.assertIn("api_film_show_own, api_game_store_own, api_game_fetch_own, api_doc_size_far, api_doc_read_far," + chr(10), MAIN)  # V1.49.0.
        self.assertIn("remote_game_fetch, remote_doc_size_far, remote_doc_read_far," + chr(10), MAIN)  # V1.49.0.
        self.assertIn("XO_REQUEST_DOC_SIZE_FAR == CALL_DOC_SIZE_FAR && XO_REQUEST_DOC_READ_FAR == CALL_DOC_READ_FAR", MAIN)
        self.assertIn("    case XO_REQUEST_DOC_SIZE_FAR:           /* V1.40.0: where its high word goes */" + chr(10)
                      + "        values[0] = xo_user_memory(program, a, 4, 4);", USER)
        self.assertIn("    case XO_REQUEST_DOC_READ_FAR:           /* V1.40.0: where in it (low, high), out, bytes */" + chr(10)
                      + "        values[2] = xo_user_memory(program, c, d, 1);", USER)

    def test_the_film_before_it_is_given(self):
        video = MAIN[MAIN.index("static void open_video(void) {"):]
        video = video[:video.index(chr(10) + "}" + chr(10))]
        self.assertEqual(video.count("if (!dvd_ready(file)) return;"), 2)
        for first, then in (("if (!dvd_ready(file)) return;", "document_film(file);"),):
            at = 0
            for _ in range(2):
                a = video.index(first, at)
                self.assertLess(a, video.index(then, a))
                at = a + 1
        ready = MAIN[MAIN.index("static u32 dvd_ready(const struct xo_fat_entry *file) {"):]
        ready = ready[:ready.index(chr(10) + "}" + chr(10))]
        self.assertIn("XO_FILES_DVD_PROTECTED", ready)
        self.assertIn("XO_FILES_DVD_UNREADABLE", ready)
        self.assertNotIn("file->name)", ready.replace("xo_vob_name(file->name,", ""))   # Never in the journal.
        self.assertIn("XO_FILES_DVD_PROTECTED, XO_FILES_DVD_UNREADABLE };", FILES_H)

    def test_cinema_far(self):
        self.assertIn("xo->version >= 17u ? xo->doc_read_far((uint32_t)ici, (uint32_t)(ici >> 32)", CINEMA)
        self.assertIn("if (xo->version >= 17u) bas = xo->doc_size_far(&haut);", CINEMA)
        self.assertIn("uint64_t taille, position;", MEDIA)


try:
    import test_v1190 as films
    import test_v1250 as chips
except Exception:                                   # noqa: BLE001 - their harness is Windows's
    films = None

if films is not None:
    SIZE_FAR = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32))
    READ_FAR = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)

    class Api17(ctypes.Structure):
        _fields_ = chips.Api15._fields_ + [("game_store", ctypes.c_void_p), ("game_fetch", ctypes.c_void_p),
                                           ("doc_size_far", SIZE_FAR), ("doc_read_far", READ_FAR)]

    class Far:
        """A film of more than 4 GiB: `film` (its packs of 2048 bytes) again and again; `middle`: the reads more
        than 16 MiB from its start and 64 MiB from its end (its length is looked for at its end: never there)."""

        def __init__(self, film, copies):
            self.film, self.total, self.middle = film, len(film) * copies, 0

        def __len__(self):
            return self.total

        def __getitem__(self, s):
            start, stop = s.start or 0, min(s.stop, self.total)
            if stop <= start:
                return b""
            if 16 << 20 < start < self.total - (64 << 20):
                self.middle += 1
            n, at = len(self.film), start % len(self.film)
            return ((self.film * ((stop - start) // n + 2))[at:at + stop - start])

    class FarKernel(chips.ChipKernel):
        """Version 17 (the chip refuses its pictures: the processor's way, each one presented)."""

        def __init__(self, *args, version=17, pictures=30, **options):
            super().__init__(*args, takes=0, driver=self.after, **options)
            old = self.api
            self.api = Api17()
            ctypes.memmove(ctypes.byref(self.api), ctypes.byref(old), ctypes.sizeof(old))
            self.api.version = version
            self.far_callbacks = (SIZE_FAR(self.doc_size_far), READ_FAR(self.doc_read_far))
            self.api.doc_size_far, self.api.doc_read_far = self.far_callbacks
            self.far, self.near, self.shown, self.most_pictures = [], [], 0, pictures

        @staticmethod
        def after(kernel):                         # B once enough pictures were shown, or at the end.
            if (kernel.shown >= kernel.most_pictures or getattr(kernel.data, "middle", 0) or kernel.says(films.ENDED)
                    or kernel.polls > kernel.most_polls):
                return (1, films.B if kernel.polls % 2 else 0)
            return (1, 0)

        def gfx_present(self):
            self.shown += 1
            super().gfx_present()

        def doc_name(self, out, capacity):
            size = super().doc_name(out, capacity)
            return min(len(self.data), 0xffffffff) if size or len(self.data) else 0

        def doc_read(self, offset, out, size):
            self.near.append(offset)
            return super().doc_read(offset, out, size)

        def doc_size_far(self, high):
            high[0] = len(self.data) >> 32
            return len(self.data) & 0xffffffff

        def doc_read_far(self, low, high, out, size):
            at = low | high << 32
            self.far.append(at)
            chunk = self.data[at:at + size]
            ctypes.memmove(out, chunk, len(chunk))
            return len(chunk)

    class FilmTests(films.VideoBase):
        def test_a_dvd_film_with_its_uncompressed_sound(self):
            k = self.video("dvd-lpcm.vob", save={})
            self.assertGreater(k.blits_seen, 10)
            self.assertGreater(k.frames(), 48000)                          # Its two seconds heard.
            self.assertIn(48000, k.rates)

        def test_more_than_four_gib(self):
            film = (VIDEOS / "mpeg2-ac3.mpg").read_bytes()
            data = Far(film, (4 * GIB) // len(film) + 40)
            k = self.play(FarKernel("VTS_01_1.VOB", data, save={}))
            self.assertGreaterEqual(k.shown, 30)
            self.assertEqual(k.near, [])                                   # Version 17: only doc_read_far.
            past = [at for at in k.far if at >> 32]
            self.assertTrue(past)                                          # Its end, read past 4 GiB.
            self.assertEqual(data.middle, 0)                               # Its start played, its end looked at.
            old = Far(film, (4 * GIB) // len(film) + 40)
            k = self.play(FarKernel("VTS_01_1.VOB", old, save={}, version=16))   # An older kernel: doc_read only.
            self.assertGreaterEqual(k.shown, 30)
            self.assertEqual(k.far, [])
            self.assertTrue(all(at < 1 << 32 for at in k.near))


# ---- V1.40.0, the user's "Oui, ajoute-le": what the journal says of the drive's connection every 5 s
import test_v1210 as socks  # noqa: E402
import test_v1380  # noqa: E402


class TcpStats(ctypes.Structure):                  # include/sock.h
    _fields_ = [(n, ctypes.c_uint32) for n in ("ahead", "again", "resent", "full", "shut", "probes", "said_again",
                                               "sacked")]                  # V1.44.0: the last one.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CountTests(unittest.TestCase):
    PAGE = bytes(random.Random(40).randrange(256) for _ in range(120000))

    def take(self, w):
        s = TcpStats()
        w.lib.xo_socks_take_stats(w.n, ctypes.byref(s))
        return (s.ahead, s.again, s.resent, s.full, s.shut)

    def fetch(self, w, size):
        """The page read whole, the request received, everything acknowledged."""
        w.listen[(socks.SERVER, 443)] = (self.PAGE[:size], True)
        c = w.open("example.com")
        w.run(100)
        w.send(c, b"GET")
        got = bytearray()
        w.run(60000, reader=lambda: got.extend(w.receive(c)),
              until=lambda: (w.state(c) == socks.ENDED and len(got) == size and w.peer().received == b"GET"
                             and w.peer().una == w.peer().nxt))
        self.assertEqual(bytes(got), self.PAGE[:size])

    def test_out_of_order_then_back_to_zero(self):
        w = socks.World(self)
        w.reorder = lambda segments: segments[1:2] + segments[:1] + segments[2:]
        self.fetch(w, 50000)
        ahead, again, resent, full, shut = self.take(w)
        self.assertGreater(ahead, 0)
        self.assertEqual((resent, full), (0, 0))
        self.assertEqual(self.take(w), (0, 0, 0, 0, 0))         # Taken: counted again from zero.

    def test_the_other_side_sends_again(self):
        w = socks.World(self)
        until = w.now + 1500

        def drop(kind, s):                                        # Our acknowledgements lost for 1.5 s.
            return kind == "tcp" and not s["data"] and not s["flags"] & socks.SYN and w.now < until
        w.drop = drop
        self.fetch(w, 30000)
        ahead, again, resent, full, shut = self.take(w)
        self.assertGreater(again, 0)                              # What it had already, again.
        self.assertEqual(full, 0)

    def test_ours_sent_again(self):
        w = socks.World(self)
        lost = {"data": 1}

        def drop(kind, s):
            if kind == "tcp" and s["data"] and lost["data"]:
                lost["data"] -= 1
                return True
            return False
        w.drop = drop
        self.fetch(w, 20000)
        self.assertGreater(self.take(w)[2], 0)

    def test_a_window_shut_and_never_too_full(self):
        w = socks.World(self)
        w.listen[(socks.SERVER, 443)] = (self.PAGE + self.PAGE, True)    # V1.42.0: more than the ring holds.
        c = w.open("example.com")
        w.run(100)
        w.send(c, b"GET")
        w.run(3000)                                               # Nothing read: 128 KiB, then a shut window.
        ahead, again, resent, full, shut = self.take(w)
        self.assertGreater(shut, 0)
        self.assertEqual(full, 0)                                 # Never more came than it had room for.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DriveCountTests(test_v1380.AheadTests):
    def test_a_block_asked_ahead_let_go(self):
        for at in (0, 65536):                                     # Read on: the next one asked ahead,
            self.assertEqual(self.read(self.film, at, 65536)[0], 0)
        self.assertEqual(self.read(self.film, 900000, 1000)[0], 0)  # then elsewhere.
        s = self.stats()
        self.assertEqual(s.dropped, 1)
        self.assertLessEqual(s.longest_ms, s.wait_ms)
        self.assertEqual((self.stats().dropped, self.stats().longest_ms), (0, 0))


class JournalTests(unittest.TestCase):
    def test_said_when_there_is_something_and_never_a_name(self):
        beat = MAIN[MAIN.index("static void nas_beat(void) {"):]
        beat = beat[:beat.index(chr(10) + "}" + chr(10))]
        self.assertLess(beat.index("xo_socks_take_stats(&nas_net, &tcp);"), beat.index("if (!st.bytes) return;"))
        self.assertLess(beat.index('"TCP 5S : "'), beat.index("if (!st.bytes) return;"))
        self.assertLess(beat.index('"LECTEUR RESEAU 5S : PIRE ATTENTE "'), beat.index("if (!st.bytes) return;"))
        self.assertIn("if (tcp.ahead || tcp.again || tcp.resent || tcp.full || tcp.shut) {", beat)
        self.assertIn("if (st.longest_ms >= 1000u || st.dropped) {", beat)
        self.assertNotIn("name", beat)


if __name__ == "__main__":
    unittest.main()
