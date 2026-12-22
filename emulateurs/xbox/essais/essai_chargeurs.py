"""XBOX.XOA (GPL-2.0): the trials of the loaders: the disc's file system (src/xiso.c) and the XBE loader (src/xbe.c),
on the memory module's own bench (essais/memoire_portes.c, built by essai_memoire.py).

The XISO images and the XBEs are made here with a few lines of Python (struct.pack), independently of the bench's
makers: an image with three levels of directories and 300 files with random names (both cases, 1 to 42 bytes, a few
over 100, some bytes past ASCII) and sizes (0 to 3 MiB), at the start of its file and inside a whole disc's image
(its partition at 0x02080000); XBEs with the retail, debug and beta keys, 1 to 96 sections (some with zeros after
their bytes, some longer in the file than in memory, some overlapping and not preloaded), a TLS directory, a thunk
table with every ordinal, libraries and a certificate. Then 2 000 damaged XBEs and 2 000 damaged XISOs: every call
returns an error or a bounded result and the guards stay whole. When the bench's makers are there (essais/xiso.py,
essais/xbe.py), their images are read too.

Output in French; its last line says TOUT EST BON or DES ESSAIS SONT FAUX (exit code 0 or 1).
Usage, from emulateurs/xbox: python essais/essai_chargeurs.py [seed]  (the environment's ESSAI_TOURS, when set, takes
fewer damaged images than 2 000: for build/memoire/mutants.py only)"""
import ctypes
import os
import random
import string
import struct
import sys
import time
from collections import Counter
from pathlib import Path

from essai_memoire import (C, M32, PAGE, RW, RO, COMMIT, RESERVE, MEM_IMAGE, OUT, Bilan, construire, thousands)

U32 = ctypes.c_uint32
NONE = M32
SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
DIRECTORY, ARCHIVE = C["XBOX_FILE_ATTRIBUTE_DIRECTORY"], C["XBOX_FILE_ATTRIBUTE_ARCHIVE"]
TRAPS = C["XBOX_TRAPS"]
KEYS = {"retail": (C["XBOX_XBE_ENTRY_RETAIL"], C["XBOX_XBE_THUNK_RETAIL"]),
        "debug": (C["XBOX_XBE_ENTRY_DEBUG"], C["XBOX_XBE_THUNK_DEBUG"]),
        "beta": (C["XBOX_XBE_ENTRY_BETA"], C["XBOX_XBE_THUNK_BETA"])}
KIND = {"retail": C["XBOX_XBE_RETAIL"], "debug": C["XBOX_XBE_DEBUG"], "beta": C["XBOX_XBE_BETA"]}
PRELOAD, WRITABLE, EXECUTABLE = (C["XBOX_XBE_SECTION_" + k] for k in ("PRELOAD", "WRITABLE", "EXECUTABLE"))
ERRORS = ["OK", "READ", "MAGIC_BAD", "HEADER", "KEYS", "SECTION", "MEMORY", "IMPORTS", "TOO_MANY"]
E_ = {name: C["XBOX_XBE_" + name] for name in ERRORS}
ERROR_NAME = {v: k for k, v in E_.items()}
XBE_FIELDS = ["loaded", "kind", "error", "base", "image_bytes", "header_bytes", "entry", "thunk", "stack", "init_flags",
              "tls", "tls_start", "tls_end", "tls_index", "tls_callbacks", "tls_zero", "cert", "title_id", "region",
              "media", "version", "disc_number", "imports", "sections", "libraries", "file_sector", "file_bytes"]


def align(n, to):
    return (n + to - 1) // to * to


def trap_address(ordinal):
    return C["XBOX_KERNEL_BASE"] + 4 * ordinal


# ================================================================ the bench's helpers for the disc

def disc_memoire(b, data):
    """The host's disc made of these bytes (kept alive with the bench)."""
    buf = ctypes.create_string_buffer(bytes(data), max(len(data), 1))
    b.disc_keep = buf
    b.lib.m_disc_memory(buf, len(data))


def ent(b, slot):
    out = (U32 * 4)()
    name = ctypes.create_string_buffer(256)
    b.lib.m_ent(slot, out, name)
    return out[0], out[1], out[2], name.raw[:out[3]]


def find(b, path, to=1, start=NONE):
    return b.lib.m_find(start, path, to)


def listing(b, slot, most=100000):
    """Every entry xiso_list gives for the directory in `slot`; None when it would not end."""
    cursor = (U32 * 1)(0)
    out = []
    for _ in range(most):
        if not b.lib.m_list(slot, cursor, 63):
            return out
        out.append(ent(b, 63))
    return None


def xread(b, slot, offset, n, buf=None):
    buf = buf or ctypes.create_string_buffer(max(n, 1))
    got = b.lib.m_xread(slot, offset & M32, buf, n)
    return got, ctypes.string_at(buf, got)


def xbe_info(b):
    return {k: b.lib.m_xbe(i) for i, k in enumerate(XBE_FIELDS)}


def xbe_section(b, i):
    out = (U32 * 7)()
    b.lib.m_xbe_sec(i, out)
    return tuple(out)


def xbe_library(b, i):
    name = ctypes.create_string_buffer(9)
    out = (U32 * 5)()
    b.lib.m_xbe_lib(i, name, out)
    return (name.raw.split(b"\0")[0],) + tuple(out)


def charge_xbe(b, data, sector=0, fresh=True):
    """A fresh machine (or the same one, its program's memory given back first); the XBE as a file at `sector` of a
    disc held in memory; xbe_load."""
    if fresh:
        b.start()
    else:
        for base, _pages, kind, _protect in b.regions():
            if base <= C["XBOX_USER_HIGHEST"]:
                b.vfree(base, 0, C["XBOX_MEM_RELEASE"])
    disc_memoire(b, bytes(sector * SECTOR) + bytes(data))
    b.lib.m_disc_found(1, 0)
    b.lib.m_ent_set(0, sector, len(data), ARCHIVE)
    return b.lib.m_xbe_load(0)


# ================================================================ an XISO made here

def key(name):
    return bytes(c - 32 if 97 <= c <= 122 else c for c in name)


class Dossier:
    def __init__(self, name=b""):
        self.name = name
        self.children = {}
        self.sector = 0
        self.size = 0
        self.exact = False              # its table's size in bytes exactly, not whole sectors
        self.empty_zero = False         # an empty directory: size 0, sector 0 (else one sector of 0xFF)
        self.nodes = []
        self.used = 0


class Fichier:
    def __init__(self, name, data):
        self.name = name
        self.data = data
        self.sector = 0


def place(d):
    """The table's entries: a balanced tree (the middle name at the root), laid root first then level by level (another
    order than the bench's maker: the reader must follow the offsets), never across a sector."""
    order = sorted(d.children.values(), key=lambda e: key(e.name))

    def build(lo, hi):
        if lo >= hi:
            return None
        mid = (lo + hi) // 2
        return {"item": order[mid], "left": build(lo, mid), "right": build(mid + 1, hi)}

    root = build(0, len(order))
    at, queue, d.nodes = 0, [root] if root else [], []
    while queue:
        node = queue.pop(0)
        size = (14 + len(node["item"].name) + 3) & ~3
        if at % SECTOR + size > SECTOR:
            at += SECTOR - at % SECTOR
        node["offset"] = at
        at += size
        d.nodes.append(node)
        queue += [c for c in (node["left"], node["right"]) if c]
    d.used = at
    if not d.nodes:
        d.size = 0 if d.empty_zero else SECTOR
    else:
        d.size = at if d.exact else align(at, SECTOR)


def table(d):
    if not d.nodes:
        return b"\xFF" * d.size
    t = bytearray(b"\xFF" * align(d.used, SECTOR))
    for node in d.nodes:
        item = node["item"]
        left = node["left"]["offset"] // 4 if node["left"] else 0
        right = node["right"]["offset"] // 4 if node["right"] else 0
        if isinstance(item, Dossier):
            sector, size, attributes = item.sector, item.size, DIRECTORY
        else:
            sector, size, attributes = item.sector, len(item.data), ARCHIVE
        struct.pack_into("<HHIIBB", t, node["offset"], left, right, sector, size, attributes, len(item.name))
        t[node["offset"] + 14:node["offset"] + 14 + len(item.name)] = item.name
    return bytes(t[:d.size])


def fabrique_xiso(root, offset=0, path=None):
    """The image (its bytes, or written at `path`): the partition from `offset`, sectors counted from there."""
    dirs, queue = [], [root]
    while queue:
        d = queue.pop(0)
        dirs.append(d)
        place(d)
        queue += [c for c in sorted(d.children.values(), key=lambda e: key(e.name)) if isinstance(c, Dossier)]
    following = C["XBOX_XISO_VOLUME_SECTOR"] + 1
    for d in dirs:
        d.sector = following if d.size else 0
        following += (d.size + SECTOR - 1) // SECTOR
    files = []
    for d in dirs:
        for item in sorted(d.children.values(), key=lambda e: key(e.name)):
            if isinstance(item, Fichier):
                item.sector = following if item.data else 0
                following += (len(item.data) + SECTOR - 1) // SECTOR
                if item.data:
                    files.append(item)
    volume = bytearray(SECTOR)
    volume[0:20] = MAGIC
    struct.pack_into("<IIQ", volume, 20, root.sector, root.size, 0x01DD5A0B00000000)
    volume[0x7EC:0x800] = MAGIC
    pieces = [(C["XBOX_XISO_VOLUME_SECTOR"], bytes(volume))]
    pieces += [(d.sector, table(d)) for d in dirs if d.size]
    pieces += [(f.sector, f.data) for f in files]
    total = offset + following * SECTOR
    if path is None:
        image = bytearray(total)
        for sector, data in pieces:
            image[offset + sector * SECTOR:offset + sector * SECTOR + len(data)] = data
        return image
    with open(path, "wb") as f:
        f.truncate(total)
        for sector, data in pieces:
            f.seek(offset + sector * SECTOR)
            f.write(data)
    return path


ALPHABET = (string.ascii_letters + string.digits + "_-.!#$%&'()+,;=@[]^`{}~ ").encode("ascii")


def random_name(r, parent, ascii_only=False):
    while True:
        n = r.randrange(101, 256) if r.random() < 0.03 else r.randrange(1, 43)
        name = bytes(r.randrange(0x80, 0xFF) if not ascii_only and r.random() < 0.02 else r.choice(ALPHABET)
                     for _ in range(n))
        if name not in (b".", b"..") and key(name) not in parent.children:
            return name


def random_size(r):
    k = r.random()
    if k < 0.06:
        return r.choice((0, 1, 2047, 2048, 2049, 3 << 20))
    if k < 0.80:
        return r.randrange(0, 16 << 10)
    if k < 0.95:
        return r.randrange(16 << 10, 512 << 10)
    return r.randrange(512 << 10, (3 << 20) + 1)


def random_tree(r, files=300, ascii_only=False):
    """Three levels of directories under the root (4, then 3 each, then 2 each), two empty ones, `files` files; with
    `ascii_only`, names of printable ASCII alone (what the bench's maker takes)."""
    root = Dossier()
    dirs = [root]

    def grow(parent, n, level):
        for _ in range(n):
            d = Dossier(random_name(r, parent, ascii_only))
            d.exact = r.random() < 0.3
            parent.children[key(d.name)] = d
            dirs.append(d)
            if level < 3:
                grow(d, (3, 2)[level - 1], level + 1)

    grow(root, 4, 1)
    for empty_zero in (False, True):
        d = Dossier(random_name(r, root, ascii_only))
        d.empty_zero = empty_zero
        root.children[key(d.name)] = d
    big = r.choice(dirs[1:]) if len(dirs) > 1 else root
    for _ in range(files):
        d = big if r.random() < 0.4 else r.choice(dirs)     # (one directory whose table takes several sectors)
        name = random_name(r, d, ascii_only)
        d.children[key(name)] = Fichier(name, r.randbytes(random_size(r)))
    return root


def walk(d, prefix=()):
    """(path as a tuple of names, item) for every file and directory under d."""
    for item in d.children.values():
        yield prefix + (item.name,), item
        if isinstance(item, Dossier):
            yield from walk(item, prefix + (item.name,))


def flip_case(c):
    return c ^ 0x20 if 65 <= c <= 90 or 97 <= c <= 122 else c


def variant(r, parts):
    """The path with random cases and separators, '.' here and there, a separator in front or at the end."""
    sep = lambda: r.choice((b"\\", b"/"))         # noqa: E731
    out = [sep()] if r.random() < 0.3 else []
    for i, p in enumerate(parts):
        if r.random() < 0.1:
            out.append(b"." + sep())
        out.append(bytes(flip_case(c) if r.random() < 0.5 else c for c in p))
        if i < len(parts) - 1:
            out.append(sep() * (2 if r.random() < 0.1 else 1))
    if r.random() < 0.05:
        out.append(sep())
    return b"".join(out)


def expected(item):
    if isinstance(item, Dossier):
        return item.sector, item.size, DIRECTORY, item.name
    return item.sector, len(item.data), ARCHIVE, item.name


# ================================================================ the XISO trials

def contents_here(root):
    """What an image made here must hold: {path: (sector, size, attributes, name, bytes or None)}, each directory's
    children's paths, the root's sector and size."""
    entries, children = {}, {(): []}
    for path, item in walk(root):
        entries[path] = expected(item) + (item.data if isinstance(item, Fichier) else None,)
        children[path[:-1]].append(path)
        if isinstance(item, Dossier):
            children[path] = []
    return entries, children, (root.sector, root.size)


def contents_bench(banc_xiso, root, image, offset=0):
    """The same tree made by the bench's maker (essais/xiso.py), and what its image holds as xiso.listing reads it."""
    files = {}
    for path, item in walk(root):
        name = "/".join(n.decode("ascii") for n in path)
        if isinstance(item, Fichier):
            files[name] = item.data
        elif not item.children:
            files[name + "/"] = None
    banc_xiso.make(files, image, offset=offset)
    known = banc_xiso.listing(image)
    entries, children = {}, {(): []}
    for path, item in walk(root):
        sector, size, attributes = known["/".join(n.decode("ascii") for n in path)]
        entries[path] = (sector, size, attributes, path[-1], item.data if isinstance(item, Fichier) else None)
        children[path[:-1]].append(path)
        if isinstance(item, Dossier):
            children[path] = []
    with open(image, "rb") as f:
        f.seek(offset + C["XBOX_XISO_VOLUME_SECTOR"] * SECTOR + 20)
        root_at = struct.unpack("<II", f.read(8))
    return entries, children, root_at


def essai_xiso(b, r, bilan, maker="ici", banc_xiso=None):
    """The 300 files' image made here (maker "ici") or by the bench's maker ("banc"): every check the same."""
    E = bilan.eq
    root = random_tree(r, ascii_only=maker != "ici")
    image = OUT / ("chargeurs-%s.iso" % maker)
    whole = OUT / ("chargeurs-%s-disque.iso" % maker)
    if maker == "ici":
        fabrique_xiso(root, path=image)
        entries, children, root_at = contents_here(root)
        fabrique_xiso(root, offset=0x02080000, path=whole)
    else:
        entries, children, root_at = contents_bench(banc_xiso, root, image)
        contents_bench(banc_xiso, root, whole, offset=0x02080000)
    files = [p for p, e in entries.items() if e[4] is not None]
    dirs = [p for p, e in entries.items() if e[4] is None]
    widest = max([root_at[1]] + [entries[p][1] for p in dirs])
    E(widest > 2 * SECTOR, True, "une table d'au moins trois secteurs dans l'image (la plus grande : %d octets)" % widest)
    b.start()
    E(b.lib.m_disc(str(image).encode()), 1, "image ouverte par l'hôte")
    E(b.lib.m_xiso_open(), 1, "xiso_open")
    E([b.lib.m_disc_info(i) for i in (0, 1, 2, 3, 8, 9, 10)], [1, 0, 0, 0, root_at[0], root_at[1], DIRECTORY],
      "volume trouvé : partition 0, la racine")
    # Every file and directory, found with random cases and separators.
    finds = 0
    for path, e in entries.items():
        for _ in range(2):
            q = variant(r, path)
            finds += 1
            if not E((find(b, q), ent(b, 1)), (1, e[:4]), "trouve %r" % q):
                break
    for q in (b"", b"\\", b"/", b"./", b"\\.\\"):
        E((find(b, q), ent(b, 1)), (1, (root_at[0], root_at[1], DIRECTORY, b"")), "le chemin %r : la racine" % q)
    # From a directory.
    for path in r.sample(dirs, min(6, len(dirs))):
        find(b, b"\\".join(path), to=3)
        below = [p for p in entries if len(p) > len(path) and p[:len(path)] == path][:20]
        for sub in below:
            E((find(b, variant(r, sub[len(path):]), to=4, start=3), ent(b, 4)), (1, entries[sub][:4]),
              "trouve depuis un dossier")
    # Names that are not there.
    misses = 0
    for path in r.sample(files, min(120, len(files))):
        siblings = {key(p[-1]) for p in children[path[:-1]]}
        name = path[-1]
        tries = [name + b"Q", name[:-1] if len(name) > 1 else b"", b"Z" + name]
        for t in [t for t in tries if t and key(t) not in siblings]:
            misses += 1
            E(find(b, b"\\".join(path[:-1] + (t,))), 0, "absent %r" % t)
        misses += 4
        E(find(b, b"\\".join(path) + b"\\x"), 0, "un fichier pris pour un dossier")
        E(find(b, b"\\".join(path[:-1] + (b"..", name))), 0, "'..' : non")
        E(find(b, b"\\".join(path[:-1] + (b"A" * 256,))), 0, "un nom de 256 octets")
        E(find(b, b"\\".join(path[:-1] + (name + b"\x00",))), 1, "un 0 finit le chemin")
    # Every directory listed: each entry exactly once.
    listed = 0
    for path in [()] + dirs:
        find(b, b"\\".join(path), to=5)
        got = listing(b, 5)
        want = sorted(entries[c][:4] for c in children[path])
        listed += len(want)
        if not E(None if got is None else sorted(got), want, "liste de %r" % (b"\\".join(path),)):
            continue
        cursor = (U32 * 1)(M32)
        E(b.lib.m_list(5, cursor, 63), 0, "liste au-delà de la fin")
    # Random ranges of random files; at and past their ends; the host's calls counted around each read.
    buf = ctypes.create_string_buffer((3 << 20) + 8192)
    counted = [0, 0, 0]
    calls = given = 0
    for _ in range(2000):
        path = r.choice(files)
        content = entries[path][4]
        find(b, b"\\".join(path), to=6)
        size = len(content)
        offset = r.choice((0, size, size + 1, r.randrange(size + 1), r.randrange(size + 100), M32))
        n = r.choice((0, 1, r.randrange(4096), r.randrange(size + 1) if size else 0, (3 << 20) + 8192))
        before = [b.lib.m_disc_info(i) for i in (4, 5, 6, 7)]
        _got, data = xread(b, 6, offset, n, buf)
        after = [b.lib.m_disc_info(i) for i in (4, 5, 6, 7)]
        counted[0] += after[0] - before[0]
        counted[1] += after[1] - before[1]
        counted[2] += (after[2] | after[3] << 32) - (before[2] | before[3] << 32)
        want = content[offset:offset + n] if offset < size else b""
        calls += (len(want) + (1 << 20) - 1) >> 20
        given += len(want)
        if not E(data, want, "lit %d octets à +%d d'un fichier de %d" % (n, offset, size)):
            break
    E(tuple(counted), (calls, 0, given), "lectures comptées (appels à l'hôte, manquées, octets)")
    # Into the guest's memory.
    big = max(files, key=lambda p: len(entries[p][4]))
    content = entries[big][4]
    size = len(content)
    find(b, b"\\".join(big), to=7)
    E(b.valloc(0x00800000, 0x400000, RESERVE | COMMIT, RW)[0], 0, "4 Mio engagés")
    E(b.lib.m_xread_guest(7, 0, 0x00800123, size), min(size, 0x400000 - 0x123), "lit tout le plus grand fichier")
    E(b.get(0x00800123, min(size, 0x400000 - 0x123)), (1, content[:0x400000 - 0x123]), "octets dans la mémoire")
    E(b.valloc(0x00C00000, 0x10000, RESERVE, RW)[0], 0, "réserve")
    E(b.valloc(0x00C00000, 0x2000, COMMIT, RW)[0], 0, "deux pages engagées")
    E(b.lib.m_xread_guest(7, 100, 0x00C00800, 0x5000), 0x1800, "s'arrête à la première page absente")
    E(b.get(0x00C00800, 0x1800), (1, content[100:100 + 0x1800]), "jusque-là, les octets")
    E(b.valloc(0x00C02000, 0x1000, COMMIT, RO)[0], 0, "une page en lecture seule")
    E(b.lib.m_xread_guest(7, 0, 0x00C02000, 100), 0, "rien dans une page en lecture seule")
    E(b.lib.m_xread_guest(7, size, 0x00800000, 100), 0, "rien au-delà de la fin du fichier")
    # A host that gives less than asked; the directory cache.
    b.lib.m_disc_most(1000)
    f5 = b.lib.m_disc_info(5)
    E(xread(b, 7, 0, 5000)[0], min(1000, size), "un hôte qui donne moins : ce qu'il a donné")
    E(b.lib.m_disc_info(5) - f5, 1 if size > 1000 else 0, "lecture manquée comptée")
    b.lib.m_disc_most(0)
    deep = max(files, key=len)
    find(b, b"\\".join(deep))
    before = b.lib.m_disc_info(4)
    E((find(b, variant(r, deep)), b.lib.m_disc_info(4) - before), (1, 0), "le même chemin : rien relu (cache)")
    # No disc; a disc too small; a disc cut before its root's table.
    b.lib.m_disc_none()
    E((b.lib.m_xiso_open(), find(b, b"x")), (0, 0), "pas de disque")
    disc_memoire(b, bytes(33 * SECTOR - 1))
    E(b.lib.m_xiso_open(), 0, "un disque de moins de 33 secteurs")
    with open(image, "rb") as f:
        disc_memoire(b, f.read(root_at[0] * SECTOR))
    E(b.lib.m_xiso_open(), 0, "un disque coupé avant sa racine")
    # The same files inside a whole disc's image (partition at 0x02080000).
    E(b.lib.m_disc(str(whole).encode()), 1, "image entière ouverte par l'hôte")
    E(b.lib.m_xiso_open(), 1, "xiso_open dans une image entière")
    E([b.lib.m_disc_info(i) for i in (0, 1, 2, 3)], [1, 3, 0x02080000, 0], "partition 3, à 0x02080000")
    for path in r.sample(files, min(60, len(files))):
        content = entries[path][4]
        E((find(b, variant(r, path)), ent(b, 1)), (1, entries[path][:4]), "trouve dans l'image entière")
        offset = r.randrange(len(content) + 1)
        E(xread(b, 1, offset, 70000, buf)[1], content[offset:offset + 70000], "lit dans l'image entière")
    b.lib.m_disc(None)
    for made in (image, whole):         # (made again at each run: not kept)
        made.unlink(missing_ok=True)
    E(b.guards(), True, "zones de garde intactes")
    return len(files), len(dirs), finds, misses, listed


# ================================================================ an XBE made here

def fabrique_xbe(r, *, kind="retail", count=5, ordinals=None, libraries=None, overlap=True, base=0x10000,
                 raw_align=0x1000, thunk_end=True, small=False):
    """An XBE (its bytes) and what loading it must give (a dict)."""
    entry_key, thunk_key = KEYS[kind]
    ordinals = list(range(1, TRAPS)) if ordinals is None else list(ordinals)
    if libraries is None:
        libraries = []
        for i in range(r.randrange(0, 7)):
            name = bytes(r.choice(b"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") for _ in range(r.choice((1, 4, 7, 8))))
            libraries.append((name, r.getrandbits(16), r.getrandbits(16), r.getrandbits(16), r.getrandbits(13),
                              r.getrandbits(2), r.getrandbits(1)))
    # The headers' pieces.
    at = 0x184
    cert_at = at
    at += 0x1D0
    sh_at = at
    at += count * 0x38
    counters_at = at
    at = align(at + 2 * (count + 1), 4)
    names = [(".s%d" % i).encode() for i in range(count)]
    names_at = []
    for name in names:
        names_at.append(at)
        at += len(name) + 1
    at = align(at, 4)
    libs_at = at
    at += 16 * len(libraries)
    path = b"D:\\essais\\chargeur.exe"
    path_at = at
    at = align(at + len(path) + 1, 2)
    wide = "chargeur.exe".encode("utf-16-le")
    wide_at = at
    at += len(wide) + 2
    logo = r.randbytes(r.randrange(1, 40))
    logo_at = at
    at += len(logo)
    header_bytes = align(at, 4)
    # The sections: the first holds the code, the thunk table, the TLS directory, its index's slot, its template and
    # its callbacks; the others are of every kind.
    va = align(base + header_bytes, PAGE)
    first = bytearray(r.randbytes(256))
    thunk = va + len(first)
    first += b"".join(struct.pack("<I", 0x80000000 | o) for o in ordinals) + (b"\0\0\0\0" if thunk_end else b"")
    tls = va + len(first)
    first += bytes(0x18)
    tls_index = va + len(first)
    first += struct.pack("<I", 0xDEADBEEF)
    tls_start = va + len(first)
    first += r.randbytes(64)
    tls_callbacks = va + len(first)
    first += struct.pack("<II", va + 0x20, 0)
    first += r.randbytes(r.randrange(0, 600 if small else 3000))
    struct.pack_into("<6I", first, tls - va, tls_start, tls_start + 64, tls_index, tls_callbacks, 32, 0)
    sections = [{"flags": PRELOAD | WRITABLE | EXECUTABLE, "va": va, "data": bytes(first),
                 "vsize": len(first) + (r.randrange(0, 5000) if not small else 0)}]
    va = sections[0]["va"] + sections[0]["vsize"]
    group = []
    most = 2000 if small or count > 20 else 60000
    for i in range(1, count):
        if overlap and count >= 4 and i >= count - 2:
            if not group:
                group_va = align(va + 16, 16)
                group = [group_va]
            n = r.randrange(16, most)
            sections.append({"flags": WRITABLE, "va": group_va, "data": r.randbytes(n), "vsize": n + r.randrange(0, 300)})
            va = max(va, group_va + sections[-1]["vsize"])
            continue
        sort = r.choice(("normal", "zeros", "court", "libre", "vide"))
        va = align(va + r.choice((0, 16, 64, PAGE, 3 * PAGE)), 16)
        n = r.randrange(1, most)
        if sort == "normal":
            s = {"flags": PRELOAD, "data": r.randbytes(n), "vsize": n}
        elif sort == "zeros":
            s = {"flags": PRELOAD | WRITABLE, "data": r.randbytes(r.choice((0, n // 3))), "vsize": n}
        elif sort == "court":
            s = {"flags": PRELOAD, "data": r.randbytes(n), "vsize": max(1, n - r.randrange(1, n + 1))}
        elif sort == "libre":
            s = {"flags": EXECUTABLE, "data": r.randbytes(n), "vsize": n}
        else:
            s = {"flags": PRELOAD, "data": b"", "vsize": 0}
        s["va"] = va
        sections.append(s)
        va += s["vsize"]
    image_bytes = align(max(va, base + header_bytes) - base, PAGE)
    # The file: the headers, then each section's bytes.
    raw = align(header_bytes, raw_align)
    for s in sections:
        s["raw"] = raw
        s["rsize"] = len(s["data"])
        raw = align(raw + s["rsize"], raw_align)
    data = bytearray(max(raw, header_bytes))
    for s in sections:
        data[s["raw"]:s["raw"] + s["rsize"]] = s["data"]
    head = data
    head[0:4] = b"XBEH"
    head[4:0x104] = r.randbytes(0x100)                 # (a signature nobody checks)
    entry = sections[0]["va"] + 0x10
    stack, init_flags, title = r.choice((0x10000, 0x8000, 0)), r.getrandbits(4), r.getrandbits(32)
    kernel_lib = base + libs_at if libraries else 0
    struct.pack_into("<26I", head, 0x104, base, header_bytes, image_bytes, 0x184, 0x1234567, base + cert_at, count,
                     base + sh_at, init_flags, entry ^ entry_key, tls, stack, 0x100000, 0x1000, base, image_bytes, 0,
                     0x1234567, base + path_at, base + path_at + path.rindex(b"\\") + 1, base + wide_at,
                     thunk ^ thunk_key, 0, len(libraries), base + libs_at, kernel_lib)
    struct.pack_into("<3I", head, 0x16C, kernel_lib, base + logo_at, len(logo))
    media, region, disc, version = r.getrandbits(32), r.getrandbits(32), r.getrandbits(8), r.getrandbits(32)
    struct.pack_into("<3I", head, cert_at, 0x1D0, 0x1234567, title)
    head[cert_at + 0x0C:cert_at + 0x0C + 16] = "ESSAI CHARGEUR".encode("utf-16-le")[:16]
    struct.pack_into("<5I", head, cert_at + 0x9C, media, region, r.getrandbits(32), disc, version)
    head[cert_at + 0xB0:cert_at + 0x1D0] = bytes([0xC5]) * 0x120            # the keys: a pattern, never read
    counters = [r.randrange(0, 4) for _ in range(count + 1)]
    for i, c in enumerate(counters):
        struct.pack_into("<H", head, counters_at + 2 * i, c)
    for i, s in enumerate(sections):
        struct.pack_into("<9I", head, sh_at + 0x38 * i, s["flags"], s["va"], s["vsize"], s["raw"], s["rsize"],
                         base + names_at[i], 0, base + counters_at + 2 * i, base + counters_at + 2 * (i + 1))
        head[sh_at + 0x38 * i + 0x24:sh_at + 0x38 * i + 0x38] = r.randbytes(20)
        head[names_at[i]:names_at[i] + len(names[i])] = names[i]
        s["header"] = base + sh_at + 0x38 * i
    for i, (name, major, minor, build, qfe, approved, debug) in enumerate(libraries):
        head[libs_at + 16 * i:libs_at + 16 * i + 8] = name.ljust(8, b"\0")
        struct.pack_into("<4H", head, libs_at + 16 * i + 8, major, minor, build, qfe | approved << 13 | debug << 15)
    head[path_at:path_at + len(path)] = path
    head[wide_at:wide_at + len(wide)] = wide
    head[logo_at:logo_at + len(logo)] = logo
    model = {"kind": KIND[kind], "base": base, "header_bytes": header_bytes, "image_bytes": image_bytes, "entry": entry,
             "thunk": thunk, "stack": stack, "init_flags": init_flags, "tls": tls, "tls_start": tls_start,
             "tls_end": tls_start + 64, "tls_index": tls_index, "tls_callbacks": tls_callbacks, "tls_zero": 32,
             "cert": base + cert_at, "title_id": title, "region": region, "media": media, "version": version,
             "disc_number": disc, "ordinals": ordinals if thunk_end else None, "sections": sections,
             "libraries": [(n, d, ma, mi, bu, q) for n, ma, mi, bu, q, _a, d in libraries], "sh_at": sh_at,
             "counters_at": counters_at}
    return bytes(head), model


def loaded_first(model):
    """The sections xbe_load reads at once: those marked PRELOAD, and those that overlap no other."""
    out = []
    ss = model["sections"]
    for i, s in enumerate(ss):
        alone = not any(j != i and s["vsize"] and t["vsize"] and s["va"] < t["va"] + t["vsize"] and t["va"] < s["va"] + s["vsize"]
                        for j, t in enumerate(ss))
        if s["flags"] & PRELOAD or alone:
            out.append(i)
    return out


def image_model(data, model, later=()):
    """The image's bytes as the guest must see them after xbe_load, then xbe_load_section of `later`."""
    base = model["base"]
    img = bytearray(model["image_bytes"])
    img[:model["header_bytes"]] = data[:model["header_bytes"]]

    def put(i):
        s = model["sections"][i]
        n = min(s["rsize"], s["vsize"])
        o = s["va"] - base
        img[o:o + n] = data[s["raw"]:s["raw"] + n]
        img[o + n:o + s["vsize"]] = bytes(s["vsize"] - n)

    for i in loaded_first(model):
        put(i)
        h = model["sections"][i]["header"] - base
        struct.pack_into("<I", img, h + 0x18, 1)
        for field in (0x1C, 0x20):
            a = struct.unpack_from("<I", img, h + field)[0] - base
            if 0 <= a <= model["header_bytes"] - 2:
                struct.pack_into("<H", img, a, (struct.unpack_from("<H", img, a)[0] + 1) & 0xFFFF)
    for k, o in enumerate(model["ordinals"] or ()):
        struct.pack_into("<I", img, model["thunk"] - base + 4 * k, trap_address(o))
    if model.get("tls_index") is not None and 0 <= model["tls_index"] - base <= model["image_bytes"] - 4:
        struct.pack_into("<I", img, model["tls_index"] - base, 0)
    for i in later:
        put(i)
    return bytes(img)


def model_from_parse(data, parsed):
    """The model image_model takes, from what the bench's xbe.parse read of an XBE."""
    sh = struct.unpack_from("<I", data, 0x120)[0]
    return {"base": parsed["base"], "header_bytes": parsed["header_bytes"], "image_bytes": parsed["image_bytes"],
            "sections": [{"flags": s["flags"], "va": s["va"], "vsize": s["vsize"], "raw": s["raw"], "rsize": s["rsize"],
                          "header": sh + 0x38 * i} for i, s in enumerate(parsed["sections"])],
            "thunk": parsed["thunk"], "ordinals": parsed["ordinals"] or [],
            "tls_index": parsed["tls"]["index"] if parsed["tls"] else None}


def essai_xbe_banc(b, r, bilan, banc_xbe):
    """XBEs made by the bench's maker (essais/xbe.py): the three keys, 1 to 96 sections (zeros after their bytes, some
    not marked PRELOAD: loaded all the same, as none overlaps), a TLS directory, a thunk table of every ordinal;
    checked against what xbe.parse reads, every byte of the image too."""
    E = bilan.eq
    done = 0
    for kind, count in (("retail", 1), ("debug", 2), ("beta", 3), ("retail", 7), ("debug", 20), ("beta", 50),
                        ("retail", 96)):
        ordinals = list(range(1, TRAPS))
        first = bytearray(r.randbytes(r.randrange(128, 3000)))
        first += bytes(-len(first) % 4)
        thunk = None
        if count == 1:                  # (one section: the thunk table inside it, the maker adds none)
            thunk = 0x13000 + len(first)
            first += b"".join(struct.pack("<I", 0x80000000 | o) for o in ordinals) + bytes(4)
        sections = [{"name": ".text", "va": 0x13000, "data": bytes(first), "vsize": len(first) + r.randrange(0, 3000),
                     "flags": None}]
        va = 0x13000 + sections[0]["vsize"]
        for i in range(1, max(1, count - 1)):      # (with .text, and the maker's .kthunk when count > 1: count)
            n = r.randrange(1, 2500 if count > 20 else 30000)
            va = align(va + r.choice((0, 16, PAGE)), 16)
            sections.append({"name": ".s%d" % i, "va": va, "data": r.randbytes(n),
                             "vsize": n + (r.randrange(1, 4000) if r.random() < 0.4 else 0),
                             "flags": r.choice((None, PRELOAD | WRITABLE, WRITABLE, EXECUTABLE))})
            va += sections[-1]["vsize"]
        tls = {"start": 0x13000 + 32, "end": 0x13000 + 96, "index": 0x13000 + 16, "callbacks": 0, "zero": 8}
        libraries = [("".join(r.choice(string.ascii_uppercase) for _ in range(r.choice((1, 5, 8)))), r.getrandbits(16),
                      r.getrandbits(16), r.getrandbits(16), r.getrandbits(13)) for _ in range(r.randrange(0, 6))]
        try:
            data = banc_xbe.make(sections, 0x13004, thunk=thunk, ordinals=None if count == 1 else ordinals, tls=tls,
                                 kind=kind, title_id=r.getrandbits(32), stack=r.choice((0x10000, 0x40000)),
                                 libraries=libraries)
            parsed = banc_xbe.parse(data)
        except ValueError as error:
            bilan.ok(False, "la fabrique du banc refuse un XBE de %d sections : %s" % (count, error))
            continue
        model = model_from_parse(data, parsed)
        what = "XBE du banc %s, %d sections" % (kind, count)
        if not E(ERROR_NAME.get(charge_xbe(b, data, sector=r.randrange(8))), "OK", what + " : chargé"):
            continue
        info = xbe_info(b)
        cert = parsed["certificate"]
        want = {"kind": KIND[parsed["kind"]], "base": parsed["base"], "header_bytes": parsed["header_bytes"],
                "image_bytes": parsed["image_bytes"], "entry": parsed["entry"], "thunk": parsed["thunk"],
                "stack": parsed["stack"], "init_flags": parsed["init_flags"], "title_id": cert["title_id"],
                "media": cert["media"], "region": cert["region"], "version": cert["version"],
                "disc_number": cert["disc"], "imports": len(parsed["ordinals"] or ()),
                "sections": len(parsed["sections"]), "libraries": min(len(parsed["libraries"]), C["XBOX_XBE_LIBRARIES"]),
                "cert": struct.unpack_from("<I", data, 0x118)[0], "tls": parsed["tls"]["address"],
                "tls_start": parsed["tls"]["start"], "tls_end": parsed["tls"]["end"],
                "tls_index": parsed["tls"]["index"], "tls_callbacks": parsed["tls"]["callbacks"],
                "tls_zero": parsed["tls"]["zero"]}
        E({k: info[k] for k in want}, want, what + " : comme xbe.parse le lit")
        E((len(parsed["sections"]), len(parsed["ordinals"] or ())), (count, TRAPS - 1), what + " : sections et entrées")
        E([xbe_section(b, i)[6] for i in range(count)], [1] * count, what + " : toutes chargées (aucune ne se chevauche)")
        E(b.get(model["base"], model["image_bytes"]), (1, image_model(data, model)), what + " : toute l'image en mémoire")
        E([xbe_library(b, i) for i in range(info["libraries"])],
          [(lib["name"].encode("latin-1"), lib["debug"], lib["major"], lib["minor"], lib["build"], lib["qfe"])
           for lib in parsed["libraries"]], what + " : bibliothèques")
        done += 1
    return done


def check_xbe(b, bilan, data, model, what):
    """Every field xbe_load filled, every byte of the image; then the other sections loaded one by one."""
    E = bilan.eq
    info = xbe_info(b)
    want = {k: model[k] for k in ("kind", "base", "image_bytes", "header_bytes", "entry", "thunk", "stack", "init_flags",
                                  "tls", "tls_start", "tls_end", "tls_index", "tls_callbacks", "tls_zero", "cert",
                                  "title_id", "region", "media", "version", "disc_number")}
    want.update(loaded=1, error=0, imports=len(model["ordinals"]), sections=len(model["sections"]),
                libraries=min(len(model["libraries"]), C["XBOX_XBE_LIBRARIES"]))
    E({k: info[k] for k in want}, want, what + " : les champs de x->xbe")
    first = loaded_first(model)
    for i, s in enumerate(model["sections"]):
        E(xbe_section(b, i), (s["flags"], s["va"], s["vsize"], s["raw"], s["rsize"], s["header"], int(i in first)),
          what + " : section %d" % i)
    for i, lib in enumerate(model["libraries"][:C["XBOX_XBE_LIBRARIES"]]):
        E(xbe_library(b, i), lib, what + " : bibliothèque %d" % i)
    ok, got = b.get(model["base"], model["image_bytes"])
    E((ok, got), (1, image_model(data, model)), what + " : toute l'image en mémoire")
    E(b.lib.m_exports(), len(model["ordinals"]), what + " : kernel_export_address appelée pour chaque entrée")
    E(b.stats()[8], model["image_bytes"] // PAGE, what + " : pages de l'image dans les statistiques")
    E(b.vquery(model["base"])[1][6], MEM_IMAGE, what + " : NtQueryVirtualMemory dit MEM_IMAGE")
    keys = set(struct.unpack_from("<4I", bytes([0xC5]) * 16))
    E(any(v in keys for v in info.values()), False, what + " : aucune clé du certificat gardée")
    later = [i for i in range(len(model["sections"])) if i not in first]
    for i in later:
        E((b.lib.m_xbe_section(i), xbe_section(b, i)[6]), (1, 1), what + " : section %d chargée ensuite" % i)
    if later:
        ok, got = b.get(model["base"], model["image_bytes"])
        E((ok, got), (1, image_model(data, model, later)), what + " : l'image après les sections chargées ensuite")
    E((b.lib.m_xbe_section(len(model["sections"])), b.lib.m_xbe_section(M32)), (0, 0), what + " : section hors liste")
    return len(later)


def essai_xbe(b, r, bilan):
    E = bilan.eq
    shapes = [("retail", 1), ("debug", 2), ("beta", 3), ("retail", 7), ("debug", 20), ("beta", 50), ("retail", 96)]
    shapes += [(r.choice(list(KEYS)), r.randrange(1, 97)) for _ in range(6)]
    total = later = 0
    for n, (kind, count) in enumerate(shapes):
        ordinals = None if n % 2 == 0 else r.sample(range(1, TRAPS), r.randrange(0, 200))
        data, model = fabrique_xbe(r, kind=kind, count=count, ordinals=ordinals, raw_align=r.choice((0x1000, 0x200, 4)))
        what = "XBE %s, %d sections" % (kind, count)
        if not E(charge_xbe(b, data, sector=r.randrange(0, 40)), 0, what + " : chargé"):
            print("   ", xbe_info(b))
            continue
        later += check_xbe(b, bilan, data, model, what)
        total += 1
    # Its time: an XBE of 96 sections and every ordinal loaded again and again (its image given back each time).
    data, model = fabrique_xbe(r, kind="retail", count=96)
    E(charge_xbe(b, data), 0, "XBE de 96 sections pour la mesure")
    spent = 0.0
    for _ in range(50):
        b.vfree(model["base"], 0, C["XBOX_MEM_RELEASE"])
        t = time.perf_counter()
        code = b.lib.m_xbe_load(0)
        spent += time.perf_counter() - t
        E(code, 0, "rechargé")
    bilan.load_ms = 1000 * spent / 50
    bilan.load_bytes = (len(data), model["image_bytes"])
    # Through a disc made here: \default.xbe.
    data, model = fabrique_xbe(r, kind="debug", count=9)
    root = random_tree(r, files=20)
    root.children[key(b"default.xbe")] = Fichier(b"default.xbe", data)
    b.start()
    disc_memoire(b, fabrique_xiso(root))
    E((b.lib.m_xiso_open(), find(b, b"\\DEFAULT.XBE", to=0)), (1, 1), "default.xbe trouvé sur le disque")
    E(b.lib.m_xbe_load(0), 0, "default.xbe chargé depuis le disque")
    check_xbe(b, bilan, data, model, "default.xbe")
    E((b.lib.m_xbe_load_self(), xbe_info(b)["error"], xbe_info(b)["file_bytes"]), (E_["MEMORY"], E_["MEMORY"], len(data)),
      "chargé deux fois (le même fichier, x->xbe.file) : la mémoire est prise")
    # More libraries than kept; names of 8 bytes.
    libs = [(b"LIB%05d" % i, i, 2 * i, 3 * i, i & 0x1FFF, 1, i & 1) for i in range(60)]
    data, model = fabrique_xbe(r, count=3, libraries=libs)
    E(charge_xbe(b, data), 0, "60 bibliothèques")
    E(xbe_info(b)["libraries"], C["XBOX_XBE_LIBRARIES"], "60 bibliothèques : les 48 premières gardées")
    E(xbe_library(b, 47), (b"LIB00047", 1, 47, 94, 141, 47), "la 48e")
    # The thunk table's limits.
    data, model = fabrique_xbe(r, count=2, ordinals=[5, 6, 7], small=True)
    data = bytearray(data)
    s = model["sections"][0]
    struct.pack_into("<I", data, s["raw"] + model["thunk"] - s["va"] + 4, 0)
    E(ERROR_NAME.get(charge_xbe(b, bytes(data))), "OK", "table du noyau qui finit tôt (un 0 après la 1re entrée)")
    E((xbe_info(b)["imports"], b.get(model["thunk"], 12)[1]),
      (1, struct.pack("<3I", trap_address(5), 0, 0x80000007)), "table qui finit tôt : une seule entrée remplie")
    for ordinals, end, want, what in (
            ([1 + i % (TRAPS - 1) for i in range(TRAPS)], True, "OK", "1024 entrées"),
            ([1 + i % (TRAPS - 1) for i in range(TRAPS + 1)], True, "IMPORTS", "1025 entrées"),
            ([], True, "OK", "aucune entrée"),
            ([3, 4], False, "IMPORTS", "une table sans fin jusqu'au bout de l'image")):
        data, model = fabrique_xbe(r, count=1, ordinals=ordinals, thunk_end=end, small=True)
        if not end:                     # the table's words run to the image's end: no zero after them
            data = bytearray(data)
            s = model["sections"][0]
            words = (model["image_bytes"] - (model["thunk"] - model["base"])) // 4
            tail = b"".join(struct.pack("<I", 0x80000001) for _ in range(words))
            at = s["raw"] + model["thunk"] - s["va"]
            data[at:] = tail
            data = bytes(data)
            struct_fix = bytearray(data)
            struct.pack_into("<I", struct_fix, model["sh_at"] + 8, model["image_bytes"] - (s["va"] - model["base"]))
            struct.pack_into("<I", struct_fix, model["sh_at"] + 16, len(data) - s["raw"])
            data = bytes(struct_fix)
        E(ERROR_NAME.get(charge_xbe(b, data)), want, "table du noyau : " + what)
    for bad in (0x80000000, 0x80000000 | TRAPS, 0x8000FFFF, 0x7FFFFFFF, 0x00000005, M32):
        data, model = fabrique_xbe(r, count=2, ordinals=[1, 2, 3], small=True)
        data = bytearray(data)
        s = model["sections"][0]
        struct.pack_into("<I", data, s["raw"] + model["thunk"] - s["va"] + 4, bad)
        E(ERROR_NAME.get(charge_xbe(b, bytes(data))), "IMPORTS", "entrée 0x%08X refusée" % bad)
    # Headers refused.
    good, model = fabrique_xbe(r, count=3, small=True, libraries=[(b"XAPILIB", 1, 0, 5849, 1, 1, 0)] * 2)
    for change, want, what in (
            (lambda d: d[:0], "MAGIC_BAD", "fichier vide"), (lambda d: d[:3], "MAGIC_BAD", "3 octets"),
            (lambda d: b"XBEX" + d[4:], "MAGIC_BAD", "pas XBEH"), (lambda d: d[:0x100], "HEADER", "0x100 octets"),
            (lambda d: d[:0x177], "HEADER", "0x177 octets"),
            (lambda d: d[:model["header_bytes"] - 1], "HEADER", "coupé dans ses en-têtes"),
            (lambda d: field(d, 0x104, 0x10001), "HEADER", "base non alignée sur 64 Kio"),
            (lambda d: field(d, 0x104, 0x8000), "HEADER", "base sous 0x10000"),
            (lambda d: field(d, 0x104, 0x7FFF0000), "HEADER", "base au-dessus de l'espace"),
            (lambda d: field(d, 0x10C, 300 << 20), "HEADER", "image de 300 Mio"),
            (lambda d: field(d, 0x10C, 0x100), "HEADER", "image plus petite que ses en-têtes"),
            (lambda d: field(d, 0x108, 0x177), "HEADER", "en-têtes de 0x177 octets"),
            (lambda d: field(d, 0x118, 0x10000 + model["header_bytes"] - 0x10), "HEADER", "certificat hors des en-têtes"),
            (lambda d: field(d, 0x120, 0x10000 + model["header_bytes"] - 0x40), "HEADER", "sections hors des en-têtes"),
            (lambda d: field(d, 0x14C, 0x20000000), "HEADER", "chemin de mise au point hors des en-têtes"),
            (lambda d: field(d, 0x164, 0x0FFFFFFF), "HEADER", "bibliothèques hors des en-têtes"),
            (lambda d: field(d, 0x11C, 97), "TOO_MANY", "97 sections"),
            (lambda d: field(d, 0x11C, M32), "TOO_MANY", "0xFFFFFFFF sections"),
            (lambda d: field(d, 0x128, 0x12345678), "KEYS", "point d'entrée hors de l'image"),
            (lambda d: field(d, 0x158, 0), "KEYS", "table du noyau hors de l'image"),
            (lambda d: section_field(d, model, 0, 4, 0x8000), "SECTION", "section avant la base"),
            (lambda d: section_field(d, model, 1, 8, 0x01000000), "SECTION", "section au-delà de l'image"),
            (lambda d: section_field(d, model, 0, 12, len(d)), "SECTION", "section au-delà du fichier"),
            (lambda d: section_field(d, model, 1, 4, M32), "SECTION", "section à 0xFFFFFFFF"),
            (lambda d: field(field(d, 0x10C, 100 << 20), 0x13C, 0), "MEMORY", "image de 100 Mio : pas la place")):
        E(ERROR_NAME.get(charge_xbe(b, change(good))), want, "refusé : " + what)
        E(xbe_info(b)["error"], E_[want], "x->xbe.error : " + what)
    # The image is mapped at exactly its base, which may be taken already.
    b.start()
    E(b.valloc(0x10000, 0x1000, RESERVE, RW)[0], 0, "la base prise d'avance")
    disc_memoire(b, good)
    b.lib.m_disc_found(1, 0)
    b.lib.m_ent_set(0, 0, len(good), ARCHIVE)
    E(ERROR_NAME.get(b.lib.m_xbe_load(0)), "MEMORY", "base déjà prise : refusé")
    E(b.guards(), True, "zones de garde intactes")
    return total, later


def field(data, at, value):
    d = bytearray(data)
    struct.pack_into("<I", d, at, value & M32)
    return bytes(d)


def section_field(data, model, i, at, value):
    return field(data, model["sh_at"] + 0x38 * i + at, value)


# ================================================================ damaged XBEs and XISOs

def mutate_xbe(r, d, model, edges, thunk_at):
    """One damage to the XBE d (in place): its header's fields, bytes, a cut, its counts, its sections, its thunk
    table (without its end, with bad entries), its TLS, its libraries, bytes taken out of the middle."""
    base = model["base"]
    hb = model["header_bytes"]
    s0 = model["sections"][0]
    k = r.randrange(11)
    v = r.choice(edges) if r.random() < 0.6 else r.getrandbits(32)
    if k == 0:
        struct.pack_into("<I", d, r.randrange(0x104, 0x178, 4), v)
    elif k == 1:
        for _ in range(r.randrange(1, 9) if d else 0):
            d[r.randrange(min(hb, len(d)))] = r.getrandbits(8)
    elif k == 2:
        del d[r.randrange(len(d) + 1):]
    elif k == 3:
        if len(d) >= 0x120:
            struct.pack_into("<I", d, 0x11C, r.choice((0, 1, 5, 7, 95, 96, 97, 1000, M32)))
    elif k == 4:
        at = model["sh_at"] + 0x38 * r.randrange(6) + r.choice((0, 4, 8, 12, 16, 0x18, 0x1C, 0x20))
        if at + 4 <= len(d):
            struct.pack_into("<I", d, at, v)
    elif k == 5:                # the table without its end
        for at in range(thunk_at + 4 * 40, min(len(d), s0["raw"] + s0["rsize"]) - 3, 4):
            struct.pack_into("<I", d, at, 0x80000001)
    elif k == 6:
        at = thunk_at + 4 * r.randrange(41)
        if at + 4 <= len(d):
            struct.pack_into("<I", d, at, r.choice((0x80000000, 0x80000000 | TRAPS, 0x8000FFFF, 0x7FFFFFFF,
                                                    M32, 0, 5, 0x80000000 | r.getrandbits(31))))
    elif k == 7:
        i = r.randrange(6)
        at = model["sh_at"] + 0x38 * i
        if at + 20 <= len(d):
            which = r.randrange(3)
            if which == 0:
                struct.pack_into("<I", d, at + 4, base - r.choice((0x1000, 1, 0x10000)))
            elif which == 1:
                struct.pack_into("<I", d, at + 8, model["image_bytes"] + r.randrange(1, 0x10000))
            else:
                struct.pack_into("<II", d, at + 12, len(d) - r.randrange(0, 100), 0x10000 + r.getrandbits(20))
    elif k == 8:
        if len(d) >= 0x130:
            struct.pack_into("<I", d, 0x12C, v)
        at = s0["raw"] + model["tls"] - s0["va"] + 8
        if at + 4 <= len(d):
            struct.pack_into("<I", d, at, r.getrandbits(32))
    elif k == 9:
        if len(d) >= 0x168:
            struct.pack_into("<II", d, 0x160, r.choice((0, 1, 49, 1000, M32)), v)
    elif d:                     # bytes taken out of the middle (all that follows moves), a bit flipped
        i = r.randrange(len(d))
        del d[i:i + r.randrange(1, 64)]
        if d:
            d[r.randrange(len(d))] ^= 1 << r.randrange(8)


def essai_xbe_abime(b, r, bilan, turns=2000):
    good, model = fabrique_xbe(r, kind="retail", count=6, ordinals=r.sample(range(1, TRAPS), 40), small=True)
    base, hb = model["base"], model["header_bytes"]
    s0 = model["sections"][0]
    thunk_at = s0["raw"] + model["thunk"] - s0["va"]
    outcomes = Counter()
    edges = (0, 1, M32, 0x7FFFFFFF, 0x80000000, base, base + hb - 1, base + hb, base + model["image_bytes"],
             base + model["image_bytes"] - 4, 0x7FFF0000, 0x10000, 0x178, 0x184)
    b.start()
    free_pages = b.mem(0)
    for t in range(turns):
        d = bytearray(good)
        for _ in range(r.choice((1, 1, 1, 2, 3))):
            try:
                mutate_xbe(r, d, model, edges, thunk_at)
            except (IndexError, struct.error):
                pass                        # (a place the file no longer has, after a cut)
        code = charge_xbe(b, bytes(d), sector=r.randrange(3), fresh=False)
        info = xbe_info(b)
        outcomes[ERROR_NAME.get(code, "?")] += 1
        sane = (code in ERROR_NAME and info["error"] == code and info["sections"] <= C["XBOX_XBE_SECTIONS"]
                and info["libraries"] <= C["XBOX_XBE_LIBRARIES"] and info["imports"] <= TRAPS)
        if code == 0:
            sane = sane and info["loaded"] == 1 and info["base"] <= info["entry"] < info["base"] + info["image_bytes"] \
                and info["base"] <= info["thunk"] < info["base"] + info["image_bytes"]
        for index in (0, r.randrange(100), info["sections"], M32):
            sane = sane and b.lib.m_xbe_section(index) in (0, 1)
        if not bilan.ok(sane, "XBE abîmé %d : résultat %s, champs %s" % (t, ERROR_NAME.get(code, code), info)):
            break
        if not bilan.ok(b.guards(), "XBE abîmé %d : zones de garde abîmées" % t):
            break
    charge_xbe(b, b"", fresh=False)                         # (everything given back)
    bilan.eq(b.mem(0), free_pages, "après les XBE abîmés : toutes les pages physiques revenues")
    return outcomes


def essai_xiso_abime(b, r, bilan, turns=2000):
    root = random_tree(r, files=30)
    image = bytes(fabrique_xiso(root))
    items = list(walk(root))
    dirs = [it for _p, it in items if isinstance(it, Dossier) and it.nodes] + [root]
    volume = C["XBOX_XISO_VOLUME_SECTOR"] * SECTOR
    b.start()
    b.valloc(0x00800000, 0x100000, RESERVE | COMMIT, RW)
    buf = ctypes.create_string_buffer(1 << 16)
    opened = listed = found = read = 0
    for t in range(turns):
        d = bytearray(image)
        for _ in range(r.choice((1, 1, 2, 3))):
            try:
                mutate_xiso(r, d, dirs, volume)
            except (IndexError, struct.error):
                pass                        # (a place the image no longer has, after a cut)
        d = bytes(d)
        disc_memoire(b, d)
        sane = True
        if b.lib.m_xiso_open():
            opened += 1
            b.lib.m_root(10)
            got = listing(b, 10)
            sane = got is not None
            listed += len(got or ())
            for path, _item in r.sample(items, 8):
                if find(b, variant(r, path), to=11):
                    found += 1
                    sector, size, attributes, _name = ent(b, 11)
                    if attributes & DIRECTORY:
                        sub = listing(b, 11)
                        sane = sane and sub is not None
                        listed += len(sub or ())
                    else:
                        n, _data = xread(b, 11, 0, 1 << 16, buf)
                        sane = sane and n <= min(size, 1 << 16)
                        n2 = b.lib.m_xread_guest(11, r.getrandbits(16), 0x00800000, 1 << 16)
                        sane = sane and n2 <= 1 << 16
                        read += 1
        for attributes in (DIRECTORY, ARCHIVE, 0xFF):
            b.lib.m_ent_set(12, r.getrandbits(32), r.choice((r.getrandbits(32), r.randrange(1 << 20))), attributes)
            sub = listing(b, 12)
            sane = sane and sub is not None
            sane = sane and find(b, b"a\\b", to=13, start=12) in (0, 1)
            sane = sane and xread(b, 12, r.getrandbits(32), 4096)[0] <= 4096
        if not bilan.ok(sane, "XISO abîmé %d : une liste sans fin ou une lecture trop longue" % t):
            break
        if not bilan.ok(b.guards(), "XISO abîmé %d : zones de garde abîmées" % t):
            break
    return opened, listed, found, read


def mutate_xiso(r, d, dirs, volume):
    """One damage to the image d (in place): its volume, its tables' entries, their links, names and sizes, a cut."""
    k = r.randrange(10)
    target = r.choice(dirs)
    node = r.choice(target.nodes) if target.nodes else None
    at = target.sector * SECTOR + (node["offset"] if node else 0)
    if k == 0:
        d[volume + r.choice((r.randrange(20), 0x7EC + r.randrange(20)))] ^= 0xFF
    elif k == 1:
        struct.pack_into("<I", d, volume + r.choice((20, 24)),
                         r.choice((0, 1, M32, len(d) // SECTOR, len(d), 64 << 20, (64 << 20) + 1, r.getrandbits(32))))
    elif k == 2:
        struct.pack_into("<H", d, at + r.choice((0, 2)),
                         r.choice((0xFFFE, 0xFFFF, target.size // 4 + r.randrange(4), r.getrandbits(16))))
    elif k == 3:                            # a loop: the entry its own child, or two that point at each other
        if node and node["offset"]:
            struct.pack_into("<HH", d, at, node["offset"] // 4, node["offset"] // 4)
        elif len(target.nodes) > 2:
            a, c = target.nodes[1]["offset"], target.nodes[2]["offset"]
            struct.pack_into("<HH", d, target.sector * SECTOR + a, c // 4, c // 4)
            struct.pack_into("<HH", d, target.sector * SECTOR + c, a // 4, a // 4)
    elif k == 4:
        d[at + 13] = r.choice((0, 255, r.getrandbits(8)))
    elif k == 5:
        for _ in range(r.randrange(1, 17)):
            d[target.sector * SECTOR + r.randrange(max(target.size, 1))] = r.getrandbits(8)
    elif k == 6:
        del d[r.randrange(len(d) + 1):]
    elif k == 7:
        if node:
            struct.pack_into("<I", d, at + r.choice((4, 8)),
                             r.choice((M32, (64 << 20) + 1, 64 << 20, r.getrandbits(32), len(d) // SECTOR)))
    elif k == 8:
        struct.pack_into("<I", d, volume + r.randrange(0, SECTOR - 4), r.getrandbits(32))
    else:
        start = target.sector * SECTOR
        d[start:start + SECTOR] = r.randbytes(SECTOR)


# ================================================================ the bench's own makers, when there

def bench_makers():
    """The bench's makers (essais/xiso.py, essais/xbe.py, written by someone else at the same time): the two modules,
    or None and why."""
    try:
        import xbe as banc_xbe
        import xiso as banc_xiso
        banc_xbe.make, banc_xbe.parse, banc_xiso.make, banc_xiso.listing        # noqa: B018 (their API)
    except Exception as error:      # (absent or not finished)
        return None, None, str(error)
    return banc_xiso, banc_xbe, ""


def essai_fabriques_du_banc(b, r, bilan, banc_xiso, banc_xbe):
    """A small disc of the bench's maker with its default.xbe, found and loaded as xbox_boot does."""
    E = bilan.eq
    text = bytes(r.randbytes(5000))
    sections = [{"name": ".text", "va": 0x11000, "data": text, "vsize": 6000, "flags": None},
                {"name": ".data", "va": 0x14000, "data": r.randbytes(300), "vsize": 9000, "flags": None}]
    ordinals = r.sample(range(1, 379), 50)
    libraries = [("XAPILIB", 1, 0, 5849, 3), ("XBOXKRNL", 1, 0, 5849, 1), ("D3D8LTCG", 1, 0, 5849, 9)]
    tls = {"start": 0x14000, "end": 0x14040, "index": 0x14100, "callbacks": 0, "zero": 16}
    xbe_data = banc_xbe.make(sections, 0x11010, ordinals=ordinals, tls=tls, libraries=libraries, kind="debug",
                             title_id=0x58424F58, stack=0x20000)
    parsed = banc_xbe.parse(xbe_data)
    files = {"default.xbe": xbe_data, "data/a.bin": r.randbytes(5000), "data/Sous/c.txt": b"bonjour",
             "Grand/fichier.bin": r.randbytes((3 << 20) + 7), "vide/": None, "zero.bin": b"",
             "x" * 255: r.randbytes(10), "Melange De Casses.DAT": r.randbytes(2049)}
    for i in range(150):                # (a table of several sectors)
        files["liste/f%03d_%s" % (i, "abcdefghij"[i % 10] * (i % 23 + 1))] = r.randbytes(i * 37)
    path = OUT / "fabrique_du_banc.iso"
    banc_xiso.make(files, path)
    known = banc_xiso.listing(path)
    b.start()
    E((b.lib.m_disc(str(path).encode()), b.lib.m_xiso_open()), (1, 1), "image du banc ouverte")
    for name, (sector, size, attributes) in sorted(known.items()):
        q = name.replace("/", "\\").encode("ascii")
        E((find(b, q), ent(b, 1)[:3]), (1, (sector, size, attributes)), "image du banc : %s" % name[:40])
        if not attributes & DIRECTORY:
            content = files.get(name)
            if content is not None:
                E(xread(b, 1, 0, size + 10)[1], content, "image du banc : lit %s" % name[:40])
    b.lib.m_root(2)
    top = sorted(n.encode("ascii") for n in known if "/" not in n)
    E(sorted(e[3] for e in listing(b, 2)), top, "image du banc : liste de la racine")
    E(find(b, b"\\default.xbe", to=0), 1, "image du banc : default.xbe")
    E(ERROR_NAME.get(b.lib.m_xbe_load(0)), "OK", "XBE du banc chargé")
    info = xbe_info(b)
    E({k: info[k] for k in ("base", "header_bytes", "image_bytes", "entry", "thunk", "title_id", "stack", "imports")},
      {"base": parsed["base"], "header_bytes": parsed["header_bytes"], "image_bytes": parsed["image_bytes"],
       "entry": parsed["entry"], "thunk": parsed["thunk"], "title_id": parsed["title_id"], "stack": parsed["stack"],
       "imports": len(parsed["ordinals"] or ())}, "XBE du banc : comme xbe.parse le lit")
    E(info["kind"], KIND[parsed["kind"]], "XBE du banc : ses clés")
    E(len(parsed["ordinals"] or ()), len(ordinals), "XBE du banc : ses entrées du noyau")
    for s in parsed["sections"]:
        n = min(s["rsize"], s["vsize"])
        want = bytearray(s["data"][:n] + bytes(s["vsize"] - n))
        for k, o in enumerate(parsed["ordinals"] or ()):         # (the thunk table filled by the loader)
            at = parsed["thunk"] + 4 * k - s["va"]
            if 0 <= at <= len(want) - 4:
                struct.pack_into("<I", want, at, trap_address(o))
        if parsed["tls"]:                                          # (the TLS index's slot made 0)
            at = parsed["tls"]["index"] - s["va"]
            if 0 <= at <= len(want) - 4:
                struct.pack_into("<I", want, at, 0)
        E(b.get(s["va"], s["vsize"])[1], bytes(want), "XBE du banc : section %s" % s["name"])
    words = b.get(parsed["thunk"], 4 * len(ordinals))[1]
    E(list(struct.unpack("<%dI" % len(ordinals), words)), [trap_address(o) for o in parsed["ordinals"]],
      "XBE du banc : sa table du noyau remplie")
    if parsed["tls"]:
        E((info["tls"], info["tls_start"], info["tls_end"], info["tls_index"], info["tls_zero"]),
          (parsed["tls"]["address"], parsed["tls"]["start"], parsed["tls"]["end"], parsed["tls"]["index"],
           parsed["tls"]["zero"]), "XBE du banc : TLS")
    E([xbe_library(b, i) for i in range(info["libraries"])],
      [(lib["name"].encode("latin-1"), lib["debug"], lib["major"], lib["minor"], lib["build"], lib["qfe"])
       for lib in parsed["libraries"]], "XBE du banc : bibliothèques")
    b.lib.m_disc(None)
    path.unlink(missing_ok=True)
    return "lues (%d fichiers et dossiers, un XBE de %d sections et %d entrées du noyau)" % (
        len(known), len(parsed["sections"]), len(ordinals))


# ================================================================ all

def main():
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 20261219
    r = random.Random(seed)
    b = construire()
    bilan = Bilan()
    print("Banc des chargeurs : build/memoire/memoire.dll (mem.c, xbe.c, xiso.c), graine %d" % seed)

    def part(title, f, *args):
        before_checks, before_false = bilan.checks, len(bilan.false)
        t = time.perf_counter()
        out = f(b, r, bilan, *args)
        print("%s : %s vérifications, %d fausses (%.1f s)" % (title, thousands(bilan.checks - before_checks),
                                                               len(bilan.false) - before_false, time.perf_counter() - t))
        return out

    banc_xiso, banc_xbe, why = bench_makers()
    makers = [("ici", "fait ici")] + ([("banc", "fait par essais/xiso.py")] if banc_xiso else [])
    for maker, said in makers:
        files, dirs, finds, misses, listed = part("disque XISO %s (300 fichiers, 3 niveaux, image entière)" % said,
                                                  essai_xiso, maker, banc_xiso)
        print("  %d fichiers et %d dossiers ; %s recherches, %s noms absents, %s entrées listées, 2 000 lectures"
              % (files, dirs, thousands(finds), thousands(misses), thousands(listed)))
    total, later = part("chargeur XBE, XBE faits ici (clés, 1 à 96 sections, TLS, table du noyau, refus)", essai_xbe)
    print("  %d XBE chargés et vérifiés octet par octet, %d sections chargées ensuite" % (total, later))
    print("  un XBE de 96 sections (%s octets, image de %s) chargé en %.2f ms sur le PC (la console : environ %.0f ms)"
          % (thousands(bilan.load_bytes[0]), thousands(bilan.load_bytes[1]), bilan.load_ms, 17 * bilan.load_ms))
    if banc_xbe:
        done = part("chargeur XBE, XBE faits par essais/xbe.py (clés, 1 à 96 sections, TLS, 1 023 entrées)",
                    essai_xbe_banc, banc_xbe)
        print("  %d XBE chargés et vérifiés octet par octet contre xbe.parse" % done)
    turns = int(os.environ.get("ESSAI_TOURS", "2000"))
    outcomes = part("%s XBE abîmés" % thousands(turns), essai_xbe_abime, turns)
    print("  " + ", ".join("%s %s" % (k, thousands(v)) for k, v in sorted(outcomes.items())))
    opened, listed, found, read = part("%s XISO abîmés" % thousands(turns), essai_xiso_abime, turns)
    print("  %s volumes encore trouvés, %s entrées listées, %s noms trouvés, %s fichiers lus ; aucune liste sans fin"
          % (thousands(opened), thousands(listed), thousands(found), thousands(read)))
    if banc_xiso and banc_xbe:
        said = part("default.xbe sur un disque fait par essais/xiso.py", essai_fabriques_du_banc, banc_xiso, banc_xbe)
        print("  " + said)
    else:
        print("fabriques du banc absentes (%s) : essais faits avec celles d'ici seulement" % why)
    print("Total : %s vérifications, %d fausses" % (thousands(bilan.checks), len(bilan.false)))
    print("DES ESSAIS SONT FAUX" if bilan.false else "TOUT EST BON")
    return 1 if bilan.false else 0


if __name__ == "__main__":
    sys.exit(main())
