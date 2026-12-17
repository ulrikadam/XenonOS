"""V1.62.0 (lot 6 of the kernel's review of 10 December 2026, screen and sound; the user's "il reste ça à faire" of
15 December 2026). The journal of that day: the screen's EDID read at every power-on for the HDMI sound, 3 103
messages to the system controller, 3.7 s before the USB controllers start.

- the controller's answer is looked for at once, as libxenon does, instead of once after each wait of a
  millisecond (kernel/smc.c); readings of the port's state only (on the console this made the controller
  slower: every eighth of a millisecond since V1.62.1, tests/test_v1621.py);
- the EDID in one pass instead of libxenon's two: the very messages of its second pass, a third fewer; each byte
  with a budget, so that a line kept busy ends the reading instead of holding the console 40 s
  (kernel/xenos_init.c, below libxenon's text, which is unchanged);
- an HDMI cable without an EDID (a television switched on after the console): asked again now and then, with
  27 of libxenon's messages, and the sound prepared again once a screen answers (kernel/main.c, hdmi_late);
- the power-on's 1080p that passed with incidents is not kept (nobody is asked at power-on): the 720p again;
- the chip's interface checked again after the screen was set anew while running;
- the sound's start is left as it is (libxenon's own expression): eleven kernels tried on the console had its
  table at eleven places; a kernel that puts it where none was tried fails here.
The small loader does not change. Nothing here was observed on a console.
"""
import ctypes
import os
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from native_video import load_renderer  # noqa: E402
from test_hdmi_sound import SOUND_ON, WRITES, Report, hdmi_edid, i2c_write  # noqa: E402
from test_xenos_init import attach  # noqa: E402
from xenos_model import BOARDS, Board, edid_block  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
XENOS = (ROOT / "kernel/xenos_init.c").read_text(encoding="utf-8")
SMC = (ROOT / "kernel/smc.c").read_text(encoding="utf-8")
NL = chr(10)
OK, NO_ANSWER, NOT_HDMI, DVI, TROUBLE = range(5)
LOCK = "s " + bytes([0x11, 3]).ljust(16, b"\0").hex()
UNLOCK = "s " + bytes([0x11, 5]).ljust(16, b"\0").hex()
DATA = "s " + bytes([0x11, 0x11, 1, 0xb9, 0, 0xb9, 0xf4]).ljust(16, b"\0").hex()    # libxenon's read of 0x1f4.
STATE = "s " + bytes([0x11, 0x11, 1, 0xb9, 0, 0xb9, 0xf2]).ljust(16, b"\0").hex()   # And of 0x1f2.


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def ddc_write(reg, value):
    """libxenon's xenon_smc_i2c_write to a DDC register (0x1d0 to 0x1f5): 11 21 00 B9 00 00 reg value."""
    return "s " + bytes([0x11, 0x21, 0, 0xb9, 0, 0, reg & 0xff, value]).ljust(16, b"\0").hex()


def offsets(sent):
    """The EDID's bytes asked for, in order (the offset's two registers, 0x1ee and 0x1ef, then the reading)."""
    high = low = 0
    asked = []
    for message in sent:
        raw = bytes.fromhex(message[2:])
        if raw[:2] == bytes([0x11, 0x21]) and raw[6] == 0xee:
            high = raw[7]
        elif raw[:2] == bytes([0x11, 0x21]) and raw[6] == 0xef:
            low = raw[7]
        elif message == DATA:
            asked.append(high << 8 | low)
    return asked


def with_extensions(count, claimed=None):
    first = bytearray(edid_block())
    first[126] = count if claimed is None else claimed
    first[127] = (-sum(first[:127])) & 0xff
    return bytes(first) + bytes(hdmi_edid()[128:]) * count


class Busy(Board):
    """A screen that keeps the line busy `polls` times for each byte (None: for ever)."""

    def __init__(self, polls=None, **board):
        super().__init__(**board)
        self.polls, self.left = polls, 0

    def answer(self, m):
        if m[0] == 0x11 and m[1] == 0x21 and m[6] == 0xf3 and m[7] == 4:      # "start".
            self.left = self.polls
        if m[0] == 0x11 and m[1] == 0x11 and m[6] == 0xf2 and (self.left is None or self.left):
            if self.left:
                self.left -= 1
            return bytes([0x11, 0, 0, 0x10])
        return super().answer(m)


class Late(Board):
    """A controller whose answer is there only after `late` looks at its port."""

    def __init__(self, late, **board):
        super().__init__(**board)
        self.late, self.looks = late, 0

    def port_read(self, address):
        if address == 0xea001094 and self.inbox:
            self.looks += 1
            if self.looks <= self.late:
                return 0
            self.looks = 0
        return super().port_read(address)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class Native(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def board(self, kind=Board, **change):
        board = kind(**{**BOARDS["trinity_hdmi"], **change})
        attach(self.lib, board)
        return board

    def sound(self, board):
        report = Report()
        code = self.lib.xo_hdmi_sound_trial(ctypes.byref(report))
        return code, report, [e for e in board.events if e.startswith("s ")]

    def cost(self):
        passes, cut = ctypes.c_uint32(), ctypes.c_uint32()
        self.lib.xo_xenos_edid_cost(ctypes.byref(passes), ctypes.byref(cut))
        return passes.value, cut.value

    def held(self):
        room = ctypes.c_uint32()
        at = self.lib.xo_xenos_edid(ctypes.byref(room))
        return ctypes.string_at(at, room.value) if at else None


class OnePassTests(Native):
    def test_each_byte_once_in_order(self):
        edid = hdmi_edid()
        code, report, sent = self.sound(self.board(edid=edid))
        self.assertEqual((code, report.monitor, report.written, report.failed), (OK, 1, 11, 0))
        self.assertEqual(offsets(sent), list(range(256)))                   # libxenon: 0..127, then 0..255.
        self.assertEqual(self.held()[:256], edid)
        self.assertEqual(self.cost(), (1, 0))
        self.assertEqual(self.lib.xo_hdmi_sound_blind(), 0)
        self.assertEqual(sent[-12:], [i2c_write(r, v) for r, v in WRITES] + [SOUND_ON])
        self.assertEqual(sent.count(LOCK), sent.count(UNLOCK))

    def test_the_messages_of_libxenons_second_pass(self):
        # ddc_init once (its nine writes between a lock and its release), then for each byte libxenon's
        # ddc_read_byte: nothing else before the HDMI chip's eleven settings.
        _, _, sent = self.sound(self.board(edid=hdmi_edid()))
        start = [LOCK, ddc_write(0x1ec, 0), ddc_write(0x1ed, 0xa0), ddc_write(0x1f0, 1), ddc_write(0x1f1, 0),
                 ddc_write(0x1f5, 1), ddc_write(0x1f3, 0xf), ddc_write(0x1f3, 0xa), ddc_write(0x1f3, 9),
                 ddc_write(0x1f2, 0x60), UNLOCK]
        at = sent.index(LOCK)
        self.assertEqual(sent[at:at + len(start)], start)
        each = sent[at + len(start):-12]
        self.assertEqual(len(each), 256 * 7)
        for i in range(256):
            self.assertEqual(each[i * 7:i * 7 + 7], [LOCK, ddc_write(0x1ee, 0), ddc_write(0x1ef, i), ddc_write(0x1f3, 4),
                                                     STATE, DATA, UNLOCK], i)
        self.assertEqual(report_messages(self), len(sent) - 1)             # 8D goes without an answer.

    def test_no_extension_a_dvi_screen_not_blind(self):
        code, report, sent = self.sound(self.board())
        self.assertEqual((code, report.monitor, report.written), (DVI, 0, 0))
        self.assertEqual(offsets(sent), list(range(128)))
        self.assertEqual(self.lib.xo_hdmi_sound_blind(), 0)                 # Its EDID came: never asked again.
        self.assertEqual(self.lib.xo_hdmi_screen_probe(), 0)

    def test_four_extensions_at_most(self):
        for claimed, read in ((2, 3), (4, 5), (9, 5)):
            with self.subTest(claimed=claimed):
                _, _, sent = self.sound(self.board(edid=with_extensions(4, claimed)))
                self.assertEqual(offsets(sent), list(range(read * 128)))

    def test_a_wrong_first_block_four_passes_then_none(self):
        wrong = bytearray(hdmi_edid())
        wrong[127] ^= 0x55
        code, report, sent = self.sound(self.board(edid=bytes(wrong)))
        self.assertEqual((code, report.monitor, report.written), (DVI, 0, 0))
        self.assertEqual(offsets(sent), list(range(128)) * 4)               # libxenon tries four times too.
        self.assertEqual(self.cost(), (4, 0))
        self.assertIsNone(self.held())
        self.assertEqual(self.lib.xo_hdmi_sound_blind(), 1)
        self.assertEqual(sent[-1], SOUND_ON)

    def test_a_header_libxenon_would_fix(self):
        nearly = bytearray(hdmi_edid())
        nearly[1] = 0x00                                                    # Seven of its eight bytes; its sum is
        # right once the header is put back, as libxenon does (edid_is_valid).
        code, report, _ = self.sound(self.board(edid=bytes(nearly)))
        self.assertEqual((code, report.monitor), (OK, 1))
        self.assertEqual(self.held()[:8], bytes([0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0]))


def report_messages(case):
    report = Report()
    board = case.board(edid=hdmi_edid())
    case.lib.xo_hdmi_sound_trial(ctypes.byref(report))
    return report.messages


class BudgetTests(Native):
    def test_a_line_kept_busy_ends_the_reading(self):
        board = self.board(Busy, edid=hdmi_edid())
        code, report, sent = self.sound(board)
        self.assertEqual((code, report.monitor, report.written), (DVI, 0, 0))
        self.assertLess(report.messages, 130)                               # It was the layer's 20 000.
        self.assertEqual(sent.count(STATE), 96)                             # A hundred messages for the byte.
        self.assertEqual(offsets(sent), [])
        self.assertEqual(self.cost(), (1, 1))
        self.assertEqual(self.lib.xo_hdmi_sound_blind(), 1)
        self.assertEqual(sent.count(LOCK), sent.count(UNLOCK))              # The lock released all the same.
        self.assertEqual(sent[-2:], [UNLOCK, SOUND_ON])
        self.assertEqual(self.lib.xo_smc_sound_on(), 4)                     # The gate closed.

    def test_a_slow_screen_is_waited_for(self):
        for polls in (1, 30, 90):
            with self.subTest(polls=polls):
                code, report, sent = self.sound(self.board(Busy, polls=polls))
                self.assertEqual(code, DVI)                                 # No extension: its EDID came.
                self.assertEqual(offsets(sent), list(range(128)))
                self.assertEqual(self.cost(), (1, 0))
                self.assertEqual(self.lib.xo_hdmi_sound_blind(), 0)

    def test_the_stop_is_the_kernels_only(self):
        self.assertIn("#ifndef XO_IN_LOADER" + NL + "/* V1.62.0: a stop before MESSAGES_MOST", XENOS)
        self.assertIn("#else" + NL + "#define MESSAGES_LEFT (xs.messages < MESSAGES_MOST)" + NL + "#endif", XENOS)
        self.assertIn("    if (xs.sent && MESSAGES_LEFT) {", XENOS)
        byte = function(XENOS, "static u32 edid_byte(u32 at, u8 *to) {")
        self.assertLess(byte.index("messages_stop = 0;"), byte.index("xenon_smc_i2c_ddc_lock(0);"))


class ProbeTests(Native):
    def blind(self, **change):
        board = self.board(Busy, **change)
        self.sound(board)
        self.assertEqual(self.lib.xo_hdmi_sound_blind(), 1)
        del board.events[:]
        return board

    def test_a_screen_switched_on_later(self):
        board = self.blind()
        self.assertEqual(self.lib.xo_hdmi_screen_probe(), 0)                # Still busy.
        self.assertEqual(self.lib.xo_hdmi_sound_blind(), 1)
        del board.events[:]
        board.polls = board.left = 0                                        # It answers now.
        board.edid = hdmi_edid()
        self.assertEqual(self.lib.xo_hdmi_screen_probe(), 1)
        sent = [e for e in board.events if e.startswith("s ")]
        self.assertEqual(len(sent), 11 + 2 * 7)                             # ddc_init, two bytes.
        self.assertEqual(offsets(sent), [0, 1])
        self.assertTrue(all(bytes.fromhex(e[2:])[1] in (3, 5, 0x11, 0x21) for e in sent))      # The DDC only.
        self.assertNotIn(SOUND_ON, sent)
        self.assertEqual(sent.count(LOCK), sent.count(UNLOCK))
        self.assertEqual(self.lib.xo_smc_sound_on(), 4)                     # The gate closed.
        code, report, sent = self.sound(board)                              # Then the sound, the power-on's way.
        self.assertEqual((code, report.monitor, report.written), (OK, 1, 11))
        self.assertEqual(self.lib.xo_hdmi_sound_blind(), 0)
        self.assertEqual(self.lib.xo_hdmi_screen_probe(), 0)                # Never over an EDID that is held.

    def test_not_a_screen(self):
        board = self.blind()
        board.polls = board.left = 0
        for head in (b"\xff\xff", b"\x00\x00", b"\xff\x00"):                # A line left high, or low.
            with self.subTest(head=head):
                board.edid = head + hdmi_edid()[2:]
                self.assertEqual(self.lib.xo_hdmi_screen_probe(), 0)

    def test_a_busy_line_costs_little(self):
        board = self.blind()
        self.assertEqual(self.lib.xo_hdmi_screen_probe(), 0)
        sent = [e for e in board.events if e.startswith("s ")]
        self.assertLess(len(sent), 120)
        self.assertEqual(sent.count(LOCK), sent.count(UNLOCK))

    def test_not_asked_without_an_hdmi_cable_or_a_controller(self):
        for change in (dict(avpack=0x4c), dict(silent=True)):
            with self.subTest(change=change):
                board = self.board(**change)
                self.sound(board)
                self.assertEqual(self.lib.xo_hdmi_sound_blind(), 0)
                before = len(board.events)
                self.assertEqual(self.lib.xo_hdmi_screen_probe(), 0)
                self.assertEqual(len(board.events), before)                 # Nothing sent.


# The controller's answer asked for at once (V1.62.0) made the controller itself slower on the console: it is
# asked for every eighth of a millisecond since V1.62.1 (tests/test_v1621.py).


# ---- kernel/main.c: the late sound's turn, compiled as it is
SOURCE = r"""
#include <stdio.h>
typedef unsigned int u32;
#define XO_NETLOG_WIDTH 160
static struct { u32 uptime_ms, working, app_running; } loop;
static u32 blind, open_programs, there, probes, prepared, logged;
static u32 xo_hdmi_sound_blind(void) { return blind; }
static u32 xo_hdmi_screen_probe(void) { probes++; return there; }
static u32 programs_open(void) { return open_programs; }
static u32 hdmi_prepare(void) { prepared++; if (there == 1u) blind = 0; return blind ? 3u : 0u; }
static void hdmi_log(u32 code) { (void)code; }
static void xo_netlog_line(const char *line) { (void)line; logged++; }
#define log_number(line, label, value, tail) ((void)(line), (void)(label), (void)(value), (void)(tail))
@FUNCTIONS@
static u32 run(u32 from, u32 to) {                  /* A turn every 10 ms; how many times the screen was asked. */
    u32 before = probes;
    for (loop.uptime_ms = from; loop.uptime_ms < to; loop.uptime_ms += 10u) hdmi_late_turn();
    return probes - before;
}
int main(void) {
    u32 wrong = 0;
    wrong += (run(0, 60000) != 0) << 0;             /* Not blind: never asked. */
    blind = 1;
    wrong += (run(60000, 60000 + 20000) != 4) << 1; /* Every 5 s, */
    loop.working = 1;
    wrong += (run(80000, 100000) != 0) << 2;        /* never while something works, */
    loop.working = 0, open_programs = 1;
    wrong += (run(100000, 110000) != 0) << 3;       /* nor with a program open, */
    open_programs = 0, loop.app_running = 1;
    wrong += (run(110000, 120000) != 0) << 4;       /* nor one running. */
    loop.app_running = 0;
    wrong += (run(120000, 120000 + 300000) != 10) << 5;    /* After two minutes, every 30 s. */
    wrong += (prepared != 0) << 6;                  /* Nothing prepared while no screen answers. */
    there = 2;                                      /* Two bytes come, but the whole EDID does not: */
    wrong += (run(420000, 420000 + 600000) != 3 || prepared != 3) << 7;     /* three preparations, then no more. */
    wrong += (run(1020000, 1020000 + 600000) != 0) << 8;
    printf("%u\n", wrong);
    return 0;
}
"""


class LateTests(unittest.TestCase):
    def test_the_late_sound_s_turn(self):
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        at = MAIN.index("#define HDMI_LATE_SOON_MS 5000u")
        text = MAIN[at:MAIN.index("#endif", at)]
        source = out / "v1620_late.c"
        source.write_text(SOURCE.replace("@FUNCTIONS@", text), encoding="utf-8", newline=NL)
        exe = out / "v1620_late.exe"
        subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(exe)],
                       check=True)
        self.assertEqual(subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.strip(), "0")

    def test_once_it_answers_prepared_and_never_asked_again(self):
        out = ROOT / "build/host-tests"
        at = MAIN.index("#define HDMI_LATE_SOON_MS 5000u")
        text = MAIN[at:MAIN.index("#endif", at)]
        tail = SOURCE[SOURCE.index("int main(void) {"):]
        main = """int main(void) {
    u32 wrong = 0;
    blind = 1;
    wrong += (run(0, 5000) != 0) << 0;              /* Not in the power-on's first five seconds. */
    wrong += (run(5000, 12000) != 2) << 1;
    there = 1;                                      /* The television is switched on. */
    wrong += (run(12000, 60000) != 1 || prepared != 1 || logged != 1) << 2;
    wrong += (loop.working != 0) << 3;
    wrong += (run(60000, 600000) != 0 || prepared != 1) << 4;
    printf("%u\\n", wrong);
    return 0;
}
"""
        source = out / "v1620_late_once.c"
        source.write_text(SOURCE.replace(tail, main).replace("@FUNCTIONS@", text), encoding="utf-8", newline=NL)
        exe = out / "v1620_late_once.exe"
        subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(exe)],
                       check=True)
        self.assertEqual(subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.strip(), "0")


class FormTests(unittest.TestCase):
    def test_the_late_sound_from_the_main_loop(self):
        loop = MAIN[MAIN.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]
        self.assertIn("        hd_turn();                              /* V1.12.0: the 1080p's time to answer. */" + NL
                      + "        if (!action) hdmi_late_turn();", loop)
        self.assertEqual(MAIN.count("hdmi_late_turn();"), 1)
        late = function(MAIN, "static void hdmi_late_turn(void) {")
        self.assertLess(late.index("loop.working++;"), late.index("hdmi_prepare();"))
        self.assertLess(late.index("xo_hdmi_screen_probe()"), late.index("hdmi_prepare();"))
        self.assertEqual(MAIN.count("xo_hdmi_screen_probe("), 1)

    def test_what_it_cost_on_the_journal(self):
        log = function(MAIN, "static void hdmi_log(u32 code) {")
        for piece in ('"SON HDMI : EN "', '" MS, ATTENTES "', '", IDENTITE DE L\'ECRAN : PASSES "',
                      '", COUPEE (LIGNE OCCUPEE)"', '", PAS VENUE"'):
            self.assertIn(piece, log)
        prepare = function(MAIN, "static u32 hdmi_prepare(void) {")
        self.assertIn("xo_smc_ask_waited() - waited", prepare)

    def test_the_power_on_s_1080p_with_incidents_is_not_kept(self):
        hd = function(MAIN, "static void hd_boot(void) {")
        self.assertIn("u32 back = hd_try.code == XO_XENOS_TROUBLE, back_code = 0;", hd)
        self.assertIn("if (back) back_code = video_prepare();", hd)
        self.assertLess(hd.index("back_code = video_prepare();"), hd.index("hd_screen_again(served);"))
        self.assertIn("    } else if (hd_try.code == XO_XENOS_OK) {" + NL + "        hd_sound_again();" + NL
                      + "        hd_try.kept = 1;", hd)
        self.assertEqual(hd.count("hd_try.kept = 1;"), 1)
        self.assertNotIn("settings_save", hd)                               # The setting stays: tried at the next one.
        # The menu's trial keeps its question: with incidents too, the user says within 15 s.
        asked = function(MAIN, "static void hd_set(void) {")
        self.assertIn("if (hd_try.code == XO_XENOS_OK || hd_try.code == XO_XENOS_TROUBLE) {", asked)

    def test_the_chip_checked_again_after_a_new_screen(self):
        again = function(MAIN, "static void chip_ui_again(void) {")
        self.assertIn("if (chip_ui.recheck) {", again)
        self.assertIn("right = chip_ui_check(&worst);", again)
        self.assertIn("chip_ui_off(0xfcu);", again)
        self.assertEqual(MAIN.count("chip_ui.recheck = 1;"), 2)             # The trial and its way back.
        self.assertIn("chip_ui.recheck = 1;", function(MAIN, "static void hd_set(void) {"))
        self.assertIn("chip_ui.recheck = 1;", function(MAIN, "static void hd_back(const char *why) {"))
        self.assertNotIn("chip_ui.recheck", function(MAIN, "static void hd_boot(void) {"))    # chip_ui_boot checks.

    def test_libxenons_text_and_the_loader_s_code(self):
        self.assertGreater(XENOS.index("static struct edid *edid_one_pass(void) {"), XENOS.index("/* LIBXENON-END */"))
        sound = function(XENOS, "static struct edid *sound_edid(void) {")
        self.assertIn("struct edid *edid = edid_one_pass();", sound)
        self.assertIn("#define sound_edid xenos_get_edid", XENOS)           # The loader reads as before.
        trial = function(XENOS, "u32 xo_hdmi_sound_trial(struct xo_hdmi_sound_report *out) {")
        self.assertEqual(trial.count("#ifndef XO_IN_LOADER"), 2)
        self.assertEqual(trial.count("sound_blind"), 2)

    def test_the_sound_s_table_where_sound_was_heard(self):
        # kernel/sound.c starts the sound as libxenon does, with a value made of its table's address. Eleven
        # kernels tried on the console (V1.49.0 to V1.61.0) had the table at 0x270600 to 0x282600: bits 12 to 19
        # do not matter. A kernel that puts it elsewhere was never heard: try its sound on the console first,
        # then widen this.
        elf = ROOT / "build/xenon.elf"
        if not elf.exists():
            self.skipTest("no build")
        from verify_elf import verify
        table = verify(elf.read_bytes())["symbols"]["xo_sound_table"]
        self.assertEqual(table & 0xfff00fff, 0x00200600, hex(table))
        sound = (ROOT / "kernel/sound.c").read_text(encoding="utf-8")
        self.assertEqual(sound.count("xo_mmio_write32le(SOUND_CONTROL, xo_mmio_read32le(SOUND_TABLE) | 0x01000000u);"), 2)


if __name__ == "__main__":
    unittest.main()
