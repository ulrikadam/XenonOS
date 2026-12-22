"""GC.XOA (GPL-2.0): the bench's doors tried alone, on a stand-in machine (essais/banc/bouche_trou.c).

Never part of GC.XOA. Builds essais/banc.py's doors with the stand-in instead of src/*.c (build/banc_seul.dll),
then tries the doors that do not depend on the other parts: memory in and out (bounded), registers, the
host's pad, the disc file, the picture and the sound helpers. Prints its results in French.
Usage: python essais/banc/essai_seul.py"""
import ctypes
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import banc  # noqa: E402

ok = True


def check(name, good, detail=""):
    global ok
    ok &= bool(good)
    print("%-44s %s" % (name, "bon" if good else "FAUX : " + detail))


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    lib = banc._build([HERE / "bouche_trou.c"], "-O2", (), "banc_seul")
    lib.m_start()
    check("m_machine_bytes", lib.m_machine_bytes() > 40000, str(lib.m_machine_bytes()))
    data = bytes(range(256)) * 4
    lib.m_load(0x1000, data, len(data))
    out = ctypes.create_string_buffer(len(data))
    lib.m_save(0x1000, out, len(data))
    check("m_load puis m_save", out.raw == data)
    lib.m_load(0x017FFFFE, b"\x01\x02\x03\x04", 4)     # two bytes past MEM1's end: dropped
    out = ctypes.create_string_buffer(4)
    lib.m_save(0x017FFFFE, out, 4)
    check("m_load / m_save bornes", out.raw == b"\x01\x02\x00\x00", out.raw.hex())
    mem1 = lib.m_mem1()
    check("m_mem1", mem1[0x1005] == 5)
    lib.m_put(0x2000, b"\xAA\xBB", 2)
    check("m_put puis m_read", lib.m_read(0x2000, 2) == 0xAABB, hex(lib.m_read(0x2000, 2)))
    lib.m_write(0x2004, 0x11223344, 4)
    got = ctypes.create_string_buffer(4)
    lib.m_get(0x2004, got, 4)
    check("m_write puis m_get", got.raw == b"\x11\x22\x33\x44", got.raw.hex())
    lib.m_set_gpr(35, 0x12345678)                       # 35 & 31 = 3
    check("m_set_gpr / m_gpr", lib.m_gpr(3) == 0x12345678)
    lib.m_set_fpr(2, 1, 0x3FF0000000000000)
    check("m_set_fpr / m_fpr", lib.m_fpr(2, 1) == 0x3FF0000000000000 and lib.m_fpr(2, 0) == 0)
    lib.m_set_spr(912 + 1024, 0x00040004)
    check("m_set_spr / m_spr", lib.m_spr(913 - 1) == 0x00040004)
    lib.m_set_cpu(4, 0x80001234)
    lib.m_set_cpu(9, 77)                                # refused: instructions
    check("m_set_cpu / m_cpu", lib.m_cpu(4) == 0x80001234 and lib.m_cpu(9) == 0)
    check("m_cpu hostcalls_on apres m_start", lib.m_cpu(18) == 1)
    lib.m_reset()
    check("m_reset garde les appels a l'hote", lib.m_cpu(18) == 1)
    lib.m_hostcalls(0)
    lib.m_config(1, 1, 2, 123)
    check("m_config les remet", lib.m_cpu(18) == 1)
    lib.m_pad(4, 1, 0x1100, 0x80C0FF10, 0x2010)         # port 4 & 3 = 0
    check("m_pad", True)
    seven = (ctypes.c_uint32 * 7)()
    check("m_picture", lib.m_picture(seven) == 1 and seven[4] == 640 and seven[5] == 480, list(seven))
    image = banc.picture(lib)
    check("picture : 640 x 480, barres", image is not None and image.size == (640, 480)
          and image.getpixel((40, 10)) == (191, 191, 191) and image.getpixel((600, 300)) == (0, 0, 0))
    rate, frames = banc.sound(lib, 2000)
    check("sound : 2000 trames", rate == 32000 and frames.shape == (2000, 2), str(frames.shape))
    banc.write_wav(banc.OUT / "banc_seul.wav", rate, frames)
    path = banc.disc_file(lib, b"\x00" * 4096, "banc_seul.iso")
    check("disc_file / m_disc", path.exists() and lib.m_boot_disc() == 0)
    check("m_disc(None)", lib.m_disc(None) == 0 and lib.m_boot_disc() == 1)
    check("gc_phys", banc.gc_phys(0x80003100) == 0x3100 and banc.gc_phys(0xCC002000) == 0x0C002000
          and banc.gc_phys(0x12345678) == 0x12345678)
    check("m_dol_check (refus d'un en-tete court)", lib.m_dol_check(b"\x00" * 16, 16) == 0)
    print("RÉUSSI" if ok else "ÉCHEC : des essais sont faux (voir FAUX plus haut)")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
