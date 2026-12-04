"""The next devices, step 3 (M82, docs/EXCEPTIONS.md): the hard disk served by
interrupt for nine commands.

hdd_trial and xo_interrupt of kernel/main.c, with the real decisions of
kernel/irq.c, run on the PC against a model: thread 0's controller (a level,
the end of an interrupt sets it), the bridge's line of the disk (it keeps
what is written, as M80 showed; a request of the disk sets its bits
0x01400000, as M81 showed, and reaches thread 0 only once the line is joined
to it), the controller keeping one request until it is taken, the clock
(stopped by Linux's 0), the system controller (which must stay held at level
0x14), and a disk whose commands raise its interrupt (as M81 showed), or do
not, or whose every request is seen twice. Checked: the only writes are
those allowed (level 0x14 then 0x7C, the line joined then given back, the
clock stopped then as XeLL left it, 0x74 to end), only the two commands of
the driver are asked, nothing is touched inside the interrupt, and every
request is counted. What the real disk does, only the console can say.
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
#include "xenonos.h"
#include "irq.h"
#include "cpu.h"
#include "vm.h"
#include "ticker.h"
#include "hdd.h"
#include "fatx.h"
#define XO_NETLOG_WIDTH 100u
#define BRIDGE_LINES 0xea000010u
enum { XO_WHITE, XO_TITLE, XO_GREEN, XO_RED, XO_AMBER, XO_GREY };
@HELPERS@
static u32 irq_active = 1, sleep_level, lines, mode;
static void step(void) {}
void xo_delay_ms(u32 ms) { (void)ms; }
void xo_netlog_line(const char *line) { if (strlen(line) >= XO_NETLOG_WIDTH) exit(7); ++lines; }
static void xo_console_color(u32 c) { (void)c; }
static void xo_console_puts(const char *t) { (void)t; }
static void xo_console_putc(char c) { (void)c; }
static void xo_console_dec(u32 v) { (void)v; }
static void console_hex(u32 v, u32 d) { (void)v; (void)d; }
u32 xo_user_frames[XO_VM_THREADS][32];
volatile u32 xo_vm_program[XO_VM_THREADS];
void xo_user_exit(u32 code) { (void)code; exit(9); }
void xo_cpu_pause_resume(void) {}
void xo_cpu_dec_set(u32 ticks) { (void)ticks; }
u32 xo_cpu_dec_get(void) { return 0; }
void xo_cpu_hdec_set(u32 ticks) { (void)ticks; }

/* ---- thread 0's controller, the clock, the system controller, the disk */
static u32 level = 0x7c, waiting = 0x7c, in_service, in_interrupt, masked;
static u32 wrong, takes, ends, clock_register = 0x01000000u, stops, restored, line_writes, line_first, line_second;
static u32 clock_asks = 1, clock_on = 1, clock_next, now_ticks;
static u32 line2 = 0x01C00488u, hdd_pending, echo_pending, other_done, commands_seen, bad_sector;
#define PERIOD (XO_TIMEBASE_HZ / 100u)
void xo_interrupt(u32 vector, u32 *frame);
extern u8 xo_irq_frames[];
static void deliver(u32 number) {
    u32 *frame = (u32 *)xo_irq_frames;
    waiting = number;
    in_service = 1;
    frame[75] = 0x8000u;
    in_interrupt = 1;
    xo_interrupt(0x500u, frame);
    in_interrupt = 0;
    if (!(frame[75] & 0x8000u)) masked = 1;
}
static u32 joined(void) { return (line2 & 0x3f00u) == 0x0100u; }    /* The line's target: thread 0. */
static void comes_in(void) {
    if (in_interrupt || in_service || masked) return;
    if (mode == 6u && commands_seen >= 3u && !other_done && 0x58u > level) {
        other_done = 1;
        deliver(0x58u);                                 /* mode 6: another number. */
    } else if (clock_asks && 0x74u > level) {
        deliver(0x74u);
    } else if ((hdd_pending || echo_pending) && 0x20u > level) {
        if (hdd_pending) {
            hdd_pending = 0;
            if (mode == 2u) echo_pending = 1;           /* mode 2: each request seen twice. */
        } else {
            echo_pending = 0;
        }
        deliver(0x20u);
    } else if (0x14u > level) {
        deliver(0x14u);                                 /* The system controller asks all along. */
    }
}
static u32 timebase_low(void) {
    now_ticks += 50u;
    if (clock_on && now_ticks >= clock_next) { clock_asks = 1; clock_next = now_ticks + PERIOD; }
    comes_in();
    return now_ticks;
}
void xo_mmio_write64be(u32 address, u32 high, u32 low) {
    if (high) ++wrong;
    if (address == 0x50008u) {
        if ((low != 0x14u && low != 0x7cu) || in_interrupt) ++wrong;
        level = low;
        comes_in();
    } else if (address == 0x50068u) {
        if (low != 0x74u || !in_interrupt) ++wrong;
        level = low;
        in_service = 0;
        ++ends;
    } else {
        ++wrong;
    }
}
void xo_mmio_write32be(u32 address, u32 value) {
    if (address != 0xea00106cu || in_interrupt) { ++wrong; return; }
    if (value == 0) {
        if (level != 0x7cu || xo_irq_hdd_armed(0)) ++wrong;
        ++stops;
        if (mode != 5u) {                                /* mode 5: the 0 does not stop the clock. */
            clock_on = 0;
            if (mode != 4u) clock_asks = 0;              /* mode 4: a request already on its way. */
        }
    } else if (value == 0x01000000u) {
        if (level != 0x7cu) ++wrong;
        ++restored;
        clock_on = 1;
    } else {
        ++wrong;
    }
    clock_register = value;
}
u32 xo_mmio_read64be_low(u32 address) {
    if (address != 0x50050u || !in_interrupt) ++wrong;
    ++takes;
    u32 number = waiting;
    waiting = 0x7cu;
    if (number == 0x74u && mode == 4u) clock_asks = 0;
    return number;
}
u32 xo_mmio_read32le(u32 address) {
    if (address != 0xea000018u || in_interrupt) { ++wrong; return 0; }
    return line2;
}
void xo_mmio_write32le(u32 address, u32 value) {
    if (address != 0xea000018u || in_interrupt) { ++wrong; return; }
    if (line_writes == 0) line_first = value;
    if (line_writes == 1) line_second = value;
    ++line_writes;
    line2 = value;
}
u32 xo_mmio_read8(u32 address) { (void)address; ++wrong; return 0; }
/* A command of the driver: the disk asks (mode 1: it does not), the driver
 * waits for it, then reads its state, which ends the disk's request. */
static u32 command(void) {
    if (in_interrupt) ++wrong;
    ++commands_seen;
    if (mode == 7u) return XO_HDD_ABSENT;               /* mode 7: no disk. */
    if (mode != 1u) {
        line2 |= 0x01400000u;
        if (joined()) hdd_pending = 1;
    }
    for (u32 k = 0; k < 20u; ++k) timebase_low();
    return XO_HDD_OK;
}
u32 xo_hdd_probe(void) { return command(); }
u32 xo_hdd_read(u32 sector, u8 *out) {
    if (!out || sector != XO_FATX_DATA_SECTOR) ++bad_sector;
    return command();
}

@INTERRUPT@
@BLOCK@

int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    if (mode == 8) irq_active = 0;
    clock_next = PERIOD;
    hdd_trial();
    printf("%u %u %u %u", hddirq.ran, hddirq.commands, hddirq.good, hddirq.count);
    for (u32 i = 0; i < HDD_TRIAL_COMMANDS; ++i) printf(" %u", hddirq.per[i]);
    printf(" %u %u %u %u %x %u %u %x %u %x %u %u %u %x %x %x %u %u %u\n", hddirq.clocks, hddirq.cut, hddirq.stopped != 0,
           hddirq.odd_seen, hddirq.odd, wrong, masked, level, xo_irq_hdd_armed(0) | xo_irq_clock_armed(0) << 1,
           clock_register, restored, stops, line_writes, line_first, line_second, hddirq.line_restored, hddirq.back,
           bad_sector, ends == takes);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="hddirq", change=None):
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
    start = main.index("u8 xo_irq_frames[")
    interrupt = main[start:main.index(NL + "}" + NL, main.index("void xo_interrupt(u32 vector, u32 *frame) {")) + 3]
    start = main.index("/* The next devices, step 1: the bridge (M80")
    block = main[start:main.index("/* Row 1 of the processor's table, step 3", start)]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@INTERRUPT@", interrupt).replace("@BLOCK@", block),
                      encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(source), str(ROOT / "kernel/irq.c"), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


KEYS = (["ran", "commands", "good", "count"] + ["per%d" % i for i in range(9)]
        + "clocks cut stopped odd_seen odd wrong masked level armed register restored stops line_writes line_first"
          " line_second line_restored back bad_sector balanced".split())
HEX = ("odd", "level", "register", "line_first", "line_second", "line_restored")


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=120)
    assert not result.returncode, (result.returncode, result.stdout)
    return {k: int(w, 16) if k in HEX else int(w) for k, w in zip(KEYS, result.stdout.split())}


def as_before(r):
    return ((r["level"], r["armed"], r["register"], r["restored"], r["stops"], r["line_writes"], r["line_first"],
             r["line_second"], r["line_restored"], r["back"], r["bad_sector"])
            == (0x7c, 0, 0x01000000, 1, 1, 2, 0x00800188, 0x01C00488, 0x01C00488, 1, 0))


def served(r, each=1, good=9):
    return ((r["ran"], r["commands"], r["good"], r["count"], r["cut"], r["stopped"], r["odd_seen"], r["wrong"],
             r["masked"], r["balanced"]) == (1, 9, good, 9 * each, 0, 0, 0, 0, 0, 1)
            and all(r["per%d" % i] == each for i in range(9)) and as_before(r))


FAULTS = [
    ("a level that lets the system controller in", "#define IRQ_HDD_IN 0x14u", "#define IRQ_HDD_IN 0x10u"),
    ("the line not joined to thread 0",
     "    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0 | (BRIDGE_HDD_NUMBER / 4u));     /* Joined to thread 0 (M80). */\n", ""),
    ("the line not given back", "    xo_mmio_write32le(at, hddirq.line_before);      /* Given back what it held. */\n", ""),
    ("the clock not stopped first", "    xo_mmio_write32be(SMC_CLOCK, 0);            /* The clock stopped first, as in M76. */\n", ""),
    ("the level not put back",
     "    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);\n"
     "    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}\n"
     "    hddirq.line_end", "    hddirq.line_end"),
    ("the clock not as XeLL left it", "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_hdd_arm(0, 0);\n",
     "    xo_irq_hdd_arm(0, 0);\n"),
    ("left armed", "    xo_irq_hdd_arm(0, 0);\n", ""),
    ("no letting in again after a command", "#define HDD_TRIAL_DRAINS 4u", "#define HDD_TRIAL_DRAINS 0u"),
    ("the clock coming back not seen", "        if (xo_irq_clocks(0) > SMC_TRIAL_CLOCKS) {\n            hddirq.cut = 1;",
     "        if (0) {\n            hddirq.cut = 1;"),
]


def all_good(program):
    return (served(play(program, 0)) and served(play(program, 2), each=2) and served(play(program, 3))
            and served(play(program, 4)) and play(program, 5)["cut"] == 1)


@unittest.skipUnless(os.name == "nt", "a Windows program")
class HddTrialTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_one_interrupt_for_each_command(self):
        r = play(self.program)
        self.assertTrue(served(r), r)
        self.assertEqual(r["clocks"], 0, r)

    def test_each_request_seen_twice_is_counted(self):
        r = play(self.program, 2)
        self.assertTrue(served(r, each=2), r)

    def test_the_system_controller_stays_held(self):
        r = play(self.program, 3)
        self.assertTrue(served(r), r)

    def test_a_request_of_the_clock_on_its_way(self):
        r = play(self.program, 4)
        self.assertEqual(r["clocks"], 1, r)
        self.assertTrue(served(r), r)

    def test_a_clock_that_goes_on_stops_the_trial(self):
        r = play(self.program, 5)
        self.assertEqual((r["cut"], r["wrong"], r["masked"]), (1, 0, 0), r)
        self.assertTrue(as_before(r), r)

    def test_an_interrupt_that_stays_cut(self):
        r = play(self.program, 1)
        self.assertEqual((r["count"], r["commands"], r["good"], r["wrong"], r["masked"]), (0, 9, 9, 0, 0), r)
        self.assertTrue(as_before(r), r)

    def test_another_number_masks_as_before(self):
        r = play(self.program, 6)
        self.assertEqual((r["stopped"], r["masked"], r["odd_seen"], r["odd"], r["wrong"]), (1, 1, 1, 0x58, 0), r)
        self.assertLess(r["commands"], 9, r)
        self.assertTrue(as_before(r), r)

    def test_no_disk(self):
        r = play(self.program, 7)
        self.assertEqual((r["commands"], r["good"], r["count"], r["wrong"]), (9, 0, 0, 0), r)
        self.assertTrue(as_before(r), r)

    def test_nothing_without_the_timer(self):
        r = play(self.program, 8)
        self.assertEqual((r["ran"], r["commands"], r["wrong"], r["stops"], r["line_writes"], r["level"]),
                         (2, 0, 0, 0, 0, 0x7c), r)

    def test_each_rule_taken_out_is_noticed(self):
        self.assertTrue(all_good(self.program))
        for name, *change in FAULTS:
            self.assertFalse(all_good(build("hddirq_fault", change)), name)


class FormTests(unittest.TestCase):
    def test_nothing_written_to_the_disk(self):
        trial = function(MAIN, "static void hdd_trial(void) {")
        for word in ("write8", "xo_hdd_write", "0xea0013", "HDD_CONTROL"):
            self.assertNotIn(word, trial)
        self.assertEqual(trial.count("xo_hdd_probe()"), 1)
        self.assertEqual(trial.count("xo_hdd_read("), 1)
        self.assertEqual(trial.count("xo_mmio_write32le("), 2)

    def test_only_by_its_button_after_the_service_stops(self):
        self.assertEqual(MAIN.count("hdd_trial();"), 1)
        self.assertIn("} else if (action == XO_ACTION_HDD_IRQ) {" + NL
                      + "            smcserve_stop(SMCSERVE_TRIAL);      /* Each trial sets the level itself. */" + NL
                      + "            hdd_trial();", MAIN)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_RB) return XO_ACTION_HDD_IRQ;", menu)


if __name__ == "__main__":
    unittest.main()
