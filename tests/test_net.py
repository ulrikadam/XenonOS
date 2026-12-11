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
import subprocess
import unittest
from native_video import (EXPORTS, ROOT, Command, DELAY_HOOK, NetCommand, READ_HOOK, WRITE_HOOK, find_zig,
                          load_renderer)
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
        self.assertEqual(bootp[236:], bytes.fromhex("63825363" "350101" "370401030633" "ff") + bytes(50))
        length = self.lib.xo_dhcp_build(out, 400, mac, 7, 3, 0xc0a80125, 0xc0a80101)
        self.assertEqual(out.raw[34 + 8 + 236:length],
                         bytes.fromhex("63825363" "350103" "3204c0a80125" "3604c0a80101" "370401030633" "ff") + bytes(38))
        # M101: asking again for an address held names no server.
        length = self.lib.xo_dhcp_build(out, 400, mac, 7, 3, 0xc0a80125, 0)
        self.assertEqual(out.raw[34 + 8 + 236:length],
                         bytes.fromhex("63825363" "350103" "3204c0a80125" "370401030633" "ff") + bytes(44))
        for capacity, kind in ((341, 1), (400, 2), (400, 5), (400, 0)):     # Too small; not ours to send.
            self.assertEqual(self.lib.xo_dhcp_build(out, capacity, mac, 7, kind, 0, 0), 0)
        self.assertEqual(self.lib.xo_dhcp_build(None, 400, mac, 7, 1, 0, 0), 0)
        self.assertEqual(self.lib.xo_dhcp_build(out, 400, None, 7, 1, 0, 0), 0)

    def test_dhcp_answers(self):
        class Lease(ctypes.Structure):
            _fields_ = [(name, ctypes.c_uint32) for name in ("kind", "address", "server", "mask", "router", "seconds",
                                                               "dns")]
        mac, xid = bytes.fromhex("0a0b0c0d0e0f"), 0x12345678

        def parse(data, for_mac=mac, for_xid=xid):
            lease = Lease()
            kind = self.lib.xo_dhcp_parse(data, len(data), for_mac, for_xid, ctypes.byref(lease))
            return kind, lease
        for kind in (2, 5, 6):
            got, lease = parse(self.dhcp_reply(mac, xid, kind))
            self.assertEqual((got, lease.kind), (kind, kind))
            self.assertEqual((lease.address, lease.server, lease.mask, lease.router, lease.seconds, lease.dns),
                             (0xc0a80125, 0xc0a80101, 0xffffff00, 0xc0a80101, 3600, 0))
        # M101: the name server, the first of those given (kept for later).
        names = bytes([53, 1, 5, 54, 4, 192, 168, 1, 1, 6, 8, 192, 168, 1, 254, 9, 9, 9, 9, 255])
        self.assertEqual(parse(self.dhcp_reply(mac, xid, 5, options=names))[1].dns, 0xc0a801fe)
        short = bytes([53, 1, 5, 6, 3, 192, 168, 1, 255])
        self.assertEqual(parse(self.dhcp_reply(mac, xid, 5, options=short))[1].dns, 0)     # Too short: none.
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
        for i in range(140):                                          # M120: the queue holds 128 lines.
            self.lib.xo_netlog_line(b"LIGNE %d" % i)
        self.assertEqual(self.lib.xo_netlog_dropped(), 12)
        kept = []
        while True:
            length = self.lib.xo_netlog_take(out, 1600)
            if not length: break
            kept.append(out.raw[51:length].decode())
        self.assertEqual(kept, ["LIGNE %d" % i for i in range(12, 140)])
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

    def test_what_was_found(self):
        # M115: said in the journal at power-on, never the address itself.
        ADDRESS, TRANSCEIVER, AT_ONE, LINKED, RESTARTED = 1, 2, 4, 8, 16
        self.start()
        self.assertEqual(self.lib.xo_enet_found(), ADDRESS | TRANSCEIVER | AT_ONE | LINKED)
        self.nic.phy_select = 0
        self.nic.phy[1] = 0x7809                                      # No cable.
        self.start()
        self.assertEqual(self.lib.xo_enet_found(), ADDRESS | TRANSCEIVER | RESTARTED)
        self.nic.net[0x460], self.nic.net[0x464] = 0, 0                  # No address left.
        self.nic.phy_select = 0x7c0                                   # No transceiver answers.
        self.start()
        self.assertEqual(self.lib.xo_enet_found(), 0)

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



# ---- The DHCP client (M101): the cable's lease, and the Wi-Fi's renewals ----
IDLE, SELECTING, REQUESTING, BOUND, RENEWING, GAVE_UP = range(6)
DISCOVER, OFFER, REQUEST, ACK, NAK = 1, 2, 3, 5, 6
BOX_MAC = bytes.fromhex("0a0b0c0d0e0f")                     # The console's, in these tests.
LAN, ROUTER, NAMES = bytes([192, 168, 1, 37]), bytes([192, 168, 1, 1]), bytes([192, 168, 1, 254])
LAN_N = int.from_bytes(LAN, "big")


class Client(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in (
        "state", "xid", "tries", "sent_at", "refused", "offered", "server", "address", "mask", "router", "dns",
        "seconds", "bound_at", "noted", "changed")]


class Lease(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("kind", "address", "server", "mask", "router", "seconds", "dns")]


def box_answer(xid, kind, address=LAN, seconds=3600, names=NAMES, mac=BOX_MAC, server=ROUTER):
    """An answer of the home router, built here independently of the kernel."""
    options = bytes([53, 1, kind, 54, 4]) + server
    if seconds is not None:
        options += bytes([51, 4]) + struct.pack(">I", seconds)
    options += bytes([1, 4, 255, 255, 255, 0, 3, 4]) + server
    if names:
        options += bytes([6, len(names)]) + names
    bootp = struct.pack(">BBBBIHH4s4s4s4s", 2, 1, 6, 0, xid, 0, 0x8000, bytes(4), address, server, bytes(4)) \
        + mac + bytes(10) + bytes(192) + bytes.fromhex("63825363") + options + b"\xff"
    body = udp(bootp, port=68, source_port=67, source=server, destination=b"\xff" * 4)
    return frame(ip(17, body, source=server, destination=b"\xff" * 4), destination=BROADCAST)


def asked(data):
    """What the console sent, read here: (kind, xid, ciaddr, flags, options)."""
    assert len(data) == 342 and data[:6] == BROADCAST and data[12:14] == b"\x08\x00", "not a broadcast of 342 bytes"
    assert checksum(data[14:34]) == 0 and data[26:34] == bytes(4) + b"\xff" * 4, "its IP header"
    assert struct.unpack(">HHH", data[34:40]) == (68, 67, 308), "its ports"
    assert checksum(bytes(4) + b"\xff" * 4 + struct.pack(">BBH", 0, 17, 308) + data[34:]) == 0, "its UDP checksum"
    bootp = data[42:]
    assert bootp[:4] == bytes([1, 1, 6, 0]) and bootp[28:34] == data[6:12], "its BOOTP header"
    options, at = {}, 240
    while bootp[at] != 255:
        if bootp[at] == 0:
            at += 1
            continue
        options[bootp[at]] = bootp[at + 2:at + 2 + bootp[at + 1]]
        at += 2 + bootp[at + 1]
    return options[53][0], struct.unpack(">I", bootp[4:8])[0], bootp[12:16], bootp[10:12], options


class Driven:
    """The client, stepped as the main loop does."""
    def __init__(self, lib, mac=BOX_MAC):
        self.lib, self.mac, self.c = lib, mac, Client()

    def start(self, xid):
        self.lib.xo_dhcp_start(ctypes.byref(self.c), xid)

    def step(self, now, data=None, capacity=400):
        out = ctypes.create_string_buffer(b"\xa5" * (capacity + 2), capacity + 2)
        length = self.lib.xo_dhcp_step(ctypes.byref(self.c), self.mac, now & 0xffffffff, data,
                                       len(data) if data else 0, out, capacity)
        assert out.raw[capacity:] == b"\xa5\xa5" and length <= capacity, "written past the room given"
        return out.raw[:length]

    def renews_in(self, now):
        return self.lib.xo_dhcp_renews_in(ctypes.byref(self.c), now & 0xffffffff)

    def take(self, now, xid=0x51ab0001, seconds=3600):
        """From nothing to a lease: DISCOVER, OFFER, REQUEST, ACK. Returns when it was granted."""
        self.start(xid)
        assert asked(self.step(now))[:2] == (DISCOVER, xid), "the first DISCOVER"
        kind, number, _, _, options = asked(self.step(now + 5, box_answer(xid, OFFER, seconds=seconds)))
        assert (kind, number, options[50], options[54]) == (REQUEST, xid, LAN, ROUTER), "the REQUEST of the offer"
        assert self.step(now + 9, box_answer(xid, ACK, seconds=seconds)) == b"", "nothing sent on the ACK"
        assert (self.c.state, self.c.address, self.c.changed) == (BOUND, LAN_N, 1), "the lease held"
        self.c.changed = 0
        return (now + 9) & 0xffffffff


def run_dhcp_rules(lib):
    """Every rule of the client and of the cable's address, in one go (AssertionError: the rule broken)."""
    d = Driven(lib)
    d.start(7)
    asked(d.step(0))
    d.step(1, box_answer(7, OFFER, address=bytes([8, 8, 8, 8])))
    assert d.c.state == SELECTING, "an offer of a public address taken"
    asked(d.step(2, box_answer(7, OFFER)))
    d.step(3, box_answer(7, ACK, address=bytes([192, 168, 1, 99])))
    assert (d.c.state, d.c.address) == (REQUESTING, 0), "an answer for another address than the offer taken"
    d.step(4, box_answer(7, ACK))
    assert (d.c.state, d.c.dns) == (BOUND, int.from_bytes(NAMES, "big")), "the name server not read"
    d.c.changed = 0
    # Half way through: asked again, no server named, every ten seconds.
    assert d.step(4 + 1799999) == b"", "asked again before half way"
    kind, xid, ciaddr, flags, options = asked(d.step(4 + 1800000))
    assert (kind, xid, ciaddr, flags, options[50]) == (REQUEST, 7, bytes(4), b"\x80\x00", LAN), "the renewal's form"
    assert 54 not in options, "the server named in a renewal"
    assert d.step(4 + 1809999) == b"", "a renewal asked again too soon"
    assert d.step(4 + 1810000)[:1], "the renewal not repeated"
    d.step(4 + 1810001, box_answer(7, ACK, address=bytes([192, 168, 1, 99])))
    assert (d.c.state, d.c.address) == (RENEWING, LAN_N), "another address taken on a renewal"
    # Run out: given up, then asked afresh in a new transaction.
    assert d.step(4 + 3600000) == b"", "something sent as the lease ran out"
    assert (d.c.state, d.c.address) == (SELECTING, 0), "the lease never runs out"
    assert d.c.changed == 1, "the lease run out unseen"
    d.c.changed = 0
    assert asked(d.step(4 + 3600001))[:2] == (DISCOVER, 8), "the new transaction"
    # Refusals: a pause each time, four in a row and it gives up.
    now, xid = 4 + 3600002, 8
    asked(d.step(now, box_answer(xid, OFFER)))
    for refusal in range(1, 5):
        assert d.step(now + 1, box_answer(xid, NAK)) == b"" and d.c.refused == refusal, "a refusal not counted"
        xid += 1
        if refusal == 4: break
        assert d.step(now + 1) == b"" and d.step(now + 2000) == b"", "a refusal answered in a tight loop"
        assert asked(d.step(now + 2001))[:2] == (DISCOVER, xid), "asked afresh after a refusal"
        now += 2001
        asked(d.step(now, box_answer(xid, OFFER)))
    assert d.c.state == GAVE_UP and d.step(now + 30000) == b"", "refusals never end"
    # V1.46.0: not for good: asked afresh half a minute after it gave up.
    assert asked(d.step(now + 30001))[0] == DISCOVER and d.c.state == SELECTING, "asked afresh after half a minute"
    # Four tries, two seconds apart, then it gives up.
    d.start(20)
    sends = [t for t in range(0, 12001, 500) if d.step(t)]
    assert sends == [0, 2000, 4000, 6000] and d.c.state == GAVE_UP, "the tries: %r" % sends
    # Long leases are counted up to 23 days; none given: a day.
    assert d.renews_in(d.take(0, xid=30, seconds=10 ** 9)) == 1000000000, "the lease counted without a cap"
    assert d.renews_in(d.take(0, xid=31, seconds=0)) == 43200000, "a lease of no length"
    # Stopped: the address held is given up, and that is seen.
    lib.xo_dhcp_stop(ctypes.byref(d.c))
    assert (d.c.state, d.c.address, d.c.changed) == (IDLE, 0, 1), "the address given up unseen"
    # The cable's address given by the router: its subnet's broadcast taken, kept after the Wi-Fi's turn.
    lib.xo_net_configure(MAC)
    out = ctypes.create_string_buffer(1600)
    try:
        lib.xo_net_set_wired(LAN_N, 0xffffff00)
        subnet = bytes([192, 168, 1, 255])
        data = frame(ip(17, udp(b"PING", destination=subnet), destination=subnet), destination=BROADCAST)
        command = NetCommand()
        lib.xo_net_input(data, len(data), out, 1600, ctypes.byref(command))
        assert command.length == 4, "the subnet's broadcast not taken"
        lib.xo_net_answer(bytes([2, 0, 0, 0, 0, 9]), 0xc0a80150, data, len(data), out, 1600)
        data = arp_request(target=LAN)
        length = lib.xo_net_input(data, len(data), out, 1600, ctypes.byref(NetCommand()))
        assert length == 42 and out.raw[28:32] == LAN, "the given address forgotten after the Wi-Fi's turn"
    finally:
        lib.xo_net_set_wired(0, 0)


# Rules taken out of kernel/net.c one at a time: each must be noticed.
NET_FAULTS = [
    ("a public address taken",
     "        if (c->state == XO_DHCP_SELECTING && kind == XO_DHCP_OFFER && got.server && xo_net_is_local(got.address)) {",
     "        if (c->state == XO_DHCP_SELECTING && kind == XO_DHCP_OFFER && got.server) {"),
    ("another address than the offer taken",
     "            && ((c->state == XO_DHCP_REQUESTING && got.address == c->offered" + chr(10),
     "            && ((c->state == XO_DHCP_REQUESTING" + chr(10)),
    ("another address taken on a renewal",
     "                || (c->state == XO_DHCP_RENEWING && got.address == c->address))) {",
     "                || (c->state == XO_DHCP_RENEWING))) {"),
    ("the name server not read", "        else if (option == 6u && size >= 4u) out->dns = be32(value);\n", ""),
    ("renewed at the end, not half way", "        if (now_ms - c->bound_at < whole / 2u) return 0;",
     "        if (now_ms - c->bound_at < whole) return 0;"),
    ("the server named in a renewal",
     "        return xo_dhcp_build(out, capacity, mac, c->xid, XO_DHCP_REQUEST, c->address, 0);",
     "        return xo_dhcp_build(out, capacity, mac, c->xid, XO_DHCP_REQUEST, c->address, c->server);"),
    ("the renewal not repeated", "        if (c->tries && now_ms - c->sent_at < XO_DHCP_RENEW_EVERY_MS) return 0;",
     "        if (c->tries) return 0;"),
    ("the lease never runs out", "        if (now_ms - c->bound_at >= whole) {        /* Run out without an answer. */",
     "        if (0) {"),
    ("a refusal answered in a tight loop", "            c->tries = 1;                           /* Asked afresh after a pause: a router refusing */",
     "            c->tries = 0;"),
    ("refusals never end", "            if (++c->refused >= XO_DHCP_TRIES) {", "            if (++c->refused >= 0xffffffffu) {"),
    ("no end to the tries", "    if (c->tries >= XO_DHCP_TRIES) {", "    if (c->tries >= 0xffffffffu) {"),
    ("the lease counted without a cap", "    if (seconds > XO_DHCP_LONGEST) seconds = XO_DHCP_LONGEST;\n", ""),
    ("the address given up unseen", "    if (c->address) c->changed = 1;\n    c->address = c->mask", "    c->address = c->mask"),
    ("the subnet's broadcast not taken", " || destination == wired_broadcast;", ";"),
    ("the given address forgotten after the Wi-Fi's turn",
     "    me_address = mac && address ? address : wired_address;", "    me_address = mac && address ? address : XO_NET_ADDRESS;"),
]
NET_EXPORTS = ("xo_net_configure", "xo_net_input", "xo_net_answer", "xo_net_set_wired", "xo_net_wired", "xo_dhcp_start",
               "xo_dhcp_stop", "xo_dhcp_renew", "xo_dhcp_bound", "xo_dhcp_step", "xo_dhcp_renews_in", "xo_dhcp_build",
               "xo_dhcp_parse")
_built = 0


def build_net(change=None):
    """kernel/net.c alone, perhaps with one rule taken out, as a library of its own."""
    global _built
    text = (ROOT / "kernel/net.c").read_text(encoding="utf-8")
    if change:
        assert text.count(change[0]) == 1, change[0]
        text = text.replace(*change)
    _built += 1
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    name = "net%d" % _built
    source, obj, dll = out / (name + ".c"), out / (name + ".obj"), out / (name + ".dll")
    source.write_text(text, encoding="utf-8", newline="\n")
    result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                             "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow",
                             "-Werror", "-I", str(ROOT / "include"), "-c", str(source), "-o", str(obj)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in NET_EXPORTS), str(obj)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for e in NET_EXPORTS:
        function = getattr(lib, e)
        function.restype, function.argtypes = EXPORTS[e]
    return lib


def net_scenario(lib):
    try:
        run_dhcp_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DhcpClientTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.d = Driven(self.lib)
        self.lib.xo_net_configure(MAC)

    def tearDown(self):
        self.lib.xo_net_set_wired(0, 0)

    def test_every_rule_holds(self):
        self.assertIsNone(net_scenario(self.lib))

    def test_a_lease_from_nothing(self):
        d, c = self.d, self.d.c
        self.assertEqual((d.step(0), c.state), (b"", IDLE))                 # Never started: nothing.
        d.start(0x1234)
        self.assertEqual((c.state, c.xid, c.address), (SELECTING, 0x1234, 0))
        sent = d.step(100)
        kind, xid, ciaddr, flags, options = asked(sent)
        self.assertEqual(sent[6:12], BOX_MAC)
        self.assertEqual((kind, xid, ciaddr, flags), (DISCOVER, 0x1234, bytes(4), b"\x80\x00"))
        self.assertEqual(options, {53: bytes([1]), 55: bytes([1, 3, 6, 51])})  # Mask, router, names, lease.
        for t in (101, 1000, 2099):                                         # Waiting for an offer.
            self.assertEqual(d.step(t), b"")
        for wrong in (box_answer(0x1235, OFFER),                            # Another transaction,
                      box_answer(0x1234, OFFER, mac=bytes(6)),              # another device,
                      box_answer(0x1234, OFFER, address=bytes([8, 8, 8, 8])),       # a public address,
                      box_answer(0x1234, ACK), box_answer(0x1234, NAK)):    # not an offer.
            self.assertEqual(d.step(150, wrong), b"")
            self.assertEqual((c.state, c.address, c.refused), (SELECTING, 0, 0))
        kind, xid, ciaddr, flags, options = asked(d.step(200, box_answer(0x1234, OFFER)))
        self.assertEqual((kind, xid, ciaddr, flags), (REQUEST, 0x1234, bytes(4), b"\x80\x00"))
        self.assertEqual(options, {53: bytes([3]), 50: LAN, 54: ROUTER, 55: bytes([1, 3, 6, 51])})
        self.assertEqual((c.state, c.offered, c.server), (REQUESTING, LAN_N, 0xc0a80101))
        self.assertEqual(d.step(210, box_answer(0x1234, OFFER)), b"")       # A second offer: not taken.
        self.assertEqual(d.step(220, box_answer(0x1234, ACK, address=bytes([192, 168, 1, 99]))), b"")
        self.assertEqual(d.step(230, box_answer(0x1234, ACK, address=bytes([10, 0, 0, 1]))), b"")
        self.assertEqual(c.state, REQUESTING)
        self.assertEqual(d.step(240, box_answer(0x1234, ACK)), b"")
        self.assertEqual((c.state, c.address, c.mask, c.router, c.dns, c.seconds),
                         (BOUND, LAN_N, 0xffffff00, 0xc0a80101, 0xc0a801fe, 3600))
        self.assertEqual((c.bound_at, c.noted, c.changed, c.tries), (240, 1, 1, 0))
        self.assertEqual((d.renews_in(240), d.renews_in(1000240), d.renews_in(1800240)), (1800000, 800000, 0))
        self.assertEqual(d.step(241, box_answer(0x1234, ACK)), b"")         # The same ACK again: nothing new.
        self.assertEqual(c.bound_at, 240)

    def test_requests_are_tried_four_times(self):
        d, c = self.d, self.d.c
        d.start(9)
        asked(d.step(0))
        self.assertEqual(asked(d.step(10, box_answer(9, OFFER)))[0], REQUEST)
        sends = [t for t in range(10, 12011, 1000) if d.step(t)]
        self.assertEqual(sends, [2010, 4010, 6010])                         # Three more: four in all.
        self.assertEqual(c.state, GAVE_UP)
        self.assertEqual(d.step(9000, box_answer(9, ACK)), b"")             # Too late: given up.
        self.assertEqual((c.state, c.address), (GAVE_UP, 0))
        self.lib.xo_dhcp_renew(ctypes.byref(c))                             # Y: asked afresh, at once.
        self.assertEqual((c.state, c.tries), (SELECTING, 0))
        self.assertEqual(asked(d.step(9001))[:2], (DISCOVER, 9))

    def test_y_asks_again_now(self):
        d, c = self.d, self.d.c
        granted = d.take(1000)
        self.lib.xo_dhcp_renew(ctypes.byref(c))
        self.assertEqual(c.state, RENEWING)
        self.assertEqual(d.renews_in(granted + 1), 0)
        kind, _, ciaddr, _, options = asked(d.step(granted + 1))
        self.assertEqual((kind, ciaddr, options[50]), (REQUEST, bytes(4), LAN))
        self.assertNotIn(54, options)
        self.assertEqual(d.step(granted + 2, box_answer(c.xid, ACK)), b"")
        self.assertEqual((c.state, c.bound_at, c.changed), (BOUND, granted + 2, 0))     # Same address: no change.
        self.lib.xo_dhcp_stop(ctypes.byref(c))
        self.lib.xo_dhcp_renew(ctypes.byref(c))                             # Stopped: Y does nothing.
        self.assertEqual((c.state, d.step(granted + 3)), (IDLE, b""))
        self.assertEqual(d.step(granted + 4, box_answer(c.xid, ACK)), b"")  # Nor does an answer.
        self.assertEqual((c.state, c.address), (IDLE, 0))

    def test_another_address_on_a_renewal_is_a_change(self):
        d, c = self.d, self.d.c
        granted = d.take(0)
        self.lib.xo_dhcp_renew(ctypes.byref(c))
        asked(d.step(granted + 1))
        d.step(granted + 2, box_answer(c.xid, NAK))                         # Refused: given up, seen.
        self.assertEqual((c.state, c.address, c.changed, c.refused), (SELECTING, 0, 1, 1))
        c.changed = 0
        asked(d.step(granted + 2002))
        asked(d.step(granted + 2003, box_answer(c.xid, OFFER, address=bytes([192, 168, 1, 50]))))
        d.step(granted + 2004, box_answer(c.xid, ACK, address=bytes([192, 168, 1, 50])))
        self.assertEqual((c.state, c.address, c.changed, c.refused), (BOUND, 0xc0a80132, 1, 0))

    def test_a_lease_given_elsewhere(self):
        # The Wi-Fi's first lease is obtained while connecting: its time starts at the next step.
        d, c = self.d, self.d.c
        lease = Lease(5, LAN_N, 0xc0a80101, 0xffffff00, 0xc0a80101, 100, 0)
        self.lib.xo_dhcp_bound(ctypes.byref(c), 77, ctypes.byref(lease))
        self.assertEqual((c.state, c.xid, c.address, c.seconds, c.noted, c.changed), (BOUND, 77, LAN_N, 100, 0, 0))
        self.assertEqual(d.renews_in(5000), 0)                              # Not counted yet.
        self.lib.xo_dhcp_renew(ctypes.byref(c))                             # Nor asked again before then.
        self.assertEqual(c.state, BOUND)
        self.assertEqual(d.step(5000), b"")
        self.assertEqual((c.noted, c.bound_at, d.renews_in(5000)), (1, 5000, 50000))
        self.assertEqual(d.step(54999), b"")
        self.assertEqual(asked(d.step(55000))[:2], (REQUEST, 77))
        self.lib.xo_dhcp_bound(None, 1, ctypes.byref(lease))
        self.lib.xo_dhcp_bound(ctypes.byref(c), 1, None)
        self.assertEqual(c.xid, 77)

    def test_the_clock_turning_over(self):
        d, c = self.d, self.d.c
        granted = d.take(0xffffffff - 1000)                                 # 49.7 days after power-on.
        self.assertEqual(granted, 0xffffffff - 991)
        self.assertEqual(d.renews_in(granted + 5000), 1795000)              # Past the turn of the clock.
        self.assertEqual(d.step(granted + 1799999), b"")
        self.assertEqual(asked(d.step(granted + 1800000))[0], REQUEST)
        d.step(granted + 3599999)                                           # Asked again: not run out yet.
        self.assertEqual((c.state, c.address), (RENEWING, LAN_N))
        self.assertEqual(d.step(granted + 3600000), b"")
        self.assertEqual((c.state, c.address), (SELECTING, 0))

    def test_lease_lengths(self):
        for seconds, half in ((1, 500), (3600, 1800000), (2000000, 1000000000), (2000001, 1000000000),
                              (0xffffffff, 1000000000), (0, 43200000), (None, 43200000)):
            with self.subTest(seconds=seconds):
                granted = self.d.take(70, seconds=seconds)
                self.assertEqual(self.d.renews_in(granted), half)

    def test_damaged_answers_are_harmless(self):
        rng = random.Random(101)
        d, c = self.d, self.d.c
        for round_ in range(300):
            xid = 0x7000 + round_
            d.start(xid)
            asked(d.step(0))
            samples = [box_answer(xid, kind) for kind in (OFFER, ACK, NAK)]
            for t in range(1, 40):
                data = bytearray(rng.choice(samples))
                for _ in range(rng.randrange(0, 4)):
                    data[rng.randrange(len(data))] = rng.randrange(256)
                d.step(t * 7, bytes(data[:rng.randrange(len(data) + 1)]), capacity=rng.choice((0, 100, 341, 342, 400)))
                self.assertIn(c.state, (SELECTING, REQUESTING, BOUND, RENEWING, GAVE_UP))
                self.assertTrue(c.address == 0 or self.lib.xo_net_is_local(c.address), hex(c.address))

    def test_no_room_and_nothing_given(self):
        d, c = self.d, self.d.c
        d.start(5)
        self.assertEqual(d.step(0, capacity=341), b"")                      # No room: nothing written.
        self.assertEqual(asked(d.step(2000))[0], DISCOVER)
        out = ctypes.create_string_buffer(400)
        self.assertEqual(self.lib.xo_dhcp_step(None, BOX_MAC, 0, None, 0, out, 400), 0)
        self.assertEqual(self.lib.xo_dhcp_step(ctypes.byref(c), None, 4000, None, 0, out, 400), 0)
        self.assertEqual(self.lib.xo_dhcp_renews_in(None, 0), 0)
        for name in ("xo_dhcp_stop", "xo_dhcp_renew"):
            getattr(self.lib, name)(None)
        self.lib.xo_dhcp_start(None, 1)

    def test_the_cable_address_from_the_router(self):
        self.lib.xo_net_set_wired(LAN_N, 0xffffff00)
        self.assertEqual(self.lib.xo_net_wired(), LAN_N)
        out = ctypes.create_string_buffer(1600)

        def feed(data):
            command = NetCommand()
            length = self.lib.xo_net_input(data, len(data), out, 1600, ctypes.byref(command))
            return out.raw[:length], bytes(command.text[:command.length])
        reply, _ = feed(arp_request(target=LAN))
        self.assertEqual(struct.unpack(">HHBBH6s4s6s4s", reply[14:42]), (1, 0x0800, 6, 4, 2, MAC, LAN, PC_MAC, PC))
        self.assertEqual(feed(arp_request())[0], b"")                       # The fixed address is no longer ours.
        echo = struct.pack(">BBHHH", 8, 0, 0, 1, 2) + b"bonjour"
        echo = echo[:2] + struct.pack(">H", checksum(echo)) + echo[4:]
        reply, _ = feed(frame(ip(1, echo, destination=LAN)))
        self.assertEqual((reply[26:30], reply[30:34], reply[42:]), (LAN, PC, b"bonjour"))
        for destination, taken in ((LAN, True), (bytes([192, 168, 1, 255]), True), (b"\xff" * 4, True),
                                   (bytes([169, 254, 255, 255]), True), (bytes([192, 168, 2, 255]), False), (OWN, False)):
            data = frame(ip(17, udp(b"PING", destination=destination), destination=destination), destination=BROADCAST)
            self.assertEqual(feed(data)[1], b"PING" if taken else b"", destination)
        # The log goes out from it.
        length = self.lib.xo_net_broadcast(out, 1600, 3600, b"BONJOUR", 7)
        self.assertEqual((out.raw[26:30], out.raw[30:34]), (LAN, b"\xff" * 4))
        self.assertEqual(checksum(out.raw[14:34]), 0)
        self.assertGreater(length, 42)
        # The Wi-Fi's turn, then the cable's address again.
        self.lib.xo_net_answer(bytes([2, 0, 0, 0, 0, 9]), 0xc0a80150, arp_request(), 42, out, 1600)
        self.assertEqual(feed(arp_request(target=LAN))[0][28:32], LAN)
        # Back to the fixed address: the router's subnet no longer counts.
        self.lib.xo_net_set_wired(0, 0)
        self.assertEqual(self.lib.xo_net_wired(), 0xa9fe243c)
        self.assertEqual(feed(arp_request())[0][28:32], OWN)
        self.assertEqual(feed(arp_request(target=LAN))[0], b"")
        data = frame(ip(17, udp(b"PING", destination=bytes([192, 168, 1, 255])), destination=bytes([192, 168, 1, 255])),
                     destination=BROADCAST)
        self.assertEqual(feed(data)[1], b"")
        self.lib.xo_net_set_wired(LAN_N, 0)                                 # No mask: no subnet broadcast.
        self.assertEqual(feed(data)[1], b"")
        self.assertEqual(feed(arp_request(target=LAN))[0][28:32], LAN)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DhcpFaultTests(unittest.TestCase):
    def test_the_file_as_it_is_holds_every_rule(self):
        self.assertIsNone(net_scenario(build_net()))

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in NET_FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(net_scenario(build_net(change)), name)


class NetFormTests(unittest.TestCase):
    def test_the_cable_asks_the_router_and_keeps_its_fixed_address_meanwhile(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        body = main[main.index("static void network(void) {"):]
        body = body[:body.index("\n}\n")]
        for line in ("if (link) wired_lease_start();", "else xo_dhcp_stop(&wired_dhcp);", "wired_lease_said();",
                     "xo_wifi_lease(loop.uptime_ms);",
                     "if (!wired && !(xo_wifi_online() && xo_wifi_dhcp()->address)) return;"):
            self.assertEqual(body.count(line), 1, line)
        self.assertEqual(body.count("xo_dhcp_step(&wired_dhcp, xo_enet_mac(), loop.uptime_ms,"), 2)
        said = main[main.index("static void wired_lease_said(void) {"):]
        said = said[:said.index("\n}\n")]
        self.assertIn("xo_net_set_wired(wired_dhcp.address, wired_dhcp.mask);", said)
        # Only Y on the network's page asks again; only the cable's link starts and stops its lease.
        self.assertEqual((main.count("xo_dhcp_renew("), main.count("xo_wifi_renew()")), (1, 1))
        self.assertEqual((main.count("xo_dhcp_start("), main.count("wired_lease_start();")), (1, 1))
        page = main[main.index("static void net_page(void) {"):]
        page = page[:page.index("\n}\n")]
        self.assertIn("INTERNET : FERME. RIEN NE SORT DE LA MAISON.", page)
        self.assertIn("X : RELIRE   Y : REDEMANDER LES ADRESSES   B : RETOUR", page)

    def test_the_wifi_log_waits_without_an_address(self):
        wifi = (ROOT / "kernel/wifiscan.c").read_text(encoding="utf-8")
        log = wifi[wifi.index("void xo_wifi_log(void) {"):]
        self.assertIn("if (!link.online || !link.address) return;", log[:log.index("\n}\n")])
        service = wifi[wifi.index("void xo_wifi_service("):]
        service = service[:service.index("\n}\n")]
        self.assertLess(service.index("xo_dhcp_step(&wifi_dhcp"), service.index("if (!link.address) return;"))

if __name__ == "__main__":
    unittest.main()
