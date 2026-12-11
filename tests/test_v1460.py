"""V1.46.0 (the user's "Oui, lot 4", 10 December 2026): the console gets up again by itself.

Nothing new is sent to any device: a device is found again the way it is when it is plugged in (its plug
reset, its identification), a plug of the fast controller is given back the way it already was.

1. A device whose identification fails is tried again twice, half a second apart (it was tried once).
2. A plug an ordinary controller switched off with its device still there: the device is found again, three
   times at most since the plug was last empty.
3. USB addresses are used again once their device has left (nothing was recognised after 126 plug-ins).
4. A key that answers no more (two link failures in a row) is found again, three times at most; a fast key
   goes back to the ordinary controller and is found again there.
5. The fast controller stopped, or one of its plugs switched off: the key and the Wi-Fi module go back to the
   ordinary controller (a stopped controller kept the module "at high speed" for ever).
6. The cable's address and the Wi-Fi's link are asked for again for as long as it takes (tests/test_net.py,
   tests/test_wifiretry.py); the Wi-Fi is joined again while a program that uses the network is in front
   (kernel/main.c: its text only).

The devices and controllers are the simulator's (tests/usb_sim.py), written from my own understanding: that a
real key or module comes back after its plug is reset again is NOT known. Nothing here was observed on a
console.
"""
import ctypes
import os
import unittest
from pathlib import Path

from fat_image import FatImage
from usb_sim import OHCI, UsbKey, plain_device, wired_pad

import test_usb as basic
import test_v1430 as reception

ROOT = Path(__file__).resolve().parents[1]
NL = chr(10)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class OrdinaryTests(basic.UsbTests):
    for _name in [n for n in dir(basic.UsbTests) if n.startswith("test_")]:
        locals()[_name] = None
    del _name

    def polls(self, count=1):
        for _ in range(count):
            self.lib.xo_usb_poll()

    def said(self, *words):
        return [line.strip() for line in self.lines() if any(word in line for word in words)]

    # ---- 1. an identification that fails
    def test_a_device_that_answers_late_is_identified_at_the_second_try(self):
        device = plain_device()
        device.dead = True
        self.sim.devices[OHCI[0]].plug(0, device)
        self.started()
        self.polls()
        self.assertEqual(len(self.said("  ECHEC")), 1)
        self.polls(9)
        self.assertEqual(self.said("NOUVEL ESSAI"), [])             # Half a second: ten looks.
        device.dead = False
        self.polls()
        self.assertEqual(self.said("NOUVEL ESSAI"), ["USB : PRISE 0 DU CONTROLEUR 0, NOUVEL ESSAI 1 SUR 2"])
        self.assertEqual(len(self.said("  IDENTITE")), 1)
        self.assertEqual(len(self.said("  ECHEC")), 1)
        self.polls(40)
        self.assertEqual(len(self.said("NOUVEL ESSAI", "ABANDON")), 1)      # Identified: nothing more.

    def test_two_more_tries_then_left_until_it_is_plugged_again(self):
        hub = self.sim.devices[OHCI[0]]
        device = plain_device()
        device.dead = True
        hub.plug(1, device)
        self.started()
        self.polls(60)
        self.assertEqual(len(self.said("  ECHEC")), 3)
        self.assertEqual(self.said("NOUVEL ESSAI", "ABANDON"),
                         ["USB : PRISE 1 DU CONTROLEUR 0, NOUVEL ESSAI 1 SUR 2",
                          "USB : PRISE 1 DU CONTROLEUR 0, NOUVEL ESSAI 2 SUR 2",
                          "USB : PRISE 1 DU CONTROLEUR 0, ABANDON : A REBRANCHER"])
        hub.unplug(1)
        self.polls()
        self.clear()
        device.dead = False
        hub.plug(1, device)                                         # Plugged again: counted afresh.
        self.polls(30)
        self.assertEqual(len(self.said("  IDENTITE")), 1)
        self.assertEqual(self.said("NOUVEL ESSAI", "ABANDON", "  ECHEC"), [])

    def test_a_device_that_is_not_followed_is_not_tried_again(self):
        self.sim.devices[OHCI[0]].plug(0, plain_device())          # Identified, of no kind the kernel follows.
        self.started()
        self.polls(60)
        self.assertEqual(len(self.said("  IDENTITE")), 1)
        self.assertEqual(self.said("NOUVEL ESSAI", "ABANDON", "  ECHEC"), [])

    # ---- 2. a plug switched off by the controller
    def cut(self, hub, port):
        hub.port[port] = (hub.port[port] & ~2) | 0x20000            # No longer enabled, and it says so.

    def test_a_pad_whose_plug_was_cut_comes_back(self):
        hub = self.sim.devices[OHCI[0]]
        hub.plug(2, wired_pad())
        self.started()
        self.polls()
        self.assertTrue(self.pad() and self.pad().connected)
        self.clear()
        self.cut(hub, 2)
        self.polls()
        self.assertEqual(self.said("COUPEE", "REMISE EN ROUTE"),
                         ["USB : PRISE 2 DU CONTROLEUR 0 COUPEE, APPAREIL TOUJOURS BRANCHE",
                          "USB : PRISE 2 DU CONTROLEUR 0, REMISE EN ROUTE 1 SUR 3"])
        self.assertEqual(hub.port[2] & 3, 3)                        # Reset again: enabled.
        self.assertEqual(len(self.said("MANETTE FILAIRE")), 1)      # Found again as if just plugged in,
        self.assertTrue(self.pad() and self.pad().connected)        # and followed again.
        self.polls(30)
        self.assertEqual(len(self.said("REMISE EN ROUTE")), 1)      # Once.

    def test_three_times_at_most_since_the_plug_was_empty(self):
        hub = self.sim.devices[OHCI[0]]
        pad = wired_pad()
        hub.plug(2, pad)
        self.started()
        self.polls()
        for _ in range(4):
            self.cut(hub, 2)
            self.polls(3)
        self.assertEqual(self.said("REMISE EN ROUTE", "ABANDON"),
                         ["USB : PRISE 2 DU CONTROLEUR 0, REMISE EN ROUTE 1 SUR 3",
                          "USB : PRISE 2 DU CONTROLEUR 0, REMISE EN ROUTE 2 SUR 3",
                          "USB : PRISE 2 DU CONTROLEUR 0, REMISE EN ROUTE 3 SUR 3",
                          "USB : PRISE 2 DU CONTROLEUR 0, ABANDON : A REBRANCHER"])
        hub.unplug(2)
        self.polls()
        hub.plug(2, pad)
        self.polls()
        self.clear()
        self.cut(hub, 2)
        self.polls()
        self.assertEqual(self.said("REMISE EN ROUTE"), ["USB : PRISE 2 DU CONTROLEUR 0, REMISE EN ROUTE 1 SUR 3"])

    # ---- 3. addresses
    def test_addresses_are_used_again(self):
        hub = self.sim.devices[OHCI[0]]
        stays, other = plain_device(), plain_device()
        hub.plug(0, stays)
        hub.plug(1, other)
        self.started()
        self.polls()
        self.assertEqual((stays.address, other.address), (1, 2))
        given = []
        for _ in range(300):                                        # More than twice round the 127.
            comes = plain_device()
            hub.plug(2, comes)
            self.polls()
            given.append(comes.address)
            hub.unplug(2)
            self.polls()
            self.clear()
        self.assertTrue(all(1 <= a <= 127 for a in given), given[:10])
        self.assertNotIn(1, given)                                  # Never the one of a device still there,
        self.assertNotIn(2, given)
        self.assertEqual(given[:3], [3, 4, 5])
        self.assertEqual(given[124:128], [127, 3, 4, 5])            # and round again after 127.
        self.assertEqual((stays.address, other.address), (1, 2))
        self.assertEqual(self.said("PLUS D'ADRESSE"), [])

    # ---- 4. a key that answers no more
    def key_at(self, port=1):
        key = UsbKey(FatImage({"A.TXT": b"x" * 600}, sectors_per_cluster=8))
        self.sim.devices[OHCI[0]].plug(port, key)
        self.started()
        self.polls()
        self.assertGreater(self.lib.xo_usb_storage_blocks(), 0)
        return key

    def read(self, block=0):
        out = ctypes.create_string_buffer(512)
        return self.lib.xo_usb_storage_read(block, out)

    def test_a_key_that_answers_no_more_is_found_again(self):
        key = self.key_at()
        generation = self.lib.xo_usb_storage_generation()
        self.assertEqual(self.read(), 0)
        key.silent = True
        self.assertNotEqual(self.read(), 0)
        self.polls(3)
        self.assertEqual(self.said("REMISE EN ROUTE"), [])          # One failure: not yet.
        self.assertNotEqual(self.read(), 0)                         # Two in a row.
        key.silent = False
        self.clear()
        self.polls()
        self.assertEqual(self.said("CLE USB : NE REPOND PLUS"), ["CLE USB : NE REPOND PLUS, REMISE EN ROUTE 1 SUR 3"])
        self.assertEqual(self.read(), 0)                            # It reads again,
        self.assertNotEqual(self.lib.xo_usb_storage_generation(), generation)      # as a key just plugged in.
        self.polls(30)
        self.assertEqual(len(self.said("CLE USB : NE REPOND PLUS")), 1)

    def test_one_failure_between_good_commands_is_not_two_in_a_row(self):
        key = self.key_at()
        for _ in range(4):
            key.silent = True
            self.assertNotEqual(self.read(), 0)                     # One failure,
            key.silent = False
            self.assertEqual(self.read(), 0)                        # then a command that goes well: forgotten.
            self.polls(2)
        self.assertEqual(self.said("CLE USB : NE REPOND PLUS"), [])

    def test_a_key_is_revived_three_times_at_most(self):
        key = self.key_at()
        for _ in range(4):
            key.silent = True
            self.read()
            self.read()
            key.silent = False
            self.polls()
        self.assertEqual(self.said("CLE USB : NE REPOND PLUS"),
                         ["CLE USB : NE REPOND PLUS, REMISE EN ROUTE 1 SUR 3",
                          "CLE USB : NE REPOND PLUS, REMISE EN ROUTE 2 SUR 3",
                          "CLE USB : NE REPOND PLUS, REMISE EN ROUTE 3 SUR 3",
                          "CLE USB : NE REPOND PLUS, A REBRANCHER"])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FastTests(reception.Bench):
    def said(self, *words):
        return [line.strip() for line in self.lines() if any(word in line for word in words)]

    def clear(self):
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()

    def polls(self, count=1):
        for _ in range(count):
            self.lib.xo_usb_poll()

    def plug_of(self, what):
        """The fast controller's plug of the key or of the module, found by cutting nothing: the key answers
        at address 1, the module at 2 (kernel/usb.c)."""
        ours = [i for i, status in enumerate(self.fast().portsc) if status & 0x2005 == 0x0005]
        self.assertEqual(len(ours), 2)
        for plug in ours:
            device = self.hub.device[plug]
            if (what == "key") == (device is self.key): return plug
        self.fail("no plug for " + what)

    def test_a_stopped_controller_gives_everything_back(self):
        self.online()
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_usb_wifi_is_fast()), (1, 1))
        self.assertEqual(self.lib.xo_ehci_stopped(), 0)
        controller = self.fast()
        controller.cmd &= ~1                                        # As a host system error leaves it:
        controller.sts |= 0x1010                                    # halted, the error said.
        self.assertEqual(self.lib.xo_ehci_stopped(), 1)
        self.clear()
        self.polls()
        self.assertEqual(self.said("CONTROLEUR ARRETE"), ["USB RAPIDE : CONTROLEUR ARRETE, RETOUR A LA VITESSE ORDINAIRE"])
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_usb_wifi_is_fast()), (0, 0))
        self.assertEqual(self.lib.xo_ehci_stopped(), 0)             # Off: nothing more is asked of it.
        self.polls(3)                                               # The ordinary controller finds them again.
        self.assertGreater(self.lib.xo_usb_storage_blocks(), 0)
        self.assertEqual(self.lib.xo_usb_storage_is_fast(), 0)
        self.assertIsNotNone(self.file(b"A.TXT"))                   # The key reads, at ordinary speed.
        self.assertEqual(self.hub.port[self.hub.device.index(self.module)] & 3, 3)     # The module is there too.
        self.polls(30)
        self.assertEqual(len(self.said("CONTROLEUR ARRETE")), 1)    # Told once.

    def test_the_module_s_plug_cut_gives_the_module_back_and_keeps_the_key_fast(self):
        self.online()
        plug = self.plug_of("module")
        self.clear()
        self.fast().portsc[plug] &= ~4
        self.polls()
        self.assertEqual(self.said("MODULE WIFI :"), ["MODULE WIFI : PRISE COUPEE, RENDU AU CONTROLEUR ORDINAIRE"])
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_usb_wifi_is_fast()), (1, 0))
        self.assertIsNotNone(self.file(b"A.TXT"))
        self.polls(3)
        self.assertEqual(self.hub.port[plug] & 3, 3)                # Found again by the ordinary controller.
        self.assertEqual(len(self.said("MODULE WIFI : PRISE COUPEE")), 1)

    def test_the_key_s_plug_cut_gives_the_key_back_and_keeps_the_module_fast(self):
        module = self.online()
        plug = self.plug_of("key")
        self.clear()
        self.fast().portsc[plug] &= ~4
        self.polls()
        self.assertEqual(self.said("CLE USB : NE REPOND PLUS"), ["CLE USB : NE REPOND PLUS, RENDUE AU CONTROLEUR ORDINAIRE"])
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_usb_wifi_is_fast()), (0, 1))
        self.polls(3)
        self.assertGreater(self.lib.xo_usb_storage_blocks(), 0)
        self.assertIsNotNone(self.file(b"A.TXT"))                   # At ordinary speed.
        self.assertEqual(self.lib.xo_wifi_online(), 1)              # The link never noticed:
        for index in range(3): self.ping(module, index)
        for _ in range(20): self.turn()
        self.assertEqual(len(module.ping_replies), 3)

    def test_a_fast_key_that_answers_no_more_goes_back_to_the_ordinary_controller(self):
        self.online()
        self.key.silent = True
        out = ctypes.create_string_buffer(512)
        self.assertNotEqual(self.lib.xo_usb_storage_read(0, out), 0)
        self.assertNotEqual(self.lib.xo_usb_storage_read(0, out), 0)
        self.key.silent = False
        self.clear()
        self.polls()
        self.assertEqual(self.said("CLE USB : NE REPOND PLUS"), ["CLE USB : NE REPOND PLUS, RENDUE AU CONTROLEUR ORDINAIRE"])
        self.polls(3)
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_usb_wifi_is_fast()), (0, 1))
        self.assertEqual(self.lib.xo_usb_storage_read(0, out), 0)
        self.assertIsNotNone(self.file(b"A.TXT"))

    def test_a_controller_that_runs_is_left_alone(self):
        module = self.online()
        self.clear()
        self.polls(60)
        self.assertEqual(self.said("CONTROLEUR ARRETE", "RENDU", "REMISE EN ROUTE", "NOUVEL ESSAI"), [])
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_usb_wifi_is_fast()), (1, 1))
        self.assertEqual(self.lib.xo_ehci_stopped(), 0)
        self.lib.xo_ehci_stop()
        self.assertEqual(self.lib.xo_ehci_stopped(), 0)             # Off is not "stopped".


class FormTests(unittest.TestCase):
    main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
    usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")

    def body(self, head, text):
        cut = text[text.index(head):]
        return cut[:cut.index(NL + "}" + NL)]

    def test_nothing_new_is_sent_to_a_device(self):
        """What comes back comes back by what a plug-in already does."""
        for head in ("static void fast_recover(void) {", "static u32 port_redo(u32 i, u32 p, u32 status) {",
                     "static void enumerated(u32 i, u32 p, u32 failed) {"):
            code = self.body(head, self.usb)
            for word in ("control(", "bulk(", "xo_mmio_write", "scsi", "xo_ehci_control", "xo_ehci_bulk"):
                self.assertNotIn(word, code, head + " : " + word)
        recover = self.body("static void fast_recover(void) {", self.usb)
        for word in ("fast_drop();", "xo_ehci_stop();", "xo_ehci_release(wfast.port);", "wifi_close();"):
            self.assertIn(word, recover)
        ehci = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        stopped = self.body("u32 xo_ehci_stopped(void) {", ehci)
        self.assertNotIn("set(", stopped)                           # Registers read only.
        self.assertIn("    if (!e.on) return 0;", stopped)

    def test_the_key_is_never_reset_in_the_middle_of_a_command(self):
        scsi = self.body("static u32 scsi_at(const u8 *command, u32 command_bytes, u32 length, u32 *actual, u32 out, "
                         "u8 *area, u32 room) {", self.usb)
        self.assertIn("    if (code < 0x200u) key_strikes = 0;", scsi)
        self.assertIn("    else if (++key_strikes >= 2u) key_sick = 1;", scsi)
        for word in ("enumerate(", "fast_drop(", "port_reset("):
            self.assertNotIn(word, scsi)

    def test_the_small_loader_has_none_of_it(self):
        words = ("address_take(", "port_redo(", "enumerated(", "fast_recover(", "key_sick", "++failures",
                 "hub_address[", "again[i][p]")
        stack, found = [], {word: 0 for word in words}
        for line in self.usb.split(NL):
            bare = line.strip()
            if bare.startswith("#ifdef XO_IN_LOADER"): stack.append(True)
            elif bare.startswith("#ifndef XO_IN_LOADER"): stack.append(False)
            elif bare.startswith("#if"): stack.append(None)
            elif bare.startswith("#else") and stack[-1] is not None: stack[-1] = not stack[-1]
            elif bare.startswith("#endif"): stack.pop()
            for word in words:
                if word in line:
                    found[word] += 1
                    self.assertIn(False, stack, word + " : " + line)
        self.assertEqual(stack, [])
        self.assertTrue(all(found.values()), found)
        # The loader's own way of giving addresses is word for word what it was.
        self.assertIn("""#ifdef XO_IN_LOADER
    if (hc[index].next_address > 127u) { failure("PLUS D'ADRESSE", 0); return; }
    u32 address = hc[index].next_address++;
#else""", self.usb)

    def test_the_cable_and_the_wifi_never_give_up(self):
        net = (ROOT / "kernel/net.c").read_text(encoding="utf-8")
        self.assertIn("        if (frame || now_ms - c->sent_at < XO_DHCP_AGAIN_MS) return 0;", net)
        self.assertEqual(net.count("c->state = XO_DHCP_GAVE_UP;"), 2)
        self.assertEqual(net.count("/* V1.46.0: asked afresh XO_DHCP_AGAIN_MS from now. */"), 2)
        self.assertIn("#define XO_DHCP_AGAIN_MS 30000u", (ROOT / "include/net.h").read_text(encoding="utf-8"))
        wifi = (ROOT / "kernel/wifiscan.c").read_text(encoding="utf-8")
        self.assertIn("    return waits[attempt < sizeof(waits) / sizeof(waits[0]) ? attempt : sizeof(waits) / "
                      "sizeof(waits[0]) - 1u];", wifi)

    def test_the_wifi_is_joined_again_for_a_program_that_uses_the_network(self):
        inside = self.body("static void wifi_retry_in_program(void) {", self.main)
        self.assertIn("    if (!(socks_memory || nas_net_memory) || loop.working) return;", inside)
        self.assertIn("    if (xo_wifi_online()) {", inside)
        attend = self.body("static u32 attend_program(u32 program, u32 helper, u32 *leave) {", self.main)
        self.assertIn("        serve_behind();                         /* One answer a turn at most for the other one. */"
                      + NL + "        wifi_retry_in_program();", attend)
        self.assertEqual(self.main.count("wifi_retry_in_program();"), 1)

    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md", "docs/USB.md", "docs/WIFI.md",
                     "docs/RESEAU.md"):
            self.assertIn("V1.46.0", (ROOT / name).read_text(encoding="utf-8"), name)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        for word in ("fast_recover", "port_redo", "address_take", "xo_ehci_stopped", "XO_DHCP_AGAIN_MS",
                     "wifi_retry_in_program"):
            self.assertIn(word, agents)


if __name__ == "__main__":
    unittest.main()
