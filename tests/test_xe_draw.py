"""Steps 4 to 7 of the 3D work: the chip clears the screen, draws a
triangle, then the whole cube, turning; then the same for a program of the
key, with its own triangles (kernel/xe_draw.c).

That file carries libxenon's drawing code unchanged, behind the kernel's
adaptation layer, with the shaders, the cube and the calls of libxenon's
cube example. scripts/xe_draw_from_libxenon.py also builds libxenon's whole,
original xe.c for the PC, runs the same calls through it and keeps what it
sent in tests/xe_draw_golden.json. Here the kernel's build must send the
simulated chip the same command words, and leave the same bytes in the
memory the chip is given to read. For the cube that is checked on every one
of its images: the first three word for word, all of them by their hash.
The cube carries an image kept aside; the example's own way, the image
shown, is checked on one image more.

What this proves: the kernel sends what libxenon would send. What it does
not prove: that the real chip draws. The simulated chip's drawing is made
up, just enough for the kernel to read something back.
"""
import ctypes
import hashlib
import json
import os
import struct
import unittest
from pathlib import Path

from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer, reference_index
from usb_sim import Simulator, swap32
from test_xe_edram import BUS, BYTES, CHIP, EBUS, KERNEL_BLOCK, RING

ROOT = Path(__file__).resolve().parents[1]
GOLDEN = json.loads((ROOT / "tests/xe_draw_golden.json").read_text(encoding="utf-8"))
LIBXENON_SHA256 = "f5e967737554ccac0895b5e56ecf9ae5a7aca85846aa8ae50b20b652444947ce"  # V1.49.0: twelve setters and Xe_Clear more (d6d2a45a before)
DBUS, DBYTES, SMALL = GOLDEN["bus"], 0x400000, 0x40000     # V1.49.0: 0x40000, 0x8000 before.
FB, PITCH, WIDTH, HEIGHT = GOLDEN["screen"]
COLOR = GOLDEN["color"]
PICTURE = GOLDEN["picture"]                         # Where the image the cube carries would be.
SCENE = GOLDEN["scene"]                             # Step 7: what a program could ask, and what libxenon sends for it.
BETWEEN = SCENE["color"]
OK, NOT_READY, ASSERT, ABORT, FATAL, SILENT, MEMORY = range(7)
PAGE = 0x28181000                                   # What the image holds before the chip touches it.

# libxenon keeps addresses of its block for good: one block for the whole run.
BLOCK = (ctypes.c_uint8 * DBYTES)()
IMAGE_WORDS = PITCH * ((HEIGHT + 31) & ~31)
IMAGE = (ctypes.c_uint32 * IMAGE_WORDS)()
ASIDE = (ctypes.c_uint32 * IMAGE_WORDS)()           # The image the cube carries, as the processor sees it.


class Screen(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("surface", "pitch", "width", "height")]


class Report(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in
                ("code", "line", "frames", "before", "corner", "centre", "points", "same")]


def libxenon_text():
    """The three unchanged parts of kernel/xe_draw.c, in the file's order."""
    text = (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8")
    parts = []
    for name in ("xe.h", "xe_internal.h", "xe.c"):
        begin = text.index("/* LIBXENON-BEGIN: %s */\n" % name) + len("/* LIBXENON-BEGIN: %s */\n" % name)
        parts.append(text[begin:text.index("/* LIBXENON-END: %s */" % name)])
    return "".join(parts)


def without_number(words):
    """A batch of commands without the number of its round trip, which is
    the kernel's own count: the word after the scratch register's header."""
    words = list(words)
    assert words[-4] == 0x578 and words[-2:] == [0x5c8, 0x20000], [hex(w) for w in words[-4:]]
    words[-3] = 0
    return words


def batch_hash(words):
    words = without_number(words)
    return hashlib.sha256(struct.pack(">%dI" % len(words), *words)).hexdigest()


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class DrawingTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.chip = self.sim.xenos
        self.chip.memory = (BUS, ctypes.addressof(RING), BYTES)
        self.chip.regions = [(DBUS, ctypes.addressof(BLOCK), DBYTES), (FB, ctypes.addressof(IMAGE), 4 * IMAGE_WORDS)]
        ctypes.memset(BLOCK, 0, DBYTES)
        for index in range(IMAGE_WORDS): IMAGE[index] = PAGE
        self.lib.xo_xe_forget()
        self.lib.xo_xe_draw_forget()
        self.lib.xo_xe_edram_budget(20000000)
        self.screen = Screen(FB, PITCH, WIDTH, HEIGHT)

    def ready(self):
        """Steps 1 to 3, as on the console before step 4."""
        self.assertEqual(self.lib.xo_xe_start(RING, BUS, None), 0)
        self.assertEqual(self.lib.xo_xe_settings(None), 0)
        self.assertEqual(self.lib.xo_xe_edram(KERNEL_BLOCK, EBUS, CHIP, None), 0)
        self.chip.outside.clear()                   # Step 3 points the chip at its own 16 KiB: not this test's matter.
        self.chip.writes.clear()
        self.chip.buffers.clear()
        self.chip.resolves.clear()                  # Step 3 makes copies of its own.

    def clear(self, block=BLOCK, bus=DBUS, screen=True, image=IMAGE):
        report = Report()
        code = self.lib.xo_xe_clear(block, bus, ctypes.byref(self.screen) if screen else None, image, COLOR,
                                    ctypes.byref(report))
        self.assertEqual(code, report.code)
        return code, report

    def triangle(self):
        report = Report()
        code = self.lib.xo_xe_triangle(COLOR, ctypes.byref(report))
        self.assertEqual(code, report.code)
        return code, report

    def cube(self, turn, picture=PICTURE, pixels=ASIDE):
        report = Report()
        code = self.lib.xo_xe_cube(turn, COLOR, picture, pixels, ctypes.byref(report))
        self.assertEqual(code, report.code)
        return code, report

    def before_the_cube(self):
        """Steps 1 to 5, as the reference program went through them."""
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(self.triangle()[0], OK)
        self.assertEqual(self.triangle()[0], OK)
        self.chip.buffers.clear()
        self.chip.draws.clear()

    def memory_matches(self, name):
        """The memory the chip reads (shader programs, vertices, indices):
        byte for byte what libxenon's own code leaves there."""
        golden = bytes.fromhex(GOLDEN["memory"][name])
        ours = bytes(BLOCK)[SMALL:]
        self.assertEqual(ours[:len(golden)], golden)
        self.assertEqual(ours[len(golden):].strip(b"\0"), b"")

    # ---- what is carried from libxenon
    def test_libxenon_text_is_unchanged(self):
        self.assertEqual(hashlib.sha256(libxenon_text().encode("utf-8")).hexdigest(), LIBXENON_SHA256)
        self.assertEqual(GOLDEN["libxenon_sha256"], LIBXENON_SHA256)

    def test_the_kernel_writes_no_chip_register_in_that_file(self):
        """Everything goes through the command buffer: no register is named."""
        text = (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8")
        self.assertNotIn("xo_xe_write", text)
        self.assertNotIn("xo_xe_read", text)
        self.assertNotIn("xo_mmio", text)

    # ---- step 4
    def test_clearing_sends_what_libxenon_sends(self):
        self.ready()
        code, report = self.clear()
        self.assertEqual(code, OK)
        self.assertEqual(len(self.chip.buffers), 2)
        self.assertEqual(without_number(self.chip.buffers[0]), without_number(GOLDEN["batches"]["clear-1"]))
        self.assertEqual(without_number(self.chip.buffers[1]), without_number(GOLDEN["batches"]["clear-2"]))
        self.memory_matches("clear")
        self.assertEqual(self.chip.outside, [])
        self.assertTrue(self.lib.xo_xe_cleared())
        self.assertFalse(self.lib.xo_xe_drawn())

    def test_clearing_is_seen_in_the_image(self):
        self.ready()
        code, report = self.clear()
        self.assertEqual(code, OK)
        # The first copy shows what the image memory held, the second the colour.
        self.assertEqual([r[4] for r in self.chip.resolves], [0x0badc0de, COLOR])
        self.assertEqual([r[1:4] for r in self.chip.resolves], [(FB, PITCH, HEIGHT)] * 2)
        self.assertEqual(report.frames, 2)
        self.assertEqual(report.before, PAGE)
        self.assertEqual(swap32(report.corner), COLOR)
        self.assertEqual((report.points, report.same), (48, 48))
        self.assertEqual(report.centre, report.corner)
        self.assertTrue(all(IMAGE[index] == swap32(COLOR) for index in range(0, IMAGE_WORDS, 997)))

    def test_only_the_ring_pointer_is_written_to_the_chip(self):
        """Steps 4 and 5 hand commands over and nothing else: the processor
        writes one register, the ring's write pointer."""
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(self.triangle()[0], OK)
        self.assertEqual({reg for reg, _ in self.chip.writes}, {0x0714})

    # ---- step 5
    def test_the_triangle_sends_what_libxenon_sends(self):
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.chip.buffers.clear()
        code, report = self.triangle()
        self.assertEqual(code, OK)
        self.assertEqual(len(self.chip.buffers), 1)
        self.assertEqual(without_number(self.chip.buffers[0]), without_number(GOLDEN["batches"]["triangle"]))
        self.memory_matches("triangle")
        self.assertEqual(self.chip.outside, [])
        self.assertTrue(self.lib.xo_xe_drawn())
        # Asked again: the shaders and the buffers are not made again.
        self.chip.buffers.clear()
        self.assertEqual(self.triangle()[0], OK)
        self.assertEqual(without_number(self.chip.buffers[0]), without_number(GOLDEN["batches"]["triangle-again"]))
        self.memory_matches("triangle-again")

    def test_the_triangle_is_one_indexed_triangle_of_the_cube(self):
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(self.triangle()[0], OK)
        self.assertEqual(len(self.chip.draws), 1)
        zero, how, indices, size = self.chip.draws[0]
        self.assertEqual(how & 0x3f, 4)                                 # A list of triangles.
        self.assertEqual(how >> 16, 3)                                  # Three corners.
        self.assertTrue(DBUS + SMALL <= indices < DBUS + DBYTES)        # Indices in the block.
        # The first three indices of the cube, 16 bits each, as the console stores them.
        at = indices - DBUS
        self.assertEqual(struct.unpack("=3H", bytes(BLOCK)[at:at + 6]), (0, 1, 2))

    def test_the_triangle_is_seen_in_the_image(self):
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        code, report = self.triangle()
        self.assertEqual(code, OK)
        self.assertEqual(report.frames, 3)
        self.assertEqual(swap32(report.corner), COLOR)                  # The colour step 4 left in the image memory.
        self.assertEqual(swap32(report.centre), self.chip.shape_colour)
        self.assertEqual(report.points, 48)
        self.assertEqual(self.chip.resolves[-1][5], True)
        self.assertEqual(IMAGE[reference_index(WIDTH * 44 // 100, HEIGHT * 42 // 100, PITCH)],
                         swap32(self.chip.shape_colour))

    def test_the_image_is_given_to_the_chip_before_it_draws(self):
        """What the processor drew is written to memory first: the chip uses
        the image as a texture, and the kernel reads back what the chip wrote."""
        self.ready()
        before = self.lib.xo_test_sync_calls()
        self.assertEqual(self.clear()[0], OK)
        self.assertGreater(self.lib.xo_test_sync_calls(), before + 48)

    # ---- many images
    def test_many_images_never_use_more_memory(self):
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(self.triangle()[0], OK)
        first = bytes(BLOCK)
        for _ in range(250):                                            # Past the wrap of the command buffer.
            self.chip.buffers.clear()
            self.assertEqual(self.triangle()[0], OK)
            self.assertEqual(without_number(self.chip.buffers[0]), without_number(GOLDEN["batches"]["triangle-again"]))
        self.assertEqual(bytes(BLOCK), first)
        self.assertEqual(self.chip.outside, [])
        starts = {address for address, _ in self.chip.calls}
        self.assertLess(len(starts), len(self.chip.calls))              # The buffer went round.
        for _ in range(3):
            self.assertEqual(self.clear()[0], OK)
        self.assertEqual(bytes(BLOCK), first)

    # ---- step 6
    def test_the_cube_sends_what_libxenon_sends_on_every_image(self):
        """One whole turn: 600 images, more than the command buffer holds,
        which therefore goes round several times, as libxenon's did."""
        poses = self.lib.xo_xe_cube_poses()
        self.assertEqual(poses, GOLDEN["cube_poses"])
        self.assertEqual(len(GOLDEN["cube_sha256"]), poses)
        self.before_the_cube()
        first = bytes(BLOCK)
        calls = len(self.chip.calls)
        self.assertFalse(self.lib.xo_xe_turned())
        for turn in range(poses):
            self.chip.buffers.clear()
            code, report = self.cube(turn)
            self.assertEqual(code, OK, turn)
            self.assertEqual(len(self.chip.buffers), 1, turn)
            if turn < 3:
                self.assertEqual(without_number(self.chip.buffers[0]),
                                 without_number(GOLDEN["batches"]["cube-%d" % (turn + 1)]))
            self.assertEqual(batch_hash(self.chip.buffers[0]), GOLDEN["cube_sha256"][turn], turn)
            self.assertEqual(self.lib.xo_xe_turned(), turn == poses - 1, turn)
        self.assertEqual(report.frames, 4 + poses)
        self.memory_matches("cube")
        self.assertEqual(bytes(BLOCK), first)                           # Not a byte more than for the triangle.
        self.assertEqual(self.chip.outside, [])
        starts = [address for address, _ in self.chip.calls[calls:]]
        self.assertGreater(sum(1 for a, b in zip(starts, starts[1:]) if b < a), 1)      # The buffer went round.
        self.assertEqual({reg for reg, _ in self.chip.writes}, {0x0714})
        # Every image differs from the one before: the cube turns.
        self.assertEqual(len(set(GOLDEN["cube_sha256"])), poses)
        # Asked again from the start, the example's way (the cube carries the
        # image shown): not done until the last image is back.
        self.chip.buffers.clear()
        self.assertEqual(self.cube(0, picture=0, pixels=None)[0], OK)
        self.assertEqual(without_number(self.chip.buffers[0]), without_number(GOLDEN["cube-example"]))
        self.assertFalse(self.lib.xo_xe_turned())

    def test_the_cube_carries_the_image_kept_aside(self):
        """One word of the commands says where the texture is: the image
        kept aside, not the image shown, which the chip draws into."""
        self.before_the_cube()
        self.assertEqual(self.cube(0)[0], OK)
        ours = self.chip.buffers[0]
        self.assertEqual([w for w in ours if w & ~0xfff == PICTURE], [PICTURE | 6])
        self.assertEqual([w for w in GOLDEN["cube-example"] if w & ~0xfff == PICTURE], [])
        differ = [i for i, (a, b) in enumerate(zip(without_number(ours), without_number(GOLDEN["cube-example"])))
                  if a != b]
        self.assertEqual(len(differ), 1)
        self.assertEqual(GOLDEN["cube-example"][differ[0]], FB | 6)

    def test_an_unusable_picture_is_refused(self):
        self.before_the_cube()
        writes = len(self.chip.writes)
        self.assertEqual(self.cube(0, picture=PICTURE + 0x800)[0], NOT_READY)
        self.assertEqual(self.cube(0, pixels=None)[0], NOT_READY)
        self.assertEqual(len(self.chip.writes), writes)

    def test_the_cube_is_twelve_indexed_triangles(self):
        self.before_the_cube()
        self.assertEqual(self.cube(0)[0], OK)
        self.assertEqual(len(self.chip.draws), 1)
        zero, how, indices, size = self.chip.draws[0]
        self.assertEqual(how & 0x3f, 4)                                 # A list of triangles.
        self.assertEqual(how >> 16, 36)                                 # Twelve of them.
        at = indices - DBUS
        self.assertEqual(struct.unpack("=36H", bytes(BLOCK)[at:at + 72])[:9], (0, 1, 2, 0, 2, 3, 4, 5, 6))

    def test_the_cube_is_seen_in_the_image(self):
        self.before_the_cube()
        code, report = self.cube(0)
        self.assertEqual(code, OK)
        self.assertEqual(report.frames, 5)
        self.assertEqual(swap32(report.before), COLOR)                  # What the triangle's image left in the corner.
        self.assertEqual(swap32(report.corner), COLOR)
        self.assertEqual(swap32(report.centre), self.chip.shape_colour)
        self.assertEqual(report.points, 48)
        code, report = self.cube(1)
        self.assertEqual((code, report.frames), (OK, 6))
        self.assertEqual(swap32(report.before), COLOR)

    def test_the_images_are_given_to_the_chip_before_the_first_turn_only(self):
        """Between two turns the processor writes nothing in the images: they
        are not written to memory again, which would cost time on every image."""
        self.before_the_cube()
        before = self.lib.xo_test_sync_calls()
        self.assertEqual(self.cube(0, picture=0, pixels=None)[0], OK)
        shown_only = self.lib.xo_test_sync_calls() - before
        before = self.lib.xo_test_sync_calls()
        self.assertEqual(self.cube(0)[0], OK)
        first = self.lib.xo_test_sync_calls() - before
        self.assertEqual(first, shown_only + 1)                         # The image kept aside goes to memory too.
        before = self.lib.xo_test_sync_calls()
        self.assertEqual(self.cube(1)[0], OK)
        self.assertLess(self.lib.xo_test_sync_calls() - before, first)

    def test_no_cube_before_the_triangle(self):
        self.ready()
        self.assertEqual(self.cube(0)[0], NOT_READY)
        self.assertEqual(self.clear()[0], OK)
        writes = len(self.chip.writes)
        self.assertEqual(self.cube(0)[0], NOT_READY)
        self.assertEqual(len(self.chip.writes), writes)
        self.assertFalse(self.lib.xo_xe_turned())

    def test_no_turn_past_the_last(self):
        self.before_the_cube()
        writes = len(self.chip.writes)
        self.assertEqual(self.cube(self.lib.xo_xe_cube_poses())[0], NOT_READY)
        self.assertEqual(self.cube(0xffffffff)[0], NOT_READY)
        self.assertEqual(len(self.chip.writes), writes)

    def test_a_chip_that_falls_silent_while_the_cube_turns(self):
        self.before_the_cube()
        for turn in range(5):
            self.assertEqual(self.cube(turn)[0], OK)
        self.chip.dead = True
        writes = len(self.chip.writes)
        code, report = self.cube(5)
        self.assertEqual(code, SILENT)
        self.assertEqual(len(self.chip.writes), writes + 1)
        self.assertEqual(self.cube(6)[0], NOT_READY)                    # The whole chain starts again from step 1.
        self.assertEqual(len(self.chip.writes), writes + 1)
        self.assertFalse(self.lib.xo_xe_turned())
        self.assertFalse(self.lib.xo_xe_drawn())

    def test_a_processor_started_again_has_no_cube_done(self):
        self.before_the_cube()
        for turn in range(self.lib.xo_xe_cube_poses()):
            self.assertEqual(self.cube(turn)[0], OK)
        self.assertTrue(self.lib.xo_xe_turned())
        self.lib.xo_xe_forget()
        self.assertEqual(self.lib.xo_xe_start(RING, BUS, None), 0)
        self.assertFalse(self.lib.xo_xe_turned())
        self.assertEqual(self.cube(0)[0], NOT_READY)

    # ---- step 7: a scene, for a program of the key
    def given(self, name):
        """What the reference program gave libxenon, byte for byte."""
        kept = self.__dict__.setdefault("kept", {})
        if name not in kept: kept[name] = ctypes.create_string_buffer(bytes.fromhex(SCENE["data"][name]))
        return kept[name]

    def scene_start(self):
        report = Report()
        code = self.lib.xo_xe_scene_start(BLOCK, DBUS, ctypes.byref(self.screen), IMAGE, COLOR, ctypes.byref(report))
        self.assertEqual(code, report.code)
        return code

    def mesh(self, name, vertices=None, indices=None):
        corners, order = self.given(name), self.given(name + "_indices")
        return self.lib.xo_xe_scene_mesh(corners, (len(corners) - 1) // 48 if vertices is None else vertices,
                                         order, (len(order) - 1) // 2 if indices is None else indices)

    def draw(self, mesh, pose="pose_a", light="light_0", picture=PICTURE):
        return self.lib.xo_xe_scene_draw(mesh, self.given(pose), self.given(light), picture)

    def show(self):
        report = Report()
        code = self.lib.xo_xe_scene_show(BETWEEN, ctypes.byref(report))
        self.assertEqual(code, report.code)
        return code

    def scene(self):
        """Steps 1 to 3, then a scene with the cube and the square."""
        self.ready()
        self.assertEqual(self.scene_start(), OK)
        self.assertEqual((self.mesh("cube"), self.mesh("square")), (1, 2))

    def test_a_scene_sends_what_libxenon_sends(self):
        self.scene()
        self.assertTrue(self.lib.xo_xe_scene_on())
        self.memory_matches("scene-meshes")
        self.assertEqual(self.draw(1, "pose_a", "light_0"), 1)          # One object.
        self.assertEqual(self.show(), OK)
        self.assertEqual(self.draw(1, "pose_b", "light_0"), 1)          # Two objects.
        self.assertEqual(self.draw(2, "pose_c", "light_1"), 1)
        self.assertEqual(self.show(), OK)
        self.assertEqual(self.show(), OK)                               # None.
        # M127: the square laid over the cube with its transparency, the image copied into the picture.
        self.assertEqual(self.draw(1, "pose_a", "light_0"), 1)
        self.assertEqual(self.lib.xo_xe_scene_blend(1), 1)
        self.assertEqual(self.draw(2, "pose_c", "light_1"), 1)
        self.assertEqual(self.lib.xo_xe_scene_blend(0), 1)
        report = Report()
        self.assertEqual(self.lib.xo_xe_scene_show_into(BETWEEN, PICTURE, ctypes.byref(report)), OK)
        self.assertEqual(len(self.chip.buffers), 6)
        for ours, theirs in zip(self.chip.buffers, SCENE["batches"]):
            self.assertEqual(without_number(ours), without_number(theirs))
        self.memory_matches("scene")
        self.assertEqual(self.chip.outside, [])
        self.assertEqual({reg for reg, _ in self.chip.writes}, {0x0714})
        self.assertEqual([how >> 16 for zero, how, indices, size in self.chip.draws], [36, 36, 6, 36, 6])
        self.assertEqual([r[4] for r in self.chip.resolves], [0x0badc0de, COLOR, COLOR, BETWEEN, BETWEEN, BETWEEN])
        self.assertEqual([r[5] for r in self.chip.resolves], [False, False, True, True, False, True])

    def test_the_interfaces_trial_is_checked(self):
        # M127: nothing before a scene; the target must be a whole page, not 0.
        self.ready()
        self.assertEqual(self.lib.xo_xe_scene_blend(1), 0)
        report = Report()
        self.assertEqual(self.lib.xo_xe_scene_show_into(BETWEEN, PICTURE, ctypes.byref(report)), NOT_READY)
        self.assertEqual(self.scene_start(), OK)
        self.assertEqual(self.lib.xo_xe_scene_blend(2), 0)
        sent = len(self.chip.buffers)
        for target in (0, PICTURE + 4, PICTURE + 0x800):
            self.assertEqual(self.lib.xo_xe_scene_show_into(BETWEEN, target, ctypes.byref(report)), NOT_READY, hex(target))
        self.assertEqual(len(self.chip.buffers), sent)                  # Nothing handed over for those.
        self.assertEqual(self.lib.xo_xe_scene_show_into(BETWEEN, PICTURE, ctypes.byref(report)), OK)

    def test_no_scene_before_step_three(self):
        self.assertEqual(self.lib.xo_xe_start(RING, BUS, None), 0)
        self.assertEqual(self.lib.xo_xe_settings(None), 0)
        writes = len(self.chip.writes)
        self.assertEqual(self.scene_start(), NOT_READY)
        self.assertEqual((self.mesh("cube"), self.draw(1), self.show()), (0, 0, NOT_READY))
        self.assertEqual(len(self.chip.writes), writes)
        self.assertFalse(self.lib.xo_xe_scene_on())

    def test_nothing_of_a_scene_before_its_start(self):
        self.ready()
        self.assertEqual((self.mesh("cube"), self.draw(1), self.show()), (0, 0, NOT_READY))
        self.assertEqual(self.chip.writes, [])
        self.assertEqual(self.clear()[0], OK)                           # Step 4 alone is not a scene.
        writes = len(self.chip.writes)
        self.assertEqual((self.mesh("cube"), self.draw(1), self.show()), (0, 0, NOT_READY))
        self.assertEqual(len(self.chip.writes), writes)

    def test_what_a_program_gives_is_checked(self):
        self.ready()
        self.assertEqual(self.scene_start(), OK)
        block = bytes(BLOCK)
        writes = len(self.chip.writes)
        cube, order = self.given("cube"), self.given("cube_indices")
        mesh = self.lib.xo_xe_scene_mesh
        self.assertEqual(mesh(None, 24, order, 36), 0)
        self.assertEqual(mesh(cube, 24, None, 36), 0)
        for vertices, indices in ((2, 36), (0, 36), (341, 36), (0xffffffff, 36), (24, 0), (24, 2), (24, 35),
                                  (24, 2043), (24, 0x80000001), (23, 36)):      # 23: an index points past the corners.
            self.assertEqual(mesh(cube, vertices, order, indices), 0, (vertices, indices))
        self.assertEqual(bytes(BLOCK), block)                           # Not a byte taken.
        self.assertEqual(self.mesh("cube"), 1)
        for number in (0, 2, 9, 0xffffffff):
            self.assertEqual(self.draw(number), 0, number)
        self.assertEqual(self.lib.xo_xe_scene_draw(1, None, self.given("light_0"), PICTURE), 0)
        self.assertEqual(self.lib.xo_xe_scene_draw(1, self.given("pose_a"), None, PICTURE), 0)
        self.assertEqual(self.draw(1, picture=PICTURE + 4), 0)
        self.assertEqual(len(self.chip.writes), writes)                 # And nothing sent.

    def test_no_more_than_eight_meshes(self):
        self.ready()
        self.assertEqual(self.scene_start(), OK)
        self.assertEqual([self.mesh("square") for _ in range(9)], [1, 2, 3, 4, 5, 6, 7, 8, 0])
        self.assertEqual(self.draw(8), 1)
        self.assertEqual(self.show(), OK)

    def test_the_largest_meshes_fit(self):
        """Eight meshes of the largest size allowed: the room is enough."""
        self.ready()
        self.assertEqual(self.scene_start(), OK)
        corners = ctypes.create_string_buffer(340 * 48)
        order = (ctypes.c_uint16 * 2040)(*[i % 340 for i in range(2040)])
        for number in range(1, 9):
            self.assertEqual(self.lib.xo_xe_scene_mesh(corners, 340, order, 2040), number)
        self.assertEqual(self.draw(8), 1)
        self.assertEqual(self.show(), OK)
        self.assertEqual(self.chip.outside, [])

    def test_no_more_than_thirty_two_objects_in_an_image(self):
        self.scene()
        self.assertEqual([self.draw(2) for _ in range(33)], [1] * 32 + [0])
        self.assertEqual(self.show(), OK)
        self.assertEqual(self.draw(2), 1)                               # A new image, a new count.
        self.assertEqual(self.show(), OK)
        self.assertEqual(len(self.chip.draws), 33)

    def test_many_images_of_a_scene_never_use_more_memory(self):
        self.scene()
        self.assertEqual(self.draw(1), 1)
        self.assertEqual(self.show(), OK)
        first = bytes(BLOCK)
        calls = len(self.chip.calls)
        for image in range(400):                                        # Past the wrap of the command buffer.
            self.assertEqual(self.draw(1, "pose_b"), 1)
            self.assertEqual(self.draw(2, "pose_c", "light_1"), 1)
            self.assertEqual(self.show(), OK, image)
        self.assertEqual(bytes(BLOCK), first)
        self.assertEqual(self.chip.outside, [])
        starts = [address for address, _ in self.chip.calls[calls:]]
        self.assertGreater(sum(1 for a, b in zip(starts, starts[1:]) if b < a), 0)

    def test_one_program_after_another_never_fills_the_room(self):
        """Each scene starts in a room used again from its start."""
        self.ready()
        for run in range(30):
            self.assertEqual(self.scene_start(), OK, run)
            self.assertEqual((self.mesh("cube"), self.mesh("square")), (1, 2), run)
            self.assertEqual(self.draw(2), 1)
            self.assertEqual(self.show(), OK)
            self.lib.xo_xe_scene_end()
            self.assertFalse(self.lib.xo_xe_scene_on())
        self.assertEqual(self.chip.outside, [])

    def test_after_a_scene_the_steps_of_the_page_are_to_be_done_again(self):
        self.scene()
        self.assertTrue(self.lib.xo_xe_cleared())
        self.lib.xo_xe_scene_end()
        self.assertFalse(self.lib.xo_xe_cleared())
        self.assertEqual((self.mesh("cube"), self.draw(1), self.show()), (0, 0, NOT_READY))
        self.assertEqual(self.triangle()[0], NOT_READY)
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(self.triangle()[0], OK)
        self.assertEqual(self.cube(0)[0], OK)
        self.assertFalse(self.lib.xo_xe_scene_on())

    def test_a_chip_that_falls_silent_during_a_scene(self):
        self.scene()
        self.assertEqual(self.draw(1), 1)
        self.assertEqual(self.show(), OK)
        self.chip.dead = True
        writes = len(self.chip.writes)
        self.assertEqual(self.draw(1), 1)
        self.assertEqual(self.show(), SILENT)
        self.assertEqual(len(self.chip.writes), writes + 1)
        self.assertFalse(self.lib.xo_xe_scene_on())
        self.assertEqual((self.mesh("square"), self.draw(1), self.show()), (0, 0, NOT_READY))
        self.assertEqual(self.scene_start(), NOT_READY)                 # The whole chain starts again from step 1.
        self.assertEqual(len(self.chip.writes), writes + 1)

    # ---- refusals
    def test_nothing_before_step_three(self):
        self.assertEqual(self.lib.xo_xe_start(RING, BUS, None), 0)
        self.assertEqual(self.lib.xo_xe_settings(None), 0)
        writes, buffers = len(self.chip.writes), len(self.chip.buffers)
        self.assertEqual(self.clear()[0], NOT_READY)
        self.assertEqual(self.triangle()[0], NOT_READY)
        self.assertEqual((len(self.chip.writes), len(self.chip.buffers)), (writes, buffers))
        self.assertFalse(self.lib.xo_xe_cleared())

    def test_no_triangle_before_the_clearing(self):
        self.ready()
        self.assertEqual(self.triangle()[0], NOT_READY)
        self.assertEqual(self.chip.writes, [])

    def test_unusable_requests_are_refused(self):
        self.ready()
        self.assertEqual(self.clear(block=None)[0], NOT_READY)
        self.assertEqual(self.clear(bus=DBUS + 0x1000)[0], NOT_READY)
        self.assertEqual(self.clear(bus=0)[0], NOT_READY)
        self.assertEqual(self.clear(screen=False)[0], NOT_READY)
        self.assertEqual(self.clear(image=None)[0], NOT_READY)
        for field, value in (("surface", 0), ("width", 0), ("height", 0), ("pitch", WIDTH - 32), ("pitch", WIDTH + 1),
                             ("height", 4096)):
            self.screen = Screen(FB, PITCH, WIDTH, HEIGHT)
            setattr(self.screen, field, value)
            self.assertEqual(self.clear()[0], NOT_READY, field)
        self.assertEqual(self.chip.writes, [])
        self.assertEqual(bytes(BLOCK).strip(b"\0"), b"")
        self.assertTrue(all(IMAGE[index] == PAGE for index in range(0, IMAGE_WORDS, 997)))

    # ---- a chip that stops answering
    def test_a_silent_chip_stops_everything(self):
        self.ready()
        self.chip.dead = True
        code, report = self.clear()
        self.assertEqual(code, SILENT)
        self.assertEqual(report.frames, 0)
        self.assertFalse(self.lib.xo_xe_cleared())
        self.assertEqual(len(self.chip.writes), 1)                      # The first hand-over, and nothing after it.
        self.assertTrue(all(IMAGE[index] == PAGE for index in range(0, IMAGE_WORDS, 997)))
        self.assertEqual(self.triangle()[0], NOT_READY)
        self.assertEqual(self.clear()[0], NOT_READY)                    # The whole chain starts again from step 1.
        self.assertEqual(len(self.chip.writes), 1)

    def test_a_chip_that_falls_silent_during_the_triangle(self):
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.chip.dead = True
        writes = len(self.chip.writes)
        code, report = self.triangle()
        self.assertEqual(code, SILENT)
        self.assertEqual(len(self.chip.writes), writes + 1)
        self.assertFalse(self.lib.xo_xe_drawn())
        self.assertFalse(self.lib.xo_xe_cleared())

    def test_a_processor_started_again_has_nothing_done(self):
        """Steps 3, 4 and 5 count for the start of the processor they were
        done on. After a new start they are all to be done again, in order."""
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(self.triangle()[0], OK)
        self.lib.xo_xe_forget()                                         # As after a chip that went silent.
        self.assertEqual(self.lib.xo_xe_start(RING, BUS, None), 0)
        self.assertEqual(self.lib.xo_xe_settings(None), 0)
        self.assertFalse(self.lib.xo_xe_edram_ready())
        self.assertFalse(self.lib.xo_xe_cleared())
        self.assertFalse(self.lib.xo_xe_drawn())
        self.assertEqual(self.triangle()[0], NOT_READY)
        self.assertEqual(self.clear()[0], NOT_READY)
        self.assertEqual(self.lib.xo_xe_edram(KERNEL_BLOCK, EBUS, CHIP, None), 0)
        self.assertFalse(self.lib.xo_xe_cleared())
        self.assertEqual(self.triangle()[0], NOT_READY)
        self.chip.buffers.clear()
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(without_number(self.chip.buffers[0]), without_number(GOLDEN["batches"]["clear-1"]))
        self.assertEqual(self.triangle()[0], OK)
        self.memory_matches("triangle")

    def test_everything_starts_again_after_a_silence(self):
        self.ready()
        self.chip.dead = True
        self.assertEqual(self.clear()[0], SILENT)
        self.chip.dead = False
        self.ready()
        self.assertEqual(self.clear()[0], OK)
        self.assertEqual(without_number(self.chip.buffers[0]), without_number(GOLDEN["batches"]["clear-1"]))
        self.memory_matches("clear")
        self.assertEqual(self.triangle()[0], OK)
        self.memory_matches("triangle")


if __name__ == "__main__":
    unittest.main()
