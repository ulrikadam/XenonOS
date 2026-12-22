"""XBOX.XOA (GPL-2.0): essais/essai_xiso.py, the disc's file system (src/xiso.c) and the kernel's files read back.

An image XISO is made here (essais/xiso.py) of 315 files and 12 folders: nested folders 6 deep, an empty
folder, an empty file, a file of 3 MiB and more (read across the 1 MiB pieces of xiso.c), 300 files in one folder
(a table of several sectors), names of every case, with spaces and signs, one of 255 signs (XDVDFS's longest); the
same files again in the image of a whole disc (the game's partition at 0x02080000). Then, on each image:

- the file system alone (the bench's doors m_iso_*, src/xiso.c): the volume found at the right partition; every
  directory listed (each name, size and kind, in the table's own order); every file found, read whole and in pieces
  at offsets drawn by chance, its bytes the same to the last one; names in capitals or small letters, '/' or '\\',
  separators before and after, "." between; names that are not there (and a file taken for a folder) not found; a
  read past the end; 2 MiB read into the guest's memory;
- the whole machine (the kernel's NtOpenFile, NtQueryDirectoryFile, NtReadFile): the trial program lit_disque
  (essais/programmes/lit_disque.c) as default.xbe walks every folder and reads every file; its DbgPrint lines say how
  many folders, files and bytes, the sum of the CRC-32 of each line it made, the largest file and the deepest folder,
  all of which this trial computes from the files it put in.

python essais/essai_xiso.py   (from emulateurs/xbox): its results in French, then R\u00c9USSI or what is wrong (exit 0 or 1).
"""
import ctypes
import random
import struct
import sys
import time
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import banc  # noqa: E402
import xbe   # noqa: E402
import xiso  # noqa: E402

OUT = banc.OUT / "xiso"
WHOLE_DISC = 0x02080000
SEED = 20261219
faults = []
checks = [0]


def check(condition, text):
    checks[0] += 1
    if not condition:
        faults.append(text)
        print("  FAUX : " + text)
    return condition


def the_files(r):
    """The files of the image: {path: bytes, or None for an empty folder}."""
    files = {
        "Lisez-moi.txt": ("Une image XISO faite ici pour essayer XBOX.XOA.\r\n" * 37).encode("ascii"),
        "media/Motif.bin": bytes(range(256)) * 64,
        "media/grand.bin": r.randbytes(3 * 1024 * 1024 + 123),
        "media/vide.bin": b"",
        "media/sons/bip.wav": r.randbytes(7000),
        "media/sons/Musique Du Menu.WAV": r.randbytes(65536),
        "media/sons/x": b"un nom d'une lettre",
        "a/b/c/d/e/f/profond.txt": b"au fond de six dossiers",
        "a/b/c/autre.bin": r.randbytes(2049),
        "a/B2/fichier.dat": r.randbytes(2048),
        "vide/": None,
        "Nom avec espaces & signes (1).txt": b"des espaces, une esperluette, des parentheses",
        "MAJUSCULES/MiNuScUlEs.TxT": b"des capitales et des minuscules",
        "MAJUSCULES/z.Z.z": r.randbytes(10),
        "n" + "L" * 250 + ".txt": b"un nom de 255 signes",
    }
    for i in range(300):
        files["beaucoup/f%03d.dat" % i] = r.randbytes(r.choice((0, 1, 2047, 2048, 2049, r.randrange(1, 9000))))
    return files


def directories_of(files):
    """Every folder (the root as ""): {folder: {name: (size, is_folder)}}."""
    out = {"": {}}
    for path, data in files.items():
        names = [n for n in path.split("/") if n]
        for depth in range(len(names)):
            parent = "/".join(names[:depth])
            here = "/".join(names[:depth + 1])
            last = depth == len(names) - 1 and data is not None
            out.setdefault(parent, {})
            if last:
                out[parent][names[depth]] = (len(data), False)
            else:
                out.setdefault(here, {})
                out[parent][names[depth]] = (None, True)
    return out


def table_order(path, folder):
    """The names of a folder's table in the order of their offsets (what xiso_list must give), read from the image."""
    base = xiso.partition(path)
    listing = xiso.listing(path)
    if folder:
        sector, size, _ = listing[folder]
    else:
        with open(path, "rb") as f:
            f.seek(base + xiso.VOLUME_SECTOR * xiso.SECTOR)
            sector, size = struct.unpack_from("<II", f.read(xiso.SECTOR), 20)
    with open(path, "rb") as f:
        f.seek(base + sector * xiso.SECTOR)
        table = f.read(size)
    names, at = [], 0
    while at + 14 <= len(table):
        if at % xiso.SECTOR > xiso.SECTOR - 14:
            at = (at // xiso.SECTOR + 1) * xiso.SECTOR
            continue
        left, = struct.unpack_from("<H", table, at)
        if left == 0xFFFF:
            at = (at // xiso.SECTOR + 1) * xiso.SECTOR
            continue
        length = table[at + 13]
        names.append(table[at + 14:at + 14 + length].decode("latin-1"))
        at += (14 + length + 3) & ~3
    return names


def essai_systeme(lib, path, files, offset, index, r):
    """The file system alone, through the bench's doors."""
    what = "image a 0x%08X" % offset
    lib.m_start()
    check(lib.m_disc(str(path).encode()) == 1, what + " : le fichier ne s'ouvre pas")
    found = lib.m_iso_open()
    if not check(found == 1, what + " : volume XDVDFS pas trouve"):
        return
    got_offset = lib.m_iso_info(2) | (lib.m_iso_info(3) << 32)
    check(lib.m_iso_info(1) == index and got_offset == offset,
          what + " : partition %d a %08X au lieu de %d a %08X" % (lib.m_iso_info(1), got_offset, index, offset))
    print("  volume trouve : partition %d de XBOX_XISO_PARTITION_AT, a l'octet 0x%08X ; racine au secteur %d, %d octets"
          % (lib.m_iso_info(1), got_offset, lib.m_iso_info(8), lib.m_iso_info(9)))
    folders = directories_of(files)
    entries = 0
    for folder, children in sorted(folders.items()):
        got = banc.iso_list(lib, folder.replace("/", "\\"))
        names = [g[0] for g in got]
        entries += len(got)
        check(names == table_order(path, folder), what + " : dossier %r : liste dans un autre ordre que la table" % folder)
        check(sorted(names) == sorted(children),
              what + " : dossier %r : %d entrees au lieu de %d" % (folder, len(names), len(children)))
        for name, sector, size, attributes in got:
            want = children.get(name)
            if want is None:
                continue
            is_folder = bool(attributes & xiso.ATTR_DIRECTORY)
            check(is_folder == want[1], what + " : %s/%s : dossier %s au lieu de %s" % (folder, name, is_folder, want[1]))
            if not want[1]:
                check(size == want[0], what + " : %s/%s : %d octets au lieu de %d" % (folder, name, size, want[0]))
    print("  %d dossiers listes (%d entrees) : noms, tailles, sortes, ordre de leur table" % (len(folders), entries))
    whole = pieces = 0
    read_bytes = 0
    for name, data in sorted(files.items()):
        if data is None:
            continue
        e = banc.iso_find(lib, name)
        if not check(e is not None, what + " : %s pas trouve" % name):
            continue
        check(e[1] == len(data) and not e[2] & xiso.ATTR_DIRECTORY and e[3] == name.split("/")[-1],
              what + " : %s : entree %r" % (name, e))
        got = banc.iso_read(lib, name, 0, len(data) + 100)
        whole += 1
        read_bytes += len(got)
        check(got == data, what + " : %s : %d octets lus, %s" % (name, len(got), "les memes" if got == data else
                                                                  "DIFFERENTS"))
        for _ in range(3):
            at = r.randrange(0, len(data) + 1)
            n = r.choice((1, 2, 3, 511, 2048, 4096, r.randrange(0, len(data) + 2)))
            got = banc.iso_read(lib, name, at, n)
            pieces += 1
            read_bytes += len(got)
            check(got == data[at:at + n], what + " : %s : %d octets a %d : faux" % (name, n, at))
        check(banc.iso_read(lib, name, len(data), 10) == b"" and banc.iso_read(lib, name, len(data) + 5000, 10) == b"",
              what + " : %s : une lecture apres la fin donne des octets" % name)
    print("  %d fichiers lus en entier et %d morceaux au hasard, %d octets : tous les memes que ceux mis dans l'image"
          % (whole, pieces, read_bytes))
    # The same entries reached by other spellings of their paths.
    variants = 0
    for name, data in sorted(files.items()):
        if data is None:
            continue
        want = banc.iso_find(lib, name)
        for other in (name.upper(), name.lower(), name.replace("/", "\\"), "\\" + name, "/" + name + "/",
                      name.replace("/", "/./"), "\\\\" + name.replace("/", "\\\\")):
            variants += 1
            check(banc.iso_find(lib, other) == want, what + " : %r ne donne pas %r" % (other, name))
    root = banc.iso_find(lib, "")
    check(root is not None and root[2] & xiso.ATTR_DIRECTORY and banc.iso_find(lib, "\\") == root,
          what + " : la racine (\"\" et \"\\\\\") n'est pas un dossier")
    print("  %d autres ecritures des chemins (capitales, minuscules, '/' et '\\', separateurs en trop, \".\") : "
          "les memes entrees" % variants)
    absent = ["absent.txt", "media/absent.bin", "media/grand.bin/x", "media/sons/bi", "media/sons/bipp.wav",
              "a/b/c/d/e/f/g", "beaucoup/f300.dat", "media/../Lisez-moi.txt", "n" + "L" * 251 + ".txt",
              "vide/rien", "Lisez-moi.txt.", "Lisez-moi"]
    for name in absent:
        check(banc.iso_find(lib, name) is None, what + " : %r trouve alors qu'il n'existe pas" % name)
    print("  %d chemins qui n'existent pas (un fichier pris pour un dossier, \"..\", un nom trop long d'un signe...) : "
          "pas trouves" % len(absent))
    # 2 MiB into the guest's memory (the kernel's own: mem_system_alloc), from an odd offset.
    data = files["media/grand.bin"]
    va = lib.m_alloc(4 << 20)
    if check(va != 0, what + " : pas de memoire pour la lecture dans l'invite"):
        n = lib.m_iso_read_guest(b"media\\grand.bin", 12345, va, 2 << 20)
        out = ctypes.create_string_buffer(2 << 20)
        check(n == 2 << 20 and lib.m_get(va, out, 2 << 20) == 1 and out.raw == data[12345:12345 + (2 << 20)],
              what + " : lecture dans la memoire de l'invite (%d octets)" % n)
        print("  2 Mio lus dans la memoire de l'invite (a %08X, depuis l'octet 12345 de media/grand.bin) : les memes" % va)
    print("  l'hote a ete appele %d fois (%d lectures plus courtes que demande), %d octets lus"
          % (lib.m_iso_info(4), lib.m_iso_info(5), lib.m_iso_info(6) | (lib.m_iso_info(7) << 32)))


def expected_walk(files):
    """What lit_disque must say: folders, files, bytes, the sum of each line's CRC-32, the largest, the deepest."""
    folders = directories_of(files)
    total = dirs = count = 0
    biggest, deepest = None, None
    for folder in folders:
        if folder:
            dirs += 1
            total = (total + zlib.crc32(("D " + folder.replace("/", "\\") + "\n").encode("latin-1"))) & 0xFFFFFFFF
            depth = folder.count("/") + 1
            if deepest is None or depth > deepest[0]:
                deepest = (depth, folder.replace("/", "\\"))
    size_sum = 0
    for path, data in files.items():
        if data is None:
            continue
        count += 1
        size_sum += len(data)
        text = "%s %d %08X" % (path.replace("/", "\\"), len(data), zlib.crc32(data))
        total = (total + zlib.crc32(("F " + text + "\n").encode("latin-1"))) & 0xFFFFFFFF
        if biggest is None or len(data) > biggest[0]:
            biggest = (len(data), text)
    return {"summary": "LIT_DISQUE : %d DOSSIERS, %d FICHIERS, %d OCTETS, SOMME %08X" % (dirs, count, size_sum, total),
            "biggest": "LIT_DISQUE : PLUS GRAND " + biggest[1], "deepest": "LIT_DISQUE : PLUS PROFOND " + deepest[1],
            "errors": "LIT_DISQUE : ERREURS 0"}


def essai_noyau(lib, path, files, what):
    """The whole machine: lit_disque walks the disc through the kernel."""
    r = banc.run_iso(lib, path, frames=6000)
    said = [s.strip() for s in r["text"].splitlines() if s.strip()]
    want = expected_walk(files)
    print("  demarrage %s, fin %s (code %d) apres %d images de la machine, %.1f millions d'instructions en %.2f s ; "
          "%d appels du noyau" % (banc.BOOT_NAMES[r["boot"]] if r["boot"] < 6 else r["boot"], r["reason_name"],
                                   r["code"], r["frames"], r["instructions"] / 1e6, r["seconds"], r["calls"]))
    for line in said:
        print("  DbgPrint : " + line)
    check(r["boot"] == 0 and r["reason"] == banc.XBOX_END_RETURN and r["code"] == 2,
          what + " : fin %s code %d" % (r["reason_name"], r["code"]))
    for key in ("summary", "biggest", "deepest", "errors"):
        check(want[key] in said, what + " : il manque la ligne %r" % want[key])
    check("XBOX FIN 0" in said, what + " : pas de XBOX FIN 0")
    check(not r["missing"], what + " : fonctions du noyau manquantes appelees : %r" % r["missing"])
    print("  attendu (calcule ici d'apres les fichiers mis dans l'image) : " + want["summary"][len("LIT_DISQUE : "):])
    print("  les quatre lignes de lit_disque sont %s" % ("celles attendues" if all(want[k] in said for k in want)
                                                        else "DIFFERENTES"))


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except (AttributeError, ValueError):
        pass
    began = time.perf_counter()
    r = random.Random(SEED)
    OUT.mkdir(parents=True, exist_ok=True)
    files = the_files(r)
    files["default.xbe"] = xbe.program("lit_disque", ["lit_disque.c"])
    count = sum(1 for d in files.values() if d is not None)
    folders = len(directories_of(files)) - 1
    size = sum(len(d) for d in files.values() if d is not None)
    small = xiso.make(files, OUT / "disque.iso")
    whole = xiso.make(files, OUT / "disque-entier.iso", offset=WHOLE_DISC)
    print("Images faites ici : %d fichiers, %d dossiers, %d octets ; build/xiso/disque.iso (%d octets) et "
          "build/xiso/disque-entier.iso (%d octets, la partition a 0x%08X)"
          % (count, folders, size, small.stat().st_size, whole.stat().st_size, WHOLE_DISC))
    lib = banc.core("xiso")
    for path, offset, index in ((small, 0, 0), (whole, WHOLE_DISC, 3)):
        print("Le systeme de fichiers seul (src/xiso.c), %s :" % path.name)
        essai_systeme(lib, path, files, offset, index, r)
    for path in (small, whole):
        print("Toute la machine (le noyau : NtOpenFile, NtQueryDirectoryFile, NtReadFile), %s :" % path.name)
        essai_noyau(lib, path, files, path.name)
    print("%d verifications en %.1f s" % (checks[0], time.perf_counter() - began))
    print()
    if faults:
        print("CE QUI EST FAUX (%d) :" % len(faults))
        for f in faults[:40]:
            print("  - " + f)
        sys.exit(1)
    print("R\u00c9USSI")
    sys.exit(0)


if __name__ == "__main__":
    main()
