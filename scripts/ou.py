"""Where is that address? (V1.45.0)

The journal's lines "FIL PRINCIPAL : ETAIT EN 0012AB34 0012CD00 ..." and "FAUTE : ADRESSE 0012AB34 RETOUR ..."
give addresses of the kernel's code. This names the function each one is in, from the table of names of the
kernel that was running (the ELF built with it: the same version, the same hash).

    python scripts/ou.py 0012AB34 0012CD00
    python scripts/ou.py "FIL PRINCIPAL : ETAIT EN 0012AB34 0012CD00 00130000"
    python scripts/ou.py --elf build/xenon.elf --journal build/journal.txt

Reads files only. The first address of a line is the instruction that was running; the second is where it
would have gone back to (its caller, or a place in the same function); the others are the callers found in the
stack, from the nearest to the farthest.
"""
import argparse
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def functions(path):
    """The functions of a 32-bit big-endian ELF: (address, size, name), by address."""
    data = Path(path).read_bytes()
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 2:
        raise SystemExit("%s : pas un ELF 32 bits gros-boutiste" % path)
    shoff, = struct.unpack_from(">I", data, 32)
    shentsize, shnum = struct.unpack_from(">HH", data, 46)
    sections = [struct.unpack_from(">IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    found = []
    for name, kind, flags, address, offset, size, link, info, align, entsize in sections:
        if kind != 2 or not entsize: continue                       # SHT_SYMTAB
        strings = sections[link]
        for at in range(offset, offset + size, entsize):
            st_name, value, st_size, st_info, other, index = struct.unpack_from(">IIIBBH", data, at)
            if st_info & 15 != 2 or not index: continue             # STT_FUNC, defined
            end = data.index(b"\0", strings[4] + st_name)
            found.append((value, st_size, data[strings[4] + st_name:end].decode("ascii", "replace")))
    return sorted(set(found))


def where(table, address):
    best = None
    for start, size, name in table:
        if start > address: break
        best = (start, size, name)
    if not best: return "?"
    start, size, name = best
    if size and address >= start + size: return "? (après %s)" % name
    return "%s + 0x%x" % (name, address - start)


def explain(table, text):
    addresses = [int(word, 16) for word in re.findall(r"(?<![0-9A-Fa-f])[0-9A-Fa-f]{8}(?![0-9A-Fa-f])", text)]
    return ["  %08X  %s" % (address, where(table, address)) for address in addresses]


def main():
    parser = argparse.ArgumentParser(description="Nomme les fonctions du noyau où se trouvent des adresses du journal.")
    parser.add_argument("--elf", default=str(ROOT / "build/xenon.elf"))
    parser.add_argument("--journal", help="un journal : ses lignes FIL PRINCIPAL et FAUTE sont expliquées")
    parser.add_argument("addresses", nargs="*", help="des adresses (8 chiffres hexadécimaux) ou une ligne du journal")
    args = parser.parse_args()
    table = functions(args.elf)
    if not table: raise SystemExit("%s : pas de table des noms" % args.elf)
    if args.journal:
        for line in Path(args.journal).read_text(encoding="latin-1").splitlines():
            if "FIL PRINCIPAL : ETAIT EN" in line or "FIL PRINCIPAL : DANS UN PROGRAMME" in line or "FAUTE : ADRESSE" in line:
                print(line.strip())
                at = line.index("ETAIT EN") if "ETAIT EN" in line else line.index(" EN ") if " EN " in line else line.index("ADRESSE")
                for row in explain(table, re.sub(r"(DONNEE|DSISR|ETAT|PILE) [0-9A-Fa-f]{8}", "", line[at:])): print(row)
    for row in explain(table, " ".join(args.addresses)): print(row)
    if not args.journal and not args.addresses: parser.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
