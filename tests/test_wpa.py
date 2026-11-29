"""Execute the real WPA2 handshake code on Windows x64 against an access
point written independently in Python (tests/wpa_ap.py)."""
import ctypes
import os
import random
import struct
import unittest
from native_video import Wpa, load_renderer
from wpa_ap import OFFER, AccessPoint, key_frame, signed

IGNORED, SECOND, FOURTH, BAD_PROOF, MALFORMED = range(5)
AP, STA = bytes.fromhex("0c1122334455"), bytes.fromhex("0a66778899aa")
NAME, PHRASE = b"Maison-Test", b"phrase de test 42"


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WpaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def wrap(self, key, data):
        out = ctypes.create_string_buffer(len(data) + 8)
        self.assertEqual(self.lib.xo_aes_wrap(key, data, len(data), out), 1)
        return out.raw

    def station(self, phrase=PHRASE, ap=AP, sta=STA, entropy=bytes(range(16)), offer=OFFER):
        wpa = Wpa()
        self.lib.xo_wpa_start(ctypes.byref(wpa), phrase, len(phrase), NAME, len(NAME), ap, sta, offer, entropy)
        return wpa

    def feed(self, wpa, frame):
        reply, size = ctypes.create_string_buffer(b"\xa5" * 160, 160), ctypes.c_uint32(77)
        code = self.lib.xo_wpa_input(ctypes.byref(wpa), frame, len(frame), reply, ctypes.byref(size))
        self.assertLessEqual(size.value, 128)
        self.assertEqual(reply.raw[128:], b"\xa5" * 32)             # Never past the room promised.
        if code not in (SECOND, FOURTH): self.assertEqual(size.value, 0)
        return code, reply.raw[:size.value]

    def handshake(self, ap=AP, sta=STA, **options):
        point = AccessPoint(PHRASE, NAME, ap, sta, self.wrap, **options)
        wpa = self.station(ap=ap, sta=sta)
        code, second = self.feed(wpa, point.first())
        self.assertEqual(code, SECOND)
        third = point.take_second(second)
        self.assertIsNotNone(third, "the access point refused message 2")
        code, fourth = self.feed(wpa, third)
        self.assertEqual(code, FOURTH)
        self.assertTrue(point.take_fourth(fourth))
        return point, wpa

    def test_complete_handshake(self):
        point, wpa = self.handshake()
        self.assertEqual(bytes(wpa.pmk), point.pmk)
        self.assertEqual(bytes(wpa.ptk), point.ptk)
        key = ctypes.string_at(self.lib.xo_wpa_pairwise_key(ctypes.byref(wpa)), 16)
        self.assertEqual(key, point.ptk[32:48])
        self.assertEqual((bytes(wpa.group_key[:16]), wpa.group_key_bytes, wpa.group_key_index),
                         (point.group_key, 16, 1))
        self.assertEqual(wpa.done, 1)

    def test_address_and_nonce_order(self):
        # Both orders of the two addresses, and nonces either side of ours.
        for ap, sta in ((AP, STA), (STA, AP), (bytes.fromhex("0a66778899ab"), STA)):
            for seed in range(4):
                point = AccessPoint(PHRASE, NAME, ap, sta, self.wrap)
                point.anonce = bytes([0xff if seed % 2 else 0x00]) + bytes(random.Random(seed).randrange(256)
                                                                           for _ in range(31))
                wpa = self.station(ap=ap, sta=sta)
                code, second = self.feed(wpa, point.first())
                third = point.take_second(second)
                self.assertIsNotNone(third)
                self.assertEqual(self.feed(wpa, third)[0], FOURTH)

    def test_group_key_of_32_bytes_and_other_indexes(self):
        for index in (0, 1, 2, 3):
            point, wpa = self.handshake(group_key=bytes(range(0x80, 0xa0)), index=index)
            self.assertEqual((bytes(wpa.group_key), wpa.group_key_bytes, wpa.group_key_index),
                             (point.group_key, 32, index))

    def test_wrong_passphrase_is_refused_by_the_access_point(self):
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        wpa = self.station(phrase=b"mauvaise phrase")
        code, second = self.feed(wpa, point.first())
        self.assertEqual(code, SECOND)                              # We cannot know yet...
        self.assertIsNone(point.take_second(second))                # ...the access point can.
        # It sends message 1 again, a few times: each is answered, never more.
        for _ in range(3):
            code, again = self.feed(wpa, point.first())
            self.assertEqual(code, SECOND)
            self.assertIsNone(point.take_second(again))
        self.assertEqual(wpa.done, 0)

    def test_message_three_from_someone_who_does_not_know_the_key(self):
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        impostor = AccessPoint(b"autre phrase", NAME, AP, STA, self.wrap)
        wpa = self.station()
        code, second = self.feed(wpa, point.first())
        impostor.anonce, impostor.replay = point.anonce, point.replay
        impostor.derive(second[17:49])
        self.assertEqual(self.feed(wpa, impostor.third())[0], BAD_PROOF)
        self.assertEqual((wpa.done, wpa.group_key_bytes), (0, 0))
        third = point.take_second(second)                           # The real one still succeeds.
        self.assertEqual(self.feed(wpa, third)[0], FOURTH)

    def test_one_changed_bit_in_message_three(self):
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        wpa = self.station()
        second = self.feed(wpa, point.first())[1]
        third = point.take_second(second)
        rng = random.Random(3)
        for _ in range(200):
            at = rng.randrange(4, len(third))
            damaged = bytearray(third)
            damaged[at] ^= 1 << rng.randrange(8)
            code, reply = self.feed(wpa, bytes(damaged))
            self.assertIn(code, (IGNORED, BAD_PROOF), at)
            self.assertEqual(wpa.done, 0)
        self.assertEqual(self.feed(wpa, third)[0], FOURTH)

    def test_message_three_that_proves_itself_but_is_unusable(self):
        cases = {
            "no group key": OFFER,
            "group key too short": OFFER + bytes([0xdd, 6 + 8, 0x00, 0x0f, 0xac, 0x01, 1, 0]) + bytes(8),
            "other vendor element": OFFER + bytes([0xdd, 22, 0x00, 0x50, 0xf2, 0x01, 1, 0]) + bytes(16),
            "element running past the end": bytes([0xdd, 200, 0x00, 0x0f, 0xac, 0x01]) + bytes(26),
        }
        for name, data in cases.items():
            with self.subTest(name=name):
                point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
                wpa = self.station()
                point.take_second(self.feed(wpa, point.first())[1])
                self.assertEqual(self.feed(wpa, point.third(key_data=data))[0], MALFORMED)
                self.assertEqual(wpa.done, 0)
        # A valid proof over another nonce, or over data that does not unwrap.
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        wpa = self.station()
        point.take_second(self.feed(wpa, point.first())[1])
        other = signed(point.ptk[:16], key_frame(0x13ca, 16, 5, bytes(32), self.wrap(point.ptk[16:32], bytes(24))))
        self.assertEqual(self.feed(wpa, other)[0], MALFORMED)
        broken = signed(point.ptk[:16], key_frame(0x13ca, 16, 6, point.anonce, bytes(40)))
        self.assertEqual(self.feed(wpa, broken)[0], MALFORMED)
        odd = signed(point.ptk[:16], key_frame(0x13ca, 16, 7, point.anonce, bytes(30)))
        self.assertEqual(self.feed(wpa, odd)[0], MALFORMED)

    def test_old_and_repeated_messages(self):
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        wpa = self.station()
        first = point.first()
        code, second = self.feed(wpa, first)
        self.assertEqual(self.feed(wpa, first)[0], IGNORED)         # The same counter again.
        newer = point.first()                                       # A repeat with a newer counter.
        code, again = self.feed(wpa, newer)
        self.assertEqual((code, again[17:49]), (SECOND, second[17:49]))     # Same nonce of ours.
        third = point.take_second(again)
        stale = signed(point.ptk[:16], key_frame(0x13ca, 16, 1, point.anonce, third[99:]))
        self.assertEqual(self.feed(wpa, stale)[0], IGNORED)
        self.assertEqual(self.feed(wpa, third)[0], FOURTH)
        for frame in (first, newer, third, point.first()):          # Once done, nothing more is answered.
            self.assertEqual(self.feed(wpa, frame)[0], IGNORED)

    def test_frames_that_are_not_for_this_handshake(self):
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        wpa = self.station()
        first = point.first()
        third_before_first = key_frame(0x13ca, 16, 9, point.anonce, bytes(24))
        for frame in (b"", first[:98], first[:1] + b"\x00" + first[2:],            # Too short; not a key frame.
                      first[:4] + b"\xfe" + first[5:],                             # Old WPA descriptor.
                      key_frame(0x0089, 16, 1, point.anonce),                      # Another cipher version.
                      key_frame(0x0082, 16, 1, point.anonce),                      # Group message.
                      key_frame(0x000a, 16, 1, point.anonce),                      # No acknowledgement asked.
                      key_frame(0x048a, 16, 1, point.anonce),                      # Error flag.
                      key_frame(0x088a, 16, 1, point.anonce),                      # A request, not an answer.
                      first[:2] + struct.pack(">H", 4000) + first[4:],             # Length beyond the frame.
                      first[:97] + struct.pack(">H", 50), third_before_first):     # Data beyond the frame.
            self.assertEqual(self.feed(wpa, frame)[0], IGNORED)
        self.assertEqual(self.lib.xo_wpa_input(None, first, len(first), ctypes.create_string_buffer(128),
                                               ctypes.byref(ctypes.c_uint32())), IGNORED)
        self.assertEqual(self.feed(wpa, first + bytes(20))[0], SECOND)             # Padding after the frame is fine.

    def test_random_frames_are_harmless(self):
        rng = random.Random(21)
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        wpa = self.station()
        samples = [point.first()]
        samples.append(point.take_second(self.feed(wpa, samples[0])[1]))
        for _ in range(1500):
            data = bytearray(rng.choice(samples))
            for _ in range(rng.randrange(1, 6)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            self.feed(wpa, bytes(data[:rng.randrange(len(data) + 1)]))

    def test_second_message_contents(self):
        point = AccessPoint(PHRASE, NAME, AP, STA, self.wrap)
        offer = bytes.fromhex("3014" "0100" "000fac02" "0100" "000fac04" "0100" "000fac02" "0000")   # TKIP group.
        wpa = self.station(offer=offer)
        code, second = self.feed(wpa, point.first())
        self.assertEqual((second[0], second[1], struct.unpack(">H", second[2:4])[0], second[4]), (1, 3, 117, 2))
        self.assertEqual(struct.unpack(">HHQ", second[5:17]), (0x010a, 0, 1))
        self.assertEqual(second[49:81], bytes(32))
        self.assertEqual((second[97:99], second[99:]), (b"\x00\x16", offer))
        self.assertIsNotNone(point.take_second(second, offer=offer))

    def test_our_nonce(self):
        a, b, c = self.station(), self.station(entropy=bytes(15) + b"\x01"), self.station(sta=AP, ap=STA)
        again = self.station()
        self.assertEqual(bytes(a.snonce), bytes(again.snonce))      # Same inputs, same result...
        self.assertEqual(len({bytes(a.snonce), bytes(b.snonce), bytes(c.snonce)}), 3)   # ...anything else changes it.
        self.assertNotEqual(bytes(a.snonce), bytes(self.station(phrase=b"autre phrase").snonce))
        self.assertNotIn(bytes(range(16)), bytes(a.snonce))

    def test_forgetting_erases_everything(self):
        point, wpa = self.handshake()
        self.assertNotEqual(bytes(wpa), bytes(ctypes.sizeof(Wpa)))
        self.lib.xo_wpa_forget(ctypes.byref(wpa))
        self.assertEqual(bytes(wpa), bytes(ctypes.sizeof(Wpa)))
        self.lib.xo_wpa_forget(None)
        again = self.station()                                      # Starting again also starts clean.
        self.assertEqual((again.have_ptk, again.done, again.group_key_bytes), (0, 0, 0))


if __name__ == "__main__":
    unittest.main()
