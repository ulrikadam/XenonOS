"""The next devices: the disc drive served by interrupt, a trial (M128, V1.3.0,
docs/EXCEPTIONS.md).

disc_trial and xo_interrupt of kernel/main.c, with the real decisions of
kernel/irq.c, run on the PC against a model: thread 0's controller (a level,
the end of an interrupt sets it), the bridge's line of the drive (it keeps
what is written, as M80 showed for the disk's; a request of the drive sets
its bits 0x01400000 and reaches thread 0 only once the line is joined to
it), the controller keeping one request until it is taken, the clock
(stopped by Linux's 0), the system controller (which must stay held at level
0x14), and a drive that leaves a request raised from power-on until its
state is read (as the hard disk did in M85), whose packets raise its
interrupt, or do not, or whose every request is seen twice, with or without
a disc. Checked: the only writes are those allowed (level 0x14 then 0x7C,
line 1 joined then given back, the clock stopped then as XeLL left it, 0x74
to end), only the driver's commands are asked, the state is read once before
the line is joined, nothing is touched inside the interrupt, every request
is counted, and nothing at all is done when the line is not as XeLL leaves
it or no drive answers. What the real drive does, only the console can say.
"""
import os
import re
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
#include "dvd.h"
#define XO_NETLOG_WIDTH 100u
#define BRIDGE_LINES 0xea000010u
@BRIDGE@
enum { XO_WHITE, XO_TITLE, XO_GREEN, XO_RED, XO_AMBER, XO_GREY };
@HELPERS@
static u32 irq_active = 1, sleep_level, lines, mode;
static void step(void) {}
void xo_delay_ms(u32 ms) { (void)ms; }
void xo_netlog_line(const char *line) { if (strlen(line) >= XO_NETLOG_WIDTH) exit(7); ++lines; }
u32 xo_user_frames[XO_VM_THREADS][32];
volatile u32 xo_vm_program[XO_VM_THREADS];
void xo_user_exit(u32 code) { (void)code; exit(9); }
void xo_cpu_pause_resume(void) {}
void xo_cpu_dec_set(u32 ticks) { (void)ticks; }
u32 xo_cpu_dec_get(void) { return 0; }
void xo_cpu_hdec_set(u32 ticks) { (void)ticks; }

/* ---- thread 0's controller, the clock, the system controller, the drive */
static u32 level = 0x7c, waiting = 0x7c, in_service, in_interrupt, masked;
static u32 wrong, takes, ends, clock_register = 0x01000000u, stops, restored, line_writes, line_first, line_second;
static u32 clock_asks = 1, clock_on = 1, clock_next, now_ticks;
static u32 line1 = 0x01C00489u, raised = 1, drive_pending, echo_pending, other_done, commands_seen, bad_sector;
static u32 packets, status_reads, joined_at_status = 9;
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
static u32 joined(void) { return (line1 & 0x3f00u) == 0x0100u; }    /* The line's target: thread 0. */
static void comes_in(void) {
    if (in_interrupt || in_service || masked) return;
    if (mode == 6u && commands_seen >= 3u && !other_done && 0x58u > level) {
        other_done = 1;
        deliver(0x58u);                                 /* mode 6: another number. */
    } else if (clock_asks && 0x74u > level) {
        deliver(0x74u);
    } else if ((drive_pending || echo_pending || (raised && joined())) && 0x24u > level) {
        if (drive_pending) {
            drive_pending = 0;
            if (mode == 2u) echo_pending = 1;           /* mode 2: each request seen twice. */
        } else if (echo_pending) {
            echo_pending = 0;
        }                                               /* What stays raised comes again each time (M85). */
        deliver(0x24u);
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
        if (level != 0x7cu || xo_irq_dvd_armed(0)) ++wrong;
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
    if (address != 0xea000014u || in_interrupt) { ++wrong; return 0; }
    return line1;
}
void xo_mmio_write32le(u32 address, u32 value) {
    if (address != 0xea000014u || in_interrupt) { ++wrong; return; }
    if (line_writes == 0) line_first = value;
    if (line_writes == 1) line_second = value;
    ++line_writes;
    line1 = value;
}
u32 xo_mmio_read8(u32 address) { (void)address; ++wrong; return 0; }
void xo_mmio_write8(u32 address, u32 value) { (void)address; (void)value; ++wrong; }
/* The driver: its state read (which acknowledges what the drive raised),
 * its packets (each raises the drive's request, mode 1: none), a READ
 * refused without a disc followed by REQUEST SENSE (mode 7). */
u32 xo_dvd_status(void) {
    if (in_interrupt) ++wrong;
    ++status_reads;
    joined_at_status = joined();
    raised = 0;
    return mode == 10u ? 0xffu : 0x50u;                 /* mode 10: no drive. */
}
static void packet(void) {
    ++packets;
    if (mode != 1u) {
        line1 |= 0x01400000u;
        if (joined()) drive_pending = 1;
    }
    for (u32 k = 0; k < 20u; ++k) timebase_low();
    raised = 0;                                         /* Its waits read the state. */
}
static u32 command(u32 read) {
    if (in_interrupt) ++wrong;
    ++commands_seen;
    packet();
    if (read && mode == 7u) {                           /* mode 7: no disc. */
        packet();
        return XO_DVD_NO_DISC;
    }
    return XO_DVD_OK;
}
u32 xo_dvd_probe(void) { return command(0); }
u32 xo_dvd_read(u32 sector, u8 *out) {
    if (!out || sector != 16u) ++bad_sector;
    return command(1);
}
u32 xo_dvd_packets(void) { return packets; }

@INTERRUPT@
@BLOCK@

int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    if (mode == 8) irq_active = 0;
    if (mode == 9) line1 = 0x01C01089u;                 /* mode 9: aimed elsewhere, not as XeLL leaves it. */
    clock_next = PERIOD;
    disc_trial();
    printf("%u %u %u %u %u %u", discirq.ran, discirq.commands, discirq.good, discirq.no_disc, discirq.packets,
           discirq.count);
    for (u32 i = 0; i < DISC_TRIAL_COMMANDS; ++i) printf(" %u", discirq.per[i]);
    printf(" %u %u %u %u %u %x %u %u %x %u %x %u %u %u %x %x %x %u %u %u %u %u %u %x\n", discirq.after, discirq.clocks,
           discirq.cut, discirq.stopped != 0, discirq.odd_seen, discirq.odd, wrong, masked, level,
           xo_irq_dvd_armed(0) | xo_irq_clock_armed(0) << 1, clock_register, restored, stops, line_writes, line_first,
           line_second, discirq.line_restored, discirq.back, bad_sector, ends == takes, status_reads, joined_at_status,
           commands_seen, discirq.line_joined);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def block(text):
    start = text.index("/* ---- the next devices: the disc drive served by interrupt, a trial ----")
    return text[start:text.index("/* What the screen says after it, in a little note. */", start)]


def build(name="discirq", change=None):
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
    bridge = NL.join(re.findall(r"^#define (?:BRIDGE_TO_THREAD_0|BRIDGE_WAITING) .*$", main, re.M))
    start = main.index("u8 xo_irq_frames[")
    interrupt = main[start:main.index(NL + "}" + NL, main.index("void xo_interrupt(u32 vector, u32 *frame) {")) + 3]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@BRIDGE@", bridge).replace("@HELPERS@", helpers)
                      .replace("@INTERRUPT@", interrupt).replace("@BLOCK@", block(main)), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(source), str(ROOT / "kernel/irq.c"), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


KEYS = (["ran", "commands", "good", "no_disc", "packets", "count"] + ["per%d" % i for i in range(9)]
        + "after clocks cut stopped odd_seen odd wrong masked level armed register restored stops line_writes"
          " line_first line_second line_restored back bad_sector balanced status_reads joined_at_status"
          " commands_seen line_joined".split())
HEX = ("odd", "level", "register", "line_first", "line_second", "line_restored", "line_joined")


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=120)
    assert not result.returncode, (result.returncode, result.stdout)
    return {k: int(w, 16) if k in HEX else int(w) for k, w in zip(KEYS, result.stdout.split())}


def as_before(r):
    return ((r["level"], r["armed"], r["register"], r["restored"], r["stops"], r["line_writes"], r["line_first"],
             r["line_second"], r["line_restored"], r["back"], r["bad_sector"], r["status_reads"],
             r["joined_at_status"], r["line_joined"])
            == (0x7c, 0, 0x01000000, 1, 1, 2, 0x00800189, 0x01C00489, 0x01C00489, 1, 0, 1, 0, 0x00800189))


def served(r, each=1):
    return ((r["ran"], r["commands"], r["good"], r["no_disc"], r["packets"], r["count"], r["cut"], r["stopped"],
             r["odd_seen"], r["wrong"], r["masked"], r["balanced"], r["after"])
            == (1, 9, 9, 0, 9, 9 * each, 0, 0, 0, 0, 0, 1, 0)
            and all(r["per%d" % i] == each for i in range(9)) and as_before(r))


def without_disc(r):
    return ((r["ran"], r["commands"], r["good"], r["no_disc"], r["packets"], r["count"], r["per0"], r["wrong"],
             r["masked"], r["balanced"]) == (1, 9, 1, 8, 17, 17, 1, 0, 0, 1)
            and all(r["per%d" % i] == 2 for i in range(1, 9)) and as_before(r))


def nothing_done(r, ran, status_reads):
    return ((r["ran"], r["wrong"], r["stops"], r["line_writes"], r["level"], r["register"], r["commands_seen"],
             r["status_reads"], r["armed"]) == (ran, 0, 0, 0, 0x7c, 0x01000000, 0, status_reads, 0))


FAULTS = [
    ("a level that lets the system controller in", "#define IRQ_DISC_IN 0x14u", "#define IRQ_DISC_IN 0x10u"),
    ("another device's number on the line", "#define BRIDGE_DISC_NUMBER 0x24u", "#define BRIDGE_DISC_NUMBER 0x20u"),
    ("the line not joined to thread 0",
     "    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0 | (BRIDGE_DISC_NUMBER / 4u));   /* Joined to thread 0, Linux's value. */\n",
     ""),
    ("the line not given back", "    xo_mmio_write32le(at, discirq.line_before);     /* Given back what it held. */\n", ""),
    ("Linux's 0 instead of the line's own value",
     "    xo_mmio_write32le(at, discirq.line_before);     /* Given back what it held. */\n",
     "    xo_mmio_write32le(at, 0);\n"),
    ("the line not checked first", "    if ((discirq.line_before & ~BRIDGE_WAITING) != DISC_LINE_USUAL) {", "    if (0) {"),
    ("no drive not seen", "    if (discirq.status == DISC_ABSENT) {", "    if (0) {"),
    ("the state not read before joining", "    discirq.status = xo_dvd_status();", "    discirq.status = 0x50u;"),
    ("the clock not stopped first", "    xo_mmio_write32be(SMC_CLOCK, 0);            /* The clock stopped first (M75, M76). */\n"
     "    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}\n"
     "    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0", "    xo_mmio_write32le(at, BRIDGE_TO_THREAD_0"),
    ("the level not put back",
     "    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);\n"
     "    for (u32 begin = timebase_low(); timebase_low() - begin < XO_TIMEBASE_HZ / 100u;) {}\n"
     "    discirq.line_end", "    discirq.line_end"),
    ("the clock not as XeLL left it", "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    xo_irq_dvd_arm(0, 0);\n",
     "    xo_irq_dvd_arm(0, 0);\n"),
    ("left armed", "    xo_irq_dvd_arm(0, 0);\n", ""),
    ("no letting in again after a command", "#define DISC_TRIAL_DRAINS 4u", "#define DISC_TRIAL_DRAINS 0u"),
    ("the clock coming back not seen", "        if (xo_irq_clocks(0) > SMC_TRIAL_CLOCKS) {\n            discirq.cut = 1;",
     "        if (0) {\n            discirq.cut = 1;"),
]


def all_good(program):
    return (served(play(program, 0)) and served(play(program, 2), each=2) and served(play(program, 3))
            and served(play(program, 4)) and play(program, 5)["cut"] == 1 and without_disc(play(program, 7))
            and nothing_done(play(program, 9), 3, 0) and nothing_done(play(program, 10), 4, 1))


@unittest.skipUnless(os.name == "nt", "a Windows program")
class DiscTrialTests(unittest.TestCase):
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

    def test_without_a_disc_each_refusal_and_its_question(self):
        r = play(self.program, 7)
        self.assertTrue(without_disc(r), r)

    def test_nothing_without_the_timer(self):
        r = play(self.program, 8)
        self.assertTrue(nothing_done(r, 2, 0), r)

    def test_a_line_not_as_xell_leaves_it_is_left_alone(self):
        r = play(self.program, 9)
        self.assertTrue(nothing_done(r, 3, 0), r)

    def test_no_drive_nothing_written(self):
        r = play(self.program, 10)
        self.assertTrue(nothing_done(r, 4, 1), r)

    def test_each_rule_taken_out_is_noticed(self):
        self.assertTrue(all_good(self.program))
        for name, *change in FAULTS:
            self.assertFalse(all_good(build("discirq_fault", change)), name)


class FormTests(unittest.TestCase):
    def test_nothing_written_to_the_drive(self):
        trial = function(MAIN, "static void disc_trial(void) {")
        for word in ("write8", "0xea0012", "0xea0013", "xo_dvd_set_speed", "xo_dvd_toc", "xo_dvd_read_audio",
                     "xo_dvd_read_many", "xo_hdd_"):
            self.assertNotIn(word, trial)
        self.assertEqual(trial.count("xo_dvd_probe()"), 1)
        self.assertEqual(trial.count("xo_dvd_read("), 1)
        self.assertEqual(trial.count("xo_dvd_status()"), 1)
        self.assertEqual(trial.count("xo_mmio_write32le("), 2)
        self.assertLess(trial.index("xo_dvd_status()"), trial.index("xo_mmio_write32le("))

    def test_only_by_its_question(self):
        self.assertEqual(MAIN.count("disc_trial();"), 1)
        self.assertEqual(MAIN.count("disc_trial_run();"), 1)
        self.assertIn("} else if (action == XO_ACTION_DISC_IRQ) {" + NL
                      + "            disc_trial_run();                   /* Confirmed on screen (M128). */", MAIN)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertEqual(menu.count("return XO_ACTION_DISC_IRQ;"), 1)
        ask = menu[menu.index("    case XO_MENU_ASK_DISC_IRQ:\n        if (pressed"):]
        self.assertLess(ask.index("if (pressed & XO_PAD_A) {"), ask.index("return XO_ACTION_DISC_IRQ;"))

    def test_refused_first_then_everything_as_it_ran(self):
        run = function(MAIN, "static void disc_trial_run(void) {")
        self.assertIn("if (programs_open() || loop.remote_until) {", run)
        self.assertLess(run.index("if (programs_open() || loop.remote_until) {"), run.index("smcserve_stop("))
        self.assertLess(run.index("smcserve_stop(SMCSERVE_TRIAL);"), run.index("disc_trial();"))
        self.assertLess(run.index("xo_dvd_on_idle(0);"), run.index("disc_trial();"))
        self.assertLess(run.index("disc_trial();"), run.index("xo_dvd_on_idle(disc_idle);"))
        self.assertLess(run.index("xo_dvd_on_idle(disc_idle);"), run.index("smcserve_start();"))
        self.assertEqual(run.count("loop.working++;"), 1)
        self.assertEqual(run.count("loop.working--;"), 1)
        self.assertIn("if (joined) smcserve_hdd_start(0);", run)

    def test_never_at_power_on(self):
        # Its one call is the action's branch (test_only_by_its_question); nothing run at power-on calls it.
        for name in ("smcserve_boot", "vm_boot", "irq_boot", "ata_prepare", "boot_log"):
            body = function(MAIN, "static void %s(void) {" % name)
            self.assertFalse("disc_trial" in body, name)


if __name__ == "__main__":
    unittest.main()
