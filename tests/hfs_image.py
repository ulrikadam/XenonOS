"""A Mac's disc for the PC tests (V1.13.0, M143): HFS, HFS Plus, HFSX, an
HFS Plus volume inside an HFS wrapper, at the start of the disc or in an
Apple partition map. Written from Apple's public descriptions (Inside
Macintosh: Files and Devices, Technical Note TN1150), independently of the
kernel's reader. Nothing here was taken from a console or from a real disc.

tree: {name: bytes (a file), dict (a folder), Item (a file or a folder with
options), Big (a file of 4 GiB or more, HFS Plus only)}.
"""
import struct
import unicodedata

SECTOR = 2048
UNIT = 512
JUNK = 0xee


class Big:
    """A file of 4 GiB or more: its record only."""


class Item:
    """A file (data) or a folder (folder) with the Finder's "invisible", or
    a file's data in `pieces` pieces with a junk block between two."""

    def __init__(self, data=b"", folder=None, invisible=False, pieces=1):
        self.data, self.folder, self.invisible, self.pieces = data, folder, invisible, pieces


def be16(value):
    return struct.pack(">H", value)


def be32(value):
    return struct.pack(">I", value)


def latin(name):
    """The name as the kernel shows it: decomposed, each mark put back on its
    letter when Latin-1 has the pair, left out otherwise; '?' for the rest."""
    out = ""
    for c in unicodedata.normalize("NFD", name):
        if 0x300 <= ord(c) <= 0x36f:
            pair = unicodedata.normalize("NFC", out[-1:] + c) if out else ""
            if len(pair) == 1 and ord(pair) <= 0xff:
                out = out[:-1] + pair
            continue
        out += c if 0x20 <= ord(c) <= 0xff and ord(c) != 0x7f and not 0x80 <= ord(c) < 0xa0 else "?"
    return out or "?"


def visible(name, invisible):
    return not invisible and not name.startswith(".") and not name.startswith("\0")


class BTree:
    """A B-tree's file: a header node, leaves, index nodes."""

    def __init__(self, records, node, plus, catalog, per_node=None, spare=0, compare=0xcf):
        self.node, self.plus, self.catalog = node, plus, catalog
        self.max_key = (516 if catalog else 10) if plus else (37 if catalog else 7)
        nodes = [None]
        level, height = [], 1
        groups = self.group([(key, key + data) for key, data in records], per_node)
        first_leaf = len(nodes)
        for i, group in enumerate(groups):
            number = len(nodes)
            flink = number + 1 if i + 1 < len(groups) else 0
            blink = number - 1 if i else 0
            nodes.append(self.pack(0xff, 1, [rec for _, rec in group], flink, blink))
            level.append((group[0][0], number))
        last_leaf = len(nodes) - 1 if groups else 0
        while len(level) > 1:
            height += 1
            groups = self.group([(key, self.index_key(key) + be32(child)) for key, child in level], per_node)
            level = []
            for i, group in enumerate(groups):
                number = len(nodes)
                flink = number + 1 if i + 1 < len(groups) else 0
                blink = number - 1 if i else 0
                nodes.append(self.pack(0x00, height, [rec for _, rec in group], flink, blink))
                level.append((group[0][0], number))
        self.root = level[0][1] if level else 0
        self.depth = height if level else 0
        self.total = len(nodes) + spare
        attributes = (6 if catalog else 2) if plus else 0
        header = (be16(self.depth) + be32(self.root) + be32(len(records)) + be32(first_leaf if groups else 0)
                  + be32(last_leaf) + be16(node) + be16(self.max_key) + be32(self.total) + be32(spare) + be16(0)
                  + be32(node) + bytes([0, compare if plus and catalog else 0]) + be32(attributes) + bytes(64))
        room = node - 14 - len(header) - 128 - 8
        bitmap = bytearray(room)
        for i in range(len(nodes)):
            bitmap[i // 8] |= 0x80 >> (i % 8)
        nodes[0] = self.pack(0x01, 0, [header, bytes(128), bytes(bitmap)], 0, 0)
        self.nodes = nodes + [bytes(node)] * spare
        self.data = b"".join(self.nodes)

    def fits(self, records):
        return 14 + sum(len(r) for r in records) + 2 * (len(records) + 1) <= self.node

    def group(self, items, per_node):
        groups, current = [], []
        for key, rec in items:
            if current and (not self.fits([r for _, r in current] + [rec]) or (per_node and len(current) >= per_node)):
                groups.append(current)
                current = []
            current.append((key, rec))
        if current:
            groups.append(current)
        return groups

    def index_key(self, key):
        if self.plus or not self.catalog:
            return key                          # HFS Plus's catalog: variable; the extents' keys: fixed.
        length = key[6]
        return bytes([37, 0]) + key[2:6] + bytes([length]) + key[7:7 + length] + bytes(31 - length)

    def pack(self, kind, height, records, flink, blink):
        body = bytearray(self.node)
        struct.pack_into(">IIBBHH", body, 0, flink, blink, kind, height, len(records), 0)
        at, offsets = 14, []
        for rec in records:
            offsets.append(at)
            body[at:at + len(rec)] = rec
            at += len(rec)
        offsets.append(at)
        assert at + 2 * len(offsets) <= self.node, "records too large for a node"
        for i, offset in enumerate(offsets):
            struct.pack_into(">H", body, self.node - 2 * (i + 1), offset)
        return bytes(body)


class HfsImage:
    def __init__(self, tree, kind="plus", block=None, node=None, extents_node=None, per_node=None, threads=None,
                 catalog_pieces=1, wrapper=None, mapped=None, spacing=None, first=None, at=None, name="Disque Mac",
                 spare=0):
        self.kind, self.plus = kind, kind in ("plus", "x")
        self.block = block or (4096 if self.plus else 1536)
        self.node = node or (4096 if self.plus else 512)
        self.extents_node = extents_node or (4096 if self.plus else 512)
        self.threads = self.plus if threads is None else threads
        self.first = (first if first is not None else 5) if not self.plus else 0   # HFS: drAlBlSt, in 512 bytes.
        self.reads, self.expected, self.order = [], {}, {}
        self.vol = bytearray()
        self.next_block = 0
        self.alloc(-(-(4 * UNIT + 2 * UNIT) // self.block) if self.plus else 1)   # Boot blocks and headers.
        self.next_id, self.files, self.folders = 16, 0, 0
        self.records, self.overflow = [], []
        root_name = name
        self.records.append(self.folder_record(1, root_name, 2, len(tree)))
        self.records.append(self.thread_record(2, 1, root_name, folder=True))
        self.add_folder(tree, 2, "")
        self.records.sort(key=lambda r: r[0])
        catalog = BTree([(k, d) for _, k, d in self.records], self.node, self.plus, True, per_node, spare,
                        0xbc if kind == "x" else 0xcf)
        self.catalog_tree = catalog
        self.catalog_pieces = self.place(catalog.data, catalog_pieces)
        self.spill(4, self.catalog_pieces)
        self.overflow.sort(key=lambda r: r[0])
        extents = BTree([(k, d) for _, k, d in self.overflow], self.extents_node, self.plus, False, per_node)
        self.extents_tree = extents
        self.extents_pieces = self.place(extents.data, 1)
        self.alloc(2)                           # Room after the last block, as a volume has.
        self.total = self.next_block
        self.write_header(name)
        volume = bytes(self.vol)
        self.start = 0
        if wrapper:
            volume = self.wrap(volume, *wrapper)
        disc = bytearray(volume)
        if mapped:
            disc = self.map(volume, mapped, spacing or mapped, at if at is not None else 64)
        while len(disc) % SECTOR:
            disc.append(0)
        self.data = bytes(disc)
        self.sectors = [self.data[i:i + SECTOR] for i in range(0, len(self.data), SECTOR)]

    # ---- the volume's blocks
    def alloc(self, count, fill=None):
        start = self.next_block
        self.next_block += count
        end = self.first * UNIT + self.next_block * self.block
        if len(self.vol) < end:
            self.vol.extend(bytes([JUNK if fill is None else fill]) * (end - len(self.vol)))
        return start

    def put(self, block, data):
        at = self.first * UNIT + block * self.block
        self.vol[at:at + len(data)] = data

    def place(self, data, pieces):
        """The data in `pieces` pieces of whole blocks, a junk block between two."""
        blocks = -(-len(data) // self.block)
        pieces = max(1, min(pieces, blocks)) if blocks else 0
        out, done = [], 0
        for p in range(pieces):
            count = blocks // pieces + (1 if p < blocks % pieces else 0)
            start = self.alloc(count)
            chunk = data[done * self.block:(done + count) * self.block]
            self.put(start, chunk.ljust(count * self.block, b"\0"))
            out.append((start, count))
            done += count
            if p + 1 < pieces:
                self.alloc(1)
        return out

    def spill(self, file_id, pieces):
        """Pieces past those of the record go to the extents overflow file."""
        inline = 8 if self.plus else 3
        done = sum(count for _, count in pieces[:inline])
        for i in range(inline, len(pieces), inline):
            group = pieces[i:i + inline]
            if self.plus:
                key = be16(10) + bytes([0, 0]) + be32(file_id) + be32(done)
                data = b"".join(be32(s) + be32(c) for s, c in group).ljust(64, b"\0")
            else:
                key = bytes([7, 0]) + be32(file_id) + be16(done)
                data = b"".join(be16(s) + be16(c) for s, c in group).ljust(12, b"\0")
            self.overflow.append(((file_id, 0, done), key, data))
            done += sum(count for _, count in group)

    def pieces_field(self, pieces):
        inline = 8 if self.plus else 3
        if self.plus:
            return b"".join(be32(s) + be32(c) for s, c in pieces[:inline]).ljust(64, b"\0")
        return b"".join(be16(s) + be16(c) for s, c in pieces[:inline]).ljust(12, b"\0")

    # ---- the catalog
    def stored(self, name):
        return unicodedata.normalize("NFD", name) if self.plus else name

    def key(self, parent, name):
        stored = self.stored(name)
        if self.plus:
            raw = stored.encode("utf-16-be")
            key = be16(6 + len(raw)) + be32(parent) + be16(len(raw) // 2) + raw
        else:
            raw = stored.encode("mac_roman")
            assert len(raw) <= 31
            key = bytes([6 + len(raw), 0]) + be32(parent) + bytes([len(raw)]) + raw
            if len(key) % 2:
                key += b"\0"
        return (parent, 1 if name else 0, name.lower(), name), key

    def folder_record(self, parent, name, folder_id, valence, invisible=False):
        flags = 0x4000 if invisible else 0
        if self.plus:
            data = (be16(1) + be16(0) + be32(valence) + be32(folder_id) + bytes(20) + bytes(16) + bytes(8)
                    + be16(flags) + bytes(6) + bytes(16) + bytes(8))
        else:
            data = (bytes([1, 0]) + be16(0) + be16(valence) + be32(folder_id) + bytes(12) + bytes(8) + be16(flags)
                    + bytes(6) + bytes(16) + bytes(16))
        order, key = self.key(parent, name)
        return order, key, data

    def file_record(self, parent, name, file_id, size, pieces, invisible=False, big=False):
        flags = 0x4000 if invisible else 0
        if self.plus:
            blocks = sum(c for _, c in pieces)
            fork = (be32(1 if big else 0) + be32(0x10 if big else size) + be32(0) + be32(blocks)
                    + self.pieces_field(pieces))
            data = (be16(2) + be16(0) + be32(0) + be32(file_id) + bytes(20) + bytes(16) + b"TEXTttxt" + be16(flags)
                    + bytes(6) + bytes(16) + bytes(8) + fork + bytes(80))
            assert len(data) == 248
        else:
            physical = sum(c for _, c in pieces) * self.block
            data = (bytes([2, 0, 0, 0]) + b"TEXTttxt" + be16(flags) + bytes(6) + be32(file_id) + be16(0) + be32(size)
                    + be32(physical) + be16(0) + be32(0) + be32(0) + bytes(12) + bytes(16) + be16(0)
                    + self.pieces_field(pieces) + bytes(12) + bytes(4))
            assert len(data) == 102
        order, key = self.key(parent, name)
        return order, key, data

    def thread_record(self, item_id, parent, name, folder):
        stored = self.stored(name)
        if self.plus:
            raw = stored.encode("utf-16-be")
            data = be16(3 if folder else 4) + be16(0) + be32(parent) + be16(len(raw) // 2) + raw
        else:
            raw = stored.encode("mac_roman")
            data = bytes([3 if folder else 4, 0]) + bytes(8) + be32(parent) + bytes([len(raw)]) + raw.ljust(31, b"\0")
        order, key = self.key(item_id, "")
        return order, key, data

    def add_folder(self, tree, parent, path):
        shown = []
        for name, content in sorted(tree.items(), key=lambda kv: kv[0].lower()):
            item = content if isinstance(content, Item) else None
            invisible = bool(item and item.invisible)
            folder = item.folder if item else (content if isinstance(content, dict) else None)
            child = path + "/" + name
            item_id = self.next_id
            self.next_id += 1
            if folder is not None:
                self.folders += 1
                self.records.append(self.folder_record(parent, name, item_id, len(folder), invisible))
                self.records.append(self.thread_record(item_id, parent, name, True))
                self.add_folder(folder, item_id, child)
            elif content is Big:
                assert self.plus
                self.files += 1
                self.records.append(self.file_record(parent, name, item_id, 0, [], big=True))
                if self.threads:
                    self.records.append(self.thread_record(item_id, parent, name, False))
            else:
                data = item.data if item else content
                pieces = self.place(data, item.pieces if item else 1)
                self.spill(item_id, pieces)
                self.files += 1
                self.records.append(self.file_record(parent, name, item_id, len(data), pieces, invisible))
                if self.threads:
                    self.records.append(self.thread_record(item_id, parent, name, False))
                self.expected[child] = data
            if visible(name, invisible):
                shown.append(name)
        self.order[path] = shown

    # ---- headers, wrapper, map
    def fork(self, size, pieces):
        return be32(0) + be32(size) + be32(0) + be32(sum(c for _, c in pieces)) + self.pieces_field(pieces)

    def write_header(self, name):
        if self.plus:
            header = (b"HX" + be16(5) if self.kind == "x" else b"H+" + be16(4)) + be32(0x100) + b"10.0" + be32(0)
            header += bytes(16) + be32(self.files) + be32(self.folders) + be32(self.block) + be32(self.total)
            header += be32(0) + be32(self.next_block) + be32(0) + be32(0) + be32(self.next_id) + be32(1) + bytes(8)
            header += bytes(32) + bytes(80)
            header += self.fork(len(self.extents_tree.data), self.extents_pieces)
            header += self.fork(len(self.catalog_tree.data), self.catalog_pieces)
            header += bytes(160)
            assert len(header) == 512
        else:
            raw = name.encode("mac_roman")[:27]
            header = (b"BD" + bytes(8) + be16(0) + be16(self.files) + be16(3) + be16(0) + be16(self.total)
                      + be32(self.block) + be32(self.block) + be16(self.first) + be32(self.next_id) + be16(0)
                      + bytes([len(raw)]) + raw.ljust(27, b"\0") + bytes(4) + be16(0) + be32(0) + be32(0) + be32(0)
                      + be16(0) + be32(self.files) + be32(self.folders) + bytes(32) + be16(0) + be16(0) + be16(0)
                      + be32(len(self.extents_tree.data)) + self.pieces_field(self.extents_pieces)
                      + be32(len(self.catalog_tree.data)) + self.pieces_field(self.catalog_pieces))
            assert len(header) == 162, len(header)
            header = header.ljust(512, b"\0")
        self.vol[1024:1024 + 512] = header

    def wrap(self, volume, block, first, embed):
        """An HFS wrapper: its own blocks of `block` bytes from unit `first`,
        the HFS Plus volume from its block `embed`."""
        offset = first * UNIT + embed * block
        count = -(-len(volume) // block)
        mdb = (b"BD" + bytes(8) + be16(0x100) + be16(0) + be16(3) + be16(0) + be16(embed + count + 2) + be32(block)
               + be32(block) + be16(first) + be32(16) + be16(0) + bytes([7]) + b"Wrapper".ljust(27, b"\0") + bytes(4)
               + be16(0) + be32(0) + be32(0) + be32(0) + be16(0) + be32(1) + be32(0) + bytes(32) + b"H+"
               + be16(embed) + be16(count) + be32(0) + bytes(12) + be32(0) + bytes(12))
        assert len(mdb) == 162
        out = bytearray(offset)
        out[1024:1024 + 162] = mdb
        out += volume
        self.start = offset // UNIT
        return bytes(out)

    def map(self, volume, block, spacing, at):
        """An Apple partition map: its first block says `block` bytes, its
        entries `spacing` bytes apart; the volume from unit `at` * spacing / 512."""
        offset = at * spacing
        assert offset >= 3 * spacing
        out = bytearray(offset)
        out[0:8] = b"ER" + be16(block) + be32(0x10000)
        entries = ((1, 2, "Apple", "Apple_partition_map"), (at, -(-len(volume) // spacing), "Disque", "Apple_HFS"))
        for slot, (start, count, name, kind) in enumerate(entries, 1):
            entry = (b"PM" + be16(0) + be32(len(entries)) + be32(start) + be32(count) + name.encode().ljust(32, b"\0")
                     + kind.encode().ljust(32, b"\0"))
            out[slot * spacing:slot * spacing + len(entry)] = entry
        out += volume
        self.start += offset // UNIT
        return out

    # ---- for the drive
    def read(self, sector):
        self.reads.append(sector)
        return self.sectors[sector] if 0 <= sector < len(self.sectors) else None

    def patch(self, offset, data):
        raw = bytearray(self.data)
        raw[offset:offset + len(data)] = data
        self.data = bytes(raw)
        self.sectors = [self.data[i:i + SECTOR] for i in range(0, len(self.data), SECTOR)]

    def node_offset(self, tree, number):
        """Where node `number` of the catalog ("catalog") or the extents file lies on the disc."""
        pieces = self.catalog_pieces if tree == "catalog" else self.extents_pieces
        size = self.node if tree == "catalog" else self.extents_node
        byte = number * size
        for start, count in pieces:
            if byte < count * self.block:
                return self.start * UNIT + self.first * UNIT + start * self.block + byte
            byte -= count * self.block
        raise KeyError(number)
