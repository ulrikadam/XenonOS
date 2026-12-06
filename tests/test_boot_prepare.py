"""What XenonOS prepares by itself at power-on (M119, kernel/main.c,
docs/DEMARRAGE-SANS-XELL.md): what XeLL's second stage prepares, in its
order (source/lv2/main.c): the system controller's three settings (lines 99
to 101, M117), the screen (line 112, M111), the HDMI sound (line 131, M116),
the disk and the drive (lines 166 and 170, M114). What the loader left is
read before any of it (M113). Since M122 the HDMI sound and the disks come
once the screen shows the logo (still after the screen, as XeLL). Once xenos_init has run, the ten registers the
entry read are read again, the same places, nothing written; the entry's
reading stays the fallback. The journal says it all once it has begun.

Checked by form (kernel_main does not run on the PC); the three preparations
themselves are run on the PC by test_xenos_init, test_hdmi_sound and
test_atainit. Each rule taken out (FAULTS) is noticed.

Nothing here was observed on a console.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# Since M122 the HDMI sound and the disks are prepared under the logo, once the screen shows.
ORDER = ["xenonos_mailbox.selftest_error = xo_selftest();", "    xo_leftover_read(&leftover_seen);",
         "    smc_preinit();", "    boot_video_ready = !xo_video_validate(&xenonos_video_snapshot, &video);",
         "    if (!boot_video_ready) {", "        boot_video_code = video_prepare();",
         "            if (!xo_video_validate(&again, &video)) {",
         "        xenonos_mailbox.video_error = xo_video_validate(&xenonos_video_snapshot, &video);",
         "xo_console_init(", "    vectors_install();", "    boot_hdmi_code = hdmi_prepare();", "    ata_prepare();",
         "    leftover_log();", "    boot_log();", "    for (;;) {"]


def capture_map():
    """Field of the snapshot -> register offset, as arch/powerpc/video_capture.S reads them."""
    capture = (ROOT / "arch/powerpc/video_capture.S").read_text(encoding="utf-8")
    snaps = [(int(a, 16), int(b)) for a, b in re.findall(r"^\s*SNAP (0x[0-9a-f]+), (\d+)", capture, re.M)]
    header = (ROOT / "include/video.h").read_text(encoding="utf-8")
    struct = header[header.index("struct xo_video_snapshot {"):header.index("};", header.index("struct xo_video_snapshot {"))]
    fields = re.findall(r"\b(\w+)[,;]", struct.replace("u32 ", ""))
    return {fields[destination // 4]: offset for offset, destination in snaps}


def problem(main):
    """None when the form is right, else what is wrong."""
    boot = main[main.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]
    at = []
    for piece in ORDER:
        if boot.count(piece) != 1:
            return "not once at power-on: " + piece.strip()
        at.append(boot.index(piece))
    if at != sorted(at):
        return "not in XeLL's order, the reading first"
    if "sound_test();" in boot[:boot.index("    for (;;) {")]:
        return "notes played at power-on"
    # Read again only once xenos_init has run (it wrote nothing on a refusal).
    test = re.search(r"        if \((boot_video_code == [^)]*)\) \{\n            struct xo_video_snapshot again;", boot)
    if not test or sorted(re.findall(r"XO_XENOS_\w+", test.group(1))) != ["XO_XENOS_FAILED", "XO_XENOS_OK", "XO_XENOS_TROUBLE"]:
        return "read again after a refusal, or not after xenos_init"
    # M123: prepared only when the screen is not already libxenon's; else kept.
    ready = boot[boot.index("    if (!boot_video_ready) {"):boot.index("    if (boot_video_source != 2u) {")]
    if "        boot_video_code = video_prepare();" not in ready:
        return "the screen prepared even when it is ready"
    fallback = boot[boot.index("    if (boot_video_source != 2u) {"):]
    if "xo_video_validate(&xenonos_video_snapshot, &video)" not in fallback[:fallback.index("\n    }\n")]:
        return "no fallback to the entry's reading"
    again = main[main.index("static void video_read_again(struct xo_video_snapshot *s) {"):]
    again = again[:again.index("\n}\n")]
    if re.search(r"xo_mmio_write|xo_gpu_show", again):
        return "a write where the screen is read again"
    if "#define SCREEN_REGISTERS 0xec806100u" not in main:
        return "not the entry's registers"
    read = {f: int(o, 16) for f, o in re.findall(r"s->(\w+) = xo_mmio_read32be\(SCREEN_REGISTERS \+ (0x[0-9a-f]+)u\);", again)}
    if read != capture_map() or len(re.findall(r"xo_mmio_read", again)) != 10:
        return "not the ten registers the entry reads, each to its own field"
    log = main[main.index("static void boot_log(void) {"):]
    log = log[:log.index("\n}\n")]
    for said in ('"CONTROLEUR : INTERRUPTIONS PREPAREES COMME XELL (3 REGLAGES)"', "video_log(boot_video_code);",
                 "hdmi_log(boot_hdmi_code);", "    ata_log();"):
        if said not in log:
            return "the journal does not say " + said
    if main.index("static void smcserve_boot(void) {") > main.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):
        return "the disk's service moved"
    return None


def swap(main, first, second):
    return main.replace(first + "\n" + second, second + "\n" + first)


FAULTS = [
    ("the loader's leftovers read after the controller",
     lambda m: swap(m, "    xo_leftover_read(&leftover_seen);\n"
                    "    survey_ok = xo_survey_take((const volatile struct xo_survey *)XO_SURVEY_BASE, &survey_seen);"
                    "   /* V1.11.0 */\n"
                    "    ((volatile struct xo_survey *)XO_SURVEY_BASE)->magic = 0;  /* Taken: a later start does not find"
                    " it again. */",
                    "    smc_preinit();                          /* M117: as XeLL, before the controller's service. */")),
    ("the screen before the controller",
     lambda m: m.replace("    smc_preinit();                          /* M117: as XeLL, before the controller's service. */\n", "")
                .replace("    if (boot_video_source != 2u) {",
                         "    smc_preinit();                          /* M117: as XeLL, before the controller's service. */\n"
                         "    if (boot_video_source != 2u) {")),
    ("the sound before the screen",
     lambda m: m.replace("    boot_hdmi_code = hdmi_prepare();        /* M116, M119: after the screen, as XeLL. */\n", "")
                .replace("        boot_video_code = video_prepare();\n",
                         "        boot_hdmi_code = hdmi_prepare();\n        boot_video_code = video_prepare();\n")),
    ("read again after a refusal",
     lambda m: m.replace("boot_video_code == XO_XENOS_FAILED)", "boot_video_code == XO_XENOS_FAILED || boot_video_code == XO_XENOS_SD)")),
    ("a register read elsewhere", lambda m: m.replace("SCREEN_REGISTERS + 0x34u", "SCREEN_REGISTERS + 0x3cu")),
    ("two registers swapped",
     lambda m: m.replace("s->width = xo_mmio_read32be(SCREEN_REGISTERS + 0x34u);", "s->width = xo_mmio_read32be(SCREEN_REGISTERS + 0x38u);")
                .replace("s->height = xo_mmio_read32be(SCREEN_REGISTERS + 0x38u);", "s->height = xo_mmio_read32be(SCREEN_REGISTERS + 0x34u);")),
    ("no fallback",
     lambda m: m.replace("        xenonos_mailbox.video_error = xo_video_validate(&xenonos_video_snapshot, &video);\n", "")),
    ("the disks not prepared at power-on",
     lambda m: m.replace("    ata_prepare();                          /* M119: the disk's service has not started yet. */\n", "")),
    ("the journal silent on the screen", lambda m: m.replace("    video_log(boot_video_code);\n", "")),
    ("the notes at power-on", lambda m: m.replace("    boot_log();", "    boot_log();\n    sound_test();")),
    ("prepared even when ready", lambda m: m.replace("    if (!boot_video_ready) {", "    if (1) {")),
    ("ready taken without looking", lambda m: m.replace("boot_video_ready = !xo_video_validate(&xenonos_video_snapshot, &video);",
                                                         "boot_video_ready = 1;")),
]


class BootTests(unittest.TestCase):
    def setUp(self):
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def test_as_xell_in_its_order(self):
        self.assertIsNone(problem(self.main))

    def test_the_capture_is_what_the_entry_reads(self):
        self.assertEqual(capture_map(), {"enable": 0x00, "control": 0x04, "base": 0x10, "pitch": 0x20, "offset_x": 0x24,
                                         "offset_y": 0x28, "start_x": 0x2c, "start_y": 0x30, "width": 0x34, "height": 0x38})

    def test_each_rule_taken_out_is_noticed(self):
        for name, change in FAULTS:
            with self.subTest(fault=name):
                changed = change(self.main)
                self.assertNotEqual(changed, self.main, name)
                self.assertIsNotNone(problem(changed), name)

    def test_journal_lines_fit(self):
        for line in re.findall(r'xo_netlog_line\("([^"]*)"\)', self.main[self.main.index("static void boot_log(void) {"):]):
            self.assertLess(len(line), 100, line)


if __name__ == "__main__":
    unittest.main()
