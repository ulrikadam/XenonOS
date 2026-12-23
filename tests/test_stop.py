"""A program that is asked to stop has three seconds (attend_program in
kernel/main.c, taken as it stands and run on the PC).

From M29 to M64 it was given up at once, one time out of two: the start of
the three seconds was noted one millisecond ahead when the milliseconds
were even, and the next turn's subtraction went below zero. Nothing ran
this function outside the console (docs/VALIDATION.md).

Time, thread 0's turn and the program are played here, so the stop is asked
for at each of a thousand milliseconds in turn. The real threads, the
timer and the panel only exist on the console.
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
GIVEN_UP = 0xfffffffe
RESUME, STOP, KEEP, SWITCH = range(4)

SOURCE = r'''
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32;
typedef unsigned long long u64;
#define XO_SMP_ASK_VALUES 6u
#define XO_PAD_GUIDE 0x400u
#define CALL_GFX_PRESENT 13u                      /* V1.23.2: answered before it is done; never asked here. */
enum { LOST_PROGRAM, LOST_TASK, LOST_MEMBER };
static struct { u32 uptime_ms, app_stop, app_lost; } loop;
static struct { u32 stop; } programs[2];
static u32 serving = 77, lost_why, turn_us, panel, asks_always, in_a_row;
#define PROGRAM 1u                                 /* The other one must not be touched. */
static u64 now_us, stop_at_us, asked_us, slow_us, answers, turns;
static u32 asked_to_stop;
static u32 xo_smp_asked(u32 p, u32 *call, u32 *values) {
    (void)call; (void)values;
    if (p != PROGRAM) exit(7);
    return asks_always;                            /* It never stops asking, or never asks. */
}
static void xo_smp_answer(u32 p, u32 answer) {
    (void)answer;
    if (p != PROGRAM || serving != PROGRAM) exit(5);    /* Whose memory is lent is known by then. */
    ++answers;
    if (++in_a_row > 1000000u) exit(4);                 /* The kernel has no turn any more. */
}
static u32 serve(u32 call, const u32 *values) { (void)call; (void)values; return 0; }
static u32 xo_smp_done(u32 helper, u32 *result) {
    if (helper != 3u) exit(9);
    if (!asked_to_stop || !programs[PROGRAM].stop || now_us - asked_us < slow_us) return 0;
    *result = 1234;
    return 1;
}
static void step(void) {
    ++turns;
    in_a_row = 0;
    now_us += turn_us;
    loop.uptime_ms = (u32)(now_us / 1000u);
    if (!panel && now_us >= stop_at_us) loop.app_stop = 1;          /* The four buttons. */
}
static u32 pad_buttons(void) { return panel && now_us >= stop_at_us ? XO_PAD_GUIDE : 0; }
enum { PANEL_RESUME, PANEL_STOP, PANEL_KEEP, PANEL_SWITCH, PANEL_PAUSE, PANEL_NEXT, PANEL_PREVIOUS };
enum { XO_ORDER_NONE, XO_ORDER_PAUSE };         /* V1.17.0: the player's orders, never chosen here. */
static struct { u32 orders; } opened[2];
static u32 choice = PANEL_STOP;
static u32 program_panel(u32 p, u32 helper) { if (p != PROGRAM || helper != 3u) exit(7); return choice; }
static u32 quit_confirmed(u32 p, u32 helper) { (void)p; (void)helper; return 1; }     /* V1.27.0: "Oui". */
static void serve_behind(void) {}                  /* No other program here (tests/test_kept.py). */
static void wifi_retry_in_program(void) {}         /* V1.46.0: the Wi-Fi joined again for a program: not here. */
static void ahead_turn(void) {}                    /* V1.82.4: the disc read ahead: not here. */
static void film_pending_show(void) {}             /* V1.82.8: a picture kept for the blank: not here. */
static u32 film_pending_due(void) { return 1; }    /* V1.83.1: nor its blank. */
static void g3d_let_go(void) {}                    /* V1.23.0: no 3D here (tests/test_kept.py). */
#define CALL_FILM_SHOW 999u                        /* V1.25.0: never asked here (tests/test_v1250.py). */
static u32 game_keeps(u32 p) { (void)p; return 0; }      /* V1.32.0: no game here (tests/test_v1320.py). */
#define XO_ORDER_QUIT 5u
static void xo_netlog_line(const char *line) { (void)line; }
static struct { u32 on, pending; } film;
static void film_let_go(void) {}
static u32 behind_now(u32 program, u32 *leave) { (void)program; (void)leave; return 0; }   /* V1.88.0: B. */
static void xo_smp_ask_stop(u32 p, u32 stop) {
    if (p != PROGRAM) exit(7);
    if (stop && !asked_to_stop) { asked_to_stop = 1; asked_us = now_us; }
}
@FUNCTION@
/* slow_us turn_us first_ms panel asks_always [choice] -> given up, stopped, kept, wrong, the shortest and longest wait before
 * giving up (us). wrong: what was found wrong, the requests answered for each turn of the kernel's included */
int main(int argc, char **argv) {
    u32 given_up = 0, stopped = 0, kept = 0, wrong = 0;
    u64 least = ~0ull, most = 0, first = strtoull(argv[3], 0, 0);
    if (argc != 6 && argc != 7) return 8;
    if (argc == 7) choice = (u32)atoi(argv[6]);
    slow_us = strtoull(argv[1], 0, 0);
    turn_us = (u32)atoi(argv[2]);
    panel = (u32)atoi(argv[4]);
    asks_always = (u32)atoi(argv[5]);
    for (u64 ms = first; ms < first + 1000u; ++ms) {
        stop_at_us = ms * 1000u;
        now_us = stop_at_us - 3u * turn_us;
        asked_us = 0;
        asked_to_stop = programs[PROGRAM].stop = loop.app_stop = loop.app_lost = 0;
        lost_why = 99;
        loop.uptime_ms = (u32)(now_us / 1000u);
        u32 leave = 99, result = attend_program(PROGRAM, 3, &leave);
        if (programs[0].stop) exit(6);
        if (leave == PANEL_KEEP || leave == PANEL_SWITCH) {
            /* Sent behind at the guide button: neither stopped nor given up, and at once. */
            ++kept;
            wrong += leave != choice || result || asked_to_stop || programs[PROGRAM].stop || loop.app_stop
                     || loop.app_lost || lost_why != 99u || now_us < stop_at_us || now_us > stop_at_us + 2u * turn_us;
            continue;
        }
        wrong += leave != PANEL_RESUME;
        u64 waited = now_us - asked_us;
        if (result == 0xfffffffeu) {
            ++given_up;
            wrong += loop.app_lost != 3u || lost_why != LOST_PROGRAM;
            if (waited < least) least = waited;
            if (waited > most) most = waited;
        } else {
            ++stopped;
            wrong += result != 1234u || loop.app_lost || lost_why != 99u || waited < slow_us;
        }
    }
    /* 256 before each turn, and before each end found (no turn follows it). */
    wrong += answers != 256ull * asks_always * (turns + stopped);
    printf("%u %u %u %u %llu %llu", given_up, stopped, kept, wrong, given_up ? least : 0, most);
    return 0;
}
'''


def build(name, change=None):
    start = MAIN.index("static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
    function = MAIN[start:MAIN.index(NL + "}" + NL, start) + 3]
    if change:
        assert function.count(change[0]) == 1, change[0]
        function = function.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@FUNCTION@", function), encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stderr
    return program


def play(program, slow_us, turn_us=50, first_ms=10000, panel=0, asks=0, choice=STOP):
    result = subprocess.run([str(program), str(slow_us), str(turn_us), str(first_ms), str(panel),
                             str(asks), str(choice)],
                            capture_output=True, text=True, timeout=120)
    assert not result.returncode, (result.returncode, result.stdout)
    given_up, stopped, kept, wrong, least, most = map(int, result.stdout.split())
    assert given_up + stopped + kept == 1000 and not wrong, result.stdout
    assert kept == (1000 if choice in (KEEP, SWITCH) else 0), result.stdout
    return given_up, least, most


@unittest.skipUnless(os.name == "nt", "a Windows program")
class StopTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build("stop")

    def test_a_program_that_stops_in_time_is_never_given_up(self):
        for slow in (0, 100, 1000, 10000, 500000, 2990000):
            for panel in (0, 1):
                self.assertEqual(play(self.program, slow, panel=panel)[0], 0, (slow, panel))

    def test_one_that_does_not_is_given_up_after_three_seconds(self):
        for slow in (3100000, 10 ** 12):                            # A little too late, or never.
            given_up, least, most = play(self.program, slow)
            self.assertEqual(given_up, 1000)
            self.assertGreaterEqual(least, 2999000)                 # Milliseconds: up to one is already gone.
            self.assertLessEqual(most, 3000000 + 2 * 50)

    def test_turns_of_any_length_and_the_first_moments(self):
        for turn in (1, 7, 999, 1000, 1001, 2500):
            # Short turns: fewer cases would be as good, but a whole second of them covers both kinds of milliseconds.
            slow = 20000 if turn > 1 else 2000
            self.assertEqual(play(self.program, slow, turn_us=turn)[0], 0, turn)
        self.assertEqual(play(self.program, 10000, first_ms=1)[0], 0)           # Just after the start, near zero.
        given_up, least, most = play(self.program, 10 ** 12, first_ms=1)
        self.assertEqual((given_up, least >= 2999000, most <= 3000100), (1000, True, True))

    def test_a_program_that_never_stops_asking_is_stopped_like_the_others(self):
        """The kernel still has one turn for 256 requests: the pad, and so the
        stop, still work, and the three seconds are the same."""
        for panel in (0, 1):
            self.assertEqual(play(self.program, 10000, turn_us=500, panel=panel, asks=1)[0], 0)
        given_up, least, most = play(self.program, 10 ** 12, turn_us=10000, asks=1)
        self.assertEqual((given_up, least >= 2999000, most <= 3020000), (1000, True, True))
        # As M66 first was: its count of requests had the name of what it was to set.
        hidden = build("stop_hidden", ("u32 result = 0, served = 0,", "u32 serving = 0;\n    u32 result = 0, served = 0,"))
        with self.assertRaisesRegex(AssertionError, r"\(5, "):         # Nobody knows whose memory is lent.
            play(hidden, 10000, asks=1)
        starved = build("stop_starved", ("if (++served % 256u) continue;", "++served; continue;"))
        with self.assertRaisesRegex(AssertionError, r"\(4, "):
            play(starved, 10000, asks=1)

    def test_a_program_sent_behind_is_neither_stopped_nor_given_up(self):
        """Guide, then \"keep it open\" or \"the other one\" (step 7): the wait
        ends at once, and nothing is asked of the program."""
        for choice in (KEEP, SWITCH):
            for slow in (0, 10000, 10 ** 12):
                self.assertEqual(play(self.program, slow, panel=1, choice=choice)[0], 0)
            self.assertEqual(play(self.program, 10000, panel=1, asks=1, choice=choice)[0], 0)

    def test_when_the_count_of_milliseconds_starts_again(self):
        """After 49 days, the 32-bit count goes back to zero."""
        for first in (2 ** 32 - 500, 2 ** 32 - 3500):               # The stop, or the end of the wait, across it.
            self.assertEqual(play(self.program, 10000, first_ms=first)[0], 0)
            self.assertEqual(play(self.program, 2990000, first_ms=first)[0], 0)
            given_up, least, most = play(self.program, 10 ** 12, first_ms=first)
            self.assertEqual((given_up, least >= 2999000, most <= 3000100), (1000, True, True))

    def test_one_that_ends_during_the_last_turn_is_not_given_up(self):
        """A turn can be long (a file being read): the program is looked at
        once more before it is given up."""
        for slow in (2000000, 3000000):
            self.assertEqual(play(self.program, slow, turn_us=4000000)[0], 0)
        without = build("stop_without_last_look",
                        ("                if (xo_smp_done(helper, &result)) return result;        /* It ended during this turn. */\n", ""))
        self.assertGreater(play(without, 2000000, turn_us=4000000)[0], 0)

    def test_these_tests_see_the_fault_of_m29_to_m64(self):
        old = build("stop_m64", ("stop_since = loop.uptime_ms;", "stop_since = loop.uptime_ms | 1u;"))
        for slow in (100, 10000, 2990000):
            given_up, least, most = play(old, slow)
            self.assertEqual((given_up, most < 1000), (500, True), slow)         # Every even millisecond, at once.
        self.assertEqual(play(self.program, 100)[0], 0)


class FormTests(unittest.TestCase):
    def test_no_start_of_a_duration_is_ever_moved(self):
        for path in sorted((ROOT / "kernel").glob("*.c")):
            for number, line in enumerate(path.read_text(encoding="utf-8").split(NL), 1):
                code = re.sub(r'"(?:[^"\\]|\\.)*"', '""', line.split("/*")[0])
                if code.lstrip().startswith("*"): continue
                self.assertNotRegex(code, r"(uptime_ms|timebase_low\(\)|\bnow\b)\s*\|\s*1u", "%s:%d" % (path.name, number))
        for name in ("ui.refreshed", "ui.sensors_at", "stop_since"):
            starts = re.findall(r"\b%s = ([^;,]+)[;,]" % re.escape(name), MAIN)
            self.assertEqual(set(starts) - {"0"}, {"loop.uptime_ms"}, name)

    def test_the_temperature_is_read_at_first_then_every_five_seconds(self):
        self.assertIn("if (!ui.sensors_read || loop.uptime_ms - ui.sensors_at >= 5000u) {", MAIN)
        self.assertNotIn("!ui.sensors_at", MAIN)


if __name__ == "__main__":
    unittest.main()
