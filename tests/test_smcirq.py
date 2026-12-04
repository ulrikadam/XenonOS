"""Row 1 of the processor's table, step 4 (M76, docs/EXCEPTIONS.md): the system
controller (0x14) served by interrupt for ten seconds, acknowledged since M77
as Linux 2.6.24's driver does it (its state at +0x50 read, the bit 0x10000000
kept and written back at +0x58).

smc_trial and xo_interrupt of kernel/main.c, with the real decisions of
kernel/irq.c and the real reading of the controller's messages of
kernel/smc.c, are run on the PC against a model: the interrupt controller of
thread 0 (a level set by +0x08 and by the end of an interrupt at +0x68, as
M72 and M73 showed on the console), the clock (stopped by Linux's 0, as M75
showed), and the system controller, whose bit "a message has come" stays
set until it is written back at +0x58 (as M76 showed: without it, it asked
all the time), and which gives its messages through the same port libxenon
reads. The bit is set when the trial starts, as it was on the console. The tray is opened
two seconds in and closed five seconds in. The model also checks that the
only writes are those the user allowed (level 0 then 0x7C, 0 at 0xEA00106C
before anything is let in, 0x01000000 there at the end, the kept bit at
+0x58) and XeLL's own (0x74 to end), that the state and the messages are
read outside the interrupt only, and that nothing is ever sent to the
controller. What the real controller does, only
the console can say.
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
#include "smc.h"
#define XO_NETLOG_WIDTH 100u
#define XO_AMBER 1u
#define XO_WHITE 2u
#define XO_GREY 3u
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
static u32 wrong, takes, ends, clock_register = 0x01000000u, stops, restored;
static u32 clock_asks = 1, clock_on = 1, clock_next, now_ticks;
static u32 queue, presses, other_due, other_done, reading, words, served, state = 0x10000000u, acked;
#define MESSAGE_BIT 0x10000000u
#define OTHER_BITS 0x00000004u                 /* Another bit of the state, always set. */
#define PERIOD (XO_TIMEBASE_HZ / 100u)
static const u32 press_at[2] = {2u * XO_TIMEBASE_HZ, 5u * XO_TIMEBASE_HZ};
static const u32 press_code[2] = {0x60u, 0x62u};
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
/* It asks while its bit is set; mode 1: the acknowledgement does nothing. */
static u32 smc_asks(void) { return (state & MESSAGE_BIT) != 0; }
/* What waits comes in when the level is below it, one at a time. */
static void comes_in(void) {
    if (in_interrupt || in_service || masked) return;
    if (other_due && 0x58u > level) {
        other_due = 0;
        deliver(0x58u);
    } else if (clock_asks && 0x74u > level) {
        deliver(0x74u);
    } else if (smc_asks() && 0x14u > level) {
        deliver(0x14u);
    }
}
static u32 timebase_low(void) {
    now_ticks += 50u;
    if (clock_on && now_ticks >= clock_next) { clock_asks = 1; clock_next = now_ticks + PERIOD; }
    if (presses < 2u && now_ticks >= press_at[presses]) {
        ++queue;
        ++presses;
        state |= MESSAGE_BIT;
    }
    if (mode == 5u && !other_done && now_ticks >= 3u * XO_TIMEBASE_HZ) other_due = other_done = 1;  /* Another number, once. */
    comes_in();
    return now_ticks;
}
void xo_mmio_write64be(u32 address, u32 high, u32 low) {
    if (high) ++wrong;
    if (address == 0x50008u) {
        if ((low != 0x00u && low != 0x7cu) || in_interrupt) ++wrong;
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
        if (level != 0x7cu || xo_irq_smc_armed(0)) ++wrong;  /* Only before anything is let in. */
        ++stops;
        if (mode != 2u) {                                /* mode 2: the 0 does not stop it. */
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
    if (number == 0x74u && mode == 4u) clock_asks = 0;  /* The request on its way, taken. */
    return number;
}
/* The controller's port, as libxenon reads it: never inside the interrupt,
 * and nothing is ever sent (0xEA001080 and 0xEA001084 untouched). */
u32 xo_mmio_read32le(u32 address) {
    if (in_interrupt) ++wrong;
    if (address == 0xea001094u) return queue ? 4u : 0u;
    if (address == 0xea001050u) return state | OTHER_BITS;
    if (address == 0xea001090u) {
        if (!reading) ++wrong;
        return words++ ? 0u : (0x83u | press_code[served & 1u] << 8);
    }
    ++wrong;
    return 0;
}
void xo_mmio_write32le(u32 address, u32 value) {
    if (in_interrupt) { ++wrong; return; }
    if (address == 0xea001058u) {                       /* The acknowledgement: the kept bit, or nothing. */
        if ((value != 0 && value != MESSAGE_BIT) || !xo_irq_smc_armed(0)) ++wrong;
        ++acked;
        if (mode != 1u) state &= ~value;
        return;
    }
    if (address != 0xea001094u) { ++wrong; return; }
    if (value == 4u) {
        reading = 1;
        words = 0;
    } else if (value == 0u) {
        if (reading && queue) {
            --queue;
            ++served;
        }
        reading = 0;
    } else {
        ++wrong;
    }
}

@INTERRUPT@
@SMC@

int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    if (mode == 3) irq_active = 0;
    if (mode == 6) state = 0;                           /* mode 6: nothing left from before. */
    clock_next = PERIOD;
    smc_trial();
    struct xo_smc_event event;
    u32 kept = 0;
    while (xo_smc_event(&event)) kept = kept * 0x100u + event.code;
    printf("%u %u %u %u %u %u %u %u %x %u %x %u %u %u %u %x %x %u %u %u %x %x\n", smcirq.ran, smcirq.count,
           smcirq.messages, smcirq.empty, smcirq.clocks, smcirq.cut, wrong, masked, level,
           xo_irq_smc_armed(0) | xo_irq_clock_armed(0) << 1, clock_register, restored, stops, queue, smcirq.odd_seen,
           smcirq.odd, kept, ends == takes, smcirq.acks, acked, smcirq.state_before, smcirq.state_after);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="smcirq", change=None):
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
    start = main.index("/* Row 1 of the processor's table, step 4")
    smc = main[start:main.index("/* Row 1 of the processor's table, step 5", start)]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@INTERRUPT@", interrupt).replace("@SMC@", smc),
                      encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(source), str(ROOT / "kernel/irq.c"), str(ROOT / "kernel/smc.c"), "-o", str(program)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


KEYS = ("ran count messages empty clocks cut wrong masked level armed register restored stops queue odd_seen odd kept"
        " balanced acks written before after").split()
HEX = ("level", "register", "odd", "kept", "before", "after")


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=180)
    assert not result.returncode, (result.returncode, result.stdout)
    words = result.stdout.split()
    return {k: int(w, 16) if k in HEX else int(w) for k, w in zip(KEYS, words)}


def as_xell_left_it(r):
    return r["level"] == 0x7c and r["register"] == 0x01000000 and r["restored"] == 1 and not r["armed"]


def served_well(r, old=1):
    """What was left from before answered once, then both presses served and kept for the main loop."""
    return ((r["ran"], r["count"], r["messages"], r["empty"], r["acks"], r["written"], r["cut"], r["wrong"], r["masked"],
             r["odd_seen"], r["queue"], r["kept"], r["stops"], r["after"])
            == (1, 2 + old, 2, old, 2 + old, 2 + old, 0, 0, 0, 0, 0, 0x6062, 1, 0x4)
            and r["before"] == 0x4 + old * 0x10000000 and r["balanced"] == 1 and as_xell_left_it(r))


FAULTS = [
    ("the clock not stopped first", "    }\n    xo_mmio_write32be(SMC_CLOCK, 0);            /* The clock stopped first (M75). */\n",
     "    }\n"),
    ("the messages not read", "            u32 taken = xo_smc_poll();          /* Read as the main loop always has. */\n",
     "            u32 taken = 0;\n"),
    ("not let in again",
     "        xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_ALL_IN);       /* And let in again. */\n", ""),
    ("the level not put back",
     "    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);\n"
     "    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}\n"
     "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_smc_arm(0, 0);",
     "    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}\n"
     "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_smc_arm(0, 0);"),
    ("not as XeLL left it", "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_smc_arm(0, 0);", "    xo_irq_smc_arm(0, 0);"),
    ("left armed", "    xo_irq_smc_arm(0, 0);\n", ""),
    ("a level of nobody's", "#define IRQ_ALL_IN 0x00u", "#define IRQ_ALL_IN 0x10u"),
    ("the clock coming back not ending the trial", "        if (clocks > SMC_TRIAL_CLOCKS) {", "        if (0) {"),
    ("the clock not armed with it", "    xo_irq_clock_arm(0, 1);\n    xo_irq_smc_arm(0, 1);\n", "    xo_irq_smc_arm(0, 1);\n"),
    ("not acknowledged", "            xo_mmio_write32le(SMC_IRQ_ACK, state);       /* Acknowledged, as Linux does. */\n", ""),
    ("every bit written back", "            u32 state = xo_mmio_read32le(SMC_IRQ_STATE) & SMC_IRQ_MESSAGE;\n",
     "            u32 state = xo_mmio_read32le(SMC_IRQ_STATE);\n"),
]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class SmcTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_each_press_served_once(self):
        r = play(self.program)
        self.assertTrue(served_well(r), r)
        self.assertEqual(r["clocks"], 0, r)

    def test_nothing_left_from_before(self):
        r = play(self.program, 6)
        self.assertTrue(served_well(r, old=0), r)

    def test_an_acknowledgement_that_does_nothing_ends_masked(self):
        r = play(self.program, 1)                           # What M76 saw, without acknowledging.
        self.assertEqual((r["count"], r["messages"], r["empty"], r["acks"], r["masked"], r["odd_seen"], r["odd"],
                          r["wrong"]), (5000, 0, 5000, 5000, 1, 1, 0x14, 0), r)
        self.assertTrue(as_xell_left_it(r), r)

    def test_a_clock_that_goes_on_ends_the_trial(self):
        r = play(self.program, 2)
        self.assertEqual((r["clocks"], r["cut"], r["wrong"], r["masked"], r["odd_seen"]), (3, 1, 0, 0, 0), r)
        self.assertTrue(as_xell_left_it(r), r)

    def test_nothing_without_the_timer(self):
        r = play(self.program, 3)
        self.assertEqual((r["ran"], r["count"], r["wrong"], r["stops"], r["restored"], r["level"]), (2, 0, 0, 0, 0, 0x7c), r)

    def test_a_request_of_the_clock_on_its_way_is_let_by(self):
        r = play(self.program, 4)
        self.assertEqual(r["clocks"], 1, r)
        r["clocks"] = 0
        self.assertTrue(served_well(r), r)

    def test_another_number_ends_masked(self):
        r = play(self.program, 5)
        self.assertEqual((r["count"], r["messages"], r["masked"], r["odd_seen"], r["odd"], r["wrong"]),
                         (2, 1, 1, 1, 0x58, 0), r)
        self.assertEqual(r["kept"], 0x60, r)                # The press before it, kept for the main loop.
        self.assertTrue(as_xell_left_it(r), r)

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in FAULTS:
            program = build("smcirq_fault", change)
            good = all(served_well(play(program, mode)) for mode in (0, 4)) and play(program, 2)["cut"] == 1
            self.assertFalse(good, name)


class FormTests(unittest.TestCase):
    def block(self):
        start = MAIN.index("/* Row 1 of the processor's table, step 4")
        return MAIN[start:MAIN.index("/* Row 1 of the processor's table, step 5", start)]

    def test_nothing_is_sent_to_the_controller(self):
        block = self.block()
        for word in ("xo_smc_power_off", "0xea0010", "0xEA0010", "SMC_DATA", "SMC_STATUS", "SMC_IN_"):
            self.assertNotIn(word, block)
        self.assertEqual(block.count("xo_mmio_write32be(SMC_CLOCK, "), 2)    # 0 at the start, XeLL's at the end.
        # Its state read (before, at each request, after), the kept bit written back: nothing else.
        self.assertEqual(block.count("xo_mmio_read32le("), 3)
        self.assertEqual(block.count("xo_mmio_read32le(SMC_IRQ_STATE)"), 3)
        self.assertEqual(block.count("xo_mmio_write32le("), 1)
        self.assertIn("xo_mmio_read32le(SMC_IRQ_STATE) & SMC_IRQ_MESSAGE;" + NL
                      + "            xo_mmio_write32le(SMC_IRQ_ACK, state);", block)

    def test_not_inside_the_interrupt(self):
        interrupt = MAIN[MAIN.index("void xo_interrupt(u32 vector, u32 *frame) {"):]
        interrupt = interrupt[:interrupt.index(NL + "}" + NL)]
        for word in ("SMC_IRQ", "xo_smc_", "32le"):
            self.assertNotIn(word, interrupt)

    def test_only_by_its_button(self):
        self.assertEqual(MAIN.count("smc_trial();"), 1)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_A) return XO_ACTION_SMC;", menu)
        self.assertIn("} else if (action == XO_ACTION_SMC) {" + NL + "            smcserve_stop(SMCSERVE_TRIAL);" + NL
                      + "            smcirq.ran = 3;", MAIN)


if __name__ == "__main__":
    unittest.main()
