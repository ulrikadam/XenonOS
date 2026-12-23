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
POOL_BUS, POOL_BYTES, BLOCK = 0x00180000, 61440, 4096       # V1.6.0, V1.40.1, V1.41.1: the Wi-Fi's frames.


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
        self.high_speed = False      # Can it talk to the high-speed controller?
        self.fast = False            # Is it doing so now (set by that controller's reset)?
        self.config_fast = None      # What it reports then, when that differs.
        # V1.14.0: the queue of an IN endpoint other than its first one
        # (the receiver's other places); the first one's is `reports`.
        self.queues = {}
        self.main_in = next((config[i + 2] & 15 for i in range(0, len(config) - 2)
                             if config[i] == 7 and config[i + 1] == 5 and config[i + 2] & 0x80), 1)

    def reset(self):
        self.address = self.configured = 0
        self.pending_address = None
        self.fast = False

    def setup(self, packet):
        kind, request, value, index, length = struct.unpack("<BBHHH", packet)
        self.requests.append((kind, request, value, length))
        if kind == 0x80 and request == 6 and value == 0x0100:
            self.response = self.descriptor[:length]
        elif kind == 0x80 and request == 6 and value == 0x0200:
            if self.stall_config: return False
            config = self.config_fast if self.fast and self.config_fast else self.config
            self.response = config[:length]
        elif kind == 0x00 and request == 5:
            self.pending_address = value
        elif kind == 0x00 and request == 9:
            self.configured = value
        elif kind == 0x80 and request == 0:      # V1.41.1: GET_STATUS, which every device answers.
            self.response = b"\x00\x00"[:length]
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
        queue = self.queues.get(number, self.reports if number == self.main_in else None)
        if not self.configured or not queue: return None   # NAK.
        return queue.pop(0)[:length]

    def data_out(self, number, data):
        if number: self.sent.append((number, bytes(data)))
        return True


def wired_pad():
    return Device(0x045e, 0x028e, configuration(
        interface(0, 0xff, 0x5d, 0x01, 2), bytes([17, 0x21]) + bytes(15),
        endpoint(0x81, 3, 32), endpoint(0x01, 3, 32, 8),
        interface(1, 0xff, 0x5d, 0x03, 2), endpoint(0x82, 3, 32, 2), endpoint(0x02, 3, 32, 4)),
        device_class=0xff)


class Keyboard(Device):
    """A boot-protocol keyboard: one interrupt endpoint, reports of 8 bytes
    (modifiers, a reserved byte, up to six keys down). It accepts the two
    class requests the driver sends unless `strict` is cleared."""

    def __init__(self, accepts=True, packet=8):
        super().__init__(0x046d, 0xc31c, configuration(
            interface(0, 0x03, 0x01, 0x01, 1), bytes([9, 0x21, 0x10, 0x01, 0, 1, 0x22, 65, 0]),
            endpoint(0x81, 3, packet, 10)))
        self.accepts, self.class_requests = accepts, []

    def setup(self, packet):
        kind, request, value, index, length = struct.unpack("<BBHHH", packet)
        if kind == 0x21:
            self.class_requests.append((request, value, index))
            return self.accepts
        return super().setup(packet)

    def press(self, *usages, modifiers=0):
        self.reports.append(bytes([modifiers, 0] + list(usages) + [0] * (6 - len(usages))))


def wireless_receiver():
    parts = []
    for slot in range(4):
        parts += [interface(slot * 2, 0xff, 0x5d, 0x81, 2), bytes([20, 0x22]) + bytes(18),
                  endpoint(0x81 + slot * 2, 3, 32, 1), endpoint(0x01 + slot * 2, 3, 32, 8),
                  interface(slot * 2 + 1, 0xff, 0x5d, 0x82, 2),
                  endpoint(0x82 + slot * 2, 3, 32, 2), endpoint(0x02 + slot * 2, 3, 32, 4)]
    return Device(0x045e, 0x0291, configuration(*parts), device_class=0xff)


class Mouse(Device):
    """A boot mouse (class 03, subclass 01, protocol 02): reports of four
    bytes, its buttons, x, y and the wheel. It accepts the class request
    the driver sends (the boot protocol)."""

    def __init__(self, packet=4, wheel=True):
        super().__init__(0x046d, 0xc077, configuration(
            interface(0, 0x03, 0x01, 0x02, 1), bytes([9, 0x21, 0x11, 0x01, 0, 1, 0x22, 52, 0]),
            endpoint(0x81, 3, packet, 10)))
        self.class_requests, self.wheel = [], wheel

    def setup(self, packet):
        kind, request, value, index, length = struct.unpack("<BBHHH", packet)
        if kind == 0x21:
            self.class_requests.append((request, value, index))
            return True
        return super().setup(packet)

    def move(self, dx=0, dy=0, buttons=0, wheel=0):
        body = [buttons, dx & 255, dy & 255] + ([wheel & 255] if self.wheel else [])
        self.reports.append(bytes(body))


# V1.85.0: a pad of another maker, as the USB HID 1.11 standard describes one (written here from it, not copied
# from any device): a game pad collection, report 1, X Y Z Rz on 8 bits, a hat of 8 directions, 14 buttons, then
# Rx and Ry (the triggers), the layout a DualShock 4 sends.
PAD_REPORT_DESCRIPTOR = bytes([
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
    0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0E, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0E, 0x81, 0x02,
    0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x33, 0x09, 0x34, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02,
    0xC0])


class HidPad(Device):
    """A pad of another maker (class 03, subclass 00, protocol 00): its report descriptor asked for with
    GET_DESCRIPTOR (type 22) on its interface, its reports on endpoint 1 (up to 64 bytes)."""

    def __init__(self, vendor=0x054c, product=0x05c4, descriptor=PAD_REPORT_DESCRIPTOR, packet=64):
        n = len(descriptor)
        super().__init__(vendor, product, configuration(
            interface(0, 0x03, 0x00, 0x00, 1), bytes([9, 0x21, 0x11, 0x01, 0, 1, 0x22, n & 255, n >> 8]),
            endpoint(0x81, 3, packet, 4)))
        self.report_descriptor = descriptor
        self.class_requests = []

    def setup(self, packet):
        kind, request, value, index, length = struct.unpack("<BBHHH", packet)
        if kind == 0x81 and request == 6 and value == 0x2200:
            self.requests.append((kind, request, value, length))
            self.response = self.report_descriptor[:length]
            return True
        if kind == 0x21:
            self.class_requests.append((request, value, index, length))
            return True
        return super().setup(packet)

    def press(self, lx=128, ly=128, rx=128, ry=128, hat=8, buttons=0, l2=0, r2=0):
        bits = lx | ly << 8 | rx << 16 | ry << 24 | (hat & 15) << 32 | (buttons & 0x3FFF) << 36 | l2 << 56 | r2 << 64
        self.reports.append(bytes([1]) + bits.to_bytes(9, "little"))


class Hub(Device):
    """A hub of `ports` ports, as USB 2.0 chapter 11 describes it: its
    descriptor, its ports' status and change bits, the features the driver
    sets and clears, and its status change endpoint (one byte, a bit per
    port). Devices behind it answer at their address once their port is
    enabled (Ohci.target looks behind it)."""

    def __init__(self, ports=4, power_good=10):
        super().__init__(0x05e3, 0x0608, configuration(interface(0, 0x09, 0x00, 0x00, 1), endpoint(0x81, 3, 1, 12)),
                         device_class=9, packet0=64)
        self.count, self.power_good = ports, power_good
        self.status = [0] * (ports + 1)          # 1-based: wPortStatus.
        self.change = [0] * (ports + 1)          # wPortChange.
        self.below = [None] * (ports + 1)
        self.slow = [False] * (ports + 1)
        self.hub_requests = []

    def plug_below(self, port, device, low_speed=False):
        self.below[port], self.slow[port] = device, low_speed
        if self.status[port] & 0x100:
            self.status[port] = (self.status[port] & 0x100) | 1 | (0x200 if low_speed else 0)
            self.change[port] |= 1

    def unplug_below(self, port):
        self.below[port] = None
        self.status[port] &= 0x100
        self.change[port] |= 1

    def behind(self, address):
        for port in range(1, self.count + 1):
            device = self.below[port]
            if device and self.status[port] & 2 and device.address == address and not device.dead:
                return device
        return None

    def setup(self, packet):
        kind, request, value, index, length = struct.unpack("<BBHHH", packet)
        if kind & 0x60 != 0x20:
            return super().setup(packet)
        self.hub_requests.append((kind, request, value, index))
        if kind == 0xa0 and request == 6:
            body = bytes([9, 0x29, self.count, 0, 0, self.power_good, 100, 0, 0xff])
            self.response = body[:length]
            return True
        if kind == 0xa3 and request == 0 and 1 <= index <= self.count:
            self.response = struct.pack("<HH", self.status[index], self.change[index])[:length]
            return True
        if kind == 0x23 and request == 3 and 1 <= index <= self.count:          # SET_PORT_FEATURE.
            if value == 8:
                self.status[index] |= 0x100
                if self.below[index]:
                    self.status[index] |= 1 | (0x200 if self.slow[index] else 0)
                    self.change[index] |= 1
            elif value == 4 and self.status[index] & 1:
                self.below[index].reset()
                self.status[index] |= 2
                self.change[index] |= 0x10
            return True
        if kind == 0x23 and request == 1 and 1 <= index <= self.count:          # CLEAR_PORT_FEATURE.
            bit = {16: 1, 17: 2, 20: 0x10}.get(value, 0)
            self.change[index] &= ~bit
            return True
        return False

    def data_in(self, number, length):
        if number == 1 and number != 0:
            if not self.configured: return None
            bits = sum(1 << port for port in range(1, self.count + 1) if self.change[port])
            return bytes([bits & 255]) if bits else None
        return super().data_in(number, length)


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

    # V1.41.0: the same at high speed, 512-byte packets (the Linux driver's MWIFIEX_USB at high speed; the
    # console's own were never read at high speed).
    CONFIG_FAST = bytes.fromhex("09023C0001010480FA" "0904000006FFFFFF05"
                                "07050102000200" "07058102000200" "07050202000200"
                                "07058202000200" "07050302000200" "07058302000200")

    def __init__(self, mode="firmware"):
        super().__init__(0x045e, 0x0765, self.CONFIG, packet0=64)
        self.descriptor = self.DEVICE
        self.config_fast = self.CONFIG_FAST
        self.mode = mode
        self.pending = []            # Messages waiting on endpoint 1 IN.
        self.stall_out = False       # Refuses the next message.
        self.deaf_data = False       # Takes no packet on the data pipe any more (M93).
        self.deaf_fast = False       # V1.41.0: at high speed, neither takes nor gives anything (NAK).
        self.full_at = None          # V1.43.0: takes no frame while so many of its own wait to be read.
        self.hung = False            # V1.41.1: stopped: refuses every request, gives nothing, swallows what is sent.
        self.stall_data = 0          # V1.41.3: refuses (STALL) this many reads of its data endpoint.
        self.packet_by_packet = True  # V1.6.0: its data answered one 64-byte packet at a time, as on the bus.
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
        self.dhcp_frames = []        # The DHCP frames themselves (M101: the form of a renewal).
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
            self.dhcp_frames.append(bytes(f))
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
        if not struct.unpack(">H", eapol[5:7])[0] & 0x0008:          # The group key's second message (M102).
            self.ap.take_group_second(eapol)
            return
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

    @property
    def packet(self):
        return 512 if self.fast else 64                  # V1.41.0: at high speed, 512-byte packets.

    def setup(self, packet):
        if self.hung: return False                      # V1.41.1.
        return super().setup(packet)

    def data_out(self, number, data):
        if self.hung: return True                       # V1.41.1: into its buffer, and no further.
        if number and self.fast and self.deaf_fast:     # V1.41.0.
            return "NAK"
        # V1.43.0: a module that takes no frame while `full_at` or more of its own wait to be read by the host
        # (one pool of buffers for both ways; deduced from the console's journal, not observed as such).
        if number == 2 and self.fast and self.full_at is not None and len(self.data_pending) >= self.full_at:
            return "NAK"
        if number and self.stall_out:
            self.stall_out = False
            return "STALL"
        if number == 2 and self.deaf_data:              # M93: takes no packet any more (NAK).
            return "NAK"
        super().data_out(number, data)
        if number == 2:
            self.data_incoming += bytes(data)
            # A transfer ends the frame when its last packet is short: a length
            # that is not a whole number of packets, or an empty transfer (one
            # packet at a time until V1.5.4, a whole frame since V1.6.0).
            if len(data) % self.packet or not data:
                whole, self.data_incoming = self.data_incoming, b""
                self.frames.append(whole)
                self.station_frame(whole)
            return True
        if number != 1: return True
        self.incoming += bytes(data)
        if data and len(data) % self.packet == 0: return True     # Whole packets: the message goes on.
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
        if self.fast and self.deaf_fast: return None    # V1.41.0.
        if self.hung: return None                       # V1.41.1.
        if number == 2 and self.stall_data:             # V1.41.3.
            self.stall_data -= 1
            return "STALL"
        if number == 2:
            if self.data_outgoing is None:
                if not self.data_pending: return None
                message, size = self.data_pending.pop(0), self.packet
                self.data_outgoing = [message[i:i + size] for i in range(0, len(message), size)] or [b""]
                if message and len(message) % size == 0:
                    self.data_outgoing.append(b"")      # Whole packets: an empty one ends the transfer.
            packet = self.data_outgoing.pop(0)
            if not self.data_outgoing: self.data_outgoing = None
            return packet[:length]
        if self.stall_in:
            self.stall_in = False
            return "STALL"
        if self.outgoing is None:
            if not self.pending: return None
            message, size = self.pending.pop(0), self.packet
            self.outgoing = [message[i:i + size] for i in range(0, len(message), size)] or [b""]
            if message and len(message) % size == 0 and self.zero_packet: self.outgoing.append(b"")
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
        # At high speed a key names packets of 512 bytes.
        self.config_fast = configuration(interface(0, 0x08, 0x06, 0x50, 2), endpoint(0x81, 2, 512, 0),
                                         endpoint(0x02, 2, 512, 0))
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
            block, count, tag = self.incoming
            self.incoming = None
            assert len(data) == 512 * count, "a write must carry its whole blocks"
            status = 1 if self.protected else 0
            if not status:
                for k in range(count):                  # V1.5.3: up to 16 blocks by one WRITE (10).
                    piece = bytes(data[k * 512:(k + 1) * 512])
                    stored = bytes(b ^ 0x55 for b in piece) if self.corrupting else piece
                    self.image.sectors[block + k] = stored
                    self.written.append((block + k, piece))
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
            assert 1 <= count <= 16 and length == 512 * count, "1 to 16 blocks a write (V1.5.3)"
            self.write_commands = getattr(self, "write_commands", 0) + 1
            if lba + count > self.image.blocks:
                status = 1
            else:
                self.incoming = (lba, count, tag)    # The data follows on the OUT endpoint.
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
        self.away = [False] * ports  # Plug taken by the high-speed controller: nothing seen here.
        self.dark = [False] * ports  # V1.17.0: given back by it without power: nothing seen here either.
        self.slow = [False] * ports
        self.companion = None        # The Ehci that shares these plugs.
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
        self.slow[index] = low_speed
        if self.away[index]:
            self.companion.changed(index)
        elif not self.dark[index]:
            self.appear(index)

    def appear(self, index):
        self.port[index] = (self.port[index] & 0x100) | 0x10001 | (0x200 if self.slow[index] else 0)

    def vanish(self, index):
        self.port[index] = (self.port[index] & 0x100) | 0x10000

    def unplug(self, index):
        self.device[index] = None
        if self.away[index]:
            self.companion.changed(index)
        else:
            self.vanish(index)
            if self.companion and self.companion.routing: self.companion.reclaim(index)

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
            if (device and not self.away[index] and self.port[index] & 2 and device.address == address
                    and not device.dead):
                return device
        for index, device in enumerate(self.device):     # V1.14.0: behind a hub.
            if device and not self.away[index] and self.port[index] & 2 and hasattr(device, "behind"):
                found = device.behind(address)
                if found: return found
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
            # V1.6.0: as an OHCI controller does, a transfer goes on packet
            # after packet until a short one or its end, for a device that
            # answers one packet at a time (the Wi-Fi module's data).
            packet = (ed_flags >> 16) & 0x7ff
            while (getattr(device, "packet_by_packet", False) and number and not code and packet and data
                   and len(data) % packet == 0 and len(data) < length):
                more = device.data_in(number, min(packet, length - len(data)))
                if more is None or isinstance(more, str):
                    break
                data += more
                if len(more) < packet: break
            self.sim.put(current, data)
            if code:
                pass
            elif len(data) < length:
                current += len(data)
                if not flags & 0x40000: code = 9
            else:
                current = 0
        else:
            taken = device.data_out(number, self.sim.get(current, length))
            if taken == "NAK": return None                   # Not taken: tried again next frame.
            if taken == "STALL": code = 4
            current = 0
        self.sim.put32(td, (flags & 0x0fffffff) | (code << 28))
        self.sim.put32(td + 4, current)
        self.done_head = td
        head = (following & ~15) | ((head ^ 2) & 2) | (1 if code else 0)
        self.sim.put32(ed + 8, head)
        return head


class Ehci:
    """The high-speed controller, as EHCI 1.0 describes it and as the driver
    uses it: capability block of 0x20 bytes, the asynchronous list only, no
    interrupt. It shares its plugs with an Ohci: while its configure flag
    is set a plug is its own unless it was handed back.

    The list is served each time a register is read, to the end: a
    transfer is over by the first look the driver takes. Nothing here was
    observed on a console."""

    def __init__(self, ports=4, caps=0x01000020, sim=None, companion=None):
        self.caps, self.ports = caps, ports
        self.sim, self.companion = sim, companion
        if companion: companion.companion = self
        self.cmd, self.sts, self.configured = 0, 0x1000, 1
        self.reset_reads, self.reset_stuck = 0, False
        self.portsc = [0x1000] * ports
        self.async_list = 0
        self.resetting = [False] * ports
        self.never_enables = False       # A port that never comes out of reset enabled.
        self.dead = False                # Never leaves the halted state.
        self.bad_dma = []
        self.transfers = []              # (address, endpoint, pid, bytes asked, bytes done)
        self.writes = []
        self.silent_ports = False        # Takes the plugs but sees no device on them.
        self.never_halts = False         # Told to stop, never says it has.
        self.position = 0                # V1.41.0: where it is in its list, read after read.
        self.cut_queue = None            # V1.41.2: after its next read of this endpoint, "the end": the queue stops.
        # V1.42.1: what EHCI 1.0 (4.8.2) allows, and a look at the list register does not rule out: a
        # controller that had read the head's old link passes once more through the queue just taken out of
        # its list. `late`: it does, at the worst moment: when the kernel's flush brings that queue's new
        # contents to the memory. It then holds the first `late_split` bytes as it read them before (the old
        # link, endpoint and device) with the rest, and the descriptors, as they are now. Ruled out once it
        # has served a queue linked since (it reaches one only from the head's new link), or a millisecond
        # has passed (Simulator.delay). Read in the specification; nothing of it was observed on a console.
        self.late, self.late_split = False, 16
        self.late_queue = None           # (the queue taken out, its 48 bytes at that moment)
        self.late_ring = set()           # What was linked when it was taken out.
        self.late_visits = []            # What such visits did: (address, endpoint, pid, bytes asked, bytes done).
        self.ring_before = []
        # V1.17.0: EHCI 1.0, 4.2.2: a device unplugged from a plug given back returns that plug to this
        # controller, where the next one is seen (until it is given back again). Off unless a test says so:
        # read in the specification, not observed on a console.
        self.routing = False
        # V1.45.0: this many of the next transfers that end well carry the mark of a transmission error in
        # their token (EHCI 1.0, table 3-16: set when no valid answer came, kept to the transfer's end; with
        # an error count of zero, as the kernel writes it, the controller asks again without end). Read in
        # the specification, not observed on a console.
        self.flaky = 0

    # ---- plugs
    def owned(self, index):
        return bool(self.configured & 1) and bool(self.cmd & 1) and not self.portsc[index] & 0x2000

    def changed(self, index):
        """The companion tells that the device on a plug of ours came or went."""
        present = self.companion.device[index] is not None and not self.silent_ports
        self.portsc[index] = (self.portsc[index] & 0x3000) | 2 | (1 if present else 0)

    def take_all(self):
        for index in range(self.ports):
            self.portsc[index] = 0x1000
            if self.companion:
                self.companion.away[index], self.companion.dark[index] = True, False
                if self.companion.device[index] is not None: self.companion.vanish(index)
                self.changed(index)

    def give(self, index, power=0x1000):
        """V1.17.0: given back with the power the write carried; without it the companion sees nothing
        there (Ohci.dark) until a write gives it."""
        self.portsc[index] = 0x2000 | (power & 0x1000)
        if self.companion and (self.companion.away[index] or self.companion.dark[index]):
            self.companion.away[index] = False
            self.companion.dark[index] = not power & 0x1000
            if self.companion.device[index] is not None and power & 0x1000:
                self.companion.device[index].fast = False
                self.companion.appear(index)

    def reclaim(self, index):
        """V1.17.0 (routing): the companion's device went: the plug is ours again."""
        if not self.portsc[index] & 0x2000 or not self.configured & 1: return
        self.portsc[index] = (self.portsc[index] & 0x1000) | 2
        self.companion.away[index] = True

    def give_all(self):
        for index in range(self.ports):
            self.give(index)
            self.portsc[index] = 0x1000

    # ---- registers
    def read(self, off):
        if off == 0x00: return self.caps
        if off == 0x04: return self.ports
        if off == 0x20:
            if self.reset_stuck: return self.cmd | 2
            if self.reset_reads:
                self.reset_reads -= 1
                return self.cmd | 2
            return self.cmd & ~2
        self.serve()
        if off == 0x24: return self.sts
        if off == 0x38:
            # Where the controller is in the list: at the head once nothing else is linked; V1.41.0: round the
            # queues linked, read after read, the head among them.
            head = self.async_list & ~31
            if self.sim and self.sim.inside(head, 4):
                if not self.running(): return head
                ring, queue = [head], self.sim.get32(head) & ~31
                while queue != head and len(ring) < 8 and self.sim.inside(queue, 4):
                    ring.append(queue)
                    queue = self.sim.get32(queue) & ~31
                self.position = (self.position + 1) % len(ring)
                return ring[self.position]
            return self.async_list
        if off == 0x60: return self.configured
        if 0x64 <= off < 0x64 + 4 * self.ports: return self.portsc[(off - 0x64) // 4]
        return 0

    def running(self):
        return bool(self.cmd & 1) and not self.dead

    def write(self, off, value):
        self.writes.append((off, value))
        if off == 0x20:
            was = self.cmd
            self.cmd = value
            if value & 2:
                self.reset_reads = 2
                if not self.reset_stuck:
                    self.configured = 0
                    self.cmd, self.sts, self.async_list = 0x00080000, 0x1000, 0
                    self.give_all()
            elif value & 1 and not self.dead:
                self.sts &= ~0x1000
            elif not value & 1 and not self.never_halts:
                self.sts |= 0x1000
            del was
        elif off == 0x24:
            self.sts &= ~(value & 0x3f)                 # Written ones clear.
        elif off == 0x38:
            self.async_list = value
        elif off == 0x60:
            before, self.configured = self.configured, value & 1
            if self.configured and not before or (self.configured and self.cmd & 1):
                self.take_all()
            elif not self.configured:
                self.give_all()
        elif 0x64 <= off < 0x64 + 4 * self.ports:
            index = (off - 0x64) // 4
            status = self.portsc[index] & ~(value & 0x2a)   # Change bits written as one are cleared.
            in_service = bool(status & 4)
            if not value & 4: status &= ~4                  # Written as zero, the plug goes out of service.
            if value & 0x2000:
                if in_service:
                    # A plug in service does not change hands: this write took it out of
                    # service at most. libxenon's ehci_adquire_port says "change owner,
                    # port disabled"; on the console (2026-11-30) the Wi-Fi module's plug,
                    # asked back while in service, never returned. Deduced from that, not
                    # observed bit by bit.
                    self.portsc[index] = status | (value & 0x1000)
                    return
                self.give(index, value)
                return
            if value & 0x100:
                self.resetting[index] = True
                status = (status | 0x100) & ~4
            elif self.resetting[index]:
                self.resetting[index] = False
                status &= ~0x100
                device = self.companion.device[index] if self.companion else None
                if device is not None and status & 1:
                    device.reset()
                    if device.high_speed and not self.never_enables:
                        device.fast = True
                        status |= 4
            self.portsc[index] = status | (value & 0x1000)

    # ---- the list
    def device_at(self, address):
        for index in range(self.ports):
            device = self.companion.device[index] if self.companion else None
            if (device is not None and self.owned(index) and self.portsc[index] & 4 and device.fast
                    and device.address == address and not device.dead):
                return device
        return None

    def ring(self):
        """The queues linked behind the head, in their order."""
        head = self.async_list & ~31
        out, queue = [], head
        while len(out) < 8 and self.sim.inside(queue, 48):
            queue = self.sim.get32(queue) & ~31
            if queue == head: break
            out.append(queue)
        return out

    def serve(self):
        if not (self.running() and self.cmd & 0x20 and self.configured & 1 and self.sim): return
        head = self.async_list & ~31
        if self.late:                                       # V1.42.1: a queue taken out since the last look.
            ring = self.ring()
            gone = [q for q in self.ring_before if q not in ring]
            if gone: self.late_queue, self.late_ring = (gone[-1], self.sim.get(gone[-1], 48)), set(self.ring_before)
            self.ring_before = ring
        queue, seen = head, 0
        while seen < 8:
            seen += 1
            if not self.sim.inside(queue, 48):
                self.bad_dma.append(queue)
                return
            following, info, _, _, _, _, token = self.sim.get32s(queue, 7)
            if not (info & 0x8000 and token & 0x40):        # Not the idle head.
                before = len(self.transfers)
                self.run(queue, info)
                if (self.late_queue and len(self.transfers) > before and queue != self.late_queue[0]
                        and queue not in self.late_ring):
                    self.late_queue = None                  # Served from the head's new link: it is out for good.
            if following & 1 or following & 6 != 2: return
            queue = following & ~31
            if queue == head: return

    def synced(self, address, length):
        """V1.42.1: the kernel's cache flushed over this stretch: its writes are in the memory now. The late
        visit, when one is due and the queue taken out has just been written again."""
        if not (self.late and self.late_queue and self.running() and self.cmd & 0x20): return
        queue, old = self.late_queue
        if not address <= queue < address + max(length, 1): return
        new = self.sim.get(queue, 48)
        if new == old: return
        self.late_queue = None
        self.sim.put(queue, old[:self.late_split] + new[self.late_split:])
        before = len(self.transfers)
        self.run(queue, struct.unpack_from("<I", old, 4)[0], turns=1)
        self.late_visits += self.transfers[before:]
        self.sim.put(queue, new[:12])                       # Its link, endpoint and capabilities: the kernel's own.

    def run(self, queue, info, turns=8):
        sim = self.sim
        for _ in range(turns):
            token = sim.get32(queue + 24)
            if token & 0x40: return                         # Halted.
            if not token & 0x80:
                # Advance: the next descriptor, if it is there and ready.
                pointer = sim.get32(queue + 16)
                if pointer & 1: return
                descriptor = pointer & ~31
                if not sim.inside(descriptor, 32):
                    self.bad_dma.append(descriptor)
                    return
                words = list(sim.get32s(descriptor, 8))
                if not words[2] & 0x80: return
                kept = token & 0x80000000 if not info & 0x4000 else words[2] & 0x80000000
                words[2] = (words[2] & 0x7fffffff) | kept
                sim.put32(queue + 12, descriptor)
                for i, word in enumerate(words):
                    sim.put32(queue + 16 + 4 * i, word)
                token = words[2]
            descriptor = sim.get32(queue + 12)
            pid, asked = (token >> 8) & 3, (token >> 16) & 0x7fff
            buffer = sim.get32(queue + 28)
            packet = (info >> 16) & 0x7ff
            pages = [sim.get32(queue + 28 + 4 * i) for i in range(5)]
            # The pages named must be the ones that follow the first.
            for i in range(1, 1 + ((buffer & 0xfff) + max(asked, 1) - 1) // 0x1000):
                assert pages[i] == (buffer & ~0xfff) + i * 0x1000, "a transfer names the wrong page"
            if asked and not sim.inside(buffer, asked):
                self.bad_dma.append(buffer)
                return
            assert info & 0x3000 == 0x2000, "the queue must be marked high speed"
            device = self.device_at(info & 0x7f)
            number = (info >> 8) & 15
            done, halt, short = 0, 0, False
            if device is None:
                return                                      # Nobody answers: tried again for ever.
            if pid == 2:
                assert asked == 8 and not token & 0x80000000, "a request is 8 bytes, data toggle 0"
                if device.setup(sim.get(buffer, 8)): done = 8
                else: halt = 0x40
            elif pid == 1:
                data = device.data_in(number, asked)
                if data is None: return                     # Not ready: tried again later.
                # V1.41.0: packet after packet, until a short one or the end, for a device that answers one
                # packet at a time (the Wi-Fi module), as Ohci does.
                while (getattr(device, "packet_by_packet", False) and number and packet and data
                       and not isinstance(data, str) and len(data) % packet == 0 and len(data) < asked):
                    more = device.data_in(number, min(packet, asked - len(data)))
                    if more is None or isinstance(more, str): break
                    data += more
                    if len(more) < packet: break
                if isinstance(data, str): halt = 0x40
                else:
                    sim.put(buffer, data)
                    done, short = len(data), len(data) < asked
            else:
                taken = device.data_out(number, sim.get(buffer, asked))
                if taken == "NAK": return                   # V1.41.0: not taken: tried again later.
                if taken == "STALL": halt = 0x40
                else: done = asked
            self.transfers.append((info & 0x7f, number, pid, asked, done))
            packets = max(1, -(-done // packet)) if packet else 1
            toggle = (token ^ (0x80000000 if packets & 1 and not halt else 0)) & 0x80000000
            token = (token & 0x0000ff00 & ~0xff) | toggle | ((asked - done) << 16) | (token & 0x8c00) | halt
            if self.flaky and not halt:
                self.flaky -= 1
                token |= 0x08
            sim.put32(queue + 24, token)
            sim.put32(descriptor + 8, token)
            if halt:
                self.sts |= 2
                return
            if token & 0x8000 or short: self.sts |= 1
            if short:
                # V1.41.0, EHCI 1.0, 4.10.2: the alternate descriptor when it names one, else the next.
                alternate = sim.get32(queue + 20)
                if not alternate & 1: sim.put32(queue + 16, alternate)
            if self.cut_queue == number and pid == 1 and not halt:
                # V1.41.2: as a controller that took a descriptor's old pointers with its new token: this
                # read is done, and the queue head now says there is nothing after it.
                sim.put32(queue + 16, 1)
                self.cut_queue = None


class EhciConfig:
    """V1.42.1: the configuration block of one EHCI function: its command and state, read only. `word`: memory
    and bus master on, a fast device; a test may add what a bus error leaves (bit 29: an address nobody
    answered)."""

    def __init__(self, identity=0x58071414):
        self.identity, self.word, self.writes = identity, 0x02900006, []

    def read(self, off):
        return self.identity if off == 0x00 else self.word if off == 0x04 else 0

    def write(self, off, value):
        self.writes.append((off, value))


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
        self.cable = None                # Video cable code, or None: no answer.
        self.clock = None                # Milliseconds since 15 November 2001, or None: no answer.
        self.asked = []                  # First byte of every message received.
        self.messages = []               # M129: every message received, whole.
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
            self.asked.append(message[0])
            self.messages.append(message)
            if message[:1] == b"\x04" and self.clock is not None:
                self.inbox.append(b"\x04" + self.clock.to_bytes(5, "little") + bytes(10))
            if message[:1] == b"\x0f" and self.cable is not None:
                self.inbox.append(bytes([0x0f, self.cable]) + bytes(14))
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


GPU = 0xec806000                     # The page of the display registers of the graphics chip.


class Gpu:
    """The five registers the kernel reads, big-endian, as libxenon's xe.c
    names them. `blank` decides bit 0x1000 of 0x6534 at each reading. What a
    real chip puts in the other bits of that register is not known: here
    they are set to a pattern so that the driver must mask them."""

    def __init__(self):
        self.regs = {0x110: 0x1e000000, 0x120: 1280, 0x134: 1280, 0x138: 720}
        self.blank = lambda: False
        self.reads, self.writes = [], []

    def read(self, off):
        self.reads.append(off)
        if off == 0x534: return swap32(0x00020efd | (0x1000 if self.blank() else 0))
        return swap32(self.regs.get(off, 0))

    def write(self, off, value):
        self.writes.append((off, swap32(value)))
        if not self.deaf: self.regs[off] = swap32(value)

    deaf = False                         # True: the chip ignores what is written.

    def tick(self):
        pass


XENOS = 0xec800000                   # First register of the graphics chip.


def _good_checksums():
    """The twenty-four checksums libxenon expects after its test drawing,
    read in the copy of its code that the kernel carries: not retyped."""
    import pathlib
    import re
    text = (pathlib.Path(__file__).resolve().parents[1] / "kernel/xe_edram.c").read_text(encoding="utf-8")
    table = re.search(r"uint32_t good_crc\[\] = \{(.*?)\};", text, re.S).group(1)
    values = [int(word, 16) for word in re.findall(r"0x[0-9A-Fa-f]+", table)]
    assert len(values) == 24
    return values


CRC_GOOD = _good_checksums()
XENOS_PAGES = (0x0000, 0x1000, 0x2000, 0x3000, 0x8000)


class Xenos:
    """The command processor of the graphics chip, as libxenon's xe.c
    drives it: the ring of commands, the microcode, the write-back. Built
    from what that code does and expects; nothing here was observed on a
    console. Commands are carried out as soon as the write pointer moves:
    type 0 packets (register writes), type 2 (nothing), and the type 3
    packet 0x3f, which calls the commands of another buffer.

    Faults that can be asked for:
      stuck_busy    register 0x1740 says "busy" for ever;
      bad_ucode     that word of the second microcode reads back wrong;
      no_flag       register 0x07d8 never shows libxenon's bit 0x10000000;
      dead          commands are accepted and never carried out;
      stuck_3c4c    register 0x3c4c stays busy.

    Drawing is made up too, just enough for the kernel to read something
    back: the chip's image memory is one colour, plus the fact that
    something was drawn in it. The packet libxenon's Xe_ResolveInto ends
    with copies that to the image at the address it was given (the whole
    image takes the colour; a drawing leaves another value around the
    point the kernel looks at), then clears the image memory to the clear
    colour when asked to."""

    def __init__(self):
        self.regs = {0x0e6c: 0x0f00}
        self.writes = []                 # (register, value), in order, written by the processor.
        self.ucode = [[], []]
        self.at = [0, 0]
        self.commands = []               # (register, value) written by commands.
        self.calls = []                  # (address, words) of the buffers called.
        self.buffers = []                # Their words, as the chip read them.
        self.memory = None               # (bus address, PC address, bytes) of what the kernel handed over.
        self.busy = 0                    # Readings of 0x1740 that still say "busy".
        self.stuck_busy = self.no_flag = self.dead = self.stuck_3c4c = False
        self.bad_ucode = None
        self.outside = []                # Addresses used outside the memory handed over.
        # ---- the chip's own image memory, as libxenon's edram.c talks to it
        self.log = []                    # ("r" or "w", register, value): every access by the processor.
        self.edram = {}                  # Its registers, reached through 0x3c40, 0x3c44 and 0x3c48.
        self.edram_id = 0x4d000031       # What it says it is (made up).
        self.ed_at = 0
        self.crc_count = [0, 0, 0, 0]    # Checksums asked for, in each of the four groups of six.
        self.crc_bad = {}                # {round: {place: value}}: checksums that come out wrong that time.
        self.crc_always_bad = {}         # {place: value}: wrong every time no round says otherwise.
        self.extra_3c58 = 0              # Bits that register 0x3c58 shows on top of what was written.
        # ---- drawing
        self.regions = []                # (bus address, PC address, bytes): more memory the chip may use.
        self.image_colour = 0x0badc0de   # What its image memory holds before anything clears it.
        self.shape = False               # Something was drawn since the last copy.
        self.shape_colour = 0x00c0ffee
        self.draws = []                  # The words of each drawing packet.
        self.resolves = []               # (control, address, pitch, height, colour copied, shape) of each copy.

    # ---- the memory the chip reads and writes itself
    def spot(self, address, length=4, noted=True):
        for bus, pc, size in ([self.memory] if self.memory else []) + self.regions:
            if bus <= address and address + length <= bus + size:
                return pc + address - bus
        if noted: self.outside.append(address)
        return None

    def word(self, address):
        spot = self.spot(address)
        return struct.unpack(">I", ctypes.string_at(spot, 4))[0] if spot else 0

    def put(self, address, value):
        spot = self.spot(address)
        if spot: ctypes.memmove(spot, struct.pack(">I", value & 0xffffffff), 4)

    # ---- registers, seen from the processor
    def checksum(self, group):
        """The next checksum of a group. libxenon drains six of each, then reads six of each."""
        count = self.crc_count[group]
        self.crc_count[group] += 1
        place = group * 6 + count % 6
        return self.crc_bad.get(count // 6, self.crc_always_bad).get(place, CRC_GOOD[place])

    def read(self, reg):
        value = self.answer(reg)
        self.log.append(("r", reg, value))
        return value

    def answer(self, reg):
        if reg in (0x3ca4, 0x3ca8):
            return self.checksum(2 if reg == 0x3ca4 else 3)
        if reg == 0x3c00:                                # The memory reports it is locked once asked to.
            value = self.regs.get(reg, 0)
            return value | 0x400 if value & 0x100 else value
        if reg == 0x3c58:
            return self.regs.get(reg, 0) | self.extra_3c58
        if reg == 0x1740:
            if self.stuck_busy: return 0x80040000
            if self.busy:
                self.busy -= 1
                return 0x80040000
            return 0x00040000
        if reg == 0x1180 or reg == 0x07e8:
            which = 0 if reg == 0x1180 else 1
            index, self.at[which] = self.at[which], self.at[which] + 1
            value = self.ucode[which][index] if index < len(self.ucode[which]) else 0
            return value ^ 1 if which and index == self.bad_ucode else value
        if reg == 0x07d8:
            return self.regs.get(reg, 0) & ~0x10000000 if self.no_flag else self.regs.get(reg, 0)
        if reg == 0x3c4c:
            return 0x80000000 if self.stuck_3c4c else 0
        return self.regs.get(reg, 0)

    def write(self, reg, value):
        self.writes.append((reg, value))
        self.log.append(("w", reg, value))
        if reg == 0x3c44:                            # A checksum, or one of the memory's registers, to read.
            if value in (0x41, 0x1041):
                self.regs[0x3c48] = self.checksum(0 if value == 0x41 else 1)
            else:
                self.regs[0x3c48] = self.edram.get(value, self.edram_id if value == 0x2000 else 0)
            self.regs[reg] = value
        elif reg == 0x3c40:                          # Which of the memory's registers the next value is for.
            self.ed_at = value
            self.regs[reg] = value
        elif reg == 0x3c48:
            self.edram[self.ed_at] = value
            self.regs[reg] = value
        elif reg in (0x117c, 0x07e0, 0x07e4):        # The place in a microcode, for what follows.
            which = 0 if reg == 0x117c else 1
            self.at[which] = value
        elif reg in (0x1180, 0x07e8):
            which = 0 if reg == 0x1180 else 1
            table, index = self.ucode[which], self.at[which]
            table.extend([0] * (index + 1 - len(table)))
            table[index] = value
            self.at[which] = index + 1
        elif reg == 0x00f0:
            if value & 1: self.regs[0x0710] = self.regs[0x0714] = 0      # The processor's reset.
            self.regs[reg] = value
        elif reg == 0x0714:
            self.regs[reg] = value
            self.run()
        else:
            self.regs[reg] = value

    # ---- commands
    def run(self):
        if self.dead: return
        control = self.regs.get(0x0704, 0)
        if control & 0x80000000 or not self.regs.get(0x0700): return
        base, size = self.regs[0x0700], (1 << (control & 0x3f)) * 2      # Words: 2^n quadwords.
        read, write = self.regs.get(0x0710, 0), self.regs.get(0x0714, 0)
        words = []
        while read != write and len(words) < size:
            words.append(self.word(base + read * 4))
            read = (read + 1) % size
        self.execute(words)
        self.regs[0x0710] = read
        back = self.regs.get(0x070c, 0)
        if back: self.put(back & ~3, read)

    def execute(self, words):
        at = 0
        while at < len(words):
            head = words[at]
            at += 1
            kind = head >> 30
            if kind == 2: continue
            count = ((head >> 16) & 0x3fff) + 1
            data, at = words[at:at + count], at + count
            if kind == 0:
                reg = (head & 0x7fff) << 2
                for index, value in enumerate(data):
                    self.command(reg if head & 0x8000 else reg + 4 * index, value)
            elif kind == 3 and (head >> 8) & 0x7f == 0x3f and len(data) == 2:
                self.calls.append((data[0], data[1]))
                spot = self.spot(data[0], 4 * data[1]) if data[1] else None
                called = list(struct.unpack(">%dI" % data[1], ctypes.string_at(spot, 4 * data[1]))) if spot else []
                self.buffers.append(called)
                self.execute(called)
            elif kind == 3 and (head >> 8) & 0x7f == 0x22:               # Xe_pDrawNonIndexed, Xe_pDrawIndexedPrimitive.
                self.draws.append(list(data))
                self.shape = True
            elif kind == 3 and (head >> 8) & 0x7f == 0x36 and data == [0x00030088]:
                self.resolve()

    def resolve(self):
        """The copy at the end of libxenon's Xe_ResolveInto (registers 0x8c60 and after)."""
        control, address, size = (self.regs.get(reg, 0) for reg in (0x8c60, 0x8c64, 0x8c68))
        if not control: return
        pitch, height = size & 0xffff, size >> 16
        words = pitch * ((height + 31) & ~31)
        # Step 3 copies into its own 16 KiB, which no test hands over: the
        # copy is listed with its address, and goes nowhere.
        spot = self.spot(address, 4 * words, noted=False)
        self.resolves.append((control, address, pitch, height, self.image_colour, self.shape))
        if spot:
            ctypes.memmove(spot, struct.pack(">I", self.image_colour) * words, 4 * words)
            if self.shape:
                from native_video import reference_index
                width = self.regs.get(0x8208, 0) & 0xffff or pitch           # The clip's right edge: the image's width.
                for y in range(height * 42 // 100 - 8, height * 42 // 100 + 8):
                    for x in range(width * 44 // 100 - 8, width * 44 // 100 + 8):
                        ctypes.memmove(spot + 4 * reference_index(x, y, pitch), struct.pack(">I", self.shape_colour), 4)
        self.shape = False
        if control & 0x100: self.image_colour = self.regs.get(0x8c78, 0)

    def command(self, reg, value):
        self.commands.append((reg, value))
        self.regs[reg] = value
        if 0x15e0 <= reg < 0x15e0 + 32 * 4:          # A scratch register, written back when its bit is set.
            number = (reg - 0x15e0) // 4
            if self.regs.get(0x0770, 0) & (1 << number) and self.regs.get(0x0774):
                self.put(self.regs[0x0774] + 4 * number, value)


class XenosPage:
    """One 4 KiB page of the chip's registers; they are big-endian."""

    def __init__(self, chip, first):
        self.chip, self.first = chip, first

    def read(self, off):
        return swap32(self.chip.read(self.first + off))

    def write(self, off, value):
        self.chip.write(self.first + off, swap32(value))

    def tick(self):
        pass


SMC = 0xea001000


class Simulator:
    def __init__(self, pool):
        self.pool = pool                 # PC address of the kernel's DMA pool.
        self.time, self.writes, self.reads = 0, [], []
        self.devices = {OHCI[0]: Ohci(self), OHCI[1]: Ohci(self, ports=5)}
        self.devices[EHCI[0]] = Ehci(sim=self, companion=self.devices[OHCI[0]])
        self.devices[EHCI[1]] = Ehci(ports=5, sim=self, companion=self.devices[OHCI[1]])
        self.devices[SMC] = Smc()
        self.devices[GPU] = Gpu()
        self.xenos = Xenos()
        for first in XENOS_PAGES: self.devices[XENOS + first] = XenosPage(self.xenos, first)
        self.drive = None                # dvd_sim.Drive at 0xea001200, when a test adds one.
        self.hard = None                 # hdd_sim.HardDisk at 0xea001300, when a test adds one.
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

    def synced(self, address, length):
        """V1.42.1: the kernel flushed its cache over a stretch of its memory (tests/host_usb_shim.c)."""
        for base in EHCI:
            if base in self.devices: self.devices[base].synced(address, length)

    # ---- platform hooks
    def find(self, address):
        return self.devices.get(address & ~0xfff), address & 0xfff

    def is_drive(self, address):
        return 0xea001200 <= address < 0xea001240

    def is_hard(self, address):
        return 0xea001300 <= address < 0xea001340

    def read8(self, address):
        self.reads8.append(address)
        if self.hard and self.is_hard(address): return self.hard.read8(address & 0x3f)
        return self.drive.read8(address & 0x3f) if self.drive and self.is_drive(address) else 0xff

    def write8(self, address, value):
        self.writes8.append((address, value))
        if self.hard and self.is_hard(address): self.hard.write8(address & 0x3f, value)
        if self.drive and self.is_drive(address): self.drive.write8(address & 0x3f, value)

    def read(self, address):
        self.reads.append(address)
        if self.is_hard(address):
            return self.hard.read32() if self.hard and address == 0xea001300 else 0xffffffff
        if self.is_drive(address):
            return self.drive.read32() if self.drive and address == 0xea001200 else 0xffffffff
        device, off = self.find(address)
        return device.read(off) & 0xffffffff if device else 0xffffffff

    def write(self, address, value):
        self.writes.append((address, value, self.time))
        if self.is_hard(address):
            if self.hard: self.hard.write32(value)
            return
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
            for base in EHCI:                            # V1.41.0: the queue that stays, as time passes.
                if base in self.devices:
                    self.devices[base].late_queue = None     # V1.42.1: a millisecond: long out of any queue.
                    self.devices[base].serve()
            if SMC in self.devices: self.devices[SMC].tick()
