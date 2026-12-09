"""The XenonOS SDK's PC simulator, its window side (V1.37.0): "python xoa.py run FOLDER" builds the program for
the PC with sim.c (every service of xo_app.h, imitated), then this file shows its screen, gives it the keyboard,
the mouse and an Xbox pad plugged into the PC (Windows), and says how it ended.

Only Python's own library: tkinter for the window (on Linux, the package python3-tk), ctypes for the rest.
Without a window ("--sans-fenetre"), the program runs for a while with presses written in advance, and its
last screen is written as a PNG picture: for tests, and for pictures of a program.
"""
import ctypes
import os
import struct
import sys
import threading
import time
import zlib
from pathlib import Path

# The keyboard's keys as the pad's buttons (include/pad.h).
UP, DOWN, LEFT, RIGHT, START, BACK, LS, RS, LB, RB, GUIDE, A, B, X, Y = (
    0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0020, 0x0040, 0x0080, 0x0100, 0x0200, 0x0400, 0x1000, 0x2000, 0x4000,
    0x8000)
KEYS = {"Up": UP, "Down": DOWN, "Left": LEFT, "Right": RIGHT, "space": A, "Escape": B, "BackSpace": B,
        "x": X, "X": X, "y": Y, "Y": Y, "Return": START, "KP_Enter": START, "Tab": BACK, "1": LB, "2": RB,
        "ampersand": LB, "eacute": RB}           # 1 and 2 on a French keyboard, without shift.
STICK = {"i": (0, -1), "k": (0, 1), "j": (-1, 0), "l": (1, 0)}      # The left stick: I J K L.
TRIGGERS = {"3": 0, "quotedbl": 0, "4": 1, "apostrophe": 1}          # LT and RT (3 and 4).
NAMES = {"A": A, "B": B, "X": X, "Y": Y, "START": START, "BACK": BACK, "LB": LB, "RB": RB, "HAUT": UP, "UP": UP,
         "BAS": DOWN, "DOWN": DOWN, "GAUCHE": LEFT, "LEFT": LEFT, "DROITE": RIGHT, "RIGHT": RIGHT}
HELP = ("Clavier : flèches = croix, Espace = A, Échap = B, X, Y, Entrée = START, Tab = BACK, 1 2 = LB RB, "
        "3 4 = gâchettes, I J K L = stick gauche ; souris ; une manette Xbox branchée au PC marche aussi.")


def load(dll):
    lib = ctypes.CDLL(str(dll))
    lib.xo_sim_setup.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32,
                                 ctypes.c_uint32]
    lib.xo_sim_run.restype = ctypes.c_uint32
    lib.xo_sim_frames.restype = ctypes.c_uint32
    lib.xo_sim_finished.restype = ctypes.c_uint32
    lib.xo_sim_result.restype = ctypes.c_uint32
    lib.xo_sim_report.restype = ctypes.c_char_p
    lib.xo_sim_ppm.restype = ctypes.c_uint32
    lib.xo_sim_ppm.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
    lib.xo_sim_pad.argtypes = [ctypes.c_uint32] * 3 + [ctypes.c_int] * 4 + [ctypes.c_uint32]
    lib.xo_sim_mouse.argtypes = [ctypes.c_uint32, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_uint32]
    return lib


class XInput:
    """An Xbox pad plugged into a Windows PC: its buttons are the console's own bits."""

    class State(ctypes.Structure):
        _fields_ = [("packet", ctypes.c_uint32), ("buttons", ctypes.c_uint16), ("lt", ctypes.c_uint8),
                    ("rt", ctypes.c_uint8), ("lx", ctypes.c_int16), ("ly", ctypes.c_int16), ("rx", ctypes.c_int16),
                    ("ry", ctypes.c_int16)]

    def __init__(self):
        self.dll = None
        if os.name == "nt":
            for name in ("xinput1_4", "xinput1_3", "xinput9_1_0"):
                try:
                    self.dll = getattr(ctypes.windll, name)
                    break
                except OSError:
                    continue

    def read(self):
        if not self.dll:
            return None
        state = self.State()
        if self.dll.XInputGetState(0, ctypes.byref(state)) != 0:
            return None
        return state


def png(path, rgb, width, height):
    """RGB bytes (a row after another) as a PNG file: Python's zlib only."""
    rows = b"".join(b"\x00" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


class Simulation:
    def __init__(self, dll, folder, out, name, document=None, width=1280, height=720):
        self.lib = load(dll)
        self.width, self.height = width, height
        self.buffer = ctypes.create_string_buffer(width * height * 3 + 64)
        self.lib.xo_sim_setup(str(folder).encode(), str(out).encode(), name.encode(),
                              str(document).encode() if document else b"", width, height)
        self.crash = None
        self.thread = threading.Thread(target=self.run, daemon=True)

    def run(self):
        """The program, on its own thread; a crash (ctypes turns it into OSError) ends the simulation."""
        try:
            self.lib.xo_sim_run()
        except OSError as problem:
            self.crash = str(problem)

    def start(self):
        self.thread.start()

    def picture(self, step=1):
        n = self.lib.xo_sim_ppm(self.buffer, step)
        return self.buffer.raw[:n]

    def rgb(self):
        data = self.picture(1)
        return data[data.index(b"255\n") + 4:]

    def stop(self, wait=3.0):
        self.lib.xo_sim_stop()
        end = time.time() + wait
        while not self.lib.xo_sim_finished() and time.time() < end:
            time.sleep(0.02)
        return self.lib.xo_sim_finished()

    def report(self):
        return self.lib.xo_sim_report().decode("latin-1")


def headless(sim, duration_ms, presses, capture):
    """Without a window: `presses` [(ms, buttons, how long)], then the last screen as `capture` (PNG)."""
    sim.lib.xo_sim_pad(0, 0, 0, 0, 0, 0, 0, 1)
    sim.start()
    begun = time.time()
    while (time.time() - begun) * 1000 < duration_ms and not sim.lib.xo_sim_finished() and not sim.crash:
        now = (time.time() - begun) * 1000
        held = 0
        for at, buttons, length in presses:
            if at <= now < at + length:
                held |= buttons
        sim.lib.xo_sim_pad(held, 0, 0, 0, 0, 0, 0, 1)
        time.sleep(0.005)
    if capture:
        png(capture, sim.rgb(), sim.width, sim.height)
    if sim.crash:
        return 0
    finished = sim.stop()
    return finished


def window(sim, title, small):
    import tkinter as tk
    root = tk.Tk()
    root.title(title)
    step = 2 if small else 1
    label = tk.Label(root, bd=0, bg="black")
    label.pack()
    hint = tk.Label(root, text=HELP, anchor="w", justify="left", wraplength=sim.width // step - 10)
    hint.pack(fill="x")
    held, mouse = set(), {"x": sim.width // 2, "y": sim.height // 2, "buttons": 0, "wheel": 0, "there": 0}
    pad = XInput()
    shown = {"frames": -1, "image": None}

    def key(event, down):
        (held.add if down else held.discard)(event.keysym)

    root.bind("<KeyPress>", lambda e: key(e, True))
    root.bind("<KeyRelease>", lambda e: key(e, False))

    def moved(event):
        mouse.update(x=event.x * step, y=event.y * step, there=1)

    def button(event, down):
        bit = {1: 1, 2: 4, 3: 2}.get(event.num, 0)
        mouse["buttons"] = mouse["buttons"] | bit if down else mouse["buttons"] & ~bit
        moved(event)

    label.bind("<Motion>", moved)
    label.bind("<ButtonPress>", lambda e: button(e, True))
    label.bind("<ButtonRelease>", lambda e: button(e, False))
    label.bind("<MouseWheel>", lambda e: mouse.update(wheel=mouse["wheel"] + (1 if e.delta > 0 else -1)))

    def tick():
        buttons, lt, rt, lx, ly = 0, 0, 0, 0, 0
        for k in held:
            buttons |= KEYS.get(k, 0)
            if k in STICK:
                lx += STICK[k][0] * 32000
                ly -= STICK[k][1] * 32000      # The pad says up positive.
            if k in TRIGGERS:
                lt, rt = (255, rt) if TRIGGERS[k] == 0 else (lt, 255)
        rx = ry = 0
        real = pad.read()
        if real:
            buttons |= real.buttons
            lt, rt = max(lt, real.lt), max(rt, real.rt)
            lx, ly, rx, ry = lx or real.lx, ly or real.ly, real.rx, real.ry
        sim.lib.xo_sim_pad(buttons, lt, rt, max(-32768, min(32767, lx)), max(-32768, min(32767, ly)), rx, ry, 1)
        sim.lib.xo_sim_mouse(mouse["buttons"], mouse["x"], mouse["y"], mouse["wheel"], mouse["there"])
        mouse["wheel"] = 0
        frames = sim.lib.xo_sim_frames()
        if frames != shown["frames"]:
            shown["frames"] = frames
            shown["image"] = tk.PhotoImage(data=sim.picture(step), format="PPM")
            label.configure(image=shown["image"])
        if sim.lib.xo_sim_finished() or sim.crash:
            root.after(400, root.destroy)
            return
        root.after(15, tick)

    def closing():
        sim.stop(2.0)
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", closing)
    sim.start()
    root.after(15, tick)
    root.mainloop()
    sim.stop(2.0)


def main(argv):
    """python fenetre.py DLL FOLDER OUT NAME [document] [--sans-fenetre MS PRESSES PNG] [--petit]"""
    dll, folder, out, name = argv[:4]
    rest = argv[4:]
    document = None
    if rest and not rest[0].startswith("--"):
        document, rest = rest[0], rest[1:]
    sim = Simulation(dll, folder, out, name, document)
    if rest and rest[0] == "--sans-fenetre":
        duration, script, capture = int(rest[1]), rest[2], rest[3] if len(rest) > 3 and rest[3] != "-" else None
        presses = []
        for part in [p for p in script.split(",") if p.strip()]:
            what, _, at = part.strip().partition("@")
            presses.append((int(at or 0), NAMES.get(what.strip().upper(), 0), 120))
        finished = headless(sim, duration, presses, capture)
    else:
        window(sim, "%s - simulateur XenonOS" % name, "--petit" in rest)
        finished = sim.lib.xo_sim_finished()
    print(sim.report(), end="", flush=True)
    if sim.crash:
        print("PLANTAGE %s" % sim.crash, flush=True)
        os._exit(4)
    if finished:
        print("RESULTAT %u" % sim.lib.xo_sim_result(), flush=True)
    else:
        print("le programme ne s'arretait pas : arrete de force", flush=True)
    sys.stdout.flush()
    os._exit(0 if finished else 3)


if __name__ == "__main__":
    main(sys.argv[1:])
