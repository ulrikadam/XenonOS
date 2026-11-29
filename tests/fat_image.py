"""Builds small FAT32 volumes in memory for the PC tests.

Independent of kernel/fat.c: written from the FAT specification so that the
tests compare two separate readings of the format. Sectors are kept in a
dictionary; unwritten sectors read as zeros.
"""
import struct

SECTOR = 512
END = 0x0fffffff


def checksum(short):
    total = 0
    for byte in short:
        total = (((total & 1) << 7) + (total >> 1) + byte) & 0xff
    return total


class FatImage:
    def __init__(self, tree, sectors_per_cluster=1, clusters=4096, partition_start=0,
                 reserved=32, fragmented=False, label=b"XENONOS    "):
        self.spc, self.clusters, self.start = sectors_per_cluster, clusters, partition_start
        self.reserved = reserved
        self.fat_sectors = ((clusters + 2) * 4 + SECTOR - 1) // SECTOR
        self.fat_lba = partition_start + reserved
        self.data_lba = self.fat_lba + 2 * self.fat_sectors
        self.total = reserved + 2 * self.fat_sectors + clusters * sectors_per_cluster
        self.fragmented = fragmented
        self.sectors = {}
        self.fat = [0] * (clusters + 2)
        self.fat[0], self.fat[1] = 0x0ffffff8, END
        self.next_free = 2
        self.aliases = 0
        self.reads = []
        self.root = self.allocate(1)[0]
        self.write_directory(self.root, self.root, tree, label)
        self.flush()

    # ---- allocation
    def allocate(self, count):
        chain = []
        for _ in range(count):
            chain.append(self.next_free)
            self.next_free += 2 if self.fragmented else 1    # Gaps: non-contiguous chains.
        assert self.next_free <= self.clusters + 2, "image too small"
        for a, b in zip(chain, chain[1:]):
            self.fat[a] = b
        self.fat[chain[-1]] = END
        return chain

    def cluster_lba(self, cluster):
        return self.data_lba + (cluster - 2) * self.spc

    def store(self, chain, data):
        size = self.spc * SECTOR
        for i, cluster in enumerate(chain):
            piece = data[i * size:(i + 1) * size].ljust(size, b"\0")
            for s in range(self.spc):
                self.sectors[self.cluster_lba(cluster) + s] = piece[s * SECTOR:(s + 1) * SECTOR]

    def put(self, data):
        if not data:
            return 0
        size = self.spc * SECTOR
        chain = self.allocate((len(data) + size - 1) // size)
        self.store(chain, data)
        return chain[0]

    # ---- directories
    def names(self, name):
        """(long-name entries, 11-byte short name)."""
        base, dot, ext = name.partition(".")
        simple = (name == name.upper() and len(base) <= 8 and len(ext) <= 3 and base
                  and "." not in ext and all(c.isalnum() or c in "_-~" for c in base + ext))
        if simple:
            return b"", (base.ljust(8) + ext.ljust(3)).encode("ascii")
        self.aliases += 1
        clean = "".join(c for c in base.upper() if c.isalnum())[:6] or "X"
        short = (clean + "~%d" % self.aliases).ljust(8)[:8] + ext.upper()[:3].ljust(3)
        short = short.encode("ascii", "replace")
        units = [ord(c) for c in name] + [0]
        while len(units) % 13:
            units.append(0xffff)
        pieces = [units[i:i + 13] for i in range(0, len(units), 13)]
        entries = b""
        for number in range(len(pieces), 0, -1):
            u = pieces[number - 1]
            order = number | (0x40 if number == len(pieces) else 0)
            entries += struct.pack("<B5HBBB6HH2H", order, *u[:5], 0x0f, 0, checksum(short),
                                   *u[5:11], 0, *u[11:13])
        return entries, short

    @staticmethod
    def entry(short, attributes, cluster, size):
        return struct.pack("<11sBBBHHHHHHHI", short, attributes, 0, 0, 0, 0, 0,
                           cluster >> 16, 0, 0, cluster & 0xffff, size)

    def write_directory(self, cluster, parent, tree, label=None):
        data = b""
        if label:
            data += self.entry(label, 0x08, 0, 0)
        if cluster != self.root:
            data += self.entry(b".          ", 0x10, cluster, 0)
            data += self.entry(b"..         ", 0x10, 0 if parent == self.root else parent, 0)
        for name, content in tree.items():
            long_entries, short = self.names(name)
            if isinstance(content, dict):
                child = self.allocate(1)[0]
                data += long_entries + self.entry(short, 0x10, child, 0)
                self.write_directory(child, cluster, content)
            elif content is None:                    # A deleted file.
                data += self.entry(b"\xe5" + short[1:], 0x20, 0, 5)
            elif isinstance(content, tuple):         # ("read-only", data)
                data += long_entries + self.entry(short, 0x21, self.put(content[1]), len(content[1]))
            else:
                data += long_entries + self.entry(short, 0x20, self.put(content), len(content))
        size = self.spc * SECTOR
        extra = (len(data) + 1 + size - 1) // size - 1     # Room for the end marker.
        chain = [cluster] + (self.allocate(extra) if extra > 0 else [])
        if extra > 0:
            self.fat[cluster] = chain[1]
        self.store(chain, data)

    # ---- system areas
    def boot_sector(self):
        b = bytearray(SECTOR)
        b[0:3] = b"\xeb\x58\x90"
        b[3:11] = b"XENONOS "
        struct.pack_into("<HBHBHHBHHHII", b, 11, SECTOR, self.spc, self.reserved, 2, 0, 0, 0xf8,
                         0, 63, 255, self.start, self.total)
        struct.pack_into("<IHHIHH", b, 36, self.fat_sectors, 0, 0, self.root, 1, 6)
        b[82:90] = b"FAT32   "
        b[510:512] = b"\x55\xaa"
        return bytes(b)

    def flush(self):
        if self.start:
            mbr = bytearray(SECTOR)
            struct.pack_into("<BBBBBBBBII", mbr, 446, 0, 0, 0, 0, 0x0c, 0, 0, 0, self.start, self.total)
            mbr[510:512] = b"\x55\xaa"
            self.sectors[0] = bytes(mbr)
        self.sectors[self.start] = self.boot_sector()
        raw = b"".join(struct.pack("<I", v) for v in self.fat).ljust(self.fat_sectors * SECTOR, b"\0")
        for copy in range(2):
            for s in range(self.fat_sectors):
                self.sectors[self.fat_lba + copy * self.fat_sectors + s] = raw[s * SECTOR:(s + 1) * SECTOR]

    @property
    def blocks(self):
        return self.start + self.total

    def read(self, lba):
        self.reads.append(lba)
        return self.sectors.get(lba, bytes(SECTOR))

    def set_fat(self, cluster, value):
        self.fat[cluster] = value
        self.flush()
