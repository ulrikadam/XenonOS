"""Row 1 of the processor's table, step 3 (M75, docs/EXCEPTIONS.md): the clock
(0x74), the first device served by interrupt, for one second.

clock_trial and xo_interrupt of kernel/main.c, with the real decisions of
kernel/irq.c, are run on the PC against a model: the interrupt controller
of thread 0 (a level set by +0x08 and by the end of an interrupt at +0x68,
as M72 and M73 showed on the console), a clock that asks a hundred times a
second until it is acknowledged, and the system controller (0x14), which
asks all along and must never come in. The model also checks that the only
writes are those the user allowed (level 0x70 then 0x7C, 0 at 0xEA00106C
from the loop) and XeLL's own (0x74 to end, 0x01000000 at 0xEA00106C at the
end). What the real clock is and does, only the console can say.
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
#include "xenonos.h"
#include "irq.h"
#include "cpu.h"
#include "vm.h"
#include "ticker.h"
#define XO_NETLOG_WIDTH 100u
#define XO_AMBER 1u
#define XO_WHITE 2u
@HELPERS@
static u32 irq_active = 1, sleep_level, lines, mode;
static void step(void) {}
void xo_delay_ms(u32 ms) { (void)ms; }
void xo_netlog_line(const char *line) { (void)line; ++lines; }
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

/* ---- thread 0's controller, the clock, the system controller */
static u32 level = 0x7c, waiting = 0x7c, in_service, in_interrupt, masked;
static u32 wrong, takes, ends, acks_seen, clock_register = 0x01000000u, restored;
static u32 clock_asks = 1, clock_on = 1, clock_next, now_ticks, smc_came;
#define PERIOD (XO_TIMEBASE_HZ / 100u)
void xo_interrupt(u32 vector, u32 *frame);
extern u8 xo_irq_frames[];
static void deliver(u32 number) {
    u32 *frame = (u32 *)xo_irq_frames;
    if (number == 0x14u) smc_came = 1;
    waiting = number;
    in_service = 1;
    frame[75] = 0x8000u;
    in_interrupt = 1;
    xo_interrupt(0x500u, frame);
    in_interrupt = 0;
    if (!(frame[75] & 0x8000u)) masked = 1;
}
/* What waits comes in when the level is below it, one at a time. */
static void comes_in(void) {
    if (in_interrupt || in_service || masked) return;
    if (clock_asks && 0x74u > level) deliver(0x74u);
    else if (0x14u > level) deliver(0x14u);             /* The system controller asks all along. */
}
static u32 timebase_low(void) {
    now_ticks += 50u;
    if (clock_on && mode != 2 && now_ticks >= clock_next) { clock_asks = 1; clock_next = now_ticks + PERIOD; }
    comes_in();
    return now_ticks;
}
void xo_mmio_write64be(u32 address, u32 high, u32 low) {
    if (high) ++wrong;
    if (address == 0x50008u) {
        if (low != 0x70u && low != 0x7cu) ++wrong;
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
    if (address != 0xea00106cu) { ++wrong; return; }
    if (in_interrupt) ++wrong;                          /* Never inside the interrupt. */
    if (value == 0) {
        if (!xo_irq_clock_armed(0)) ++wrong;
        ++acks_seen;
        if (mode != 2) clock_asks = 0;                  /* mode 2: the acknowledgement does nothing. */
        if (mode == 1) clock_on = 0;                    /* mode 1: it switches the clock off. */
    } else if (value == 0x01000000u) {
        ++restored;
        clock_on = 1;
    } else {
        ++wrong;
    }
    clock_register = value;
}
void xo_mmio_write32le(u32 address, u32 value) { (void)address; (void)value; ++wrong; }
u32 xo_mmio_read64be_low(u32 address) {
    if (address != 0x50050u || !in_interrupt) ++wrong;
    ++takes;
    u32 number = waiting;
    waiting = 0x7cu;
    if (number == 0x74u && mode != 2) {}                /* Taking it does not acknowledge the clock. */
    return number;
}

@INTERRUPT@
@SIGNAL@
@CLOCK@

int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    if (mode == 3) irq_active = 0;
    clock_next = PERIOD;
    clock_trial();
    printf("%u %u %u %u %u %u %x %u %x %u %u %u %u %x %u\n", clockirq.ran, clockirq.count, clockirq.acks, wrong, masked,
           smc_came, level, xo_irq_clock_armed(0), clock_register, restored, clockirq.odd_seen, ends, takes, clockirq.odd,
           clockirq.span);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="clock", change=None):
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
    start = main.index("/* Row 1 of the processor's table, step 1")
    signal = main[start:main.index(NL + "}" + NL, main.index("static void signal_trial(void) {")) + 3]
    start = main.index("/* Row 1 of the processor's table, step 3")
    clock = main[start:main.index("/* Row 1 of the processor's table, step 4", start)]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@INTERRUPT@", interrupt).replace("@SIGNAL@", signal)
                      .replace("@CLOCK@", clock), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(source), str(ROOT / "kernel/irq.c"), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


KEYS = "ran count acks wrong masked smc level armed register restored odd_seen ends takes odd span".split()


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=120)
    assert not result.returncode, (result.returncode, result.stdout)
    words = result.stdout.split()
    return {k: int(w, 16) if k in ("level", "register", "odd") else int(w) for k, w in zip(KEYS, words)}


def restored_as_xell(r):
    return r["level"] == 0x7c and r["register"] == 0x01000000 and r["restored"] == 1 and not r["armed"]


FAULTS = [
    ("the system controller let in", "#define IRQ_CLOCK_IN 0x70u", "#define IRQ_CLOCK_IN 0x00u"),
    ("the clock not acknowledged", "        xo_mmio_write32be(SMC_CLOCK, 0);       /* Acknowledged, as Linux does. */\n", ""),
    ("the clock not let in again",
     "        xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_CLOCK_IN);     /* And let in again. */\n", ""),
    ("not as XeLL left it", "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_clock_arm(0, 0);\n",
     "    xo_irq_clock_arm(0, 0);\n"),
    ("the level not put back",
     "    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);\n    for (u32 begin = timebase_low(); timebase_low() - begin"
     " < XO_TIMEBASE_HZ / 100u;) {}\n    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_clock_arm(0, 0);",
     "    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}\n"
     "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_clock_arm(0, 0);"),
    ("left armed", "    xo_irq_clock_arm(0, 0);\n    clockirq.count", "    clockirq.count"),
]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class ClockTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_a_clock_that_asks_a_hundred_times_a_second(self):
        r = play(self.program)
        self.assertEqual((r["ran"], r["wrong"], r["masked"], r["smc"], r["odd_seen"]), (1, 0, 0, 0, 0), r)
        self.assertTrue(95 <= r["count"] <= 102, r)
        self.assertIn(r["acks"], (r["count"] - 1, r["count"]))   # The last one may come as the second ends: left held.
        self.assertEqual((r["ends"], r["takes"]), (r["count"], r["count"]))
        self.assertTrue(restored_as_xell(r), r)

    def test_an_acknowledgement_that_switches_it_off(self):
        r = play(self.program, 1)
        self.assertEqual((r["count"], r["acks"], r["wrong"], r["masked"], r["smc"]), (1, 1, 0, 0, 0), r)
        self.assertTrue(restored_as_xell(r), r)

    def test_an_acknowledgement_that_does_nothing_ends_masked(self):
        r = play(self.program, 2)
        self.assertEqual((r["count"], r["masked"], r["odd_seen"], r["odd"], r["wrong"], r["smc"]), (5000, 1, 1, 0x74, 0, 0), r)
        self.assertTrue(restored_as_xell(r), r)

    def test_nothing_without_the_timer(self):
        r = play(self.program, 3)
        self.assertEqual((r["ran"], r["count"], r["acks"], r["wrong"], r["takes"], r["restored"]), (2, 0, 0, 0, 0, 0), r)

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in FAULTS:
            r = play(build("clock_fault", change))
            good = (95 <= r["count"] <= 102 and not r["wrong"] and not r["masked"] and not r["smc"]
                    and restored_as_xell(r))
            self.assertFalse(good, (name, r))


class FormTests(unittest.TestCase):
    def test_no_device_is_touched_inside_the_interrupt(self):
        interrupt = function(MAIN, "void xo_interrupt(u32 vector, u32 *frame) {")
        self.assertEqual(interrupt.count("xo_mmio_"), 2)
        self.assertNotIn("SMC_CLOCK", interrupt)

    def test_only_by_its_button(self):
        self.assertEqual(MAIN.count("clock_trial();"), 1)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_A) return XO_ACTION_CLOCK;", menu)


if __name__ == "__main__":
    unittest.main()
