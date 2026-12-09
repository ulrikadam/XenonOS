"""V1.16.0 (M147), on Windows x64, the user's "j'ai un fichier .m4a il fonctionne
pas", "il faut refaire l'interface au complet" and "des petites barres de
visualisation du son", then "Oui, avec l'AAC" (6 December 2026):

- AAC in an MP4 box (.M4A: faad2 and minimp4) and as ADTS frames (.AAC);
- LECTEUR.XOA's new screen: its own image, the interface's letters, the
  album's picture (the kernel's PNG and JPEG decoders, built with it), bars
  of what is heard (a Fourier transform of 1024 frames);
- the browser gives .AAC and .M4A to the player (tests/test_v1150.py).

The player is compiled for the PC and run against tests/test_v1150.py's fake
kernel, which keeps every point it is given: the screen is looked at point by
point. Nothing here was seen or heard on a console.
"""
import array
import ctypes
import hashlib
import os
import random
import struct
import sys
import unittest
from pathlib import Path

import test_v1150
from test_v1150 import ENDED, SOUNDS, TITLE, Kernel, best_lag, left_right, power, snr, wav_file

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from make_sounds import steps, tones  # noqa: E402

RB, A, B = 0x0200, 0x1000, 0x2000
NOTICE = "Code from FAAD2 is copyright (c) Nero AG, www.nero.com"
RED, GREEN, BLUE, YELLOW = (220, 40, 40), (40, 200, 60), (40, 60, 220), (230, 210, 40)


def rgb(word): return (word >> 16) & 255, (word >> 8) & 255, word & 255


def near(colour, wanted, slack=40): return all(abs(a - b) <= slack for a, b in zip(colour, wanted))


def save(kernel, path):
    """The fake kernel's image, as a PNG (a PC simulation, never a photograph of a console)."""
    from PIL import Image
    Image.frombuffer("RGB", (kernel.width, kernel.height), bytes(kernel.image), "raw", "BGRX", 0, 1).save(path)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AacTests(test_v1150.PlayerBase):
    """The AAC, the picture and the bars."""

    def check_tones(self, kernel, least_snr=18.0):
        left, right = left_right(kernel.pcm)
        src_left, src_right = left_right(tones(44100, 2.0, 2))
        lag = best_lag(left, src_left, right, src_right)
        self.assertGreater(snr(left, src_left, lag), least_snr)
        self.assertGreater(snr(right, src_right, lag), least_snr)
        middle = left[20000:24000], right[20000:24000]
        self.assertGreater(power(middle[0], 440, 44100), 50 * power(middle[0], 660, 44100))
        self.assertGreater(power(middle[1], 660, 44100), 50 * power(middle[1], 440, 44100))

    def cover_colours(self, kernel, scale=1.0):
        """The four squares of the picture, at the middle of each quarter of its box."""
        x, y, side = int(64 * scale), int(96 * scale), int(312 * scale)
        return [rgb(kernel.point(x + side * i // 4, y + side * j // 4)) for j in (1, 3) for i in (1, 3)]

    def test_m4a(self):
        kernel = self.sound("ESSAI.M4A")
        self.check_tones(kernel)
        for text in (TITLE, "XenonOS", "Essais", "AAC · 44,1 kHz · stéréo", "0:02", NOTICE, ENDED):
            self.assertTrue(kernel.says(text), text)
        colours = self.cover_colours(kernel)
        for colour, wanted in zip(colours, (RED, GREEN, BLUE, YELLOW)):
            self.assertTrue(near(colour, wanted), (colours, wanted))

    def test_adts(self):
        kernel = self.sound("ESSAI.AAC")
        self.check_tones(kernel)
        for text in ("AAC · 44,1 kHz · stéréo", NOTICE, ENDED, "0:02"):
            self.assertTrue(kernel.says(text), text)

    def test_no_notice_without_aac(self):
        kernel = self.sound("ESSAI.FLAC")
        self.assertFalse(kernel.says(NOTICE))

    def test_ten_seconds_further_in_an_m4a(self):
        """As tests/test_v1150.py's LONG.*: the frame aimed at, exactly."""
        def driver(kernel):
            if not hasattr(kernel, "mark") and kernel.frames() >= 33075:
                kernel.mark = kernel.frames()
                kernel.heard = kernel.mark - int(kernel.queue * 22.05)
                return (1, RB)
            return Kernel.until_the_end(kernel)
        kernel = self.sound("LONG.M4A", driver=driver)
        self.assertTrue(kernel.says("0:12"))
        window = left_right(kernel.pcm)[0][kernel.mark + 2205:kernel.mark + 6615]
        found = max(range(12), key=lambda k: power(window, 300 + 50 * k, 22050))
        self.assertEqual(found, (kernel.heard + 10 * 22050) // 22050)

    def test_pictures_of_an_mp3_and_a_flac(self):
        for name in ("POCHETTE.MP3", "POCHETTE.FLAC"):
            with self.subTest(name):
                kernel = self.sound(name)
                colours = self.cover_colours(kernel)
                for colour, wanted in zip(colours, (RED, GREEN, BLUE, YELLOW)):
                    self.assertTrue(near(colour, wanted), (name, colours, wanted))
        kernel = self.sound("ESSAI.FLAC")                       # None: the drawn one, violet.
        r, g, b = self.cover_colours(kernel)[0]
        self.assertTrue(b > r > g, (r, g, b))

    def test_the_picture_at_1080_lines(self):
        kernel = self.play(Kernel("POCHETTE.MP3", (SOUNDS / "POCHETTE.MP3").read_bytes(), width=1920, height=1080))
        colours = self.cover_colours(kernel, 1.5)
        for colour, wanted in zip(colours, (RED, GREEN, BLUE, YELLOW)):
            self.assertTrue(near(colour, wanted), (colours, wanted))
        self.assertTrue(kernel.says(TITLE))

    def test_the_bars_follow_the_sound(self):
        """A tone of 1 kHz: the loudest bar is its band's (36 bands from 40 Hz to 16 kHz: the 19th)."""
        rate, seconds = 44100, 3
        pcm = array.array("h")
        for i in range(rate * seconds):
            value = int(14000 * __import__("math").sin(2 * 3.141592653589793 * 1000 * i / rate))
            pcm.extend((value, value))
        seen = {}

        def driver(kernel):
            if "playing" not in seen and kernel.frames() >= rate:
                bars = (ctypes.c_float * 36)()
                Kernel.program.lecteur_test_barres(bars, 36)
                seen["playing"] = list(bars)
                return (1, A)                                   # Paused: the bars fall.
            if "playing" in seen and "paused" not in seen and kernel.time - seen.setdefault("since", kernel.time) > 1500:
                bars = (ctypes.c_float * 36)()
                Kernel.program.lecteur_test_barres(bars, 36)
                seen["paused"] = list(bars)
                return (1, B)
            return (1, 0)
        self.play(Kernel("MILLE.WAV", wav_file(rate, 2, 16, pcm.tobytes()), driver=driver))
        playing = seen["playing"]
        loudest = max(range(36), key=lambda i: playing[i])
        self.assertIn(loudest, (18, 19, 20), playing)
        self.assertGreater(playing[loudest], 0.8)
        self.assertLess(playing[2], 0.3)                        # 50 Hz: nothing there.
        self.assertEqual(max(seen["paused"]), 0.0)

    def test_the_screen(self):
        """What it looks like: build/apercu-lecteur.png and -1080.png (PC simulations)."""
        def driver(kernel):
            if kernel.frames() >= 44100 and not getattr(kernel, "saved", False):
                kernel.saved = True
                save(kernel, ROOT / "build" / kernel.preview)
            return Kernel.until_the_end(kernel)
        for name, width, height, preview in (("ESSAI.M4A", 1280, 720, "apercu-lecteur.png"),
                                             ("POCHETTE.MP3", 1920, 1080, "apercu-lecteur-1080.png")):
            kernel = Kernel(name, (SOUNDS / name).read_bytes(), driver=driver, width=width, height=height)
            kernel.preview = preview
            self.play(kernel)
            self.assertTrue((ROOT / "build" / preview).is_file())
            # The bars' box is not the background while it plays, and the title's letters are light.
            lit = sum(1 for _ in range(1) for x in range(int(420 * width / 1280), int(1216 * width / 1280), 4)
                      if max(rgb(kernel.point(x, int(400 * height / 720)))) > 120)
            self.assertGreater(lit, 10)

    def damaged_aac(self, part):
        """The damaged copies of one sound (V1.21.1: a test for each, which other processes may run), made
        from the same chance in the same order as when one test made them all."""
        chance = random.Random(1160)
        for index, name in enumerate(("ESSAI.M4A", "ESSAI.AAC", "LONG.M4A")):
            data = (SOUNDS / name).read_bytes()
            variants = [data[:n] for n in (8, 12, 40, 300, 2000, len(data) // 2, len(data) - 1)]
            for count in range(16):
                damaged = bytearray(data)
                for _ in range(chance.randint(1, 40)):
                    at = chance.randrange(min(len(data), 4096) if count % 2 else len(data))
                    damaged[at] = chance.randrange(256)
                variants.append(bytes(damaged))
            # The box's own sizes and counts turned wrong.
            for at in range(0, min(len(data), 200), 4):
                damaged = bytearray(data)
                damaged[at:at + 4] = b"\xff\xff\xff\xf0"
                variants.append(bytes(damaged))
            if index != part:
                continue
            for number, variant in enumerate(variants):
                with self.subTest(name=name, variant=number):
                    self.play(Kernel(name, variant, most_polls=1500), timeout=60)

    def test_damaged_aac(self):
        self.damaged_aac(0)

    def test_damaged_aac_2(self):
        self.damaged_aac(1)

    def test_damaged_aac_3(self):
        self.damaged_aac(2)


class FormTests(unittest.TestCase):
    def test_the_third_party_files_are_unchanged(self):
        third = ROOT / "apps/lecteur/third_party"
        self.assertEqual(hashlib.sha256((third / "minimp4.h").read_bytes()).hexdigest(),
                         "3af7a268623aa1ba87a3e78d596aaf05bbdbec5cd5fe37c5ef67e2629691e494")
        faad = third / "faad2"
        whole = hashlib.sha256()
        for path in sorted(faad.rglob("*")):
            if path.is_file():
                whole.update(path.relative_to(faad).as_posix().encode() + b"\0" + path.read_bytes())
        self.assertEqual(len([p for p in faad.rglob("*") if p.is_file()]), 102)
        self.assertEqual(whole.hexdigest(), FAAD2_TREE)
        text = (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8")
        for word in ("faad2", "minimp4", NOTICE, "GPL"):
            self.assertIn(word, text)
        self.assertIn(NOTICE, (ROOT / "apps/lecteur/main.c").read_text(encoding="utf-8"))

    def test_the_letters_are_the_scripts(self):
        import make_lecteur_assets
        self.assertEqual((ROOT / "apps/lecteur/police.c").read_text(encoding="utf-8"), make_lecteur_assets.c_source())
        self.assertEqual((ROOT / "apps/lecteur/police.h").read_text(encoding="utf-8"), make_lecteur_assets.header())

    def test_what_is_built_with_the_player(self):
        from build import app_sources
        found = app_sources(ROOT / "apps/lecteur")
        names = [str(p.relative_to(ROOT)).replace("\\", "/") for p, _, _ in found]
        self.assertEqual(names[0], "apps/lecteur/main.c")
        self.assertIn("kernel/png.c", names)
        self.assertIn("kernel/jpeg.c", names)
        self.assertNotIn("apps/lecteur/third_party/stb_vorbis.c", names)   # Included by ogg.c only.
        theirs = [p for p, _, own in found if not own]
        self.assertEqual(len(theirs), 38)
        self.assertTrue(all("third_party/faad2/libfaad" in str(p).replace("\\", "/") for p in theirs))
        for _, extra, own in found:
            if not own:
                self.assertIn('-DPACKAGE_VERSION="2.11.4"', extra)
        self.assertEqual(app_sources(ROOT / "apps/bonjour"), [(ROOT / "apps/bonjour/main.c", [], True),
                                                              (ROOT / "apps/bonjour/icone.c", [], True)])   # V1.22.0.

    def test_the_browser_gives_aac_and_m4a(self):
        files = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
        start = files.index("static u32 media(const char *name) {")
        self.assertIn("return kind && kind[0] == 'S' && kind[4] != 'W';", files[start:start + 200])


FAAD2_TREE = "20fff573029aadc53971f220502957643b20dfe203d9cc12065cac900cba55a4"


if __name__ == "__main__":
    unittest.main()
