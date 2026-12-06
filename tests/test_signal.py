"""Row 1 of the processor's table, step 1 (M71, docs/EXCEPTIONS.md): thread 0
sends itself the signal 0x78 a hundred times, takes each one at vector 0x500,
reads its number and ends it.

signal_trial and xo_interrupt of kernel/main.c, with the real decisions of
kernel/irq.c, are taken as they stand and run on the PC against a model of
the interrupt controller: a threshold, one interrupt in service at a time,
"reading the number takes it", "0 ends it". The model also checks that the
only writes are the two the user allowed (threshold 0x74 then 0x7C, the
signal to thread 0 alone) and XeLL's own (0 to end), and that the controller
is only read from inside an interrupt of the trial. What the real controller
does, and whether a thread can signal itself, only the console can say.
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
#define XO_NETLOG_WIDTH 100u
@HELPERS@
static u32 irq_active = 1, sleep_level, clock_now, lines;
static u32 timebase_low(void) { return clock_now += 7u; }
static void step(void) {}
void xo_delay_ms(u32 ms) { (void)ms; }
void xo_netlog_line(const char *line) { (void)line; ++lines; }
u32 xo_user_frames[XO_VM_THREADS][32];
volatile u32 xo_vm_program[XO_VM_THREADS];
void xo_user_exit(u32 code) { (void)code; exit(9); }
void xo_cpu_pause_resume(void) {}
void xo_cpu_dec_set(u32 ticks) { (void)ticks; }
u32 xo_cpu_dec_get(void) { return 0; }
void xo_cpu_hdec_set(u32 ticks) { (void)ticks; }

/* ---- the controller, thread 0's block. Its level, set by +0x08 and by the
 * end of an interrupt at +0x68 (the value written: what M72 showed on the
 * console), lets in what waits above it, one at a time. */
static u32 threshold = 0x7c, waiting = 0x7c, in_service, in_interrupt, mode;
static u32 wrong, sends, takes, ends, masked, outside_reads, device;
void xo_interrupt(u32 vector, u32 *frame);
extern u8 xo_irq_frames[];
static void deliver(u32 number);
/* A device that waits all along (mode 4: the network, mode 6: the clock, as on the console with M72). */
static void device_check(void) {
    if (device && device > threshold && !in_service && !masked) {
        u32 number = device;
        device = 0;
        deliver(number);
    }
}
static void deliver(u32 number) {
    u32 *frame = (u32 *)xo_irq_frames;          /* Thread 0's. */
    waiting = number;
    in_service = 1;
    frame[75] = 0x8000u;                        /* Interrupts allowed in what was interrupted. */
    in_interrupt = 1;
    xo_interrupt(0x500u, frame);
    in_interrupt = 0;
    if (!(frame[75] & 0x8000u)) masked = 1;
    device_check();                             /* Interrupts allowed again: what waits comes in. */
}
void xo_mmio_write64be(u32 address, u32 high, u32 low) {
    if (high) ++wrong;
    if (address == 0x50008u) {
        if (low != 0x74u && low != 0x7cu) ++wrong;
        threshold = low;
        if (!in_interrupt) device_check();
    } else if (address == 0x50010u) {
        ++sends;
        if (low != 0x00010078u) ++wrong;
        if (mode == 2 && !in_service) deliver(0x4cu);           /* mode 2: something else comes in anyway. */
        else if (mode == 5 && sends == 4 && !in_service) deliver(0x2cu);    /* mode 5: a device after three signals. */
        else if (mode != 1 && mode != 2 && !(mode == 5 && sends == 4) && (low >> 16 & 1u) && (low & 0xffu) > threshold
                 && !in_service) deliver(low & 0xffu);
    } else if (address == 0x50068u) {
        if ((low != 0 && low != 0x74u) || !in_interrupt) ++wrong;     /* XeLL writes 0 and 0x74 there. */
        in_service = 0;
        threshold = low;                        /* Ended, and the level is the value written. */
        ++ends;
    } else {
        ++wrong;
    }
}
u32 xo_mmio_read64be_low(u32 address) {
    if (address != 0x50050u || !in_interrupt) ++wrong;
    if (!xo_irq_signal_armed(0)) ++outside_reads;
    ++takes;
    u32 number = waiting;
    waiting = 0x7cu;
    return number;
}

@INTERRUPT@
@TRIAL@

/* mode -> ran received lost none wrong sends takes ends masked threshold armed outside_reads, then a
 * 0x500 after the trial: whether it was read and whether it masked the thread. */
int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    if (mode == 3) irq_active = 0;
    device = mode == 4 ? 0x4cu : mode == 6 ? 0x74u : 0;
    signal_trial();
    fprintf(stderr, "%u %x %u\n", signal.odd_seen, signal.odd, signal.odd_after);
    printf("%u %u %u %u %u %u %u %u %u %x %u %u", signal.ran, signal.received, signal.lost, signal.none, wrong, sends, takes,
           ends, masked, threshold, xo_irq_signal_armed(0), outside_reads);
    u32 takes_before = takes;
    masked = 0;
    in_service = 0;
    device = 0;
    deliver(0x78u);                             /* After the trial: as before, never read, masked. */
    printf(" %u %u\n", takes - takes_before, masked);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="signal", change=None):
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
    trial = main[start:main.index(NL + "}" + NL, main.index("static void signal_trial(void) {")) + 3]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@INTERRUPT@", interrupt).replace("@TRIAL@", trial),
                      encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(source), str(ROOT / "kernel/irq.c"), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=60)
    assert not result.returncode, (result.returncode, result.stdout)
    odd_seen, odd, odd_after = result.stderr.split()
    words = result.stdout.split()
    values = [int(w, 16) if i == 9 else int(w) for i, w in enumerate(words)]
    keys = ("ran received lost none wrong sends takes ends masked threshold armed outside "
            "after_read after_masked").split()
    found = dict(zip(keys, values))
    found.update(odd_seen=int(odd_seen), odd=int(odd, 16), odd_after=int(odd_after))
    return found


FAULTS = [
    ("the threshold not put back", "    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);\n    for (u32 start", "    for (u32 start"),
    ("a signal not ended", "            xo_mmio_write64be(block + IRQ_DONE, 0, IRQ_SIGNALS_ONLY);\n", "            ;\n"),
    ("ended with 0, as M71 and M72", "xo_mmio_write64be(block + IRQ_DONE, 0, IRQ_SIGNALS_ONLY);",
     "xo_mmio_write64be(block + IRQ_DONE, 0, 0);"),
    ("every device let in", "#define IRQ_SIGNALS_ONLY 0x74u", "#define IRQ_SIGNALS_ONLY 0x00u"),
    ("the signal sent to other threads", "#define IRQ_SIGNAL_TO_THREAD_0 0x00010078u", "#define IRQ_SIGNAL_TO_THREAD_0 0x003f0078u"),
    ("left armed", "    xo_irq_signal_arm(0, 0);\n    signal.received", "    signal.received"),
    ("read outside the trial", "    if (vector == XO_VECTOR_EXTERNAL\n"
     "        && (xo_irq_signal_armed(thread) || xo_irq_clock_armed(thread) || xo_irq_smc_armed(thread)\n"
     "            || xo_irq_hdd_armed(thread) || xo_irq_dvd_armed(thread) || xo_irq_devices_served(thread))) {",
     "    if (vector == XO_VECTOR_EXTERNAL) {"),
]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class SignalTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_a_hundred_signals_each_taken_and_ended(self):
        r = play(self.program)
        self.assertEqual((r["ran"], r["received"], r["lost"], r["none"]), (1, 100, 0, 0), r)
        self.assertEqual((r["wrong"], r["sends"], r["takes"], r["ends"], r["masked"]), (0, 100, 100, 100, 0), r)
        self.assertEqual((r["threshold"], r["armed"], r["outside"]), (0x7c, 0, 0), r)         # As before the trial.
        self.assertEqual((r["after_read"], r["after_masked"]), (0, 1), r)

    def test_a_thread_that_cannot_signal_itself_loses_them_all_and_nothing_else(self):
        r = play(self.program, 1)
        self.assertEqual((r["received"], r["lost"], r["takes"], r["ends"], r["wrong"]), (0, 100, 0, 0, 0), r)
        self.assertEqual((r["threshold"], r["armed"]), (0x7c, 0), r)

    def test_anything_else_that_comes_in_masks_and_ends_the_trial(self):
        r = play(self.program, 2)
        self.assertEqual((r["received"], r["masked"], r["ends"], r["wrong"]), (0, 1, 0, 0), r)
        self.assertEqual(r["sends"], 1)                                    # The trial stops at once.
        self.assertEqual((r["threshold"], r["armed"]), (0x7c, 0), r)

    def test_what_was_not_expected_is_kept_with_when_it_came(self):
        """M71 on the console: one signal, then another number, never noted. Since M72 it is."""
        r = play(self.program, 5)
        self.assertEqual((r["received"], r["masked"], r["odd_seen"], r["odd"], r["odd_after"]), (3, 1, 1, 0x2c, 3), r)
        self.assertEqual((r["threshold"], r["armed"], r["wrong"]), (0x7c, 0, 0), r)
        r = play(self.program, 2)
        self.assertEqual((r["odd_seen"], r["odd"], r["odd_after"]), (1, 0x4c, 0), r)
        self.assertEqual(play(self.program)["odd_seen"], 0)

    def test_the_threshold_of_the_trial_holds_every_device(self):
        for mode in (4, 6):                     # The network, the clock: both wait all along.
            r = play(self.program, mode)
            self.assertEqual((r["received"], r["masked"], r["takes"], r["wrong"], r["odd_seen"]), (100, 0, 100, 0, 0), r)

    def test_what_m72_showed_on_the_console(self):
        """Ended with 0, the clock that waits comes in after the first signal: 0x74, after 1."""
        old = build("signal_m72", ("xo_mmio_write64be(block + IRQ_DONE, 0, IRQ_SIGNALS_ONLY);",
                                    "xo_mmio_write64be(block + IRQ_DONE, 0, 0);"))
        r = play(old, 6)
        self.assertEqual((r["received"], r["masked"], r["odd"], r["odd_after"], r["threshold"]), (1, 1, 0x74, 1, 0x7c), r)

    def test_nothing_without_the_timer(self):
        r = play(self.program, 3)
        self.assertEqual((r["ran"], r["sends"], r["takes"], r["wrong"], r["threshold"]), (2, 0, 0, 0, 0x7c), r)

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in FAULTS:
            program = build("signal_fault", change)
            runs = [play(program, mode) for mode in (0, 4, 6)]
            good = all(r["received"] == 100 and not r["wrong"] and not r["masked"] and r["threshold"] == 0x7c
                       and not r["armed"] and not r["outside"] and not r["after_read"] and r["after_masked"] == 1
                       for r in runs)
            self.assertFalse(good, name)


class FormTests(unittest.TestCase):
    def test_only_by_its_button(self):
        self.assertEqual(MAIN.count("signal_trial();"), 1)
        loop = MAIN[MAIN.index("    u32 guide_before = 1;" + NL + "    for (;;) {"):]
        self.assertIn("} else if (action == XO_ACTION_SIGNAL) {" + NL
                      + "            smcserve_stop(SMCSERVE_TRIAL);      /* Each trial sets the level itself. */" + NL
                      + "            signal_trial();", loop)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_LB) return XO_ACTION_SIGNAL;", menu)

    def test_the_interrupt_touches_two_registers_of_its_own_block_only(self):
        interrupt = function(MAIN, "void xo_interrupt(u32 vector, u32 *frame) {")
        self.assertEqual(interrupt.count("xo_mmio_"), 2)
        self.assertIn("xo_mmio_read64be_low(block + IRQ_TAKE)", interrupt)
        self.assertIn("xo_mmio_write64be(block + IRQ_DONE, 0, IRQ_SIGNALS_ONLY);", interrupt)
        self.assertIn("u32 block = IRQ_CONTROLLER + thread * 0x1000u;", interrupt)


if __name__ == "__main__":
    unittest.main()
