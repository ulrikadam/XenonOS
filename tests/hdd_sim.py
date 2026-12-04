"""An internal hard disk and its Xbox 360 file system, for the PC tests.

Since M88 the disk also takes WRITE SECTORS EXT (34), as libxenon's driver
writes: it asks for the data, takes 128 words at the data port, then is
busy for busy_ms; with fail_write it refuses the sector after the data.

FatxImage writes a FATX ("XTAF") partition from a tree of folders, following
the layout described on the Free60 wiki, independently of the kernel's
reader. HardDisk behaves as libxenon's driver assumes the console's ATA
disk does: registers one byte wide at 0x300-0x307 of the 0xea001000 page, a
data port four bytes wide. Nothing here was observed on a console.
"""
import struct

SECTOR = 512
DATA_SECTOR = 0x987580                      # Byte 0x130EB0000 of the disk.


class FatxImage:
    """tree: {name: bytes for a file, dict for a folder}. Sectors are kept
    in a dictionary: what was never written reads as zeros."""

    def __init__(self, tree, sectors=0x220000, per_cluster=32, scatter=False):
        self.sectors, self.per_cluster, self.scatter = sectors, per_cluster, scatter
        self.data, self.reads = {}, []
        most = sectors // per_cluster + 1
        self.wide = most >= 0xfff0
        entry = 4 if self.wide else 2
        table_bytes = (most * entry + 0xfff) // 0x1000 * 0x1000
        self.first_data = 8 + table_bytes // SECTOR
        self.clusters = (sectors - self.first_data) // per_cluster
        self.next_free, self.chain = 1, {}
        header = b"XTAF" + struct.pack(">III", 0x12345678, per_cluster, 1)
        self.put(0, header.ljust(SECTOR, b"\xff"))
        self.root = self.allocate(1)[0]
        assert self.root == 1
        self.folder(self.root, tree)
        self.link(0, 0xfffffff8 if self.wide else 0xfff8)

    # ---- raw access
    def put(self, sector, data):
        for i in range(0, len(data), SECTOR):
            self.data[sector + i // SECTOR] = bytes(data[i:i + SECTOR]).ljust(SECTOR, b"\0")

    def read(self, sector):
        self.reads.append(sector)
        if sector >= self.sectors: return None
        return self.data.get(sector, bytes(SECTOR))

    def patch(self, sector, offset, data):
        raw = bytearray(self.data.get(sector, bytes(SECTOR)))
        raw[offset:offset + len(data)] = data
        self.data[sector] = bytes(raw)

    def cluster_sector(self, cluster):
        return self.first_data + (cluster - 1) * self.per_cluster

    def link(self, cluster, value):
        entry = 4 if self.wide else 2
        at = 0x1000 + cluster * entry
        self.patch(at // SECTOR, at % SECTOR, struct.pack(">I" if self.wide else ">H", value))

    # ---- building
    def allocate(self, count):
        """A chain of `count` clusters; with scatter, every other cluster is
        skipped so that chains are not contiguous."""
        chain = []
        for _ in range(count):
            chain.append(self.next_free)
            self.next_free += 2 if self.scatter else 1
        assert chain[-1] <= self.clusters
        end = 0xffffffff if self.wide else 0xffff
        for here, following in zip(chain, chain[1:] + [end]):
            self.link(here, following)
        return chain

    def store(self, data):
        size = self.per_cluster * SECTOR
        chain = self.allocate(max(1, -(-len(data) // size)))
        for index, cluster in enumerate(chain):
            self.put(self.cluster_sector(cluster), data[index * size:(index + 1) * size].ljust(size, b"\0"))
        return chain[0]

    @staticmethod
    def entry(name, folder, cluster, size, deleted=False):
        raw = name.encode("ascii")
        return (bytes([0xe5 if deleted else len(raw), 0x10 if folder else 0]) + raw.ljust(42, b"\xff")
                + struct.pack(">II", cluster, size) + bytes(12))

    def folder(self, cluster, tree):
        entries = []
        for name, content in tree.items():
            if isinstance(content, dict):
                child = self.allocate(1)[0]
                self.folder(child, content)
                entries.append(self.entry(name, True, child, 0))
            elif content is None:
                entries.append(self.entry(name, False, 0, 0, deleted=True))
            else:
                entries.append(self.entry(name, False, self.store(content) if content else 0, len(content)))
        body = b"".join(entries)
        size = self.per_cluster * SECTOR
        assert len(body) < size, "test folder too large for one cluster"
        self.put(self.cluster_sector(cluster), body.ljust(size, b"\xff"))

    def find(self, cluster, name):
        """(sector, offset) of the entry called `name` in a folder."""
        base = self.cluster_sector(cluster)
        for s in range(self.per_cluster):
            raw = self.data.get(base + s, bytes(SECTOR))
            for at in range(0, SECTOR, 64):
                length = raw[at]
                if length <= 42 and raw[at + 2:at + 2 + length] == name.encode("ascii"):
                    return base + s, at
        raise KeyError(name)


class HardDisk:
    """ATA disk. image: a FatxImage placed at DATA_SECTOR, or None."""

    def __init__(self, sim, image=None, model="TESTDISK XO-250", wide=True):
        self.sim, self.image, self.model, self.wide = sim, image, model, wide
        self.sectors = DATA_SECTOR + (image.sectors if image else 4096)
        self.commands, self.read_sectors = [], []   # Every command byte; every sector asked for.
        self.data_writes = 0                        # Words written to the data port (M88: only for 34).
        self.write_sectors, self.outside = [], {}   # Every sector asked to write; what landed outside the image.
        self.target, self.incoming, self.fail_write, self.left = None, b"", False, 0
        self.stuck = False
        self.busy_ms, self.free_at = 0, 0
        self.status, self.error, self.outgoing = 0x50, 0, b""
        self.history = {}                           # The last two values written to each register.

    def busy(self):
        return self.stuck or self.sim.time < self.free_at

    def read8(self, off):
        if off == 7: return 0x80 if self.busy() else self.status
        if off == 1: return self.error
        return self.history.get(off, [0, 0])[1]

    def identification(self):
        words = [0] * 256
        text = self.model.ljust(40)
        for i in range(20):                         # Words 27-46: two characters a word, high byte first.
            words[27 + i] = ord(text[2 * i]) << 8 | ord(text[2 * i + 1])
        secret = "SERIALSECRET12345678"
        for i in range(10):                         # Words 10-19: the serial number.
            words[10 + i] = ord(secret[2 * i]) << 8 | ord(secret[2 * i + 1])
        words[49] = 1 << 9
        words[83] = (1 << 10) if self.wide else 0
        words[60], words[61] = self.sectors & 0xffff, (self.sectors >> 16) & 0xffff
        words[100], words[101] = self.sectors & 0xffff, (self.sectors >> 16) & 0xffff
        return struct.pack("<256H", *words)

    def write8(self, off, value):
        self.history[off] = [self.history.get(off, [0, 0])[1], value]
        if off != 7: return
        self.commands.append(value)
        self.free_at = self.sim.time + self.busy_ms
        if value == 0xec:
            self.outgoing, self.status, self.error = self.identification(), 0x58, 0
        elif value == 0x24:
            previous = {k: v[0] for k, v in self.history.items()}
            current = {k: v[1] for k, v in self.history.items()}
            sector = (current.get(3, 0) | current.get(4, 0) << 8 | current.get(5, 0) << 16
                      | previous.get(3, 0) << 24 | previous.get(4, 0) << 32)
            count = current.get(2, 0) | previous.get(2, 0) << 8
            self.read_sectors.append((sector, count))
            data = b""
            for index in range(count):
                at = sector + index
                if at >= self.sectors:
                    data = None
                    break
                piece = self.image.read(at - DATA_SECTOR) if self.image and at >= DATA_SECTOR else bytes(SECTOR)
                data += piece if piece is not None else bytes(SECTOR)
            if data is None:
                self.outgoing, self.status, self.error = b"", 0x51, 0x10
            else:
                self.outgoing, self.status, self.error = data, 0x58, 0
        elif value == 0x34:
            previous = {k: v[0] for k, v in self.history.items()}
            current = {k: v[1] for k, v in self.history.items()}
            sector = (current.get(3, 0) | current.get(4, 0) << 8 | current.get(5, 0) << 16
                      | previous.get(3, 0) << 24 | previous.get(4, 0) << 32)
            count = current.get(2, 0) | previous.get(2, 0) << 8
            self.write_sectors.append((sector, count))
            if not 1 <= count <= 256 or sector + count > self.sectors:
                self.outgoing, self.status, self.error = b"", 0x51, 0x10
            else:
                self.target, self.incoming, self.left = sector, b"", count
                self.outgoing, self.status, self.error = b"", 0x58, 0
        else:
            self.outgoing, self.status, self.error = b"", 0x51, 0x04

    def write32(self, value):
        self.data_writes += 1
        if self.target is None or self.busy():
            return
        self.incoming += struct.pack("<I", value)
        if len(self.incoming) < SECTOR:
            return
        sector, data, self.target, self.incoming = self.target, self.incoming, None, b""
        self.free_at = self.sim.time + self.busy_ms
        if self.fail_write:
            self.status, self.error = 0x51, 0x04
            return
        if self.image and sector >= DATA_SECTOR:
            self.image.data[sector - DATA_SECTOR] = data
        else:
            self.outside[sector] = data
        self.left -= 1
        if self.left:                                       # M94: the next sector of the same command.
            self.target, self.status = sector + 1, 0x58
        else:
            self.status = 0x50

    def read32(self):
        if self.busy() or not self.outgoing: return 0xffffffff
        word, self.outgoing = self.outgoing[:4], self.outgoing[4:]
        if not self.outgoing: self.status = 0x50
        return struct.unpack("<I", word)[0]
