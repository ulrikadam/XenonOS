"""The next devices, step 1 (M80, docs/EXCEPTIONS.md): one line of the bridge,
the hard disk's, oriented to thread 0 Linux's way, then given back.

bridge_orient and bridge_orient_lines of kernel/main.c are run on the PC
against a model of the bridge's sixteen lines, set as M74 read them on the
console. The model takes two kinds of register: one that keeps what is
written (mode 1), and one whose bits 0x01400000 say what the device is
doing whatever is written (mode 0, what M75 suggested for the clock's
line). Either way, exactly two writes must reach the hard disk's line and
nothing else: Linux's value, then the value the line held. What the real
bridge keeps of a write, only the console can say.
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
#include <string.h>
typedef unsigned int u32;
typedef unsigned char u8;
#define XO_NETLOG_WIDTH 100u
#define XO_TIMEBASE_HZ 49875000u
#define BRIDGE_LINES 0xea000010u
enum { XO_WHITE, XO_TITLE, XO_GREEN, XO_RED, XO_AMBER, XO_GREY };
@HELPERS@
static char screen[1024];
static u32 at, lines, wrong, mode, writes, write_value[8], now, steps;
static void add(const char *t) { while (*t && at < sizeof(screen) - 1u) screen[at++] = *t++; }
static void xo_console_color(u32 c) { (void)c; }
static void xo_console_puts(const char *t) { add(t); }
static void xo_console_putc(char c) { char t[2] = {c, 0}; add(t); }
static void console_hex(u32 v, u32 d) { char t[16]; sprintf(t, "%0*X", (int)d, v); add(t); }
static void xo_netlog_line(const char *line) { if (strlen(line) >= XO_NETLOG_WIDTH) ++wrong; ++lines; printf("J %s\n", line); }
static void step(void) { ++steps; }
static void xo_delay_ms(u32 ms) { (void)ms; }
static u32 timebase_low(void) { return now += 1000u; }
/* The sixteen lines as M74 read them. */
static u32 line[16] = {0x01C0019Du, 0x01C00489u, 0x01C00488u, 0x01C00185u, 0x0080048Bu, 0x01C0048Cu, 0x0080048Du,
                       0x01C0048Eu, 0, 0, 0x01C00493u, 0x00801090u, 0x01C01091u, 0x00800486u, 0, 0};
static u32 original[16];
#define STATUS 0x01400000u                              /* mode 0: what the device does, not what is written. */
static u32 xo_mmio_read32le(u32 address) {
    if (address != 0xea000018u) { ++wrong; return 0; }  /* The hard disk's line only. */
    return mode == 0u ? (line[2] & ~STATUS) | STATUS : line[2];
}
static void xo_mmio_write32le(u32 address, u32 value) {
    if (address != 0xea000018u) { ++wrong; return; }
    if (writes < 8u) write_value[writes] = value;
    ++writes;
    line[2] = value;
}
static void xo_mmio_write32be(u32 address, u32 value) { (void)address; (void)value; ++wrong; }
static void xo_mmio_write64be(u32 address, u32 high, u32 low) { (void)address; (void)high; (void)low; ++wrong; }
@BLOCK@
int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    memcpy(original, line, sizeof line);
    bridge_orient_lines();                              /* Before: not tried. */
    bridge_orient();
    bridge_orient_lines();
    u32 others = 0;
    for (u32 i = 0; i < 16u; ++i) if (i != 2u && line[i] != original[i]) ++others;
    printf("R %u %u %x %x %x %x %x %u %u %x %x %u\n", wrong, writes, write_value[0], write_value[1], orient.before,
           orient.read, orient.restored, orient.back, others, line[2], original[2], steps);
    printf("%s", screen);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="orient", change=None):
    main = MAIN
    if change:
        assert main.count(change[0]) == 1, change[0]
        main = main.replace(*change)
    start = main.index("#define ROOM(out)")
    helpers = main[start:main.index(NL, main.index("#define log_number(", start)) + 1]
    for helper in ("static u32 put_in(char *out, u32 room, u32 n, const char *text) {",
                   "static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {",
                   "static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) {",
                   "static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail) {"):
        helpers += function(main, helper) + NL
    start = main.index("/* The next devices, step 1: the bridge (M80")
    block = main[start:main.index("/* The next devices, step 2", start)]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@BLOCK@", block), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-O1", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


KEYS = "wrong writes first second before read restored back others line2 original2 steps".split()
HEX = ("first", "second", "before", "read", "restored", "line2", "original2")


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=60)
    assert not result.returncode, result.stdout
    out = result.stdout.split(NL)
    words = [l for l in out if l.startswith("R ")][0].split()[1:]
    return {k: int(w, 16) if k in HEX else int(w) for k, w in zip(KEYS, words)}, out


def given_back(r):
    return ((r["wrong"], r["writes"], r["first"], r["others"], r["back"]) == (0, 2, 0x00800188, 0, 1)
            and r["second"] == r["before"] and r["line2"] == r["original2"])


FAULTS = [
    ("not given back", "    xo_mmio_write32le(at, orient.before);      /* Given back what it held. */\n", ""),
    ("disconnected instead", "    xo_mmio_write32le(at, orient.before);      /* Given back what it held. */\n",
     "    xo_mmio_write32le(at, 0);\n"),
    ("another line", "#define BRIDGE_HDD_LINE 2u", "#define BRIDGE_HDD_LINE 3u"),
    ("another number", "#define BRIDGE_HDD_NUMBER 0x20u", "#define BRIDGE_HDD_NUMBER 0x24u"),
    ("another thread", "#define BRIDGE_TO_THREAD_0 0x00800180u", "#define BRIDGE_TO_THREAD_0 0x00800480u"),
]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class OrientTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_linux_value_then_its_own_back(self):
        for mode in (0, 1):
            r, out = play(self.program, mode)
            self.assertTrue(given_back(r), (mode, r))
            self.assertEqual(r["before"], 0x01C00488, r)
            self.assertEqual(r["read"], 0x01C00188 if mode == 0 else 0x00800188, r)
            self.assertGreaterEqual(r["steps"], 300)                 # The journal leaves first.

    def test_what_the_page_and_the_journal_say(self):
        r, out = play(self.program, 0)
        self.assertIn("ORIENTATION (Y) : PAS ESSAYEE", out)
        self.assertIn("ORIENTATION (Y) : AVANT 01C00488 RELUE 01C00188 REMISE 01C00488", out)
        self.assertTrue(all(len(l) < 64 for l in out if l.startswith("ORIENTATION")))
        self.assertIn("J PONT : LIGNE 2 AVANT 01C00488, ECRITE 00800188, RELUE 01C00188, 100 MS APRES 01C00188", out)
        self.assertIn("J PONT : LIGNE 2 REMISE 01C00488 : COMME AVANT", out)

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in FAULTS:
            program = build("orient_fault", change)
            self.assertFalse(all(given_back(play(program, mode)[0]) for mode in (0, 1)), name)


class FormTests(unittest.TestCase):
    def test_only_by_its_button_after_the_service_stops(self):
        self.assertEqual(MAIN.count("bridge_orient();"), 1)
        self.assertIn("} else if (action == XO_ACTION_BRIDGE_ORIENT) {" + NL
                      + "            smcserve_stop(SMCSERVE_TRIAL);      /* Thread 0 holds everything back meanwhile. */" + NL
                      + "            bridge_orient();", MAIN)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_Y) return XO_ACTION_BRIDGE_ORIENT;", menu)

    def test_two_writes_and_no_disk_command(self):
        trial = function(MAIN, "static void bridge_orient(void) {")
        self.assertEqual(trial.count("xo_mmio_write32le("), 2)
        for word in ("xo_hdd_", "64be", "32be", "IRQ_"):
            self.assertNotIn(word, trial)


if __name__ == "__main__":
    unittest.main()
