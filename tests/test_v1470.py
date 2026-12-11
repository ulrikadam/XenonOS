"""V1.47.0 (the user's "Oui, lot 5", 10 December 2026): the hard disk and the key.

1. The key (kernel/fat_write.c): a chain's clusters are given back by sectors of the table, not one by one.
   A deleted file of a gibibyte made nine sector commands for each of its clusters: minutes with the screen
   still. Here: the commands counted, the volume checked whole after each cut of the power.
2. The hard disk (kernel/fatx_write.c): a deleted entry's place is taken again inside XENONOS (never in the
   partition's own folder). A folder took 256 creations in its whole life, whatever was deleted since.
3. Switching off from the menu waits for the hard disk's 30 seconds since its last write (kernel/main.c: its
   text only; kernel/disk.c counts the write commands).

The key and the disk are the tests' own (tests/test_v1310.py, tests/test_fatx_write.py), read back by checkers
written apart from the kernel's code. Nothing here was observed on a console.
"""
import ctypes
import os
import unittest
from pathlib import Path

import test_fatx_write as hard
import test_v1310 as key

ROOT = Path(__file__).resolve().parents[1]
NL = chr(10)
OK = 0
COMMANDS = ["0x24", "0x24", "0x34", "0x34", "0xec"]      # Every command kernel/hdd.c gives the hard disk.
BIG = bytes((i * 11 + i // 700) & 255 for i in range(600 * 512 + 100))      # 601 clusters of 512 bytes.
TREE = {"Lisez-moi.txt": b"Bonjour." + bytes(40), "Audio": {"Petit.bin": bytes(range(200))},
        "Video": {"Gros.bin": BIG, "Autre.bin": bytes(range(256)) * 9}}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class KeyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = key.build()

    def opened(self, tree=TREE, **wishes):
        image = key.make_image(tree=tree, fresh=True)
        stick = key.Key(image, **wishes)
        self.assertEqual(key.opened(self.lib, stick), OK)
        return image, stick

    def free(self, sectors):
        v = key.volume(sectors)
        return sum(1 for entry in key.tables(sectors, v)[0][2:] if entry & 0x0fffffff == 0)

    def test_a_big_file_is_given_back_by_sectors_of_the_table(self):
        image, stick = self.opened()
        before = self.free(image.sectors)
        self.assertEqual(self.lib.xo_fatw_delete(b"Video/Gros.bin"), OK)
        # 601 clusters, 128 at a time: five batches, each over two sectors of each of the two tables at most,
        # then the entry and the count of free clusters. One by one it was more than two thousand four hundred
        # write commands.
        self.assertLessEqual(stick.commands, 24, stick.commands)
        tree = key.check(stick.view(), image.sectors)
        self.assertEqual(tree, key.without(TREE, "Video/Gros.bin"))
        self.assertEqual(self.free(stick.view()), before + 601)
        self.assertEqual(key.outside(stick), [])                    # Nothing written but the table and the entry.

    def test_the_power_cut_at_every_write_leaves_a_whole_volume(self):
        ended = False
        for cut in range(0, 40):
            image, stick = self.opened(cut_at=cut)
            code = self.lib.xo_fatw_delete(b"Video/Gros.bin")
            try:
                tree = key.check(stick.sectors, image.sectors, cut=True)
            except key.Broken as e:
                self.fail("cut after %d writes: %s" % (cut, e))
            # The file is whole, or gone: never an entry over clusters given back.
            self.assertIn(tree, (TREE, key.without(TREE, "Video/Gros.bin")), cut)
            self.assertEqual(key.at(tree, "Video/Autre.bin"), TREE["Video"]["Autre.bin"])
            if code == OK:
                ended = True
                break
        self.assertTrue(ended)

    def test_a_file_in_pieces_all_over_the_key(self):
        """Holes made first, then a file that fills them and goes on after: its chain jumps about the table."""
        small = {"P%02d.bin" % i: bytes([i]) * 700 for i in range(40)}       # Two clusters each.
        image, stick = self.opened(tree={"Lot": small, "Garde.bin": bytes(range(250)) * 8})
        for i in range(0, 40, 2):
            self.assertEqual(self.lib.xo_fatw_delete(b"Lot/P%02d.bin" % i), OK)
        payload = BIG[:150 * 512 + 7]
        self.assertEqual(key.copy_file(self.lib, "Lot/Partout.bin", payload), OK)
        tree = key.check(stick.view(), image.sectors)
        self.assertEqual(key.at(tree, "Lot/Partout.bin"), payload)
        free_before = self.free(stick.view())
        self.assertEqual(self.lib.xo_fatw_delete(b"Lot/Partout.bin"), OK)
        tree = key.check(stick.view(), image.sectors)
        self.assertNotIn("Partout.bin", tree["Lot"])
        self.assertEqual(self.free(stick.view()), free_before + 151)
        for i in range(1, 40, 2):                                   # Its neighbours in the table: as they were.
            self.assertEqual(tree["Lot"]["P%02d.bin" % i], small["P%02d.bin" % i])
        self.assertEqual(tree["Garde.bin"], bytes(range(250)) * 8)

    def test_a_copy_given_up_gives_everything_back(self):
        image, stick = self.opened()
        before = self.free(image.sectors)
        self.assertEqual(self.lib.xo_fatw_begin(b"Audio/Abandon.bin", key.STAMP), OK)
        for at in range(0, 300 * 512, 1024):
            piece = ctypes.create_string_buffer(BIG[at:at + 1024], 1024)
            self.assertEqual(self.lib.xo_fatw_append(piece, 1024), OK)
        self.assertEqual(self.lib.xo_fatw_abandon(), OK)
        self.assertEqual(key.check(stick.view(), image.sectors), TREE)
        self.assertEqual(self.free(stick.view()), before)

    def test_a_key_that_keeps_nothing_is_told(self):
        image, stick = self.opened(lose=True)
        self.assertNotEqual(self.lib.xo_fatw_delete(b"Video/Gros.bin"), OK)    # Read back: not as written.
        self.assertEqual(key.check(stick.sectors, image.sectors), TREE)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HardTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = hard.build()

    def disk(self, image=None, **wishes):
        image = image or hard.FatxImage(hard.TREE)
        disk = hard.Disk(self.lib, image, **wishes)
        self.assertEqual(disk.code, OK)
        return image, disk

    def home(self, image):
        return hard.Reader(image).find("XENONOS")[3]

    def names(self, image, path="XENONOS"):
        reader = hard.Reader(image)
        code, entries = reader.listing(reader.find(path)[3])
        self.assertEqual(code, OK)
        return [e[0] for e in entries]

    def test_a_deleted_place_is_taken_again_inside_xenonos(self):
        image, disk = self.disk()
        self.assertIsNone(hard.created(disk, "XENONOS"))
        for name, data in (("A.bin", b"a" * 100), ("B.bin", b"b" * 40000), ("C.bin", b"c" * 300)):
            self.assertIsNone(hard.created(disk, "XENONOS/" + name, data))
        home = self.home(image)
        place_b, place_c = image.find(home, "B.bin"), image.find(home, "C.bin")
        self.assertEqual(disk.delete("XENONOS/B.bin"), OK)
        self.assertEqual(hard.entry_raw(image, place_b)[0], 0xe5)
        self.assertIsNone(hard.created(disk, "XENONOS/D.bin", b"d" * 20000))      # Everything about it checked.
        self.assertEqual(image.find(home, "D.bin"), place_b)        # Where B was,
        self.assertEqual(image.find(home, "C.bin"), place_c)        # C where it was,
        self.assertEqual(self.names(image), ["A.bin", "D.bin", "C.bin"])
        self.assertIsNone(hard.created(disk, "XENONOS/E.bin", b"e"))               # and the next one at the end.
        self.assertEqual(image.find(home, "E.bin")[1], place_c[1] + 64)
        self.assertIsNone(hard.others_intact(image))

    def test_never_in_the_partition_s_own_folder(self):
        self.assertIsNone(hard.scenario_deleted_place_kept(self.lib))

    def test_a_folder_takes_more_than_256_creations_in_its_life(self):
        image, disk = self.disk()
        self.assertEqual(disk.folder("XENONOS"), OK)
        self.assertEqual(disk.folder("XENONOS/Jeu"), OK)
        for turn in range(300):                                     # It was "folder full" from the 257th.
            name = "XENONOS/Jeu/Etat%03d.sav" % turn
            self.assertEqual(disk.file(name, bytes([turn & 255]) * 50), OK, turn)
            if turn >= 3: self.assertEqual(disk.delete("XENONOS/Jeu/Etat%03d.sav" % (turn - 3)), OK, turn)
        self.assertEqual(self.names(image, "XENONOS/Jeu"), ["Etat%03d.sav" % t for t in (297, 298, 299)])
        reader = hard.Reader(image)
        for turn in (297, 298, 299):
            entry = reader.find("XENONOS/Jeu/Etat%03d.sav" % turn)
            self.assertEqual(reader.content(entry), (OK, bytes([turn & 255]) * 50))
        self.assertIsNone(hard.others_intact(image))

    def test_a_full_folder_with_a_deleted_place_takes_one_more(self):
        image, disk = self.disk()
        self.assertEqual(disk.folder("XENONOS"), OK)
        self.assertEqual(disk.folder("XENONOS/Plein"), OK)
        for i in range(256):                                        # 256 places of 64 bytes in a cluster.
            self.assertEqual(disk.file("XENONOS/Plein/F%03d" % i, b""), OK, i)
        self.assertEqual(disk.file("XENONOS/Plein/Trop", b""), hard.FOLDER_FULL)
        self.assertEqual(disk.delete("XENONOS/Plein/F100"), OK)
        self.assertEqual(disk.file("XENONOS/Plein/Trop", b"x" * 10), OK)
        names = self.names(image, "XENONOS/Plein")
        self.assertEqual(len(names), 256)
        self.assertEqual(names[100], "Trop")
        self.assertEqual(disk.file("XENONOS/Plein/Encore", b""), hard.FOLDER_FULL)

    def test_by_pieces_moved_and_renamed_into_a_deleted_place(self):
        image, disk = self.disk()
        self.assertEqual(disk.folder("XENONOS"), OK)
        self.assertEqual(disk.folder("XENONOS/Ici"), OK)
        for name in ("Un", "Deux", "Trois"):
            self.assertEqual(disk.file("XENONOS/Ici/" + name, name.encode() * 30), OK)
        self.assertEqual(disk.file("XENONOS/Dehors", b"dehors" * 100), OK)
        here = hard.Reader(image).find("XENONOS/Ici")[3]
        place = image.find(here, "Deux")
        self.assertEqual(disk.delete("XENONOS/Ici/Deux"), OK)
        self.assertEqual(disk.pieces("XENONOS/Ici/Morceaux", hard.LONG), OK)       # By pieces: the entry last.
        self.assertEqual(image.find(here, "Morceaux"), place)
        reader = hard.Reader(image)
        self.assertEqual(reader.content(reader.find("XENONOS/Ici/Morceaux")), (OK, hard.LONG))
        self.assertEqual(disk.delete("XENONOS/Ici/Morceaux"), OK)
        self.assertEqual(disk.move("XENONOS/Dehors", "XENONOS/Ici"), OK)           # Moved there.
        self.assertEqual(image.find(here, "Dehors"), place)
        self.assertEqual(disk.rename("XENONOS/Ici/Dehors", "Dedans"), OK)
        self.assertEqual(self.names(image, "XENONOS/Ici"), ["Un", "Dedans", "Trois"])
        reader = hard.Reader(image)
        self.assertEqual(reader.content(reader.find("XENONOS/Ici/Dedans")), (OK, b"dehors" * 100))
        self.assertIsNone(hard.others_intact(image))

    def test_a_file_by_pieces_given_up_leaves_the_deleted_place_as_it_was(self):
        image, disk = self.disk()
        self.assertEqual(disk.folder("XENONOS"), OK)
        for name in ("Un", "Deux"):
            self.assertEqual(disk.file("XENONOS/" + name, name.encode() * 30), OK)
        home = self.home(image)
        place = image.find(home, "Un")
        self.assertEqual(disk.delete("XENONOS/Un"), OK)
        before = dict(image.data)
        self.assertEqual(disk.begin("XENONOS/Abandon"), OK)
        self.assertEqual(disk.append(hard.LONG[:40000]), OK)
        self.assertEqual(self.lib.xo_fatxw_abandon(), OK)
        self.assertEqual(hard.entry_raw(image, place)[0], 0xe5)     # Still a deleted entry,
        self.assertEqual(self.names(image), ["Deux"])
        table = {s: d for s, d in image.data.items() if s < image.cluster_sector(1)}
        self.assertEqual(table, {s: d for s, d in before.items() if s < image.cluster_sector(1)})   # every cluster back.

    def test_the_power_cut_at_every_write_into_a_deleted_place(self):
        def prepared():
            image, disk = self.disk()
            self.assertEqual(disk.folder("XENONOS"), OK)
            for name, data in (("Un", b"1" * 500), ("Deux", b"2" * 40000), ("Trois", b"3" * 700)):
                self.assertEqual(disk.file("XENONOS/" + name, data), OK)
            self.assertEqual(disk.delete("XENONOS/Deux"), OK)
            return image
        ended = False
        for cut in range(1, 60):                                    # A cluster's 32 sectors, the table, the entry.
            image = prepared()
            disk = hard.Disk(self.lib, image, cut_at=cut)
            code = disk.file("XENONOS/Neuf", b"9" * 3000)
            reader = hard.Reader(image)
            self.assertEqual(reader.code, OK, cut)
            names = self.names(image)
            self.assertIn(names, (["Un", "Trois"], ["Un", "Neuf", "Trois"]), cut)   # There whole, or not at all.
            self.assertEqual(reader.content(reader.find("XENONOS/Un")), (OK, b"1" * 500), cut)
            self.assertEqual(reader.content(reader.find("XENONOS/Trois")), (OK, b"3" * 700), cut)
            if "Neuf" in names:
                self.assertEqual(reader.content(reader.find("XENONOS/Neuf")), (OK, b"9" * 3000), cut)
            self.assertIsNone(hard.others_intact(image), cut)
            if code == OK:
                ended = True
                break
        self.assertTrue(ended)


class FormTests(unittest.TestCase):
    main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def body(self, head, text):
        cut = text[text.index(head):]
        return cut[:cut.index(NL + "}" + NL)]

    def test_the_key_s_table_is_written_as_it_always_was(self):
        """Given back through the same fence as it is taken: each entry read again, every copy, read back."""
        text = (ROOT / "kernel/fat_write.c").read_text(encoding="utf-8")
        give = self.body("static u32 give_back(u32 first) {", text)
        self.assertIn("        u32 code = table_batch(n, 1);", give)
        self.assertIn("        code = flush();", give)
        self.assertIn("            if (!valid(c) || ++given > v.clusters) return XO_FATXW_BAD_CHAIN;", give)
        for word in ("v.write(", "v.write_many(", "fat_set(", "untake("):
            self.assertNotIn(word, give)
        delete = self.body("static u32 delete_found(const struct found *f, u32 alone) {", text)
        self.assertLess(delete.index("mark_deleted(f)"), delete.index("give_back(f->cluster)"))   # The entry first.

    def test_the_hard_disk_gets_no_new_command(self):
        hdd = (ROOT / "kernel/hdd.c").read_text(encoding="utf-8")
        sent = sorted(line.split("xo_mmio_write8(COMMAND, ")[1].split(")")[0].strip()
                      for line in hdd.split(NL) if "xo_mmio_write8(COMMAND, " in line)
        # IDENTIFY DEVICE, READ SECTORS EXT, WRITE SECTORS EXT: as before. No FLUSH CACHE (E7, EA) was added.
        self.assertEqual(sent, COMMANDS, sent)
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertEqual(disk.count("    ++hard_writes;"), 2)       # Both doors to the disk.
        self.assertIn("u32 xo_disk_hard_writes(void) { return hard_writes; }", disk)
        fatx = (ROOT / "kernel/fatx_write.c").read_text(encoding="utf-8")
        self.assertIn("                    if (!gone_set && folder != 1u) {", fatx)       # Never the root's.
        self.assertEqual(fatx.count("vacant("), 5)                  # Its definition and the four places written.
        self.assertNotIn("!= 0u && p[0] != 0xffu", fatx)

    def test_switching_off_waits_for_the_hard_disk(self):
        wait = self.body("static void power_off_wait(void) {", self.main)
        self.assertIn("    if (!hard_wrote || loop.uptime_ms - hard_wrote_at >= HARD_SETTLE_MS) return;", wait)
        self.assertIn("    while (loop.uptime_ms - hard_wrote_at < HARD_SETTLE_MS) {", wait)
        self.assertIn("        step();", wait)                      # The console lives meanwhile.
        self.assertIn('"LE DISQUE DUR FINIT D\'ECRIRE : EXTINCTION DANS "', wait)
        self.assertIn("#define HARD_SETTLE_MS 30000u", self.main)
        off = self.main[self.main.index("        if (action == XO_ACTION_POWER_OFF) {"):]
        self.assertLess(off.index("power_off_wait();"), off.index("xo_smc_power_off()"))
        self.assertEqual(self.main.count("xo_smc_power_off()"), 1)  # The only way to switch off: it waits first.
        step = self.body("static void step(void) {", self.main)
        self.assertIn("    hard_watch();", step)
        watch = self.body("static void hard_watch(void) {", self.main)
        self.assertIn("    hard_wrote_at = loop.uptime_ms;", watch)

    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md", "docs/DISQUE-DUR.md", "docs/FICHIERS.md"):
            self.assertIn("V1.47.0", (ROOT / name).read_text(encoding="utf-8"), name)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        for word in ("give_back", "vacant", "power_off_wait", "xo_disk_hard_writes"):
            self.assertIn(word, agents)


if __name__ == "__main__":
    unittest.main()
