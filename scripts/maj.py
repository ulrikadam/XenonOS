"""V1.87.0 (the user's "pouvoir mettre à jour XenonOS via internet", 23 December 2026): XenonOS's update package,
signed (docs/MISE-A-JOUR.md).

    python scripts/maj.py cle FILE            makes the project's key: FILE gets the secret (32 bytes, kept on the
                                              user's PC only, never published), the public half is printed
    python scripts/maj.py paquet ZIP OUT --cle FILE
                                              the update package of a release, from its USB zip, signed

The package, "XenonOS-MAJ.xou":
    b"XOMAJ001", the list's length (u32 big-endian), the list (ASCII lines ending "\\n"):
        "version V1.87.0"
        "fichier <bytes> <sha256 in hex> <path>"   one a file, in the order they follow
    the list's Ed25519 signature (64 bytes), then each file's bytes, one after the other.
Only NOYAU.ELF (the kernel, the release's xenon.elf) and what is in XENONOS/ go in; never a .SAV (a save is the
user's), never xenon.elf (the small loader), never the start-up chain.

Ed25519 here is written from RFC 8032 (section 5.1), whole numbers only; it is checked against the RFC's first
test vector. The constants of kernel/sign.c are computed by `python scripts/maj.py constantes`.
"""
import hashlib
import os
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAGIC = b"XOMAJ001"
P = 2 ** 255 - 19
L = 2 ** 252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, P - 2, P) % P
SQRT_M1 = pow(2, (P - 1) // 4, P)


def _sha512(data):
    return hashlib.sha512(data).digest()


def _add(p, q):
    x1, y1, z1, t1 = p
    x2, y2, z2, t2 = q
    a = (y1 - x1) * (y2 - x2) % P
    b = (y1 + x1) * (y2 + x2) % P
    c = 2 * t1 * t2 * D % P
    d = 2 * z1 * z2 % P
    e, f, g, h = b - a, d - c, d + c, b + a
    return e * f % P, g * h % P, f * g % P, e * h % P


def _mul(s, p):
    q = (0, 1, 1, 0)
    while s:
        if s & 1:
            q = _add(q, p)
        p = _add(p, p)
        s >>= 1
    return q


def _recover_x(y, sign):
    xx = (y * y - 1) * pow(D * y * y + 1, P - 2, P) % P
    x = pow(xx, (P + 3) // 8, P)
    if (x * x - xx) % P:
        x = x * SQRT_M1 % P
    if (x * x - xx) % P:
        raise ValueError("not a point")
    if x & 1 != sign:
        x = P - x
    return x


_GY = 4 * pow(5, P - 2, P) % P
_GX = _recover_x(_GY, 0)
G = (_GX, _GY, 1, _GX * _GY % P)


def _encode(p):
    x, y, z, _ = p
    zi = pow(z, P - 2, P)
    x, y = x * zi % P, y * zi % P
    return (y | ((x & 1) << 255)).to_bytes(32, "little")


def _expand(secret):
    h = _sha512(secret)
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    return a, h[32:]


def public_key(secret):
    a, _ = _expand(secret)
    return _encode(_mul(a, G))


def sign(secret, message):
    a, prefix = _expand(secret)
    pub = _encode(_mul(a, G))
    r = int.from_bytes(_sha512(prefix + message), "little") % L
    big_r = _encode(_mul(r, G))
    k = int.from_bytes(_sha512(big_r + pub + message), "little") % L
    s = (r + k * a) % L
    return big_r + s.to_bytes(32, "little")


def verify(pub, message, signature):
    """For the tests: the same check the kernel makes."""
    if len(signature) != 64 or int.from_bytes(signature[32:], "little") >= L:
        return False
    y = int.from_bytes(pub, "little")
    sign_bit, y = y >> 255, y & ((1 << 255) - 1)
    try:
        x = _recover_x(y, sign_bit)
    except ValueError:
        return False
    a_point = (x, y, 1, x * y % P)
    k = int.from_bytes(_sha512(signature[:32] + pub + message), "little") % L
    s = int.from_bytes(signature[32:], "little")
    left = _mul(s, G)
    right = _add(_decode_point(signature[:32]), _mul(k, a_point))
    return _encode(left) == _encode(right)


def _decode_point(data):
    y = int.from_bytes(data, "little")
    sign_bit, y = y >> 255, y & ((1 << 255) - 1)
    x = _recover_x(y, sign_bit)
    return x, y, 1, x * y % P


# RFC 8032, 7.1, TEST 1.
RFC_SECRET = bytes.fromhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60")
RFC_PUBLIC = bytes.fromhex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a")
RFC_SIGNATURE = bytes.fromhex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46"
                              "bd25bf5f0595bbe24655141438e7a100b")
assert public_key(RFC_SECRET) == RFC_PUBLIC and sign(RFC_SECRET, b"") == RFC_SIGNATURE


# ---- the package ----
def allowed(path):
    """What an update may write: the kernel, and what is in XENONOS (no save)."""
    if path == "NOYAU.ELF":
        return True
    if not path.startswith("XENONOS/") or path.upper().endswith(".SAV") or ".." in path.split("/"):
        return False
    return all(part and all(32 <= ord(c) < 127 and c not in '\\:*?"<>|' for c in part) for part in path.split("/"))


def build_package(files, version, secret):
    """`files`: [(path on the key, bytes)] -> the package's bytes."""
    lines = ["version %s" % version]
    for path, data in files:
        assert allowed(path), path
        lines.append("fichier %d %s %s" % (len(data), hashlib.sha256(data).hexdigest(), path))
    listing = ("\n".join(lines) + "\n").encode("ascii")
    out = bytearray(MAGIC) + len(listing).to_bytes(4, "big") + listing + sign(secret, listing)
    for _, data in files:
        out += data
    return bytes(out)


def from_zip(zip_path):
    """A release's USB zip -> its version and [(path, bytes)]: xenon.elf as NOYAU.ELF, XENONOS's files, no save."""
    name = Path(zip_path).name
    version = "V" + name.split("-v", 1)[1].split("-", 1)[0]
    files = []
    with zipfile.ZipFile(zip_path) as z:
        files.append(("NOYAU.ELF", z.read("xenon.elf")))
        for member in sorted(z.namelist()):
            # V1.88.0: RADIOS.TXT is the user's own list of radios: never replaced by an update.
            if (member.startswith("XENONOS/") and not member.endswith("/") and not member.upper().endswith(".SAV")
                    and member != "XENONOS/Programmes/RADIOS.TXT"):
                files.append((member, z.read(member)))
    return version, files


def main(argv):
    if argv[:1] == ["cle"] and len(argv) == 2:
        target = Path(argv[1])
        if target.exists():
            raise SystemExit("la clé existe déjà : %s (jamais écrasée)" % target)
        secret = os.urandom(32)
        target.write_bytes(secret)
        print("clé secrète écrite :", target)
        print("clé publique :", public_key(secret).hex())
        return
    if argv[:1] == ["paquet"] and len(argv) == 5 and argv[3] == "--cle":
        secret = Path(argv[4]).read_bytes()
        assert len(secret) == 32
        version, files = from_zip(argv[1])
        data = build_package(files, version, secret)
        Path(argv[2]).write_bytes(data)
        print("%s : %s, %d fichiers, %d octets, sha256 %s" % (argv[2], version, len(files), len(data),
                                                              hashlib.sha256(data).hexdigest()[:8]))
        return
    if argv[:1] == ["publique"] and len(argv) == 2:
        print(public_key(Path(argv[1]).read_bytes()).hex())
        return
    raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
