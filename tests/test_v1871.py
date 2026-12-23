"""V1.87.1: MAJ.XOA reads CACERT.PEM.

The console's first try of V1.87.0 (23 December 2026): Système › Mise à jour said "CACERT.PEM ne contient
aucun certificat lisible". MAJ.XOA never gave the shared C library its heap (BOUSSOLE.XOA does, with
video_heap), so every malloc of apps/navigue/flux.c failed and not one authority was kept. Here the same
files (MAJ.XOA's sources.txt, its main.c replaced by tests/maj/certificats.c) are compiled for the PC and read
CACERT.PEM without the heap (the console's fault, reproduced) and with it.
"""
import concurrent.futures
import ctypes
import os
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))

from build import app_sources, find_zig  # noqa: E402
import test_v1190 as video  # noqa: E402

APP = ROOT / "apps/maj"
HOST = ROOT / "build/host-tests"
HARNESS = ROOT / "tests/maj/certificats.c"
TEST_CA = ROOT / "tests/navigue/ca.pem"
REAL_CACERT = ROOT.parents[1] / "work" / "downloads" / "cacert-2026-12-07" / "cacert.pem"
PROGRAM = (APP / "main.c").read_text(encoding="utf-8")
_COMPILED = []


def compile_certificats():
    if _COMPILED:
        return _COMPILED[0]
    HOST.mkdir(parents=True, exist_ok=True)
    zig = find_zig()
    jobs, extras = [], None
    for number, (source, extra, own) in enumerate(app_sources(APP)):
        if source.resolve() == (APP / "main.c").resolve():
            extras = extra
            source, own = HARNESS, True
        obj = HOST / ("majcert-%03d-%s.obj" % (number, source.stem))
        flags = ["-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"] if own else ["-std=c11", "-w"]
        jobs.append([zig, "clang", *video.PC_FLAGS, *flags, *extra, "-idirafter", str(Path(zig).parent / "lib" / "include"),
                     "-c", str(source), "-o", str(obj)])
    assert extras is not None, "apps/maj/main.c is not among MAJ.XOA's sources"
    run = lambda c: subprocess.run(c, capture_output=True, text=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        results = list(pool.map(run, jobs))
    failed = [r.stderr for r in results if r.returncode]
    if failed:
        raise RuntimeError("MAJ.XOA's certificates for the PC:\n" + "\n".join(failed[:5]))
    dll = HOST / "majcert.dll"
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    "/export:essai_certificats", *[j[-1] for j in jobs]], check=True, capture_output=True)
    _COMPILED.append(dll)
    return dll


def certificates(pem, heap):
    lib = video.fresh(compile_certificats())
    lib.essai_certificats.restype = ctypes.c_int
    lib.essai_certificats.argtypes = [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_int]
    return lib.essai_certificats(pem, len(pem), 1 if heap else 0)


class CertificatesTests(unittest.TestCase):
    def test_without_the_heap_none_is_kept(self):
        """The console's fault, seen again on the PC: the file is read, no authority is kept."""
        self.assertEqual(certificates(TEST_CA.read_bytes(), heap=False), 0)

    def test_with_the_heap_the_test_authority_is_kept(self):
        self.assertEqual(certificates(TEST_CA.read_bytes(), heap=True), 1)

    @unittest.skipUnless(REAL_CACERT.exists(), "the key's CACERT.PEM is not on this PC")
    def test_the_keys_cacert(self):
        pem = REAL_CACERT.read_bytes()
        begun = pem.count(b"-----BEGIN CERTIFICATE-----")
        self.assertEqual(certificates(pem, heap=False), 0)
        kept = certificates(pem, heap=True)
        self.assertGreater(kept, 100)
        self.assertLessEqual(kept, begun)

    def test_no_file(self):
        self.assertEqual(certificates(b"", heap=True), -1)


class ProgramTests(unittest.TestCase):
    def test_maj_gives_the_library_its_heap_first(self):
        run = PROGRAM[PROGRAM.index("static u32 run("):]
        self.assertIn('#include "../video/video.h"', PROGRAM)
        self.assertIn("video_heap(heap, (size_t)megabytes << 20);", run)
        self.assertLess(run.index("video_heap("), run.index("fetch(PACKAGE_URL"))
        self.assertIn("MAJ.XOA : PAS ASSEZ DE MEMOIRE LIBRE.", run)


if __name__ == "__main__":
    unittest.main()
