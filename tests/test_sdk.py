"""The developers' kit (V1.18.0, sdk/README.md): sdk/xoa.py builds every program of apps/ byte for byte as
scripts/build.py does, from the source tree and from the kit's zip (scripts/make_sdk.py); the template plays
on the PC against tests/test_app.py's fake kernel; the tool refuses what it must (names, kernel saves, an
archive whose SHA-256 is not the official one, names that would land outside its folder)."""
import contextlib
import hashlib
import io
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tarfile
import tempfile
import types
import unittest
from unittest import mock
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "sdk"))
import build                                    # noqa: E402
import make_sdk                                 # noqa: E402
import xoa                                      # noqa: E402

PROGRAMS = sorted(p for p in (ROOT / "apps").iterdir() if (p / "main.c").is_file())
UP, DOWN, LEFT, RIGHT, A, B = 0x0001, 0x0002, 0x0004, 0x0008, 0x1000, 0x2000
PLAYER, STAR, MARK = 0x0040c0ff, 0x00ffd040, 0x4d4f4431


def literals(text):
    return re.findall(r'"([^"]*)"', text)


def quiet(function, *arguments):
    """Runs xoa's main and returns (its code, what it printed)."""
    out = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
        code = function(*arguments)
    return code, out.getvalue()


class SameRulesTests(unittest.TestCase):
    """The kit's flags, sources and link are scripts/build.py's, word for word."""

    source = (ROOT / "scripts/build.py").read_text(encoding="utf-8")

    def test_compiler_flags(self):
        common = literals(next(line for line in self.source.splitlines() if line.strip().startswith("common = [")))
        self.assertEqual(common[:-2], xoa.COMMON)
        self.assertEqual(common[-2:], ["-I", "include"])
        c_flags = literals(next(line for line in self.source.splitlines() if line.strip().startswith("c_flags = [")))
        self.assertEqual(c_flags, xoa.C_FLAGS)
        quiet_flags = re.search(r'f not in (\("-Wall".*?\))', self.source).group(1)
        self.assertEqual(tuple(literals(quiet_flags)), xoa.WARNINGS)
        for rule in ('"-DXO_APP_BUILD=1"', '"#define XO_APP_FLOAT"', '"#define XO_APP_ALL_RIGHTS"', '"-mhard-float"',
                     '"-isystem"', '"%03d-%s.o"', '"apps/app_user.ld"'):
            self.assertIn(rule, self.source)

    def test_link(self):
        link = re.search(r'run\(\[\*linker, ("-m", "elf32ppc"[^\]]*?)"-T", str\(script\)', self.source).group(1)
        self.assertEqual(literals(link), xoa.LINK)

    def test_sources_of_every_program(self):
        for folder in PROGRAMS:
            self.assertEqual(xoa.app_sources(folder), build.app_sources(folder), folder.name)

    def test_versions(self):
        version = re.search(r'XO_VERSION "V([0-9.]+)"', (ROOT / "include/version.h").read_text(encoding="utf-8")).group(1)
        self.assertEqual(xoa.SDK_VERSION, version)
        self.assertEqual(make_sdk.version(), version)
        bootstrap = (ROOT / "scripts/bootstrap.py").read_text(encoding="utf-8")
        name, digest, _ = xoa.ZIG_ARCHIVES[("windows", "x86_64")]
        self.assertIn('ARCHIVE = "%s"' % name, bootstrap)
        self.assertIn('SHA256 = "%s"' % digest, bootstrap)
        self.assertEqual(xoa.ZIG_VERSION, "0.14.1")
        for (system, machine), (name, digest, size) in xoa.ZIG_ARCHIVES.items():
            self.assertEqual(name, "zig-%s-%s-0.14.1.%s" % (machine, system, "zip" if system == "windows" else "tar.xz"))
            self.assertRegex(digest, "^[0-9a-f]{64}$")
            self.assertGreater(size, 40000000)
        # What a program needs, in the order the guide gives (sdk/README.md, section 5).
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        self.assertTrue("#define XO_API_VERSION 20u" in header)       # V1.40.0: a document past 4 GiB; V1.49.0: the chip.
        self.assertEqual(xoa.SINCE[0], (20, "V1.83.0"))                  # V1.83.0: 18, 19 and 20 said too.


class SameBytesTests(unittest.TestCase):
    """Every program of apps/ and the template, built by the kit from the source tree."""

    @classmethod
    def setUpClass(cls):
        cls.zig = build.find_zig()
        cls.work = tempfile.TemporaryDirectory()
        cls.out = Path(cls.work.name)
        for folder in PROGRAMS + [ROOT / "sdk/modele"]:
            xoa.compile_program(folder, cls.out, cls.zig, quiet=True, lines=False)   # V1.37.0: build.py's bytes.

    @classmethod
    def tearDownClass(cls):
        cls.work.cleanup()

    def test_same_bytes_as_the_build(self):
        for folder in PROGRAMS:
            name = build.app_name(folder) + ".XOA"                       # V1.22.0: PULSAR, CINEMA, BOUSSOLE.
            self.assertEqual(hashlib.sha256((self.out / name).read_bytes()).hexdigest(),
                             hashlib.sha256((ROOT / "build" / name).read_bytes()).hexdigest(), name)

    def test_what_the_tool_says_of_them(self):
        said = {f.name: xoa.describe(f.read_bytes(), in_french=False) for f in self.out.glob("*.XOA")}
        self.assertIn("without rights (protected)", said["BONJOUR.XOA"])
        self.assertIn("services version 8: XenonOS V1.0.0 or later", said["BONJOUR.XOA"])
        self.assertIn("services version 12: XenonOS V1.17.0 or later", said["PULSAR.XOA"])
        self.assertIn("tasks asked for: 3", said["TACHES.XOA"])
        self.assertIn("services version 12: XenonOS V1.17.0 or later", said["MODELE.XOA"])
        self.assertNotIn("tasks", said["MODELE.XOA"])
        used = int(re.search(r"memory: (\d+) KiB of 4032 KiB", said["PULSAR.XOA"]).group(1))
        self.assertTrue(1000 < used < 4032)
        self.assertRegex(xoa.describe((self.out / "MODELE.XOA").read_bytes(), in_french=True),
                         r"^  \d \d{3} octets ; sans droits \(protégé\)\n  services version 12 : XenonOS V1\.17\.0 ou plus")

    def test_the_map_names_the_functions(self):
        chart = self.out / "MODELE.map"
        text = chart.read_text(encoding="utf-8")
        self.assertNotIn("xoa-", text)                  # The objects' folder, gone: named by their sources.
        self.assertIn(xoa.shown(ROOT / "sdk/modele/main.c"), text)
        found = {name: (start, place) for start, _, name, place in xoa.functions(chart)}
        self.assertIn("draw_band", found)
        self.assertIn("xo_user_start", found)
        start = found["draw_band"][0]
        with mock.patch.object(xoa, "FR", False):
            code, said = quiet(xoa.main, ["where", "MODELE", "%08X" % (start + 12), "--out", str(self.out)])
            self.assertEqual(code, 0)
            self.assertIn("is in draw_band", said)
            self.assertIn("12 bytes after its start", said)
            code, said = quiet(xoa.main, ["where", str(chart), "0x10"])
            self.assertEqual(code, 1)
            self.assertIn("is not in the program's code", said)
            code, said = quiet(xoa.main, ["where", "MODELE", "zz", "--out", str(self.out)])
            self.assertEqual(code, 1)
            code, said = quiet(xoa.main, ["where", "ABSENT", "30400000", "--out", str(self.out)])
            self.assertEqual(code, 1)
            self.assertIn("No map", said)


class KitTests(unittest.TestCase):
    """The zip itself: its files, and the examples built from it alone, in another folder."""

    @classmethod
    def setUpClass(cls):
        cls.work = tempfile.TemporaryDirectory()
        cls.base = Path(cls.work.name)
        made = subprocess.run([sys.executable, str(ROOT / "scripts/make_sdk.py"), "--out", str(cls.base)],
                              capture_output=True, text=True)
        assert made.returncode == 0, made.stderr
        cls.top = "XenonOS-SDK-v" + xoa.SDK_VERSION
        cls.archive = cls.base / (cls.top + ".zip")
        with zipfile.ZipFile(cls.archive) as zipped:
            zipped.extractall(cls.base / "unzipped")
            cls.names = zipped.namelist()
        cls.kit = cls.base / "unzipped" / cls.top
        cls.environment = dict(os.environ, XENONOS_ZIG=build.find_zig(), XOA_LANG="en")

    @classmethod
    def tearDownClass(cls):
        cls.work.cleanup()

    def run_kit(self, *words):
        return subprocess.run([sys.executable, str(self.kit / "xoa.py"), *words], cwd=self.kit, capture_output=True,
                              text=True, encoding="utf-8", env=self.environment)

    def test_its_files(self):
        expected = {"xoa.py", "README.md", "LISEZMOI.md", "LICENSE.txt", "SHA256SUMS.txt", "include/xo_app.h",
                    "include/pad.h", "include/xenonos.h", "ld/app_user.ld", "ld/app.ld", "modele/main.c"}
        for name in make_sdk.EXAMPLES:
            expected |= {"exemples/%s/%s" % (name, p.name) for p in (ROOT / "apps" / name).iterdir() if p.is_file()}
        # V1.37.0: libxo, the templates, the simulator and the tools.
        expected.add("outils.py")
        for folder in ("libxo", "modeles", "simulateur"):
            expected |= {p.relative_to(ROOT / "sdk").as_posix() for p in (ROOT / "sdk" / folder).rglob("*")
                         if p.is_file() and "__pycache__" not in p.parts}
        self.assertEqual({n[len(self.top) + 1:] for n in self.names}, expected)
        self.assertIn("exemples/cube3d/g3d_math.h", expected)
        for line in (self.kit / "SHA256SUMS.txt").read_text(encoding="utf-8").splitlines():
            digest, name = line.split("  ", 1)
            self.assertEqual(hashlib.sha256((self.kit / name).read_bytes()).hexdigest(), digest, name)
        self.assertEqual((self.kit / "include/xo_app.h").read_bytes(), (ROOT / "include/xo_app.h").read_bytes())
        with zipfile.ZipFile(self.archive) as zipped:
            mode = zipped.getinfo(self.top + "/xoa.py").external_attr >> 16
            self.assertEqual(mode & 0o777, 0o755)

    def test_nothing_private_inside(self):
        with zipfile.ZipFile(self.archive) as zipped:
            for name in zipped.namelist():
                self.assertFalse(name.upper().endswith(".SAV"), name)
                text = zipped.read(name).decode("latin-1")
                for private in ("C:\\Users", "C:/Users", "/home/", "192.168.", "@gmail", "AGENTS.local", "netlog"):
                    self.assertNotIn(private, text, (name, private))

    def test_the_same_zip_twice(self):
        again = self.base / "again"
        subprocess.run([sys.executable, str(ROOT / "scripts/make_sdk.py"), "--out", str(again)], check=True,
                       capture_output=True)
        self.assertEqual((again / self.archive.name).read_bytes(), self.archive.read_bytes())

    def test_the_examples_from_the_kit_alone(self):
        out = self.base / "out-examples"
        made = self.run_kit("build", *["exemples/" + n for n in make_sdk.EXAMPLES], "--out", str(out), "--sans-lignes")
        self.assertEqual(made.returncode, 0, made.stderr + made.stdout)
        for name in make_sdk.EXAMPLES:
            self.assertEqual((out / (name.upper() + ".XOA")).read_bytes(),
                             (ROOT / "build" / (name.upper() + ".XOA")).read_bytes(), name)
        self.assertIn("python xoa.py save COMETE", made.stdout)     # COMETE keeps its best score.

    def test_a_new_program_from_the_template(self):
        made = self.run_kit("new", "Essai")
        self.assertEqual(made.returncode, 0, made.stderr)
        text = (self.kit / "essai/main.c").read_text(encoding="utf-8")
        self.assertIn('#define PROGRAM_NAME "ESSAI"', text)
        self.assertNotIn("MODELE", text)
        self.assertEqual(self.run_kit("new", "essai").returncode, 1)            # Never over a folder.
        self.assertEqual((self.kit / "essai/main.c").read_text(encoding="utf-8"), text)
        made = self.run_kit("compiler", "essai")
        self.assertEqual(made.returncode, 0, made.stderr)
        self.assertIn("Built: build", made.stdout)
        self.assertIn("python xoa.py save ESSAI", made.stdout)
        built = (self.kit / "build/ESSAI.XOA").read_bytes()
        self.assertEqual(built[0x1000:0x1004], struct.pack(">I", xoa.USER_MAGIC))
        info = self.run_kit("info", "build/ESSAI.XOA")
        self.assertIn("without rights (protected)", info.stdout)
        self.assertEqual(self.run_kit("save", "ESSAI").returncode, 0)
        self.assertEqual((self.kit / "build/ESSAI.SAV").read_bytes(), bytes(512))
        (self.kit / "build/ESSAI.SAV").write_bytes(b"XOSV" + bytes(508))
        refused = self.run_kit("sauvegarde", "essai.sav")
        self.assertEqual(refused.returncode, 1)
        self.assertIn("already exists", refused.stderr)
        self.assertEqual((self.kit / "build/ESSAI.SAV").read_bytes()[:4], b"XOSV")  # Left as it was.
        # A mistake: the compiler's message, the file and the line, and nothing written.
        (self.kit / "essai/main.c").write_text(text.replace("return score;", "return scor;"), encoding="utf-8")
        (self.kit / "build/ESSAI.XOA").unlink()
        broken = self.run_kit("build", "essai")
        self.assertEqual(broken.returncode, 1)
        self.assertRegex(broken.stderr, r"main\.c:\d+:\d+: error: use of undeclared identifier 'scor'")
        self.assertIn("Compilation failed", broken.stderr)
        self.assertFalse((self.kit / "build/ESSAI.XOA").exists())

    def test_without_zig(self):
        environment = dict(self.environment, XENONOS_ZIG=str(self.base / "nowhere" / "zig.exe"))
        made = subprocess.run([sys.executable, str(self.kit / "xoa.py"), "build", "modele"], cwd=self.kit,
                              capture_output=True, text=True, encoding="utf-8", env=environment)
        self.assertEqual(made.returncode, 1)
        self.assertIn("python xoa.py zig", made.stderr)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TemplateTests(unittest.TestCase):
    """sdk/modele/main.c compiled for the PC and played against tests/test_app.py's fake kernel."""

    @classmethod
    def setUpClass(cls):
        import test_app
        cls.harness = test_app
        cls.program = test_app.compile_program("modele", source=ROOT / "sdk/modele/main.c")

        class Kernel(test_app.FakeKernel):
            def __init__(self, *arguments, **options):
                self.rects = []
                super().__init__(*arguments, **options)

            def gfx_fill(self, x, y, w, h, rgb):
                self.rects.append((x, y, w, h, rgb))
                super().gfx_fill(x, y, w, h, rgb)
        cls.Kernel = Kernel

    def play(self, catches, save, stick=False, quit_at_menu=False):
        polls = {"menu": 0, "end": 0}

        def driver(kernel):
            if not kernel.graphics and not kernel.notes and not kernel.rects:
                polls["menu"] += 1
                if quit_at_menu:
                    return (1, [A, 0, B][min(polls["menu"] - 1, 2)])
                return (1, [A, 0, A][min(polls["menu"] - 1, 2)])
            if kernel.graphics:
                if len(kernel.notes) >= catches:
                    return (1, B)
                player = [r for r in kernel.rects if r[4] == PLAYER][-1]
                star = [r for r in kernel.rects if r[4] == STAR][-1]
                dx, dy = star[0] - player[0], star[1] - player[1]
                if stick:
                    return (1, 0, 20000 if dx > 2 else -20000 if dx < -2 else 0,
                            -20000 if dy > 2 else 20000 if dy < -2 else 0)
                return (1, (RIGHT if dx > 2 else LEFT if dx < -2 else 0) | (DOWN if dy > 2 else UP if dy < -2 else 0))
            polls["end"] += 1
            return (1, [0, B][min(polls["end"] - 1, 1)])

        kernel = self.Kernel(driver=driver, save=save)
        result = self.program.xo_app_test_entry(self.harness.ctypes.byref(kernel.api))
        self.assertEqual(kernel.violations, 0)          # Never draws outside the image.
        self.assertFalse(kernel.graphics)               # Gave the screen back.
        self.assertLess(kernel.polls, 20000)
        return result, kernel

    def test_three_stars_and_the_record(self):
        save = {}
        result, kernel = self.play(3, save)
        self.assertEqual(result, 3)
        self.assertEqual(kernel.notes, [(880, 80, 60)] * 3)
        self.assertEqual(save["data"], struct.pack("=II", MARK, 3))
        self.assertEqual(kernel.lines()[:3], ["SCORE : 3", "", "NOUVEAU RECORD, ENREGISTRE."])
        # The band at the top was never crossed, and the square stayed whole in the image.
        for x, y, w, h, rgb in kernel.rects:
            if rgb == PLAYER:
                self.assertGreaterEqual(y, 64)
                self.assertLessEqual(x + w, 1280)
                self.assertLessEqual(y + h, 720)
        self.assertEqual(len(kernel.texts), 1)
        self.assertTrue(next(iter(kernel.texts.values())).startswith("SCORE 3   RECORD 3   B : QUITTER"))
        # Next time: the record is read, and a lower score keeps it.
        result, kernel = self.play(2, save, stick=True)
        self.assertEqual(result, 2)
        self.assertEqual(kernel.save_writes, 0)
        self.assertEqual(save["data"], struct.pack("=II", MARK, 3))
        self.assertEqual(kernel.lines()[:2], ["SCORE : 2", ""])
        self.assertNotIn("NOUVEAU RECORD", "\n".join(kernel.lines()))

    def test_the_first_screen(self):
        result, kernel = self.play(0, {"data": struct.pack("=II", MARK, 7)}, quit_at_menu=True)
        self.assertEqual(result, 0)
        self.assertEqual(kernel.rects, [])
        lines = kernel.lines()
        self.assertEqual(lines[0], "MODELE : MON PROGRAMME")
        self.assertEqual(lines[5], "RECORD : 7")
        self.assertEqual(lines[7], "A : JOUER    B : QUITTER")

    def test_without_a_save_file(self):
        result, kernel = self.play(1, None)
        self.assertEqual(result, 1)
        self.assertEqual(kernel.lines()[2:4], ["NOUVEAU RECORD, MAIS PAS DE MODELE.SAV :", "RIEN N'A ETE GARDE."])

    def test_a_save_of_something_else_is_not_a_record(self):
        result, kernel = self.play(0, {"data": struct.pack("=II", 0x12345678, 99)}, quit_at_menu=True)
        self.assertEqual(kernel.lines()[5], "RECORD : 0")


class ToolTests(unittest.TestCase):
    """What the tool refuses, and the compiler's archive."""

    def setUp(self):
        self.work = tempfile.TemporaryDirectory()
        self.base = Path(self.work.name)
        patcher = mock.patch.object(xoa, "FR", False)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.addCleanup(self.work.cleanup)

    def test_names(self):
        for good in ("JEU", "a", "Mon-Jeu", "X_1", "ABCDEFGH"):
            self.assertTrue(xoa.NAME.match(good.upper()), good)
        for bad in ("", "ABCDEFGHI", "MON JEU", "JEU.XOA", "../JEU", "CAFÉ"):
            self.assertFalse(xoa.NAME.match(bad.upper()), bad)
            code, said = quiet(xoa.main, ["new", bad or "''", "--into", str(self.base)])
            self.assertEqual(code, 1)
        self.assertEqual(list(self.base.iterdir()), [])
        folder = self.base / "trop-long-nom"
        (folder).mkdir()
        (folder / "main.c").write_text("", encoding="utf-8")
        with self.assertRaises(xoa.Refused):
            xoa.compile_program(folder, self.base / "out", "zig")

    def test_saves(self):
        for kernel_file in ("WIFI", "reglages", "CLES.SAV", "nand"):
            code, said = quiet(xoa.main, ["save", kernel_file, "--out", str(self.base)])
            self.assertEqual(code, 1)
            self.assertIn("the kernel's own file", said)
        self.assertEqual(list(self.base.iterdir()), [])
        self.assertEqual(quiet(xoa.main, ["save", "jeu.sav", "--out", str(self.base)])[0], 0)
        self.assertEqual((self.base / "JEU.SAV").read_bytes(), bytes(512))

    def test_describe_refuses_what_is_not_a_program(self):
        program = (ROOT / "build/BONJOUR.XOA").read_bytes()
        self.assertIn("Not a XenonOS program", xoa.describe(b"MZ" + bytes(100), in_french=False))
        self.assertIn("Not a XenonOS program", xoa.describe(program[:40], in_french=False))
        self.assertIn("Not a XenonOS program", xoa.describe((ROOT / "build/xenon.elf").read_bytes()[:20], in_french=False))
        header = program.index(struct.pack(">I", xoa.USER_MAGIC))
        other = bytearray(program)
        other[header:header + 4] = b"ABCD"
        self.assertIn("No XenonOS header", xoa.describe(bytes(other), in_french=False))
        # The kernel itself is an ELF file of the same kind, but no program.
        self.assertIn("No XenonOS header", xoa.describe((ROOT / "build/xenon.elf").read_bytes(), in_french=False))

    def test_hints(self):
        self.assertIn("called memset", xoa.hint("ld.lld: error: undefined symbol: memset"))
        both = xoa.hint("undefined symbol: __floatunsisf\nundefined symbol: __mulsf3\nundefined symbol: __udivdi3")
        self.assertEqual(both.count("XO_APP_FLOAT"), 1)
        self.assertIn("64-bit numbers", both)
        self.assertIn("draw is used but written nowhere", xoa.hint("undefined symbol: draw"))
        self.assertIn("4 MiB", xoa.hint("error: program too large for the 4 MiB area"))
        self.assertIn("XO_APP(function)", xoa.hint("exactly one XO_APP() per program"))
        self.assertIn("section 8", xoa.hint("something else"))
        self.assertIn("division de nombres", xoa.hint("undefined symbol: __umoddi3", True))

    def fake_archive(self, kind, top="zig-x86_64-windows-0.14.1", extra=None):
        path = self.base / ("fake." + kind)
        inside = top + "/zig" + xoa.EXE
        if kind == "zip":
            with zipfile.ZipFile(path, "w") as zipped:
                zipped.writestr(inside, b"not really zig")
                zipped.writestr(top + "/lib/std/std.zig", b"// std")
                for name in extra or ():
                    zipped.writestr(name, b"!")
        else:
            with tarfile.open(path, "w:xz") as tarred:
                for name, data in [(inside, b"not really zig"), (top + "/lib/std/std.zig", b"// std")] + \
                        [(n, b"!") for n in extra or ()]:
                    entry = tarfile.TarInfo(name)
                    entry.size, entry.mode = len(data), 0o755
                    tarred.addfile(entry, io.BytesIO(data))
        return path

    def get(self, archive, system, digest=None):
        name = "zig-x86_64-%s-0.14.1.%s" % (system, "zip" if system == "windows" else "tar.xz")
        table = {(system, "x86_64"): (name, digest or xoa.sha256(archive), archive.stat().st_size)}
        home = self.base / "kit"
        home.mkdir(exist_ok=True)
        with mock.patch.object(xoa, "HERE", home), mock.patch.object(xoa, "ZIG_ARCHIVES", table), \
                mock.patch.object(xoa, "host", lambda: (system, "x86_64")), \
                mock.patch.object(xoa, "zig_version", lambda zig: "0.14.1" if Path(zig).is_file() else None), \
                mock.patch("urllib.request.urlopen", side_effect=AssertionError("no download in the tests")):
            return quiet(xoa.get_zig, types.SimpleNamespace(archive=str(archive))), home

    def test_the_compiler_from_an_archive(self):
        for kind, system in (("zip", "windows"), ("tar.xz", "linux")):
            (code, said), home = self.get(self.fake_archive(kind), system)
            self.assertEqual(code, 0, said)
            self.assertEqual((home / "zig" / ("zig" + xoa.EXE)).read_bytes(), b"not really zig")
            self.assertTrue((home / "zig/lib/std/std.zig").is_file())
            self.assertIn("SHA256 ", (home / "zig/PROVENANCE.txt").read_text(encoding="utf-8"))
            self.assertEqual(sorted(p.name for p in home.iterdir()), ["zig"])      # Nothing left beside it.
            (code, said), home = self.get(self.fake_archive(kind), system)
            self.assertIn("already here", said)
            import shutil
            shutil.rmtree(home)

    def test_an_archive_that_is_not_the_official_one(self):
        archive = self.fake_archive("zip")
        with self.assertRaises(xoa.Refused) as refused:
            self.get(archive, "windows", digest="0" * 64)
        self.assertIn("nothing was unpacked", str(refused.exception))
        self.assertFalse((self.base / "kit/zig").exists())

    def test_names_that_would_land_outside(self):
        for kind, system in (("zip", "windows"), ("tar.xz", "linux")):
            archive = self.fake_archive(kind, extra=["../evil.txt"])
            with self.assertRaises(xoa.Refused):
                self.get(archive, system)
            self.assertFalse((self.base / "evil.txt").exists())
            self.assertFalse((self.base / "kit/zig").exists())
        link = self.base / "link.tar.xz"
        with tarfile.open(link, "w:xz") as tarred:
            entry = tarfile.TarInfo("zig-x/zig")
            entry.type, entry.linkname = tarfile.SYMTYPE, "../../../outside"
            tarred.addfile(entry)
        with self.assertRaises(xoa.Refused):
            xoa.unpack(link, self.base / "into")

    def test_finding_the_compiler(self):
        with mock.patch.dict(os.environ, {"XENONOS_ZIG": str(self.base / "absent" / "zig.exe")}):
            with self.assertRaises(xoa.Refused) as refused:
                xoa.find_zig()
            self.assertIn("python xoa.py zig", str(refused.exception))
        real = build.find_zig()
        self.assertEqual(xoa.find_zig(real), str(Path(real).resolve()))
        with mock.patch.object(xoa, "zig_version", lambda zig: "0.13.0"):
            code, said = quiet(xoa.find_zig, real)
            self.assertIn("Warning", said)
            self.assertIn("0.13.0", said)

    def test_an_incomplete_kit(self):
        with mock.patch.object(xoa, "HERE", self.base / "a" / "b"):
            with self.assertRaises(xoa.Refused):
                xoa.kit_files()
            code, said = quiet(xoa.main, ["new", "jeu", "--into", str(self.base)])
            self.assertEqual(code, 1)
            self.assertIn("template", said)


if __name__ == "__main__":
    unittest.main()
