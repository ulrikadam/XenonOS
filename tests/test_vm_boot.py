"""Translation on for thread 0 at power-on (row 4 of the processor's table,
M70): vm_boot in kernel/main.c, taken as it stands and run on the PC.

It must do what the two buttons of the protection page do, once: the trial
of step 1, then step 2 only if the trial went well; and nothing at all
with a program open, with thread 0 set to sleep, or with translation
already on. What the trial and the switch do to the processor is not run
here (tests/test_vm.py and the console's trials cover them).
"""
import os
import subprocess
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
static u32 open_programs, sleep_level, vm_running, good, trials, switches, lines;
static u32 programs_open(void) { return open_programs; }
static void vm_trial(void) { ++trials; }
static u32 vm_good(void) { return trials && good; }
static void vm_switch(void) { if (!vm_good()) exit(5); ++switches; vm_running = 1; }
static void xo_netlog_line(const char *line) { (void)line; ++lines; }
@FUNCTION@
/* open sleep running good -> trials switches done lines, after two calls of the menu's loop */
int main(int argc, char **argv) {
    if (argc != 5) return 8;
    open_programs = (u32)atoi(argv[1]);
    sleep_level = (u32)atoi(argv[2]);
    vm_running = (u32)atoi(argv[3]);
    good = (u32)atoi(argv[4]);
    vm_boot();
    if (!vm_boot_done) return 6;
    printf("%u %u %u", trials, switches, lines);
    return 0;
}
"""


def build():
    start = MAIN.index("static u32 vm_boot_done;")
    function = MAIN[start:MAIN.index(NL + "}" + NL, MAIN.index("static void vm_boot(void) {")) + 3]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / "vm_boot.c", out / "vm_boot.exe"
    source.write_text(SOURCE.replace("@FUNCTION@", function), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-O1", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


@unittest.skipUnless(os.name == "nt", "a Windows program")
class VmBootTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def boot(self, open_programs=0, sleep=0, running=0, good=1):
        result = subprocess.run([str(self.program), str(open_programs), str(sleep), str(running), str(good)],
                                capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout)
        return tuple(map(int, result.stdout.split()))

    def test_the_trial_then_translation(self):
        self.assertEqual(self.boot()[:2], (1, 1))

    def test_a_trial_that_did_not_go_well_leaves_it_off(self):
        trials, switches, lines = self.boot(good=0)
        self.assertEqual((trials, switches), (1, 0))
        self.assertEqual(lines, 2)                          # What it does, and why it stays off.

    def test_nothing_with_a_program_open_or_thread_0_asleep_or_already_on(self):
        for case in ({"open_programs": 1}, {"sleep": 2}, {"running": 1}):
            self.assertEqual(self.boot(**case), (0, 0, 1), case)
        self.assertEqual(self.boot(sleep=1)[:2], (1, 1))      # Threads 1 to 5 asleep: thread 0 still translates.


class FormTests(unittest.TestCase):
    def test_once_from_the_menu_when_the_start_is_over(self):
        loop = MAIN[MAIN.index("    u32 guide_before = 1;" + NL + "    for (;;) {"):]
        loop = loop[:loop.index("vm_boot();") + 10]
        self.assertIn("if (!vm_boot_done && irq_tried && loop.fast_auto_done && (loop.wifi_auto_done || boot_screen_on) && !action", loop)   # V1.56.0: under the logo, without the Wi-Fi.
        self.assertEqual(MAIN.count("vm_boot();"), 1)
        # The switch itself still refuses a thread 0 that sleeps, and checks a device after.
        switch = MAIN[MAIN.index("static void vm_switch(void) {"):MAIN.index("static u32 vm_boot_done;")]
        self.assertIn("if (!vm_good() || sleep_level == 2u) {", switch)
        self.assertIn("xo_gpu_screen(&after);", switch)


if __name__ == "__main__":
    unittest.main()
