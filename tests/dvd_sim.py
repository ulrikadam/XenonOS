"""A data disc and the drive that reads it, for the PC tests.

IsoImage writes an ISO 9660 volume (and, on request, its Joliet twin) from
a tree of folders, independently of the kernel's reader. Drive behaves as
libxenon's driver assumes the console's ATAPI drive does: registers one
byte wide at 0x200-0x207 of the 0xea001000 page, a data port four bytes
wide. Only that assumed behaviour is modelled: nothing here was observed on
a console.
"""
import struct

SECTOR = 2048


def both32(value):
    return struct.pack("<I", value) + struct.pack(">I", value)


def both16(value):
    return struct.pack("<H", value) + struct.pack(">H", value)


class IsoImage:
    """tree: {name: bytes for a file, dict for a folder}."""

    def __init__(self, tree, joliet=False, block=SECTOR, system=b""):
        self.system = system                # V1.82.0: the primary descriptor's system ("PLAYSTATION").
        self.sectors = [bytes(SECTOR)] * 16 + [None] * (3 if joliet else 2)
        self.reads = []
        plain = self._folder(tree, False, {})
        wide = self._folder(tree, True, self.placed) if joliet else None
        total = len(self.sectors)
        self.sectors[16] = self._descriptor(1, plain, total, block, b"")
        if joliet:
            self.sectors[17] = self._descriptor(2, wide, total, block, b"%/E")
        self.sectors[17 + bool(joliet)] = (b"\xffCD001\x01" + bytes(SECTOR))[:SECTOR]

    placed = None

    def _add(self, data):
        first = len(self.sectors)
        data = bytes(data)
        for at in range(0, max(len(data), 1), SECTOR):
            self.sectors.append(data[at:at + SECTOR].ljust(SECTOR, b"\0"))
        return first

    @staticmethod
    def _record(first, size, folder, name):
        body = (both32(first) + both32(size) + bytes(7) + bytes([2 if folder else 0, 0, 0])
                + both16(1) + bytes([len(name)]) + name)
        if len(name) % 2 == 0:
            body += b"\0"
        return bytes([len(body) + 2, 0]) + body

    def _name(self, name, folder, wide):
        if wide:
            return (name if folder else name + ";1").encode("utf-16-be")
        return (name.upper() if folder else name.upper() + ";1").encode("ascii")

    def _folder(self, tree, wide, files, parent=None):
        """Returns (first sector, bytes) of the folder. Files are stored
        once and shared by the plain and the Joliet trees."""
        if self.placed is None:
            self.placed = {}
        children = []
        first = len(self.sectors)
        self.sectors.append(None)                       # One sector per folder is enough here.
        for name, content in tree.items():
            if isinstance(content, dict):
                place = self._folder(content, wide, files, first)
                children.append(self._record(place[0], place[1], True, self._name(name, True, wide)))
            else:
                key = id(content)
                if key not in self.placed:
                    self.placed[key] = self._add(content) if len(content) else 0
                children.append(self._record(self.placed[key], len(content), False, self._name(name, False, wide)))
        body = self._record(first, SECTOR, True, b"\0")
        body += self._record(parent if parent is not None else first, SECTOR, True, b"\1")
        body += b"".join(children)
        assert len(body) <= SECTOR, "test tree too large for one folder sector"
        self.sectors[first] = body.ljust(SECTOR, b"\0")
        return first, SECTOR

    def _descriptor(self, kind, root, total, block, escape):
        data = bytearray(SECTOR)
        data[0:7] = bytes([kind]) + b"CD001\x01"
        if kind == 1:
            data[8:40] = self.system.ljust(32)
        data[80:88] = both32(total)
        data[88:88 + len(escape)] = escape
        data[120:124] = both16(1)
        data[124:128] = both16(1)
        data[128:132] = both16(block)
        data[156:190] = self._record(root[0], root[1], True, b"\0")
        return bytes(data)

    def read(self, sector):
        self.reads.append(sector)
        return self.sectors[sector] if sector < len(self.sectors) else None

    def raw(self, sector):
        """V1.82.0: the whole sector a CD-ROM XA disc holds there (mode 2, form 1): the mark, the header (its place
        in minutes, seconds, frames, BCD), the sub-header twice, the data, its error codes (zeros here)."""
        data = self.read(sector)
        if data is None:
            return None
        at = sector + 150
        bcd = lambda v: (v // 10) * 16 + v % 10
        head = bytes([0] + [0xff] * 10 + [0, bcd(at // 4500), bcd(at // 75 % 60), bcd(at % 75), 2])
        return head + bytes([0, 0, 8, 0]) * 2 + data + bytes(280)

    def patch(self, sector, offset, data):
        raw = bytearray(self.sectors[sector])
        raw[offset:offset + len(data)] = data
        self.sectors[sector] = bytes(raw)

    def find(self, sector, name):
        """Offset of the record called `name` in a folder sector."""
        raw, at = self.sectors[sector], 0
        while raw[at]:
            if raw[at + 33:at + 33 + raw[at + 32]] == name:
                return at
            at += raw[at]
        raise KeyError(name)


class AudioDisc:
    """tracks: the sound of each track as bytes (a multiple of 2352), or
    None for a data track of 100 sectors."""

    def __init__(self, tracks):
        self.kinds, self.starts, self.sound = [], [], b""
        at = 0
        for track in tracks:
            self.starts.append(at)
            self.kinds.append(track is None)
            data = bytes(100 * 2352) if track is None else track
            assert len(data) % 2352 == 0
            self.sound += data
            at += len(data) // 2352
        self.starts.append(at)
        self.audio_reads = []

    def toc(self):
        entries = b""
        for number, (kind, start) in enumerate(zip(self.kinds, self.starts), 1):
            entries += bytes([0, 0x14 if kind else 0x10, number, 0]) + struct.pack(">I", start)
        entries += bytes([0, 0x10, 0xaa, 0]) + struct.pack(">I", self.starts[-1])
        return struct.pack(">HBB", len(entries) + 2, 1, len(self.kinds)) + entries

    def audio(self, sector):
        self.audio_reads.append(sector)
        if sector >= self.starts[-1]: return None
        return self.sound[sector * 2352:(sector + 1) * 2352]


class Drive:
    """ATAPI drive. disc: an IsoImage or None (tray empty)."""

    def __init__(self, sim, disc=None, model=b"TESTDRV DVD-ROM XO-1    "):
        self.sim, self.disc, self.model = sim, disc, model
        self.packets = []                   # Every 12-byte packet received.
        self.other_commands = []            # Anything written to the command register but PACKET.
        self.not_ready = 0                  # Reads refused with "becoming ready" before the first good one.
        self.attention = False              # One "disc changed" refusal pending.
        self.busy_ms = 0                    # How long each packet keeps the drive busy.
        self.stuck = False                  # Busy for ever.
        self.picky = True                   # Answers the question only as libxenon asks it.
        self.mute = False                   # Never names itself, whatever the question.
        self.silent_count = False           # Does not say how many bytes it offers.
        self.no_toc = False                 # Refuses the list of tracks.
        # V1.8.0: START STOP UNIT (1B), assumed from the public standard (MMC); never seen on the console yet.
        self.no_tray = False                # Refuses to move its tray.
        self.trays = []                     # The orders taken: 2 open, 3 close.
        # M98, several sectors by one READ (assumed from libxenon's register path):
        self.fail_after = None              # A read error once that many sectors are handed over.
        self.pause_every = None             # Busy 2 ms after every that many sectors, then 2 ms more to offer.
        self.reading, self.given, self.drq_at = False, 0, 0
        # M99: SET CD SPEED (BB), assumed from the public standard (MMC); never seen on the console yet.
        self.no_speed = False               # Refuses it, as a drive without the command would.
        self.speeds = []                    # Every speed packet taken.
        self.fast = False                   # Asked for its highest speed.
        self.sector_ms, self.fast_sector_ms = 0, 0      # Time to fetch each sector, before and after.
        # M105, several sectors of sound by one READ CD (assumed from the public standard, MMC; never seen on
        # the console yet): the bytes are offered in blocks the drive chooses.
        self.audio_most = 99                # Sectors one READ CD may carry; more is refused (1: one at a time).
        self.audio_block = None             # Bytes offered at a time (None: everything at once).
        self.audio_bad = set()              # Sectors of sound that cannot be read.
        self.raw_refused = False            # V1.82.0: refuses whole sectors of data (READ CD, its byte 9 0xF8).
        # V1.82.3: the questions that change nothing (TEST UNIT READY, GET EVENT STATUS NOTIFICATION, GET
        # CONFIGURATION, MODE SENSE page 2A, READ DISC INFORMATION, MECHANISM STATUS, READ TOC format 2), answered
        # as the public standard (MMC) has it; never seen on the console yet.
        self.quiz_refused = None            # A sense tuple for all of them (the console's drive: 05/81/00?).
        self.sees_black = False             # A disc on the tray it cannot read: its events say one is there.
        self.revision = b"0225"
        # V1.82.4: whole sectors of a data disc that take time to come (sector_ms each, as the sound does) and are
        # offered in blocks (raw_block bytes at a time; None: all at once), as the console's drive may.
        self.raw_block = None
        self.blocks = None
        self.status, self.error, self.sense = 0x40, 0, (0, 0, 0)
        self.incoming, self.outgoing = None, b""
        self.free_at = 0
        self.registers = {}

    def busy(self):
        return self.stuck or self.sim.time < self.free_at

    def read8(self, off):
        if off == 7:
            if self.busy(): return 0x80
            if self.sim.time < self.drq_at: return self.status & ~0x08     # Ready, the data not offered yet.
            return self.status
        if off == 1: return self.error
        return self.registers.get(off, 0)

    def write8(self, off, value):
        self.registers[off] = value
        if off != 7: return
        if value != 0xa0:
            self.other_commands.append(value)
            self.status, self.error = 0x41, 0x04
            return
        self.incoming, self.outgoing = b"", b""
        self.status = 0x48                  # Ready, asking for the packet.

    def write32(self, value):
        if self.incoming is None: return
        self.incoming += struct.pack("<I", value)
        if len(self.incoming) < 12: return
        packet, self.incoming = self.incoming[:12], None
        self.packets.append(packet)
        self.free_at = self.sim.time + self.busy_ms
        self.run(packet)

    def refuse(self, key, code, qualifier=0):
        self.sense = (key, code, qualifier)
        self.status, self.error, self.outgoing = 0x41, key << 4 | 4, b""

    def give(self, data):
        self.outgoing, self.status, self.error = bytes(data), 0x48, 0
        self.reading, self.given, self.blocks = False, 0, None
        self.registers[4], self.registers[5] = len(data) & 0xff, len(data) >> 8     # Bytes offered.
        if self.silent_count: self.registers[4] = self.registers[5] = 0

    def offer(self):
        """M105: the next block of a READ CD of several sectors."""
        size = min(self.blocks, len(self.outgoing))
        self.registers[4], self.registers[5] = size & 0xff, size >> 8
        if self.silent_count: self.registers[4] = self.registers[5] = 0

    def run(self, packet):
        code = packet[0]
        if code == 0x03:
            key, reason, qualifier = self.sense
            data = bytearray(24)
            data[0], data[2], data[7], data[12], data[13] = 0x70, key, 16, reason, qualifier
            self.sense = (0, 0, 0)
            self.give(data[:packet[4]].ljust(24, b"\0"))
        elif code == 0x12:
            # Observed on a Trinity: the plain question is an illegal request.
            # Assumed from libxenon: with 0xc0 in the last byte it is answered.
            if self.mute or (self.picky and packet[5] != 0xc0): return self.refuse(5, 0x24)
            self.give((b"\x05\x80\x00\x32\x1f\x00\x00\x00" + self.model.ljust(24)[:24]
                       + self.revision[:4].ljust(4)).ljust(36, b"\0"))
        elif code == 0x28:
            sector, count = struct.unpack(">I", packet[2:6])[0], struct.unpack(">H", packet[7:9])[0]
            if self.disc is None: return self.refuse(2, 0x3a)
            if isinstance(self.disc, AudioDisc): return self.refuse(5, 0x64)    # Observed with an audio CD.
            if self.attention:
                self.attention = False
                return self.refuse(6, 0x28)
            if self.not_ready:
                self.not_ready -= 1
                return self.refuse(2, 0x04, 1)
            data = b"".join(self.disc.read(sector + i) or b"" for i in range(count))
            if not count or len(data) != count * SECTOR: return self.refuse(5, 0x21)
            self.give(data)
            self.reading = True
            if self.sector_ms: self.free_at = max(self.free_at, self.sim.time + self.pace())
        elif code in (0x00, 0x4a, 0x46, 0x5a, 0x51, 0xbd) or (code == 0x43 and (packet[2] & 15) == 2):
            return self.quiz(packet)
        elif code == 0x43:
            if self.disc is None: return self.refuse(2, 0x3a)
            if self.no_toc: return self.refuse(5, 0x20)
            if isinstance(self.disc, AudioDisc):
                data = self.disc.toc()
            else:                           # A data disc: one data track.
                data = (struct.pack(">HBB", 18, 1, 1) + bytes([0, 0x14, 1, 0]) + struct.pack(">I", 0)
                        + bytes([0, 0x14, 0xaa, 0]) + struct.pack(">I", len(self.disc.sectors)))
            room = struct.unpack(">H", packet[7:9])[0]
            self.give(data[:room].ljust(-(-len(data[:room]) // 4) * 4, b"\0"))
            self.registers[4], self.registers[5] = len(data[:room]) & 0xff, len(data[:room]) >> 8
            if self.silent_count: self.registers[4] = self.registers[5] = 0
        elif code == 0x1b:
            if self.no_tray: return self.refuse(5, 0x24)
            self.trays.append(packet[4] & 3)
            self.status, self.error, self.outgoing = 0x40, 0, b""
        elif code == 0xbb:
            if self.no_speed: return self.refuse(5, 0x20)                  # Invalid command.
            self.speeds.append(bytes(packet))
            self.fast = True
            self.status, self.error, self.outgoing = 0x40, 0, b""
        elif code == 0xbe:
            if self.disc is None: return self.refuse(2, 0x3a)
            sector, count = struct.unpack(">I", packet[2:6])[0], int.from_bytes(packet[6:9], "big")
            if not isinstance(self.disc, AudioDisc):     # V1.82.0: whole sectors of a data disc.
                if packet[9] != 0xf8 or self.raw_refused or not count: return self.refuse(5, 0x64 if packet[9] != 0xf8 else 0x24)
                if self.attention:                                      # V1.82.4: the disc changed meanwhile.
                    self.attention = False
                    return self.refuse(6, 0x28)
                raws = [self.disc.raw(sector + i) for i in range(count)]
                if any(r is None for r in raws): return self.refuse(5, 0x21)
                self.give(b"".join(raws))
                if self.sector_ms: self.free_at = max(self.free_at, self.sim.time + count * self.pace())
                if self.raw_block:
                    self.blocks = self.raw_block
                    self.offer()
                return
            if not count or packet[9] != 0x10: return self.refuse(5, 0x21)
            if count > 1 and self.attention:                            # M105: a run meets a changed disc.
                self.attention = False
                return self.refuse(6, 0x28)
            if count > self.audio_most: return self.refuse(5, 0x24)
            if self.audio_bad & set(range(sector, sector + count)): return self.refuse(3, 0x11)
            sounds = [self.disc.audio(sector + i) for i in range(count)]
            if any(sound is None for sound in sounds): return self.refuse(5, 0x21)
            self.give(b"".join(sounds))
            if count > 1 and self.audio_block:
                self.blocks = self.audio_block
                self.offer()
        else:
            self.refuse(5, 0x20)

    def quiz(self, packet):
        """V1.82.3: a question that changes nothing."""
        code = packet[0]
        if self.quiz_refused: return self.refuse(*self.quiz_refused)
        room = (packet[8] << 8 | packet[9]) if code == 0xbd else (packet[7] << 8 | packet[8])
        cd = self.disc is not None
        if code == 0x00:
            if not cd: return self.refuse(2, 0x3a)
            self.status, self.error, self.outgoing = 0x40, 0, b""
            return
        if code == 0x4a:
            data = bytes([0, 6, 0x04, 0x54, 0x00, 2 if cd or self.sees_black else 0, 0, 0])
        elif code == 0x46:
            profile = 0x0008 if cd else 0
            profiles = struct.pack(">HBBHBBHBB", 0x0000, 0x03, 8, 0x0010, 0, 0, 0x0008, 1 if cd else 0, 0)
            data = struct.pack(">IHH", 4 + len(profiles), 0, profile) + profiles
        elif code == 0x5a:
            page = bytes([0x2a, 0x12, 0x3b, 0x00, 0x71, 0x63, 0x29, 0x03, 0x1b, 0x90, 0x01, 0x00, 0x00, 0x00, 0x0b,
                          0x10, 0, 0, 0, 0])
            data = struct.pack(">HBBHH", 6 + len(page), 0, 0, 0, 0) + page
        elif code == 0x51:
            if not cd: return self.refuse(2, 0x3a)
            kind = 0x00 if isinstance(self.disc, AudioDisc) else 0x20
            data = bytes([0, 32, 0x0e, 1, 1, 1, 1, 0x20, kind]) + bytes(25)
        elif code == 0xbd:
            data = bytes([0, 0x00, 0, 0, 0, 0, 0, 0])
        else:                               # READ TOC, format 2: A0, A1, A2, then the tracks.
            if not cd: return self.refuse(2, 0x3a)
            kind = 0x00 if isinstance(self.disc, AudioDisc) else 0x20
            tracks = len(self.disc.kinds) if isinstance(self.disc, AudioDisc) else 1
            entries = bytes([1, 0x14, 0, 0xa0, 0, 0, 0, 0, 1, kind, 0])
            entries += bytes([1, 0x14, 0, 0xa1, 0, 0, 0, 0, tracks, 0, 0])
            entries += bytes([1, 0x14, 0, 0xa2, 0, 0, 0, 0, 10, 0, 0])
            for number in range(1, tracks + 1):
                entries += bytes([1, 0x14, 0, number, 0, 0, 0, 0, 0, 2, 0])
            data = struct.pack(">HBB", len(entries) + 2, 1, 1) + entries
        data = data[:room]
        self.give(data.ljust(-(-len(data) // 4) * 4, b"\0"))
        self.registers[4], self.registers[5] = len(data) & 0xff, len(data) >> 8

    def pace(self):
        return self.fast_sector_ms if self.fast else self.sector_ms

    def read32(self):
        if self.busy() or not self.outgoing or self.sim.time < self.drq_at: return 0xffffffff
        word, self.outgoing = self.outgoing[:4].ljust(4, b"\0"), self.outgoing[4:]
        self.given += 4
        if self.blocks and self.outgoing and self.given % self.blocks == 0: self.offer()
        if self.reading and self.outgoing:
            if self.fail_after is not None and self.given >= self.fail_after * SECTOR:
                self.outgoing, self.sense = b"", (3, 0x11, 0)       # Unrecovered read error.
                self.status, self.error = 0x41, 0x34
                if self.pause_every: self.free_at = self.sim.time + 2  # Busy a moment, then failed.
                return struct.unpack("<I", word)[0]
            if self.pause_every and self.given % (self.pause_every * SECTOR) == 0:
                self.free_at, self.drq_at = self.sim.time + 2, self.sim.time + 4
            if self.sector_ms and self.given % SECTOR == 0:
                self.free_at = max(self.free_at, self.sim.time + self.pace())
        if not self.outgoing: self.status = 0x40
        return struct.unpack("<I", word)[0]
