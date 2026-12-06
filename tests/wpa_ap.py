"""An access point's side of the WPA2-Personal handshake, written in Python
from the standard, independently of the kernel's C code: hashlib and hmac do
the hashing. Python has no AES, so wrapping the group key is delegated to a
function given by the caller (the tests pass the kernel's own key wrap,
itself checked against RFC 3394)."""
import hashlib
import hmac
import struct

OFFER = bytes.fromhex("3014" "0100" "000fac04" "0100" "000fac04" "0100" "000fac02" "0000")


def prf(key, label, data, size):
    out = b""
    for counter in range((size + 19) // 20):
        out += hmac.new(key, label + b"\0" + data + bytes([counter]), hashlib.sha1).digest()
    return out[:size]


def key_frame(info, key_length, replay, nonce, data=b"", version=2):
    body = struct.pack(">BHHQ", 2, info, key_length, replay) + nonce + bytes(16 + 8 + 8 + 16) \
        + struct.pack(">H", len(data)) + data
    return struct.pack(">BBH", version, 3, len(body)) + body


def proof(kck, frame):
    return hmac.new(kck, frame[:81] + bytes(16) + frame[97:], hashlib.sha1).digest()[:16]


def signed(kck, frame):
    return frame[:81] + proof(kck, frame) + frame[97:]


class AccessPoint:
    def __init__(self, passphrase, name, address, station, wrap, group_key=bytes(range(0x40, 0x50)), index=1):
        self.pmk = hashlib.pbkdf2_hmac("sha1", passphrase, name, 4096, 32)
        self.address, self.station, self.wrap = address, station, wrap
        self.anonce = hashlib.sha256(b"anonce" + address).digest()
        self.group_key, self.index = group_key, index
        self.replay = 0
        self.ptk = None
        self.rsn = OFFER
        self.accepted_second = self.accepted_fourth = False
        self.group_seconds = []      # M102: each answer to a new group key, accepted or not.

    def first(self):
        self.replay += 1
        return key_frame(0x008a, 16, self.replay, self.anonce)

    def derive(self, snonce):
        data = min(self.address, self.station) + max(self.address, self.station) \
            + min(self.anonce, snonce) + max(self.anonce, snonce)
        self.ptk = prf(self.pmk, b"Pairwise key expansion", data, 48)

    def take_second(self, frame, offer=OFFER):
        """Returns message 3, or None when the station's proof is wrong."""
        info, key_length, replay = struct.unpack(">HHQ", frame[5:17])
        self.derive(frame[17:49])
        size = struct.unpack(">H", frame[97:99])[0]
        if (proof(self.ptk[:16], frame) != frame[81:97] or info != 0x010a or replay != self.replay
                or frame[99:99 + size] != offer or len(frame) != 99 + size):
            return None
        self.accepted_second = True
        return self.third()

    def third(self, key_data=None, info=0x13ca):
        self.replay += 1
        if key_data is None:
            key_data = self.rsn + bytes([0xdd, 6 + len(self.group_key), 0x00, 0x0f, 0xac, 0x01, self.index, 0]) \
                + self.group_key
        if len(key_data) % 8:
            key_data += b"\xdd" + bytes(7 - len(key_data) % 8)
        frame = key_frame(info, 16, self.replay, self.anonce, self.wrap(self.ptk[16:32], key_data))
        return signed(self.ptk[:16], frame)

    def group_first(self, group_key, index, info=0x1382, key_data=None, replay=None):
        """Message 1 of the group key's two (M102): a new group key, wrapped and signed with the keys of
        the four messages. Secure, proof, acknowledgement asked, key data encrypted; key type group."""
        self.replay = self.replay + 1 if replay is None else replay
        if key_data is None:
            key_data = bytes([0xdd, 6 + len(group_key), 0x00, 0x0f, 0xac, 0x01, index, 0]) + group_key
        if len(key_data) % 8:
            key_data += b"\xdd" + bytes(7 - len(key_data) % 8)
        frame = key_frame(info, 0, self.replay, bytes(32), self.wrap(self.ptk[16:32], key_data))
        return signed(self.ptk[:16], frame)

    def take_group_second(self, frame):
        """Message 2 of the group key's two: proved, secure, group, the counter of message 1, nothing else."""
        info, key_length, replay = struct.unpack(">HHQ", frame[5:17])
        ok = (proof(self.ptk[:16], frame) == frame[81:97] and info == 0x0302 and key_length == 0
              and replay == self.replay and frame[17:81] == bytes(64) and frame[97:99] == b"\0\0" and len(frame) == 99)
        self.group_seconds.append(ok)
        return ok

    def take_fourth(self, frame):
        info, key_length, replay = struct.unpack(">HHQ", frame[5:17])
        ok = (proof(self.ptk[:16], frame) == frame[81:97] and info == 0x030a and replay == self.replay
              and frame[97:99] == b"\0\0" and len(frame) == 99)
        self.accepted_fourth = ok
        return ok
