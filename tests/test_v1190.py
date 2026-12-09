"""V1.19.0 (M151): VIDEO.XOA, the video player (docs/LECTEUR-VIDEO.md).

The whole program compiled for the PC (its own files, its small C library, and the FFmpeg 9.1 files it
builds, with the PC's settings of apps/video/ffconfig) and run against test_v1150's fake kernel with
version 12: every sample of tests/videos (scripts/make_video_samples.py) played to its end, its pictures
compared with what an ordinary FFmpeg makes of them (when one is on the PATH), its sound counted and
listened to; pausing, going back and forth, leaving and coming back where the film was left
(VIDEO.SAV), the guide button's orders, the files it must refuse and damaged ones. The small C library
is checked on its own against Python. FFmpeg's own files are checked unchanged against their manifest.
PowerPC code is never run here: the console's build is only built (tests/test_sdk.py compares it with
the kit's)."""
import concurrent.futures
import ctypes
import hashlib
import math
import os
from pathlib import Path
import random
import shutil
import struct
import subprocess
import sys
import threading
import threading
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
from build import app_sources, app_link, find_zig  # noqa: E402
import test_v1150 as lecteur  # noqa: E402
from test_app import A, B  # noqa: E402
import test_app  # noqa: E402

APP = ROOT / "apps/video"
VIDEOS = ROOT / "tests/videos"
HOST = ROOT / "build/host-tests"
LEFT, RIGHT, LB, RB, Y = 0x0004, 0x0008, 0x0100, 0x0200, 0x8000
ENDED = "Lecture termin\xe9e"
FFMPEG = shutil.which("ffmpeg")
MANIFEST_SHA256 = "b33d8589381c2887ceafe6842efbabbca7980981c33f87196ceed921476fefd8"   # V1.23.0: pthread*.c.
_COMPILED = []
PC_FLAGS = ["--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
            "-mno-stack-arg-probe", "-nostdinc", "-O2", "-I", str(ROOT / "include"),
            "-U_WIN32", "-U_WIN64", "-U_MSC_VER", "-U_MSC_FULL_VER"]   # FFmpeg would take Windows's ways.


def fresh(dll):
    """A copy of the DLL loaded anew: its own statics, as the console loads the program anew each time."""
    fresh.count = getattr(fresh, "count", 0) + 1
    copy = dll.with_name("%s-%d-%d.dll" % (dll.stem, os.getpid(), fresh.count))
    shutil.copyfile(dll, copy)
    lib = ctypes.CDLL(str(copy))
    if hasattr(lib, "xo_app_test_entry"):
        lib.xo_app_test_entry.restype = ctypes.c_uint32
        lib.xo_app_test_entry.argtypes = [ctypes.c_void_p]
        lib.video_test_textes.restype = ctypes.c_uint32
        lib.video_test_textes.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    return lib


def compile_video():
    """apps/video for the PC, as scripts/build.py builds it (app_sources), less FFmpeg's PowerPC files.
    Once a process; each film is then played by a fresh copy (fresh)."""
    if _COMPILED:
        return _COMPILED[0]
    HOST.mkdir(parents=True, exist_ok=True)
    zig = find_zig()
    jobs = []
    for number, (source, extra, own) in enumerate(app_sources(APP)):
        if "/ppc/" in source.as_posix():
            continue
        obj = HOST / ("video-%03d-%s.obj" % (number, source.stem))
        flags = ["-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"] if own else ["-std=c11", "-w"]
        jobs.append([zig, "clang", *PC_FLAGS, *flags, "-isystem", str(APP / "libc"), *extra, "-c", str(source),
                     "-o", str(obj)])
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        results = list(pool.map(lambda c: subprocess.run(c, capture_output=True, text=True), jobs))
    failed = [r.stderr for r in results if r.returncode]
    if failed:
        raise RuntimeError("VIDEO.XOA for the PC:\n" + "\n".join(failed[:5]))
    dll = HOST / "video.dll"
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    "/export:xo_app_test_entry", "/export:video_test_textes", "/export:video_fils_pris",
                    "/export:image_rapide", "/export:media_images_pleines",     # V1.23.1 (tests/test_v1231.py).
                    "/export:video_heap", "/export:image_oublie", "/export:image_prepare",
                    "/export:image_bande",                                       # V1.25.0 (tests/test_v1250.py).
                    *[j[-1] for j in jobs]], check=True)
    _COMPILED.append(dll)
    return dll


class VideoKernel(lecteur.Kernel):
    """test_v1150's kernel (version 12, the document, the sound's queue, the image the program gives), with
    the memory a film needs (up to 192 MiB), a save (VIDEO.SAV: `save`, a dict shared between runs as the
    file on the key; None: no file) and the program's tasks (`tasks`: each run as soon as started)."""
    program = None
    seen = None                                 # A set every text drawn goes into, when a test wants them all.

    def __init__(self, name, data=b"", save=None, tasks=0, driver=None, **options):
        super().__init__(name, data, driver=driver or VideoKernel.until_the_end, **options)
        self.save = save
        self.api.tasks = tasks
        self.memory_asked = []
        self.running = {}

    # V1.23.0: each task runs beside the program, as on the console: FFmpeg's threads wait in them for work.
    def task_start(self, work, argument):
        free = [n for n in range(1, self.api.tasks + 1) if n not in self.running]
        if not free: return 0
        box, function = {}, test_app.WORK(work)

        def run():
            box["result"] = function(argument)
        before = threading.stack_size(16 << 20)
        try:
            thread = threading.Thread(target=run, daemon=True)
            thread.start()
        finally:
            threading.stack_size(before)
        self.running[free[0]] = (thread, box)
        self.handed += 1
        return free[0]

    def task_done(self, task):
        entry = self.running.get(task)
        return int(bool(entry) and not entry[0].is_alive())

    def task_wait(self, task):
        entry = self.running.pop(task, None)
        if not entry:
            self.violations += 1
            return 0
        entry[0].join(120)
        return entry[1].get("result", 0)

    def gfx_present(self):
        super().gfx_present()
        if VideoKernel.seen is not None: self.drawn_texts()      # What each image showed.

    def memory_take(self, size):
        self.memory_asked.append(size)
        if not self.memory or size > (192 << 20): return None
        block = (ctypes.c_char * size)()
        self.held_memory.append(block)
        return ctypes.addressof(block)

    def drawn_texts(self):
        out = ctypes.create_string_buffer(65536)
        n = VideoKernel.program.video_test_textes(out, 65536) if VideoKernel.program else 0
        texts = out.raw[:n].decode("latin-1").splitlines() + list(self.texts.values())
        if VideoKernel.seen is not None: VideoKernel.seen.update(texts)
        return texts

    @staticmethod
    def until_the_end(kernel):
        if kernel.says(ENDED) or kernel.polls > kernel.most_polls:
            return (1, B if kernel.polls % 2 else 0)
        return (1, 0)


def seconds(text):
    """"1:02" or "1:02:03" in ms; None for any other text."""
    parts = text.split(":")
    if not 2 <= len(parts) <= 3 or not all(p.isdigit() for p in parts): return None
    value = 0
    for p in parts: value = value * 60 + int(p)
    return value * 1000


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class VideoBase(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = compile_video()

    def setUp(self):
        VideoKernel.seen = set()
        self.addCleanup(setattr, VideoKernel, "seen", None)

    def play(self, kernel, timeout=240):
        lib = fresh(self.dll)
        VideoKernel.program = lib
        box = {}
        worker = threading.Thread(target=lambda: box.setdefault("result", lib.xo_app_test_entry(ctypes.byref(kernel.api))),
                                  daemon=True)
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

    def video(self, name, data=None, **options):
        return self.play(VideoKernel(name, data if data is not None else (VIDEOS / name).read_bytes(), **options))

    @staticmethod
    def presses(*steps):
        """A driver: (kernel ms from the start, buttons), each pressed one look at the pad and let go the
        next; once all are done, B as soon as the end is shown."""
        steps = list(steps)

        def driver(kernel):
            now = kernel.time - 5000
            if steps and now >= steps[0][0]:
                if not getattr(kernel, "_down", False):
                    kernel._down = True
                    return (1, steps[0][1])
                kernel._down = False
                steps.pop(0)
                return (1, 0)
            if not steps and (kernel.says(ENDED) or kernel.polls > kernel.most_polls):
                return (1, B if kernel.polls % 2 else 0)
            return (1, 0)
        return driver


class ManifestTests(unittest.TestCase):
    """FFmpeg 9.1's files, kept unchanged (third_party/FFMPEG-9.1-SHA256.txt)."""

    def test_every_file_unchanged(self):
        manifest = APP / "third_party/FFMPEG-9.1-SHA256.txt"
        self.assertEqual(hashlib.sha256(manifest.read_bytes()).hexdigest(), MANIFEST_SHA256)
        listed = {}
        for line in manifest.read_text(encoding="utf-8").splitlines():
            digest, name = line.split("  ", 1)
            listed[name] = digest
        here = {p.relative_to(APP / "third_party/ffmpeg").as_posix() for p in (APP / "third_party/ffmpeg").rglob("*")
                if p.is_file()}
        self.assertEqual(here, set(listed))
        for name, digest in listed.items():
            self.assertEqual(hashlib.sha256((APP / "third_party/ffmpeg" / name).read_bytes()).hexdigest(), digest, name)
        for licence in ("LICENSE.md", "COPYING.LGPLv2.1"):
            self.assertIn(licence, listed)

    def test_what_is_built(self):
        sources = [s for s, _, own in app_sources(APP) if not own]
        self.assertEqual(len(sources), len(set(sources)))
        names = {s.relative_to(APP / "third_party/ffmpeg").as_posix() for s in sources}
        for needed in ("libavcodec/h264dec.c", "libavcodec/mpeg4videodec.c", "libavcodec/vp8.c", "libavcodec/aac/aacdec.c",
                       "libavcodec/ac3dec_float.c", "libavformat/mov.c", "libavformat/matroskadec.c", "libavformat/avidec.c",
                       "libavformat/mpeg.c", "libavformat/mpegts.c"):
            self.assertIn(needed, names)
        for left_out in ("libavutil/tx_double.c", "libavutil/tx_int32.c", "libavcodec/hevc/hevcdec.c", "libavcodec/vp9.c"):
            self.assertNotIn(left_out, names)
        self.assertEqual(app_link(APP), ["--gc-sections"])
        config = (APP / "ffconfig/config-console.h").read_text(encoding="utf-8")
        for setting in ("#define ARCH_PPC 1", "#define HAVE_BIGENDIAN 1", "#define HAVE_FAST_UNALIGNED 0",
                        "#define HAVE_DCBZL 0", "#define HAVE_THREADS 1", "#define HAVE_PTHREADS 1",
                        "#define CONFIG_GPL 0"):              # V1.23.0: threads by apps/video/fils.c.
            self.assertIn(setting, config)
        components = (APP / "ffconfig/config_components.h").read_text(encoding="utf-8")
        for setting in ("#define CONFIG_H264_DECODER 1", "#define CONFIG_HEVC_DECODER 0", "#define CONFIG_VP9_DECODER 0",
                        "#define CONFIG_MOV_DEMUXER 1", "#define CONFIG_FILE_PROTOCOL 0"):
            self.assertIn(setting, components)
        self.assertNotIn("Users", config)
        pc = (APP / "ffconfig/config-pc.h").read_text(encoding="utf-8")
        self.assertIn("#define HAVE_BIGENDIAN 0", pc)
        self.assertIn("#define ARCH_PPC 0", pc)


# name: (its picture's name and size as the screen says, its sound, frames a second, seconds, sound rate)
SAMPLES = {
    "h264-aac.mp4": ("H.264 \xb7 320 x 180 \xb7 AAC", 25, 3, 48000),
    "h264-aac.mkv": ("H.264 \xb7 320 x 180 \xb7 AAC", 25, 3, 44100),
    "h264-aac.ts": ("H.264 \xb7 320 x 180 \xb7 AAC", 25, 3, 48000),
    "mpeg4-mp3.avi": ("MPEG-4 \xb7 320 x 240 \xb7 MP3", 25, 3, 44100),
    "vp8-vorbis.webm": ("VP8 \xb7 320 x 180 \xb7 Vorbis", 25, 3, 48000),
    "mpeg2-ac3.mpg": ("MPEG-2 \xb7 352 x 288 \xb7 AC-3", 25, 3, 48000),
    "mpeg1-mp2.mpg": ("MPEG-1 \xb7 352 x 240 \xb7 MP2", 30, 3, 44100),
    "mjpeg-pcm.mov": ("Motion JPEG \xb7 320 x 240 \xb7 pcm_s16le", 15, 2, 22050),
    "h264-10bits.mkv": ("H.264 \xb7 320 x 180", 25, 2, None),
    "anamorphique.mp4": ("H.264 \xb7 720 x 576", 25, 2, None),
    "sans-son.mp4": ("H.264 \xb7 320 x 180", 25, 2, None),
    "hd-720.mp4": ("H.264 \xb7 1280 x 720 \xb7 AAC", 25, 1, 48000),
}


class PlayTests(VideoBase):
    """Every kind of film, to its end."""

    def test_every_sample_to_its_end(self):
        for name, (format_line, rate, length, sound_rate) in SAMPLES.items():
            with self.subTest(name):
                k = self.video(name, save={})
                texts = k.drawn_texts()
                self.assertIn(format_line, texts)
                self.assertIn(ENDED, texts)
                # Every picture given (and two screens: opening, the end's), none left out.
                self.assertGreaterEqual(k.blits_seen, rate * length - 2)
                self.assertLessEqual(k.blits_seen, rate * length + 4)
                if sound_rate:
                    self.assertEqual(k.rates, {sound_rate})
                    self.assertAlmostEqual(k.frames() / sound_rate, length, delta=0.08)
                else:
                    self.assertEqual(k.frames(), 0)
                # The film was followed at its own pace: the kernel's clock went on as long as it lasted.
                self.assertAlmostEqual((k.time - 5000) / 1000.0, length, delta=0.3)

    def test_where_the_picture_goes(self):
        # 4:3 (MPEG-2, 352 x 288) between black bands; anamorphic 720 x 576 at 64:45 fills a 16:9 screen.
        k = self.video("mpeg2-ac3.mpg", save={})
        self.assertEqual(k.point(100, 360), 0)
        self.assertEqual(k.point(1180, 360), 0)
        self.assertNotEqual(k.point(640, 360), 0)
        k = self.video("anamorphique.mp4", save={})
        self.assertNotEqual(k.point(4, 360), 0)

    @unittest.skipUnless(FFMPEG, "an ordinary FFmpeg is needed to compare the pictures")
    def test_the_pictures_are_right(self):
        for name, at in (("h264-aac.mp4", 1200), ("mpeg4-mp3.avi", 1200), ("vp8-vorbis.webm", 1200),
                         ("mpeg2-ac3.mpg", 1200), ("h264-10bits.mkv", 1000), ("mjpeg-pcm.mov", 1000)):
            with self.subTest(name):
                shot = {}

                def driver(kernel):
                    if kernel.time - 5000 >= at and "image" not in shot:
                        shot["image"] = bytes(kernel.image)
                    if "image" in shot:
                        return (1, B if kernel.polls % 2 else 0)
                    return (1, 0)
                self.video(name, save={}, driver=driver)
                image = shot["image"]

                def lit(x, y):
                    at_screen = (y * 1280 + x) * 4
                    return image[at_screen] | image[at_screen + 1] | image[at_screen + 2]
                left = next(x for x in range(0, 640) if lit(x, 330))     # Where the picture starts (black around).
                width = 1280 - 2 * left
                rate = SAMPLES[name][1]
                guess = at * rate // 1000
                best = None
                for index in range(max(0, guess - 5), guess + 3):
                    ref = subprocess.run([FFMPEG, "-hide_banner", "-loglevel", "error", "-i", str(VIDEOS / name), "-vf",
                                          "select=eq(n\\,%d),scale=%d:720:flags=bilinear" % (index, width), "-frames:v", "1",
                                          "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True, check=True).stdout
                    if len(ref) != width * 720 * 3: continue
                    total = count = 0
                    for y in range(150, 520, 4):
                        for x in range(8, width - 8, 6):
                            s = (y * 1280 + left + x) * 4
                            r = (y * width + x) * 3
                            total += abs(image[s + 2] - ref[r]) + abs(image[s + 1] - ref[r + 1]) + abs(image[s] - ref[r + 2])
                            count += 3
                    error = total / count
                    best = error if best is None else min(best, error)
                self.assertIsNotNone(best)
                self.assertLess(best, 9.0, "%s: mean error %.1f" % (name, best))

    def test_the_sound_of_six_channels_made_two(self):
        # The sample's 5.1 (as an ordinary FFmpeg reads it): 400 Hz front left, 500 front right, 300 centre,
        # 60 LFE, 600 side left, 700 side right. Left: front left, centre, side left; right: the others.
        k = self.video("mpeg2-ac3.mpg", save={})
        left, right = lecteur.left_right(bytes(k.pcm))
        part_l, part_r = left[24000:72000], right[24000:72000]
        for hz in (400, 300, 600):
            self.assertGreater(lecteur.power(part_l, hz, 48000), 1000 * lecteur.power(part_l, 500, 48000) + 1, hz)
            self.assertGreater(lecteur.power(part_l, hz, 48000), 1000 * lecteur.power(part_l, 700, 48000) + 1, hz)
        for hz in (500, 300, 700):
            self.assertGreater(lecteur.power(part_r, hz, 48000), 1000 * lecteur.power(part_r, 400, 48000) + 1, hz)
            self.assertGreater(lecteur.power(part_r, hz, 48000), 1000 * lecteur.power(part_r, 600, 48000) + 1, hz)
        self.assertLess(lecteur.power(part_l, 60, 48000), lecteur.power(part_l, 300, 48000) / 1000)  # No LFE.
        self.assertLess(max(abs(s) for s in part_l + part_r), 32767)                                 # Not clipped.

    def test_the_volume(self):
        """V1.23.0 (the user's "pas de contrôle du volume sur le lecteur vidéo"): the cross down lowers it, the
        notches squared; kept with the film's place, it is the same when a film is opened again."""
        UP, DOWN = 0x0001, 0x0002

        def loudest(k, start, end):
            left, right = lecteur.left_right(bytes(k.pcm))
            return max(abs(s) for s in left[start:end] + right[start:end])
        full = self.video("long.mp4", save={}, most_polls=100000, driver=self.presses((3500, B)))
        save = {}
        lower = self.video("long.mp4", save=save, most_polls=100000,
                           driver=self.presses(*[(800 + 60 * i, DOWN) for i in range(5)], (3500, B)))
        reference = loudest(full, 48000, 72000)
        self.assertGreater(reference, 1000)
        quieter = loudest(lower, 48000, 72000)                          # A second in: five notches down.
        self.assertAlmostEqual(quieter / reference, 0.25, delta=0.03)   # (5 / 10) squared.
        self.assertIn("Volume 5", VideoKernel.seen)
        again = self.video("long.mp4", save=save, most_polls=100000, driver=self.presses((3500, B)))
        self.assertAlmostEqual(loudest(again, 48000, 72000) / reference, 0.25, delta=0.03)   # Kept.
        louder = self.video("long.mp4", save=save, most_polls=100000,
                            driver=self.presses(*[(800 + 60 * i, UP) for i in range(9)], (3500, B)))
        self.assertAlmostEqual(loudest(louder, 48000, 72000) / reference, 1.0, delta=0.03)   # Never past the film's.

    def test_heavy_films_on_several_threads(self):
        """V1.23.0 (the user's "oui pour les deux correction vidéo"): from about 720p, FFmpeg decodes on the
        program's tasks (its frame threads, over the tasks: apps/video/fils.c; V1.23.1: on all of them, one
        was kept for the pictures to the screen before), the same pictures as on one thread; a smaller film
        keeps its tasks for its pictures to the screen; every thread ends with it."""
        seen = {}

        def watching(name):
            def driver(kernel):
                seen.setdefault(name, set()).add(VideoKernel.program.video_fils_pris())
                return VideoKernel.until_the_end(kernel)
            return driver
        threaded = self.video("hd-720.mp4", save={}, tasks=3, driver=watching("720p"))
        alone = self.video("hd-720.mp4", save={}, tasks=0)
        self.video("mpeg4-mp3.avi", save={}, tasks=3, driver=watching("avi"))
        self.assertIn(3, seen["720p"])
        self.assertEqual(seen["avi"], {0})
        self.assertEqual(threaded.image, alone.image)               # The same last picture.
        self.assertEqual(threaded.running, {})                       # Every task waited for.
        self.assertEqual(VideoKernel.program.video_fils_pris(), 0)

    def test_at_1080_lines_and_with_tasks(self):
        k = self.video("h264-aac.mp4", save={}, width=1920, height=1080)
        self.assertIn(ENDED, k.drawn_texts())
        one = self.video("hd-720.mp4", save={}, tasks=0)
        three = self.video("hd-720.mp4", save={}, tasks=3)
        self.assertEqual(one.image, three.image)                    # The tasks' bands make the same picture.
        self.assertEqual(one.blits_seen, three.blits_seen)


class ControlTests(VideoBase):
    """Pausing, going elsewhere, the guide button's orders."""

    def test_pause_and_again(self):
        marks = {}
        driver = self.presses((800, A), (2800, A))

        def watching(kernel):
            now = kernel.time - 5000
            if now >= 1200 and "paused" not in marks: marks["paused"] = (kernel.blits_seen, kernel.frames())
            if now >= 2600 and "still" not in marks: marks["still"] = (kernel.blits_seen, kernel.frames())
            return driver(kernel)
        k = self.video("h264-aac.mp4", save={}, driver=watching)
        self.assertEqual(marks["paused"][0], marks["still"][0])             # No picture while paused...
        self.assertEqual(marks["paused"][1], marks["still"][1])             # ... no sound given.
        self.assertIn(ENDED, k.drawn_texts())
        self.assertAlmostEqual(k.frames() / 48000, 3, delta=0.08)           # Everything heard once.

    def test_going_forward_and_back(self):
        k = self.video("long.mp4", save={}, most_polls=100000,
                       driver=self.presses((300, RIGHT), (350, RIGHT), (400, RIGHT), (3000, LEFT), (5000, RB), (8000, B)))
        times = sorted({seconds(t) for t in VideoKernel.seen if seconds(t) is not None})
        self.assertIn(30000, times)                                         # Three presses: 30 s further.
        self.assertTrue(any(21000 <= t <= 24000 for t in times), times)     # Then 10 s back (from about 32 s).
        self.assertTrue(any(81000 <= t <= 86000 for t in times), times)     # Then a minute further.
        self.assertLess(k.frames(), 22050 * 10)                             # Only what was heard.

    def test_left_where_it_was_and_back_there(self):
        save = {}
        self.video("long.mp4", save=save, most_polls=100000,
                   driver=self.presses((300, RIGHT), (350, RIGHT), (400, RIGHT), (450, RIGHT), (3000, B)))
        mark, count, name, size, second, length = struct.unpack("=6I", save["data"][:24])
        self.assertEqual((mark, count, length), (0x58565231, 1, 100))
        self.assertIn(second, range(41, 44))
        self.assertEqual(size, len((VIDEOS / "long.mp4").read_bytes()))
        # Opened again: the question, then A goes on from there.
        VideoKernel.seen.clear()
        self.video("long.mp4", save=save, most_polls=100000, driver=self.presses((300, A), (2000, B)))
        self.assertIn("Reprendre la lecture ?", VideoKernel.seen)
        self.assertIn("Vous vous \xe9tiez arr\xeat\xe9 \xe0 0:%02d sur 1:40." % second, VideoKernel.seen)
        times = {seconds(t) for t in VideoKernel.seen if seconds(t) is not None}
        self.assertTrue(any(second * 1000 <= t <= second * 1000 + 3000 for t in times if t != 100000), times)
        # B on the question: from the start; left before 30 s, the film is forgotten.
        self.video("long.mp4", save=save, most_polls=100000, driver=self.presses((300, B), (1500, B)))
        self.assertEqual(struct.unpack("=2I", save["data"][:8])[1], 0)
        # Without VIDEO.SAV, nothing is kept and nothing fails.
        self.video("long.mp4", save=None, most_polls=100000, driver=self.presses((300, RB), (1500, B)))

    def test_the_guide_buttons_orders(self):
        folder = [("a.mp4", (VIDEOS / "h264-aac.mp4").read_bytes()), ("b.mkv", (VIDEOS / "h264-aac.mkv").read_bytes())]

        def next_one(kernel):
            if kernel.name == "a.mp4" and kernel.time - 5000 > 500 and not getattr(kernel, "_sent", False):
                kernel._sent = True
                kernel.order = lecteur.ORDER_NEXT
        k = VideoKernel("a.mp4", folder[0][1], save={}, folder=folder)
        k.on_orders = next_one
        self.play(k)
        self.assertEqual(k.opened, ["a.mp4", "b.mkv"])
        self.assertIn(ENDED, k.drawn_texts())
        # Behind the menu: paused, nothing drawn; back in front, paused still until A.
        marks = {}

        def behind(kernel):
            now = kernel.time - 5000
            kernel.behind = 600 <= now < 1600
            if now >= 700 and "a" not in marks: marks["a"] = kernel.blits_seen
            if now >= 1500 and "b" not in marks: marks["b"] = kernel.blits_seen
        k = VideoKernel("h264-aac.mp4", (VIDEOS / "h264-aac.mp4").read_bytes(), save={}, driver=self.presses((2500, A)))
        k.on_orders = behind
        self.play(k)
        self.assertEqual(marks["a"], marks["b"])
        self.assertIn(ENDED, k.drawn_texts())


class RefusalTests(VideoBase):
    """What it must refuse, and what may go wrong."""

    def test_pictures_it_has_no_decoder_for(self):
        for name, said in (("vp9.webm", "vp9"), ("hevc.mp4", "hevc")):
            k = self.video(name, save={}, driver=self.presses((300, B)))
            self.assertIn("Cette vid\xe9o ne peut pas \xeatre lue.", k.drawn_texts())
            self.assertIn("Format d'image non pris en charge : %s." % said, k.drawn_texts())

    def test_not_a_video_no_video_no_memory(self):
        k = self.video("texte.mp4", b"Bonjour, ceci n'est pas une video.\n" * 300, save={}, driver=self.presses((300, B)))
        self.assertIn("Ce fichier n'est pas une vid\xe9o que ce lecteur sait lire.", k.drawn_texts())
        k = self.play(VideoKernel(None, save={}, driver=self.presses((300, B))))
        self.assertIn("Aucune vid\xe9o n'a \xe9t\xe9 ouverte.", k.drawn_texts())
        k = self.play(VideoKernel("h264-aac.mp4", (VIDEOS / "h264-aac.mp4").read_bytes(), memory=False,
                                  driver=self.presses((300, B))))
        self.assertTrue(any("PAS ASSEZ DE MEMOIRE" in line for line in k.lines()))

    def test_a_key_taken_away_meanwhile(self):
        data = (VIDEOS / "long.mp4").read_bytes()
        self.play(VideoKernel("long.mp4", data, save={}, fail_at=len(data) // 3, most_polls=200000,
                              driver=self.presses((300, RB), (900, B), (1500, B))))
        self.assertTrue("La lecture s'est arr\xeat\xe9e." in VideoKernel.seen or ENDED in VideoKernel.seen)

    def test_damaged_films(self):
        rng = random.Random(1190)
        for name in ("h264-aac.mp4", "mpeg4-mp3.avi", "vp8-vorbis.webm", "mpeg2-ac3.mpg", "h264-aac.mkv"):
            data = bytearray((VIDEOS / name).read_bytes())
            for _ in range(40):
                data[rng.randrange(len(data))] = rng.randrange(256)
            with self.subTest(name):
                self.play(VideoKernel(name, bytes(data), save={}, most_polls=20000))
            with self.subTest(name + " cut"):
                self.play(VideoKernel(name, (VIDEOS / name).read_bytes()[: len(data) // 2], save={}, most_polls=20000))



class Written(VideoKernel):
    """VideoKernel keeping every text the player writes (the journal's lines, on the console)."""

    def __init__(self, *args, **options):
        self.written = []
        super().__init__(*args, **options)

    def puts(self, text):
        self.written.append(text.decode("ascii"))
        super().puts(text)


class MeasureTests(VideoBase):
    """V1.21.1 (the user's "Oui, mesure d'abord"): every 5 s of playing, where the time went, in the
    journal (the console's text, which the kernel sends there): never the film's name."""

    def test_the_journal_says_where_the_time_goes(self):
        k = self.play(Written("long.mp4", (VIDEOS / "long.mp4").read_bytes(), save={}, most_polls=100000,
                              driver=self.presses((12000, B))))
        lines = "".join(k.written).splitlines()
        self.assertTrue(lines and all(l.startswith("VIDEO") and len(l) <= 64 for l in lines), lines)
        self.assertEqual(lines[0], "VIDEO : H.264 160X90 10,00 IPS")
        self.assertRegex(lines[1], r"^VIDEO : mov,mp4,m4a,3gp,3g2,mj2, SON AAC, \d TACHES$")
        windows = [l for l in lines if l.startswith("VIDEO 5S : ")]
        self.assertGreaterEqual(len(windows), 2)
        shown = sum(int(l.split("MONTREES ")[1].split()[0]) for l in windows)
        self.assertGreater(shown, 80)                                   # About 10 a second.
        for start in ("VIDEO MS/IMAGE : DECODE ", "VIDEO MS/IMAGE : CONVERSION ", "VIDEO : OCCUPE "):
            self.assertEqual(sum(l.startswith(start) for l in lines), len(windows), start)
        self.assertFalse(any("long" in l.lower() for l in lines))      # Never the film's name.
        source = (APP / "main.c").read_text(encoding="utf-8")
        self.assertIn('__asm__ volatile("mftb %0" : "=r"(t));', source)  # The time base, read by the program.
        self.assertIn("} while (!t);", source)                           # Its low word may read 0 (Cell, Xenon).

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
FILES = (ROOT / "kernel/files.c").read_text(encoding="utf-8")


class KernelTests(unittest.TestCase):
    """The kernel gives the films of the browser to VIDEO.XOA as it gives the sounds to LECTEUR.XOA."""

    def test_which_files_are_films(self):
        if os.name != "nt":
            self.skipTest("native harness targets Windows x64")
        source = HOST / "video-watchable.c"
        HOST.mkdir(parents=True, exist_ok=True)
        source.write_text("typedef unsigned int u32;\n#define EXPORT __declspec(dllexport)\n"
                          + lecteur.function(FILES, "static const char *unread(const char *name) {")
                          + lecteur.function(FILES, "u32 xo_files_watchable(const char *name) {")
                          + "EXPORT u32 test_watchable(const char *name) { return xo_files_watchable(name); }\n",
                          encoding="utf-8")
        obj = HOST / "video-watchable.obj"
        subprocess.run([find_zig(), "clang", *PC_FLAGS, "-std=c11", "-Wall", "-Wextra", "-Werror", "-c", str(source),
                        "-o", str(obj)], check=True)
        dll = HOST / "video-watchable.dll"
        subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                        "/export:test_watchable", str(obj)], check=True)
        lib = fresh(dll)
        lib.test_watchable.argtypes = [ctypes.c_char_p]
        for name in ("FILM.MP4", "film.mkv", "x.webm", "a.ts", "e.m2ts", "f.3gp", "g.mpeg", "h.vob", "i.avi", "j.mov",
                     "k.MPG", "l.m4v"):
            self.assertEqual(lib.test_watchable(name.encode()), 1, name)
        for name in ("b.wmv", "c.mp3", "d.TXT", "noext", "m.mp4.txt", "song.m4a", "n.flac", "o.webp"):
            self.assertEqual(lib.test_watchable(name.encode()), 0, name)

    def test_the_browser_and_the_menu(self):
        self.assertIn('{"WMV", "VIDEO WMV"}', FILES)                      # Shown, not played: no decoder.
        handler = FILES[FILES.index("} else if (!entry->directory && xo_files_playable(entry->name)) {"):]
        self.assertLess(handler.index("return 18;"), handler.index("xo_files_watchable(entry->name)"))
        self.assertIn("return 19;", handler[:handler.index("xo_app_is_program")])
        self.assertIn("if (outcome == 19u) return XO_ACTION_VIDEO;", (ROOT / "kernel/menu.c").read_text(encoding="utf-8"))
        self.assertIn('"CETTE VIDEO SE LIT AVEC CINEMA.XOA,\\nA COPIER DANS LE DOSSIER APP DE LA CLE USB."', FILES)
        self.assertIn("} else if (action == XO_ACTION_VIDEO) {\n            open_video();", MAIN)

    def test_a_film_given_as_a_sound_is(self):
        video = lecteur.function(MAIN, "static void open_video(void) {")
        # V1.22.0: CINEMA.XOA (VIDEO.XOA before), in the key's folder APP, else at its root.
        self.assertIn('xo_app_locate(key, "CINEMA.XOA", &player, &where)', video)
        self.assertIn("run_program(key, &player, XO_DISK_KEY, where, 1);", video)
        self.assertLess(video.index("document.video = 1;"), video.index("run_program("))
        self.assertLess(video.index("document.given = 0;"), video.index("run_program("))
        self.assertNotIn("file->name)", video.replace("put(document.name, 0, file->name)", ""))   # Never logged.
        # One document at a time: each player refuses the other's while it waits behind.
        self.assertIn("if (!document.video) {                  /* LECTEUR.XOA waits behind with its sound. */\n"
                      "            xo_files_after_picture(XO_FILES_PLAYER_BUSY);", video)
        media = lecteur.function(MAIN, "static void open_media(void) {")
        self.assertIn("if (document.video) {                   /* V1.19.0: VIDEO.XOA waits behind with its film. */\n"
                      "            xo_files_after_picture(XO_FILES_PLAYER_BUSY);", media)
        self.assertLess(media.index("document.video = 0;"), media.index("run_program(key, &player"))
        nxt = lecteur.function(MAIN, "static u32 api_doc_next(int step, char *name, u32 capacity, u32 *where) {")
        self.assertIn("document.video ? xo_files_watchable(f->name) : xo_files_playable(f->name)", nxt)
        self.assertTrue('document.video ? "Vid\\xe9o suivante" : "Morceau suivant"' in MAIN)


class LibraryTests(unittest.TestCase):
    """VIDEO.XOA's small C library on its own (libc.c, libm.c), compared with Python."""

    @classmethod
    def setUpClass(cls):
        if os.name != "nt":
            raise unittest.SkipTest("native harness targets Windows x64")
        zig = find_zig()
        HOST.mkdir(parents=True, exist_ok=True)
        glue = HOST / "video-libc-glue.c"
        glue.write_text(
            '#include "video.h"\n#include <stdio.h>\n#include <stdlib.h>\n#include <math.h>\n'
            "_Noreturn void video_fatal(const char *why) { (void)why; for (;;) __builtin_trap(); }\n"
            "uint32_t video_milliseconds(void) { return 0; }\n"
            "int formate_d(char *out, unsigned size, const char *f, long long v) { return snprintf(out, size, f, v); }\n"
            "int formate_f(char *out, unsigned size, const char *f, double v) { return snprintf(out, size, f, v); }\n"
            "int formate_s(char *out, unsigned size, const char *f, const char *v) { return snprintf(out, size, f, v); }\n"
            "int lit_d(const char *t, const char *f, long long *out) { return sscanf(t, f, out); }\n"
            "double vers_double(const char *t, int *used) { char *e; double v = strtod(t, &e); *used = (int)(e - t); return v; }\n"
            "typedef double (*un)(double);\n"
            "un fonction(int i) { static const un all[] = {sin, cos, tan, atan, exp, log, sqrt, cbrt, floor, ceil, round,"
            " trunc, log2, log10, exp2, asin, acos, sinh, tanh, expm1, log1p}; return i < 21 ? all[i] : 0; }\n"
            "double puissance(double x, double y) { return pow(x, y); }\n"
            "double arc(double y, double x) { return atan2(y, x); }\n"
            "double reste(double x, double y) { return fmod(x, y); }\n"
            "long arrondi(double x) { return lrint(x); }\n", encoding="utf-8")
        objects = []
        for source in (APP / "libc.c", APP / "libm.c", APP / "rt.c", glue):
            obj = HOST / ("video-libc-%s.obj" % source.stem)
            subprocess.run([zig, "clang", "-iquote", str(APP), *PC_FLAGS, "-std=c11", "-Wall", "-Wextra", "-Werror", "-isystem",
                            str(APP / "libc"), "-I", str(APP), "-c", str(source), "-o", str(obj)], check=True)
            objects.append(str(obj))
        dll = HOST / "video-libc.dll"
        exports = ["malloc", "free", "realloc", "calloc", "posix_memalign", "video_heap", "video_heap_used", "formate_d",
                   "formate_f", "formate_s", "lit_d", "vers_double", "fonction", "puissance", "arc", "reste", "arrondi"]
        subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                        *("/export:" + e for e in exports), *objects], check=True)
        c = cls.c = fresh(dll)
        c.malloc.restype = c.realloc.restype = c.calloc.restype = ctypes.c_void_p
        c.malloc.argtypes = [ctypes.c_size_t]
        c.realloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        c.calloc.argtypes = [ctypes.c_size_t, ctypes.c_size_t]
        c.free.argtypes = [ctypes.c_void_p]
        c.posix_memalign.argtypes = [ctypes.POINTER(ctypes.c_void_p), ctypes.c_size_t, ctypes.c_size_t]
        c.video_heap.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        c.video_heap_used.restype = ctypes.c_uint32
        c.formate_d.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.c_char_p, ctypes.c_longlong]
        c.formate_f.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.c_char_p, ctypes.c_double]
        c.formate_s.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.c_char_p, ctypes.c_char_p]
        c.lit_d.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_longlong)]
        c.vers_double.restype = ctypes.c_double
        c.vers_double.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
        c.fonction.restype = ctypes.CFUNCTYPE(ctypes.c_double, ctypes.c_double)
        for name in ("puissance", "arc", "reste"):
            getattr(c, name).restype = ctypes.c_double
            getattr(c, name).argtypes = [ctypes.c_double, ctypes.c_double]
        c.arrondi.restype = ctypes.c_long
        c.arrondi.argtypes = [ctypes.c_double]
        cls.pool = (ctypes.c_char * (8 << 20))()
        c.video_heap(ctypes.addressof(cls.pool), 8 << 20)

    def format(self, kind, f, v):
        out = ctypes.create_string_buffer(256)
        n = getattr(self.c, "formate_" + kind)(out, 256, f.encode(), v.encode() if kind == "s" else v)
        return out.value.decode(), n

    def test_formatting(self):
        for f, v in (("%d", 0), ("%d", -42), ("%5d", 42), ("%-5d|", 42), ("%05d", -42), ("%+d", 7), ("%lld", -2 ** 62),
                     ("%llu", 2 ** 62), ("%x", 255), ("%08X", 0xbeef), ("%#x", 255), ("%o", 8), ("%lld %%", 5),
                     ("%.3d", 7)):
            text, n = self.format("d", f, v)
            expected = f.replace("ll", "") % v
            self.assertEqual(text, expected, f)
            self.assertEqual(n, len(expected))
        for f, v in (("%f", 3.14159), ("%.2f", -2.25), ("%10.3f", 1234.5678), ("%e", 12345.678), ("%.3e", 0.000123456),
                     ("%g", 0.0001), ("%g", 123456789.0), ("%g", 100.0), ("%.3g", 3.14159), ("%f", 0.0), ("%.1f", 99.94)):
            text, _ = self.format("f", f, v)
            self.assertAlmostEqual(float(text), float(f % v), delta=abs(v) * 1e-6 + 1e-6, msg="%s %r -> %s" % (f, v, text))
        self.assertEqual(self.format("f", "%.2f", -2.25)[0], "-2.25")
        self.assertEqual(self.format("f", "%f", float("inf"))[0], "inf")
        self.assertEqual(self.format("s", "[%5s|", "ab")[0], "[   ab|")
        self.assertEqual(self.format("s", "[%-4s|", "ab")[0], "[ab  |")
        self.assertEqual(self.format("s", "%.2s", "abcdef")[0], "ab")
        out = ctypes.create_string_buffer(8)
        n = self.c.formate_s(out, 8, b"%s", b"0123456789")
        self.assertEqual((out.value, n), (b"0123456", 10))           # Cut, the length it would have had.

    def test_reading_numbers(self):
        used = ctypes.c_int()
        for text in ("0", "1.5", "-2.25e3", "  42abc", "1e-300", "3.14159265358979", ".5", "5.", "0x1A",
                     "123456789012345678901234"):
            v = self.c.vers_double(text.encode(), ctypes.byref(used))
            expected = float(int(text, 16)) if text.startswith("0x") else float(text.strip().rstrip("abc"))
            self.assertAlmostEqual(v, expected, delta=abs(expected) * 1e-14)
        self.assertTrue(math.isnan(self.c.vers_double(b"nan", ctypes.byref(used))))
        self.assertEqual(self.c.vers_double(b"-inf", ctypes.byref(used)), float("-inf"))
        out = ctypes.c_longlong()
        self.assertEqual(self.c.lit_d(b"width=640", b"width=%lld", ctypes.byref(out)), 1)
        self.assertEqual(out.value, 640)
        self.assertEqual(self.c.lit_d(b"height", b"width=%lld", ctypes.byref(out)), 0)

    def test_mathematics(self):
        rng = random.Random(7)
        names = ["sin", "cos", "tan", "atan", "exp", "log", "sqrt", "cbrt", "floor", "ceil", "round", "trunc", "log2",
                 "log10", "exp2", "asin", "acos", "sinh", "tanh", "expm1", "log1p"]
        python = {"cbrt": lambda x: math.copysign(abs(x) ** (1 / 3), x),
                  "round": lambda x: math.copysign(float(math.floor(abs(x) + 0.5)), x),
                  "trunc": lambda x: float(math.trunc(x)), "floor": lambda x: float(math.floor(x)),
                  "ceil": lambda x: float(math.ceil(x)), "exp2": lambda x: 2.0 ** x}
        for i, name in enumerate(names):
            ours = self.c.fonction(i)
            ref = python.get(name, getattr(math, name, None))
            for _ in range(300):
                if name in ("log", "sqrt", "log2", "log10"): x = rng.uniform(1e-6, 1e6)
                elif name in ("asin", "acos"): x = rng.uniform(-1, 1)
                elif name == "log1p": x = rng.uniform(-0.9, 100)
                elif name in ("exp", "exp2", "sinh", "expm1"): x = rng.uniform(-50, 50)
                else: x = rng.uniform(-1000, 1000)
                expected = ref(x)
                self.assertAlmostEqual(ours(x), expected, delta=abs(expected) * 1e-12 + 1e-12, msg="%s(%r)" % (name, x))
        for x, y in ((2.0, 10.0), (10.0, -3.0), (2.5, 0.5), (-8.0, 3.0), (0.0, 2.0), (1.5, 100.5)):
            self.assertAlmostEqual(self.c.puissance(x, y), x ** y, delta=abs(x ** y) * 1e-12)
        for y, x in ((1, 1), (1, -1), (-1, -1), (-1, 1), (0, -1), (3, 0)):
            self.assertAlmostEqual(self.c.arc(y, x), math.atan2(y, x), delta=1e-13)
        self.assertAlmostEqual(self.c.reste(10.5, 3), 1.5)
        self.assertEqual([self.c.arrondi(v) for v in (0.5, 1.5, 2.5, -0.5, -1.5, 2.4)], [0, 2, 2, 0, -2, 2])

    def test_memory(self):
        c, rng = self.c, random.Random(19)
        held = {}
        for step in range(6000):
            if held and (rng.random() < 0.45 or len(held) > 300):
                p, (size, fill) = held.popitem()
                self.assertEqual(ctypes.string_at(p, size), bytes([fill]) * size)    # Nobody wrote over it.
                if rng.random() < 0.3:
                    q = c.realloc(p, size * 2 + 1)
                    self.assertTrue(q)
                    self.assertEqual(ctypes.string_at(q, size), bytes([fill]) * size)
                    c.free(q)
                else:
                    c.free(p)
                continue
            size = rng.choice([1, 8, 15, 16, 17, 100, 1000, 4096, 50000])
            if rng.random() < 0.2:
                p = ctypes.c_void_p()
                self.assertEqual(c.posix_memalign(ctypes.byref(p), 64, size), 0)
                p = p.value
                self.assertEqual(p % 64, 0)
            else:
                p = c.malloc(size)
                self.assertEqual(p % 16, 0)
            self.assertTrue(p)
            fill = step & 255
            ctypes.memset(p, fill, size)
            held[p] = (size, fill)
        for p in list(held):
            c.free(p)
        self.assertEqual(c.video_heap_used(), 0)                    # Everything given back joins again.
        big = c.malloc((8 << 20) - 64)
        self.assertTrue(big)
        c.free(big)
        self.assertFalse(c.malloc(9 << 20))                         # More than the pool: refused.
        c.free(ctypes.addressof(self.pool) + 12345)                 # Not one it gave: left alone.


if __name__ == "__main__":
    unittest.main()
