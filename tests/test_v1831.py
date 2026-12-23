"""V1.83.1 (the console, 18 December 2026, 22 h 20: with V1.82.8 the PlayStation's race went back to 60 %, the
program's sound waiting 15 to 16 ms a picture: thread 0 waited for the screen's blank in one go, in
film_pending_show, and the program's next request waited for thread 0). The picture kept (XO_FILM_NOW) is still
drawn at the screen's blank, but thread 0 looks for the blank between the program's requests
(film_pending_due, attend_program), and during the program's own waits (api_sleep_ms).

The real attend_program, film_pending_due and api_sleep_ms, compiled for the PC, against a screen with a blank
every 16.7 ms and a program that gives a picture, then its sound at once, then computes 18 ms: the sound is
answered at once, every picture is drawn in a blank, none is replaced; and each fault of the loop is noticed."""
import os
from pathlib import Path
import re
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)


def function(start):
    at = MAIN.index(start)
    return MAIN[at:MAIN.index(NL + "}" + NL, at) + 3]


ATTEND = "static u32 attend_program(u32 program, u32 helper, u32 *leave) {"
DUE = "static u32 film_pending_due(void) {"
SLEEP = "static void api_sleep_ms(u32 milliseconds) {"
SHOW = "static u32 api_film_show(u32 points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {"

COMMON = r'''
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32;
#define XO_TIMEBASE_HZ 49875000u
#define PERIOD (XO_TIMEBASE_HZ / 60u)          /* The screen: a blank every 16.7 ms, */
#define BLANK (PERIOD * 30u / 750u)            /* 30 lines of 750 (0.67 ms). */
#define MS (XO_TIMEBASE_HZ / 1000u)
static u32 now, lines, outside;
static u32 timebase_low(void) { now += 10u; return now; }
static u32 xo_gpu_in_blank(void) { return now % PERIOD < BLANK; }
static u32 served_screen, blanks;
static u32 screen_served(void) { return served_screen; }
static u32 screen_blanks(void) { return blanks; }
static void xo_netlog_line(const char *line) { (void)line; ++lines; }
static u32 present_sync = 1, present_waits, present_misses, present_failed, present_blank;
static struct { u32 on, pending, kept_at, kept_blanks, kept, late, waited_most, images, dropped; } film = {1};
/* The chip's drawing (the real one in kernel/main.c): where the screen was when it was drawn. */
static void film_pending_show(void) {
    if (!film.pending) return;
    film.pending = 0;
    if (!xo_gpu_in_blank()) ++outside;
    film.images++;
    now += 1000u;
}
'''

LOOP = COMMON + r'''
#define XO_SMP_ASK_VALUES 6u
#define XO_PAD_GUIDE 0x400u
#define CALL_GFX_PRESENT 13u
#define CALL_FILM_SHOW 31u
#define CALL_SOUND 7u
#define PICTURES 40u
#define COMPUTE (18u * MS)                     /* The race: 17 to 22 ms a picture. */
enum { LOST_PROGRAM, LOST_TASK, LOST_MEMBER };
enum { PANEL_RESUME, PANEL_STOP, PANEL_KEEP, PANEL_SWITCH, PANEL_PAUSE, PANEL_NEXT, PANEL_PREVIOUS };
enum { XO_ORDER_NONE, XO_ORDER_PAUSE };
#define XO_ORDER_QUIT 5u
static struct { u32 uptime_ms, app_stop, app_lost; } loop;
static struct { u32 stop; } programs[2];
static struct { u32 orders; } opened[2];
static u32 serving = 77, lost_why, wrong, looks;
@DUE@
/* The program: a picture (kept), its sound at once, then COMPUTE of its own; PICTURES times. */
static u32 number, ready_at, asked_at, seen, served_now, longest_sound;
static u32 call_of(u32 n) { return n % 2u ? CALL_SOUND : CALL_FILM_SHOW; }
static u32 xo_smp_asked(u32 p, u32 *call, u32 *values) {
    (void)values;
    if (p != 1u) exit(7);
    now += 40u;
    if (++looks > 5000000u) exit(6);                /* Never answered, or the picture never drawn. */
    if (number >= 2u * PICTURES || now < ready_at) return 0;
    if (!seen) { seen = 1; asked_at = ready_at; }
    *call = call_of(number);
    return 1;
}
static void xo_smp_answer(u32 p, u32 answer) {
    if (p != 1u || serving != 1u) exit(5);
    if (number >= 2u * PICTURES) { ++wrong; return; }
    if (call_of(number) == CALL_SOUND) {
        if (!served_now || answer != 100u + CALL_SOUND) ++wrong;
        if (now - asked_at > longest_sound) longest_sound = now - asked_at;
        ready_at = now + COMPUTE;
    } else {
        if (answer != 1u) ++wrong;                  /* A film's picture: "taken", before it is shown. */
        ready_at = now + MS / 2u;                  /* Its sound made ready: 0.5 ms (V1.82.8 waited then). */
    }
    ++number;
    seen = served_now = 0;
}
static u32 serve(u32 call, const u32 *values) {
    (void)values;
    if (call == CALL_FILM_SHOW) {                  /* As api_film_show keeps it. */
        if (film.pending) {
            film.dropped++;
        } else {
            film.kept_at = timebase_low();
            film.kept_blanks = screen_blanks();
        }
        film.kept++;
        film.pending = 1;
        now += 200u;
        return 1;
    }
    served_now = 1;
    now += 500u;
    return 100u + call;
}
static u32 xo_smp_done(u32 helper, u32 *result) {
    if (helper != 3u) exit(9);
    if (number < 2u * PICTURES || film.pending) return 0;
    *result = 1234;
    return 1;
}
static void step(void) {
    now += 2000u;
    if (film.pending) ++wrong;                      /* The kernel's turn never with a picture still kept. */
}
static u32 pad_buttons(void) { return 0; }
static u32 program_panel(u32 p, u32 helper) { (void)p; (void)helper; exit(8); return 0; }
static u32 quit_confirmed(u32 p, u32 helper) { (void)p; (void)helper; exit(8); return 0; }
static void serve_behind(void) {}
static void wifi_retry_in_program(void) {}
static void ahead_turn(void) {}
static void g3d_let_go(void) {}
static u32 game_keeps(u32 p) { (void)p; return 0; }
static void film_let_go(void) {}
static u32 behind_now(u32 program, u32 *leave) { (void)program; (void)leave; return 0; }   /* V1.88.0: B. */
static void xo_smp_ask_stop(u32 p, u32 stop) { (void)p; (void)stop; }
@ATTEND@
int main(void) {
    u32 leave = 99, result;
    now = PERIOD / 3u;
    result = attend_program(1, 3, &leave);
    if (result != 1234u || leave != PANEL_RESUME) ++wrong;
    printf("%u %u %u %u %u %u", wrong, outside, film.images, film.dropped, longest_sound / (MS / 1000u), film.late);
    return 0;
}
'''

SLEEPING = COMMON + r'''
static struct { u32 app_stop; } loop;
static void step(void) { now += 2000u; }
@DUE@
@SLEEP@
int main(void) {
    u32 start;
    now = PERIOD / 3u;                              /* Between two blanks. */
    film.pending = 1;
    film.kept = 1;
    film.kept_at = start = now;
    api_sleep_ms(20);
    printf("%u %u %u", film.images, outside, (now - start) / MS);
    return 0;
}
'''

DUE_ALONE = COMMON + r'''
@DUE@
int main(void) {
    u32 a, b, c, d, e, f, g;
    now = PERIOD / 3u;
    film.kept_at = now;
    a = film_pending_due();                         /* Not yet: 0. */
    now = PERIOD;                                   /* The blank: 1. */
    b = film_pending_due();
    now = PERIOD + PERIOD / 3u;
    film.kept_at = now;
    served_screen = 1;
    film.kept_blanks = blanks;
    c = film_pending_due();                         /* Its interrupt served, none counted yet: 0. */
    ++blanks;
    d = film_pending_due();                         /* One counted since: 1, out of the blank as it is. */
    served_screen = 0;
    for (u32 i = 0; i < 3u; ++i) {                  /* 40 ms without a blank, three times. */
        now = PERIOD * (10u + i * 10u) + PERIOD / 3u;
        film.kept_at = now - 40u * MS;
        e = film_pending_due();
    }
    f = present_sync;
    g = film_pending_due();                         /* Switched off: 1, at once. */
    printf("%u %u %u %u %u %u %u late %u lines %u failed %u waits %u", a, b, c, d, e, f, g, film.late, lines,
           present_failed, present_waits);
    return 0;
}
'''


def run(name, template, change=None):
    source_text = template.replace("@DUE@", function(DUE))
    attend = function(ATTEND)
    if change:
        assert attend.count(change[0]) == 1, change[0]
        attend = attend.replace(*change)
    source_text = source_text.replace("@ATTEND@", attend).replace("@SLEEP@", function(SLEEP))
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(source_text, encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    ran = subprocess.run([str(program)], capture_output=True, text=True, timeout=120)
    return ran.returncode, ran.stdout


FAULTS = [
    ("V1.82.8 : l'attente d'un seul tenant", "            if (!film_pending_due()) continue;\n",
     "            while (!film_pending_due()) {}\n"),
    ("dessinee sans attendre", "            if (!film_pending_due()) continue;\n", "            (void)film_pending_due();\n"),
    ("jamais dessinee", "            film_pending_show();\n        }\n", "        }\n"),
]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class LoopTests(unittest.TestCase):
    def test_the_sound_answered_at_once_and_every_picture_at_a_blank(self):
        code, out = run("v1831-boucle", LOOP)
        self.assertEqual(code, 0, out)
        wrong, outside, images, dropped, longest_us, late = map(int, out.split())
        self.assertEqual((wrong, outside, dropped, late), (0, 0, 0, 0))
        self.assertEqual(images, 40)                    # Every picture shown,
        self.assertLess(longest_us, 100)                # and the sound never waits for the blank (V1.82.8: 15 ms).

    def test_every_fault_is_noticed(self):
        for number, (name, old, new) in enumerate(FAULTS):
            with self.subTest(name):
                code, out = run("v1831-faute-%d" % number, LOOP, (old, new))
                if code == 0:
                    wrong, outside, images, dropped, longest_us, late = map(int, out.split())
                    self.assertTrue(wrong or outside or images != 40 or dropped or late or longest_us >= 100, name)


@unittest.skipUnless(os.name == "nt", "a Windows program")
class SleepTests(unittest.TestCase):
    def test_drawn_at_its_blank_during_the_program_s_wait(self):
        code, out = run("v1831-attente", SLEEPING)
        self.assertEqual((code, out), (0, "1 0 20"))    # Drawn once, in the blank, the wait as long as asked.

    def test_noticed_without_it(self):
        line = "        if (film.pending && film_pending_due()) film_pending_show();\n"
        self.assertEqual(MAIN.count(line), 1)
        template = SLEEPING.replace("@SLEEP@", function(SLEEP).replace(line, ""))
        code, out = run("v1831-attente-faute", template)
        self.assertEqual((code, out), (0, "0 0 20"))


@unittest.skipUnless(os.name == "nt", "a Windows program")
class DueTests(unittest.TestCase):
    def test_the_blank_the_interrupt_and_the_misses(self):
        code, out = run("v1831-balayage", DUE_ALONE)
        self.assertEqual(code, 0)
        # Not yet; the blank; nothing counted; one counted; 40 ms without one (three times: the waits switched off,
        # said once, as present_wait does); then no waiting at all.
        self.assertEqual(out, "0 1 0 1 1 0 1 late 3 lines 1 failed 1 waits 2")


class SourceTests(unittest.TestCase):
    def test_kept_only_for_a_program_on_its_own_thread(self):
        show = function(SHOW)
        self.assertIn("    if (at_once && loop.app_remote) {", show)
        kept = show[show.index("    if (at_once && loop.app_remote) {"):show.index("if (present_sync) present_wait();")]
        self.assertLess(kept.index("if (film.pending) {"), kept.index("film.kept_at = timebase_low();"))
        self.assertIn("film.kept_blanks = screen_blanks();", kept)
        self.assertIn("film.kept++;", kept)
        self.assertNotIn("xo_xe_scene", kept)
        # attend_program is the only place loop.app_remote is 1.
        self.assertEqual(re.findall(r"loop\.app_remote = [01];", MAIN), ["loop.app_remote = 1;", "loop.app_remote = 0;"])
        front = function("static void front(u32 program, u32 stop) {")
        self.assertLess(front.index("loop.app_remote = 1;"), front.index("attend_program(program"))
        self.assertLess(front.index("attend_program(program"), front.index("loop.app_remote = 0;"))

    def test_drawn_without_waiting_once_due(self):
        later = function("static void film_pending_show(void) {")
        self.assertNotIn("present_wait", later)
        due = function(DUE)
        self.assertIn("if (waited < XO_TIMEBASE_HZ / 25u) return 0;", due)      # As present_wait: 40 ms at most.
        self.assertIn('xo_netlog_line("PUCE GRAPHIQUE : RETOUR D\'IMAGE INTROUVABLE, ATTENTE ARRETEE");', due)
        self.assertEqual(MAIN.count("film_pending_due()"), 2)                     # The loop, and the program's waits.

    def test_said_when_the_chip_is_let_go(self):
        go = function("static void film_let_go(void) {")
        self.assertLess(go.index("if (!film.on) return;"), go.index("if (film.kept) {"))
        said = go[go.index("if (film.kept) {"):]
        words = re.findall(r'put\(line, n?0?,? ?"([^"]*)"\)', said)
        self.assertEqual(words, ["VIDEO PAR LA PUCE : ", " GARDEES, ", " MONTREES, ", " SAUTEES, ",
                                 " EN RETARD, AU PLUS ", " MS"])
        # Two hours at 60 pictures a second, all counts at their most: within the journal's 100 signs.
        longest = sum(map(len, words)) + len("432000") * 2 + len("432000") + len("432000") + len("40")
        self.assertLessEqual(longest, 100)
        start = function("static u32 film_start(void) {")
        self.assertIn("film.kept = film.dropped = film.late = film.waited_most = 0;", start)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))     # V1.84.0 since.


if __name__ == "__main__":
    unittest.main()
