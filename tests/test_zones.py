"""The memory map and the distributor (kernel/zones.c), on Windows x64.

Accounts only: the module never touches the memory it describes, so the
addresses of the console can be used as they are. Does not test that the
memory is really there: that is the console's memory test.
"""
import ctypes
import os
import random
import unittest

from native_video import load_renderer

MEMORY = 0x20000000
BLOCK = 0x10000
BASE, END, LEND = 0x01E00000, 0x1E000000, 0x10000000     # M126: 418 MiB, V1.10.0: 450; programs above LEND.
LOW, KERNEL, PROGRAMS, IMAGES, WORK, HEAP, KEPT = range(7)
PROGRAM, TRIAL = 2, 3


class Zone(ctypes.Structure):
    _fields_ = [("base", ctypes.c_uint32), ("bytes", ctypes.c_uint32), ("kind", ctypes.c_uint32),
                ("name", ctypes.c_char_p)]


class State(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("total", "taken", "largest", "peak", "pieces")]


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class ZoneTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.lib.xo_zones_reset()
        self.lib.xo_heap_reset()

    def zones(self):
        found = []
        for index in range(self.lib.xo_zones_count()):
            zone = ctypes.cast(self.lib.xo_zones_at(index), ctypes.POINTER(Zone)).contents
            found.append((zone.base, zone.bytes, zone.kind, zone.name))
        return found

    def test_zones_are_kept_by_rising_address(self):
        declare = self.lib.xo_zones_declare
        self.assertEqual(declare(0x00400000, 0x00400000, PROGRAMS, b"PROGRAMME"), 0)
        self.assertEqual(declare(0x00100000, 0x00100000, KERNEL, b"NOYAU"), 0)
        self.assertEqual(declare(BASE, END - BASE, HEAP, b"A DISTRIBUER"), 0)
        self.assertEqual(declare(0, 0x00100000, LOW, b"BAS"), 0)
        self.assertEqual([zone[0] for zone in self.zones()], [0, 0x00100000, 0x00400000, BASE])
        self.assertEqual(self.zones()[1], (0x00100000, 0x00100000, KERNEL, b"NOYAU"))
        self.assertEqual(self.lib.xo_zones_unclaimed(), MEMORY - 0x00100000 * 2 - 0x00400000 - (END - BASE))
        self.assertFalse(self.lib.xo_zones_at(4))

    def test_nothing_is_declared_twice(self):
        declare = self.lib.xo_zones_declare
        self.assertEqual(declare(0x02000000, 0x02000000, WORK, b"FICHIER"), 0)
        for base, size in ((0x02000000, 0x02000000), (0x01ffffff, 2), (0x03ffffff, 1), (0x03000000, 0x10),
                           (0x01000000, 0x04000000), (0x03ffffff, 0x10000000)):
            self.assertEqual(declare(base, size, WORK, b"AUTRE"), 3, hex(base))
        self.assertEqual(declare(0x04000000, 1, WORK, b"JUSTE APRES"), 0)        # Touching is not overlapping.
        self.assertEqual(declare(0x01ffffff, 1, WORK, b"JUSTE AVANT"), 0)
        self.assertEqual(self.lib.xo_zones_count(), 3)

    def test_what_cannot_be_a_zone(self):
        declare = self.lib.xo_zones_declare
        self.assertEqual(declare(0x1000, 0, WORK, b"VIDE"), 1)
        self.assertEqual(declare(MEMORY, 1, WORK, b"AU-DELA"), 2)
        self.assertEqual(declare(MEMORY - 1, 2, WORK, b"DEPASSE"), 2)
        self.assertEqual(declare(0xfffff000, 0x2000, WORK, b"TOUR COMPLET"), 2)
        self.assertEqual(declare(0, 0xffffffff, WORK, b"TROP"), 2)
        self.assertEqual(declare(MEMORY - 1, 1, KEPT, b"DERNIER OCTET"), 0)
        self.assertEqual(self.lib.xo_zones_count(), 1)

    def test_the_table_has_an_end(self):
        for index in range(16):
            self.assertEqual(self.lib.xo_zones_declare(index * 0x1000, 0x1000, WORK, b"Z"), 0)
        self.assertEqual(self.lib.xo_zones_declare(0x100000, 0x1000, WORK, b"DE TROP"), 4)
        self.assertEqual(self.lib.xo_zones_count(), 16)

    def test_inside_a_zone_of_a_kind(self):
        self.lib.xo_zones_declare(0x1C000000, 0x04000000, KEPT, b"LAISSEE")
        self.lib.xo_zones_declare(BASE, END - BASE, HEAP, b"A DISTRIBUER")
        inside = self.lib.xo_zones_inside
        self.assertEqual(inside(0x1D000000, 0x00384000, KEPT), 1)
        self.assertEqual(inside(0x1C000000, 0x04000000, KEPT), 1)
        self.assertEqual(inside(0x1BFFFFFF, 2, KEPT), 0)               # Straddles two zones.
        self.assertEqual(inside(0x1FFFFFFF, 2, KEPT), 0)               # Runs past the end.
        self.assertEqual(inside(0x1D000000, 0x1000, HEAP), 0)          # The wrong kind.
        self.assertEqual(inside(0x1D000000, 0, KEPT), 0)
        self.assertEqual(inside(0xfffff000, 0x2000, KEPT), 0)


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class HeapTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.lib.xo_heap_reset()
        self.lib.xo_heap_open(1)

    def state(self):
        state = State()
        self.lib.xo_heap_state(ctypes.byref(state))
        return state

    def take(self, size, owner=PROGRAM):
        return self.lib.xo_heap_take(size, owner) or 0

    def test_closed_until_opened(self):
        self.lib.xo_heap_reset()
        self.assertEqual(self.lib.xo_heap_is_open(), 0)
        self.assertEqual(self.take(BLOCK), 0)
        self.lib.xo_heap_open(1)
        self.assertEqual(self.take(BLOCK), BASE)

    def test_whole_blocks_from_the_lowest_address(self):
        self.assertEqual(self.take(1), BASE)                            # One byte costs a block.
        self.assertEqual(self.take(BLOCK), BASE + BLOCK)
        self.assertEqual(self.take(BLOCK + 1), BASE + 2 * BLOCK)        # Two blocks.
        self.assertEqual(self.take(5), BASE + 4 * BLOCK)
        self.assertEqual(self.lib.xo_heap_size(BASE + 2 * BLOCK), 2 * BLOCK)
        self.assertEqual(self.lib.xo_heap_size(BASE + 3 * BLOCK), 0)    # Not a start.
        state = self.state()
        self.assertEqual((state.total, state.taken, state.pieces), (END - BASE, 5 * BLOCK, 4))
        self.assertEqual(state.largest, END - BASE - 5 * BLOCK)

    def test_above_a_place(self):
        # M126: programs borrow above LEND (the part their pages show); the kernel from the lowest address.
        above = self.lib.xo_heap_take_above
        self.assertEqual(above(BLOCK, 2, LEND), LEND)
        self.assertEqual(self.take(BLOCK), BASE)
        self.assertEqual(above(BLOCK, 2, LEND), LEND + BLOCK)
        self.assertEqual(above(BLOCK, 2, LEND + 1), LEND + 2 * BLOCK)         # Rounded up to a whole block.
        self.assertEqual(above(BLOCK, 2, 0), BASE + BLOCK)                    # Below the distributor: from its start.
        self.assertEqual(above(BLOCK, 2, END), 0)
        self.assertEqual(above(END - LEND + 1, 2, LEND), 0)
        self.assertEqual(above(END - LEND - 3 * BLOCK, 2, LEND), LEND + 3 * BLOCK)

    def test_what_is_refused(self):
        self.assertEqual(self.take(0), 0)
        self.assertEqual(self.take(BLOCK, owner=0), 0)
        self.assertEqual(self.take(BLOCK, owner=256), 0)
        self.assertEqual(self.take(END - BASE + 1), 0)
        self.assertEqual(self.take(0xffffffff), 0)
        self.assertEqual(self.state().taken, 0)
        self.assertEqual(self.take(END - BASE), BASE)                   # All of it, once.
        self.assertEqual(self.take(1), 0)
        self.assertEqual(self.state().largest, 0)

    def test_given_back_and_reused(self):
        a, b, c = self.take(3 * BLOCK), self.take(2 * BLOCK), self.take(BLOCK)
        self.assertEqual(self.lib.xo_heap_give(b), 0)
        self.assertEqual(self.lib.xo_heap_give(b), 1)                   # Twice: refused.
        self.assertEqual(self.lib.xo_heap_give(a + BLOCK), 1)           # Not a start.
        self.assertEqual(self.lib.xo_heap_give(a + 1), 1)
        self.assertEqual(self.lib.xo_heap_give(BASE - BLOCK), 1)        # Not in the distributed part.
        self.assertEqual(self.lib.xo_heap_give(END), 1)
        self.assertEqual(self.lib.xo_heap_give(None), 1)
        self.assertEqual(self.take(3 * BLOCK), c + BLOCK)               # Too big for the hole.
        self.assertEqual(self.take(2 * BLOCK), b)                       # Fits it exactly.
        self.assertEqual(self.state().pieces, 4)
        self.assertEqual(self.state().peak, 9 * BLOCK)
        for piece in (a, b, c, c + BLOCK):
            self.assertEqual(self.lib.xo_heap_give(piece), 0)
        state = self.state()
        self.assertEqual((state.taken, state.pieces, state.largest, state.peak), (0, 0, END - BASE, 9 * BLOCK))

    def test_everything_of_one_owner(self):
        mine = [self.take(BLOCK * (1 + index), PROGRAM) for index in range(4)]
        kept = [self.take(BLOCK, TRIAL), self.take(7 * BLOCK, TRIAL)]
        more = self.take(2 * BLOCK, PROGRAM)
        self.assertTrue(all(mine + kept + [more]))
        self.assertEqual(self.lib.xo_heap_give_all(PROGRAM), 5)
        self.assertEqual(self.lib.xo_heap_give_all(PROGRAM), 0)
        self.assertEqual((self.state().pieces, self.state().taken), (2, 8 * BLOCK))
        for piece in kept:
            self.assertEqual(self.lib.xo_heap_size(piece), BLOCK if piece == kept[0] else 7 * BLOCK)
            self.assertEqual(self.lib.xo_heap_owner(piece), TRIAL)
        self.assertEqual(self.lib.xo_heap_owner(mine[0]), 0)            # Given back: nobody's.
        self.assertEqual(self.lib.xo_heap_owner(kept[1] + BLOCK), 0)    # Not a start.

    def test_which_spans_are_taken(self):
        piece = self.take(2 * BLOCK)
        taken = self.lib.xo_heap_span_taken
        self.assertEqual(taken(piece, 1), 1)
        self.assertEqual(taken(piece + 2 * BLOCK - 1, 1), 1)
        self.assertEqual(taken(piece + 2 * BLOCK, BLOCK), 0)
        self.assertEqual(taken(0x01000000, BASE - 0x01000000), 0)       # Everything below.
        self.assertEqual(taken(0x01000000, BASE - 0x01000000 + 1), 1)
        self.assertEqual(taken(BASE + 0x01000000, 0x01000000), 0)       # A sixteen-megabyte slice of the test.
        self.assertEqual(taken(END, 0x04000000), 0)
        self.assertEqual(taken(0, 0xffffffff), 1)
        self.assertEqual(taken(piece, 0), 0)

    def test_random_use_against_a_model(self):
        """Pieces never overlap, stay inside the distributed part, and the
        accounts match what was really taken."""
        rng = random.Random(44)
        held = {}
        for _ in range(3000):
            if held and (rng.random() < 0.45 or len(held) > 200):
                base = rng.choice(list(held))
                self.assertEqual(self.lib.xo_heap_give(base), 0)
                del held[base]
                continue
            size = rng.choice((1, BLOCK, 3 * BLOCK, rng.randrange(1, 64 * BLOCK), rng.randrange(1, 4096 * BLOCK)))
            base = self.take(size, rng.choice((PROGRAM, TRIAL)))
            blocks = (size + BLOCK - 1) // BLOCK
            if not base:
                self.assertLess(self.state().largest, blocks * BLOCK)   # Refused only when nothing fits.
                continue
            self.assertTrue(BASE <= base and base + blocks * BLOCK <= END and base % BLOCK == 0)
            for other, length in held.items():
                self.assertTrue(base + blocks * BLOCK <= other or other + length * BLOCK <= base)
            held[base] = blocks
            state = self.state()
            self.assertEqual((state.taken, state.pieces), (sum(held.values()) * BLOCK, len(held)))
        for base in list(held):
            self.assertEqual(self.lib.xo_heap_give(base), 0)
        self.assertEqual(self.state().largest, END - BASE)


if __name__ == "__main__":
    unittest.main()
