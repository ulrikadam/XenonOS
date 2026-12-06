"""A UDF disc for the PC tests (V1.7.0), written from ECMA-167 3rd edition
and OSTA UDF 1.02 to 2.60, independently of the kernel's reader
(kernel/udf.c): the recognition sequence, an anchor, the main and reserve
volume descriptor sequences, partition maps (plain, virtual with its
allocation table at the end of the disc, sparable with its table, metadata
with its file and mirror), the file set, file entries (plain or extended,
indirect entries, strategy 4096), their allocation descriptors (short,
long, extended, embedded data, continued in an allocation extent, pieces
not recorded) and folders of file identifiers.

None of it was observed on a console: the discs here are what the
standards describe, not copies of real ones.
"""
import struct

SECTOR = 2048
START = 288                                         # The partition's first sector.


def crc_itu(data):
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xffff if crc & 0x8000 else (crc << 1) & 0xffff
    return crc


def tag(kind, location, body, version=2):
    """A whole descriptor: its tag (ECMA-167 3/7.2) followed by `body`."""
    head = bytearray(struct.pack("<HHBBHHHI", kind, version, 0, 0, 1, crc_itu(body), len(body), location))
    head[4] = (sum(head) - head[4]) & 0xff
    return bytes(head) + body


def regid(identifier, suffix=b""):
    return b"\0" + identifier.ljust(23, b"\0") + suffix.ljust(8, b"\0")


def cs0(name, wide=False):
    if not wide and all(ord(c) < 256 for c in name):
        return b"\x08" + name.encode("latin-1")
    return b"\x10" + name.encode("utf-16-be")


class Big:
    """A file of 4 GiB or more: only its entry exists."""
    size = (1 << 32) + 5


class UdfImage:
    """tree: {name: bytes for a file, dict for a folder, Big for a huge file}.

    layout: "plain", "vat" (allocation table of UDF 2.00), "vat15" (of UDF
    1.50), "sparable", "metadata" (UDF 2.50). ad: "short", "long" or "ext"
    for the files' pieces. Options: extended (extended file entries), embed
    (small files and folders inside their entry), fragment (files of three
    sectors or more in two pieces apart), aed (pieces listed in an
    allocation extent), sparse (a piece not recorded in the middle of files
    of three sectors or more), indirect (each file's entry reached through
    an old entry of strategy 4096 and an indirect entry), deleted (a deleted
    identifier in each folder), wide (names in 16 bits), spare (sparable:
    packets moved elsewhere), cd001 (an ISO 9660 terminator before the
    recognition sequence), anchors (where anchors are written).
    """

    def __init__(self, tree, layout="plain", ad="short", revision=None, extended=False, embed=False,
                 fragment=False, aed=False, sparse=False, indirect=False, deleted=False, wide=False,
                 spare=(), cd001=False, anchors=(256,), packet=32, tail=0):
        self.layout, self.ad, self.extended, self.embed = layout, ad, extended, embed
        self.fragment, self.aed, self.sparse, self.indirect = fragment, aed, sparse, indirect
        self.deleted, self.wide, self.packet, self.tail = deleted, wide, packet, tail
        self.revision = revision or {"vat15": 0x0150, "metadata": 0x0250}.get(layout, 0x0201)
        self.reads = []
        self.blocks = {}                            # Physical block of the partition -> bytes.
        self.phys = 0
        self.vat = []                               # Virtual block -> physical block.
        self.meta_runs, self.meta_next = [], 0
        self.uid = 16
        self.files = self.dirs = 0
        self.places = {}                            # Path -> (map, block) of its entry, for the tests.
        self.expected = {}                          # Path -> what reading the file must give.
        if layout == "metadata":
            self.meta_fe, self.mirror_fe = self.alloc("phys", 2), None
            self.mirror_fe = self.meta_fe + 1
            first = self.alloc("phys", 48)
            self.junk(self.alloc("phys", 3))
            second = self.alloc("phys", 208)
            self.meta_runs = [(first, 48), (second, 208)]
        icb = self.icb_space()
        self.fsd = self.alloc(icb, 1)
        self.root = self.folder(tree, None, "")
        self.put(icb, self.fsd, tag(256, self.fsd, self.file_set()))
        if layout == "metadata":
            ads = b"".join(struct.pack("<II", count * SECTOR, first) for first, count in self.meta_runs)
            self.put("phys", self.meta_fe, self.entry(self.meta_fe, 250, sum(c for _, c in self.meta_runs) * SECTOR,
                                                      ads, 0, extended=True))
            self.put("phys", self.mirror_fe, self.entry(self.mirror_fe, 251,
                                                        sum(c for _, c in self.meta_runs) * SECTOR, ads, 0,
                                                        extended=True))
        if layout in ("vat", "vat15"):
            self.vat_file()
        self.finish(cd001, anchors, spare)

    # ---- where blocks lie
    def icb_space(self):
        return {"vat": "virt", "vat15": "virt", "metadata": "meta"}.get(self.layout, "phys")

    def part(self, space):
        return 0 if space == "phys" else 1

    def junk(self, first, count=1):
        for i in range(count):
            self.blocks[first + i] = b"\xee" * SECTOR

    def alloc(self, space, count):
        if space == "phys":
            first, self.phys = self.phys, self.phys + count
            return first
        if space == "virt":
            first = len(self.vat)
            for _ in range(count):
                if len(self.vat) % 3 == 1:          # The table, not a sum, says where a block lies.
                    self.junk(self.alloc("phys", 1))
                self.vat.append(self.alloc("phys", 1))
            return first
        first, self.meta_next = self.meta_next, self.meta_next + count
        assert self.meta_next <= sum(c for _, c in self.meta_runs), "metadata partition too small for the test"
        return first

    def physical(self, space, block):
        if space == "phys":
            return block
        if space == "virt":
            return self.vat[block]
        for first, count in self.meta_runs:
            if block < count:
                return first + block
            block -= count
        raise ValueError("outside the metadata partition")

    def put(self, space, block, data):
        assert len(data) <= SECTOR
        self.blocks[self.physical(space, block)] = data.ljust(SECTOR, b"\0")

    # ---- descriptors of files
    def entry(self, location, kind, size, ads, how, extended=None, strategy=4, blocks=0):
        extended = self.extended if extended is None else extended
        icbtag = struct.pack("<IHHHBB", 0, strategy, 0, 1 if strategy == 4 else 2, 0, kind) + bytes(6)
        icbtag += struct.pack("<H", how)
        self.uid += 1
        if extended:
            body = (icbtag + struct.pack("<III", 0, 0, 0x7fff) + struct.pack("<HBBI", 1, 0, 0, 0)
                    + struct.pack("<QQQ", size, size, blocks) + bytes(48) + struct.pack("<II", 1, 0) + bytes(32)
                    + regid(b"*XenonOS tests") + struct.pack("<QII", self.uid, 0, len(ads)) + ads)
            return tag(266, location, body)
        body = (icbtag + struct.pack("<III", 0, 0, 0x7fff) + struct.pack("<HBBI", 1, 0, 0, 0)
                + struct.pack("<QQ", size, blocks) + bytes(36) + struct.pack("<I", 1) + bytes(16)
                + regid(b"*XenonOS tests") + struct.pack("<QII", self.uid, 0, len(ads)) + ads)
        return tag(261, location, body)

    def descriptor(self, how, length, space, block):
        """One allocation descriptor of kind `how` (0 short, 1 long, 2 extended)."""
        if how == 0:
            return struct.pack("<II", length, block)
        if how == 1:
            return struct.pack("<IIH6x", length, block, self.part(space))
        return struct.pack("<IIIIH2x", length, length & 0x3fffffff, length & 0x3fffffff, block, self.part(space))

    def write_entry(self, block, kind, size, pieces, how, space):
        """The entry at `block` (ICB space) of data in `pieces` [(length with kind bits, space, block)]."""
        icb = self.icb_space()
        ads = b"".join(self.descriptor(how, length, s, b) for length, s, b in pieces)
        if self.aed and len(pieces) > 1:
            more = self.alloc(icb, 1)
            self.put(icb, more, tag(258, more, struct.pack("<II", 0, len(ads)) + ads))
            ads = self.descriptor(how, (3 << 30) | SECTOR, icb, more)
        self.put(icb, block, self.entry(block, kind, size, ads, how, blocks=sum(
            (l & 0x3fffffff) // SECTOR for l, _, _ in pieces)))

    def data_pieces(self, content, space):
        """Places `content` in `space`; returns its pieces."""
        sectors = -(-len(content) // SECTOR)
        cut = sectors // 2 if (self.fragment or self.sparse) and sectors >= 3 else sectors
        pieces, at = [], 0
        for count in ([cut, sectors - cut] if cut != sectors else [sectors]):
            if pieces and self.sparse:
                pieces.append(((1 << 30) | SECTOR, space, 0))    # A sector not recorded: zeros.
                content = content[:at] + bytes(SECTOR) + content[at:]
                at += SECTOR
            if pieces and self.fragment:
                self.junk(self.physical(space, self.alloc(space, 1)))
            first = self.alloc(space, count)
            for i in range(count):
                self.put(space, first + i, content[at + i * SECTOR:at + (i + 1) * SECTOR])
            length = min(count * SECTOR, len(content) - at)
            pieces.append((length, space, first))
            at += count * SECTOR
        self.contents_after = content
        return pieces

    def file(self, path, content):
        icb = self.icb_space()
        self.files += 1
        if self.indirect:
            old = self.alloc(icb, 2)
            block = self.alloc(icb, 1)
            stale = self.alloc("phys", 1)
            self.blocks[stale] = b"OLD!" * (SECTOR // 4)
            self.put(icb, old, self.entry(old, 5, 4, self.descriptor(1, 4, "phys", stale), 1, strategy=4096))
            self.put(icb, old + 1, tag(259, old + 1, bytes(20) + struct.pack("<IIH6x", SECTOR, block,
                                                                               self.part(icb))))
            reached = old
        else:
            block = reached = self.alloc(icb, 1)
        self.places[path] = (self.part(icb), reached)
        self.expected[path] = content
        if content is Big:
            self.put(icb, block, self.entry(block, 5, Big.size, struct.pack("<II", (2 << 30) | SECTOR, 0), 0))
            return reached
        if self.embed and len(content) <= 1500:
            self.put(icb, block, self.entry(block, 5, len(content), content, 3))
            return reached
        how = {"short": 0, "long": 1, "ext": 2}[self.ad]
        space = icb if how == 0 else "phys"
        if self.layout == "metadata" and how == 0:      # File data never in the metadata partition.
            how, space = 1, "phys"
        pieces = self.data_pieces(content, space) if content else []
        if content:
            self.expected[path] = self.contents_after
        self.write_entry(block, 5, len(self.contents_after) if content else 0, pieces, how, space)
        return reached

    def fid(self, name, block, traits):
        body = struct.pack("<HBB", 1, traits, len(name)) + struct.pack("<IIH6x", SECTOR, block,
                                                                        self.part(self.icb_space()))
        body += struct.pack("<H", 0) + name
        return tag(257, 0, body + bytes(-(16 + len(body)) % 4))

    def folder(self, tree, parent, path):
        icb = self.icb_space()
        self.dirs += 1
        block = self.alloc(icb, 1)
        self.places[path or "/"] = (self.part(icb), block)
        children = []
        for name, content in tree.items():
            child = path + "/" + name
            if isinstance(content, dict):
                children.append((name, self.folder(content, block, child), 2))
            else:
                children.append((name, self.file(child, content), 0))
        data = self.fid(b"", parent if parent is not None else block, 0x0a)
        if self.deleted:
            data += self.fid(cs0("Efface.txt"), block, 0x04)
        for name, child, traits in children:
            data += self.fid(cs0(name, self.wide), child, traits)
        if self.embed and len(data) <= 1500:
            self.put(icb, block, self.entry(block, 4, len(data), data, 3))
            return block
        count = -(-len(data) // SECTOR)
        first = self.alloc(icb, count)
        for i in range(count):
            self.put(icb, first + i, data[i * SECTOR:(i + 1) * SECTOR])
        self.write_entry(block, 4, len(data), [(len(data), icb, first)], 0, icb)
        return block

    def file_set(self):
        body = bytes(12) + struct.pack("<HHII", 3, 3, 1, 1) + struct.pack("<II", 0, 0) + bytes(64 + 128 + 64)
        body += bytes(32 + 32 + 32)
        assert len(body) == 384
        body += struct.pack("<IIH6x", SECTOR, self.root, self.part(self.icb_space()))
        body += regid(b"*OSTA UDF Compliant", struct.pack("<H", self.revision)) + bytes(16) + bytes(16)
        return body

    # ---- the allocation table of a disc written in sessions
    def vat_file(self):
        entries = struct.pack("<%dI" % len(self.vat), *self.vat)
        if self.layout == "vat":
            head = struct.pack("<HH", 152, 0) + bytes(128) + struct.pack("<IIIHHHH", 0xffffffff, self.files,
                                                                        self.dirs, 0x0201, 0x0201, 0x0201, 0)
            data, kind = head + entries, 248
        else:
            data, kind = entries + regid(b"*UDF Virtual Alloc Tbl", struct.pack("<H", 0x0150)) + b"\xff" * 4, 0
        if len(data) <= 1700:
            block = self.alloc("phys", 1)
            self.blocks[block] = self.entry(block, kind, len(data), data, 3).ljust(SECTOR, b"\0")
        else:
            count = -(-len(data) // SECTOR)
            first = self.alloc("phys", count)
            for i in range(count):
                self.blocks[first + i] = data[i * SECTOR:(i + 1) * SECTOR].ljust(SECTOR, b"\0")
            block = self.alloc("phys", 1)
            self.blocks[block] = self.entry(block, kind, len(data), struct.pack("<II", len(data), first),
                                            0).ljust(SECTOR, b"\0")
        self.vat_block = block

    # ---- the volume
    def maps(self):
        number = 0
        if self.layout == "sparable":
            body = struct.pack("<BB2x", 2, 64) + regid(b"*UDF Sparable Partition", struct.pack("<H", self.revision))
            body += struct.pack("<HHHBBI", 1, number, self.packet, 1, 0, SECTOR) + struct.pack("<I", 40)
            return [body.ljust(64, b"\0")]
        plain = struct.pack("<BBHH", 1, 6, 1, number)
        if self.layout in ("vat", "vat15"):
            other = struct.pack("<BB2x", 2, 64) + regid(b"*UDF Virtual Partition",
                                                        struct.pack("<H", self.revision))
            return [plain, (other + struct.pack("<HH", 1, number)).ljust(64, b"\0")]
        if self.layout == "metadata":
            other = struct.pack("<BB2x", 2, 64) + regid(b"*UDF Metadata Partition", struct.pack("<H", self.revision))
            other += struct.pack("<HHIIIIHB", 1, number, self.meta_fe, self.mirror_fe, 0xffffffff, 32, 1, 0)
            return [plain, other.ljust(64, b"\0")]
        return [plain]

    def volume(self, at):
        """A volume descriptor sequence from sector `at`: primary, partition, logical volume, terminator."""
        out = {}
        out[at] = tag(1, at, struct.pack("<II", 1, 0) + bytes(488))
        nsr = b"+NSR03" if self.revision >= 0x0200 else b"+NSR02"
        body = struct.pack("<IHH", 2, 1, 0) + regid(nsr) + bytes(128)
        body += struct.pack("<III", 1, START, self.length) + regid(b"*XenonOS tests") + bytes(128) + bytes(156)
        out[at + 1] = tag(5, at + 1, body)
        maps = b"".join(self.maps())
        body = struct.pack("<I", 3) + bytes(64) + bytes(128) + struct.pack("<I", SECTOR)
        body += regid(b"*OSTA UDF Compliant", struct.pack("<H", self.revision))
        body += struct.pack("<IIH6x", SECTOR, self.fsd, self.part(self.icb_space()))
        body += struct.pack("<II", len(maps), len(self.maps())) + regid(b"*XenonOS tests") + bytes(128) + bytes(8)
        assert len(body) == 440 - 16
        out[at + 2] = tag(6, at + 2, body + maps)
        out[at + 3] = tag(8, at + 3, bytes(496))
        return out

    def finish(self, cd001, anchors, spare):
        self.length = self.phys
        if self.layout == "sparable":                  # Whole packets.
            self.length = -(-self.phys // self.packet) * self.packet
        total = START + self.length
        if self.layout == "sparable":
            total += 2 * self.packet * max(len(spare), 1)
        total += self.tail                              # Empty sectors after the partition.
        self.sectors = [bytes(SECTOR)] * total
        for block, data in self.blocks.items():
            self.sectors[START + block] = data
        at = 16
        if cd001:
            self.sectors[16] = (b"\xffCD001\x01").ljust(SECTOR, b"\0")
            at = 17
        self.recognition_at(at)
        for sector, data in {**self.volume(32), **self.volume(48)}.items():
            self.sectors[sector] = data.ljust(SECTOR, b"\0")
        for where in anchors:
            self.anchor_at(where if where >= 0 else total + where)
        if self.layout == "sparable":
            spare_at, entries = START + self.length, []
            for packet in spare:
                for i in range(self.packet):            # Its sectors moved; garbage where they were.
                    self.sectors[spare_at + i] = self.sectors[START + packet + i]
                    self.sectors[START + packet + i] = b"\xdd" * SECTOR
                entries.append((packet, spare_at))
                spare_at += self.packet
            entries += [(0xfffffff0, spare_at)]                # A free packet.
            body = regid(b"*UDF Sparing Table", struct.pack("<H", 0x0201)) + struct.pack("<H2xI", len(entries), 1)
            body += b"".join(struct.pack("<II", a, b) for a, b in entries)
            self.sectors[40] = tag(0, 40, body).ljust(SECTOR, b"\0")

    def recognition_at(self, at):
        nsr = b"NSR03" if self.revision >= 0x0200 else b"NSR02"
        for i, name in enumerate((b"BEA01", nsr, b"TEA01")):
            self.sectors[at + i] = (b"\0" + name + b"\x01").ljust(SECTOR, b"\0")

    def anchor_at(self, where):
        body = struct.pack("<IIII", 16 * SECTOR, 32, 16 * SECTOR, 48)
        self.sectors[where] = tag(2, where, body + bytes(480)).ljust(SECTOR, b"\0")

    def wipe(self, *sectors):
        for sector in sectors:
            self.sectors[sector] = bytes(SECTOR)

    # ---- what the drive and the tests use
    def read(self, sector):
        self.reads.append(sector)
        return self.sectors[sector] if sector < len(self.sectors) else None

    def patch(self, sector, offset, data, retag=False):
        raw = bytearray(self.sectors[sector])
        raw[offset:offset + len(data)] = data
        if retag:                                           # The tag made right again around the change.
            covered = struct.unpack("<H", raw[10:12])[0]
            raw[8:10] = struct.pack("<H", crc_itu(bytes(raw[16:16 + covered])))
            raw[4] = (sum(raw[:16]) - raw[4]) & 0xff
        self.sectors[sector] = bytes(raw)

    def sector_of(self, path):
        """The disc's sector holding the entry of `path` ("/" the root)."""
        part, block = self.places[path]
        space = "phys" if part == 0 else self.icb_space()
        return START + self.physical(space, block)
