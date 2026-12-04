"""Execute the real Wi-Fi module code on Windows x64 against a simulated
module. Its descriptors and its answers along the normal path (boot program,
start, initialisation) are the bytes observed on the console with M15, M16
and M17. Its behaviour in the failure cases is NOT observed: it follows the
published Linux patch or is made up to exercise the code.
"""
import ctypes
import os
import struct
import unittest
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, WifiProbe,
                          load_renderer, screen_text, snapshot)
from fat_image import FatImage
from usb_sim import OHCI, Device, Simulator, UsbKey, WifiModule, configuration, endpoint, interface, \
    wireless_receiver

(OK, ABSENT, NO_PIPE, ACTIVATION, SEND, SILENT, RECEIVE, UNEXPECTED, NOT_STARTED, NO_INIT) = range(10)
UNKNOWN, BOOT_ROM, FIRMWARE = range(3)
ROM_ANSWER = struct.pack("<II", 1, 0)                   # Observed on the console (M16).
START = b"MRVL\x01" + bytes(11)
EVENT_STARTED = struct.pack("<III", 0xbeefface, 7, 0)   # Observed on the console (M17).
BULK_LIST = 0x20


def is_question(data):
    """Type word F00DFACE, command 00A9 (FUNC_INIT), size 8, a sequence number, result 0."""
    return (len(data) == 12 and data[:8] == bytes.fromhex("CEFA0DF0A9000800")
            and data[8] >= 1 and data[9:] == bytes(3))


def answer_to(question, result=0):
    return bytes.fromhex("CEFA0DF0A9800800") + question[8:10] + struct.pack("<H", result)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WifiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write),
                      DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.hub = self.sim.devices[OHCI[1]]

    def start(self, module=None, key=True, port=2):
        """The console's layout: key on port 1, module on port 3, receiver on 4."""
        self.key = UsbKey(FatImage({"A.TXT": b"x" * 600})) if key else None
        if key: self.hub.plug(0, self.key)
        self.module = module
        if module: self.hub.plug(port, module)
        self.hub.plug(3, wireless_receiver())
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.lib.xo_usb_poll()
        return module

    def probe(self, start=0):
        out = WifiProbe()
        self.assertEqual(self.lib.xo_wifi_probe(ctypes.byref(out), start), out.outcome)
        return out

    def transcript(self, out):
        return [(m.sent, bytes(m.data[:m.bytes])) for m in out.message[:out.messages]]

    def messages(self, module):
        """What reached the module's command endpoint, checked to be nothing else."""
        self.assertTrue(all(number == 1 for number, _ in module.sent))
        return list(module.received)

    def key_still_works(self):
        out = ctypes.create_string_buffer(512)
        for lba in (0, self.key.image.data_lba):
            self.assertEqual(self.lib.xo_usb_storage_read(lba, out), 0)
            self.assertEqual(out.raw, self.key.image.sectors.get(lba, bytes(512)))

    def configurations(self, module):
        return [r for r in module.requests if r[:2] == (0x00, 9)]

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    # ---- one question, module left as it is
    def test_running_firmware_is_recognised(self):
        module = self.start(WifiModule("firmware"))
        self.assertEqual((module.configured, module.sent), (0, []))         # Left alone until asked.
        out = self.probe()
        self.assertEqual((out.outcome, out.state, out.code), (OK, FIRMWARE, 0))
        self.assertEqual((out.controller, out.port), (1, 2))
        self.assertEqual((out.started, out.initialised, out.init_result), (0, 1, 0))
        (question,) = self.messages(module)                                 # Exactly one message.
        self.assertTrue(is_question(question))
        self.assertEqual(self.transcript(out), [(1, question), (0, answer_to(question))])
        self.assertEqual(self.configurations(module), [(0x00, 9, 1, 0)])
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()

    def test_boot_program_is_recognised_and_left_alone(self):
        module = self.start(WifiModule("rom"))
        out = self.probe()
        self.assertEqual((out.outcome, out.state, out.started, out.initialised), (OK, BOOT_ROM, 0, 0))
        (question,) = self.messages(module)                                 # No start message.
        self.assertEqual(self.transcript(out), [(1, question), (0, ROM_ANSWER)])
        self.assertEqual(module.mode, "rom")

    def test_an_event_also_means_running_firmware(self):
        for start in (0, 1):
            with self.subTest(start=start):
                module = self.start(WifiModule("firmware"))
                event = struct.pack("<II", 0xbeefface, 0x2b) + bytes(4)
                module.pending.append(event)                                # Waiting before the answer.
                out = self.probe(start)
                self.assertEqual((out.outcome, out.state, out.initialised), (OK, FIRMWARE, 0))
                self.assertEqual(self.transcript(out)[1:], [(0, event)])    # Stops at the first proof.
                self.assertEqual(len(self.messages(module)), 1)
                self.hub.unplug(2)

    def test_answers_are_kept_whole_up_to_64_bytes(self):
        module = self.start(WifiModule("silent"))
        long = bytes(range(1, 65))
        module.pending += [b"\x09", long, bytes.fromhex("CEFA0DF0") + bytes(60)]
        out = self.probe()
        self.assertEqual((out.outcome, out.state, out.initialised), (OK, FIRMWARE, 0))
        self.assertEqual(self.transcript(out)[1:], [(0, b"\x09"), (0, long),
                                                    (0, bytes.fromhex("CEFA0DF0") + bytes(60))])

    # ---- starting the firmware
    def test_boot_program_then_firmware_started_and_initialised(self):
        module = self.start(WifiModule("rom"))
        out = self.probe(1)
        self.assertEqual((out.outcome, out.state, out.code), (OK, BOOT_ROM, 0))
        self.assertEqual((out.started, out.initialised, out.init_result), (1, 1, 0))
        first, start, second = self.messages(module)
        self.assertTrue(is_question(first) and is_question(second))
        self.assertNotEqual(first[8], second[8])                            # Sequence number moves on.
        self.assertEqual(start, START)
        self.assertEqual(self.transcript(out), [(1, first), (0, ROM_ANSWER), (1, START), (0, module.start_ack),
                                                (0, EVENT_STARTED), (1, second), (0, answer_to(second))])
        self.assertEqual(module.mode, "firmware")
        self.assertEqual(len(self.configurations(module)), 1)
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()
        # Asked again: the firmware answers, and the start message is NOT sent again
        # (per the patch it would block a running firmware's pipe).
        out = self.probe(1)
        self.assertEqual((out.outcome, out.state, out.started, out.initialised), (OK, FIRMWARE, 0, 1))
        self.assertEqual(self.messages(module).count(START), 1)
        self.assertEqual(len(self.messages(module)), 4)
        self.assertEqual(module.mode, "firmware")
        self.key_still_works()

    def test_start_message_only_ever_follows_the_boot_answer(self):
        for mode, pending in (("firmware", []), ("odd", []), ("silent", []), ("silent", [bytes(8)]),
                              ("silent", [struct.pack("<II", 1, 0) + b"\0"]),          # 9 bytes.
                              ("silent", [struct.pack("<I", 1)]),                      # 4 bytes.
                              ("silent", [struct.pack("<II", 0x01000000, 0)])):
            with self.subTest(mode=mode, pending=pending):
                module = self.start(WifiModule(mode))
                module.pending += pending
                out = self.probe(1)
                self.assertEqual(out.started, 0)
                self.assertNotIn(START, self.messages(module))
                self.assertEqual(len(self.messages(module)), 1)
                self.assertNotEqual(module.mode, "wedged")
                self.hub.unplug(2)

    def test_start_acknowledged_but_never_confirmed(self):
        module = self.start(WifiModule("rom"))
        module.starts = False
        before = self.sim.time
        out = self.probe(1)
        self.assertEqual((out.outcome, out.state, out.started, out.initialised), (NOT_STARTED, BOOT_ROM, 0, 0))
        self.assertEqual(self.transcript(out)[2:], [(1, START), (0, module.start_ack)])
        self.assertEqual(len(self.messages(module)), 2)                     # No second question.
        self.assertGreaterEqual(self.sim.time - before, 9000)               # Three more reads of 3 s.
        self.assertLess(self.sim.time - before, 9300)
        self.key_still_works()

    def test_other_messages_before_the_started_event(self):
        module = self.start(WifiModule("rom"))
        noise = [b"\x00\x00", struct.pack("<II", 0xbeefface, 6)]            # Too short; another event.
        module.before_event = list(noise)
        module.start_ack = bytes(8)
        out = self.probe(1)
        self.assertEqual((out.outcome, out.started, out.initialised), (OK, 1, 1))
        self.assertEqual(self.transcript(out)[3:6], [(0, bytes(8)), (0, noise[0]), (0, noise[1])])
        # One message too many before the event: four reads only, the start is not confirmed.
        self.hub.unplug(2)
        module = self.start(WifiModule("rom"))
        module.before_event = noise + [b"\x01" * 8]
        out = self.probe(1)
        self.assertEqual((out.outcome, out.started), (NOT_STARTED, 0))

    def test_started_firmware_that_ignores_or_refuses_the_initialisation(self):
        module = self.start(WifiModule("rom"))
        module.answers_init = False
        out = self.probe(1)
        self.assertEqual((out.outcome, out.started, out.initialised), (NO_INIT, 1, 0))
        self.assertEqual(len(self.messages(module)), 3)
        self.hub.unplug(2)
        module = self.start(WifiModule("rom"))
        module.init_result = 2
        out = self.probe(1)
        self.assertEqual((out.outcome, out.started, out.initialised, out.init_result), (OK, 1, 1, 2))

    def test_events_between_the_initialisation_and_its_answer(self):
        module = self.start(WifiModule("rom"))
        out = WifiProbe()
        original = module.data_out

        def data_out(number, data):                                         # An event slips in first.
            if module.mode == "firmware": module.pending.append(struct.pack("<II", 0xbeefface, 0x17))
            return original(number, data)
        module.data_out = data_out
        self.assertEqual(self.lib.xo_wifi_probe(ctypes.byref(out), 1), OK)
        self.assertEqual((out.started, out.initialised, out.init_result), (1, 1, 0))
        self.assertEqual(self.transcript(out)[-2][1], struct.pack("<II", 0xbeefface, 0x17))

    # ---- failures
    def test_eight_bytes_that_are_not_the_boot_answer(self):
        module = self.start(WifiModule("odd"))
        out = self.probe()
        self.assertEqual((out.outcome, out.state), (UNEXPECTED, UNKNOWN))
        self.assertEqual(self.transcript(out)[1:], [(0, struct.pack("<II", 2, 0))])
        self.assertEqual(len(self.messages(module)), 1)

    def test_silent_module_times_out_and_the_pipe_recovers(self):
        module = self.start(WifiModule("silent"))
        before = self.sim.time
        out = self.probe()
        self.assertEqual((out.outcome, out.state, out.messages), (SILENT, UNKNOWN, 1))
        self.assertGreaterEqual(self.sim.time - before, 6000)               # Three reads of two seconds.
        self.assertLess(self.sim.time - before, 6200)
        self.key_still_works()
        module.mode = "firmware"
        out = self.probe()
        self.assertEqual((out.outcome, out.state), (OK, FIRMWARE))
        self.assertEqual(self.hub.bad_dma, [])

    def test_refused_message_is_reported_and_the_pipe_reopened(self):
        module = self.start(WifiModule("firmware"))
        module.stall_out = True
        out = self.probe()
        self.assertEqual((out.outcome, out.code, out.messages), (SEND, 0x104, 0))
        self.assertEqual(module.sent, [])
        self.key_still_works()
        out = self.probe()                                                  # Configured again: toggles reset.
        self.assertEqual((out.outcome, out.state), (OK, FIRMWARE))
        self.assertEqual(len(self.configurations(module)), 2)
        module.stall_in = True
        out = self.probe()
        self.assertEqual((out.outcome, out.code), (RECEIVE, 0x104))
        self.key_still_works()
        self.assertEqual(self.probe().outcome, OK)

    def test_refusal_while_starting(self):
        module = self.start(WifiModule("rom"))
        original = module.data_out

        def data_out(number, data):
            if bytes(data) == START: return "STALL"
            return original(number, data)
        module.data_out = data_out
        out = self.probe(1)
        self.assertEqual((out.outcome, out.code, out.started), (SEND, 0x104, 0))
        self.assertEqual(self.transcript(out)[1:], [(0, ROM_ANSWER)])       # The refused message is not listed.
        self.key_still_works()

    def test_module_refusing_its_configuration(self):
        module = self.start(WifiModule("firmware"))
        module.setup = lambda packet: False if packet[1] == 9 else WifiModule.setup(module, packet)
        out = self.probe(1)
        self.assertEqual((out.outcome, out.messages), (ACTIVATION, 0))
        self.assertNotEqual(out.code, 0)
        self.assertEqual(module.sent, [])
        self.key_still_works()

    # ---- alongside the key
    def test_probe_can_be_repeated_without_configuring_again(self):
        module = self.start(WifiModule("firmware"))
        for count in (1, 2, 3):
            self.assertEqual(self.probe().outcome, OK)
            self.assertEqual(len(self.messages(module)), count)
            self.key_still_works()
        self.assertEqual(len(self.configurations(module)), 1)
        self.assertEqual(self.key.written, [])                              # Nothing was written to the key.
        self.assertEqual(self.hub.bad_dma, [])

    def test_module_alone_on_its_controller(self):
        module = self.start(WifiModule("rom"), key=False)
        self.assertFalse(self.hub.control & BULK_LIST)                      # No bulk traffic until asked.
        self.assertEqual(self.probe(1).outcome, OK)
        self.assertTrue(self.hub.control & BULK_LIST)
        # A key plugged in afterwards goes first in the list; the pipe stays as it is
        # (until M43 it was closed and rebuilt on demand, which cut a connection).
        self.key = UsbKey(FatImage({"B.TXT": b"y"}))
        self.hub.plug(0, self.key)
        self.lib.xo_usb_poll()
        self.key_still_works()
        out = self.probe(1)
        self.assertEqual((out.outcome, out.state, out.started), (OK, FIRMWARE, 0))
        self.assertEqual(len(self.configurations(module)), 1)
        self.key_still_works()
        # The key leaves: the list goes on with the pipe alone.
        self.hub.unplug(0)
        self.lib.xo_usb_poll()
        self.assertTrue(self.hub.control & BULK_LIST)
        self.assertEqual(self.probe(1).outcome, OK)
        self.assertEqual(len(self.configurations(module)), 1)
        self.assertEqual(self.messages(module).count(START), 1)
        self.assertEqual(module.mode, "firmware")
        self.assertEqual(self.hub.bad_dma, [])

    def test_module_on_the_other_controller(self):
        self.key = UsbKey(FatImage({"A.TXT": b"x"}))
        self.hub.plug(0, self.key)
        module = WifiModule("rom")
        self.sim.devices[OHCI[0]].plug(1, module)
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.lib.xo_usb_poll()
        out = self.probe(1)
        self.assertEqual((out.outcome, out.state, out.started, out.controller, out.port), (OK, BOOT_ROM, 1, 0, 1))
        self.key_still_works()
        self.assertEqual(self.sim.devices[OHCI[0]].bad_dma + self.hub.bad_dma, [])

    # ---- nothing to talk to
    def test_absent_module_touches_nothing(self):
        self.start(None)
        writes = len(self.sim.writes)
        out = self.probe(1)
        self.assertEqual((out.outcome, out.messages), (ABSENT, 0))
        self.assertEqual(len(self.sim.writes), writes)
        self.assertEqual(self.lib.xo_wifi_probe(None, 1), ABSENT)
        # The pipe functions refuse to work when no pipe is open.
        got, out = ctypes.c_uint32(7), ctypes.create_string_buffer(64)
        self.assertEqual(self.lib.xo_usb_wifi_send(b"abcd", 4, 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_receive(out, 64, ctypes.byref(got), 100), 3)
        self.assertEqual((got.value, len(self.sim.writes)), (0, writes))

    def test_pipe_functions_check_their_arguments(self):
        module = self.start(WifiModule("silent"))
        code = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_usb_wifi_open(None, None, ctypes.byref(code)), 0)
        got, out = ctypes.c_uint32(), ctypes.create_string_buffer(64)
        self.assertEqual(self.lib.xo_usb_wifi_send(None, 4, 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_send(b"abcd", 0, 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_send(bytes(1025), 1025, 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_receive(None, 64, ctypes.byref(got), 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_receive(out, 64, None, 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_receive(out, 0, ctypes.byref(got), 100), 3)
        self.assertEqual(module.sent, [])
        # Messages are cut into 64-byte packets and always end with a packet that is not full.
        sizes = (1, 12, 63, 64, 65, 75, 128, 200, 1024)
        for size in sizes:
            self.assertEqual(self.lib.xo_usb_wifi_send(bytes(i * 7 % 251 for i in range(size)), size, 100), 0)
        self.assertEqual(self.messages(module), [bytes(i * 7 % 251 for i in range(size)) for size in sizes])
        packets = [len(data) for _, data in module.sent]
        self.assertEqual(packets[:9], [1, 12, 63, 64, 0, 64, 1, 64, 11])
        self.assertEqual(packets[-17:], [64] * 16 + [0])
        self.assertEqual(self.hub.bad_dma, [])
        self.assertEqual(self.lib.xo_usb_wifi_receive(out, 64, ctypes.byref(got), 50), 1)   # Silence.
        self.assertEqual(self.lib.xo_usb_wifi_open(None, None, None), 0)                # Already open.
        self.assertEqual(len(self.configurations(module)), 1)

    def test_unplugged_module_is_absent(self):
        self.start(WifiModule("firmware"))
        self.assertEqual(self.probe().outcome, OK)
        self.hub.unplug(2)
        self.lib.xo_usb_poll()
        self.assertEqual(self.probe(1).outcome, ABSENT)
        self.key_still_works()
        self.assertEqual(self.hub.bad_dma, [])

    def test_same_identifier_without_the_expected_pipe_is_not_touched(self):
        for parts in ((interface(0, 0xff, 0xff, 0xff, 2), endpoint(0x81, 3, 64, 1), endpoint(0x01, 3, 64, 1)),
                      (interface(0, 0xff, 0xff, 0xff, 2), endpoint(0x82, 2, 64, 0), endpoint(0x02, 2, 64, 0)),
                      (interface(0, 0xff, 0xff, 0xff, 1), endpoint(0x81, 2, 64, 0)),
                      (interface(0, 0xff, 0x00, 0x00, 2), endpoint(0x81, 2, 64, 0), endpoint(0x01, 2, 64, 0)),
                      (interface(0, 0xff, 0xff, 0xff, 2), endpoint(0x81, 2, 512, 0), endpoint(0x01, 2, 512, 0))):
            with self.subTest(parts=parts):
                module = Device(0x045e, 0x0765, configuration(*parts), packet0=64)
                self.start(module)
                out = self.probe(1)
                self.assertEqual((out.outcome, out.messages), (NO_PIPE, 0))
                self.assertEqual((module.configured, module.sent), (0, []))
                self.hub.unplug(2)

    def test_other_devices_are_never_probed(self):
        other = Device(0x1286, 0x203c, WifiModule.CONFIG, packet0=64)       # Same chip family, not the console's.
        self.start(other)
        self.assertEqual(self.probe(1).outcome, ABSENT)
        self.assertEqual((other.configured, other.sent), (0, []))

    # ---- what the screen (and so the network log) says
    def report(self, module, start=0):
        self.start(module)
        self.lib.xo_console_puts(b"\n" * 30)                                # Clear the boot log away.
        outcome = self.lib.xo_wifi_report(start)
        return outcome, self.lines()

    def test_report_for_running_firmware(self):
        module = WifiModule("firmware")
        outcome, lines = self.report(module, 1)
        (question,) = self.messages(module)
        self.assertEqual((outcome, lines),
                         (OK, ["MODULE WIFI : USB1 PORT 3", "MODULE WIFI : ENVOI, 12 OCTETS",
                               "  " + question.hex().upper(), "MODULE WIFI : RECU, 12 OCTETS",
                               "  " + answer_to(question).hex().upper(),
                               "MODULE WIFI : MICROLOGICIEL DEJA EN MARCHE",
                               "MODULE WIFI : INITIALISATION, RESULTAT 0000"]))

    def test_report_for_boot_program_left_alone(self):
        module = WifiModule("rom")
        outcome, lines = self.report(module, 0)
        self.assertEqual((outcome, lines[3:]),
                         (OK, ["MODULE WIFI : RECU, 8 OCTETS", "  0100000000000000",
                               "MODULE WIFI : PROGRAMME D'AMORCE, MICROLOGICIEL NON LANCE"]))

    def test_report_for_started_firmware(self):
        module = WifiModule("rom")
        module.init_result = 3
        outcome, lines = self.report(module, 1)
        first, start, second = self.messages(module)
        self.assertEqual((outcome, lines),
                         (OK, ["MODULE WIFI : USB1 PORT 3",
                               "MODULE WIFI : ENVOI, 12 OCTETS", "  " + first.hex().upper(),
                               "MODULE WIFI : RECU, 8 OCTETS", "  0100000000000000",
                               "MODULE WIFI : ENVOI, 16 OCTETS", "  4D52564C010000000000000000000000",
                               "MODULE WIFI : RECU, 8 OCTETS", "  B2ADA9B301010000",
                               "MODULE WIFI : RECU, 12 OCTETS", "  CEFAEFBE0700000000000000",
                               "MODULE WIFI : ENVOI, 12 OCTETS", "  " + second.hex().upper(),
                               "MODULE WIFI : RECU, 12 OCTETS", "  " + answer_to(second, 3).hex().upper(),
                               "MODULE WIFI : PROGRAMME D'AMORCE, PUIS MICROLOGICIEL LANCE",
                               "MODULE WIFI : INITIALISATION, RESULTAT 0003"]))
        self.assertTrue(all(len(line) <= 64 for line in lines))

    def test_report_for_failures(self):
        module = WifiModule("rom")
        module.starts = False
        outcome, lines = self.report(module, 1)
        self.assertEqual((outcome, lines[-2:]), (NOT_STARTED, ["MODULE WIFI : PROGRAMME D'AMORCE",
                                                              "MODULE WIFI : LANCEMENT DEMANDE, NON CONFIRME"]))
        self.hub.unplug(2)
        module = WifiModule("rom")
        module.answers_init = False
        outcome, lines = self.report(module, 1)
        self.assertEqual((outcome, lines[-2:]),
                         (NO_INIT, ["MODULE WIFI : PROGRAMME D'AMORCE, PUIS MICROLOGICIEL LANCE",
                                    "MODULE WIFI : PAS DE REPONSE A L'INITIALISATION"]))
        self.hub.unplug(2)
        outcome, lines = self.report(WifiModule("silent"), 1)
        self.assertEqual((outcome, lines[0], lines[-1]),
                         (SILENT, "MODULE WIFI : USB1 PORT 3", "MODULE WIFI : QUESTION ENVOYEE, AUCUNE REPONSE"))
        self.hub.unplug(2)
        module = WifiModule("firmware")
        module.stall_out = True
        self.assertEqual(self.report(module, 1),
                         (SEND, ["MODULE WIFI : USB1 PORT 3", "MODULE WIFI : ECHEC ENVOI 00000104"]))
        self.hub.unplug(2)
        self.assertEqual(self.report(None, 1), (ABSENT, ["MODULE WIFI : ABSENT"]))

    def test_report_shows_long_and_unknown_answers_in_full(self):
        module = WifiModule("silent")
        long = bytes(range(0x40, 0x80))
        self.start(module)
        module.pending += [long, b"\x05\x00"]
        self.lib.xo_console_puts(b"\n" * 30)
        self.assertEqual(self.lib.xo_wifi_report(1), UNEXPECTED)
        self.assertEqual(self.lines()[3:], ["MODULE WIFI : RECU, 64 OCTETS",
                                            "  " + long[:24].hex().upper(), "  " + long[24:48].hex().upper(),
                                            "  " + long[48:].hex().upper(),
                                            "MODULE WIFI : RECU, 2 OCTETS", "  0500",
                                            "MODULE WIFI : REPONSE NON RECONNUE"])
        self.assertTrue(all(len(line) <= 64 for line in self.lines()))


if __name__ == "__main__":
    unittest.main()
