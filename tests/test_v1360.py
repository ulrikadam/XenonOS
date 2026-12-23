"""V1.36.0 (the user's "je souhaite que tu crée un module pour lire les lecteurs réseau, NAS, etc.", 9 December
2026, then "SMB" and "garder sur la clé"): kernel/digest.c, kernel/smb.c and kernel/nas.c, compiled for the PC,
against Python's own hashes and against a NAS written here from [MS-SMB2] and [MS-NLMP], apart from the C:
it checks the NTLMv2 proof, the session key sent under RC4, the signature of every request, that nothing is
ever opened with a right to write, and it answers in pieces, with promises (STATUS_PENDING), with a break
nobody asked for, and by hanging up in the middle."""
import ctypes
import hashlib
import hmac
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402

HOST = ROOT / "build/host-tests"
PC = ["--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
      "-mno-stack-arg-probe", "-nostdinc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror",
      "-I", str(ROOT / "include")]
EXPORTS = ("xo_digest_start", "xo_digest_add", "xo_digest_finish", "xo_hmac", "xo_rc4", "xo_smb_secret",
           "xo_smb_utf16", "xo_nas_init", "xo_nas_set", "xo_nas_connect", "xo_nas_hang_up", "xo_nas_volume",
           "xo_nas_result", "xo_nas_generation", "xo_nas_left_out", "xo_nas_save", "xo_nas_load", "xo_fat_list",
           "xo_fat_read", "xo_nas_focus", "xo_nas_take_stats", "xo_nas_server_ready")     # V1.38.0: the last three.
SMB_BUFFER = 65536 + 1024
NAS_MEMORY = SMB_BUFFER + 65536 + 2048 + 2 * 1024 * 1024 + 4 * 4096 + 4096 * (76 + 4)   # V1.38.0: a block, a path.
SAVE_BYTES = 8 + 4 * (16 + 40 + 40 + 16)        # V1.38.0: four servers.
SAVE_V1_BYTES = 8 + 16 + 3 * 64 + 16
OK, END, NO_ANSWER, CLOSED, BAD_ANSWER, TOO_BIG, SIGNATURE, NO_DIALECT, DENIED, NO_SHARE, NOT_FOUND = range(11)
_lib = None


def library():
    global _lib
    if _lib:
        return _lib
    HOST.mkdir(parents=True, exist_ok=True)
    objects = []
    for name in ("digest", "smb", "nas", "fat"):
        obj = HOST / ("v1360-" + name + ".obj")
        result = subprocess.run([find_zig(), "clang", *PC, "-c", str(ROOT / "kernel" / (name + ".c")), "-o",
                                 str(obj)], capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = HOST / "v1360.dll"
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in EXPORTS), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for name in ("xo_nas_connect", "xo_nas_result", "xo_nas_generation", "xo_nas_left_out", "xo_nas_save",
                 "xo_nas_load", "xo_fat_list", "xo_fat_read", "xo_smb_utf16", "xo_nas_server_ready"):
        getattr(lib, name).restype = ctypes.c_uint32
    lib.xo_nas_volume.restype = ctypes.c_void_p
    lib.xo_fat_list.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                ctypes.c_void_p, ctypes.c_void_p]
    lib.xo_fat_read.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                ctypes.c_uint32, ctypes.c_void_p]
    lib.xo_hmac.argtypes = [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                            ctypes.c_char_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]
    _lib = lib
    return lib


# ---- References written here ----

def md4(data):
    def rol(x, s):
        x &= 0xffffffff
        return ((x << s) | (x >> (32 - s))) & 0xffffffff
    msg = bytearray(data) + b"\x80"
    while len(msg) % 64 != 56:
        msg.append(0)
    msg += struct.pack("<Q", 8 * len(data))
    h = [0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476]
    rounds = [(lambda x, y, z: (x & y) | (~x & z), list(range(16)), (3, 7, 11, 19), 0),
              (lambda x, y, z: (x & y) | (x & z) | (y & z), [0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15],
               (3, 5, 9, 13), 0x5a827999),
              (lambda x, y, z: x ^ y ^ z, [0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15], (3, 9, 11, 15),
               0x6ed9eba1)]
    for at in range(0, len(msg), 64):
        x = struct.unpack("<16I", msg[at:at + 64])
        v = list(h)                                   # a, b, c, d
        for f, order, shifts, add in rounds:
            for i, k in enumerate(order):
                t = (4 - i % 4) % 4                   # Which of a, d, c, b this step writes.
                a, b, c, d = v[t], v[(t + 1) % 4], v[(t + 2) % 4], v[(t + 3) % 4]
                v[t] = rol(a + f(b, c, d) + x[k] + add, shifts[i % 4])
        h = [(p + q) & 0xffffffff for p, q in zip(h, v)]
    return struct.pack("<4I", *h)


def rc4(key, data):
    s, j = list(range(256)), 0
    for i in range(256):
        j = (j + s[i] + key[i % len(key)]) & 255
        s[i], s[j] = s[j], s[i]
    i = j = 0
    out = bytearray()
    for c in data:
        i = (i + 1) & 255
        j = (j + s[i]) & 255
        s[i], s[j] = s[j], s[i]
        out.append(c ^ s[(s[i] + s[j]) & 255])
    return bytes(out)


def hmac_md5(key, *pieces):
    return hmac.new(key, b"".join(pieces), hashlib.md5).digest()


def utf16(text):
    return text.encode("utf-16-le")


def der(tag, content):
    n = len(content)
    size = bytes([n]) if n < 128 else bytes([0x81, n]) if n < 256 else bytes([0x82, n >> 8, n & 255])
    return bytes([tag]) + size + content


NTLM_OID = bytes.fromhex("2b0601040182370202 0a".replace(" ", ""))
WRITE_RIGHTS = 0x2 | 0x4 | 0x10 | 0x100 | 0x10000 | 0x40000 | 0x80000 | 0x10000000 | 0x40000000 | 0x02000000
PENDING, NO_MORE_FILES, MORE_PROCESSING = 0x103, 0x80000006, 0xc0000016


class Nas:
    """One TCP connection's NAS: what a real one says, by the specifications."""

    def __init__(self, tree, rng, user="Alice", password="s3cret", share="Media", address="192.168.1.20",
                 dialects=(0x0210,), large_mtu=True, key_exch=True, timestamp=True, chunk=60000, pending=0.3,
                 guest_ok=False, drop_after=None, spoil=False, shares=None, listed=None, fragment=None,
                 overflow=None, enumerate_ok=True):
        self.tree, self.rng, self.user, self.password = tree, rng, user, password
        self.share, self.address, self.dialects, self.large_mtu = share, address, dialects, large_mtu
        # V1.38.0: the shares by name (one by default), what srvsvc tells (name, type), its fragments' size,
        # the most an IOCTL's answer holds (the rest read from the pipe).
        self.shares = shares if shares is not None else {share: tree}
        self.listed = listed if listed is not None else [(n, 0) for n in self.shares]
        self.fragment, self.overflow, self.enumerate_ok = fragment, overflow, enumerate_ok
        self.trees, self.next_tree, self.pipe_access, self.rpc_calls = {}, 7, [], []
        self.key_exch, self.timestamp, self.chunk, self.pending = key_exch, timestamp, chunk, pending
        self.guest_ok, self.drop_after, self.spoil = guest_ok, drop_after, spoil
        self.inbox, self.outbox = bytearray(), bytearray()
        self.key = None
        self.dialect = 0
        self.handles, self.next_handle = {}, 1
        self.seen, self.problems, self.access, self.reads = [], [], [], []
        self.messages, self.dropped, self.broke = 0, False, False
        self.time = struct.pack("<Q", 0x01DB6A1234567890)

    # -- framing --
    def feed(self, data):
        self.inbox += data
        while len(self.inbox) >= 4 and not self.dropped:
            assert self.inbox[0] == 0
            n = int.from_bytes(self.inbox[1:4], "big")
            if len(self.inbox) < 4 + n:
                break
            message = bytes(self.inbox[4:4 + n])
            del self.inbox[:4 + n]
            self.messages += 1
            if self.drop_after is not None and self.messages > self.drop_after:
                self.dropped = True
                self.outbox.clear()
                return
            self.handle(message)

    def sign(self, message):
        message = bytearray(message)
        message[48:64] = bytes(16)
        mac = hmac.new(self.key, bytes(message), hashlib.sha256).digest()[:16]
        if self.spoil:
            mac = bytes([mac[0] ^ 1]) + mac[1:]
        return mac

    def reply(self, request, status, body, signed=True, async_id=None, session=None):
        command = struct.unpack_from("<H", request, 12)[0]
        flags = 1 | (2 if async_id is not None else 0)
        header = bytearray(64)
        header[0:4] = b"\xfeSMB"
        struct.pack_into("<HHIHHII", header, 4, 64, 0, status, command, 32, flags, 0)
        header[24:32] = request[24:32]
        if async_id is not None:
            struct.pack_into("<Q", header, 32, async_id)
        else:
            header[36:40] = request[36:40] if command != 3 else struct.pack("<I", self.next_tree - 1)
        header[40:48] = session if session is not None else request[40:48]
        message = bytes(header) + body
        if signed and self.key is not None:
            message = bytearray(message)
            struct.pack_into("<I", message, 16, flags | 8)
            message[48:64] = self.sign(message)
            message = bytes(message)
        self.outbox += bytes([0]) + len(message).to_bytes(3, "big") + message

    def error(self, request, status, signed=True):
        self.reply(request, status, struct.pack("<HBBI", 9, 0, 0, 0) + b"\0", signed=signed)

    # -- the messages --
    def handle(self, m):
        assert m[:4] == b"\xfeSMB" and struct.unpack_from("<H", m, 4)[0] == 64
        command = struct.unpack_from("<H", m, 12)[0]
        flags = struct.unpack_from("<I", m, 16)[0]
        self.seen.append(command)
        if self.key is not None and command not in (0, 1):
            if not flags & 8:
                self.problems.append("not signed: %d" % command)
                return self.error(m, 0xc0000022, signed=False)
            copy = bytearray(m)
            copy[48:64] = bytes(16)
            if hmac.new(self.key, bytes(copy), hashlib.sha256).digest()[:16] != m[48:64]:
                self.problems.append("bad signature: %d" % command)
                return self.error(m, 0xc0000022, signed=False)
        charge = struct.unpack_from("<H", m, 6)[0]
        if charge != (1 if self.dialect != 0x0202 and self.large_mtu and command != 0 else 0):
            self.problems.append("credit charge %d for %d" % (charge, command))
        body = m[64:]
        {0: self.negotiate, 1: self.session_setup, 3: self.tree_connect, 4: self.tree_disconnect, 5: self.create,
         6: self.close, 8: self.read, 11: self.ioctl, 14: self.query_directory}[command](m, body)

    def negotiate(self, m, b):
        size, count, mode = struct.unpack_from("<HHH", b, 0)
        offered = struct.unpack_from("<%dH" % count, b, 36)
        if size != 36 or not mode & 1:
            self.problems.append("negotiate")
        chosen = [d for d in self.dialects if d in offered]
        if not chosen:
            return self.error(m, 0xc00000bb, signed=False)
        self.dialect = chosen[0]
        hint = der(0x60, der(0x06, bytes.fromhex("2b0601050502")) + der(0xa0, b""))
        body = struct.pack("<HHHH16sIIIIQQHHI", 65, 3, self.dialect, 0, b"G" * 16, 4 if self.large_mtu else 0,
                           8 << 20, 8 << 20, 8 << 20, 0, 0, 128, len(hint), 0) + hint
        self.reply(m, 0, body, signed=False)

    def session_setup(self, m, b):
        size, _, mode, _, _, at, length = struct.unpack_from("<HBBIIHH", b, 0)
        blob = m[at:at + length]
        i = blob.find(b"NTLMSSP\0")
        if size != 25 or i < 0:
            self.problems.append("session setup")
            return self.error(m, 0xc000000d, signed=False)
        kind = struct.unpack_from("<I", blob, i + 8)[0]
        if kind == 1:
            if blob[:2] != b"\x60\x40" or NTLM_OID not in blob:
                self.problems.append("not SPNEGO's negTokenInit")
            self.client_flags = struct.unpack_from("<I", blob, i + 12)[0]
            self.challenge = bytes(self.rng.randrange(256) for _ in range(8))
            flags = self.client_flags & (0xa0888215 | (0x40000000 if self.key_exch else 0)) | 0x00020000
            name = utf16("NAS")
            info = (struct.pack("<HH", 2, 18) + utf16("WORKGROUP") + struct.pack("<HH", 1, 6) + name
                    + struct.pack("<HH", 3, 18) + utf16("nas.local") + (struct.pack("<HH", 7, 8) + self.time
                                                                        if self.timestamp else b"")
                    + struct.pack("<HH", 0, 0))
            fixed = 56
            chal = (b"NTLMSSP\0" + struct.pack("<IHHI", 2, len(name), len(name), fixed) + struct.pack("<I", flags)
                    + self.challenge + bytes(8) + struct.pack("<HHI", len(info), len(info), fixed + len(name))
                    + bytes(8) + name + info)
            self.challenge_message = chal
            token = der(0xa1, der(0x30, der(0xa0, der(0x0a, b"\x01")) + der(0xa1, der(0x06, NTLM_OID))
                                  + der(0xa2, der(0x04, chal))))
            self.session = struct.pack("<Q", 0x0000400000000041)
            body = struct.pack("<HHHH", 9, 0, 72, len(token)) + token
            return self.reply(m, MORE_PROCESSING, body, signed=False, session=self.session)
        if kind != 3 or m[40:48] != self.session:
            self.problems.append("authenticate")
            return self.error(m, 0xc000006d, signed=False)
        if blob[:1] != b"\xa1":
            self.problems.append("not SPNEGO's negTokenResp")
        a = blob[i:]

        def field(at):
            n, _, offset = struct.unpack_from("<HHI", a, at)
            return a[offset:offset + n]
        lm, nt, domain, user, workstation, sealed = (field(x) for x in (12, 20, 28, 36, 44, 52))
        flags = struct.unpack_from("<I", a, 60)[0]
        if workstation:
            self.problems.append("workstation sent")
        if not user:
            if lm != b"\0" or nt or not flags & 0x800:
                self.problems.append("anonymous")
            if not self.guest_ok:
                return self.error(m, 0xc000006d, signed=False)
            self.key = None
            token = der(0xa1, der(0x30, der(0xa0, der(0x0a, b"\x00"))))
            return self.reply(m, 0, struct.pack("<HHHH", 9, 2, 72, len(token)) + token, signed=False)
        name = user.decode("utf-16-le")
        nt_hash = md4(utf16(self.password))
        secret = hmac_md5(nt_hash, utf16(name.upper() + domain.decode("utf-16-le")))
        proof, temp = nt[:16], nt[16:]
        good = (name.lower() == self.user.lower() and hmac_md5(secret, self.challenge, temp) == proof
                and temp[:8] == b"\x01\x01" + bytes(6) and temp[-4:] == bytes(4))
        info_at = self.challenge_message[44:48]
        info = self.challenge_message[struct.unpack("<I", info_at)[0]:]
        if good and temp[28:-4] != info:
            self.problems.append("target info changed")
        client = temp[16:24]
        if self.timestamp:
            if temp[8:16] != self.time or lm != bytes(24):
                self.problems.append("timestamp or LM")
        elif lm != hmac_md5(secret, self.challenge, client) + client:
            self.problems.append("LMv2")
        if not good:
            return self.error(m, 0xc000006d, signed=False)
        base = hmac_md5(secret, proof)
        if flags & 0x40000000:
            if not self.key_exch or len(sealed) != 16:
                self.problems.append("key exchange")
            self.key = rc4(base, sealed)
        else:
            if sealed:
                self.problems.append("a key without exchange")
            self.key = base
        token = der(0xa1, der(0x30, der(0xa0, der(0x0a, b"\x00"))))
        self.reply(m, 0, struct.pack("<HHHH", 9, 0, 72, len(token)) + token)

    def tree_connect(self, m, b):
        size, _, at, length = struct.unpack_from("<HHHH", b, 0)
        path = m[at:at + length].decode("utf-16-le")
        prefix = "\\\\%s\\" % self.address
        name = path[len(prefix):] if path.lower().startswith(prefix.lower()) else None
        found = [n for n in self.shares if name is not None and n.lower() == name.lower()]
        if size != 9 or (not found and (name or "").upper() != "IPC$"):
            return self.error(m, 0xc00000cc)
        self.trees[self.next_tree] = found[0] if found else "IPC$"
        self.next_tree += 1
        self.reply(m, 0, struct.pack("<HBBIII", 16, 1 if found else 2, 0, 0, 0, 0x001f01ff))

    def tree_disconnect(self, m, b):
        tree = struct.unpack_from("<I", m, 36)[0]
        if struct.unpack_from("<H", b, 0)[0] != 4 or tree not in self.trees:
            self.problems.append("tree disconnect")
            return self.error(m, 0xc00000c9)
        del self.trees[tree]
        self.reply(m, 0, struct.pack("<HH", 4, 0))

    def tree_of(self, m):
        name = self.trees.get(struct.unpack_from("<I", m, 36)[0])
        if name is None:
            self.problems.append("no such tree")
        return name

    def node(self, path, tree=None):
        here = self.tree if tree is None else tree
        for part in [p for p in path.split("\\") if p] if path else []:
            if not isinstance(here, dict) or part not in here:
                return None
            here = here[part]
        return here

    def create(self, m, b):
        access, _, share, disposition, options, at, length = struct.unpack_from("<IIIIIHH", b, 24)
        path = m[at:at + length].decode("utf-16-le")
        tree = self.tree_of(m)
        if tree == "IPC$":                               # V1.38.0: srvsvc only, to write a question into it.
            self.pipe_access.append(access)
            if path.lower() != "srvsvc" or disposition != 1:
                self.problems.append("pipe %r" % path)
                return self.error(m, 0xc0000034)
            if not self.enumerate_ok:
                return self.error(m, 0xc0000022)
            handle = self.next_handle
            self.next_handle += 1
            self.handles[handle] = [None, None, bytearray()]       # A pipe: what waits to be read.
            body = (struct.pack("<HBBIQQQQQQII", 89, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0x80, 0)
                    + struct.pack("<QQ", handle, ~handle & (2**64 - 1)) + struct.pack("<II", 0, 0))
            return self.reply(m, 0, body)
        self.access.append(access)
        if access & WRITE_RIGHTS or disposition != 1:
            self.problems.append("asked to write: %x %d" % (access, disposition))
            return self.error(m, 0xc0000022)
        node = self.node(path, self.shares.get(tree, self.tree))
        if node is None:
            return self.error(m, 0xc0000034)
        if options & 1 and not isinstance(node, dict):
            return self.error(m, 0xc0000103)
        if options & 0x40 and isinstance(node, dict):
            return self.error(m, 0xc00000ba)
        handle = self.next_handle
        self.next_handle += 1
        self.handles[handle] = [node, None, None]
        size = 0 if isinstance(node, dict) else len(node)
        body = (struct.pack("<HBBIQQQQQQII", 89, 0, 0, 1, 0, 0, 0, 0, size, size, 0x10 if size == 0 and
                            isinstance(node, dict) else 0x80, 0) + struct.pack("<QQ", handle, ~handle & (2**64 - 1))
                + struct.pack("<II", 0, 0))
        self.reply(m, 0, body)

    def handle_of(self, raw):
        persistent, volatile = struct.unpack("<QQ", raw)
        if volatile != ~persistent & (2**64 - 1) or persistent not in self.handles:
            return None
        return persistent

    def query_directory(self, m, b):
        size, kind, flags, _, raw, at, length, room = struct.unpack_from("<HBBI16sHHI", b, 0)
        handle = self.handle_of(raw)
        if size != 33 or kind != 1 or handle is None or m[at:at + length] != utf16("*"):
            self.problems.append("query directory")
            return self.error(m, 0xc000000d)
        node, left = self.handles[handle][:2]
        if flags & 1 or left is None:
            names = list(node)
            self.rng.shuffle(names)
            left = [(".", {}), ("..", {})] + [(n, node[n]) for n in names]
            self.handles[handle][1] = left
        if not left:
            return self.error(m, NO_MORE_FILES)
        room, chosen, total = min(room, self.chunk), [], 0
        while left:
            name, item = left[0]
            attributes = 0x10 if isinstance(item, dict) else 0x80
            if name.startswith("hidden"):
                attributes |= 2
            size_ = 0 if isinstance(item, dict) else item if isinstance(item, int) else len(item)
            entry = struct.pack("<IIQQQQQQII", 0, 0, 0, 0, 0, 0, size_, 0, attributes, len(utf16(name))) + utf16(name)
            if chosen and total + len(entry) > room:
                break
            chosen.append(bytearray(entry))
            total += (len(entry) + 7) & ~7
            left.pop(0)
        out = bytearray()
        for k, entry in enumerate(chosen):        # Each but the last padded to 8, and its NextEntryOffset.
            if k < len(chosen) - 1:
                entry += bytes(-len(entry) % 8)
                struct.pack_into("<I", entry, 0, len(entry))
            out += entry
        self.reply(m, 0, struct.pack("<HHI", 9, 72, len(out)) + bytes(out))

    def read(self, m, b):
        size, pad, _, length, offset, raw = struct.unpack_from("<HBBIQ16s", b, 0)
        handle = self.handle_of(raw)
        if handle is not None and self.handles[handle][2] is not None:    # V1.38.0: the pipe's rest.
            waiting = self.handles[handle][2]
            length = min(length, self.overflow or length)
            piece = bytes(waiting[:length])
            del waiting[:length]
            self.reads.append((handle, offset, length))
            return self.reply(m, 0x80000005 if waiting else 0,
                              struct.pack("<HBBIII", 17, 80, 0, len(piece), 0, 0) + piece)
        if size != 49 or handle is None or isinstance(self.handles[handle][0], dict):
            self.problems.append("read")
            return self.error(m, 0xc000000d)
        self.reads.append((handle, offset, length))
        data = self.handles[handle][0]
        if length > 65536:
            self.problems.append("read too long")
        if self.rng.random() < self.pending:          # A promise first, then a break nobody asked for.
            async_id = self.rng.randrange(1, 2**40)
            self.reply(m, PENDING, struct.pack("<HBBI", 9, 0, 0, 0) + b"\0", signed=False, async_id=async_id)
            if not self.broke:
                self.broke = True
                brk = bytearray(m)
                brk[24:32] = b"\xff" * 8
                struct.pack_into("<H", brk, 12, 18)
                self.reply(bytes(brk), 0, struct.pack("<HBBI16s", 24, 1, 0, 0, raw), signed=False)
            if offset >= len(data):
                return self.reply(m, 0xc0000011, struct.pack("<HBBI", 9, 0, 0, 0) + b"\0", async_id=async_id)
            piece = data[offset:offset + length]
            return self.reply(m, 0, struct.pack("<HBBIII", 17, 80, 0, len(piece), 0, 0) + piece, async_id=async_id)
        if offset >= len(data):
            return self.error(m, 0xc0000011)
        piece = data[offset:offset + length]
        self.reply(m, 0, struct.pack("<HBBIII", 17, 80, 0, len(piece), 0, 0) + piece)

    def close(self, m, b):
        handle = self.handle_of(b[8:24])
        if handle is None:
            return self.error(m, 0xc0000008)
        del self.handles[handle]
        self.reply(m, 0, struct.pack("<HHI", 60, 0, 0) + bytes(52))

    # -- V1.38.0: IPC$'s srvsvc pipe, by [MS-RPCE] and [MS-SRVS] --
    def ioctl(self, m, b):
        size, _, ctl, raw, in_at, in_count, _, _, _, most, flags = struct.unpack_from("<HHI16sIIIIIII", b, 0)
        handle = self.handle_of(raw)
        if size != 57 or ctl != 0x0011C017 or flags != 1 or handle is None or self.handles[handle][2] is None:
            self.problems.append("ioctl %x" % ctl)
            return self.error(m, 0xc0000010)
        answer = self.rpc(m[in_at:in_at + in_count])
        most = min(most, self.overflow or most)
        out, rest = answer[:most], answer[most:]
        self.handles[handle][2][:] = rest
        body = struct.pack("<HHI16sIIIIII", 49, 0, ctl, raw, 0, 0, 64 + 48, len(out), 0, 0) + out
        self.reply(m, 0x80000005 if rest else 0, body)

    def rpc(self, pdu):
        version, minor, kind, pflags, drep, length, auth, call = struct.unpack_from("<BBBB4sHHI", pdu, 0)
        if (version, minor, drep[0], auth) != (5, 0, 0x10, 0) or length != len(pdu) or pflags != 3:
            self.problems.append("rpc header")
        self.rpc_calls.append(kind)
        if kind == 11:                                   # The bind: SRVSVC 3.0 in NDR.
            n = pdu[24]
            syntax = pdu[32:52]
            if n != 1 or syntax[:16] != bytes.fromhex("c84f324b7016d30112785a47bf6ee188") or syntax[16:] != b"\3\0\0\0":
                self.problems.append("bind %r" % syntax.hex())
            if pdu[52:72] != bytes.fromhex("045d888aeb1cc9119fe808002b104860") + b"\2\0\0\0":
                self.problems.append("transfer syntax")
            port = b"\\PIPE\\srvsvc\0"
            body = struct.pack("<HHIH", 4280, 4280, 0x1234, len(port)) + port
            body += bytes(-(16 + len(body)) % 4)
            body += struct.pack("<BBHHH", 1, 0, 0, 0, 0) + pdu[52:72]
            return self.pdu(12, call, body)
        if kind != 0 or struct.unpack_from("<H", pdu, 22)[0] != 15:
            self.problems.append("rpc request")
            return self.pdu(3, call, struct.pack("<IHBBI", 0, 0, 0, 0, 0x1c010002))
        stub = pdu[24:]
        referent, most, offset, count = struct.unpack_from("<IIII", stub, 0)
        name = stub[16:16 + 2 * count].decode("utf-16-le")
        if name != "\\\\%s\0" % self.address:
            self.problems.append("server name %r" % name)
        at = 16 + 2 * count + (-(16 + 2 * count) % 4)
        level, arm, container, entries, array, longest, resume_ref, resume = struct.unpack_from("<8I", stub, at)
        if (level, arm, entries, array, longest, resume) != (1, 1, 0, 0, 0xffffffff, 0) or not container:
            self.problems.append("NetrShareEnum")
        out = struct.pack("<IIIII", 1, 1, 0x20000, len(self.listed), 0x20004) + struct.pack("<I", len(self.listed))
        strings = b""
        for k, (share, kind_) in enumerate(self.listed):
            out += struct.pack("<III", 0x20008 + 8 * k, kind_, 0x2000c + 8 * k)
            for text in (share, "remarque " * (k % 3)):
                chars = text + "\0"
                piece = struct.pack("<III", len(chars), 0, len(chars)) + utf16(chars)
                strings += piece + bytes(-len(piece) % 4)
        out += strings + struct.pack("<IIII", len(self.listed), 0x20010, 0, 0)
        if not self.fragment:
            return self.pdu(2, call, struct.pack("<IHBB", len(out), 0, 0, 0) + out)
        pieces = [out[i:i + self.fragment] for i in range(0, len(out), self.fragment)]
        whole = b""
        for k, piece in enumerate(pieces):
            flags_ = (1 if k == 0 else 0) | (2 if k == len(pieces) - 1 else 0)
            whole += self.pdu(2, call, struct.pack("<IHBB", len(out), 0, 0, 0) + piece, flags_)
        return whole

    @staticmethod
    def pdu(kind, call, body, flags=3):
        return struct.pack("<BBBB4sHHI", 5, 0, kind, flags, b"\x10\0\0\0", 16 + len(body), 0, call) + body


# ---- The C side's connection ----

class Io(ctypes.Structure):
    _fields_ = [("self", ctypes.c_void_p), ("send", ctypes.c_void_p), ("receive", ctypes.c_void_p),
                ("pump", ctypes.c_void_p), ("now_ms", ctypes.c_void_p)]


class LinkStruct(ctypes.Structure):
    _fields_ = [("self", ctypes.c_void_p), ("connect", ctypes.c_void_p), ("hang_up", ctypes.c_void_p),
                ("random", ctypes.c_void_p), ("filetime", ctypes.c_void_p)]


SEND = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32)
RECEIVE = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32)
PUMP = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)
CONNECT = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_char_p)
HANG_UP = ctypes.CFUNCTYPE(None, ctypes.c_void_p)
RANDOM = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32)
FILETIME = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p)


class Wire:
    """The TCP connection: bytes in pieces of any size, a clock that moves only when the C side waits."""

    def __init__(self, make, rng):
        self.make, self.rng = make, rng
        self.nas, self.closed, self.connects, self.now, self.addresses = None, True, 0, 0, []
        self.callbacks = [SEND(self.send), RECEIVE(self.receive), PUMP(self.pump), PUMP(self.clock),
                          CONNECT(self.connect), HANG_UP(self.hang_up), RANDOM(self.random), FILETIME(self.filetime)]
        self.io = Io(None, *(ctypes.cast(c, ctypes.c_void_p) for c in self.callbacks[:4]))
        self.link = LinkStruct(None, *(ctypes.cast(c, ctypes.c_void_p) for c in self.callbacks[4:]))
        self.history = []

    def send(self, _, data, n):
        if self.closed:
            return 0
        n = min(n, self.rng.choice((n, n, 1, 7, 1460, 3000)))
        self.nas.feed(ctypes.string_at(data, n))
        return n

    def receive(self, _, out, room):
        if not self.nas:
            return 0
        n = min(room, len(self.nas.outbox), self.rng.choice((room, room, 1, 3, 1460, 5000)))
        ctypes.memmove(out, bytes(self.nas.outbox[:n]), n)
        del self.nas.outbox[:n]
        return n

    def pump(self, _):
        self.now += 5
        if self.nas and self.nas.dropped:
            self.closed = True
        return 0 if self.closed else 1

    def clock(self, _):
        return self.now & 0xffffffff

    def connect(self, _, address):
        self.addresses.append(address.decode())
        self.nas = self.make(len(self.history))         # V1.38.0: self.addresses[-1] tells which server.
        self.history.append(self.nas)
        self.closed = False
        self.connects += 1
        return 1

    def hang_up(self, _):
        self.closed = True

    def random(self, _, out, n):
        ctypes.memmove(out, bytes(self.rng.randrange(256) for _ in range(n)), n)

    def filetime(self, _, out):
        ctypes.memmove(out, struct.pack("<Q", 0x01DB000000000000), 8)


class Entry(ctypes.Structure):
    _fields_ = [("name", ctypes.c_char * 64), ("directory", ctypes.c_uint32), ("size", ctypes.c_uint32),
                ("cluster", ctypes.c_uint32), ("attributes", ctypes.c_uint32)]


def tree(rng):
    music = {"piste %02d.mp3" % i: bytes(rng.randrange(256) for _ in range(rng.randrange(1, 3000)))
             for i in range(1, 30)}
    return {
        "Musique": music,
        "Films": {"court.mkv": bytes(rng.randrange(256) for _ in range(300000)), "Vide": {}},
        "Été 2019": {"photo é😀.jpg": b"JPEG" * 1000},
        "zeta.txt": b"bonjour",
        "Alpha.txt": b"",
        "hidden.sys": b"x",
        ".cache": {},
        "@eaDir": {"thumb": b"t"},
        "#recycle": {},
        "énorme.iso": 5 * 2**30,                        # Its size only: more than 4 GiB.
    }


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DigestTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = library()

    def digest(self, kind, *pieces):
        state, out = ctypes.create_string_buffer(256), ctypes.create_string_buffer(33)
        out[32] = b"\xa5"
        self.lib.xo_digest_start(state, kind)
        for p in pieces:
            self.lib.xo_digest_add(state, p, len(p))
        self.lib.xo_digest_finish(state, out)
        self.assertEqual(out.raw[32:], b"\xa5")
        self.assertEqual(state.raw, bytes(256), "the state is erased")
        return out.raw[:32 if kind == 2 else 16]

    def test_md4_against_rfc_1320(self):
        for text, expected in ((b"", "31d6cfe0d16ae931b73c59d7e0c089c0"), (b"a", "bde52cb31de33e46245e05fbdbd6fb24"),
                               (b"abc", "a448017aaf21d8525fc10ae87aa6729d"),
                               (b"message digest", "d9130a8164549fe818874806e1c7014b"),
                               (b"abcdefghijklmnopqrstuvwxyz", "d79e1c308aa5bbcdeea8ed63df412da9"),
                               (b"1234567890" * 8, "e33b4ddc9c38f2199c3e7b164fcc0536")):
            self.assertEqual(self.digest(0, text).hex(), expected, text)
            self.assertEqual(md4(text).hex(), expected, "the reference itself")

    def test_three_against_python(self):
        rng = random.Random(1360)
        for size in list(range(0, 140)) + [511, 512, 513, 4096, 70000]:
            data = bytes(rng.randrange(256) for _ in range(size))
            self.assertEqual(self.digest(0, data), md4(data))
            self.assertEqual(self.digest(1, data), hashlib.md5(data).digest())
            self.assertEqual(self.digest(2, data), hashlib.sha256(data).digest())
            cut = rng.randrange(size + 1)
            self.assertEqual(self.digest(2, data[:cut], data[cut:]), hashlib.sha256(data).digest())
            self.assertEqual(self.digest(1, data[:cut], data[cut:]), hashlib.md5(data).digest())

    def test_hmac(self):
        rng = random.Random(4231)
        out = ctypes.create_string_buffer(32)
        self.lib.xo_hmac(1, b"Jefe", 4, b"what do ya want ", 16, b"for nothing?", 12, None, 0, out)
        self.assertEqual(out.raw[:16].hex(), "750c783e6ab0b503eaa86e310a5db738")         # RFC 2104.
        self.lib.xo_hmac(2, b"Jefe", 4, b"what do ya want for nothing?", 28, None, 0, None, 0, out)
        self.assertEqual(out.raw.hex(), "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843")  # 4231.
        for key_size in (0, 1, 16, 63, 64, 65, 131):
            for size in (0, 1, 55, 64, 300):
                key, data = bytes(rng.randrange(256) for _ in range(key_size)), bytes(rng.randrange(256)
                                                                                      for _ in range(size))
                for kind, h, n in ((1, hashlib.md5, 16), (2, hashlib.sha256, 32)):
                    self.lib.xo_hmac(kind, key, key_size, data[:size // 3], size // 3, data[size // 3:],
                                     size - size // 3, None, 0, out)
                    self.assertEqual(out.raw[:n], hmac.new(key, data, h).digest())

    def test_rc4(self):
        rng = random.Random(4)
        for _ in range(20):
            key = bytes(rng.randrange(256) for _ in range(16))
            data = bytes(rng.randrange(256) for _ in range(rng.randrange(1, 300)))
            room = ctypes.create_string_buffer(data, len(data))
            self.lib.xo_rc4(key, room, len(data))
            self.assertEqual(room.raw, rc4(key, data))

    def test_ntowfv2_of_ms_nlmp(self):
        """MS-NLMP 4.2.4.1.1: User "User", Domain "Domain", Password "Password"."""
        out = ctypes.create_string_buffer(16)
        self.lib.xo_smb_secret(b"Password", b"User", b"Domain", out)
        self.assertEqual(out.raw.hex(), "0c868a403bfd7a93a3001ef22ef02e3f")
        self.lib.xo_smb_secret("mot de passe é".encode(), "élise".encode(), b"", out)
        expected = hmac_md5(md4(utf16("mot de passe é")), utf16("ÉLISE"))
        self.assertEqual(out.raw, expected)

    def test_utf16(self):
        out = ctypes.create_string_buffer(64)
        for text, expected in (("abc", "abc"), ("é€", "é€"), ("a😀b", "a😀b")):
            n = self.lib.xo_smb_utf16(text.encode(), out, 32)
            self.assertEqual(out.raw[:2 * n], utf16(expected))
        n = self.lib.xo_smb_utf16(b"caf\xe9!", out, 32)          # Not UTF-8: Latin-1.
        self.assertEqual(out.raw[:2 * n], utf16("café!"))
        self.assertEqual(self.lib.xo_smb_utf16(b"abcdef", out, 3), 3)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class NasTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = library()

    def start(self, seed=7, user="Alice", password="s3cret", share="Media", **options):
        rng = random.Random(seed)
        self.files = tree(rng)
        self.wire = Wire(lambda k: Nas(self.files, random.Random(seed * 100 + k), **options), rng)
        self.memory = ctypes.create_string_buffer(NAS_MEMORY + 64)
        self.nas = ctypes.create_string_buffer(65536)
        self.lib.xo_nas_init(self.nas, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))
        secret = ctypes.create_string_buffer(16)
        self.lib.xo_smb_secret(password.encode(), user.encode(), b"", secret)
        self.lib.xo_nas_set(self.nas, 0, b"192.168.1.20", share.encode(), user.encode(), secret)
        self.volume = self.lib.xo_nas_volume(self.nas)
        self.assertTrue(self.volume)

    def listing(self, folder=0, page=16):
        out, got = [], 0
        while True:
            entries, count, more = (Entry * page)(), ctypes.c_uint32(), ctypes.c_uint32()
            error = self.lib.xo_fat_list(self.volume, folder, got, entries, page, ctypes.byref(count),
                                         ctypes.byref(more))
            if error:
                return error
            out += [(e.name.decode(), e.directory, e.size, e.cluster, e.attributes) for e in entries[:count.value]]
            got += count.value
            if not more.value:
                return out

    def read(self, entry, offset=0, size=None):
        size = entry[2] - offset if size is None else size
        room, done = ctypes.create_string_buffer(size + 1), ctypes.c_uint32()
        error = self.lib.xo_fat_read(self.volume, entry[3], entry[2], offset, room, size, ctypes.byref(done))
        return error, room.raw[:done.value]

    def check_clean(self):
        for nas in self.wire.history:
            self.assertEqual(nas.problems, [])
            self.assertTrue(all(not a & WRITE_RIGHTS for a in nas.access))

    def test_browse_and_read(self):
        self.start()
        top = self.listing()
        self.assertEqual([e[0] for e in top], ["?t? 2019", "Films", "Musique", "?norme.iso", "Alpha.txt", "zeta.txt"])
        self.assertEqual([e[1] for e in top], [1, 1, 1, 0, 0, 0])
        self.assertEqual(top[3][2], 0xffffffff)           # More than 4 GiB: its first 4.
        self.assertTrue(all(e[4] == 1 for e in top))      # Read only.
        music = self.listing(top[2][3], page=7)
        self.assertEqual([e[0] for e in music], sorted(self.files["Musique"]))
        for e in music:
            error, data = self.read(e)
            self.assertEqual(error, 0)
            self.assertEqual(data, self.files["Musique"][e[0]])
        films = self.listing(top[1][3])
        self.assertEqual([e[0] for e in films], ["Vide", "court.mkv"])
        self.assertEqual(self.listing(films[0][3]), [])
        film, whole = films[1], self.files["Films"]["court.mkv"]
        rng = random.Random(3)
        for _ in range(30):                               # Anywhere, any size: more than one message's worth.
            offset = rng.randrange(len(whole))
            size = rng.randrange(1, 200000)
            error, data = self.read(film, offset, min(size, len(whole) - offset))
            self.assertEqual((error, data), (0, whole[offset:offset + size]))
        error, data = self.read(film, len(whole) - 5, 5)
        self.assertEqual(data, whole[-5:])
        summer = self.listing(top[0][3])
        self.assertEqual(summer[0][0], "photo ??.jpg")    # é, then the two halves of one: '?' each character.
        self.assertEqual(self.read(summer[0])[1], self.files["Été 2019"]["photo é😀.jpg"])
        again = self.listing()                            # The same numbers on the way back.
        self.assertEqual(again, top)
        self.assertEqual(self.wire.connects, 1)
        self.assertEqual(self.wire.addresses, ["192.168.1.20"])
        self.check_clean()
        self.assertTrue(self.wire.history[0].broke, "the break nobody asked for was sent")

    def test_other_nas(self):
        """2.0.2 without credits charged, no key exchange, no time given (LMv2), small pieces of folders."""
        self.start(dialects=(0x0202,), large_mtu=False, key_exch=False, timestamp=False, chunk=300, pending=0)
        top = self.listing()
        self.assertEqual(len(top), 6)
        music = self.listing(top[2][3])
        self.assertEqual(len(music), 29)
        self.assertEqual(self.read(music[3])[1], self.files["Musique"][music[3][0]])
        self.assertGreater(self.wire.history[0].seen.count(14), 10)
        self.check_clean()

    def test_a_big_folder(self):
        self.start(chunk=8000)
        self.files["Musique"].update({"z%05d.mp3" % i: b"" for i in range(5000)})
        music = self.listing(self.listing()[2][3], page=64)
        self.assertEqual(len(music), 4096)
        self.assertEqual(self.lib.xo_nas_left_out(self.nas), 1)
        self.check_clean()

    def test_refusals(self):
        self.start(password="faux")
        self.assertEqual(self.listing(), 1)               # XO_FAT_READ_ERROR.
        self.assertEqual(self.lib.xo_nas_result(self.nas), DENIED)
        self.start(share="Autre")
        self.assertEqual(self.lib.xo_nas_connect(self.nas), NO_SHARE)
        self.start(dialects=(0x0300,))
        self.assertEqual(self.lib.xo_nas_connect(self.nas), NO_DIALECT)
        self.start(user="")                               # Anonymous, refused by this NAS.
        self.assertEqual(self.lib.xo_nas_connect(self.nas), DENIED)
        self.start(user="", guest_ok=True)                # Anonymous, let in: nothing signed.
        self.assertEqual(self.lib.xo_nas_connect(self.nas), OK)
        self.assertEqual(len(self.listing()), 6)
        self.assertIsNone(self.wire.history[-1].key)
        self.check_clean()

    def test_lost_in_the_middle(self):
        """The connection drops: signed in again, once, and on from where it was."""
        rng = random.Random(9)
        for drop in (5, 9, 13, 15):                     # A folder's opening, a file's, a read.
            self.start(seed=20 + drop, drop_after=None)
            self.wire.make = (lambda d: lambda k: Nas(self.files, random.Random(k), drop_after=d if k == 0 else None))(drop)
            film = self.listing(self.listing()[1][3])[1]
            whole = self.files["Films"]["court.mkv"]
            offset = rng.randrange(50000)
            error, data = self.read(film, offset, 200000)
            self.assertEqual((error, data), (0, whole[offset:offset + 200000]), drop)
            self.assertEqual(self.wire.connects, 2, drop)
            self.check_clean()

    def test_a_false_signature(self):
        self.start(spoil=True)
        self.assertEqual(self.listing(), 1)
        self.assertEqual(self.lib.xo_nas_result(self.nas), SIGNATURE)

    def test_silence(self):
        self.start()
        self.wire.make = lambda k: Nas(self.files, random.Random(k), drop_after=0)
        self.wire.pump = lambda _: (setattr(self.wire, "now", self.wire.now + 5), 1)[1]   # Open, but mute.
        self.wire.callbacks[2] = PUMP(self.wire.pump)
        self.wire.io.pump = ctypes.cast(self.wire.callbacks[2], ctypes.c_void_p)
        self.lib.xo_nas_init(self.nas, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))
        self.lib.xo_nas_set(self.nas, 0, b"192.168.1.20", b"Media", b"Alice", bytes(16))
        self.assertEqual(self.lib.xo_nas_connect(self.nas), NO_ANSWER)
        self.assertGreaterEqual(self.wire.now, 8000)

    def test_save(self):
        self.start(user="Alice", password="s3cret")
        out = ctypes.create_string_buffer(SAVE_BYTES)
        self.assertEqual(self.lib.xo_nas_save(self.nas, out), SAVE_BYTES)
        self.assertEqual(out.raw[:8], b"XNAS\x02\0\0\0")       # V1.38.0: four servers.
        self.assertNotIn(b"s3cret", out.raw)
        self.assertNotIn(utf16("s3cret"), out.raw)
        generation = self.lib.xo_nas_generation(self.nas)
        other = ctypes.create_string_buffer(65536)
        self.lib.xo_nas_init(other, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))
        self.assertEqual(self.lib.xo_nas_load(other, out.raw, SAVE_BYTES), 1)
        again = ctypes.create_string_buffer(SAVE_BYTES)
        self.lib.xo_nas_save(other, again)
        self.assertEqual(again.raw, out.raw)
        self.assertEqual(self.lib.xo_nas_load(other, b"XNAS\x03" + out.raw[5:], SAVE_BYTES), 0)
        self.assertEqual(self.lib.xo_nas_load(other, out.raw, SAVE_BYTES - 1), 0)
        self.assertNotEqual(self.lib.xo_nas_generation(other), 0)
        self.assertEqual(self.lib.xo_nas_generation(self.nas), generation)


import test_v1210 as socks  # noqa: E402
from test_v1280 import Base, SCREEN, ACTION  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
A, B, START, UP, DOWN, RIGHT = 0x1000, 0x2000, 0x0010, 0x0001, 0x0002, 0x0008
TEXT_NAS_ADDRESS, TEXT_NAS_PASSWORD = 2, 5
NAS_ROWS = ["SERVEUR : 1 SUR 4", "ADRESSE DU NAS : AUCUNE", "DOSSIER PARTAGE : TOUS", "UTILISATEUR : INVITE",
            "MOT DE PASSE : AUCUN",
            "OUVRIR LE LECTEUR RESEAU", "OUBLIER LE LECTEUR RESEAU"]


def first_server(test):
    """V1.38.0: the page's server back to the first one (the menu stays from one test to the next)."""
    if not test.lib.xo_menu_nas_slot():
        return
    test.section(5)                                       # Réglages › Réseau › Lecteur réseau, its row "Serveur".
    test.press(A)
    test.press(UP)
    test.press(A)
    while test.lib.xo_menu_nas_slot():
        test.press(0x0004)                                # Left.
    test.press(B)                                         # Réseau, then Réglages.
    test.press(B)


class MenuTests(Base):
    def setUp(self):
        super().setUp()
        self.lib.xo_menu_set_nas(b"", b"", b"", 0, 0, 0)     # The menu stays from one test to the next.
        first_server(self)

    def nas_group(self):
        self.section(5)                                   # Réglages, its first card: Réseau.
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.rows()[-1], "LECTEUR RESEAU (NAS)")
        self.press(UP)                                    # Round to the last row.
        self.assertEqual(self.press(A), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lines()[0]), (SCREEN("XO_MENU_GROUP"), "LECTEUR RESEAU"))

    def test_from_reseau_and_back_to_it(self):
        self.nas_group()
        self.assertEqual(self.rows(), NAS_ROWS)
        self.assertEqual(self.lib.xo_menu_private(), 1)   # Never read from the PC.
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lines()[0], "RESEAU")
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertTrue(any(l == "> LECTEUR RESEAU (NAS)" for l in self.lines()))
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_MAIN"))

    def test_what_is_typed_goes_to_the_caller_once(self):
        self.nas_group()
        self.press(DOWN)
        self.assertEqual(self.press(A), 0)                # Its address.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_text_for(), self.lib.xo_menu_private()),
                         (SCREEN("XO_MENU_ASK_TEXT"), TEXT_NAS_ADDRESS, 1))
        for ch in "192.168.1.20":
            self.lib.xo_keyboard_type(ord(ch))
        self.assertEqual(self.press(START), ACTION("XO_ACTION_NAS_TEXT"))
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))
        out = ctypes.create_string_buffer(64)
        self.assertEqual(self.lib.xo_menu_answer(out, 64), TEXT_NAS_ADDRESS)
        self.assertEqual(out.value, b"192.168.1.20")
        self.assertEqual(self.lib.xo_menu_answer(out, 64), 0)
        self.assertEqual(out.value, b"")
        for _ in range(3):
            self.press(DOWN)
        self.assertEqual(self.press(A), 0)                # The password: B, nothing given.
        self.assertEqual(self.lib.xo_menu_text_for(), TEXT_NAS_PASSWORD)
        self.lib.xo_keyboard_type(ord("x"))
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lib.xo_menu_answer(out, 64), 0)

    def test_values_shown_and_the_password_never(self):
        self.lib.xo_menu_set_nas(b"192.168.1.20", b"Media", b"alice", 1, 1, 1)
        self.nas_group()
        self.assertEqual(self.rows()[:5], ["SERVEUR : 1 SUR 4", "ADRESSE DU NAS : 192.168.1.20",
                                           "DOSSIER PARTAGE : Media", "UTILISATEUR : alice", "MOT DE PASSE : GARDE"])
        self.press(DOWN)
        self.press(DOWN)
        self.press(DOWN)
        self.press(DOWN)
        self.assertEqual(self.press(A), 0)                # The password's keyboard starts empty.
        self.assertEqual(self.lib.xo_keyboard_length(), 0)

    def test_fichiers_opens_it_or_its_settings(self):
        self.section(4)
        while self.lib.xo_menu_selection() != 3:
            self.press(RIGHT)
        self.assertEqual(self.press(A), 0)                # Nothing given: what to reach first.
        self.assertEqual((self.lib.xo_menu_screen(), self.lines()[0]), (SCREEN("XO_MENU_GROUP"), "LECTEUR RESEAU"))
        self.assertEqual(self.press(B), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section()), (SCREEN("XO_MENU_MAIN"), 4))
        self.lib.xo_menu_set_nas(b"192.168.1.20", b"Media", b"", 0, 1, 1)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_NAS_OPEN"))
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_FILES"))
        self.assertEqual(self.lib.xo_menu_nas_target(), 0xffffffff)     # V1.38.0: every server.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HomeTests(unittest.TestCase):
    """kernel/sock.c's home mode: the home network's addresses only, by number."""

    def world(self, home=True):
        w = socks.World(self)
        if home:
            w.lib.xo_socks_home(w.n)
        return w

    def test_only_the_home_network(self):
        w = self.world()
        for address, state in (("192.168.1.20", socks.CONNECTING), ("10.0.0.5", socks.CONNECTING),
                               ("93.184.215.14", socks.NO_ADDRESS), ("8.8.8.8", socks.NO_ADDRESS),
                               ("192.168.1.37", socks.NO_ADDRESS),       # Itself.
                               ("192.168.1.255", socks.NO_ADDRESS), ("192.168.1.0", socks.NO_ADDRESS),
                               ("127.0.0.1", socks.NO_ADDRESS), ("169.254.3.4", socks.NO_ADDRESS),
                               ("example.com", socks.BAD_NAME), ("nas.local", socks.BAD_NAME)):
            which = w.open(address, 445)
            self.assertTrue(which, address)
            self.assertEqual(w.state(which), state, address)
            w.lib.xo_sock_close(w.n, socks.OWNER, which, w.now)
            w.lib.xo_socks_init(w.n, w.memory)
            w.lib.xo_socks_switch(w.n, 1)
            w.lib.xo_socks_home(w.n)
            w.lib.xo_socks_route(w.n, socks.CONSOLE_MAC, socks.n32(socks.LAN), socks.MASK, socks.n32(socks.ROUTER), 0)

    def test_the_programs_set_stays_on_the_internet(self):
        w = self.world(home=False)
        self.assertEqual(w.state(w.open("192.168.1.20", 445)), socks.NO_ADDRESS)


class SourceTests(unittest.TestCase):
    def test_read_only_rights(self):
        text = (ROOT / "kernel/smb.c").read_text(encoding="utf-8")
        self.assertIn("return create(s, path, chars, directory ? 0x00100081u : 0x00120089u, directory ? 1u : 0x40u,",
                      text)
        self.assertIn("put32(b + 36, 1);                           /* Open what is there, never create. */", text)
        for command in ("WRITE = ", "SET_INFO", "0x0009", "LOCK"):
            self.assertNotIn(command, text)
        # V1.38.0: the one IOCTL is the pipe's (FSCTL_PIPE_TRANSCEIVE), on srvsvc only, opened with PIPE_ACCESS.
        self.assertEqual(text.count("request(s, IOCTL)"), 1)
        self.assertEqual(text.count("put32(b + 4, FSCTL_PIPE_TRANSCEIVE);"), 1)
        self.assertEqual(text.count("PIPE_ACCESS"), 2)
        self.assertIn("create(s, srvsvc_name, 6, PIPE_ACCESS, 0, handle, 0, 0)", text)

    def test_the_journal_never_names_it(self):
        block = MAIN[MAIN.index("/* ---- V1.36.0: the network drive"):MAIN.index("static void nas_open(void) {")]
        for line in block.split(chr(10)):
            if "xo_netlog_line(" in line or "put(line" in line:
                for name in ("nas.address", "nas.share", "nas.user", "nas.domain", "nas.secret", "typed", "text"):
                    self.assertNotIn(name, line.replace('"', " ").split("(")[1] if "(" in line else line)
        self.assertEqual(block.count("if (loop.remote_until) {"), 2)       # Answers and forgetting: the pad's.
        self.assertNotIn("xo_fatw_", block)                                # NAS.SAV written in place, never made.
        self.assertIn('xo_save_write(fs, saves_folder(fs, "NAS.SAV"), "NAS.SAV", data, length, xo_disk_write)', block)

    def test_no_password_kept(self):
        header = (ROOT / "include/nas.h").read_text(encoding="utf-8")
        self.assertNotIn("password", header.split("struct xo_nas {")[1].split("};")[0])


if __name__ == "__main__":
    unittest.main()
