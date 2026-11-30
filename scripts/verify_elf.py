"""Strict validator for the XenonOS kernel (M3), not a general ELF parser."""
import argparse
import json
import struct
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verify(data):
    require(len(data) >= 52, "truncated ELF header")
    require(data[:7] == b"\x7fELF\x01\x02\x01", "expected ELF32 big-endian v1")
    h = struct.unpack_from(">HHIIIIIHHHHHH", data, 16)
    kind, machine, version, entry, phoff, shoff, flags, ehsize, phsize, phnum, shsize, shnum, shstr = h
    require((kind, machine, version) == (2, 20, 1), "expected ET_EXEC / EM_PPC")
    require(entry == 0x100000, "unexpected entry address")
    require(ehsize == 52 and phsize == 32 and phnum == 2, "unexpected program header layout")
    require(phoff >= 52 and phoff + phnum * phsize <= len(data), "program headers out of bounds")
    segments = []
    for i in range(phnum):
        typ, offset, vaddr, paddr, filesz, memsz, perms, align = struct.unpack_from(">8I", data, phoff + i * phsize)
        require(typ == 1, "only PT_LOAD allowed")
        require(filesz <= memsz and memsz > 0, "invalid segment sizes")
        require(offset + filesz <= len(data), "segment exceeds file")
        require(vaddr == paddr, "real-mode image must use identical VMA/LMA")
        require(0x100000 <= paddr < paddr + memsz <= 0x200000, "segment outside kernel RAM window")
        require(perms == (5 if i == 0 else 6), "expected RX then RW segments")
        require(align > 0 and align & (align - 1) == 0, "invalid segment alignment")
        require((offset - vaddr) % align == 0, "incongruent segment alignment")
        for prior in segments:
            require(paddr >= prior["address"] + prior["memory_size"], "overlapping or unordered segments")
        segments.append(dict(address=paddr, offset=offset, file_size=filesz, memory_size=memsz, flags=perms))
    require(segments[0]["address"] == entry and segments[0]["file_size"] >= 0x80, "missing bootstrap")
    boot = segments[0]["offset"]
    require(data[boot + 4:boot + 8] == b"_arg", "missing argv marker")
    require(data[boot + 8:boot + 0x60] == bytes(0x58), "argv area contains code/data")
    for delta in (0, 0x60):
        opcode = struct.unpack_from(">I", data, boot + delta)[0]
        require(opcode & 0xfc000003 == 0x48000000, "boot entry must be a relative branch")
        disp = opcode & 0x03fffffc
        if disp & 0x02000000:
            disp -= 0x04000000
        target = entry + delta + disp
        require(entry + 0x64 <= target < entry + segments[0]["file_size"], "branch leaves bootstrap code")
    require(shsize == 40 and shnum > 0 and shstr < shnum, "missing section table")
    require(shoff + shsize * shnum <= len(data), "section table out of bounds")
    sections = [struct.unpack_from(">10I", data, shoff + i * shsize) for i in range(shnum)]
    symbols = {}
    for sec in sections:
        _, typ, _, _, off, size, link, _, _, entsize = sec
        if typ not in (0, 8):
            require(off + size <= len(data), "section exceeds file")
        require(not (typ in (4, 9) and size), "unresolved relocations")
        if typ != 2:
            continue
        require(entsize == 16 and size % 16 == 0 and link < shnum, "invalid symbol table")
        strings = sections[link]
        require(strings[1] == 3 and strings[4] + strings[5] <= len(data), "invalid string table")
        pool = data[strings[4]:strings[4] + strings[5]]
        for pos in range(off, off + size, 16):
            name, value, _, info, _, index = struct.unpack_from(">IIIBBH", data, pos)
            require(name < len(pool), "symbol name out of bounds")
            end = pool.find(b"\0", name)
            require(end >= 0, "unterminated symbol name")
            label = pool[name:end].decode("ascii")
            require(not (index == 0 and info >> 4 in (1, 2) and label), "undefined symbol: " + label)
            if label:
                symbols[label] = value
    for key in ("_start", "_argv_reserved", "_secondary_start", "kernel_main", "__bss_start", "__bss_end", "__stack_bottom", "__stack_top", "__smp_stacks", "__smp_stacks_end", "xo_smp_gate", "xo_smp_entry", "xenonos_mailbox"):
        require(key in symbols, "missing symbol: " + key)
    require(symbols["_start"] == entry and symbols["_argv_reserved"] == entry + 8 and symbols["_secondary_start"] == entry + 0x60, "invalid boot symbols")
    require(entry + 0x64 <= symbols["kernel_main"] < entry + segments[0]["file_size"], "C entry outside executable bytes")
    rw = segments[1]
    require(rw["address"] <= symbols["__bss_start"] <= symbols["xenonos_mailbox"] < symbols["xenonos_mailbox"] + 60 <= symbols["__bss_end"] <= symbols["__stack_bottom"], "invalid BSS/mailbox bounds")
    require("xenonos_video_snapshot" in symbols, "missing video snapshot")
    snapshot = symbols["xenonos_video_snapshot"]
    require(rw["address"] <= snapshot and snapshot + 40 <= rw["address"] + rw["file_size"], "video snapshot must be file-backed data")
    require(snapshot + 40 <= symbols["__bss_start"], "BSS would erase video snapshot")
    require(symbols["__stack_top"] - symbols["__stack_bottom"] == 0x4000 and symbols["__stack_top"] % 16 == 0, "invalid stack")
    require(symbols["__stack_top"] <= rw["address"] + rw["memory_size"], "stack outside load segment")
    # Five 8 KiB stacks for threads 1 to 5, after BSS so thread 0 never clears them.
    require(symbols["__smp_stacks"] >= symbols["__stack_top"] and symbols["__smp_stacks"] % 16 == 0
            and symbols["__smp_stacks_end"] - symbols["__smp_stacks"] == 5 * 0x2000, "invalid secondary stacks")
    require(symbols["__smp_stacks_end"] <= rw["address"] + rw["memory_size"], "secondary stacks outside load segment")
    # The gate is read before BSS is cleared: it must be loaded data, zero in the file.
    require(not symbols["__bss_start"] <= symbols["xo_smp_gate"] < symbols["__smp_stacks_end"], "secondary gate is not loaded data")
    gate = symbols["xo_smp_gate"] - rw["address"]
    require(0 <= gate <= rw["file_size"] - 4 and data[rw["offset"] + gate:rw["offset"] + gate + 4] == bytes(4), "secondary gate not closed in the file")
    # Exception path: template, entry and crash stack must all be present,
    # and the stub's absolute branch must reach the entry it names.
    for key in ("xo_vector_stub", "xo_exception_entry", "xo_crash_main", "xo_crash_frame", "xo_crash_stack", "xo_mmio_read32le", "xo_mmio_write32le"):
        require(key in symbols, "missing symbol: " + key)
    text = segments[0]
    stub = symbols["xo_vector_stub"]
    require(text["address"] <= stub and stub + 12 <= text["address"] + text["file_size"], "vector stub outside code")
    words = struct.unpack_from(">3I", data, text["offset"] + stub - text["address"])
    require(words[0] == 0x7c7043a6 and words[1] == 0x38600000, "unexpected vector stub prologue")
    require(words[2] & 0xfc000003 == 0x48000002, "vector stub must end with an absolute branch")
    require(words[2] & 0x03fffffc == symbols["xo_exception_entry"], "vector stub branch target mismatch")
    for key, size in (("xo_crash_frame", 68), ("xo_crash_stack", 0x2000)):
        require(symbols["__bss_start"] <= symbols[key] and symbols[key] + size <= symbols["__bss_end"], key + " outside BSS")
    require(symbols["xo_crash_stack"] % 16 == 0 and symbols["xo_crash_frame"] % 8 == 0, "misaligned crash data")
    return dict(format="ELF32 big-endian PowerPC", entry=entry, segments=segments, symbols=symbols,
                hardware_tested=False, persistent_write_drivers=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("elf", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(verify(args.elf.read_bytes()), indent=2))
    except (ValueError, struct.error) as exc:
        parser.exit(1, f"ELF rejected: {exc}\n")
