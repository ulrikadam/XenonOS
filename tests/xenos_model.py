"""A board, as libxenon's screen set-up meets it (M111): the graphics chip's
registers, the PCI identification, the general outputs, and the system
controller's message port with what it answers (the ANA chip, the HDMI
DDC, the video cable). Used by scripts/xenos_from_libxenon.py to record
what libxenon's own text does, and by tests/test_xenos_init.py to record
what the kernel's copy does: both through the same hooks as the kernel's
PC tests (tests/host_usb_shim.c: the hook sees a 32-bit word as a
little-endian bus would; big-endian accesses are swapped).

Events are what can be compared: every access outside the controller's
port, and every whole message sent to it. Delays are not events.
"""
import ctypes

READ_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
DELAY_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32)

GPU = 0xec800000
PORT = range(0xea001080, 0xea0010a0)            # The controller's message port: not events.
WAITED = {0x281c: 2, 0x64a0: 2}                 # Bits libxenon waits for (0x64a0: DC_LUT_AUTOFILL).


def swap(v):
    return ((v >> 24) & 0xff) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | ((v << 24) & 0xff000000)


def edid_block():
    """A valid EDID block without extension: libxenon reads it once."""
    block = bytearray(128)
    block[0:8] = b"\x00\xff\xff\xff\xff\xff\xff\x00"
    block[8:10] = b"\x10\xac"
    block[18], block[19] = 1, 3                  # Version 1.3.
    block[126] = 0                               # No extension.
    block[127] = (-sum(block[:127])) & 0xff
    return bytes(block)


# The boards: his (a Trinity, HDMI, AV code 0x1F), a Corona's tables, and
# the two other cables that need no setting from the flash.
BOARDS = {
    "trinity_hdmi": dict(pvr=0x710800, bridge=0x60, gpu=0x5841, dve_raw=0x00010003, avpack=0x1f),
    "corona_hdmi": dict(pvr=0x710800, bridge=0x60, gpu=0x5841, dve_raw=0x00020000, avpack=0x1f),
    "trinity_component_hd": dict(pvr=0x710800, bridge=0x60, gpu=0x5841, dve_raw=0x00010003, avpack=0x4c),
    "trinity_vga": dict(pvr=0x710800, bridge=0x60, gpu=0x5841, dve_raw=0x00010003, avpack=0x58),
}


class Board:
    def __init__(self, pvr, bridge, gpu, dve_raw, avpack, gpu_waits=True, silent=False, edid=None):
        self.pvr, self.bridge, self.gpu_id, self.avpack = pvr, bridge, gpu, avpack
        self.gpu_waits, self.silent = gpu_waits, silent
        self.edid = edid if edid is not None else edid_block()
        self.gpu, self.soc, self.ana, self.i2c = {}, {}, {0xfe: dve_raw}, {}
        self.events, self.delays = [], 0
        self.outgoing, self.inbox, self.reading = [], [], None

    # ---- what each register holds when nobody wrote it
    @staticmethod
    def default(address):
        return (address * 0x9e3779b1 + 0x1234567) & 0xfffffff0

    def ana_value(self, addr):
        return self.ana.get(addr, (addr * 0x01010101) ^ 0x00a5a500)

    # ---- the hooks
    def read(self, address):
        if address in PORT:
            return self.port_read(address)
        self.events.append("r %08x" % address)
        if GPU <= address < GPU + 0x10000:
            reg = address - GPU
            value = self.gpu.get(reg, self.default(reg))
            if reg in WAITED:
                value = value | WAITED[reg] if self.gpu_waits else value & ~WAITED[reg]
            if reg == 0x7950:
                value = 0                        # The ANA bridge took the word.
            return swap(value)
        if address == 0xd0000008:
            return 0x06800000 | self.bridge      # Revision in the low byte (little-endian view).
        if address == 0xd0010000:
            return (self.gpu_id << 16) | 0x1414
        return self.soc.get(address, self.default(address))

    def write(self, address, value):
        if address in PORT:
            return self.port_write(address, value)
        if GPU <= address < GPU + 0x10000:
            self.gpu[address - GPU] = swap(value)
            self.events.append("w %08x %08x" % (address, swap(value)))
        else:
            self.soc[address] = value
            self.events.append("w %08x %08x" % (address, value))

    def delay(self, ms):
        self.delays += ms

    # ---- the controller's port (kernel/smc.c, libxenon drivers/xenon_smc)
    def port_read(self, address):
        if address == 0xea001084:
            return 4                             # Ready to take a message.
        if address == 0xea001094:
            return 4 if self.inbox else 0
        if address == 0xea001090 and self.reading:
            return self.reading.pop(0)
        return 0

    def port_write(self, address, value):
        if address == 0xea001084:
            if value == 4:
                self.outgoing = []
            elif value == 0 and len(self.outgoing) == 4:
                message = b"".join(w.to_bytes(4, "little") for w in self.outgoing)
                self.events.append("s " + message.hex())
                answer = None if self.silent else self.answer(message)
                if answer is not None:
                    answer = answer.ljust(16, b"\0")
                    self.inbox.append([int.from_bytes(answer[i:i + 4], "little") for i in range(0, 16, 4)])
        elif address == 0xea001080:
            self.outgoing.append(value)
        elif address == 0xea001094:
            if value == 4 and self.inbox:
                self.reading = self.inbox.pop(0)
            elif value == 0:
                self.reading = None

    def answer(self, m):
        if m[0] == 0x8d:
            return None                                          # M116: libxenon awaits no answer.
        if m[0] == 0x0f:
            return bytes([0x0f, self.avpack])
        if m[0] != 0x11:
            return bytes([m[0]])
        sub = m[1]
        if sub == 0x60:                                          # ANA write.
            self.ana[m[6]] = int.from_bytes(m[8:12], "little")
            return bytes([0x11, 0])
        if sub == 0x10 and m[3] == 0xf0:                         # ANA read.
            return bytes([0x11, 0, 0, 0]) + self.ana_value(m[6]).to_bytes(4, "little")
        if sub in (0x20, 0x21):                                  # I2C write.
            self.i2c[(m[3], m[6])] = m[7]
            return bytes([0x11, 0])
        if sub in (0x10, 0x11):                                  # I2C read.
            if m[6] == 0xf2:
                value = 0                                        # The DDC is done.
            elif m[6] == 0xf4:
                offset = (self.i2c.get((m[3], 0xee), 0) << 8) | self.i2c.get((m[3], 0xef), 0)
                value = self.edid[offset] if offset < len(self.edid) else 0
            else:
                value = self.i2c.get((m[3], m[6]), 0)
            return bytes([0x11, 0, 0, value])
        if sub in (0x03, 0x05):                                  # DDC lock, unlock.
            return bytes([0x11, 0])
        return bytes([0x11, 0xee])
