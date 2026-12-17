"""V1.29.0 (the user's "si tu me garantis que l'on ne craint pas de piratage, il faut ouvrir de base Internet et
synchroniser l'horloge", his choice of 7 December 2026 "Ouvert, réglable"), executed on Windows x64:

- the time asked by the way out (kernel/inet.c): pool.ntp.org looked up, the router's address, then one NTP
  question (RFC 5905, client mode, 48 bytes: nothing but a version and a number the server gives back), three
  times at most two seconds apart; an answer kept only from that address and port, giving our number back, from
  a synchronised server; every rule taken out is noticed;
- by the form, kernel/main.c: Internet opened at power-on only when Réglages › Réseau says so (yes at first,
  REGLAGES.SAV version 6), never from a press sent by the PC; the time kept in memory, the console's clock never
  written; the interface's and the programs' clocks from it.
The answers here are built from the RFC: never a capture of a real server's."""
import ctypes
import os
from pathlib import Path
import re
import struct
import unittest

from test_dns import (CONSOLE_MAC, BOX_MAC, LAN, ROUTER, MASK, PORT, ID, PENDING, DONE, I_NOT_ALLOWED, I_NO_ROUTE,
                      FAULT_EXPORTS, answer, arp_question, arp_reply, build, dns_frame, n32, question, read_query,
                      record, QUESTION_NAME)
from test_net import checksum, frame, ip, udp

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NTP_NAME = "pool.ntp.org"
SERVER = bytes([162, 159, 200, 1])           # A public address, made up for the test.
ELSEWHERE = bytes([51, 15, 20, 31])
NTP_PORT = 60123
NONCE = (0x8badf00d, 0x0ddba11)
TIMING = 6
I_TIME, I_NO_TIME = 18, 19
NOW_NTP = 3974227200 + 12345                 # 8 December 2026, 3 h 25, in NTP's count from 1900.
EXPORTS = FAULT_EXPORTS + ("xo_inet_time",)


def ntp_answer(nonce=NONCE, first=0x24, stratum=2, seconds=NOW_NTP, length=48):
    """A server's answer, built from RFC 5905: leap 0, version 4, mode 4; our transmit time as its origin."""
    body = struct.pack(">BBbbII4s", first, stratum, 6, -20, 0, 0, b"GPS\0") + struct.pack(">II", max(seconds - 5, 0), 0)
    body += struct.pack(">II", *nonce) + struct.pack(">II", seconds, 0x80000000) + struct.pack(">II", seconds, 0x80000001)
    return body[:length]


def ntp_frame(message, source=SERVER, source_port=123, port=NTP_PORT, damage=False):
    body = udp(message, port=port, source_port=source_port, source=source, destination=LAN, damage=damage)
    return frame(ip(17, body, source=source, destination=LAN), destination=CONSOLE_MAC, source=BOX_MAC)


def read_ntp(data, to=SERVER):
    """The question as sent, checked layer by layer: returns its 48 bytes."""
    assert len(data) >= 42 and data[:6] == BOX_MAC and data[6:12] == CONSOLE_MAC and data[12:14] == b"\x08\x00", \
        "the time's frame"
    header = data[14:34]
    assert checksum(header) == 0 and header[9] == 17, "the time's IP header"
    assert (header[12:16], header[16:20]) == (LAN, to), "the time's addresses"
    body = data[34:]
    assert struct.unpack(">HHH", body[:6]) == (NTP_PORT, 123, len(body)), "the time's ports"
    assert checksum(LAN + to + struct.pack(">BBH", 0, 17, len(body)) + body) == 0, "the time's checksum"
    return body[8:]


class Way:
    def __init__(self, lib):
        self.lib = lib
        from test_dns import Inet
        self.n = Inet()
        self.out = ctypes.create_string_buffer(b"\xa5" * 1602, 1602)
        lib.xo_inet_open(ctypes.byref(self.n))

    def step(self, now, data=None):
        size = self.lib.xo_inet_step(ctypes.byref(self.n), now, data, len(data) if data else 0, self.out, 1600)
        assert size <= 1600 and self.out.raw[1600:] == b"\xa5\xa5", "written past the room given"
        return self.out.raw[:size]

    def ask(self, now=0, name=NTP_NAME, router=ROUTER, ntp_port=NTP_PORT, nonce=NONCE):
        words = (ctypes.c_uint32 * 2)(*nonce)
        return self.lib.xo_inet_time(ctypes.byref(self.n), CONSOLE_MAC, n32(LAN), MASK, n32(router), n32(ROUTER),
                                     name.encode(), ID, PORT, ntp_port, words, now)

    def to_question(self, now=0):
        """The router's address, the name, then the time's question: returns it."""
        assert self.ask(now) == PENDING, "the time refused"
        assert self.step(now) == arp_question(ROUTER), "the ARP question"
        read_query(self.step(now + 1, arp_reply(ROUTER, BOX_MAC)))
        found = answer(records=[record(QUESTION_NAME, 1, SERVER)], asked=question(NTP_NAME))
        return read_ntp(self.step(now + 2, dns_frame(found)))


def run_time_rules(lib):
    """Every rule of the time, in one go (AssertionError: the rule broken)."""
    assert lib.xo_dns_allowed(NTP_NAME.encode()) == 1, "the time's name not allowed"
    assert lib.xo_dns_allowed(b"time.example.org") == 0, "any name allowed"
    w = Way(lib)
    assert w.ask(name="time.example.org") == I_NOT_ALLOWED, "a name off the list asked"
    assert w.ask(router=bytes([10, 0, 0, 1])) == I_NO_ROUTE, "a router off the home network taken"
    assert w.ask(ntp_port=PORT) == I_NO_ROUTE, "the same port twice"
    assert w.ask(nonce=(0, 0)) == I_NO_ROUTE, "a question anyone could answer"
    lib.xo_inet_close(ctypes.byref(w.n))
    assert w.ask() != PENDING, "asked with the switch off"
    w = Way(lib)
    asked = w.to_question()
    assert len(asked) == 48, "the question's length"
    assert asked[0] == 0x23 and asked[1:40] == bytes(39), "the question says more than a client's version"
    assert struct.unpack(">II", asked[40:48]) == NONCE, "the question's number"
    assert w.n.state == TIMING and w.n.found == n32(SERVER), "the name found"
    for wrong, why in ((ntp_frame(ntp_answer(), source=ELSEWHERE), "an answer from elsewhere taken"),
                       (ntp_frame(ntp_answer(), source_port=124), "an answer from another port taken"),
                       (ntp_frame(ntp_answer(), port=NTP_PORT + 1), "an answer for another port taken"),
                       (ntp_frame(ntp_answer(), damage=True), "a damaged answer taken"),
                       (ntp_frame(ntp_answer(nonce=(1, 2))), "an answer to another question taken"),
                       (ntp_frame(ntp_answer(first=0x23)), "a client's question taken as the time"),
                       (ntp_frame(ntp_answer(first=0x14)), "version 2 taken"),
                       (ntp_frame(ntp_answer(first=0xe4)), "a server not synchronised taken"),
                       (ntp_frame(ntp_answer(stratum=0)), "a 'kiss of death' taken as the time"),
                       (ntp_frame(ntp_answer(stratum=16)), "stratum 16 taken"),
                       (ntp_frame(ntp_answer(seconds=0)), "no time taken as a time"),
                       (ntp_frame(ntp_answer(length=47)), "a short answer read")):
        assert w.step(5, wrong) == b"" and w.n.state == TIMING, why
    assert w.step(6, ntp_frame(ntp_answer(first=0x1c))) == b"", "version 3"
    assert (w.n.state, w.n.result, w.n.seconds, w.n.took_ms) == (DONE, I_TIME, NOW_NTP, 6), "the time"
    assert w.step(7, ntp_frame(ntp_answer(seconds=NOW_NTP + 99))) == b"" and w.n.seconds == NOW_NTP, "a second answer"
    # Never answered: three questions two seconds apart, then given up.
    w = Way(lib)
    w.to_question()
    sends = [t for t in range(2, 9003, 250) if w.step(t)]
    assert sends == [2002, 4002] and (w.n.state, w.n.result) == (DONE, I_NO_TIME), "the questions: %r" % sends


def scenario(lib):
    try:
        run_time_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


FAULTS = [
    ("kernel/inet.c", "the answer from anywhere", "            if (!bytes || from != n->found || from_port != XO_NTP_PORT || !time_answer(n, payload, bytes)) return 0;",
     "            if (!bytes || !time_answer(n, payload, bytes)) return 0;"),
    ("kernel/inet.c", "another question's answer", "    if (be32(a + 24) != n->nonce[0] || be32(a + 28) != n->nonce[1] || !be32(a + 40)) return 0;",
     "    if (!be32(a + 40)) return 0;"),
    ("kernel/inet.c", "any mode", "    if (mode != 4u || version < 3u", "    if (version < 3u"),
    ("kernel/inet.c", "a server not synchronised", " || leap == 3u || !stratum || stratum > 15u) return 0;", ") return 0;"),
    ("kernel/inet.c", "a short answer", "    if (bytes < XO_NTP_BYTES) return 0;\n", ""),
    ("kernel/inet.c", "no end to the time's tries", "        if (XO_INET_TRIES <= n->tries) {", "        if (0xffffffffu <= n->tries) {"),
    ("kernel/inet.c", "asked again at once", "        if (now_ms - n->sent_at < XO_INET_ASK_WAIT_MS) return 0;\n        if (XO_INET_TRIES",
     "        if (XO_INET_TRIES"),
    ("kernel/inet.c", "no number asked back", " || !nonce || (!nonce[0] && !nonce[1]) || ntp_port < 1024u", " || !nonce || ntp_port < 1024u"),
    ("kernel/dns.c", "any name for the time", '"pool.ntp.org"};', '"pool.ntp.org", "time.example.org"};'),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TimeTests(unittest.TestCase):
    def test_every_rule_holds(self):
        self.assertIsNone(scenario(build(exports=EXPORTS)))

    def test_each_rule_taken_out_is_noticed(self):
        for path, name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(build((path, old, new), exports=EXPORTS)), name)


class FormTests(unittest.TestCase):
    def test_opened_at_power_on_only_when_wanted(self):
        turn = MAIN[MAIN.index("static void net_time_turn(void) {"):]
        turn = turn[:turn.index("\n}\n")]
        self.assertLess(turn.index("if (!xo_menu_net_boot()) {"), turn.index("xo_inet_open(&inet);"))
        self.assertIn("xo_menu_set_net_boot(data[4] >= 6u ? data[12] != 0 : 1u);", MAIN)      # Yes at first.
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("} menu = {.motion = 1, .net_boot = 1, .mouse_speed = 1, .sounds = 1, .boot_sound = 1, .cd_titles = 1};", menu)
        self.assertIn('{"INTERNET AU DEMARRAGE", "Internet au d\\xe9marrage", XO_ICON_GLOBE, DO_NET_BOOT},', menu)

    def test_never_from_the_pc(self):
        body = MAIN[MAIN.index("        } else if (action == XO_ACTION_SETTINGS) {"):]
        body = body[:body.index("        } else if (action == XO_ACTION_SYSTEM_PAGE) {")]
        self.assertLess(body.index("if (loop.remote_until && xo_menu_net_boot() != net_boot_kept) {"),
                        body.index("settings_save();"))
        self.assertIn("xo_menu_set_net_boot(net_boot_kept);", body)

    def test_the_time_in_memory_the_consoles_clock_never_written(self):
        self.assertNotIn("xo_smc_set_clock", MAIN)
        smc = (ROOT / "include/smc.h").read_text(encoding="utf-8")
        self.assertNotRegex(smc, r"xo_smc_\w*set\w*clock|clock_set")
        local = MAIN[MAIN.index("static u32 local_date(struct xo_date *local) {"):]
        local = local[:local.index("\n}\n")]
        self.assertLess(local.index("if (net_time.known) {"), local.index("xo_smc_clock(&seconds, &milliseconds)"))
        utc = MAIN[MAIN.index("static u32 api_clock_utc(void) {"):]
        self.assertIn("if (net_time.known) return net_time.at_zero + loop.uptime_ms / 1000u;", utc[:400])
        turn = MAIN[MAIN.index("static void net_time_turn(void) {"):]
        turn = turn[:turn.index("\n}\n")]
        self.assertIn("inet.result == XO_INET_TIME && inet.seconds > XO_NTP_UNIX + XO_SMC_CLOCK_BASE", turn)
        self.assertIn("|| (net_time.tries && loop.uptime_ms - net_time.tried_at < 60000u))", turn)
        self.assertIn("net_time.tries >= 3u", turn)

    def test_the_question_never_names_the_console(self):
        inet = (ROOT / "kernel/inet.c").read_text(encoding="utf-8")
        ask = inet[inet.index("static u32 ask_time(struct xo_inet *n, u32 now_ms, u8 *out, u32 capacity) {"):]
        ask = ask[:ask.index("\n}\n")]
        self.assertEqual(re.findall(r"question\[[^\]]*\] = ", ask), ["question[i] = ", "question[0] = ",
                                                                      "question[40u + i] = ", "question[44u + i] = "])
        start = MAIN[MAIN.index("static u32 net_time_start(void) {"):]
        self.assertIn("entropy_take(stir, sizeof(stir));", start[:2000])


if __name__ == "__main__":
    unittest.main()
