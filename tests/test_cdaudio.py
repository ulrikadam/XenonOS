"""Runs the audio CD path on Windows x64: the list of tracks and the sound
sectors from a simulated drive (tests/dvd_sim.py), the change of sampling
rate, the sound ring, and the browser showing a CD as a folder of tracks.
The drive behaves as the standard commands are documented: none of it was
observed on a console. The playing loop itself is in kernel/main.c and is
not run here.
"""
import ctypes
import math
import os
import struct
import unittest
from dvd_sim import AudioDisc, Drive, IsoImage
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, PadState,
                          load_renderer, screen_text, snapshot)
from usb_sim import SMC, Simulator

DVD_OK, ABSENT, TIMEOUT, REFUSED, NO_DISC, NOT_READY = range(6)
DOWN, A, B = 0x0002, 0x1000, 0x2000
MAIN, FILES, TRACK = 0, 5, 14
READ8_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE8_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
SECTOR = 2352


class Toc(ctypes.Structure):
    _fields_ = [("tracks", ctypes.c_uint32), ("start", ctypes.c_uint32 * 100), ("data", ctypes.c_uint8 * 99)]


class Cda(ctypes.Structure):
    _fields_ = [("sector", ctypes.c_uint8 * 2352), ("pending", ctypes.c_uint8 * 2048), ("used", ctypes.c_uint32),
                ("filled", ctypes.c_uint32), ("phase", ctypes.c_uint32), ("fed", ctypes.c_uint32),
                ("before", ctypes.c_int * 2)]


def sound(sectors, left=lambda n: 0, right=lambda n: 0, first=0):
    """`sectors` sectors of sound from two functions of the frame number."""
    frames = [(left(n), right(n)) for n in range(first, first + sectors * 588)]
    return b"".join(struct.pack("<hh", int(l), int(r)) for l, r in frames)


def reference(data):
    """The same change of rate, written a second time: for 160 frames
    played, 147 are read, each played frame on the line between two read."""
    frames = list(struct.iter_unpack("<hh", data))
    out, before, used, phase = [], (0, 0), 0, 0
    while used < len(frames):
        after = frames[used]
        # C division rounds towards zero.
        out.append(tuple(int(a + math.trunc((b - a) * phase / 160)) for a, b in zip(before, after)))
        phase += 147
        if phase >= 160:
            phase -= 160
            before = after
            used += 1
    return out


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AudioTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.hooks8 = (READ8_HOOK(self.sim.read8), WRITE8_HOOK(self.sim.write8))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.lib.xo_test_set_hooks8(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks8))
        self.lib.xo_disk_select(0)

    def tearDown(self):
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(0)
        touched = self.sim.reads8 + [a for a, _ in self.sim.writes8] + self.sim.reads + [a for a, _, _ in self.sim.writes]
        self.assertFalse([hex(a) for a in touched if 0xea001240 <= a < 0xea001400])
        if self.sim.drive:
            self.assertEqual(self.sim.drive.other_commands, [])
            self.assertTrue(all(p[0] in (0x03, 0x12, 0x28, 0x43, 0xbe) for p in self.sim.drive.packets))

    def drive(self, disc):
        self.sim.drive = Drive(self.sim, disc)
        return self.sim.drive

    def toc(self):
        toc = Toc()
        code = self.lib.xo_dvd_toc(ctypes.byref(toc))
        return code, toc.tracks, list(toc.start[:toc.tracks + 1]), list(toc.data[:toc.tracks])

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def open_disc(self):
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, lambda: [x for x in screen_text(self.lib)[:-1] if x], "FICHIERS DU DISQUE")
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    # ---- the list of tracks
    def test_tracks_of_an_audio_cd(self):
        disc = AudioDisc([sound(150), sound(75), sound(300)])
        drive = self.drive(disc)
        self.assertEqual(self.toc(), (DVD_OK, 3, [0, 150, 225, 525], [0, 0, 0]))
        self.assertEqual(drive.packets[-1], bytes([0x43, 0, 0, 0, 0, 0, 0, 3, 0x24, 0, 0, 0]))

    def test_data_tracks_are_marked(self):
        self.drive(AudioDisc([None, sound(75)]))
        self.assertEqual(self.toc(), (DVD_OK, 2, [0, 100, 175], [1, 0]))
        self.drive(IsoImage({"A.TXT": b"x"}))
        code, tracks, _, kinds = self.toc()
        self.assertEqual((code, tracks, kinds), (DVD_OK, 1, [1]))

    def test_ninety_nine_tracks(self):
        self.drive(AudioDisc([sound(1)] * 99))
        code, tracks, starts, _ = self.toc()
        self.assertEqual((code, tracks, starts), (DVD_OK, 99, list(range(100))))

    def test_a_drive_that_does_not_say_how_much_it_offers(self):
        self.drive(AudioDisc([sound(10), sound(20)])).silent_count = True
        self.assertEqual(self.toc(), (DVD_OK, 2, [0, 10, 30], [0, 0]))

    def test_no_disc_no_list(self):
        self.drive(None)
        self.assertEqual(self.toc()[:2], (NO_DISC, 0))
        self.drive(AudioDisc([sound(10)])).no_toc = True
        self.assertEqual(self.toc()[:2], (REFUSED, 0))

    def test_damaged_list_is_not_believed(self):
        disc = AudioDisc([sound(10), sound(20)])
        raw = bytearray(disc.toc())
        raw[4 + 8 + 4:4 + 8 + 8] = struct.pack(">I", 5)             # Second track starts before the first ends... fine,
        raw[4 + 16 + 4:4 + 16 + 8] = struct.pack(">I", 2)           # ...but the end comes before it: out of order.
        disc.toc = lambda: bytes(raw)
        self.drive(disc)
        self.assertEqual(self.toc()[:2], (REFUSED, 0))
        disc = AudioDisc([sound(10)])
        whole = disc.toc()
        disc.toc = lambda: whole[:12]                               # Cut before its closing entry.
        self.drive(disc)
        self.assertEqual(self.toc()[:2], (REFUSED, 0))

    # ---- sectors of sound
    def test_sound_sectors(self):
        disc = AudioDisc([sound(3, lambda n: n % 3000, lambda n: -(n % 3000))])
        drive = self.drive(disc)
        out = ctypes.create_string_buffer(SECTOR + 4)
        out[SECTOR:] = b"\xa5" * 4
        for sector in (0, 2, 1):
            self.assertEqual(self.lib.xo_dvd_read_audio(sector, out), DVD_OK)
            self.assertEqual(out.raw[:SECTOR], disc.sound[sector * SECTOR:(sector + 1) * SECTOR])
        self.assertEqual(out.raw[SECTOR:], b"\xa5" * 4)
        self.assertEqual(drive.packets[-1], bytes([0xbe, 0, 0, 0, 0, 1, 0, 0, 1, 0x10, 0, 0]))
        self.assertEqual(self.lib.xo_dvd_read_audio(3, out), REFUSED)       # Past the end of the disc.

    def test_sound_is_refused_on_a_data_disc(self):
        self.drive(IsoImage({"A.TXT": b"x"}))
        out = ctypes.create_string_buffer(SECTOR)
        self.assertEqual(self.lib.xo_dvd_read_audio(16, out), REFUSED)

    # ---- 44.1 kHz to 48 kHz
    def convert(self, data):
        state, block, out = Cda(), ctypes.create_string_buffer(2048 + 4), []
        block[2048:] = b"\xa5" * 4
        self.lib.xo_cda_start(ctypes.byref(state))
        self.assertEqual(self.lib.xo_cda_granule(ctypes.byref(state), block), 0)    # Nothing fed yet.
        for at in range(0, len(data), SECTOR):
            self.assertEqual(self.lib.xo_cda_feed(ctypes.byref(state), data[at:at + SECTOR]), 0)
            if at == 0:                                             # Not before this one is used up.
                self.assertEqual(self.lib.xo_cda_feed(ctypes.byref(state), data[:SECTOR]), 1)
            while self.lib.xo_cda_granule(ctypes.byref(state), block):
                out.extend(struct.iter_unpack("<hh", block.raw[:2048]))
        self.assertEqual(block.raw[2048:], b"\xa5" * 4)
        return out, state

    def test_change_of_rate_matches_a_second_implementation(self):
        data = sound(20, lambda n: 12000 * math.sin(n * 0.05), lambda n: (n * 37) % 20000 - 10000)
        out, state = self.convert(data)
        expected = reference(data)
        self.assertEqual(len(out) % 512, 0)
        self.assertEqual(out, expected[:len(out)])
        # 20 sectors are 11 760 frames read, so 12 800 to play: 25 blocks.
        self.assertEqual(len(out), 25 * 512)
        self.assertEqual(len(expected), 12800)
        self.assertEqual(state.filled, 0)

    def test_extremes_and_silence(self):
        out, _ = self.convert(sound(4, lambda n: 32767, lambda n: -32768))
        self.assertEqual(set(out[2:]), {(32767, -32768)})           # Nothing overflows.
        out, _ = self.convert(sound(4))
        self.assertEqual(set(out), {(0, 0)})

    def test_a_tone_keeps_its_pitch(self):
        # 441 Hz on the disc: 100 frames a cycle there, 48000 / 441 when played.
        out, _ = self.convert(sound(40, lambda n: 10000 * math.sin(2 * math.pi * n / 100)))
        left = [l for l, _ in out]
        crossings = sum(1 for a, b in zip(left, left[1:]) if a < 0 <= b)
        self.assertLessEqual(abs(crossings - len(left) * 441 / 48000), 2)
        self.assertGreater(max(left), 9900)

    def test_volume(self):
        block = ctypes.create_string_buffer(struct.pack("<4h", 30000, -30000, 7, -7) * 256, 2048 + 4)
        block[2048:] = b"\xa5" * 4
        original = block.raw[:2048]
        self.lib.xo_cda_volume(block, 10)
        self.assertEqual(block.raw[:2048], original)                # As recorded.
        self.lib.xo_cda_volume(block, 55)
        self.assertEqual(block.raw[:2048], original)
        self.lib.xo_cda_volume(block, 5)
        self.assertEqual(struct.unpack("<4h", block.raw[:8]), (15000, -15000, 3, -3))
        self.lib.xo_cda_volume(block, 0)
        self.assertEqual(block.raw[:2048], bytes(2048))             # Silence.
        self.assertEqual(block.raw[2048:], b"\xa5" * 4)
        self.lib.xo_cda_volume(None, 5)

    # ---- the sound ring
    def test_ready_made_sound_reaches_the_controller(self):
        audio = self.sim.devices[SMC]
        buffer = self.lib.xo_test_sound_buffer()
        audio.fetch = lambda offset, length: ctypes.string_at(buffer + offset, length)
        self.assertEqual(self.lib.xo_sound_start(), 0)
        self.assertEqual(self.lib.xo_sound_room(), 28)              # 32 blocks, four always kept free.
        blocks = [bytes((i * 7 + k) & 255 for i in range(2048)) for k in range(40)]
        sent = 0
        for _ in range(600):                                        # The loop of the player.
            while self.lib.xo_sound_room() and sent < len(blocks):
                self.assertEqual(self.lib.xo_sound_pcm(blocks[sent]), 0)
                sent += 1
            self.sim.delay(1)
        self.assertEqual(sent, 40)
        self.assertEqual(bytes(audio.played), b"".join(blocks))     # In order, nothing lost or repeated.

    def test_a_full_ring_takes_nothing_more(self):
        self.assertEqual(self.lib.xo_sound_start(), 0)
        block = bytes(2048)
        taken = 0
        while self.lib.xo_sound_pcm(block) == 0:
            taken += 1
            self.assertLess(taken, 40)
        self.assertEqual((taken, self.lib.xo_sound_room()), (28, 0))
        self.assertEqual(self.lib.xo_sound_pcm(None), 1)

    # ---- the browser
    def test_an_audio_cd_shows_its_tracks(self):
        self.drive(AudioDisc([sound(150), None, sound(75 * 61)]))
        self.open_disc()
        self.assertEqual(self.lines()[:2], ["CD AUDIO", "DOSSIER : RACINE DU DISQUE"])
        tracks = [line for line in self.lines() if "Piste" in line]
        self.assertEqual([(t[0], t[2:14], t.split()[-1]) for t in tracks],
                         [(">", "Piste 01.cda", "0:02"), (" ", "Piste 03.cda", "1:01")])    # The data track is left out.
        self.assertIn("A : ECOUTER     Y : COPIER EN WAV     B : RETOUR", self.lines())    # M105: Y copies.
        self.assertEqual((self.lib.xo_disk_audio(), self.lib.xo_disk_source()), (1, 1))
        self.press(DOWN)
        self.assertEqual(self.press(A), TRACK)                      # The caller plays it.
        self.press(B)

    def test_a_data_disc_is_not_an_audio_cd(self):
        self.drive(IsoImage({"A.TXT": b"x"}))
        self.open_disc()
        self.assertEqual(self.lines()[0], "FICHIERS DU DISQUE")
        self.assertEqual(self.lib.xo_disk_audio(), 0)

    def test_a_disc_with_only_data_tracks_and_no_files(self):
        self.drive(AudioDisc([None]))
        self.open_disc()
        self.assertIn("CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660, UDF, HFS)", self.lines())
        self.assertEqual(self.lib.xo_disk_audio(), 0)


if __name__ == "__main__":
    unittest.main()
