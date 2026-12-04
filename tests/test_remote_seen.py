"""The numbered commands from the PC (M83): a number is carried out once.

On the console with M82, two copies sent again by the PC were still waiting
while the console was busy; they came after a newer command and, the kernel
keeping only the last number, were carried out a second time: two presses
too many. remote_seen of kernel/main.c is run on the PC against that very
order, and others.
"""
import os
import subprocess
import sys
import unittest
from pathlib import Path

from native_video import find_zig

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)

SOURCE = r"""
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32;
@BLOCK@
int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) printf("%u", remote_seen((u32)strtoul(argv[i], 0, 10)));
    printf("\n");
    return 0;
}
"""


def build(name="remote_seen", change=None):
    main = MAIN
    if change:
        assert main.count(change[0]) == 1, change[0]
        main = main.replace(*change)
    start = main.index("#define REMOTE_KEPT")
    block = main[start:main.index(NL + "}" + NL, main.index("static u32 remote_seen(u32 id) {")) + 3]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@BLOCK@", block), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-O1", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


def seen(program, *ids):
    result = subprocess.run([str(program)] + [str(i) for i in ids], capture_output=True, text=True, timeout=60)
    assert not result.returncode
    return result.stdout.strip()


@unittest.skipUnless(os.name == "nt", "a Windows program")
class RemoteSeenTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_the_order_seen_with_m82(self):
        # A, then B, then the late copies of A and B: only the first two are carried out.
        self.assertEqual(seen(self.program, 6470417, 90630597, 6470417, 6470417, 90630597, 51057507, 51057507), "0011101")

    def test_sixteen_numbers_are_kept(self):
        ids = list(range(1001, 1017))
        self.assertEqual(seen(self.program, *(ids + [1001])), "0" * 16 + "1")
        self.assertEqual(seen(self.program, *(ids + [2000, 1001])), "0" * 17 + "0")    # The seventeenth back: forgotten.

    def test_one_number_kept_is_not_enough(self):
        program = build("remote_seen_fault", ("#define REMOTE_KEPT 16u", "#define REMOTE_KEPT 1u"))
        self.assertNotEqual(seen(program, 6470417, 90630597, 6470417), "001")


class FormTests(unittest.TestCase):
    def test_every_numbered_command_goes_through_it(self):
        self.assertIn("u32 repeated = remote_seen(command.id);", MAIN)
        self.assertNotIn("remote_last_id", MAIN)

    def test_the_pc_sends_copies_later_and_later(self):
        sys.path.insert(0, str(ROOT / "scripts"))
        import netlog
        waits = netlog.ATTEMPT_WAITS
        self.assertEqual(list(waits), sorted(waits))
        self.assertGreater(waits[-1], waits[0])
        self.assertLessEqual(len(waits), 6)
        essai = (ROOT / "scripts/essai.py").read_text(encoding="utf-8")
        self.assertIn("for wait in netlog.ATTEMPT_WAITS:", essai)


if __name__ == "__main__":
    unittest.main()
