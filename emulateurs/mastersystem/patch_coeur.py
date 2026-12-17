"""The few changes SMS.XOA makes to SMS Plus GX's own files (port/third_party/smsplus-gx), each marked
"XenonOS:" in the code. Run on the files as downloaded; a change already made is left as it is.

    python patch_coeur.py
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
CORE = HERE / "port" / "third_party" / "smsplus-gx" / "source"

CHANGES = [
    # sound.c: when the sound is set up again (a kept game taken up), the PSG's registers are meant to be put
    # aside, then given back; the copy went the wrong way and put a block of uninitialized memory in the PSG.
    ("sound/sound.c",
     "\t\tpsgbuf = malloc(sizeof(sn76489_t));\n\t\tif (!psgbuf) return 0;\n\t\tmemcpy (&psg_sn, psgbuf, sizeof(sn76489_t));",
     "\t\tpsgbuf = malloc(sizeof(sn76489_t));\n\t\tif (!psgbuf) return 0;\n"
     "\t\tmemcpy (psgbuf, &psg_sn, sizeof(sn76489_t));  /* XenonOS: put aside (the copy went the wrong way). */"),
    # loadrom.c: a game smaller than 16 KiB is made 16 KiB; the rest was left as malloc gave it. And a refused
    # malloc was not seen.
    ("loadrom.c",
     "\tcart.rom = malloc(cart.size);\t\n",
     "\tcart.rom = malloc(cart.size);\t\n"
     "\tif (!cart.rom) return 0;                     /* XenonOS: no memory, no game. */\n"
     "\tmemset(cart.rom, 0xff, cart.size);           /* XenonOS: what is past a small game reads as nothing. */\n"),
    # fmintf.c: the FM chip's registers kept for a kept game, reg[0x40], were written at whatever number the game
    # chose (up to 0xFF): past the table, over the memory beside it (one game of the key on the PC: a fault in the
    # sound's mixing). The chip has registers 0x00 to 0x38 only.
    ("sound/fmintf.c",
     "        fm_context.reg[ fm_context.latch ] = data;",
     "        if (fm_context.latch < sizeof(fm_context.reg))   /* XenonOS: only the registers that exist. */\n"
     "            fm_context.reg[ fm_context.latch ] = data;"),
]


def main():
    """Each change once: those already made are left; one whose text is not found (once) stops everything."""
    todo = []
    for name, old, new in CHANGES:
        text = (CORE / name).read_text(encoding="latin-1")
        if new in text:
            print("deja fait : %s" % name)
        elif text.count(old) != 1:
            print("introuvable (ou plusieurs fois) dans %s" % name)
            return 1
        else:
            todo.append((name, old, new))
    for name, old, new in todo:
        path = CORE / name
        text = path.read_text(encoding="latin-1")
        path.write_bytes(text.replace(old, new).encode("latin-1"))
        print("corrige : %s" % name)
    return 0


if __name__ == "__main__":
    sys.exit(main())
