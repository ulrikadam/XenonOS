"""V1.23.1 (the user's "les vidéos doivent être très fluides", 7 December 2026, after V1.23.0 on the console:
a 720p film decoded at 25 pictures a second and shown at 7 to 11): the pictures' colours through the vector
unit without any multiplication (apps/video/couleur.c, the Xenon has none there), the kernel's copy of a
program's picture four points at a time (kernel/gfx.c), every task for a heavy film's decoding, the sound
kept until the pictures are ready.

Run on the PC: the very lines of couleur.c, compiled for it, against the same sums in plain integers, the
true colours, and the tables of V1.19.0. That the Xenon runs its own vectors the same way is checked by the
program itself at each start (couleur_sure), not here."""
import ctypes
import os
from pathlib import Path
import random
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig, vector_problems, NO_VA, NO_VX  # noqa: E402
import test_v1190 as video  # noqa: E402
from test_v1190 import VideoBase, VideoKernel, VIDEOS  # noqa: E402
from test_app import B, X  # noqa: E402

APP = ROOT / "apps/video"
HOST = ROOT / "build/host-tests"
SOURCE = (APP / "couleur.c").read_text(encoding="utf-8")
PC = ["--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
      "-mno-stack-arg-probe", "-nostdinc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror",
      "-I", str(APP), "-I", str(ROOT / "include"), "-isystem", str(APP / "libc")]   # APP first: its video.h.
CONSOLE = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin",
           "-fno-stack-protector", "-fno-pic", "-fno-pie", "-nostdinc", "-mcpu=powerpc", "-mhard-float", "-maltivec",
           "-std=c11", "-O2", "-fno-vectorize", "-fno-slp-vectorize", "-I", str(APP), "-I", str(ROOT / "include"),
           "-isystem", str(APP / "libc")]
EXPORTS = ("couleur_prepare", "couleur_sure", "couleur_paire", "couleur_reference", "couleur_melange",
           "couleur_melange_reference")


def colours(name, source=SOURCE):
    """couleur.c alone, for the PC; None when it does not compile."""
    HOST.mkdir(parents=True, exist_ok=True)
    c, obj, dll = HOST / (name + ".c"), HOST / (name + ".obj"), HOST / (name + ".dll")
    c.write_text(source, encoding="utf-8", newline="\n")
    zig = find_zig()
    if subprocess.run([zig, "clang", *PC, "-c", str(c), "-o", str(obj)], capture_output=True).returncode:
        return None
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    *["/export:" + e for e in EXPORTS], str(obj)], check=True, capture_output=True)
    lib = ctypes.CDLL(str(dll))
    lib.couleur_reference.restype = ctypes.c_uint32
    lib.couleur_paire.argtypes = [ctypes.c_int] + [ctypes.c_void_p] * 6 + [ctypes.c_int]
    lib.couleur_melange.argtypes = [ctypes.c_void_p] * 3 + [ctypes.c_int] * 2
    return lib


class Room:
    """Bytes at a multiple of 32, as the player's rows are."""

    def __init__(self, size):
        self.raw = (ctypes.c_uint8 * (size + 64))()
        self.at = (32 - ctypes.addressof(self.raw) % 32) % 32
        self.address = ctypes.addressof(self.raw) + self.at
        self.size = size

    def fill(self, data):
        ctypes.memmove(self.address, bytes(data), len(data))

    def bytes(self):
        return ctypes.string_at(self.address, self.size)


def true_colour(which, y, u, v):
    """The colours as the standards give them (BT.601 or BT.709, limited or full range), rounded."""
    kr, kb = ((0.299, 0.114), (0.2126, 0.0722))[which & 1]
    kg = 1 - kr - kb
    if which & 2: luma, cb, cr = y, (u - 128) / 255 * 2 * (1 - kb), (v - 128) / 255 * 2 * (1 - kr)
    else: luma, cb, cr = (y - 16) * 255 / 219, (u - 128) / 224 * 2 * (1 - kb), (v - 128) / 224 * 2 * (1 - kr)
    r, g, b = luma + cr * 255, luma - (kb / kg) * cb * 255 - (kr / kg) * cr * 255, luma + cb * 255
    return tuple(max(0, min(255, int(round(c)))) for c in (r, g, b))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ColourTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = colours("couleur")
        assert cls.lib is not None
        cls.lib.couleur_prepare()

    def test_checked_at_the_start(self):
        self.assertEqual(self.lib.couleur_sure(), 1)

    def test_the_vectors_and_the_integers_agree(self):
        rng = random.Random(1231)
        n = 1280
        y0, y1, u, v, o0, o1 = Room(n), Room(n), Room(n // 2), Room(n // 2), Room(n * 4), Room(n * 4)
        for which in range(4):
            for turn in range(6):
                if turn == 0: rows = [bytes([0] * n), bytes([255] * n), bytes([0] * (n // 2)), bytes([255] * (n // 2))]
                elif turn == 1: rows = [bytes([255] * n), bytes([0] * n), bytes([255] * (n // 2)), bytes([0] * (n // 2))]
                else: rows = [rng.randbytes(n), rng.randbytes(n), rng.randbytes(n // 2), rng.randbytes(n // 2)]
                for room, row in zip((y0, y1, u, v), rows): room.fill(row)
                self.lib.couleur_paire(which, y0.address, y1.address, u.address, v.address, o0.address, o1.address, n)
                for out, row in ((o0, rows[0]), (o1, rows[1])):
                    words = (ctypes.c_uint32 * n).from_buffer_copy(out.bytes())
                    for i in range(n):
                        wanted = self.lib.couleur_reference(which, row[i], rows[2][i // 2], rows[3][i // 2])
                        if words[i] != wanted:
                            self.fail("kind %d, point %d: %06X, not %06X" % (which, i, words[i], wanted))

    def test_close_to_the_true_colours(self):
        worst = 0
        for which in range(4):
            for y in list(range(0, 256, 5)) + [16, 235, 255]:
                for u in list(range(0, 256, 15)) + [16, 128, 240, 255]:
                    for v in list(range(0, 256, 15)) + [16, 128, 240, 255]:
                        got = self.lib.couleur_reference(which, y, u, v)
                        true = true_colour(which, y, u, v)
                        for part, wanted in zip((got >> 16 & 255, got >> 8 & 255, got & 255), true):
                            worst = max(worst, abs(part - wanted))
        self.assertLessEqual(worst, 2)
        # Grey stays grey, black black and white white, in every kind.
        for which in range(4):
            low, high = (0, 255) if which & 2 else (16, 235)
            self.assertEqual(self.lib.couleur_reference(which, low, 128, 128), 0x000000)
            self.assertEqual(self.lib.couleur_reference(which, high, 128, 128), 0xffffff)
            for y in range(low, high + 1):
                c = self.lib.couleur_reference(which, y, 128, 128)
                self.assertEqual((c >> 16, c >> 8 & 255), (c & 255, c & 255))

    def test_two_rows_mixed_by_quarters(self):
        rng = random.Random(7)
        n = 1280
        a, b, out = Room(n), Room(n), Room(n)
        ra, rb = rng.randbytes(n), rng.randbytes(n)
        a.fill(ra)
        b.fill(rb)
        for quart in range(5):
            self.lib.couleur_melange(out.address, a.address, b.address, quart, n)
            got = out.bytes()
            for i in range(n):
                self.assertEqual(got[i], self.lib.couleur_melange_reference(ra[i], rb[i], quart))
                self.assertLessEqual(abs(got[i] - (ra[i] * (4 - quart) + rb[i] * quart) / 4), 1.0)

    def test_nothing_the_xenon_lacks(self):
        """The console's code of couleur.c: vectors, and none of the instructions its unit does not have;
        a multiplication written there would be found (and scripts/build.py refuses the program)."""
        zig = find_zig()
        for name, source, wanted in (("couleur-console", SOURCE, False),
                                     ("couleur-fois", SOURCE.replace("    if (n & 256u) s += c;", "    if (n & 256u) s += c * c;"),
                                      True)):
            self.assertNotEqual(source == SOURCE, wanted)
            c, obj, listing = HOST / (name + ".c"), HOST / (name + ".o"), HOST / (name + ".s")
            c.write_text(source, encoding="utf-8", newline="\n")
            subprocess.run([zig, "clang", *CONSOLE, "-c", str(c), "-o", str(obj)], check=True, capture_output=True)
            self.assertEqual(bool(vector_problems(obj.read_bytes())), wanted, name)
            subprocess.run([zig, "clang", *CONSOLE, "-S", str(c), "-o", str(listing)], check=True, capture_output=True)
            text = listing.read_text(encoding="utf-8")
            used = {line.split()[0] for line in text.splitlines() if line.startswith("\t") and not line.startswith("\t.")}
            self.assertEqual(bool(used & (set(NO_VA.values()) | set(NO_VX.values()))), wanted, name)
            for needed in ("lvx", "stvx", "vaddshs", "vsrah", "vpkuhum"):
                self.assertIn(needed, used)


# What the check at the start must notice: each line changed, the vectors and the integers no longer agree.
FAULTS = [
    # Only the blue's sum can pass what sixteen bits hold (a factor above 2).
    ("a sum that overflows", "__builtin_elementwise_add_sat(la, b0) >> 6", "(la + b0) >> 6"),
    ("a factor one too many", "SORTE(sorte_709, 229, 27, 68, 270, 1)", "SORTE(sorte_709, 230, 27, 68, 270, 1)"),
    ("the green of another kind", "SORTE(sorte_601_pleine, 179, 44, 91, 227, 0)", "SORTE(sorte_601_pleine, 179, 44, 104, 227, 0)"),
    ("no rounding", "i16x8 r = fois(cv, rv) + demi;", "i16x8 r = fois(cv, rv);"),
    ("the brightness's gain cut", "la += (la >> 3) + (la >> 5) + (la >> 7);", "la += (la >> 3) + (la >> 5);"),
    ("the limited range's black forgotten", "couleur_fond.noir[0] = partout(16 << 6);", "couleur_fond.noir[0] = partout(0);"),
    ("the colour of the neighbours", "g1 = DOUBLE_HAUT(g);", "g1 = DOUBLE_BAS(g);"),
    ("red and blue exchanged", "u8x16 p0 = b, p1 = g, p2 = r, p3 = rien;", "u8x16 p0 = r, p1 = g, p2 = b, p3 = rien;"),
    ("points out of order", "o[1] = PAIRES_HAUT(a01, a23);\n    o[2] = PAIRES_BAS(b01, b23);",
     "o[2] = PAIRES_HAUT(a01, a23);\n    o[1] = PAIRES_BAS(b01, b23);"),
    ("values not kept within a byte", "a = __builtin_elementwise_min(__builtin_elementwise_max(a, partout(0)), partout(255));",
     "a = __builtin_elementwise_max(a, partout(0));"),
    ("the second row's other half", "seize(y1 + at, o1 + at * 4,", "seize(y1 + i, o1 + at * 4,"),
    ("a mixture rounded down", "return (a | b) - ((a ^ b) >> 1);", "return (a & b) + ((a ^ b) >> 1);"),
    ("three quarters for one", "case 3: for (int i = 0; i < n; ++i) o[i] = milieu(pb[i], milieu(pa[i], pb[i])); break;",
     "case 3: for (int i = 0; i < n; ++i) o[i] = milieu(pa[i], milieu(pa[i], pb[i])); break;"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class StartCheckTests(unittest.TestCase):
    def test_every_fault_is_noticed_at_the_start(self):
        for number, (name, old, new) in enumerate(FAULTS):
            with self.subTest(name):
                self.assertEqual(SOURCE.count(old), 1, old)
                lib = colours("couleur-faute-%d" % number, SOURCE.replace(old, new))
                self.assertIsNotNone(lib, "the fault does not compile: it proves nothing")
                lib.couleur_prepare()
                self.assertEqual(lib.couleur_sure(), 0)


def last_picture(test, name, vectors, **options):
    """The film played to its end: its last picture, and whether its pictures went through the vectors."""
    fast = set()

    def driver(kernel):
        if kernel.polls <= 1 and not vectors: return (1, X)        # X held when the film is chosen: no vectors.
        if VideoKernel.program: fast.add(VideoKernel.program.image_rapide())
        return VideoKernel.until_the_end(kernel)
    k = test.video(name, save={}, driver=driver, **options)
    return bytes(k.image), fast


class FastPictureTests(VideoBase):
    def compare(self, name, mean_most, **options):
        quick, used = last_picture(self, name, True, **options)
        slow, unused = last_picture(self, name, False, **options)
        self.assertIn(1, used, name)
        self.assertEqual(unused, {0}, name)
        self.assertEqual(len(quick), len(slow))
        total = worst = 0
        for i in range(0, len(quick), 4):
            for k in range(3):
                d = abs(quick[i + k] - slow[i + k])
                total += d
                if d > worst: worst = d
        self.assertLess(total / (len(quick) // 4 * 3), mean_most, name)
        return worst

    def test_a_film_of_the_screens_size(self):
        # 1280 x 720 on a screen of 1280 x 720: each point is the film's own; the two ways only round apart.
        self.assertLessEqual(self.compare("hd-720.mp4", 1.0), 3)

    def test_films_of_other_sizes(self):
        # Made bigger (160 x 90, 352 x 288 between black bands, a width that is no multiple of 32) and with
        # points that are not square: the same picture as the tables', to the mixing by quarters.
        for name in ("h264-aac.mp4", "mpeg2-ac3.mpg", "anamorphique.mp4", "mpeg4-mp3.avi"):
            with self.subTest(name):
                self.compare(name, 2.5)

    def test_with_the_tasks_bands(self):
        # A small film keeps its tasks for its pictures: four bands, the same picture as one.
        one, used = last_picture(self, "mpeg2-ac3.mpg", True)
        four, used_four = last_picture(self, "mpeg2-ac3.mpg", True, tasks=3)
        self.assertEqual(one, four)
        self.assertIn(1, used & used_four)

    def test_ten_bits_keep_the_tables(self):
        picture, used = last_picture(self, "h264-10bits.mkv", True)
        self.assertEqual(used - {0}, set())
        self.assertTrue(any(picture))

    def test_every_task_decodes_a_heavy_film(self):
        seen = set()

        def driver(kernel):
            seen.add(VideoKernel.program.video_fils_pris())
            return VideoKernel.until_the_end(kernel)
        self.video("hd-720.mp4", save={}, tasks=3, driver=driver)
        self.assertIn(3, seen)

    def test_the_sound_waits_for_the_pictures(self):
        """At the start, no sound is given before the queue of pictures is full (or the pictures over)."""
        class Listening(VideoKernel):
            first = None

            def sound_pcm(self, samples, frames, rate, channels):
                if frames and self.first is None:
                    self.first = VideoKernel.program.media_images_pleines()
                return super().sound_pcm(samples, frames, rate, channels)
        for name in ("hd-720.mp4", "h264-aac.mp4", "mpeg4-mp3.avi"):
            with self.subTest(name):
                k = self.play(Listening(name, (VIDEOS / name).read_bytes(), save={}))
                self.assertEqual(k.first, 1)
                self.assertGreater(k.frames(), 1000)


if __name__ == "__main__":
    unittest.main()
