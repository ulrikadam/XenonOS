"""The compilation cache (scripts/cache_compilation.py, V1.21.1): the same
object back, byte for byte, for the same command, compiler, source and
headers; compiled again when any of them changed; nothing kept of a failed
compile; anything else run as it is."""
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

from native_video import find_zig

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import cache_compilation  # noqa: E402


class CacheTests(unittest.TestCase):
    def setUp(self):
        self.zig = find_zig()
        self.place = ROOT / "build" / "host-tests" / "cache-essai"
        shutil.rmtree(self.place, ignore_errors=True)
        self.place.mkdir(parents=True)
        self.cache = Path(tempfile.mkdtemp(prefix="cache-essai-"))
        self.addCleanup(shutil.rmtree, self.cache, True)
        patch = mock.patch.dict(os.environ, {"XENONOS_CACHE": str(self.cache)})
        patch.start()
        self.addCleanup(patch.stop)
        self.write("mot.h", "#define WORD 7\n")
        self.write("essai.c", '#include "mot.h"\nint word(void) { return WORD; }\n')

    def write(self, name, text):
        (self.place / name).write_text(text, encoding="utf-8", newline="\n")

    def compile(self, out="essai.o", kind="-c", source="essai.c"):
        before = dict(cache_compilation.counts)
        done = cache_compilation.run([self.zig, "clang", "--target=x86_64-pc-windows-msvc", "-O2", "-I",
                                      str(self.place), kind, str(self.place / source), "-o", str(self.place / out)],
                                     capture_output=True, text=True)
        return done, {k: cache_compilation.counts[k] - before[k] for k in before}

    def test_the_same_object_back(self):
        done, counts = self.compile()
        self.assertEqual((done.returncode, counts["compiles"], counts["repris"]), (0, 1, 0))
        made = (self.place / "essai.o").read_bytes()
        (self.place / "essai.o").unlink()
        done, counts = self.compile()
        self.assertEqual((done.returncode, counts["compiles"], counts["repris"]), (0, 0, 1))
        self.assertEqual((self.place / "essai.o").read_bytes(), made)

    def test_the_objects_name_is_not_in_the_key(self):
        self.compile()
        done, counts = self.compile(out="autre.o")
        self.assertEqual(counts["repris"], 1)
        self.assertEqual((self.place / "autre.o").read_bytes(), (self.place / "essai.o").read_bytes())

    def test_a_header_changed_is_compiled_again(self):
        self.compile()
        first = (self.place / "essai.o").read_bytes()
        self.write("mot.h", "#define WORD 9\n")     # Same size, written at once: read again all the same.
        done, counts = self.compile()
        self.assertEqual(counts["compiles"], 1)
        self.assertNotEqual((self.place / "essai.o").read_bytes(), first)

    def test_an_older_header_changed_is_compiled_again(self):
        old = time.time() - 3600
        os.utime(self.place / "mot.h", (old, old))
        os.utime(self.place / "essai.c", (old, old))
        self.compile()
        self.write("mot.h", "#define WORD 8\n")
        done, counts = self.compile()
        self.assertEqual(counts["compiles"], 1)

    def test_a_source_changed_under_the_same_name(self):
        self.compile()
        self.write("essai.c", '#include "mot.h"\nint word(void) { return WORD + 1; }\n')
        done, counts = self.compile()
        self.assertEqual(counts["compiles"], 1)
        # Both are kept: the first comes back when its source does.
        self.write("essai.c", '#include "mot.h"\nint word(void) { return WORD; }\n')
        done, counts = self.compile()
        self.assertEqual(counts["repris"], 1)

    def test_a_failed_compile_is_not_kept(self):
        self.write("faux.c", "int word(void) { return }\n")
        for _ in range(2):
            done, counts = self.compile(out="faux.o", source="faux.c")
            self.assertNotEqual(done.returncode, 0)
            self.assertEqual(counts["compiles"], 1)
        with self.assertRaises(subprocess.CalledProcessError):
            cache_compilation.run([self.zig, "clang", "-c", str(self.place / "faux.c"), "-o",
                                   str(self.place / "faux.o")], check=True, capture_output=True)

    def test_a_listing_too(self):
        self.compile(out="essai.s", kind="-S")
        made = (self.place / "essai.s").read_bytes()
        (self.place / "essai.s").unlink()
        done, counts = self.compile(out="essai.s", kind="-S")
        self.assertEqual(counts["repris"], 1)
        self.assertEqual((self.place / "essai.s").read_bytes(), made)

    def test_what_the_compiler_said_comes_back(self):
        self.write("dit.c", "int word(int unused) { return 1; }\n#warning un mot\n")
        first, _ = self.compile(out="dit.o", source="dit.c")
        again, counts = self.compile(out="dit.o", source="dit.c")
        self.assertEqual(counts["repris"], 1)
        self.assertIn("un mot", first.stderr)
        self.assertEqual(again.stderr, first.stderr)

    def test_anything_else_runs_as_it_is(self):
        for command in ([self.zig, "version"], [self.zig, "clang", "--version"],
                        [self.zig, "clang", "-E", str(self.place / "essai.c"), "-o", str(self.place / "essai.i")]):
            before = cache_compilation.counts["autres"]
            self.assertEqual(cache_compilation.run(command, capture_output=True).returncode, 0)
            self.assertEqual(cache_compilation.counts["autres"], before + 1)

    def test_switched_off(self):
        with mock.patch.dict(os.environ, {"XENONOS_CACHE": "0"}):
            self.assertIsNone(cache_compilation.folder())
            done, counts = self.compile()
            self.assertEqual((done.returncode, counts["autres"]), (0, 1))

    def test_the_projects_folder_is_written_the_same_way_everywhere(self):
        for form in (str(ROOT), ROOT.as_posix(), str(ROOT).upper()):
            self.assertEqual(cache_compilation._neutral(form + "/kernel/main.c"), "<RACINE>/kernel/main.c")

    def test_trimmed_the_oldest_first(self):
        self.compile()
        self.write("essai.c", "int other(void) { return 3; }\n")
        self.compile()
        objects = sorted((self.cache / "objets").rglob("*"), key=lambda p: p.name)
        objects = [p for p in objects if p.is_file()]
        self.assertEqual(len(objects), 2)
        os.utime(objects[0], (1, 1))
        self.assertEqual(cache_compilation.trim(objects[1].stat().st_size), 1)
        self.assertFalse(objects[0].exists())
        self.assertTrue(objects[1].exists())


if __name__ == "__main__":
    unittest.main()
