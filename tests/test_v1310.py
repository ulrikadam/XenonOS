"""V1.31.0 (the user's "Oui, continue", 8 December 2026): the USB key gets the hard disk's commands (a new
folder, delete, a folder deleted whole, move, rename, a copy from the hard disk), kernel/fat_write.c.

The writer runs here on Windows x64 against FAT32 keys built by tests/fat_image.py; what it leaves is read
back by a checker of this file, written apart from the kernel's reader and from the writer: the boot sector,
both tables equal entry for entry (their top 4 bits as they were), every chain whole, no cluster used twice,
no cluster taken that no entry uses, every long name matching its short entry, no two short names alike in a
folder, "." and "..", the FSInfo's free count. Then the protections, each tried with every command
(xo_fatw_protected: xenon.elf, NOYAU.ELF, FreeMyXe.ini, BadUpdatePayload, Content, System Volume Information,
every .SAV), the key compared whole before and after; the sectors written (never the partition table, the
boot sector, the reserved sectors but FSInfo's two words); a key that changes a sector under the writer's
feet, one that does not keep what it is given, the power cut at every write. Each rule is then taken out of
the writer, one at a time (FAULTS): each must be noticed.

Nothing here was observed on a console.
"""
import ctypes
import re
import struct
import subprocess
import unittest
from pathlib import Path

from fat_image import END, FatImage, SECTOR, checksum
from native_video import find_zig
from parties import part

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "kernel/fat_write.c"
STAMP = 0x5A8C6000
(OK, READ_ERROR, WRITE_ERROR, NO_PARTITION, BAD_GEOMETRY, BAD_CHAIN, OUTSIDE, BAD_NAME, EXISTS, NOT_FOUND,
 NOT_FOLDER, FOLDER_FULL, NO_SPACE, FENCE, CHANGED, TOO_LARGE, NOT_OPEN, BUSY, SCATTERED, BAD_CHUNK,
 NOT_EMPTY, IS_FOLDER, TOO_MANY, STOPPED, PROTECTED) = range(25)
CLUSTERS = 65600                            # FAT32 from 65 525 clusters (the specification).
READ = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
WRITE = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
READ_MANY = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
WRITE_MANY = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
SYNC = ctypes.CFUNCTYPE(ctypes.c_uint32)
TICK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)

LONG = bytes((i * 7 + i // 300) & 255 for i in range(3 * 4096 + 1000))
TREE = {
    "xenon.elf": b"L" * 700,
    "NOYAU.ELF": b"K" * 3000,
    "FreeMyXe.ini": b"[x]\r\n",
    "BadUpdatePayload": {"xell-2f.bin": b"X" * 600},
    "Content": {"0000000000000000": {"save.bin": b"s" * 100}},
    "System Volume Information": {"IndexerVolumeGuid": b"g" * 76},
    "REGLAGES.SAV": bytes(512),
    "Pictures": {"Vacances au lac.png": bytes(range(256)) * 9, "Notes.txt": b"hello"},
    "Audio": {},
    "APP": {"PULSAR.XOA": b"p" * 2000, "PULSAR.SAV": bytes(512)},
    "Games": {"Emulator": {"Maker": {"Console": {"jeu.bin": b"n" * 1500, "Images": {"jeu.png": b"i" * 900}}}}},
    "Lisez-moi.txt": b"Texte",
    "Lecture seule.txt": ("ro", b"ro"),
}
PROTECTED_PATHS = ["xenon.elf", "NOYAU.ELF", "noyau.elf", "FreeMyXe.ini", "BadUpdatePayload",
                   "BadUpdatePayload/xell-2f.bin", "Content", "Content/0000000000000000",
                   "System Volume Information", "REGLAGES.SAV", "APP/PULSAR.SAV", "Lecture seule.txt"]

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
EXPORTS = ("open", "bulk", "protected", "name_valid", "folder", "delete", "move", "rename", "survey",
           "delete_tree", "cluster_bytes", "begin", "append", "end", "abandon",
           "replace")                       # V1.42.0 (tests/test_v1420.py).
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
    name = "fatw%d" % _built
    source, shim = out / (name + ".c"), out / "fatw_shim.c"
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
                             *("/export:xo_fatw_" + e for e in EXPORTS), *objects], capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    word = ctypes.POINTER(ctypes.c_uint32)
    text_p = ctypes.c_char_p
    lib.xo_fatw_open.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]
    lib.xo_fatw_bulk.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
    lib.xo_fatw_bulk.restype = None
    for f, args in (("protected", [text_p]), ("name_valid", [text_p]), ("folder", [text_p, ctypes.c_uint32]),
                    ("delete", [text_p]), ("move", [text_p, text_p]), ("rename", [text_p, text_p]),
                    ("survey", [text_p, word, word, word]), ("delete_tree", [text_p, ctypes.c_void_p, word]),
                    ("cluster_bytes", []), ("begin", [text_p, ctypes.c_uint32]),
                    ("append", [ctypes.c_void_p, ctypes.c_uint32]), ("end", []), ("abandon", []),
                    ("replace", [text_p, text_p, text_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32])):
        getattr(lib, "xo_fatw_" + f).argtypes = args
    for e in EXPORTS:
        if e != "bulk":
            getattr(lib, "xo_fatw_" + e).restype = ctypes.c_uint32
    return lib


def add_fsinfo(image, free=None):
    """FSInfo where the boot sector says (sector 1): its signatures, the free count, the next free cluster."""
    b = bytearray(SECTOR)
    struct.pack_into("<I", b, 0, 0x41615252)
    free = sum(1 for v in image.fat[2:] if v & 0x0fffffff == 0) if free is None else free
    struct.pack_into("<III", b, 484, 0x61417272, free, image.next_free)
    struct.pack_into("<I", b, 508, 0xAA550000)
    image.sectors[image.start + 1] = bytes(b)


_images = {}


def make_image(tree=TREE, spc=1, start=0, fsinfo=True, tops=0, fresh=False):
    """A key; the same one again for the same wishes (never changed: Key works on a copy) unless `fresh`."""
    wish = (id(tree), spc, start, fsinfo, tops)
    if not fresh and wish in _images:
        return _images[wish]
    image = FatImage(tree, sectors_per_cluster=spc, clusters=CLUSTERS, partition_start=start)
    if tops:                                # Free entries whose top 4 bits are set: kept as they are.
        for c in range(image.next_free, image.next_free + tops):
            image.fat[c] = 0x10000000 * (1 + c % 7)
        image.flush()
    if fsinfo:
        add_fsinfo(image, sum(1 for v in image.fat[2:] if v & 0x0fffffff == 0))
    if not fresh:
        _images[wish] = image
    return image


class Key:
    """The key behind the writer's hooks. A run (write_many) stays in the key's cache (what a read sees) until
    `sync`; a single write is the key's WRITE (10) then SYNCHRONIZE CACHE: everything before it is kept with it.
    cut_at: the power is cut after that many write commands: the last one is kept and, the worst a key may do,
    nothing of its cache; from then on nothing is (`sectors`: what was kept). lose: writes are answered done and
    kept nowhere; corrupt_runs: a run is kept with a byte changed; flip: an LBA whose byte 500 changes from one
    read to the next (another writer); steal (lba, cluster): right after the first read of that sector of the
    table, another writer takes the cluster; cached=False: runs are kept at once (no sync hook)."""

    def __init__(self, image, cut_at=None, lose=False, corrupt_runs=False, flip=None, steal=None, cached=True):
        self.sectors, self.pending, self.blocks = dict(image.sectors), {}, image.blocks
        self.cut_at, self.lose, self.corrupt_runs, self.flip, self.steal = cut_at, lose, corrupt_runs, flip, steal
        self.cached, self.dead = cached, False
        self.writes, self.commands, self.runs, self.syncs, self.flips = [], 0, 0, 0, 0
        self.hooks = (READ(self.read), WRITE(self.write), READ_MANY(self.read_many), WRITE_MANY(self.write_many),
                      SYNC(self.sync))

    def view(self):
        seen = dict(self.sectors)
        seen.update(self.pending)
        return seen

    def get(self, lba):
        data = self.pending.get(lba, self.sectors.get(lba, bytes(SECTOR)))
        if lba == self.flip:
            self.flips += 1
            if self.flips % 2 == 0:
                data = data[:500] + bytes([data[500] ^ 0x5a]) + data[501:]
        return data

    def stolen(self, lba):
        if self.steal and self.steal[0] == lba:
            v = volume(self.view())
            cluster = self.steal[1]
            for copy in range(v["fats"]):
                at = v["fat_lba"] + copy * v["fat_sectors"] + cluster // 128
                raw = bytearray(self.view().get(at, bytes(SECTOR)))
                struct.pack_into("<I", raw, (cluster % 128) * 4, END)
                self.sectors[at] = bytes(raw)
                self.pending.pop(at, None)
            self.steal = None

    def read(self, lba, out):
        if lba >= self.blocks:
            return 1
        ctypes.memmove(out, self.get(lba), SECTOR)
        self.stolen(lba)
        return 0

    def command(self):
        """One write command; False once the power is cut."""
        if self.dead:
            return False
        self.commands += 1
        if self.cut_at is not None and self.commands > self.cut_at:
            self.dead, self.pending = True, {}
            return False
        return True

    def write(self, lba, data):
        if lba >= self.blocks or not self.command():
            return 1
        data = ctypes.string_at(data, SECTOR)
        self.writes.append(lba)
        if self.cut_at is not None and self.commands == self.cut_at:
            if not self.lose:                   # Cut between its WRITE and its SYNCHRONIZE CACHE.
                self.sectors[lba] = data
            self.dead, self.pending = True, {}
            return 0
        if not self.lose:
            self.sectors.update(self.pending)
            self.sectors[lba] = data
        self.pending = {}
        self.syncs += 1
        return 0

    def read_many(self, lba, count, out):
        if not 1 <= count <= 16 or lba + count > self.blocks:
            return 1
        for i in range(count):
            ctypes.memmove(out + i * SECTOR, self.get(lba + i), SECTOR)
            self.stolen(lba + i)
        return 0

    def write_many(self, lba, count, data):
        if not 1 <= count <= 16 or lba + count > self.blocks or not self.command():
            return 1
        self.runs += 1
        whole = ctypes.string_at(data, count * SECTOR)
        for i in range(count):
            piece = whole[i * SECTOR:(i + 1) * SECTOR]
            if self.corrupt_runs and count > 1 and i == count - 1:     # A run of data.
                piece = piece[:7] + bytes([piece[7] ^ 1]) + piece[8:]
            self.writes.append(lba + i)
            if not self.lose:
                (self.pending if self.cached else self.sectors)[lba + i] = piece
        if self.cut_at is not None and self.commands == self.cut_at:
            self.dead, self.pending = True, {}
        return 0

    def sync(self):
        if self.dead:
            return 1
        self.syncs += 1
        self.sectors.update(self.pending)
        self.pending = {}
        return 0


def opened(lib, key, bulk=True):
    code = lib.xo_fatw_open(ctypes.cast(key.hooks[0], ctypes.c_void_p), ctypes.cast(key.hooks[1], ctypes.c_void_p),
                            key.blocks)
    if not code and bulk:
        lib.xo_fatw_bulk(ctypes.cast(key.hooks[2], ctypes.c_void_p), ctypes.cast(key.hooks[3], ctypes.c_void_p),
                         ctypes.cast(key.hooks[4], ctypes.c_void_p) if key.cached else None)
    return code


# ---- the checker: what a FAT32 volume must be, read apart from the kernel's reader and the writer ----
class Broken(Exception):
    pass


def volume(sectors):
    s0 = sectors.get(0, bytes(SECTOR))
    start = 0
    if s0[0] not in (0xEB, 0xE9) or struct.unpack_from("<H", s0, 11)[0] != SECTOR:
        start = struct.unpack_from("<I", s0, 446 + 8)[0]
    b = sectors.get(start, bytes(SECTOR))
    spc, reserved, fats = b[13], struct.unpack_from("<H", b, 14)[0], b[16]
    total, fat_sectors = struct.unpack_from("<I", b, 32)[0], struct.unpack_from("<I", b, 36)[0]
    root, info = struct.unpack_from("<I", b, 44)[0], struct.unpack_from("<H", b, 48)[0]
    clusters = (total - reserved - fats * fat_sectors) // spc
    return dict(start=start, spc=spc, reserved=reserved, fats=fats, fat_sectors=fat_sectors, root=root,
                fat_lba=start + reserved, data_lba=start + reserved + fats * fat_sectors, clusters=clusters,
                fsinfo=start + info if info else 0, total=total)


def tables(sectors, v):
    out = []
    for copy in range(v["fats"]):
        raw = b"".join(sectors.get(v["fat_lba"] + copy * v["fat_sectors"] + s, bytes(SECTOR))
                       for s in range(v["fat_sectors"]))
        out.append(list(struct.unpack_from("<%dI" % (v["clusters"] + 2), raw)))
    return out


def chain_of(table, first, v):
    chain, c = [], first
    while True:
        if not 2 <= c < v["clusters"] + 2:
            raise Broken("a chain leaves the volume at %d" % c)
        if len(chain) > v["clusters"]:
            raise Broken("a chain loops")
        chain.append(c)
        nxt = table[c] & 0x0fffffff
        if nxt >= 0x0ffffff8:
            return chain
        if nxt == 0:
            raise Broken("a chain goes through a free cluster at %d" % c)
        c = nxt


def check(sectors, before=None, cut=False):
    """The tree of the volume ({name: bytes or {...}}), or Broken."""
    v = volume(sectors)
    fat = tables(sectors, v)
    if any(t != fat[0] for t in fat[1:]) and not cut:     # A cut between the two: the first is read.
        raise Broken("the tables differ")
    table = fat[0]
    if before is not None:
        old = tables(before, v)[0]
        if any((a ^ b) & 0xf0000000 for a, b in zip(old, table)):
            raise Broken("an entry's top 4 bits changed")
    used, firsts = {}, {}
    cluster_bytes = v["spc"] * SECTOR

    def data(chain):
        return b"".join(sectors.get(v["data_lba"] + (c - 2) * v["spc"] + s, bytes(SECTOR))
                        for c in chain for s in range(v["spc"]))

    def claim(chain, who):
        for c in chain:
            if c in used:
                raise Broken("cluster %d used by %s and %s" % (c, used[c], who))
            used[c] = who

    def folder(first, parent, path, depth):
        if depth > 12:
            raise Broken("too deep")
        chain = chain_of(table, first, v)
        claim(chain, path or "/")
        raw = data(chain)
        tree, shorts, longs, pending = {}, set(), set(), []
        for off in range(0, len(raw), 32):
            e = raw[off:off + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5:
                if pending and not cut:
                    raise Broken("a long name before a deleted entry in %s" % path)
                pending = []
                continue
            if e[11] & 0x3f == 0x0f:
                pending.append(e)
                continue
            short = e[:11]
            if pending and cut:
                # V1.42.0: pieces left by a cut may stand right before a whole name written later: a reader
                # takes the last set, from its piece marked the first (the kernel's reader, kernel/fat.c).
                starts = [k for k, piece in enumerate(pending) if piece[0] & 0x40]
                pending = pending[starts[-1]:] if starts else []
            if pending and cut and (pending[0][13] != checksum(short) or not pending[0][0] & 0x40
                                    or pending[0][0] & 0x1f != len(pending)):
                pending = []                        # Left by a cut: no reader takes it.
            if pending:
                first_piece = pending[0]
                if not first_piece[0] & 0x40 or first_piece[0] & 0x1f != len(pending):
                    raise Broken("a long name's pieces out of order in %s" % path)
                for k, piece in enumerate(pending):
                    if piece[0] & 0x1f != len(pending) - k or piece[13] != checksum(short):
                        raise Broken("a long name that does not match its short entry in %s" % path)
                units = []
                for piece in reversed(pending):
                    units += struct.unpack_from("<5H", piece, 1) + struct.unpack_from("<6H", piece, 14) \
                        + struct.unpack_from("<2H", piece, 28)
                name = "".join(chr(u) for u in units).split("\0")[0]
                pending = []
            else:
                base, ext = short[:8].decode("latin-1").rstrip(), short[8:].decode("latin-1").rstrip()
                name = base + ("." + ext if ext else "")
            if e[11] & 0x08:
                continue
            if short in (b".          ", b"..         "):
                want = first if short[1] == 0x20 else (0 if parent == v["root"] else parent)
                got = struct.unpack_from("<H", e, 20)[0] << 16 | struct.unpack_from("<H", e, 26)[0]
                if got != want:
                    raise Broken("%s's %r points to %d, not %d" % (path, short.strip(), got, want))
                continue
            if short in shorts:
                raise Broken("two entries with the short name %r in %s" % (short, path))
            shorts.add(short)
            if name.lower() in longs:
                raise Broken("two entries named %r in %s" % (name, path))
            longs.add(name.lower())
            cluster = struct.unpack_from("<H", e, 20)[0] << 16 | struct.unpack_from("<H", e, 26)[0]
            size = struct.unpack_from("<I", e, 28)[0]
            where = (path + "/" if path else "") + name
            if e[11] & 0x10:
                tree[name] = folder(cluster, first, where, depth + 1)
                continue
            if cut and cluster in firsts and firsts[cluster] == size:
                tree[name] = "(the same file twice)"
                continue
            firsts[cluster] = size
            if not cluster:
                if size:
                    raise Broken("%s has a size and no cluster" % where)
                tree[name] = b""
                continue
            chain = chain_of(table, cluster, v)
            if len(chain) != -(-size // cluster_bytes):
                raise Broken("%s's chain does not fit its size" % where)
            claim(chain, where)
            tree[name] = data(chain)[:size]
        if pending and not cut:
            raise Broken("a long name with no short entry in %s" % path)
        return tree

    tree = folder(v["root"], v["root"], "", 0)
    taken = [c for c in range(2, v["clusters"] + 2) if table[c] & 0x0fffffff]
    lost = [c for c in taken if c not in used]
    if lost and not cut:
        raise Broken("%d clusters taken that no entry uses" % len(lost))
    if v["fsinfo"]:
        info = sectors.get(v["fsinfo"], bytes(SECTOR))
        if struct.unpack_from("<I", info, 0)[0] == 0x41615252 and not cut:
            free = struct.unpack_from("<I", info, 488)[0]
            if free != 0xffffffff and free != v["clusters"] - len(taken):
                raise Broken("FSInfo says %d free, the table %d" % (free, v["clusters"] - len(taken)))
    return tree


def tree_of(value):
    """TREE as check() reads it back (a read-only file: its bytes)."""
    return {k: tree_of(x) if isinstance(x, dict) else (x[1] if isinstance(x, tuple) else x)
            for k, x in value.items()}


def allowed(lba, v):
    return (v["fat_lba"] <= lba < v["fat_lba"] + v["fats"] * v["fat_sectors"]
            or v["data_lba"] <= lba < v["start"] + v["total"] or (v["fsinfo"] and lba == v["fsinfo"]))


def outside(key):
    v = volume(key.view())
    return [lba for lba in key.writes if not allowed(lba, v)]


def changed(before, after):
    return sorted(lba for lba in set(before) | set(after) if before.get(lba, bytes(SECTOR)) != after.get(lba, bytes(SECTOR)))


def without(tree, path):
    out = tree_of(tree)
    *folders, last = path.split("/")
    t = out
    for f in folders:
        t = t[f]
    del t[last]
    return out


def at(tree, path):
    for name in path.split("/"):
        tree = tree[name]
    return tree


def survey(lib, path):
    f, d, k = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
    code = lib.xo_fatw_survey(path.encode(), ctypes.byref(f), ctypes.byref(d), ctypes.byref(k))
    return code, f.value, d.value, k.value


def copy_file(lib, path, payload, piece=None):
    code = lib.xo_fatw_begin(path.encode("latin-1"), STAMP)
    if code:
        return code
    step = piece or lib.xo_fatw_cluster_bytes() * 2
    for i in range(0, len(payload), step):
        buf = ctypes.create_string_buffer(payload[i:i + step], len(payload[i:i + step]))
        code = lib.xo_fatw_append(buf, len(payload[i:i + step]))
        if code:
            lib.xo_fatw_abandon()
            return code
    code = lib.xo_fatw_end()
    if code:
        lib.xo_fatw_abandon()
    return code


# ---- the scenarios: None when all is as it must be, else what is wrong ----
def expect(what, got, want):
    return None if got == want else "%s: %r, not %r" % (what, got, want)


def scenario_folders(lib):
    image = make_image(tops=40)
    key = Key(image)
    if opened(lib, key):
        return "not opened"
    for path, want in (("Nouveau", OK), ("Pictures/Ete 2026", OK), ("pictures", EXISTS), ("Audio/a?b", BAD_NAME),
                       ("Audio/fin.", BAD_NAME), ("Content/x", PROTECTED), ("noyau.elf", PROTECTED),
                       ("Audio/x.sav", PROTECTED), ("Nulle part/x", NOT_FOUND)):
        problem = expect("folder " + path, lib.xo_fatw_folder(path.encode(), STAMP), want)
        if problem:
            return problem
    want = tree_of(TREE)
    want["Nouveau"] = {}
    want["Pictures"]["Ete 2026"] = {}
    try:
        got = check(key.view(), image.sectors)
    except Broken as e:
        return "folders: " + str(e)
    return expect("folders' tree", got, want) or expect("written outside", outside(key), [])


def scenario_delete(lib):
    image = make_image()
    key = Key(image)
    opened(lib, key)
    for path, want in (("Lisez-moi.txt", OK), ("Audio", OK), ("Pictures", NOT_EMPTY), ("Lisez-moi.txt", NOT_FOUND),
                       ("Pictures/Vacances au lac.png", OK)):
        problem = expect("delete " + path, lib.xo_fatw_delete(path.encode()), want)
        if problem:
            return problem
    want = without(without(without(TREE, "Lisez-moi.txt"), "Audio"), "Pictures/Vacances au lac.png")
    try:
        got = check(key.view(), image.sectors)
    except Broken as e:
        return "delete: " + str(e)
    return expect("delete's tree", got, want) or expect("written outside", outside(key), [])


def scenario_move(lib):
    image = make_image()
    key = Key(image)
    opened(lib, key)
    for path, folder, want in (("Pictures/Vacances au lac.png", "Audio", OK), ("Pictures/Notes.txt", "", OK),
                               ("Audio", "Pictures", IS_FOLDER), ("Lisez-moi.txt", "Content", PROTECTED),
                               ("APP/PULSAR.SAV", "Audio", PROTECTED), ("Lisez-moi.txt", "", EXISTS),
                               ("Lisez-moi.txt", "Nulle part", NOT_FOUND)):
        problem = expect("move " + path, lib.xo_fatw_move(path.encode(), folder.encode()), want)
        if problem:
            return problem
    want = tree_of(TREE)
    want["Audio"]["Vacances au lac.png"] = want["Pictures"].pop("Vacances au lac.png")
    want["Notes.txt"] = want["Pictures"].pop("Notes.txt")
    try:
        got = check(key.view(), image.sectors)
    except Broken as e:
        return "move: " + str(e)
    return expect("move's tree", got, want) or expect("written outside", outside(key), [])


def scenario_rename(lib):
    image = make_image()
    key = Key(image)
    opened(lib, key)
    for path, name, want in (("Lisez-moi.txt", "Lire.txt", OK), ("Audio", "Musique", OK),
                             ("Lire.txt", "pictures", EXISTS), ("NOYAU.ELF", "N.ELF", PROTECTED),
                             ("Lire.txt", "lire.SAV", PROTECTED), ("APP", "Programmes", PROTECTED),
                             ("Lecture seule.txt", "x.txt", PROTECTED), ("Lire.txt", "a|b", BAD_NAME),
                             ("Games", "Jeux d'ici", OK)):
        problem = expect("rename " + path, lib.xo_fatw_rename(path.encode(), name.encode()), want)
        if problem:
            return problem
    want = tree_of(TREE)
    want["Lire.txt"] = want.pop("Lisez-moi.txt")
    want["Musique"] = want.pop("Audio")
    want["Jeux d'ici"] = want.pop("Games")
    try:
        got = check(key.view(), image.sectors)
    except Broken as e:
        return "rename: " + str(e)
    return expect("rename's tree", got, want) or expect("written outside", outside(key), [])


def scenario_tree(lib):
    image = make_image()
    key = Key(image)
    opened(lib, key)
    problem = (expect("survey Games", survey(lib, "Games"), (OK, 2, 4, 3))
               or expect("survey APP", survey(lib, "APP")[0], PROTECTED)
               or expect("survey a file", survey(lib, "Lisez-moi.txt")[0], NOT_FOLDER))
    if problem:
        return problem
    before = key.view()
    deleted = ctypes.c_uint32()
    problem = expect("tree APP", lib.xo_fatw_delete_tree(b"APP", None, ctypes.byref(deleted)), PROTECTED) \
        or expect("APP untouched", changed(before, key.view()), [])
    if problem:
        return problem
    problem = expect("tree Games", lib.xo_fatw_delete_tree(b"Games", None, ctypes.byref(deleted)), OK) \
        or expect("entries deleted", deleted.value, 7)
    if problem:
        return problem
    try:
        got = check(key.view(), image.sectors)
    except Broken as e:
        return "tree: " + str(e)
    return expect("tree's tree", got, without(TREE, "Games")) or expect("written outside", outside(key), [])


def scenario_tree_stop(lib):
    image = make_image()
    key = Key(image)
    opened(lib, key)
    seen = []
    tick = TICK(lambda done, total: (seen.append((done, total)), done >= 3)[1])
    deleted = ctypes.c_uint32()
    code = lib.xo_fatw_delete_tree(b"Games", ctypes.cast(tick, ctypes.c_void_p), ctypes.byref(deleted))
    problem = expect("stopped", (code, deleted.value, seen[-1:]), (STOPPED, 3, [(3, 7)]))
    if problem:
        return problem
    try:
        check(key.view(), image.sectors)
    except Broken as e:
        return "stopped tree: " + str(e)
    return None


def scenario_copy(lib, spc=1, bulk=True):
    image = make_image(spc=spc, tops=40)
    key = Key(image)
    opened(lib, key, bulk)
    payloads = {"Audio/Long morceau.bin": LONG, "Audio/Long morceau 2.bin": LONG[:5000], "Audio/vide.txt": b"",
                "Un.bin": LONG[:512]}
    for path, payload in payloads.items():
        problem = expect("copy " + path, copy_file(lib, path, payload), OK)
        if problem:
            return problem
    for path, want in (("Audio/vide.txt", EXISTS), ("Audio/x.SAV", PROTECTED), ("BadUpdatePayload/x.bin", PROTECTED),
                       ("Content/x", PROTECTED), ("Audio/a*b", BAD_NAME)):
        problem = expect("copy " + path, copy_file(lib, path, b"abc"), want)
        if problem:
            return problem
    # Abandoned midway: everything taken comes back.
    middle = key.view()
    lib.xo_fatw_begin(b"Audio/abandon.bin", STAMP)
    buf = ctypes.create_string_buffer(LONG[:4096], 4096)
    lib.xo_fatw_append(buf, 4096)
    lib.xo_fatw_abandon()
    want = tree_of(TREE)
    for path, payload in payloads.items():
        *folders, name = path.split("/")
        (want[folders[0]] if folders else want)[name] = payload
    try:
        got = check(key.view(), image.sectors)
    except Broken as e:
        return "copy: " + str(e)
    v = volume(key.view())
    if tables(middle, v) != tables(key.view(), v):
        return "abandon: the table did not come back"
    return expect("copy's tree", got, want) or expect("written outside", outside(key), [])


def scenario_copy_runs(lib):
    for spc, bulk in ((8, True), (64, True), (8, False)):
        problem = scenario_copy(lib, spc, bulk)
        if problem:
            return "%d sectors a cluster%s: %s" % (spc, "" if bulk else ", one at a time", problem)
    return None


def scenario_protections(lib):
    image = make_image()
    key = Key(image)
    opened(lib, key)
    before = key.view()
    for path in PROTECTED_PATHS:
        p = path.encode()
        for what, code in (("delete", lib.xo_fatw_delete(p)), ("move", lib.xo_fatw_move(p, b"Audio")),
                           ("rename", lib.xo_fatw_rename(p, b"Autre nom")),
                           ("tree", lib.xo_fatw_delete_tree(p, None, None)),
                           ("folder inside", lib.xo_fatw_folder(p + b"/Dossier", STAMP)),
                           ("copy inside", copy_file(lib, path + "/fichier.bin", b"abc"))):
            if code == OK:
                return "%s %s: done" % (what, path)
        if path.lower().endswith((".sav", ".elf", ".ini")) and lib.xo_fatw_protected(p) != 1:
            return "%s not protected" % path
    for path in ("Audio/x.sav", "NOYAU.ELF", "xenon.elf", "FreeMyXe.ini", "REGLAGES.SAV"):
        if copy_file(lib, path, b"abc") == OK or lib.xo_fatw_folder(path.encode(), STAMP) == OK:
            return "made %s" % path
    for path in ("Lisez-moi.txt", "Pictures/Notes.txt"):
        for name in ("NOYAU.ELF", "xenon.elf", "Content", "BadUpdatePayload", "FREEMYXE.INI", "a.Sav"):
            if path.count("/") == 0 and lib.xo_fatw_rename(path.encode(), name.encode()) == OK:
                return "renamed %s to %s" % (path, name)
    if lib.xo_fatw_move(b"Lisez-moi.txt", b"System Volume Information") == OK:
        return "moved into System Volume Information"
    return expect("the key after every refusal", changed(before, key.view()), [])


def scenario_ambiguous(lib):
    tree = dict(TREE)
    tree["Audio"] = {"café.txt": b"un", "cafè.txt": b"deux"}
    image = make_image(tree)
    key = Key(image)
    opened(lib, key)
    before = key.view()
    for what, code in (("delete", lib.xo_fatw_delete(b"Audio/caf?.txt")),
                       ("rename", lib.xo_fatw_rename(b"Audio/caf?.txt", b"cafe.txt")),
                       ("move", lib.xo_fatw_move(b"Audio/caf?.txt", b""))):
        if code != BAD_NAME:
            return "%s of one of two names shown alike: %d" % (what, code)
    return expect("ambiguous: the key", changed(before, key.view()), [])


def scenario_damaged(lib):
    # A file whose chain is shorter than its size: refused, nothing written.
    image = make_image(fresh=True)
    long_file = find_first(image.sectors, "Pictures/Vacances au lac.png")
    image.fat[long_file] = END                  # Cut after its first cluster.
    image.flush()
    add_fsinfo(image, sum(1 for x in image.fat[2:] if x & 0x0fffffff == 0))
    key = Key(image)
    opened(lib, key)
    before = key.view()
    problem = (expect("a chain cut short", lib.xo_fatw_delete(b"Pictures/Vacances au lac.png"), BAD_CHAIN)
               or expect("a chain cut short, the tree", survey(lib, "Pictures")[0], BAD_CHAIN)
               or expect("a chain cut short: the key", changed(before, key.view()), []))
    if problem:
        return problem
    # A chain that loops.
    image = make_image(fresh=True)
    long_file = find_first(image.sectors, "Pictures/Vacances au lac.png")
    image.fat[long_file + 1] = long_file
    image.flush()
    key = Key(image)
    opened(lib, key)
    before = key.view()
    problem = (expect("a loop", lib.xo_fatw_delete(b"Pictures/Vacances au lac.png"), BAD_CHAIN)
               or expect("a loop: the key", changed(before, key.view()), []))
    if problem:
        return problem
    # A folder inside itself: the tree refused.
    tree = dict(TREE)
    tree["Boucle"] = {"Dedans": {}}
    image = make_image(tree, fresh=True)
    boucle = find_first(image.sectors, "Boucle")
    dedans = find_first(image.sectors, "Boucle/Dedans")
    lba = image.cluster_lba(boucle)
    sector = bytearray(image.sectors[lba])
    for off in range(0, SECTOR, 32):
        if struct.unpack_from("<H", sector, off + 26)[0] == dedans and sector[off + 11] & 0x10 and sector[off] != 0x2e:
            struct.pack_into("<H", sector, off + 26, boucle)
            image.fat[dedans] = 0
    image.sectors[lba] = bytes(sector)
    image.flush()
    add_fsinfo(image)
    key = Key(image)
    opened(lib, key)
    before = key.view()
    problem = (expect("a folder inside itself", survey(lib, "Boucle")[0], BAD_CHAIN)
               or expect("a folder inside itself, deleted", lib.xo_fatw_delete_tree(b"Boucle", None, None), BAD_CHAIN)
               or expect("a folder inside itself: the key", changed(before, key.view()), []))
    if problem:
        return problem
    # One table only in use (ExtFlags bit 7): never opened; nor a volume too small for FAT32.
    image = make_image(fresh=True)
    boot = bytearray(image.sectors[0])
    boot[40] |= 0x80
    image.sectors[0] = bytes(boot)
    if opened(lib, Key(image)) == OK:
        return "a volume whose tables are not mirrored opened"
    small = FatImage(TREE, clusters=4096)
    if opened(lib, Key(small)) == OK:
        return "a FAT16-sized volume opened"
    # A partitioned key.
    image = make_image(start=2048)
    key = Key(image)
    if opened(lib, key) != OK or lib.xo_fatw_folder(b"Audio/Ici", STAMP) != OK:
        return "a partitioned key"
    try:
        if at(check(key.view(), image.sectors), "Audio/Ici") != {}:
            return "a partitioned key: the folder"
    except Broken as e:
        return "a partitioned key: " + str(e)
    if 0 in key.writes or 2048 in key.writes:
        return "the partition table or the boot sector written"
    return None


def find_first(sectors, path):
    """The first cluster of `path`, read by the checker's own way."""
    v = volume(sectors)
    table = tables(sectors, v)[0]
    cluster = v["root"]
    for name in path.split("/"):
        chain = chain_of(table, cluster, v)
        raw = b"".join(sectors.get(v["data_lba"] + (c - 2) * v["spc"] + s, bytes(SECTOR))
                       for c in chain for s in range(v["spc"]))
        pending, found = [], None
        for off in range(0, len(raw), 32):
            e = raw[off:off + 32]
            if e[0] == 0:
                break
            if e[0] == 0xE5:
                pending = []
                continue
            if e[11] & 0x3f == 0x0f:
                pending.append(e)
                continue
            if pending:
                units = []
                for piece in reversed(pending):
                    units += struct.unpack_from("<5H", piece, 1) + struct.unpack_from("<6H", piece, 14) \
                        + struct.unpack_from("<2H", piece, 28)
                shown = "".join(chr(u) for u in units).split("\0")[0]
            else:
                shown = e[:8].decode("latin-1").rstrip() + ("." + e[8:11].decode().rstrip() if e[8] != 0x20 else "")
            pending = []
            if shown.lower() == name.lower():
                found = struct.unpack_from("<H", e, 20)[0] << 16 | struct.unpack_from("<H", e, 26)[0]
                break
        if found is None:
            raise KeyError(path)
        cluster = found
    return cluster


def scenario_fence(lib):
    image = make_image()
    audio = find_first(image.sectors, "Audio")
    key = Key(image, flip=image.cluster_lba(audio))
    opened(lib, key)
    code = lib.xo_fatw_folder(b"Audio/Ici", STAMP)
    if code == OK or image.cluster_lba(audio) in key.writes:
        return "a sector changed under the writer's feet was written (%d)" % code
    return None


def scenario_lost_writes(lib):
    image = make_image()
    key = Key(image, lose=True)
    opened(lib, key)
    code = lib.xo_fatw_folder(b"Audio/Ici", STAMP)
    return expect("a key that keeps nothing", code, WRITE_ERROR)


def scenario_bad_runs(lib):
    image = make_image(spc=8)
    key = Key(image, corrupt_runs=True)
    opened(lib, key)
    before = tables(key.view(), volume(key.view()))
    code = copy_file(lib, "Audio/Long.bin", LONG)
    if code != WRITE_ERROR:
        return "a run kept wrong: %d" % code
    if tables(key.view(), volume(key.view())) != before:
        return "a run kept wrong: the table did not come back"
    return None


def scenario_no_fsinfo(lib):
    image = make_image(fsinfo=False)
    key = Key(image)
    opened(lib, key)
    if lib.xo_fatw_folder(b"Audio/Ici", STAMP) != OK or copy_file(lib, "Audio/x.bin", LONG) != OK:
        return "without FSInfo"
    if key.view().get(1, bytes(SECTOR)) != bytes(SECTOR):
        return "a sector that is not an FSInfo was written as one"
    return None


def scenario_cuts(lib):
    """The power cut at every write: what is left is always a whole volume (clusters may be lost)."""
    for name, run in (("copy", lambda: copy_file(lib, "Audio/Long.bin", LONG[:3000])),
                      ("move", lambda: lib.xo_fatw_move(b"Pictures/Vacances au lac.png", b"Audio")),
                      ("folder", lambda: lib.xo_fatw_folder(b"Audio/Un dossier au nom long", STAMP)),
                      ("rename", lambda: lib.xo_fatw_rename(b"Lisez-moi.txt", b"Un nom bien plus long.txt")),
                      ("delete", lambda: lib.xo_fatw_delete(b"Pictures/Vacances au lac.png"))):
        for cut in range(0, 80):
            image = make_image()
            key = Key(image, cut_at=cut)
            opened(lib, key)
            code = run()
            try:
                check(key.sectors, image.sectors, cut=True)
            except Broken as e:
                return "%s cut after %d writes: %s" % (name, cut, e)
            if code == OK:
                break
        else:
            return "%s never ended" % name
    return None


def scenario_stolen(lib):
    """Another writer takes a cluster of the batch between the search and the table's write: refused, and what
    the batch had set in another sector of the table set back."""
    image = make_image(fresh=True)
    info = bytearray(image.sectors[1])
    struct.pack_into("<I", info, 492, 120)      # The search starts at 120: the batch spans two sectors.
    image.sectors[1] = bytes(info)
    v = volume(image.sectors)
    key = Key(image, steal=(v["fat_lba"] + 1, 130))
    opened(lib, key)
    before = tables(key.view(), v)
    code = copy_file(lib, "Audio/Vole.bin", LONG, piece=65536)
    if code != CHANGED:
        return "a cluster taken meanwhile: %d" % code
    for table in before:                        # Taken by the other writer, in both tables; nothing else.
        table[130] = END
    if tables(key.view(), v) != before:
        return "a cluster taken meanwhile: the table not set back"
    return None


def scenario_low_hint(lib):
    """FSInfo's next free cluster among clusters in use: those are passed over."""
    image = make_image(fresh=True)
    info = bytearray(image.sectors[1])
    struct.pack_into("<I", info, 492, 3)
    image.sectors[1] = bytes(info)
    key = Key(image)
    opened(lib, key)
    if copy_file(lib, "Audio/Bas.bin", LONG, piece=65536) != OK or lib.xo_fatw_folder(b"Audio/Bas", STAMP) != OK:
        return "a low hint: refused"
    try:
        tree = check(key.view(), image.sectors)
    except Broken as e:
        return "a low hint: " + str(e)
    return expect("a low hint", (at(tree, "Audio/Bas.bin"), at(tree, "Audio/Bas")), (LONG, {}))


def scenario_counted(lib):
    """V1.31.1: 256 KiB onto a key of 4 KiB clusters, by pieces of 64 KiB: the clusters by runs of 16 sectors
    across clusters, each sector of the table written once a piece, one SYNCHRONIZE CACHE before the entry."""
    image = make_image(spc=8)
    key = Key(image)
    opened(lib, key)
    payload = (LONG * 20)[:256 * 1024]
    if copy_file(lib, "Audio/Compte.bin", payload, piece=65536) != OK:
        return "counted: not copied"
    try:
        if at(check(key.view(), image.sectors), "Audio/Compte.bin") != payload:
            return "counted: not the same bytes"
    except Broken as e:
        return "counted: " + str(e)
    if key.commands > 56 or key.syncs > 5:
        return "counted: %d commands, %d runs, %d syncs" % (key.commands, key.runs, key.syncs)
    return None


SCENARIOS = (scenario_folders, scenario_delete, scenario_move, scenario_rename, scenario_tree, scenario_tree_stop,
             scenario_copy, scenario_copy_runs, scenario_protections, scenario_ambiguous, scenario_damaged,
             scenario_fence, scenario_lost_writes, scenario_bad_runs, scenario_no_fsinfo, scenario_cuts,
             scenario_stolen, scenario_counted, scenario_low_hint)


def all_good(lib):
    for scenario in SCENARIOS:
        try:
            if scenario(lib) is not None:
                return False
        except Exception:
            return False
    return True


FAULTS = [
    ("the fence's other bytes", "        if (!may && back[i] != data[i]) return XO_FATXW_FENCE;\n", "        (void)may;\n"),
    ("no read back", "        if (back[i] != data[i]) return XO_FATXW_WRITE_ERROR;\n", "        (void)0;\n"),
    ("one table only", "    for (u32 copy = 0; copy < v.fats; ++copy) {", "    for (u32 copy = 0; copy < 1u; ++copy) {"),
    ("one table only for a piece", "        for (u32 copy = 0; copy < v.fats; copy++) {",
     "        for (u32 copy = 0; copy < 1u; copy++) {"),
    ("a piece's top 4 bits", "(was & 0xf0000000u) | (to[k] & 0x0fffffffu)", "(to[k] & 0x0fffffffu)"),
    ("a used cluster in a piece", "        if (!(le32(scan + (c % (SECTOR / 4u)) * 4u) & 0x0fffffffu)) got[found++] = c;",
     "        got[found++] = c;"),
    ("a cluster taken meanwhile", "                    if (!lenient) return XO_FATXW_CHANGED;\n", "                    (void)lenient;\n"),
    ("a batch not set back", "            table_batch(m, 1);\n", ""),
    ("one cluster a batch", "        if (n > XO_FATW_BATCH) n = XO_FATW_BATCH;", "        n = 1;"),
    ("runs stopped at each cluster", "            while (count < XO_FATW_RUN && s + count < total",
     "            while (count < XO_FATW_RUN && (s + count) % v.spc && s + count < total"),
    ("the second table's entries", "                if (copy && !((map[e / 32u] >> (e % 32u)) & 1u)) continue;\n", ""),
    ("the top 4 bits", "(le32(sec + at) & 0xf0000000u) | (value & 0x0fffffffu)", "(value & 0x0fffffffu)"),
    ("a used cluster taken", "        if (le32(scan + (c % (SECTOR / 4u)) * 4u) & 0x0fffffffu) continue;\n"
     "        u32 code = fat_get(c, &value);\n        if (code) return code;\n        if (value != FREE) continue;\n",
     "        u32 code = fat_get(c, &value);\n        if (code) return code;\n"),
    ("the kernel not kept", '"XENON.ELF", "NOYAU.ELF", ', '"XENON.ELF", '),
    ("FreeMyXe.ini not kept", '"FREEMYXE.INI", ', ""),
    ("Content not kept", '"BADUPDATEPAYLOAD", "CONTENT",', '"BADUPDATEPAYLOAD",'),
    ("a .SAV not kept", "    return ends_with_sav(last);\n}", "    return 0;\n}"),
    ("a .SAV inside a tree", "    else if (ends_with_sav(f->name) || (f->attributes & 0x01u)) code = XO_FATXW_PROTECTED;",
     "    else if (f->attributes & 0x01u) code = XO_FATXW_PROTECTED;"),
    ("read-only deleted", "    if (!code && (f.attributes & 0x01u)) code = XO_FATXW_PROTECTED;     /* Read-only: the owner's word. */\n",
     ""),
    ("a chain that does not fit its size", "        if (!code && clusters != (f->size / bytes + (f->size % bytes != 0))) code = XO_FATXW_BAD_CHAIN;\n    }\n    if (!code && f->cluster && !alone)",
     "        if (!code && !bytes) code = XO_FATXW_BAD_CHAIN;\n    }\n    if (!code && f->cluster && !alone)"),
    ("the long name's checksum", "        e[13] = (u8)sum;\n", "        e[13] = (u8)(sum ^ 1u);\n"),
    ("short names alike", "        if (!s.taken) return XO_FATXW_OK;\n", "        return XO_FATXW_OK;\n"),
    ("the long name left behind", "    for (u32 k = f->slots; k-- > 0u;) {", "    for (u32 k = f->slots; k-- > f->slots - 1u;) {"),
    ("clusters not given back", "    if (!code && f->cluster && !others) code = give_back(f->cluster);    /* Another one's too: they stay. */\n", ""),
    ("FSInfo's count", "        u32 after = free_count - (u32)taken;", "        u32 after = free_count;"),
    ("unmirrored tables opened", "    if (le16(b + 40) & 0x80u) return 0;", ""),
    ("two names alike taken", "    return !code && l.there > 1u ? XO_FATXW_BAD_NAME : code;", "    return code;"),
    ("'..' at the root", "    model_entry(e, 0x10u, at == v.root ? 0u : at, 0, stamp);", "    model_entry(e, 0x10u, at, 0, stamp);"),
    ("a run not compared", "            if (a != a2 || b != b2) return XO_FATXW_WRITE_ERROR;\n", ""),
    ("a sign not refused", "|| c == '?' || c == '\\\\' || c == '|')", "|| c == '\\\\' || c == '|')"),
    ("the old entry kept", "    if (!code) code = mark_deleted(&f);\n    settle();\n    return code;\n}\n\nu32 xo_fatw_rename",
     "    settle();\n    return code;\n}\n\nu32 xo_fatw_rename"),
    ("a full folder deleted", "        if (!code && there) code = XO_FATXW_NOT_EMPTY;\n", ""),
    ("a loop in a tree", "            if (tree.cluster[i] == f->cluster) code = XO_FATXW_BAD_CHAIN;      /* A loop, or two entries at once. */\n",
     "            (void)0;\n"),
    ("FSInfo's signatures", "    return v.fsinfo && !v.read(v.fsinfo, sec) && le32(sec) == 0x41615252u && le32(sec + 484) == 0x61417272u\n"
     "           && le32(sec + 508) == 0xaa550000u;", "    return v.fsinfo && !v.read(v.fsinfo, sec);"),
    ("FAT16 opened", "    if (clusters < 65525u || clusters + 2u > fat_sectors * (SECTOR / 4u)) return 0;",
     "    if (clusters + 2u > fat_sectors * (SECTOR / 4u)) return 0;"),
    ("a folder with a .SAV renamed", "    if (!code && (f.attributes & 0x10u)) code = valid(f.cluster) ? tree_check(f.cluster) : XO_FATXW_BAD_CHAIN;\n",
     ""),
]


class WriterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = build()

    def test_new_folders(self):
        self.assertIsNone(scenario_folders(self.lib))

    def test_deleting(self):
        self.assertIsNone(scenario_delete(self.lib))

    def test_moving(self):
        self.assertIsNone(scenario_move(self.lib))

    def test_renaming(self):
        self.assertIsNone(scenario_rename(self.lib))

    def test_a_folder_deleted_whole(self):
        self.assertIsNone(scenario_tree(self.lib))

    def test_b_between_two(self):
        self.assertIsNone(scenario_tree_stop(self.lib))

    def test_copies(self):
        self.assertIsNone(scenario_copy(self.lib))

    def test_copies_by_runs(self):
        self.assertIsNone(scenario_copy_runs(self.lib))

    def test_every_protection(self):
        self.assertIsNone(scenario_protections(self.lib))

    def test_two_names_shown_alike(self):
        self.assertIsNone(scenario_ambiguous(self.lib))

    def test_damaged_keys(self):
        self.assertIsNone(scenario_damaged(self.lib))

    def test_a_sector_changed_meanwhile(self):
        self.assertIsNone(scenario_fence(self.lib))

    def test_a_key_that_keeps_nothing(self):
        self.assertIsNone(scenario_lost_writes(self.lib))

    def test_a_run_kept_wrong(self):
        self.assertIsNone(scenario_bad_runs(self.lib))

    def test_without_fsinfo(self):
        self.assertIsNone(scenario_no_fsinfo(self.lib))

    def test_the_power_cut_at_every_write(self):
        self.assertIsNone(scenario_cuts(self.lib))

    def test_a_cluster_taken_meanwhile(self):
        self.assertIsNone(scenario_stolen(self.lib))

    def test_a_low_hint(self):
        self.assertIsNone(scenario_low_hint(self.lib))

    def test_what_the_key_is_sent(self):
        self.assertIsNone(scenario_counted(self.lib))

    def test_the_names_judged(self):
        for name, good in (("Vacances 2026.png", 1), ("a", 1), ("", 0), ("a?", 0), ("x" * 63, 1), ("x" * 64, 0),
                           ("fin ", 0), ("fin.", 0), ("café", 0), ("a/b", 0), ("..", 0), ("(1) - _", 1)):
            self.assertEqual(self.lib.xo_fatw_name_valid(name.encode("latin-1")), good, name)

    # The loop in four parts (tests/parties.py).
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
    """Where the writer is used, and what goes around it."""

    def test_built_for_size(self):
        build_py = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertRegex(build_py[build_py.index("SIZE_FILES = ("):build_py.index("SIZE_FILES = (") + 400],
                         r'"kernel/fat_write.c"')
        self.assertEqual(build_py.count('"kernel/fat_write.c"'), 2)

    def test_one_caller(self):
        users = {}
        for source in (ROOT / "kernel").glob("*.c"):
            found = re.findall(r"xo_fatw_(\w+)\(", source.read_text(encoding="utf-8"))
            if found and source.name != "fat_write.c":
                users[source.name] = sorted(set(found))
        self.assertEqual(set(users), {"disk.c"})

    def test_the_key_s_doors(self):
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        for door in ("static u32 key_write(u32 lba, const u8 *data) {\n    xo_fat_forget(&volume);\n",
                     "static u32 key_write_many(u32 lba, u32 count, const u8 *data) {\n    xo_fat_forget(&volume);\n"):
            self.assertIn(door, disk)
        self.assertEqual(disk.count("xo_usb_storage_write("), 2)        # The saves' door, and the key's writer's.
        fat = (ROOT / "kernel/fat.c").read_text(encoding="utf-8")
        forget = fat[fat.index("void xo_fat_forget(struct xo_fat *fs) {"):]
        forget = forget[:forget.index("\n}\n")]
        self.assertIn("#ifndef XO_IN_LOADER\n    if (fs) fs->list_valid = fs->fat_cached = 0;", forget)

    def test_the_browser_asks_the_writer(self):
        files = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
        self.assertIn("        return xo_disk_key_changeable(probe);\n", files)
        self.assertIn('static const char *ask_title(void) { return target_key ? "ECRIRE SUR LA CLE USB ?"', files)
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("u32 xo_disk_key_changeable(const char *path) { return path && path[0] && !xo_fatw_protected(path); }",
                      disk)
        self.assertIn("!xo_fatw_protected(seen[i].name) && !(seen[i].attributes & 0x01u)", disk)

    def test_the_journal_names_nothing(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        place = main[main.index("static void place_line(const char *what) {"):]
        place = place[:place.index("\n}\n")]
        self.assertIn('"CLE USB : " : "DISQUE DUR : "', place)
        body = main[main.index("static void hdd_copy(void) {"):]
        body = body[:body.index("\n}\n")]
        self.assertIn("    if (copy_folder[0] && !to_key) {", body)      # Never the key's own folders.

    def test_agents_says_so(self):
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        self.assertIn("V1.31.0", agents)
        self.assertIn("kernel/fat_write.c", agents)


if __name__ == "__main__":
    unittest.main()
