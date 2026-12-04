"""The next devices, step 2 (M81, docs/EXCEPTIONS.md): the hard disk looked at,
read only for the disk.

hdd_look and hdd_look_lines of kernel/main.c run on the PC against a model:
the bridge's line of the hard disk, which keeps exactly what is written (as
M80 showed on the console), and a disk whose identification either raises
its interrupt (the line's "a request waits" bits come back) or does not (as
libxenon's control value 2 should make it), or which is absent. Checked:
the control register is only read, at the two addresses and nowhere else;
one identification and nothing else is asked of the disk; the line gets
two writes only, Linux's value then its own value back; and the conclusion
"the disk asked" follows what the disk did. What the real disk does as
XeLL leaves it, only the console can say.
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
enum { XO_HDD_OK, XO_HDD_ABSENT, XO_HDD_TIMEOUT, XO_HDD_REFUSED, XO_HDD_UNSUPPORTED };
@HELPERS@
static char screen[1024];
static u32 at, lines, wrong, mode, writes, write_value[8], now, probes, line2 = 0x01C00488u;
static void add(const char *t) { while (*t && at < sizeof(screen) - 1u) screen[at++] = *t++; }
static void xo_console_color(u32 c) { (void)c; }
static void xo_console_puts(const char *t) { add(t); }
static void xo_console_putc(char c) { char t[2] = {c, 0}; add(t); }
static void console_hex(u32 v, u32 d) { char t[16]; sprintf(t, "%0*X", (int)d, v); add(t); }
static void xo_netlog_line(const char *line) { if (strlen(line) >= XO_NETLOG_WIDTH) ++wrong; ++lines; printf("J %s\n", line); }
static void step(void) {}
static void xo_delay_ms(u32 ms) { (void)ms; }
static u32 timebase_low(void) { return now += 1000u; }
static u32 xo_mmio_read8(u32 address) {
    if (address == 0xea00130au) return 0x50u;           /* The alternate status: ready, no request. */
    if (address == 0xea001320u) return mode == 1u ? 0x00u : 0x02u;
    ++wrong;
    return 0;
}
static void xo_mmio_write8(u32 address, u32 value) { (void)address; (void)value; ++wrong; }   /* Never. */
static u32 xo_mmio_read32le(u32 address) {
    if (address != 0xea000018u) { ++wrong; return 0; }
    return line2;
}
static void xo_mmio_write32le(u32 address, u32 value) {
    if (address != 0xea000018u) { ++wrong; return; }
    if (writes < 8u) write_value[writes] = value;
    ++writes;
    line2 = value;                                      /* Kept exactly (M80). */
}
static void xo_mmio_write32be(u32 address, u32 value) { (void)address; (void)value; ++wrong; }
static void xo_mmio_write64be(u32 address, u32 high, u32 low) { (void)address; (void)high; (void)low; ++wrong; }
/* mode 0: the interrupt cut (libxenon's 2); mode 1: raised; mode 2: no disk. */
static u32 xo_hdd_probe(void) {
    ++probes;
    if (mode == 2u) return XO_HDD_ABSENT;
    if (mode == 1u) line2 |= 0x01400000u;
    return XO_HDD_OK;
}
@BLOCK@
int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    hdd_look_lines();
    hdd_look();
    hdd_look_lines();
    printf("R %u %u %x %x %u %u %u %u %x %x %x\n", wrong, writes, write_value[0], write_value[1], probes, hddlook.asked,
           hddlook.back, hddlook.outcome, hddlook.line_before, hddlook.line_cleared, line2);
    printf("%s", screen);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="hddlook", change=None):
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
    block = main[start:main.index("/* The next devices, step 3", start)]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@BLOCK@", block), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-O1", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


KEYS = "wrong writes first second probes asked back outcome before cleared line2".split()
HEX = ("first", "second", "before", "cleared", "line2")


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=60)
    assert not result.returncode, result.stdout
    out = result.stdout.split(NL)
    words = [l for l in out if l.startswith("R ")][0].split()[1:]
    return {k: int(w, 16) if k in HEX else int(w) for k, w in zip(KEYS, words)}, out


def right(r, mode):
    return ((r["wrong"], r["writes"], r["first"], r["second"], r["probes"], r["back"], r["line2"], r["cleared"])
            == (0, 2, 0x00800188, 0x01C00488, 1, 1, 0x01C00488, 0x00800188)
            and r["asked"] == (mode == 1) and r["outcome"] == (1 if mode == 2 else 0))


FAULTS = [
    ("the old request not cleared first",
     "    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0 | (BRIDGE_HDD_NUMBER / 4u));     /* Its old request cleared (M80). */\n", ""),
    ("not given back", "    xo_mmio_write32le(at, hddlook.line_before);     /* Given back what it held. */\n", ""),
    ("disconnected instead", "    xo_mmio_write32le(at, hddlook.line_before);     /* Given back what it held. */\n",
     "    xo_mmio_write32le(at, 0);\n"),
    ("another register read", "#define HDD_CONTROL_LINUX 0xea00130au", "#define HDD_CONTROL_LINUX 0xea00130bu"),
    ("the line read before the identification", "    hddlook.outcome = xo_hdd_probe();           /* Who are you: the command the kernel already has. */\n"
     "    hddlook.line_after = xo_mmio_read32le(at);\n",
     "    hddlook.line_after = xo_mmio_read32le(at);\n"
     "    hddlook.outcome = xo_hdd_probe();           /* Who are you: the command the kernel already has. */\n"),
]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class LookTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_cut_raised_or_absent(self):
        for mode in (0, 1, 2):
            r, _ = play(self.program, mode)
            self.assertTrue(right(r, mode), (mode, r))

    def test_what_the_page_and_the_journal_say(self):
        r, out = play(self.program, 1)
        self.assertIn("DISQUE DUR (LB) : PAS REGARDE", out)
        self.assertIn("DISQUE DUR (LB) : 130A 50  1320 00  A DEMANDE : OUI", out)
        self.assertTrue(all(len(l) < 64 for l in out if l.startswith("DISQUE DUR (LB)")))
        self.assertIn("J DISQUE DUR : CONTROLE 130A 50 PUIS 50, 1320 00 PUIS 00, IDENTIFICATION 0", out)
        self.assertIn("J DISQUE DUR : LIGNE 2 AVANT 01C00488, VIDEE 00800188, APRES 01C00188 : LE DISQUE A DEMANDE", out)
        self.assertIn("J DISQUE DUR : LIGNE 2 REMISE 01C00488 : COMME AVANT", out)
        r, out = play(self.program, 0)
        self.assertIn("DISQUE DUR (LB) : 130A 50  1320 02  A DEMANDE : NON", out)

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in FAULTS:
            program = build("hddlook_fault", change)
            self.assertFalse(all(right(play(program, mode)[0], mode) for mode in (0, 1, 2)), name)


class FormTests(unittest.TestCase):
    def test_read_only_for_the_disk(self):
        trial = function(MAIN, "static void hdd_look(void) {")
        for word in ("write8", "xo_hdd_read", "IRQ_", "64be", "32be"):
            self.assertNotIn(word, trial)
        self.assertEqual(trial.count("xo_hdd_probe()"), 1)
        self.assertEqual(trial.count("xo_mmio_write32le("), 2)
        self.assertEqual(trial.count("xo_mmio_read8("), 4)
        hdd = (ROOT / "kernel/hdd.c").read_text(encoding="utf-8")
        self.assertNotIn("0xea00130a", hdd.lower())                  # The driver itself is unchanged.

    def test_only_by_its_button_after_the_service_stops(self):
        self.assertEqual(MAIN.count("hdd_look();"), 1)
        self.assertIn("} else if (action == XO_ACTION_HDD_LOOK) {" + NL
                      + "            smcserve_stop(SMCSERVE_TRIAL);      /* Thread 0 holds everything back meanwhile. */" + NL
                      + "            hdd_look();", MAIN)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_LB) return XO_ACTION_HDD_LOOK;", menu)


if __name__ == "__main__":
    unittest.main()
