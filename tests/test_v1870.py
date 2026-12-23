"""V1.87.0 (the user's "pouvoir mettre à jour XenonOS via internet", 23 December 2026): XenonOS updated through
the Internet, the package signed.

- kernel/sign.c checks Ed25519 signatures (RFC 8032's first test vector, signatures made by scripts/maj.py,
  every one altered refused, S not below L refused) and its SHA-512 is hashlib's;
- kernel/update.c takes a package (scripts/maj.py) only when its list is signed by the key it holds and every
  file matches the list, and writes only NOYAU.ELF (the old one kept as NOYAU-ANCIEN.ELF) and files under XENONOS:
  installed whole on a simulated key; refused, with nothing written, when a file is damaged, the version is not
  newer, a path is a save or leaves XENONOS, the package is cut short;
- the services of version 22 (update_begin, update_part, update_check, update_install), checked for a program
  without rights; Système › Mise à jour starts MAJ.XOA, which only fetches.
"""
import ctypes
import hashlib
import os
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
import maj  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
USER = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
UPDATE = (ROOT / "kernel/update.c").read_text(encoding="utf-8")
APP = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
PROGRAM = (ROOT / "apps/maj/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
TEST_SECRET = bytes(range(32))
TEST_KEY = maj.public_key(TEST_SECRET)
NEWER, SAME, OLDER = 1, 2, 3
OK, BAD, SIGNATURE, NOT_NEWER, INCOMPLETE, DAMAGED, WRITE = range(7)


def version_now():
    return re.search(r'#define XO_VERSION "(V[0-9.]+)"', (ROOT / "include/version.h").read_text()).group(1)


def later(v, step=1):
    a, b, c = (int(x) for x in v[1:].split("."))
    return "V%d.%d.%d" % (a, b + step, c)


class ScriptTests(unittest.TestCase):
    def test_rfc_vector_and_checks(self):
        self.assertEqual(maj.public_key(maj.RFC_SECRET), maj.RFC_PUBLIC)
        self.assertEqual(maj.sign(maj.RFC_SECRET, b""), maj.RFC_SIGNATURE)
        self.assertTrue(maj.verify(maj.RFC_PUBLIC, b"", maj.RFC_SIGNATURE))
        self.assertFalse(maj.verify(maj.RFC_PUBLIC, b"x", maj.RFC_SIGNATURE))

    def test_what_a_package_may_hold(self):
        for path in ("NOYAU.ELF", "XENONOS/Programmes/PULSAR.XOA", "XENONOS/Emulateurs/Nouvelle/NEW.XOA"):
            self.assertTrue(maj.allowed(path), path)
        for path in ("xenon.elf", "XENONOS/Sauvegardes/WIFI.SAV", "XENONOS/../xenon.elf", "BadUpdatePayload/x",
                     "Content/x", "XENONOS/a\\b", "APP/PULSAR.XOA", "noyau.elf/x"):
            self.assertFalse(maj.allowed(path), path)

    def test_the_kernel_holds_the_projects_key(self):
        key = bytes(int(x, 16) for x in re.search(r"project_key\[32\] = \{([^}]*)\}", UPDATE).group(1).split(","))
        self.assertEqual(len(key), 32)
        secret = ROOT.parents[1] / "work" / "cle-mise-a-jour" / "XenonOS-MAJ.cle"
        if secret.is_file():                    # On the user's computer only: never in the repository.
            self.assertEqual(maj.public_key(secret.read_bytes()), key)
        self.assertFalse(any(p.suffix == ".cle" for p in ROOT.rglob("*.cle")))


@unittest.skipUnless(os.name == "nt", "the kernel's code is compiled for Windows x64")
class SignTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from native_video import load_renderer
        cls.lib = load_renderer()

    def check(self, signature, message, key):
        return self.lib.xo_sign_check(signature, message, len(message), key)

    def test_rfc_vector(self):
        self.assertEqual(self.check(maj.RFC_SIGNATURE, b"", maj.RFC_PUBLIC), 1)

    def test_signatures_of_the_script_and_every_change_refused(self):
        rng = __import__("random").Random(7)
        for n in (0, 1, 63, 64, 200, 4097):
            secret = bytes(rng.randrange(256) for _ in range(32))
            message = bytes(rng.randrange(256) for _ in range(n))
            key, signature = maj.public_key(secret), maj.sign(secret, message)
            self.assertEqual(self.check(signature, message, key), 1, n)
            for at in (0, 31, 32, 63):
                wrong = bytearray(signature)
                wrong[at] ^= 1
                self.assertEqual(self.check(bytes(wrong), message, key), 0, (n, at))
            if n:
                self.assertEqual(self.check(signature, message[:-1] + bytes([message[-1] ^ 0x80]), key), 0)
            other = maj.public_key(bytes(31) + b"\x01")
            self.assertEqual(self.check(signature, message, other), 0)
        # S + L: the same point, another writing: refused.
        s = int.from_bytes(maj.RFC_SIGNATURE[32:], "little") + maj.L
        self.assertEqual(self.check(maj.RFC_SIGNATURE[:32] + s.to_bytes(32, "little"), b"", maj.RFC_PUBLIC), 0)

    def test_sha512(self):
        state = (ctypes.c_uint8 * 256)()
        out = (ctypes.c_uint8 * 64)()
        for n in (0, 3, 111, 112, 127, 128, 129, 1000):
            data = bytes(i * 7 % 251 for i in range(n))
            self.lib.xo_sha512_start(state)
            self.lib.xo_sha512_add(state, data[:n // 2], n // 2)
            self.lib.xo_sha512_add(state, data[n // 2:], n - n // 2)
            self.lib.xo_sha512_finish(state, out)
            self.assertEqual(bytes(out), hashlib.sha512(data).digest(), n)


@unittest.skipUnless(os.name == "nt", "the kernel's code is compiled for Windows x64")
class UpdateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from native_video import load_renderer
        cls.lib = load_renderer()
        cls.lib.xo_update_test_key(TEST_KEY)
        cls.room = (ctypes.c_uint8 * (24 << 20))()             # The heap's place, on the PC.
        cls.lib.xo_update_test_memory(ctypes.addressof(cls.room), len(cls.room))

    def give(self, data, cut=None):
        data = data if cut is None else data[:cut]
        self.assertEqual(self.lib.xo_update_begin(len(data)), 1)
        for at in range(0, len(data), 65536):
            self.assertEqual(self.lib.xo_update_part(at, data[at:at + 65536], len(data[at:at + 65536])), 1)

    def check(self):
        version, total = ctypes.create_string_buffer(24), ctypes.c_uint32()
        seen = self.lib.xo_update_check(version, 24, ctypes.byref(total))
        return seen, version.value.decode(), total.value

    def test_the_list_checked_from_its_head(self):
        files = [("NOYAU.ELF", b"kernel" * 1000), ("XENONOS/Programmes/A.XOA", os.urandom(100000))]
        data = maj.build_package(files, later(version_now()), TEST_SECRET)
        head = data[:65536]
        self.give(head)
        self.assertEqual(self.check(), (NEWER, later(version_now()), len(data)))
        self.give(maj.build_package(files, version_now(), TEST_SECRET))
        self.assertEqual(self.check()[0], SAME)
        self.give(maj.build_package(files, "V1.0.0", TEST_SECRET))
        self.assertEqual(self.check()[0], OLDER)
        signed_by_other = maj.build_package(files, later(version_now()), bytes(32))
        self.give(signed_by_other)
        self.assertEqual(self.check()[0], 0)
        changed = bytearray(data)
        changed[20] ^= 1                         # In the list.
        self.give(bytes(changed))
        self.assertEqual(self.check()[0], 0)
        self.give(data[:100])                    # Its list not all there yet.
        self.assertEqual(self.check()[0], 0)

    def test_parts_in_order_only(self):
        self.assertEqual(self.lib.xo_update_begin(1000), 1)
        self.assertEqual(self.lib.xo_update_part(10, b"x" * 10, 10), 0)
        self.assertEqual(self.lib.xo_update_part(0, b"x" * 10, 10), 1)
        self.assertEqual(self.lib.xo_update_part(10, b"x" * 2000, 2000), 0)   # Past its end.
        self.assertEqual(self.lib.xo_update_begin(10), 0)                     # Too short to be one.
        self.assertEqual(self.lib.xo_update_begin(65 << 20), 0)               # Too long.
        self.lib.xo_update_forget()

    def refused_unsigned_paths(self, path):
        lines = "version %s\nfichier 1 %s %s\n" % (later(version_now()), hashlib.sha256(b"x").hexdigest(), path)
        listing = lines.encode()
        return maj.MAGIC + len(listing).to_bytes(4, "big") + listing + maj.sign(TEST_SECRET, listing) + b"x"

    def test_signed_but_forbidden_paths_refused(self):
        for path in ("xenon.elf", "XENONOS/Sauvegardes/WIFI.SAV", "XENONOS/../xenon.elf", "XENONOS/./a",
                     "Content/x", "APP/PULSAR.XOA", "XENONOS/", "XENONOS//a", "XENONOS/a:b"):
            self.give(self.refused_unsigned_paths(path))
            self.assertEqual(self.check()[0], 0, path)

    # ---- the install, on a simulated key ----
    def key(self, tree):
        from fat_image import FatImage
        from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK
        from usb_sim import OHCI, Simulator, UsbKey
        from native_video import BACKGROUND, Config, snapshot
        s, c = snapshot(1280, 720, 1280), Config()                # The console's text screen, its own.
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.usb = UsbKey(FatImage(tree, clusters=70000, partition_start=2048))   # A real key's: a partition.
        self.sim.devices[OHCI[1]].plug(1, self.usb)
        self.lib.xo_usb_start()
        self.lib.xo_usb_poll()
        problem = ctypes.c_uint32()
        self.lib.xo_disk_volume.restype = ctypes.c_void_p
        self.assertTrue(self.lib.xo_disk_volume(ctypes.byref(problem)))

    def tree(self):
        import test_v1310
        return test_v1310.check(self.usb.image.sectors)

    def install(self):
        files = ctypes.c_uint32()
        return self.lib.xo_update_install(0x5a00, ctypes.byref(files)), files.value

    def test_installed_whole(self):
        old = {"xenon.elf": b"loader", "NOYAU.ELF": b"old kernel" * 100, "XENONOS": {
            "Programmes": {"A.XOA": b"old A", "MINE.TXT": b"mine"}, "Sauvegardes": {"REGLAGES.SAV": bytes(512)}},
            "Games": {"x.nes": b"game"}}
        self.key(old)
        new_a, new_b, kernel = os.urandom(70000), os.urandom(3000), os.urandom(200000)
        files = [("XENONOS/Programmes/A.XOA", new_a), ("XENONOS/Emulateurs/Nouvelle/NEW.XOA", new_b),
                 ("NOYAU.ELF", kernel)]
        self.give(maj.build_package(files, later(version_now()), TEST_SECRET))
        self.assertEqual(self.install(), (OK, 3))
        got = self.tree()
        self.assertEqual(got["NOYAU.ELF"], kernel)
        self.assertEqual(got["NOYAU-ANCIEN.ELF"], old["NOYAU.ELF"])
        self.assertEqual(got["xenon.elf"], b"loader")                       # The loader, untouched.
        self.assertEqual(got["XENONOS"]["Programmes"]["A.XOA"], new_a)
        self.assertEqual(got["XENONOS"]["Programmes"]["MINE.TXT"], b"mine")  # Nothing deleted.
        self.assertEqual(got["XENONOS"]["Emulateurs"]["Nouvelle"]["NEW.XOA"], new_b)   # A new emulator, its folders made.
        self.assertEqual(got["XENONOS"]["Sauvegardes"]["REGLAGES.SAV"], bytes(512))
        self.assertEqual(got["Games"]["x.nes"], b"game")

    def test_old_layout_gets_xenonos(self):
        self.key({"xenon.elf": b"loader", "NOYAU.ELF": b"old", "APP": {"A.XOA": b"a"}, "REGLAGES.SAV": bytes(512)})
        self.give(maj.build_package([("XENONOS/Programmes/A.XOA", b"new a")], later(version_now()), TEST_SECRET))
        self.assertEqual(self.install(), (OK, 1))
        got = self.tree()
        self.assertEqual(got["XENONOS"]["Programmes"]["A.XOA"], b"new a")
        self.assertEqual(got["APP"]["A.XOA"], b"a")
        self.assertEqual(got["NOYAU.ELF"], b"old")                          # No kernel in it: the old one stays.

    def test_nothing_written_when_refused(self):
        start = {"xenon.elf": b"loader", "NOYAU.ELF": b"old kernel", "XENONOS": {"Programmes": {"A.XOA": b"a"}}}
        files = [("XENONOS/Programmes/A.XOA", b"new a" * 1000), ("NOYAU.ELF", b"new kernel")]
        good = maj.build_package(files, later(version_now()), TEST_SECRET)
        damaged = bytearray(good)
        damaged[-3] ^= 1                         # In the kernel's bytes, the last file.
        for data, code in ((bytes(damaged), DAMAGED), (maj.build_package(files, version_now(), TEST_SECRET), NOT_NEWER),
                           (good[:-1], INCOMPLETE)):
            with self.subTest(code=code):
                self.key(start)
                self.give(data)
                self.assertEqual(self.install()[0], code)
                self.assertEqual(self.tree(), start)
        self.key(start)
        self.give(good, cut=len(good) - 100)     # The program gave less than the list says.
        self.assertEqual(self.install()[0], INCOMPLETE)
        self.assertEqual(self.tree(), start)


class SourceTests(unittest.TestCase):
    def test_services_of_version_22(self):
        self.assertIn("#define XO_API_VERSION 23u", APP)
        for name in ("update_begin", "update_part", "update_check", "update_install"):
            self.assertIn("(*%s)(" % name, APP)
            self.assertIn("xo_user_%s" % name, APP)
            self.assertIn("api_%s" % name, MAIN)
            self.assertIn("remote_%s" % name, MAIN)
        self.assertIn("if (c > XO_UPDATE_PART_MOST) return 0;", USER)
        self.assertIn("if (!b || b > 64u) return 0;", USER)
        self.assertIn("xo_update_forget();                         /* V1.87.0", MAIN)

    def test_the_kernel_alone_writes_the_kernel(self):
        fat = (ROOT / "kernel/fat_write.c").read_text(encoding="utf-8")
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("if (kernel_open && is_the_kernel(path)) return 0;", fat)
        self.assertEqual(disk.count("xo_fatw_kernel_open(1);"), 1)
        self.assertEqual(disk.count("xo_fatw_kernel_open(0);"), 1)
        callers = [m.start() for m in re.finditer(r"xo_disk_key_new_kernel\(", MAIN + UPDATE)]
        self.assertEqual(len(re.findall(r"xo_disk_key_new_kernel\(", MAIN)), 0)
        self.assertEqual(len(re.findall(r"xo_disk_key_new_kernel\(", UPDATE)), 1)
        self.assertTrue(callers)

    def test_the_program_only_fetches(self):
        self.assertIn('"https://github.com/ulrikadam/XenonOS/releases/latest/download/XenonOS-MAJ.xou"', PROGRAM)
        self.assertNotIn("file_write", PROGRAM)
        self.assertIn("xo->update_install(&files)", PROGRAM)
        self.assertIn("Range: bytes=0-65535", PROGRAM)
        self.assertIn('{"MISE A JOUR PAR INTERNET", "Mise \\xe0 jour", XO_ICON_GLOBE, DO_UPDATE}', MENU)
        self.assertIn('xo_app_locate(key, "MAJ.XOA", &program, &where)', MAIN)

    def test_version(self):
        self.assertEqual(version_now(), "V1.88.0")


if __name__ == "__main__":
    unittest.main()
