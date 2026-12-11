"""Execute the real USB code on Windows x64 against simulated controllers and
devices (tests/usb_sim.py). This validates logic and byte formats only: the
simulator is not the Xbox 360 and proves nothing about its hardware.
"""
import ctypes
import os
import unittest
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, PadState,
                          load_renderer, screen_text, snapshot)
from usb_sim import (BLOCK, CHANGES, EHCI, OHCI, PCI, POOL_BUS, POOL_BYTES, Simulator, plain_device,
                     wired_pad, wireless_receiver)

A, B, UP, GUIDE = 0x1000, 0x2000, 0x0001, 0x0400


def wired_report(buttons=0, lt=0, rt=0, lx=0, ly=0, rx=0, ry=0):
    body = [0x00, 0x14, buttons & 255, buttons >> 8, lt, rt]
    for value in (lx, ly, rx, ry):
        body += [value & 255, (value >> 8) & 255]
    return bytes(body + [0] * 6)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class UsbTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.clear()
        self.sim = Simulator(self.lib.xo_test_pool())
        # Keep the callback objects alive for as long as the C code may call them.
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write),
                      DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))

    def tearDown(self):
        for base in OHCI:
            if base in self.sim.devices:
                self.assertEqual(self.sim.devices[base].bad_dma, [])

    def clear(self):
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(self.config), self.buf,
                                                  self.config.bytes, BACKGROUND), 0)

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def started(self):
        """Controllers running, console cleared: only later lines remain."""
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.clear()

    def pad(self):
        pointer = self.lib.xo_usb_pad()
        return ctypes.cast(pointer, ctypes.POINTER(PadState)).contents if pointer else None

    def frames(self, count=1):
        """Let the controllers run, then collect like the kernel's main loop."""
        events = []
        for _ in range(count):
            self.sim.delay(1)
            events.append(self.lib.xo_usb_poll_pad())
        return events

    # ---- detection (M4)
    def test_probe_only_reads(self):
        self.sim.devices[OHCI[0]].plug(1)
        self.assertEqual(self.lib.xo_usb_probe(), 2)
        self.assertEqual(self.sim.writes, [])
        self.assertEqual(self.sim.time, 0)
        self.assertTrue(all(a & ~0xfff in self.sim.devices for a in self.sim.reads))
        lines = self.lines()
        self.assertEqual(lines[0], "OHCI0 CTL 00000000 RH 00001204")
        self.assertEqual(lines[1], "  P1 00000000 P2 00010001 P3 00000000 P4 00000000")
        self.assertEqual(lines[2], "EHCI0 CMD 00000000 STS 00001000 CFG 1")
        self.assertEqual(lines[4], "OHCI1 CTL 00000000 RH 00001205")
        self.assertEqual(lines[6], "  P5 00000000")

    def test_probe_reports_absent_controllers(self):
        self.sim.devices = {}
        self.assertEqual(self.lib.xo_usb_probe(), 0)
        self.assertEqual(self.sim.writes, [])
        self.assertEqual(self.lines(), ["OHCI0 ABSENT : REV FFFFFFFF", "EHCI0 ABSENT : CAP FFFFFFFF",
                                        "OHCI1 ABSENT : REV FFFFFFFF", "EHCI1 ABSENT : CAP FFFFFFFF"])
        self.assertEqual(self.lib.xo_usb_start(), 0)
        self.assertEqual(self.sim.writes, [])

    def test_start_sequence(self):
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.assertEqual(self.lines(), ["EHCI0 REMIS A ZERO, PORTS RENDUS A OHCI",
                                        "EHCI1 REMIS A ZERO, PORTS RENDUS A OHCI",
                                        "OHCI0 DEMARRE, 4 PORTS", "OHCI1 DEMARRE, 5 PORTS"])
        for base in EHCI:
            self.assertEqual(self.sim.devices[base].configured, 0)
        for index, base in enumerate(OHCI):
            device = self.sim.devices[base]
            # Operational, periodic list only, no interrupt routing.
            self.assertEqual(device.control, 0x84)
            self.assertTrue(device.global_power)
            self.assertEqual([p & 0x100 for p in device.port], [0x100] * device.ports)
            self.assertEqual(device.hcca, POOL_BUS + index * BLOCK)
            # All 32 periodic slots lead to one skipped, empty endpoint.
            table = self.sim.get32s(device.hcca, 32)
            self.assertEqual(set(table), {device.hcca + 256})
            # ...which leads to the keyboard's own skipped endpoint, then (V1.14.0) the five
            # skipped endpoints of the other pipes, the last the end of the list.
            self.assertEqual(self.sim.get32s(device.hcca + 256, 4), (0x4000, 0, 0, device.hcca + 2304))
            self.assertEqual(self.sim.get32s(device.hcca + 2304, 4), (0x4000, 0, 0, device.hcca + 2816))
            for i in range(5):
                self.assertEqual(self.sim.get32s(device.hcca + 2816 + 256 * i, 4),
                                 (0x4000, 0, 0, device.hcca + 2816 + 256 * (i + 1) if i < 4 else 0))
            self.assertEqual(device.fminterval & 0x3fff, 0x2edf)
            self.assertEqual(device.fminterval >> 31, 0)       # Toggled from 1.
            self.assertEqual((device.fminterval >> 16) & 0x7fff, (0x2edf - 210) * 6 // 7)
            mine = [(a, v, t) for a, v, t in self.sim.writes if a & ~0xfff == base]
            reset = next(t for a, v, t in mine if a == base + 0x08)
            operational = next(t for a, v, t in mine if a == base + 0x04)
            self.assertLessEqual(operational - reset, 2)
            self.assertFalse(any(a == base + 0x10 for a, v, t in mine))   # No interrupt enable.

    def test_register_writes_stay_in_the_expected_set(self):
        self.sim.devices[OHCI[1]].plug(3, wired_pad())
        self.sim.devices[OHCI[0]].plug(0)
        self.lib.xo_usb_start()
        self.lib.xo_usb_poll()
        self.frames(5)
        allowed = {0x04, 0x08, 0x0c, 0x14, 0x18, 0x20, 0x24, 0x28, 0x34, 0x40, 0x50,
                   *range(0x54, 0x54 + 4 * 8, 4)}
        for address, value, _ in self.sim.writes:
            base, off = address & ~0xfff, address & 0xfff
            self.assertIn(base, self.sim.devices)
            if base in PCI:
                self.fail("PCI configuration written without a failure")
            elif base in OHCI:
                self.assertIn(off, allowed)
                if off == 0x04: self.assertIn(value, (0x84, 0x94))      # Never bulk or IRQ.
                if off in (0x18, 0x20) and value:
                    self.assertTrue(POOL_BUS <= value < POOL_BUS + POOL_BYTES)
            else:
                self.assertIn(off, (0x20, 0x28))

    def test_unknown_revision_is_never_written(self):
        self.sim.devices[OHCI[1]].revision = 0x120
        self.sim.devices[EHCI[1]].caps = 0x00950020
        self.assertEqual(self.lib.xo_usb_start(), 1)
        self.assertFalse(any(a & ~0xfff in (OHCI[1], EHCI[1]) for a, v, t in self.sim.writes))
        self.assertEqual(self.lines()[1], "EHCI1 ABSENT")
        self.assertEqual(self.lines()[3], "OHCI1 ABSENT")
        reads = len(self.sim.reads)
        self.lib.xo_usb_poll()
        self.assertEqual(len(self.sim.reads), reads + 4)
        self.assertFalse(any(a & ~0xfff == OHCI[1] for a in self.sim.reads[reads:]))

    def test_stuck_resets_are_reported_and_abandoned(self):
        self.sim.devices[OHCI[0]].reset_stuck = True
        self.sim.devices[EHCI[1]].reset_stuck = True
        self.assertEqual(self.lib.xo_usb_start(), 1)
        lines = self.lines()
        self.assertEqual(lines[1], "EHCI1 ECHEC DE LA REMISE A ZERO")
        self.assertEqual(lines[2], "OHCI0 ECHEC DE LA REMISE A ZERO")
        self.assertEqual(lines[3], "OHCI1 DEMARRE, 5 PORTS")
        self.assertFalse(any(a == OHCI[0] + 0x04 for a, v, t in self.sim.writes))
        self.assertLess(self.sim.time, 1000)

    def test_halt_timeout_stops_before_reset(self):
        self.sim.devices[EHCI[0]].sts = 0
        self.sim.devices[EHCI[0]].never_halts = True
        self.lib.xo_usb_start()
        self.assertEqual(self.lines()[0], "EHCI0 ECHEC DE LA REMISE A ZERO")
        self.assertFalse(any(a == EHCI[0] + 0x20 and v & 2 for a, v, t in self.sim.writes))

    def test_frozen_frame_counter_is_reported(self):
        self.sim.devices[OHCI[0]].frozen = True
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.assertEqual(self.lines()[2], "OHCI0 DEMARRE MAIS TRAMES FIGEES, 4 PORTS")

    def test_poll_before_start_does_nothing(self):
        self.sim.devices[OHCI[0]].reset_stuck = True
        self.sim.devices[OHCI[1]].reset_stuck = True
        self.assertEqual(self.lib.xo_usb_start(), 0)
        reads, writes = len(self.sim.reads), len(self.sim.writes)
        self.lib.xo_usb_poll()
        self.assertEqual((len(self.sim.reads), len(self.sim.writes)), (reads, writes))

    # ---- identification (M5)
    def test_plain_device_is_identified_but_not_attached(self):
        key = plain_device()
        self.sim.devices[OHCI[1]].plug(1, key)
        self.started()
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines(), ["USB1 PORT 2 : APPAREIL PLEINE VITESSE",
                                        "  IDENTITE 0781:5567 CLASSE 00"])
        self.assertEqual((key.address, key.configured), (1, 0))
        # 8 bytes first, then the address, the full descriptor and the configuration.
        self.assertEqual(key.requests, [(0x80, 6, 0x0100, 8), (0x00, 5, 1, 0),
                                        (0x80, 6, 0x0100, 18), (0x80, 6, 0x0200, 9),
                                        (0x80, 6, 0x0200, 32)])
        self.assertIsNone(self.pad())
        self.assertEqual(self.sim.devices[OHCI[1]].control, 0x84)      # Control list off again.
        writes = len(self.sim.writes)
        self.lib.xo_usb_poll()
        self.assertEqual(len(self.sim.writes), writes)                 # Nothing new: no rework.

    def test_each_device_gets_its_own_address(self):
        keys = [plain_device() for _ in range(3)]
        for port, key in enumerate(keys):
            self.sim.devices[OHCI[1]].plug(port + 1, key)
        other = plain_device()
        self.sim.devices[OHCI[0]].plug(0, other)
        self.started()
        self.lib.xo_usb_poll()
        self.assertEqual([k.address for k in keys], [1, 2, 3])
        self.assertEqual(other.address, 1)                             # Separate bus.
        self.assertEqual(len([l for l in self.lines() if l.startswith("  IDENTITE")]), 4)

    def test_unplug_and_quick_replug(self):
        hub = self.sim.devices[OHCI[0]]
        hub.plug(1)
        self.started()
        self.lib.xo_usb_poll()
        hub.unplug(1)
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines()[-1], "USB0 PORT 2 : DEBRANCHE")
        fresh = plain_device()
        hub.plug(1, fresh)
        self.lib.xo_usb_poll()
        self.assertEqual(fresh.address, 2)
        # Unplugged and replugged between two polls: still identified again.
        hub.unplug(1)
        again = plain_device()
        hub.plug(1, again)
        self.lib.xo_usb_poll()
        self.assertEqual(again.address, 3)
        for address, value, _ in self.sim.writes:
            if address & 0xfff >= 0x54 and address & ~0xfff in OHCI:
                self.assertIn(value & ~CHANGES, (0, 0x10, 0x100))      # Clear, reset, power.

    def test_silent_device_is_reported(self):
        key = plain_device()
        key.dead = True
        self.sim.devices[OHCI[0]].plug(0, key)
        self.started()
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines()[1], "  ECHEC DESCRIPTEUR : 00000105")
        self.assertEqual(self.sim.devices[OHCI[0]].control, 0x84)

    def test_stalled_request_is_reported(self):
        key = plain_device()
        key.stall_config = True
        self.sim.devices[OHCI[0]].plug(0, key)
        self.started()
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines()[-2:], ["  IDENTITE 0781:5567 CLASSE 00",
                                             "  ECHEC CONFIGURATION : 00000104"])

    def test_device_that_never_answers_times_out(self):
        key = plain_device()
        key.mute_data = True
        self.sim.devices[OHCI[0]].plug(0, key)
        self.started()
        before = self.sim.time
        self.lib.xo_usb_poll()
        lines = self.lines()
        self.assertEqual(lines[1], "  ECHEC DESCRIPTEUR : 00000001")
        self.assertLess(self.sim.time - before, 1300)
        self.assertEqual(self.sim.devices[OHCI[0]].control, 0x84)
        # SETUP was accepted (code 0), data and status never ran (code F).
        block = POOL_BUS
        self.assertEqual(lines[2], "  CTL 00000084 CMD 00000000 INT 00000000")
        self.assertRegex(lines[3], r"^  TRAME ([0-9A-F]{4}) HCCA \1 FAIT %08X COUR 00000000$" % (block + 400))
        self.assertEqual(lines[4], "  ED %08X : 00080000 %08X %08X" % (block + 384, block + 448, block + 418))
        self.assertEqual(lines[5], "  TD 02200000 F3340000 F3280000")   # V1.9.1: libxenon's delay 1.
        self.assertEqual(lines[6], "  CBP %08X TETE 00000000 FI 27782EDF" % (block + 768))
        self.assertEqual(lines[7], "  CONTROLE PCI DANS 15 SECONDES")

    def test_diagnostic_is_printed_once(self):
        for port in range(3):
            key = plain_device()
            key.dead = True
            self.sim.devices[OHCI[1]].plug(port, key)
        self.started()
        self.lib.xo_usb_poll()
        lines = self.lines()
        self.assertEqual(len([l for l in lines if l.startswith("  ECHEC")]), 3)
        self.assertEqual(len([l for l in lines if l.startswith("  CTL ")]), 1)

    def test_memory_access_disabled_is_detected_and_repaired(self):
        hub = self.sim.devices[OHCI[1]]
        hub.bus_master = False
        pad = wired_pad()
        hub.plug(3, pad)
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.assertEqual(self.lines()[3], "OHCI1 DEMARRE MAIS MEMOIRE NON ECRITE, 5 PORTS")
        self.clear()
        self.lib.xo_usb_poll()
        lines = self.lines()
        self.assertEqual(lines[1], "  ECHEC DESCRIPTEUR : 00000001")
        self.assertEqual(lines[5], "  TD F2200000 F3340000 F3280000")        # Nothing ran (V1.9.1: delay 1).
        self.assertEqual(self.sim.devices[PCI[1]].writes, [])
        for _ in range(299):
            self.lib.xo_usb_poll()
        self.assertEqual(self.sim.devices[PCI[1]].writes, [])              # Not before 15 s.
        self.clear()
        self.lib.xo_usb_poll()
        self.assertEqual(self.sim.devices[PCI[1]].writes, [(0x04, 0x0006)])
        self.assertEqual(self.sim.devices[PCI[0]].writes, [])
        self.assertEqual(self.lines(), ["PCI OHCI1 ID 58061414 CMD 02800002",
                                        "  ACCES MEMOIRE DU CONTROLEUR ACTIVE, NOUVEL ESSAI",
                                        "USB1 PORT 4 : APPAREIL PLEINE VITESSE",
                                        "  IDENTITE 045E:028E CLASSE FF",
                                        "  MANETTE FILAIRE, ENTREE 81"])
        self.assertEqual(pad.configured, 1)
        for _ in range(400):
            self.lib.xo_usb_poll()
        self.assertEqual(len(self.sim.devices[PCI[1]].writes), 1)          # Checked once only.

    def test_pci_check_leaves_a_correct_configuration_alone(self):
        key = plain_device()
        key.dead = True
        self.sim.devices[OHCI[0]].plug(0, key)
        self.started()
        for _ in range(301):
            self.lib.xo_usb_poll()
        self.assertEqual(self.lines()[-1], "PCI OHCI0 ID 58061414 CMD 02800006")
        self.assertEqual(self.sim.devices[PCI[0]].writes, [])
        # V1.46.0: a device that does not answer is tried again twice, half a second apart, then left.
        self.assertEqual(len([l for l in self.lines() if l.startswith("  ECHEC")]), 3)
        self.assertEqual([l for l in self.lines() if "NOUVEL ESSAI" in l or "ABANDON" in l],
                         ["USB : PRISE 0 DU CONTROLEUR 0, NOUVEL ESSAI 1 SUR 2",
                          "USB : PRISE 0 DU CONTROLEUR 0, NOUVEL ESSAI 2 SUR 2",
                          "USB : PRISE 0 DU CONTROLEUR 0, ABANDON : A REBRANCHER"])

    def test_port_that_does_not_reset_is_reported(self):
        hub = self.sim.devices[OHCI[0]]
        hub.plug(0)
        self.started()
        original = hub.write
        hub.write = lambda off, value: None if value == 0x10 else original(off, value)
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines()[-1], "  ECHEC REMISE A ZERO DU PORT : 00000000")

    # ---- game pad
    def attach(self, device, controller=1, port=3):
        self.sim.devices[OHCI[controller]].plug(port, device)
        self.started()
        self.lib.xo_usb_poll()
        return device

    def test_wired_pad_is_attached(self):
        device = self.attach(wired_pad())
        self.assertEqual(self.lines(), ["USB1 PORT 4 : APPAREIL PLEINE VITESSE",
                                        "  IDENTITE 045E:028E CLASSE FF",
                                        "  MANETTE FILAIRE, ENTREE 81"])
        self.assertEqual((device.address, device.configured), (1, 1))
        state = self.pad()
        self.assertEqual((state.connected, state.buttons), (1, 0))
        block = POOL_BUS + BLOCK
        # The idle endpoint now leads to the pad endpoint: address 1, endpoint 1 IN, 32 bytes.
        self.assertEqual(self.sim.get32(block + 256 + 12), block + 512)
        self.assertEqual(self.sim.get32(block + 512), 1 | (1 << 7) | 0x1000 | (32 << 16))
        self.assertGreater(self.lib.xo_test_sync_calls(), 0)

    def test_wired_pad_reports(self):
        device = self.attach(wired_pad())
        self.assertEqual(self.frames(3), [0, 0, 0])                    # Nothing pressed: NAK.
        device.reports.append(wired_report(A | UP, lt=0x12, rt=0xff, lx=0x8000, ly=0x7fff,
                                           rx=0x0102, ry=0xfffe))
        self.assertEqual(self.frames(2), [1, 0])
        state = self.pad()
        self.assertEqual((state.buttons, state.lt, state.rt), (A | UP, 0x12, 0xff))
        self.assertEqual((state.lx, state.ly, state.rx, state.ry), (0x8000, 0x7fff, 0x0102, 0xfffe))
        # Many packets in a row: both transfer descriptors and buffers alternate.
        for i in range(40):
            device.reports.append(wired_report(B if i % 2 else GUIDE, lt=i))
            self.assertEqual(self.frames(1), [1])
            self.assertEqual((self.pad().buttons, self.pad().lt), (B if i % 2 else GUIDE, i))
        self.assertEqual(len(self.lines()), 3)                        # Reports print nothing.
        self.assertEqual(device.reports, [])

    def test_unknown_wired_packets_are_ignored(self):
        device = self.attach(wired_pad())
        device.reports += [bytes([0x01, 0x03, 0x06]), bytes([0x08, 0x03, 0x00])]
        self.assertEqual(self.frames(2), [0, 0])
        self.assertEqual(self.pad().buttons, 0)

    def test_wireless_receiver_link_and_reports(self):
        device = self.attach(wireless_receiver())
        self.assertEqual(self.lines()[-1], "  RECEPTEUR DE MANETTES SANS FIL, ENTREE 81")
        self.assertEqual(self.pad().connected, 0)
        device.reports.append(bytes([0x08, 0x80]))
        self.assertEqual(self.frames(1), [2])
        self.assertEqual(self.pad().connected, 1)
        body = wired_report(A | GUIDE, lt=7, ry=0x1234)
        device.reports.append(bytes([0x00, 0x01, 0x00, 0xf0, 0x00, 0x13]) + body[2:] + bytes(9))
        self.assertEqual(self.frames(1), [1])
        state = self.pad()
        self.assertEqual((state.buttons, state.lt, state.ry), (A | GUIDE, 7, 0x1234))
        device.reports.append(bytes([0x00, 0x00, 0x00, 0xf0]) + bytes(25))     # Idle filler.
        self.assertEqual(self.frames(1), [0])
        device.reports.append(bytes([0x08, 0x00]))
        self.assertEqual(self.frames(1), [2])
        self.assertEqual((self.pad().connected, self.pad().buttons), (0, 0))

    def test_pad_unplug_detaches_and_replug_reattaches(self):
        device = self.attach(wired_pad())
        hub = self.sim.devices[OHCI[1]]
        hub.unplug(3)
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines()[-2:], ["MANETTE DEBRANCHEE", "USB1 PORT 4 : DEBRANCHE"])
        self.assertIsNone(self.pad())
        self.assertEqual(self.sim.get32(POOL_BUS + BLOCK + 256 + 12), POOL_BUS + BLOCK + 2304)   # Back to the list's end.
        self.assertEqual(self.frames(3), [0, 0, 0])
        fresh = wired_pad()
        hub.plug(0, fresh)
        self.lib.xo_usb_poll()
        fresh.reports.append(wired_report(B))
        self.assertEqual(self.frames(1), [1])
        self.assertEqual(self.pad().buttons, B)
        self.assertEqual(device.reports, [])

    def test_the_first_pad_is_player_1_the_next_player_2(self):
        first, second = wired_pad(), wired_pad()
        self.sim.devices[OHCI[1]].plug(1, first)
        self.sim.devices[OHCI[0]].plug(2, second)
        self.started()
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines()[-1], "MANETTE 2 CONNECTEE")      # V1.14.0: followed too, as player 2.
        self.assertEqual((second.configured, first.configured), (1, 1))   # OHCI0 is polled first.
        second.reports.append(wired_report(A))
        first.reports.append(wired_report(B))
        self.frames(2)
        self.assertEqual(self.pad().buttons, A)                     # The first pad found stays player 1.
        self.assertEqual(first.sent[-1], (1, bytes([0x01, 0x03, 0x03])))     # Its light: player 2.

    def test_pad_transfer_errors_are_limited_and_recovered(self):
        device = self.attach(wired_pad())
        device.reports.append(wired_report(A))
        self.frames(1)
        device.dead = True                                # Stops answering; port unchanged.
        self.frames(10)
        errors = [l for l in self.lines() if l.startswith("MANETTE : ERREUR")]
        self.assertEqual(errors, ["MANETTE : ERREUR DE TRANSFERT 5"] * 3)
        device.dead = False
        device.reports.append(wired_report(B))
        self.frames(2)
        self.assertEqual(self.pad().buttons, B)           # Halt cleared, queue re-armed.

    # ---- decoding and display
    def decode(self, packet, wireless=0, state=None):
        state = state or PadState()
        return self.lib.xo_pad_decode(packet, len(packet), wireless, ctypes.byref(state)), state

    def test_decode_rejects_short_or_foreign_packets(self):
        for packet in (b"", bytes(13), bytes([0x00, 0x13]) + bytes(18), bytes([0x01, 0x14]) + bytes(18)):
            self.assertEqual(self.decode(packet)[0], 0)
        for packet in (b"", bytes([0x00, 0x01]), bytes([0x00, 0x01, 0, 0xf0, 0, 0x12]) + bytes(20)):
            self.assertEqual(self.decode(packet, 1)[0], 0)
        self.assertEqual(self.lib.xo_pad_decode(None, 20, 0, ctypes.byref(PadState())), 0)
        self.assertEqual(self.lib.xo_pad_decode(bytes(20), 20, 0, None), 0)

    def test_decode_every_button(self):
        for bit in range(16):
            result, state = self.decode(wired_report(1 << bit))
            self.assertEqual(result, 1)
            self.assertEqual(state.buttons, 0 if bit == 11 else 1 << bit)

    def test_button_line_and_status_row(self):
        self.lib.xo_screen_pad_buttons(0xffff & ~0x0800)
        self.lib.xo_screen_pad_buttons(0)
        self.lib.xo_screen_pad_buttons(A | UP)
        # The first line is longer than the 64 columns and wraps.
        self.assertEqual(self.lines(), ["MANETTE : HAUT BAS GAUCHE DROITE START BACK LS RS LB RB GUIDE A",
                                        "B X Y", "MANETTE : RELACHEE", "MANETTE : HAUT A"])
        state = PadState(1, 0, 0x12, 0xff, 0x8000, 0x7fff, 0x0102, 0xfffe)
        self.lib.xo_screen_status(42, 0, ctypes.byref(state))
        self.assertEqual(screen_text(self.lib)[-1], "SECONDES 00042 LT 12 RT FF G 8000 7FFF D 0102 FFFE")
        state.connected = 0
        self.lib.xo_screen_status(43, 0, ctypes.byref(state))
        self.assertEqual(screen_text(self.lib)[-1], "SECONDES 00043  MANETTE EN ATTENTE")
        self.lib.xo_screen_status(44, 0, None)
        self.assertEqual(screen_text(self.lib)[-1], "SECONDES 00044")


if __name__ == "__main__":
    unittest.main()
