"""V1.23.4: what the review of the kernel found first (7 December 2026, the user's "Oui, la sécurité").

- A program's text, allowed while its tasks run since V1.23.0, was checked (it ends within 4096 bytes) and
  then read again to its zero: a task taking the zero away in between made the kernel show what follows the
  program's memory. Now the check gives the length, and no more is read (kernel/user.c, kernel/console.c).
- The key switched to high speed by hand: never with a program open.
- Clicks made during a long operation are no longer played after it.
- One random generator: the Wi-Fi's and the fetch's numbers no longer come from a raw state.
- A command by the network only from the home network; a lease's mask and router judged; the
  acknowledgement of the server whose offer was taken; a UDF folder of 1 MiB of entries at most."""
import ctypes
import os
from pathlib import Path
import struct
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
import test_net  # noqa: E402
from native_video import load_renderer  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
CONSOLE = (ROOT / "kernel/console.c").read_text(encoding="utf-8")
USER = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


# ---- the text of a program: the real function, a text whose end was taken away after the check ----
SOURCE = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
static char shown[64];
static u32 count;
static void xo_console_putc(char c) { if (count < 63u) shown[count++] = c; }
@FUNCTION@
int main(void) {
    /* The program's text, then what is not the program's. */
    static char memory[32] = "BONJOUR!SECRET";
    u32 wrong = 0;
    xo_console_puts_most(memory, 8);                    /* Checked as 8 long; its zero is gone by now. */
    wrong += count != 8u || memcmp(shown, "BONJOUR!", 8) != 0;
    count = 0;
    memory[3] = 0;                                      /* Shorter by now: it stops there. */
    xo_console_puts_most(memory, 8);
    wrong += count != 3u;
    count = 0;
    xo_console_puts_most(memory, 0);
    xo_console_puts_most(0, 8);
    wrong += count != 0u;
    printf("%u", wrong);
    return 0;
}
'''

TEXT_FAULTS = [
    ("read to its zero again", "for (u32 i = 0; i < most && text[i]; ++i)", "for (u32 i = 0; text[i]; ++i)"),
    ("one byte too many", "for (u32 i = 0; i < most && text[i]; ++i)", "for (u32 i = 0; i <= most && text[i]; ++i)"),
]


def text_trial(name, change=None):
    body = function(CONSOLE, "void xo_console_puts_most(const char *text, u32 most) {")
    if change:
        assert body.count(change[0]) == 1, change[0]
        body = body.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@FUNCTION@", body), encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    ran = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
    return ran.returncode, ran.stdout


@unittest.skipUnless(os.name == "nt", "a Windows program")
class TextTests(unittest.TestCase):
    def test_no_more_is_shown_than_was_checked(self):
        self.assertEqual(text_trial("texte"), (0, "0"))

    def test_every_fault_is_noticed(self):
        for number, (name, old, new) in enumerate(TEXT_FAULTS):
            with self.subTest(name):
                code, out = text_trial("texte-faute-%d" % number, (old, new))
                self.assertTrue(code != 0 or out != "0", name)

    def test_the_length_goes_from_the_check_to_the_console(self):
        # The check gives the length (tests/test_user.py runs it); thread 0 shows no more.
        self.assertIn("values[0] = xo_user_text_long(program, a, &values[1]);", USER)
        self.assertIn("case CALL_PUTS: xo_console_puts_most((const char *)v[0], v[1]); return 0;", MAIN)
        self.assertNotIn("case CALL_PUTS: xo_console_puts(", MAIN)
        # A program with all rights says how much itself: all of it.
        self.assertIn("static void remote_puts(const char *text) { relay(CALL_PUTS, (u32)text, 0xffffffffu, 0, 0, 0, 0); }", MAIN)
        # Every other text a program gives (a file's name, a site's, a drawn text) is still refused while
        # a task runs: only this one is allowed then (kernel/team.c).
        team = (ROOT / "kernel/team.c").read_text(encoding="utf-8")
        may = function(team, "u32 xo_team_may(u32 program, u32 thread, u32 request) {")
        for name in ("GFX_TEXT", "FILE_READ", "IMAGE_LOAD", "NET_OPEN", "DOC_NAME"):
            self.assertNotIn("XO_REQUEST_" + name, may)
        self.assertIn("case XO_REQUEST_PUTS:", may)


class FormTests(unittest.TestCase):
    def test_clicks_during_a_long_operation_are_dropped(self):
        feed = function(MAIN, "static void pointer_feed(void) {")
        self.assertLess(feed.index("if (loop.working) pointer.count = 0;"), feed.index("if (!pointer.count ||"))
        turn = function(MAIN, "static void pointer_turn(void) {")
        working = turn.index("} else if (loop.working) {")
        self.assertLess(turn.index("} else if (loop.app_running) {"), working)
        self.assertLess(working, turn.index("if (pressed & 1u) pointer_click();"))

    def test_one_generator(self):
        entropy = function(MAIN, "void xo_wifi_entropy(u8 out[16]) {")
        self.assertIn("entropy_take(out, 16);", entropy)
        self.assertNotIn("static u32 stirred[4];", entropy)             # No state of its own any more.
        take = function(MAIN, "static void entropy_take(u8 *out, u32 bytes) {")
        self.assertIn("xo_sha1_finish(&h, block);", take)                # A hash of the pool, never the pool.

    def test_a_udf_folder_has_a_limit(self):
        udf = (ROOT / "kernel/udf.c").read_text(encoding="utf-8")
        limit = udf.index("if (dir_runs.size > 0x100000u) return XO_FAT_BAD_CHAIN;")
        self.assertLess(udf.index("if (dir_runs.type != 4u || dir_runs.big) return XO_FAT_BAD_CHAIN;"), limit)
        self.assertLess(limit, udf.index("for (u32 offset = 0; size - offset >= 38u;) {"))
        iso = (ROOT / "kernel/iso.c").read_text(encoding="utf-8")
        self.assertIn("#define FOLDER_LIMIT 0x100000u", iso)             # The same as an ISO 9660 folder.


def lease_answer(xid, kind, mask, router, server=test_net.ROUTER, address=test_net.LAN):
    """An answer of a box, with the mask and the router this test wants."""
    options = bytes([53, 1, kind, 54, 4]) + server + bytes([51, 4]) + struct.pack(">I", 3600)
    if mask is not None: options += bytes([1, 4]) + mask
    if router is not None: options += bytes([3, 4]) + router
    bootp = struct.pack(">BBBBIHH4s4s4s4s", 2, 1, 6, 0, xid, 0, 0x8000, bytes(4), address, server, bytes(4)) \
        + test_net.BOX_MAC + bytes(10) + bytes(192) + bytes.fromhex("63825363") + options + b"\xff"
    body = test_net.udp(bootp, port=68, source_port=67, source=server, destination=b"\xff" * 4)
    return test_net.frame(test_net.ip(17, body, source=server, destination=b"\xff" * 4), destination=test_net.BROADCAST)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class NetworkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def leased(self, mask, router, address=test_net.LAN):
        d = test_net.Driven(self.lib)
        d.start(9)
        test_net.asked(d.step(0))
        test_net.asked(d.step(1, lease_answer(9, test_net.OFFER, mask, router, address=address)))
        d.step(2, lease_answer(9, test_net.ACK, mask, router, address=address))
        self.assertEqual(d.c.state, test_net.BOUND)
        return d.c.mask, d.c.router

    def test_a_leases_mask_and_router_are_judged(self):
        router = int.from_bytes(test_net.ROUTER, "big")
        self.assertEqual(self.leased(bytes([255, 255, 255, 0]), test_net.ROUTER), (0xffffff00, router))
        self.assertEqual(self.leased(bytes([255, 255, 0, 0]), test_net.ROUTER), (0xffff0000, router))
        # No mask, a mask of nothing, one with holes, one shorter than eight ones: the range's usual one.
        for mask in (None, bytes(4), bytes([255, 0, 255, 0]), bytes([128, 0, 0, 0]), bytes([0, 255, 255, 255])):
            self.assertEqual(self.leased(mask, test_net.ROUTER), (0xffffff00, router), mask)
        self.assertEqual(self.leased(bytes(4), bytes([10, 0, 0, 1]), address=bytes([10, 1, 2, 3]))[0], 0xff000000)
        self.assertEqual(self.leased(bytes(4), bytes([172, 16, 0, 1]), address=bytes([172, 20, 2, 3]))[0], 0xfff00000)
        # A router outside the network, or none: forgotten.
        self.assertEqual(self.leased(bytes([255, 255, 255, 0]), bytes([192, 168, 7, 1])), (0xffffff00, 0))
        self.assertEqual(self.leased(bytes([255, 255, 255, 0]), bytes([8, 8, 8, 8])), (0xffffff00, 0))
        self.assertEqual(self.leased(bytes([255, 255, 255, 0]), None), (0xffffff00, 0))

    def test_only_the_server_of_the_offer_acknowledges(self):
        d = test_net.Driven(self.lib)
        d.start(9)
        test_net.asked(d.step(0))
        test_net.asked(d.step(1, lease_answer(9, test_net.OFFER, bytes([255, 255, 255, 0]), test_net.ROUTER)))
        other = bytes([192, 168, 1, 66])
        d.step(2, lease_answer(9, test_net.ACK, bytes([255, 255, 255, 0]), test_net.ROUTER, server=other))
        self.assertEqual((d.c.state, d.c.address), (test_net.REQUESTING, 0))
        d.step(3, lease_answer(9, test_net.ACK, bytes([255, 255, 255, 0]), test_net.ROUTER))
        self.assertEqual((d.c.state, d.c.address), (test_net.BOUND, test_net.LAN_N))

    def test_a_command_only_from_the_home_network(self):
        self.lib.xo_net_configure(test_net.MAC)
        reply = ctypes.create_string_buffer(1600)

        def taken(source):
            command = test_net.NetCommand()
            data = test_net.frame(test_net.ip(17, test_net.udp(b"PING", source=source), source=source))
            self.lib.xo_net_input(data, len(data), reply, 1600, ctypes.byref(command))
            return command.length
        for home in (test_net.PC, bytes([192, 168, 1, 20]), bytes([10, 0, 0, 7]), bytes([172, 16, 5, 5])):
            self.assertEqual(taken(home), 4, home)
        for outside in (bytes([8, 8, 8, 8]), bytes([172, 32, 0, 1]), bytes([192, 169, 1, 1]), bytes([1, 2, 3, 4]),
                        bytes([127, 0, 0, 1]), bytes(4)):
            self.assertEqual(taken(outside), 0, outside)


if __name__ == "__main__":
    unittest.main()
