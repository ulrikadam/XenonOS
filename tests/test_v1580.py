"""V1.58.0 (the journal of the user's trial of V1.57.0, 12 December 2026: the menu at 9.6 s, the longest turn under
the logo now the key's, 4.8 s ended at 6.8 s; the user's "Oui, continue"): when the key goes to the fast
controller at power-on, its neighbours (the hub, the pads' receiver, the mouse behind the hub) are let go and found
again by the ordinary controller. The kernel waited 2.5 s whatever happened.

- what the ordinary controllers hold is noted first (fast_census_take: each device by its plug and its identity,
  never the key nor the Wi-Fi module, which go to the fast controller; whether a mouse is followed);
- then the wait ends as soon as all of it is back (looked at every 50 ms, a tenth of a second at least), 2.5 s at
  most as before; the journal says how long;
- the key's turn may come at 1 s instead of 2 (the first finding of the devices is over by then).
Nothing here was observed on a console.
"""
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


SOURCE = r'''
#include <stdio.h>
typedef unsigned int u32;
enum { XO_USB_NONE, XO_USB_UNKNOWN, XO_USB_PAD, XO_USB_PAD_RECEIVER, XO_USB_KEY, XO_USB_KEYBOARD };
struct xo_usb_identity { u32 kind, vendor, product, device_class; };
static struct xo_usb_identity plug[2][5];
static u32 mouse;
static u32 xo_usb_ports(u32 c) { return c < 2u ? 5u : 0u; }
static u32 xo_usb_identity(u32 c, u32 p, struct xo_usb_identity *out) {
    if (c >= 2u || p >= 5u || !plug[c][p].kind) return 0;
    *out = plug[c][p];
    return 1;
}
static u32 xo_usb_mouse_there(void) { return mouse; }
@FUNCTIONS@
static void set(u32 c, u32 p, u32 kind, u32 vendor, u32 product) {
    plug[c][p].kind = kind;
    plug[c][p].vendor = vendor;
    plug[c][p].product = product;
}
int main(void) {
    u32 wrong = 0;
    struct fast_census before;
    /* The user's console: on the second controller the key, a hub (the mouse behind it), the Wi-Fi module, the
     * receiver; a keyboard on the first. */
    set(0, 2, XO_USB_KEYBOARD, 0x1038, 0x1622);
    set(1, 0, XO_USB_KEY, 0x13fe, 0x4100);
    set(1, 1, XO_USB_UNKNOWN, 0x0bda, 0x5411);
    set(1, 2, XO_USB_UNKNOWN, 0x045e, 0x0765);
    set(1, 3, XO_USB_PAD_RECEIVER, 0x045e, 0x02a9);
    mouse = 1;
    fast_census_take(&before);
    wrong += (before.count != 3u || !before.mouse) << 0;           /* Keyboard, hub, receiver; not the key nor the module. */
    wrong += (!fast_census_back(&before)) << 1;                      /* All there. */
    /* The key's controller lets go of everything. */
    for (u32 p = 0; p < 5u; ++p) plug[1][p].kind = XO_USB_NONE;
    mouse = 0;
    wrong += fast_census_back(&before) << 2;
    set(1, 1, XO_USB_UNKNOWN, 0x0bda, 0x5411);                       /* The hub, */
    wrong += fast_census_back(&before) << 3;
    set(1, 3, XO_USB_PAD_RECEIVER, 0x045e, 0x02a9);                  /* the receiver, */
    wrong += fast_census_back(&before) << 4;                         /* not the mouse yet. */
    mouse = 1;
    wrong += (!fast_census_back(&before)) << 5;                      /* Everything: the wait ends. */
    set(1, 3, XO_USB_UNKNOWN, 0x1234, 0x5678);                       /* Another device on that plug: not it. */
    wrong += fast_census_back(&before) << 6;
    printf("%u", wrong);
    return 0;
}
'''


class CensusTests(unittest.TestCase):
    def test_the_devices_back(self):
        body = NL.join(function(MAIN, start) for start in (
            "static void fast_census_take(struct fast_census *c) {", "static u32 fast_census_back(const struct fast_census *c) {"))
        census = MAIN[MAIN.index("#define FAST_PLUGS 8u"):MAIN.index("static void fast_census_take(")]
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source, program = out / "v1580_census.c", out / "v1580_census.exe"
        source.write_text(SOURCE.replace("@FUNCTIONS@", census + body), encoding="utf-8", newline=NL)
        built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, built.stderr)
        self.assertEqual(subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout, "0")


class FormTests(unittest.TestCase):
    def test_the_wait_ends_when_all_is_back(self):
        boot = function(MAIN, "static u32 fast_boot(void) {")
        self.assertLess(boot.index("fast_census_take(&before);"), boot.index("xo_usb_storage_fast(&report, with);"))
        self.assertIn("for (; waited < 2500u && !back; ++waited) {", boot)
        self.assertIn("if (waited >= 100u && waited % 50u == 0u) back = fast_census_back(&before);", boot)
        self.assertIn('"CLE RAPIDE AU DEMARRAGE : APPAREILS RETROUVES EN "', boot)
        self.assertNotIn("for (u32 i = 0; i < 2500u; ++i)", boot)

    def test_the_key_s_turn_from_1_s(self):
        self.assertIn("xo_menu_screen() == XO_MENU_MAIN && loop.uptime_ms >= 1000u   /* V1.58.0: 2 s before. */", MAIN)


if __name__ == "__main__":
    unittest.main()
