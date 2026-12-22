"""V1.82.2 (the user's "Essai du lecteur", 17 December 2026): an original PlayStation disc put in the drive twice was
not seen; asked 9 and 24 s after the tray closed, the drive said "not ready, no disc" (key 2, code 0x3A), where an
audio CD is seen in 6 s. After the tray moved, the menu's watch now asks the drive again for 60 s while it says
"no disc" or "not ready", and the journal says each new answer with the seconds since the tray moved.

- kernel/dvd.c xo_dvd_peek_sense, against the simulated drive: the REQUEST SENSE that already follows a peek
  without a list, kept; nothing else sent (no START STOP UNIT);
- kernel/main.c disc_heard, compiled as it stands with the kernel's text helpers: each answer said once, the same
  answer to the end said once more with the questions asked, a list's tracks, the questions stopped by the user;
- what kernel/main.c does of it, read in its source.
Whether the console's drive ever sees an original PlayStation disc is the console's to say.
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
NL = "\n"
DVD_OK, DVD_NO_DISC = 0, 4
NOT_SAID = 0xFFFFFFFF


class Toc(ctypes.Structure):                            # include/dvd.h, struct xo_dvd_toc
    _fields_ = [("tracks", ctypes.c_uint32), ("start", ctypes.c_uint32 * 100), ("data", ctypes.c_uint8 * 99)]


def function(start, text=MAIN):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def lines_from(start, count, text=MAIN):
    at = text.index(start)
    end = at
    for _ in range(count):
        end = text.index(NL, end) + 1
    return text[at:end]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PeekSenseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def bench(self, disc, **options):
        bench = Bench(self.lib, disc, **options)
        self.addCleanup(bench.close)
        return bench

    def test_why_a_peek_had_no_list_is_kept(self):
        bench = self.bench(AudioDisc([ONE, TWO]))
        lib, toc = self.lib, Toc()
        self.assertEqual(lib.xo_dvd_peek(ctypes.byref(toc)), DVD_OK)
        self.assertEqual(lib.xo_dvd_peek_sense(), NOT_SAID)            # A list: the drive was not asked why.
        before = bench.drive.disc
        bench.drive.disc = None
        self.assertEqual(lib.xo_dvd_peek(ctypes.byref(toc)), DVD_NO_DISC)
        self.assertEqual(lib.xo_dvd_peek_sense(), 0x023A00)            # Not ready, no disc: as the drive said it.
        bench.drive.disc = before
        bench.drive.no_toc = True
        self.assertNotEqual(lib.xo_dvd_peek(ctypes.byref(toc)), DVD_OK)
        self.assertEqual(lib.xo_dvd_peek_sense(), 0x052000)            # Another refusal: its codes too.
        bench.drive.no_toc = False
        self.assertEqual(lib.xo_dvd_peek(ctypes.byref(toc)), DVD_OK)
        self.assertEqual(lib.xo_dvd_peek_sense(), NOT_SAID)            # Forgotten at the next peek.
        self.assertNotEqual(lib.xo_dvd_peek(None), DVD_OK)
        self.assertEqual(lib.xo_dvd_peek_sense(), NOT_SAID)
        self.assertEqual(bench.drive.trays, [])                         # No START STOP UNIT, ever.
        bench.close()
        self.bench(IsoImage({"Chanson.mp3": SONG}, joliet=True))
        self.assertEqual(lib.xo_dvd_peek(ctypes.byref(toc)), DVD_OK)
        self.assertEqual(lib.xo_dvd_peek_sense(), NOT_SAID)


HEARD = r"""
#include <stdio.h>
typedef unsigned int u32;
typedef unsigned char u8;
#define ONE_COPY
enum { XO_DVD_OK, XO_DVD_ABSENT, XO_DVD_TIMEOUT, XO_DVD_REFUSED, XO_DVD_NO_DISC, XO_DVD_NOT_READY, XO_DVD_STOPPED };
struct xo_dvd_toc { u32 tracks; u32 start[100]; u8 data[99]; };
static void xo_netlog_line(const char *text) { printf("L %s\n", text); }
@DEFINES@
static struct { u32 due, at, tries; u32 boot_done, from_boot; u32 since, heard; } disc_seen;
@HELPERS@
@KERNEL@
static struct xo_dvd_toc toc;
static void ask(u32 code, u32 said, u32 ms, u32 asked) { printf("R %u\n", disc_heard(code, said, &toc, ms, asked)); }
int main(void) {
    u32 k, ms;
    /* The PlayStation disc of 17 December: "no disc" to the end. */
    disc_seen.heard = DISC_HEARD_NONE;
    for (k = 0, ms = 3000u; ms <= 60000u; ++k, ms += 1500u) ask(XO_DVD_NO_DISC, 0x023A00u, ms, k + 1u);
    printf("-\n");
    /* A slow disc: spinning up, then nothing, then a list after 30 s. */
    disc_seen.heard = DISC_HEARD_NONE;
    ask(XO_DVD_NOT_READY, 0x020401u, 3000u, 1u);
    ask(XO_DVD_NOT_READY, 0x020401u, 4500u, 2u);
    ask(XO_DVD_NO_DISC, 0x023A00u, 6000u, 3u);
    ask(XO_DVD_NO_DISC, 0x023A00u, 7500u, 4u);
    toc.tracks = 1; toc.data[0] = 1;
    ask(XO_DVD_OK, 0xFFFFFFFFu, 30000u, 20u);
    printf("-\n");
    /* An audio CD seen at 6 s. */
    disc_seen.heard = DISC_HEARD_NONE;
    ask(XO_DVD_NOT_READY, 0x020401u, 3000u, 1u);
    toc.tracks = 3; toc.data[0] = 0;
    ask(XO_DVD_OK, 0xFFFFFFFFu, 6000u, 3u);
    printf("-\n");
    /* The user went to the browser: the questions stop there. */
    disc_seen.heard = DISC_HEARD_NONE;
    ask(XO_DVD_NO_DISC, 0x023A00u, 3000u, 1u);
    ask(XO_DVD_STOPPED, 0u, 12400u, 7u);
    printf("-\n");
    /* Another refusal, and none at all: said, and the end. */
    disc_seen.heard = DISC_HEARD_NONE;
    ask(XO_DVD_REFUSED, 0x052000u, 3000u, 1u);
    disc_seen.heard = DISC_HEARD_NONE;
    ask(XO_DVD_REFUSED, 0xFFFFFFFFu, 3000u, 1u);
    printf("-\n");
    /* A tray left open: "no disc, tray open", once, then the end. */
    disc_seen.heard = DISC_HEARD_NONE;
    for (k = 0, ms = 3000u; ms <= 60000u; ++k, ms += 1500u) ask(XO_DVD_NO_DISC, 0x023A02u, ms, k + 1u);
    return 0;
}
"""


@unittest.skipUnless(os.name == "nt", "a Windows program")
class HeardTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        room = MAIN.index("#define ROOM(out)")
        defines = (MAIN[room:MAIN.index("int unused; }))", room) + len("int unused; }))")] + NL
                   + lines_from("#define put(out, n, text)", 4)
                   + lines_from("#define DISC_WATCH_MS ", 2))
        helpers = (function("static u32 put_in(char *out, u32 room, u32 n, const char *text) {") + NL
                   + function("static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {"))
        kernel = function("static u32 disc_heard(u32 code, u32 said, const struct xo_dvd_toc *toc, u32 since_ms, u32 asked) {")
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source, program = out / "v1822.c", out / "v1822.exe"
        source.write_text(HEARD.replace("@DEFINES@", defines).replace("@HELPERS@", helpers).replace("@KERNEL@", kernel),
                          encoding="utf-8", newline=NL)
        made = subprocess.run([find_zig(), "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wshadow",
                               "-Werror", str(source), "-o", str(program)], capture_output=True, text=True)
        assert made.returncode == 0, made.stderr[-3000:]
        said = subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout
        cls.parts = [part.strip().splitlines() for part in said.split("-" + NL)]

    @staticmethod
    def logged(part):
        return [line[2:] for line in part if line.startswith("L ")]

    @staticmethod
    def answers(part):
        return [int(line[2:]) for line in part if line.startswith("R ")]

    def test_the_disc_that_is_never_seen(self):
        part = self.parts[0]
        self.assertEqual(self.logged(part), ["LECTEUR, TIROIR + 3 S : CLE 2, CODE 58, PRECISION 0",
                                             "LECTEUR, TIROIR + 60 S : TOUJOURS PAREIL, QUESTIONS 39, FIN"])
        self.assertEqual(self.answers(part), [1] * 38 + [0])             # Asked again until 60 s, then no more.

    def test_a_slow_disc_and_an_audio_cd(self):
        self.assertEqual(self.logged(self.parts[1]), ["LECTEUR, TIROIR + 3 S : CLE 2, CODE 4, PRECISION 1",
                                                      "LECTEUR, TIROIR + 6 S : CLE 2, CODE 58, PRECISION 0",
                                                      "LECTEUR, TIROIR + 30 S : LISTE DE 1 PISTES, DONNEES 1"])
        self.assertEqual(self.answers(self.parts[1]), [1, 1, 1, 1, 0])
        self.assertEqual(self.logged(self.parts[2]), ["LECTEUR, TIROIR + 3 S : CLE 2, CODE 4, PRECISION 1",
                                                      "LECTEUR, TIROIR + 6 S : LISTE DE 3 PISTES, DONNEES 0"])
        self.assertEqual(self.answers(self.parts[2]), [1, 0])

    def test_the_questions_stopped_and_other_answers(self):
        self.assertEqual(self.logged(self.parts[3]), ["LECTEUR, TIROIR + 3 S : CLE 2, CODE 58, PRECISION 0",
                                                      "LECTEUR, TIROIR + 12 S : QUESTIONS ARRETEES (MENU OCCUPE), 7"])
        self.assertEqual(self.answers(self.parts[3]), [1, 0])
        self.assertEqual(self.logged(self.parts[4]), ["LECTEUR, TIROIR + 3 S : CLE 5, CODE 32, PRECISION 0, FIN",
                                                      "LECTEUR, TIROIR + 3 S : SANS REPONSE, ISSUE 3, FIN"])
        self.assertEqual(self.answers(self.parts[4]), [0, 0])

    def test_a_tray_left_open(self):
        self.assertEqual(self.logged(self.parts[5]), ["LECTEUR, TIROIR + 3 S : CLE 2, CODE 58, PRECISION 2",
                                                      "LECTEUR, TIROIR + 60 S : TOUJOURS PAREIL, QUESTIONS 39, FIN"])

    def test_lines_fit_the_journal(self):
        for part in self.parts:
            for line in self.logged(part):
                self.assertLessEqual(len(line), 100, line)
                self.assertRegex(line, r"^[A-Z0-9 ,:+()'-]+$")              # Codes and counts only.


class SourceTests(unittest.TestCase):
    def test_the_watch(self):
        tray = MAIN[MAIN.index("if (event.kind == XO_SMC_TRAY) {"):]
        tray = tray[:tray.index("}") + 1]
        self.assertIn("disc_seen.since = loop.uptime_ms;", tray)              # Each tray message starts it again.
        self.assertIn("disc_seen.heard = DISC_HEARD_NONE;", tray)
        watch = function("static void disc_watch(void) {" + NL)
        self.assertIn("if (disc_seen.from_boot ? code == XO_DVD_NOT_READY && disc_seen.tries < DISC_SEEN_TRIES", watch)
        self.assertIn(": disc_heard(code, xo_dvd_peek_sense(), &toc, loop.uptime_ms - disc_seen.since, disc_seen.tries)) {",
                      watch)                                            # The disc there at power-on: as before.
        busy = watch[watch.index("if (programs_open()"):watch.index("u32 code = xo_dvd_peek(&toc);")]
        self.assertIn("disc_heard(XO_DVD_STOPPED, 0, &toc, loop.uptime_ms - disc_seen.since, disc_seen.tries);", busy)
        self.assertLess(watch.index("xo_menu_screen() == XO_MENU_FILES"), watch.index("xo_dvd_peek(&toc)"))
        self.assertEqual(watch.count("xo_netlog_line("), 1)
        self.assertIn("#define DISC_WATCH_MS 60000u", MAIN)
        self.assertIn("#define DISC_SEEN_AGAIN_MS 1500u", MAIN)
        heard = function("static u32 disc_heard(u32 code, u32 said, const struct xo_dvd_toc *toc, u32 since_ms, u32 asked) {")
        self.assertEqual(heard.count("xo_netlog_line("), 1)
        self.assertIsNone(re.search(r"xo_dvd_\w+\(", heard))            # It calls nothing of the drive's.
        self.assertIn('log_number(line, "LECTEUR : REFUS, PRECISION ", r->sense & 0xffu, "");', MAIN)

    def test_no_new_packet(self):
        sent = sorted(set(re.findall(r"u8 \w+\[12\] = \{(0x[0-9a-f]{2})", DVD)))
        self.assertEqual(sent, ["0x00", "0x03", "0x12", "0x28", "0x43", "0x46", "0x4a", "0x51", "0x5a", "0xbb", "0xbd",
                                "0xbe"])          # AGENTS.md's list (V1.82.3: the questions, tests/test_v1823.py).
        self.assertNotIn("0x1b", DVD)                                   # START STOP UNIT stays out.
        peek = function("u32 xo_dvd_peek(struct xo_dvd_toc *out) {", DVD)
        self.assertIn("peek_said = 0xffffffffu;", peek)
        self.assertIn("peek_said = said;", peek)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
