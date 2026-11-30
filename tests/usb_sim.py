"""Simulated USB controllers and devices for the PC tests.

Written from the OHCI 1.0a / EHCI 1.0 / USB 2.0 specifications, not from the
Xbox 360: it checks the driver's logic and byte formats, not the hardware.
The controllers reach the kernel's DMA pool through its fake bus address.
"""
import ctypes
import struct

OHCI = (0xea002000, 0xea004000)
EHCI = (0xea003000, 0xea005000)
PCI = (0xd0120000, 0xd0128000)           # Configuration space of the OHCI functions.
CHANGES = 0x1f0000
POOL_BUS, POOL_BYTES, BLOCK = 0x00180000, 8192, 4096


def device_descriptor(vendor, product, device_class=0, packet0=8):
    return struct.pack("<BBHBBBBHHHBBBB", 18, 1, 0x0200, device_class, 0, 0, packet0,
                       vendor, product, 0x0100, 1, 2, 3, 1)


def configuration(*parts, value=1):
    body = b"".join(parts)
    return struct.pack("<BBHBBBBB", 9, 2, 9 + len(body), 1, value, 0, 0xa0, 250) + body


def interface(number, cls, sub, proto, endpoints):
    return struct.pack("<BBBBBBBBB", 9, 4, number, 0, endpoints, cls, sub, proto, 0)


def endpoint(address, attributes, packet, interval=4):
    return struct.pack("<BBBBHB", 7, 5, address, attributes, packet, interval)


class Device:
    """A full-speed device answering the standard requests the driver uses."""

    def __init__(self, vendor, product, config, device_class=0, packet0=8):
        self.descriptor = device_descriptor(vendor, product, device_class, packet0)
        self.config = config
        self.address = self.configured = 0
        self.pending_address = None
        self.response = b""
        self.reports = []            # Queued interrupt IN packets.
        self.dead = False            # Never answers: "device not responding".
        self.stall_config = False
        self.mute_data = False       # NAKs the data stage forever.
        self.requests = []
        self.sent = []               # (endpoint number, bytes) of OUT packets.

    def reset(self):
        self.address = self.configured = 0
        self.pending_address = None

    def setup(self, packet):
        kind, request, value, index, length = struct.unpack("<BBHHH", packet)
        self.requests.append((kind, request, value, length))
        if kind == 0x80 and request == 6 and value == 0x0100:
            self.response = self.descriptor[:length]
        elif kind == 0x80 and request == 6 and value == 0x0200:
            if self.stall_config: return False
            self.response = self.config[:length]
        elif kind == 0x00 and request == 5:
            self.pending_address = value
        elif kind == 0x00 and request == 9:
            self.configured = value
        else:
            return False             # Stall anything unexpected.
        return True

    def data_in(self, number, length):
        if number == 0:
            if length == 0:          # Status stage of a request without IN data.
                if self.pending_address is not None:
                    self.address, self.pending_address = self.pending_address, None
                return b""
            if self.mute_data: return None
            chunk, self.response = self.response[:length], self.response[length:]
            return chunk
        if not self.configured or not self.reports: return None   # NAK.
        return self.reports.pop(0)[:length]

    def data_out(self, number, data):
        if number: self.sent.append((number, bytes(data)))
        return True


def wired_pad():
    return Device(0x045e, 0x028e, configuration(
        interface(0, 0xff, 0x5d, 0x01, 2), bytes([17, 0x21]) + bytes(15),
        endpoint(0x81, 3, 32), endpoint(0x01, 3, 32, 8),
        interface(1, 0xff, 0x5d, 0x03, 2), endpoint(0x82, 3, 32, 2), endpoint(0x02, 3, 32, 4)),
        device_class=0xff)


def wireless_receiver():
    parts = []
    for slot in range(4):
        parts += [interface(slot * 2, 0xff, 0x5d, 0x81, 2), bytes([20, 0x22]) + bytes(18),
                  endpoint(0x81 + slot * 2, 3, 32, 1), endpoint(0x01 + slot * 2, 3, 32, 8),
                  interface(slot * 2 + 1, 0xff, 0x5d, 0x82, 2),
                  endpoint(0x82 + slot * 2, 3, 32, 2), endpoint(0x02 + slot * 2, 3, 32, 4)]
    return Device(0x045e, 0x0291, configuration(*parts), device_class=0xff)


def plain_device():
    """A device the kernel identifies but has no driver for."""
    return Device(0x0781, 0x5567, configuration(
        interface(0, 0xff, 0x00, 0x00, 2), endpoint(0x81, 2, 64, 0), endpoint(0x02, 2, 64, 0)),
        packet0=64)


class WifiModule(Device):
    """The Slim's internal Wi-Fi module. Its descriptors are the bytes read
    from the user's console on 2026-11-29 (docs/VALIDATION.md, M15). On the
    command pipe (endpoint 1), the boot program's answer, the start
    acknowledgement, the "started" event and the answer to FUNC_INIT are the
    bytes observed there with M16 and M17; the rest (other modes, refusals,
    the blocked pipe) follows the published Linux patch or is made up:
      "firmware"  answers a command with a command response; a message
                  without its type word, or "MRVL", blocks it for good
                  (mode "wedged"), as the patch warns;
      "rom"       boot program: answers 8 bytes, first word 1; the 16-byte
                  "MRVL" message makes it acknowledge with 8 bytes, report
                  event 7 and become "firmware";
      "silent"    accepts the message and never answers;
      "odd"       answers with something neither case explains."""
    DEVICE = bytes.fromhex("12010002000000405E046507201001020301")
    CONFIG = bytes.fromhex("09023C0001010480FA" "0904000006FFFFFF05"
                           "07050102400000" "07058102400000" "07050202400000"
                           "07058202400000" "07050302400000" "07058302400000")

    def __init__(self, mode="firmware"):
        super().__init__(0x045e, 0x0765, self.CONFIG, packet0=64)
        self.descriptor = self.DEVICE
        self.mode = mode
        self.pending = []            # Messages waiting on endpoint 1 IN.
        self.stall_out = False       # Refuses the next message.
        self.stall_in = False
        self.start_ack = bytes.fromhex("B2ADA9B301010000")      # As observed (M17).
        self.starts = True           # False: acknowledges "MRVL" but never reports event 7.
        self.before_event = []       # Messages emitted between the acknowledgement and event 7.
        self.answers_init = True     # False: the firmware ignores FUNC_INIT.
        self.init_result = 0
        # Messages travel as 64-byte packets, the last one not full.
        self.received = []           # Whole messages received on endpoint 1.
        self.incoming = b""          # Packets of a message still arriving.
        self.outgoing = None         # Packets left of the message being read.
        self.zero_packet = False     # Ends a message that fills its last packet with an empty one.
        # Firmware commands beyond FUNC_INIT. NOT observed: they follow the
        # Linux driver's structures (fw.h), with made-up contents.
        self.networks = []           # Dicts: bssid, name, channel, signal, security, ...
        self.scans = []              # One dict per scan command received.
        self.scan_result = 0
        self.filter = None           # Value of the last MAC_CONTROL.
        self.release = (18 << 24) | (14 << 16) | (76 << 8) | 36
        self.capabilities = 0x00000303
        self.mute = set()            # Commands the firmware never answers.
        self.before_answer = []      # Events emitted before each command answer.
        self.damage = None           # Function altering a scan answer before it leaves.
        # Association and the data pipe (endpoint 2). NOT observed either.
        self.joins = []              # One dict per association command received.
        self.join_status = 0         # Status the access point answers with.
        self.join_events = [0x2b]    # Events emitted after a successful association.
        self.sends_first_message = True
        self.left = []               # (address, reason) of each deauthentication.
        self.frames = []             # Whole frames received on endpoint 2.
        self.data_pending = []       # Frames waiting on endpoint 2 IN.
        self.data_incoming, self.data_outgoing = b"", None
        self.receive_offset = 20     # Where the frame starts after the firmware's receive header.
        self.pending_after = []
        # A WPA2 access point behind the firmware (tests/wpa_ap.py), when
        # given a passphrase and a key-wrap function.
        self.passphrase, self.wrap, self.ap, self.offer = None, None, None, b""
        self.repeats_first = 2       # Times message 1 is sent again after a wrong proof.
        self.keys = []               # (action, kind, size, cipher, info, key, body size) of each key received.
        self.key_results = {}        # Result per key info (6 ours, 5 the group's).
        self.frames_after_keys = 3   # Network frames delivered once both keys are in.
        # The home network behind the access point: a DHCP server, and a
        # host that looks for us and pings us once we have an address.
        self.dhcp = None             # Dict: address, server, mask, router, lease (bytes / int).
        self.dhcp_seen = []          # Kinds of the DHCP messages received, with their requested address.
        self.dhcp_answers = True
        self.pings = 0               # Echo requests sent after the lease.
        self.arp_replies, self.ping_replies = [], []

    MAC = bytes([0x00, 0x1d, 0xd8, 0x5a, 0x6b, 0x7c])   # Made up. Must never surface anywhere.

    def reset(self):
        super().reset()
        self.pending, self.incoming, self.outgoing = [], b"", None
        self.data_pending, self.data_incoming, self.data_outgoing = [], b"", None

    def answer(self, command, sequence, result=0, body=b""):
        return struct.pack("<IHHHH", 0xf00dface, command | 0x8000, 8 + len(body), sequence, result) + body

    def beacon(self, net):
        security = net.get("security", "open")
        capability = 0x0001 | (0x0010 if security != "open" else 0)
        elements = b""
        if "name" in net:
            elements += bytes([0, len(net["name"])]) + net["name"]
        elements += bytes([1, 4, 0x82, 0x84, 0x8b, 0x96])
        if net.get("channel"):
            elements += bytes([3, 1, net["channel"]])
        if security == "wpa":
            elements += bytes([221, 22, 0x00, 0x50, 0xf2, 0x01, 1, 0]) + bytes(16)
        if security == "wpa2":
            elements += bytes([48, 20, 1, 0]) + net.get("group", bytes.fromhex("000fac04")) \
                + bytes.fromhex("0100") + net.get("pairwise", bytes.fromhex("000fac04")) \
                + bytes.fromhex("0100") + net.get("akm", bytes.fromhex("000fac02")) + bytes(2)
        elements += bytes([221, 7, 0x00, 0x50, 0xf2, 0x02, 0, 1, 0])        # WMM: same vendor, not WPA.
        elements += net.get("extra", b"")
        return net["bssid"] + bytes([net["signal"]]) + struct.pack("<QHH", 12345, 100, capability) + elements

    def scan(self, sequence, body):
        entry = {"mode": body[0], "bssid": body[1:7], "tlvs": [], "channels": []}
        at = 7
        while at + 4 <= len(body):
            kind, size = struct.unpack("<HH", body[at:at + 4])
            value = body[at + 4:at + 4 + size]
            entry["tlvs"].append((kind, value))
            if kind == 0x0101:
                entry["channels"] = [struct.unpack("<BBBHH", value[i:i + 7]) for i in range(0, len(value), 7)]
            at += 4 + size
        self.scans.append(entry)
        wanted = [c[1] for c in entry["channels"]]
        found = [net for net in self.networks if net.get("on", net.get("channel")) in wanted]
        described = b"".join(struct.pack("<H", len(b)) + b for b in map(self.beacon, found))
        body = struct.pack("<HB", len(described), len(found)) + described
        body += struct.pack("<HH", 0x0113, 8 * len(found)) + bytes(8 * len(found))  # Time stamps.
        message = self.answer(0x0006, sequence, self.scan_result, body)
        return self.damage(message) if self.damage else message

    def delivered(self, source, payload, ethertype=0x888e, destination=None):
        """A frame as the firmware delivers it: its receive header, then the
        802.3 form with an LLC/SNAP header."""
        body = (destination or self.MAC) + source + struct.pack(">H", 8 + len(payload)) \
            + bytes.fromhex("aaaa03000000") + struct.pack(">H", ethertype) + payload
        header = struct.pack("<BBHHHHBBbbB", 0, 0, len(body), self.receive_offset, 0, 7, 0, 2, 30, -90, 0)
        return header + bytes(self.receive_offset - len(header)) + body

    def first_key_message(self, bssid):
        """Message 1 of the WPA2 handshake as an access point sends it."""
        key = struct.pack(">BBHBHHQ", 2, 3, 95, 2, 0x008a, 16, 1) + bytes(range(32)) + bytes(16 + 8 + 8 + 16) \
            + struct.pack(">H", 0)
        return self.delivered(bssid, key)

    HOST_MAC, HOST_IP = bytes.fromhex("0e0102030405"), bytes([192, 168, 1, 20])

    @staticmethod
    def checksum(data):
        if len(data) % 2: data += b"\0"
        total = sum(struct.unpack(">%dH" % (len(data) // 2), data))
        while total >> 16: total = (total & 0xffff) + (total >> 16)
        return ~total & 0xffff

    def ipv4(self, protocol, source, destination, body):
        header = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(body), 1, 0x4000, 64, protocol, 0, source, destination)
        return header[:10] + struct.pack(">H", self.checksum(header)) + header[12:] + body

    def network_frame(self, f):
        """What the home network makes of an ordinary frame from the station."""
        kind = f[12:14]
        if kind == b"\x08\x06":
            self.arp_replies.append(f)
        elif kind == b"\x08\x00" and f[23] == 1 and f[34] == 0:
            self.ping_replies.append(f)
        elif kind == b"\x08\x00" and f[23] == 17 and f[36:38] == b"\x00\x43":
            bootp = f[42:]
            options, wanted, message = bootp[240:], None, 0
            while options and options[0] != 255:
                if options[0] == 53: message = options[2]
                if options[0] == 50: wanted = options[2:6]
                options = options[2 + options[1]:]
            self.dhcp_seen.append((message, wanted, len(f), f[:6], bootp[10:12]))
            if not self.dhcp or not self.dhcp_answers: return
            answer = {1: 2, 3: self.dhcp.get("verdict", 5)}.get(message)
            if not answer: return
            reply = struct.pack(">BBBB4sHH4s4s4s4s", 2, 1, 6, 0, bootp[4:8], 0, 0x8000, bytes(4), self.dhcp["address"],
                                self.dhcp["server"], bytes(4)) + bootp[28:44] + bytes(192) + bytes.fromhex("63825363")
            reply += bytes([53, 1, answer, 54, 4]) + self.dhcp["server"] + bytes([51, 4]) \
                + struct.pack(">I", self.dhcp["lease"]) + bytes([1, 4]) + self.dhcp["mask"] + bytes([3, 4]) \
                + self.dhcp["router"] + b"\xff"
            udp = struct.pack(">HHHH", 67, 68, 8 + len(reply), 0) + reply
            packet = self.ipv4(17, self.dhcp["server"], b"\xff" * 4, udp)
            self.data_pending.append(self.delivered(self.ap.address if self.ap else bytes(6), packet, 0x0800,
                                                    b"\xff" * 6))
            if answer == 5:                                  # We now have an address: a host looks for us.
                who = struct.pack(">HHBBH6s4s6s4s", 1, 0x0800, 6, 4, 1, self.HOST_MAC, self.HOST_IP, bytes(6),
                                  self.dhcp["address"])
                self.data_pending.append(self.delivered(self.HOST_MAC, who, 0x0806, b"\xff" * 6))
                for index in range(self.pings):
                    echo = struct.pack(">BBHHH", 8, 0, 0, 7, index) + bytes(range(index, index + 32))
                    echo = echo[:2] + struct.pack(">H", self.checksum(echo)) + echo[4:]
                    self.data_pending.append(self.delivered(
                        self.HOST_MAC, self.ipv4(1, self.HOST_IP, self.dhcp["address"], echo), 0x0800))

    def station_frame(self, frame):
        """A frame the station sent: its transmit header says where it starts."""
        if len(frame) < 6: return
        length, offset = struct.unpack("<HH", frame[2:6])
        f = frame[offset:offset + length]
        if len(f) >= 42 and f[12:14] != b"\x88\x8e":
            self.network_frame(f)
            return
        if not self.ap or f[12:14] != b"\x88\x8e" or len(f) < 14 + 99: return
        eapol = f[14:]
        if struct.unpack(">H", eapol[5:7])[0] & 0x0200:              # Message 4.
            self.ap.take_fourth(eapol)
            return
        third = self.ap.take_second(eapol, self.offer)
        if third:
            self.data_pending.append(self.delivered(self.ap.address, third))
        elif self.repeats_first:
            self.repeats_first -= 1
            self.data_pending.append(self.delivered(self.ap.address, self.ap.first()))

    def join(self, sequence, body):
        entry = {"bssid": body[:6], "capability": struct.unpack("<H", body[6:8])[0],
                 "listen": struct.unpack("<H", body[8:10])[0], "beacon": struct.unpack("<H", body[10:12])[0],
                 "dtim": body[12], "tlvs": []}
        at = 13
        while at + 4 <= len(body):
            kind, size = struct.unpack("<HH", body[at:at + 4])
            entry["tlvs"].append((kind, body[at + 4:at + 4 + size]))
            at += 4 + size
        entry["complete"] = at == len(body)
        self.joins.append(entry)
        answer = struct.pack("<HHH", entry["capability"], self.join_status, 0xc000 | 5) + bytes([1, 4, 0x82, 0x84, 0x8b, 0x96])
        if self.join_status == 0:
            for event in self.join_events:
                self.pending_after.append(struct.pack("<II", 0xbeefface, event))
            if self.sends_first_message and self.passphrase is not None and self.wrap:
                from wpa_ap import AccessPoint
                tlvs = dict(entry["tlvs"])
                self.ap = AccessPoint(self.passphrase, tlvs[0], entry["bssid"], self.MAC, self.wrap)
                self.offer = bytes([48, len(tlvs[48])]) + tlvs[48]
                self.repeats_first = 2
                self.data_pending.append(self.delivered(entry["bssid"], self.ap.first()))
            elif self.sends_first_message:
                self.data_pending.append(self.first_key_message(entry["bssid"]))
        return self.answer(0x0012, sequence, 0, answer)

    def message(self, data):
        if self.mode == "rom":
            if data == b"MRVL\x01" + bytes(11):
                self.pending.append(self.start_ack)
                self.pending += self.before_event
                if self.starts:
                    self.pending.append(struct.pack("<III", 0xbeefface, 7, 0))  # 12 bytes, as observed.
                    self.mode = "firmware"
            else:
                self.pending.append(struct.pack("<II", 1, 0))
        elif self.mode == "odd":
            self.pending.append(struct.pack("<II", 2, 0))
        elif self.mode == "firmware":
            if len(data) < 12 or data[:4] != bytes.fromhex("CEFA0DF0"):
                self.mode, self.pending, self.outgoing = "wedged", [], None
                return
            command, size, sequence, result = struct.unpack("<HHHH", data[4:12])
            body = data[12:]
            if command in self.mute or size != len(data) - 4: return
            if command == 0x00a9:
                if self.answers_init: self.pending.append(self.answer(command, sequence, self.init_result))
                return
            self.pending += self.before_answer
            if command == 0x0003:
                self.pending.append(self.answer(command, sequence, 0, struct.pack(
                    "<HHHH6sHHIIIIIIBHHIIII", 2, 1, 0, 32, self.MAC, 0x0010, 1, self.release, 0, 0, 0,
                    self.capabilities, 0, 0, 0, 0, 0, 0, 0, 0)))
            elif command == 0x0028:
                self.filter = struct.unpack("<I", body[:4])[0]
                self.pending.append(self.answer(command, sequence, 0, body[:4]))
            elif command == 0x0006:
                self.pending.append(self.scan(sequence, body))
            elif command == 0x0012:
                self.pending.append(self.join(sequence, body))
            elif command == 0x005e:
                action, kind, size, cipher, info, key_bytes = struct.unpack("<HHHHHH", body[:12])
                self.keys.append((action, kind, size, cipher, info, body[12:12 + key_bytes], len(body)))
                result = self.key_results.get(info, 0)
                self.pending.append(self.answer(command, sequence, result, body[:12]))
                if info == 5 and not result:
                    for index in range(self.frames_after_keys):
                        self.data_pending.append(self.delivered(bytes(6), bytes(40 + index), 0x0800, b"\xff" * 6))
            elif command == 0x0024:
                self.left.append((body[:6], struct.unpack("<H", body[6:8])[0]))
                self.pending.append(self.answer(command, sequence, 0, body[:8]))
            else:
                self.pending.append(self.answer(command, sequence, 2))

    def data_out(self, number, data):
        if number and self.stall_out:
            self.stall_out = False
            return "STALL"
        super().data_out(number, data)
        if number == 2:
            self.data_incoming += bytes(data)
            if len(data) < 64:
                whole, self.data_incoming = self.data_incoming, b""
                self.frames.append(whole)
                self.station_frame(whole)
            return True
        if number != 1: return True
        self.incoming += bytes(data)
        if len(data) == 64: return True              # A full packet: the message goes on.
        data, self.incoming = self.incoming, b""
        self.received.append(data)
        self.pending_after = []
        self.message(data)
        self.pending += self.pending_after            # Events that follow the answer.
        return True

    def data_in(self, number, length):
        if number == 0:
            return super().data_in(number, length)
        if not self.configured or number not in (1, 2): return None
        if number == 2:
            if self.data_outgoing is None:
                if not self.data_pending: return None
                message = self.data_pending.pop(0)
                self.data_outgoing = [message[i:i + 64] for i in range(0, len(message), 64)] or [b""]
            packet = self.data_outgoing.pop(0)
            if not self.data_outgoing: self.data_outgoing = None
            return packet[:length]
        if self.stall_in:
            self.stall_in = False
            return "STALL"
        if self.outgoing is None:
            if not self.pending: return None
            message = self.pending.pop(0)
            self.outgoing = [message[i:i + 64] for i in range(0, len(message), 64)] or [b""]
            if message and len(message) % 64 == 0 and self.zero_packet: self.outgoing.append(b"")
        packet = self.outgoing.pop(0)
        if not self.outgoing: self.outgoing = None
        return packet[:length]


def wifi_module(mode="firmware"):
    return WifiModule(mode)


class UsbKey(Device):
    """Bulk-only mass storage serving a tests/fat_image.FatImage.
    Every command is recorded in `opcodes` and every block written in
    `written`, so a test can check exactly what reached the key."""

    def __init__(self, image, not_ready=1):
        super().__init__(0x0951, 0x1666, configuration(
            interface(0, 0x08, 0x06, 0x50, 2), endpoint(0x81, 2, 64, 0),
            endpoint(0x02, 2, 64, 0)), packet0=64)
        self.image, self.not_ready = image, not_ready
        self.opcodes, self.pending = [], []
        self.stalled = False
        self.bad_reads = 0           # Next READ commands refused, then accepted.
        self.silent = False          # Accepts commands but never answers.
        self.written = []            # (block number, 512 bytes) in order.
        self.incoming = None         # Block number awaiting its data.
        self.protected = False       # Write-protected: writes are refused.
        self.corrupting = False      # Stores something else than what it was sent.
        self.no_sync = False         # Refuses SYNCHRONIZE CACHE, as many keys do.

    def setup(self, packet):
        kind, request, value, index, length = struct.unpack("<BBHHH", packet)
        if kind == 0x02 and request == 1:            # CLEAR_FEATURE(ENDPOINT_HALT)
            self.requests.append((kind, request, index, length))
            self.stalled = False
            return True
        return super().setup(packet)

    def data_out(self, number, data):
        if number == 0: return True                  # Status stage of a control request.
        if self.incoming is not None:                # Data phase of a write.
            block, tag = self.incoming
            self.incoming = None
            assert len(data) == 512, "a write must carry one whole block"
            status = 1 if self.protected else 0
            if not status:
                stored = bytes(b ^ 0x55 for b in data) if self.corrupting else bytes(data)
                self.image.sectors[block] = stored
                self.written.append((block, bytes(data)))
            self.pending = [struct.pack("<IIIB", 0x53425355, tag, 0, status)]
            return True
        signature, tag, length, flags, lun, size = struct.unpack("<IIIBBB", data[:15])
        assert signature == 0x43425355 and len(data) == 31, "malformed command block"
        command = data[15:15 + size]
        self.opcodes.append(command[0])
        payload, status = b"", 0
        if command[0] == 0x12:
            payload = bytes([0, 0x80, 4, 2, 31, 0, 0, 0]) + b"XENONSIMCLE DE TEST     0001"
        elif command[0] == 0x00:
            if self.not_ready:
                self.not_ready -= 1
                status = 1
        elif command[0] == 0x03:
            payload = bytes([0x70, 0, 6, 0, 0, 0, 0, 10]) + bytes(10)
        elif command[0] == 0x25:
            payload = struct.pack(">II", self.image.blocks - 1, 512)
        elif command[0] == 0x28:
            lba, count = struct.unpack(">IxH", command[2:9])
            if self.bad_reads or lba + count > self.image.blocks:
                self.bad_reads = max(0, self.bad_reads - 1)
                status = 1
            else:
                payload = b"".join(self.image.read(lba + i) for i in range(count))
        elif command[0] == 0x2a and not flags & 0x80:
            lba, count = struct.unpack(">IxH", command[2:9])
            assert count == 1 and length == 512, "only single-block writes are expected"
            if lba >= self.image.blocks:
                status = 1
            else:
                self.incoming = (lba, tag)           # The data follows on the OUT endpoint.
                self.pending = []
                return True
        elif command[0] == 0x35:
            status = 1 if self.no_sync else 0
        else:
            status = 1                               # Anything else is refused.
        payload = payload[:length]
        self.pending = []
        if length and status:
            self.stalled = True                      # No data: the IN endpoint stalls.
        elif length:
            self.pending.append(payload)
        self.pending.append(struct.pack("<IIIB", 0x53425355, tag, length - len(payload), status))
        return True

    def data_in(self, number, length):
        if number == 0:
            return super().data_in(number, length)
        if self.silent: return None
        if self.stalled: return "STALL"
        if not self.pending: return None
        return self.pending.pop(0)[:length]


class Ohci:
    def __init__(self, sim, ports=4, revision=0x110):
        self.sim, self.revision, self.ports = sim, revision, ports
        self.control, self.hcca, self.fminterval = 0, 0, 0xa7782edf
        self.control_head = self.bulk_head = 0
        self.reset_reads, self.reset_stuck, self.frozen = 0, False, False
        self.frame, self.running, self.reset_at, self.global_power = 0, False, None, False
        self.port = [0] * ports
        self.device = [None] * ports
        self.bad_dma = []            # Addresses outside the kernel's pool.
        self.bus_master = True       # PCI command bit: may the controller use memory?
        self.done_head = 0

    # ---- registers
    def read(self, off):
        if off == 0x00: return self.revision
        if off == 0x04: return self.control
        if off == 0x08:
            if self.reset_stuck: return 1
            if self.reset_reads:
                self.reset_reads -= 1
                return 1
            return 0
        if off == 0x18: return self.hcca
        if off == 0x20: return self.control_head
        if off == 0x28: return self.bulk_head
        if off == 0x30: return self.done_head
        if off == 0x34: return self.fminterval
        if off == 0x3c: return self.frame & 0xffff
        if off == 0x48: return self.ports | 0x00001200
        if 0x54 <= off < 0x54 + 4 * self.ports: return self.port[(off - 0x54) // 4]
        return 0

    def write(self, off, value):
        if off == 0x08 and value & 1:
            self.control, self.running = 0xc0, False        # Reset: suspend state.
            self.reset_reads, self.reset_at = 3, self.sim.time
            self.fminterval = 0x2edf
        elif off == 0x04:
            self.control = value
            self.running = value & 0xc0 == 0x80
        elif off == 0x18: self.hcca = value
        elif off == 0x20: self.control_head = value
        elif off == 0x28: self.bulk_head = value
        elif off == 0x34: self.fminterval = value
        elif off == 0x50 and value & 0x10000: self.global_power = True
        elif 0x54 <= off < 0x54 + 4 * self.ports:
            index = (off - 0x54) // 4
            self.port[index] &= ~(value & CHANGES)           # Write 1 to clear.
            if value & 0x100: self.port[index] |= 0x100
            if value & 0x10 and self.port[index] & 1:        # Port reset.
                self.port[index] |= 0x100002                 # Enabled, reset done.
                self.device[index].reset()

    def plug(self, index, device=None, low_speed=False):
        self.device[index] = device or plain_device()
        self.port[index] = (self.port[index] & 0x100) | 0x10001 | (0x200 if low_speed else 0)

    def unplug(self, index):
        self.device[index] = None
        self.port[index] = (self.port[index] & 0x100) | 0x10000

    # ---- one frame of list processing
    def tick(self):
        if not self.running: return
        if not self.frozen: self.frame += 1
        if not self.bus_master: return                      # No access to memory at all.
        if self.hcca: self.sim.put(self.hcca + 0x80, struct.pack("<H", self.frame & 0xffff))
        if self.control & 0x04 and self.hcca:
            self.walk(self.sim.get32(self.hcca + 4 * (self.frame % 32)), 1)
        if self.control & 0x10:
            self.walk(self.control_head, 8)
        if self.control & 0x20:
            self.walk(self.bulk_head, 4)

    def target(self, address):
        for index, device in enumerate(self.device):
            if device and self.port[index] & 2 and device.address == address and not device.dead:
                return device
        return None

    def walk(self, ed, limit):
        seen = 0
        while ed and seen < 16:
            seen += 1
            if not self.sim.inside(ed, 16):
                self.bad_dma.append(ed)
                return
            flags, tail, head, following = self.sim.get32s(ed, 4)
            if not flags & 0x4000:
                for _ in range(limit):
                    if head & 1 or head & ~15 == tail & ~15: break
                    head = self.transfer(ed, flags, head)
                    if head is None: break
            ed = following

    def transfer(self, ed, ed_flags, head):
        td = head & ~15
        if not self.sim.inside(td, 16):
            self.bad_dma.append(td)
            return None
        flags, current, following, last = self.sim.get32s(td, 4)
        length = last - current + 1 if current else 0
        if current and not self.sim.inside(current, length):
            self.bad_dma.append(current)
            return None
        direction = (ed_flags >> 11) & 3
        if direction not in (1, 2): direction = (flags >> 19) & 3
        number = (ed_flags >> 7) & 15
        device = self.target(ed_flags & 0x7f)
        code = 0
        if device is None:
            code = 5
        elif direction == 0:
            if not device.setup(self.sim.get(current, 8)): code = 4
            current = 0
        elif direction == 2:
            data = device.data_in(number, length)
            if data is None: return None                     # NAK: try next frame.
            if isinstance(data, str):                        # "STALL"
                data, code = b"", 4
            self.sim.put(current, data)
            if code:
                pass
            elif len(data) < length:
                current += len(data)
                if not flags & 0x40000: code = 9
            else:
                current = 0
        else:
            if device.data_out(number, self.sim.get(current, length)) == "STALL": code = 4
            current = 0
        self.sim.put32(td, (flags & 0x0fffffff) | (code << 28))
        self.sim.put32(td + 4, current)
        self.done_head = td
        head = (following & ~15) | ((head ^ 2) & 2) | (1 if code else 0)
        self.sim.put32(ed + 8, head)
        return head


class Ehci:
    def __init__(self, ports=4, caps=0x01000020):
        self.caps, self.ports = caps, ports
        self.cmd, self.sts, self.configured = 0, 0x1000, 1
        self.reset_reads, self.reset_stuck = 0, False
        self.portsc = [0x1000] * ports

    def read(self, off):
        if off == 0x00: return self.caps
        if off == 0x04: return self.ports
        if off == 0x20:
            if self.reset_stuck: return self.cmd | 2
            if self.reset_reads:
                self.reset_reads -= 1
                return self.cmd | 2
            return self.cmd & ~2
        if off == 0x24: return self.sts
        if off == 0x60: return self.configured
        if 0x64 <= off < 0x64 + 4 * self.ports: return self.portsc[(off - 0x64) // 4]
        return 0

    def write(self, off, value):
        if off == 0x20:
            self.cmd = value
            if value & 2:
                self.reset_reads = 2
                if not self.reset_stuck: self.configured = 0
        elif off == 0x60: self.configured = value & 1


class PciConfig:
    """Command register of one OHCI function; tied to its bus-master switch."""

    def __init__(self, ohci, identity=0x58061414):
        self.ohci, self.identity, self.writes = ohci, identity, []

    def read(self, off):
        if off == 0x00: return self.identity
        if off == 0x04: return 0x02800002 | (4 if self.ohci.bus_master else 0)
        return 0

    def write(self, off, value):
        self.writes.append((off, value))
        if off == 0x04: self.ohci.bus_master = bool(value & 4)


ENET_BUS = 0x00500000                # Fake bus address of the kernel's Ethernet memory.


def swap32(value):
    return struct.unpack("<I", struct.pack(">I", value))[0]


class Smc:
    """Page 0xea001000: message port of the system management controller,
    and the audio controller at offset 0x600 (same page on the console).

    The audio model follows what libxenon's driver assumes: 32 descriptors
    of 2048 bytes, played at 192 bytes per millisecond up to the last valid
    one; register 0x604 reports read descriptor, last valid descriptor and
    bytes left in the current one."""

    def __init__(self):
        self.ready, self.writes = True, []
        self.sensors = None              # Four values of 1/256 degree, or None: no answer.
        self.inbox, self.outgoing = [], []   # Messages waiting for the kernel; words being sent.
        self.reading = None
        self.queries = 0
        self.sound = {}                  # Last value written to each audio register.
        self.sound_writes = []
        self.position = 0                # Byte position of the reader in the ring.
        self.last_valid, self.playing = 31, False
        self.played = bytearray()        # Audio bytes consumed so far.
        self.fetch = None                # Function(offset, length) -> bytes of the ring.
        # Ethernet controller at offset 0x400, as libxenon's driver uses it.
        self.net = {0x460: swap32(0x380e0000 | 0x0022), 0x464: swap32(0x48aabbcc)}   # MAC left by XeLL.
        self.net_writes = []
        self.net_memory = None           # PC address of the kernel's Ethernet memory.
        self.tx_index = self.rx_index = 0
        self.sent = []                   # Frames transmitted by the kernel.
        self.transmitting = True         # False: the controller never takes frames.
        self.phy = {0: 0x1000, 1: 0x782d, 2: 0x0141, 3: 0x0c87}     # Link up.
        self.phy_select = 0x40           # Address bits the transceiver answers to.
        self.phy_writes = []

    def end(self):
        return ((self.last_valid + 1) * 2048) % 65536

    # ---- Ethernet
    def descriptor(self, ring, index):
        at = self.net.get(ring, 0) - ENET_BUS + index * 16
        return at, list(struct.unpack("<4I", ctypes.string_at(self.net_memory + at, 16)))

    def store(self, at, words):
        ctypes.memmove(self.net_memory + at, struct.pack("<4I", *words), 16)

    def transmit(self):
        for _ in range(64):
            at, words = self.descriptor(0x404, self.tx_index)
            if not words[1] & 0x80000000: return
            self.sent.append(ctypes.string_at(self.net_memory + words[2] - ENET_BUS, words[0] & 0xffff))
            words[1] &= 0x7fffffff
            self.store(at, words)
            self.tx_index = 0 if words[3] & 0x80000000 else self.tx_index + 1

    def deliver(self, frame):
        """A frame arrives from the cable. Returns False when the ring is full."""
        at, words = self.descriptor(0x414, self.rx_index)
        if not words[1] & 0x80000000: return False
        ctypes.memmove(self.net_memory + words[2] - ENET_BUS, bytes(frame), len(frame))
        words[0], words[1] = len(frame), words[1] & 0x7fffffff
        self.store(at, words)
        self.rx_index = 0 if words[3] & 0x80000000 else self.rx_index + 1
        return True

    def read(self, off):
        if 0x400 <= off < 0x480: return self.net.get(off, 0)
        if off == 0x84: return 4 if self.ready else 0
        if off == 0x94: return 4 if self.inbox else 0
        if off == 0x90:
            if not self.reading: return 0
            return self.reading.pop(0)
        if off == 0x600: return self.sound.get(0x600, 0)
        if off == 0x604:
            if self.position == self.end():
                return self.last_valid | (self.last_valid << 8)
            return (self.position // 2048) | (self.last_valid << 8) | ((2048 - self.position % 2048) << 16)
        if off == 0x608: return self.sound.get(0x608, 0)
        return 0

    def write(self, off, value):
        if 0x400 <= off < 0x480:
            self.net_writes.append((off, value))
            self.net[off] = value
            if off == 0x428 and value == swap32(0x01805508):     # Controller reset.
                self.net[0x460] = self.net[0x464] = 0
                self.tx_index = self.rx_index = 0
            if off == 0x444 and value & 0x10:                    # Transceiver access.
                register, answers = (value >> 11) & 31, (value & 0x7c0) == self.phy_select
                if value & 0x20:
                    if answers:
                        self.phy_writes.append((register, value >> 16))
                        self.phy[register] = (value >> 16) & 0x7fff if register == 0 else value >> 16
                    self.net[off] = value & ~0x10
                else:
                    self.net[off] = ((self.phy.get(register, 0) if answers else 0xffff) << 16)
            if off == 0x400 and value & 0x10 and self.transmitting:
                self.transmit()
            return
        if off >= 0x600:
            self.sound[off] = value
            self.sound_writes.append((off, value))
            if off == 0x604: self.last_valid = (value >> 8) & 0x1f
            if off == 0x608 and value & 0x01000000: self.playing = True
            return
        if off == 0x94:
            if value == 4 and self.inbox:
                self.reading = list(struct.unpack("<4I", self.inbox[0]))
            elif value == 0 and self.reading is not None:
                self.inbox.pop(0)
                self.reading = None
            return
        if off == 0x80: self.outgoing.append(value)
        if off == 0x84 and value == 0:
            message, self.outgoing = struct.pack("<%dI" % len(self.outgoing), *self.outgoing), []
            if message[:1] == b"\x07":
                self.queries += 1
                if self.sensors is not None:
                    self.inbox.append(b"\x07" + struct.pack("<4H", *self.sensors) + bytes(7))
        self.writes.append((off, value))

    def tick(self):
        """One millisecond of playback."""
        if not self.playing: return
        for _ in range(192 // 4):
            if self.position == self.end(): return
            if self.fetch: self.played += self.fetch(self.position, 4)
            self.position = (self.position + 4) % 65536


SMC = 0xea001000


class Simulator:
    def __init__(self, pool):
        self.pool = pool                 # PC address of the kernel's DMA pool.
        self.time, self.writes, self.reads = 0, [], []
        self.devices = {OHCI[0]: Ohci(self), OHCI[1]: Ohci(self, ports=5),
                        EHCI[0]: Ehci(), EHCI[1]: Ehci(ports=5)}
        self.devices[SMC] = Smc()
        self.drive = None                # dvd_sim.Drive at 0xea001200, when a test adds one.
        self.reads8, self.writes8 = [], []
        for index, base in enumerate(PCI):
            self.devices[base] = PciConfig(self.devices[OHCI[index]])

    # ---- kernel memory seen from the bus
    def inside(self, address, length):
        return POOL_BUS <= address and address + length <= POOL_BUS + POOL_BYTES

    def get(self, address, length):
        return ctypes.string_at(self.pool + address - POOL_BUS, length)

    def put(self, address, data):
        ctypes.memmove(self.pool + address - POOL_BUS, bytes(data), len(data))

    def get32(self, address):
        return struct.unpack("<I", self.get(address, 4))[0]

    def get32s(self, address, count):
        return struct.unpack("<%dI" % count, self.get(address, 4 * count))

    def put32(self, address, value):
        self.put(address, struct.pack("<I", value & 0xffffffff))

    # ---- platform hooks
    def find(self, address):
        return self.devices.get(address & ~0xfff), address & 0xfff

    def is_drive(self, address):
        return 0xea001200 <= address < 0xea001240

    def read8(self, address):
        self.reads8.append(address)
        return self.drive.read8(address & 0x3f) if self.drive and self.is_drive(address) else 0xff

    def write8(self, address, value):
        self.writes8.append((address, value))
        if self.drive and self.is_drive(address): self.drive.write8(address & 0x3f, value)

    def read(self, address):
        self.reads.append(address)
        if self.is_drive(address):
            return self.drive.read32() if self.drive and address == 0xea001200 else 0xffffffff
        device, off = self.find(address)
        return device.read(off) & 0xffffffff if device else 0xffffffff

    def write(self, address, value):
        self.writes.append((address, value, self.time))
        if self.is_drive(address):
            if self.drive and address == 0xea001200: self.drive.write32(value)
            return
        device, off = self.find(address)
        if device: device.write(off, value)

    def delay(self, milliseconds):
        for _ in range(milliseconds):
            self.time += 1
            for base in OHCI:
                if base in self.devices: self.devices[base].tick()
            if SMC in self.devices: self.devices[SMC].tick()
