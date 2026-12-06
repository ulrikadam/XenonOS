"""Row 1 of the processor's table, step 5 (M78, docs/EXCEPTIONS.md): the system
controller served by interrupt for as long as its switch is on.

smcserve_start, smcserve_turn and smcserve_stop of kernel/main.c, with
xo_interrupt, the real decisions of kernel/irq.c and the real reading of the
messages of kernel/smc.c, run on the PC against the model of
tests/test_smcirq.py: thread 0's controller (a level, the end of an
interrupt sets it), the clock (stopped by Linux's 0), and the system
controller, whose bit "a message has come" stays set until written back at
+0x58 and is set when the switch is turned on, as on the console. Thirty
seconds of turns, one a millisecond; the tray at 2, 5 and 20 seconds. The
model checks that the only writes are the ones the user allowed, outside
the interrupt but for its end, and that nothing is sent to the controller.
What the real controller does over minutes, only the console can say.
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
#define BRIDGE_LINES 0xea000010u
#define BRIDGE_HDD_LINE 2u
#define BRIDGE_HDD_NUMBER 0x20u
#define BRIDGE_TO_THREAD_0 0x00800180u
#define BRIDGE_WAITING 0x01400000u
enum { XO_WHITE, XO_TITLE, XO_GREEN, XO_RED, XO_AMBER, XO_GREY };
@HELPERS@
static u32 irq_active = 1, sleep_level, lines, mode;
static struct { u32 uptime_ms, remote_until; } loop;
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
static u32 wrong, takes, ends, clock_register = 0x01000000u, stops, restored, acked;
static u32 clock_asks = 1, clock_on = 1, clock_next, now_ticks;
static u32 queue, presses, other_done, none_done, reading, words, served, state = 0x10000000u;
/* The hard disk (M84): its line of the bridge, and requests made by the kernel's own commands. */
static u32 line2 = 0x01C00488u, line_writes, line_first, line_second, hdd_pending, hdd_made, hdd_total, hdd_next, hdd_every;
static u32 joined(void) { return (line2 & 0x3f00u) == 0x0100u; }
/* M86: the request XeLL leaves stays raised until the disk's state is read (M85, on the console). */
static u32 hdd_raised = 1, status_reads, hdd_cmds;
static u32 ack_then_read, level_after_ack;
/* V1.9.0: the devices' table lives with the service; never joined here (devices_join is the main loop's):
 * nothing of a device is ever touched. */
static void smcserve_turn(void);
static u32 display;
static void settings_save(void) {}
void xo_menu_set_devices(u32 wanted, u32 joined) { (void)wanted; (void)joined; }
u32 xo_menu_devices_wanted(void) { return 1; }
u32 xo_dvd_status(void) { ++wrong; return 0xffu; }
u32 xo_dvd_packets(void) { return 0; }
u32 xo_usb_irq_ack(u32 index) { (void)index; ++wrong; return 0; }
void xo_usb_irq(u32 index, u32 on) { (void)index; (void)on; ++wrong; }
u32 xo_usb_running(u32 index) { (void)index; return 0; }
u32 xo_ehci_irq_ack(void) { ++wrong; return 0; }
void xo_ehci_irq(u32 on) { (void)on; ++wrong; }
u32 xo_enet_irq_ack(void) { ++wrong; return 0; }
void xo_enet_irq(u32 on) { (void)on; ++wrong; }
u32 xo_enet_started(void) { return 0; }
void xo_gpu_blank_ack(void) { ++wrong; }
void xo_gpu_blank_irq(u32 on) { (void)on; ++wrong; }
u32 xo_gpu_blank_status(void) { ++wrong; return 0; }
u32 xo_gpu_in_blank(void) { return 0; }
u32 xo_smp_rest_main_until(u32 (*events)(void), u32 seen, u32 (*now)(void), u32 limit) {
    (void)events; (void)seen; (void)now; (void)limit; return 0;
}
#define MESSAGE_BIT 0x10000000u
#define OTHER_BITS 0x00000004u
#define PERIOD (XO_TIMEBASE_HZ / 100u)
#define PRESSES 3u
static const u32 press_at[PRESSES] = {2u * XO_TIMEBASE_HZ, 5u * XO_TIMEBASE_HZ, 20u * XO_TIMEBASE_HZ};
static const u32 press_code[PRESSES] = {0x60u, 0x62u, 0x61u};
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
static void comes_in(void) {
    if (in_interrupt || in_service || masked) return;
    if (mode == 5u && !other_done && now_ticks >= 3u * XO_TIMEBASE_HZ && 0x58u > level) {
        other_done = 1;
        deliver(0x58u);                                 /* mode 5: another number. */
    } else if (mode == 7u && !none_done && now_ticks >= 3u * XO_TIMEBASE_HZ && 0x7cu > level) {
        none_done = 1;
        deliver(0x7cu);                                 /* mode 7: the controller's "none". */
    } else if (clock_asks && 0x74u > level) {
        deliver(0x74u);
    } else if ((hdd_pending || (hdd_raised && joined())) && 0x20u > level) {
        hdd_pending = 0;
        deliver(0x20u);
    } else if ((state & MESSAGE_BIT) && 0x14u > level) {
        deliver(0x14u);
    }
}
static u32 timebase_low(void) {
    now_ticks += 50u;
    loop.uptime_ms = now_ticks / (XO_TIMEBASE_HZ / 1000u);
    if (clock_on && now_ticks >= clock_next) { clock_asks = 1; clock_next = now_ticks + PERIOD; }
    if (hdd_made < hdd_total && now_ticks >= hdd_next) {   /* A command of the kernel: the disk asks. */
        ++hdd_made;
        ++hdd_cmds;
        if (mode != 16u) hdd_raised = 0;               /* Each command reads the disk's state. */
        hdd_next = now_ticks + hdd_every;
        line2 |= 0x01400000u;
        if (joined()) hdd_pending = 1;
    }
    if (presses < PRESSES && now_ticks >= press_at[presses]) {
        ++queue;
        ++presses;
        state |= MESSAGE_BIT;
    }
    comes_in();
    return now_ticks;
}
void xo_mmio_write64be(u32 address, u32 high, u32 low) {
    if (high) ++wrong;
    if (address == 0x50008u) {
        if ((low != 0x00u && low != 0x7cu) || in_interrupt) ++wrong;
        if (level_after_ack && !ack_then_read) ++wrong;  /* Let in before the state was read again. */
        level_after_ack = 0;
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
        if (mode != 2u) {
            clock_on = 0;
            if (mode != 4u) clock_asks = 0;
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
    if (in_interrupt) ++wrong;
    if (address == 0xea000018u) return line2;
    if (address == 0xea001050u) {
        if (level_after_ack) ack_then_read = 1;
        return state | OTHER_BITS;
    }
    if (address == 0xea001094u) return queue ? 4u : 0u;
    if (address == 0xea001090u) {
        if (!reading) ++wrong;
        return words++ ? 0u : (0x83u | press_code[served % PRESSES] << 8);
    }
    ++wrong;
    return 0;
}
void xo_mmio_write32le(u32 address, u32 value) {
    if (in_interrupt) { ++wrong; return; }
    if (address == 0xea001058u) {
        if ((value != 0 && value != MESSAGE_BIT) || !xo_irq_smc_armed(0)) ++wrong;
        ++acked;
        level_after_ack = 1;
        ack_then_read = 0;
        if (mode != 1u) state &= ~value;               /* mode 1: the acknowledgement does nothing. */
        return;
    }
    if (address == 0xea000018u) {                       /* Joined (Linux's value), then given back. */
        if (value != 0x00800188u && value != 0x01C00488u) ++wrong;
        if (line_writes == 0) line_first = value;
        if (line_writes == 1) line_second = value;
        ++line_writes;
        line2 = value;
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

u32 xo_hdd_status(void) {                       /* Reading the state acknowledges what the disk raised. */
    if (in_interrupt) ++wrong;
    ++status_reads;
    if (mode != 16u) hdd_raised = 0;            /* mode 16: a request that stays raised whatever is read. */
    return mode == 18u ? 0xffu : 0x50u;         /* mode 18: no disk. */
}
u32 xo_hdd_commands(void) { return hdd_cmds; }

@INTERRUPT@
@SERVE@

int main(int argc, char **argv) {
    mode = argc > 1 ? (u32)atoi(argv[1]) : 0;
    if (mode == 3) irq_active = 0;
    if (mode == 6) state = 0;
    clock_next = PERIOD;
    if (mode == 9u) programs[0].running = 1;            /* mode 9: a program open at that moment. */
    if (mode == 15u) line2 = 0;                         /* mode 15: a line not as XeLL leaves it. */
    if (mode == 17u) irq_active = 0;                    /* mode 17: at power-on, the timer stopped. */
    if (mode == 9u || mode == 10u || mode >= 15u) smcserve_boot();     /* modes 9, 10, 15-18: at power-on (M79, M85). */
    else {
        if (mode == 12u) smcserve_hdd_start(0);         /* mode 12: the disk asked for before the service. */
        smcserve_start();
    }
    /* modes 11, 13, 14: the disk joined at 1 s; three commands from 2 s, or (14) six hundred in a second.
     * modes 10, 15, 16: joined at power-on (M85), three commands from 2 s. */
    hdd_total = mode == 14u ? 666u : (mode == 10u || mode == 11u || mode == 13u || mode == 15u || mode == 16u) ? 3u : 0u;
    hdd_every = mode == 14u ? XO_TIMEBASE_HZ / 666u : XO_TIMEBASE_HZ / 2u;
    hdd_next = 2u * XO_TIMEBASE_HZ;
    u32 joined_once = 0, released = 0;
    u32 started = smcserve.on;
    while (now_ticks < 30u * XO_TIMEBASE_HZ) {          /* Time goes on after a stop: what comes then waits. */
        u32 until = now_ticks + XO_TIMEBASE_HZ / 1000u;
        while (now_ticks < until) timebase_low();
        smcserve_turn();
        if (mode == 8u && now_ticks >= 15u * XO_TIMEBASE_HZ) smcserve_stop(SMCSERVE_TRIAL);   /* A trial asked. */
        if ((mode == 11u || mode == 13u || mode == 14u) && !joined_once && now_ticks >= XO_TIMEBASE_HZ) {
            joined_once = 1;
            smcserve_hdd_start(0);
        }
        if (mode == 13u && now_ticks >= 15u * XO_TIMEBASE_HZ) smcserve_stop(SMCSERVE_TRIAL);
        if ((mode == 11u || mode == 14u) && !released && now_ticks >= 25u * XO_TIMEBASE_HZ) { released = 1; smcserve_hdd_stop(); }
    }
    smcserve_stop(SMCSERVE_ASKED);
    struct xo_smc_event event;
    u32 kept = 0;
    while (xo_smc_event(&event)) kept = kept * 0x100u + event.code;
    printf("%u %u %u %u %u %u %u %u %u %x %u %u %x %u %x %u %u %u %x %u %u %u %u %x %x %x %u %u %u %u %u %u %u\n", started, smcserve.refused,
           smcserve.why, smcserve.requests, smcserve.acks, smcserve.messages, smcserve.doubles, smcserve.clocks,
           smcserve.odd_seen, smcserve.odd, wrong, masked, level,
           xo_irq_smc_armed(0) | xo_irq_clock_armed(0) << 1 | xo_irq_smc_serving(0) << 2 | xo_irq_hdd_armed(0) << 3,
           clock_register, restored, stops, queue, kept, ends == takes, acked, smcserve.hdd_requests, line_writes, line_first,
           line_second, line2, smcserve.hdd_refused, smcserve.hdd_back, smcserve.hdd_unusual, smcserve.hdd_at_boot,
           smcserve.hdd_absent, smcserve.hdd_idle, status_reads);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build(name="smcserve", change=None):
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
    start = main.index("/* Row 1 of the processor's table, step 5")
    serve = main[start:main.index("static void processor_page(u32 settle) {", start)]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@HELPERS@", helpers).replace("@INTERRUPT@", interrupt).replace("@SERVE@", serve),
                      encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", str(ROOT / "include"),
                             str(source), str(ROOT / "kernel/irq.c"), str(ROOT / "kernel/smc.c"), "-o", str(program)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


KEYS = ("started refused why requests acks messages doubles clocks odd_seen odd wrong masked level armed register"
        " restored stops queue kept balanced acked hdd line_writes line_first line_second line2 hdd_refused hdd_back"
        " hdd_unusual hdd_at_boot hdd_absent hdd_idle status_reads").split()
HEX = ("odd", "level", "register", "kept", "line_first", "line_second", "line2")
ASKED, MASKED, CLOCK, STORM, TRIAL = 1, 2, 3, 4, 5


def play(program, mode=0):
    result = subprocess.run([str(program), str(mode)], capture_output=True, text=True, timeout=300)
    assert not result.returncode, (result.returncode, result.stdout)
    return {k: int(w, 16) if k in HEX else int(w) for k, w in zip(KEYS, result.stdout.split())}


def as_xell_left_it(r):
    return r["level"] == 0x7c and r["register"] == 0x01000000 and r["restored"] == 1 and not r["armed"]


def served_well(r, old=1, presses=3):
    """What was left from before answered once, then each press served by interrupt, nothing else."""
    kept = {3: 0x606261, 2: 0x6062}[presses]
    return ((r["started"], r["why"], r["requests"], r["acks"], r["messages"], r["doubles"], r["wrong"], r["masked"],
             r["odd_seen"], r["queue"], r["kept"], r["stops"], r["balanced"])
            == (1, ASKED, old + presses, old + presses, presses, 0, 0, 0, 0, 0, kept, 1, 1) and as_xell_left_it(r))


FAULTS = [
    ("not acknowledged", "        xo_mmio_write32le(SMC_IRQ_ACK, state);       /* Acknowledged, as Linux does, */\n", ""),
    ("every bit written back", "    if (requests != smcserve.seen_requests) {\n        u32 state = xo_mmio_read32le(SMC_IRQ_STATE)"
     " & SMC_IRQ_MESSAGE;\n", "    if (requests != smcserve.seen_requests) {\n        u32 state = xo_mmio_read32le(SMC_IRQ_STATE);\n"),
    ("not read again before letting in", "        (void)xo_mmio_read32le(SMC_IRQ_STATE);       /* and read once more before it is let in again. */\n", ""),
    ("the messages not read", "        smcserve.messages += xo_smc_poll();\n", ""),
    ("not let in again", "    smcserve.hdd_seen = hdds;\n    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_ALL_IN);"
     "       /* And let in again. */\n", "    smcserve.hdd_seen = hdds;\n"),
    ("\"none\" not followed", " && none == smcserve.seen_none\n        && hdds == smcserve.hdd_seen && !asked) return;",
     "\n        && hdds == smcserve.hdd_seen && !asked) return;"),
    ("the clock not stopped first", "        = smcserve.seen_none = smcserve.in_second = 0;\n    xo_mmio_write32be(SMC_CLOCK, 0); ",
     "        = smcserve.seen_none = smcserve.in_second = 0;\n    "),
    ("the level not put back", "    smcserve.on = 0;\n    /* Held again first, then what was on its way, and as XeLL left it. */\n"
     "    xo_mmio_write64be(IRQ_CONTROLLER + IRQ_PRIORITY, 0, IRQ_NONE);\n", "    smcserve.on = 0;\n"),
    ("not as XeLL left it", "    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);\n    smcserve.clocks = xo_irq_clocks(0);\n",
     "    smcserve.clocks = xo_irq_clocks(0);\n"),
    ("left armed", "    xo_irq_smc_serve(0, 0);\n", ""),
    ("no count by the second", "    if (smcserve.in_second > SMCSERVE_PER_SECOND) {", "    if (0) {"),
    ("thread 0 masked, not seen", "    if (xo_irq_stopped(0)) {                    /* Another number came: thread 0 is masked, as before. */",
     "    if (0) {"),
    ("the clock coming back, not seen", "    if (clocks > SMC_TRIAL_CLOCKS) {            /* The clock keeps coming: back to the turn's reading. */",
     "    if (0) {"),
    ("the disk's line not given back", "    xo_mmio_write32le(at, smcserve.hdd_line_before);    /* Given back what it held. */\n", ""),
    ("the disk counted with the system controller",
     "    smcserve.in_second += (requests - smcserve.seen_requests) + (none - smcserve.seen_none);",
     "    smcserve.in_second += (requests - smcserve.seen_requests) + (none - smcserve.seen_none) + (hdds - smcserve.hdd_seen);"),
    ("the disk kept when the service stops",
     "    smcserve_hdd_stop();                        /* The disk's line given back too (M84). */\n", ""),
    ("the disk joined without the service", "    if (!smcserve.on) {\n        smcserve.hdd_refused = 1;",
     "    if (0) {\n        smcserve.hdd_refused = 1;"),
    ("the disk's requests not let in again", "\n        && hdds == smcserve.hdd_seen && !asked) return;", " && !asked) return;"),
    ("the disk not joined at power-on", "    smcserve_hdd_start(1);                      /* The hard disk with it (M85). */\n", ""),
    ("the disk joined before the service at power-on", "    smcserve_start();\n    smcserve_hdd_start(1);",
     "    smcserve_hdd_start(1);\n    smcserve_start();"),
    ("joined at power-on as if by LB", "    smcserve_hdd_start(1);                      /* The hard disk with it (M85). */",
     "    smcserve_hdd_start(0);"),
    ("an unusual line joined anyway", "    if ((smcserve.hdd_line_before & ~BRIDGE_WAITING) != SMCSERVE_HDD_USUAL) {", "    if (0) {"),
    ("the waiting bits not set aside", "    if ((smcserve.hdd_line_before & ~BRIDGE_WAITING) != SMCSERVE_HDD_USUAL) {",
     "    if (smcserve.hdd_line_before != SMCSERVE_HDD_USUAL) {"),
    ("the disk's state not read before joining", "    if (xo_hdd_status() == SMCSERVE_HDD_ABSENT) {", "    if (0) {"),
    ("no disk, joined anyway", "    if (xo_hdd_status() == SMCSERVE_HDD_ABSENT) {", "    if (xo_hdd_status() == SMCSERVE_HDD_ABSENT && 0) {"),
    ("requests with no command not seen",
     "    if (smcserve.hdd_on && hdds > xo_hdd_commands() - smcserve.hdd_commands_at + SMCSERVE_HDD_SLACK) {", "    if (0) {"),
    ("the commands not counted",
     "    if (smcserve.hdd_on && hdds > xo_hdd_commands() - smcserve.hdd_commands_at + SMCSERVE_HDD_SLACK) {",
     "    if (smcserve.hdd_on && hdds > SMCSERVE_HDD_SLACK) {"),
]


def disk_given_back(r, requests):
    return ((r["hdd"], r["line_writes"], r["line_first"], r["line_second"], r["line2"], r["hdd_back"], r["wrong"],
             r["hdd_idle"], r["status_reads"])
            == (requests, 2, 0x00800188, 0x01C00488, 0x01C00488, 1, 0, 0, 1))


def let_go(r):
    """M86: a request that stays raised is let go at once, the line given back, the service still on."""
    return (21 <= r["hdd"] <= 25 and (r["hdd_idle"], r["line_writes"], r["line_first"], r["line_second"], r["hdd_back"],
                                      r["wrong"], r["masked"]) == (1, 2, 0x00800188, 0x01C00488, 1, 0, 0))


def disk_good(program):
    r11, r12, r13, r14 = (play(program, m) for m in (11, 12, 13, 14))
    return (served_well(r11) and disk_given_back(r11, 3) and r11["hdd_at_boot"] == 0
            and served_well(r12) and (r12["hdd_refused"], r12["line_writes"]) == (1, 0)
            and r13["why"] == TRIAL and disk_given_back(r13, 3)
            and r14["why"] == ASKED and r14["hdd"] >= 600 and disk_given_back(r14, r14["hdd"]))


def at_power_on_good(program):
    """M85: the disk joined with the service at power-on, an unusual line left alone, XeLL's request counted."""
    r9, r10, r15, r16, r17, r18 = (play(program, m) for m in (9, 10, 15, 16, 17, 18))
    return (r9["line_writes"] == 0 and r9["started"] == 0
            and served_well(r10) and disk_given_back(r10, 3) and r10["hdd_at_boot"] == 1
            and served_well(r15) and (r15["line_writes"], r15["hdd_unusual"], r15["hdd_refused"], r15["hdd"]) == (0, 1, 0, 0)
            and served_well(r16) and let_go(r16)
            and (r17["started"], r17["refused"], r17["hdd_refused"], r17["line_writes"], r17["wrong"]) == (0, 1, 1, 0, 0)
            and served_well(r18) and (r18["line_writes"], r18["hdd_absent"], r18["status_reads"], r18["hdd"]) == (0, 1, 1, 0))


def all_good(program):
    return (served_well(play(program, 0)) and served_well(play(program, 7)) and served_well(play(program, 4))
            and play(program, 1)["why"] == STORM and play(program, 2)["why"] == CLOCK
            and play(program, 5)["why"] == MASKED and as_xell_left_it(play(program, 5)) and disk_good(program)
            and at_power_on_good(program))


@unittest.skipUnless(os.name == "nt", "a Windows program")
class ServeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def test_thirty_seconds_served(self):
        r = play(self.program)
        self.assertTrue(served_well(r), r)
        self.assertEqual((r["clocks"], r["acked"]), (0, 4), r)

    def test_nothing_left_from_before(self):
        self.assertTrue(served_well(play(self.program, 6), old=0), play(self.program, 6))

    def test_the_controllers_none_is_followed(self):
        self.assertTrue(served_well(play(self.program, 7)), play(self.program, 7))

    def test_a_request_of_the_clock_on_its_way(self):
        r = play(self.program, 4)
        self.assertEqual(r["clocks"], 1, r)
        self.assertTrue(served_well(r), r)

    def test_an_acknowledgement_that_does_nothing_stops_it(self):
        r = play(self.program, 1)
        self.assertEqual((r["why"], r["wrong"], r["masked"]), (STORM, 0, 0), r)
        self.assertEqual(r["requests"], 201, r)        # The one too many: seen, not served.
        self.assertTrue(as_xell_left_it(r), r)

    def test_a_clock_that_goes_on_stops_it(self):
        r = play(self.program, 2)
        self.assertEqual((r["why"], r["clocks"], r["wrong"], r["masked"]), (CLOCK, 3, 0, 0), r)
        self.assertTrue(as_xell_left_it(r), r)

    def test_another_number_stops_it(self):
        r = play(self.program, 5)
        self.assertEqual((r["why"], r["masked"], r["odd_seen"], r["odd"], r["wrong"]), (MASKED, 1, 1, 0x58, 0), r)
        self.assertEqual((r["messages"], r["kept"]), (1, 0x60), r)
        self.assertTrue(as_xell_left_it(r), r)

    def test_a_trial_stops_it_first(self):
        r = play(self.program, 8)
        self.assertEqual((r["why"], r["messages"], r["queue"], r["wrong"]), (TRIAL, 2, 1, 0), r)
        self.assertTrue(as_xell_left_it(r), r)

    def test_at_power_on(self):
        r = play(self.program, 10)
        self.assertTrue(served_well(r), r)
        r = play(self.program, 9)
        self.assertEqual((r["started"], r["refused"], r["wrong"], r["stops"], r["restored"], r["level"], r["line_writes"]),
                         (0, 0, 0, 0, 0, 0x7c, 0), r)

    def test_the_disk_joined_at_power_on(self):
        r = play(self.program, 10)
        self.assertTrue(served_well(r) and disk_given_back(r, 3), r)
        self.assertEqual(r["hdd_at_boot"], 1, r)

    def test_the_request_xell_left_is_acknowledged_first(self):
        # Modes 10, 11: XeLL's request raised (as on the console in M85), the state read once before joining.
        for mode in (10, 11):
            r = play(self.program, mode)
            self.assertTrue(served_well(r) and disk_given_back(r, 3), r)

    def test_a_request_that_stays_raised_is_let_go(self):
        r = play(self.program, 16)
        self.assertTrue(served_well(r) and let_go(r), r)

    def test_no_disk_nothing_joined(self):
        r = play(self.program, 18)
        self.assertEqual((r["line_writes"], r["hdd_absent"], r["status_reads"], r["hdd"], r["wrong"]), (0, 1, 1, 0, 0), r)
        self.assertTrue(served_well(r), r)

    def test_an_unusual_line_is_left_alone(self):
        r = play(self.program, 15)
        self.assertEqual((r["line_writes"], r["line2"] & ~0x01400000, r["hdd_unusual"], r["hdd"], r["wrong"]), (0, 0, 1, 0, 0), r)
        self.assertTrue(served_well(r), r)

    def test_no_disk_at_power_on_without_the_service(self):
        r = play(self.program, 17)
        self.assertEqual((r["started"], r["refused"], r["hdd_refused"], r["line_writes"], r["wrong"]), (0, 1, 1, 0, 0), r)

    def test_the_disk_joined_then_given_back(self):
        r = play(self.program, 11)
        self.assertTrue(served_well(r) and disk_given_back(r, 3), r)

    def test_the_disk_only_with_the_service(self):
        r = play(self.program, 12)
        self.assertEqual((r["hdd_refused"], r["line_writes"], r["wrong"]), (1, 0, 0), r)
        self.assertTrue(served_well(r), r)

    def test_a_trial_gives_the_disk_back(self):
        r = play(self.program, 13)
        self.assertEqual(r["why"], TRIAL, r)
        self.assertTrue(disk_given_back(r, 3), r)

    def test_many_reads_are_no_storm(self):
        r = play(self.program, 14)
        self.assertEqual((r["why"], r["masked"]), (ASKED, 0), r)
        self.assertGreaterEqual(r["hdd"], 600, r)
        self.assertTrue(disk_given_back(r, r["hdd"]), r)

    def test_nothing_without_the_timer(self):
        r = play(self.program, 3)
        self.assertEqual((r["started"], r["refused"], r["wrong"], r["stops"], r["restored"], r["level"]),
                         (0, 1, 0, 0, 0, 0x7c), r)

    def test_each_rule_taken_out_is_noticed(self):
        self.assertTrue(all_good(self.program))
        for name, *change in FAULTS:
            self.assertFalse(all_good(build("smcserve_fault", change)), name)


class FormTests(unittest.TestCase):
    def block(self):
        start = MAIN.index("/* Row 1 of the processor's table, step 5")
        return MAIN[start:MAIN.index("static void processor_page(u32 settle) {", start)]

    def test_nothing_is_sent_to_the_controller(self):
        block = self.block()
        for word in ("xo_smc_power_off", "0xea0010", "0xEA0010", "SMC_DATA", "SMC_STATUS", "SMC_IN_"):
            self.assertNotIn(word, block)
        # The acknowledgement, and the disk's line of the bridge joined then given back (M84); since V1.9.0 the
        # devices' lines joined then given back (tests/test_v190.py): nothing else.
        self.assertEqual(block.count("xo_mmio_write32le("), 5)
        self.assertEqual(block.count("xo_mmio_write32le(SMC_IRQ_ACK, state)"), 1)
        self.assertEqual(block.count("xo_mmio_write32le(at, "), 3)
        self.assertEqual(block.count("xo_mmio_write32le(BRIDGE_LINES + 4u * kind->line, "), 1)
        # V1.9.1: and, read only, the PCI command and state of the ordinary USB controllers and of the chip.
        self.assertEqual(block.count("xo_mmio_read32le("),
                         block.count("xo_mmio_read32le(SMC_IRQ_STATE)") + block.count("xo_mmio_read32le(at)")
                         + block.count("xo_mmio_read32le(which == DEVICE_OHCI0 ? DEVICE_PCI_OHCI0 : DEVICE_PCI_OHCI1)")
                         + block.count("xo_mmio_read32le(DEVICE_PCI_GPU)"))
        self.assertIn("xo_mmio_write32le(SMC_IRQ_ACK, state);       /* Acknowledged, as Linux does, */" + NL
                      + "        (void)xo_mmio_read32le(SMC_IRQ_STATE);", block)

    def test_by_its_switch_and_once_at_power_on(self):
        # The switch, smcserve_boot and, since M128, the drive's trial giving back what ran before it.
        self.assertEqual(MAIN.count("smcserve_start();"), 3)
        run = function(MAIN, "static void disc_trial_run(void) {")
        self.assertIn("    if (service) {                              /* As it ran before: as Y, then LB, would start"
                      " it again. */" + NL + "        smcserve_start();" + NL + "        if (joined) smcserve_hdd_start(0);",
                      run)
        self.assertEqual(MAIN.count("smcserve_boot();"), 1)
        self.assertIn("if (!smcserve_boot_done && vm_boot_done && !action && xo_menu_screen() == XO_MENU_MAIN" + NL
                      + "            && loop.uptime_ms >= 10000u) {", MAIN)
        boot = function(MAIN, "static void smcserve_boot(void) {")
        self.assertLess(boot.index("smcserve_boot_done = 1;"), boot.index("smcserve_start();"))
        self.assertLess(boot.index("programs_open()"), boot.index("smcserve_start();"))
        self.assertIn("} else if (action == XO_ACTION_SMC_SERVE) {" + NL + "            if (smcserve.on) smcserve_stop("
                      "SMCSERVE_ASKED);" + NL + "            else smcserve_start();", MAIN)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (pressed & XO_PAD_Y) return XO_ACTION_SMC_SERVE;", menu)

    def test_the_disk_by_lb_and_once_at_power_on(self):
        self.assertEqual(MAIN.count("smcserve_hdd_start(0);"), 2)          # LB; the drive's trial, if it was joined.
        self.assertEqual(MAIN.count("smcserve_hdd_start(1);"), 1)          # smcserve_boot, right after the service.
        self.assertEqual(MAIN.count("smcserve_hdd_start("), 4)
        boot = function(MAIN, "static void smcserve_boot(void) {")
        self.assertLess(boot.index("programs_open()"), boot.index("smcserve_start();"))
        self.assertLess(boot.index("smcserve_start();"), boot.index("smcserve_hdd_start(1);"))
        start = function(MAIN, "static void smcserve_hdd_start(u32 at_boot) {")
        joined = start.index("xo_mmio_write32le(at, BRIDGE_TO_THREAD_0")
        self.assertLess(start.index("if (!smcserve.on) {"), start.index("xo_mmio_read32le(at)"))
        self.assertLess(start.index("SMCSERVE_HDD_USUAL"), joined)
        self.assertLess(start.index("xo_irq_hdd_serve(0, 1);"), joined)
        self.assertLess(start.index("SMCSERVE_HDD_USUAL"), start.index("xo_hdd_status()"))       # M86.
        self.assertLess(start.index("xo_hdd_status()"), joined)
        self.assertLess(start.index("smcserve.hdd_commands_at = xo_hdd_commands();"), joined)
        self.assertIn("#define SMCSERVE_HDD_SLACK 20u", MAIN)
        hdd = (ROOT / "kernel/hdd.c").read_text(encoding="utf-8")
        self.assertEqual(hdd.count("++commands;"), 3)                      # Before each of its commands (M88: three).
        self.assertEqual(hdd.count("commands += count;"), 2)               # M94: a request for each sector of a run.
        self.assertEqual(hdd.count("xo_mmio_write8(COMMAND, "), 5)              # M94: read and write of several sectors too.
        self.assertIn("u32 xo_hdd_status(void) { return xo_mmio_read8(STATUS); }", hdd)
        self.assertIn("#define SMCSERVE_HDD_USUAL 0x00800488u", MAIN)

    def test_each_turn_and_the_turns_own_reading_waits(self):
        step = function(MAIN, "static void step(void) {")
        self.assertLess(step.index("smcserve_turn();"), step.index("smc_listen();"))
        self.assertIn("if (!smcserve.on) xo_smc_poll();", function(MAIN, "static void smc_listen(void) {"))

    def test_each_trial_stops_it_first(self):
        for action in ("XO_ACTION_SIGNAL", "XO_ACTION_CLOCK", "XO_ACTION_SMC"):
            branch = MAIN[MAIN.index("} else if (action == %s) {" % action):]
            branch = branch[:branch.index("} else if", 10)]
            self.assertIn("smcserve_stop(SMCSERVE_TRIAL);", branch.split(NL)[1], action)


if __name__ == "__main__":
    unittest.main()
