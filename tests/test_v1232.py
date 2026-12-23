"""V1.23.2 (the user's "les vidéos doivent être très fluides", after V1.23.1 on the console: a 720p film shown
at 20 to 25 pictures a second, the player's own thread still waiting 16 ms a picture for the screen): the
kernel answers gfx_present before it shows the image (kernel/main.c, attend_program), and the player turns
the next picture into points meanwhile (apps/video/main.c).

The real attend_program, compiled for the PC, against a program that writes its next request as soon as one
is answered: each request served once and answered once, the image answered first and everything else after."""
import os
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
VIDEO = (ROOT / "apps/video/main.c").read_text(encoding="utf-8")
NL = chr(10)

SOURCE = r'''
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32;
#define XO_SMP_ASK_VALUES 6u
#define XO_PAD_GUIDE 0x400u
#define CALL_GFX_PRESENT 13u
#define REQUESTS 7u
enum { LOST_PROGRAM, LOST_TASK, LOST_MEMBER };
enum { PANEL_RESUME, PANEL_STOP, PANEL_KEEP, PANEL_SWITCH, PANEL_PAUSE, PANEL_NEXT, PANEL_PREVIOUS };
enum { XO_ORDER_NONE, XO_ORDER_PAUSE };
static struct { u32 uptime_ms, app_stop, app_lost; } loop;
static struct { u32 stop; } programs[2];
static struct { u32 orders; } opened[2];
static u32 serving = 77, lost_why;
/* The program: its requests in order; the next one is written as soon as the one before is answered. */
static const u32 calls[REQUESTS] = {5u, CALL_GFX_PRESENT, 7u, CALL_GFX_PRESENT, CALL_GFX_PRESENT, 2u, 9u};
static u32 written, taken, served[REQUESTS], answered[REQUESTS], wrong, looks;
static u32 xo_smp_asked(u32 p, u32 *call, u32 *values) {
    (void)values;
    if (p != 1u) exit(7);
    if (++looks > 100000u) exit(6);                 /* A request never answered: the program waits for ever. */
    if (written >= REQUESTS || answered[written]) return 0;
    taken = written;
    *call = calls[taken];
    return 1;
}
static void xo_smp_answer(u32 p, u32 answer) {
    if (p != 1u || serving != 1u) exit(5);
    if (written >= REQUESTS) { ++wrong; return; }
    /* Whatever is answered is the request the program waits on; anything but the image must be done by then. */
    if (calls[written] != CALL_GFX_PRESENT && !served[written]) ++wrong;
    if (calls[written] != CALL_GFX_PRESENT && answer != 100u + calls[written]) ++wrong;
    ++answered[written];
    ++written;                                      /* The program goes on, and asks again at once. */
}
static u32 serve(u32 call, const u32 *values) {
    (void)values;
    if (call != calls[taken]) ++wrong;
    /* The image: answered before it is shown. Anything else: not answered yet. */
    if (answered[taken] != (call == CALL_GFX_PRESENT ? 1u : 0u)) ++wrong;
    ++served[taken];
    return 100u + call;
}
static u32 xo_smp_done(u32 helper, u32 *result) {
    if (helper != 3u) exit(9);
    if (written < REQUESTS) return 0;
    *result = 1234;
    return 1;
}
static void step(void) {}
static u32 pad_buttons(void) { return 0; }
static u32 program_panel(u32 p, u32 helper) { (void)p; (void)helper; exit(8); return 0; }
static u32 quit_confirmed(u32 p, u32 helper) { (void)p; (void)helper; exit(8); return 0; }
static void serve_behind(void) {}
static void wifi_retry_in_program(void) {}         /* V1.46.0: the Wi-Fi joined again for a program: not here. */
static void ahead_turn(void) {}                    /* V1.82.4: the disc read ahead: not here. */
static void film_pending_show(void) {}             /* V1.82.8: a picture kept for the blank: not here. */
static u32 film_pending_due(void) { return 1; }    /* V1.83.1: nor its blank. */
static void g3d_let_go(void) {}
#define CALL_FILM_SHOW 999u                         /* V1.25.0: never asked here (tests/test_v1250.py). */
static u32 game_keeps(u32 p) { (void)p; return 0; }      /* V1.32.0: no game here (tests/test_v1320.py). */
#define XO_ORDER_QUIT 5u
static void xo_netlog_line(const char *line) { (void)line; }
static struct { u32 on, pending; } film;
static void film_let_go(void) {}
static u32 behind_now(u32 program, u32 *leave) { (void)program; (void)leave; return 0; }   /* V1.88.0: B. */
static void xo_smp_ask_stop(u32 p, u32 stop) { (void)p; (void)stop; }
@FUNCTION@
int main(void) {
    u32 leave = 99, result = attend_program(1, 3, &leave);
    if (result != 1234u || leave != PANEL_RESUME || lost_why || opened[1].orders) ++wrong;
    for (u32 i = 0; i < REQUESTS; ++i)
        if (served[i] != 1u || answered[i] != 1u) ++wrong;
    printf("%u", wrong);
    return 0;
}
'''

# What the trial must notice: each line changed in attend_program.
FAULTS = [
    ("the image never answered", "            if (early) xo_smp_answer(program, 0);\n", ""),
    ("answered twice", "if (!early) xo_smp_answer(program, answer);", "xo_smp_answer(program, answer);"),
    ("the image answered after", "u32 early = call == CALL_GFX_PRESENT;", "u32 early = 0;"),
    ("everything answered before", "u32 early = call == CALL_GFX_PRESENT;", "u32 early = 1;"),
]


def trial(name, change=None):
    start = MAIN.index("static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
    function = MAIN[start:MAIN.index(NL + "}" + NL, start) + 3]
    if change:
        assert function.count(change[0]) == 1, change[0]
        function = function.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@FUNCTION@", function), encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    ran = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
    return ran.returncode, ran.stdout


@unittest.skipUnless(os.name == "nt", "a Windows program")
class EarlyAnswerTests(unittest.TestCase):
    def test_the_image_is_answered_before_it_is_shown(self):
        self.assertEqual(trial("present"), (0, "0"))

    def test_every_fault_is_noticed(self):
        for number, (name, old, new) in enumerate(FAULTS):
            with self.subTest(name):
                code, out = trial("present-faute-%d" % number, (old, new))
                self.assertTrue(code != 0 or out != "0", name)

    def test_only_the_image_and_only_in_front(self):
        # One place answers early, for one request; what serves a program behind the menu is as before.
        self.assertEqual(MAIN.count("u32 early = call == CALL_GFX_PRESENT;"), 1)
        self.assertEqual(MAIN.count("if (early) xo_smp_answer("), 1)
        start = MAIN.index("static void api_gfx_present(void) {")
        present = MAIN[start:MAIN.index(NL + "}" + NL, start)]
        for taken in ("serving", "xo_user_", "document", "programs["):      # It reads nothing of the program's.
            self.assertNotIn(taken, present)

    def test_the_player_prepares_the_next_picture_meanwhile(self):
        self.assertIn("int deja = serie && serie == prete && !nouvelle_place && prete_puce == par_la_puce;", VIDEO)     # V1.25.0.
        self.assertIn("if (!deja) convertit(&source);", VIDEO)
        end = VIDEO.index("        if (!pause && !fin && cible < 0) prepare_la_suivante(horloge);")
        self.assertLess(end, VIDEO.index("} else if (!encore && !montree) {"))      # No rest in a turn that showed one.
        # V1.23.3: the decoding is made lighter only when this thread spent more than a third of its time in the
        # decoder; a step is given back only after eight seconds with less than a sixth.
        self.assertIn("int decodage_lent = duree && dans > duree / 3u;", VIDEO)
        self.assertIn("if (vues_compte && retards * 4u > vues_compte && decodage_lent && allege < ALLEGE_MOST) {", VIDEO)
        self.assertIn("if (duree && dans > duree / 6u) bon_depuis = maintenant;", VIDEO)


if __name__ == "__main__":
    unittest.main()
