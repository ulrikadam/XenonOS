"""What M64 added to find out why a task without end was not stopped on the
console (docs/VALIDATION.md), and the faults found while looking.

The measures themselves only mean something on the console. Here: their
counters, the way they are told apart from what decides, the functions that
build text in an array (kernel/main.c's own, compiled for the PC), and the
height of the copies page (the page's own code, compiled for the PC too).
"""
import ctypes
import os
import re
import subprocess
import unittest
from pathlib import Path

from native_video import find_zig, load_renderer

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)


def function(name):
    """A whole function of kernel/main.c."""
    start = re.search(r"^static [a-z0-9]+ \*?%s\([^;]*?\) \{$" % re.escape(name), MAIN, re.M).start()
    return MAIN[start:MAIN.index(NL + "}" + NL, start) + 3]


def macros():
    start = MAIN.index("#define ROOM(out)")
    return MAIN[start:MAIN.index(NL, MAIN.index("#define log_number(")) + 1]


def run_c(name, source, *files):
    """Builds a small program and returns what it printed; it must end with 0."""
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    path, program = out / (name + ".c"), out / (name + ".exe")
    path.write_text(source, encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O1", "-w", "-I", str(ROOT / "include"), str(path),
                            *[str(ROOT / f) for f in files], "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    result = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
    assert not result.returncode, result.stdout
    return result.stdout


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CounterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def seen(self, thread):
        return (self.lib.xo_irq_user_ticks(thread), self.lib.xo_irq_user_left(thread), self.lib.xo_irq_user_at(thread))

    def test_each_thread_has_its_own_counts(self):
        lib = self.lib
        for thread in range(9): lib.xo_irq_user_reset(thread)
        for _ in range(5): lib.xo_irq_user(4, 0x30401490, 0)
        lib.xo_irq_user(4, 0x30401494, 1)
        lib.xo_irq_user(2, 0x30400010, 0)
        self.assertEqual([self.seen(t) for t in (2, 3, 4, 5)],
                         [(1, 0, 0x30400010), (0, 0, 0), (6, 1, 0x30401494), (0, 0, 0)])
        self.assertEqual(self.seen(8), (0, 0, 0))                   # No such thread.
        # The counts of all the interrupts, which other code relies on, are not these.
        before = lib.xo_irq_ticks(4)
        lib.xo_irq_user(4, 1, 0)
        self.assertEqual(lib.xo_irq_ticks(4), before)
        lib.xo_irq_user_reset(2)
        self.assertEqual(self.seen(2), (0, 0, 0))
        self.assertEqual(self.seen(4)[:2], (7, 1))                  # Another program's: they go on.
        lib.xo_irq_user_reset(4)
        self.assertEqual([self.seen(t) for t in range(8)], [(0, 0, 0)] * 8)


@unittest.skipUnless(os.name == "nt", "a Windows program")
class TextTests(unittest.TestCase):
    """The functions that build text in an array: kernel/main.c's own."""

    def test_nothing_is_ever_written_past_the_end(self):
        source = "#include <stdio.h>\n#include <string.h>\n#include <stdlib.h>\ntypedef unsigned int u32;\n" + macros() + "".join(
            function(name) for name in ("put_in", "put_dec_in", "put_hex_in", "log_number_in")) + r'''
#define CHECK(x) do { if (!(x)) { printf("line %d: %s, room %u, n %u\n", __LINE__, #x, room, n); exit(1); } } while (0)
static char area[256];
static char *fresh(void) { memset(area, 0x55, sizeof(area)); return area + 64; }
static void guards(u32 room, u32 n) {
    for (u32 i = 0; i < 64; ++i) CHECK(area[i] == 0x55);
    for (u32 i = 64 + room; i < sizeof(area); ++i) CHECK(area[i] == 0x55);
}
int main(void) {
    static const u32 values[] = {0, 7, 10, 4294967295u, 0x80000000u};
    char wanted[300], digits[16];
    for (u32 room = 1; room <= 120; ++room) {
        for (u32 n = 0; n < room + 4u; ++n) {
            for (u32 kind = 0; kind < 3; ++kind) {
                for (u32 v = 0; v < 5; ++v) {
                    char *out = fresh();
                    u32 start = n < room ? n : room - 1u, end;
                    memset(out, 'a', start);
                    memset(wanted, 'a', start);
                    if (kind == 0) sprintf(digits, "%.*s", (int)(v * 3), "ABCDEFGHIJKLMNO");
                    else if (kind == 1) sprintf(digits, "%u", values[v]);
                    else sprintf(digits, "%0*X", 8, values[v]);
                    strcpy(wanted + start, digits);
                    wanted[room - 1] = 0;                   /* What does not fit is left out. */
                    end = kind == 0 ? put_in(out, room, n, digits) : kind == 1 ? put_dec_in(out, room, n, values[v])
                                                                               : put_hex_in(out, room, n, values[v], 8);
                    CHECK(!strcmp(out, wanted) && end == strlen(wanted));
                    guards(room, n);
                }
            }
        }
        u32 n = 0;
        char *out = fresh();
        log_number_in(out, room, "LABEL ", 1234567890u, " AND A TAIL THAT IS A GOOD DEAL LONGER THAN THAT");
        sprintf(wanted, "LABEL 1234567890 AND A TAIL THAT IS A GOOD DEAL LONGER THAN THAT");
        wanted[room - 1] = 0;
        CHECK(!strcmp(out, wanted));
        guards(room, n);
    }
    /* Through the macros, the size is the array's; the line of a fault, as M58 to M63 wrote it, is cut. */
    struct { char line[100]; char after[4]; } s;
    u32 room = 100, n = 0;
    memset(&s, 0x55, sizeof(s));
    n = put(s.line, 0, "PROGRAMME : ARRETE POUR UNE FAUTE, VECTEUR ");
    n = put_hex(s.line, n, 0x300, 4);
    n = put(s.line, n, " INSTRUCTION ");
    n = put_hex(s.line, n, 0x304012e4, 8);
    n = put(s.line, n, " ADRESSE ");
    n = put_hex(s.line, n, 0x00100000, 8);
    n = put(s.line, n, " DSISR ");
    n = put_hex(s.line, n, 0x42000000, 8);
    n = put(s.line, n, " ETAT ");
    n = put_hex(s.line, n, 0x0204f030, 8);
    CHECK(n == 99 && strlen(s.line) == 99 && s.after[0] == 0x55 && s.after[3] == 0x55);
    CHECK(strstr(s.line, " ADRESSE 00100000 DSISR ") != 0);
    n = put_hex(s.line, 0, 0xabcd, 12);                     /* Eight digits at most. */
    CHECK(n == 8 && !strcmp(s.line, "0000ABCD"));
    n = put_dec(s.line, 3, 45);
    CHECK(n == 5 && s.line[3] == '4' && !s.line[5]);
    log_number(s.line, "A ", 5, " B");
    CHECK(!strcmp(s.line, "A 5 B"));
    printf("GOOD");
    return 0;
}
'''
        self.assertEqual(run_c("text_functions", source), "GOOD")

    def test_a_pointer_in_place_of_an_array_does_not_compile(self):
        head = "typedef unsigned int u32;\n" + macros() + "".join(
            function(name) for name in ("put_in", "put_dec_in", "put_hex_in", "log_number_in"))
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        for kind, good in (("char line[40]", True), ("char *line", False)):
            for call in ('put(line, 0, "A")', "put_hex(line, 0, 1, 8)", "put_dec(line, 0, 1)", 'log_number(line, "A", 1, "")'):
                body = "    %s;\n    %s;\n" % (kind + (" = 0" if not good else ""), call)
                path = out / "text_pointer.c"
                path.write_text(head + "void use(void) {\n" + body + "}\n", encoding="utf-8", newline=NL)
                result = subprocess.run([find_zig(), "clang", "-std=c11", "-fsyntax-only", "-w", str(path)],
                                        capture_output=True, text=True)
                self.assertEqual(result.returncode == 0, good, (kind, call, result.stderr))
                if not good: self.assertIn("an array, not a pointer", result.stderr)

    def test_the_two_lines_of_a_fault_are_whole(self):
        start = MAIN.index('"PROGRAMME : ARRETE POUR UNE FAUTE, VECTEUR "')
        block = MAIN[start - 60:MAIN.index("xo_netlog_line(line);", MAIN.index('" ETAT "', start))]
        self.assertEqual(block.count("xo_netlog_line(line);"), 1)   # The first line; the second one ends the block.
        self.assertIn('put(line, 0, "PROGRAMME : FAUTE, ADRESSE ")', block)
        for part in block.split("xo_netlog_line(line);"):
            size = sum(len(t) for t in re.findall(r'put\(line, \w+, "([^"]*)"\)', part))
            size += sum(int(d) for d in re.findall(r"put_hex\(line, n, [^;]*?, (\d)\);", part))
            self.assertGreater(size, 50)
            self.assertLess(size, 80)


class FormTests(unittest.TestCase):
    def order(self, text, *parts):
        places = [text.index(part) for part in parts]
        self.assertEqual(places, sorted(places), parts)

    def test_the_measures_decide_nothing(self):
        """The timer's decisions read as they did in M63."""
        timer = MAIN[MAIN.index("void xo_interrupt(u32 vector, u32 *frame) {"):MAIN.index("static void vector_install(")]
        self.assertEqual(timer.count("xo_irq_user("), 1)
        without = re.sub(r"\n *(xo_irq_user\(|u32 stop = programs\[program_of\(thread\)\]\.stop;)[^\n]*", "", timer)
        self.assertRegex(without, r"xo_user_frames\[thread\]\[0\]\) \{\n"
                                  r" +/\* Problem state cannot come back masked[^/]*\*/\n"
                                  r" +if \(mask\) user_interrupt\(thread, frame, XO_USER_INTERRUPTED\);\n"
                                  r" +else if \(stop\) user_interrupt\(thread, frame, 0xffffffffu\);\n"
                                  r" +return;\n")
        for name in ("user_stage", "user_registers", "lost_why"):
            for use in re.finditer(r"\b%s\b[^;\n]*" % name, MAIN):
                line = MAIN[MAIN.rfind(NL, 0, use.start()) + 1:MAIN.index(NL, use.start())].strip()
                self.assertNotRegex(line, r"^(if|while|for|return|switch)\b.*\b%s\b.*[=!<>]=" % name)
        stages = re.findall(r"[^\n]*user_stage\[[^\n]*", MAIN)
        reads = [s.strip() for s in stages if "user_stage[" in s and not re.search(r"user_stage\[\w+\] = ", s)]
        self.assertEqual(reads, ["static volatile u32 user_stage[XO_VM_THREADS];", "s->stage = user_stage[thread];"])

    def test_each_thread_says_where_it_is_at_the_right_time(self):
        member = function("user_member")
        self.order(member, "user_ready(thread, program);", "user_stage[thread] = USER_INSIDE;", "xo_user_call(task.entry, task.stack)",
                   "user_stage[thread] = USER_OUT;", "xo_team_end(program, index, result, fault);",
                   "user_stage[thread] = USER_READY;", "user_unready(thread);")
        job = function("user_job")
        self.order(job, "user_ready(thread, program);", "user_stage[thread] = USER_INSIDE;", "xo_user_call(",
                   "user_stage[thread] = USER_OUT;", "programs[program].stop = 1;")
        ready = function("user_ready")
        self.order(ready, "xo_cpu_msr(0)", "xo_cpu_tscr(0)", "xo_cpu_dec_set(XO_IRQ_PERIOD);", "xo_vm_setup();",
                   "user_stage[thread] = USER_READY;")
        unready = function("user_unready")
        self.order(unready, "= USER_LEAVING;", "xo_vm_restore();", "= USER_GONE;")
        start = function("user_start")
        self.order(start, "if (xo_team_claimed(thread)) continue;", "xo_irq_user_reset(thread);",
                   "user_stage[thread] = USER_NONE;", "team_open(program, thread, tasks)")

    def test_the_measures_are_taken_before_anything_is_forgotten(self):
        run = function("program_ended")
        self.order(run, "u32 thread = team_close(program), code = 0;", "user_measures(program);", "user_end(program);",
                   "FIL PERDU ", "if (protected) user_lost_measures(program);")
        lost = function("user_lost_measures")
        self.order(lost, "user_take(thread, &first[thread]);", "xo_delay_ms(100);", "user_take(thread, &second);")

    def test_no_new_register_is_written(self):
        """M64 only adds reads of registers the kernel already read."""
        for name in ("user_ready", "user_take", "user_measures", "user_lost_measures"):
            calls = set(re.findall(r"\b(xo_(?:cpu|mmio)_\w+)\(", function(name)))
            self.assertLessEqual(calls, {"xo_cpu_msr", "xo_cpu_lpcr", "xo_cpu_hid6", "xo_cpu_tscr", "xo_cpu_dec_set",
                                         "xo_cpu_hdec_set", "xo_cpu_irq_off", "xo_mmio_write64be"}, name)
        self.assertEqual(function("user_ready").count("xo_mmio_write64be("), 1)     # The priority, as before.


@unittest.skipUnless(os.name == "nt", "a Windows program")
class CopiesPageTests(unittest.TestCase):
    def test_the_page_fits_the_screen_in_every_state(self):
        """23 rows of 64 columns, the last one left to the cursor: with M62
        and M63, its title scrolled off once the trial had been run."""
        start = MAIN.index("#define COPIES_WORDS")
        body = MAIN[start:MAIN.index("static void sleep_test(void) {" + NL + "    sleep_toggle", start)]
        source = "#include <stdio.h>\n#include <string.h>\n" + '#include "xenonos.h"\n#include "spread.h"\n#include "wide.h"\n' \
            '#include "zones.h"\n#include "ticker.h"\n#include "net.h"\n' + r'''
enum { XO_WHITE, XO_TITLE, XO_GREEN, XO_AMBER, XO_GREY };
static u32 rows, column, widest, wide_now;
void xo_console_puts(const char *t) {
    for (; *t; ++t) {
        if (*t == '\n') { ++rows; column = 0; } else if (++column > widest) widest = column;
    }
}
void xo_console_putc(char c) { char t[2] = {c, 0}; xo_console_puts(t); }
void xo_console_dec(u32 v) { char t[12]; sprintf(t, "%u", v); xo_console_puts(t); }
void xo_console_home(void) { rows = column = widest = 0; }
void xo_console_color(u32 c) { (void)c; }
void xo_console_clear_below(void) {}
void xo_menu_input(u32 b) { (void)b; }
void xo_netlog_line(const char *l) { (void)l; }
void xo_delay_ms(u32 ms) { (void)ms; }
static void publish(void) {}
static void step(void) {}
static u32 timebase_low(void) { return 0; }
void *xo_heap_take(u32 b, u32 o) { (void)b; (void)o; return 0; }
u32 xo_heap_give(const void *p) { (void)p; return 0; }
void xo_spread_limit(u32 h) { (void)h; }
u32 xo_spread_last(void) { return 5; }
void xo_spread_wide(u32 c, u32 f) { wide_now = c | f << 1; }
u32 xo_spread_wide_now(void) { return wide_now; }
u32 xo_spread_vector_now(void) { return 0; }
void xo_spread_fill(volatile u32 *t, u32 w, u32 v) { (void)t; (void)w; (void)v; }
void xo_spread_copy(volatile u32 *t, const u32 *f, u32 w) { (void)t; (void)f; (void)w; }
void xo_words_fill(volatile u32 *t, u32 w, u32 v, u32 x) { (void)t; (void)w; (void)v; (void)x; }
u32 xo_words_not(const volatile u32 *a, u32 w, u32 v) { (void)a; (void)w; (void)v; return 0; }
u32 xo_wide_check(volatile u32 *w, u32 way) { (void)w; (void)way; return 0; }
u32 xo_wide_better(const u32 *a, const u32 *b, u32 c) { (void)a; (void)b; (void)c; return 1; }
void xo_watch_mark(volatile u32 *a, u32 w) { (void)a; (void)w; }
u32 xo_watch_changed(const volatile u32 *a, u32 w) { (void)a; (void)w; return 0; }
''' + macros() + "".join(function(name) for name in ("put_in", "put_dec_in", "log_number_in")) + body + r'''
int main(void) {
    u32 highest = 0, broadest = 0;
    copies.threads = 5;
    for (u32 i = 0; i < 8; ++i) (&copies.ticks[0][0][0])[i] = 60000;        /* Four digits of megabytes a second. */
    copies.checked_us = 4507;
    for (u32 ran = 0; ran < 3; ++ran)
        for (u32 wrong = 0; wrong < 2; ++wrong)
            for (u32 checked = 0; checked < 3; ++checked)
                for (u32 bad = 0; bad < 2; ++bad)
                    for (u32 now = 0; now < 4; ++now) {
                        copies.ran = ran;
                        copies.wrong = wrong * 12345u;
                        copies.checked = checked;
                        copies.checked_wrong = bad * 12345u;
                        wide_now = now;
                        copies_page(0);
                        if (rows > highest) highest = rows;
                        if (widest > broadest) broadest = widest;
                    }
    printf("%u %u", highest, broadest);
    return 0;
}
'''
        rows, width = map(int, run_c("copies_page", source).split())
        self.assertLessEqual(rows, 22)
        self.assertGreater(rows, 18)
        self.assertLessEqual(width, 64)


if __name__ == "__main__":
    unittest.main()
