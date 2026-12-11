"""Execute the real WPA2 handshake code on Windows x64 against an access
point written independently in Python (tests/wpa_ap.py)."""
import ctypes
import os
import random
import struct
import subprocess
import unittest
from native_video import EXPORTS, ROOT, Wpa, find_zig, load_renderer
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



# ---- The group key renewed while the link stays up (M102) ----
GROUP_IGNORED, GROUP_NEW, GROUP_BAD_PROOF, GROUP_MALFORMED, GROUP_PAIRWISE = range(5)
NEW_KEY, OTHER_KEY = bytes(range(0x70, 0x80)), bytes(range(0x90, 0xa0))


class Group(ctypes.Structure):
    _fields_ = [("kck", ctypes.c_uint8 * 16), ("kek", ctypes.c_uint8 * 16), ("replay", ctypes.c_uint8 * 8),
                ("key", ctypes.c_uint8 * 16), ("key_index", ctypes.c_uint32), ("armed", ctypes.c_uint32)]


def run_group_rules(lib):
    """Every rule of the group key's two messages, in one go (AssertionError: the rule broken)."""
    def wrap(key, data):
        out = ctypes.create_string_buffer(len(data) + 8)
        assert lib.xo_aes_wrap(key, data, len(data), out) == 1
        return out.raw

    point, wpa = AccessPoint(PHRASE, NAME, AP, STA, wrap), Wpa()
    lib.xo_wpa_start(ctypes.byref(wpa), PHRASE, len(PHRASE), NAME, len(NAME), AP, STA, OFFER, bytes(range(16)))
    reply, size = ctypes.create_string_buffer(160), ctypes.c_uint32()

    def handshake(frame):
        code = lib.xo_wpa_input(ctypes.byref(wpa), frame, len(frame), reply, ctypes.byref(size))
        return code, reply.raw[:size.value]
    code, second = handshake(point.first())
    third = point.take_second(second)
    assert code == SECOND and third, "the first two messages"
    forged = third[:81] + bytes([third[81] ^ 1]) + third[82:]
    assert handshake(forged)[0] == BAD_PROOF, "message 3 without its proof taken"
    code, fourth = handshake(third)
    assert code == FOURTH and point.take_fourth(fourth), "the four messages"
    group = Group()
    lib.xo_wpa_group_keep(ctypes.byref(group), ctypes.byref(wpa))
    lib.xo_wpa_forget(ctypes.byref(wpa))
    assert group.armed == 1 and bytes(group.kck) == point.ptk[:16] and bytes(group.kek) == point.ptk[16:32], \
        "the kept keys"

    def feed(frame):
        out, n = ctypes.create_string_buffer(b"\xa5" * 160, 160), ctypes.c_uint32(77)
        code = lib.xo_wpa_group_input(ctypes.byref(group), frame, len(frame), out, ctypes.byref(n))
        assert out.raw[128:] == b"\xa5" * 32, "written past the room promised"
        assert code == GROUP_NEW or n.value == 0, "an answer to a message not taken"
        return code, out.raw[:n.value]
    # A new key: proved, taken, acknowledged as the access point expects.
    message = point.group_first(NEW_KEY, 2)
    code, answer = feed(message)
    assert code == GROUP_NEW and (bytes(group.key), group.key_index) == (NEW_KEY, 2), "a new group key not taken"
    assert point.take_group_second(answer), "the answer refused by the access point"
    assert feed(message)[0] == GROUP_IGNORED, "the same message taken twice"
    top = point.replay
    assert feed(point.group_first(OTHER_KEY, 1, replay=top - 1))[0] == GROUP_IGNORED, "an older counter taken"
    # Without its proof, or changed on the way: refused, and the counter does not move.
    message = point.group_first(OTHER_KEY, 1, replay=top + 1)
    assert feed(message[:81] + bytes([message[81] ^ 0x40]) + message[82:])[0] == GROUP_BAD_PROOF, \
        "a message without its proof taken"
    assert feed(message[:-3] + bytes([message[-3] ^ 1]) + message[-2:])[0] == GROUP_BAD_PROOF, \
        "a key changed on the way taken"
    code, answer = feed(message)
    assert code == GROUP_NEW and bytes(group.key) == OTHER_KEY and point.take_group_second(answer), \
        "a refused message moved the counter"
    # Proved but unusable: no key, a key of 32 bytes.
    assert feed(point.group_first(NEW_KEY, 2, key_data=point.rsn))[0] == GROUP_MALFORMED, "no key taken"
    assert feed(point.group_first(bytes(32), 2))[0] == GROUP_MALFORMED, "a key of 32 bytes taken"
    assert bytes(group.key) == OTHER_KEY, "an unusable key kept"
    # Its flags: secure, proved, wrapped, acknowledged; never "install", never another version.
    for info, why in ((0x1182, "a message without Secure taken"), (0x13c2, "the install flag accepted"),
                      (0x0382, "a key sent in clear taken"), (0x1381, "another version taken"),
                      (0x1302, "a message without its acknowledgement flag taken"),
                      (0x1b82, "a request taken")):
        assert feed(point.group_first(NEW_KEY, 2, info=info))[0] == GROUP_IGNORED, why
    # The four messages again, from the access point: told, not answered.
    assert feed(point.first())[0] == GROUP_PAIRWISE, "the four messages again not told"
    # Forgotten: nothing left, nothing taken.
    message = point.group_first(NEW_KEY, 2)
    lib.xo_wpa_group_forget(ctypes.byref(group))
    assert bytes(group) == bytes(ctypes.sizeof(Group)), "forgetting leaves the keys"
    assert feed(message)[0] == GROUP_IGNORED, "a message taken after forgetting"
    # Never kept from an unfinished handshake.
    lib.xo_wpa_start(ctypes.byref(wpa), PHRASE, len(PHRASE), NAME, len(NAME), AP, STA, OFFER, bytes(range(16)))
    handshake(AccessPoint(PHRASE, NAME, AP, STA, wrap).first())
    lib.xo_wpa_group_keep(ctypes.byref(group), ctypes.byref(wpa))
    lib.xo_wpa_forget(ctypes.byref(wpa))
    assert group.armed == 0 and bytes(group) == bytes(ctypes.sizeof(Group)), "kept from an unfinished handshake"


# Rules taken out of kernel/wpa.c one at a time: each must be noticed.
WPA_FAULTS = [
    ("an older counter taken", "    if (compare(eapol + 9, group->replay, 8) <= 0) return XO_WPA_GROUP_IGNORED;\n", ""),
    ("no proof asked", "    if (!proved(group->kck, eapol, bytes)) return XO_WPA_GROUP_BAD_PROOF;\n", ""),
    ("message 3's proof not asked", "    if (!proved(wpa->ptk, eapol, bytes)) return XO_WPA_BAD_PROOF;\n", ""),
    ("the answer signed with the wrong key", "    sign(group->kck, reply, total);", "    sign(group->kek, reply, total);"),
    ("the answer without Secure", "    u32 total = begin(reply, 2u | INFO_MIC | INFO_SECURE, group->replay, 0);",
     "    u32 total = begin(reply, 2u | INFO_MIC, group->replay, 0);"),
    ("the counter not kept", "    copy(group->replay, eapol + 9, 8);\n", ""),
    ("a key of 32 bytes taken", "    if (key_bytes != 16u) return XO_WPA_GROUP_MALFORMED;",
     "    if (!key_bytes) return XO_WPA_GROUP_MALFORMED;"),
    ("the install flag accepted", " || !(info & INFO_ENCRYPTED) || (info & INFO_INSTALL))", " || !(info & INFO_ENCRYPTED))"),
    ("a message without Secure taken", "    if (!(info & INFO_MIC) || !(info & INFO_SECURE) || !(info & INFO_ENCRYPTED)",
     "    if (!(info & INFO_MIC) || !(info & INFO_ENCRYPTED)"),
    ("kept from an unfinished handshake", "    if (!group || !wpa || !wpa->done) return;", "    if (!group || !wpa) return;"),
    ("the four messages again not told",
     "        return (info & INFO_MIC) ? XO_WPA_GROUP_IGNORED : XO_WPA_GROUP_PAIRWISE;",
     "        return XO_WPA_GROUP_IGNORED;"),
    ("forgetting leaves the keys", "    if (group) clear((u8 *)group, sizeof(*group));", "    if (group) group->armed = 0;"),
    ("the kept keys swapped", "    copy(group->kck, wpa->ptk, 16);\n    copy(group->kek, wpa->ptk + 16, 16);",
     "    copy(group->kck, wpa->ptk + 16, 16);\n    copy(group->kek, wpa->ptk, 16);"),
]
WPA_EXPORTS = ("xo_wpa_start", "xo_wpa_input", "xo_wpa_forget", "xo_wpa_group_keep", "xo_wpa_group_input",
               "xo_wpa_group_forget", "xo_aes_wrap")
_built = 0


def build_wpa(change=None):
    """kernel/wpa.c with kernel/crypto.c, perhaps with one rule taken out, as a library of their own."""
    global _built
    text = (ROOT / "kernel/wpa.c").read_text(encoding="utf-8")
    if change:
        assert text.count(change[0]) == 1, change[0]
        text = text.replace(*change)
    _built += 1
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    name = "wpa%d" % _built
    source, dll = out / (name + ".c"), out / (name + ".dll")
    source.write_text(text, encoding="utf-8", newline="\n")
    objects = []
    for c in (source, ROOT / "kernel/crypto.c"):
        obj = out / (name + "-" + c.stem + ".obj")
        result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                                 "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall",
                                 "-Wextra", "-Wshadow", "-Werror", "-I", str(ROOT / "include"), "-c", str(c),
                                 "-o", str(obj)], capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in WPA_EXPORTS), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for e in WPA_EXPORTS:
        function = getattr(lib, e)
        function.restype, function.argtypes = EXPORTS[e]
    return lib


def group_scenario(lib):
    try:
        run_group_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GroupTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_every_rule_holds(self):
        self.assertIsNone(group_scenario(self.lib))

    def test_nothing_given(self):
        group, out, n = Group(), ctypes.create_string_buffer(160), ctypes.c_uint32(5)
        frame = key_frame(0x1382, 0, 9, bytes(32), bytes(24))
        self.assertEqual(self.lib.xo_wpa_group_input(None, frame, len(frame), out, ctypes.byref(n)), GROUP_IGNORED)
        self.assertEqual(n.value, 0)
        self.assertEqual(self.lib.xo_wpa_group_input(ctypes.byref(group), frame, len(frame), out, ctypes.byref(n)),
                         GROUP_IGNORED)                                     # Never armed.
        self.lib.xo_wpa_group_keep(ctypes.byref(group), None)
        self.lib.xo_wpa_group_keep(None, None)
        self.lib.xo_wpa_group_forget(None)
        self.assertEqual(group.armed, 0)

    def test_random_frames_are_harmless(self):
        point, wpa = WpaTests.handshake(self)
        group = Group()
        self.lib.xo_wpa_group_keep(ctypes.byref(group), ctypes.byref(wpa))
        samples = [point.group_first(NEW_KEY, 2), point.group_first(OTHER_KEY, 1), point.first()]
        rng = random.Random(102)
        for _ in range(3000):
            data = bytearray(rng.choice(samples) + bytes(rng.randrange(20)))
            for _ in range(rng.randrange(1, 5)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            data = bytes(data[:rng.randrange(len(data) + 1)])
            out, n = ctypes.create_string_buffer(b"\xa5" * 160, 160), ctypes.c_uint32(77)
            code = self.lib.xo_wpa_group_input(ctypes.byref(group), data, len(data), out, ctypes.byref(n))
            self.assertIn(code, range(5))                                   # Padding changed: still the real one.
            self.assertEqual((n.value if code != GROUP_NEW else 0, out.raw[128:]), (0, b"\xa5" * 32))

    wrap = WpaTests.wrap
    station = WpaTests.station
    feed = WpaTests.feed


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GroupFaultTests(unittest.TestCase):
    def test_the_file_as_it_is_holds_every_rule(self):
        self.assertIsNone(group_scenario(build_wpa()))

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in WPA_FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(group_scenario(build_wpa(change)), name)


class GroupFormTests(unittest.TestCase):
    def test_the_kept_keys_never_outlive_the_link(self):
        wifi = (ROOT / "kernel/wifiscan.c").read_text(encoding="utf-8")
        self.assertEqual(wifi.count("link.online = 0;"), 1)                # Only where the keys are forgotten too.
        down = wifi[wifi.index("static void link_down(void) {"):]
        self.assertIn("xo_wpa_group_forget(&group_keys);", down[:down.index("\n}\n")])
        self.assertEqual(wifi.count("link_down();"), 5)                     # V1.41.1: and the module silent.
        self.assertEqual(wifi.count("xo_wpa_group_forget(&group_keys);"), 2)  # The link gone; or never kept.
        self.assertEqual(wifi.count("xo_wpa_group_keep(&group_keys, &wpa);"), 1)
        message = wifi[wifi.index("static void group_message(const u8 *eapol, u32 bytes) {"):]
        message = message[:message.index("\n}\n")]
        installed = message.index("u32 result = install_key(5, group_keys.key);")
        self.assertLess(installed, message.index("group_keys.key[i] = 0;"))     # Out of memory once installed.
        self.assertLess(message.index("group_keys.key[i] = 0;"), message.index("send_eapol(link.bssid"))
        # Never logged nor shown: only the count leaves wifiscan.c.
        for line in wifi.splitlines():
            if "group_keys" in line or "group_reply" in line:
                for word in ("netlog", "add_hex", "add_dec", "console"):
                    self.assertNotIn(word, line, line)
        for path in (ROOT / "kernel").glob("*.c"):
            if path.name not in ("wifiscan.c", "wpa.c"):
                self.assertNotIn("xo_wpa_group", path.read_text(encoding="utf-8"), path.name)

if __name__ == "__main__":
    unittest.main()
