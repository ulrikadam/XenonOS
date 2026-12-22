"""GC.XOA, le processeur : les symboles qu'un objet ELF 32 bits (poids fort d'abord, celui de la console) demande
sans les définir. Sert à vérifier que gekko.c n'appelle rien d'autre que le bus (pas de __udivdi3, __fixdfdi, memset...).
Usage : python essais/gekko/symboles.py objet.o"""
import struct
import sys


def undefined(path):
    data = open(path, "rb").read()
    if data[:4] != b"\x7fELF" or data[4] != 1:
        raise SystemExit("pas un ELF 32 bits : " + path)
    big = data[5] == 2
    e = ">" if big else "<"
    shoff = struct.unpack_from(e + "I", data, 32)[0]
    shentsize, shnum = struct.unpack_from(e + "HH", data, 46)
    names = []
    for i in range(shnum):
        _, kind, _, _, offset, size, link, _, _, entsize = struct.unpack_from(e + "IIIIIIIIII", data, shoff + i * shentsize)
        if kind != 2:                                   # SHT_SYMTAB
            continue
        str_offset = struct.unpack_from(e + "I", data, shoff + link * shentsize + 16)[0]
        for k in range(1, size // entsize):
            st_name, _, _, info, _, shndx = struct.unpack_from(e + "IIIBBH", data, offset + k * entsize)
            if shndx == 0 and st_name:
                end = data.index(b"\0", str_offset + st_name)
                names.append(data[str_offset + st_name:end].decode())
    return sorted(set(names))


if __name__ == "__main__":
    for name in undefined(sys.argv[1]):
        print(name)
