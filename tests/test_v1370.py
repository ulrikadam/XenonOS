"""V1.37.0 (the user's "il faut améliorer considérablement le SDK", then his choices: a library, templates, tools for
pictures and pictograms, a complete guide, a simulator on the PC, crashes better understood): sdk/libxo, sdk/modeles,
sdk/simulateur, sdk/outils.py and xoa.py's new commands.

libxo is checked in the simulator: a program calls each of its functions and writes what they gave on the text
screen (NAME-ecran.txt), compared here with the same sums in Python. Every template is built for the console and
run on the PC; a program that calls all of libxo is built for the console (nothing missing, no 64-bit division);
the tools' files are read back; "where" and a crash in the simulator name the right line."""
import math
import os
from pathlib import Path
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import wave
import zlib

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "sdk"
sys.path.insert(0, str(SDK))
import outils  # noqa: E402
import xoa  # noqa: E402

PYTHON = sys.executable
TEMPLATES = ("simple", "jeu", "outil", "3d", "son", "reseau")

LIBXO_PROGRAM = r'''#include "xo.h"
#define MARK 0x54455354u

static u32 run(const struct xo_api *api) {
    char b[160];
    u32 n;
    xo_begin(api);
    xo_format(b, sizeof(b), "[%d|%5d|%-4d|%05u|%x|%X|%c|%s|%.3s|%%|%3s]", -42, 7, 3, 42u, 0xbeefu, 0xbeefu, 'Z',
              "abc", "abcdef", "x");
    xo_printf("F %s\n", b);
    n = xo_format(b, 4, "%s", "truncated");
    xo_printf("T %u %s %u\n", n, b, xo_strlen("hello"));
    xo_strcopy(b, 6, "abcdefgh");
    xo_strappend(b, 9, "XYZW");
    xo_printf("C %s %d %d %d %d\n", b, xo_strcmp("abc", "abd") < 0, xo_strequal_nocase("Abc", "aBC"),
              xo_atoi(" -123x"), xo_atoi("+77"));
    xo_printf("Q %u %u %u %u\n", xo_isqrt(0), xo_isqrt(15), xo_isqrt(1000000), xo_isqrt(4294967295u));
    for (u32 a = 0; a < 4096u; a += 256u) xo_printf("SIN %u %d %d\n", a, xo_sin(a), xo_cos(a));
    static const int points[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-3, -4}, {100000, 1}, {5, -100000}, {0, 0}};
    for (u32 i = 0; i < 8u; ++i) xo_printf("ATAN %d %d %u\n", points[i][0], points[i][1], xo_atan2(points[i][1], points[i][0]));
    xo_random_seed(12345);
    u32 r1 = xo_random(), r2 = xo_random(), r3 = xo_random_below(10), r4 = xo_random_below(0);
    int r5 = xo_random_between(5, 5);
    xo_printf("R %u %u %u %u %d\n", r1, r2, r3, r4, r5);
    u32 record = 4321, back = 0, stored = xo_save_store(&record, sizeof(record), MARK);
    u32 loaded = xo_save_load(&back, sizeof(back), MARK), other = xo_save_load(&back, sizeof(back), MARK + 1u);
    xo_printf("SAVE %u %u %u %u\n", stored, loaded, back, other);
    u32 bytes = 0;
    char *text = (char *)xo_file_load("TEXTE.TXT", &bytes);
    xo_printf("FILE %u %s\n", bytes, text ? text : "-");
    xo_free(text);
    xo_printf("BLEND %06X %06X %06X\n", xo_blend(0x000000u, 0xffffffu, 0), xo_blend(0x000000u, 0xffffffu, 255),
              xo_blend(0x204060u, 0x406080u, 128));
    if (!xo_canvas_open(64, 32, 1)) return 1;
    xo_clear(XO_RGB(1, 2, 3));
    xo_fill_rect(2, 2, 4, 3, 0x111111u);
    xo_rect(10, 10, 5, 5, 0x222222u);
    xo_line(0, 31, 63, 31, 0x333333u);
    xo_fill_circle(40, 16, 5, 0x444444u);
    xo_pixel(-1, -1, 0xffffffu);
    xo_text(20, 0, 1, 0x555555u, "I");
    xo_fill_triangle(50, 2, 60, 2, 55, 8, 0x666666u);
    xo_printf("PX %06X %06X %06X %06X %06X %06X %06X %06X %06X\n", xo_get_pixel(0, 0), xo_get_pixel(3, 3),
              xo_get_pixel(10, 12), xo_get_pixel(12, 12), xo_get_pixel(30, 31), xo_get_pixel(40, 16),
              xo_get_pixel(45, 16), xo_get_pixel(55, 4), xo_get_pixel(99, 99));
    u32 lit = 0;
    for (int y = 0; y < 9; ++y)
        for (int x = 20; x < 26; ++x) lit += xo_get_pixel(x, y) == 0x555555u;
    xo_printf("TXT %u %u %u\n", lit, xo_text_width("abc\nde", 2), xo_text_width("", 1));
    struct xo_image image;
    u32 read = xo_image_load(&image, "IMAGE.BMP");
    xo_printf("IMG %u %u %u %06X %06X\n", read, image.width, image.height, image.pixels ? image.pixels[0] : 0u,
              image.pixels ? image.pixels[image.width * image.height - 1u] : 0u);
    xo_draw_image_part(&image, 0, 0, 2, 2, 0, 0, XO_NONE);
    xo_printf("DRAWN %06X\n", xo_get_pixel(0, 0));
    xo_image_free(&image);
    struct xo_sound sound;
    u32 heard = xo_sound_load(&sound, "SON.WAV");
    xo_printf("WAV %u %u %u %u %d %d\n", heard, sound.frames, sound.rate, sound.channels,
              sound.samples ? sound.samples[0] : 0, sound.samples ? sound.samples[3] : 0);
    xo_show();
    xo_canvas_close();
    xo_printf("END\n");
    return 7;
}

XO_APP(run);
'''

ALL_OF_LIBXO = r'''#define XO_APP_NEEDS 16
#define XO_APP_FLOAT 1
#include "xo.h"

static u32 run(const struct xo_api *api) {
    char b[64];
    struct xo_image image;
    struct xo_sound sound;
    u32 bytes = 0, v = 0;
    xo_begin(api);
    memcpy(b, "abc", 4);
    memmove(b + 1, b, 3);
    memset(b, 0, 2);
    v += (u32)memcmp(b, "ab", 2);
    xo_free(xo_alloc(10));
    v += xo_strlen(b) + xo_strcopy(b, 8, "x") + xo_strappend(b, 8, "y") + (u32)xo_strcmp(b, "xy");
    v += (u32)xo_strequal_nocase(b, "XY") + (u32)xo_atoi("12");
    v += xo_format(b, sizeof(b), "%d %f %.2f", 3, 1.5, -2.25);
    xo_printf("%s\n", b);
    xo_random_seed(1);
    v += xo_random() + xo_random_below(3) + (u32)xo_random_between(1, 2) + xo_isqrt(9);
    v += (u32)xo_sin(1) + (u32)xo_cos(2) + xo_atan2(1, 2) + (u32)xo_fixed_mul(3, 4);
    v += (u32)(xo_sinf(0.5f) + xo_cosf(0.5f) + xo_sqrtf(2.0f) + xo_atan2f(1.0f, 2.0f));
    v += xo_now() + xo_frame_ms();
    xo_frame(60);
    xo_pad_update();
    v += xo_held(XO_PAD_A) + xo_pressed(XO_PAD_A) + xo_released(XO_PAD_A) + xo_repeat(XO_PAD_A);
    v += (u32)(xo_stick_x() + xo_stick_y() + xo_stick2_x() + xo_stick2_y()) + xo_direction();
    v += xo_trigger_left() + xo_trigger_right() + xo_pad_connected() + xo_pad_state()->buttons;
    v += (u32)(xo_mouse_x() + xo_mouse_y()) + xo_mouse_held(1) + xo_mouse_pressed(1) + (u32)xo_mouse_wheel();
    if (xo_canvas_open(0, 0, 0)) {
        v += xo_width() + xo_height() + (xo_pixels() != 0);
        xo_clear(0);
        xo_pixel(1, 1, 2);
        v += xo_get_pixel(1, 1);
        xo_line(0, 0, 9, 9, 1);
        xo_rect(0, 0, 9, 9, 1);
        xo_fill_rect(0, 0, 9, 9, 1);
        xo_circle(5, 5, 3, 1);
        xo_fill_circle(5, 5, 3, 1);
        xo_fill_triangle(0, 0, 9, 0, 5, 9, 1);
        v += xo_blend(1, 2, 3) + xo_text(0, 0, 1, 1, "a") + xo_textf(0, 0, 1, 1, "%d", 1) + xo_text_width("a", 1);
        if (xo_image_load(&image, "A.BMP")) {
            xo_draw_image(&image, 0, 0);
            xo_draw_image_part(&image, 0, 0, 1, 1, 0, 0, XO_NONE);
            xo_draw_image_scaled(&image, 0, 0, 2, 2);
            xo_image_free(&image);
        }
        xo_show();
        xo_canvas_close();
    }
    xo_beep(440, 10);
    if (xo_sound_load(&sound, "A.WAV")) {
        xo_sound_play(&sound);
        xo_sound_update();
        v += xo_sound_playing();
        xo_sound_stop();
        xo_sound_free(&sound);
    }
    xo_free(xo_file_load("A.TXT", &bytes));
    v += xo_save_load(b, 4, 1) + xo_save_store(b, 4, 1);
    return v;
}

XO_APP(run);
'''


def run_xoa(*arguments, cwd=None):
    return subprocess.run([PYTHON, str(SDK / "xoa.py"), *arguments], capture_output=True, text=True, encoding="utf-8",
                          errors="replace", cwd=cwd, env=dict(os.environ, XOA_LANG="fr_FR.UTF-8"))


def wav_bytes(rate, channels, frames, width=2, fmt=1):
    data = b""
    for f in frames:
        for v in f:
            if fmt == 3:
                data += struct.pack("<f", v)
            elif width == 1:
                data += bytes((int(round(v * 127)) + 128,))
            else:
                data += int(round(v * ((1 << (8 * width - 1)) - 1))).to_bytes(width, "little", signed=True)
    block = channels * width
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(data), b"WAVE", b"fmt ", 16, fmt, channels, rate,
                       rate * block, block, 8 * width, b"data", len(data)) + data


@unittest.skipUnless(os.name == "nt", "the simulator's tests run on Windows here")
class LibxoInTheSimulator(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work = Path(tempfile.mkdtemp(prefix="v1370-"))
        folder = cls.work / "libtest"
        folder.mkdir()
        (folder / "main.c").write_text(LIBXO_PROGRAM, encoding="utf-8")
        (folder / "TEXTE.TXT").write_bytes(b"bonjour")
        rows = [[(255, 0, 0, 255), (0, 255, 0, 255), (0, 0, 255, 255)], [(9, 8, 7, 255), (1, 2, 3, 255), (4, 5, 6, 255)]]
        outils.write_bmp(folder / "IMAGE.BMP", 3, 2, rows)
        (folder / "SON.WAV").write_bytes(wav_bytes(22050, 2, [[0.5, -0.5], [0.25, -0.25], [0, 0]]))
        result = run_xoa("run", str(folder), "--out", str(cls.work / "build"), "--sans-fenetre", "--duree", "4000")
        cls.said = result.stdout + result.stderr
        cls.screen = (cls.work / "build/simulateur/LIBTEST-ecran.txt").read_text(encoding="latin-1")
        cls.lines = {}
        for line in cls.screen.splitlines():
            key = line.split(" ", 1)[0]
            cls.lines.setdefault(key, []).append(line)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.work, ignore_errors=True)

    def one(self, key):
        self.assertIn(key, self.lines, self.screen)
        return self.lines[key][0]

    def test_it_ran_to_its_end(self):
        self.assertIn("RESULTAT 7", self.said)
        self.assertEqual(self.one("END"), "END")

    def test_format_and_texts(self):
        self.assertEqual(self.one("F"), "F [-42|    7|3   |00042|beef|BEEF|Z|abc|abc|%|  x]")
        self.assertEqual(self.one("T"), "T 3 tru 5")
        self.assertEqual(self.one("C"), "C abcdeXYZ 1 1 -123 77")
        self.assertEqual(self.one("Q"), "Q 0 3 1000 65535")

    def test_angles_against_python(self):
        for line in self.lines["SIN"]:
            _, a, s, c = line.split()
            a = int(a)
            self.assertLessEqual(abs(int(s) - math.sin(a * 2 * math.pi / 4096) * 65536), 2, line)
            self.assertLessEqual(abs(int(c) - math.cos(a * 2 * math.pi / 4096) * 65536), 2, line)
        for line in self.lines["ATAN"]:
            _, x, y, a = line.split()
            x, y = int(x), int(y)
            expected = 0 if x == y == 0 else round(math.atan2(y, x) / (2 * math.pi) * 4096) % 4096
            self.assertLessEqual(min(abs(int(a) - expected), 4096 - abs(int(a) - expected)), 1, line)

    def test_random_numbers(self):
        x, out = 12345, []
        for _ in range(3):
            x ^= (x << 13) & 0xffffffff
            x ^= x >> 17
            x ^= (x << 5) & 0xffffffff
            out.append(x)
        self.assertEqual(self.one("R"), "R %d %d %d 0 5" % (out[0], out[1], out[2] % 10))

    def test_save_file_blend(self):
        self.assertEqual(self.one("SAVE"), "SAVE 1 1 4321 0")
        self.assertEqual(self.one("FILE"), "FILE 7 bonjour")
        def blend(a, b, amount):
            return sum(((((a >> s) & 255) * (255 - amount) + ((b >> s) & 255) * amount) >> 8) << s for s in (0, 8, 16))
        self.assertEqual(self.one("BLEND"), "BLEND %06X %06X %06X" % (blend(0, 0xffffff, 0), blend(0, 0xffffff, 255),
                                                                     blend(0x204060, 0x406080, 128)))

    def test_drawing(self):
        self.assertEqual(self.one("PX"), "PX 010203 111111 222222 010203 333333 444444 444444 666666 000000")
        lit = int(self.one("TXT").split()[1])
        self.assertEqual(lit, sum(bin(r).count("1") for r in outils_font()["I"]))
        self.assertEqual(self.one("TXT").split()[2:], ["36", "0"])

    def test_pictures_and_sounds(self):
        self.assertEqual(self.one("IMG"), "IMG 1 3 2 FF0000 040506")
        self.assertEqual(self.one("DRAWN"), "DRAWN FF0000")
        self.assertEqual(self.one("WAV"), "WAV 1 3 22050 2 %d %d" % (round(0.5 * 32767), round(-0.25 * 32767)))


def outils_font():
    """The rows of 'I' in libxo's table (code 73), for the text test."""
    text = (SDK / "libxo/xo_tables.c").read_text(encoding="utf-8")
    body = text[text.index("const u8 xo_font[224][8] = {"):text.index("};")]
    rows = [[int(v) for v in group.split(",")] for group in __import__("re").findall(r"\{([0-9,]+)\}", body)]
    return {"I": rows[ord("I") - 32]}


@unittest.skipUnless(os.name == "nt", "the simulator's tests run on Windows here")
class TemplatesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work = Path(tempfile.mkdtemp(prefix="v1370t-"))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.work, ignore_errors=True)

    def test_each_template_builds_for_the_console_and_runs_on_the_pc(self):
        for kind in TEMPLATES:
            with self.subTest(kind):
                name = "T" + kind[:4].upper()
                made = run_xoa("new", name, "--modele", kind, "--into", str(self.work))
                self.assertEqual(made.returncode, 0, made.stderr)
                folder = self.work / name.lower()
                built = run_xoa("build", str(folder), "--out", str(self.work / "out"))
                self.assertEqual(built.returncode, 0, built.stderr)
                self.assertTrue((self.work / "out" / (name + ".XOA")).is_file())
                if kind == "reseau":
                    continue                    # It would read a page from the Internet: not in the tests.
                picture = self.work / (name + ".png")
                ran = run_xoa("run", str(folder), "--out", str(self.work / "out"), "--sans-fenetre", "--duree", "1500",
                              "--touches", "A@500", "--capture", str(picture))
                self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
                w, h, rows = outils.read_png(picture.read_bytes())
                self.assertEqual((w, h), (1280, 720))
                colours = {p[:3] for row in rows[::40] for p in row[::40]}
                self.assertGreater(len(colours), 2, kind)          # Something was drawn.
                if kind == "3d":
                    self.assertNotEqual(rows[360][640][:3], (0x1e, 0x5a, 0xa8))   # The cube, in the middle.

    def test_the_names_are_put_in(self):
        made = run_xoa("new", "ZORG", "--modele", "jeu", "--into", str(self.work))
        self.assertEqual(made.returncode, 0)
        text = (self.work / "zorg/main.c").read_text(encoding="utf-8")
        self.assertIn("ZORG.XOA", text)
        self.assertNotRegex(text, r"\bNOM\b")
        self.assertEqual(run_xoa("new", "ZORG2", "--modele", "inconnu", "--into", str(self.work)).returncode, 1)


@unittest.skipUnless(os.name == "nt", "the console's compiler runs here on Windows")
class WholeLibraryTests(unittest.TestCase):
    def test_every_function_links_for_the_console(self):
        """Nothing missing on the console (no 64-bit division, no float library): --no-undefined says so."""
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work) / "toutxo"
            folder.mkdir()
            (folder / "main.c").write_text(ALL_OF_LIBXO, encoding="utf-8")
            built = run_xoa("build", str(folder), "--out", str(Path(work) / "out"))
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            soft = Path(work) / "doux"
            soft.mkdir()
            text = ALL_OF_LIBXO.replace("#define XO_APP_FLOAT 1\n", "").replace(" %f %.2f\", 3, 1.5, -2.25", "\", 3")
            text = text.replace("    v += (u32)(xo_sinf(0.5f) + xo_cosf(0.5f) + xo_sqrtf(2.0f) + xo_atan2f(1.0f, 2.0f));\n", "")
            (soft / "main.c").write_text(text, encoding="utf-8")
            built = run_xoa("build", str(soft), "--out", str(Path(work) / "out"))
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)

    def test_only_what_is_used_is_kept(self):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work) / "petit"
            folder.mkdir()
            (folder / "main.c").write_text('#include "xo.h"\nstatic u32 run(const struct xo_api *api) {\n'
                                           '    xo_begin(api);\n    return xo_isqrt(81);\n}\nXO_APP(run);\n',
                                           encoding="utf-8")
            built = run_xoa("build", str(folder), "--out", str(Path(work) / "out"))
            self.assertEqual(built.returncode, 0, built.stderr)
            names = {n for _, _, n, _ in xoa.functions(Path(work) / "out/PETIT.map")}
            self.assertIn("xo_isqrt", names)
            for absent in ("xo_fill_circle", "xo_vformat", "xo_sound_load", "xo_canvas_open"):
                self.assertNotIn(absent, names)

    def test_the_programs_of_apps_stay_the_builds(self):
        """libxo changes nothing for a program that does not include it (tests/test_sdk.py: the same bytes)."""
        self.assertIn("uses_libxo(sources)", (SDK / "xoa.py").read_text(encoding="utf-8"))
        for folder in (ROOT / "apps").iterdir():
            if (folder / "main.c").is_file():
                self.assertNotIn('#include "xo.h"', (folder / "main.c").read_text(encoding="utf-8"), folder.name)


@unittest.skipUnless(os.name == "nt", "the console's compiler runs here on Windows")
class WhereAndCrashTests(unittest.TestCase):
    def test_where_names_the_line(self):
        with tempfile.TemporaryDirectory() as work:
            run_xoa("new", "OU", "--modele", "jeu", "--into", work)
            built = run_xoa("build", str(Path(work) / "ou"), "--out", str(Path(work) / "out"))
            self.assertEqual(built.returncode, 0, built.stderr)
            chart = Path(work) / "out/OU.map"
            found = {n: s for s, _, n, _ in xoa.functions(chart)}
            said = run_xoa("where", "OU", "INSTRUCTION FAUTIVE A L'ADRESSE %08X" % found["new_game"],
                           "--out", str(Path(work) / "out")).stdout
            source = (Path(work) / "ou/main.c").read_text(encoding="utf-8").splitlines()
            first = next(i for i, line in enumerate(source, 1) if line.startswith("static void new_game"))
            line = int(said.split("ligne ")[1].split(" ")[0])
            self.assertTrue(first <= line <= first + 6, said)
            self.assertIn(">", said)

    def test_a_crash_in_the_simulator_names_its_line(self):
        with tempfile.TemporaryDirectory() as work:
            run_xoa("new", "PLANTE", "--modele", "jeu", "--into", work)
            main = Path(work) / "plante/main.c"
            text = main.read_text(encoding="utf-8").replace(
                "static void new_game(void) {\n", "static void new_game(void) {\n    volatile int *nowhere = 0;\n"
                "    *nowhere = 1;\n", 1)
            main.write_text(text, encoding="utf-8")
            ran = run_xoa("run", str(Path(work) / "plante"), "--out", str(Path(work) / "out"), "--sans-fenetre",
                          "--duree", "2000")
            self.assertEqual(ran.returncode, 2)
            self.assertIn("Le programme a planté", ran.stdout)
            crash = next(i for i, line in enumerate(text.splitlines(), 1) if "*nowhere = 1" in line)
            self.assertIn("où : ligne %d de plante/main.c" % crash, ran.stdout)


class ToolsTests(unittest.TestCase):
    def test_png_like_pillow(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest("Pillow is not here")
        rng = random.Random(1370)
        with tempfile.TemporaryDirectory() as work:
            for mode in ("RGB", "RGBA", "L", "LA", "P", "1", "I;16"):
                image = Image.new("RGBA", (37, 23))
                image.putdata([(rng.randrange(256), rng.randrange(256), rng.randrange(256), rng.choice((0, 128, 255)))
                               for _ in range(37 * 23)])
                if mode == "I;16":                  # True 16-bit greys: each 8-bit grey times 257.
                    grey = list(image.convert("L").getdata())
                    converted = Image.frombytes("I;16", image.size, b"".join(struct.pack("<H", v * 257) for v in grey))
                    expected16 = [(v, v, v) for v in grey]
                else:
                    converted = image.convert(mode)
                path = Path(work) / ("p-%s.png" % mode.replace(";", ""))
                converted.save(path)
                w, h, rows = outils.read_png(path.read_bytes())
                reference = Image.open(path).convert("RGBA")
                expected = list(reference.get_flattened_data()) if hasattr(reference, "get_flattened_data") else list(reference.getdata())
                got = [p for row in rows for p in row]
                self.assertEqual((w, h), (37, 23), mode)
                if mode == "I;16":
                    got = [p[:3] for p in got]
                    expected = expected16
                self.assertEqual(got, expected, mode)

    def test_image_icon_sound(self):
        with tempfile.TemporaryDirectory() as work:
            work = Path(work)
            rows = [[(x * 20, y * 30, 100, 0 if x == 0 else 255) for x in range(10)] for y in range(6)]
            png = work / "dessin.png"
            raw = b"".join(b"\x00" + bytes(v for p in row for v in p) for row in rows)
            def chunk(kind, data):
                return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
            png.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 10, 6, 8, 6, 0, 0, 0))
                            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
            target, w, h, alpha = outils.make_image(png, work, width=5)
            self.assertEqual((target.name, w, h, alpha), ("DESSIN.BMP", 5, 3, True))
            bmp = target.read_bytes()
            self.assertEqual(bmp[:2], b"BM")
            self.assertEqual(struct.unpack("<ii", bmp[18:26]), (5, 3))
            self.assertEqual(bmp[54 + 2 * 16:54 + 2 * 16 + 3], bytes((255, 0, 255)))    # Top row, transparent: magenta.
            folder = work / "prog"
            folder.mkdir()
            (folder / "main.c").write_text("", encoding="utf-8")
            icon = outils.make_icon(folder, png, "Été")
            text = icon.read_text(encoding="utf-8")
            self.assertIn(".pushsection .xo_icone", text)
            first = [int(v) for v in text.split('".byte ')[1].split("\\n")[0].split(",")]
            self.assertEqual(first[:8], [88, 79, 73, 67, 1, 96, 40, 0])
            self.assertEqual(bytes(first[8:11]), "Été".encode("latin-1"))
            numbers = [v for line in text.split('".byte ')[1:] for v in line.split("\\n")[0].split(",")]
            self.assertEqual(len(numbers), 32 + 96 * 48 + 40 * 20)
            for width, fmt in ((1, 1), (2, 1), (3, 1), (4, 3)):
                source = work / ("s%d%d.wav" % (width, fmt))
                source.write_bytes(wav_bytes(11025, 2, [[0.5, -0.5]] * 100, width, fmt))
                target, rate, channels, frames = outils.make_sound(source, work / "out", rate=22050, mono=True)
                with wave.open(str(target)) as w:
                    self.assertEqual((w.getframerate(), w.getnchannels(), w.getsampwidth()), (22050, 1, 2))
                    self.assertEqual(w.getnframes(), 200)
                    first = struct.unpack("<h", w.readframes(1))[0]
                    self.assertLessEqual(abs(first), 300)       # Left and right made one: about silence.


class SourceTests(unittest.TestCase):
    def test_libxo_files_say_they_are_the_library(self):
        for path in (SDK / "libxo").glob("*.c"):
            self.assertIn("#define XO_APP_LIBRARY 1", path.read_text(encoding="utf-8"), path.name)
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        self.assertIn("#if defined(__powerpc__) && defined(XO_APP_PROTECTED) && !defined(XO_APP_LIBRARY)", header)

    def test_no_64_bit_division_in_libxo(self):
        for path in (SDK / "libxo").glob("*.c"):
            text = path.read_text(encoding="utf-8")
            self.assertNotRegex(text, r"\(\s*(unsigned )?long long\s*\)[^;]*/", path.name)

    def test_the_kit_holds_it_all(self):
        sys.path.insert(0, str(ROOT / "scripts"))
        import make_sdk
        names = make_sdk.contents()
        for wanted in ("libxo/xo.h", "libxo/xo_draw.c", "libxo/xo_tables.c", "modeles/jeu/main.c", "modeles/3d/g3d_math.h",
                       "modeles/outil/LISEZMOI.TXT", "simulateur/sim.c", "simulateur/fenetre.py", "outils.py"):
            self.assertIn(wanted, names)
        self.assertFalse([n for n in names if "__pycache__" in n])


if __name__ == "__main__":
    unittest.main()
