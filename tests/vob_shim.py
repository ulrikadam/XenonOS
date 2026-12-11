"""V1.40.0: what a harness built from kernel/main.c's own text needs since the document may be a DVD's film: the
header (struct xo_vob, in the document's record) and kernel/vob.c's names and packs as they stand; what reads a
volume (gathering a film, its main one, reading it) is left out for "nothing here": no DVD is played in those
harnesses (tests/test_v1400.py plays them). Put it where the record goes, after the harness's includes."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
_SOURCE = (ROOT / "kernel/vob.c").read_text(encoding="utf-8").replace('#include "vob.h"', "/* kernel/vob.c */")


def _without(text, start):
    at = text.index(start)
    end = text.index("\n}\n", at) + 3
    return text[:at] + text[end:]


_KEPT = _SOURCE
for _head in ("u32 xo_vob_gather(", "u32 xo_vob_main(", "u32 xo_vob_read("):
    _KEPT = _without(_KEPT, _head)
_KEPT = re.sub(r"static struct xo_fat_entry vob_seen\[VOB_LIST\];\n", "", _KEPT)

TEXT = ('#include "vob.h"\n' + _KEPT + """
u32 xo_vob_gather(struct xo_fat *fs, u32 within, u32 set, u32 part, struct xo_vob *out) {
    (void)fs; (void)within; (void)set; (void)part;
    if (out) out->parts = out->low = out->high = 0;
    return 0;
}
u32 xo_vob_main(struct xo_fat *fs, u32 within) { (void)fs; (void)within; return 0; }
u32 xo_vob_read(struct xo_fat *fs, const struct xo_vob *v, u32 low, u32 high, u8 *out, u32 bytes, u32 *done) {
    (void)fs; (void)v; (void)low; (void)high; (void)out; (void)bytes;
    if (done) *done = 0;
    return 1;
}
""")
