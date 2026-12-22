"""V1.82.3 (the user's "on ne peut pas créer un petit programme pour forcer des lectures ou des demandes au lecteur pour
l'interroger", 18 December 2026, after an original PlayStation disc the drive said was not there, 39 times in a
minute). Once the drive's answers after the tray moved are known, it is asked questions of the public standard (MMC)
that change nothing, and the journal gets their answers, codes and counts only.

- kernel/dvd.c xo_dvd_quiz, against the simulated drive: a data disc, an audio CD, no disc, a disc on the tray it
  cannot read (its events say one is there), a drive that refuses every question (as this console's drive refused
  SET CD SPEED and START STOP UNIT, 05/81/00); never a packet that moves the tray or sets a speed;
- kernel/main.c disc_quiz, compiled as it stands with the kernel's text helpers: its lines, 100 signs at most;
- what kernel/main.c does of it, read in its source.
What the console's drive answers is the console's to say.
"""
import ctypes
import os
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from dvd_sim import AudioDisc, IsoImage  # noqa: E402
from native_video import load_renderer  # noqa: E402
from test_disc_copy import ONE, SONG, TWO, Bench  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
DVD = (ROOT / "kernel/dvd.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/dvd.h").read_text(encoding="utf-8")
NL = "\n"
OK, REFUSED, NO_DISC = 0, 3, 4
U = ctypes.c_uint32


class Quiz(ctypes.Structure):                           # include/dvd.h, struct xo_dvd_quiz
    _fields_ = [("revision", ctypes.c_char * 5), ("ready", U), ("ready_sense", U), ("events", U), ("events_sense", U),
                ("media_event", U), ("media_status", U), ("config", U), ("config_sense", U), ("profile", U),
                ("profiles", U * 8), ("profiles_n", U), ("caps", U), ("caps_sense", U), ("caps_bytes", U),
                ("max_kbs", U), ("now_kbs", U), ("info", U), ("info_sense", U), ("disc_status", U), ("sessions", U),
                ("disc_kind", U), ("full", U), ("full_sense", U), ("points", U), ("full_kind", U), ("mech", U),
                ("mech_sense", U), ("mech_state", U), ("data16", U), ("data16_sense", U), ("raw16", U),
                ("raw16_sense", U)]


def function(start, text=MAIN):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class QuizTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def bench(self, disc, **options):
        bench = Bench(self.lib, disc, **options)
        self.addCleanup(bench.close)
        return bench

    def quiz(self, bench):
        q = Quiz()
        before = len(bench.drive.packets)
        self.assertEqual(self.lib.xo_dvd_quiz(ctypes.byref(q)), OK)
        sent = {p[0] for p in bench.drive.packets[before:]}
        self.assertFalse(sent & {0x1b, 0xbb, 0x2a, 0xaa, 0x55, 0x15, 0xa3, 0xa4})     # No tray, speed, write, setting.
        self.assertEqual((bench.drive.trays, bench.drive.speeds), ([], []))
        return q

    def test_a_data_disc(self):
        q = self.quiz(self.bench(IsoImage({"Chanson.mp3": SONG}, joliet=True)))
        self.assertEqual(q.revision, b"0225")
        self.assertEqual((q.ready, q.ready_sense, q.events, q.media_status & 3, q.media_event), (OK, 0, OK, 2, 0))
        self.assertEqual((q.config, q.profile, list(q.profiles[:q.profiles_n])), (OK, 0x0008, [0x0010, 0x0008]))
        self.assertEqual((q.caps, q.caps_bytes, q.max_kbs, q.now_kbs), (OK, 0x3b007163, 7056, 2832))
        self.assertEqual((q.info, q.disc_status, q.sessions, q.disc_kind), (OK, 0x0e, 1, 0x20))   # CD-ROM XA.
        self.assertEqual((q.full, q.points, q.full_kind), (OK, 4, 0x20))
        self.assertEqual((q.mech, q.mech_state), (OK, 0))
        self.assertEqual((q.data16, q.data16_sense, q.raw16, q.raw16_sense), (OK, 0, OK, 0))

    def test_an_audio_cd(self):
        q = self.quiz(self.bench(AudioDisc([ONE, TWO])))
        self.assertEqual((q.ready, q.info, q.disc_kind, q.full, q.points, q.full_kind), (OK, OK, 0x00, OK, 5, 0x00))
        self.assertEqual((q.data16, q.data16_sense), (REFUSED, 0x056400))           # Not data: an illegal mode.
        self.assertEqual((q.raw16, q.raw16_sense), (REFUSED, 0x052100))

    def test_no_disc_and_a_disc_it_cannot_read(self):
        bench = self.bench(AudioDisc([ONE]))
        bench.drive.disc = None
        q = self.quiz(bench)
        self.assertEqual((q.ready, q.ready_sense), (REFUSED, 0x023a00))
        self.assertEqual((q.events, q.media_status & 2, q.config, q.profile), (OK, 0, OK, 0))
        self.assertEqual((q.info, q.info_sense, q.full, q.full_sense), (REFUSED, 0x023a00, REFUSED, 0x023a00))
        self.assertEqual((q.data16, q.data16_sense, q.raw16, q.raw16_sense), (NO_DISC, 0x023a00, NO_DISC, 0x023a00))
        bench.drive.sees_black = True                   # A disc on the tray it cannot read:
        q = self.quiz(bench)
        self.assertEqual((q.ready_sense, q.media_status & 2, q.profile), (0x023a00, 2, 0))   # there, yet "no disc".

    def test_a_drive_that_refuses_every_question(self):
        bench = self.bench(IsoImage({"Chanson.mp3": SONG}, joliet=True))
        bench.drive.quiz_refused = (5, 0x81, 0)
        q = self.quiz(bench)
        for name in ("ready", "events", "config", "caps", "info", "full", "mech"):
            self.assertEqual((getattr(q, name), getattr(q, name + "_sense")), (REFUSED, 0x058100), name)
        self.assertEqual((q.data16, q.raw16), (OK, OK))                 # Its reads still work after them all.


SOURCE = r"""
#include <stdio.h>
typedef unsigned int u32;
typedef unsigned char u8;
#define ONE_COPY
enum { XO_DVD_OK, XO_DVD_ABSENT, XO_DVD_TIMEOUT, XO_DVD_REFUSED, XO_DVD_NO_DISC, XO_DVD_NOT_READY, XO_DVD_STOPPED };
@STRUCT@
static void xo_netlog_line(const char *text) { printf("L %s\n", text); }
@DEFINES@
static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits);
@HELPERS@
static struct xo_dvd_quiz given;
static u32 answer = XO_DVD_OK;
static u32 xo_dvd_quiz(struct xo_dvd_quiz *q) { *q = given; return answer; }
@KERNEL@
int main(void) {
    struct xo_dvd_quiz every = {"0225", 0, 0, 0, 0, 0, 2, 0, 0, 8, {0x10, 8, 9, 10, 0x40, 0x41, 0x42, 0x43}, 8, 0, 0,
                                0x3b007163, 7056, 2832, 0, 0, 0x0e, 255, 0x20, 0, 0, 99, 0x20, 0, 0, 0x10, 0, 0, 0, 0};
    struct xo_dvd_quiz none = {"0225", 3, 0x023a00, 3, 0x058100, 0, 0, 3, 0x058100, 0, {0}, 0, 3, 0x058100, 0, 0, 0,
                               3, 0x023a00, 0, 0, 0, 3, 0x023a00, 0, 0, 2, 0xffffffffu, 0, 4, 0x023a00, 4, 0x023a00};
    given = every;
    disc_quiz();
    printf("-\n");
    given = none;
    given.revision[0] = 0;
    disc_quiz();
    printf("-\n");
    answer = XO_DVD_TIMEOUT;
    disc_quiz();
    return 0;
}
"""


def lines_from(start, count, text=MAIN):
    at = text.index(start)
    end = at
    for _ in range(count):
        end = text.index(NL, end) + 1
    return text[at:end]


@unittest.skipUnless(os.name == "nt", "a Windows program")
class LinesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        room = MAIN.index("#define ROOM(out)")
        defines = (MAIN[room:MAIN.index("int unused; }))", room) + len("int unused; }))")] + NL
                   + lines_from("#define put(out, n, text)", 4))
        helpers = NL.join(function(s) for s in (
            "static u32 put_in(char *out, u32 room, u32 n, const char *text) {",
            "static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {",
            "static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) {"))
        kernel = function("static u32 quiz_why(char *text, u32 n, u32 code, u32 said) {") + NL + function(
            "static void disc_quiz(void) {")
        at = HEADER.index("struct xo_dvd_quiz {")
        struct = HEADER[at:HEADER.index("};", at) + 2]
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source, program = out / "v1823.c", out / "v1823.exe"
        text = SOURCE.replace("@STRUCT@", struct).replace("@DEFINES@", defines).replace("@HELPERS@", helpers)
        source.write_text(text.replace("@KERNEL@", kernel), encoding="utf-8", newline=NL)
        made = subprocess.run([find_zig(), "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Werror", str(source),
                               "-o", str(program)], capture_output=True, text=True)
        assert made.returncode == 0, made.stderr[-3000:]
        said = subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout
        cls.parts = [[line[2:] for line in part.splitlines() if line.startswith("L ")] for part in said.split("-" + NL)]

    def test_every_answer(self):
        self.assertEqual(self.parts[0], [
            "LECTEUR, MICROLOGICIEL 0225, PRET : OUI",
            "LECTEUR, EVENEMENTS : DISQUE 1, TIROIR OUVERT 0, EVENEMENT 0",
            "LECTEUR, PROFIL : ACTUEL 0008, CONNUS 0010 0008 0009 000A 0040 0041 0042 0043",
            "LECTEUR, CAPACITES : 3B007163, VITESSE MAX 7056 KO/S, ACTUELLE 2832 KO/S",
            "LECTEUR, DISQUE : ETAT 0E, SESSIONS 255, GENRE 20",
            "LECTEUR, TABLE COMPLETE : ENTREES 99, GENRE 20",
            "LECTEUR, MECANISME : 10, TIROIR OUVERT 1",
            "LECTEUR, SECTEUR 16, SES DONNEES : LUES",
            "LECTEUR, SECTEUR 16, ENTIER : LU"])

    def test_every_refusal(self):
        self.assertEqual(self.parts[1], [
            "LECTEUR, MICROLOGICIEL ?, PRET : REFUS CLE 2 CODE 58 PRECISION 0",
            "LECTEUR, EVENEMENTS : REFUS CLE 5 CODE 129 PRECISION 0",
            "LECTEUR, PROFIL : REFUS CLE 5 CODE 129 PRECISION 0",
            "LECTEUR, CAPACITES : REFUS CLE 5 CODE 129 PRECISION 0",
            "LECTEUR, DISQUE : REFUS CLE 2 CODE 58 PRECISION 0",
            "LECTEUR, TABLE COMPLETE : REFUS CLE 2 CODE 58 PRECISION 0",
            "LECTEUR, MECANISME : SANS REPONSE, ISSUE 2",
            "LECTEUR, SECTEUR 16, SES DONNEES : REFUS CLE 2 CODE 58 PRECISION 0",
            "LECTEUR, SECTEUR 16, ENTIER : REFUS CLE 2 CODE 58 PRECISION 0"])
        self.assertEqual(self.parts[2], ["LECTEUR, QUESTIONS : LE LECTEUR NE REPOND PAS"])

    def test_lines_fit_and_say_codes_only(self):
        for part in self.parts:
            for line in part:
                self.assertLessEqual(len(line), 100, line)
                self.assertRegex(line, r"^[A-Z0-9 ,:/?]+$")


class SourceTests(unittest.TestCase):
    def test_asked_once_the_drive_has_answered(self):
        watch = function("static void disc_watch(void) {" + NL)
        self.assertEqual(watch.count("disc_quiz();"), 1)
        self.assertLess(watch.index("    disc_seen.due = 0;\n    if (!disc_seen.from_boot) disc_quiz();"),
                        watch.index("if (code != XO_DVD_OK) return;"))
        busy = watch[watch.index("if (programs_open()"):watch.index("u32 code = xo_dvd_peek(&toc);")]
        self.assertNotIn("disc_quiz", busy)                             # Never while something may use the drive.
        self.assertEqual(MAIN.count("disc_quiz();"), 1)

    def test_questions_that_change_nothing(self):
        quiz = function("u32 xo_dvd_quiz(struct xo_dvd_quiz *q) {", DVD)
        firsts = sorted(set(re.findall(r"u8 \w+\[12\] = \{(0x[0-9a-f]{2})", quiz)))
        self.assertEqual(firsts, ["0x00", "0x43", "0x46", "0x4a", "0x51", "0x5a", "0xbd"])
        self.assertIn("{0x4a, 0x01, 0, 0, 0x10,", quiz)                 # Polled, the media's events only.
        self.assertIn("{0x43, 0x02, 0x02,", quiz)                       # The full table, as minutes.
        self.assertIn("{0x5a, 0x08, 0x2a,", quiz)                       # Page 2A, its present values.
        self.assertNotIn("0x1b", DVD)
        self.assertIn("char revision[5];", HEADER)
        self.assertIn("last.revision[i] = (ch >= 0x20u && ch <= 0x7eu) ? (char)ch : ' ';", DVD)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
