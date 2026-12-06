"""The system controller's interrupts prepared as XeLL prepares them (M117,
kernel/main.c, smc_preinit): XeLL Reloaded's source/lv2/main.c, lines 99 to
101 ("irqs preinit (SMC related)"), three writes in the chip's order:

    *(volatile uint32_t*)0xea00106c = 0x1000000;
    *(volatile uint32_t*)0xea001064 = 0x10;
    *(volatile uint32_t*)0xea00105c = 0xc000000;

Checked by form (kernel/main.c does not run on the PC): the three writes,
their values and order, nothing read, once at power-on, after what the
loader left was read and before the loop where the controller's service
starts; since M119, before the screen is prepared, as XeLL does. Each rule
taken out (FAULTS) is noticed.

Nothing here was observed on a console.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WRITES = ["    xo_mmio_write32be(SMC_CLOCK, SMC_CLOCK_XELL);", "    xo_mmio_write32be(SMC_PRE_MASK, 0x00000010u);",
          "    xo_mmio_write32be(SMC_PRE_ROUTE, 0x0c000000u);"]


def problem(main):
    """None when the form is right, else what is wrong."""
    try:
        body = main[main.index("static void smc_preinit(void) {"):]
        body = body[:body.index("\n}\n")]
    except ValueError:
        return "no smc_preinit"
    if [line for line in body.splitlines() if "xo_mmio_" in line] != WRITES:
        return "the writes are not XeLL's three, in its order"
    for name, value in (("SMC_CLOCK", "0xea00106cu"), ("SMC_CLOCK_XELL", "0x01000000u"), ("SMC_PRE_MASK", "0xea001064u"),
                        ("SMC_PRE_ROUTE", "0xea00105cu")):
        if not re.search(r"#define %s %s\b" % (name, value), main):
            return name + " is not " + value
    if main.count("smc_preinit();") != 1:
        return "not once"
    start = main.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {")
    boot = main[start:]
    if not (boot.index("    xo_leftover_read(&leftover_seen);") < boot.index("    smc_preinit();")
            < boot.index("video_prepare();") < boot.index("    for (;;) {")):
        return "not after the reading of what the loader left, or not before the screen and the loop"
    if main.index("static void smcserve_boot(void) {") > start:
        return "the service's start moved"
    return None


FAULTS = [
    ("a value changed", "    xo_mmio_write32be(SMC_PRE_MASK, 0x00000010u);", "    xo_mmio_write32be(SMC_PRE_MASK, 0x00000011u);"),
    ("the order changed", WRITES[1] + "\n" + WRITES[2], WRITES[2] + "\n" + WRITES[1]),
    ("a write left out", WRITES[2] + "\n", ""),
    ("read first", WRITES[0] + "\n" + WRITES[1], "    (void)xo_mmio_read32be(SMC_CLOCK);\n" + WRITES[0] + "\n" + WRITES[1]),
    ("after the loop starts", "    smc_preinit();                          /* M117: as XeLL, before the controller's service. */\n", ""),
]


class PreinitTests(unittest.TestCase):
    def setUp(self):
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def test_as_xell(self):
        self.assertIsNone(problem(self.main))

    def test_each_rule_taken_out_is_noticed(self):
        for name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertEqual(self.main.count(old), 1, name)
                self.assertIsNotNone(problem(self.main.replace(old, new)), name)


if __name__ == "__main__":
    unittest.main()
