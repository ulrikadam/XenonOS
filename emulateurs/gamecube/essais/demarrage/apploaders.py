"""GC.XOA : les apploaders et les programmes d'essai du demarrage (essai_demarrage.py), en assembleur PowerPC.

Each function gives a source for ppc.assemble (standard syntax: labels, hi/lo, .long, hostcall n), built at
0x81200000 for an apploader (then ppc.apploader) or at its own address for a program. Strings are given as .long
words (high byte first, padded with zeros) so that nothing depends on an assembler's escapes or alignment.
All written here."""
import struct

APPLOADER_AT = 0x81200000


def words(data):
    """Bytes as .long lines (padded with zeros to a whole word)."""
    data = bytes(data) + bytes(-len(data) % 4)
    values = struct.unpack(">%dI" % (len(data) // 4), data)
    return "".join("    .long " + ", ".join("0x%08X" % v for v in values[i:i + 8]) + "\n" for i in range(0, len(values), 8))


def apploader(table=(), entry=0x80003100, text=b"APPLOADER A NOUS\n", pointers=("init", "main", "close"),
              entry_body=None, init_body=None, main_body=None, close_body=None):
    """An apploader driven by a table of reads [(destination, length, disc offset)]: entry gives its three
    functions (`pointers`: three expressions), init says `text` through the report function, main gives the
    table's reads one at a time then 0, close gives `entry`. Each piece may be replaced (its label included)."""
    if entry_body is None:
        entry_body = "apploader_entry:\n"
        for slot, what in zip(("r3", "r4", "r5"), pointers):
            entry_body += "    lis r6, hi(%s)\n    ori r6, r6, lo(%s)\n    stw r6, 0(%s)\n" % (what, what, slot)
        entry_body += "    blr\n"
    if init_body is None:
        init_body = """
init:
    mflr r0
    stwu r1, -16(r1)
    stw r0, 20(r1)
    mtctr r3
    lis r3, hi(text)
    ori r3, r3, lo(text)
    bctrl
    lis r6, hi(state)
    ori r6, r6, lo(state)
    li r7, 0
    stw r7, 0(r6)
    lwz r0, 20(r1)
    addi r1, r1, 16
    mtlr r0
    blr
"""
    if main_body is None:
        main_body = """
main:
    lis r6, hi(state)
    ori r6, r6, lo(state)
    lwz r7, 0(r6)
    lwz r8, 4(r6)
    cmplw r7, r8
    bge done
    mulli r9, r7, 12
    add r9, r9, r6
    lwz r10, 8(r9)
    stw r10, 0(r3)
    lwz r10, 12(r9)
    stw r10, 0(r4)
    lwz r10, 16(r9)
    stw r10, 0(r5)
    addi r7, r7, 1
    stw r7, 0(r6)
    li r3, 1
    blr
done:
    li r3, 0
    blr
"""
    if close_body is None:
        close_body = "close:\n    lis r3, hi(0x%08X)\n    ori r3, r3, lo(0x%08X)\n    blr\n" % (entry, entry)
    data = "text:\n" + words(bytes(text) + b"\0") + "state:\n    .long 0, %d\n" % len(table)
    data += "".join("    .long 0x%08X, 0x%08X, 0x%08X\n" % (d & 0xFFFFFFFF, n & 0xFFFFFFFF, o & 0xFFFFFFFF)
                    for d, n, o in table)
    return entry_body + init_body + main_body + close_body + data


def close_writing(entry, values):
    """A close that first writes words of the low memory [(offset, value)], then gives `entry`."""
    body = "close:\n    lis r6, 0x8000\n"
    for offset, value in values:
        body += "    lis r7, hi(0x%08X)\n    ori r7, r7, lo(0x%08X)\n    stw r7, 0x%X(r6)\n" % (value, value, offset)
    return body + "    lis r3, hi(0x%08X)\n    ori r3, r3, lo(0x%08X)\n    blr\n" % (entry, entry)


MAIN_SPINS = """
main:
    li r6, 0
spin:
    addi r6, r6, 1
    b spin
"""

# A main that never ends by short steps: 40 000 000 turns of bdnz (under one call's budget of 50 000 000 cycles),
# then a read of 0 bytes asked, again and again.
MAIN_SLOW = """
main:
    lis r9, 0x0262
    ori r9, r9, 0x5A00
    mtctr r9
wait:
    bdnz wait
    lis r6, 0x8040
    stw r6, 0(r3)
    li r6, 0
    stw r6, 0(r4)
    stw r6, 0(r5)
    li r3, 1
    blr
"""

ENTRY_STAYS = """
apploader_entry:
    b apploader_entry
"""

ENTRY_GIVES_NOTHING = """
apploader_entry:
    blr
"""

MAIN_FAULTS = """
main:
    lis r6, 0x5000
fault:
    lwz r7, 0(r6)
    li r3, 0
    blr
"""

MAIN_ILLEGAL = """
main:
    li r6, 1
illegal:
    .long 0x00000000
    li r3, 0
    blr
"""

INIT_CALLS_HOST = """
init:
    hostcall 7
    blr
"""

# The program of the disc and of the .dol: writes known words at 0x80100000 (two constants, the first word of its
# data section at 0x80200000, r1, r2, r13 as it found them), calls the function at `function` (a second text
# section), then ends with hostcall 0.
PROGRAM = """
start:
    lis r3, 0x8010
    lis r4, 0x1234
    ori r4, r4, 0x5678
    stw r4, 0(r3)
    lis r4, 0x9ABC
    ori r4, r4, 0xDEF0
    stw r4, 4(r3)
    lis r5, 0x8020
    lwz r6, 0(r5)
    stw r6, 8(r3)
    stw r1, 12(r3)
    stw r2, 16(r3)
    stw r13, 20(r3)
    lis r12, hi(0x%08X)
    ori r12, r12, lo(0x%08X)
    mtctr r12
    bctrl
    hostcall 0
"""


def program(function_at):
    return PROGRAM % (function_at, function_at)


# A second text section: a function that writes 0x5EC70001 at 0x80100018 and returns.
FUNCTION = """
function:
    lis r7, 0x8010
    lis r8, 0x5EC7
    ori r8, r8, 0x0001
    stw r8, 0x18(r7)
    blr
"""


def called(plain, mixed, long):
    """For gc_boot_call alone, at 0x80004000: three reports (the three strings, given as bytes), then r3 + r4 + r5."""
    return """
start:
    mflr r0
    stwu r1, -32(r1)
    stw r0, 36(r1)
    stw r3, 8(r1)
    stw r4, 12(r1)
    stw r5, 16(r1)
    lis r12, 0x8130
    mtctr r12
    lis r3, hi(plain)
    ori r3, r3, lo(plain)
    bctrl
    lis r12, 0x8130
    mtctr r12
    lis r3, hi(mixed)
    ori r3, r3, lo(mixed)
    bctrl
    lis r12, 0x8130
    mtctr r12
    lis r3, hi(long)
    ori r3, r3, lo(long)
    bctrl
    lwz r3, 8(r1)
    lwz r4, 12(r1)
    lwz r5, 16(r1)
    add r3, r3, r4
    add r3, r3, r5
    lwz r0, 36(r1)
    addi r1, r1, 32
    mtlr r0
    blr
plain:
""" + words(plain + b"\0") + "mixed:\n" + words(mixed + b"\0") + "long:\n" + words(long + b"\0")


LOOPS = """
start:
    li r3, 0
again:
    addi r3, r3, 1
    b again
"""

STAYS = """
start:
    b start
"""

FAULTS = """
start:
    lis r6, 0x5000
fault:
    lwz r7, 0(r6)
    blr
"""

CALLS_HOST = """
start:
    hostcall 5
    blr
"""
