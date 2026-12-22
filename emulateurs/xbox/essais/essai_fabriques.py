"""XBOX.XOA (GPL-2.0): the trial of the makers (essais/essai_fabriques.py), which runs before any other part exists:
XISO images made then read back (nested directories, 500 random names of both cases, sizes from 0 to 3 MiB, a
partition further on), checked entry by entry (the tree's order, 4-byte alignment, no entry across a sector, 0xFF
between them, tables of whole sectors); XBEs made then decoded (the three kinds of keys, sections, TLS, libraries,
the kernel thunk table); the generated header (378 exports) compiled for the Pentium III; the trial programs
bonjour and vitesse built (their headers within 4 KiB).

python essais/essai_fabriques.py   (from emulateurs/xbox): prints its results in French, then TOUT EST BON or DES ESSAIS
SONT FAUX (exit code 0 or 1).
"""
import random
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import xbe   # noqa: E402
import xiso  # noqa: E402

OUT = xbe.OUT
OUT.mkdir(parents=True, exist_ok=True)
faults = []


def check(condition, text):
    if not condition:
        faults.append(text)
        print("  FAUX : " + text)
    return condition


# ---------------------------------------------------------------- XISO

def tables(path):
    """Every directory table of the image: {directory: bytes}, read by its own means (not xiso.listing)."""
    base = xiso.partition(path)
    data = Path(path).read_bytes()
    root_sector, root_size = struct.unpack_from("<II", data, base + 32 * 2048 + 20)
    found, pending = {}, [("", root_sector, root_size)]
    while pending:
        name, sector, size = pending.pop()
        table = data[base + sector * 2048:base + sector * 2048 + size]
        found[name] = table
        for entry in walk(table):
            if entry["attributes"] & 0x10:
                pending.append((name + "/" + entry["name"] if name else entry["name"], entry["sector"], entry["size"]))
    return found


def walk(table, at=0, depth=0):
    """The tree's entries in order (left, the entry, right), with their offsets and depths."""
    if at + 14 > len(table) or depth > 64:
        return []
    left, right, sector, size, attributes, length = struct.unpack_from("<HHIIBB", table, at)
    if left == 0xFFFF:
        return []
    entry = {"offset": at, "depth": depth, "sector": sector, "size": size, "attributes": attributes,
             "length": length, "name": table[at + 14:at + 14 + length].decode("latin-1")}
    return (walk(table, left * 4, depth + 1) if left else []) + [entry] + \
        (walk(table, right * 4, depth + 1) if right else [])


def find(path, name):
    """A name looked for as a reader that trusts the tree's order would (each step left or right), not a walk."""
    data = Path(path).read_bytes()
    base = xiso.partition(path)
    sector, size = struct.unpack_from("<II", data, base + 32 * 2048 + 20)
    parts = name.split("/")
    for i, part in enumerate(parts):
        table, at, want = data[base + sector * 2048:base + sector * 2048 + size], 0, xiso.key(part.encode("ascii"))
        while True:
            left, right, s, n, attributes, length = struct.unpack_from("<HHIIBB", table, at)
            here = xiso.key(table[at + 14:at + 14 + length])
            if here == want:
                sector, size = s, n
                break
            nxt = left if want < here else right
            if not nxt:
                return None
            at = nxt * 4
    return sector, size


def check_tables(path, files, label):
    """The layout rules of each table, and every file found by a search that follows the tree's order."""
    good = True
    for directory, table in tables(path).items():
        entries = walk(table)
        keys = [xiso.key(e["name"].encode("latin-1")) for e in entries]
        good &= check(len(table) % 2048 == 0 and len(table) >= 2048,
                      "%s : la table de %r ne fait pas des secteurs entiers" % (label, directory))
        good &= check(keys == sorted(keys) and len(set(keys)) == len(keys),
                      "%s : l'arbre de %r n'est pas dans l'ordre des noms" % (label, directory))
        used = bytearray(len(table))
        for e in entries:
            span = (14 + e["length"] + 3) & ~3
            good &= check(e["offset"] % 4 == 0, "%s : entree %r pas alignee sur 4" % (label, e["name"]))
            good &= check(e["offset"] // 2048 == (e["offset"] + span - 1) // 2048,
                          "%s : entree %r a cheval sur deux secteurs" % (label, e["name"]))
            used[e["offset"]:e["offset"] + 14 + e["length"]] = b"\1" * (14 + e["length"])
        good &= check(all(table[i] == 0xFF for i in range(len(table)) if not used[i]),
                      "%s : des octets hors des entrees de %r ne sont pas 0xFF" % (label, directory))
        if entries:
            height = max(e["depth"] for e in entries) + 1
            good &= check(height <= len(entries).bit_length(),
                          "%s : arbre de %r pas equilibre (hauteur %d pour %d entrees)" % (label, directory, height,
                                                                                         len(entries)))
            good &= check(walk(table)[0]["offset"] == 0 or any(e["offset"] == 0 for e in entries),
                          "%s : pas d'entree a l'offset 0 dans %r" % (label, directory))
    for name, data in files.items():
        if data is None or name.endswith("/"):
            continue
        name = name.replace("\\", "/")
        got = find(path, name)
        good &= check(got is not None and got[1] == len(data), "%s : %r introuvable en suivant l'arbre" % (label, name))
    return good


def check_listing(path, files, label):
    listing = xiso.listing(path)
    good = True
    directories = set()
    for name, data in files.items():
        name = name.replace("\\", "/")
        parts = [p for p in name.split("/") if p]
        for i in range(1, len(parts) if not (data is None or name.endswith("/")) else len(parts) + 1):
            directories.add("/".join(parts[:i]))
        if data is None or name.endswith("/"):
            continue
        entry = listing.get(name)
        good &= check(entry is not None, "%s : %r absent de la liste" % (label, name))
        if entry:
            good &= check(entry[1] == len(data) and entry[2] == xiso.ATTR_ARCHIVE,
                          "%s : %r : taille %d attributs %02X" % (label, name, entry[1], entry[2]))
            good &= check(xiso.read_file(path, name) == data, "%s : %r relu different" % (label, name))
            if data:
                good &= check(entry[0] > 32, "%s : %r au secteur %d" % (label, name, entry[0]))
    for d in directories:
        good &= check(d in listing and listing[d][2] == xiso.ATTR_DIRECTORY, "%s : dossier %r absent" % (label, d))
    good &= check(len(listing) == len(directories) + sum(1 for n, v in files.items() if v is not None and
                                                          not n.endswith("/")),
                  "%s : %d entrees dans la liste" % (label, len(listing)))
    return good, listing


def essai_xiso():
    rng = random.Random(20261219)
    print("XISO (XDVDFS) : fabrication puis relecture")
    nested = {"default.xbe": rng.randbytes(5000), "a/b/c/d/e/profond.bin": rng.randbytes(3000),
              "a/b/c/autre.txt": b"bonjour\n", "a/b/vide.bin": b"", "a/un.bin": rng.randbytes(2048),
              "a\\deux.bin": rng.randbytes(2049), "A2/trois.bin": rng.randbytes(1), "media/sons/x.wav": rng.randbytes(70000),
              "media/videos/": None, "z/": None}
    path = xiso.make(nested, OUT / "essai-imbrique.iso")
    good, listing = check_listing(path, nested, "imbrication")
    good &= check_tables(path, nested, "imbrication")
    good &= check(listing.get("media/videos", (0, 0, 0))[1] == 2048 and listing.get("z", (0, 0, 0))[1] == 2048,
                  "imbrication : dossier vide sans sa table d'un secteur")
    print("  dossiers imbriques (6 niveaux, 2 dossiers vides) : %d entrees relues : %s"
          % (len(listing), "bon" if good else "FAUX"))

    letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._"
    many, seen = {}, set()
    while len(many) < 500:
        name = "".join(rng.choice(letters) for _ in range(rng.randint(1, 40)))
        if name in (".", "..") or xiso.key(name.encode()) in seen:
            continue
        seen.add(xiso.key(name.encode()))
        many["beaucoup/" + name] = rng.randbytes(rng.choice([0, 1, rng.randint(0, 3000), rng.randint(0, 9000)]))
    sizes = {"tailles/zero": 0, "tailles/un": 1, "tailles/2047": 2047, "tailles/2048": 2048, "tailles/2049": 2049,
             "tailles/64k": 65536, "tailles/3m": 3 << 20}
    for name, size in sizes.items():
        many[name] = rng.randbytes(size)
    many["default.xbe"] = rng.randbytes(4096)
    path = xiso.make(many, OUT / "essai-500.iso")
    good, listing = check_listing(path, many, "500 noms")
    good &= check_tables(path, many, "500 noms")
    table = tables(path)["beaucoup"]
    print("  500 noms des deux casses (table de %d secteurs), tailles de 0 a 3 Mio : %s"
          % (len(table) // 2048, "bon" if good else "FAUX"))

    small = {"default.xbe": rng.randbytes(10000), "data/a.bin": rng.randbytes(5)}
    path = xiso.make(small, OUT / "essai-partition.iso", offset=0x02080000)
    good, listing = check_listing(path, small, "partition")
    good &= check(xiso.partition(path) == 0x02080000, "partition : trouvee a %r" % xiso.partition(path))
    data = Path(path).read_bytes()
    good &= check(not any(data[:0x02080000]), "partition : des octets avant la partition ne sont pas nuls")
    volume = data[0x02080000 + 32 * 2048:0x02080000 + 33 * 2048]
    good &= check(volume[:20] == xiso.MAGIC and volume[0x7EC:0x800] == xiso.MAGIC, "partition : descripteur sans marques")
    print("  partition a 0x02080000 (image d'un disque entier) : %s" % ("bon" if good else "FAUX"))

    refused = 0
    for bad in ({"x" * 256: b"1"}, {"Abc": b"1", "aBC": b"2"}, {"a": b"1", "a/b": b"2"}, {"\u00e9t\u00e9": b"1"}):
        try:
            xiso.make(bad, OUT / "essai-refus.iso")
        except ValueError:
            refused += 1
    check(refused == 4, "refus : %d sur 4" % refused)
    print("  refus (nom de 256 octets, deux casses, fichier et dossier du meme nom, hors ASCII) : %d sur 4" % refused)


# ---------------------------------------------------------------- XBE

def essai_xbe():
    print("XBE : fabrication puis decodage")
    rng = random.Random(5849)
    sections = [{"name": ".text", "va": 0x11000, "data": rng.randbytes(5000), "vsize": 0x2000,
                 "flags": xbe.PRELOAD | xbe.EXECUTABLE},
                {"name": ".rdata", "va": 0x13000, "data": rng.randbytes(300), "vsize": 300, "flags": xbe.PRELOAD},
                {"name": ".data", "va": 0x14000, "data": rng.randbytes(100), "vsize": 0x3000,
                 "flags": xbe.PRELOAD | xbe.WRITABLE},
                {"name": "DONNEES", "va": 0x17000, "data": b"", "vsize": 0x5000, "flags": xbe.WRITABLE}]
    tls = {"start": 0x14000, "end": 0x14010, "index": 0x14040, "callbacks": 0x14044, "zero": 0x20}
    libraries = [("XAPILIB", 1, 0, 5849, 1), ("XBOXKRNL", 1, 0, 5849, 3), ("D3D8", 1, 0, 5788, 12)]
    for kind in ("retail", "debug", "beta"):
        data = xbe.make(sections, 0x11010, ordinals=[1, 49, 8, 156], tls=tls, title_id=0x41420007, kind=kind,
                        stack=0x20000, libraries=libraries)
        p = xbe.parse(data)
        good = check(p["kind"] == kind, "%s : cles trouvees %r" % (kind, p["kind"]))
        good &= check(p["entry"] == 0x11010 and p["thunk"] == 0x1C000, "%s : entree %r, table %r"
                      % (kind, p["entry"], p["thunk"]))
        good &= check(p["ordinals"] == [1, 49, 8, 156], "%s : table du noyau %r" % (kind, p["ordinals"]))
        good &= check(p["base"] == 0x10000 and p["image_header_bytes"] == 0x184 and p["stack"] == 0x20000,
                      "%s : en-tete" % kind)
        good &= check(p["image_bytes"] == 0xD000, "%s : taille de l'image %X" % (kind, p["image_bytes"]))
        made = p["sections"]
        good &= check(len(made) == 5 and made[-1]["name"] == ".kthunk", "%s : %d sections" % (kind, len(made)))
        for given, back in zip(sections, made):
            good &= check(all(back[k] == given[k] for k in ("name", "va", "vsize", "flags", "data"))
                          and back["raw"] % 4096 == 0 and back["digest_ok"], "%s : section %s" % (kind, given["name"]))
        good &= check(all(made[i]["tail_refs"] == made[i + 1]["head_refs"] for i in range(len(made) - 1))
                      and made[0]["head_refs"] >= 0x10000, "%s : compteurs des pages partagees" % kind)
        cert = p["certificate"]
        good &= check(cert["bytes"] == 0x1D0 and cert["title_id"] == 0x41420007 and cert["media"] == 3
                      and cert["region"] == 7 and cert["version"] == 1 and cert["keys_zero"]
                      and cert["title_name"] == "", "%s : certificat %r" % (kind, cert))
        headers_at = struct.unpack_from("<I", data, 0x120)[0]
        good &= check(headers_at == 0x10000 + 0x184 + 0x1D0, "%s : en-tetes des sections a %X" % (kind, headers_at))
        good &= check({k: v for k, v in p["tls"].items() if k in tls} == tls, "%s : TLS %r" % (kind, p["tls"]))
        good &= check([(lb["name"], lb["major"], lb["minor"], lb["build"], lb["qfe"]) for lb in p["libraries"]]
                      == libraries and all(lb["approved"] == 2 for lb in p["libraries"])
                      and all(lb["debug"] == (kind == "debug") for lb in p["libraries"]),
                      "%s : bibliotheques %r" % (kind, p["libraries"]))
        good &= check(p["kernel_library"] == p["libraries"][1]["address"]
                      and p["xapi_library"] == p["libraries"][0]["address"], "%s : XBOXKRNL et XAPILIB" % kind)
        print("  cles %s : sections, TLS, bibliotheques, table du noyau : %s"
              % ({"retail": "de detail", "debug": "de developpement", "beta": "beta"}[kind], "bon" if good else "FAUX"))
    data = xbe.make(sections[:3], 0x11000, thunk=0x14000)
    p = xbe.parse(data)
    check(p["thunk"] == 0x14000 and len(p["sections"]) == 3 and len(p["libraries"]) == 5,
          "table donnee : %r" % (p["thunk"],))
    print("  table du noyau donnee dans une section, bibliotheques par defaut : %s"
          % ("bon" if p["thunk"] == 0x14000 else "FAUX"))
    refused = 0
    for args in ((sections[:1] + [{"name": "x", "va": 0x11800, "data": b"1"}], 0x11000),
                 (sections[:1], 0x90000), ([{"name": "x", "va": 0x10100, "data": b"1"}], 0x10100)):
        try:
            xbe.make(*args)
        except ValueError:
            refused += 1
    check(refused == 3, "refus XBE : %d sur 3" % refused)
    print("  refus (sections qui se chevauchent, entree hors de l'image, section sur les en-tetes) : %d sur 3" % refused)


# ---------------------------------------------------------------- the generated header, the trial programs

def essai_entete():
    print("En-tete du noyau genere (essais/programmes/xboxkrnl.h, thunks.c)")
    xbe.generate_header()
    header = (xbe.PROGRAMS / "xboxkrnl.h").read_text(encoding="utf-8")
    thunks = (xbe.PROGRAMS / "thunks.c").read_text(encoding="utf-8")
    kinds = {}
    for _, kind, _ in xbe.EXPORTS.values():
        kinds[kind] = kinds.get(kind, 0) + 1
    macros = header.count("xbox_kernel[") - 1
    values = [int(v, 16) for v in __import__("re").findall(r"0x([0-9A-F]{8})u", thunks)]
    good = check(len(xbe.EXPORTS) == 378, "%d fonctions lues dans xbox.h" % len(xbe.EXPORTS))
    good &= check(macros == 378 - kinds.get("U", 0), "%d macros pour %d fonctions appelables" % (macros, 378 - kinds["U"]))
    good &= check(values == [0x80000000 | i for i in range(1, 379)] and "0u\n};" in thunks, "table des appels")
    probe = OUT / "essai_entete.c"
    probe.write_text('#include "xboxkrnl.h"\n'
                     "u32 essai(void);\n"
                     "u32 essai(void) {\n"
                     "    u32 a = 0;\n    u64 t;\n    s64 interval = -1;\n    char text[64];\n"
                     '    DbgPrint("X %d\\n", 1);\n'
                     '    RtlSnprintf(text, sizeof(text), "%d", 2);\n'
                     '    RtlSprintf(text, "%d", 3);\n'
                     "    t = KeQueryPerformanceCounter();\n"
                     "    a += InterlockedIncrement(&a);\n"
                     "    t += ExInterlockedCompareExchange64(&t, &t, &t);\n"
                     "    KeDelayExecutionThread(0, 0, &interval);\n"
                     "    a += KeTickCount + (u32)&KeTickCount + XboxKrnlVersion;\n"
                     "    AvSetDisplayMode(XBOX_NV2A, 0, 0, XBOX_FMT_LIN_X8R8G8B8, 2560, 0);\n"
                     "    return a + (u32)t + (u32)text[0];\n}\n", encoding="utf-8")
    r = subprocess.run([xbe.ZIG, *xbe.COMPILE, "-c", str(probe), "-o", str(OUT / "essai_entete.o")],
                       capture_output=True, text=True)
    good &= check(r.returncode == 0, "l'en-tete ne se compile pas pour le Pentium III : " + r.stderr[:400])
    print("  %d fonctions (%s), %d macros, table de 378 appels, compile pour x86 (S, Q, F, G, C, D) : %s"
          % (len(xbe.EXPORTS), ", ".join("%s %d" % (k, kinds[k]) for k in sorted(kinds)), macros,
             "bon" if good else "FAUX"))


def essai_programmes():
    print("Programmes d'essai (Zig, Pentium III, lies a 0x00011000)")
    for name in ("bonjour", "vitesse"):
        data = xbe.program(name, [name + ".c"])
        p = xbe.parse(data)
        names = [s["name"] for s in p["sections"]]
        good = check(p["kind"] == "retail" and p["title_id"] == xbe.TRIAL_TITLE_ID, "%s : cles ou titre" % name)
        good &= check(p["header_bytes"] <= 0x1000 and p["sections"][0]["va"] == 0x11000,
                      "%s : en-tetes de %d octets" % (name, p["header_bytes"]))
        good &= check(p["entry"] == 0x11000, "%s : entree %08X" % (name, p["entry"]))
        good &= check(p["ordinals"] == list(range(1, 379)), "%s : table du noyau" % name)
        good &= check(names[:3] == [".text", ".rdata", ".kthunk"], "%s : sections %r" % (name, names))
        good &= check((xbe.OUT / (name + ".xbe")).read_bytes() == data and (xbe.OUT / (name + ".elf")).is_file(),
                      "%s : fichiers" % name)
        print("  %s : %d octets, en-tetes %d octets (4 Kio au plus), sections %s : %s"
              % (name, len(data), p["header_bytes"], " ".join(names), "bon" if good else "FAUX"))


if __name__ == "__main__":
    essai_xiso()
    essai_xbe()
    essai_entete()
    essai_programmes()
    print()
    print("DES ESSAIS SONT FAUX (%d)" % len(faults) if faults else "TOUT EST BON")
    sys.exit(1 if faults else 0)
