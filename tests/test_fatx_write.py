"""The writer of the folder XENONOS (M87, kernel/fatx_write.c): the first step
of the writing series, on the PC only (docs/DISQUE-DUR.md, "L'écriture").

It runs on Windows x64 against FATX partitions written for the tests by
tests/hdd_sim.py, independently of the kernel; what it wrote is read back
with the kernel's own reader (kernel/fatx.c) and checked byte by byte: no
byte may change outside the new entry, the clusters taken and their entries
of the table. Cuts of the power at every write, a disk that does not keep
what it is given, a cluster taken by someone else meanwhile and a sector
changed under the writer's feet are played too. Each rule of the writer is
then taken out, one at a time (FAULTS): each must be noticed.

Since M91 a file may also be written by pieces (begin, append, end,
abandon): the same checks, plus abandoning at any point (the table must
come back as it was), a disk that fills up meanwhile, free space too
scattered, a piece after a short one, and the power cut at every write.

Since M96 a file or an empty folder inside XENONOS may be deleted, and a
file moved to another folder inside XENONOS: only the entry's first byte
and the chain's entries of the table change (a move: the new entry and that
byte), a damaged chain is refused before anything is written, two entries
on one chain (a move cut by the power) give nothing back, and the power is
cut at every write.

Since M109 a file or a folder inside XENONOS may be renamed: only the
entry's length and its 42 bytes of name change, in one sector; a name
taken (the case aside), a name the writer does not write, XENONOS itself
and anything outside it are refused; the case alone may change; the same
name writes nothing; the power cut leaves the old name.

Since M110 a folder inside XENONOS may be deleted with everything in it:
everything below is read and checked first (a damaged chain, a name too
long, a loop, too deep or too many: nothing written), then one entry at a
time as a single deletion, the folder last; B between two, and the power
cut at every write, leave what is left whole; a chain shared with an entry
outside is not given back.

Nothing here was observed on a console: the layout follows the Free60
description, as the reader's tests do.
"""
import ctypes
import os
import re
import subprocess
import unittest
from pathlib import Path

from hdd_sim import SECTOR, FatxImage
from native_video import FatEntry, find_zig, load_renderer
from parties import part

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "kernel/fatx_write.c"
FIRST = 1000                                # Where the partition starts on the simulated disk.
STAMP = 0x5A8C6000
(OK, READ_ERROR, WRITE_ERROR, NO_PARTITION, BAD_GEOMETRY, BAD_CHAIN, OUTSIDE, BAD_NAME, EXISTS, NOT_FOUND,
 NOT_FOLDER, FOLDER_FULL, NO_SPACE, FENCE, CHANGED, TOO_LARGE, NOT_OPEN, BUSY, SCATTERED, BAD_CHUNK,
 NOT_EMPTY, IS_FOLDER, TOO_MANY, STOPPED) = range(24)
RUNS_MOST = 1024                            # As kernel/fatx_write.c.
HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
HOOK_MANY = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
TICK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)

TEXT = b"Bonjour du dossier XENONOS.\r\nDeuxieme ligne.\r\n"
LONG = bytes((i * 7 + i // 300) & 255 for i in range(3 * 16384 + 8000))       # Three clusters and a half.
SAVE = bytes(range(200))
TREE = {
    "name.txt": b"Un fichier qui n'est pas a XenonOS.\r\n",
    "Content": {"0000000000000000": {"Jeu": {"sauvegarde.bin": SAVE}}},
    "Longue.bin": bytes(range(256)) * 100,
    "Vide.bin": b"",
    "Efface.tmp": None,                     # A deleted entry, before the last one.
    "Cache": {},
}

# The C library offers no memset or memcpy: the compiler may still call them for a loop.
SHIM = r"""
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


def build(change=None):
    """The writer alone, as a library; `change` (old, new) takes a rule out."""
    global _built
    text = SOURCE.read_text(encoding="utf-8")
    if change:
        assert text.count(change[0]) == 1, change[0]
        text = text.replace(*change)
    _built += 1
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    name = "fatxw%d" % _built                # A library stays loaded: each build gets its own name.
    source, shim = out / (name + ".c"), out / "fatxw_shim.c"
    source.write_text(text, encoding="utf-8", newline="\n")
    shim.write_text(SHIM, encoding="utf-8", newline="\n")
    zig, objects = find_zig(), []
    for c in (source, shim):
        obj = out / (c.stem + ".obj")
        result = subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                                 "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra",
                                 "-Wshadow", "-Werror", "-I", str(ROOT / "include"), "-c", str(c), "-o", str(obj)],
                                capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = out / (name + ".dll")
    result = subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                             "/export:xo_fatxw_open", "/export:xo_fatxw_folder", "/export:xo_fatxw_file",
                             "/export:xo_fatxw_cluster_bytes", "/export:xo_fatxw_begin", "/export:xo_fatxw_append",
                             "/export:xo_fatxw_end", "/export:xo_fatxw_abandon", "/export:xo_fatxw_bulk",
                             "/export:xo_fatxw_delete", "/export:xo_fatxw_move", "/export:xo_fatxw_rename",
                             "/export:xo_fatxw_survey", "/export:xo_fatxw_delete_tree", *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    lib.xo_fatxw_open.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]
    lib.xo_fatxw_folder.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    lib.xo_fatxw_file.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]
    lib.xo_fatxw_bulk.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    lib.xo_fatxw_bulk.restype = None
    lib.xo_fatxw_begin.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    lib.xo_fatxw_append.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    lib.xo_fatxw_delete.argtypes = [ctypes.c_char_p]
    lib.xo_fatxw_move.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    lib.xo_fatxw_rename.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    word = ctypes.POINTER(ctypes.c_uint32)
    lib.xo_fatxw_survey.argtypes = [ctypes.c_char_p, word, word, word]
    lib.xo_fatxw_delete_tree.argtypes = [ctypes.c_char_p, ctypes.c_void_p, word]
    for f in (lib.xo_fatxw_open, lib.xo_fatxw_folder, lib.xo_fatxw_file, lib.xo_fatxw_cluster_bytes,
              lib.xo_fatxw_begin, lib.xo_fatxw_append, lib.xo_fatxw_end, lib.xo_fatxw_abandon,
              lib.xo_fatxw_delete, lib.xo_fatxw_move, lib.xo_fatxw_rename, lib.xo_fatxw_survey,
              lib.xo_fatxw_delete_tree):
        f.restype = ctypes.c_uint32
    return lib


class Disk:
    """The partition behind the writer's two hooks. cut_at: from that write on,
    the disk takes nothing more (the power is cut); corrupt_at: that write is
    kept with its first byte changed; on_read and on_write: called after each
    read or write, with the partition's sector number."""

    def __init__(self, lib, image, cut_at=None, corrupt_at=None, on_read=None, on_write=None, bulk=False):
        self.lib, self.image, self.writes, self.runs = lib, image, 0, []

        def read(sector, out):
            s = sector - FIRST
            data = image.read(s) if s >= 0 else None
            if data is None:
                return 1
            ctypes.memmove(out, data, SECTOR)
            if on_read:
                on_read(self, s)
            return 0

        def write(sector, data):
            s = sector - FIRST
            if s < 0 or s >= image.sectors:
                return 1
            self.writes += 1
            if cut_at is not None and self.writes >= cut_at:
                return 1
            raw = ctypes.string_at(data, SECTOR)
            if self.writes == corrupt_at:
                raw = bytes([raw[0] ^ 0x5a]) + raw[1:]
            image.data[s] = raw
            if on_write:
                on_write(self, s)
            return 0

        def read_many(sector, count, out):
            for i in range(count):
                if read(sector + i, out + i * SECTOR):
                    return 1
            return 0

        def write_many(sector, count, data):
            self.runs.append(count)
            for i in range(count):
                if write(sector + i, data + i * SECTOR):
                    return 1
            return 0

        self.hooks = HOOK(read), HOOK(write), HOOK_MANY(read_many), HOOK_MANY(write_many)
        self.code = lib.xo_fatxw_open(ctypes.cast(self.hooks[0], ctypes.c_void_p),
                                      ctypes.cast(self.hooks[1], ctypes.c_void_p), FIRST, image.sectors)
        if bulk and self.code == OK:                        # M94: whole clusters at once.
            lib.xo_fatxw_bulk(ctypes.cast(self.hooks[2], ctypes.c_void_p), ctypes.cast(self.hooks[3], ctypes.c_void_p))

    def folder(self, path):
        return self.lib.xo_fatxw_folder(path.encode("latin-1"), STAMP)

    def file(self, path, data):
        return self.lib.xo_fatxw_file(path.encode("latin-1"), data, len(data), STAMP)

    # ---- by pieces (M91)
    def begin(self, path):
        return self.lib.xo_fatxw_begin(path.encode("latin-1"), STAMP)

    def append(self, data):
        return self.lib.xo_fatxw_append(data, len(data))

    def pieces(self, path, data, clusters=3):
        """begin, the data in pieces of `clusters` clusters, end: the first code that is not OK."""
        code = self.begin(path)
        if code:
            return code
        size = clusters * self.lib.xo_fatxw_cluster_bytes()
        for at in range(0, len(data), size):
            code = self.append(data[at:at + size])
            if code:
                return code
        return self.lib.xo_fatxw_end()

    # ---- deleting and moving (M96)
    def delete(self, path):
        return self.lib.xo_fatxw_delete(path.encode("latin-1"))

    def move(self, path, folder):
        return self.lib.xo_fatxw_move(path.encode("latin-1"), folder.encode("latin-1"))

    def rename(self, path, name):                       # M109.
        return self.lib.xo_fatxw_rename(path.encode("latin-1"), name.encode("latin-1"))

    # ---- a folder and everything in it (M110)
    def survey(self, path):
        files, folders, kilobytes = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_fatxw_survey(path.encode("latin-1"), ctypes.byref(files), ctypes.byref(folders),
                                        ctypes.byref(kilobytes))
        return code, files.value, folders.value, kilobytes.value

    def delete_tree(self, path, stop_at=None):
        """(code, entries deleted); B pressed once `stop_at` entries are deleted."""
        self.ticks = []

        def tick(done, total):
            self.ticks.append((done, total))
            return 1 if stop_at is not None and done >= stop_at else 0
        hook, deleted = TICK(tick), ctypes.c_uint32()
        code = self.lib.xo_fatxw_delete_tree(path.encode("latin-1"), ctypes.cast(hook, ctypes.c_void_p),
                                             ctypes.byref(deleted))
        return code, deleted.value


class Reader:
    """The kernel's own reader (kernel/fatx.c), mounted afresh.

    kernel/fatx.c holds one partition at a time, and the hook it reads it with: whoever mounted last is read by
    every reader. A reader used after a later one (tree_paths makes its own, as do many lines here) was then
    read through that later one's hook, and Python frees a hook with its reader: the kernel called freed
    memory. It mostly still held the hook; now and then the process died of an access violation inside
    xo_fat_read (seen from 13 to 15 December 2026, three runs of the whole suite in about ten), taking the
    modules after it with it. So: one hook for the whole process, never freed, that reads the image mounted
    last; and each reader mounts again before each of its readings, so that it reads its own image as it is
    now (the kernel's two kept sectors are forgotten at each mount)."""
    lib = None
    hook = None                                 # The one hook, kept for good.
    mounted = None                              # The image kernel/fatx.c was mounted on last.

    @staticmethod
    def read(sector, out):
        image = Reader.mounted
        data = image.read(sector - FIRST) if image is not None and sector >= FIRST else None
        if data is None:
            return 1
        ctypes.memmove(out, data, SECTOR)
        return 0

    def __init__(self, image):
        if Reader.lib is None:
            Reader.lib = load_renderer()
            Reader.hook = HOOK(Reader.read)
        self.image = image
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.code = self.mount()

    def mount(self):
        Reader.mounted = self.image
        return self.lib.xo_fatx_mount(self.fs, ctypes.cast(Reader.hook, ctypes.c_void_p), FIRST, self.image.sectors)

    def listing(self, directory=0):
        self.mount()
        entries = (FatEntry * 300)()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_fat_list(self.fs, directory, 0, entries, 300, ctypes.byref(count), ctypes.byref(more))
        return code, [(e.name.decode("latin-1"), e.directory, e.size, e.cluster) for e in entries[:count.value]]

    def find(self, path):
        directory, entry = 0, None
        for part in path.split("/"):
            code, entries = self.listing(directory)
            if code:
                return None
            entry = next((e for e in entries if e[0] == part), None)
            if entry is None:
                return None
            directory = entry[3]
        return entry

    def content(self, entry):
        self.mount()
        buffer, done = ctypes.create_string_buffer(entry[2] + 1), ctypes.c_uint32()
        code = self.lib.xo_fat_read(self.fs, entry[3], entry[2], 0, buffer, entry[2], ctypes.byref(done))
        return code, buffer.raw[:done.value]


# ---- what the partition holds, read independently of both C files

def table_value(image, cluster):
    size = 4 if image.wide else 2
    at = 0x1000 + cluster * size
    raw = image.data.get(at // SECTOR, bytes(SECTOR))
    return int.from_bytes(raw[at % SECTOR:at % SECTOR + size], "big")


def set_table(image, cluster, value):
    image.link(cluster, value)


def chain(image, first):
    end, out = (0xfffffff0 if image.wide else 0xfff0), []
    while first and len(out) <= image.clusters:
        out.append(first)
        value = table_value(image, first)
        if value >= end:
            break
        first = value
    return out


def free_clusters(image, count):
    return [c for c in range(1, image.clusters + 1) if table_value(image, c) == 0][:count]


def changes(before, after):
    out = []
    for s in sorted(set(before) | set(after)):
        a, b = before.get(s, bytes(SECTOR)), after.get(s, bytes(SECTOR))
        if a != b:
            out += [(s, i) for i in range(SECTOR) if a[i] != b[i]]
    return out


def only_ours(image, before, slot, clusters):
    """Every byte that changed lies in the new entry (64 bytes at `slot`), in a
    cluster of `clusters`, or in their entries of the table."""
    size, own = (4 if image.wide else 2), set(clusters)
    for s, i in changes(before, image.data):
        if slot and s == slot[0] and slot[1] <= i < slot[1] + 64:
            continue
        if s >= image.first_data and (s - image.first_data) // image.per_cluster + 1 in own:
            continue
        if 8 <= s < image.first_data and ((s - 8) * SECTOR + i) // size in own:
            continue
        return False
    return True


def entry_raw(image, slot):
    return image.data.get(slot[0], bytes(SECTOR))[slot[1]:slot[1] + 64]


def parent_cluster(image, path):
    parts = path.split("/")[:-1]
    if not parts:
        return image.root
    entry = Reader(image).find("/".join(parts))
    return entry[3] if entry else None


def created(disk, path, data=None):
    """Creates a folder (data None) or a file, and checks everything about it.
    None when all is right, else what is wrong."""
    image = disk.image
    before, old_root = dict(image.data), Reader(image).listing()
    code = disk.folder(path) if data is None else disk.file(path, data)
    if code != OK:
        return "%s: code %d" % (path, code)
    name = path.split("/")[-1]
    parent = parent_cluster(image, path)
    try:
        slot = image.find(parent, name)
    except KeyError:
        return path + ": no entry"
    raw = entry_raw(image, slot)
    first = int.from_bytes(raw[0x2c:0x30], "big")
    clusters = chain(image, first) if first else []
    expected = (bytes([len(name), 0x10 if data is None else 0]) + name.encode("ascii").ljust(42, b"\xff")
                + first.to_bytes(4, "big") + (len(data) if data else 0).to_bytes(4, "big") + STAMP.to_bytes(4, "big") * 3)
    if raw != expected:
        return path + ": entry " + raw.hex()
    if not only_ours(image, before, slot, clusters):
        return path + ": a byte changed outside"
    reader = Reader(image)
    entry = reader.find(path)
    if reader.code or entry is None or entry[1] != (data is None):
        return path + ": not read back"
    if data is None:
        if len(clusters) != 1 or reader.listing(entry[3]) != (OK, []):
            return path + ": not an empty folder"
    elif reader.content(entry) != (OK, data) or len(clusters) != -(-len(data) // (image.per_cluster * SECTOR)):
        return path + ": content not read back"
    if parent == image.root:
        code, root = reader.listing()
        if code or [e for e in root if e[0] != name] != old_root[1]:
            return path + ": the root's other entries changed"
    return None


def unchanged(disk, call, expected):
    before = dict(disk.image.data)
    code = call()
    if code != expected:
        return "code %d, expected %d" % (code, expected)
    if changes(before, disk.image.data):
        return "the partition changed"
    return None


def others_intact(image):
    reader = Reader(image)
    save = reader.find("Content/0000000000000000/Jeu/sauvegarde.bin")
    text = reader.find("name.txt")
    if reader.code or not save or reader.content(save) != (OK, SAVE) or reader.content(text) != (OK, TREE["name.txt"]):
        return "the files that are not XenonOS's are not read back as they were"
    return None


# ---- scenarios: None when right, else what is wrong

def scenario_series(lib, **layout):
    image = FatxImage(TREE, **layout)
    disk = Disk(lib, image)
    if disk.code != OK:
        return "open %d" % disk.code
    for path, data in (("XENONOS", None), ("XENONOS/MUSIQUE", None), ("XENONOS/MUSIQUE/ALBUM 1", None),
                       ("XENONOS/NOTES.TXT", TEXT), ("XENONOS/MUSIQUE/LONG.BIN", LONG), ("XENONOS/VIDE.TXT", b"")):
        problem = created(disk, path, data)
        if problem:
            return problem
    if layout.get("scatter"):
        long_chain = chain(image, Reader(image).find("XENONOS/MUSIQUE/LONG.BIN")[3])
        if all(b == a + 1 for a, b in zip(long_chain, long_chain[1:])):
            return "the free clusters between used ones were not taken"
    return others_intact(image)


def scenario_refusals(lib):
    image = FatxImage(TREE)
    disk = Disk(lib, image)
    checks = [
        (lambda: disk.folder("XENONOS/A"), NOT_FOUND),
        (lambda: disk.folder("Content/X"), OUTSIDE),
        (lambda: disk.folder("Cache/X"), OUTSIDE),
        (lambda: disk.folder("X"), OUTSIDE),
        (lambda: disk.file("name2.txt", TEXT), OUTSIDE),
        (lambda: disk.file("XENONOS", TEXT), OUTSIDE),
        (lambda: disk.folder(""), BAD_NAME),
        (lambda: disk.folder("XENONOS/.."), BAD_NAME),
        (lambda: disk.folder("XENONOS/a:b"), BAD_NAME),
        (lambda: disk.folder("XENONOS/" + "A" * 43), BAD_NAME),
        (lambda: disk.folder("XENONOS/ A"), BAD_NAME),
        (lambda: disk.folder("XENONOS/A."), BAD_NAME),
        (lambda: disk.folder("XENONOS/\xe9t\xe9"), BAD_NAME),
        (lambda: disk.folder("XENONOS/1/2/3/4/5/6/7/8"), BAD_NAME),
        (lambda: lib.xo_fatxw_file(b"XENONOS/BIG", b"x", 4096 * 16384 + 1, STAMP), NOT_FOUND),
    ]
    for call, expected in checks:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    for path, data in (("XENONOS", None), ("XENONOS/notes", None), ("XENONOS/LIRE.TXT", TEXT)):
        problem = created(disk, path, data)
        if problem:
            return problem
    for call, expected in [
        (lambda: disk.folder("XENONOS"), EXISTS),
        (lambda: disk.folder("xenonos"), EXISTS),
        (lambda: disk.folder("XENONOS/NOTES"), EXISTS),
        (lambda: disk.file("XENONOS/lire.txt", b"autre"), EXISTS),
        (lambda: disk.folder("XENONOS/LIRE.TXT/X"), NOT_FOLDER),
        (lambda: disk.folder("XENONOS/RIEN/X"), NOT_FOUND),
        (lambda: lib.xo_fatxw_file(b"XENONOS/BIG", b"x", 4096 * 16384 + 1, STAMP), TOO_LARGE),
    ]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    return others_intact(image)


def scenario_home_in_other_case(lib):
    image = FatxImage({"xenonos": {}, "Content": {"x": b"y"}})
    disk = Disk(lib, image)
    problem = unchanged(disk, lambda: disk.folder("XENONOS"), EXISTS)
    if problem:
        return problem
    before, taken = dict(image.data), free_clusters(image, 1)
    if disk.folder("XENONOS/A") != OK:
        return "not made inside the home spelt otherwise"
    if not Reader(image).find("xenonos/A") or not only_ours(image, before, image.find(2, "A"), taken):
        return "not where it was meant"
    image = FatxImage({"XENONOS": b"a file", "Content": {}})
    disk = Disk(lib, image)
    return (unchanged(disk, lambda: disk.folder("XENONOS"), EXISTS)
            or unchanged(disk, lambda: disk.folder("XENONOS/A"), NOT_FOLDER))


def scenario_deleted_place_kept(lib):
    image = FatxImage(TREE)
    disk = Disk(lib, image)
    deleted = (image.cluster_sector(1), 4 * 64)         # Efface.tmp, the fifth entry.
    if entry_raw(image, deleted)[0] != 0xe5:
        return "no deleted entry to keep"
    problem = created(disk, "XENONOS", None)
    if problem:
        return problem
    if image.find(1, "XENONOS")[1] != 6 * 64 or entry_raw(image, deleted)[0] != 0xe5:
        return "a deleted entry's place was taken"
    return None


def scenario_full_folder(lib):
    many = {"F%03d" % i: b"" for i in range(255)}
    image = FatxImage(many)
    disk = Disk(lib, image)
    problem = created(disk, "XENONOS", None)            # The very last place of the folder.
    if problem:
        return problem
    if image.find(1, "XENONOS") != (image.cluster_sector(1) + 31, 448):
        return "not in the last place"
    disk = Disk(lib, full_root())
    return unchanged(disk, lambda: disk.folder("XENONOS"), FOLDER_FULL)


def scenario_place_after(lib):
    image = FatxImage(TREE)
    sector, offset = image.cluster_sector(1), 7 * 64     # After the end of the root folder: hidden today.
    image.patch(sector, offset, FatxImage.entry("HIDDEN", False, 0, 0))
    disk = Disk(lib, image)
    return unchanged(disk, lambda: disk.folder("XENONOS"), BAD_CHAIN)


def scenario_no_space(lib):
    image = FatxImage(TREE, sectors=0x8000, per_cluster=8)
    mark = 0xfffffff7 if image.wide else 0xfff7
    for c in free_clusters(image, image.clusters)[2:]:  # Two free clusters left.
        set_table(image, c, mark)
    disk = Disk(lib, image)
    problem = created(disk, "XENONOS", None)
    if problem:
        return problem
    return (unchanged(disk, lambda: disk.file("XENONOS/TROP.BIN", bytes(3 * 8 * SECTOR)), NO_SPACE)
            or created(disk, "XENONOS/JUSTE.BIN", bytes(range(256)) * 16)
            or unchanged(disk, lambda: disk.folder("XENONOS/PLUS"), NO_SPACE))


def full_root():
    image = FatxImage({"F%03d" % i: b"" for i in range(255)})
    image.patch(image.cluster_sector(1) + 31, 448, FatxImage.entry("LAST", False, 0, 0))
    return image


def scenario_damaged(lib):
    for value in (1, 0):                                # The root's chain loops; it leads nowhere.
        image = full_root()
        set_table(image, 1, value)
        disk = Disk(lib, image)
        problem = unchanged(disk, lambda: disk.folder("XENONOS"), BAD_CHAIN)
        if problem:
            return problem
    for change in ((0, bytes([50])), (0x2c, (0x7fffffff).to_bytes(4, "big"))):
        image = FatxImage(TREE)
        sector, offset = image.find(1, "Cache")
        image.patch(sector, offset + change[0], change[1])
        disk = Disk(lib, image)
        problem = unchanged(disk, lambda: disk.folder("XENONOS"), BAD_CHAIN)
        if problem:
            return problem
    image = FatxImage(TREE)
    image.patch(0, 0, b"XTAG")
    if Disk(lib, image).code != NO_PARTITION:
        return "not a partition, opened"
    image = FatxImage(TREE)
    image.patch(0, 8, (12).to_bytes(4, "big"))
    disk = Disk(lib, image)
    if disk.code != BAD_GEOMETRY or disk.folder("XENONOS") != NOT_OPEN:
        return "a bad geometry, opened"
    return None


def scenario_not_kept(lib):
    image = FatxImage(TREE)
    disk = Disk(lib, image, corrupt_at=1)
    before = dict(image.data)
    if disk.folder("XENONOS") != WRITE_ERROR:
        return "a write the disk did not keep went unseen"
    taken = free_clusters(FatxImage(TREE), 1)
    if not only_ours(image, before, None, taken) or Reader(image).find("XENONOS"):
        return "more than the first cluster was written"
    return others_intact(image)


def scenario_taken_meanwhile(lib):
    image = FatxImage(TREE)
    taken = free_clusters(image, 1)[0]
    mark = 0xfffffff7 if image.wide else 0xfff7

    def meddle(disk, sector):
        if disk.writes == 1:
            set_table(image, taken, mark)               # Someone else took it after the scan.
    disk = Disk(lib, image, on_write=meddle)
    if disk.folder("XENONOS") != CHANGED:
        return "a cluster taken meanwhile went unseen"
    if table_value(image, taken) != mark or Reader(image).find("XENONOS"):
        return "the table or the folder was written all the same"
    return others_intact(image)


def scenario_fence(lib):
    """A byte of the root's sector changes between the writer's last two reads
    of it: writing its older copy would undo that change. The fence refuses."""
    image = FatxImage(TREE)
    slot = (image.cluster_sector(1), 6 * 64)
    state = {"done": False}

    def meddle(disk, sector):
        if sector == slot[0] and disk.writes == image.per_cluster + 1 and not state["done"]:
            state["done"] = True
            image.patch(slot[0], slot[1] + 64, b"\x00")   # The place after: still an end of the folder.
    disk = Disk(lib, image, on_read=meddle)
    if disk.folder("XENONOS") != FENCE:
        return "the fence let an older copy be written"
    raw = image.data[slot[0]]
    if raw[slot[1]] != 0xff or raw[slot[1] + 64] != 0:
        return "the root's sector was written all the same"
    return None


def scenario_cuts(lib, points=None):
    """The power cut at each write of a file of four clusters: the folder is then
    either without it, or with it whole; nothing else changes but clusters taken."""
    template = FatxImage(TREE)
    if Disk(lib, template).folder("XENONOS") != OK:
        return "no home"
    home = Reader(template).find("XENONOS")[3]
    taken = free_clusters(template, 4)
    total = 4 * template.per_cluster + 2                # Contents, one sector of the table, the entry.
    for k in points or range(1, total + 2):
        image = FatxImage(TREE)
        image.data = dict(template.data)
        disk = Disk(lib, image, cut_at=k)
        code = disk.file("XENONOS/LONG.BIN", LONG)
        if code != (OK if k > total else WRITE_ERROR):
            return "cut at %d: code %d" % (k, code)
        reader = Reader(image)
        listing = reader.listing(home)
        if listing[0] != OK:
            return "cut at %d: the folder cannot be read" % k
        if listing[1]:
            entry = reader.find("XENONOS/LONG.BIN")
            if not entry or reader.content(entry) != (OK, LONG):
                return "cut at %d: an entry for a file not whole" % k
        slot = (image.cluster_sector(home), 0)
        if not only_ours(image, template.data, slot, taken):
            return "cut at %d: a byte changed outside" % k
        problem = others_intact(image)
        if problem:
            return "cut at %d: %s" % (k, problem)
    return None


def scenario_not_open(lib):
    if lib.xo_fatxw_open(None, None, FIRST, 100) != READ_ERROR:
        return "opened without hooks"
    return None if lib.xo_fatxw_folder(b"XENONOS", STAMP) == NOT_OPEN else "wrote while not open"


# ---- by pieces (M91)

def with_videos(lib, **layout):
    """A partition with XENONOS/VIDEOS, and the cluster of VIDEOS."""
    image = FatxImage(TREE, **layout)
    disk = Disk(lib, image)
    for path in ("XENONOS", "XENONOS/VIDEOS"):
        if disk.folder(path) != OK:
            raise AssertionError(path)
    return image, disk, Reader(image).find("XENONOS/VIDEOS")[3]


def table_unchanged(image, before):
    """The table and every folder as before: only the contents of clusters free again may differ."""
    for s, i in changes(before, image.data):
        if s < image.first_data:
            return False
        if table_value(image, (s - image.first_data) // image.per_cluster + 1) != 0:
            return False
    return True


def scenario_stream_series(lib, bulk=False, **layout):
    image, disk, videos = with_videos(lib, **layout)
    if bulk:
        disk = Disk(lib, image, bulk=True)
    cluster = image.per_cluster * SECTOR
    films = (("VIDE.BIN", b""), ("UN.BIN", b"!"), ("GRAPPE.BIN", bytes(range(256)) * (cluster // 256)),
             ("GRAPPE1.BIN", bytes(cluster + 1)), ("GROS.BIN", bytes((i * 31 + i // 999) & 255 for i in range(50 * cluster + 123))))
    for name, data in films:
        before = dict(image.data)
        code = disk.pieces("XENONOS/VIDEOS/" + name, data)
        if code != OK:
            return "%s: code %d" % (name, code)
        slot = image.find(videos, name)
        raw = entry_raw(image, slot)
        first = int.from_bytes(raw[0x2c:0x30], "big")
        clusters = chain(image, first) if first else []
        expected = (bytes([len(name), 0]) + name.encode("ascii").ljust(42, b"\xff") + first.to_bytes(4, "big")
                    + len(data).to_bytes(4, "big") + STAMP.to_bytes(4, "big") * 3)
        if raw != expected:
            return name + ": entry " + raw.hex()
        if len(clusters) != -(-len(data) // cluster) or not only_ours(image, before, slot, clusters):
            return name + ": not its clusters only"
        reader = Reader(image)
        if reader.content(reader.find("XENONOS/VIDEOS/" + name)) != (OK, data):
            return name + ": not read back"
    if bulk and image.per_cluster not in disk.runs:
        return "no whole cluster written at once"
    if layout.get("scatter"):
        big = chain(image, Reader(image).find("XENONOS/VIDEOS/GROS.BIN")[3])
        if all(b == a + 1 for a, b in zip(big, big[1:])):
            return "the free clusters between used ones were not taken"
    return others_intact(image)


def scenario_stream_abandon(lib):
    for stop_after in (0, 1, 5):
        image, disk, videos = with_videos(lib)
        before = dict(image.data)
        if disk.begin("XENONOS/VIDEOS/ARRET.BIN") != OK:
            return "not begun"
        for _ in range(stop_after):
            if disk.append(bytes([7]) * (image.per_cluster * SECTOR)) != OK:
                return "not appended"
        if lib.xo_fatxw_abandon() != OK:
            return "not abandoned"
        if not table_unchanged(image, before) or Reader(image).listing(videos) != (OK, []):
            return "after %d clusters, the table not given back as it was" % stop_after
        if disk.folder("XENONOS/APRES") != OK:
            return "nothing written after abandoning"
    return None


def scenario_stream_no_space(lib):
    image, disk, videos = with_videos(lib, sectors=0x8000, per_cluster=8)
    mark = 0xfffffff7 if image.wide else 0xfff7
    for c in free_clusters(image, image.clusters)[3:]:     # Three free clusters left.
        set_table(image, c, mark)
    disk = Disk(lib, image)
    before = dict(image.data)
    cluster = image.per_cluster * SECTOR
    if disk.begin("XENONOS/VIDEOS/TROP.BIN") != OK or disk.append(bytes(5 * cluster)) != NO_SPACE:
        return "a full disk went unseen"
    if disk.append(bytes(cluster)) != BAD_CHUNK or lib.xo_fatxw_end() != BAD_CHUNK:
        return "went on after a failure"
    if lib.xo_fatxw_abandon() != OK or not table_unchanged(image, before):
        return "the clusters not given back"
    return None


def scenario_stream_scattered(lib):
    image, disk, videos = with_videos(lib, sectors=0x8000, per_cluster=8)
    mark = 0xfffffff7 if image.wide else 0xfff7
    for c in free_clusters(image, image.clusters)[1::2]:   # Every other free cluster used.
        set_table(image, c, mark)
    disk = Disk(lib, image)
    before = dict(image.data)
    if disk.begin("XENONOS/VIDEOS/EPARS.BIN") != OK:
        return "not begun"
    if disk.append(bytes((RUNS_MOST + 1) * image.per_cluster * SECTOR)) != SCATTERED:
        return "too many runs went unseen"
    if lib.xo_fatxw_abandon() != OK or not table_unchanged(image, before):
        return "the clusters not given back"
    return None


def scenario_stream_bad_chunk(lib):
    image, disk, videos = with_videos(lib)
    before = dict(image.data)
    cluster = image.per_cluster * SECTOR
    if disk.begin("XENONOS/VIDEOS/COURT.BIN") != OK or disk.append(bytes(cluster - 1)) != OK:
        return "not begun"
    if disk.append(bytes(cluster)) != BAD_CHUNK or lib.xo_fatxw_end() != BAD_CHUNK:
        return "a piece after a short one was taken"
    if lib.xo_fatxw_abandon() != OK or not table_unchanged(image, before):
        return "the clusters not given back"
    return None


def scenario_stream_refusals(lib):
    image, disk, videos = with_videos(lib)
    if disk.pieces("XENONOS/VIDEOS/LA.BIN", b"deja") != OK:
        return "not written"
    for call, expected in [(lambda: disk.begin("XENONOS/VIDEOS/la.bin"), EXISTS),
                           (lambda: disk.begin("Content/X.BIN"), OUTSIDE),
                           (lambda: disk.begin("XENONOS"), OUTSIDE),
                           (lambda: disk.begin("XENONOS/RIEN/X.BIN"), NOT_FOUND),
                           (lambda: disk.begin("XENONOS/VIDEOS/a:b"), BAD_NAME),
                           (lambda: disk.append(b"x"), NOT_OPEN),
                           (lambda: lib.xo_fatxw_end(), NOT_OPEN)]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    if disk.begin("XENONOS/VIDEOS/UN.BIN") != OK:
        return "not begun"
    for call, expected in [(lambda: disk.begin("XENONOS/VIDEOS/DEUX.BIN"), BUSY),
                           (lambda: disk.folder("XENONOS/AUTRE"), BUSY),
                           (lambda: disk.file("XENONOS/AUTRE.TXT", b"x"), BUSY),
                           (lambda: Disk(lib, image).code, BUSY)]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    if lib.xo_fatxw_abandon() != OK or disk.folder("XENONOS/AUTRE") != OK:
        return "not free again after abandoning"
    return None


def scenario_stream_taken_meanwhile(lib):
    image, disk, videos = with_videos(lib)
    taken = free_clusters(image, 1)[0]
    mark = 0xfffffff7 if image.wide else 0xfff7

    def meddle(d, sector):
        if d.writes == 1:
            set_table(image, taken, mark)               # Someone else took it meanwhile.
    disk = Disk(lib, image, on_write=meddle)
    if disk.begin("XENONOS/VIDEOS/PRIS.BIN") != OK or disk.append(bytes(image.per_cluster * SECTOR)) != CHANGED:
        return "a cluster taken meanwhile went unseen"
    if lib.xo_fatxw_abandon() != CHANGED or table_value(image, taken) != mark:
        return "someone else's mark was given back"
    return others_intact(image)


def scenario_stream_fence(lib):
    """A byte of the table changes between the writer's two reads of its sector:
    writing the older copy would undo it. The fence refuses."""
    image, disk, videos = with_videos(lib)
    taken = free_clusters(image, 6)
    state = {"done": False}
    table = 8 + taken[0] * (4 if image.wide else 2) // SECTOR

    def meddle(d, sector):
        if sector == table and d.writes == image.per_cluster and not state["done"]:
            state["done"] = True
            set_table(image, taken[5], 0xfffffff7 if image.wide else 0xfff7)
    disk = Disk(lib, image, on_read=meddle)
    if disk.begin("XENONOS/VIDEOS/CLOT.BIN") != OK or disk.append(bytes(image.per_cluster * SECTOR)) != FENCE:
        return "the fence let an older copy of the table be written"
    if table_value(image, taken[5]) == 0 or table_value(image, taken[0]) != 0:
        return "the table was written all the same"
    return None if lib.xo_fatxw_abandon() == OK else "not abandoned"


def scenario_stream_not_kept(lib):
    image, disk, videos = with_videos(lib)
    before = dict(image.data)
    disk = Disk(lib, image, corrupt_at=3)
    if disk.begin("XENONOS/VIDEOS/MAL.BIN") != OK or disk.append(bytes(2 * image.per_cluster * SECTOR)) != WRITE_ERROR:
        return "a sector the disk did not keep went unseen"
    if lib.xo_fatxw_abandon() != OK or not table_unchanged(image, before):
        return "the clusters not given back"
    return None


def scenario_stream_bulk_not_kept(lib):
    """M94: a cluster written at once, one of its sectors not kept: seen, everything given back."""
    image, disk, videos = with_videos(lib)
    before = dict(image.data)
    disk = Disk(lib, image, corrupt_at=7, bulk=True)
    if disk.begin("XENONOS/VIDEOS/MAL.BIN") != OK or disk.append(bytes(2 * image.per_cluster * SECTOR)) != WRITE_ERROR:
        return "a sector of a whole cluster not kept went unseen"
    if lib.xo_fatxw_abandon() != OK or not table_unchanged(image, before):
        return "the clusters not given back"
    return None


def scenario_stream_entry_kept(lib):
    """The entry written wrong: what it points to is not given back."""
    data = bytes(3 * 32 * SECTOR + 9)
    image, disk, videos = with_videos(lib)
    counting = Disk(lib, image)
    if counting.pieces("XENONOS/VIDEOS/COMPTE.BIN", data) != OK:
        return "not written"
    last = counting.writes
    image, disk, videos = with_videos(lib)
    disk = Disk(lib, image, corrupt_at=last)
    if disk.pieces("XENONOS/VIDEOS/COMPTE.BIN", data) != WRITE_ERROR:
        return "an entry not kept went unseen"
    first = free_clusters(FatxImage(TREE), 3)[2]           # After XENONOS and VIDEOS.
    if lib.xo_fatxw_abandon() != CHANGED or table_value(image, first) == 0:
        return "clusters given back under an entry"
    return None


def scenario_stream_cuts(lib, points=None):
    template, disk, videos = with_videos(lib)
    data = bytes((i * 7) & 255 for i in range(3 * template.per_cluster * SECTOR + 100))
    taken = free_clusters(template, 4)
    total = 4 * template.per_cluster + 4 + 1                  # Contents, one table write a cluster, the entry.
    for k in points or range(1, total + 2):
        image = FatxImage(TREE)
        image.data = dict(template.data)
        disk = Disk(lib, image, cut_at=k)
        code = disk.pieces("XENONOS/VIDEOS/COUPE.BIN", data)
        lib.xo_fatxw_abandon()                              # The power is gone: nothing more is written.
        if code != (OK if k > total else WRITE_ERROR):
            return "cut at %d: code %d" % (k, code)
        reader = Reader(image)
        listing = reader.listing(videos)
        if listing[0] != OK:
            return "cut at %d: the folder cannot be read" % k
        if listing[1] and reader.content(reader.find("XENONOS/VIDEOS/COUPE.BIN")) != (OK, data):
            return "cut at %d: an entry for a file not whole" % k
        if not only_ours(image, template.data, (image.cluster_sector(videos), 0), taken):
            return "cut at %d: a byte changed outside" % k
        problem = others_intact(image)
        if problem:
            return "cut at %d: %s" % (k, problem)
    return None


# ---- deleting and moving (M96)

def entry_of(image, path):
    """(slot, raw entry, chain) of an entry of the partition."""
    parent = parent_cluster(image, path)
    slot = image.find(parent, path.split("/")[-1])
    raw = entry_raw(image, slot)
    first = int.from_bytes(raw[0x2c:0x30], "big")
    return slot, raw, chain(image, first) if first else []


def only_bytes(image, before, allowed_sectors_bytes, table_clusters):
    """Every byte that changed is one of `allowed_sectors_bytes` ((sector, offset)) or in
    the entries of the table of `table_clusters`."""
    size, own = (4 if image.wide else 2), set(table_clusters)
    for s, i in changes(before, image.data):
        if (s, i) in allowed_sectors_bytes:
            continue
        if 8 <= s < image.first_data and ((s - 8) * SECTOR + i) // size in own:
            continue
        return False
    return True


def deleted(disk, path, shared=False):
    """Deletes `path` and checks everything about it. None when all is right."""
    image = disk.image
    before = dict(image.data)
    slot, raw, clusters = entry_of(image, path)
    code = disk.delete(path)
    if code != OK:
        return "%s: code %d" % (path, code)
    if entry_raw(image, slot) != b"\xe5" + raw[1:]:
        return path + ": the entry not marked deleted, or more of it changed"
    if not only_bytes(image, before, {slot}, [] if shared else clusters):
        return path + ": a byte changed outside the entry and its chain"
    if not shared and any(table_value(image, c) != 0 for c in clusters):
        return path + ": its clusters not given back"
    reader = Reader(image)
    if reader.code or reader.find(path) is not None:
        return path + ": still read"
    parent = "/".join(path.split("/")[:-1])
    if parent and (reader.find(parent) is None or reader.listing(reader.find(parent)[3])[0] != OK):
        return path + ": its folder no longer read"
    return others_intact(image)


def moved(disk, path, folder, spelt=None):
    """Moves `path` into `folder` (`spelt` so on the disk) and checks everything about it."""
    image = disk.image
    before = dict(image.data)
    slot, raw, clusters = entry_of(image, path)
    name = path.split("/")[-1]
    content = Reader(image).content(Reader(image).find(path)) if not raw[1] & 0x10 else None
    code = disk.move(path, folder)
    if code != OK:
        return "%s -> %s: code %d" % (path, folder, code)
    folder = spelt or folder
    target = Reader(image).find(folder)
    new = image.find(target[3], name)
    if entry_raw(image, new) != raw:
        return path + ": the new entry is not the same 64 bytes"
    if entry_raw(image, slot) != b"\xe5" + raw[1:]:
        return path + ": the old entry not marked deleted, or more of it changed"
    allowed = {slot} | {(new[0], new[1] + i) for i in range(64)}
    if not only_bytes(image, before, allowed, []):
        return path + ": a byte changed outside the two entries"
    reader = Reader(image)
    if reader.find(path) is not None or reader.find(folder + "/" + name) is None:
        return path + ": not where it went, or still where it was"
    if content is not None and reader.content(reader.find(folder + "/" + name)) != content:
        return path + ": not read back where it went"
    return others_intact(image)


def scenario_delete_series(lib, **layout):
    image = FatxImage(TREE, **layout)
    disk = Disk(lib, image)
    for path, data in (("XENONOS", None), ("XENONOS/MUSIQUE", None), ("XENONOS/VIDE", None), ("XENONOS/A", None),
                       ("XENONOS/A/B.TXT", TEXT), ("XENONOS/NOTES.TXT", TEXT), ("XENONOS/MUSIQUE/LONG.BIN", LONG),
                       ("XENONOS/RIEN.TXT", b"")):
        if (disk.folder(path) if data is None else disk.file(path, data)) != OK:
            return "not made: " + path
    if disk.pieces("XENONOS/MUSIQUE/GROS.BIN", bytes((i * 3) & 255 for i in range(9 * 16384 + 5))) != OK:
        return "not written by pieces"
    problem = unchanged(disk, lambda: disk.delete("XENONOS/MUSIQUE"), NOT_EMPTY)
    if problem:
        return problem
    for path in ("XENONOS/MUSIQUE/LONG.BIN", "XENONOS/NOTES.TXT", "XENONOS/RIEN.TXT", "XENONOS/VIDE",
                 "XENONOS/MUSIQUE/GROS.BIN", "XENONOS/MUSIQUE", "XENONOS/A/B.TXT", "XENONOS/A"):
        problem = deleted(disk, path)
        if problem:
            return problem
    if Reader(image).listing(Reader(image).find("XENONOS")[3]) != (OK, []):
        return "XENONOS not empty at the end"
    # What was given back is taken again.
    freed = free_clusters(image, 4)
    if created(disk, "XENONOS/APRES.BIN", LONG) or entry_of(image, "XENONOS/APRES.BIN")[2] != freed:
        return "the clusters given back not taken again"
    return others_intact(image)


def scenario_delete_refusals(lib):
    image = FatxImage(TREE)
    disk = Disk(lib, image)
    for call, expected in [(lambda: disk.delete("XENONOS"), OUTSIDE), (lambda: disk.delete("XENONOS/X"), NOT_FOUND),
                           (lambda: disk.delete("name.txt"), OUTSIDE), (lambda: disk.delete("Cache"), OUTSIDE),
                           (lambda: disk.delete("Content/0000000000000000"), OUTSIDE),
                           (lambda: disk.delete(""), BAD_NAME), (lambda: disk.move("name.txt", "XENONOS"), OUTSIDE)]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    for path, data in (("XENONOS", None), ("XENONOS/A", None), ("XENONOS/A/B.TXT", TEXT), ("XENONOS/LIRE.TXT", TEXT),
                       ("XENONOS/MUSIQUE", None), ("XENONOS/MUSIQUE/b.txt", b"autre")):
        if (disk.folder(path) if data is None else disk.file(path, data)) != OK:
            return "not made: " + path
    for call, expected in [
        (lambda: disk.delete("XENONOS"), OUTSIDE), (lambda: disk.delete("xenonos"), OUTSIDE),
        (lambda: disk.delete("XENONOS/A"), NOT_EMPTY), (lambda: disk.delete("XENONOS/RIEN"), NOT_FOUND),
        (lambda: disk.delete("XENONOS/LIRE.TXT/X"), NOT_FOLDER), (lambda: disk.delete("XENONOS/A/.."), BAD_NAME),
        (lambda: disk.delete("Content/0000000000000000/Jeu/sauvegarde.bin"), OUTSIDE),
        (lambda: disk.move("XENONOS/A/B.TXT", "XENONOS/A"), EXISTS),
        (lambda: disk.move("XENONOS/A/B.TXT", "XENONOS/MUSIQUE"), EXISTS),       # b.txt is there.
        (lambda: disk.move("XENONOS/A", "XENONOS/MUSIQUE"), IS_FOLDER),
        (lambda: disk.move("XENONOS/A/B.TXT", "Content"), OUTSIDE),
        (lambda: disk.move("XENONOS/A/B.TXT", "Cache"), OUTSIDE),
        (lambda: disk.move("XENONOS/A/B.TXT", "XENONOS/RIEN"), NOT_FOUND),
        (lambda: disk.move("XENONOS/A/B.TXT", "XENONOS/LIRE.TXT"), NOT_FOLDER),
        (lambda: disk.move("XENONOS/A/RIEN.TXT", "XENONOS"), NOT_FOUND),
        (lambda: disk.move("XENONOS/A/B.TXT", "XENONOS/A/.."), BAD_NAME),
    ]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    if disk.begin("XENONOS/EN COURS.BIN") != OK:
        return "not begun"
    for call, expected in [(lambda: disk.delete("XENONOS/LIRE.TXT"), BUSY),
                           (lambda: disk.move("XENONOS/LIRE.TXT", "XENONOS/A"), BUSY)]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    if lib.xo_fatxw_abandon() != OK:
        return "not abandoned"
    # A full folder takes nothing in.
    image = FatxImage({"XENONOS": {"PLEIN": {"F%03d" % i: b"" for i in range(255)}, "X.TXT": b"x"}})
    plein = Reader(image).find("XENONOS/PLEIN")[3]
    image.patch(image.cluster_sector(plein) + 31, 448, FatxImage.entry("LAST", False, 0, 0))
    disk = Disk(lib, image)
    return unchanged(disk, lambda: disk.move("XENONOS/X.TXT", "XENONOS/PLEIN"), FOLDER_FULL)


def with_long(lib):
    image = FatxImage(TREE)
    disk = Disk(lib, image)
    for path, data in (("XENONOS", None), ("XENONOS/MUSIQUE", None), ("XENONOS/LONG.BIN", LONG)):
        if (disk.folder(path) if data is None else disk.file(path, data)) != OK:
            raise AssertionError(path)
    return image, disk


def scenario_delete_bad_chain(lib):
    """A chain that loops, ends too soon, goes on too long or leads to a free
    cluster, an entry without a chain: refused, nothing written."""
    end = 0xffffffff
    for damage in ("loop", "short", "long", "free", "no chain", "folder without chain"):
        image, disk = with_long(lib)
        slot, raw, clusters = entry_of(image, "XENONOS/LONG.BIN")
        if damage == "loop":
            set_table(image, clusters[-1], clusters[0])
        elif damage == "short":
            set_table(image, clusters[1], end)
        elif damage == "long":
            spare = free_clusters(image, 1)[0]
            set_table(image, clusters[-1], spare)
            set_table(image, spare, end)
        elif damage == "free":
            set_table(image, clusters[1], 0)
        elif damage == "no chain":
            image.patch(slot[0], slot[1] + 0x2c, bytes(4))
        else:
            folder = image.find(Reader(image).find("XENONOS")[3], "MUSIQUE")
            image.patch(folder[0], folder[1] + 0x2c, bytes(4))
        disk = Disk(lib, image)
        path = "XENONOS/MUSIQUE" if damage.startswith("folder") else "XENONOS/LONG.BIN"
        problem = unchanged(disk, lambda: disk.delete(path), BAD_CHAIN)
        if problem:
            return damage + ": " + problem
    return None


def scenario_delete_shared(lib):
    """Two entries on one chain (a move cut by the power), one in a folder
    below: deleting the first gives nothing back, the second everything."""
    image, disk = with_long(lib)
    slot, raw, clusters = entry_of(image, "XENONOS/LONG.BIN")
    musique = Reader(image).find("XENONOS/MUSIQUE")[3]
    image.patch(image.cluster_sector(musique), 0, raw)
    disk = Disk(lib, image)
    problem = deleted(disk, "XENONOS/LONG.BIN", shared=True)
    if problem:
        return problem
    reader = Reader(image)
    if reader.content(reader.find("XENONOS/MUSIQUE/LONG.BIN")) != (OK, LONG):
        return "the other entry's file no longer read"
    return deleted(disk, "XENONOS/MUSIQUE/LONG.BIN")


def scenario_delete_changed_meanwhile(lib):
    """The chain changed by someone else once the entry is marked: nothing
    more given back."""
    image, disk = with_long(lib)
    slot, raw, clusters = entry_of(image, "XENONOS/LONG.BIN")

    def meddle(d, sector):
        if d.writes == 1:
            set_table(image, clusters[1], 0)
    disk = Disk(lib, image, on_write=meddle)
    if disk.delete("XENONOS/LONG.BIN") != CHANGED:
        return "a chain changed meanwhile went unseen"
    if table_value(image, clusters[0]) != clusters[1] or table_value(image, clusters[2]) != clusters[3]:
        return "the table was written all the same"
    return others_intact(image)


def scenario_move_series(lib, **layout):
    image = FatxImage(TREE, **layout)
    disk = Disk(lib, image)
    for path in ("XENONOS", "XENONOS/MUSIQUE", "XENONOS/IMAGES", "XENONOS/MUSIQUE/ALBUM"):
        if disk.folder(path) != OK:
            return "not made: " + path
    if disk.pieces("XENONOS/CHANSON.M4A", LONG) != OK or disk.file("XENONOS/VIDE.TXT", b"") != OK:
        return "not written"
    for path, folder in (("XENONOS/CHANSON.M4A", "XENONOS/MUSIQUE"), ("XENONOS/MUSIQUE/CHANSON.M4A", "XENONOS/MUSIQUE/ALBUM"),
                         ("XENONOS/MUSIQUE/ALBUM/CHANSON.M4A", "XENONOS"), ("XENONOS/CHANSON.M4A", "xenonos/images"),
                         ("XENONOS/VIDE.TXT", "XENONOS/IMAGES")):
        problem = moved(disk, path, folder, folder.upper())
        if problem:
            return problem
    # Moved, then deleted: everything given back.
    return deleted(disk, "XENONOS/IMAGES/CHANSON.M4A") or deleted(disk, "XENONOS/IMAGES/VIDE.TXT")


def scenario_delete_cuts(lib, points=None):
    """The power cut at each write of a deletion whose chain spans two sectors
    of the table: the file is then whole, or gone with only lost clusters."""
    template = FatxImage(TREE)
    if Disk(lib, template).folder("XENONOS") != OK:
        return "no home"
    mark = 0xfffffff7 if template.wide else 0xfff7
    per = SECTOR // (4 if template.wide else 2)
    for c in free_clusters(template, template.clusters):
        if c >= per - 2:
            break
        set_table(template, c, mark)
    if Disk(lib, template).file("XENONOS/LONG.BIN", LONG) != OK:
        return "not written"
    slot, raw, clusters = entry_of(template, "XENONOS/LONG.BIN")
    if clusters != list(range(per - 2, per + 2)):
        return "the chain does not span two sectors of the table: %r" % clusters
    total = 3                                           # The entry, two sectors of the table.
    for k in points or range(1, total + 2):
        image = FatxImage(TREE)
        image.data = dict(template.data)
        disk = Disk(lib, image, cut_at=k)
        code = disk.delete("XENONOS/LONG.BIN")
        if code != (OK if k > total else WRITE_ERROR):
            return "cut at %d: code %d" % (k, code)
        reader = Reader(image)
        entry = reader.find("XENONOS/LONG.BIN")
        if entry is not None and (reader.content(entry) != (OK, LONG) or k > 1):
            return "cut at %d: an entry for a file not whole" % k
        if not only_bytes(image, template.data, {slot}, clusters):
            return "cut at %d: a byte changed outside" % k
        problem = others_intact(image)
        if problem:
            return "cut at %d: %s" % (k, problem)
    return None


def scenario_move_cuts(lib):
    """The power cut at each write of a move: the file is in one folder or in
    both (then deleting one gives nothing back), never in none."""
    template, disk = with_long(lib)
    for k in (1, 2, 3):
        image = FatxImage(TREE)
        image.data = dict(template.data)
        disk = Disk(lib, image, cut_at=k)
        code = disk.move("XENONOS/LONG.BIN", "XENONOS/MUSIQUE")
        if code != (OK if k > 2 else WRITE_ERROR):
            return "cut at %d: code %d" % (k, code)
        reader = Reader(image)
        there = [p for p in ("XENONOS/LONG.BIN", "XENONOS/MUSIQUE/LONG.BIN") if reader.find(p)]
        if there != {1: ["XENONOS/LONG.BIN"], 2: ["XENONOS/LONG.BIN", "XENONOS/MUSIQUE/LONG.BIN"],
                     3: ["XENONOS/MUSIQUE/LONG.BIN"]}[k]:
            return "cut at %d: found in %r" % (k, there)
        if any(reader.content(reader.find(p)) != (OK, LONG) for p in there):
            return "cut at %d: not read back" % k
        if k == 2:
            disk = Disk(lib, image)
            problem = deleted(disk, "XENONOS/LONG.BIN", shared=True) or deleted(disk, "XENONOS/MUSIQUE/LONG.BIN")
            if problem:
                return "cut at 2: " + problem
    return None


# ---- renaming (M109)

def name_bytes(slot):
    """The bytes of an entry a renaming may change: its length and its name."""
    return {slot} | {(slot[0], slot[1] + i) for i in range(2, 44)}


def renamed(disk, path, name):
    """Renames `path` to `name` and checks everything about it. None when all is right."""
    image = disk.image
    before = dict(image.data)
    slot, raw, clusters = entry_of(image, path)
    folder = raw[1] & 0x10
    reader = Reader(image)
    old = reader.find(path)
    content = reader.listing(old[3]) if folder else reader.content(old)
    code = disk.rename(path, name)
    if code != OK:
        return "%s -> %s: code %d" % (path, name, code)
    if entry_raw(image, slot) != bytes([len(name)]) + raw[1:2] + name.encode("ascii").ljust(42, b"\xff") + raw[44:]:
        return path + ": the entry is not the old one with the new name"
    if not only_bytes(image, before, name_bytes(slot), []):
        return path + ": a byte changed outside the entry's name"
    if [c for c in sorted(set(before) | set(image.data)) if before.get(c) != image.data.get(c)] != [slot[0]]:
        return path + ": more than one sector written"
    reader = Reader(image)
    parent = "/".join(path.split("/")[:-1])
    new = reader.find(parent + "/" + name)
    if new is None or new[3] != old[3] or new[2] != old[2] or new[1] != old[1]:
        return path + ": not read back under its new name"
    if name.lower() != path.split("/")[-1].lower() and reader.find(path) is not None:
        return path + ": still read under its old name"
    if (reader.listing(new[3]) if folder else reader.content(new)) != content:
        return path + ": its content not read back"
    return others_intact(image)


def scenario_rename_series(lib, **layout):
    image = FatxImage(TREE, **layout)
    disk = Disk(lib, image)
    for path, data in (("XENONOS", None), ("XENONOS/MUSIQUE", None), ("XENONOS/MUSIQUE/b.txt", b"dedans"),
                       ("XENONOS/NOTES.TXT", TEXT), ("XENONOS/VIDE.TXT", b""), ("XENONOS/X.TXT", b"x")):
        if (disk.folder(path) if data is None else disk.file(path, data)) != OK:
            return "not made: " + path
    if disk.pieces("XENONOS/MUSIQUE/LONG.BIN", LONG) != OK:
        return "not written by pieces"
    if deleted(disk, "XENONOS/X.TXT"):
        return "not deleted"
    longest = "A" * 38 + ".txt"
    for path, name in (("XENONOS/NOTES.TXT", "Lettre (1).txt"), ("XENONOS/MUSIQUE", "Ma musique"),
                       ("XENONOS/Ma musique/LONG.BIN", "long-2_final.bin"), ("XENONOS/VIDE.TXT", "vide.txt"),
                       ("XENONOS/vide.txt", longest), ("XENONOS/" + longest, "X.TXT"),   # A deleted entry's name.
                       ("XENONOS/Lettre (1).txt", "N"), ("XENONOS/Ma musique", "MUSIQUE")):
        problem = renamed(disk, path, name)
        if problem:
            return problem
    writes = disk.writes
    problem = unchanged(disk, lambda: disk.rename("XENONOS/N", "N"), OK)
    if problem or disk.writes != writes:
        return "the same name: " + (problem or "written")
    # Renamed, then deleted: everything given back.
    return deleted(disk, "XENONOS/MUSIQUE/long-2_final.bin") or deleted(disk, "XENONOS/N")


def scenario_rename_refusals(lib):
    image = FatxImage(TREE)
    disk = Disk(lib, image)
    for call, expected in [(lambda: disk.rename("name.txt", "autre.txt"), OUTSIDE),
                           (lambda: disk.rename("Cache", "Autre"), OUTSIDE),
                           (lambda: disk.rename("Content/0000000000000000", "Autre"), OUTSIDE),
                           (lambda: disk.rename("XENONOS/X", "Y"), NOT_FOUND)]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    for path, data in (("XENONOS", None), ("XENONOS/A", None), ("XENONOS/A/B.TXT", TEXT), ("XENONOS/A/c.txt", b"c"),
                       ("XENONOS/LIRE.TXT", TEXT)):
        if (disk.folder(path) if data is None else disk.file(path, data)) != OK:
            return "not made: " + path
    for call, expected in [
        (lambda: disk.rename("XENONOS", "AUTRE"), OUTSIDE), (lambda: disk.rename("xenonos", "AUTRE"), OUTSIDE),
        (lambda: disk.rename("Content/0000000000000000/Jeu/sauvegarde.bin", "x.bin"), OUTSIDE),
        (lambda: disk.rename("XENONOS/A/B.TXT", "C.TXT"), EXISTS), (lambda: disk.rename("XENONOS/A", "lire.txt"), EXISTS),
        (lambda: disk.rename("XENONOS/A/RIEN.TXT", "D.TXT"), NOT_FOUND),
        (lambda: disk.rename("XENONOS/LIRE.TXT/X", "D.TXT"), NOT_FOLDER),
        (lambda: disk.rename("XENONOS/A/..", "D"), BAD_NAME),
    ] + [(lambda bad=bad: disk.rename("XENONOS/LIRE.TXT", bad), BAD_NAME)
         for bad in ("", "a/b", "a\\b", " lire", "lire ", ".lire", "lire.", "A" * 43, "a*b", "a:b", "caf\xe9",
                     "XENONOS/LIRE2.TXT", "a\tb")]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    if disk.begin("XENONOS/EN COURS.BIN") != OK:
        return "not begun"
    problem = unchanged(disk, lambda: disk.rename("XENONOS/LIRE.TXT", "D.TXT"), BUSY)
    if problem:
        return problem
    return None if lib.xo_fatxw_abandon() == OK else "not abandoned"


def scenario_rename_cuts(lib):
    """The power cut, or the disk that does not keep it: the old name stays."""
    template, disk = with_long(lib)
    for cut, corrupt, expected in ((1, None, WRITE_ERROR), (2, None, OK), (None, 1, WRITE_ERROR)):
        image = FatxImage(TREE)
        image.data = dict(template.data)
        slot, raw, clusters = entry_of(image, "XENONOS/LONG.BIN")
        disk = Disk(lib, image, cut_at=cut, corrupt_at=corrupt)
        code = disk.rename("XENONOS/LONG.BIN", "COURT.BIN")
        if code != expected:
            return "cut %r, corrupt %r: code %d" % (cut, corrupt, code)
        if cut == 1 and (changes(template.data, image.data) or Reader(image).find("XENONOS/LONG.BIN") is None):
            return "cut at 1: something changed"
        if corrupt is None and not only_bytes(image, template.data, name_bytes(slot), []):
            return "cut %r: a byte changed outside the name" % cut
    return None


# ---- a folder and everything in it (M110)

Z = bytes(range(256)) * 70
ALBUM = {"a.txt": TEXT, "SOUS": {"b.bin": LONG, "PLUS": {"c.txt": b"c" * 700}, "VIDE": {}}, "z.bin": Z}
CONTENTS = {"XENONOS/ALBUM/a.txt": TEXT, "XENONOS/ALBUM/SOUS/b.bin": LONG, "XENONOS/ALBUM/SOUS/PLUS/c.txt": b"c" * 700,
            "XENONOS/ALBUM/z.bin": Z}


def make_tree(disk, path, tree):
    if disk.folder(path) != OK:
        raise AssertionError(path)
    for name, data in tree.items():
        if isinstance(data, dict):
            make_tree(disk, path + "/" + name, data)
        elif disk.file(path + "/" + name, data) != OK:
            raise AssertionError(name)


def with_album(lib, album=ALBUM, **layout):
    image = FatxImage(TREE, **layout)
    disk = Disk(lib, image)
    for path, data in (("XENONOS", None), ("XENONOS/GARDE.TXT", TEXT), ("XENONOS/AUTRE", None),
                       ("XENONOS/AUTRE/x.txt", b"x")):
        if (disk.folder(path) if data is None else disk.file(path, data)) != OK:
            raise AssertionError(path)
    make_tree(disk, "XENONOS/ALBUM", album)
    return image, Disk(lib, image)


def tree_paths(image, path):
    reader, out, todo = Reader(image), [], [path]
    while todo:
        p = todo.pop()
        entry = reader.find(p)
        out.append(p)
        if entry[1]:
            todo += [p + "/" + e[0] for e in reader.listing(entry[3])[1]]
    return out


def kept_intact(image):
    reader = Reader(image)
    if (reader.content(reader.find("XENONOS/GARDE.TXT")) != (OK, TEXT)
            or reader.content(reader.find("XENONOS/AUTRE/x.txt")) != (OK, b"x")):
        return "the rest of XENONOS changed"
    return others_intact(image)


def what_is_left_is_whole(image):
    """Every file still read under XENONOS/ALBUM holds what it held."""
    reader = Reader(image)
    if reader.find("XENONOS/ALBUM") is None:
        return None
    for p in tree_paths(image, "XENONOS/ALBUM"):
        entry = reader.find(p)
        if entry is None or reader.code:
            return p + ": listed but not found"
        if not entry[1] and reader.content(entry) != (OK, CONTENTS[p]):
            return p + ": not whole"
    return None


def tree_gone(disk, path):
    """Deletes `path` and everything in it, and checks everything about it."""
    image = disk.image
    before = dict(image.data)
    paths = tree_paths(image, path)
    slots, raws, clusters = set(), {}, []
    for p in paths:
        slot, raw, chain_ = entry_of(image, p)
        slots.add(slot)
        raws[slot] = raw
        clusters += chain_
    code, deleted = disk.delete_tree(path)
    if (code, deleted) != (OK, len(paths)):
        return "%s: code %d, %d deleted of %d" % (path, code, deleted, len(paths))
    if disk.ticks != [(i, len(paths)) for i in range(1, len(paths) + 1)]:
        return path + ": told %r" % disk.ticks
    if any(entry_raw(image, s) != b"\xe5" + raws[s][1:] for s in slots):
        return path + ": an entry not marked deleted, or more of it changed"
    if not only_bytes(image, before, slots, clusters):
        return path + ": a byte changed outside the entries and their chains"
    if any(table_value(image, c) != 0 for c in clusters):
        return path + ": clusters not given back"
    if Reader(image).find(path) is not None:
        return path + ": still read"
    return kept_intact(image)


def scenario_tree_series(lib, **layout):
    image, disk = with_album(lib, **layout)
    before = dict(image.data)
    kilobytes = sum(-(-len(d) // 1024) for d in CONTENTS.values())
    if disk.survey("XENONOS/ALBUM") != (OK, 4, 3, kilobytes) or changes(before, image.data):
        return "counted %r" % (disk.survey("XENONOS/ALBUM"),)
    if disk.survey("XENONOS/ALBUM/SOUS/VIDE") != (OK, 0, 0, 0):
        return "an empty folder not counted empty"
    problem = tree_gone(disk, "XENONOS/ALBUM/SOUS/VIDE") or tree_gone(disk, "XENONOS/ALBUM")
    if problem:
        return problem
    # What was given back is taken again.
    freed = free_clusters(image, 4)
    if created(disk, "XENONOS/APRES.BIN", LONG) or entry_of(image, "XENONOS/APRES.BIN")[2] != freed:
        return "the clusters given back not taken again"
    return kept_intact(image)


def scenario_tree_refusals(lib):
    image = FatxImage(TREE)
    disk = Disk(lib, image)
    checks = [(lambda: disk.delete_tree("XENONOS/A")[0], NOT_FOUND), (lambda: disk.delete_tree("Cache")[0], OUTSIDE),
              (lambda: disk.delete_tree("Content")[0], OUTSIDE), (lambda: disk.delete_tree("")[0], BAD_NAME),
              (lambda: disk.survey("Content/0000000000000000")[0], OUTSIDE)]
    for call, expected in checks:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    image, disk = with_album(lib)
    for call, expected in [
        (lambda: disk.delete_tree("XENONOS")[0], OUTSIDE), (lambda: disk.delete_tree("xenonos")[0], OUTSIDE),
        (lambda: disk.survey("XENONOS")[0], OUTSIDE), (lambda: disk.delete_tree("XENONOS/GARDE.TXT")[0], NOT_FOLDER),
        (lambda: disk.survey("XENONOS/GARDE.TXT")[0], NOT_FOLDER), (lambda: disk.delete_tree("XENONOS/RIEN")[0], NOT_FOUND),
        (lambda: disk.delete_tree("XENONOS/ALBUM/..")[0], BAD_NAME),
        (lambda: disk.delete_tree("Content/0000000000000000/Jeu")[0], OUTSIDE),
    ]:
        problem = unchanged(disk, call, expected)
        if problem:
            return problem
    if disk.begin("XENONOS/EN COURS.BIN") != OK:
        return "not begun"
    for call in (lambda: disk.delete_tree("XENONOS/ALBUM")[0], lambda: disk.survey("XENONOS/ALBUM")[0]):
        problem = unchanged(disk, call, BUSY)
        if problem:
            return problem
    return None if lib.xo_fatxw_abandon() == OK else "not abandoned"


def nested(levels):
    tree = {"fond.txt": b"f"}
    for i in range(levels, 0, -1):
        tree = {"N%d" % i: tree}
    return tree


def scenario_tree_damaged(lib):
    """Each damage below the folder, in what would be deleted last: refused
    before anything is written."""
    end = 0xffffffff
    for damage in ("short", "free", "long name", "loop", "folder without chain", "too deep", "too many"):
        if damage == "too deep":
            album = {"a.txt": TEXT}
            album.update(nested(8))
            image = FatxImage({**TREE, "XENONOS": {"ALBUM": album}})
        elif damage == "too many":
            image = FatxImage({**TREE, "XENONOS": {"ALBUM": {"a.txt": TEXT, "A": {"A%03d" % i: {} for i in range(128)},
                                                            "B": {"B%03d" % i: {} for i in range(128)}}}})
        else:
            image, disk = with_album(lib)
            slot, raw, clusters = entry_of(image, "XENONOS/ALBUM/z.bin")
            sous = Reader(image).find("XENONOS/ALBUM/SOUS")[3]
            if damage == "short":                       # Two clusters: it ends after the first.
                set_table(image, clusters[0], end)
            elif damage == "free":
                set_table(image, clusters[1], 0)
            elif damage == "long name":                 # Below: what is in ALBUM and SOUS would go first.
                deep = entry_of(image, "XENONOS/ALBUM/SOUS/PLUS/c.txt")[0]
                image.patch(deep[0], deep[1], bytes([50]))
            elif damage == "loop":
                album = Reader(image).find("XENONOS/ALBUM")[3]
                image.patch(image.cluster_sector(sous), 192, FatxImage.entry("BOUCLE", True, album, 0))
            else:
                image.patch(image.cluster_sector(sous), 192, FatxImage.entry("SANS", True, 0, 0))
        disk = Disk(lib, image)
        expected = TOO_MANY if damage.startswith("too") else BAD_CHAIN
        problem = (unchanged(disk, lambda: disk.survey("XENONOS/ALBUM")[0], expected)
                   or unchanged(disk, lambda: disk.delete_tree("XENONOS/ALBUM")[0], expected))
        if problem:
            return damage + ": " + problem
    return None


def scenario_tree_stop(lib):
    """B after two entries: the rest whole, then finished."""
    image, disk = with_album(lib)
    if disk.delete_tree("XENONOS/ALBUM", stop_at=2) != (STOPPED, 2) or disk.ticks != [(1, 8), (2, 8)]:
        return "not stopped after two: %r" % disk.ticks
    problem = what_is_left_is_whole(image)
    if problem:
        return problem
    if disk.survey("XENONOS/ALBUM")[1:3] != (2, 3):
        return "what is left counted %r" % (disk.survey("XENONOS/ALBUM"),)
    return tree_gone(disk, "XENONOS/ALBUM")


def scenario_tree_cuts(lib):
    """The power cut at each write: what is left is whole, and the deletion
    can be done again to the end."""
    template, disk = with_album(lib)
    finished = False
    for k in range(1, 40):
        image = FatxImage(TREE)
        image.data = dict(template.data)
        disk = Disk(lib, image, cut_at=k)
        code, deleted = disk.delete_tree("XENONOS/ALBUM")
        if code == OK:
            finished = True
            break
        if code != WRITE_ERROR:
            return "cut at %d: code %d" % (k, code)
        problem = what_is_left_is_whole(image) or kept_intact(image)
        if problem:
            return "cut at %d: %s" % (k, problem)
        disk = Disk(lib, image)                         # Cut after the folder was marked: already gone.
        if disk.delete_tree("XENONOS/ALBUM")[0] not in (OK, NOT_FOUND) or Reader(image).find("XENONOS/ALBUM") is not None:
            return "cut at %d: not finished afterwards" % k
        problem = kept_intact(image)
        if problem:
            return "cut at %d, finished: %s" % (k, problem)
    return None if finished else "never finished"


def scenario_tree_shared(lib):
    """An entry inside sharing its chain with one outside (a move cut by the
    power): the one outside keeps it."""
    image, disk = with_long(lib)
    slot, raw, clusters = entry_of(image, "XENONOS/LONG.BIN")
    musique = Reader(image).find("XENONOS/MUSIQUE")[3]
    image.patch(image.cluster_sector(musique), 0, raw)
    disk = Disk(lib, image)
    if disk.delete_tree("XENONOS/MUSIQUE") != (OK, 2):
        return "not deleted"
    reader = Reader(image)
    if reader.content(reader.find("XENONOS/LONG.BIN")) != (OK, LONG) or any(table_value(image, c) == 0 for c in clusters):
        return "the chain given back under the entry outside"
    return others_intact(image)


def all_good(lib):
    for scenario in (lambda: scenario_series(lib), scenario_refusals, scenario_home_in_other_case,
                     scenario_deleted_place_kept, scenario_full_folder, scenario_place_after, scenario_no_space,
                     scenario_damaged, scenario_not_kept, scenario_taken_meanwhile, scenario_fence,
                     lambda: scenario_cuts(lib, [1, 64, 128, 129, 130, 131]),
                     lambda: scenario_stream_series(lib), scenario_stream_abandon, scenario_stream_no_space,
                     scenario_stream_bad_chunk, scenario_stream_refusals, scenario_stream_taken_meanwhile,
                     scenario_stream_fence, scenario_stream_not_kept, scenario_stream_entry_kept,
                     lambda: scenario_stream_cuts(lib, [1, 33, 34, 66, 131, 132, 133, 134]),
                     lambda: scenario_stream_series(lib, bulk=True), scenario_stream_bulk_not_kept,
                     lambda: scenario_delete_series(lib), scenario_delete_refusals, scenario_delete_bad_chain,
                     scenario_delete_shared, scenario_delete_changed_meanwhile, lambda: scenario_move_series(lib),
                     scenario_delete_cuts, scenario_move_cuts, lambda: scenario_rename_series(lib),
                     scenario_rename_refusals, scenario_rename_cuts, lambda: scenario_tree_series(lib),
                     scenario_tree_refusals, scenario_tree_damaged, scenario_tree_stop, scenario_tree_cuts,
                     scenario_tree_shared):
        try:
            if (scenario() if scenario.__name__ == "<lambda>" else scenario(lib)) is not None:
                return False
        except Exception:
            return False
    return True


FAULTS = [
    ("the fence open", "        if (w.old[i] != data[i] && !allowed(number, i)) return XO_FATXW_FENCE;",
     "        if (w.old[i] != data[i] && !allowed(number, i) && 0) return XO_FATXW_FENCE;"),
    ("the new entry's place too wide", "at < w.slot_offset + ENTRY) return 1;", "at < w.slot_offset + 2u * ENTRY) return 1;"),
    ("the table not read again", "            if (table_value(w.fresh, w.own[i]) != 0u) return XO_FATXW_CHANGED;\n", ""),
    ("not read back", "        if (w.back[i] != data[i]) return XO_FATXW_WRITE_ERROR;      /* Not kept as written. */",
     "        if (0) return XO_FATXW_WRITE_ERROR;"),
    ("the entry before the table",
     "    if ((code = write_table()) != XO_FATXW_OK) return code;\n"
     "    if ((code = write_entry(name, length, folder, size, stamp)) != XO_FATXW_OK) return code;\n",
     "    if ((code = write_entry(name, length, folder, size, stamp)) != XO_FATXW_OK) return code;\n"
     "    if ((code = write_table()) != XO_FATXW_OK) return code;\n"),
    ("a deleted place taken again", "                if (size == 0u || size == 0xffu) {",
     "                if (size == 0u || size == 0xffu || size == 0xe5u) {"),
    ("the place after not checked",                         # V1.47.0: the same rule, as it is written now.
     "                    if (size != 0u && size != 0xffu) return XO_FATXW_BAD_CHAIN;\n", ""),
    ("outside XENONOS",
     "    if (lengths[0] != sizeof(home) - 1u || !same((const u8 *)home, names[0], lengths[0])) return XO_FATXW_OUTSIDE;\n",
     ""),
    ("names compared with their case", "        if (lower(a[i]) != lower((u8)b[i])) return 0;",
     "        if (lower(a[i]) != lower((u8)b[i]) || a[i] != (u8)b[i]) return 0;"),
    ("a cluster in use taken", "        if (table_value(w.back, c) == 0u) w.own[w.owned++] = c;",
     "        w.own[w.owned++] = c;"),
    # By pieces (M91).
    ("the clusters not given back", "                table_set(w.fresh, c, 0u);\n                changed = 1;\n",
     "                changed = 1;\n"),
    ("given back under an entry",
     "    if (!vacant(w.fresh[st.slot_offset])) return XO_FATXW_CHANGED;\n"
     "    for (u32 r = 0; r < st.runs; ++r) {", "    for (u32 r = 0; r < st.runs; ++r) {"),
    ("the chain not linked", "        table_set(w.fresh, st.last, c);\n    }\n    st.cached = BAD;", "    }\n    st.cached = BAD;"),
    ("a used cluster taken by pieces", "        if (table_value(st.table, c) == 0u) {\n            *found = c;",
     "        if (c > 0u) {\n            *found = c;"),
    ("a fresh sector not read back",
     "        if (w.back[i] != data[i]) return XO_FATXW_WRITE_ERROR;      /* Not kept as written (M91). */",
     "        if (0) return XO_FATXW_WRITE_ERROR;"),
    ("still free not checked by pieces",
     "    if (table_value(w.fresh, c) != 0u) return XO_FATXW_CHANGED;\n    table_set(w.fresh, c, last_mark());",
     "    table_set(w.fresh, c, last_mark());"),
    ("a piece after a short one", "    if (!data || st.short_seen) {", "    if (!data) {"),
    # A whole cluster at once (M94).
    ("a whole cluster not read back",
     "            if (check[i] != data[s * SECTOR + i]) return XO_FATXW_WRITE_ERROR;  /* Not kept as written (M94). */",
     "            if (check[i] != data[s * SECTOR + i] && 0) return XO_FATXW_WRITE_ERROR;"),
    # put_cluster's own check that the cluster was taken (owned) is kept as a second
    # guard: every path takes the cluster first, so taking it out cannot be seen.
    # Deleting and moving (M96).
    ("XENONOS itself deleted", "if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* Never",
     "if ((code = resolve(path, 1, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* Never"),
    ("a folder with something in it deleted",
     "    if (f.folder && (code = empty(f.cluster)) != XO_FATXW_OK) return code;",
     "    if (f.folder && (code = empty(f.cluster)) != XO_FATXW_OK && 0) return code;"),
    ("a chain that ends too soon deleted", "        if (!f.folder && count != most) return XO_FATXW_BAD_CHAIN;",
     "        if (!f.folder && count != most && 0) return XO_FATXW_BAD_CHAIN;"),
    ("a chain too long deleted", "u32 most = f.folder ? w.clusters : f.size / cluster_bytes + (f.size % cluster_bytes != 0u);",
     "u32 most = f.folder ? w.clusters : f.size / cluster_bytes + (f.size % cluster_bytes != 0u) + 1u;"),
    ("the table freed before the entry",
     "    if ((code = mark_deleted(f.sector, f.offset)) != XO_FATXW_OK) return code;\n"
     "    /* 2. Its clusters given back, unless another entry still starts there. */\n"
     "    if (f.cluster && owners == 1u) code = free_chain(f.cluster);\n",
     "    if (f.cluster && owners == 1u && (code = free_chain(f.cluster)) != XO_FATXW_OK) return code;\n"
     "    code = mark_deleted(f.sector, f.offset);\n"),
    ("a chain still used given back", "    if (f.cluster && owners == 1u) code = free_chain(f.cluster);",
     "    if (f.cluster) code = free_chain(f.cluster);"),
    ("the folders below not looked at", "                        if ((p[1] & FOLDER_BIT) && place) {",
     "                        if ((p[1] & FOLDER_BIT) && place && 0) {"),
    ("a chain changed meanwhile given back", "                if (value < 1u || value > w.clusters) return XO_FATXW_CHANGED;\n", ""),
    ("a folder moved", "    if (f.folder) return XO_FATXW_IS_FOLDER;                /* Files only. */\n", ""),
    ("moved over a name already there", "    if (there.here) return XO_FATXW_EXISTS;                 /* Its own folder too. */\n", ""),
    ("the old entry kept by a move",
     "(references). */\n    if ((code = mark_deleted(f.sector, f.offset)) != XO_FATXW_OK) return code;\n",
     "(references). */\n"),
    ("more than the first byte marked", "    w.slot_offset = at;\n    u32 code = put(number, w.fresh);",
     "    w.slot_offset = at;\n    w.fresh[at + 1u] ^= 1u;\n    u32 code = put(number, w.fresh);"),
    # Renaming (M109).
    ("renamed over a name already there",
     "    if (other.here && (other.sector != f.sector || other.offset != f.offset)) return XO_FATXW_EXISTS;\n", ""),
    ("a name the writer does not write",
     "    if (!good_name(new_name, fresh)) return XO_FATXW_BAD_NAME;          /* Too long too, or a folder's path. */\n", ""),
    ("XENONOS itself renamed", "if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* XENONOS: never (M109)",
     "if ((code = resolve(path, 1, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* XENONOS: never (M109)"),
    ("more than the name written", "    p[0] = (u8)fresh;\n", "    p[0] = (u8)fresh;\n    p[0x34] ^= 1u;\n"),
    ("the old length kept", "    p[0] = (u8)fresh;\n", ""),
    ("the end of the old name kept", "    for (u32 i = 0; i < NAME_MOST; ++i) p[2u + i] = i < fresh ? (u8)new_name[i] : 0xffu;",
     "    for (u32 i = 0; i < fresh; ++i) p[2u + i] = (u8)new_name[i];"),
    ("the same name written again", "    if (unchanged) return XO_FATXW_OK;                                  /* Nothing to write. */\n", ""),
    ("the case alone refused",
     "    if (other.here && (other.sector != f.sector || other.offset != f.offset)) return XO_FATXW_EXISTS;",
     "    if (other.here) return XO_FATXW_EXISTS;"),
    # The checks after the write (found again by the new name, no longer by the old one)
    # and the entry read again just before are second guards: put() already reads back.
    # A folder and everything in it (M110).
    ("XENONOS itself deleted whole",
     "if ((code = resolve(path, 0, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* XENONOS: never (M110)",
     "if ((code = resolve(path, 1, &parent, &name, &length)) != XO_FATXW_OK) return code;   /* XENONOS: never (M110)"),
    ("the tree not checked first",
     "    if ((code = survey(f.cluster, &files, &folders, &kilobytes)) != XO_FATXW_OK) return code;   /* First. */\n",
     "    (void)kilobytes;\n"),
    ("a loop not seen", "                            if (tree.cluster[i] == place) return XO_FATXW_BAD_CHAIN;   /* A loop. */",
     "                            if (tree.cluster[i] == place && 0) return XO_FATXW_BAD_CHAIN;"),
    ("too deep let through", "if (known == TREE_FOLDERS || tree.depth[k] + 1u >= TREE_DEPTH) return XO_FATXW_TOO_MANY;",
     "if (known == TREE_FOLDERS) return XO_FATXW_TOO_MANY;"),
    ("a name too long let through by the check",
     "                    if (p[0] > NAME_MOST || place > w.clusters) return XO_FATXW_BAD_CHAIN;\n"
     "                    if (p[1] & FOLDER_BIT) {",
     "                    if (place > w.clusters) return XO_FATXW_BAD_CHAIN;\n                    if (p[1] & FOLDER_BIT) {"),
    ("a file's chain not checked first",
     "                        if (place ? count != most : size != 0u) return XO_FATXW_BAD_CHAIN;\n", ""),
    ("B not obeyed", "        if (tick && tick(done, total)) return XO_FATXW_STOPPED;            /* B, between two. */",
     "        if (tick) tick(done, total);"),
    ("the folder itself kept", "    code = delete_named(parent, name, length);\n", "    code = XO_FATXW_OK;\n"),
    ("the table's sector read once for a whole chain",
     "        if (number != cached) {                 /* M110: one read for each sector of the table. */",
     "        if (cached == BAD) {"),
    # TREE_FOLDERS is kept by the array's size: taking it out would write past it, which proves nothing.
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WriterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = build()

    def test_home_folders_and_files_wide_table(self):
        self.assertIsNone(scenario_series(self.lib))

    def test_home_folders_and_files_narrow_table(self):
        self.assertFalse(FatxImage({}, sectors=0x40000).wide)
        self.assertIsNone(scenario_series(self.lib, sectors=0x40000))

    def test_free_clusters_between_used_ones(self):
        self.assertIsNone(scenario_series(self.lib, scatter=True))

    def test_refusals_change_nothing(self):
        self.assertIsNone(scenario_refusals(self.lib))

    def test_home_in_another_case_and_a_file_called_xenonos(self):
        self.assertIsNone(scenario_home_in_other_case(self.lib))

    def test_a_deleted_entry_keeps_its_place(self):
        self.assertIsNone(scenario_deleted_place_kept(self.lib))

    def test_a_full_folder(self):
        self.assertIsNone(scenario_full_folder(self.lib))

    def test_the_place_after_the_new_entry_must_end_the_folder(self):
        self.assertIsNone(scenario_place_after(self.lib))

    def test_no_space(self):
        self.assertIsNone(scenario_no_space(self.lib))

    def test_damaged_partitions(self):
        self.assertIsNone(scenario_damaged(self.lib))

    def test_a_write_the_disk_does_not_keep(self):
        self.assertIsNone(scenario_not_kept(self.lib))

    def test_a_cluster_taken_meanwhile(self):
        self.assertIsNone(scenario_taken_meanwhile(self.lib))

    def test_the_fence(self):
        self.assertIsNone(scenario_fence(self.lib))

    def test_the_power_cut_at_every_write(self):
        self.assertIsNone(scenario_cuts(self.lib))

    def test_nothing_before_it_is_open(self):
        self.assertIsNone(scenario_not_open(build()))

    # ---- by pieces (M91)
    def test_by_pieces_wide_table(self):
        self.assertIsNone(scenario_stream_series(self.lib))

    def test_by_pieces_narrow_table(self):
        self.assertIsNone(scenario_stream_series(self.lib, sectors=0x40000))

    def test_by_pieces_between_used_clusters(self):
        self.assertIsNone(scenario_stream_series(self.lib, scatter=True))

    def test_abandoned_at_any_point(self):
        self.assertIsNone(scenario_stream_abandon(self.lib))

    def test_a_disk_that_fills_up(self):
        self.assertIsNone(scenario_stream_no_space(self.lib))

    def test_free_space_too_scattered(self):
        self.assertIsNone(scenario_stream_scattered(self.lib))

    def test_a_piece_after_a_short_one(self):
        self.assertIsNone(scenario_stream_bad_chunk(self.lib))

    def test_by_pieces_refusals_and_one_at_a_time(self):
        self.assertIsNone(scenario_stream_refusals(self.lib))

    def test_by_pieces_a_cluster_taken_meanwhile(self):
        self.assertIsNone(scenario_stream_taken_meanwhile(self.lib))

    def test_by_pieces_the_fence(self):
        self.assertIsNone(scenario_stream_fence(self.lib))

    def test_by_pieces_a_sector_not_kept(self):
        self.assertIsNone(scenario_stream_not_kept(self.lib))

    def test_nothing_given_back_under_an_entry(self):
        self.assertIsNone(scenario_stream_entry_kept(self.lib))

    def test_whole_clusters_at_once(self):
        self.assertIsNone(scenario_stream_series(self.lib, bulk=True))
        self.assertIsNone(scenario_stream_series(self.lib, bulk=True, scatter=True))
        self.assertIsNone(scenario_stream_bulk_not_kept(self.lib))

    def test_by_pieces_the_power_cut_at_every_write(self):
        self.assertIsNone(scenario_stream_cuts(self.lib))

    # ---- deleting and moving (M96)
    def test_delete_wide_table(self):
        self.assertIsNone(scenario_delete_series(self.lib))

    def test_delete_narrow_table(self):
        self.assertIsNone(scenario_delete_series(self.lib, sectors=0x40000))

    def test_delete_between_used_clusters(self):
        self.assertIsNone(scenario_delete_series(self.lib, scatter=True))

    def test_delete_and_move_refusals_change_nothing(self):
        self.assertIsNone(scenario_delete_refusals(self.lib))

    def test_a_damaged_chain_is_not_deleted(self):
        self.assertIsNone(scenario_delete_bad_chain(self.lib))

    def test_two_entries_on_one_chain(self):
        self.assertIsNone(scenario_delete_shared(self.lib))

    def test_a_chain_changed_meanwhile(self):
        self.assertIsNone(scenario_delete_changed_meanwhile(self.lib))

    def test_move(self):
        self.assertIsNone(scenario_move_series(self.lib))
        self.assertIsNone(scenario_move_series(self.lib, sectors=0x40000))

    def test_delete_the_power_cut_at_every_write(self):
        self.assertIsNone(scenario_delete_cuts(self.lib))

    def test_move_the_power_cut_at_every_write(self):
        self.assertIsNone(scenario_move_cuts(self.lib))

    # ---- renaming (M109)
    def test_rename(self):
        self.assertIsNone(scenario_rename_series(self.lib))
        self.assertIsNone(scenario_rename_series(self.lib, sectors=0x40000))

    def test_rename_refusals_change_nothing(self):
        self.assertIsNone(scenario_rename_refusals(self.lib))

    def test_rename_the_power_cut(self):
        self.assertIsNone(scenario_rename_cuts(self.lib))

    # ---- a folder and everything in it (M110)
    def test_a_folder_and_everything_in_it(self):
        self.assertIsNone(scenario_tree_series(self.lib))
        self.assertIsNone(scenario_tree_series(self.lib, sectors=0x40000))
        self.assertIsNone(scenario_tree_series(self.lib, scatter=True))

    def test_a_folder_and_everything_in_it_refusals(self):
        self.assertIsNone(scenario_tree_refusals(self.lib))

    def test_a_damaged_tree_changes_nothing(self):
        self.assertIsNone(scenario_tree_damaged(self.lib))

    def test_b_between_two_entries(self):
        self.assertIsNone(scenario_tree_stop(self.lib))

    def test_a_tree_the_power_cut_at_every_write(self):
        self.assertIsNone(scenario_tree_cuts(self.lib))

    def test_a_tree_with_a_chain_shared_outside(self):
        self.assertIsNone(scenario_tree_shared(self.lib))

    # V1.21.1: the loop in four parts (tests/parties.py), each a test that another process may run.
    PARTS = 4

    def rules_taken_out(self, number):
        for name, *change in part(FAULTS, number, self.PARTS):
            self.assertFalse(all_good(build(change)), name)

    def test_each_rule_taken_out_is_noticed(self):
        self.assertTrue(all_good(self.lib))
        self.rules_taken_out(0)

    def test_each_rule_taken_out_is_noticed_2(self):
        self.rules_taken_out(1)

    def test_each_rule_taken_out_is_noticed_3(self):
        self.rules_taken_out(2)

    def test_each_rule_taken_out_is_noticed_4(self):
        self.rules_taken_out(3)


class KernelTests(unittest.TestCase):
    """Since M88 the kernel holds the writer, for the empty folder XENONOS
    and (M89) the file BONJOUR.TXT inside it, from kernel/disk.c only,
    behind the driver's gate."""

    def test_one_caller_one_folder(self):
        self.assertIn('"kernel/fatx_write.c"', (ROOT / "scripts/build.py").read_text(encoding="utf-8"))
        users = {}
        for source in (ROOT / "kernel").glob("*.c"):
            text = source.read_text(encoding="utf-8")
            calls = re.findall(r"xo_fatxw_(open|folder|file)\(", text)
            if calls and source.name != "fatx_write.c":
                users[source.name] = calls
        # V1.8.0: a folder the user names (xo_disk_new_folder), the last one.
        self.assertEqual(users, {"disk.c": ["open", "folder", "open", "file", "open", "folder", "open", "open", "folder"]})
        pieces = {}
        for source in (ROOT / "kernel").glob("*.c"):                    # By pieces: the copy only (M92).
            found = re.findall(r"xo_fatxw_(begin|append|end|abandon|cluster_bytes)\(", source.read_text(encoding="utf-8"))
            if found and source.name != "fatx_write.c":
                pieces[source.name] = found
        self.assertEqual(pieces, {"disk.c": ["begin", "cluster_bytes", "append", "end", "abandon"]})
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("            xo_hdd_write_gate(1);\n            code = xo_fatxw_folder(\"XENONOS\", stamp);\n"
                      "            xo_hdd_write_gate(0);\n", disk)
        self.assertIn("            xo_hdd_write_gate(1);\n"
                      "            code = xo_fatxw_file(\"XENONOS/BONJOUR.TXT\", text, size, stamp);\n"
                      "            xo_hdd_write_gate(0);\n", disk)                   # M89.
        self.assertIn("            xo_hdd_write_gate(1);\n            for (u32 i = 0; i < 4u && !code; ++i) {\n"
                      "                u32 one = xo_fatxw_folder(paths[i], stamp);\n", disk)  # M90.
        self.assertIn('{"XENONOS/IMAGES", "XENONOS/MUSIQUE", "XENONOS/VIDEOS", "XENONOS/TEXTES"}', disk)

    def test_delete_and_move_from_disk_c_only(self):
        # M97: from the menu's START, after the confirmation, through kernel/disk.c, behind the gate.
        users = {}
        for source in (ROOT / "kernel").glob("*.c"):
            found = re.findall(r"xo_fatxw_(delete|move)\(", source.read_text(encoding="utf-8"))
            if found and source.name != "fatx_write.c":
                users[source.name] = found
        self.assertEqual(users, {"disk.c": ["delete", "move"]})
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("        xo_hdd_write_gate(1);\n        code = xo_fatxw_delete(path);\n"
                      "        xo_hdd_write_gate(0);\n", disk)
        self.assertIn("        xo_hdd_write_gate(1);\n        code = xo_fatxw_move(path, folder);\n"
                      "        xo_hdd_write_gate(0);\n", disk)

    def test_a_tree_from_disk_c_only(self):
        # M110: the check reads only (the gate closed); the deletion behind the gate.
        users = {}
        for source in (ROOT / "kernel").glob("*.c"):
            found = re.findall(r"xo_fatxw_(survey|delete_tree)\(", source.read_text(encoding="utf-8"))
            if found and source.name != "fatx_write.c":
                users[source.name] = found
        self.assertEqual(users, {"disk.c": ["survey", "delete_tree"]})
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("    u32 code = path ? hard_writer() : XO_FATXW_BAD_NAME;\n"
                      "    if (!code) code = xo_fatxw_survey(path, files, folders, kilobytes);\n    return code;\n", disk)
        self.assertIn("        xo_hdd_write_gate(1);\n        code = xo_fatxw_delete_tree(path, tick, deleted);\n"
                      "        xo_hdd_write_gate(0);\n", disk)

    def test_rename_from_disk_c_only(self):
        # M109: from the menu's START, after the keyboard and the confirmation, behind the gate.
        users = {}
        for source in (ROOT / "kernel").glob("*.c"):
            found = re.findall(r"xo_fatxw_rename\(", source.read_text(encoding="utf-8"))
            if found and source.name != "fatx_write.c":
                users[source.name] = found
        self.assertEqual(users, {"disk.c": ["xo_fatxw_rename("]})
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("        xo_hdd_write_gate(1);\n        code = xo_fatxw_rename(path, name);\n"
                      "        xo_hdd_write_gate(0);\n", disk)

    def test_the_driver_has_three_commands(self):
        hdd = (ROOT / "kernel/hdd.c").read_text(encoding="utf-8")
        self.assertEqual(sorted(set(re.findall(r"xo_mmio_write8\(COMMAND, (0x[0-9a-f]+)\)", hdd))), ["0x24", "0x34", "0xec"])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ReaderTests(unittest.TestCase):
    """The readers of these tests themselves (see Reader): one used after a later one reads its own image, and
    the kernel never calls a hook that was freed."""

    def test_a_reader_used_after_a_later_one_that_is_gone(self):
        import gc
        lib = build()
        album, _ = with_album(lib)
        videos, _, _ = with_videos(lib)
        strangers = []

        def stranger(sector, out):
            strangers.append(sector)
            return 1

        for turn in range(40):
            first = Reader(album)                           # kernel/fatx.c is mounted on the album,
            Reader(videos).listing()                        # then on another image, by a reader gone at once.
            gc.collect()
            others = [HOOK(stranger) for _ in range(64)]    # Whatever takes a freed hook's place.
            names = [e[0] for e in first.listing(first.find("XENONOS")[3])[1]]
            self.assertIn("ALBUM", names, turn)             # Its own image, not the other one,
            self.assertNotIn("VIDEOS", names, turn)
            self.assertEqual(first.content(first.find("XENONOS/GARDE.TXT")), (OK, TEXT), turn)
            del others
        self.assertEqual(strangers, [])                     # and never another function.

    def test_one_hook_for_good(self):
        album, _ = with_album(build())
        a, b = Reader(album), Reader(album)
        self.assertIs(Reader.hook, a.hook)
        self.assertIs(a.hook, b.hook)
        self.assertIs(Reader.mounted, album)


if __name__ == "__main__":
    unittest.main()
