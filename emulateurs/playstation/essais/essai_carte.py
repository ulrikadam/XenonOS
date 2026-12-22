"""PS1.XOA: the memory card (src/sio.c, 18 December 2026) and the packing of the machine kept (src/state.c).

The card's exchanges made as the machine makes them (through the port's registers), checked against what the
documents of the machine (psx-spx, "Memory Card Read/Write Commands") say a card answers: reading, writing, a wrong
checksum, a sector past the card's end, its kind, a command it does not know, a write left half-way, no card in the
second socket, the pad unchanged; the formatting as the machine's own leaves a card. Then the packing: each piece made
again whole, from every kind of data; a packing that does not fit refused; damaged packings refused without writing
past the end of where they are made. Usage: python essais/essai_carte.py"""
import ctypes
import random
import sys

import banc

lib = banc.core()
lib.m_card.restype = ctypes.POINTER(ctypes.c_ubyte)
faults = []
CTRL, DATA = 0x1F80104A, 0x1F801040
BAD = 0xFFFFFFFF


def check(what, got, want):
    if got != want:
        faults.append("%s : %r au lieu de %r" % (what, got, want))


def exchange(sent, socket=0):
    """Each byte sent: what came back, and whether the device acknowledged it."""
    ctrl = 0x1003 | (socket << 13)
    lib.m_sio_write(CTRL, ctrl)
    out = []
    for byte in sent:
        lib.m_sio_write(DATA, byte)
        rx = lib.m_sio_read(DATA)
        ack = lib.m_sio_state(2) != 0
        lib.m_sio_advance(5000)
        lib.m_sio_write(CTRL, ctrl | 0x10)
        out.append((rx, ack))
        if not ack:
            break
    lib.m_sio_write(CTRL, 0)
    return out


def answers(got):
    return [rx for rx, _ in got]


def acks(got):
    return [ack for _, ack in got]


def xor(data):
    x = 0
    for b in data:
        x ^= b
    return x


lib.m_start(0)
card = lib.m_card(1)
data = lambda: bytes(card[i] for i in range(0x20000))

# ---- the formatting
image = data()
check("secteur 0", image[:2] + image[2:127].strip(b"\0"), b"MC")
check("secteur 0, son contrôle", image[127], 0x0E)
for f in range(1, 16):
    s = image[f * 128:(f + 1) * 128]
    check("place %d" % f, (s[0], s[8], s[9], s[127], s[1:8].strip(b"\0"), s[10:127].strip(b"\0")), (0xA0, 0xFF, 0xFF, 0xA0, b"", b""))
for f in range(16, 36):
    s = image[f * 128:(f + 1) * 128]
    check("secteur abîmé %d" % f, (s[:4], s[8:10], s[127], xor(s)), (b"\xff" * 4, b"\xff\xff", 0, 0))
check("secteur 63", image[63 * 128:64 * 128], image[:128])
check("le reste", image[36 * 128:63 * 128].strip(b"\0") + image[64 * 128:].strip(b"\0"), b"")

# ---- reading
check("drapeau au départ", lib.m_sio_state(3), 0x08)
got = exchange([0x81, ord("R"), 0, 0, 0, 0] + [0] * 4 + [0] * 128 + [0, 0])
want = [0xFF, 0x08, 0x5A, 0x5D, 0x00, 0x00, 0x5C, 0x5D, 0x00, 0x00] + list(image[:128]) + [0x00, 0x47]
check("lecture du secteur 0", answers(got), want)
check("lecture du secteur 0, accusés", acks(got), [True] * (len(want) - 1) + [False])
got = exchange([0x81, ord("R"), 0, 0, 0x01, 0x23] + [0] * 4 + [0] * 128 + [0, 0])
s = image[0x123 * 128:0x124 * 128]
check("lecture du secteur 0x123", answers(got), [0xFF, 0x08, 0x5A, 0x5D, 0x00, 0x01, 0x5C, 0x5D, 0x01, 0x23] + list(s) + [0x01 ^ 0x23 ^ xor(s), 0x47])

# ---- writing
rnd = random.Random(1218)
payload = bytes(rnd.randrange(256) for _ in range(128))
chk = 0x00 ^ 0x05 ^ xor(payload)
got = exchange([0x81, ord("W"), 0, 0, 0x00, 0x05] + list(payload) + [chk, 0, 0, 0])
want = [0xFF, 0x08, 0x5A, 0x5D, 0x00, 0x00, 0x05] + list(payload[:127]) + [payload[127], 0x5C, 0x5D, 0x47]
check("écriture du secteur 5", answers(got), want)
check("écriture du secteur 5, accusés", acks(got), [True] * (len(want) - 1) + [False])
check("secteur 5 écrit", data()[5 * 128:6 * 128], payload)
check("drapeau après une écriture", lib.m_sio_state(3), 0x00)
check("secteurs écrits", lib.m_sio_state(4), 1)
got = exchange([0x81, ord("R"), 0, 0, 0x00, 0x05] + [0] * 4 + [0] * 128 + [0, 0])
check("secteur 5 relu", answers(got)[10:139], list(payload) + [chk])
before = data()
other = bytes(rnd.randrange(256) for _ in range(128))
got = exchange([0x81, ord("W"), 0, 0, 0x00, 0x06] + list(other) + [(0x06 ^ xor(other)) ^ 1, 0, 0, 0])
check("contrôle faux", answers(got)[-1], 0x4E)
check("contrôle faux : rien d'écrit", data() == before, True)
got = exchange([0x81, ord("W"), 0, 0, 0x04, 0x00] + list(other) + [0x04 ^ xor(other), 0, 0, 0])
check("secteur 0x400 écrit", (answers(got)[-1], data() == before), (0xFF, True))
got = exchange([0x81, ord("R"), 0, 0, 0x04, 0x00] + [0] * 4 + [0] * 130)
check("secteur 0x400 lu", (answers(got), acks(got)[-1]), ([0xFF, 0x00, 0x5A, 0x5D, 0x00, 0x04, 0x5C, 0x5D, 0xFF, 0xFF], False))
lib.m_sio_write(CTRL, 0x1003)                                   # A write left half-way: nothing written.
for byte in [0x81, ord("W"), 0, 0, 0x00, 0x07] + list(other[:50]):
    lib.m_sio_write(DATA, byte)
    lib.m_sio_advance(5000)
lib.m_sio_write(CTRL, 0)
check("écriture laissée à moitié", (data() == before, lib.m_sio_state(0), lib.m_sio_state(1)), (True, 0, 0))
check("secteurs écrits à la fin", lib.m_sio_state(4), 1)

# ---- its kind, an unknown command, no card in the second socket, the pad
got = exchange([0x81, ord("S")] + [0] * 8)
check("sa sorte", (answers(got), acks(got)), ([0xFF, 0x00, 0x5A, 0x5D, 0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80], [True] * 9 + [False]))
got = exchange([0x81, 0x58, 0, 0])
check("commande inconnue", (answers(got), acks(got)), ([0xFF, 0x00], [True, False]))
got = exchange([0x81, ord("R")], socket=1)
check("pas de carte dans la seconde prise", got, [(0xFF, False)])
lib.m_buttons(0, 0x0009)
got = exchange([0x01, 0x42, 0, 0, 0])
check("la manette", (answers(got), acks(got)), ([0xFF, 0x41, 0x5A, 0xF6, 0xFF], [True, True, True, True, False]))
lib.m_card(0)
check("sans carte", exchange([0x81, ord("R")]), [(0xFF, False)])
lib.m_start(0)
check("drapeau après un nouveau départ", lib.m_sio_state(3), 0x08)

# ---- the packing
room_extra = 1024


def roundtrip(name, raw):
    n = len(raw)
    src = (ctypes.c_ubyte * max(n, 1)).from_buffer_copy(raw or b"\0")
    room = n + n // 200 + room_extra
    out = (ctypes.c_ubyte * room)()
    packed = lib.m_pack(src, n, out, room)
    if not packed:
        faults.append("%s : non pliée" % name)
        return 0
    if packed > 1 and lib.m_pack(src, n, out, packed - 1):
        faults.append("%s : pliée dans moins que sa place" % name)
    packed = lib.m_pack(src, n, out, room)
    back = (ctypes.c_ubyte * (n + 64))(*([0xAA] * (n + 64)))
    made = lib.m_unpack(out, packed, back, n)
    if made != n or bytes(back[:n]) != raw or bytes(back[n:]) != b"\xaa" * 64:
        faults.append("%s : %d octets refaits sur %d" % (name, made, n))
    return packed


pieces = [("un octet", b"\x07"), ("quatre", b"abcd"), ("zéros 1 Mio", bytes(1 << 20)),
          ("au hasard 256 Kio", bytes(rnd.randrange(256) for _ in range(1 << 18))),
          ("texte", (b"PS1 : CARTE MEMOIRE GARDEE EN 12 MS\n" * 3000)[:100000])]
for period in (1, 2, 3, 4, 5, 7, 15, 16, 19, 255, 256, 300, 4096, 65535, 65536, 70000):
    block = bytes(rnd.randrange(256) for _ in range(period))
    pieces.append(("motif de %d" % period, (block * (300000 // period + 2))[:300000]))
for n in range(1, 80):
    pieces.append(("%d octets" % n, bytes(rnd.randrange(3) for _ in range(n))))
sizes = {}
for name, raw in pieces:
    sizes[name] = roundtrip(name, raw)

# Damaged packings: refused or made within their room, never past it.
raw = (bytes(5000) + bytes(rnd.randrange(256) for _ in range(3000)) + b"abc" * 4000) * 4
src = (ctypes.c_ubyte * len(raw)).from_buffer_copy(raw)
out = (ctypes.c_ubyte * (len(raw) * 2))()
packed = lib.m_pack(src, len(raw), out, len(raw) * 2)
good = bytes(out[:packed])
refused = made_fine = 0
for trial in range(3000):
    bad = bytearray(good)
    kind = trial % 3
    if kind == 0:
        for _ in range(rnd.randrange(1, 4)):
            bad[rnd.randrange(len(bad))] = rnd.randrange(256)
    elif kind == 1:
        bad = bad[:rnd.randrange(len(bad))]
    else:
        bad = bytearray(rnd.randrange(256) for _ in range(rnd.randrange(1, 400)))
    room = rnd.choice([len(raw), len(raw) // 2, 1000, 7])
    back = (ctypes.c_ubyte * (room + 64))(*([0xAA] * (room + 64)))
    src_bad = (ctypes.c_ubyte * max(len(bad), 1)).from_buffer_copy(bytes(bad) or b"\0")
    made = lib.m_unpack(src_bad, len(bad), back, room)
    if bytes(back[room:]) != b"\xaa" * 64:
        faults.append("abîmée %d : écrit après sa place" % trial)
    if made == BAD:
        refused += 1
    elif made > room:
        faults.append("abîmée %d : %d octets pour %d de place" % (trial, made, room))
    else:
        made_fine += 1

print("carte : formatage, lecture, écriture, contrôle faux, secteur hors de la carte, sa sorte, commande inconnue,"
      " écriture à moitié, seconde prise vide, manette")
print("pliage : %d morceaux refaits ; zéros 1 Mio -> %d octets ; au hasard 256 Kio -> %d ; texte 100 000 -> %d"
      % (len(pieces), sizes["zéros 1 Mio"], sizes["au hasard 256 Kio"], sizes["texte"]))
print("pliages abîmés : 3000 essayés, %d refusés, %d refaits dans leur place, aucun au-delà" % (refused, made_fine))
if faults:
    print("ECHEC :", len(faults))
    for f in faults[:30]:
        print("  " + f)
    sys.exit(1)
print("RÉUSSI")
