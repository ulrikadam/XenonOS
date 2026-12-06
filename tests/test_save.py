"""Saved data: the only write path of the kernel, tested on Windows x64.

The point of these tests is as much what is NOT written as what is: after
every operation the whole simulated key is compared with a copy taken
before, and only the one sector of the save file may differ.
"""
import ctypes
import os
import struct
import unittest
from fat_image import FatImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, WRITE_SECTOR_HOOK, Config, FatEntry,
                          SECTOR_HOOK, load_renderer, snapshot)
from usb_sim import OHCI, Simulator, UsbKey

(OK, BAD_ARGUMENT, ABSENT, WRONG_SIZE, READ_ONLY, FOREIGN, EMPTY, TOO_LONG, IO_ERROR,
 VERIFY_FAILED) = range(10)
BLANK = bytes(512)
TREE = {"COMETE.XOA": b"programme", "COMETE.SAV": BLANK, "LISEZMOI.TXT": b"texte" * 300,
        "JEUX": {"AUTRE.SAV": BLANK, "AUTRE.XOA": b"x"}}


def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def save_sector(payload):
    return (struct.pack("<4sIII", b"XOSV", 1, len(payload), fnv(payload)) + payload).ljust(512, b"\0")


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SaveLayerTests(unittest.TestCase):
    """kernel/save.c over a simulated volume, with a Python sector writer."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def volume(self, tree=TREE, **options):
        self.image = image = FatImage(tree, **options)
        self.writes = []
        self.failing = self.corrupting = False

        def read(lba, out):
            ctypes.memmove(out, image.read(lba), 512)
            return 0

        def write(lba, data):
            self.writes.append(lba)
            if self.failing: return 1
            stored = ctypes.string_at(data, 512)
            image.sectors[lba] = bytes(b ^ 0xff for b in stored) if self.corrupting else stored
            return 0
        self.hooks = (SECTOR_HOOK(read), WRITE_SECTOR_HOOK(write))
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.assertEqual(self.lib.xo_fat_mount(self.fs, ctypes.cast(self.hooks[0], ctypes.c_void_p)), 0)
        self.before = dict(image.sectors)

    def location(self, name, directory=0):
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(self.fs, directory, name.encode(), ctypes.byref(entry)), 0)
        return self.image.cluster_lba(entry.cluster)

    def write(self, payload, name="COMETE.SAV", directory=0):
        return self.lib.xo_save_write(self.fs, directory, name.encode(), payload, len(payload),
                                      ctypes.cast(self.hooks[1], ctypes.c_void_p))

    def read(self, name="COMETE.SAV", directory=0, capacity=496):
        out = ctypes.create_string_buffer(capacity + 2)
        out[capacity:capacity + 2] = b"\xa5\xa5"
        length = ctypes.c_uint32(77)
        code = self.lib.xo_save_read(self.fs, directory, name.encode(), out, capacity, ctypes.byref(length))
        self.assertEqual(out.raw[capacity:], b"\xa5\xa5")
        return code, out.raw[:min(length.value, capacity)], length.value

    def changed(self):
        """Sector numbers whose contents differ from the copy taken at mount."""
        return sorted(lba for lba in set(self.before) | set(self.image.sectors)
                      if self.before.get(lba, BLANK) != self.image.sectors.get(lba, BLANK))

    def test_names(self):
        out = ctypes.create_string_buffer(64)
        for program, expected in ((b"COMETE.XOA", b"COMETE.SAV"), (b"a.xoa", b"a.SAV"),
                                  (b"Un jeu avec un nom long.XOA", b"Un jeu avec un nom long.SAV")):
            self.assertEqual(self.lib.xo_save_name(program, out), 0)
            self.assertEqual(out.value, expected)
        for program in (b"", b".XOA", b"SANSEXTENSION", b"A.XO", b"x" * 70 + b".XOA", None):
            self.assertNotEqual(self.lib.xo_save_name(program, out), 0)

    def test_write_then_read(self):
        self.volume()
        self.assertEqual(self.read(), (EMPTY, b"", 0))
        payload = bytes(range(1, 21))
        self.assertEqual(self.write(payload), OK)
        target = self.location("COMETE.SAV")
        self.assertEqual(self.writes, [target])                       # One sector, once.
        self.assertEqual(self.image.sectors[target], save_sector(payload))
        self.assertEqual(self.read(), (OK, payload, 20))
        self.assertEqual(self.read(capacity=5), (OK, payload[:5], 20))   # Clipped to the caller's room.
        # A shorter save leaves nothing of the longer one behind.
        self.assertEqual(self.write(b"\x07"), OK)
        self.assertEqual(self.image.sectors[target], save_sector(b"\x07"))
        self.assertEqual(self.read(), (OK, b"\x07", 1))
        self.assertEqual(self.write(b""), OK)                          # Empty payload is a valid save.
        self.assertEqual(self.read(), (OK, b"", 0))
        self.assertEqual(self.write(bytes(range(256)) + bytes(240)), OK)   # 496 bytes: the maximum.
        self.assertEqual(self.read()[2], 496)

    def test_nothing_else_on_the_key_changes(self):
        for options in ({}, {"sectors_per_cluster": 8}, {"fragmented": True},
                        {"partition_start": 2048, "sectors_per_cluster": 4}):
            with self.subTest(options=options):
                self.volume(**options)
                self.assertEqual(self.write(b"record 1"), OK)
                self.assertEqual(self.write(b"record 22"), OK)
                target = self.location("COMETE.SAV")
                # Directory entries, FAT copies, boot sector, other files: untouched.
                self.assertEqual(self.changed(), [target])
                self.assertEqual(set(self.writes), {target})
                self.assertGreaterEqual(target, self.image.data_lba)
                # The file is still 512 bytes long in its folder.
                entry = FatEntry()
                self.lib.xo_app_find(self.fs, 0, b"COMETE.SAV", ctypes.byref(entry))
                self.assertEqual(entry.size, 512)

    def test_save_in_a_folder(self):
        self.volume()
        folder = FatEntry()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        entries = (FatEntry * 8)()
        self.lib.xo_fat_list(self.fs, 0, 0, entries, 8, ctypes.byref(count), ctypes.byref(more))
        folder = next(e for e in entries[:count.value] if e.name == b"JEUX")
        self.assertEqual(self.write(b"dans le dossier", "AUTRE.SAV", folder.cluster), OK)
        self.assertEqual(self.read("AUTRE.SAV", folder.cluster), (OK, b"dans le dossier", 15))
        self.assertEqual(self.changed(), [self.location("AUTRE.SAV", folder.cluster)])
        self.assertEqual(self.read(), (EMPTY, b"", 0))               # The other save is untouched.
        self.assertEqual(self.write(b"x", "AUTRE.SAV"), ABSENT)      # Not in the root folder.

    def test_refusals_write_nothing(self):
        foreign = bytes((i * 37 + 1) & 255 for i in range(512))
        damaged = bytearray(save_sector(b"un ancien record"))
        damaged[20] ^= 0x40                                           # Checksum no longer matches.
        tree = {"ABSENT.XOA": b"x", "COURT.SAV": bytes(511), "LONG.SAV": bytes(513), "VIDE.SAV": b"",
                "DEUX.SAV": bytes(1024), "PROTEGE.SAV": ("read-only", BLANK), "AUTRE.SAV": foreign,
                "ABIME.SAV": bytes(damaged), "DOSSIER.SAV": {}, "BON.SAV": BLANK,
                "VERSION.SAV": struct.pack("<4sIII", b"XOSV", 2, 0, fnv(b"")).ljust(512, b"\0")}
        self.volume(tree)
        for name, expected in (("ABSENT.SAV", ABSENT), ("COURT.SAV", WRONG_SIZE), ("LONG.SAV", WRONG_SIZE),
                               ("VIDE.SAV", WRONG_SIZE), ("DEUX.SAV", WRONG_SIZE),
                               ("PROTEGE.SAV", READ_ONLY), ("AUTRE.SAV", FOREIGN), ("ABIME.SAV", FOREIGN),
                               ("VERSION.SAV", FOREIGN), ("DOSSIER.SAV", ABSENT)):
            with self.subTest(name=name):
                self.assertEqual(self.write(b"nouveau", name), expected)
                self.assertEqual(self.read(name)[0], expected)
        self.assertEqual(self.write(bytes(497), "BON.SAV"), TOO_LONG)
        self.assertEqual(self.lib.xo_save_write(self.fs, 0, b"BON.SAV", b"x", 1, None), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_save_write(None, 0, b"BON.SAV", b"x", 1,
                                                ctypes.cast(self.hooks[1], ctypes.c_void_p)), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_save_write(self.fs, 0, None, b"x", 1,
                                                ctypes.cast(self.hooks[1], ctypes.c_void_p)), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_save_write(self.fs, 0, b"BON.SAV", None, 1,
                                                ctypes.cast(self.hooks[1], ctypes.c_void_p)), BAD_ARGUMENT)
        self.assertEqual(self.writes, [])                             # Not one write attempted.
        self.assertEqual(self.changed(), [])

    def test_failed_and_corrupted_writes_are_reported(self):
        self.volume()
        self.failing = True
        self.assertEqual(self.write(b"record"), IO_ERROR)
        self.assertEqual(self.changed(), [])
        self.failing, self.corrupting = False, True
        self.assertEqual(self.write(b"record"), VERIFY_FAILED)       # Read back and compared.
        self.corrupting = False
        # The sector now holds garbage: it is no longer recognised, and never overwritten blindly.
        self.assertEqual(self.read()[0], FOREIGN)
        self.assertEqual(self.write(b"record"), FOREIGN)

    def test_file_sector_is_checked(self):
        self.volume()
        lba = ctypes.c_uint32()
        for cluster in (0, 1, self.image.clusters + 2, 0x0fffffff, 0xffffffff):
            self.assertNotEqual(self.lib.xo_fat_file_sector(self.fs, cluster, ctypes.byref(lba)), 0)
        self.assertEqual(self.lib.xo_fat_file_sector(self.fs, 2, ctypes.byref(lba)), 0)
        self.assertEqual(lba.value, self.image.data_lba)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SaveOnKeyTests(unittest.TestCase):
    """The same, through the simulated USB key and the real storage code."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        # The key also carries the interface's settings (M124), blank.
        self.key = UsbKey(FatImage(dict(TREE, **{"REGLAGES.SAV": BLANK}), partition_start=63, sectors_per_cluster=4))
        self.sim.devices[OHCI[1]].plug(1, self.key)
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_usb_poll()
        self.fs = self.lib.xo_disk_volume(None)
        self.assertTrue(self.fs)
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(self.fs, 0, b"COMETE.SAV", ctypes.byref(entry)), 0)
        self.target = self.key.image.cluster_lba(entry.cluster)
        self.before = dict(self.key.image.sectors)

    def write(self, payload):
        return self.lib.xo_save_write(self.fs, 0, b"COMETE.SAV", payload, len(payload),
                                      ctypes.cast(self.lib.xo_disk_write, ctypes.c_void_p))

    def test_save_reaches_only_its_sector_on_the_key(self):
        self.assertEqual(self.write(b"\x2a\x00\x00\x00"), OK)
        self.assertEqual(self.key.written, [(self.target, save_sector(b"\x2a\x00\x00\x00"))])
        changed = [lba for lba in self.key.image.sectors
                   if self.key.image.sectors[lba] != self.before.get(lba, BLANK)]
        self.assertEqual(changed, [self.target])
        # Commands sent for the save: one write, one commit, reads; nothing else exists.
        self.assertLessEqual(set(self.key.opcodes), {0x00, 0x03, 0x12, 0x25, 0x28, 0x2a, 0x35})
        self.assertEqual((self.key.opcodes.count(0x2a), self.key.opcodes.count(0x35)), (1, 1))
        out = ctypes.create_string_buffer(8)
        length = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_save_read(self.fs, 0, b"COMETE.SAV", out, 8, ctypes.byref(length)), OK)
        self.assertEqual(out.raw[:length.value], b"\x2a\x00\x00\x00")

    def test_the_interfaces_settings(self):
        # M124: REGLAGES.SAV, as kernel/main.c's settings_save writes it ("XOUI", version 1, the
        # background, the movements): its one sector rewritten, nothing else, then read back.
        settings = b"XOUI\x01\x03\x00"
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(self.fs, 0, b"REGLAGES.SAV", ctypes.byref(entry)), 0)
        target = self.key.image.cluster_lba(entry.cluster)
        self.assertEqual(self.lib.xo_save_write(self.fs, 0, b"REGLAGES.SAV", settings, 7,
                                                ctypes.cast(self.lib.xo_disk_write, ctypes.c_void_p)), OK)
        self.assertEqual(self.key.written, [(target, save_sector(settings))])
        changed = [lba for lba in self.key.image.sectors if self.key.image.sectors[lba] != self.before.get(lba, BLANK)]
        self.assertEqual(changed, [target])
        out, length = ctypes.create_string_buffer(8), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_save_read(self.fs, 0, b"REGLAGES.SAV", out, 8, ctypes.byref(length)), OK)
        self.assertEqual(out.raw[:length.value], settings)
        # Not on the key: nothing written (main.c then keeps them for the session).
        self.assertEqual(self.lib.xo_save_write(self.fs, 0, b"REGLAGE2.SAV", settings, 7,
                                                ctypes.cast(self.lib.xo_disk_write, ctypes.c_void_p)), ABSENT)
        self.assertEqual(len(self.key.written), 1)

    def test_blocks_outside_the_data_area_are_refused(self):
        image = self.key.image
        data = (ctypes.c_ubyte * 512)(*[0xee] * 512)
        for lba in (0, 1, image.start, image.start + 6, image.fat_lba, image.fat_lba + image.fat_sectors,
                    image.data_lba - 1, image.blocks, image.blocks + 100, 0xffffffff):
            self.assertNotEqual(self.lib.xo_disk_write(lba, data), 0)
        self.assertNotEqual(self.lib.xo_disk_write(self.target, None), 0)
        self.assertEqual(self.key.written, [])
        self.assertNotIn(0x2a, self.key.opcodes)                      # Refused before any command.
        self.assertEqual(self.lib.xo_disk_write(image.data_lba, data), 0)     # First data sector: allowed.
        self.assertEqual(self.lib.xo_disk_write(image.blocks - 1, data), 0)   # Last one too.

    def test_protected_key_reports_failure(self):
        self.key.protected = True
        self.assertEqual(self.write(b"record"), IO_ERROR)
        self.assertEqual(self.key.written, [])
        self.assertEqual(self.key.image.sectors.get(self.target, BLANK), BLANK)
        self.assertEqual(self.key.opcodes.count(0x2a), 2)             # Tried twice, then gave up.
        self.key.protected = False
        self.assertEqual(self.write(b"record"), OK)                   # The link is still usable.

    def test_key_that_stores_something_else_is_caught(self):
        self.key.corrupting = True
        self.assertEqual(self.write(b"record"), VERIFY_FAILED)

    def test_key_without_cache_command_still_saves(self):
        self.key.no_sync = True
        self.assertEqual(self.write(b"record"), OK)
        self.assertEqual(self.key.image.sectors[self.target], save_sector(b"record"))

    def test_sixteen_sectors_by_one_write(self):
        # V1.5.3: the backup's runs: 1 to 16 sectors by one WRITE (10), then SYNCHRONIZE CACHE; refused beyond.
        data = (ctypes.c_ubyte * (16 * 512))(*[(i * 7 + 3) & 0xff for i in range(16 * 512)])
        self.key.written.clear()
        self.key.write_commands = 0
        self.assertEqual(self.lib.xo_usb_storage_write_many(self.target, 16, data), 0)
        self.assertEqual(self.key.write_commands, 1)
        self.assertEqual([b for b, _ in self.key.written], list(range(self.target, self.target + 16)))
        for k in range(16):
            self.assertEqual(self.key.image.sectors[self.target + k], bytes(data)[k * 512:(k + 1) * 512])
        self.assertNotEqual(self.lib.xo_usb_storage_write_many(self.target, 17, data), 0)
        self.assertNotEqual(self.lib.xo_usb_storage_write_many(self.target, 0, data), 0)
        self.assertEqual(self.key.write_commands, 1)

    def test_no_key_no_write(self):
        self.sim.devices[OHCI[1]].unplug(1)
        self.lib.xo_usb_poll()
        data = (ctypes.c_ubyte * 512)()
        self.assertNotEqual(self.lib.xo_disk_write(self.target, data), 0)
        self.assertNotEqual(self.lib.xo_usb_storage_write(self.target, data), 0)
        self.assertEqual(self.key.written, [])


if __name__ == "__main__":
    unittest.main()
