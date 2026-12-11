"""The Wi-Fi joined again after a link lost by itself (M107), executed on
Windows x64: kernel/wifiscan.c counts the links lost by themselves (never one
left on purpose) and gives the waits of the new tries; kernel/main.c, which
makes the tries from the menu or the network's page only, is checked by
form."""
import ctypes
import os
import struct
import unittest
from native_video import ROOT, load_renderer, load_variant
import test_wificonnect                     # The module, not its class: its tests run once.

PLAN = [10000, 30000, 60000, 120000, 300000, 600000, 1200000, 1800000]


def run_loss_rules(lib):
    """Every rule of the losses and the plan, in one go (AssertionError: the rule broken)."""
    # V1.46.0: after the eighth, every half hour for as long as it takes (it gave up for good).
    assert [lib.xo_wifi_retry_wait(i) for i in range(len(PLAN) + 2)] == PLAN + [1800000, 1800000], "the plan of the tries"
    assert lib.xo_wifi_retry_wait(0xffffffff) == 1800000, "never given up"
    t = test_wificonnect.ConnectTests("test_disconnecting")
    t.lib = lib
    t.setUp()
    try:
        start = lib.xo_wifi_losses()
        t.online()
        lib.xo_wifi_disconnect()
        assert lib.xo_wifi_losses() == start, "a link left on purpose counted as lost"
        t.hub.unplug(2)
        module = t.online()
        module.pending.append(struct.pack("<IIH", 0xbeefface, 3, 3))
        lib.xo_wifi_watch()
        assert (lib.xo_wifi_online(), lib.xo_wifi_losses()) == (0, start + 1), "a link cut by the box not counted"
        t.hub.unplug(2)
        module = t.online()
        module.deaf_data = True
        for index in range(8):
            lib.xo_netlog_line(b"LIGNE %d" % index)
            lib.xo_wifi_log()
        assert (lib.xo_wifi_online(), lib.xo_wifi_losses()) == (0, start + 2), "a deaf module not counted"
        t.hub.unplug(2)
        module = t.online()
        t.lease_turns(0, 3)
        module.dhcp_answers = False
        for now in (43200000, 86400000, 86402000, 86404000, 86406000, 86408000):
            t.lease_turns(now, 3)
        assert (lib.xo_wifi_online(), lib.xo_wifi_losses()) == (0, start + 3), "a router gone silent not counted"
        t.hub.unplug(2)
        t.online()
        t.hub.unplug(2)
        lib.xo_usb_poll()
        t.serve(10)
        assert (lib.xo_wifi_online(), lib.xo_wifi_losses()) == (0, start + 4), "a module gone not counted"
        lib.xo_wifi_disconnect()
        assert lib.xo_wifi_losses() == start + 4, "a disconnection after a loss counted again"
    finally:
        t.tearDown()


def scenario(lib):
    try:
        run_loss_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RetryTests(unittest.TestCase):
    def test_every_rule_holds(self):
        self.assertIsNone(scenario(load_renderer()))

    def test_about_an_hour_of_tries(self):
        lib = load_renderer()
        self.assertEqual(sum(PLAN) // 1000, 4120)                   # 69 minutes, then it says it gave up.
        self.assertTrue(all(a < b for a, b in zip(PLAN, PLAN[1:])))


FAULTS = [
    ("a link cut by the box not counted", "            ++link_losses;\n            xo_netlog_line(\"WIFI : LIAISON PERDUE (LA BOX A COUPE)\");",
     "            xo_netlog_line(\"WIFI : LIAISON PERDUE (LA BOX A COUPE)\");"),
    ("a deaf module not counted", "            ++link_losses;\n            xo_netlog_line(\"WIFI : LIAISON PERDUE (ENVOIS SANS REPONSE)\");",
     "            xo_netlog_line(\"WIFI : LIAISON PERDUE (ENVOIS SANS REPONSE)\");"),
    ("a module gone not counted", "        ++link_losses;\n        xo_netlog_line(\"WIFI : LIAISON PERDUE (VOIE DE DONNEES)\");",
     "        xo_netlog_line(\"WIFI : LIAISON PERDUE (VOIE DE DONNEES)\");"),
    ("a router gone silent not counted", "        ++link_losses;\n        xo_wifi_disconnect();", "        xo_wifi_disconnect();"),
    ("a link left on purpose counted as lost",
     "void xo_wifi_disconnect(void) {\n    static struct xo_wifi_join left;\n    if (!link.online) return;",
     "void xo_wifi_disconnect(void) {\n    static struct xo_wifi_join left;\n    if (!link.online) return;\n    ++link_losses;"),
    ("never given up",                          # V1.46.0: as it was before: nothing after the eighth try.
     "    return waits[attempt < sizeof(waits) / sizeof(waits[0]) ? attempt : sizeof(waits) / sizeof(waits[0]) - 1u];",
     "    return attempt < sizeof(waits) / sizeof(waits[0]) ? waits[attempt] : 0;"),
    ("the plan of the tries", "{10000u, 30000u, 60000u,", "{1000u, 30000u, 60000u,"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RetryFaultTests(unittest.TestCase):
    def test_each_rule_taken_out_is_noticed(self):
        for name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(load_variant("kernel/wifiscan.c", old, new)), name)


class RetryFormTests(unittest.TestCase):
    def test_the_tries_only_from_the_menu_or_the_network_page(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertIn("        if (loop.wifi_retrying && !action && !loop.app_running && !programs_open() && !loop.working\n"
                      "            && (xo_menu_screen() == XO_MENU_MAIN || xo_menu_screen() == XO_MENU_NETWORK)\n"
                      "            && loop.uptime_ms - loop.wifi_retry_from >= loop.wifi_retry_wait) {\n"
                      "            wifi_retry_now();", main)
        # The loop's, since V1.5.3 one right after the backup when it lost the Wi-Fi (backup_run), and since
        # V1.46.0 one while a program that uses the network is in front (wifi_retry_in_program).
        self.assertEqual(main.count("wifi_retry_now();"), 3)
        inside = main[main.index("static void wifi_retry_in_program(void) {"):]
        inside = inside[:inside.index(chr(10) + "}" + chr(10))]
        self.assertIn("    if (!(socks_memory || nas_net_memory) || loop.working) return;", inside)
        self.assertIn("    if (loop.uptime_ms - loop.wifi_retry_from < loop.wifi_retry_wait) return;", inside)
        self.assertEqual(inside.count("wifi_retry_now();"), 1)
        run = main[main.index("static void backup_run(void) {"):]
        run = run[:run.index(chr(10) + "}" + chr(10))]
        self.assertIn("    if (wifi_before && !xo_wifi_online()) {", run)
        self.assertEqual(run.count("wifi_retry_now();"), 1)
        self.assertIn("        if (loop.wifi_retrying && xo_wifi_online()) loop.wifi_retrying = 0;", main)
        now = main[main.index("static void wifi_retry_now(void) {"):]
        now = now[:now.index("\n}\n")]
        # The same way as at power-on: nothing new; since V1.6.0 once more after a deaf module was started again.
        self.assertEqual(now.count("wifi_reconnect()"), 2)
        self.assertIn("    } else if (result == 3u) {\n        loop.wifi_retrying = 0;", now)
        plan = main[main.index("static void wifi_retry_plan(u32 attempt) {"):]
        plan = plan[:plan.index("\n}\n")]
        self.assertIn("    loop.wifi_retrying = wait != 0;", plan)
        self.assertEqual(main.count("wifi_retry_plan(0);"), 2)      # V1.46.0: the menu's, and a program's turn.
        renew = main[main.index("            xo_netlog_line(\"RESEAU : ADRESSES REDEMANDEES\");"):]
        self.assertIn("            if (!xo_wifi_online()) {            /* M107: the Wi-Fi joined again, now. */",
                      renew[:400])
        wifi = (ROOT / "kernel/wifiscan.c").read_text(encoding="utf-8")
        self.assertEqual(wifi.count("++link_losses;"), 5)        # V1.41.1: and the module that no longer answers.
        leave = wifi[wifi.index("void xo_wifi_disconnect(void) {"):]
        self.assertNotIn("link_losses", leave[:leave.index("\n}\n")])


if __name__ == "__main__":
    unittest.main()
