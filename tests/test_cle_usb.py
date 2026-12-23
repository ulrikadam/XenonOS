"""The USB key tool (scripts/cle_usb): built with a small made-up release, run on a folder standing for a key.

It must copy every file exactly, keep the user's .SAV files and start-up chain, keep a foreign xenon.elf
under a new name, never delete anything, and do nothing the second time.
"""
import ctypes
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "scripts" / "cle_usb"))
sys.path.insert(0, str(ROOT / "tests"))
import build                                    # noqa: E402
import construire                               # noqa: E402

FILES = {
    "xenon.elf": b"\x7fELF kernel " * 500,
    "xenon-loader.elf": b"\x7fELF loader " * 300,
    "xenon-crashtest.elf": b"crash",
    # V1.86.0 (the user's "Dossier XENONOS"): the release laid out in XENONOS.
    "XENONOS/Programmes/PULSAR.XOA": os.urandom(70000),
    "XENONOS/Emulateurs/XBOX Original/XBOX.XOA": os.urandom(3000),
    "XENONOS/Langues/EN.TXT": "Réglages\n".encode("utf-8"),
    "Video/DEMO.MP4": os.urandom(5000),
    "Audio/GAMME.MP3": os.urandom(400),
    "Pictures/MIRE.PNG": os.urandom(300),
    "XENONOS/Sauvegardes/REGLAGES.SAV": bytes(512),
    "XENONOS/Sauvegardes/WIFI.SAV": bytes(512),
    "XENONOS/Sauvegardes/CLES.SAV": bytes(512),
    "XENONOS/Sauvegardes/NAND.SAV": bytes(1 << 20),
    "GUIDE.txt": b"guide",
}


def zig():
    try:
        return build.find_zig()
    except RuntimeError:
        return None


@unittest.skipUnless(os.name == "nt" and zig(), "Windows and Zig needed")
class KeyToolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work = tempfile.TemporaryDirectory()
        base = Path(cls.work.name)
        cls.zip = base / "XenonOS-v9.9.9-USB.zip"
        with zipfile.ZipFile(cls.zip, "w") as archive:
            sums = []
            for name, data in FILES.items():
                archive.writestr(name, data)
                sums.append(f"{hashlib.sha256(data).hexdigest()}  {name}")
            archive.writestr("SHA256SUMS.txt", "\n".join(sums) + "\n")
        cls.exe = base / "outil.exe"
        cls.count, cls.checked, _ = construire.build(cls.zip, cls.exe, zig())

    @classmethod
    def tearDownClass(cls):
        cls.work.cleanup()

    def run_tool(self, key, *options):
        journal = Path(self.work.name) / "journal.txt"
        result = subprocess.run([str(self.exe), "--dossier", str(key), "--journal", str(journal), "--francais",
                                 *options], timeout=60)
        return result.returncode, journal.read_text(encoding="utf-8")

    def files(self, key):
        return {p.relative_to(key).as_posix(): p.read_bytes() for p in Path(key).rglob("*") if p.is_file()}

    def test_payload(self):
        self.assertEqual(self.count, 12)            # crash test kernel, guide and sums left out
        self.assertEqual(self.checked, len(FILES))
        tail = self.exe.read_bytes()[-16:]
        self.assertEqual(tail[8:], b"XOSCLEFN")
        start = struct.unpack("<Q", tail[:8])[0]
        self.assertEqual(self.exe.read_bytes()[start:start + 8], b"XOSCLE01")

    def test_empty_key(self):
        with tempfile.TemporaryDirectory() as key:
            code, journal = self.run_tool(key)
            self.assertEqual(code, 0, journal)
            got = self.files(key)
            self.assertEqual(got["xenon.elf"], FILES["xenon.elf"])
            for name in ("XENONOS/Programmes/PULSAR.XOA", "XENONOS/Emulateurs/XBOX Original/XBOX.XOA",
                         "XENONOS/Langues/EN.TXT", "Video/DEMO.MP4", "Audio/GAMME.MP3", "Pictures/MIRE.PNG",
                         "XENONOS/Sauvegardes/REGLAGES.SAV", "XENONOS/Sauvegardes/WIFI.SAV"):
                self.assertEqual(got[name], FILES[name], name)
            for name in ("XENONOS/Sauvegardes/CLES.SAV", "XENONOS/Sauvegardes/NAND.SAV", "NOYAU.ELF",
                         "xenon-crashtest.elf", "GUIDE.txt", "xenon-loader.elf"):
                self.assertNotIn(name, got)
            self.assertTrue((Path(key) / "XENONOS/BIOS").is_dir())          # Where the BIOS goes.
            self.assertFalse((Path(key) / "APP").exists())
            self.assertTrue((Path(key) / "Games/Emulator/Sony/PS1").is_dir())
            self.assertTrue((Path(key) / "Games/Emulator/Microsoft/XBOX Original").is_dir())
            self.assertIn("\u2718 Chaîne de démarrage : À AJOUTER", journal)
            self.assertIn("\u2718 BIOS de la PlayStation", journal)
            self.assertIn("\u2718 Vos jeux", journal)
            self.assertFalse(any(name.endswith(".xos-tmp") for name in got))

            code, journal = self.run_tool(key)          # the second time changes nothing
            self.assertEqual(code, 0, journal)
            self.assertIn("0 fichiers écrits", journal)
            self.assertEqual(self.files(key), got)

    def test_user_key_with_loader(self):
        with tempfile.TemporaryDirectory() as key:
            root = Path(key)
            mine = {
                "REGLAGES.SAV": b"my settings".ljust(512, b"\0"),
                "xenon.elf": b"someone else's xenon.elf",
                "BadUpdatePayload/xell-2f.bin": os.urandom(1024),
                "FreeMyXe.ini": b"[FreeMyXe]",
                "Content/0000000000000000/x": b"content",
                "DEMO.MP4": b"my own film",
                "Games/Emulator/Nintendo/Nes/a.nes": b"game",
                "APP/Emulator/PS1/scph1001.bin": b"bios",
            }
            for name, data in mine.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_bytes(data)
            code, journal = self.run_tool(key, "--facon", "2", "--sauvegarde-nand")
            self.assertEqual(code, 0, journal)
            got = self.files(key)
            self.assertEqual(got["xenon.elf"], FILES["xenon-loader.elf"])
            self.assertEqual(got["NOYAU.ELF"], FILES["xenon.elf"])
            self.assertEqual(got["xenon-ancien.elf"], mine["xenon.elf"])
            for name in ("BadUpdatePayload/xell-2f.bin", "FreeMyXe.ini", "Content/0000000000000000/x", "DEMO.MP4",
                         "Games/Emulator/Nintendo/Nes/a.nes"):
                self.assertEqual(got[name], mine[name], name)
            # V1.86.0: the old layout tidied into XENONOS: the settings and the BIOS moved, as they were.
            self.assertEqual(got["XENONOS/Sauvegardes/REGLAGES.SAV"], mine["REGLAGES.SAV"])
            self.assertEqual(got["XENONOS/BIOS/scph1001.bin"], mine["APP/Emulator/PS1/scph1001.bin"])
            self.assertNotIn("REGLAGES.SAV", got)
            self.assertFalse((root / "APP").exists())
            self.assertEqual(got["XENONOS/Sauvegardes/NAND.SAV"], FILES["XENONOS/Sauvegardes/NAND.SAV"])
            self.assertEqual(got["XENONOS/Sauvegardes/CLES.SAV"], FILES["XENONOS/Sauvegardes/CLES.SAV"])
            self.assertIn("Ancienne organisation rangée dans XENONOS : 3 éléments déplacés", journal)   # The save, APP\\Emulator, the BIOS.
            self.assertIn("\u2714 Chaîne de démarrage : trouvée", journal)
            self.assertIn("\u2714 BIOS de la PlayStation", journal)
            self.assertIn("\u2714 Jeux", journal)
            self.assertIn("gardé (vous l'avez déjà) : XENONOS\\Sauvegardes\\REGLAGES.SAV", journal)

            # Back to way 1: the loader is ours, so it is replaced without a spare copy.
            code, journal = self.run_tool(key, "--sans-exemples")
            self.assertEqual(code, 0, journal)
            got = self.files(key)
            self.assertEqual(got["xenon.elf"], FILES["xenon.elf"])
            self.assertNotIn("xenon-ancien2.elf", got)

    def test_update_older_version(self):
        with tempfile.TemporaryDirectory() as key:
            root = Path(key)
            old = {
                "xenon.elf": b"\x7fELF old kernel XenonOS V1.18.0 sur le disque",
                "APP/PULSAR.XOA": b"old player",
                "REGLAGES.SAV": b"my settings".ljust(512, b"\0"),
                "APP/LECTEUR.XOA": b"an old program, no longer used",
            }
            for name, data in old.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_bytes(data)
            code, journal = self.run_tool(key)
            self.assertEqual(code, 0, journal)
            got = self.files(key)
            self.assertIn("XenonOS est déjà sur cette clé", journal)
            self.assertIn("mis à jour : xenon.elf", journal)
            self.assertIn("mis à jour : XENONOS\\Programmes\\PULSAR.XOA", journal)
            self.assertEqual(got["xenon.elf"], FILES["xenon.elf"])
            self.assertEqual(got["XENONOS/Programmes/PULSAR.XOA"], FILES["XENONOS/Programmes/PULSAR.XOA"])
            self.assertEqual(got["XENONOS/Sauvegardes/REGLAGES.SAV"], old["REGLAGES.SAV"])
            self.assertEqual(got["XENONOS/Programmes/LECTEUR.XOA"], old["APP/LECTEUR.XOA"])   # nothing is deleted
            self.assertFalse((root / "APP").exists())
            self.assertNotIn("xenon-ancien.elf", got)                          # an old XenonOS is not kept aside

    def test_old_loader_beside_kernel(self):
        with tempfile.TemporaryDirectory() as key:
            root = Path(key)
            (root / "xenon.elf").write_bytes(b"\x7fELF an older loader")
            (root / "NOYAU.ELF").write_bytes(b"\x7fELF older kernel XenonOS V1.51.1")
            code, journal = self.run_tool(key, "--facon", "2")
            self.assertEqual(code, 0, journal)
            got = self.files(key)
            self.assertEqual(got["xenon.elf"], FILES["xenon-loader.elf"])
            self.assertEqual(got["NOYAU.ELF"], FILES["xenon.elf"])
            self.assertNotIn("xenon-ancien.elf", got)

    def test_damaged_tool(self):
        broken = Path(self.work.name) / "abime.exe"
        data = bytearray(self.exe.read_bytes())
        data[-40] ^= 0xFF                               # in the last file's SHA-256 (NAND.SAV, zeros)
        broken.write_bytes(bytes(data))
        with tempfile.TemporaryDirectory() as key:
            journal = Path(self.work.name) / "journal-abime.txt"
            code = subprocess.run([str(broken), "--dossier", key, "--journal", str(journal), "--francais",
                                   "--sauvegarde-nand"], timeout=60).returncode
            self.assertEqual(code, 1)
            self.assertIn("ÉCHEC", journal.read_text(encoding="utf-8"))


class Image:
    """A formatted image file as the kernel's hooks see it: its metadata sectors, zeros elsewhere."""

    def __init__(self, path):
        self.blocks = path.stat().st_size // 512
        with open(path, "rb") as f:
            mbr = f.read(512)
            start = struct.unpack_from("<I", mbr, 454)[0]
            f.seek(start * 512)
            boot = f.read(512)
            spc, reserved = boot[13], struct.unpack_from("<H", boot, 14)[0]
            fat = struct.unpack_from("<I", boot, 36)[0]
            end = start + reserved + 2 * fat + spc
            f.seek(0)
            raw = f.read(end * 512)
        self.sectors = {i: raw[i * 512:(i + 1) * 512] for i in range(end) if any(raw[i * 512:(i + 1) * 512])}
        self.reads = []

    def read(self, lba):
        self.reads.append(lba)
        return self.sectors.get(lba, bytes(512))


@unittest.skipUnless(os.name == "nt" and zig(), "Windows and Zig needed")
class FormatTests(unittest.TestCase):
    """The formatter (formateur.c) on image files: checked by hand, then mounted and written by the kernel."""

    @classmethod
    def setUpClass(cls):
        cls.work = tempfile.TemporaryDirectory()
        cls.exe = Path(cls.work.name) / "outil.exe"
        archive = Path(cls.work.name) / "XenonOS-v9.9.9-USB.zip"
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("xenon.elf", b"\x7fELF kernel")
            z.writestr("xenon-loader.elf", b"\x7fELF loader")
        construire.build(archive, cls.exe, zig())
        import test_v1310
        from native_video import FatEntry, SECTOR_HOOK, load_renderer
        cls.writer = test_v1310
        cls.lib = test_v1310.build()
        cls.reader, cls.FatEntry, cls.HOOK = load_renderer(), FatEntry, SECTOR_HOOK

    def mount_and_list(self, image):
        """kernel/fat.c, the reader the kernel starts with: mount, then the root's entries."""
        def read(lba, out):
            ctypes.memmove(out, image.read(lba), 512)
            return 0
        hook = self.HOOK(read)
        fs = ctypes.create_string_buffer(self.reader.xo_test_fat_bytes())
        code = self.reader.xo_fat_mount(fs, ctypes.cast(hook, ctypes.c_void_p))
        if code:
            return code, None
        entries = (self.FatEntry * 16)()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.reader.xo_fat_list(fs, 0, 0, entries, 16, ctypes.byref(count), ctypes.byref(more))
        return code, [e.name.decode("ascii") for e in entries[:count.value]]

    @classmethod
    def tearDownClass(cls):
        cls.work.cleanup()

    def format(self, mib):
        path = Path(self.work.name) / ("image-%d.img" % mib)
        journal = Path(self.work.name) / "format.txt"
        code = subprocess.run([str(self.exe), "--image", str(path), "--taille-mo", str(mib), "--journal",
                               str(journal), "--francais"], timeout=300).returncode
        return code, path, journal.read_text(encoding="utf-8")

    def test_refused_sizes(self):
        self.assertEqual(self.format(3)[0], 10)                  # too small
        self.assertEqual(self.format(3 << 20)[0], 11)            # 3 TiB: more than 2 TiB

    def test_layouts(self):
        for mib, cluster in ((64, 1), (300, 8), (8192, 8), (40960, 64)):
            with self.subTest(mib=mib):
                code, path, journal = self.format(mib)
                self.assertEqual(code, 0, journal)
                self.assertIn("Clé formatée en FAT32", journal)
                image = Image(path)
                mbr, sectors = image.sectors[0], image.sectors
                self.assertEqual(mbr[510:], b"\x55\xaa")
                self.assertEqual(mbr[446 + 4], 0x0C)
                start, length = struct.unpack_from("<II", mbr, 454)
                self.assertEqual(start, 2048)
                self.assertEqual(length % 2048, 0)
                self.assertLessEqual(start + length, image.blocks)
                self.assertEqual(sum(1 for e in range(4) if mbr[446 + 16 * e + 4]), 1)
                boot = sectors[start]
                self.assertEqual(sectors[start + 6], boot)                       # the backup
                self.assertEqual(boot[13], cluster)
                self.assertEqual(boot[71:82], b"XENONOS    ")
                v = self.writer.volume(sectors)
                self.assertEqual(v["data_lba"] % 2048, 0)                       # data on a MiB
                self.assertGreaterEqual(v["clusters"], 65525)
                info = sectors[start + 1]
                self.assertEqual(struct.unpack_from("<III", info, 484), (0x61417272, v["clusters"] - 1, 3))
                self.assertEqual(sectors[start + 7], info)
                self.assertEqual(sectors[v["data_lba"]][:12], b"XENONOS    \x08")   # the label entry
                self.assertEqual(self.writer.check(sectors), {})                 # an empty, sound volume
                self.assertEqual(self.mount_and_list(image), (0, []))            # the label is not a file

                # The kernel's own writer opens it, writes a file and a folder; the volume stays sound.
                key = self.writer.Key(image)
                self.assertEqual(self.writer.opened(self.lib, key), 0)
                payload = bytes(range(256)) * 300
                self.assertEqual(self.lib.xo_fatw_folder(b"APP", self.writer.STAMP), 0)
                self.assertEqual(self.writer.copy_file(self.lib, "APP/ESSAI.BIN", payload), 0)
                self.assertEqual(self.writer.check(key.view()), {"APP": {"ESSAI.BIN": payload}})
                image.sectors = key.view()
                self.assertEqual(self.mount_and_list(image), (0, ["APP"]))
                path.unlink()


if __name__ == "__main__":
    unittest.main()
