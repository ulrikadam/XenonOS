"""Row 1 of the processor's table, step 2 (M74, docs/EXCEPTIONS.md): the
sixteen lines of the bridge, read and shown, nothing written.

bridge_page of kernel/main.c, taken as it stands, is run on the PC with a
stand-in that answers each register: it must read the sixteen registers,
each once and nothing else, write none (the stand-in has no write at all:
calling one would not link), and show and log each line.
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
#define XO_NETLOG_WIDTH 100u
#define XO_TITLE 1u
#define XO_GREEN 2u
#define XO_WHITE 3u
#define XO_GREY 4u
@HELPERS@
static char screen[4096];
static u32 at, lines, reads[64], read_count, wrong;
static void add(const char *t) { while (*t && at < sizeof(screen) - 1u) screen[at++] = *t++; }
static void xo_console_home(void) {}
static void xo_console_color(u32 c) { (void)c; }
static void xo_console_puts(const char *t) { add(t); }
static void xo_console_putc(char c) { char t[2] = {c, 0}; add(t); }
static void xo_console_dec(u32 v) { char t[16]; sprintf(t, "%u", v); add(t); }
static void console_hex(u32 v, u32 d) { char t[16]; sprintf(t, "%0*X", (int)d, v); add(t); }
static void xo_console_clear_below(void) {}
static void xo_netlog_line(const char *line) { if (strlen(line) >= XO_NETLOG_WIDTH) ++wrong; ++lines; printf("J %s\n", line); }
static u32 answer[16] = {0x0080019d, 0, 0, 0x00800185, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x12345678};
static u32 xo_mmio_read32le(u32 address) {
    if (read_count < 64u) reads[read_count] = address;
    ++read_count;
    if (address < 0xea000010u || address > 0xea00004cu || (address & 3u)) { ++wrong; return 0; }
    return answer[(address - 0xea000010u) / 4u];
}
@FUNCTION@
static void clock_lines(void) { add("HORLOGE\nNUMERO INATTENDU\n"); }
static void bridge_orient_lines(void) { add("ORIENTATION\n"); }
static void hdd_lines(void) { add("DISQUE DUR\n"); }
int main(void) {
    bridge_page();
    for (u32 i = 0; i < 16u; ++i) if (reads[i] != 0xea000010u + 4u * i) ++wrong;
    printf("R %u %u %u\n", read_count, wrong, lines);
    printf("%s", screen);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build():
    start = MAIN.index("#define ROOM(out)")
    helpers = MAIN[start:MAIN.index(NL, MAIN.index("#define log_number(", start)) + 1]
    for helper in ("static u32 put_in(char *out, u32 room, u32 n, const char *text) {",
                   "static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {",
                   "static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) {",
                   "static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail) {"):
        helpers += function(MAIN, helper) + NL
    start = MAIN.index("/* Row 1 of the processor's table, step 2")
    block = MAIN[start:MAIN.index(NL + "}" + NL, MAIN.index("static void bridge_page(void) {")) + 3]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / "bridge.c", out / "bridge.exe"
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@FUNCTION@", block), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-O1", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


@unittest.skipUnless(os.name == "nt", "a Windows program")
class BridgeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        result = subprocess.run([str(build())], capture_output=True, text=True, timeout=60)
        assert not result.returncode, result.stdout
        cls.out = result.stdout.split(NL)

    def test_sixteen_reads_each_once_and_nothing_else(self):
        reads, wrong, lines = map(int, [l for l in self.out if l.startswith("R ")][0].split()[1:])
        self.assertEqual((reads, wrong), (16, 0))
        self.assertEqual(lines, 18)                     # The announce, sixteen lines, the count.

    def test_each_line_is_shown_with_its_device(self):
        page = [l for l in self.out if l.startswith("LIGNE")]
        self.assertEqual(len(page), 16)
        self.assertEqual(page[0], "LIGNE  0  HORLOGE           0080019D  NUMERO 74")
        self.assertEqual(page[3], "LIGNE  3  ALIMENTATION      00800185  NUMERO 14")
        self.assertEqual(page[10], "LIGNE 10  RESEAU            00000000")
        self.assertEqual(page[15], "LIGNE 15  -                 12345678  NUMERO E0")
        self.assertTrue(all(len(l) < 64 for l in page))
        journal = [l for l in self.out if l.startswith("J ")]
        screen = [l for l in self.out if not l.startswith(("J ", "R "))]
        self.assertLessEqual(len([l for l in screen if l]), 22, screen)    # 23 and the title went off (M81).
        self.assertTrue(all(len(l) < 64 for l in screen), screen)
        self.assertIn("J PONT : LIGNE 0 VALEUR 0080019D (HORLOGE)", journal)
        self.assertEqual(journal[-1], "J PONT : LIGNES NON NULLES 3")


class FormTests(unittest.TestCase):
    def test_read_only_by_its_button(self):
        page = function(MAIN, "static void bridge_page(void) {")
        self.assertNotIn("write", page)
        self.assertEqual(page.count("xo_mmio_read32le("), 1)
        self.assertEqual(MAIN.count("bridge_page();"), 5)          # Its button, after the trials of M75, M80, M81, M82.
        loop = MAIN[MAIN.index("    u32 guide_before = 1;" + NL + "    for (;;) {"):]
        self.assertIn("} else if (action == XO_ACTION_CLOCK) {" + NL + "            smcserve_stop(SMCSERVE_TRIAL);" + NL
                      + "            clock_trial();" + NL
                      + "            bridge_page();", loop)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_RB) {\n            menu.screen = XO_MENU_BRIDGE;", menu)


if __name__ == "__main__":
    unittest.main()
