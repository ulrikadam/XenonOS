"""XBOX.XOA (GPL-2.0): the XBE maker of the trials (essais/xbe.py), and the build of the trial programs.

    xbe.EXPORTS                    {name: (ordinal, kind, words)}, read from src/xbox.h's XBOX_KERNEL_EXPORTS (378)
    xbe.generate_header()          writes essais/programmes/xboxkrnl.h and thunks.c from that list (generated files:
                                   never edited by hand)
    xbe.program(name, sources, *, title_id=0x58424F58, debug=False, stack=65536, defines=()) -> bytes
                                   the sources (with depart.c and thunks.c) compiled for the Pentium III by Zig, linked
                                   at 0x00011000 (essais/programmes/xbe.ld), turned into an XBE (retail keys, or debug
                                   ones); build/programmes/<name>.elf and <name>.xbe written
    xbe.make(sections, entry, *, base=0x10000, thunk=None, ordinals=None, tls=None, title_id=0x58424F58,
             kind="retail", stack=65536, libraries=None) -> bytes
                                   an XBE made of pieces: sections = [{"name", "va", "data", "vsize", "flags"}];
                                   thunk: the kernel thunk table's address (None: a section ".kthunk" added after the
                                   others, with `ordinals`, None for all 378); tls: {"start", "end", "index",
                                   "callbacks", "zero"} (addresses, the zero fill's size) or None; kind: "retail",
                                   "debug" or "beta" (the keys of src/xbox.h for the entry point and the thunk
                                   table's address); libraries: [(name, major, minor, build, qfe)]
    xbe.parse(data) -> dict        the headers decoded (to check a made XBE)

The layout (src/xbox.h; xboxdevwiki's "Xbe" page): the image header (0x184 bytes), the certificate (0x1D0: the
title ID, an empty title name, allowed media 0x00000003, regions 0x00000007, version 1, every key field zero), the
section headers (0x38 each; right after the certificate), the shared pages' reference counts (u16, one more than
the sections: section i has counters i and i + 1), the sections' names, the library versions (0x10 each), the TLS
directory, the debug path's strings; the whole headers at the base address, the sections' raw data on 4 KiB file
offsets. A section's digest is SHA-1 of its raw size (u32) then its raw bytes, as the public description says.
"""
import hashlib
import re
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
SRC = ROOT / "src"
HEADER = SRC / "xbox.h"
PROGRAMS = HERE / "programmes"
OUT = ROOT / "build" / "programmes"

MAGIC = b"XBEH"
KEYS = {"retail": (0xA8FC57AB, 0x5B6D40B6), "debug": (0x94859D4B, 0xEFB1F152), "beta": (0xE682F45B, 0x46437DCD)}
WRITABLE, PRELOAD, EXECUTABLE, INSERTED_FILE, HEAD_READ_ONLY, TAIL_READ_ONLY = 0x01, 0x02, 0x04, 0x08, 0x10, 0x20
TRIAL_TITLE_ID = 0x58424F58             # src/xbox.h, XBOX_TRIAL_TITLE_ID
IMAGE_HEADER_BYTES = 0x184
CERTIFICATE_BYTES = 0x1D0
SECTION_HEADER_BYTES = 0x38
LIBRARY_BYTES = 0x10
TLS_BYTES = 0x18
PAGE = 0x1000
TIME_DATE = 1797638400                  # 19 December 2026, 00:00 universal time (fixed: the same XBE each time)
TEXT_AT = 0x00011000                    # essais/programmes/xbe.ld: the headers must end before it
DEFAULT_LIBRARIES = [("XAPILIB", 1, 0, 5849, 1), ("XBOXKRNL", 1, 0, 5849, 1), ("LIBC", 1, 0, 5849, 1),
                     ("D3D8", 1, 0, 5849, 1), ("DSOUND", 1, 0, 5849, 1)]
COMPILE = ["cc", "-target", "x86-freestanding-none", "-mcpu=pentium3", "-O2", "-std=c11", "-ffreestanding",
           "-fno-builtin", "-fno-stack-protector", "-fno-pic", "-fno-pie", "-fomit-frame-pointer", "-Wall", "-Wextra",
           "-Werror", "-I", str(PROGRAMS), "-I", str(SRC)]
# DbgPrint's family: their fixed arguments, as the real functions take them (cdecl, the caller pops).
C_PROTOTYPES = {"DbgPrint": "const char *, ...", "RtlSnprintf": "char *, u32, const char *, ...",
                "RtlSprintf": "char *, const char *, ...", "RtlVsnprintf": "char *, u32, const char *, __builtin_va_list",
                "RtlVsprintf": "char *, const char *, __builtin_va_list"}


def _exports():
    found = {}
    for m in re.finditer(r"\bX\((\d+),\s*(\w+),\s*([SQFGCDU]),\s*(\d+)\)", HEADER.read_text(encoding="utf-8")):
        found[m.group(2)] = (int(m.group(1)), m.group(3), int(m.group(4)))
    ordinals = sorted(o for o, _, _ in found.values())
    if ordinals != list(range(1, len(ordinals) + 1)):
        raise ValueError("xbe : la liste des fonctions du noyau de src/xbox.h n'est pas suivie (1 a n)")
    return found


EXPORTS = _exports()


def _run(command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        sys.exit("xbe : " + " ".join(str(c) for c in command[:4]) + " ...\n" + r.stdout + r.stderr)
    return r


# ---------------------------------------------------------------- the generated header and thunk table

def _macro(name, ordinal, kind, words):
    slot = "xbox_kernel[%d]" % (ordinal - 1)
    if kind == "U":
        return None
    if kind == "D":
        return "#define %s (*(volatile u32 *)%s)" % (name, slot)
    if kind == "C":
        return "#define %s(...) (((u32 (*)(%s))%s)(__VA_ARGS__))" % (name, C_PROTOTYPES.get(name, "const char *, ..."), slot)
    result = "u64" if kind in "QG" else "u32"
    convention = "XBOX_STDCALL" if kind in "SQ" else "XBOX_FASTCALL"
    params = ", ".join("a%d" % (i + 1) for i in range(words))
    types = ", ".join(["u32"] * words) or "void"
    args = ", ".join("(u32)(a%d)" % (i + 1) for i in range(words))
    return "#define %s(%s) (((%s (%s *)(%s))%s)(%s))" % (name, params, result, convention, types, slot, args)


def generate_header():
    """essais/programmes/xboxkrnl.h and thunks.c, from src/xbox.h's list of the kernel's exports."""
    last = max(o for o, _, _ in EXPORTS.values())
    lines = ["/* XBOX.XOA (GPL-2.0): the Xbox kernel's exports for the trial programs, each callable by its name.",
             " * GENERATED by essais/xbe.py (generate_header) from src/xbox.h's XBOX_KERNEL_EXPORTS: never edit it by hand.",
             " * Every argument is a u32: a pointer is written (u32)&x, a 64-bit value passed by value is two words (low",
             " * first). S and Q: stdcall; F and G: fastcall (the first two words in ECX and EDX); Q and G give a u64;",
             " * C (DbgPrint and its family): cdecl, the format first; D: a variable, its first u32 (&Name is its",
             " * address); U: not callable (ends the machine), not here. Each call goes through the kernel thunk table",
             " * xbox_kernel (thunks.c), which the XBE's loader fills. */",
             "#ifndef XBOXKRNL_H", "#define XBOXKRNL_H", '#include "../../src/xbox.h"', "",
             "extern u32 xbox_kernel[%d];" % (last + 1),
             "#define XBOX_STDCALL __attribute__((stdcall))", "#define XBOX_FASTCALL __attribute__((fastcall))", ""]
    for name, (ordinal, kind, words) in sorted(EXPORTS.items(), key=lambda e: e[1][0]):
        macro = _macro(name, ordinal, kind, words)
        if macro:
            lines.append(macro)
    lines += ["", "#endif", ""]
    entries = ["0x%08Xu," % (0x80000000 | (i + 1)) for i in range(last)] + ["0u"]
    thunks = ["/* XBOX.XOA (GPL-2.0): the trial programs' kernel thunk table: 0x80000000 | each export's ordinal, then 0.",
              " * GENERATED by essais/xbe.py (generate_header) from src/xbox.h: never edit it by hand. */",
              '#include "xboxkrnl.h"', "",
              '__attribute__((section(".kthunk"), used)) u32 xbox_kernel[%d] = {' % (last + 1)]
    for i in range(0, len(entries), 8):
        thunks.append("    " + " ".join(entries[i:i + 8]))
    thunks += ["};", ""]
    PROGRAMS.mkdir(parents=True, exist_ok=True)
    (PROGRAMS / "xboxkrnl.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")
    (PROGRAMS / "thunks.c").write_text("\n".join(thunks), encoding="utf-8", newline="\n")
    return PROGRAMS / "xboxkrnl.h"


def _header_fresh():
    made = [PROGRAMS / "xboxkrnl.h", PROGRAMS / "thunks.c"]
    if not all(p.is_file() for p in made):
        return False
    oldest = min(p.stat().st_mtime for p in made)
    return oldest >= HEADER.stat().st_mtime and oldest >= Path(__file__).stat().st_mtime


# ---------------------------------------------------------------- the XBE

def _align(n, to):
    return (n + to - 1) // to * to


def _default_flags(name):
    if name.startswith(".text"):
        return PRELOAD | EXECUTABLE
    if name in (".rdata", ".rodata"):
        return PRELOAD
    return PRELOAD | EXECUTABLE | WRITABLE


def make(sections, entry, *, base=0x10000, thunk=None, ordinals=None, tls=None, title_id=TRIAL_TITLE_ID,
         kind="retail", stack=65536, libraries=None, debug_name="essai"):
    """An XBE (its bytes) of `sections`, starting at `entry`. See the module's text."""
    if kind not in KEYS:
        raise ValueError("xbe : sorte de cles inconnue : %r" % kind)
    sections = [dict(s) for s in sections]
    for s in sections:
        s["data"] = bytes(s.get("data") or b"")
        s["vsize"] = max(int(s.get("vsize") or 0), len(s["data"]))
        s["flags"] = s["flags"] if s.get("flags") is not None else _default_flags(s["name"])
    if thunk is None:
        chosen = list(range(1, max(o for o, _, _ in EXPORTS.values()) + 1)) if ordinals is None else list(ordinals)
        if any(not 1 <= o <= 0xFFFF for o in chosen):
            raise ValueError("xbe : numero de fonction du noyau hors limites")
        table = b"".join(struct.pack("<I", 0x80000000 | o) for o in chosen) + b"\0\0\0\0"
        end = max([base + PAGE] + [s["va"] + s["vsize"] for s in sections])
        thunk = _align(end, PAGE)
        sections.append({"name": ".kthunk", "va": thunk, "data": table, "vsize": len(table), "flags": PRELOAD | WRITABLE})
    libraries = DEFAULT_LIBRARIES if libraries is None else list(libraries)
    count = len(sections)
    # The headers: every piece's offset first (each 4-byte aligned).
    at = IMAGE_HEADER_BYTES
    cert_at = at
    at += CERTIFICATE_BYTES
    sections_at = at
    at += count * SECTION_HEADER_BYTES
    counters_at = at
    at = _align(at + (count + 1) * 2, 4)
    names_at = []
    for s in sections:
        names_at.append(at)
        at += len(s["name"].encode("ascii")) + 1
    at = _align(at, 4)
    libraries_at = at
    at += len(libraries) * LIBRARY_BYTES
    tls_at = None
    if tls is not None:
        tls_at = at
        at += TLS_BYTES
    path = ("D:\\XBOX\\%s.exe" % debug_name).encode("ascii")
    path_at = at
    at = _align(at + len(path) + 1, 2)
    wide_at = at
    wide = (debug_name + ".exe").encode("utf-16-le")
    at = _align(at + len(wide) + 2, 4)
    header_bytes = at
    first = min([s["va"] for s in sections] or [_align(base + header_bytes, PAGE)])
    if base + header_bytes > first:
        raise ValueError("xbe : les en-tetes (%d octets) passent sur la premiere section (%08X)" % (header_bytes, first))
    spans = sorted((s["va"], s["va"] + s["vsize"], s["name"]) for s in sections)
    for (a0, a1, n0), (b0, b1, n1) in zip(spans, spans[1:]):
        if b0 < a1:
            raise ValueError("xbe : les sections %s et %s se chevauchent" % (n0, n1))
    image_end = max([base + header_bytes] + [s["va"] + s["vsize"] for s in sections])
    image_bytes = _align(image_end - base, PAGE)
    for what, address in (("point d'entree", entry), ("table du noyau", thunk)):
        if not base <= address < base + image_bytes:
            raise ValueError("xbe : %s %08X hors de l'image" % (what, address))
    entry_key, thunk_key = KEYS[kind]
    head = bytearray(header_bytes)
    head[0:4] = MAGIC
    va = lambda offset: base + offset           # noqa: E731 (a guest address of the headers)
    find = {name: i for i, (name, *_rest) in enumerate(libraries)}
    kernel_library = va(libraries_at + find["XBOXKRNL"] * LIBRARY_BYTES) if "XBOXKRNL" in find else 0
    xapi_library = va(libraries_at + find["XAPILIB"] * LIBRARY_BYTES) if "XAPILIB" in find else 0
    struct.pack_into("<26I", head, 0x104,
                     base, header_bytes, image_bytes, IMAGE_HEADER_BYTES, TIME_DATE, va(cert_at), count,
                     va(sections_at), 0, entry ^ entry_key, va(tls_at) if tls_at is not None else 0, stack,
                     0x00100000, 0x00001000, base, image_bytes, 0, TIME_DATE,
                     va(path_at), va(path_at + path.rindex(b"\\") + 1), va(wide_at), thunk ^ thunk_key, 0,
                     len(libraries), va(libraries_at), kernel_library)
    struct.pack_into("<3I", head, 0x16C, xapi_library, 0, 0)
    # The certificate.
    struct.pack_into("<3I", head, cert_at, CERTIFICATE_BYTES, TIME_DATE, title_id)
    struct.pack_into("<5I", head, cert_at + 0x9C, 0x00000003, 0x00000007, 0, 0, 1)
    # The sections: raw data on 4 KiB file offsets after the headers.
    raw_at = _align(header_bytes, PAGE)
    body = []
    for i, s in enumerate(sections):
        data = s["data"]
        digest = hashlib.sha1(struct.pack("<I", len(data)) + data).digest()
        struct.pack_into("<9I", head, sections_at + i * SECTION_HEADER_BYTES, s["flags"], s["va"], s["vsize"], raw_at,
                         len(data), va(names_at[i]), 0, va(counters_at + 2 * i), va(counters_at + 2 * (i + 1)))
        head[sections_at + i * SECTION_HEADER_BYTES + 0x24:sections_at + i * SECTION_HEADER_BYTES + 0x38] = digest
        name = s["name"].encode("ascii")
        head[names_at[i]:names_at[i] + len(name)] = name
        body.append((raw_at, data))
        raw_at = _align(raw_at + len(data), PAGE)
    for i, (name, major, minor, build, qfe) in enumerate(libraries):
        raw = name.encode("ascii")[:8].ljust(8, b"\0")
        flags = (qfe & 0x1FFF) | (2 << 13) | (0x8000 if kind == "debug" else 0)
        head[libraries_at + i * LIBRARY_BYTES:libraries_at + i * LIBRARY_BYTES + 8] = raw
        struct.pack_into("<4H", head, libraries_at + i * LIBRARY_BYTES + 8, major, minor, build, flags)
    if tls_at is not None:
        struct.pack_into("<6I", head, tls_at, tls.get("start", 0), tls.get("end", 0), tls.get("index", 0),
                         tls.get("callbacks", 0), tls.get("zero", 0), 0)
    head[path_at:path_at + len(path)] = path
    head[wide_at:wide_at + len(wide)] = wide
    out = bytearray(head)
    for offset, data in body:
        out += b"\0" * (offset - len(out))
        out += data
    return bytes(out)


def _string(data, at, wide=False):
    if wide:
        end = at
        while end + 1 < len(data) and data[end:end + 2] != b"\0\0":
            end += 2
        return data[at:end].decode("utf-16-le", "replace")
    end = data.index(b"\0", at) if b"\0" in data[at:] else len(data)
    return data[at:end].decode("latin-1")


def parse(data):
    """The XBE's headers decoded: a dict (see the keys below). Raises ValueError for what is not an XBE."""
    if len(data) < IMAGE_HEADER_BYTES or data[0:4] != MAGIC:
        raise ValueError("xbe : pas d'en-tete XBEH")
    (base, header_bytes, image_bytes, image_header_bytes, time_date, cert, count, section_headers, init_flags,
     entry_coded, tls, stack, heap_reserve, heap_commit, pe_base, pe_image, pe_checksum, pe_time, debug_path,
     debug_file, debug_wide, thunk_coded, imports, library_count, libraries_at, kernel_library) = \
        struct.unpack_from("<26I", data, 0x104)
    xapi_library, logo, logo_bytes = struct.unpack_from("<3I", data, 0x16C)
    headers = data[:header_bytes]

    def at(address, need=1):
        offset = address - base
        if not 0 <= offset <= len(headers) - need:
            raise ValueError("xbe : adresse %08X hors des en-tetes" % address)
        return offset

    kind = None
    for name in ("retail", "debug", "beta"):
        e, t = entry_coded ^ KEYS[name][0], thunk_coded ^ KEYS[name][1]
        if base <= e < base + image_bytes and base <= t < base + image_bytes:
            kind = name
            break
    out = {"base": base, "header_bytes": header_bytes, "image_bytes": image_bytes,
           "image_header_bytes": image_header_bytes, "time_date": time_date, "init_flags": init_flags,
           "kind": kind, "entry": entry_coded ^ KEYS[kind][0] if kind else None,
           "thunk": thunk_coded ^ KEYS[kind][1] if kind else None, "stack": stack, "heap_reserve": heap_reserve,
           "heap_commit": heap_commit, "pe_base": pe_base, "pe_image": pe_image, "logo": logo,
           "logo_bytes": logo_bytes}
    c = at(cert, CERTIFICATE_BYTES)
    (cert_bytes, cert_time, title_id) = struct.unpack_from("<3I", headers, c)
    media, region, ratings, disc, version = struct.unpack_from("<5I", headers, c + 0x9C)
    out["certificate"] = {"bytes": cert_bytes, "time_date": cert_time, "title_id": title_id,
                          "title_name": _string(headers[c + 0x0C:c + 0x5C], 0, wide=True), "media": media,
                          "region": region, "ratings": ratings, "disc": disc, "version": version,
                          "keys_zero": not any(headers[c + 0xB0:c + 0x1D0])}
    out["title_id"] = title_id
    sections = []
    for i in range(count):
        h = at(section_headers + i * SECTION_HEADER_BYTES, SECTION_HEADER_BYTES)
        flags, va, vsize, raw, rsize, name_at, refs, head_refs, tail_refs = struct.unpack_from("<9I", headers, h)
        digest = headers[h + 0x24:h + 0x38]
        raw_data = data[raw:raw + rsize]
        sections.append({"name": _string(headers, at(name_at)), "flags": flags, "va": va, "vsize": vsize, "raw": raw,
                         "rsize": rsize, "data": raw_data, "refs": refs, "head_refs": head_refs,
                         "tail_refs": tail_refs, "digest": digest,
                         "digest_ok": hashlib.sha1(struct.pack("<I", rsize) + raw_data).digest() == digest
                         and len(raw_data) == rsize})
    out["sections"] = sections
    out["tls"] = None
    if tls:
        start, end, index, callbacks, zero, characteristics = struct.unpack_from("<6I", headers, at(tls, TLS_BYTES))
        out["tls"] = {"address": tls, "start": start, "end": end, "index": index, "callbacks": callbacks,
                      "zero": zero, "characteristics": characteristics}
    libraries = []
    for i in range(library_count):
        h = at(libraries_at + i * LIBRARY_BYTES, LIBRARY_BYTES)
        major, minor, build, flags = struct.unpack_from("<4H", headers, h + 8)
        libraries.append({"name": headers[h:h + 8].rstrip(b"\0").decode("latin-1"), "major": major, "minor": minor,
                          "build": build, "qfe": flags & 0x1FFF, "approved": (flags >> 13) & 3,
                          "debug": flags >> 15, "address": libraries_at + i * LIBRARY_BYTES})
    out["libraries"] = libraries
    out["kernel_library"] = kernel_library
    out["xapi_library"] = xapi_library
    out["debug_path"] = _string(headers, at(debug_path)) if debug_path else ""
    out["debug_file"] = _string(headers, at(debug_file)) if debug_file else ""
    out["debug_wide"] = _string(headers, at(debug_wide), wide=True) if debug_wide else ""
    out["ordinals"] = None
    if out["thunk"] is not None:                # the thunk table's entries, read from the section holding it
        for s in sections:
            if s["va"] <= out["thunk"] < s["va"] + s["rsize"]:
                offset, ordinals = out["thunk"] - s["va"], []
                while offset + 4 <= s["rsize"]:
                    value, = struct.unpack_from("<I", s["data"], offset)
                    if value == 0:
                        break
                    ordinals.append(value & 0x7FFFFFFF)
                    offset += 4
                out["ordinals"] = ordinals
    return out


# ---------------------------------------------------------------- the trial programs

def _elf(data):
    """An i386 ELF's sections {name: (type, flags, address, offset, size)} and its symbols {name: value}."""
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("xbe : pas un ELF 32 bits petit-boutiste")
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)
    headers = [struct.unpack_from("<10I", data, shoff + i * shentsize) for i in range(shnum)]
    names_at = headers[shstrndx][4]
    sections, symbols = {}, {}
    for h in headers:
        sections[_string(data, names_at + h[0])] = (h[1], h[2], h[3], h[4], h[5])
    for h in headers:
        if h[1] != 2:                           # SHT_SYMTAB
            continue
        strings_at = headers[h[6]][4]
        for i in range(h[5] // 16):
            name, value, _size, _info, _other, _shndx = struct.unpack_from("<IIIBBH", data, h[4] + i * 16)
            if name:
                symbols[_string(data, strings_at + name)] = value
    return sections, symbols


def program(name, sources, *, title_id=TRIAL_TITLE_ID, debug=False, stack=65536, defines=()):
    """A trial program built into an XBE (its bytes): see the module's text."""
    if not _header_fresh():
        generate_header()
    work = OUT / name
    work.mkdir(parents=True, exist_ok=True)
    files = [Path(s) if Path(s).is_absolute() else PROGRAMS / s for s in sources]
    files += [PROGRAMS / "depart.c", PROGRAMS / "thunks.c"]
    objects = []
    for source in files:
        obj = work / (source.stem + ".o")
        _run([ZIG, *COMPILE, *["-D" + d for d in defines], "-c", str(source), "-o", str(obj)])
        objects.append(str(obj))
    elf_path = OUT / (name + ".elf")
    _run([ZIG, "ld.lld", "-m", "elf_i386", "--build-id=none", "-T", str(PROGRAMS / "xbe.ld"), "-o", str(elf_path),
          *objects])
    elf = elf_path.read_bytes()
    found, symbols = _elf(elf)
    sections = []
    for section_name, (kind, flags, address, offset, size) in found.items():
        if not flags & 2 or not size:           # SHF_ALLOC
            continue
        if section_name not in (".text", ".rdata", ".kthunk", ".data", ".bss"):
            raise ValueError("xbe : %s : section inattendue %s" % (name, section_name))
        data = b"" if kind == 8 else elf[offset:offset + size]       # SHT_NOBITS: zeros only
        xbe_flags = PRELOAD | (WRITABLE if flags & 1 else 0) | (EXECUTABLE if flags & 4 else 0)
        sections.append({"name": section_name, "va": address, "data": data, "vsize": size, "flags": xbe_flags})
    sections.sort(key=lambda s: s["va"])
    if "_start" not in symbols or "xbox_kernel" not in symbols:
        raise ValueError("xbe : %s : _start ou xbox_kernel manque" % name)
    image = make(sections, symbols["_start"], thunk=symbols["xbox_kernel"], title_id=title_id,
                 kind="debug" if debug else "retail", stack=stack, debug_name=name)
    header_bytes, = struct.unpack_from("<I", image, 0x108)
    if 0x10000 + header_bytes > TEXT_AT:
        raise ValueError("xbe : %s : les en-tetes (%d octets) ne tiennent pas dans 4 Kio" % (name, header_bytes))
    (OUT / (name + ".xbe")).write_bytes(image)
    return image
