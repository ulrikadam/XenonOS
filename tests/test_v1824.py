"""V1.82.4 (the user's "les 2", 18 December 2026), on Windows x64.

1. The PlayStation disc read ahead. A game played from a CD-R waited for the drive at every 32 sectors, up to 0.3 s
   (the console, 18 December 2026). The kernel now keeps two windows of 64 whole sectors: the one the emulator read
   last, and the one after it, filled meanwhile by runs of 16 sectors, each begun and then taken without waiting
   (kernel/dvd.c xo_dvd_whole_*, kernel/disk.c xo_disk_ahead_*). Against the simulated drive, each sector taking
   1 ms: what is read is what the disc holds; once the first window is there, reads in order come at once, the
   drive asked between the kernel's other work; a jump aims a window there; a run that fails is read as before;
   a changed disc is refused; stopping lets the drive finish; any other command lets the run end first; the same
   READ CD as before (no new packet).
2. MusicBrainz: no answer at all, or its gateway's trouble (500, 502, 504), asked again as "busy" is; another
   status said with its number; the tray moved stops a question not answered yet (the same disc put back is asked
   again), titles found are kept.
What the console's drive does with it is the console's to say.
"""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from dvd_sim import IsoImage  # noqa: E402
from native_video import load_renderer  # noqa: E402
from test_disc_copy import Bench  # noqa: E402
from test_v1800 import told, turn_program  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
DVD = (ROOT / "kernel/dvd.c").read_text(encoding="utf-8")
DISK = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
NL = "\n"
WHOLE = 2352
OK, TIMEOUT, REFUSED, PENDING = 0, 2, 3, 7
DISC_CHANGED, DISC_ERROR = 107, 102
TREE = {"SYSTEM.CNF": b"BOOT = cdrom:\\SLES_000.00;1\r\n", "SLES_000.00": bytes(range(256)) * 400,
        "MOVIE.STR": bytes((i * 7 + (i >> 11)) & 255 for i in range(2048 * 300))}


class Counts(ctypes.Structure):                         # include/disk.h, struct xo_disk_ahead
    _fields_ = [(name, ctypes.c_uint32) for name in
                ("asked", "ready", "waited", "waited_ms", "longest_ms", "jumps", "runs", "troubles")]


def function(start, text=MAIN):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AheadTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.disc = IsoImage(TREE, system=b"PLAYSTATION")

    def setUp(self):
        lib = self.lib
        self.bench = Bench(lib, self.disc)
        self.addCleanup(self.bench.close)
        self.drive, self.sim = self.bench.drive, self.bench.sim
        each = ctypes.c_uint32()
        self.sectors = lib.xo_disk_image(ctypes.byref(each))
        self.assertEqual((self.sectors, each.value), (len(self.disc.sectors), WHOLE))
        self.assertGreater(self.sectors, 300)
        self.memory = ctypes.create_string_buffer(2 * 64 * WHOLE)
        self.drive.sector_ms = 1                       # Each whole sector takes 1 ms to come.
        self.assertEqual(lib.xo_disk_ahead_start(self.memory, len(self.memory), self.sectors, self.sim.time), 1)
        self.addCleanup(lib.xo_disk_ahead_stop)         # Never left with this memory.

    def read(self, first, count):
        out = ctypes.create_string_buffer(count * WHOLE)
        packets, time = len(self.drive.packets), self.sim.time
        code = self.lib.xo_disk_image_read(first, count, WHOLE, out)
        if code == 0:
            for k in range(count):
                self.assertEqual(out.raw[k * WHOLE:(k + 1) * WHOLE], self.disc.raw(first + k), first + k)
        return code, len(self.drive.packets) - packets, self.sim.time - time

    def turns(self, ms):
        for _ in range(ms):
            self.sim.time += 1
            self.lib.xo_disk_ahead_turn(self.sim.time)

    def counts(self):
        c = Counts()
        self.lib.xo_disk_ahead_counts(ctypes.byref(c))
        return c

    def test_in_order_the_drive_is_asked_meanwhile(self):
        code, packets, waited = self.read(20, 32)       # The first: a window aimed there, two runs waited for.
        self.assertEqual((code, packets), (0, 2))
        self.assertGreaterEqual(waited, 32)
        self.turns(250)                                 # After a lone jump, nothing asked ahead,
        self.assertEqual(self.read(52, 32)[:2], (0, 2))
        for first in range(84, 84 + 32 * 7, 32):       # then, read in order (32 at a time, as PS1.XOA reads,
            self.turns(250)                             # the game going on between), each comes at once:
            self.assertEqual(self.read(first, 32), (0, 0, 0), first)     # nothing asked, no wait.
        c = self.counts()
        self.assertEqual((c.asked, c.ready, c.waited, c.jumps, c.troubles), (9, 7, 2, 1, 0))
        self.assertGreaterEqual(c.waited_ms, 64)
        reads = [p for p in self.drive.packets if p[0] == 0xbe]
        self.assertTrue(all(p[9] == 0xf8 and p[8] <= 16 for p in reads))    # The same READ CD, 16 at most.
        self.assertEqual(self.counts().asked, 0)        # Said, then from 0 again.

    def test_blocks_offered_a_few_at_a_time(self):
        self.drive.raw_block = 4 * WHOLE
        self.assertEqual(self.read(0, 20)[0], 0)
        self.assertEqual(self.read(20, 40)[0], 0)
        self.turns(200)
        self.assertEqual(self.read(60, 30), (0, 0, 0))  # Across both windows.

    def test_a_jump_and_the_disc_s_end(self):
        self.assertEqual(self.read(10, 8)[0], 0)
        code, packets, _ = self.read(300, 12)           # Elsewhere: aimed there.
        self.assertEqual(code, 0)
        self.assertGreaterEqual(packets, 1)
        before = len(self.drive.packets)
        self.turns(300)
        self.assertEqual(len(self.drive.packets), before)       # Jumps only: nothing asked ahead.
        last = self.sectors - 5                         # To the disc's end, never past it.
        self.assertEqual(self.read(last, 5)[0], 0)
        self.turns(100)
        self.assertNotEqual(self.read(self.sectors - 1, 2)[0], 0)
        self.assertEqual(self.counts().jumps, 4)
        self.assertFalse(any(p[0] == 0xbe and int.from_bytes(p[2:6], "big") + p[8] > self.sectors
                             for p in self.drive.packets))

    def test_a_run_that_fails_is_read_as_before(self):
        self.assertEqual(self.read(0, 32)[0], 0)
        self.assertEqual(self.read(32, 32)[0], 0)
        self.drive.raw_refused = True                   # Every READ CD refused now.
        self.turns(100)
        self.assertGreaterEqual(self.counts().troubles, 1)
        self.assertEqual(self.read(64, 32)[0], DISC_ERROR)      # Read as before: refused too, and said.
        self.drive.raw_refused = False
        self.assertEqual(self.read(64, 32)[0], 0)       # As before once the drive gives them again,
        self.assertEqual(self.read(96, 32)[0], 0)
        self.turns(300)
        self.assertEqual(self.read(128, 32), (0, 0, 0))     # and ahead again.

    def test_a_changed_disc_is_refused(self):
        self.assertEqual(self.read(0, 32)[0], 0)
        self.assertEqual(self.read(32, 32)[0], 0)
        self.drive.attention = True                     # The next READ CD: "the disc changed".
        self.turns(100)
        self.assertGreaterEqual(self.counts().troubles, 1)
        self.assertEqual(self.read(64, 32)[0], DISC_CHANGED)

    def test_stopped_the_drive_is_let_finish(self):
        self.assertEqual(self.read(0, 32)[0], 0)
        self.assertEqual(self.read(32, 32)[0], 0)
        self.turns(1)                                   # A run on its way,
        self.assertTrue(self.drive.busy() or self.drive.outgoing)
        self.lib.xo_disk_ahead_stop()                   # taken before the memory is given back.
        self.assertFalse(self.drive.outgoing)
        self.assertEqual(self.drive.read8(7) & 0x88, 0)
        out = ctypes.create_string_buffer(WHOLE)
        self.assertEqual(self.lib.xo_disk_image_read(5, 1, WHOLE, out), 0)     # Read as before since.
        self.assertEqual(out.raw, self.disc.raw(5))

    def test_another_command_lets_the_run_end_first(self):
        self.assertEqual(self.read(0, 32)[0], 0)
        self.assertEqual(self.read(32, 32)[0], 0)
        self.turns(1)
        out = ctypes.create_string_buffer(2048)
        self.assertEqual(self.lib.xo_dvd_read(16, out), 0)      # A READ while a run is on its way: after it.
        self.assertEqual(out.raw, self.disc.read(16))
        self.assertEqual(self.drive.packets[-1][0], 0x28)
        self.assertEqual(self.drive.packets[-2][0], 0xbe)
        self.turns(300)
        self.assertEqual(self.read(64, 32), (0, 0, 0))  # The run kept all the same.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WholeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.disc = IsoImage(TREE, system=b"PLAYSTATION")

    def setUp(self):
        self.bench = Bench(self.lib, self.disc)
        self.addCleanup(self.bench.close)
        self.addCleanup(self.lib.xo_dvd_whole_settle, None)
        self.drive, self.sim = self.bench.drive, self.bench.sim

    def test_never_waiting(self):
        self.drive.sector_ms, self.drive.raw_block = 1, 4 * WHOLE
        out = ctypes.create_string_buffer(16 * WHOLE)
        got = ctypes.c_uint32()
        now = self.sim.time
        self.assertEqual(self.lib.xo_dvd_whole_begin(30, 16, out, now), OK)
        self.assertEqual(self.lib.xo_dvd_whole_step(now, ctypes.byref(got)), PENDING)   # Busy: nothing waited for.
        self.assertEqual((got.value, self.sim.time), (0, now))
        self.sim.time += 16
        steps = 0
        while self.lib.xo_dvd_whole_step(self.sim.time, ctypes.byref(got)) == PENDING:
            steps += 1
            self.assertLess(steps, 50)
        self.assertEqual(got.value, 16 * WHOLE)
        self.assertGreaterEqual(steps, 3)               # A block a look.
        self.assertEqual(out.raw, b"".join(self.disc.raw(30 + k) for k in range(16)))
        self.assertEqual(self.lib.xo_dvd_whole_step(self.sim.time, None), OK)

    def test_refused_and_why(self):
        self.drive.raw_refused = True
        out = ctypes.create_string_buffer(WHOLE)
        self.assertEqual(self.lib.xo_dvd_whole_begin(16, 1, out, 0), OK)
        self.assertEqual(self.lib.xo_dvd_whole_settle(None), REFUSED)
        self.assertEqual(self.drive.packets[-1][0], 0x03)       # Why asked.
        self.assertEqual(self.lib.xo_dvd_whole_begin(16, 17, out, 0), REFUSED)  # More than a run: nothing sent.
        self.assertEqual(self.drive.packets[-1][0], 0x03)

    def test_ten_seconds_at_most(self):
        out = ctypes.create_string_buffer(WHOLE)
        self.assertEqual(self.lib.xo_dvd_whole_begin(16, 1, out, 5000), OK)
        self.drive.stuck = True
        self.assertEqual(self.lib.xo_dvd_whole_step(14999, None), PENDING)
        self.assertEqual(self.lib.xo_dvd_whole_step(15000, None), TIMEOUT)
        self.drive.stuck = False


@unittest.skipUnless(os.name == "nt", "a Windows program")
class MusicBrainzTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exe = turn_program("v1824_cd")

    def test_the_status(self):
        lib = load_renderer()
        for answer, status in ((b"HTTP/1.1 503 Service Temporarily Unavailable\r\n", 503), (b"HTTP/1.0 200 OK\r\n\r\n", 200),
                               (b"", 0), (b"HTTP/1.1 50", 0), (b"<html>oops</html>", 0), (b"HTTP/1.1 418 x", 418)):
            self.assertEqual(lib.xo_cdinfo_status(answer, len(answer)), status, answer)

    def test_no_answer_and_its_gateway_s_trouble_asked_again(self):
        came = told(self.exe, "nothing came")
        self.assertIn("LOG CD AUDIO : MUSICBRAINZ SANS REPONSE, OCTETS 0, REDEMANDE DANS 3 S", came)
        self.assertEqual(came[-1], "IS id 1 done 1 tries 0 state 0 named 1")      # Then found.
        gateway = told(self.exe, "gateway")
        self.assertIn("LOG CD AUDIO : MUSICBRAINZ EN DIFFICULTE, ETAT 502, REDEMANDE DANS 3 S", gateway)
        self.assertEqual(gateway[-1], "IS id 1 done 1 tries 0 state 0 named 1")

    def test_another_status_said(self):
        teapot = told(self.exe, "teapot")
        line = next(l for l in teapot if "NON COMPRISE" in l)
        self.assertRegex(line, r"^LOG CD AUDIO : REPONSE DE MUSICBRAINZ NON COMPRISE, ETAT 418, OCTETS \d+$")
        self.assertEqual(teapot[-1], "IS id 1 done 0 tries 1 state 0 named 0")     # Asked again in 30 s, as before.

    def test_the_tray(self):
        tray = told(self.exe, "tray")
        self.assertIn("LOG CD AUDIO : LE TIROIR A BOUGE, QUESTION A MUSICBRAINZ ARRETEE", tray)
        back = tray.index("-- put back")
        self.assertEqual(sum(l.startswith("OPEN") for l in tray[:back]), 1)      # Not asked again meanwhile,
        self.assertEqual(sum(l.startswith("OPEN") for l in tray[back:]), 1)      # asked again once put back,
        self.assertEqual(tray[-1], "IS id 1 done 1 tries 0 state 0 named 2")     # and its titles kept.


class SourceTests(unittest.TestCase):
    def test_turned_between_the_kernel_s_work(self):
        attend = function("static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
        self.assertIn("            film_pending_show();\n        }\n        step();\n        ahead_turn();", attend)   # V1.83.1: the
        self.assertLess(attend.index("film_pending_show();"), attend.index("        ahead_turn();"))   # picture kept, then the disc.
        self.assertEqual(MAIN.count("ahead_turn();"), 1)
        self.assertIn("    ahead_let_go();\n    if (document.memory)", function("static void document_forget(void) {"))
        play = function("static void disc_game_play(void) {")
        start = play.index("if (each == XO_DVD_AUDIO_BYTES) {")
        self.assertLess(start, play.index("run_program(key, &emulator"))
        self.assertIn("xo_disk_ahead_stop();", function("static void ahead_let_go(void) {"))
        self.assertIn("cd_tray();", MAIN[MAIN.index("if (event.kind == XO_SMC_TRAY) {"):][:400])
        self.assertIn("static void cd_tray(void) {}", MAIN)     # The crash test's build.

    def test_the_same_read_cd(self):
        begin = function("u32 xo_dvd_whole_begin(u32 sector, u32 count, u8 *out, u32 now_ms) {", DVD)
        self.assertIn("{0xbe, 0, (u8)(sector >> 24), (u8)(sector >> 16), (u8)(sector >> 8), (u8)sector,\n"
                      "                      0, 0, (u8)count, 0xf8, 0, 0}", begin)
        self.assertIn("if (later.on) (void)whole_settle(0);", function("static u32 packet(const u8 command[12]) {", DVD))
        firsts = sorted(set(re.findall(r"u8 \w+\[12\] = \{(0x[0-9a-f]{2})", DVD)))
        self.assertEqual(firsts, ["0x00", "0x03", "0x12", "0x28", "0x43", "0x46", "0x4a", "0x51", "0x5a", "0xbb",
                                  "0xbd", "0xbe"])
        self.assertIn("if (ahead.memory && each == XO_DVD_AUDIO_BYTES) return ahead_read(first, count, out);", DISK)

    def test_the_journal_s_line_fits(self):
        text = function("static void ahead_turn(void) {")
        parts = re.findall(r'"([^"]*)"', text)
        line = "".join(p + ("99999" if p.endswith((" ", "S ")) else "") for p in parts)
        self.assertTrue(line.startswith("DISQUE PS1 : DEMANDES "), line)
        sample = ("DISQUE PS1 : DEMANDES 120, PRETES 118, ATTENDUES 2 EN 4500 MS, AU PLUS 3000, SAUTS 12, ENNUIS 0")
        self.assertLessEqual(len(sample), 100)
        for p in ("DISQUE PS1 : DEMANDES ", ", PRETES ", ", ATTENDUES ", " EN ", " MS, AU PLUS ", ", SAUTS ", ", ENNUIS "):
            self.assertIn(p, parts)
        for said in ("JEUX : LE DISQUE EST LU D'AVANCE, 2 FENETRES DE 64 SECTEURS",
                     "JEUX : LE DISQUE N'EST PAS LU D'AVANCE (MEMOIRE)",
                     "CD AUDIO : LE TIROIR A BOUGE, QUESTION A MUSICBRAINZ ARRETEE"):
            self.assertIn('"' + said + '"', MAIN)
            self.assertLessEqual(len(said), 100)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
