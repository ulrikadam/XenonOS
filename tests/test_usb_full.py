"""V1.6.0 (M135), the USB "à 100 %" (the user's request), by the form; the
Wi-Fi's whole path runs in test_wifi*.py against the simulated module, which
since V1.6.0 hands its data packet by packet as on the bus (usb_sim.py): the
controller gathers a whole frame into one transfer.

1. The Wi-Fi's data: a whole frame per IN transfer, a send as one transfer
   on an OUT line of its own (no read withdrawn), the pool's last page for
   the frames, and the module drained between two commands of the key.
2. The key fast at power-on with its neighbours (M43B's way).
3. A deaf module started again once after a loss.
And the small loader keeps its own code (XO_IN_LOADER).
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
USB = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


class WifiPathTests(unittest.TestCase):
    def test_a_whole_frame_per_transfer(self):
        # V1.40.1: the kernel's own version (the small loader's comes first, 64 bytes a read).
        kernel = USB[USB.index("/* V1.40.1: the buffer of the batch's read"):]
        poll = function(kernel, "u32 xo_usb_wifi_data_poll(u8 *out, u32 capacity, u32 *bytes) {")
        arm = function(kernel, "static void wifi_rx_arm(u8 *line) {")
        self.assertIn("static u8 *wifi_rx_buffer(u32 rank) { return rank ? WIFI_RING + (rank - 1u) * 2048u : WIFI_RX; }",
                      kernel)
        self.assertIn("td_fill(td + use * 16u, TD_IN | TD_ROUND, bus(buffer), WIFI_FRAME_TD, bus(td + next * 16u));", arm)
        self.assertIn("u8 *buffer = wifi_rx_buffer(wifi_rx_rank(slot));", poll)
        self.assertIn("u32 wrong = done > WIFI_FRAME_TD || done > capacity;", poll)
        self.assertIn("WIFI_FRAME_TD = XO_USB_WIFI_FRAME + 64u", USB)
        wifiscan = (ROOT / "kernel/wifiscan.c").read_text(encoding="utf-8")
        self.assertIn("xo_usb_wifi_data_poll(frame, sizeof(frame), &got);", wifiscan)

    def test_a_send_is_one_transfer_on_a_line_of_its_own(self):
        send = function(USB, "static u32 wifi_send(u32 pipe, const u8 *data, u32 bytes, u32 limit_ms) {")
        kernel = send[:send.index("#endif")]
        self.assertIn("bulk_line(wifi.controller, out_line, &wifi.tail[1][0], 0, WIFI_TX, bytes, limit_ms);", kernel)
        self.assertNotIn("wifi_data_cancel", kernel)                 # No read withdrawn any more.
        self.assertIn("bytes % wifi.packet == 0u", kernel)           # Whole packets: an empty one ends it.
        self.assertIn("enum { AT_WIFI3_ED = 2688,", USB)
        self.assertIn("wifi_data_pipe(data, memory + AT_WIFI3_ED, to.address, WIFI_DATA_ENDPOINT, packet, 0);", USB)

    def test_the_frames_in_the_pools_last_page(self):
        self.assertIn("enum { AT_WIFI_FRAMES = AT_FAST + FAST_BYTES, AT_WIFI_RING = AT_WIFI_FRAMES + 4096, "
                      "WIFI_RX_SLOTS = 6 };", USB)
        self.assertIn("#define WIFI_RX (xo_usb_pool + AT_WIFI_FRAMES)", USB)
        self.assertIn("#define WIFI_RING (xo_usb_pool + AT_WIFI_RING)", USB)
        usb_h = (ROOT / "include/usb.h").read_text(encoding="utf-8")
        self.assertIn("#define XO_USB_POOL_BYTES 61440u", usb_h)
        self.assertIn("#define XO_USB_POOL_BYTES 20480u                /* The small loader's, unchanged. */", usb_h)

    def test_drained_between_two_commands_of_the_key(self):
        self.assertIn("if (storage_turn) storage_turn();", USB)
        turn = function(MAIN, "static void usb_storage_turn(void) {")
        self.assertIn("xo_wifi_service(0);", turn)
        self.assertIn("timebase_low() - usb_turn_at < XO_TIMEBASE_HZ / 100u", turn)
        self.assertIn("usb_turn_inside", turn)                       # Never inside itself.
        self.assertIn("xo_usb_storage_on_turn(usb_storage_turn);", MAIN)


class FastAndRestartTests(unittest.TestCase):
    def test_the_key_fast_at_power_on_with_its_neighbours(self):
        boot = function(MAIN, "static u32 fast_boot(void) {")
        self.assertIn("u32 with = (shares & ~XO_SHARES_KEYBOARD) != 0u;", boot)
        self.assertIn("u32 code = xo_usb_storage_fast(&report, with);", boot)
        self.assertNotIn("PAS AU DEMARRAGE, VOISINS", boot)
        self.assertLess(boot.index("xo_usb_storage_fast(&report, with);"), boot.rindex("step();"))

    def test_a_deaf_module_started_again_once(self):
        now = function(MAIN, "static void wifi_retry_now(void) {")
        self.assertIn("if (!xo_wifi_online() && result == 0u && !loop.wifi_restarted) {", now)
        self.assertLess(now.index("xo_wifi_restart()"), now.rindex("result = wifi_reconnect();"))
        self.assertIn("loop.wifi_restarted = 0;", now)
        wifi = (ROOT / "kernel/wifi.c").read_text(encoding="utf-8")
        restart = function(wifi, "u32 xo_wifi_restart(void) {")
        self.assertIn("return xo_wifi_probe(&probe, 1);", restart)
        self.assertNotIn("xo_console", restart)                      # Nothing on the screen.


class LoaderTests(unittest.TestCase):
    def test_the_loader_keeps_its_own_code(self):
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertIn('if source.endswith(".c"):', build)
        self.assertEqual(len(re.findall(r"#ifn?def XO_IN_LOADER", USB)) >= 6, True)
        self.assertIn("#define SCSI_AT scsi_at                     /* The loader keeps its own name and code. */", USB)


if __name__ == "__main__":
    unittest.main()
