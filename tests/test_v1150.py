"""V1.15.0 (M146), on Windows x64, the user's "je veux que tu ecrive en lecteur
multimedia mulkti format" and "on commence par tout le format audio" (6
December 2026):

- the programs' version 11 (include/xo_app.h): the document the kernel gave
  the program (doc_name, doc_read) and sound made by the program
  (sound_pcm, sound_waiting), checked in kernel/user.c, carried out in
  kernel/main.c;
- the file browser opens MP3, MP2, MP1, FLAC, OGG and AIFF with LECTEUR.XOA,
  the program at the key's root (kernel/files.c, kernel/menu.c, open_media);
- LECTEUR.XOA itself (apps/lecteur): minimp3, dr_flac and stb_vorbis, WAV and
  AIFF read by hand, compiled for the PC and run against a fake kernel, on
  sounds made by scripts/make_sounds.py (ffmpeg, from synthetic tones) and
  on damaged copies of them.

kernel/main.c's parts are compiled for the PC as they stand (the program's
sound, the document) or checked by their form. Nothing here was heard on a
console.
"""
import array
import ctypes
import math
import os
import random
import re
import struct
import subprocess
import sys
import threading
import unittest
import vob_shim  # noqa: E402
from pathlib import Path
from fat_image import FatImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo, OfProgram, PadState,
                          load_renderer, menu_goto, screen_text, snapshot)
from test_app import (Api, FakeKernel, GRAPHICS, MEMORY, PICTURES, SAVES, SERVICES, SOUND, TASKS, THREE_D)
from usb_sim import OHCI, Simulator, UsbKey

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import app_sources, find_zig  # noqa: E402
from make_sounds import steps, tones  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SOUNDS = ROOT / "tests/sons"
UP, DOWN, LEFT, RIGHT, LB, RB, A, B = 0x0001, 0x0002, 0x0004, 0x0008, 0x0100, 0x0200, 0x1000, 0x2000
TITLE = "Gamme d'essai été"
ENDED = "Terminé · A pour réécouter"           # V1.16.0: the state shown at the end.
GAIN = (0, 655, 1638, 3277, 5243, 7864, 11141, 15073, 19661, 25559, 32768)
HOST = ROOT / "build/host-tests"


NAS_STUB = """/* V1.36.0: the network drive, absent here. */
__attribute__((unused)) static struct { u32 none; } nas;
__attribute__((unused)) static u32 xo_nas_generation(const void *drive) { (void)drive; return 0; }
__attribute__((unused)) static struct xo_fat *nas_volume_get(u32 *problem) { if (problem) *problem = 0; return 0; }
"""


def function(text, head):
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 2]


def zig_cc(source, obj, *extra):
    subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                    "-fno-stack-protector", "-mno-stack-arg-probe", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra",
                    "-Wshadow", "-Werror", "-I", str(ROOT / "include"), *extra, "-c", str(source), "-o", str(obj)],
                   check=True)


def link(dll, objects, exports):
    subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    *("/export:" + e for e in exports), *map(str, objects)], check=True)
    return ctypes.CDLL(str(dll))


_COMPILED = []


def compile_lecteur():
    """apps/lecteur's files, as scripts/build.py builds them (app_sources: its own, the kernel's PNG and JPEG
    decoders, faad2 without its warnings), for the PC. Once a process: Windows keeps a loaded DLL."""
    if _COMPILED:
        return _COMPILED[0]
    HOST.mkdir(parents=True, exist_ok=True)
    objects = []
    for number, (source, extra, own) in enumerate(app_sources(ROOT / "apps/lecteur")):
        obj = HOST / ("lecteur-%03d-%s.obj" % (number, source.stem))
        if own:
            zig_cc(source, obj, "-isystem", str(ROOT / "apps/lecteur/libc"))
        else:
            subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                            "-fno-stack-protector", "-mno-stack-arg-probe", "-nostdinc", "-std=c11", "-O2", "-w",
                            "-I", str(ROOT / "include"), "-isystem", str(ROOT / "apps/lecteur/libc"), *extra,
                            "-c", str(source), "-o", str(obj)], check=True)
        objects.append(obj)
    lib = link(HOST / "lecteur.dll", objects, ["xo_app_test_entry", "lecteur_textes", "lecteur_test_barres"])
    lib.xo_app_test_entry.restype = ctypes.c_uint32
    lib.xo_app_test_entry.argtypes = [ctypes.c_void_p]
    lib.lecteur_textes.restype = ctypes.c_uint32
    lib.lecteur_textes.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    _COMPILED.append(lib)
    return lib


V10 = [("player_pad", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(PadState))),
       ("mouse", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p))]
V11 = [("doc_name", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)),
       ("doc_read", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)),
       ("sound_pcm", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                                      ctypes.c_uint32)),
       ("sound_waiting", ctypes.CFUNCTYPE(ctypes.c_uint32))]
# V1.17.0: the guide's orders and the folder's other sounds.
V12 = [("orders", ctypes.CFUNCTYPE(ctypes.c_uint32)),
       ("doc_next", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_int32, ctypes.c_void_p, ctypes.c_uint32,
                                     ctypes.POINTER(ctypes.c_uint32)))]
BEHIND = 0x80000000
ORDER_PAUSE, ORDER_NEXT, ORDER_PREVIOUS, ORDER_NEW = 1, 2, 3, 4


class Api12(ctypes.Structure):
    """struct xo_api of include/xo_app.h up to version 12, with the PC's pointer size."""
    _fields_ = Api._fields_ + V10 + V11 + V12


Api11 = Api12                           # The player needs version 12 since V1.17.0.


class Kernel(FakeKernel):
    """test_app's fake kernel, with version 12: the document is `data`, called `name` (None: no document);
    the sound goes into a queue of about a third of a second that sleep_ms empties, as the console's.
    V1.17.0: `folder`, the sounds of its folder in the browser's order ((name, data), the document among
    them); `behind` and `order`, what orders() says; the triggers `lt` and `rt` for one look at the pad;
    the pad looked at and the drawing while behind are counted (`behind_looks`)."""
    QUEUE_MS = 340
    program = None                      # V1.16.0: the player compiled for the PC, asked what its screen says.

    def __init__(self, name, data=b"", driver=None, memory=True, fail_at=None, most_polls=4000, width=1280,
                 height=720, folder=None):
        super().__init__(driver=driver or Kernel.until_the_end, width=width, height=height)
        self.name, self.data, self.memory, self.fail_at, self.most_polls = name, data, memory, fail_at, most_polls
        self.folder = list(folder) if folder else ([(name, data)] if name is not None else [])
        self.at = next((i for i, (n, _) in enumerate(self.folder) if n == name), 0)
        self.behind, self.order, self.lt, self.rt, self.behind_looks, self.opened = False, 0, 0, 0, 0, [name]
        self.on_orders = None
        self.pcm, self.rates, self.queue, self.flushes, self.reads, self.given = bytearray(), set(), 0.0, 0, 0, 0
        self.held_memory, self.events, self.blits_seen = [], [], 0
        self.image = bytearray(width * height * 4)          # V1.16.0: what the player gives (gfx_blit).
        self.callbacks = {name: kind(getattr(self, name)) for name, kind in
                          SERVICES + GRAPHICS + SOUND + PICTURES + SAVES + MEMORY + THREE_D + TASKS + V10 + V11 + V12}
        self.api = Api12(version=12, columns=64, rows=23, width=width, height=height, tasks=0, **self.callbacks)

    # ---- the pad: B pressed and let go, once the end is shown (or too long), else nothing
    @staticmethod
    def until_the_end(kernel):
        if (kernel.says(ENDED) or kernel.says("Retour aux fichiers") or kernel.says("RETOUR AUX FICHIERS")
                or kernel.polls > kernel.most_polls):
            return (1, B if kernel.polls % 2 else 0)
        return (1, 0)

    def drawn_texts(self):
        """V1.16.0: the texts the player drew (dessin.c keeps them for the PC), and the kernel's letters."""
        out = ctypes.create_string_buffer(65536)
        n = Kernel.program.lecteur_textes(out, 65536) if Kernel.program else 0
        drawn = [line.split(" ", 2)[2] for line in out.raw[:n].decode("latin-1").splitlines() if line.count(" ") >= 2]
        return drawn + list(self.texts.values())

    def says(self, text): return any(text in t for t in self.drawn_texts())

    def frames(self): return len(self.pcm) // 4

    # ---- version 10, never used by the player
    def player_pad(self, player, state): return 0
    def mouse(self, state): return 0

    def pad(self, state):
        if self.behind: self.behind_looks += 1
        answer = super().pad(state)
        state.contents.lt, state.contents.rt, state.contents.rx, state.contents.ry = self.lt, self.rt, 0, 0
        self.lt = self.rt = 0
        return answer

    def gfx_present(self):
        if self.behind: self.behind_looks += 1
        super().gfx_present()

    # ---- version 12
    def orders(self):
        if self.on_orders: self.on_orders(self)          # What a test does meanwhile (the pad is not looked at behind).
        order, self.order = self.order, 0
        return order | (BEHIND if self.behind else 0)

    def doc_next(self, step, out, capacity, where):
        if self.name is None or self.at + step < 0 or self.at + step >= len(self.folder): return 0
        self.at += step
        self.name, self.data = self.folder[self.at]
        if self.opened[-1] != self.name: self.opened.append(self.name)
        raw = self.name.encode("latin-1")[:capacity - 1] + b"\0"
        ctypes.memmove(out, raw, len(raw))
        where[0], where[1] = self.at + 1, len(self.folder)
        return len(self.data)

    # ---- version 11
    def doc_name(self, out, capacity):
        if self.name is None:
            if capacity: ctypes.memmove(out, b"\0", 1)
            return 0
        raw = self.name.encode("latin-1")[:capacity - 1] + b"\0"
        ctypes.memmove(out, raw, len(raw))
        return len(self.data)

    def doc_read(self, offset, out, size):
        if self.name is None: return 0
        end = offset + size if self.fail_at is None else min(offset + size, self.fail_at)
        chunk = self.data[offset:end]
        ctypes.memmove(out, chunk, len(chunk))
        self.reads += 1
        return len(chunk)

    def sound_pcm(self, samples, frames, rate, channels):
        if frames == 0:
            self.flushes += 1
            return 1
        if frames > 4096 or not 4000 <= rate <= 192000 or channels not in (1, 2):
            self.violations += 1
            return 0
        room = int((self.QUEUE_MS - self.queue) * rate / 1000)
        take = max(0, min(frames, room))
        if take:
            data = ctypes.string_at(samples, take * channels * 2)
            if channels == 1: data = b"".join(data[i:i + 2] * 2 for i in range(0, len(data), 2))
            self.pcm += data
            self.queue += take * 1000 / rate
            self.rates.add(rate)
        return take

    def sound_waiting(self): return int(self.queue)

    def sleep_ms(self, milliseconds):
        self.time += milliseconds
        self.queue = max(0.0, self.queue - milliseconds)

    def memory_take(self, size):
        if not self.memory or size > (32 << 20): return None    # The player then asks for less.
        block = (ctypes.c_char * size)()
        self.held_memory.append(block)
        return ctypes.addressof(block)

    def gfx_blit(self, x, y, w, h, pixels):
        if not self.graphics or not w or not h or x + w > self.width or y + h > self.height:
            self.violations += 1
            return
        self.blits_seen += 1
        data = ctypes.string_at(pixels, w * h * 4)
        for row in range(h):
            at = ((y + row) * self.width + x) * 4
            self.image[at:at + w * 4] = data[row * w * 4:(row + 1) * w * 4]

    def point(self, x, y):
        at = (y * self.width + x) * 4
        return int.from_bytes(self.image[at:at + 4], "little") & 0xffffff

    def gfx_text(self, x, y, scale, rgb, background, text):
        if not self.graphics or x + len(text) * 6 * scale > self.width or y + 9 * scale > self.height:
            self.violations += 1
        self.texts[(x, y)] = text.decode("latin-1")


def left_right(pcm):
    samples = array.array("h")
    samples.frombytes(bytes(pcm))
    return samples[0::2], samples[1::2]


def power(samples, hz, rate):
    """Goertzel: how much of `hz` there is."""
    k = 2 * math.cos(2 * math.pi * hz / rate)
    s1 = s2 = 0.0
    for x in samples:
        s1, s2 = x + k * s1 - s2, s1
    return s1 * s1 + s2 * s2 - k * s1 * s2


def best_lag(heard, source, heard_right, source_right, window=1500, start=4000):
    """Where `source` starts in what was heard: first where each begins to sound (a pure tone looks the
    same a period later), then the best match of both sides within half a period of both tones."""
    def onset(samples): return next(i for i, x in enumerate(samples) if abs(x) > 400)
    rough = onset(heard) - onset(source)
    best, lag = None, rough
    for shift in range(max(0, rough - 60), rough + 61):
        score = sum(map(lambda a, b: a * b, heard[start + shift:start + shift + window], source[start:start + window]))
        score += sum(map(lambda a, b: a * b, heard_right[start + shift:start + shift + window],
                         source_right[start:start + window]))
        if best is None or score > best:
            best, lag = score, shift
    return lag


def snr(heard, source, lag, start=4000, length=40000):
    a, b = heard[start + lag:start + lag + length], source[start:start + length]
    n = min(len(a), len(b))
    signal = sum(x * x for x in b[:n])
    noise = sum((x - y) * (x - y) for x, y in zip(a[:n], b[:n])) or 1
    return 10 * math.log10(signal / noise)


def wav_file(rate, channels, bits, pcm, kind=1, extensible=False, info=None):
    """A WAV as the player must read it: pcm already in the file's bytes."""
    block = channels * bits // 8
    if extensible:
        fmt = struct.pack("<HHIIHHHHI", 0xfffe, channels, rate, rate * block, block, bits, 22, bits, 0)
        fmt += struct.pack("<H", kind) + b"\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71"
    else:
        fmt = struct.pack("<HHIIHH", kind, channels, rate, rate * block, block, bits)
    chunks = b"fmt " + struct.pack("<I", len(fmt)) + fmt
    if info:
        body = b"INFO"
        for key, value in info.items():
            raw = value.encode("utf-8") + b"\0"
            body += key + struct.pack("<I", len(raw)) + raw + (b"\0" if len(raw) % 2 else b"")
        chunks += b"LIST" + struct.pack("<I", len(body)) + body
    chunks += b"data" + struct.pack("<I", len(pcm)) + pcm
    return b"RIFF" + struct.pack("<I", 4 + len(chunks)) + b"WAVE" + chunks


def extended(rate):
    exponent = rate.bit_length() - 1
    return struct.pack(">HQ", 16383 + exponent, rate << (63 - exponent))


def aiff_file(rate, channels, bits, pcm_be, kind=None, name=None):
    frames = len(pcm_be) // (channels * bits // 8)
    common = struct.pack(">hIh", channels, frames, bits) + extended(rate)
    if kind: common += kind + b"\x00\x00"
    chunks = b"COMM" + struct.pack(">I", len(common)) + common
    if name:
        raw = name.encode("latin-1")
        chunks += b"NAME" + struct.pack(">I", len(raw)) + raw + (b"\0" if len(raw) % 2 else b"")
    chunks += b"SSND" + struct.pack(">III", 8 + len(pcm_be), 0, 0) + pcm_be
    return b"FORM" + struct.pack(">I", 4 + len(chunks)) + (b"AIFC" if kind else b"AIFF") + chunks


def stereo_of(pcm, channels):
    """What the player must make of WAV's and FLAC's channels: left, right, half the centre."""
    s = array.array("h")
    s.frombytes(pcm)
    out = array.array("h")
    for i in range(0, len(s), channels):
        l, r = s[i], s[i + (1 if channels > 1 else 0)]
        if channels == 3 or channels >= 5:
            c = int(s[i + 2] / 2)
            l, r = max(-32768, min(32767, l + c)), max(-32768, min(32767, r + c))
        out.extend((l, r))
    return out.tobytes()


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PlayerBase(unittest.TestCase):
    """LECTEUR.XOA compiled for the PC: its own logic and its decoders, not its PowerPC code (the ways
    to play it, shared with tests/test_v1160.py)."""

    @classmethod
    def setUpClass(cls):
        cls.lib = compile_lecteur()
        Kernel.program = cls.lib

    def play(self, kernel, timeout=120):
        box = {}
        worker = threading.Thread(target=lambda: box.setdefault("result",
                                                                self.lib.xo_app_test_entry(ctypes.byref(kernel.api))),
                                  daemon=True)
        # Built without the PC's stack probes (as the console has none), the program's large frames (minimp3's
        # is 16 KiB) would step over Windows's guard page: its thread gets all of its stack at once.
        before = threading.stack_size(16 << 20)
        try:
            worker.start()
        finally:
            threading.stack_size(before)
        worker.join(timeout)
        self.assertFalse(worker.is_alive(), "the player never ended")
        self.assertEqual(box["result"], 0)
        self.assertEqual(kernel.violations, 0)
        return kernel

    def sound(self, name, **options):
        return self.play(Kernel(name, (SOUNDS / name).read_bytes(), **options))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PlayerTests(PlayerBase):
    """The formats of V1.15.0, the buttons, what it says, damaged files."""

    # ---- lossless: the very samples
    def test_wav_and_aiff_of_every_kind(self):
        source = tones(44100, 0.5, 2)
        mono8 = bytes((s >> 8) + 128 & 0xff for s in array.array("h", tones(22050, 0.3, 1)))
        cases = {
            "STEREO.WAV": (wav_file(44100, 2, 16, source), source),
            "HUIT.WAV": (wav_file(22050, 1, 8, mono8), b"".join(struct.pack("<hh", (b - 128) * 256, (b - 128) * 256)
                                                                 for b in mono8)),
            "VINGT4.WAV": (wav_file(44100, 2, 24, b"".join(b"\x5a" + source[i:i + 2]
                                                           for i in range(0, len(source), 2)), extensible=True), source),
            "AIFF.AIF": (aiff_file(44100, 2, 16, b"".join(source[i + 1:i + 2] + source[i:i + 1]
                                                          for i in range(0, len(source), 2)), name="Nom"), source),
            "SOWT.AIFC": (aiff_file(44100, 2, 16, source, kind=b"sowt"), source),
        }
        six = tones(48000, 0.2, 6)
        cases["SIX.WAV"] = (wav_file(48000, 6, 16, six), stereo_of(six, 6))
        for name, (data, expected) in cases.items():
            with self.subTest(name):
                kernel = self.play(Kernel(name, data))
                self.assertEqual(bytes(kernel.pcm), expected)
                self.assertTrue(kernel.says(ENDED))
                self.assertGreaterEqual(kernel.flushes, 1)

    def test_floating_wav_and_its_tags(self):
        values = [0.0, 0.5, -0.5, 1.0, -1.0, 2.0, -2.0, float("nan")] * 600
        data = wav_file(8000, 1, 32, struct.pack("<%df" % len(values), *values), kind=3,
                        info={b"INAM": TITLE, b"IART": "Quelqu'un"})
        kernel = self.play(Kernel("FLOTTANT.WAV", data))
        expected = [0, 16383, -16383, 32767, -32767, 32767, -32768, 0] * 600
        self.assertEqual(list(left_right(kernel.pcm)[0]), expected)
        self.assertTrue(kernel.says(TITLE) and kernel.says("Quelqu'un"))
        self.assertTrue(kernel.says("WAV · 8 kHz · 32 bits flottants · mono"))

    def test_flac_is_exact_and_tagged(self):
        kernel = self.sound("ESSAI.FLAC")
        self.assertEqual(bytes(kernel.pcm), tones(44100, 2.0, 2))
        for text in (TITLE, "XenonOS", "Essais", "FLAC · 44,1 kHz · 16 bits · stéréo", "0:02"):
            self.assertTrue(kernel.says(text), text)
        self.assertEqual(kernel.rates, {44100})

    def test_flac_with_six_channels(self):
        kernel = self.sound("ESSAI6.FLAC")
        self.assertEqual(bytes(kernel.pcm), stereo_of(tones(48000, 1.0, 6), 6))
        self.assertTrue(kernel.says("FLAC · 48 kHz · 16 bits · 6 canaux"))

    # ---- lossy: the same tones, on the right side
    def lossy(self, name, format_line, tagged=True, least_snr=18.0):
        kernel = self.sound(name)
        left, right = left_right(kernel.pcm)
        src_left, src_right = left_right(tones(44100, 2.0, 2))
        lag = best_lag(left, src_left, right, src_right)
        self.assertGreater(snr(left, src_left, lag), least_snr, name)
        self.assertGreater(snr(right, src_right, lag), least_snr, name)
        middle = left[20000:24000], right[20000:24000]
        self.assertGreater(power(middle[0], 440, 44100), 50 * power(middle[0], 660, 44100))
        self.assertGreater(power(middle[1], 660, 44100), 50 * power(middle[1], 440, 44100))
        self.assertTrue(kernel.says(format_line), format_line)
        self.assertTrue(kernel.says("0:02"))
        if tagged:
            for text in (TITLE, "XenonOS", "Essais"):
                self.assertTrue(kernel.says(text), (name, text))
        self.assertTrue(kernel.says(ENDED))
        return kernel, lag

    def test_mp3_at_a_constant_rate(self):
        self.lossy("ESSAI.MP3", "MP3 · 44,1 kHz · stéréo · 128 kbit/s")

    def test_mp3_at_a_variable_rate(self):
        self.lossy("ESSAI-VBR.MP3", "MP3 · 44,1 kHz · stéréo · débit variable")

    def test_mp2(self):
        self.lossy("ESSAI.MP2", "MP2 · 44,1 kHz · stéréo · 192 kbit/s", tagged=False)

    def test_ogg_vorbis(self):
        self.lossy("ESSAI.OGG", "Ogg Vorbis · 44,1 kHz · stéréo")

    # ---- the buttons
    def test_ten_seconds_further(self):
        """LONG.*: second k holds 300 + 50 k Hz. RB once 1.5 s were given: what follows is near 11 s."""
        for name, exact in (("LONG.FLAC", True), ("LONG.MP3", False), ("LONG.OGG", True)):
            def driver(kernel):
                if not hasattr(kernel, "mark") and kernel.frames() >= 33075:
                    kernel.mark = kernel.frames()
                    kernel.heard = kernel.mark - int(kernel.queue * 22.05)
                    return (1, RB)
                return Kernel.until_the_end(kernel)
            with self.subTest(name):
                kernel = self.sound(name, driver=driver)
                after = left_right(kernel.pcm)[0][kernel.mark:]
                self.assertTrue(kernel.says("0:12"))
                window = after[2205:2205 + 4410]
                found = max(range(12), key=lambda k: power(window, 300 + 50 * k, 22050))
                expected = (kernel.heard + 10 * 22050) // 22050
                if exact:
                    self.assertEqual(found, expected)
                else:
                    self.assertIn(found, (expected - 1, expected, expected + 1))
                self.assertLess(len(after), 2 * 22050)                  # Only the end was left.

    def test_back_ten_seconds_and_a_minute(self):
        source = steps(22050, 12)
        data = wav_file(22050, 1, 16, source)

        def driver(kernel):
            step = getattr(kernel, "step", 0)
            if step == 0 and kernel.frames() >= 22050 * 3:
                kernel.step, kernel.mark = 1, kernel.frames()
                kernel.rt = 255                         # A minute (V1.17.0: RT): past the end, the end.
                return (1, 0)
            return Kernel.until_the_end(kernel) if step else (1, 0)
        kernel = self.play(Kernel("ESCALIER.WAV", data, driver=driver))
        self.assertLess(kernel.frames() - kernel.mark, 22050 // 2)

    def test_pause_volume_and_again(self):
        source = tones(44100, 1.0, 2)

        def driver(kernel):
            stage = getattr(kernel, "stage", 0)
            if stage == 0 and kernel.frames() >= 4410:
                kernel.stage, kernel.paused_at = 1, kernel.frames()
                return (1, A)
            if stage == 1:
                kernel.stage, kernel.pause_polls = 2, kernel.polls
                return (1, 0)
            if stage == 2 and kernel.polls - kernel.pause_polls > 50:
                self.assertEqual(kernel.frames(), kernel.paused_at)       # Nothing given meanwhile.
                kernel.stage = 3
                return (1, A)
            if stage in (3, 5, 7, 9, 11, 13):
                kernel.stage += 1
                return (1, 0)
            if stage in (4, 6, 8, 10, 12):                               # Five presses down: volume 5.
                kernel.stage += 1
                kernel.softer_from = kernel.frames()
                return (1, DOWN)
            if stage == 14 and kernel.says(ENDED):
                kernel.stage, kernel.first = 15, kernel.frames()
                return (1, A)                                           # Again, from the start.
            if stage == 15:
                kernel.stage = 16
                return (1, 0)
            if stage == 16 and kernel.says(ENDED): return (1, B)
            return (1, B) if kernel.polls > 6000 else (1, 0)
        kernel = self.play(Kernel("PAUSE.WAV", wav_file(44100, 2, 16, source), driver=driver))
        self.assertEqual(kernel.stage, 16)
        whole = array.array("h", source)
        heard = array.array("h")
        heard.frombytes(bytes(kernel.pcm))
        self.assertEqual(heard[:kernel.paused_at * 2], whole[:kernel.paused_at * 2])
        softer = [int(s * GAIN[5] / 32768) for s in whole]
        self.assertEqual(heard[kernel.first * 2:], array.array("h", softer))   # Again, still at 5.
        self.assertTrue(kernel.says("Volume"))

    # ---- what it says when it cannot play
    def test_what_it_says(self):
        ogg = (SOUNDS / "ESSAI.OGG").read_bytes()
        opus = ogg[:28] + b"OpusHead" + ogg[36:]
        cases = [
            (None, b"", True, "Aucun son à lire"),
            ("RIEN.MP3", b"Ceci n'est pas un son, seulement des lettres. " * 300, True, "Ce n'est pas un son MPEG lisible"),
            ("OPUS.OGG", opus, True, "Son Opus : pas encore lu"),
            ("ADPCM.WAV", wav_file(8000, 1, 4, b"\0" * 400, kind=2), True, "WAV compressé : pas lu"),
            ("COURT.FLAC", b"fLaC", True, "Fichier trop court"),
            ("ESSAI.FLAC", (SOUNDS / "ESSAI.FLAC").read_bytes(), False, "PAS ASSEZ DE MEMOIRE LIBRE"),
        ]
        for name, data, memory, said in cases:
            with self.subTest(name):
                kernel = self.play(Kernel(name, data, memory=memory))
                self.assertTrue(kernel.says(said), (name, sorted(kernel.texts.values())))
                self.assertTrue(kernel.says("Retour aux fichiers") or kernel.says("RETOUR AUX FICHIERS"))
                self.assertEqual(kernel.pcm, b"")

    def test_a_file_that_can_no_longer_be_read(self):
        for name in ("ESSAI.FLAC", "ESSAI.MP3", "ESSAI.OGG"):
            with self.subTest(name):
                data = (SOUNDS / name).read_bytes()
                kernel = self.play(Kernel(name, data, fail_at=len(data) // 2))
                self.assertTrue(kernel.says(ENDED))
                self.assertLess(kernel.frames(), 44100 * 2)

    def test_at_1080_lines(self):
        kernel = self.play(Kernel("ESSAI.OGG", (SOUNDS / "ESSAI.OGG").read_bytes(), width=1920, height=1080))
        self.assertTrue(kernel.says(TITLE))

    # ---- damaged files: it ends, and draws only inside the image
    def test_damaged_files(self):
        sources = {name: (SOUNDS / name).read_bytes() for name in
                   ("ESSAI.FLAC", "ESSAI.MP3", "ESSAI-VBR.MP3", "ESSAI.MP2", "ESSAI.OGG", "ESSAI6.FLAC")}
        sources["STEREO.WAV"] = wav_file(44100, 2, 16, tones(44100, 0.3, 2))
        sources["AIFF.AIF"] = aiff_file(44100, 2, 16, tones(44100, 0.3, 2))
        chance = random.Random(1150)
        for name, data in sources.items():
            variants = [data[:n] for n in (12, 40, 300, 5000, len(data) // 2, len(data) - 1)]
            for count in range(12):
                damaged = bytearray(data)
                for _ in range(chance.randint(1, 40)):
                    at = chance.randrange(min(len(data), 8192) if count % 2 else len(data))
                    damaged[at] = chance.randrange(256)
                variants.append(bytes(damaged))
            for number, variant in enumerate(variants):
                with self.subTest(name=name, variant=number):
                    self.play(Kernel(name, variant, most_polls=1500), timeout=60)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class KernelSoundTests(unittest.TestCase):
    """main.c's sound for programs, compiled as it stands with kernel/wav.c, against a driver that keeps
    what it is given."""

    HARNESS = r"""
#include "xenonos.h"
#include "wav.h"
#include "sound.h"
#include "xo_app.h"
#define EXPORT __declspec(dllexport)
static u32 room, count, unplayed_bytes;
static u8 queued[96][XO_SOUND_GRANULE];
u32 xo_sound_room(void) { return room; }
u32 xo_sound_pcm(const u8 *block) {
    if (!room || count >= 96u) return 1;
    for (u32 i = 0; i < XO_SOUND_GRANULE; ++i) queued[count][i] = block[i];
    ++count;
    --room;
    return 0;
}
u32 xo_sound_unplayed(void) { return unplayed_bytes; }
%s
EXPORT u32 test_pcm(const short *s, u32 frames, u32 rate, u32 channels) { return api_sound_pcm(s, frames, rate, channels); }
EXPORT u32 test_waiting(void) { return api_sound_waiting(); }
EXPORT void test_reset(void) { pcm_reset(); count = 0; }
EXPORT void test_room(u32 blocks, u32 bytes) { room = blocks; unplayed_bytes = bytes; }
EXPORT u32 test_count(void) { return count; }
EXPORT const u8 *test_block(u32 i) { return queued[i]; }
EXPORT u32 test_filled(void) { return pcm.filled; }
EXPORT u32 test_convert(const u8 *in, u32 frames, u32 rate, u32 channels, u8 *out, u32 capacity) {
    struct xo_wav w;
    u32 used = 0;
    w.rate = rate;
    w.channels = channels;
    w.sample_bytes = 2;
    w.frame_bytes = 2u * channels;
    xo_wav_restart(&w);
    return xo_wav_convert(&w, in, frames, &used, out, capacity);
}
"""

    @classmethod
    def setUpClass(cls):
        part = MAIN[MAIN.index("/* V1.15.0: sound made by a program (version 11)"):]
        part = part[:part.index("static u32 api_sound_waiting(void) {")] + function(part, "static u32 api_sound_waiting(void) {")
        HOST.mkdir(parents=True, exist_ok=True)
        source = HOST / "v1150_sound.c"
        source.write_text(cls.HARNESS % part, encoding="utf-8")
        zig_cc(source, HOST / "v1150_sound.obj")
        zig_cc(ROOT / "kernel/wav.c", HOST / "v1150_wav.obj")
        cls.lib = link(HOST / "v1150_sound.dll", [HOST / "v1150_sound.obj", HOST / "v1150_wav.obj"],
                       ["test_pcm", "test_waiting", "test_reset", "test_room", "test_count", "test_block",
                        "test_filled", "test_convert"])
        cls.lib.test_block.restype = ctypes.c_void_p
        for name in ("test_pcm", "test_waiting", "test_count", "test_filled", "test_convert"):
            getattr(cls.lib, name).restype = ctypes.c_uint32

    def setUp(self):
        self.lib.test_reset()
        self.lib.test_room(96, 0)

    def given(self, samples, rate, channels, piece=1000):
        data = (ctypes.c_short * len(samples))(*samples)
        frames, at = len(samples) // channels, 0
        while at < frames:
            n = min(piece, frames - at)
            taken = self.lib.test_pcm(ctypes.byref(data, at * channels * 2), n, rate, channels)
            self.assertGreater(taken, 0)
            at += taken
        return frames

    def queued(self):
        return b"".join(ctypes.string_at(self.lib.test_block(i), 2048) for i in range(self.lib.test_count()))

    def straight(self, samples, rate, channels):
        raw = struct.pack("<%dh" % len(samples), *samples)
        out = ctypes.create_string_buffer(4 * 200000)
        made = self.lib.test_convert(raw, len(samples) // channels, rate, channels, out, 200000)
        return out.raw[:made * 4]

    def test_the_same_as_the_wav_players_conversion(self):
        chance = random.Random(11)
        for rate, channels in ((44100, 2), (22050, 1), (48000, 2), (96000, 2), (8000, 1), (192000, 2), (4000, 1)):
            with self.subTest(rate=rate, channels=channels):
                self.lib.test_reset()
                self.lib.test_room(96, 0)
                samples = [chance.randrange(-32768, 32768) for _ in range(channels * rate // 5)]
                self.given(samples, rate, channels, piece=chance.choice((1, 333, 512, 4096)))
                whole = self.straight(samples, rate, channels)
                self.assertEqual(self.lib.test_pcm(None, 0, 0, 0), 1)                 # The end: the last piece.
                self.assertEqual(self.lib.test_filled(), 0)
                heard = self.queued()
                self.assertEqual(heard[:len(whole)], whole)
                self.assertEqual(heard[len(whole):], bytes(len(heard) - len(whole)))   # Then silence.
                self.assertLess(len(heard) - len(whole), 2048)

    def test_refused_and_full(self):
        data = (ctypes.c_short * 8192)()
        for frames, rate, channels in ((4097, 44100, 2), (10, 3999, 2), (10, 192001, 2), (10, 44100, 0),
                                       (10, 44100, 3)):
            self.assertEqual(self.lib.test_pcm(data, frames, rate, channels), 0, (frames, rate, channels))
        self.assertEqual(self.lib.test_pcm(None, 10, 44100, 2), 0)
        self.assertEqual(self.lib.test_count(), 0)
        self.lib.test_room(2, 0)
        taken = self.lib.test_pcm(data, 4096, 48000, 2)           # Two blocks and one waiting: 1536 frames.
        self.assertEqual((taken, self.lib.test_count(), self.lib.test_filled()), (1536, 2, 512))
        self.assertEqual(self.lib.test_pcm(data, 4096, 48000, 2), 0)
        self.assertEqual(self.lib.test_pcm(None, 0, 48000, 2), 0)  # The end waits for room too.
        self.lib.test_room(1, 6000)
        self.assertEqual(self.lib.test_waiting(), (6000 // 4 + 512) // 48)
        self.assertEqual(self.lib.test_pcm(None, 0, 48000, 2), 1)
        self.assertEqual((self.lib.test_count(), self.lib.test_filled()), (3, 0))

    def test_a_new_rate_starts_again(self):
        self.given([1000] * 2000, 44100, 2)
        before = self.lib.test_count()
        self.given([-1000] * 2000, 22050, 1)
        self.assertGreater(self.lib.test_count(), before)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class KernelDocumentTests(unittest.TestCase):
    """main.c's document, compiled as it stands, against a volume that says what it is asked."""

    HARNESS = r"""
#include "xenonos.h"
#include "fat.h"
#include "disk.h"
#define EXPORT __declspec(dllexport)
static u32 source, generation, mount_count, mounted = 1, reads, last_cluster, last_size;
static struct xo_fat volume;
static u8 content[1000];
u32 xo_disk_source(void) { return source; }
u32 xo_usb_storage_generation(void) { return generation; }
u32 xo_disk_mounts(void) { return mount_count; }
#define DOCUMENT_TRACK 9u                       /* V1.79.0: a track of an audio disc (never one here). */
#define DOCUMENT_DISC 10u                       /* V1.82.0: a PlayStation disc in the drive (never one here). */
static u32 disc_piece(u32 o, u8 *out, u32 b) { (void)o; (void)out; (void)b; return 1; }
static u32 track_piece(u32 o, u8 *out, u32 b) { (void)o; (void)out; (void)b; return 1; }       /* V1.80.0. */
struct xo_fat *xo_disk_current(u32 *problem) { *problem = 0; return mounted ? &volume : 0; }
/* V1.17.1: the key as itself, and the hard disk mounted apart; which one was read. */
static struct xo_fat key_volume, hard_volume;
static u32 key_here = 1, hard_here = 1, read_from;
struct xo_fat *xo_disk_volume(u32 *problem) { if (problem) *problem = 0; return key_here ? &key_volume : 0; }
struct xo_fat *xo_disk_hard_document(u32 *problem) { if (problem) *problem = 0; return hard_here ? &hard_volume : 0; }
u32 xo_fat_read(struct xo_fat *fs, u32 cluster, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    read_from = fs == &key_volume ? 1u : fs == &volume ? 2u : fs == &hard_volume ? 3u : 9u;
    ++reads;
    last_cluster = cluster;
    last_size = size;
    for (u32 i = 0; i < bytes; ++i) out[i] = content[offset + i];
    *done = bytes;
    return 0;
}
static u32 serving;
%s
%s
EXPORT void test_world(u32 s, u32 g, u32 m, u32 here) { source = s; generation = g; mount_count = m; mounted = here; }
EXPORT void test_give(u32 program, u32 s, u32 g, u32 m, u32 cluster, u32 size, const char *name) {
    document.given = 1;
    document.program = program;
    document.source = s;
    document.generation = g;
    document.mounts = m;
    document.cluster = cluster;
    document.size = size;
    u32 n = 0;
    for (; name[n] && n + 1u < XO_FAT_NAME_BYTES; ++n) document.name[n] = name[n];
    document.name[n] = 0;
    for (u32 i = 0; i < 1000u; ++i) content[i] = (u8)(i * 7u);
}
EXPORT void test_take_back(void) { document.given = 0; }
EXPORT void test_serving(u32 program) { serving = program; }
EXPORT u32 test_name(char *out, u32 capacity) { return api_doc_name(out, capacity); }
EXPORT u32 test_read(u32 offset, void *out, u32 bytes) { return api_doc_read(offset, out, bytes); }
EXPORT u32 test_reads(void) { return reads; }
EXPORT u32 test_last(void) { return last_cluster * 10000u + last_size; }
EXPORT void test_places(u32 key, u32 hard) { key_here = key; hard_here = hard; }
EXPORT u32 test_from(void) { return read_from; }
"""

    @classmethod
    def setUpClass(cls):
        record = MAIN[MAIN.index("static struct {\n    u32 given, program;"):]
        record = record[:record.index("} document;") + len("} document;")]
        record = vob_shim.TEXT + record                  # V1.40.0: a DVD's film.
        part = NAS_STUB + MAIN[MAIN.index("/* V1.15.0: the document (version 11)."):MAIN.index("/* V1.15.0: sound made by a program")]
        HOST.mkdir(parents=True, exist_ok=True)
        source = HOST / "v1150_document.c"
        source.write_text(cls.HARNESS % (record, part), encoding="utf-8")
        zig_cc(source, HOST / "v1150_document.obj")
        cls.lib = link(HOST / "v1150_document.dll", [HOST / "v1150_document.obj"],
                       ["test_world", "test_give", "test_take_back", "test_serving", "test_name", "test_read",
                        "test_reads", "test_last", "test_places", "test_from"])
        for name in ("test_name", "test_read", "test_reads", "test_last", "test_from"):
            getattr(cls.lib, name).restype = ctypes.c_uint32

    def test_only_its_program_reads_it_where_it_was(self):
        """V1.17.1 (seen on the console: the music stopped when the browser went to the hard disk): the key
        is read as itself whatever the browser shows, the hard disk through a mount of its own, a disc only
        while the browser shows the mount it was opened on."""
        KEY, DISC, HARD = 0, 1, 2
        THE_KEY, THE_BROWSERS, THE_HARD_DISKS = 1, 2, 3
        lib = self.lib
        lib.test_places(1, 1)
        lib.test_give(1, KEY, 5, 0, 42, 900, b"Chanson \xe9t\xe9.mp3")
        lib.test_world(KEY, 5, 3, 1)
        lib.test_serving(1)
        name = ctypes.create_string_buffer(64)
        self.assertEqual(lib.test_name(name, 64), 900)
        self.assertEqual(name.value, b"Chanson \xe9t\xe9.mp3")
        self.assertEqual(lib.test_name(name, 5), 900)                  # Cut, with its zero.
        self.assertEqual(name.raw[:5], b"Chan\0")
        out = ctypes.create_string_buffer(1000)
        self.assertEqual(lib.test_read(100, out, 50), 50)
        self.assertEqual(out.raw[:50], bytes((i * 7) & 0xff for i in range(100, 150)))
        self.assertEqual(lib.test_last(), 42 * 10000 + 900)
        self.assertEqual(lib.test_from(), THE_KEY)
        self.assertEqual(lib.test_read(880, out, 50), 20)              # Not past its end,
        self.assertEqual(lib.test_read(900, out, 1), 0)
        self.assertEqual(lib.test_read(0, None, 1), 0)
        reads = lib.test_reads()
        lib.test_serving(0)                                             # nor for another program,
        self.assertEqual((lib.test_name(name, 64), name.value), (0, b""))
        self.assertEqual(lib.test_read(0, out, 10), 0)
        lib.test_serving(1)
        lib.test_world(KEY, 6, 3, 1)                                    # nor once the key came back,
        self.assertEqual(lib.test_read(0, out, 10), 0)
        lib.test_world(KEY, 5, 3, 1)
        lib.test_places(0, 1)                                           # nor without it.
        self.assertEqual(lib.test_read(0, out, 10), 0)
        self.assertEqual(lib.test_reads(), reads)
        lib.test_places(1, 1)
        for browser in (DISC, HARD):                                    # The browser elsewhere: the key itself.
            lib.test_world(browser, 5, 4, 1)
            self.assertEqual((lib.test_read(0, out, 10), lib.test_from()), (10, THE_KEY))
        lib.test_give(1, DISC, 5, 7, 42, 900, b"PISTE.FLAC")
        lib.test_world(DISC, 9, 7, 1)
        self.assertEqual((lib.test_read(0, out, 10), lib.test_from()), (10, THE_BROWSERS))   # A disc: the same mount,
        lib.test_world(DISC, 9, 8, 1)
        self.assertEqual(lib.test_read(0, out, 10), 0)                  # not after another,
        lib.test_world(DISC, 9, 7, 0)
        self.assertEqual(lib.test_read(0, out, 10), 0)                  # nor changed (nothing mounted),
        for browser in (KEY, HARD):
            lib.test_world(browser, 9, 7, 1)
            self.assertEqual(lib.test_read(0, out, 10), 0)              # nor the browser elsewhere.
        lib.test_give(1, HARD, 5, 2, 42, 900, b"X.OGG")
        for browser, mounts in ((HARD, 2), (HARD, 3), (KEY, 3), (DISC, 4)):    # The hard disk: its own mount.
            lib.test_world(browser, 5, mounts, 1)
            self.assertEqual((lib.test_read(0, out, 10), lib.test_from()), (10, THE_HARD_DISKS))
        lib.test_places(1, 0)
        self.assertEqual(lib.test_read(0, out, 10), 0)                  # Not mounted: nothing.
        lib.test_places(1, 1)
        lib.test_take_back()
        self.assertEqual(lib.test_read(0, out, 10), 0)
        self.assertEqual(lib.test_name(name, 64), 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RequestTests(unittest.TestCase):
    """Version 11's four requests, as kernel/user.c checks them."""

    SHIFT, BASE, END = 0x30000000, 0x00400000, 0x00800000

    def setUp(self):
        self.lib = OfProgram(load_renderer(), 0)
        for program in (0, 1): load_renderer().xo_user_reset(program)
        self.lib.xo_user_reset()
        self.assertEqual(self.lib.xo_vm_user_map(self.SHIFT + self.BASE, self.BASE, self.END - self.BASE, 0x190), 0)
        self.addCleanup(self.lib.xo_user_reset)

    def check(self, number, *given):
        request = (ctypes.c_uint32 * 7)(number, *(list(given) + [0] * (6 - len(given))))
        values = (ctypes.c_uint32 * 6)()
        return list(values) if self.lib.xo_user_check(request, values) else None

    def test_the_four_requests(self):
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        names = re.findall(r"XO_REQUEST_\w+", header[header.index("XO_REQUEST_TASKS"):].split("};")[0])
        number = {name: 65 + names.index("XO_REQUEST_" + name) for name in ("DOC_NAME", "DOC_READ", "SOUND_PCM",
                                                                              "SOUND_WAITING")}
        self.assertEqual(list(number.values()), [72, 73, 74, 75])
        low, top = self.SHIFT + self.BASE, self.SHIFT + self.END
        self.assertEqual(self.check(number["DOC_NAME"], low + 8, 256)[:2], [self.BASE + 8, 256])
        self.assertIsNone(self.check(number["DOC_NAME"], low + 8, 4097))
        self.assertIsNone(self.check(number["DOC_NAME"], low + 8, 0))
        self.assertIsNone(self.check(number["DOC_NAME"], top - 100, 256))
        self.assertEqual(self.check(number["DOC_READ"], 123456, low + 3, 5000)[:3], [123456, self.BASE + 3, 5000])
        for address, size in ((top - 10, 11), (0, 10), (self.BASE, 10), (low, 0)):
            self.assertIsNone(self.check(number["DOC_READ"], 0, address, size), (hex(address), size))
        pcm = number["SOUND_PCM"]
        self.assertEqual(self.check(pcm, low + 0x100, 4096, 44100, 2)[:4], [self.BASE + 0x100, 4096, 44100, 2])
        self.assertEqual(self.check(pcm, low + 0x100, 4096, 22050, 1)[0], self.BASE + 0x100)
        self.assertIsNotNone(self.check(pcm, 0, 0, 0, 0))                       # The end: nothing read.
        for bad in ((low + 1, 10, 44100, 2), (low, 4097, 44100, 2), (low, 10, 3999, 2), (low, 10, 192001, 2),
                    (low, 10, 44100, 3), (low, 10, 44100, 0), (top - 16, 10, 44100, 2), (self.BASE, 10, 44100, 2)):
            self.assertIsNone(self.check(pcm, *bad), bad)
        self.assertIsNotNone(self.check(number["SOUND_WAITING"]))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class BrowserTests(unittest.TestCase):
    """The file browser: the sounds LECTEUR.XOA reads are handed to the kernel to open with it."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        header = (ROOT / "include/menu.h").read_text(encoding="utf-8")
        actions = re.findall(r"XO_ACTION_\w+", header[header.index("enum { XO_ACTION_NONE"):].split("};")[0])
        cls.MEDIA, cls.SOUND_FILE = actions.index("XO_ACTION_MEDIA"), actions.index("XO_ACTION_SOUND_FILE")

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.names = ["CHANSON.MP3", "MORCEAU.FLAC", "PISTE.OGG", "VIEUX.MP2", "MAC.AIFF", "MAC2.AIF", "SON.OGA",
                      "GAMME.WAV", "AUTRE.AAC", "TELE.M4A"]
        self.key = UsbKey(FatImage({name: b"x" * 64 for name in self.names}))
        self.sim.devices[OHCI[1]].plug(1, self.key)
        self.lib.xo_usb_start()
        self.lib.xo_usb_poll()
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, c)))
        menu_goto(self.press, self.lines, "FICHIERS DE LA CLE USB")
        self.press(A)

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def test_which_files_go_to_the_player(self):
        listed = self.lines()
        expected = {"CHANSON.MP3": self.MEDIA, "MORCEAU.FLAC": self.MEDIA, "PISTE.OGG": self.MEDIA,
                    "VIEUX.MP2": self.MEDIA, "MAC.AIFF": self.MEDIA, "MAC2.AIF": self.MEDIA, "SON.OGA": self.MEDIA,
                    "GAMME.WAV": self.MEDIA, "AUTRE.AAC": self.MEDIA, "TELE.M4A": self.MEDIA}  # V1.17.0: WAV too.
        for name, action in expected.items():
            with self.subTest(name):
                for _ in range(len(self.names) + 2): self.press(UP)           # The top of the list.
                rows = [line for line in self.lines() if any(n in line for n in self.names)]
                row = next(i for i, line in enumerate(rows) if name in line)
                for _ in range(row): self.press(DOWN)
                self.assertEqual(self.press(A), action, (name, listed))
                if action == self.MEDIA:
                    selected = ctypes.cast(self.lib.xo_files_selected(), ctypes.POINTER(FatEntry)).contents
                    self.assertEqual(selected.name, name.encode())
                    self.lib.xo_files_after_picture(13)                    # LECTEUR.XOA is not on this key.
                    self.assertIn("CE SON SE LIT AVEC PULSAR.XOA,", self.lines())
                    self.assertIn("A COPIER DANS LE DOSSIER APP DE LA CLE USB.", self.lines())
                    self.press(B)
                elif action == self.SOUND_FILE:
                    self.lib.xo_files_after_picture(0)                     # As the kernel's player ends.
                else:
                    self.assertIn("B : RETOUR", " ".join(self.lines()))
                    self.press(B)
                self.assertTrue(any(name in line for line in self.lines()), self.lines())


class FormTests(unittest.TestCase):
    def test_the_programs_version_11(self):
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        self.assertGreaterEqual(int(re.search(r"#define XO_API_VERSION (\d+)u", header).group(1)), 11)
        self.assertTrue(header.index("u32 (*mouse)(struct xo_app_mouse *state);") < header.index("u32 (*doc_name)(")
                        < header.index("u32 (*doc_read)(") < header.index("u32 (*sound_pcm)(")
                        < header.index("u32 (*sound_waiting)(void);"))
        self.assertIn("xo_user_doc_name, xo_user_doc_read, xo_user_pcm, xo_user_waiting", header)
        for table, prefix in (("static struct xo_api api = {", "api_"), ("static struct xo_api remote_api = {", "remote_")):
            body = MAIN[MAIN.index(table):]
            body = body[:body.index("};")]
            self.assertIn(prefix + "doc_name, " + prefix + "doc_read, " + prefix + "sound_pcm, " + prefix + "sound_waiting",
                          body, table)
        serve = function(MAIN, "static u32 serve(u32 call, const u32 *v) {")
        for call in ("CALL_DOC_NAME", "CALL_DOC_READ", "CALL_SOUND_PCM", "CALL_SOUND_WAITING"):
            self.assertIn("case " + call + ":", serve)
            self.assertIn("XO_REQUEST_" + call[5:] + " == " + call, MAIN)

    def test_tasks_and_the_program_behind_get_none_of_it(self):
        team = (ROOT / "kernel/team.c").read_text(encoding="utf-8")
        may = function(team, "u32 xo_team_may(u32 program, u32 thread, u32 request) {")
        # V1.23.0 (the user's "Oui, sans les noms"): data already chosen (the document's bytes, the sound) may go on
        # while tasks run; a name (which document) may not.
        self.assertNotIn("DOC_NAME", may)
        for request in ("DOC_READ", "SOUND_PCM", "SOUND_WAITING"):
            self.assertIn("case XO_REQUEST_" + request + ":", may)
        behind = function(MAIN, "static u32 behind_may(u32 call) {")
        self.assertNotIn("DOC", behind)
        self.assertNotIn("PCM", behind)

    def test_the_player_is_found_at_the_keys_root_only(self):
        # V1.22.0: PULSAR.XOA (LECTEUR.XOA before), in the key's folder APP, else at its root: on the key only.
        media = function(MAIN, "static void open_media(void) {")
        self.assertIn("xo_app_locate(key, \"PULSAR.XOA\", &player, &where)", media)
        self.assertIn("struct xo_fat *key = xo_disk_volume(&problem);", media)
        self.assertIn("run_program(key, &player, XO_DISK_KEY, where, 1);", media)
        locate = (ROOT / "kernel/app.c").read_text(encoding="utf-8")
        locate = locate[locate.index("u32 xo_app_locate("):]
        locate = locate[:locate.index("\n}\n")]
        self.assertIn("xo_app_folder(fs, &app) && !xo_app_find(fs, app, name, out)", locate)
        self.assertIn("return xo_app_find(fs, 0, name, out);", locate)
        self.assertNotIn("file->name)", media.replace("put(document.name, 0, file->name)", "")
                         .replace("xo_wav_is(file->name)", ""))                                  # Never logged.
        self.assertLess(media.index("document.given = 0;"), media.index("run_program("))
        run = function(MAIN, "static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, "
                             "u32 directory, u32 media) {")
        self.assertIn("if (document.program == program) document.given = 0;", run)
        self.assertLess(run.index("if (document.program == program) document.given = 0;"), run.index("if (media) {"))
        self.assertIn("if (source != XO_DISK_KEY || xo_save_name(file->name, opened[program].save))", run)
        ended = function(MAIN, "static void program_ended(u32 program, u32 result) {")
        self.assertIn("if (media) document.given = 0;", ended)
        # V1.27.0: every program that ended as it should goes back to the list, the player too.
        self.assertIn("    u32 well = result < XO_FILES_WAITING || result == 0xffffffffu;", ended)
        self.assertIn("        if (!game) {\n            xo_files_after_picture(0);", ended)
        self.assertIn("pcm_reset();", ended)

    def test_a_disc_mounted_again_is_another_volume(self):
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        current = function(disk, "struct xo_fat *xo_disk_current(u32 *problem) {")
        self.assertLess(current.index("trouble = source == XO_DISK_DISC ? mount_disc() : mount_hard();"),
                        current.index("mounts++;"))
        self.assertLess(current.index("mounts++;"), current.index("ready = 1;"))

    def test_the_kits_samples_and_the_third_party_files(self):
        for name in ("GAMME.MP3", "GAMME.FLAC", "GAMME.OGG"):
            self.assertTrue((ROOT / "apps/lecteur/sons" / name).is_file(), name)
        third = (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8")
        for name in ("minimp3", "dr_flac", "stb_vorbis"):
            self.assertIn(name, third)
        import hashlib
        pinned = {"minimp3.h": "eb4b44812cfe77a358aa1820462cc877473a8d97206009ebecd18b60a123875a",
                  "dr_flac.h": "bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546",
                  "stb_vorbis.c": "97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764"}
        for name, digest in pinned.items():
            self.assertEqual(hashlib.sha256((ROOT / "apps/lecteur/third_party" / name).read_bytes()).hexdigest(), digest)

    def test_the_journal_lines_fit(self):
        for text in ("LECTEUR : PULSAR.XOA ABSENT DE LA CLE", "LECTEUR : UN SON EST DONNE A PULSAR.XOA"):
            self.assertLess(len(text), 100)
            self.assertIn(text, MAIN)


if __name__ == "__main__":
    unittest.main()
