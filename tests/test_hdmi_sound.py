"""The sound of the HDMI switched on by XenonOS (M116, kernel/xenos_init.c and
kernel/smc.c), run on Windows x64 against the board of tests/xenos_model.py:
for an HDMI monitor, the eleven I2C writes of libxenon's xenon_sound_init
(drivers/xenon_sound/sound.c), in its order, then 8D 01 01; for a DVI
monitor, the 8D message alone; for another cable or a silent controller,
nothing; the 8D message refused outside a trial; each rule taken out
(FAULTS); who may start it.

Nothing here was observed on a console.
"""
import ctypes
import os
import unittest

from native_video import ROOT, load_renderer, load_variant
from test_xenos_init import attach
from xenos_model import BOARDS, Board, edid_block

OK, NO_ANSWER, NOT_HDMI, DVI, TROUBLE = range(5)
# libxenon drivers/xenon_sound/sound.c, xenon_sound_init, "HDMI audio enable".
WRITES = [(0x0214, 0x11), (0x0202, 0x03), (0x0203, 0x00), (0x0204, 0x18), (0x0205, 0x00), (0x021d, 0x40),
          (0x0221, 0x02), (0x0222, 0x2b), (0x022f, 0x01), (0x023e, 0x3f), (0x02df, 0x10)]
SOUND_ON = "s " + bytes([0x8d, 1, 1]).ljust(16, b"\0").hex()


class Report(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("code", "avpack", "dve", "monitor", "written", "failed",
                                                     "messages")]


def i2c_write(reg, value):
    """libxenon's xenon_smc_i2c_write: 11 20 00 BD 00 00 reg value (0x200 and above)."""
    return "s " + bytes([0x11, 0x20, 0, 0x3d | 0x80, 0, 0, reg & 0xff, value]).ljust(16, b"\0").hex()


def hdmi_edid():
    """An EDID with a CEA extension holding HDMI's vendor block (00-0C-03)."""
    first = bytearray(edid_block())
    first[126] = 1
    first[127] = (-sum(first[:127])) & 0xff
    cea = bytearray(128)
    cea[0], cea[1] = 0x02, 3
    block = bytes([0x65, 0x03, 0x0c, 0x00, 0x10, 0x00])
    cea[4:4 + len(block)] = block
    cea[2] = 4 + len(block)
    cea[127] = (-sum(cea[:127])) & 0xff
    return bytes(first + cea)


def trial(lib, **change):
    board = Board(**{**BOARDS["trinity_hdmi"], **change})
    attach(lib, board)
    report = Report()
    code = lib.xo_hdmi_sound_trial(ctypes.byref(report))
    return code, report, [e for e in board.events if e.startswith("s ")]


def scenario(lib):
    code, report, sent = trial(lib, edid=hdmi_edid())
    if code != OK or (report.monitor, report.written, report.failed) != (1, 11, 0):
        return "HDMI: code %d, monitor %d, %d written, %d failed" % (code, report.monitor, report.written, report.failed)
    if sent[-12:] != [i2c_write(r, v) for r, v in WRITES] + [SOUND_ON]:
        return "HDMI: the last messages %r" % sent[-12:]
    if sent.count(SOUND_ON) != 1 or not sent[0].startswith("s 0f") or not sent[1].startswith("s 1110"):
        return "HDMI: the first questions, or 8D twice"
    if lib.xo_smc_sound_on() != 4:
        return "the gate left open after the trial"
    code, report, sent = trial(lib)                                   # A monitor without the CEA extension.
    if code != DVI or report.written or any(i2c_write(r, v) in sent for r, v in WRITES) or sent[-1] != SOUND_ON:
        return "DVI: code %d, %d written" % (code, report.written)
    for what, change, expected in (("component cable", dict(avpack=0x4c), NOT_HDMI),
                                   ("an old ANA chip", dict(dve_raw=0x3), NOT_HDMI),
                                   ("a silent controller", dict(silent=True), NO_ANSWER)):
        code, report, sent = trial(lib, **change)
        if code != expected or SOUND_ON in sent or len(sent) > 2 or report.written:
            return "%s: code %d, %d messages" % (what, code, len(sent))
    # Outside a trial, the 8D message is refused; with the gate open, sent.
    board = Board(**BOARDS["trinity_hdmi"])
    attach(lib, board)
    if lib.xo_smc_sound_on() != 4 or board.events:
        return "8D sent outside a trial"
    lib.xo_smc_bridge_gate(1)
    try:
        if lib.xo_smc_sound_on() != 0 or board.events != [SOUND_ON]:
            return "8D not sent with the gate open"
    finally:
        lib.xo_smc_bridge_gate(0)
    return None


FAULTS = [
    ("kernel/smc.c", "8D outside a trial", "    if (!bridge_open) return 4;\n    return send(message);", "    return send(message);"),
    ("kernel/xenos_init.c", "a value wrong", "{0x0222, 0x2b}", "{0x0222, 0x2c}"),
    ("kernel/xenos_init.c", "the order changed", "    {0x0214, 0x11}, {0x0202, 0x03},", "    {0x0202, 0x03}, {0x0214, 0x11},"),
    ("kernel/xenos_init.c", "the monitor not asked", "        if (monitor) {\n            for", "        if (1) {\n            for"),
    ("kernel/xenos_init.c", "the cable not checked", "    } else if (!cable) {", "    } else if (0) {"),
    ("kernel/xenos_init.c", "the gate left open", "    xo_smc_bridge_gate(0);                     /* Closed again (M116). */\n", ""),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HdmiSoundTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_as_libxenon(self):
        self.assertIsNone(scenario(self.lib))

    def test_each_rule_taken_out_is_noticed(self):
        for path, name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(load_variant(path, old, new)), name)


class FormTests(unittest.TestCase):
    def setUp(self):
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")

    def test_after_the_question_or_at_power_on(self):
        self.assertEqual(self.main.count("xo_hdmi_sound_trial("), 1)
        prepare = self.main[self.main.index("static u32 hdmi_prepare(void) {"):]
        self.assertIn("xo_hdmi_sound_trial(", prepare[:prepare.index("\n}\n")])
        self.assertEqual(self.main.count("hdmi_prepare();"), 3)            # M119: the trial and power-on;
        self.assertEqual(self.main.count("hd_sound_again();"), 3)          # V1.13.0: after a new screen.
        body = self.main[self.main.index("static void hdmi_sound_trial(void) {"):]
        body = body[:body.index("\n}\n")]
        self.assertLess(body.index("    if (programs_open() || loop.remote_until) {"), body.index("hdmi_prepare();"))
        boot = self.main[self.main.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]
        self.assertEqual(boot.count("hdmi_prepare();"), 1)
        self.assertEqual(self.main.count("hdmi_sound_trial();"), 1)
        # M124: X on the sound's card, or the Workshop's entry; the question either way.
        self.assertIn("                if (e->what == DO_SOUND) show(XO_MENU_ASK_SOUND);", self.menu)
        self.assertIn("    case DO_SOUND_ASK:\n        show(XO_MENU_ASK_SOUND);", self.menu)
        self.assertEqual(self.menu.count("show(XO_MENU_ASK_SOUND)"), 2)
        ask = self.menu[self.menu.index("    case XO_MENU_ASK_SOUND:\n        if"):]
        self.assertIn("            return XO_ACTION_SOUND_TRIAL;", ask[:300])
        smc = (ROOT / "kernel/smc.c").read_text(encoding="utf-8")
        self.assertEqual([p.name for p in (ROOT / "kernel").glob("*.c")
                          if "xo_smc_sound_on(" in p.read_text(encoding="utf-8") and p.name != "smc.c"], ["xenos_init.c"])
        self.assertIn("static const u8 message[16] = {0x8d, 0x01, 0x01};", smc)

    def test_never_the_general_outputs(self):
        sound = (ROOT / "kernel/xenos_init.c").read_text(encoding="utf-8")
        sound = sound[sound.index("/* ---- M116"):]
        sound = sound[:sound.index("#ifndef XO_IN_LOADER")]          # V1.10.0 and V1.12.0 follow: not the sound.
        self.assertNotIn("xenon_gpio", sound)
        self.assertNotIn("write32", sound)

    def test_remote_trials_never_ask_it(self):
        import sys
        sys.path.insert(0, str(ROOT / "scripts"))
        import essai
        self.assertIn("PREPARER LE SON", essai.ONLY_B_ON)


if __name__ == "__main__":
    unittest.main()
