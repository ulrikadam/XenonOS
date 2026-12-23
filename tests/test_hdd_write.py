"""The writes the kernel makes to the hard disk (docs/DISQUE-DUR.md, the
writing series): the empty folder XENONOS (M88, step 2), the file
BONJOUR.TXT inside it, read back after (M89, step 3), and the four folders
IMAGES, MUSIQUE, VIDEOS and TEXTES inside it (M90, step 4a), each after a
confirmation on the screen of the hard disk's files; and the copy of a file
of the USB key into the folder of its kind (M92, step 4b), by pieces, B to
stop and everything given back (CopyTests: a simulated key and disk); since
M97, another folder of XENONOS chosen with X before the copy, and START
inside XENONOS to delete a file or an empty folder, or to move a file to
another folder of XENONOS (ChangeTests); since M109, to rename a file or a
folder, its new name typed on the keyboard of the screen; since M110, to
delete a folder and everything in it, counted and checked first.

DriverTests runs kernel/hdd.c alone on Windows x64 against the simulated
disk of tests/hdd_sim.py: the gate, the bounds of the data partition, the
command as libxenon sends it, the end of the write waited for and its state
read; each of these rules is then taken out (FAULTS) and must be noticed.
FlowTests runs the real browser, menu and kernel/disk.c: the button, the
confirmation, B that cancels, and the folder made, with the whole partition
compared byte by byte. FormTests checks that nothing else calls the writer.

Nothing here was observed on a console.
"""
import ctypes
import os
import re
import subprocess
import unittest
from pathlib import Path

from fat_image import FatImage
from hdd_sim import DATA_SECTOR, SECTOR, FatxImage, HardDisk
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo, PadState,
                          find_zig, load_renderer, screen_text, snapshot)
from test_fatx_write import (STAMP, TREE, chain, changes, entry_raw, full_root, only_bytes, only_ours, set_table,
                             table_unchanged, table_value)
from usb_sim import OHCI, Simulator, UsbKey

ROOT = Path(__file__).resolve().parents[1]
HDD_OK, ABSENT, TIMEOUT, REFUSED, UNSUPPORTED = range(5)
OK, FOLDER_FULL, WRITE_ERROR, STOPPED = 0, 11, 2, 23
TICK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)
UP, DOWN, START, A, B, X, Y = 0x0001, 0x0002, 0x0010, 0x1000, 0x2000, 0x4000, 0x8000
BOTH_KEYS = "A : OUVRIR  X : CREER LES DOSSIERS  Y : BONJOUR.TXT  B : RETOUR"
FOLDER_KEYS = "A : OUVRIR     X : CREER LES DOSSIERS     B : RETOUR"
TO_KEY_KEYS = "A : OUVRIR     Y : COPIER SUR LA CLE USB     B : RETOUR"     # V1.31.0: a file, the key there.
STANDARD = ["IMAGES", "MUSIQUE", "VIDEOS", "TEXTES"]
FILES = 5
READ8_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE8_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
DATA = bytes((i * 13 + 5) & 255 for i in range(SECTOR))
NOTE = b"Bonjour !\r\nCe fichier a ete ecrit par les essais.\r\n"


def action_number(name):
    text = (ROOT / "include/menu.h").read_text(encoding="utf-8")
    start = text.index("XO_ACTION_NONE")
    names = re.findall(r"XO_ACTION_[A-Z0-9_]+", text[start:text.index("};", start)])
    return names.index(name)


def screen_number(name):
    text = (ROOT / "include/menu.h").read_text(encoding="utf-8")
    start = text.index("XO_MENU_MAIN")
    names = re.findall(r"XO_MENU_[A-Z0-9_]+", text[start:text.index("};", start)])
    return names.index(name)


# ---- the driver alone

SHIM = r"""
typedef unsigned int u32;
typedef u32 (*read_fn)(u32);
typedef void (*write_fn)(u32, u32);
typedef void (*delay_fn)(u32);
static read_fn r8, r32;
static write_fn w8, w32;
static delay_fn wait_ms;
void xo_shim_hooks(void *a, void *b, void *c, void *d, void *e) {
    r8 = (read_fn)a; w8 = (write_fn)b; r32 = (read_fn)c; w32 = (write_fn)d; wait_ms = (delay_fn)e;
}
static u32 swap(u32 v) { return v >> 24 | (v >> 8 & 0xff00u) | (v << 8 & 0xff0000u) | v << 24; }
u32 xo_mmio_read8(u32 a) { return r8(a); }
void xo_mmio_write8(u32 a, u32 v) { w8(a, v); }
u32 xo_mmio_read32be(u32 a) { return swap(r32(a)); }
void xo_mmio_write32be(u32 a, u32 v) { w32(a, swap(v)); }
void xo_delay_ms(u32 ms) { wait_ms(ms); }
void *memset(void *to, int value, __SIZE_TYPE__ count) {
    unsigned char *p = to;
    while (count--) *p++ = (unsigned char)value;
    return to;
}
void *memcpy(void *to, const void *from, __SIZE_TYPE__ count) {
    unsigned char *p = to;
    const unsigned char *q = from;
    while (count--) *p++ = *q++;
    return to;
}
"""
_built = 0
EXPORTS = ("xo_shim_hooks", "xo_hdd_probe", "xo_hdd_read", "xo_hdd_write", "xo_hdd_write_gate", "xo_hdd_written",
           "xo_hdd_commands", "xo_hdd_waits", "xo_hdd_read_many", "xo_hdd_write_many")


def build_driver(change=None):
    global _built
    text = (ROOT / "kernel/hdd.c").read_text(encoding="utf-8")
    if change:
        assert text.count(change[0]) == 1, change[0]
        text = text.replace(*change)
    _built += 1
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    name = "hddw%d" % _built
    source, shim = out / (name + ".c"), out / "hddw_shim.c"
    source.write_text(text, encoding="utf-8", newline="\n")
    shim.write_text(SHIM, encoding="utf-8", newline="\n")
    objects = []
    for c in (source, shim):
        obj = out / (c.stem + ".obj")
        result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                                 "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall",
                                 "-Wextra", "-Wshadow", "-Werror", "-I", str(ROOT / "include"), "-c", str(c),
                                 "-o", str(obj)], capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = out / (name + ".dll")
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in EXPORTS), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for e in EXPORTS[1:]:
        getattr(lib, e).restype = ctypes.c_uint32
    lib.xo_hdd_write.argtypes = [ctypes.c_uint32, ctypes.c_char_p]
    lib.xo_hdd_read.argtypes = [ctypes.c_uint32, ctypes.c_void_p]
    lib.xo_hdd_write_gate.argtypes = [ctypes.c_uint32]
    lib.xo_hdd_write_gate.restype = None
    lib.xo_hdd_waits.argtypes = [ctypes.c_void_p]
    lib.xo_hdd_waits.restype = None
    lib.xo_hdd_read_many.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    lib.xo_hdd_write_many.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]
    return lib


class MiniSim:
    """The hard disk's registers only, and a clock that moves when the driver waits."""

    def __init__(self, image):
        self.time, self.writes8, self.writes32 = 0, [], []
        self.hard = HardDisk(self, image)
        R, W, D = (ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32),
                   ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32), ctypes.CFUNCTYPE(None, ctypes.c_uint32))
        self.hooks = (R(self.read8), W(self.write8), R(self.read32), W(self.write32), D(self.delay))

    def mine(self, address):
        return 0xea001300 <= address < 0xea001340

    def read8(self, address):
        return self.hard.read8(address & 0x3f) if self.mine(address) else 0xff

    def write8(self, address, value):
        self.writes8.append((address, value))
        if self.mine(address):
            self.hard.write8(address & 0x3f, value)

    def read32(self, address):
        return self.hard.read32() if address == 0xea001300 else 0xffffffff

    def write32(self, address, value):
        self.writes32.append((address, value))
        if address == 0xea001300:
            self.hard.write32(value)

    def delay(self, ms):
        self.time += ms


def driver_scenario(lib):
    image = FatxImage(TREE)
    sim = MiniSim(image)
    disk = sim.hard
    lib.xo_shim_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in sim.hooks))
    target = DATA_SECTOR + image.first_data + 5000 * image.per_cluster
    lib.xo_hdd_write_gate(0)
    if lib.xo_hdd_write(target, DATA) != REFUSED or sim.writes8 or sim.writes32:
        return "written, or something sent, with the gate closed"
    lib.xo_hdd_write_gate(1)
    for sector in (0, DATA_SECTOR - 1, disk.sectors, 0xffffffff):
        if lib.xo_hdd_write(sector, DATA) != REFUSED:
            return "sector %x outside the partition taken" % sector
    if disk.write_sectors or sim.writes32:
        return "a write command outside the partition"
    commands, written = lib.xo_hdd_commands(), lib.xo_hdd_written()
    disk.busy_ms = 300
    sim.writes8.clear()
    if lib.xo_hdd_write(target, DATA) != HDD_OK:
        return "not written"
    if sim.time < disk.free_at:
        return "the end of the write was not waited for"
    if image.data.get(target - DATA_SECTOR) != DATA or disk.outside:
        return "not the bytes given, or not where asked"
    if (lib.xo_hdd_commands(), lib.xo_hdd_written()) != (commands + 1, written + 1):
        return "the write not counted"
    address = [(a & 0xff, v) for a, v in sim.writes8][-10:]
    if address != [(2, 0), (3, target >> 24), (4, 0), (5, 0), (2, 1), (3, target & 255), (4, target >> 8 & 255),
                   (5, target >> 16 & 255), (6, 0xe0), (7, 0x34)]:
        return "not the address and command libxenon sends: %r" % address
    out = ctypes.create_string_buffer(SECTOR)
    if lib.xo_hdd_read(target, out) != HDD_OK or out.raw != DATA:
        return "not read back"
    if disk.write_sectors != [(target, 1)] or disk.data_writes != 128:
        return "more than one sector of 128 words"
    disk.fail_write = True
    if lib.xo_hdd_write(target + 1, DATA) != REFUSED:
        return "a sector the disk refused went unseen"
    disk.fail_write = False
    disk.stuck = True
    before = sim.time
    if lib.xo_hdd_write(target + 2, DATA) != TIMEOUT or sim.time - before > 25000:
        return "a stuck disk not given up in time"
    disk.stuck = False
    lib.xo_hdd_write_gate(0)
    sent = len(disk.write_sectors)
    if lib.xo_hdd_write(target + 3, DATA) != REFUSED or len(disk.write_sectors) != sent:
        return "the gate did not close"
    return None


def driver_scenario_many(lib):
    """M94: up to 32 sectors a command, behind the same gate, the whole run
    inside the data partition, a request counted for each sector."""
    image = FatxImage(TREE)
    sim = MiniSim(image)
    disk = sim.hard
    lib.xo_shim_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in sim.hooks))
    run = bytes((i * 7 + i // 512) & 255 for i in range(33 * SECTOR))       # One sector more than a run may carry.
    target = DATA_SECTOR + image.first_data + 6000 * image.per_cluster
    lib.xo_hdd_write_gate(0)
    if lib.xo_hdd_write_many(target, 32, run) != REFUSED or sim.writes8 or sim.writes32:
        return "several sectors written, or something sent, with the gate closed"
    lib.xo_hdd_write_gate(1)
    out = ctypes.create_string_buffer(32 * SECTOR)
    if lib.xo_hdd_read_many(DATA_SECTOR, 1, out) != HDD_OK:   # Probed and present before the refusals below.
        return "not read"
    for sector, count in ((target, 0), (target, 33), (DATA_SECTOR - 1, 2), (disk.sectors - 1, 2), (0xffffffff, 1)):
        if lib.xo_hdd_write_many(sector, count, run) != REFUSED:
            return "a run %x+%d taken" % (sector, count)
    if disk.write_sectors or sim.writes32:
        return "a write command for a run not wholly inside the partition"
    commands, written = lib.xo_hdd_commands(), lib.xo_hdd_written()
    disk.busy_ms = 2
    sim.writes8.clear()
    if lib.xo_hdd_write_many(target, 32, run) != HDD_OK:
        return "not written"
    if sim.time < disk.free_at:
        return "the end of the write was not waited for"
    if any(image.data.get(target - DATA_SECTOR + i) != run[i * SECTOR:(i + 1) * SECTOR] for i in range(32)):
        return "not the bytes given, or not where asked"
    if (lib.xo_hdd_commands(), lib.xo_hdd_written()) != (commands + 32, written + 32):
        return "not counted a request a sector"
    address = [(a & 0xff, v) for a, v in sim.writes8][-10:]
    if address != [(2, 0), (3, target >> 24), (4, 0), (5, 0), (2, 32), (3, target & 255), (4, target >> 8 & 255),
                   (5, target >> 16 & 255), (6, 0xe0), (7, 0x34)]:
        return "not the address and count libxenon sends: %r" % address
    if disk.write_sectors != [(target, 32)] or disk.data_writes != 32 * 128 or disk.outside:
        return "not one command of 32 sectors"
    if lib.xo_hdd_read_many(target, 32, out) != HDD_OK or out.raw != run[:32 * SECTOR]:
        return "not read back"
    disk.fail_write = True
    if lib.xo_hdd_write_many(target + 32, 32, run) != REFUSED:
        return "a run the disk refused went unseen"
    disk.fail_write = False
    lib.xo_hdd_write_gate(0)
    if lib.xo_hdd_write_many(target, 2, run) != REFUSED:
        return "the gate did not close"
    return None


DRIVER_FAULTS = [
    ("the gate not looked at", "    if (!gate || !data) return XO_HDD_REFUSED;                       /* Nothing sent. */",
     "    if ((!gate && 0) || !data) return XO_HDD_REFUSED;"),
    ("the gate not looked at, several sectors",
     "    if (!gate || !data) return XO_HDD_REFUSED;                       /* Nothing sent (M94). */",
     "    if ((!gate && 0) || !data) return XO_HDD_REFUSED;"),
    ("the run's end not checked",
     "    if (sector < XO_FATX_DATA_SECTOR || sector >= last.sectors || count > last.sectors - sector)\n",
     "    if (sector < XO_FATX_DATA_SECTOR || sector >= last.sectors)\n"),
    ("a run counted once", "    commands += count;                      /* The disk may raise a request for each sector. */\n"
     "    xo_mmio_write8(COMMAND, 0x34);", "    ++commands;\n    xo_mmio_write8(COMMAND, 0x34);"),
    ("more than 32 sectors", "    if (!count || count > MANY_MOST) return XO_HDD_REFUSED;\n    if (!last.present && xo_hdd_probe()) return last.outcome;\n"
     "    if (sector < XO_FATX_DATA_SECTOR", "    if (!count) return XO_HDD_REFUSED;\n    if (!last.present && xo_hdd_probe()) return last.outcome;\n"
     "    if (sector < XO_FATX_DATA_SECTOR"),
    ("below the partition",
     "    if (sector < XO_FATX_DATA_SECTOR || sector >= last.sectors) return last.outcome = XO_HDD_REFUSED;",
     "    if (sector >= last.sectors) return last.outcome = XO_HDD_REFUSED;"),
    ("beyond the end",
     "    if (sector < XO_FATX_DATA_SECTOR || sector >= last.sectors) return last.outcome = XO_HDD_REFUSED;",
     "    if (sector < XO_FATX_DATA_SECTOR) return last.outcome = XO_HDD_REFUSED;"),
    ("the data asked for not waited",
     "    /* As libxenon: the disk asks for the data, then takes it a word at a time. */\n"
     "    if (wait(BUSY | REQUEST, REQUEST, 10000)) return last.outcome = XO_HDD_TIMEOUT;\n",
     "    /* As libxenon: the disk asks for the data, then takes it a word at a time. */\n"),
    ("the end not waited for",
     "    /* Then, more than libxenon: the end of the write waited for, and its state read. */\n"
     "    if (wait(BUSY, 0, 10000)) return last.outcome = XO_HDD_TIMEOUT;\n",
     "    /* Then, more than libxenon: the end of the write waited for, and its state read. */\n"),
    ("its state not read",
     "    if (xo_mmio_read8(STATUS) & (FAILED | FAULT)) {\n        last.error = xo_mmio_read8(ERROR);\n"
     "        return last.outcome = XO_HDD_REFUSED;\n    }\n    ++written;", "    ++written;"),
    ("the write not counted", "    ++commands;\n    xo_mmio_write8(COMMAND, 0x34);", "    xo_mmio_write8(COMMAND, 0x34);"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DriverTests(unittest.TestCase):
    def test_the_gate_the_bounds_and_the_command(self):
        self.assertIsNone(driver_scenario(build_driver()))

    def test_several_sectors_a_command(self):
        self.assertIsNone(driver_scenario_many(build_driver()))

    def test_the_waits_are_counted(self):
        """M93: a disk that answers at once costs no pause; a slow one is waited
        for SPINS states first, then by milliseconds, and it shows."""
        lib = build_driver()
        image = FatxImage(TREE)
        sim = MiniSim(image)
        lib.xo_shim_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in sim.hooks))
        counts = (ctypes.c_uint32 * 3)()
        out = ctypes.create_string_buffer(SECTOR)
        self.assertEqual(lib.xo_hdd_read(DATA_SECTOR, out), HDD_OK)
        lib.xo_hdd_waits(counts)
        self.assertEqual((counts[0] >= 3, counts[1] == counts[0], counts[2]), (True, True, 0))
        before = list(counts)
        sim.hard.busy_ms = 30
        self.assertEqual(lib.xo_hdd_read(DATA_SECTOR, out), HDD_OK)
        lib.xo_hdd_waits(counts)
        self.assertGreaterEqual(counts[1] - before[1], 20000)              # SPINS before the first pause.
        self.assertTrue(25 <= counts[2] - before[2] <= 35)                 # Then the milliseconds of the disk.
        self.assertIn("#define SPINS 20000u", (ROOT / "kernel/hdd.c").read_text(encoding="utf-8"))

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in DRIVER_FAULTS:
            lib = build_driver(change)
            self.assertIsNotNone(driver_scenario(lib) or driver_scenario_many(lib), name)


# ---- the browser, the menu and kernel/disk.c

@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FlowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.home_action = action_number("XO_ACTION_HDD_HOME")
        cls.note_action = action_number("XO_ACTION_HDD_NOTE")
        cls.folders_action = action_number("XO_ACTION_HDD_FOLDERS")

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        # V1.86.0: these tests see the key whole (Réglages › Personnalisation › Fichiers système : affichés).
        self.lib.xo_menu_set_system_files(1)
        self.addCleanup(self.lib.xo_menu_set_system_files, 0)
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
        self.lib.xo_hdd_write_gate(0)

    def tearDown(self):
        self.lib.xo_hdd_write_gate(0)
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(0)
        touched = self.sim.reads8 + [a for a, _ in self.sim.writes8] + self.sim.reads + [a for a, _, _ in self.sim.writes]
        self.assertFalse([hex(a) for a in touched if 0xea001200 <= a < 0xea001300])     # The disc drive: never.
        if self.sim.hard:
            self.assertTrue(all(command in (0xec, 0x24, 0x34) for command in self.sim.hard.commands))
            self.assertFalse(self.sim.hard.outside)
            self.assertTrue(all(sector >= DATA_SECTOR and 1 <= count <= 32 for sector, count in self.sim.hard.write_sectors))

    def disk(self, image):
        self.sim.hard = HardDisk(self.sim, image)
        return self.sim.hard

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def open_hard(self):
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "FICHIERS DU DISQUE DUR")
        self.assertIn("> FICHIERS DU DISQUE DUR", self.lines())
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    def make(self):
        """What kernel/main.c does for the action (hdd_home)."""
        written = ctypes.c_uint32()
        code = self.lib.xo_disk_make_home(STAMP, ctypes.byref(written))
        self.lib.xo_files_after_home(code, written.value)
        return code, written.value

    def note(self):
        """What kernel/main.c does for the action (hdd_note)."""
        written, same = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_disk_make_note(STAMP, NOTE, len(NOTE), ctypes.byref(written), ctypes.byref(same))
        self.lib.xo_files_after_note(code, written.value, same.value)
        return code, written.value, same.value

    def rows(self):
        return [line[2:50].rstrip() for line in self.lines() if line[:2] in ("> ", "  ") and len(line) > 50]

    def enter(self, name):
        for _ in range(self.rows().index(name)):
            self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : " + name)

    def go_home(self, image):
        """XENONOS made through the menu (M88), then entered."""
        self.open_hard()
        self.press(Y)
        self.press(A)
        self.assertEqual(self.make(), (OK, image.per_cluster + 2))
        self.press(B)
        self.enter("XENONOS")

    def test_the_button_and_b_that_cancels(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.open_hard()
        self.assertEqual(self.lines()[-1], "A : OUVRIR     Y : CREER XENONOS     B : RETOUR")
        before = dict(image.data)
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LE DISQUE DUR ?")
        self.assertIn("NI CONTENT, NI TES PROFILS, NI TES SAUVEGARDES.", self.lines())
        self.assertEqual(self.lines()[-1], "A : ECRIRE     B : ANNULER")
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lines()[0], "DISQUE DUR INTERNE (LECTURE SEULE)")
        self.press(DOWN)
        self.press(A)                                               # Into Content: no Y there.
        self.assertEqual(self.lines()[1], "DOSSIER : Content")
        self.assertEqual(self.lines()[-1], "A : OUVRIR     B : RETOUR")
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[1], "DOSSIER : Content")
        self.assertEqual((changes(before, image.data), disk.write_sectors, disk.data_writes), ([], [], 0))

    def test_the_folder_made_and_nothing_else(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.open_hard()
        before = dict(image.data)
        self.press(Y)
        self.assertEqual(self.press(A), self.home_action)
        self.assertEqual(disk.write_sectors, [])                    # The menu itself writes nothing.
        self.assertEqual(self.make(), (OK, image.per_cluster + 2))
        self.assertIn("DOSSIER XENONOS CREE.", self.lines())
        self.assertIn("SECTEURS ECRITS : %d" % (image.per_cluster + 2), self.lines())
        slot = image.find(1, "XENONOS")
        first = int.from_bytes(entry_raw(image, slot)[0x2c:0x30], "big")
        self.assertTrue(only_ours(image, before, slot, chain(image, first)))
        self.assertEqual(entry_raw(image, slot)[0x34:0x40], STAMP.to_bytes(4, "big") * 3)
        self.assertEqual(len(disk.write_sectors), image.per_cluster + 2)
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)       # The gate is closed again.
        self.assertEqual(len(disk.write_sectors), image.per_cluster + 2)
        self.press(B)
        self.assertIn("XENONOS", [line[2:50].rstrip() for line in self.lines() if line[:2] in ("> ", "  ")])
        self.assertEqual(self.lines()[-1], TO_KEY_KEYS)             # V1.31.0: no Y for XENONOS any more.
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LA CLE USB ?")  # The file under the cursor onto the key.

    def test_already_there_in_another_case(self):
        tree = dict(TREE)
        tree["xenonos"] = {}
        self.disk(FatxImage(tree))
        self.open_hard()
        self.assertEqual(self.lines()[-1], TO_KEY_KEYS)             # V1.31.0: no Y for XENONOS.
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LA CLE USB ?")

    def test_a_full_root_changes_nothing(self):
        image = full_root()
        self.disk(image)
        self.open_hard()
        before = dict(image.data)
        self.press(Y)
        self.press(A)
        self.assertEqual(self.make(), (FOLDER_FULL, 0))
        self.assertIn("LE DOSSIER EST PLEIN (CODE 11).", self.lines())
        self.assertEqual(changes(before, image.data), [])

    def test_a_disk_that_refuses_changes_nothing(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.open_hard()
        before = dict(image.data)
        disk.fail_write = True
        self.press(Y)
        self.press(A)
        self.assertEqual(self.make(), (WRITE_ERROR, 0))
        self.assertIn("LE DISQUE DUR A REFUSE OU MAL GARDE UNE ECRITURE (CODE 2).", self.lines())
        self.assertEqual(changes(before, image.data), [])


    # ---- BONJOUR.TXT (M89)
    def test_the_note_written_and_read_back(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.go_home(image)
        self.assertIn("  (DOSSIER VIDE)", self.lines())
        self.assertEqual(self.lines()[-1], BOTH_KEYS)
        before, sent = dict(image.data), len(disk.write_sectors)
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LE DISQUE DUR ?")
        self.assertIn("XENONOS VA ECRIRE UN PETIT FICHIER TEXTE, BONJOUR.TXT,", self.lines())
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lines()[1], "DOSSIER : XENONOS")
        self.assertEqual((changes(before, image.data), len(disk.write_sectors)), ([], sent))
        self.press(Y)
        self.assertEqual(self.press(A), self.note_action)
        self.assertEqual(len(disk.write_sectors), sent)             # The menu itself writes nothing.
        self.assertEqual(self.note(), (OK, image.per_cluster + 2, 1))
        self.assertIn("BONJOUR.TXT ECRIT ET RELU IDENTIQUE.", self.lines())
        self.assertIn("SECTEURS ECRITS : %d" % (image.per_cluster + 2), self.lines())
        home = int.from_bytes(entry_raw(image, image.find(1, "XENONOS"))[0x2c:0x30], "big")
        slot = image.find(home, "BONJOUR.TXT")
        raw = entry_raw(image, slot)
        self.assertEqual((raw[1], int.from_bytes(raw[0x30:0x34], "big")), (0, len(NOTE)))
        self.assertTrue(only_ours(image, before, slot, chain(image, int.from_bytes(raw[0x2c:0x30], "big"))))
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)       # The gate is closed again.
        self.press(B)
        self.assertEqual(self.rows(), ["BONJOUR.TXT"])
        self.assertEqual(self.lines()[-1], FOLDER_KEYS)             # The folders still to make (M90).
        self.press(A)
        self.assertEqual(self.lines(), ["BONJOUR.TXT", "TAILLE : %d OCTETS" % len(NOTE), "Bonjour !",
                                        "Ce fichier a ete ecrit par les essais.", "B : RETOUR"])
        self.press(B)
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LA CLE USB ?")  # V1.31.0: BONJOUR.TXT onto the key, not again.

    def test_the_note_already_there(self):
        tree = dict(TREE)
        tree["XENONOS"] = {"bonjour.txt": b"deja la"}
        self.disk(FatxImage(tree))
        self.open_hard()
        self.assertEqual(self.lines()[-1], TO_KEY_KEYS)
        self.enter("XENONOS")
        self.assertEqual(self.lines()[-1], FOLDER_KEYS)
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LA CLE USB ?")  # V1.31.0: the file onto the key, no note.

    def test_no_note_elsewhere(self):
        self.disk(FatxImage(TREE))
        self.open_hard()
        self.enter("Cache")
        self.assertEqual(self.lines()[-1], "A : OUVRIR     B : RETOUR")
        self.assertEqual((self.press(Y), self.press(X)), (0, 0))
        self.assertEqual(self.lines()[1], "DOSSIER : Cache")

    def test_the_note_on_a_disk_that_refuses(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.go_home(image)
        before = dict(image.data)
        disk.fail_write = True
        self.press(Y)
        self.press(A)
        self.assertEqual(self.note(), (WRITE_ERROR, 0, 0))
        self.assertIn("LE DISQUE DUR A REFUSE OU MAL GARDE UNE ECRITURE (CODE 2).", self.lines())
        self.assertEqual(changes(before, image.data), [])


    # ---- IMAGES, MUSIQUE, VIDEOS, TEXTES (M90)
    def folders(self):
        """What kernel/main.c does for the action (hdd_folders)."""
        written, made, already = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_disk_make_folders(STAMP, ctypes.byref(written), ctypes.byref(made), ctypes.byref(already))
        self.lib.xo_files_after_folders(code, written.value, made.value, already.value)
        return code, written.value, made.value, already.value

    def only_ours_many(self, image, before, home, names):
        """only_ours, for several new entries of one folder and their clusters."""
        slots, clusters = [], []
        for name in names:
            slot = image.find(home, name)
            slots.append(slot)
            clusters += chain(image, int.from_bytes(entry_raw(image, slot)[0x2c:0x30], "big"))
        size, own = (4 if image.wide else 2), set(clusters)
        for s, i in changes(before, image.data):
            if any(s == slot[0] and slot[1] <= i < slot[1] + 64 for slot in slots):
                continue
            if s >= image.first_data and (s - image.first_data) // image.per_cluster + 1 in own:
                continue
            if 8 <= s < image.first_data and ((s - 8) * SECTOR + i) // size in own:
                continue
            return False
        return True

    def test_the_four_folders_made(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.go_home(image)
        before, sent = dict(image.data), len(disk.write_sectors)
        self.assertEqual(self.press(X), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LE DISQUE DUR ?")
        self.assertIn("VIDES IMAGES, MUSIQUE, VIDEOS ET TEXTES : CEUX QUI N'Y", self.lines())
        self.assertEqual(self.press(B), 0)
        self.assertEqual((changes(before, image.data), len(disk.write_sectors)), ([], sent))
        self.press(X)
        self.assertEqual(self.press(A), self.folders_action)
        self.assertEqual(len(disk.write_sectors), sent)             # The menu itself writes nothing.
        self.assertEqual(self.folders(), (OK, 4 * (image.per_cluster + 2), 4, 0))
        self.assertIn("DOSSIERS CREES : 4, DEJA LA : 0.", self.lines())
        home = int.from_bytes(entry_raw(image, image.find(1, "XENONOS"))[0x2c:0x30], "big")
        self.assertTrue(self.only_ours_many(image, before, home, STANDARD))
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)       # The gate is closed again.
        self.press(B)
        self.assertEqual(self.rows(), STANDARD)
        self.assertEqual(self.lines()[-1], "A : OUVRIR     Y : ECRIRE BONJOUR.TXT     B : RETOUR")
        self.assertEqual(self.press(X), 0)
        self.enter("MUSIQUE")
        self.assertIn("  (DOSSIER VIDE)", self.lines())
        self.assertEqual(self.lines()[-1], "A : OUVRIR     B : RETOUR")

    def media(self):
        """V1.28.0: A on a card of Multimédia, then what kernel/main.c does: where the kind is, then open it."""
        self.assertEqual(self.press(A), 87)                            # XO_ACTION_MEDIA_PLACES
        kind = self.lib.xo_menu_media_kind()
        places = self.lib.xo_files_media_places(kind)
        self.assertNotEqual(places, 3)                                  # No key here: never both.
        self.lib.xo_menu_files()
        self.lib.xo_files_open_media(kind, 2 if places == 2 else 1)

    def test_multimedia_opens_xenonos_folders(self):
        # M125: Multimédia's Images, Musique and Vidéos open the browser in XENONOS's folder (any case);
        # B there goes straight back to the section; a folder not there yet says so. Read only.
        tree = dict(TREE)
        tree["XENONOS"] = {"IMAGES": {"MIRE.PNG": b"\x89PNG", "vacances": {"a.txt": b"a"}}, "musique": {"a.wav": b"RIFF"}}
        image = FatxImage(tree)
        disk = self.disk(image)
        before = dict(image.data)
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "IMAGES DU DISQUE DUR ET DE LA CLE")
        self.media()
        self.assertEqual(self.lib.xo_menu_screen(), FILES)
        self.assertEqual(self.lines()[1], "DOSSIER : IMAGES")
        self.assertEqual(sorted(self.rows()), ["MIRE.PNG", "vacances"])
        self.enter("vacances")                                      # Below it, B goes up first.
        self.press(B)
        self.assertEqual(self.lines()[1], "DOSSIER : IMAGES")
        self.press(B)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()), (0, 3, 0))
        menu_goto(self.press, self.lines, "MUSIQUE DU DISQUE DUR ET DE LA CLE")
        self.media()
        self.assertEqual(self.lines()[1], "DOSSIER : musique")
        self.press(B)
        menu_goto(self.press, self.lines, "VIDEOS DU DISQUE DUR ET DE LA CLE")
        self.media()
        self.assertEqual(self.lines()[0], "DOSSIER INTROUVABLE")
        self.assertIn("LE DOSSIER XENONOS/VIDEOS N'EXISTE PAS ENCORE SUR LE DISQUE DUR.", self.lines())
        self.assertIn("NI SUR LA CLE USB : VIDEO, VIDEOS OU FILMS", self.lines())       # V1.28.0: nor on the key.
        self.assertEqual(self.press(Y), 0)                          # Nothing to write from there.
        self.press(B)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (0, 2))
        self.assertEqual((changes(before, image.data), disk.write_sectors, disk.data_writes), ([], [], 0))

    def test_those_already_there_are_left_alone(self):
        tree = dict(TREE)
        tree["XENONOS"] = {"musique": {"a.wav": b"RIFF"}, "TEXTES": {}, "IMAGES": b"un fichier"}
        image = FatxImage(tree)
        self.disk(image)
        self.open_hard()
        self.enter("XENONOS")
        self.assertEqual(self.lines()[-1], BOTH_KEYS)
        before = dict(image.data)
        self.press(X)
        self.press(A)
        self.assertEqual(self.folders(), (OK, image.per_cluster + 2, 1, 3))
        self.assertIn("DOSSIERS CREES : 1, DEJA LA : 3.", self.lines())
        home = int.from_bytes(entry_raw(image, image.find(1, "XENONOS"))[0x2c:0x30], "big")
        self.assertTrue(self.only_ours_many(image, before, home, ["VIDEOS"]))

    def test_the_four_folders_on_a_disk_that_refuses(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.go_home(image)
        before = dict(image.data)
        disk.fail_write = True
        self.press(X)
        self.press(A)
        self.assertEqual(self.folders(), (WRITE_ERROR, 0, 0, 0))
        self.assertIn("LE DISQUE DUR A REFUSE OU MAL GARDE UNE ECRITURE (CODE 2).", self.lines())
        self.assertEqual(changes(before, image.data), [])

    def test_no_folders_at_the_root(self):
        self.disk(FatxImage(TREE))
        self.open_hard()
        self.assertEqual(self.press(X), 0)
        self.assertEqual(self.lines()[0], "DISQUE DUR INTERNE (LECTURE SEULE)")


# ---- the copy from the USB key (M92)

PHOTO = bytes((i * 3) & 255 for i in range(40000))
FILM = bytes((i * 29 + i // 777) & 255 for i in range(11 * 65536 + 4321))
KEY_TREE = {"dossier": {"x.txt": b"x"}, "FILM.MP4": FILM, "Ma photo (1).JPG": PHOTO, "WIFI.SAV": bytes(512),
            "\u00e9t\u00e9.txt": b"Une note de la cle.\r\n", "PROG.BIN": bytes(100)}
HOME_TREE = dict(TREE)
HOME_TREE["XENONOS"] = {"IMAGES": {}, "MUSIQUE": {}, "VIDEOS": {}, "TEXTES": {}}
READ_ONLY = {0x00, 0x03, 0x12, 0x25, 0x28}                 # The key: never a write command.
TICK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)
COPY_KEYS = "A : OUVRIR     Y : COPIER SUR LE DISQUE DUR     B : RETOUR"
# M95: the kinds of kernel/disk.c, as the user asked for many.
KINDS_IMAGES = ['BMP', 'PNG', 'JPG', 'JPEG', 'JFIF', 'GIF', 'TIF', 'TIFF', 'WEBP', 'HEIC', 'HEIF', 'AVIF', 'ICO', 'TGA', 'PSD', 'SVG', 'RAW', 'DNG', 'CR2', 'CR3', 'NEF', 'ARW', 'ORF', 'RW2', 'PCX', 'PPM', 'PGM', 'XCF']
KINDS_SOUNDS = ['WAV', 'MP3', 'WMA', 'OGG', 'OGA', 'FLAC', 'M4A', 'M4B', 'AAC', 'OPUS', 'AIFF', 'AIF', 'ALAC', 'APE', 'WV', 'MKA', 'MID', 'MIDI', 'AC3', 'DTS', 'AMR', 'AU', 'MP2', 'MPC', 'XM', 'MOD', 'S3M', 'IT', 'VGM', 'SPC', 'NSF']
KINDS_VIDEOS = ['MP4', 'M4V', 'AVI', 'MKV', 'WEBM', 'WMV', 'MOV', 'QT', 'MPG', 'MPEG', 'M2V', 'VOB', 'TS', 'M2TS', 'MTS', 'FLV', 'F4V', '3GP', '3G2', 'OGV', 'DIVX', 'XVID', 'ASF', 'RM', 'RMVB', 'DV']
KINDS_TEXTS = ['TXT', 'LOG', 'INI', 'CFG', 'CONF', 'CSV', 'TSV', 'MD', 'NFO', 'DIZ', 'JSON', 'XML', 'YAML', 'YML', 'HTML', 'HTM', 'RTF', 'PDF', 'DOC', 'DOCX', 'ODT', 'SRT', 'SUB', 'ASS', 'SSA', 'VTT', 'TEX', 'EPUB']


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CopyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.copy_action = action_number("XO_ACTION_HDD_COPY")

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        # V1.86.0: these tests see the key whole (Réglages › Personnalisation › Fichiers système : affichés).
        self.lib.xo_menu_set_system_files(1)
        self.addCleanup(self.lib.xo_menu_set_system_files, 0)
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
        self.lib.xo_hdd_write_gate(0)
        self.keys = []

    def tearDown(self):
        self.lib.xo_hdd_write_gate(0)
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(0)
        for key in self.keys:
            self.assertLessEqual(set(key.opcodes), READ_ONLY)
        if self.sim.hard:
            self.assertTrue(all(command in (0xec, 0x24, 0x34) for command in self.sim.hard.commands))
            self.assertFalse(self.sim.hard.outside)
            self.assertTrue(all(sector >= DATA_SECTOR and 1 <= count <= 32 for sector, count in self.sim.hard.write_sectors))

    def start(self, home=HOME_TREE, key=KEY_TREE):
        self.image = FatxImage(home)
        self.disk = HardDisk(self.sim, self.image)
        self.sim.hard = self.disk
        usb = UsbKey(FatImage(key, sectors_per_cluster=8, clusters=2048))
        self.keys.append(usb)
        self.sim.devices[OHCI[1]].plug(1, usb)
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_usb_poll()
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "FICHIERS DE LA CLE USB")
        self.press(A)
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")
        self.before = dict(self.image.data)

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
        self.assertTrue([line for line in self.lines() if line.startswith("> " + name)])

    def folder_cluster(self, path):
        cluster = self.image.root
        for part in path.split("/"):
            cluster = int.from_bytes(entry_raw(self.image, self.image.find(cluster, part))[0x2c:0x30], "big")
        return cluster

    def content(self, folder, name):
        raw = entry_raw(self.image, self.image.find(self.folder_cluster(folder), name))
        size, first = int.from_bytes(raw[0x30:0x34], "big"), int.from_bytes(raw[0x2c:0x30], "big")
        data = b""
        for c in chain(self.image, first) if first else []:
            for s in range(self.image.per_cluster):
                data += self.image.data.get(self.image.cluster_sector(c) + s, bytes(SECTOR))
        return data[:size]

    def copy(self, stop_at=None, fail_key_at=None):
        """What kernel/main.c does for the action (hdd_copy)."""
        file = self.lib.xo_files_selected()
        entry = FatEntry.from_address(file)
        name = ctypes.create_string_buffer(43)
        self.lib.xo_disk_copy_name(entry.name, name)
        folder = self.lib.xo_files_copy_folder().decode("latin-1")         # Chosen with X, or by its kind (M97).
        path = "XENONOS/" + (folder + "/" if folder else "") + name.value.decode("ascii")
        self.calls = []

        def tick(done, size):
            self.calls.append((done, size))
            if fail_key_at and len(self.calls) == fail_key_at:
                self.keys[0].bad_reads = 1000
            return 1 if stop_at and len(self.calls) >= stop_at else 0
        self.tick = TICK(tick)
        written, stopped = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_disk_copy(file, path.encode("ascii"), STAMP, ctypes.cast(self.tick, ctypes.c_void_p),
                                     ctypes.byref(written), ctypes.byref(stopped))
        self.lib.xo_files_after_copy(code, written.value, stopped.value)
        return code, written.value, stopped.value, path

    def confirm(self, name):
        self.select(name)
        self.assertEqual(self.lines()[-1], COPY_KEYS)
        self.assertEqual(self.press(Y), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LE DISQUE DUR ?")
        self.assertEqual(self.press(A), self.copy_action)
        self.assertEqual(self.disk.write_sectors, [])                 # The menu itself writes nothing.

    def test_y_on_a_file_and_b_that_cancels(self):
        self.start()
        self.select("Ma photo (1).JPG")
        self.assertEqual(self.lines()[-1], COPY_KEYS)
        self.press(Y)
        lines = self.lines()
        self.assertEqual(lines[0], "ECRIRE SUR LE DISQUE DUR ?")
        for line in ("NOM : Ma photo (1).JPG", "DOSSIER : XENONOS/IMAGES", "TAILLE : 40000 OCTETS"):
            self.assertIn(line, lines)
        self.assertEqual(lines[-1], "A : COPIER     X : AUTRE DOSSIER     B : ANNULER")
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")
        self.assertEqual((changes(self.before, self.image.data), self.disk.write_sectors), ([], []))

    def test_never_a_folder_nor_a_save(self):
        self.start()
        for name in ("dossier", "WIFI.SAV"):
            self.select(name)
            self.assertEqual(self.lines()[-1], "A : OUVRIR     B : RETOUR")
            self.assertEqual(self.press(Y), 0)
            self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")
            for _ in range(len(self.rows())):
                self.press(0x0001)                                  # Back to the top.
        self.assertEqual((self.lib.xo_disk_copy_allowed(b"wifi.sav"), self.lib.xo_disk_copy_allowed(b"a.txt")), (0, 1))
        self.assertEqual(self.disk.write_sectors, [])

    def test_a_photo_copied(self):
        self.start()
        self.confirm("Ma photo (1).JPG")
        clusters = -(-len(PHOTO) // (self.image.per_cluster * SECTOR))
        code, written, stopped, path = self.copy()
        self.assertEqual((code, stopped, path), (OK, 0, "XENONOS/IMAGES/Ma photo (1).JPG"))
        self.assertEqual(written, clusters * self.image.per_cluster + clusters + 1)
        self.assertIn("COPIE FAITE.", self.lines())
        self.assertEqual(self.content("XENONOS/IMAGES", "Ma photo (1).JPG"), PHOTO)
        slot = self.image.find(self.folder_cluster("XENONOS/IMAGES"), "Ma photo (1).JPG")
        first = int.from_bytes(entry_raw(self.image, slot)[0x2c:0x30], "big")
        self.assertTrue(only_ours(self.image, self.before, slot, chain(self.image, first)))
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)       # The gate is closed again.

    def test_a_film_by_pieces(self):
        self.start()
        self.confirm("FILM.MP4")
        code, written, stopped, path = self.copy()
        self.assertEqual((code, stopped, path), (OK, 0, "XENONOS/VIDEOS/FILM.MP4"))
        self.assertEqual(self.content("XENONOS/VIDEOS", "FILM.MP4"), FILM)
        self.assertIn(32, [count for _, count in self.disk.write_sectors])     # A whole cluster a command (M94).
        self.assertEqual(len(self.calls), -(-len(FILM) // 65536))
        self.assertEqual(self.calls[-1], (len(FILM), len(FILM)))
        self.assertTrue(all(a[0] < b[0] for a, b in zip(self.calls, self.calls[1:])))

    def test_b_gives_everything_back(self):
        self.start()
        self.confirm("FILM.MP4")
        code, written, stopped, path = self.copy(stop_at=5)
        self.assertEqual((code, stopped), (OK, 1))
        self.assertGreater(written, 0)
        self.assertIn("COPIE ARRETEE : RIEN N'EST RESTE SUR LE DISQUE DUR.", self.lines())
        self.assertTrue(table_unchanged(self.image, self.before))
        with self.assertRaises(KeyError):
            self.image.find(self.folder_cluster("XENONOS/VIDEOS"), "FILM.MP4")

    def test_a_key_that_fails_midway(self):
        self.start()
        self.confirm("FILM.MP4")
        code, written, stopped, path = self.copy(fail_key_at=3)
        self.assertEqual((code, stopped), (100, 0))
        self.assertIn("ERREUR DE LECTURE DE LA CLE USB (CODE 100).", self.lines())
        self.assertTrue(table_unchanged(self.image, self.before))

    def test_names_on_the_hard_disk(self):
        name = ctypes.create_string_buffer(43)
        for given, expected in (("Ma photo (1).JPG", "Ma photo (1).JPG"), ("?t?.txt", "_t_.txt"),
                                # 63 letters at most: what the key's reader keeps of a long name.
                                ("Un nom de fichier beaucoup trop long pour le disque dur.TXT",
                                 "Un nom de fichier beaucoup trop long p.TXT"),
                                (".cache", "_cache"), ("fin.", "fin_"), ("a:b*c.bin", "a_b_c.bin"), ("", "FICHIER")):
            self.lib.xo_disk_copy_name(given.encode("ascii"), name)
            self.assertEqual(name.value.decode("ascii"), expected, given)
            self.assertLessEqual(len(name.value), 42)
        for given, folder in (("x.jpeg", "IMAGES"), ("x.Mp3", "MUSIQUE"), ("x.mkv", "VIDEOS"), ("x.md", "TEXTES"),
                              ("x.xoa", ""), ("JPG", ""), ("chanson.m4a", "MUSIQUE"), ("x.mp4.txt", "TEXTES"),
                              ("x.tar.gz", ""), ("x.iso", ""), ("x.zip", ""), ("x.sav", "")):
            self.assertEqual(self.lib.xo_disk_copy_folder(given.encode("ascii")).decode("ascii"), folder, given)
        # M95: every kind of the lists, in any case.
        for folder, kinds in (("IMAGES", KINDS_IMAGES), ("MUSIQUE", KINDS_SOUNDS), ("VIDEOS", KINDS_VIDEOS),
                              ("TEXTES", KINDS_TEXTS)):
            for kind in kinds:
                for name in ("a." + kind, "a." + kind.lower(), "Un nom (2)." + kind.capitalize()):
                    self.assertEqual(self.lib.xo_disk_copy_folder(name.encode("ascii")).decode("ascii"), folder, name)

    def test_an_accented_name(self):
        self.start()
        self.confirm("?t?.txt")
        code, written, stopped, path = self.copy()
        self.assertEqual((code, path), (OK, "XENONOS/TEXTES/_t_.txt"))
        self.assertEqual(self.content("XENONOS/TEXTES", "_t_.txt"), b"Une note de la cle.\r\n")

    def test_anything_else_goes_in_xenonos(self):
        self.start()
        self.confirm("PROG.BIN")
        code, written, stopped, path = self.copy()
        self.assertEqual((code, path), (OK, "XENONOS/PROG.BIN"))
        self.assertEqual(self.content("XENONOS", "PROG.BIN"), bytes(100))

    def test_a_name_already_there(self):
        home = dict(HOME_TREE)
        home["XENONOS"] = {"IMAGES": {"ma photo (1).jpg": b"autre"}, "MUSIQUE": {}, "VIDEOS": {}, "TEXTES": {}}
        self.start(home)
        self.confirm("Ma photo (1).JPG")
        self.assertEqual(self.copy()[:3], (8, 0, 0))
        self.assertIn("CE NOM EST DEJA PRIS (CODE 8).", self.lines())
        self.assertEqual(changes(self.before, self.image.data), [])

    def test_no_xenonos_on_the_disk(self):
        self.start(TREE)
        self.confirm("PROG.BIN")
        self.assertEqual(self.copy()[:3], (9, 0, 0))
        self.assertIn("DOSSIER XENONOS INTROUVABLE (CODE 9).", self.lines())
        self.assertEqual(changes(self.before, self.image.data), [])

    # ---- another folder chosen with X (M97)
    def chosen_rows(self):
        return [line for line in self.lines() if line[:2] in ("> ", "  ") and line[2:].startswith("XENONOS")]

    def test_another_folder_chosen(self):
        self.start()
        self.select("Ma photo (1).JPG")
        self.press(Y)
        self.assertEqual(self.press(X), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LE DISQUE DUR ?")
        self.assertIn("DANS QUEL DOSSIER COPIER CE FICHIER ?", self.lines())
        self.assertEqual(self.chosen_rows(), ["  XENONOS", "> XENONOS/IMAGES  (PREVU)", "  XENONOS/MUSIQUE",
                                              "  XENONOS/VIDEOS", "  XENONOS/TEXTES"])
        self.assertEqual(self.lines()[-1], "A : CHOISIR     B : RETOUR")
        self.assertEqual(self.disk.write_sectors, [])                 # The hard disk read, nothing written.
        self.press(DOWN)
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lines()[0], "ECRIRE SUR LE DISQUE DUR ?")
        self.assertIn("DOSSIER : XENONOS/MUSIQUE", self.lines())
        self.assertEqual(self.lines()[0:1] + self.lines()[-1:], ["ECRIRE SUR LE DISQUE DUR ?",
                                                                 "A : COPIER     X : AUTRE DOSSIER     B : ANNULER"])
        self.assertEqual(self.press(A), self.copy_action)
        self.assertEqual(self.disk.write_sectors, [])
        code, written, stopped, path = self.copy()
        self.assertEqual((code, stopped, path), (OK, 0, "XENONOS/MUSIQUE/Ma photo (1).JPG"))
        self.assertEqual(self.content("XENONOS/MUSIQUE", "Ma photo (1).JPG"), PHOTO)
        with self.assertRaises(KeyError):
            self.image.find(self.folder_cluster("XENONOS/IMAGES"), "Ma photo (1).JPG")
        slot = self.image.find(self.folder_cluster("XENONOS/MUSIQUE"), "Ma photo (1).JPG")
        first = int.from_bytes(entry_raw(self.image, slot)[0x2c:0x30], "big")
        self.assertTrue(only_ours(self.image, self.before, slot, chain(self.image, first)))

    def test_b_keeps_the_folder_and_xenonos_itself_chosen(self):
        self.start()
        self.select("PROG.BIN")
        self.press(Y)
        self.assertIn("DOSSIER : XENONOS", self.lines())
        self.press(X)
        self.assertEqual(self.chosen_rows()[0], "> XENONOS  (PREVU)")
        self.press(DOWN)
        self.assertEqual(self.press(B), 0)                            # Back, nothing chosen.
        self.assertEqual(self.lines()[0], "ECRIRE SUR LE DISQUE DUR ?")
        self.assertIn("DOSSIER : XENONOS", self.lines())
        self.press(X)
        self.press(UP)                                                # Round the list: the last.
        self.assertEqual(self.chosen_rows()[-1], "> XENONOS/TEXTES")
        self.press(A)
        self.assertIn("DOSSIER : XENONOS/TEXTES", self.lines())
        self.press(X)
        self.assertEqual(self.chosen_rows()[-1], "> XENONOS/TEXTES")  # The choice is shown again.
        self.press(B)
        self.press(B)                                                 # The key's list: the choice is forgotten.
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")
        for _ in range(len(self.rows())):
            self.press(UP)                                            # Back to the top.
        self.select("Ma photo (1).JPG")
        self.press(Y)
        self.assertIn("DOSSIER : XENONOS/IMAGES", self.lines())
        self.press(X)
        self.press(UP)
        self.assertEqual(self.chosen_rows()[0], "> XENONOS")
        self.press(A)
        self.assertIn("DOSSIER : XENONOS", self.lines())
        self.assertEqual(self.press(A), self.copy_action)
        code, written, stopped, path = self.copy()
        self.assertEqual((code, path), (OK, "XENONOS/Ma photo (1).JPG"))
        self.assertEqual(self.content("XENONOS", "Ma photo (1).JPG"), PHOTO)

    def test_no_xenonos_to_choose_from(self):
        self.start(TREE)
        self.select("PROG.BIN")
        self.press(Y)
        self.press(X)
        self.assertIn("DOSSIER XENONOS INTROUVABLE SUR LE DISQUE DUR.", self.lines())
        self.assertEqual(self.lines()[-1], "B : RETOUR")
        self.assertEqual(self.press(A), 0)
        self.press(B)
        self.assertEqual(self.lines()[-1], "A : COPIER     X : AUTRE DOSSIER     B : ANNULER")
        self.assertEqual((changes(self.before, self.image.data), self.disk.write_sectors), ([], []))


# ---- deleting and moving inside XENONOS (M97)

SONG = bytes((i * 11 + i // 999) & 255 for i in range(3 * 16384 + 77))
CHANGE_TREE = dict(TREE)
CHANGE_TREE["XENONOS"] = {"IMAGES": {}, "MUSIQUE": {"vieux.txt": b"une note"}, "VIDEOS": {}, "TEXTES": {},
                          "CHANSON.M4A": SONG, "VIDE": {}, "BONJOUR.TXT": b"Bonjour"}
MENU_LINE = "START : EFFACER, DEPLACER OU RENOMMER"     # M109.
ALBUM_TREE = dict(CHANGE_TREE)
ALBUM_TREE["XENONOS"] = dict(CHANGE_TREE["XENONOS"])
ALBUM_TREE["XENONOS"]["ALBUM"] = {"a.txt": b"une note", "SOUS": {"b.bin": SONG, "PLUS": {"c.txt": b"c" * 700}},
                                  "VIDE": {}}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ChangeTests(unittest.TestCase):
    """START inside XENONOS: the browser, the menu and kernel/disk.c, as
    kernel/main.c calls them, the whole partition compared byte by byte."""
    setUp, tearDown, disk, lines, press = FlowTests.setUp, FlowTests.tearDown, FlowTests.disk, FlowTests.lines, FlowTests.press
    open_hard, rows, enter = FlowTests.open_hard, FlowTests.rows, FlowTests.enter
    content, folder_cluster = CopyTests.content, CopyTests.folder_cluster

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.delete_action = action_number("XO_ACTION_HDD_DELETE")
        cls.move_action = action_number("XO_ACTION_HDD_MOVE")
        cls.rename_action = action_number("XO_ACTION_HDD_RENAME")       # M109.
        cls.rename_screen = screen_number("XO_MENU_RENAME")
        cls.delete_all_action = action_number("XO_ACTION_HDD_DELETE_ALL")   # M110.

    def start(self, tree=CHANGE_TREE):
        self.image = FatxImage(tree)
        self.hard = self.disk(self.image)
        self.open_hard()
        self.enter("XENONOS")
        self.before = dict(self.image.data)

    def select(self, name):
        rows = self.rows()
        for _ in range(len(rows)):
            self.press(UP)
        for _ in range(rows.index(name)):
            self.press(DOWN)
        self.assertTrue([line for line in self.lines() if line.startswith("> " + name)])

    def delete(self):
        """What kernel/main.c does for the action (hdd_delete)."""
        written, path = ctypes.c_uint32(), self.lib.xo_files_target()
        code = self.lib.xo_disk_delete(path, ctypes.byref(written))
        self.lib.xo_files_after_delete(code, written.value)
        return code, written.value, path.decode("latin-1")

    def move(self):
        """What kernel/main.c does for the action (hdd_move)."""
        written, path, folder = ctypes.c_uint32(), self.lib.xo_files_target(), self.lib.xo_files_destination()
        code = self.lib.xo_disk_move(path, folder, ctypes.byref(written))
        self.lib.xo_files_after_move(code, written.value)
        return code, written.value, path.decode("latin-1"), folder.decode("latin-1")

    def dest_rows(self):
        return [line[2:] for line in self.lines() if line[:2] in ("> ", "  ") and line[2:].startswith("XENONOS")]

    def nothing_written(self):
        self.assertEqual((changes(self.before, self.image.data), self.hard.write_sectors), ([], []))

    def test_start_only_inside_xenonos(self):
        image = FatxImage(CHANGE_TREE)
        hard = self.disk(image)
        before = dict(image.data)
        self.open_hard()
        self.assertNotIn(MENU_LINE, self.lines())
        self.assertEqual(self.press(START), 0)                         # Never at the root, nor on XENONOS.
        self.assertEqual(self.lines()[0], "DISQUE DUR INTERNE (LECTURE SEULE)")
        self.enter("Content")
        self.assertNotIn(MENU_LINE, self.lines())
        self.assertEqual(self.press(START), 0)
        self.assertEqual(self.lines()[1], "DOSSIER : Content")
        self.press(B)
        self.enter("XENONOS")
        # V1.31.0: with a key ready (another test of the same process may leave one) the marks' line is shown too.
        shown = [line for line in self.lines() if line != "RB : MARQUER   LB : TOUT"]
        self.assertEqual(shown[-3:], [MENU_LINE, "BACK : NOUVEAU DOSSIER ICI", "A : OUVRIR     B : RETOUR"])
        self.enter("VIDE")                                              # Nothing under the cursor.
        self.assertNotIn(MENU_LINE, self.lines())
        self.assertEqual(self.press(START), 0)
        self.assertEqual(self.lines()[1], "DOSSIER : VIDE")
        self.assertEqual(self.lib.xo_files_target(), None)
        self.assertEqual((changes(before, image.data), hard.write_sectors), ([], []))

    def test_b_cancels_at_each_step(self):
        self.start()
        for steps in ((START, B), (START, A, B), (START, DOWN, A, B), (START, DOWN, A, DOWN, A, B),
                      (START, DOWN, DOWN, A, B), (START, UP, A, START, B)):     # M109: the keyboard, the same name.
            self.select("CHANSON.M4A")
            for button in steps:
                self.assertEqual(self.press(button), 0, steps)
            self.assertEqual(self.lines()[1], "DOSSIER : XENONOS", steps)
            self.assertEqual((self.lib.xo_files_target(), self.lib.xo_files_destination()), (None, None))
        self.nothing_written()

    def test_a_file_deleted(self):
        self.start()
        self.select("CHANSON.M4A")
        self.assertEqual(self.press(START), 0)
        lines = self.lines()
        self.assertEqual(lines[0], "ECRIRE SUR LE DISQUE DUR ?")
        for line in ("QUE FAIRE DE CE FICHIER ?", "NOM : CHANSON.M4A", "DOSSIER : XENONOS", "> EFFACER",
                     "  DEPLACER VERS..."):
            self.assertIn(line, lines)
        self.assertEqual(lines[-1], "A : CHOISIR     B : ANNULER")
        self.assertEqual(self.press(A), 0)
        lines = self.lines()
        for line in ("XENONOS VA EFFACER CE FICHIER DU DISQUE DUR :", "NOM : CHANSON.M4A", "DOSSIER : XENONOS",
                     "TAILLE : %d OCTETS" % len(SONG), "NI CONTENT, NI TES PROFILS, NI TES SAUVEGARDES."):
            self.assertIn(line, lines)
        self.assertEqual(lines[-1], "A : EFFACER     B : ANNULER")
        self.assertEqual(self.press(A), self.delete_action)
        self.assertEqual(self.hard.write_sectors, [])                  # The menu itself writes nothing.
        slot = self.image.find(self.folder_cluster("XENONOS"), "CHANSON.M4A")
        raw = entry_raw(self.image, slot)
        clusters = chain(self.image, int.from_bytes(raw[0x2c:0x30], "big"))
        self.assertEqual(len(clusters), 4)
        code, written, path = self.delete()
        self.assertEqual((code, written, path), (OK, 2, "XENONOS/CHANSON.M4A"))  # The entry, a sector of the table.
        self.assertIn("EFFACE DU DISQUE DUR.", self.lines())
        self.assertIn("SECTEURS ECRITS : 2", self.lines())
        self.assertEqual(entry_raw(self.image, slot), b"\xe5" + raw[1:])
        self.assertTrue(only_bytes(self.image, self.before, {slot}, clusters))
        self.assertEqual([table_value(self.image, c) for c in clusters], [0] * 4)
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)  # The gate is closed again.
        self.press(B)
        self.assertEqual(self.lines()[1], "DOSSIER : XENONOS")
        self.assertNotIn("CHANSON.M4A", self.rows())

    def test_an_empty_folder_deleted_and_a_full_one_refused(self):
        self.start()
        self.select("MUSIQUE")
        self.press(START)
        self.assertIn("QUE FAIRE DE CE DOSSIER ?", self.lines())
        self.assertNotIn("  DEPLACER VERS...", self.lines())          # Folders do not move.
        self.press(DOWN)
        self.assertIn("> RENOMMER", self.lines())                     # M109.
        self.press(DOWN)
        self.assertIn("> EFFACER", self.lines())
        self.assertEqual(self.press(A), 0)                               # M110: it and what it holds, counted.
        self.assertIn("XENONOS VA EFFACER CE DOSSIER ET TOUT CE QU'IL CONTIENT :", self.lines())
        self.assertIn("DEDANS : 1 FICHIER, 0 DOSSIER, 1 KO", self.lines())
        self.assertEqual(self.lines()[-1], "A : TOUT EFFACER     B : ANNULER")
        self.press(B)
        self.nothing_written()
        self.select("VIDE")
        self.press(START)
        self.press(A)
        self.assertIn("XENONOS VA EFFACER CE DOSSIER VIDE DU DISQUE DUR :", self.lines())
        self.assertNotIn("TAILLE : 0 OCTETS", self.lines())
        self.assertEqual(self.press(A), self.delete_action)
        slot = self.image.find(self.folder_cluster("XENONOS"), "VIDE")
        raw = entry_raw(self.image, slot)
        clusters = chain(self.image, int.from_bytes(raw[0x2c:0x30], "big"))
        code, written, path = self.delete()
        self.assertEqual((code, written, path), (OK, 2, "XENONOS/VIDE"))
        self.assertEqual(entry_raw(self.image, slot), b"\xe5" + raw[1:])
        self.assertTrue(only_bytes(self.image, self.before, {slot}, clusters))
        self.assertEqual(table_value(self.image, clusters[0]), 0)
        self.press(B)
        self.assertNotIn("VIDE", self.rows())

    def test_a_file_moved_and_back(self):
        self.start()
        self.select("CHANSON.M4A")
        self.press(START)
        self.press(DOWN)
        self.assertIn("> DEPLACER VERS...", self.lines())
        self.assertEqual(self.press(A), 0)
        self.assertIn("VERS QUEL DOSSIER DEPLACER CE FICHIER ?", self.lines())
        self.assertEqual(self.dest_rows(), ["XENONOS/IMAGES", "XENONOS/MUSIQUE", "XENONOS/VIDEOS", "XENONOS/TEXTES",
                                            "XENONOS/VIDE"])                       # Not where it is.
        self.assertEqual(self.lines()[-1], "A : CHOISIR     B : RETOUR")
        self.press(DOWN)
        self.assertEqual(self.press(A), 0)
        lines = self.lines()
        for line in ("XENONOS VA DEPLACER CE FICHIER :", "NOM : CHANSON.M4A", "DE : XENONOS", "VERS : XENONOS/MUSIQUE"):
            self.assertIn(line, lines)
        self.assertEqual(lines[-1], "A : DEPLACER     B : ANNULER")
        self.assertEqual(self.press(A), self.move_action)
        self.assertEqual(self.hard.write_sectors, [])
        slot = self.image.find(self.folder_cluster("XENONOS"), "CHANSON.M4A")
        raw = entry_raw(self.image, slot)
        code, written, path, folder = self.move()
        self.assertEqual((code, written, path, folder), (OK, 2, "XENONOS/CHANSON.M4A", "XENONOS/MUSIQUE"))
        self.assertIn("FICHIER DEPLACE.", self.lines())
        new = self.image.find(self.folder_cluster("XENONOS/MUSIQUE"), "CHANSON.M4A")
        self.assertEqual(entry_raw(self.image, new), raw)
        self.assertEqual(entry_raw(self.image, slot), b"\xe5" + raw[1:])
        self.assertTrue(only_bytes(self.image, self.before, {slot} | {(new[0], new[1] + i) for i in range(64)}, []))
        self.assertEqual(self.content("XENONOS/MUSIQUE", "CHANSON.M4A"), SONG)
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)
        self.press(B)
        self.assertNotIn("CHANSON.M4A", self.rows())
        # And back, from MUSIQUE to XENONOS itself.
        self.select("MUSIQUE")
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : MUSIQUE")
        self.select("CHANSON.M4A")
        self.press(START)
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.dest_rows(), ["XENONOS", "XENONOS/IMAGES", "XENONOS/VIDEOS", "XENONOS/TEXTES",
                                            "XENONOS/VIDE"])
        self.press(A)
        self.assertIn("DE : XENONOS/MUSIQUE", self.lines())
        self.assertIn("VERS : XENONOS", self.lines())
        self.assertEqual(self.press(A), self.move_action)
        code, written, path, folder = self.move()
        self.assertEqual((code, written, path, folder), (OK, 2, "XENONOS/MUSIQUE/CHANSON.M4A", "XENONOS"))
        self.assertEqual(self.content("XENONOS", "CHANSON.M4A"), SONG)
        self.press(B)
        self.assertEqual(self.rows(), ["vieux.txt"])

    def test_a_name_already_there_changes_nothing(self):
        tree = dict(CHANGE_TREE)
        tree["XENONOS"] = dict(CHANGE_TREE["XENONOS"])
        tree["XENONOS"]["MUSIQUE"] = {"chanson.m4a": b"autre"}
        self.start(tree)
        self.select("CHANSON.M4A")
        for button in (START, DOWN, A, DOWN, A):                       # MUSIQUE.
            self.press(button)
        self.assertEqual(self.press(A), self.move_action)
        self.assertEqual(self.move()[:2], (8, 0))
        self.assertIn("CE NOM EST DEJA PRIS (CODE 8).", self.lines())
        self.nothing_written()

    def test_a_disk_that_refuses_and_a_program_open(self):
        self.start()
        self.select("CHANSON.M4A")
        self.press(START)
        self.press(A)
        self.assertEqual(self.press(A), self.delete_action)
        self.hard.fail_write = True
        self.assertEqual(self.delete()[:2], (WRITE_ERROR, 0))
        self.assertIn("LE DISQUE DUR A REFUSE OU MAL GARDE UNE ECRITURE (CODE 2).", self.lines())
        self.assertEqual(changes(self.before, self.image.data), [])
        self.lib.xo_files_after_move(102, 0)                           # What kernel/main.c shows then.
        self.assertIn("UN PROGRAMME EST OUVERT : RIEN N'A ETE FAIT (CODE 102).", self.lines())

    # ---- a folder and everything in it (M110)
    def delete_all(self, stop_at=None):
        """What kernel/main.c does for the action (hdd_delete_all); B once `stop_at` entries are deleted."""
        ticks = []

        def tick(done, total):
            ticks.append((done, total))
            return 1 if stop_at is not None and done >= stop_at else 0
        hook, written, deleted = TICK(tick), ctypes.c_uint32(), ctypes.c_uint32()
        path, total = self.lib.xo_files_target(), self.lib.xo_files_erase_total()
        code = self.lib.xo_disk_delete_tree(path, ctypes.cast(hook, ctypes.c_void_p), ctypes.byref(deleted),
                                            ctypes.byref(written))
        self.lib.xo_files_after_delete_all(code, written.value, deleted.value)
        return code, deleted.value, written.value, total, path.decode("latin-1"), ticks

    def names_in(self, cluster):
        names = []
        for s in range(self.image.per_cluster):
            raw = self.image.data.get(self.image.cluster_sector(cluster) + s, bytes(SECTOR))
            for at in range(0, SECTOR, 64):
                if raw[at] in (0, 0xff):
                    return names
                if raw[at] != 0xe5:
                    names.append(raw[at + 2:at + 2 + raw[at]].decode("ascii"))
        return names

    def tree_of(self, path):
        """The entries (slots) and the clusters of a folder and everything in it."""
        slots, clusters, todo = set(), [], [path]
        while todo:
            p = todo.pop()
            parent, name = p.rsplit("/", 1)
            slot = self.image.find(self.folder_cluster(parent), name)
            raw = entry_raw(self.image, slot)
            first = int.from_bytes(raw[0x2c:0x30], "big")
            slots.add(slot)
            clusters += chain(self.image, first) if first else []
            if raw[1] & 0x10:
                todo += [p + "/" + n for n in self.names_in(first)]
        return slots, clusters

    def ask_delete_all(self):
        self.select("ALBUM")
        self.press(START)
        self.assertIn("> EFFACER", self.lines())
        self.assertEqual(self.press(A), 0)

    def test_a_full_folder_deleted(self):
        self.start(ALBUM_TREE)
        self.ask_delete_all()
        lines = self.lines()
        for line in ("XENONOS VA EFFACER CE DOSSIER ET TOUT CE QU'IL CONTIENT :", "NOM : ALBUM", "DOSSIER : XENONOS",
                     "DEDANS : 3 FICHIERS, 3 DOSSIERS, 51 KO", "TOUT EST LU ET VERIFIE AVANT. PUIS UNE FICHE APRES L'AUTRE,",
                     "XENONOS NE SAIT PAS LES RECUPERER ENSUITE.", "NI TES SAUVEGARDES."):
            self.assertIn(line, lines)
        self.assertEqual(lines[-1], "A : TOUT EFFACER     B : ANNULER")
        self.nothing_written()                                          # Counted, read only.
        self.assertEqual(self.press(A), self.delete_all_action)
        self.assertEqual(self.hard.write_sectors, [])
        slots, clusters = self.tree_of("XENONOS/ALBUM")
        self.assertEqual(len(slots), 7)
        code, deleted, written, total, path, ticks = self.delete_all()
        self.assertEqual((code, deleted, total, path), (OK, 7, 7, "XENONOS/ALBUM"))
        self.assertEqual(ticks, [(i, 7) for i in range(1, 8)])
        self.assertIn("DOSSIER EFFACE AVEC TOUT CE QU'IL CONTENAIT.", self.lines())
        self.assertIn("SECTEURS ECRITS : %d" % written, self.lines())
        self.assertTrue(only_bytes(self.image, self.before, slots, clusters))
        self.assertEqual([table_value(self.image, c) for c in clusters], [0] * len(clusters))
        self.assertEqual(self.content("XENONOS", "CHANSON.M4A"), SONG)    # The rest as it was.
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)  # The gate is closed again.
        self.press(B)
        self.assertNotIn("ALBUM", self.rows())
        self.assertIn("CHANSON.M4A", self.rows())

    def test_a_full_folder_stopped_with_b_then_finished(self):
        self.start(ALBUM_TREE)
        self.ask_delete_all()
        self.assertEqual(self.press(A), self.delete_all_action)
        code, deleted, written, total, path, ticks = self.delete_all(stop_at=2)
        self.assertEqual((code, deleted, total, ticks), (STOPPED, 2, 7, [(1, 7), (2, 7)]))
        self.assertIn("EFFACEMENT ARRETE PAR B : 2 SUR 7 EFFACES ;", self.lines())
        self.assertIn("LE RESTE EST INTACT.", self.lines())
        self.press(B)
        self.assertIn("ALBUM", self.rows())
        self.ask_delete_all()
        self.assertIn("DEDANS : 1 FICHIER, 3 DOSSIERS, 1 KO", self.lines())   # SOUS, PLUS, c.txt and VIDE are left.
        self.assertEqual(self.press(A), self.delete_all_action)
        code, deleted, written, total, path, ticks = self.delete_all()
        self.assertEqual((code, deleted, total), (OK, 5, 5))
        self.press(B)
        self.assertNotIn("ALBUM", self.rows())

    def test_a_damaged_folder_refused_before_anything(self):
        self.start(ALBUM_TREE)
        b = entry_raw(self.image, self.image.find(self.folder_cluster("XENONOS/ALBUM/SOUS"), "b.bin"))
        clusters = chain(self.image, int.from_bytes(b[0x2c:0x30], "big"))
        set_table(self.image, clusters[1], 0xffffffff if self.image.wide else 0xffff)   # It ends too soon.
        self.before = dict(self.image.data)
        self.ask_delete_all()
        self.assertIn("FICHIER OU DOSSIER INCOHERENT : RIEN N'A ETE FAIT (CODE 5).", self.lines())
        self.assertEqual(self.lines()[-1], "B : RETOUR")
        self.assertEqual((self.lib.xo_files_target(), self.lib.xo_files_erase_total()), (None, 0))
        self.assertEqual(self.press(A), 0)
        self.nothing_written()
        self.lib.xo_files_after_delete_all(102, 0, 0)                  # What kernel/main.c shows then.
        self.assertIn("UN PROGRAMME EST OUVERT : RIEN N'A ETE FAIT (CODE 102).", self.lines())

    # ---- renaming (M109)
    def keyboard_text(self):
        """The text on the keyboard's screen (spaces drawn _), without its cursor."""
        line = self.lines()[1]
        return line[:-1] if line.endswith("<") else line

    def type_name(self, name, erase=None):
        for _ in range(len(self.keyboard_text()) if erase is None else erase):
            self.press(X)
        for c in name:
            self.lib.xo_keyboard_type(ord(c))

    def ask_rename(self, name, down):
        self.select(name)
        self.press(START)
        for _ in range(down):
            self.press(DOWN)
        self.assertIn("> RENOMMER", self.lines())
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lib.xo_menu_screen(), self.rename_screen)
        self.assertEqual(self.lib.xo_menu_private(), 1)               # Never read from the PC.

    def rename(self):
        """What kernel/main.c does for the action (hdd_rename)."""
        written, path, name = ctypes.c_uint32(), self.lib.xo_files_target(), self.lib.xo_files_new_name()
        code = self.lib.xo_disk_rename(path, name, ctypes.byref(written))
        self.lib.xo_files_after_rename(code, written.value)
        return code, written.value, path.decode("latin-1"), name.decode("latin-1")

    def name_bytes(self, slot):
        return {slot} | {(slot[0], slot[1] + i) for i in range(2, 44)}

    def test_a_file_renamed(self):
        self.start()
        self.ask_rename("CHANSON.M4A", 2)
        self.assertEqual(self.lines()[0], "NOUVEAU NOM DU FICHIER (42 CARACTERES AU PLUS)")
        self.assertEqual(self.keyboard_text(), "CHANSON.M4A")             # The name to correct.
        self.type_name("Ma chanson (2).m4a")
        self.assertEqual(self.keyboard_text(), "Ma_chanson_(2).m4a")
        self.assertEqual(self.press(START), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (FILES, 0))
        self.assertEqual(self.lib.xo_keyboard_length(), 0)               # The keyboard forgot it.
        lines = self.lines()
        self.assertEqual(lines[0], "ECRIRE SUR LE DISQUE DUR ?")
        for line in ("XENONOS VA RENOMMER CE FICHIER :", "NOM : CHANSON.M4A", "NOUVEAU NOM : Ma chanson (2).m4a",
                     "DOSSIER : XENONOS", "SEUL SON NOM CHANGE, DANS SA FICHE : UN SECTEUR, RELU.",
                     "SON CONTENU NE BOUGE PAS. RIEN D'AUTRE NE CHANGE :", "NI CONTENT, NI TES PROFILS, NI TES SAUVEGARDES.",
                     "APRES : ATTENDS 30 SECONDES AVANT D'ETEINDRE."):
            self.assertIn(line, lines)
        self.assertNotIn("LES COPIES DE CE GENRE N'IRONT PLUS DANS CE DOSSIER ;", lines)
        self.assertEqual(lines[-1], "A : RENOMMER     B : ANNULER")
        self.assertEqual(self.press(A), self.rename_action)
        self.assertEqual(self.hard.write_sectors, [])                  # The menu itself writes nothing.
        slot = self.image.find(self.folder_cluster("XENONOS"), "CHANSON.M4A")
        raw = entry_raw(self.image, slot)
        code, written, path, name = self.rename()
        self.assertEqual((code, written, path, name), (OK, 1, "XENONOS/CHANSON.M4A", "Ma chanson (2).m4a"))
        self.assertIn("RENOMME.", self.lines())
        self.assertIn("SECTEURS ECRITS : 1", self.lines())
        self.assertEqual(entry_raw(self.image, slot),
                         bytes([18]) + raw[1:2] + b"Ma chanson (2).m4a".ljust(42, b"\xff") + raw[44:])
        self.assertTrue(only_bytes(self.image, self.before, self.name_bytes(slot), []))
        self.assertEqual(self.content("XENONOS", "Ma chanson (2).m4a"), SONG)
        self.assertEqual(self.lib.xo_hdd_write(DATA_SECTOR + 100, DATA), REFUSED)  # The gate is closed again.
        self.press(B)
        self.assertIn("Ma chanson (2).m4a", self.rows())
        self.assertNotIn("CHANSON.M4A", self.rows())

    def test_a_folder_renamed(self):
        self.start()
        self.ask_rename("MUSIQUE", 1)
        self.assertEqual(self.lines()[0], "NOUVEAU NOM DU DOSSIER (42 CARACTERES AU PLUS)")
        self.type_name("Chansons")
        self.press(START)
        lines = self.lines()
        for line in ("XENONOS VA RENOMMER CE DOSSIER :", "NOM : MUSIQUE", "NOUVEAU NOM : Chansons",
                     "LES COPIES DE CE GENRE N'IRONT PLUS DANS CE DOSSIER ;",
                     "X DANS XENONOS EN RECREERA UN VIDE A SON ANCIEN NOM.",
                     "CE QU'IL CONTIENT NE BOUGE PAS. RIEN D'AUTRE NE CHANGE :"):
            self.assertIn(line, lines)
        self.assertEqual(self.press(A), self.rename_action)
        slot = self.image.find(self.folder_cluster("XENONOS"), "MUSIQUE")
        self.assertEqual(self.rename(), (OK, 1, "XENONOS/MUSIQUE", "Chansons"))
        self.assertTrue(only_bytes(self.image, self.before, self.name_bytes(slot), []))
        self.press(B)
        self.assertIn(FOLDER_KEYS, self.lines())                       # X makes MUSIQUE again, as said.
        self.select("Chansons")
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : Chansons")
        self.assertEqual(self.rows(), ["vieux.txt"])

    def test_wrong_names_corrected_or_cancelled(self):
        self.start()
        self.ask_rename("CHANSON.M4A", 2)
        self.type_name("*", erase=0)
        self.assertEqual(self.press(START), 0)
        lines = self.lines()
        self.assertEqual(lines[0], "RENOMMER")
        self.assertIn("CE NOM A UN SIGNE QUE LE DISQUE DUR N'ACCEPTE PAS.", lines)
        self.assertIn("NOM TAPE : CHANSON.M4A*", lines)
        self.assertEqual(lines[-1], "A : CORRIGER     B : ANNULER")
        self.assertEqual((self.lib.xo_files_target(), self.lib.xo_files_new_name()), (None, None))
        self.assertEqual(self.press(A), 0)                               # Corrected: the keyboard again,
        self.assertEqual(self.lib.xo_menu_screen(), self.rename_screen)
        self.assertEqual(self.keyboard_text(), "CHANSON.M4A*")          # on what was typed.
        for name, said in (("CHANSON.M4A", "LE NOM N'A PAS CHANGE : RIEN A ECRIRE."),
                           (" chanson", "UN NOM NE COMMENCE NI NE FINIT PAR UN ESPACE OU UN POINT."),
                           ("chanson.", "UN NOM NE COMMENCE NI NE FINIT PAR UN ESPACE OU UN POINT."),
                           ("a" * 43, "CE NOM EST TROP LONG (42 CARACTERES AU PLUS)."),
                           ("chanson/2", "CE NOM A UN SIGNE QUE LE DISQUE DUR N'ACCEPTE PAS.")):
            self.type_name(name)
            self.press(START)
            self.assertIn(said, self.lines(), name)
            self.assertEqual(self.press(A), 0)
        self.type_name("")
        self.assertEqual(self.press(START), 0)                           # Nothing typed: the keyboard stays.
        self.assertEqual(self.lib.xo_menu_screen(), self.rename_screen)
        self.assertEqual(self.press(B), 0)                               # B: back to the list.
        self.assertEqual(self.lib.xo_menu_screen(), FILES)
        self.assertEqual(self.lines()[1], "DOSSIER : XENONOS")
        self.assertEqual((self.lib.xo_files_target(), self.lib.xo_keyboard_length()), (None, 0))
        self.nothing_written()

    def test_a_name_already_there_and_the_case_alone(self):
        self.start()
        self.ask_rename("CHANSON.M4A", 2)
        self.type_name("bonjour.txt")                                  # BONJOUR.TXT is there.
        self.press(START)
        self.assertEqual(self.press(A), self.rename_action)
        self.assertEqual(self.rename()[:2], (8, 0))
        self.assertIn("CE NOM EST DEJA PRIS (CODE 8).", self.lines())
        self.nothing_written()
        self.press(B)
        self.ask_rename("CHANSON.M4A", 2)
        self.type_name("chanson.m4a")                                  # Its case alone: the same entry.
        self.press(START)
        self.assertEqual(self.press(A), self.rename_action)
        slot = self.image.find(self.folder_cluster("XENONOS"), "CHANSON.M4A")
        self.assertEqual(self.rename()[:2], (OK, 1))
        self.assertTrue(only_bytes(self.image, self.before, self.name_bytes(slot), []))
        self.assertEqual(self.content("XENONOS", "chanson.m4a"), SONG)

    def test_rename_on_a_disk_that_refuses_and_a_program_open(self):
        self.start()
        self.ask_rename("BONJOUR.TXT", 2)
        self.type_name("SALUT.TXT")
        self.press(START)
        self.assertEqual(self.press(A), self.rename_action)
        self.hard.fail_write = True
        self.assertEqual(self.rename()[:2], (WRITE_ERROR, 0))
        self.assertIn("LE DISQUE DUR A REFUSE OU MAL GARDE UNE ECRITURE (CODE 2).", self.lines())
        self.assertEqual(changes(self.before, self.image.data), [])
        self.lib.xo_files_after_rename(102, 0)                         # What kernel/main.c shows then.
        self.assertIn("UN PROGRAMME EST OUVERT : RIEN N'A ETE FAIT (CODE 102).", self.lines())


class FormTests(unittest.TestCase):
    """Who may write, and when."""

    def setUp(self):
        self.text = {p.name: p.read_text(encoding="utf-8") for p in (ROOT / "kernel").glob("*.c")}

    def callers(self, name):
        return sorted(f for f, t in self.text.items() if re.search(r"\b%s\(" % name, t)
                      and not re.search(r"^[a-z].*\b%s\([^)]*\) \{" % name, t, re.M))

    def test_one_place_writes(self):
        self.assertEqual(self.callers("xo_hdd_write"), ["disk.c"])
        self.assertEqual(self.callers("xo_hdd_write_gate"), ["disk.c"])
        self.assertEqual(self.callers("xo_disk_make_home"), ["main.c"])
        self.assertEqual(self.callers("xo_disk_make_note"), ["main.c"])
        self.assertEqual(self.callers("xo_disk_make_folders"), ["main.c"])
        self.assertEqual(self.callers("xo_disk_copy"), [])                              # V1.8.0: by xo_disk_copy_many only,
        self.assertEqual(self.callers("xo_disk_copy_many"), ["main.c"])                 # itself from the confirmation.
        self.assertEqual(self.callers("xo_disk_new_folder"), ["main.c"])                # V1.8.0: and a CD's, in disk.c.
        disk = self.text["disk.c"]
        self.assertEqual(disk.count("xo_disk_copy(file, path, stamp, tick, &written, &stopped)"), 1)
        self.assertEqual(self.callers("xo_disk_delete"), ["main.c"])                    # M97.
        self.assertEqual(self.callers("xo_disk_move"), ["main.c"])
        self.assertEqual(self.callers("xo_disk_rename"), ["main.c"])                    # M109.
        self.assertEqual(self.callers("xo_disk_delete_tree"), ["main.c"])               # M110.
        self.assertEqual(self.callers("xo_disk_survey"), ["files.c"])                   # Read only.
        main = self.text["main.c"]
        self.assertEqual(main.count("hdd_home();"), 1)
        self.assertIn("        } else if (action == XO_ACTION_HDD_HOME) {\n            hdd_home();", main)
        self.assertEqual(main.count("xo_disk_make_home("), 1)
        self.assertEqual(main.count("hdd_note();"), 1)
        self.assertIn("        } else if (action == XO_ACTION_HDD_NOTE) {\n            hdd_note();", main)
        self.assertEqual(main.count("xo_disk_make_note("), 1)
        self.assertEqual(main.count("hdd_folders();"), 1)
        self.assertIn("        } else if (action == XO_ACTION_HDD_FOLDERS) {\n            hdd_folders();", main)
        self.assertEqual(main.count("xo_disk_make_folders("), 1)
        self.assertEqual(main.count("hdd_copy();"), 1)
        self.assertIn("        } else if (action == XO_ACTION_HDD_COPY) {\n            hdd_copy();", main)
        # V1.8.0: one copy or several, by xo_disk_copy_many (kernel/disk.c), from the confirmation only.
        self.assertEqual(main.count("xo_disk_copy_many(list, count, xo_files_copy_destination(), rip, fatx_stamp(), copy_tick, &many)"), 1)
        for name, action in (("hdd_delete", "XO_ACTION_HDD_DELETE"), ("hdd_move", "XO_ACTION_HDD_MOVE"),
                             ("hdd_rename", "XO_ACTION_HDD_RENAME"), ("hdd_delete_all", "XO_ACTION_HDD_DELETE_ALL")):
            self.assertEqual(main.count(name + "();"), 1)
            self.assertIn("        } else if (action == %s) {\n            %s();" % (action, name), main)
        self.assertEqual(main.count("xo_disk_delete("), 1)
        self.assertEqual(main.count("xo_disk_move("), 1)
        self.assertEqual(main.count("xo_disk_rename("), 1)
        self.assertEqual(main.count("xo_disk_delete_tree("), 1)
        # M109: a USB keyboard types the new name too.
        self.assertIn("u32 typing = !loop.app_running && xo_menu_typing();", main)      # V1.34.0: the screens of the menu.
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("|| menu.screen == XO_MENU_RENAME", menu[menu.index("u32 xo_menu_typing(void) {"):][:400])

    def test_delete_and_move_never_log_names_nor_with_a_program(self):
        main = self.text["main.c"]
        for name, check in (("hdd_delete", "    if (programs_open() || !path) {"),
                            ("hdd_move", "    if (programs_open() || !path || !folder) {"),
                            ("hdd_rename", "    if (programs_open() || !path || !name) {"),
                            ("hdd_delete_all", "    if (programs_open() || !path || !total) {")):
            body = main[main.index("static void %s(void) {" % name):]
            body = body[:body.index("\n}\n")]
            self.assertIn(check, body)
            for wrong in ("put(line, n, path)", "put(line, n, folder)", "xo_netlog_line(path)", "xo_netlog_line(folder)",
                          "put(line, n, name)", "xo_netlog_line(name)"):
                self.assertNotIn(wrong, body)
        log = main[main.index("static void change_log(const char *what, u32 code, u32 written) {"):]
        log = log[:log.index("\n}\n")]
        self.assertNotIn("path", log)

    def test_the_copy_never_logs_the_name_and_never_with_a_program(self):
        main = self.text["main.c"]
        body = main[main.index("static void hdd_copy(void) {"):]
        body = body[:body.index("\n}\n")]
        self.assertIn("    if (programs_open() || !count) {", body)
        for wrong in ("put(line, n, name)", "put(line, n, file->name)", "xo_netlog_line(name)", "xo_netlog_line(path)",
                      "put(line, n, path)"):
            self.assertNotIn(wrong, body)
        self.assertIn('    n = put(line, n, " KO/S ECRITS, ATTENTES ");', body)          # M93: how fast, how it waited.
        tick = main[main.index("static u32 copy_tick(u32 done, u32 size) {"):]
        self.assertIn("    return (pressed & XO_PAD_B) != 0;", tick[:tick.index("\n}\n")])
        disk = self.text["disk.c"]
        self.assertEqual((disk.count("xo_hdd_write_gate(1);"), disk.count("xo_hdd_write_gate(0);")), (9, 9))   # M109, M110, V1.8.0.
        # M105: one writer for every source (the key, a data disc, a track of an audio CD).
        core = disk[disk.index("static u32 copy_core(const char *path, u32 total, copy_fill fill"):]
        core = core[:core.index("\n}\n")]
        self.assertIn("        if (code || stop) {                     /* Everything taken given back. */\n"
                      "            u32 back = xo_fatxw_abandon();", core)
        self.assertEqual(disk.count("copy_core(path, "), 2)                    # Its two callers.
        copy = disk[disk.index("u32 xo_disk_copy(const struct xo_fat_entry *file"):]
        copy = copy[:copy.index("\n}\n")]
        self.assertIn("!xo_disk_copy_allowed(file->name)) return XO_DISK_COPY_REFUSED;", copy)
        track = disk[disk.index("u32 xo_disk_copy_track(u32 track, const char *path"):]
        track = track[:track.index("\n}\n")]
        self.assertIn("if (source != XO_DISK_DISC || !audio || !xo_disk_current(&problem) || !path || !track", track)
        self.assertIn("        || toc.data[track - 1u])\n        return XO_DISK_COPY_REFUSED;", track)
        disk_many = disk[disk.index("u32 xo_disk_copy_many("):]
        self.assertEqual(disk_many[:disk_many.index("\n}\n")].count(
            "code = track ? xo_disk_copy_track(track, path, stamp, tick, &written, &stopped)"), 1)          # V1.8.0.

    def test_the_gate_first_and_the_bounds_before_anything_is_sent(self):
        hdd = self.text["hdd.c"]
        body = hdd[hdd.index("u32 xo_hdd_write(u32 sector, const u8 *data) {"):]
        body = body[:body.index("\n}\n")]
        lines = body.split("\n")
        self.assertEqual(lines[1], "    if (!gate || !data) return XO_HDD_REFUSED;                       /* Nothing sent. */")
        self.assertLess(body.index("sector < XO_FATX_DATA_SECTOR || sector >= last.sectors"), body.index("xo_mmio_write8("))
        self.assertEqual(hdd.count("static u32 gate, written;"), 1)

    def test_y_only_at_the_root_of_the_hard_disk(self):
        menu = self.text["menu.c"]
        self.assertEqual(menu.count("XO_KEY_MAKE"), 1)
        self.assertIn("        if (outcome == 6u) return XO_ACTION_HDD_HOME;", menu)
        files = self.text["files.c"]
        self.assertIn("    } else if ((keys & XO_KEY_MAKE) && files.home == 2u && !files.depth && xo_disk_source() == XO_DISK_HARD) {",
                      files)
        self.assertIn("    if (files.viewing == MAKE && (keys & XO_KEY_OK)) return 6;", files)
        self.assertIn("        if (outcome == 7u) return XO_ACTION_HDD_NOTE;", menu)
        self.assertIn("    } else if ((keys & XO_KEY_MAKE) && files.note == 2u && files.depth == 1u && xo_disk_source() == XO_DISK_HARD) {",
                      files)
        self.assertIn("    if (files.viewing == NOTE && (keys & XO_KEY_OK)) return 7;", files)
        self.assertEqual(menu.count("XO_KEY_FOLDERS"), 1)
        self.assertIn("        if (outcome == 8u) return XO_ACTION_HDD_FOLDERS;", menu)
        self.assertIn("    } else if ((keys & XO_KEY_FOLDERS) && files.folders == 2u && files.depth == 1u"
                      " && xo_disk_source() == XO_DISK_HARD) {", files)
        self.assertIn("    if (files.viewing == FOLDERS && (keys & XO_KEY_OK)) return 8;", files)

    def test_start_only_inside_xenonos_on_the_hard_disk(self):
        menu, files = self.text["menu.c"], self.text["files.c"]
        self.assertEqual(menu.count("XO_KEY_MENU"), 1)
        self.assertIn("        if (outcome == 10u) return XO_ACTION_HDD_DELETE;", menu)
        self.assertIn("        if (outcome == 11u) return XO_ACTION_HDD_MOVE;", menu)
        self.assertEqual(files.count("XO_KEY_MENU"), 1)                 # V1.9.0: the tray's button is gone.
        self.assertIn("    } else if ((keys & XO_KEY_MENU) && changeable()) {", files)
        self.assertIn("    return xo_disk_source() == XO_DISK_HARD && !files.problem && files.depth >= 1u\n"
                      "           && same_name(\"XENONOS\", files.name[1]) && files.cursor < files.count;", files)
        self.assertIn("    if (files.viewing == ERASE && (keys & XO_KEY_OK)) return 10;", files)
        self.assertIn("    if (files.viewing == MOVE && (keys & XO_KEY_OK)) return 11;", files)
        self.assertEqual(files.count("return 10;"), 1)
        self.assertEqual(files.count("return 11;"), 1)


if __name__ == "__main__":
    unittest.main()
