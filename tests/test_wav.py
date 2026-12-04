"""WAV sound files: the description at the start of the file and the change
of rate, on Windows x64. Pure calculation: no device, real or simulated.
"""
import ctypes
import math
import os
import random
import struct
import unittest
from native_video import load_renderer

OK, BAD_ARGUMENT, NOT_WAV, UNSUPPORTED, BAD_FILE = range(5)


class Wav(ctypes.Structure):
    _fields_ = [("rate", ctypes.c_uint32), ("channels", ctypes.c_uint32), ("sample_bytes", ctypes.c_uint32),
                ("frame_bytes", ctypes.c_uint32), ("data_offset", ctypes.c_uint32), ("data_bytes", ctypes.c_uint32),
                ("phase", ctypes.c_uint32), ("before", ctypes.c_int32 * 2)]


def chunk(name, body):
    return name + struct.pack("<I", len(body)) + body + (b"\0" if len(body) & 1 else b"")


def wav(data, rate=44100, channels=2, bits=16, kind=1, extra=b"", before=b""):
    block = channels * bits // 8
    fmt = struct.pack("<HHIIHH", kind, channels, rate, rate * block, block, bits) + extra
    body = b"WAVE" + chunk(b"fmt ", fmt) + before + chunk(b"data", data)
    return b"RIFF" + struct.pack("<I", len(body)) + body


def reference(samples, rate):
    """Second implementation: straight lines between frames, positions
    counted in 256ths as the kernel does."""
    out, phase, at, before = [], 48000, 0, 0
    while True:
        while phase >= 48000 and at < len(samples):
            before = samples[at]
            phase -= 48000
            at += 1
        if phase >= 48000 or at >= len(samples):
            return out
        part = phase * 256 // 48000
        delta = (samples[at] - before) * part
        out.append(before + (delta // 256 if delta >= 0 else -((-delta) // 256)))    # Towards zero, as C does.
        phase += rate


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WavTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def open(self, data, size=None, read=8192):
        w = Wav()
        head = data[:read]
        return self.lib.xo_wav_open(head, len(head), len(data) if size is None else size, ctypes.byref(w)), w

    def play(self, w, data, capacity=512, feed=None):
        """All the sound of `data` (frames of the file), as the kernel's loop
        does it: blocks of at most `capacity` frames, input given in pieces."""
        frame = w.frame_bytes
        feed = feed or 256
        left, right = [], []
        for start in range(0, len(data) // frame, feed):
            piece = data[start * frame:(start + feed) * frame]
            frames, taken = len(piece) // frame, 0
            while True:
                out = (ctypes.c_ubyte * (capacity * 4 + 8))()
                for i in range(8):
                    out[capacity * 4 + i] = 0x5a
                used = ctypes.c_uint32(0)
                made = self.lib.xo_wav_convert(ctypes.byref(w), piece[taken * frame:], frames - taken,
                                               ctypes.byref(used), out, capacity)
                self.assertEqual(bytes(out[capacity * 4:]), b"\x5a" * 8)
                self.assertLessEqual(made, capacity)
                taken += used.value
                values = struct.unpack("<%dh" % (made * 2), bytes(out[:made * 4]))
                left += values[0::2]
                right += values[1::2]
                if made < capacity:
                    break
            self.assertEqual(taken, frames)
        return left, right

    # ---- the description
    def test_names(self):
        for name, expected in ((b"SON.WAV", 1), (b"son.wav", 1), (b"Mon morceau.Wav", 1), (b".WAV", 0),
                               (b"WAV", 0), (b"SON.WAVE", 0), (b"SON.MP3", 0), (b"", 0)):
            self.assertEqual(self.lib.xo_wav_is(name), expected, name)
        self.assertEqual(self.lib.xo_wav_is(None), 0)

    def test_usual_file(self):
        data = bytes(range(200))
        code, w = self.open(wav(data))
        self.assertEqual((code, w.rate, w.channels, w.sample_bytes, w.frame_bytes, w.data_offset, w.data_bytes),
                         (OK, 44100, 2, 2, 4, 44, 200))

    def test_every_supported_shape(self):
        for rate in (4000, 8000, 11025, 22050, 32000, 44100, 48000, 88200, 96000, 192000):
            for channels in (1, 2, 6):
                for bits in (8, 16, 24, 32):
                    code, w = self.open(wav(bytes(channels * bits // 8 * 10), rate, channels, bits))
                    self.assertEqual((code, w.rate, w.frame_bytes), (OK, rate, channels * bits // 8))

    def test_other_pieces_are_stepped_over(self):
        note = chunk(b"LIST", b"INFOodd") + chunk(b"fact", bytes(4))
        code, w = self.open(wav(bytes(64), before=note))
        self.assertEqual((code, w.data_offset, w.data_bytes), (OK, 44 + len(note), 64))

    def test_extensible_description(self):
        extra = struct.pack("<HHI", 22, 16, 3) + struct.pack("<H", 1) + bytes(14)
        code, w = self.open(wav(bytes(64), kind=0xfffe, extra=extra))
        self.assertEqual((code, w.data_bytes), (OK, 64))
        extra = struct.pack("<HHI", 22, 16, 3) + struct.pack("<H", 3) + bytes(14)      # Decimal numbers.
        self.assertEqual(self.open(wav(bytes(64), kind=0xfffe, extra=extra))[0], UNSUPPORTED)

    def test_a_recording_cut_short_plays_what_is_there(self):
        data = bytearray(wav(bytes(1000)))
        data[40:44] = struct.pack("<I", 0xffffffff)
        self.assertEqual(self.open(bytes(data))[1].data_bytes, 1000)
        data[40:44] = struct.pack("<I", 0)
        self.assertEqual(self.open(bytes(data))[1].data_bytes, 1000)
        data[40:44] = struct.pack("<I", 5000)
        self.assertEqual(self.open(bytes(data[:543]))[1].data_bytes, 496)       # Whole frames only.

    def test_refusals(self):
        self.assertEqual(self.open(b"RIFF" + bytes(4) + b"AVI " + bytes(100))[0], NOT_WAV)
        self.assertEqual(self.open(b"ID3" + bytes(100))[0], NOT_WAV)
        self.assertEqual(self.open(b"RIFF")[0], NOT_WAV)
        for kind in (2, 3, 6, 7, 0x11, 0x55, 0xfffe):               # ADPCM, float, A-law, mu-law, MP3...
            self.assertEqual(self.open(wav(bytes(64), kind=kind))[0], UNSUPPORTED, kind)
        self.assertEqual(self.open(wav(bytes(64), bits=12))[0], UNSUPPORTED)
        self.assertEqual(self.open(wav(bytes(64), rate=3999))[0], UNSUPPORTED)
        self.assertEqual(self.open(wav(bytes(64), rate=192001))[0], UNSUPPORTED)
        self.assertEqual(self.open(wav(bytes(64), channels=9))[0], UNSUPPORTED)
        self.assertEqual(self.open(wav(b""))[0], BAD_FILE)                       # No sound at all.
        data = bytearray(wav(bytes(64)))
        data[32:34] = struct.pack("<H", 3)                                      # Frame size that does not add up.
        self.assertEqual(self.open(bytes(data))[0], BAD_FILE)
        body = b"WAVE" + chunk(b"data", bytes(64))                              # Sound before its description.
        self.assertEqual(self.open(b"RIFF" + struct.pack("<I", len(body)) + body)[0], BAD_FILE)
        far = wav(bytes(64), before=chunk(b"LIST", bytes(9000)))                # Sound beyond the part read.
        self.assertEqual(self.open(far)[0], UNSUPPORTED)
        w = Wav()
        self.assertEqual(self.lib.xo_wav_open(None, 100, 100, ctypes.byref(w)), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_wav_open(wav(bytes(8)), 52, 52, None), BAD_ARGUMENT)

    def test_damaged_descriptions_never_reach_outside(self):
        rng = random.Random(5)
        base = wav(bytes(300), before=chunk(b"LIST", b"abcdefg"))
        for _ in range(3000):
            bad = bytearray(base)
            for _ in range(rng.randrange(1, 5)):
                bad[rng.randrange(60)] = rng.randrange(256)
            bad = bytes(bad[:rng.randrange(1, len(bad) + 1)])
            size = len(bad) + rng.choice((0, 0, 1000))
            w = Wav()
            code = self.lib.xo_wav_open(bad, len(bad), size, ctypes.byref(w))
            if code == OK:
                self.assertGreater(w.frame_bytes, 0)
                self.assertGreater(w.data_bytes, 0)
                self.assertEqual(w.data_bytes % w.frame_bytes, 0)
                self.assertLessEqual(w.data_offset + w.data_bytes, size)

    # ---- the sound
    def test_change_of_rate_matches_a_second_implementation(self):
        rng = random.Random(7)
        for rate in (8000, 11025, 22050, 44100, 48000, 96000, 192000):
            frames = 3000
            l = [rng.randrange(-32768, 32768) for _ in range(frames)]
            r = [rng.randrange(-32768, 32768) for _ in range(frames)]
            data = b"".join(struct.pack("<hh", a, b) for a, b in zip(l, r))
            for feed, capacity in ((256, 512), (1, 512), (977, 3), (3000, 100000)):
                code, w = self.open(wav(data, rate))
                self.assertEqual(code, OK)
                left, right = self.play(w, data, capacity, feed)
                self.assertEqual(left, reference(l, rate), (rate, feed))
                self.assertEqual(right, reference(r, rate), (rate, feed))
                self.assertAlmostEqual(len(left), frames * 48000 / rate, delta=48000 / rate + 1)

    def test_same_rate_is_an_exact_copy(self):
        values = [0, 1, -1, 32767, -32768, 1234, -4321]
        data = b"".join(struct.pack("<hh", v, -v if v > -32768 else 0) for v in values)
        _, w = self.open(wav(data, 48000))
        left, right = self.play(w, data)
        self.assertEqual(left, values[:-1])                 # One frame late: the last waits for a next one.
        self.assertEqual(right, [-v if v > -32768 else 0 for v in values[:-1]])

    def test_sample_sizes_and_channels(self):
        _, w = self.open(wav(bytes([0, 128, 255, 64] * 2), 48000, 1, 8))
        left, right = self.play(w, bytes([0, 128, 255, 64] * 2))
        self.assertEqual(left[:4], [-32768, 0, 32512, -16384])
        self.assertEqual(right, left)                       # One channel: both sides.
        data = b"".join(struct.pack("<i", v << 8)[:3] for v in (0x1234, -0x1234, 0x7fff, -0x8000, 0))
        _, w = self.open(wav(data, 48000, 1, 24))
        self.assertEqual(self.play(w, data)[0], [0x1234, -0x1234, 0x7fff, -0x8000])
        data = b"".join(struct.pack("<i", v << 16) for v in (0x1234, -0x1234, 0x7fff, -0x8000, 0))
        _, w = self.open(wav(data, 48000, 1, 32))
        self.assertEqual(self.play(w, data)[0], [0x1234, -0x1234, 0x7fff, -0x8000])
        # Six channels: the first two are played.
        data = b"".join(struct.pack("<6h", n, -n, 9, 9, 9, 9) for n in range(100, 110))
        _, w = self.open(wav(data, 48000, 6, 16))
        left, right = self.play(w, data)
        self.assertEqual((left, right), (list(range(100, 109)), [-n for n in range(100, 109)]))

    def test_a_tone_keeps_its_pitch(self):
        rate, seconds = 22050, 1
        samples = [int(20000 * math.sin(2 * math.pi * 440 * n / rate)) for n in range(rate * seconds)]
        data = b"".join(struct.pack("<h", v) for v in samples)
        _, w = self.open(wav(data, rate, 1))
        left, _ = self.play(w, data)
        crossings = sum(1 for a, b in zip(left, left[1:]) if a < 0 <= b)
        self.assertAlmostEqual(crossings, 440, delta=2)
        self.assertGreater(max(left), 19000)

    def test_restart_forgets_the_frame_before(self):
        data = struct.pack("<hh", 30000, 30000) * 20
        _, w = self.open(wav(data, 44100))
        self.play(w, data)
        self.assertEqual(w.before[0], 30000)
        self.lib.xo_wav_restart(ctypes.byref(w))
        self.assertEqual((w.before[0], w.before[1], w.phase), (0, 0, 48000))
        self.lib.xo_wav_restart(None)

    def test_nothing_is_made_from_nothing(self):
        _, w = self.open(wav(bytes(64)))
        out = (ctypes.c_ubyte * 64)()
        used = ctypes.c_uint32(9)
        self.assertEqual(self.lib.xo_wav_convert(ctypes.byref(w), bytes(64), 0, ctypes.byref(used), out, 16), 0)
        self.assertEqual(used.value, 0)
        self.assertEqual(self.lib.xo_wav_convert(ctypes.byref(w), bytes(64), 16, ctypes.byref(used), out, 0), 0)
        self.assertEqual(self.lib.xo_wav_convert(None, bytes(64), 16, ctypes.byref(used), out, 16), 0)
        self.assertEqual(self.lib.xo_wav_convert(ctypes.byref(w), None, 16, ctypes.byref(used), out, 16), 0)
        self.assertEqual(self.lib.xo_wav_convert(ctypes.byref(Wav()), bytes(64), 16, ctypes.byref(used), out, 16), 0)


if __name__ == "__main__":
    unittest.main()
