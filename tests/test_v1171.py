"""V1.17.1 (M149), the user's "si j'ouvre une image la musique s'arrête" (V1.17.0 on the console, journal of
6 December 2026: the music stopped as soon as the browser went to the hard disk, or mounted it again):

- the player's document is read wherever the browser goes: the key as itself, the hard disk through a mount
  of its own (kernel/disk.c xo_disk_hard_document), a disc only while the browser shows its mount
  (tests/test_v1150.py KernelDocumentTests runs main.c's rule);
- the player behind is served while a picture is read and prepared (serve_player; tests/test_v1170.py
  BehindServiceTests runs it and takes it out);
- fatx_write.c built for size, for the kernel's reserve.

Here the hard disk's mount apart runs in the real kernel/disk.c against tests/hdd_sim.py.
"""
import ctypes
import os
import unittest
from pathlib import Path

from hdd_sim import FatxImage, HardDisk
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, load_renderer,
                          snapshot)
from test_disc import READ8_HOOK, WRITE8_HOOK
from test_v1150 import MAIN, function
from usb_sim import Simulator

ROOT = Path(__file__).resolve().parents[1]
KEY, DISC, HARD = 0, 1, 2
SONG = bytes((i * 37 + i // 251) & 0xff for i in range(300000))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HardDocumentTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        lib = self.lib
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.hooks8 = (READ8_HOOK(self.sim.read8), WRITE8_HOOK(self.sim.write8))
        lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        lib.xo_test_set_hooks8(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks8))
        lib.xo_hdd_write_gate(0)
        self.image = FatxImage({"CHANSON.MP3": SONG, "AUTRE.MP3": b"x" * 5000, "MUSIQUE": {}})
        self.hard = self.sim.hard = HardDisk(self.sim, self.image)
        lib.xo_disk_hard_forget()
        self.addCleanup(self.close)

    def close(self):
        self.lib.xo_disk_hard_forget()
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(KEY)

    def find(self, fs, folder, name):
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(ctypes.c_void_p(fs), folder, name, ctypes.byref(entry)), 0, name)
        return entry

    def read(self, fs, entry):
        out = ctypes.create_string_buffer(entry.size)
        done = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_fat_read(ctypes.c_void_p(fs), entry.cluster, entry.size, 0, out, entry.size,
                                              ctypes.byref(done)), 0)
        return out.raw[:done.value]

    def probes(self):
        return self.hard.commands.count(0xEC)                      # IDENTIFY DEVICE: one at each mount.

    def test_the_document_keeps_its_hard_disk_wherever_the_browser_goes(self):
        lib = self.lib
        lib.xo_disk_select(HARD)
        browser = lib.xo_disk_current(None)
        self.assertTrue(browser)
        song = self.find(browser, 0, b"CHANSON.MP3")
        mounts = lib.xo_disk_mounts()
        before = self.probes()
        apart = lib.xo_disk_hard_document(None)
        self.assertTrue(apart)
        self.assertNotEqual(apart, browser)                         # A mount of its own,
        self.assertEqual(self.probes(), before + 1)
        self.assertEqual(self.read(apart, song), SONG)
        for where in (KEY, DISC, KEY, HARD):                        # whatever the browser shows, or mounts again:
            lib.xo_disk_select(where)
            if where == HARD: self.assertTrue(lib.xo_disk_current(None))
            self.assertEqual(lib.xo_disk_hard_document(None), apart)
            self.assertEqual(self.read(apart, song), SONG)
        self.assertGreater(lib.xo_disk_mounts(), mounts)            # The browser's mount is another one,
        self.assertEqual(self.probes(), before + 2)                 # the document's was not made again.
        lib.xo_disk_hard_forget()                                   # A new document: mounted afresh.
        self.assertEqual(lib.xo_disk_hard_document(None), apart)
        self.assertEqual(self.probes(), before + 3)
        self.assertEqual(self.read(apart, song), SONG)
        self.assertEqual(self.hard.write_sectors, [])               # Read only.

    def test_no_hard_disk_no_document(self):
        self.sim.hard = None
        problem = ctypes.c_uint32()
        self.assertFalse(self.lib.xo_disk_hard_document(ctypes.byref(problem)))
        self.assertNotEqual(problem.value, 0)
        self.sim.hard = self.hard                                   # Tried again once it answers.
        self.assertTrue(self.lib.xo_disk_hard_document(None))


class FormTests(unittest.TestCase):
    def test_the_documents_rule(self):
        volume = function(MAIN, "static struct xo_fat *document_volume(void) {")
        self.assertLess(volume.index("if (!document.given || document.program != serving) return 0;"),
                        volume.index("if (document.source == XO_DISK_KEY)"))
        self.assertIn("return document.generation == xo_usb_storage_generation() ? xo_disk_volume(&problem) : 0;",
                      volume)
        self.assertIn("if (document.source == XO_DISK_HARD) return xo_disk_hard_document(&problem);", volume)
        self.assertLess(volume.index("if (document.source == XO_DISK_HARD)"),
                        volume.index("if (document.source != xo_disk_source()) return 0;"))
        self.assertIn("return fs && document.mounts == xo_disk_mounts() ? fs : 0;", volume)     # A disc: as before.
        media = function(MAIN, "static void open_media(void) {")
        self.assertEqual(media.count("if (document.source == XO_DISK_HARD) xo_disk_hard_forget();"), 2)

    def test_the_player_while_a_picture_loads(self):
        load = function(MAIN, "static u32 load_picture(struct xo_fat *fs, const struct xo_fat_entry *file) {")
        self.assertEqual(load.count("        clock();\n        serve_player();"), 2)
        self.assertLess(load.index("serve_player();"), load.index("if (timebase_low() - drawn < XO_TIMEBASE_HZ / 4u && at"))
        player = function(MAIN, "static void serve_player(void) {")
        self.assertIn("if (media_program(program)) serve_aside(program);", player)
        self.assertNotIn("serve_behind", player)                    # An ordinary one keeps one answer a turn.

    def test_the_hard_disks_mount_apart(self):
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        body = function(disk, "struct xo_fat *xo_disk_hard_document(u32 *problem) {")
        self.assertIn("if (!aside_document || !aside.mounted) {", body)
        self.assertIn("u32 code = mount_hard_in(&aside);", body)
        self.assertNotIn("write", body)

    def test_built_for_size(self):
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertRegex(build[build.index("SIZE_FILES = ("):build.index("SIZE_FILES = (") + 200], r'"kernel/fatx_write.c"[,)]')


if __name__ == "__main__":
    unittest.main()
