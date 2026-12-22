"""GC.XOA : banc prive du demarrage, tant que les appareils (src/mem.c, hw.c, vi.c) ne sont pas tous ecrits.

Never part of GC.XOA, never used by the other parts. core(mini=False) builds the real bench's doors (essais/banc.py,
its _build, unchanged) with src/boot.c, the real processor src/gekko.c (or, with mini, the small stand-in processor
of seul.c) and the stand-ins of seul.c for every device (the bus is MEM1 alone, nothing else runs). Everything else
the trials use is the real bench's: banc.py's helpers, ppc.py's assembler and builders, the default apploader.
essai_demarrage.py --seul [--mini] uses it; without --seul, the trial uses banc.core(), the whole machine."""
from pathlib import Path

import banc

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "src"


def core(mini=False):
    """The bench's doors over boot.c, gekko.c (unless `mini`) and the stand-ins: the typed library."""
    sources = [SRC / "boot.c", HERE / "seul.c"] + ([] if mini else [SRC / "gekko.c"])
    lib = banc._build(sources, "-O2", ("SEUL_MINI",) if mini else (), "demarrage_seul_mini" if mini else "demarrage_seul")
    lib.processor = "petit processeur bouche-trou" if mini else "vrai processeur (gekko.c)"
    return lib
