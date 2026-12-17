"""V1.82.1, on Windows x64: a program started from the key reads the files beside it on that key, even while the
browser shows a disc. Tried on the console on 17 December 2026: a CD had been opened (to copy it), then a game of Jeux
given to PS1.XOA, which found no BIOS beside it; the same would have stopped every PlayStation disc in the drive.
The kernel's own two functions are built here with the disks of a model, and asked in every case."""
import os
import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from native_video import find_zig  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = "\n"


def function(name):
    start = MAIN.index(name)
    return MAIN[start:MAIN.index(NL + "}" + NL, start) + 3]


SOURCE = r"""
#include <stdio.h>
typedef unsigned int u32;
enum { XO_DISK_KEY = 0, XO_DISK_DISC = 1, XO_DISK_HDD = 2, XO_PROGRAMS = 2 };
struct xo_fat { u32 which; };
static struct xo_fat key = {1}, other = {2};
static u32 source, generation;
static struct { u32 source, generation; } opened[XO_PROGRAMS];
static u32 xo_disk_source(void) { return source; }
static u32 xo_usb_storage_generation(void) { return generation; }
static struct xo_fat *xo_disk_volume(u32 *problem) { *problem = 0; return generation ? &key : 0; }
static struct xo_fat *xo_disk_current(u32 *problem) { *problem = 0; return source == XO_DISK_KEY ? xo_disk_volume(problem) : &other; }
@KERNEL@
static u32 which(u32 program) {
    u32 problem = 7;
    struct xo_fat *fs = program_files(program, &problem);
    return fs ? fs->which : 0;
}
int main(void) {
    generation = 5;
    opened[0].source = XO_DISK_KEY;  opened[0].generation = 5;
    opened[1].source = XO_DISK_DISC; opened[1].generation = 5;
    source = XO_DISK_KEY;  printf("%u %u ", which(0), which(1));
    source = XO_DISK_DISC; printf("%u %u ", which(0), which(1));
    source = XO_DISK_HDD;  printf("%u %u ", which(0), which(1));
    generation = 6;        printf("%u %u ", which(0), which(1));
    source = XO_DISK_DISC; printf("%u %u ", which(0), which(1));
    printf("%u\n", which(XO_PROGRAMS));
    return 0;
}
"""


@unittest.skipUnless(os.name == "nt", "a Windows program")
class ProgramFilesTests(unittest.TestCase):
    def test_the_key_s_program_reads_the_key_whatever_the_browser_shows(self):
        kernel = function("static u32 files_here(u32 program) {") + NL + function(
            "static struct xo_fat *program_files(u32 program, u32 *problem) {")
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source, program = out / "v1821.c", out / "v1821.exe"
        source.write_text(SOURCE.replace("@KERNEL@", kernel), encoding="utf-8", newline=NL)
        made = subprocess.run([find_zig(), "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Werror",
                               str(source), "-o", str(program)], capture_output=True, text=True)
        self.assertEqual(made.returncode, 0, made.stderr[-3000:])
        said = subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout.split()
        # Browser on the key: the key's program reads the key, the disc's reads nothing.
        self.assertEqual(said[0:2], ["1", "0"])
        # Browser on the disc (a CD opened, a PlayStation disc in the drive): the key's still reads the key.
        self.assertEqual(said[2:4], ["1", "2"])
        # Browser on the hard disk (a CD being copied there): the same.
        self.assertEqual(said[4:6], ["1", "0"])
        # The key plugged in again: its folder number would mean something else there; nothing.
        self.assertEqual(said[6:8], ["0", "0"])
        self.assertEqual(said[8:10], ["0", "2"])
        self.assertEqual(said[10], "0")                                  # No such program.


class FormTests(unittest.TestCase):
    def test_both_readers_of_a_program_s_files_use_it(self):
        for name in ("static u32 api_file_read(", "static u32 api_image_load("):
            body = function(name)
            self.assertIn("struct xo_fat *fs = program_files(serving, &problem);", body)
            self.assertIn("opened[serving].directory, name, &file)", body)
            self.assertNotIn("xo_disk_current", body)

    def test_the_version(self):
        version = (ROOT / "include/version.h").read_text(encoding="utf-8")
        self.assertIn('#define XO_VERSION "V1.82.1"', version)


if __name__ == "__main__":
    unittest.main()
