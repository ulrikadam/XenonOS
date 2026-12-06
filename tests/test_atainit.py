"""The hard disk's and the drive's controllers prepared by XenonOS (M114,
kernel/atainit.c), run on Windows x64 against a model of the two
controllers. Every access, in order, must be the one libxenon's
xenon_ata_init and xenon_atapi_init make (drivers/diskio/ata.c, followed
and never copied: GRUB's code, GPL version 3 or later); EXPECTED below is
written from that file, line by line. Also: a device absent from the port
(no reset then), a device that never says it is ready (the waits cut and
counted), each rule taken out (FAULTS), and who may start it.

Nothing here was observed on a console.
"""
import ctypes
import os
import re
import unittest

from native_video import ROOT, load_renderer, load_variant, READ_HOOK, WRITE_HOOK, DELAY_HOOK

READ8 = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE8 = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
OK, ABSENT, TROUBLE = range(3)
NONE, DISK, PACKET = range(3)
PLACES = {0: (0xea001300, 0xea001320, 0xd0110000, 1000), 1: (0xea001200, 0xea001220, 0xd0108000, 200)}
_kept = []


class Report(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("code", "kind", "identify_error", "cut")]


def swap(v):
    return ((v >> 24) & 0xff) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | ((v << 24) & 0xff000000)


class Controller:
    """One controller and its device: "disk" answers IDENTIFY, "packet"
    refuses it and answers INQUIRY, "absent" is not on the port, "stuck"
    is always busy."""

    def __init__(self, device, kind):
        self.io, self.io2, self.config, self.settle = PLACES[device]
        self.kind, self.events = kind, []
        self.status = 0x80 if kind == "stuck" else 0x50
        self.error, self.data, self.packet, self.lbalow = 0, 0, [], 0
        self.control = 0x00000307

    def read8(self, address):
        self.events.append("r8 %08x" % address)
        if address == self.io + 7:
            return self.status
        if address == self.io + 1:
            return self.error
        if address == self.io + 3:
            return 0 if self.kind == "absent" else self.lbalow
        return 0x02 if address == self.io2 else 0

    def write8(self, address, value):
        self.events.append("w8 %08x %02x" % (address, value))
        if address == self.io + 3:
            self.lbalow = value
        if address != self.io + 7 or self.kind == "stuck":
            return
        if value == 0xec:
            if self.kind == "disk":
                self.status, self.data = 0x58, 128
            else:
                self.status, self.error = 0x51, 0x04 if self.kind == "packet" else 0x01
        elif value == 0xa0:
            self.status, self.packet = 0x58, []

    def read(self, address):
        self.events.append("r32 %08x" % address)
        if address == self.io + 0x18:
            return self.control
        if address == self.io and self.data:
            self.data -= 1
            if not self.data:
                self.status = 0x50
            return 0x11223344
        return 0

    def write(self, address, value):
        self.events.append("w32 %08x %08x" % (address, value))
        if address == self.io:
            self.packet.append(value)
            if len(self.packet) == 3:
                self.data = 9                              # INQUIRY's 0x24 bytes.

    def delay(self, ms):
        self.events.append("d %d" % ms)


def expected(device, kind):
    """libxenon drivers/diskio/ata.c: xenon_ata_init (or xenon_atapi_init),
    then xenon_ata_init1."""
    io, io2, config, settle = PLACES[device]
    st, out = "r8 %08x" % (io + 7), []
    out += ["w32 %08x 00112400" % (config + 0x60), "w32 %08x 407231be" % (config + 0x80),
            "r32 %08x" % (io + 0x18), "w32 %08x 00000300" % (io + 0x18), "d %d" % settle]
    # xenon_ata_identify: wait_busy, DISK E0, CMD EC, wait_ready, pio_read(512).
    out += [st, "w8 %08x e0" % (io + 6), "w8 %08x ec" % (io + 7), st]
    if kind == "disk":
        out += [st, st] + ["r32 %08x" % io] * 128 + [st]
    else:
        out += [st, "r8 %08x" % (io + 1)]                  # The error: ABRT for a packet device.
        if kind == "packet":                               # xenon_atapi_inquiry_model, xenon_atapi_packet.
            out += ["w8 %08x 00" % (io + 6), "w8 %08x 00" % (io + 1), "w8 %08x 00" % (io + 2),
                    "w8 %08x ff" % (io + 5), "w8 %08x ff" % (io + 4), "w8 %08x a0" % (io + 7), st]
            out += [st, "w32 %08x %08x" % (io, swap(0x12000000)), "w32 %08x %08x" % (io, swap(0x24c00000)),
                    "w32 %08x 00000000" % io, st]                       # xenon_ata_pio_write.
            out += [st, st, st] + ["r32 %08x" % io] * 9 + [st]          # wait_ready, xenon_ata_pio_read.
    # Is a device on the port?
    out += ["w8 %08x 00" % (io + 6), "d 50", "w8 %08x 5a" % (io + 3), "d 50", "r8 %08x" % (io + 3)]
    if kind == "absent":
        return out
    # The reset.
    c = "r8 %08x" % io2
    out += ["w8 %08x 06" % io2, "d 50", "w8 %08x 02" % io2] + [c] * 4 + ["w8 %08x 00" % (io + 6)] + [c] * 4
    return out


def prepare(lib, device, kind):
    model = Controller(device, kind)
    hooks = (READ_HOOK(model.read), WRITE_HOOK(model.write), DELAY_HOOK(model.delay))
    hooks8 = (READ8(model.read8), WRITE8(model.write8))
    _kept.append((hooks, hooks8))
    lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in hooks))
    lib.xo_test_set_hooks8(*(ctypes.cast(h, ctypes.c_void_p) for h in hooks8))
    report = Report()
    code = lib.xo_ata_prepare(device, ctypes.byref(report))
    return code, report, model.events


def scenario(lib):
    for device, kind, code, who in ((0, "disk", OK, DISK), (1, "packet", OK, PACKET), (1, "absent", ABSENT, NONE),
                                    (0, "absent", ABSENT, NONE)):
        got_code, report, events = prepare(lib, device, kind)
        want = expected(device, kind)
        if events != want:
            at = next((i for i, (a, b) in enumerate(zip(events, want)) if a != b), min(len(events), len(want)))
            return "%d %s: event %d is %r, libxenon's %r" % (device, kind, at, events[at] if at < len(events) else None,
                                                             want[at] if at < len(want) else None)
        if (got_code, report.code, report.kind, report.cut) != (code, code, who, 0):
            return "%d %s: report %d %d %d %d" % (device, kind, got_code, report.code, report.kind, report.cut)
    return None


FAULTS = [
    ("a configuration word wrong", "0x407231beu);", "0x407231bfu);"),
    ("the pause left out", "    xo_delay_ms(places[which].settle_ms);\n", ""),
    ("the port not checked", "    if (get(REG_LBALOW) != 0x5au) {", "    if (0) {"),
    ("the reset in the wrong order", "    set2(REG2_CONTROL, 6u);\n    xo_delay_ms(50);\n    set2(REG2_CONTROL, 2u);",
     "    set2(REG2_CONTROL, 2u);\n    xo_delay_ms(50);\n    set2(REG2_CONTROL, 6u);"),
    ("the drive never asked INQUIRY", "    if (error & 4u) {", "    if (0) {"),
    ("the control word's low bits kept", "& 0xfffffff0u);", "& 0xffffffffu);"),
    ("the wrong identity command", "#define CMD_IDENTIFY 0xecu", "#define CMD_IDENTIFY 0xa1u"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AtaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_as_libxenon(self):
        self.assertIsNone(scenario(self.lib))

    def test_a_device_never_ready(self):
        lib = load_variant("kernel/atainit.c", "#define WAIT_MOST 200000u", "#define WAIT_MOST 200u")
        code, report, events = prepare(lib, 0, "stuck")
        self.assertEqual((code, report.cut), (TROUBLE, 3))          # Busy, ready, data: each wait cut once.
        self.assertIn("w8 ea001320 06", events)                     # Still present on the port: reset.

    def test_each_rule_taken_out_is_noticed(self):
        self.assertIsNone(scenario(self.lib))
        for name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(load_variant("kernel/atainit.c", old, new)), name)


class FormTests(unittest.TestCase):
    def setUp(self):
        self.ata = (ROOT / "kernel/atainit.c").read_text(encoding="utf-8")
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def test_two_commands_one_packet(self):
        self.assertEqual(sorted(set(re.findall(r"set\(REG_CMD, (\w+)\)", self.ata))), ["CMD_IDENTIFY", "CMD_PACKET"])
        self.assertIn("#define CMD_IDENTIFY 0xecu", self.ata)
        self.assertIn("#define CMD_PACKET 0xa0u", self.ata)
        self.assertIn("{0x12000000u, 0x24c00000u, 0x00000000u};     /* 12 00 00 00 24 C0, then zeros. */", self.ata)
        self.assertNotIn("0xe7", self.ata.lower().replace("0xe7u", ""))      # Never the drive's key commands.

    def test_after_the_question_or_at_power_on(self):
        self.assertEqual([p.name for p in (ROOT / "kernel").glob("*.c")
                          if "xo_ata_prepare(" in p.read_text(encoding="utf-8") and p.name != "atainit.c"], ["main.c"])
        self.assertEqual(self.main.count("xo_ata_prepare("), 1)
        prepare = self.main[self.main.index("static void ata_prepare(void) {"):]
        self.assertIn("xo_ata_prepare(", prepare[:prepare.index("\n}\n")])
        self.assertEqual(self.main.count("ata_prepare();"), 2)              # M119: the trial and power-on.
        body = self.main[self.main.index("static void ata_trial(void) {"):]
        body = body[:body.index("\n}\n")]
        refuse = body.index("    if (programs_open() || loop.remote_until) {")
        self.assertLess(refuse, body.index("smcserve_stop(SMCSERVE_TRIAL);"))
        self.assertLess(body.index("smcserve_stop(SMCSERVE_TRIAL);"), body.index("ata_prepare();"))
        # At power-on: before the loop, where the disk's service starts (smcserve_boot).
        boot = self.main[self.main.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]
        self.assertEqual(boot.count("ata_prepare();"), 1)
        self.assertLess(boot.index("ata_prepare();"), boot.index("    for (;;) {"))
        self.assertEqual(self.main.count("ata_trial();"), 1)
        self.assertIn("        } else if (action == XO_ACTION_ATA_TRIAL) {\n            ata_trial();", self.main)
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        ask = menu[menu.index("    case XO_MENU_ASK_ATA:"):]
        self.assertIn("return (pressed & XO_PAD_B) ? XO_ACTION_HARDWARE : XO_ACTION_ATA_TRIAL;", ask[:400])

    def test_remote_trials_never_ask_it(self):
        import sys
        sys.path.insert(0, str(ROOT / "scripts"))
        import essai
        self.assertIn("PREPARER LE DISQUE", essai.ONLY_B_ON)
        self.assertIn("MATERIEL DE LA CONSOLE", essai.NEVER_A_ON_TITLE)


if __name__ == "__main__":
    unittest.main()
