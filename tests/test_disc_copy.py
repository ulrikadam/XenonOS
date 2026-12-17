"""Copies from the disc to the hard disk (M105), executed on Windows x64: the
real browser, menu, kernel/disk.c and kernel/dvd.c against the simulated
drive of tests/dvd_sim.py and the simulated hard disk of tests/hdd_sim.py.
A track of an audio CD becomes a WAV file whose header is built here
independently; a file of a data disc is copied like a file of the key."""
import ctypes
import os
import random
import struct
import unittest
import dvd_sim
from dvd_sim import AudioDisc, Drive, IsoImage
from hdd_sim import DATA_SECTOR, FatxImage, HardDisk
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo, PadState,
                          load_renderer, load_variant, screen_text, snapshot)
from test_disc import READ8_HOOK, WRITE8_HOOK
from test_fatx_write import STAMP, chain, entry_raw, only_ours, table_unchanged
from test_hdd_write import HOME_TREE, TICK, action_number
from usb_sim import Simulator

UP, DOWN, A, B, X, Y = 0x0001, 0x0002, 0x1000, 0x2000, 0x4000, 0x8000
AUDIO = 2352
OK, REFUSED_COPY, DISC_ERROR, DISC_CHANGED = 0, 101, 102, 107
DVD_REFUSED = 3
IDLE = ctypes.CFUNCTYPE(ctypes.c_uint32)


def sound(sectors, seed):
    rng = random.Random(seed)
    return bytes(rng.randrange(256) for _ in range(sectors * AUDIO))


ONE, TWO = sound(20, 1), sound(61, 2)              # 61 sectors: runs of 16, and sectors cut by the pieces.
SONG = sound(30, 3)[:70000]                        # A file of a data disc.


def wav(data):
    """A WAV file as the standard writes it: RIFF, fmt (PCM, 2 channels, 44100 Hz, 16 bits), data."""
    fmt = struct.pack("<HHIIHH", 1, 2, 44100, 44100 * 4, 4, 16)
    return (b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE" + b"fmt " + struct.pack("<I", 16) + fmt
            + b"data" + struct.pack("<I", len(data)) + data)


class Bench:
    """The console as far as a copy from the disc goes: screen, menu, drive and hard disk."""

    def __init__(self, lib, disc, **drive_options):
        self.lib = lib
        s, c = snapshot(1280, 720, 1280), Config()
        assert lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)) == 0
        self.config, self.buf = c, (ctypes.c_uint32 * (c.bytes // 4))()
        assert lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND) == 0
        self.sim = Simulator(lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.hooks8 = (READ8_HOOK(self.sim.read8), WRITE8_HOOK(self.sim.write8))
        lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        lib.xo_test_set_hooks8(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks8))
        lib.xo_disk_select(0)
        lib.xo_hdd_write_gate(0)
        self.drive = self.sim.drive = Drive(self.sim, disc)
        for name, value in drive_options.items():
            setattr(self.drive, name, value)
        self.image = FatxImage(HOME_TREE)
        self.hard = self.sim.hard = HardDisk(self.sim, self.image)
        info = MenuInfo(0, 0x1000, 0, c)
        lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "FICHIERS DU DISQUE")
        self.press(A)
        assert self.lines()[0] in ("FICHIERS DU DISQUE", "CD AUDIO"), self.lines()[:2]
        self.before = dict(self.image.data)

    def close(self):
        self.lib.xo_dvd_on_idle(None)
        self.lib.xo_hdd_write_gate(0)
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(0)

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def rows(self):
        return [line[2:50].rstrip() for line in self.lines() if line[:2] in ("> ", "  ") and len(line) > 50]

    def select(self, name):
        for _ in range(self.rows().index(name)):
            self.press(DOWN)

    def copy(self, stop_at=None, at_tick=None):
        """What kernel/main.c does for the action (hdd_copy)."""
        file = self.lib.xo_files_selected()
        entry = FatEntry.from_address(file)
        name = ctypes.create_string_buffer(43)
        self.lib.xo_disk_copy_target(file, name)
        folder = self.lib.xo_files_copy_folder().decode("latin-1")
        path = ("XENONOS/" + (folder + "/" if folder else "") + name.value.decode("ascii")).encode("ascii")
        self.calls = []

        def tick(done, size):
            self.calls.append((done, size))
            if at_tick and len(self.calls) == at_tick[0]: at_tick[1]()
            return 1 if stop_at and len(self.calls) >= stop_at else 0
        self.tick = TICK(tick)
        written, stopped = ctypes.c_uint32(), ctypes.c_uint32()
        track = entry.cluster if self.lib.xo_disk_audio() else 0
        if track:
            code = self.lib.xo_disk_copy_track(track, path, STAMP, ctypes.cast(self.tick, ctypes.c_void_p),
                                               ctypes.byref(written), ctypes.byref(stopped))
        else:
            code = self.lib.xo_disk_copy(file, path, STAMP, ctypes.cast(self.tick, ctypes.c_void_p),
                                         ctypes.byref(written), ctypes.byref(stopped))
        self.lib.xo_files_after_copy(code, written.value, stopped.value)
        return code, stopped.value, path.decode("ascii")

    def folder_cluster(self, path):
        cluster = self.image.root
        for part in path.split("/"):
            cluster = int.from_bytes(entry_raw(self.image, self.image.find(cluster, part))[0x2c:0x30], "big")
        return cluster

    def content(self, path):
        folder, name = path.rsplit("/", 1)
        slot = self.image.find(self.folder_cluster(folder), name)
        raw = entry_raw(self.image, slot)
        size, first = int.from_bytes(raw[0x30:0x34], "big"), int.from_bytes(raw[0x2c:0x30], "big")
        data = b""
        for c in chain(self.image, first) if first else []:
            for s in range(self.image.per_cluster):
                data += self.image.data.get(self.image.cluster_sector(c) + s, bytes(512))
        return data[:size], slot, chain(self.image, first) if first else []

    def confirm(self, name):
        self.select(name)
        assert self.press(Y) == 0
        lines = self.lines()
        assert lines[0] == "ECRIRE SUR LE DISQUE DUR ?", lines[:2]
        return lines


def run_copy_rules(lib):
    """Every rule of a copy from the disc, in one go (AssertionError: the rule broken)."""
    disc = AudioDisc([ONE, TWO, None])
    bench = Bench(lib, disc, audio_block=32768)                     # Blocks that cut the sectors.
    try:
        assert bench.rows() == ["Piste 01.cda", "Piste 02.cda"], "the tracks listed: %r" % bench.rows()
        bench.select("Piste 02.cda")
        assert bench.lines()[-1] == "A : ECOUTER     Y : COPIER EN WAV     B : RETOUR", "the keys of a track"
        bench.press(UP)
        lines = bench.confirm("Piste 02.cda")
        assert "COPIER CETTE PISTE DU CD EN FICHIER WAV SUR LE DISQUE DUR :" in lines, "what is copied"
        assert "NOM : Piste 02.wav" in lines and "DOSSIER : XENONOS/MUSIQUE" in lines, "a track's name and folder"
        assert "TAILLE : %d OCTETS" % (44 + len(TWO)) in lines, "a track's size"
        assert bench.press(A) == action_number("XO_ACTION_HDD_COPY"), "the copy asked"
        assert bench.hard.write_sectors == [], "written before the copy"
        packets = len(bench.drive.packets)
        disc.audio_reads.clear()
        code, stopped, path = bench.copy()
        assert (code, stopped, path) == (OK, 0, "XENONOS/MUSIQUE/Piste 02.wav"), "the track copied: %r" % ((code, path),)
        data, slot, clusters = bench.content(path)
        assert data[:44] == wav(TWO)[:44], "the WAV header"
        assert data[44:] == TWO, "the sound"
        assert sorted(disc.audio_reads) == list(range(20, 81)), "every sector read once: %r" % disc.audio_reads
        runs = [p for p in bench.drive.packets[packets:] if p[0] == 0xbe]
        counts = [int.from_bytes(p[6:9], "big") for p in runs]
        assert max(counts) == 16 and lib.xo_disk_copy_run() == 16, "the runs of sixteen: %r" % counts
        assert all(p[9] == 0x10 for p in runs), "the sound only"
        assert only_ours(bench.image, bench.before, slot, clusters), "written outside the copy"
        assert "COPIE FAITE." in bench.lines(), "the copy's end said"
        # A data track is not sound; tracks that do not exist neither.
        out = ctypes.c_uint32()
        for track in (0, 3, 4, 100):
            assert lib.xo_disk_copy_track(track, b"XENONOS/MUSIQUE/x.wav", STAMP, None, ctypes.byref(out), None) \
                == REFUSED_COPY, "track %d copied" % track
        # Never more than sixteen sectors of sound by one command.
        room = ctypes.create_string_buffer(20 * AUDIO)
        before = len(bench.drive.packets)
        assert lib.xo_dvd_read_audio_many(20, 17, room) == DVD_REFUSED and len(bench.drive.packets) == before, \
            "more than 16 sectors of sound"
    finally:
        bench.close()
    # A drive that gives one sector of sound at a time: the copy reads one at a time.
    disc = AudioDisc([ONE, TWO])
    bench = Bench(lib, disc, audio_most=1)
    try:
        bench.confirm("Piste 02.cda")
        bench.press(A)
        code, stopped, path = bench.copy()
        assert code == OK and bench.content(path)[0] == wav(TWO), "a refused run not read one at a time"
        assert lib.xo_disk_copy_run() == 1, "the run's length not said"
    finally:
        bench.close()
    # The disc changed during the copy: everything given back.
    disc = AudioDisc([ONE, TWO])
    bench = Bench(lib, disc)
    try:
        bench.confirm("Piste 02.cda")
        bench.press(A)
        code, stopped, path = bench.copy(at_tick=(1, lambda: setattr(bench.drive, "attention", True)))
        assert code == DISC_CHANGED, "a changed disc not seen: %r" % code
        assert table_unchanged(bench.image, bench.before), "a changed disc's copy left behind"
        assert "LE DISQUE A CHANGE PENDANT LA COPIE" in "".join(bench.lines()), "the change said"
    finally:
        bench.close()
    # A file of a data disc, into a folder chosen with X: the hard disk read aside, the disc still there.
    image = IsoImage({"Chanson.mp3": SONG, "WIFI.SAV": bytes(512), "Dossier": {"x.txt": b"x"}}, joliet=True)
    bench = Bench(lib, image)
    try:
        lines = bench.confirm("Chanson.mp3")
        assert "COPIER CE FICHIER DU DISQUE SUR LE DISQUE DUR :" in lines, "what is copied from a data disc"
        assert "DOSSIER : XENONOS/MUSIQUE" in lines, "a data file's folder"
        assert bench.press(X) == 0
        rows = [line for line in bench.lines() if line[:2] in ("> ", "  ") and line[2:].startswith("XENONOS")]
        assert rows == ["  XENONOS", "  XENONOS/IMAGES", "> XENONOS/MUSIQUE  (PREVU)", "  XENONOS/VIDEOS",
                        "  XENONOS/TEXTES"], "the folders of XENONOS: %r" % rows
        bench.press(DOWN)
        bench.press(DOWN)
        assert bench.press(A) == 0
        lines = bench.lines()
        assert "DOSSIER : XENONOS/TEXTES" in lines, "the folder chosen: %r" % lines
        assert bench.press(A) == action_number("XO_ACTION_HDD_COPY"), "the copy asked"
        code, stopped, path = bench.copy()
        assert (code, path) == (OK, "XENONOS/TEXTES/Chanson.mp3"), "a data file copied: %r" % ((code, path),)
        assert bench.content(path)[0] == SONG, "a data file's bytes"
    finally:
        bench.close()
    # B while the drive makes the copy wait: stopped, everything given back.
    image = IsoImage({"Chanson.mp3": SONG}, joliet=True)
    bench = Bench(lib, image, sector_ms=30)
    try:
        bench.confirm("Chanson.mp3")
        bench.press(A)
        idle = IDLE(lambda: 1)
        lib.xo_dvd_on_idle(ctypes.cast(idle, ctypes.c_void_p))
        code, stopped, path = bench.copy()
        lib.xo_dvd_on_idle(None)
        assert (code, stopped) == (OK, 1), "B not obeyed on the disc: %r" % ((code, stopped),)
        assert table_unchanged(bench.image, bench.before), "a stopped copy left behind"
    finally:
        bench.close()


def run_tray_rules(lib):
    """M106, the user's way (seen on the console with M105): the disc's page
    opened with the tray empty, then a CD put in and read by itself; a copy
    then. Before M106 it was refused, nothing written."""
    bench = Bench(lib, None)
    try:
        assert "PAS DE DISQUE" in " ".join(bench.lines()) or bench.lines()[0] == "FICHIERS DU DISQUE", \
            "the empty tray: %r" % bench.lines()
        lib.xo_disk_tray(1000)                              # The tray opens, the CD goes in, it closes.
        bench.drive.disc = AudioDisc([ONE, TWO])
        lib.xo_files_watch(1000)
        assert lib.xo_files_watch(4001) == 1, "the disc not read again by itself"
        assert bench.lines()[0] == "CD AUDIO", "the tracks after the tray: %r" % bench.lines()[:2]
        assert lib.xo_disk_changed() == 0, "the tray's note kept after a fresh reading"
        bench.confirm("Piste 01.cda")
        assert bench.press(A) == action_number("XO_ACTION_HDD_COPY"), "the copy asked"
        code, stopped, path = bench.copy()
        assert (code, path) == (OK, "XENONOS/MUSIQUE/Piste 01.wav"), "the copy after the tray: %r" % ((code, path),)
        assert bench.content(path)[0] == wav(ONE), "the copy's bytes after the tray"
        # A disc that really changed before the copy: said as it is, nothing written.
        bench.press(B)
        bench.confirm("Piste 02.cda")
        bench.press(A)
        lib.xo_disk_tray(9000)
        before = dict(bench.image.data)
        code, stopped, path = bench.copy()
        assert code == DISC_CHANGED and bench.image.data == before, "a changed disc not said: %r" % code
    finally:
        bench.close()


def scenario(lib):
    try:
        run_tray_rules(lib)
        run_copy_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DiscCopyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def bench(self, disc, **options):
        bench = Bench(self.lib, disc, **options)
        self.addCleanup(bench.close)
        return bench

    def test_every_rule_holds(self):
        self.assertIsNone(scenario(self.lib))

    def test_blocks_the_drive_does_not_say(self):
        disc = AudioDisc([ONE, TWO])
        bench = self.bench(disc, silent_count=True)
        bench.confirm("Piste 01.cda")
        bench.press(A)
        code, stopped, path = bench.copy()
        self.assertEqual((code, path), (OK, "XENONOS/MUSIQUE/Piste 01.wav"))
        self.assertEqual(bench.content(path)[0], wav(ONE))

    def test_a_block_the_drive_cannot_mean_is_refused_and_drained(self):
        disc = AudioDisc([ONE])
        bench = self.bench(disc, audio_block=2350)                      # Not a multiple of 4.
        room = ctypes.create_string_buffer(16 * AUDIO)
        self.assertEqual(self.lib.xo_dvd_read_audio_many(0, 16, room), DVD_REFUSED)
        self.assertEqual(bench.drive.outgoing[:0], b"")
        self.assertLess(len(bench.drive.outgoing), 16 * AUDIO - 2350)   # What it offered was taken all the same.

    def test_the_sound_read_by_runs_alone(self):
        disc = AudioDisc([TWO])
        bench = self.bench(disc, audio_block=AUDIO * 3)
        room = ctypes.create_string_buffer(b"\xa5" * (16 * AUDIO + 4), 16 * AUDIO + 4)
        self.assertEqual(self.lib.xo_dvd_read_audio_many(5, 16, room), OK)
        self.assertEqual(room.raw[:16 * AUDIO], TWO[5 * AUDIO:21 * AUDIO])
        self.assertEqual(room.raw[16 * AUDIO:], b"\xa5" * 4)            # Never past what was asked.
        self.assertEqual(int.from_bytes(bench.drive.packets[-1][6:9], "big"), 16)
        for count in (0, 17):
            self.assertEqual(self.lib.xo_dvd_read_audio_many(5, count, room), DVD_REFUSED)
        self.assertEqual(self.lib.xo_dvd_read_audio_many(5, 1, None), DVD_REFUSED)
        bench.drive.audio_bad = {7}
        self.assertEqual(self.lib.xo_dvd_read_audio_many(5, 4, room), DVD_REFUSED)

    def test_b_stops_a_track_and_a_read_error_gives_everything_back(self):
        disc = AudioDisc([ONE, TWO])
        bench = self.bench(disc)
        bench.confirm("Piste 02.cda")
        bench.press(A)
        code, stopped, path = bench.copy(stop_at=1)
        self.assertEqual((code, stopped), (OK, 1))
        self.assertTrue(table_unchanged(bench.image, bench.before))
        self.assertIn("COPIE ARRETEE : RIEN N'EST RESTE SUR LE DISQUE DUR.", bench.lines())
        bench.drive.audio_bad = {50}
        bench.press(B)
        bench.confirm("Piste 02.cda")
        bench.press(A)
        code, stopped, path = bench.copy()
        self.assertEqual(code, DISC_ERROR)
        self.assertTrue(table_unchanged(bench.image, bench.before))
        self.assertIn("ERREUR DE LECTURE DU DISQUE", "".join(bench.lines()))

    def test_never_a_save_nor_a_folder_from_a_data_disc(self):
        image = IsoImage({"Chanson.mp3": SONG, "WIFI.SAV": bytes(512), "Dossier": {"x.txt": b"x"}}, joliet=True)
        bench = self.bench(image)
        for name in ("Dossier", "WIFI.SAV"):
            bench.select(name)
            self.assertNotIn("Y : COPIER", bench.lines()[-1], name)
            self.assertEqual(bench.press(Y), 0)
            self.assertEqual(bench.lines()[0], "FICHIERS DU DISQUE")
            for _ in range(len(bench.rows())):
                bench.press(UP)
        self.assertEqual(bench.hard.write_sectors, [])

    def test_the_names_a_copy_takes(self):
        disc = AudioDisc([ONE] * 3)
        bench = self.bench(disc)
        bench.confirm("Piste 03.cda")                                        # The entry is given once asked for.
        file = self.lib.xo_files_selected()
        name = ctypes.create_string_buffer(43)
        self.lib.xo_disk_copy_target(file, name)
        self.assertEqual((name.value, self.lib.xo_disk_copy_size(file)), (b"Piste 03.wav", 44 + len(ONE)))
        entry = FatEntry()
        entry.cluster, entry.size = 12, 2352
        self.lib.xo_disk_copy_target(ctypes.byref(entry), name)              # Two figures.
        self.assertEqual((name.value, self.lib.xo_disk_copy_size(ctypes.byref(entry))), (b"Piste 12.wav", 44 + 2352))
        self.lib.xo_disk_copy_target(None, name)
        self.assertEqual(name.value, b"")
        self.assertEqual(self.lib.xo_disk_copy_size(None), 0)

    def test_nothing_from_the_drive_but_reading(self):
        disc = AudioDisc([ONE, TWO])
        bench = self.bench(disc, audio_block=32768)
        bench.confirm("Piste 02.cda")
        bench.press(A)
        bench.copy()
        self.assertEqual(bench.drive.other_commands, [])
        self.assertTrue({p[0] for p in bench.drive.packets} <= {0x03, 0x12, 0x28, 0x43, 0xbe})
        self.assertTrue(all(command in (0xec, 0x24, 0x34) for command in bench.hard.commands))
        self.assertTrue(all(sector >= DATA_SECTOR for sector, _ in bench.hard.write_sectors))


# Rules taken out one at a time: each must be noticed.
FAULTS = [
    ("kernel/dvd.c", "more than 16 sectors of sound",
     "    if (!out || count < 1u || count > XO_DVD_RUN) return last.outcome = XO_DVD_REFUSED;     /* Nothing sent. */",
     "    if (!out || count < 1u) return last.outcome = XO_DVD_REFUSED;"),
    ("kernel/dvd.c", "the count of sound not sent", "                      0, 0, (u8)count, fields, 0, 0};",
     "                      0, 0, 1, fields, 0, 0};"),
    ("kernel/disk.c", "the WAV's rate wrong", "0x44, 0xac, 0, 0, 0x10, 0xb1, 2, 0, 4, 0, 16, 0,",
     "0x44, 0xac, 0, 0, 0x10, 0xb1, 0, 0, 4, 0, 16, 0,"),
    ("kernel/disk.c", "the sound's size not in the header", "    le32(h + 40, sound);", "    le32(h + 40, 0u);"),
    ("kernel/disk.c", "a cut sector read twice",
     "        if (!carry_held || carry_sector != sector) {                 /* A sector cut by a piece's end. */",
     "        if (1) {"),
    ("kernel/disk.c", "a refused run not read one at a time",
     "    if (count > 1u && code == XO_DVD_REFUSED && !changed_under()) {", "    if (0) {"),
    ("kernel/disk.c", "a changed disc not seen", "    if (changed_under()) return XO_DISK_DISC_CHANGED;\n", ""),
    ("kernel/disk.c", "a data track copied as sound", "        || toc.data[track - 1u])\n        return XO_DISK_COPY_REFUSED;",
     ")\n        return XO_DISK_COPY_REFUSED;"),
    ("kernel/disk.c", "B not obeyed on the disc",
     "    if (xo_dvd_report()->outcome == XO_DVD_STOPPED) {        /* B, while the drive made us wait. */",
     "    if (0) {"),
    ("kernel/disk.c", "the folders read over the disc",
     "    else if (source == XO_DISK_DISC && !mount_hard_in(&aside)) fs = &aside;    /* M105: the disc stays mounted. */",
     "    else if (source == XO_DISK_DISC && !mount_hard_in(&other)) fs = &other;"),
    ("kernel/files.c", "a track's folder not MUSIQUE",
     "    xo_disk_copy_target(&files.page[files.cursor], name);\n    return xo_disk_copy_folder(name);",
     "    return xo_disk_copy_folder(files.page[files.cursor].name);"),
    ("kernel/disk.c", "the tray's note kept after a fresh reading",
     "    renew = 0;          /* M106: read from its root now; a tray moved while nothing was mounted is no change. */\n",
     ""),
    ("kernel/disk.c", "a changed disc said as a refusal",
     "        return XO_DISK_DISC_CHANGED;                                    /* Said as it is (M106). */",
     "        return XO_DISK_COPY_REFUSED;"),
    ("kernel/files.c", "a track not offered for copying",
     "    return (xo_disk_source() == XO_DISK_KEY || xo_disk_source() == XO_DISK_DISC || hard) && !files.problem",
     "    return (xo_disk_source() == XO_DISK_KEY || hard) && !files.problem"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DiscCopyFaultTests(unittest.TestCase):
    def test_each_rule_taken_out_is_noticed(self):
        for path, name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(load_variant(path, old, new)), name)


if __name__ == "__main__":
    unittest.main()
