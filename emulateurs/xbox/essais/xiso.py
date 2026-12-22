"""XBOX.XOA (GPL-2.0): the XISO maker of the trials (essais/xiso.py): an image of an Xbox disc's file system (XDVDFS)
made of files given in Python, and its listing read back from the image.

    xiso.make(files, path, *, offset=0) -> path
        files: {"default.xbe": bytes, "data/a.bin": bytes, ...}; '/' or '\\' between names, the directories made from
        the paths; a key ending with '/' (or a value None) is a directory, maybe empty. offset: where the partition
        starts in the image (zeros before it), e.g. 0x02080000 (a whole disc's image).
    xiso.listing(path) -> {path: (sector, size, attributes)}
        every file and directory, found by walking each directory's tree (the partition looked for at each of
        src/xbox.h's XBOX_XISO_PARTITION_AT); sectors counted from the partition's start.

The layout (src/xbox.h; xboxdevwiki's XDVDFS page): sectors of 2048 bytes; the volume descriptor at sector 32 of the
partition ("MICROSOFT*XBOX*MEDIA", the root table's sector and size, a file time, the same 20 bytes again at
0x7EC); each directory's table holds its entries as a binary tree from offset 0, ordered by their names compared
without case: each ASCII letter upper-cased (as NT's RtlUpperChar does), then byte by byte unsigned, a shorter
prefix first; here a balanced tree (the middle entry the root, the same for each half), written root first. An
entry: u16 left, u16 right (offsets in 4-byte units, 0: none), u32 sector, u32 size, u8 attributes, u8 name length,
the name; 4-byte aligned, never across a sector (0xFF fills the rest of a sector, and the bytes between entries). A
table takes whole sectors, its size in bytes a multiple of 2048 (as the root's always is). An empty directory has a
table of one sector of 0xFF: its first entry's left field 0xFFFF, "no entry here". Files' data start on a sector
(zeros after their end); an empty file has sector 0. Names: 1 to 255 bytes of printable ASCII, without '/' and '\\';
two names of a directory that differ only by case are refused (the disc could not tell them apart).
"""
import struct
from pathlib import Path

SECTOR = 2048
VOLUME_SECTOR = 32
MAGIC = b"MICROSOFT*XBOX*MEDIA"
PARTITIONS = (0x00000000, 0x18300000, 0x0FD90000, 0x02080000)    # src/xbox.h, XBOX_XISO_PARTITION_AT, in order
ATTR_READONLY, ATTR_HIDDEN, ATTR_SYSTEM, ATTR_DIRECTORY, ATTR_ARCHIVE, ATTR_NORMAL = 0x01, 0x02, 0x04, 0x10, 0x20, 0x80
NAME_MOST = 255
TABLE_MOST = 0xFFFF * 4                 # the farthest a u16 offset in 4-byte units reaches
# The volume's file time: 19 December 2026, 00:00 universal time, in 100 ns since 1 January 1601 (fixed: the same
# files always give the same image).
FILE_TIME = (1797638400 + 11644473600) * 10_000_000


def key(name):
    """The order of the directory trees: ASCII letters upper-cased, then the bytes compared unsigned (Python's bytes
    order: a shorter prefix first)."""
    return bytes(c - 32 if 97 <= c <= 122 else c for c in name)


def _names(path):
    parts = [p for p in path.replace("\\", "/").split("/") if p != ""]
    out = []
    for part in parts:
        try:
            raw = part.encode("ascii")
        except UnicodeEncodeError:
            raise ValueError("xiso : nom hors de l'ASCII : %r" % part)
        if not raw or len(raw) > NAME_MOST:
            raise ValueError("xiso : un nom fait de 1 a %d octets, pas %d : %r" % (NAME_MOST, len(raw), part))
        if any(c < 0x20 or c > 0x7E for c in raw) or part in (".", ".."):
            raise ValueError("xiso : nom refuse : %r" % part)
        out.append(raw)
    return out


class _Dir:
    def __init__(self, name):
        self.name = name
        self.children = {}              # key(name) -> _Dir or _File
        self.sector = 0
        self.size = 0
        self.layout = None              # [[entry, offset, left index, right index]] in the table


class _File:
    def __init__(self, name, data):
        self.name = name
        self.data = data
        self.sector = 0


def _tree(files):
    root = _Dir(b"")
    for path, data in files.items():
        names = _names(path)
        directory = path.replace("\\", "/").endswith("/") or data is None
        if not names:
            if directory:
                continue                # the root itself
            raise ValueError("xiso : chemin vide")
        here = root
        for i, raw in enumerate(names):
            last = i == len(names) - 1
            k = key(raw)
            found = here.children.get(k)
            if last and not directory:
                if found is not None:
                    raise ValueError("xiso : %r donne deux fois (ou differe seulement par la casse)" % path)
                here.children[k] = _File(raw, bytes(data))
            else:
                if found is None:
                    found = here.children[k] = _Dir(raw)
                elif not isinstance(found, _Dir) or found.name != raw:
                    raise ValueError("xiso : %r : un fichier et un dossier du meme nom, ou deux casses" % path)
                here = found
    return root


def _entry_bytes(name):
    return (14 + len(name) + 3) & ~3


def _layout(directory):
    """Where each entry of the directory's table goes: the balanced tree, root first; never across a sector."""
    order = [directory.children[k] for k in sorted(directory.children)]
    placed = []                         # (entry, offset, left index, right index)
    at = 0

    def place(first, last):            # entries order[first:last]; returns its root's index in `placed`, or None
        nonlocal at
        if first >= last:
            return None
        middle = (first + last) // 2
        item = order[middle]
        size = _entry_bytes(item.name)
        if at % SECTOR + size > SECTOR:
            at += SECTOR - at % SECTOR
        index = len(placed)
        placed.append([item, at, None, None])
        at += size
        placed[index][2] = place(first, middle)
        placed[index][3] = place(middle + 1, last)
        return index

    place(0, len(order))
    if at > TABLE_MOST:
        raise ValueError("xiso : le dossier %r a trop d'entrees (%d octets de table)" % (directory.name, at))
    directory.layout = placed
    directory.size = max(SECTOR, (at + SECTOR - 1) // SECTOR * SECTOR)


def _table(directory):
    table = bytearray(b"\xFF" * directory.size)
    for item, offset, left, right in directory.layout:
        if isinstance(item, _Dir):
            name, sector, size, attributes = item.name, item.sector, item.size, ATTR_DIRECTORY
        else:
            name, sector, size, attributes = item.name, item.sector, len(item.data), ATTR_ARCHIVE
        to_left = directory.layout[left][1] // 4 if left is not None else 0
        to_right = directory.layout[right][1] // 4 if right is not None else 0
        struct.pack_into("<HHIIBB", table, offset, to_left, to_right, sector, size, attributes, len(name))
        table[offset + 14:offset + 14 + len(name)] = name
    return bytes(table)


def make(files, path, *, offset=0):
    """The image of `files` written at `path` (its partition from byte `offset`). Returns `path`."""
    if offset < 0 or offset % SECTOR:
        raise ValueError("xiso : le debut de la partition doit etre un multiple de 2048")
    root = _tree(files)
    directories, queue = [], [root]
    while queue:                                        # every directory, the root first
        d = queue.pop(0)
        directories.append(d)
        _layout(d)
        queue += [d.children[k] for k in sorted(d.children) if isinstance(d.children[k], _Dir)]
    next_sector = VOLUME_SECTOR + 1
    for d in directories:
        d.sector = next_sector
        next_sector += d.size // SECTOR
    data_files = []
    for d in directories:                               # each file its sectors, in the tables' order
        for k in sorted(d.children):
            item = d.children[k]
            if isinstance(item, _Dir) or not item.data:
                continue                                # (an empty file keeps sector 0)
            item.sector = next_sector
            next_sector += (len(item.data) + SECTOR - 1) // SECTOR
            data_files.append((item.sector, item.data))
    volume = bytearray(SECTOR)
    volume[0:20] = MAGIC
    struct.pack_into("<IIQ", volume, 20, root.sector, root.size, FILE_TIME)
    volume[0x7EC:0x800] = MAGIC
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as f:
        f.truncate(offset + next_sector * SECTOR)       # zeros everywhere first (before the partition too)
        f.seek(offset + VOLUME_SECTOR * SECTOR)
        f.write(volume)
        for d in directories:
            f.seek(offset + d.sector * SECTOR)
            f.write(_table(d))
        for sector, data in data_files:
            f.seek(offset + sector * SECTOR)
            f.write(data)
    return path


def partition(path):
    """The byte offset of the XDVDFS volume in the image at `path` (the first of PARTITIONS that holds one), or None."""
    size = Path(path).stat().st_size
    with open(path, "rb") as f:
        for at in PARTITIONS:
            if at + (VOLUME_SECTOR + 1) * SECTOR > size:
                continue
            f.seek(at + VOLUME_SECTOR * SECTOR)
            volume = f.read(SECTOR)
            if volume[0:20] == MAGIC and volume[0x7EC:0x800] == MAGIC:
                return at
    return None


def listing(path):
    """{path: (sector, size, attributes)} of every file and directory of the image, by walking the trees."""
    base = partition(path)
    if base is None:
        raise ValueError("xiso : pas de volume XDVDFS dans %s" % path)
    image_bytes = Path(path).stat().st_size
    found = {}
    with open(path, "rb") as f:
        f.seek(base + VOLUME_SECTOR * SECTOR)
        root_sector, root_size = struct.unpack_from("<II", f.read(SECTOR), 20)
        pending, seen_tables = [("", root_sector, root_size)], set()
        while pending:
            prefix, sector, size = pending.pop()
            if (sector, size) in seen_tables or size > 64 << 20:
                continue
            seen_tables.add((sector, size))
            start = base + sector * SECTOR
            if start + size > image_bytes:
                raise ValueError("xiso : la table de %r depasse l'image" % prefix)
            f.seek(start)
            table = f.read(size)
            stack, visited = [0], set()
            while stack:
                at = stack.pop()
                if at in visited or at + 14 > len(table):
                    continue
                visited.add(at)
                left, right, entry_sector, entry_size, attributes, length = struct.unpack_from("<HHIIBB", table, at)
                if left == 0xFFFF:
                    continue                            # no entry here (an empty directory)
                if at + 14 + length > len(table):
                    raise ValueError("xiso : entree hors de sa table dans %r" % prefix)
                name = table[at + 14:at + 14 + length].decode("latin-1")
                full = prefix + "/" + name if prefix else name
                found[full] = (entry_sector, entry_size, attributes)
                if attributes & ATTR_DIRECTORY:
                    pending.append((full, entry_sector, entry_size))
                if left:
                    stack.append(left * 4)
                if right:
                    stack.append(right * 4)
    return found


def read_file(path, name):
    """The bytes of the file `name` of the image (through its listing), for the trials."""
    base = partition(path)
    sector, size, attributes = listing(path)[name.replace("\\", "/")]
    if attributes & ATTR_DIRECTORY:
        raise ValueError("xiso : %r est un dossier" % name)
    with open(path, "rb") as f:
        f.seek(base + sector * SECTOR)
        return f.read(size)
