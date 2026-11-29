"""Network code executed on Windows x64: the small stack, the log queue, the
command parser and the Ethernet driver against a simulated controller.

Frames are built and checked here with independent Python code (struct and a
separate checksum). The simulated controller follows what libxenon's driver
assumes; it is not the console's hardware.
"""
import ctypes
import os
import random
import struct
import unittest
from native_video import (Command, DELAY_HOOK, NetCommand, READ_HOOK, WRITE_HOOK, load_renderer)
from usb_sim import SMC, Simulator, swap32

MAC = bytes([0x00, 0x22, 0x48, 0xaa, 0xbb, 0xcc])          # Console (as left by "XeLL" in the simulator).
PC_MAC = bytes([0x3c, 0x52, 0x82, 0x01, 0x02, 0x03])
OWN, PC = bytes([169, 254, 36, 60]), bytes([169, 254, 77, 5])
BROADCAST = b"\xff" * 6
NONE, PING, TEXT, PAD, INFO, SOUND, USB = range(7)


def checksum(data):
    if len(data) % 2: data += b"\0"
    total = sum(struct.unpack(">%dH" % (len(data) // 2), data))
    while total >> 16: total = (total & 0xffff) + (total >> 16)
    return ~total & 0xffff


def ip(protocol, body, source=PC, destination=OWN, flags=0x4000, damage=False):
    header = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(body), 7, flags, 64, protocol, 0, source, destination)
    value = checksum(header) ^ (1 if damage else 0)
    return header[:10] + struct.pack(">H", value) + header[12:] + body


def udp(payload, port=3601, source_port=50000, source=PC, destination=OWN, with_checksum=True, damage=False):
    header = struct.pack(">HHHH", source_port, port, 8 + len(payload), 0)
    value = 0
    if with_checksum:
        pseudo = source + destination + struct.pack(">BBH", 0, 17, 8 + len(payload))
        value = checksum(pseudo + header + payload) or 0xffff
        if damage: value ^= 0x0100
    return header[:6] + struct.pack(">H", value) + payload


def frame(payload, kind=0x0800, destination=MAC, source=PC_MAC):
    return destination + source + struct.pack(">H", kind) + payload


def arp_request(target=OWN, operation=1):
    return frame(struct.pack(">HHBBH6s4s6s4s", 1, 0x0800, 6, 4, operation, PC_MAC, PC, bytes(6), target),
                 kind=0x0806, destination=BROADCAST)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class StackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.lib.xo_net_configure(MAC)

    def feed(self, data, capacity=1600):
        reply = ctypes.create_string_buffer(capacity + 2)
        reply[capacity:capacity + 2] = b"\xa5\xa5"
        command = NetCommand()
        length = self.lib.xo_net_input(data, len(data), reply, capacity, ctypes.byref(command))
        self.assertEqual(reply.raw[capacity:], b"\xa5\xa5")              # Never past the room given.
        self.assertLessEqual(length, capacity)
        return reply.raw[:length], command

    def test_arp_for_our_address_is_answered(self):
        reply, command = self.feed(arp_request().ljust(60, b"\0"))
        self.assertEqual(reply, PC_MAC + MAC + struct.pack(">HHHBBH6s4s6s4s", 0x0806, 1, 0x0800, 6, 4, 2,
                                                           MAC, OWN, PC_MAC, PC))
        self.assertEqual(command.length, 0)
        for request in (arp_request(target=bytes([169, 254, 36, 61])), arp_request(operation=2),
                        arp_request()[:41], arp_request()[:14] + b"\x00\x06" + arp_request()[16:]):
            self.assertEqual(self.feed(request)[0], b"")
        self.assertEqual(self.feed(arp_request(), capacity=41)[0], b"")   # No room: no partial reply.

    def test_ping_is_answered(self):
        for size in (0, 1, 32, 56, 1400):
            data = bytes((i * 7) & 255 for i in range(size))
            echo = struct.pack(">BBHHH", 8, 0, 0, 0x1234, 9) + data
            echo = echo[:2] + struct.pack(">H", checksum(echo)) + echo[4:]
            reply, _ = self.feed(frame(ip(1, echo)) + b"\x11\x22\x33\x44")   # With a frame check sequence.
            self.assertEqual(reply[:14], PC_MAC + MAC + b"\x08\x00")
            header, body = reply[14:34], reply[34:]
            self.assertEqual(checksum(header), 0)
            self.assertEqual((header[9], header[12:16], header[16:20]), (1, OWN, PC))
            self.assertEqual(struct.unpack(">H", header[2:4])[0], 28 + size)
            self.assertEqual(checksum(body), 0)
            self.assertEqual((body[0], body[4:8], body[8:]), (0, echo[4:8], data))

    def test_packets_that_are_ignored(self):
        echo = struct.pack(">BBHHH", 8, 0, 0, 1, 1) + b"abcd"
        good = echo[:2] + struct.pack(">H", checksum(echo)) + echo[4:]
        cases = [frame(ip(1, good, destination=bytes([169, 254, 36, 61]))),     # Someone else.
                 frame(ip(1, good, destination=b"\xff\xff\xff\xff")),          # Broadcast ping.
                 frame(ip(1, good, damage=True)),                               # Bad IP checksum.
                 frame(ip(1, echo)),                                            # Bad ICMP checksum.
                 frame(ip(1, good, flags=0x2000)),                              # Fragment.
                 frame(ip(1, good, flags=0x0010)),
                 frame(ip(1, b"\x00" + good[1:])),                              # Echo reply, not request.
                 frame(ip(6, good)),                                            # TCP.
                 frame(ip(1, good))[:30],                                       # Truncated.
                 frame(ip(1, good), kind=0x86dd),                               # IPv6.
                 frame(b"\x46" + ip(1, good)[1:]),                              # Header longer than data.
                 frame(ip(1, good)[:2] + b"\xff\xff" + ip(1, good)[4:]),       # Length beyond the frame.
                 b"", b"\x00" * 13]
        for data in cases:
            reply, command = self.feed(data)
            self.assertEqual((reply, command.length), (b"", 0))

    def test_command_datagrams(self):
        for destination in (OWN, b"\xff\xff\xff\xff", bytes([169, 254, 255, 255])):
            for with_checksum in (True, False):
                data = frame(ip(17, udp(b"MANETTE 1000", destination=destination, with_checksum=with_checksum),
                                destination=destination), destination=BROADCAST)
                reply, command = self.feed(data)
                self.assertEqual(reply, b"")
                self.assertEqual(bytes(command.text[:command.length]), b"MANETTE 1000")
                self.assertEqual((bytes(command.sender_mac), command.sender_address, command.sender_port),
                                 (PC_MAC, struct.unpack(">I", PC)[0], 50000))
        refused = [udp(b"PING", port=3600), udp(b"PING", port=53), udp(b"PING", damage=True), udp(b""),
                   udp(b"x" * 129), udp(b"PING")[:6], udp(b"PING")[:4] + b"\x00\x04" + udp(b"PING")[6:],
                   udp(b"PING")[:4] + b"\x01\x00" + udp(b"PING")[6:]]
        for body in refused:
            self.assertEqual(self.feed(frame(ip(17, body)))[1].length, 0)
        self.assertEqual(self.feed(frame(ip(17, udp(b"PING"), destination=bytes([10, 0, 0, 1]))))[1].length, 0)
        self.assertEqual(self.feed(frame(ip(17, udp(b"x" * 128))))[1].length, 128)       # Largest accepted.

    def test_broadcast_builder(self):
        out = ctypes.create_string_buffer(1600)
        for payload in (b"", b"XO 00001 BONJOUR", bytes(range(256)) * 5 + bytes(120)):
            length = self.lib.xo_net_broadcast(out, 1600, 3600, payload, len(payload))
            data = out.raw[:length]
            self.assertEqual(length, 42 + len(payload))
            self.assertEqual(data[:14], BROADCAST + MAC + b"\x08\x00")
            header, body = data[14:34], data[34:]
            self.assertEqual(checksum(header), 0)
            self.assertEqual((header[0], header[9], header[12:16], header[16:20]), (0x45, 17, OWN, b"\xff" * 4))
            self.assertEqual(struct.unpack(">HHH", body[:6]), (3600, 3600, 8 + len(payload)))
            pseudo = OWN + b"\xff" * 4 + struct.pack(">BBH", 0, 17, 8 + len(payload))
            self.assertEqual(checksum(pseudo + body), 0)                         # UDP checksum valid.
            self.assertEqual(body[8:], payload)
        self.assertEqual(self.lib.xo_net_broadcast(out, 1600, 3600, bytes(1401), 1401), 0)
        self.assertEqual(self.lib.xo_net_broadcast(out, 45, 3600, b"abcd", 4), 0)
        self.assertEqual(self.lib.xo_net_broadcast(None, 1600, 3600, b"abcd", 4), 0)

    def test_direct_datagram_stays_on_the_local_network(self):
        out = ctypes.create_string_buffer(1600)
        home = bytes([192, 168, 1, 23])
        number = lambda text: int.from_bytes(bytes(int(part) for part in text.split(".")), "big")
        payload = b"XO 00007 BONJOUR"
        length = self.lib.xo_net_direct(out, 1600, PC_MAC, number("192.168.1.23"), 3600, payload, len(payload))
        data = out.raw[:length]
        self.assertEqual(length, 42 + len(payload))
        self.assertEqual(data[:14], PC_MAC + MAC + b"\x08\x00")
        header, body = data[14:34], data[34:]
        self.assertEqual(checksum(header), 0)
        # Time-to-live 1: a router receiving it would drop it instead of passing it on.
        self.assertEqual((header[0], header[8], header[9], header[12:16], header[16:20]), (0x45, 1, 17, OWN, home))
        self.assertEqual(struct.unpack(">HHH", body[:6]), (3600, 3600, 8 + len(payload)))
        self.assertEqual(checksum(OWN + home + struct.pack(">BBH", 0, 17, 8 + len(payload)) + body), 0)
        self.assertEqual(body[8:], payload)
        local = ("10.0.0.1", "10.255.255.254", "172.16.0.1", "172.31.255.254", "192.168.0.1",
                 "192.168.255.254", "169.254.1.1")
        distant = ("8.8.8.8", "172.15.255.255", "172.32.0.1", "192.167.1.1", "192.169.1.1", "11.0.0.1",
                   "9.255.255.255", "169.253.1.1", "169.255.0.1", "255.255.255.255", "0.0.0.0", "224.0.0.1")
        for text in local + distant:
            accepted = bool(self.lib.xo_net_direct(out, 1600, PC_MAC, number(text), 3600, b"x", 1))
            self.assertEqual(accepted, text in local, text)
            self.assertEqual(bool(self.lib.xo_net_is_local(number(text))), text in local, text)
        self.assertEqual(self.lib.xo_net_direct(out, 1600, PC_MAC, number("169.254.36.60"), 3600, b"x", 1), 0)
        # Never to a broadcast or group hardware address, never without one.
        for mac in (BROADCAST, bytes([0x01, 0x00, 0x5e, 0, 0, 1]), None):
            self.assertEqual(self.lib.xo_net_direct(out, 1600, mac, number("192.168.1.23"), 3600, b"x", 1), 0)
        self.assertEqual(self.lib.xo_net_direct(out, 1600, PC_MAC, number("192.168.1.23"), 3600, bytes(1401), 1401), 0)
        self.assertEqual(self.lib.xo_net_direct(out, 45, PC_MAC, number("192.168.1.23"), 3600, b"abcd", 4), 0)
        self.assertEqual(self.lib.xo_net_direct(None, 1600, PC_MAC, number("192.168.1.23"), 3600, b"abcd", 4), 0)

    def test_log_lines_also_go_straight_to_the_listener(self):
        self.lib.xo_netlog_reset()
        out = ctypes.create_string_buffer(1600)
        home, far = int.from_bytes(bytes([192, 168, 1, 23]), "big"), int.from_bytes(bytes([8, 8, 8, 8]), "big")
        self.lib.xo_netlog_line(b"UN")
        self.lib.xo_netlog_line(b"DEUX")
        self.assertEqual(self.lib.xo_netlog_direct(out, 1600), 0)           # Nobody has commanded yet.
        self.lib.xo_netlog_listener(PC_MAC, far)                            # Refused listeners change nothing.
        self.lib.xo_netlog_listener(BROADCAST, home)
        self.lib.xo_netlog_listener(None, home)
        self.assertEqual(self.lib.xo_netlog_direct(out, 1600), 0)
        self.lib.xo_netlog_listener(PC_MAC, home)
        for text in (b"XO 00000 UN", b"XO 00001 DEUX"):
            length = self.lib.xo_netlog_direct(out, 1600)
            direct = out.raw[:length]
            self.assertEqual(self.lib.xo_netlog_direct(out, 1600), length)  # Does not take the line out.
            length = self.lib.xo_netlog_take(out, 1600)
            broadcast = out.raw[:length]
            self.assertEqual((direct[:6], direct[30:34], direct[22], direct[42:]),
                             (PC_MAC, bytes([192, 168, 1, 23]), 1, text))
            self.assertEqual((broadcast[:6], broadcast[30:34], broadcast[42:]), (BROADCAST, b"\xff" * 4, text))
        self.assertEqual(self.lib.xo_netlog_direct(out, 1600), 0)           # Nothing waits.
        self.lib.xo_netlog_listener(PC_MAC, far)                            # A refused one does not replace it.
        self.lib.xo_netlog_line(b"TROIS")
        length = self.lib.xo_netlog_direct(out, 1600)
        self.assertEqual((out.raw[30:34], out.raw[42:length]), (bytes([192, 168, 1, 23]), b"XO 00002 TROIS"))
        self.assertEqual(self.lib.xo_netlog_direct(out, 50), 0)             # Does not fit: nothing written.
        other = bytes([0x02, 0x11, 0x22, 0x33, 0x44, 0x55])                 # The latest accepted one wins.
        self.lib.xo_netlog_listener(other, int.from_bytes(bytes([10, 0, 0, 9]), "big"))
        self.lib.xo_netlog_direct(out, 1600)
        self.assertEqual((out.raw[:6], out.raw[30:34]), (other, bytes([10, 0, 0, 9])))
        self.lib.xo_netlog_reset()                                          # A reset forgets the listener.
        self.lib.xo_netlog_line(b"QUATRE")
        self.assertEqual(self.lib.xo_netlog_direct(out, 1600), 0)
        self.assertNotEqual(self.lib.xo_netlog_take(out, 1600), 0)
        self.lib.xo_netlog_reset()

    # ---- a second identity, and the DHCP client messages (Wi-Fi side)
    def test_answers_for_another_identity(self):
        mac, address = bytes.fromhex("0a0b0c0d0e0f"), bytes([192, 168, 1, 37])
        number = int.from_bytes(address, "big")
        out = ctypes.create_string_buffer(1600)

        def answer(data):
            length = self.lib.xo_net_answer(mac, number, data, len(data), out, 1600)
            return out.raw[:length]
        reply = answer(arp_request(target=address))
        self.assertEqual(reply[:14], PC_MAC + mac + b"\x08\x06")
        self.assertEqual(struct.unpack(">HHBBH6s4s6s4s", reply[14:42]), (1, 0x0800, 6, 4, 2, mac, address, PC_MAC, PC))
        echo = struct.pack(">BBHHH", 8, 0, 0, 1, 2) + b"bonjour"
        echo = echo[:2] + struct.pack(">H", checksum(echo)) + echo[4:]
        reply = answer(frame(ip(1, echo, destination=address), destination=mac))
        self.assertEqual((reply[:12], reply[26:30], reply[30:34], reply[34]), (PC_MAC + mac, address, PC, 0))
        self.assertEqual((checksum(reply[14:34]), checksum(reply[34:]), reply[42:]), (0, 0, b"bonjour"))
        # Not for that address, or a command: no answer from this identity.
        self.assertEqual(answer(arp_request()), b"")
        self.assertEqual(answer(frame(ip(1, echo))), b"")
        self.assertEqual(answer(frame(ip(17, udp(b"PING", destination=address), destination=address))), b"")
        self.assertEqual(self.lib.xo_net_answer(None, number, arp_request(target=address), 42, out, 1600), 0)
        self.assertEqual(self.lib.xo_net_answer(mac, 0, arp_request(target=address), 42, out, 1600), 0)
        # And the wired identity is untouched afterwards.
        self.assertEqual(self.feed(arp_request())[0][6:12], MAC)
        self.assertEqual(self.feed(arp_request(target=address))[0], b"")

    def dhcp_reply(self, mac, xid, kind, address=bytes([192, 168, 1, 37]), server=bytes([192, 168, 1, 1]),
                   options=None, operation=2, port=68, damage=False, with_checksum=True):
        if options is None:
            options = bytes([53, 1, kind, 54, 4]) + server + bytes([51, 4]) + struct.pack(">I", 3600) \
                + bytes([0, 1, 4, 255, 255, 255, 0, 3, 8]) + server + bytes(4) + b"\xff"
        bootp = struct.pack(">BBBBIHH4s4s4s4s", operation, 1, 6, 0, xid, 0, 0x8000, bytes(4), address, server,
                            bytes(4)) + mac + bytes(10) + bytes(192) + bytes.fromhex("63825363") + options
        body = udp(bootp, port=port, source_port=67, source=server, destination=b"\xff" * 4,
                   with_checksum=with_checksum, damage=damage)
        return frame(ip(17, body, source=server, destination=b"\xff" * 4), destination=BROADCAST)

    def test_dhcp_messages(self):
        mac = bytes.fromhex("0a0b0c0d0e0f")
        out = ctypes.create_string_buffer(b"\xa5" * 400, 400)
        length = self.lib.xo_dhcp_build(out, 342, mac, 0x12345678, 1, 0, 0)
        data = out.raw[:length]
        self.assertEqual((length, out.raw[342:]), (342, b"\xa5" * 58))
        self.assertEqual(data[:14], BROADCAST + mac + b"\x08\x00")
        header, body = data[14:34], data[34:]
        self.assertEqual((checksum(header), header[9], header[12:16], header[16:20]), (0, 17, bytes(4), b"\xff" * 4))
        self.assertEqual(struct.unpack(">HHH", body[:6]), (68, 67, 308))
        self.assertEqual(checksum(bytes(4) + b"\xff" * 4 + struct.pack(">BBH", 0, 17, 308) + body), 0)
        bootp = body[8:]
        self.assertEqual(struct.unpack(">BBBBIHH", bootp[:12]), (1, 1, 6, 0, 0x12345678, 0, 0x8000))
        self.assertEqual((bootp[12:28], bootp[28:34], bootp[34:236]), (bytes(16), mac, bytes(202)))
        self.assertEqual(bootp[236:], bytes.fromhex("63825363" "350101" "3703010333" "ff") + bytes(51))
        length = self.lib.xo_dhcp_build(out, 400, mac, 7, 3, 0xc0a80125, 0xc0a80101)
        self.assertEqual(out.raw[34 + 8 + 236:length],
                         bytes.fromhex("63825363" "350103" "3204c0a80125" "3604c0a80101" "3703010333" "ff") + bytes(39))
        for capacity, kind in ((341, 1), (400, 2), (400, 5), (400, 0)):     # Too small; not ours to send.
            self.assertEqual(self.lib.xo_dhcp_build(out, capacity, mac, 7, kind, 0, 0), 0)
        self.assertEqual(self.lib.xo_dhcp_build(None, 400, mac, 7, 1, 0, 0), 0)
        self.assertEqual(self.lib.xo_dhcp_build(out, 400, None, 7, 1, 0, 0), 0)

    def test_dhcp_answers(self):
        class Lease(ctypes.Structure):
            _fields_ = [(name, ctypes.c_uint32) for name in ("kind", "address", "server", "mask", "router", "seconds")]
        mac, xid = bytes.fromhex("0a0b0c0d0e0f"), 0x12345678

        def parse(data, for_mac=mac, for_xid=xid):
            lease = Lease()
            kind = self.lib.xo_dhcp_parse(data, len(data), for_mac, for_xid, ctypes.byref(lease))
            return kind, lease
        for kind in (2, 5, 6):
            got, lease = parse(self.dhcp_reply(mac, xid, kind))
            self.assertEqual((got, lease.kind), (kind, kind))
            self.assertEqual((lease.address, lease.server, lease.mask, lease.router, lease.seconds),
                             (0xc0a80125, 0xc0a80101, 0xffffff00, 0xc0a80101, 3600))
        good = self.dhcp_reply(mac, xid, 2)
        self.assertEqual(parse(self.dhcp_reply(mac, xid, 2, with_checksum=False))[0], 2)    # Checksum is optional.
        self.assertEqual(parse(good + bytes(30))[0], 2)                                     # Padding after it.
        for bad in (self.dhcp_reply(mac, xid + 1, 2),                   # Another transaction.
                    self.dhcp_reply(bytes(6), xid, 2),                  # For another device.
                    self.dhcp_reply(mac, xid, 2, operation=1),          # A request, not an answer.
                    self.dhcp_reply(mac, xid, 2, port=67),
                    self.dhcp_reply(mac, xid, 2, damage=True),          # Damaged in transit.
                    self.dhcp_reply(mac, xid, 2, options=bytes([53, 1, 2, 54, 200])),      # Option past the end.
                    good[:-60], good[:12] + b"\x86\xdd" + good[14:], b""):
            self.assertEqual(parse(bad)[0], 0)
        self.assertEqual(parse(self.dhcp_reply(mac, xid, 2, options=b"\xff"))[0], 0)       # No message type.
        self.assertEqual(self.lib.xo_dhcp_parse(good, len(good), mac, xid, None), 0)
        rng = random.Random(23)
        for _ in range(2000):                                           # Damaged answers are harmless.
            data = bytearray(good)
            for _ in range(rng.randrange(1, 6)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            parse(bytes(data[:rng.randrange(len(data) + 1)]))

    def test_random_frames_are_harmless(self):
        rng = random.Random(360)
        samples = [arp_request(), frame(ip(17, udp(b"PING"))), frame(ip(1, b"\x08\x00\xf7\xff" + bytes(4)))]
        for _ in range(3000):
            base = bytearray(rng.choice(samples) + bytes(rng.randrange(40)))
            for _ in range(rng.randrange(1, 6)):
                base[rng.randrange(len(base))] = rng.randrange(256)
            cut = rng.randrange(len(base) + 1)
            reply, command = self.feed(bytes(base[:cut]), capacity=rng.choice((0, 20, 42, 60, 1600)))
            self.assertLessEqual(command.length, 128)

    def test_log_queue(self):
        self.lib.xo_netlog_reset()
        out = ctypes.create_string_buffer(1600)
        self.assertEqual(self.lib.xo_netlog_take(out, 1600), 0)
        for ch in b"PREMIERE LIGNE\n\nDEUXIEME\ninachevee":
            self.lib.xo_netlog_char(bytes([ch]))
        self.lib.xo_netlog_char(b"\r")                                # Cursor moved: partial text dropped.
        for ch in b"TROISI\x01ME\n":
            self.lib.xo_netlog_char(bytes([ch]))
        self.lib.xo_netlog_line(b"DIRECTE")
        lines = []
        while True:
            length = self.lib.xo_netlog_take(out, 1600)
            if not length: break
            lines.append(out.raw[42:length].decode())
        self.assertEqual(lines, ["XO 00000 PREMIERE LIGNE", "XO 00001 DEUXIEME", "XO 00002 TROISI?ME",
                                 "XO 00003 DIRECTE"])
        # More lines than the queue holds: the oldest are lost and counted, the order is kept.
        for i in range(60):
            self.lib.xo_netlog_line(b"LIGNE %d" % i)
        self.assertEqual(self.lib.xo_netlog_dropped(), 12)
        kept = []
        while True:
            length = self.lib.xo_netlog_take(out, 1600)
            if not length: break
            kept.append(out.raw[51:length].decode())
        self.assertEqual(kept, ["LIGNE %d" % i for i in range(12, 60)])
        self.lib.xo_netlog_line(b"x" * 300)                           # Clipped to the line width.
        self.assertEqual(self.lib.xo_netlog_take(out, 1600), 42 + 9 + 99)
        self.lib.xo_netlog_line(b"TROP GRAND POUR CE TAMPON")
        self.assertEqual(self.lib.xo_netlog_take(out, 50), 0)         # Stays queued when it does not fit.
        self.assertNotEqual(self.lib.xo_netlog_take(out, 1600), 0)

    def test_commands(self):
        def parse(text):
            command = Command()
            kind = self.lib.xo_command_parse(text, len(text), ctypes.byref(command))
            return kind, command.buttons, command.milliseconds
        self.assertEqual(parse(b"PING"), (PING, 0, 150))
        self.assertEqual(parse(b"PING\r\n"), (PING, 0, 150))
        self.assertEqual(parse(b"TEXTE"), (TEXT, 0, 150))
        self.assertEqual(parse(b"INFO "), (INFO, 0, 150))
        self.assertEqual(parse(b"SON"), (SOUND, 0, 150))
        self.assertEqual(parse(b"MANETTE 1000"), (PAD, 0x1000, 150))
        self.assertEqual(parse(b"MANETTE 2"), (PAD, 2, 150))
        self.assertEqual(parse(b"MANETTE 0330 800"), (PAD, 0x330, 800))
        self.assertEqual(parse(b"MANETTE abcd 99999"), (PAD, 0xabcd, 5000))     # Capped at 5 s.
        self.assertEqual(parse(b"MANETTE 1000 "), (PAD, 0x1000, 150))            # Trailing space ignored.
        for text in (b"", b"PINGS", b"PING X", b"ping", b"MANETTE", b"MANETTE ", b"MANETTE 12345",
                     b"MANETTE 10G0", b"MANETTE 1000 0", b"MANETTE 1000 abc", b"MANETTE 1000 123456",
                     b"ETEINDRE", b"x" * 129):
            self.assertEqual(parse(text)[0], NONE)
        self.assertEqual(parse(b"USB"), (USB, 0, 150))
        # Numbered commands: the number is reported, the command is unchanged.
        def numbered(text):
            command = Command()
            return self.lib.xo_command_parse(text, len(text), ctypes.byref(command)), command.id, command.buttons
        self.assertEqual(numbered(b"#17 MANETTE 2000"), (PAD, 17, 0x2000))
        self.assertEqual(numbered(b"#99999999 PING"), (PING, 99999999, 0))
        self.assertEqual(numbered(b"PING"), (PING, 0, 0))
        for text in (b"#", b"# PING", b"#0 PING", b"#12", b"#12 ", b"#12PING", b"#123456789 PING",
                     b"#1a PING", b"#5 INCONNUE"):
            self.assertEqual(numbered(text)[0], NONE)
        self.assertEqual(self.lib.xo_command_parse(None, 4, ctypes.byref(Command())), NONE)
        self.assertEqual(self.lib.xo_command_parse(b"PING", 4, None), NONE)

    def test_usb_answer_lines(self):
        """The lines sent in answer to "USB" can be turned back into the bytes."""
        def line(controller, port, in_config, offset, data, count=None):
            out = ctypes.create_string_buffer(b"\xee" * 110, 110)
            size = self.lib.xo_netlog_usb_line(out, controller, port, in_config, offset, data,
                                               len(data) if count is None else count)
            self.assertEqual(out.raw[size], 0)
            self.assertEqual(out.raw[size + 1:], b"\xee" * (109 - size))    # Nothing written further.
            self.assertLess(size, 100)                                       # Fits a log line.
            return out.raw[:size].decode("ascii")
        device = bytes.fromhex("12010002ff0000405e0465070001010203 01".replace(" ", ""))
        self.assertEqual(line(1, 3, 0, 0, device), "U 1 3 D " + device.hex().upper())
        self.assertEqual(line(0, 5, 1, 0, b"\x09\x02"), "U 0 5 C 000 0902")
        self.assertEqual(line(1, 1, 1, 160, bytes(range(32))), "U 1 1 C 160 " + bytes(range(32)).hex().upper())
        self.assertEqual(line(1, 1, 1, 32, b""), "U 1 1 C 032 ")
        # Never more than 32 bytes on a line, whatever is asked.
        self.assertEqual(line(1, 2, 1, 64, bytes(range(200, 240)), 40),
                         "U 1 2 C 064 " + bytes(range(200, 232)).hex().upper())
        # A whole descriptor cut into lines the way the kernel does comes back intact.
        rng = random.Random(15)
        config = bytes(rng.randrange(256) for _ in range(153))
        back = bytearray()
        for offset in range(0, len(config), 32):
            words = line(1, 3, 1, offset, config[offset:offset + 32]).split()
            self.assertEqual(words[:4], ["U", "1", "3", "C"])
            self.assertEqual(int(words[4]), offset)
            back += bytes.fromhex(words[5])
        self.assertEqual(bytes(back), config)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DriverTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.nic = self.sim.devices[SMC]
        self.nic.net_memory = self.lib.xo_test_enet_memory()

    def start(self):
        self.assertEqual(self.lib.xo_enet_start(), 0)
        self.assertEqual(self.lib.xo_enet_started(), 1)

    def mac(self):
        return ctypes.string_at(self.lib.xo_enet_mac(), 6)

    def test_start_sequence(self):
        self.start()
        self.assertEqual((self.mac(), self.lib.xo_enet_mac_is_real()), (MAC, 1))
        writes = self.nic.net_writes
        # Same first steps as libxenon: interrupts off, reset, release.
        self.assertEqual(writes[:3], [(0x424, 0), (0x428, swap32(0x01805508)), (0x428, swap32(0x01005508))])
        # The address read before the reset is programmed back in both places.
        self.assertIn((0x460, swap32(0x380e0022)), writes)
        self.assertIn((0x464, swap32(0x48aabbcc)), writes)
        self.assertIn((0x478, swap32(0xf2050022)), writes)
        self.assertIn((0x47c, swap32(0x48aabbcc)), writes)
        self.assertEqual(writes[-2:], [(0x410, 0x00101c11), (0x400, 0x00001c01)])    # Receive, transmit on.
        # Rings inside the kernel's own memory, last descriptors marked.
        base = 0x00500000
        self.assertEqual((self.nic.net[0x404], self.nic.net[0x414]), (base, base + 0x8000))
        memory = ctypes.string_at(self.nic.net_memory, 0x10000)
        for i in range(16):
            tx = struct.unpack_from("<4I", memory, i * 16)
            rx = struct.unpack_from("<4I", memory, 0x8000 + i * 16)
            self.assertEqual(tx, (0, 0, 0, 0x80000000 if i == 15 else 0))
            self.assertEqual(rx, (0, 0xc0000000, base + 0x8100 + i * 1528, 1528 | (0x80000000 if i == 15 else 0)))
        self.assertEqual(self.nic.phy_writes, [])                     # Link already up: not restarted.
        self.assertEqual([w for w in self.sim.writes if w[0] & ~0xfff != SMC], [])   # Nothing elsewhere.
        self.assertEqual(self.lib.xo_enet_link(), 1)

    def test_made_up_address_when_none_is_left(self):
        for high, low in ((0, 0), (0x380effff, 0xffffffff), (0x380e0122, 0x48aabbcc)):   # None, erased, multicast.
            self.nic.net[0x460], self.nic.net[0x464] = swap32(high), swap32(low)
            self.start()
            self.assertEqual((self.mac(), self.lib.xo_enet_mac_is_real()), (b"\x02XENOS", 0))
            self.assertEqual(self.mac()[0] & 3, 2)                    # Local, not multicast.

    def test_transceiver_address_and_restart(self):
        self.nic.phy_select = 0                                       # The other console revisions.
        self.start()
        self.assertEqual(self.lib.xo_enet_link(), 1)
        self.nic.phy[1] = 0x7809                                      # No cable.
        self.start()
        self.assertEqual(self.nic.phy_writes, [(0, 0x9000)])          # Restarted once to negotiate.
        self.assertEqual(self.lib.xo_enet_link(), 0)
        self.nic.phy[1] = 0x782d
        self.assertEqual(self.lib.xo_enet_link(), 1)
        self.nic.phy_select = 0x7c0                                   # No transceiver answers at all.
        self.start()
        self.assertEqual(self.lib.xo_enet_link(), 0)

    def test_frames_are_sent_exactly(self):
        self.start()
        frames = [bytes((i * 3 + n) & 255 for i in range(n)) for n in (14, 42, 60, 61, 590, 1514)]
        for data in frames:
            self.assertEqual(self.lib.xo_enet_send(data, len(data)), 0)
        self.assertEqual(self.nic.sent, [data.ljust(60, b"\0") for data in frames])   # Short ones padded.
        for bad in (b"", bytes(13), bytes(1515)):
            self.assertNotEqual(self.lib.xo_enet_send(bad, len(bad)), 0)
        self.assertNotEqual(self.lib.xo_enet_send(None, 60), 0)
        self.assertEqual(len(self.nic.sent), len(frames))
        # Three times around the ring of 16 descriptors.
        for i in range(48):
            data = struct.pack(">I", i) * 20
            self.assertEqual(self.lib.xo_enet_send(data, len(data)), 0)
        self.assertEqual(self.nic.sent[-48:], [struct.pack(">I", i) * 20 for i in range(48)])

    def test_full_ring_is_reported_not_overwritten(self):
        self.start()
        self.nic.transmitting = False                                 # The controller takes nothing.
        results = [self.lib.xo_enet_send(bytes([i]) * 60, 60) for i in range(18)]
        self.assertEqual(results[:16], [0] * 16)
        self.assertNotEqual(results[16], 0)
        self.assertNotEqual(results[17], 0)
        self.assertLess(self.sim.time, 100)                           # Gave up quickly.
        self.nic.transmitting = True
        self.nic.transmit()
        self.assertEqual(self.nic.sent, [bytes([i]) * 60 for i in range(16)])   # None was replaced.
        self.assertEqual(self.lib.xo_enet_send(b"\x77" * 60, 60), 0)

    def test_frames_are_received_exactly(self):
        self.start()
        out = ctypes.create_string_buffer(1530)
        self.assertEqual(self.lib.xo_enet_receive(out, 1528), 0)
        frames = [bytes((i * 5 + n) & 255 for i in range(n)) for n in (60, 64, 342, 1518)]
        for data in frames:
            self.assertTrue(self.nic.deliver(data))
        for data in frames:
            out[1528:1530] = b"\xa5\xa5"
            length = self.lib.xo_enet_receive(out, 1528)
            self.assertEqual(out.raw[:length], data)
            self.assertEqual(out.raw[1528:], b"\xa5\xa5")
        self.assertEqual(self.lib.xo_enet_receive(out, 1528), 0)
        for i in range(48):                                           # Around the ring.
            self.assertTrue(self.nic.deliver(struct.pack(">I", i) * 16))
            self.assertEqual(self.lib.xo_enet_receive(out, 1528), 64)
            self.assertEqual(out.raw[:4], struct.pack(">I", i))
        # A frame larger than the caller's room is dropped, not truncated, and the ring moves on.
        self.assertTrue(self.nic.deliver(bytes(200)))
        self.assertTrue(self.nic.deliver(b"\x42" * 60))
        self.assertEqual(self.lib.xo_enet_receive(out, 100), 0)
        self.assertEqual(self.lib.xo_enet_receive(out, 100), 60)
        self.assertEqual(self.lib.xo_enet_receive(None, 100), 0)

    def test_ping_and_log_through_the_driver(self):
        """What the kernel's network turn does, end to end on the simulator."""
        self.start()
        self.lib.xo_net_configure(self.mac())
        self.lib.xo_netlog_reset()
        echo = struct.pack(">BBHHH", 8, 0, 0, 1, 1) + b"ping de test"
        echo = echo[:2] + struct.pack(">H", checksum(echo)) + echo[4:]
        self.nic.deliver(arp_request().ljust(60, b"\0"))
        self.nic.deliver(frame(ip(1, echo)).ljust(60, b"\0"))
        self.nic.deliver(frame(ip(17, udp(b"PING")), destination=BROADCAST))
        incoming, outgoing = ctypes.create_string_buffer(1528), ctypes.create_string_buffer(1528)
        commands = []
        while True:
            length = self.lib.xo_enet_receive(incoming, 1528)
            if not length: break
            command = NetCommand()
            reply = self.lib.xo_net_input(incoming.raw[:length], length, outgoing, 1528, ctypes.byref(command))
            if reply: self.assertEqual(self.lib.xo_enet_send(outgoing.raw[:reply], reply), 0)
            if command.length: commands.append(bytes(command.text[:command.length]))
        self.assertEqual(commands, [b"PING"])
        self.lib.xo_netlog_line(b"PONG 12 S")
        length = self.lib.xo_netlog_take(outgoing, 1528)
        self.assertEqual(self.lib.xo_enet_send(outgoing.raw[:length], length), 0)
        arp_reply, ping_reply, log = self.nic.sent
        self.assertEqual(arp_reply[12:14] + arp_reply[20:22], b"\x08\x06\x00\x02")
        self.assertEqual((ping_reply[23], ping_reply[34], ping_reply[42:54]), (1, 0, b"ping de test"))
        self.assertEqual(log[:6] + log[42:], BROADCAST + b"XO 00000 PONG 12 S".ljust(18, b"\0"))


if __name__ == "__main__":
    unittest.main()
